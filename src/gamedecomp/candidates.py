"""Write candidate files for gamedecomp.score.

  ghidra    the Ghidra baseline: cleaned pseudo-C with placeholders renamed (symbols.py)
  original  control: the original source text. Must score 100% everywhere; any miss
            is a bug in the scorer, the prelude, or the oracle.

  python -m gamedecomp.candidates ghidra --joined data/funcs/doom-gcc-O0.joined.jsonl \
      --binary data/builds/chocolate-doom/gcc-O0/chocolate-doom --out runs/ghidra/doom-gcc-O0.cand.jsonl
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path

from gamedecomp.join import load
from gamedecomp.symbols import clean, rename, symtab

GHIDRA_IMAGE_BASE = 0x100000   # Ghidra's default for x86-64 PIE; offset = entry - image base


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("kind", choices=["ghidra", "original"])
    ap.add_argument("--joined", required=True)
    ap.add_argument("--binary", help="unstripped build, for symbol names (ghidra only)")
    ap.add_argument("--out", required=True)
    a = ap.parse_args(argv)
    syms = symtab(a.binary) if a.kind == "ghidra" else None
    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    with open(a.out, "w") as f:
        for r in load(a.joined):
            if a.kind == "original":
                text = r["source"]
            else:
                text, _, _ = rename(clean(r["pseudo_c"]), GHIDRA_IMAGE_BASE, syms, r["offset"], r["name"])
            f.write(json.dumps({"name": r["name"], "decl_file": r["decl_file"],
                                "decl_line": r["decl_line"], "text": text}) + "\n")


if __name__ == "__main__":
    main()
