"""Map every function in a debug build back to its source definition.

Reads DWARF from an ELF built with -g, keeps functions declared under
--src-root, and records for each one:
  - where its out-of-line machine code lives (offset from the ELF load base,
    so it lines up with Ghidra's `entry - imageBase` for PIE and non-PIE)
  - whether it was fully inlined away (no machine code of its own)
  - its source file/line, and optionally the full source text of the
    definition (found with tree-sitter starting at decl_line)

Usage:
  python -m gamedecomp.dwarf_funcs BINARY --src-root SRC --out funcs.jsonl [--with-source]
"""
from __future__ import annotations

import argparse
import json
import os
import sys
from collections import defaultdict
from dataclasses import dataclass, field, asdict

from elftools.elf.elffile import ELFFile


@dataclass
class Func:
    name: str
    decl_file: str
    decl_line: int
    external: bool
    ranges: list = field(default_factory=list)   # [(start_off, end_off)] out-of-line copies
    inlined_sites: int = 0

    @property
    def key(self):
        return (self.decl_file, self.name)


def _load_base(elf: ELFFile) -> int:
    loads = [s["p_vaddr"] for s in elf.iter_segments() if s["p_type"] == "PT_LOAD"]
    return min(loads) if loads else 0


def _file_table(dwarf, cu):
    lp = dwarf.line_program_for_CU(cu)
    if lp is None:
        return {}
    v5 = lp.header["version"] >= 5
    dirs = [d.name if hasattr(d, "name") else d for d in lp.header["include_directory"]]
    dirs = [d.decode() if isinstance(d, bytes) else d for d in dirs]
    comp_dir = cu.get_top_DIE().attributes.get("DW_AT_comp_dir")
    comp_dir = comp_dir.value.decode() if comp_dir else ""
    table = {}
    for i, fe in enumerate(lp.header["file_entry"]):
        name = fe.name.decode() if isinstance(fe.name, bytes) else fe.name
        di = fe.dir_index
        if v5:
            d = dirs[di] if di < len(dirs) else ""
        else:
            d = dirs[di - 1] if di > 0 and di - 1 < len(dirs) else comp_dir
        if d and not os.path.isabs(d):
            d = os.path.join(comp_dir, d)
        path = os.path.normpath(os.path.join(d, name)) if not os.path.isabs(name) else os.path.normpath(name)
        table[i if v5 else i + 1] = path
    return table


def _resolve(die, attr):
    """Attribute from the DIE itself or its abstract_origin / specification chain."""
    seen = 0
    while die is not None and seen < 4:
        if attr in die.attributes:
            return die.attributes[attr], die
        nxt = None
        for link in ("DW_AT_abstract_origin", "DW_AT_specification"):
            if link in die.attributes:
                nxt = die.get_DIE_from_attribute(link)
                break
        die = nxt
        seen += 1
    return None, None


def _pc_range(die, dwarf=None):
    """(low, high) of the function's entry part.

    Usually low_pc/high_pc. GCC -O2 hot/cold splitting instead gives DW_AT_ranges:
    the first entry holds the entry point, later ones are `.cold` fragments,
    which are not separate source functions, so only the first is used.
    """
    lo = die.attributes.get("DW_AT_low_pc")
    hi = die.attributes.get("DW_AT_high_pc")
    if lo is not None and hi is not None:
        lo_v = lo.value
        hi_v = hi.value if hi.form == "DW_FORM_addr" else lo_v + hi.value
        return lo_v, hi_v
    rng = die.attributes.get("DW_AT_ranges")
    if rng is None or dwarf is None:
        return None
    lists = dwarf.range_lists()
    if lists is None:
        return None
    cu_lo = die.cu.get_top_DIE().attributes.get("DW_AT_low_pc")
    base = cu_lo.value if cu_lo is not None else 0
    for e in lists.get_range_list_at_offset(rng.value, cu=die.cu):
        if hasattr(e, "base_address"):          # BaseAddressEntry changes the base
            base = e.base_address
            continue
        if e.is_absolute:
            return e.begin_offset, e.end_offset
        return base + e.begin_offset, base + e.end_offset
    return None


def extract(binary: str, src_root: str) -> list[Func]:
    src_root = os.path.realpath(src_root)
    funcs: dict = {}
    with open(binary, "rb") as fh:
        elf = ELFFile(fh)
        if not elf.has_dwarf_info():
            sys.exit(f"{binary}: no DWARF info (build with -g)")
        base = _load_base(elf)
        dwarf = elf.get_dwarf_info()
        for cu in dwarf.iter_CUs():
            files = _file_table(dwarf, cu)
            for die in cu.iter_DIEs():
                if die.tag not in ("DW_TAG_subprogram", "DW_TAG_inlined_subroutine"):
                    continue
                name_attr, _ = _resolve(die, "DW_AT_name")
                file_attr, file_die = _resolve(die, "DW_AT_decl_file")
                if name_attr is None or file_attr is None:
                    continue
                # decl_file indexes the line table of the CU that owns the declaring DIE
                owner_files = files if file_die.cu is cu else _file_table(dwarf, file_die.cu)
                path = owner_files.get(file_attr.value)
                if not path or not os.path.realpath(path).startswith(src_root + os.sep):
                    continue
                line_attr, _ = _resolve(die, "DW_AT_decl_line")
                ext_attr, _ = _resolve(die, "DW_AT_external")
                name = name_attr.value.decode()
                rel = os.path.relpath(os.path.realpath(path), src_root)
                f = funcs.setdefault((rel, name), Func(name, rel, line_attr.value if line_attr else 0, bool(ext_attr)))
                if die.tag == "DW_TAG_inlined_subroutine":
                    f.inlined_sites += 1
                    continue
                rng = _pc_range(die, dwarf)
                if rng and rng[1] > rng[0]:
                    span = (rng[0] - base, rng[1] - base)
                    if span not in f.ranges:
                        f.ranges.append(span)
    return list(funcs.values())


_parsers = {}


def _parser(path):
    import tree_sitter_c, tree_sitter_cpp
    from tree_sitter import Language, Parser
    cpp = path.endswith((".cpp", ".cc", ".cxx", ".hpp"))
    if cpp not in _parsers:
        _parsers[cpp] = Parser(Language((tree_sitter_cpp if cpp else tree_sitter_c).language()))
    return _parsers[cpp]


def _defs_in(path):
    src = open(path, "rb").read()
    return src, _defs_in_bytes(src, path)


def _defs_in_bytes(src: bytes, path: str):
    """All function_definition nodes in src (path only picks the C vs C++ grammar)."""
    tree = _parser(path).parse(src)
    out, stack = [], [tree.root_node]
    while stack:
        n = stack.pop()
        if n.type == "function_definition":
            out.append(n)
            continue
        stack.extend(n.children)
    return out


def find_def(src: bytes, defs, name: str, decl_line: int):
    """The definition node whose span contains decl_line and whose header mentions name."""
    for d in defs:
        if d.start_point[0] + 1 <= decl_line <= d.end_point[0] + 1:
            text = src[d.start_byte:d.end_byte].decode("latin-1")
            if name in text.split("{", 1)[0]:
                return d
    return None


def attach_source(funcs: list[Func], src_root: str) -> dict:
    """Return {(file,name): source_text} for definitions found near decl_line."""
    by_file = defaultdict(list)
    for f in funcs:
        by_file[f.decl_file].append(f)
    found = {}
    for rel, fs in by_file.items():
        path = os.path.join(src_root, rel)
        if not os.path.isfile(path):
            continue
        src, defs = _defs_in(path)
        for f in fs:
            d = find_def(src, defs, f.name, f.decl_line)
            if d is not None:
                found[f.key] = src[d.start_byte:d.end_byte].decode("latin-1")
    return found


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("binary")
    ap.add_argument("--src-root", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--with-source", action="store_true")
    a = ap.parse_args(argv)

    funcs = extract(a.binary, a.src_root)
    sources = attach_source(funcs, a.src_root) if a.with_source else {}
    n_code = n_inl = n_src = 0
    # no_code = declared (e.g. a header prototype) but never emitted or inlined in this binary
    with open(a.out, "w") as out:
        for f in sorted(funcs, key=lambda f: (f.decl_file, f.decl_line)):
            rec = asdict(f)
            rec["status"] = ("out_of_line" if f.ranges else
                             "inlined_only" if f.inlined_sites else "no_code")
            if a.with_source:
                rec["source"] = sources.get(f.key)
                n_src += rec["source"] is not None
            n_code += bool(f.ranges)
            n_inl += rec["status"] == "inlined_only"
            out.write(json.dumps(rec) + "\n")
    print(f"{a.binary}: {len(funcs)} functions under src root | "
          f"{n_code} with machine code | {n_inl} inlined away"
          + (f" | {n_src} matched to source text" if a.with_source else ""))


if __name__ == "__main__":
    main()
