"""External-symbol context (design decision 2): declarations of what a function references.

For a target function, read its ORIGINAL source with tree-sitter and collect
  - functions it calls or takes the address of
  - global variables it uses
  - type names it uses (typedefs, `struct x`), plus the types those globals are declared with
  - context v2 only: object/function-like macros and enum constants it uses (the enum is
    emitted whole, or, if it is too long, with only the used constants), plus macros
    used by those macros (two levels)
then look each name up in an index of top-level declarations from the game's
sources. Local variable and parameter names are never emitted (only declarations
of external symbols are). The block is plain C, placed above the pseudo-C.

Index order of preference for a name: the target's own file, then headers, then
other .c files. Variable initializers are dropped. Comments are stripped. Type
definitions longer than MAX_TYPE_CHARS become a stub noting how many members
were omitted (e.g. statenum_t has ~1000 enumerators).

Context v1 (types, globals, callees) is the main comparison (step 6/9); v2 is the
post-hoc fixed variant added in step 9 after the game LoRA invented macro names.

  python -m gamedecomp.context data/funcs/doom-gcc-O0.joined.jsonl --name P_DamageMobj [--version 2]
"""
from __future__ import annotations

import argparse
import re
from dataclasses import dataclass
from pathlib import Path

import tree_sitter_c
from tree_sitter import Language, Parser

PARSER = Parser(Language(tree_sitter_c.language()))
MAX_TYPE_CHARS = 2500
KINDS = {1: {"type", "var", "func"}, 2: {"type", "var", "func", "macro", "enum"}}
OMITTED = re.compile(r"\{ /\* (\d+) members omitted \*/ \}")
IDENT = re.compile(r"[A-Za-z_]\w*")
DOOM_DIRS = ["src", "src/doom"]          # Heretic/Hexen/Strife redefine the same names: never indexed


@dataclass
class Decl:
    kind: str     # type | var | func | macro | enum (an enum constant; text = its enum)
    file: str
    text: str


def _text(src: bytes, node) -> str:
    """Node text with comments removed and blank runs collapsed."""
    cuts, stack = [], [node]
    while stack:
        n = stack.pop()
        if n.type == "comment":
            cuts.append((n.start_byte, n.end_byte))
        else:
            stack.extend(n.children)
    out, pos = [], node.start_byte
    for a, b in sorted(cuts):
        out.append(src[pos:a]); pos = b
    out.append(src[pos:node.end_byte])
    t = b"".join(out).decode("latin-1")
    t = re.sub(r"[ \t]+\n", "\n", t)
    return re.sub(r"\n\s*\n+", "\n", t).strip()


def _declarator_name(n):
    """Innermost identifier of a declarator (handles pointers, arrays, functions, parens)."""
    while n is not None and n.type not in ("identifier", "type_identifier", "field_identifier"):
        n = n.child_by_field_name("declarator") or next(
            (c for c in n.children if c.type.endswith("declarator") or c.type in ("identifier", "type_identifier")), None)
    return n


def _is_function_declarator(n) -> bool:
    while n is not None:
        if n.type == "function_declarator":
            return True
        if n.type == "parenthesized_declarator":   # (*fp)(...) is a pointer variable, not a function
            return False
        n = n.child_by_field_name("declarator")
    return False


def _stub_long_type(text: str, src: bytes, node) -> str:
    if len(text) <= MAX_TYPE_CHARS:
        return text
    body = next((c for c in _walk(node) if c.type in ("field_declaration_list", "enumerator_list")), None)
    n = sum(1 for c in body.children if c.type in ("field_declaration", "enumerator")) if body else 0
    head = text[:text.index("{")] if "{" in text else text
    tail = text[text.rindex("}") + 1:] if "}" in text else ""
    return f"{head}{{ /* {n} members omitted */ }}{tail}"


def _walk(node):
    stack = [node]
    while stack:
        n = stack.pop()
        yield n
        stack.extend(reversed(n.children))


def _top_level(root):
    """Top-level items, looking inside #if/#ifdef blocks."""
    for c in root.children:
        if c.type.startswith("preproc_if") or c.type in ("preproc_else", "preproc_elif"):
            yield from _top_level(c)
        else:
            yield c


class Index:
    def __init__(self, src_root: str | Path, dirs=DOOM_DIRS):
        self.root = Path(src_root)
        self.names: dict[str, list[Decl]] = {}
        # "dir/**" indexes a whole subtree (training ports); plain "dir" only that directory
        files = sorted(p for d in dirs
                       for p in ((self.root / d[:-3]).rglob("*.[ch]") if d.endswith("/**")
                                 else (self.root / d).glob("*.[ch]")))
        for path in sorted(files, key=lambda p: p.suffix != ".h"):       # headers first
            self._index_file(path)

    def _add(self, name, decl):
        self.names.setdefault(name, []).append(decl)

    def _index_file(self, path: Path):
        rel = str(path.relative_to(self.root))
        src = path.read_bytes()
        for n in _top_level(PARSER.parse(src).root_node):
            if n.type in ("preproc_def", "preproc_function_def"):
                nm = n.child_by_field_name("name")
                text = src[n.start_byte:n.end_byte].decode("latin-1").strip()
                if nm is not None and len(text) <= MAX_TYPE_CHARS:
                    self._add(src[nm.start_byte:nm.end_byte].decode(), Decl("macro", rel, text))
                continue
            self._index_enumerators(src, n, rel)
            if n.type == "type_definition":
                text = _stub_long_type(_text(src, n), src, n)
                for c in n.children_by_field_name("declarator"):
                    nm = _declarator_name(c)
                    if nm is not None:
                        self._add(src[nm.start_byte:nm.end_byte].decode(), Decl("type", rel, text))
                spec = n.child_by_field_name("type")
                if spec is not None and spec.type in ("struct_specifier", "union_specifier", "enum_specifier"):
                    tag = spec.child_by_field_name("name")
                    if tag is not None and spec.child_by_field_name("body") is not None:
                        self._add(f"{spec.type.split('_')[0]} {src[tag.start_byte:tag.end_byte].decode()}",
                                  Decl("type", rel, text))
            elif n.type in ("struct_specifier", "union_specifier", "enum_specifier") or (
                    n.type == "declaration" and not n.children_by_field_name("declarator")):
                spec = n if n.type != "declaration" else n.child_by_field_name("type")
                if spec is not None and spec.child_by_field_name("body") is not None and spec.child_by_field_name("name"):
                    tag = spec.child_by_field_name("name")
                    self._add(f"{spec.type.split('_')[0]} {src[tag.start_byte:tag.end_byte].decode()}",
                              Decl("type", rel, _stub_long_type(_text(src, n).rstrip(";") + ";", src, n)))
            elif n.type == "declaration":
                self._index_declaration(src, n, rel)
            elif n.type == "function_definition":
                nm = _declarator_name(n.child_by_field_name("declarator"))
                body = n.child_by_field_name("body")
                if nm is not None and body is not None:
                    sig = _text_slice(src, n.start_byte, body.start_byte)
                    self._add(src[nm.start_byte:nm.end_byte].decode(), Decl("func", rel, sig + ";"))

    def _index_enumerators(self, src, n, rel):
        """Every enumerator of an enum defined by this top-level item -> Decl("enum", its enum text)."""
        if n.type not in ("type_definition", "enum_specifier", "declaration"):
            return
        spec = n if n.type == "enum_specifier" else n.child_by_field_name("type")
        if spec is None or spec.type != "enum_specifier" or spec.child_by_field_name("body") is None:
            return
        text = _text(src, n)
        if n.type == "enum_specifier" and not text.endswith(";"):
            text += ";"
        text = _stub_long_type(text, src, n)
        for e in spec.child_by_field_name("body").children:
            if e.type == "enumerator":
                nm = e.child_by_field_name("name")
                self._add(src[nm.start_byte:nm.end_byte].decode(), Decl("enum", rel, text))

    def _index_declaration(self, src, n, rel):
        decls = n.children_by_field_name("declarator")
        spec_end = decls[0].start_byte if decls else n.end_byte
        specs = _text_slice(src, n.start_byte, spec_end)
        for d in decls:
            target = d.child_by_field_name("declarator") if d.type == "init_declarator" else d
            nm = _declarator_name(target)
            if nm is None:
                continue
            name = src[nm.start_byte:nm.end_byte].decode()
            dtext = _text_slice(src, target.start_byte, target.end_byte)
            if _is_function_declarator(target):
                self._add(name, Decl("func", rel, f"{specs} {dtext};"))
            else:
                s = specs if specs.startswith(("extern", "static")) else f"extern {specs}"
                self._add(name, Decl("var", rel, f"{s} {dtext};"))

    def lookup(self, name: str, own_file: str, kinds=KINDS[2]) -> Decl | None:
        """Own file first, then the declaration whose directory shares the most path
        components with the function's (e.g. renderergl1 vs renderergl2 in ioq3),
        then headers before .c files; remaining ties keep index order."""
        cands = [d for d in self.names.get(name, ()) if d.kind in kinds]
        if not cands:
            return None
        own_dir = Path(own_file).parent.parts
        def shared(d):
            n = 0
            for a, b in zip(Path(d.file).parent.parts, own_dir):
                if a != b:
                    break
                n += 1
            return n
        return min(cands, key=lambda d: (d.file != own_file, -shared(d), not d.file.endswith(".h")))


def _text_slice(src: bytes, a: int, b: int) -> str:
    t = re.sub(rb"/\*.*?\*/|//[^\n]*", b"", src[a:b], flags=re.S).decode("latin-1")
    return re.sub(r"\s+", " ", t).strip()


def references(source: str, own_name: str) -> tuple[set[str], set[str]]:
    """(identifiers, type names) the function uses that are not its own locals/params."""
    src = source.encode("latin-1")
    root = PARSER.parse(src).root_node
    local, idents, types = {own_name}, set(), set()
    for n in _walk(root):
        if n.type in ("parameter_declaration", "declaration", "init_declarator"):
            for c in n.children_by_field_name("declarator"):
                nm = _declarator_name(c.child_by_field_name("declarator") if c.type == "init_declarator" else c)
                if nm is not None:
                    local.add(src[nm.start_byte:nm.end_byte].decode())
        elif n.type == "identifier":
            idents.add(src[n.start_byte:n.end_byte].decode())
        elif n.type == "type_identifier":
            types.add(src[n.start_byte:n.end_byte].decode())
        elif n.type in ("struct_specifier", "union_specifier", "enum_specifier") and n.child_by_field_name("name"):
            tag = n.child_by_field_name("name")
            types.add(f"{n.type.split('_')[0]} {src[tag.start_byte:tag.end_byte].decode()}")
    return idents - local, types


def build(rec: dict, index: Index, version: int = 1) -> str:
    """The context block for one joined record (empty string if nothing resolves)."""
    kinds = KINDS[version]
    idents, types = references(rec["source"], rec["name"])
    funcs, vars_, macros, enums = {}, {}, {}, {}
    for name in sorted(idents):
        d = index.lookup(name, rec["decl_file"], kinds)
        if d is None or d.kind == "type":
            continue
        if d.kind == "macro":
            macros[name] = d.text
        elif d.kind == "enum":
            enums.setdefault(d.text, []).append(name)
        else:
            (funcs if d.kind == "func" else vars_)[name] = d.text
    for _ in range(2):                       # macros used inside the macros we emit
        for text in list(macros.values()):
            for name in IDENT.findall(text.split(None, 2)[2] if len(text.split(None, 2)) > 2 else ""):
                d = index.lookup(name, rec["decl_file"], kinds) if name not in macros else None
                if d is not None and d.kind == "macro":
                    macros[name] = d.text
    # types the referenced globals are declared with
    for text in vars_.values():
        types |= set(re.findall(r"\b[A-Za-z_]\w*_t\b", text))
    tys = {}
    for name in sorted(types):
        d = index.lookup(name, rec["decl_file"])
        if d is not None and d.kind == "type":
            tys.setdefault(d.text, None)
    enum_texts = []
    for text, used in enums.items():
        if text in tys:
            continue
        m = OMITTED.search(text)       # long enum: show only the constants this function uses
        enum_texts.append(text if m is None else
                          text[:m.start()] + f"{{ /* {m.group(1)} members, used: */ {', '.join(used)} }}" + text[m.end():])
    parts = [*macros.values(), *tys, *enum_texts, *vars_.values(), *funcs.values()]
    return "\n".join(parts)


def main(argv=None):
    from gamedecomp.join import load
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("joined")
    ap.add_argument("--name", required=True)
    ap.add_argument("--src-root", default="data/src/chocolate-doom")
    ap.add_argument("--version", type=int, default=1, choices=[1, 2])
    a = ap.parse_args(argv)
    rec = next(r for r in load(a.joined) if r["name"] == a.name)
    print(build(rec, Index(a.src_root), a.version))


if __name__ == "__main__":
    main()
