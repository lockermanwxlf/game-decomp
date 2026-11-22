"""Join DWARF function records to Ghidra's decompiled functions on offset.

A DWARF record can have several out-of-line ranges (GCC .constprop/.isra/.part
clones of the same source function). It counts as matched if any range start
equals a Ghidra function offset; the joined record uses the first such range.

Usage:
  python -m gamedecomp.join DWARF.jsonl GHIDRA.jsonl --scope src/doom/ --out joined.jsonl
"""
from __future__ import annotations

import argparse
import json
from collections import Counter


def load(path):
    with open(path) as f:
        return [json.loads(line) for line in f]


def join(dwarf: list[dict], ghidra: list[dict], scope: str = ""):
    by_off = {g["offset"]: g for g in ghidra}
    joined, unmatched = [], []
    for d in dwarf:
        if d["status"] != "out_of_line" or not d["decl_file"].startswith(scope):
            continue
        hit = next((by_off[s] for s, _ in d["ranges"] if s in by_off), None)
        if hit is None:
            unmatched.append(d)
            continue
        joined.append({**d, "offset": hit["offset"], "ghidra_name": hit["name"],
                       "pseudo_c": hit["c"], "ghidra_error": hit["error"]})
    return joined, unmatched


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("dwarf")
    ap.add_argument("ghidra")
    ap.add_argument("--scope", default="", help="keep functions whose decl_file starts with this")
    ap.add_argument("--out")
    a = ap.parse_args(argv)

    dwarf, ghidra = load(a.dwarf), load(a.ghidra)
    joined, unmatched = join(dwarf, ghidra, a.scope)
    n = len(joined) + len(unmatched)
    failed = sum(j["pseudo_c"] is None for j in joined)
    print(f"out_of_line in scope: {n} | matched: {len(joined)} ({100 * len(joined) / max(n, 1):.1f}%) "
          f"| decompile failed among matched: {failed} | ghidra functions total: {len(ghidra)}")
    for d in unmatched:
        print(f"  unmatched: {d['decl_file']}:{d['decl_line']} {d['name']} ranges={d['ranges']}")
    if a.out:
        with open(a.out, "w") as f:
            for j in joined:
                f.write(json.dumps(j) + "\n")


if __name__ == "__main__":
    main()
