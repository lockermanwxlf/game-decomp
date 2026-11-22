"""Count function definitions per game source tree (tree-sitter, no build needed).

Unique = exact match after stripping comments and whitespace. Vendored libraries
(zlib, jpeg, SDL, ...) are skipped.

Usage:
  python -m gamedecomp.count_funcs data/src quakespasm ioq3 OpenJK [--json counts.json]
"""
import argparse
import hashlib
import json
import os
import re

import tree_sitter_c
import tree_sitter_cpp
from tree_sitter import Language, Parser

C = Parser(Language(tree_sitter_c.language()))
CPP = Parser(Language(tree_sitter_cpp.language()))
CEXT = {".c", ".h"}
CPPEXT = {".cpp", ".cc", ".cxx", ".hpp"}
SKIP = re.compile(
    r"(^|/)(\.git|zlib|jpeg[^/]*|libpng|png|lib/|libs/|openal|curl|SDL|sdl2?|minizip|ogg|vorbis|lua|mac/|macosx)(/|$)",
    re.I,
)


def norm(body: str) -> str:
    body = re.sub(r"//.*|/\*.*?\*/", "", body, flags=re.S)
    return re.sub(r"\s+", "", body)


def _walk(node, out):
    if node.type == "function_definition":
        out.append(node)
        return
    for ch in node.children:
        _walk(ch, out)


def count(root: str):
    """Return [(md5_of_normalized_body, n_lines, n_chars)] for every definition."""
    funcs = []
    for d, _, files in os.walk(root):
        if SKIP.search(os.path.relpath(d, root) + "/"):
            continue
        for f in files:
            ext = os.path.splitext(f)[1].lower()
            if ext not in CEXT | CPPEXT:
                continue
            src = open(os.path.join(d, f), "rb").read()
            nodes = []
            _walk((CPP if ext in CPPEXT else C).parse(src).root_node, nodes)
            for n in nodes:
                text = src[n.start_byte:n.end_byte].decode("latin-1")
                funcs.append((hashlib.md5(norm(text).encode()).hexdigest(), text.count("\n") + 1, len(text)))
    return funcs


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("src_dir", help="directory holding one checkout per game")
    ap.add_argument("games", nargs="+")
    ap.add_argument("--min-lines", type=int, default=5)
    ap.add_argument("--json", help="write per-game hash lists here")
    a = ap.parse_args(argv)

    res = {g: count(os.path.join(a.src_dir, g)) for g in a.games}
    union = set()
    for g, fs in res.items():
        keep = {h for h, l, _ in fs if l >= a.min_lines}
        union |= keep
        print(f"{g:28s} total={len(fs):6d} unique={len({h for h, _, _ in fs}):6d} unique>={a.min_lines}lines={len(keep):6d}")
    print(f"{'UNION (cross-game dedup)':28s} {len(union):6d}")
    if a.json:
        json.dump(res, open(a.json, "w"))


if __name__ == "__main__":
    main()
