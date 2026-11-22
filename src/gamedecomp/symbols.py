"""Resolve Ghidra's placeholder names to real symbol names (design decision 2, as clarified 2026-11-22).

Ghidra names every function FUN_<addr> and every global DAT_<addr> in a stripped
binary. Before any model (or the Ghidra baseline) sees the pseudo-C, placeholders
whose address is exactly a symbol in the unstripped build's .symtab are rewritten
to that name, and the function's own name is restored. Addresses inside a symbol
(e.g. DAT_ pointing at an array element) are left as Ghidra printed them.

GCC clones (foo.constprop.0, foo.isra.0, foo.part.0, foo.cold) map to the base
name `foo`, the closest real name; their call sites may differ in arity.
"""
from __future__ import annotations

import re

from elftools.elf.elffile import ELFFile
from elftools.elf.sections import SymbolTableSection

# thunk_FUN_ before FUN_, PTR_DAT_ before DAT_: the alternation is tried left to right
PLACEHOLDER = re.compile(r"\b(thunk_FUN|PTR_FUN|PTR_DAT|_DAT|FUN|DAT)_([0-9a-f]{8,16})\b")
LEADING_COMMENTS = re.compile(r"\A(?:\s*/\*.*?\*/)*\s*", re.S)


def symtab(binary: str) -> dict[int, str]:
    """{offset from ELF load base: name} for every function and data object."""
    with open(binary, "rb") as fh:
        elf = ELFFile(fh)
        base = min(s["p_vaddr"] for s in elf.iter_segments() if s["p_type"] == "PT_LOAD")
        out = {}
        for sec in elf.iter_sections():
            if not isinstance(sec, SymbolTableSection):
                continue
            for s in sec.iter_symbols():
                if s["st_info"]["type"] in ("STT_FUNC", "STT_OBJECT") and s["st_value"] and s.name:
                    out.setdefault(s["st_value"] - base, s.name.split(".", 1)[0])
        return out


def clean(pseudo_c: str) -> str:
    """Drop Ghidra's leading comment block (warnings) and surrounding blank lines."""
    return LEADING_COMMENTS.sub("", pseudo_c, count=1).strip() + "\n"


def rename(pseudo_c: str, image_base: int, syms: dict[int, str], own_offset: int, own_name: str):
    """Return (text, n_resolved, n_unresolved) with placeholders replaced by real names."""
    stats = [0, 0]

    def sub(m):
        off = int(m.group(2), 16) - image_base
        name = own_name if off == own_offset else syms.get(off)
        if name is None:
            stats[1] += 1
            return m.group(0)
        stats[0] += 1
        return name

    return PLACEHOLDER.sub(sub, pseudo_c), stats[0], stats[1]
