"""Near-duplicate check (design decision 3): MinHash over function source text.

Each function's source is normalized (comments dropped, tokens = identifiers,
numbers, punctuation) and shingled into 5-token windows; MinHash (128 perms)
with LSH at Jaccard >= THRESHOLD finds candidates, which are then confirmed with
the MinHash Jaccard estimate.

  train <-> test   training functions near-duplicate to any Doom src/doom or
                   Lanternfall function: dropped from training, listed
  within train     clusters of near-duplicates across ports/files: one
                   representative kept (the first by game, then func_key)

  python -m gamedecomp.dedup ioq3 yquake2   -> data/pairs/dedup.json + printed report
"""
from __future__ import annotations

import argparse
import json
import re
from collections import defaultdict
from pathlib import Path

from datasketch import MinHash, MinHashLSH

from gamedecomp.join import load

REPO = Path(__file__).resolve().parents[2]
THRESHOLD = 0.8
SHINGLE = 5
TOKEN = re.compile(r"[A-Za-z_]\w*|\d+|\S")
COMMENT = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)

TEST_SETS = {  # test game -> joined file whose `source` fields are the test functions
    "chocolate-doom": REPO / "data/funcs/doom-gcc-O0.joined.jsonl",
    "lanternfall": REPO / "data/funcs/lanternfall-gcc-O0.joined.jsonl",
}


def tokens(src: str) -> list[str]:
    return TOKEN.findall(COMMENT.sub(" ", src))


def minhash(src: str) -> MinHash:
    t = tokens(src)
    m = MinHash(num_perm=128, seed=1)
    if len(t) < SHINGLE:
        m.update(" ".join(t).encode())
    for i in range(len(t) - SHINGLE + 1):
        m.update(" ".join(t[i:i + SHINGLE]).encode())
    return m


def train_functions(port_names: list[str]) -> dict[str, str]:
    """{"<port>::<decl_file>::<name>": source}, one entry per source function (any opt)."""
    out = {}
    for p in port_names:
        for f in sorted((REPO / "data/pairs").glob(f"{p}-gcc-O*.jsonl")):
            for r in load(f):
                out.setdefault(f"{p}::{r['func_key']}", r["target_source"])
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("ports", nargs="+")
    ap.add_argument("--out", default=str(REPO / "data/pairs/dedup.json"))
    a = ap.parse_args(argv)

    train = train_functions(a.ports)
    test = {f"{g}::{r['decl_file']}::{r['name']}": r["source"]
            for g, path in TEST_SETS.items() for r in load(path)}
    hashes = {k: minhash(s) for k, s in {**train, **test}.items()}

    # train <-> test
    lsh_test = MinHashLSH(threshold=THRESHOLD, num_perm=128)
    for k in test:
        lsh_test.insert(k, hashes[k])
    overlap = {}
    for k in sorted(train):
        hits = [(t, round(hashes[k].jaccard(hashes[t]), 3)) for t in lsh_test.query(hashes[k])]
        hits = [h for h in hits if h[1] >= THRESHOLD]
        if hits:
            overlap[k] = sorted(hits, key=lambda h: -h[1])

    # within train: union-find over confirmed near-duplicate pairs
    lsh = MinHashLSH(threshold=THRESHOLD, num_perm=128)
    for k in sorted(train):
        lsh.insert(k, hashes[k])
    parent = {k: k for k in train}

    def find(x):
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    for k in sorted(train):
        for o in lsh.query(hashes[k]):
            if o != k and hashes[k].jaccard(hashes[o]) >= THRESHOLD:
                ra, rb = find(k), find(o)
                if ra != rb:
                    parent[max(ra, rb)] = min(ra, rb)
    clusters = defaultdict(list)
    for k in sorted(train):
        clusters[find(k)].append(k)
    multi = {r: m for r, m in clusters.items() if len(m) > 1}
    drop_within = sorted(k for m in multi.values() for k in m[1:])
    cross_game = sum(1 for m in multi.values() if len({x.split("::")[0] for x in m}) > 1)

    keep = sorted(k for k in train if k not in overlap and k not in set(drop_within))
    report = {
        "threshold": THRESHOLD, "shingle": SHINGLE, "num_perm": 128,
        "train_functions": len(train), "test_functions": len(test),
        "train_test_overlap": overlap,
        "within_train_clusters": len(multi), "cross_port_clusters": cross_game,
        "within_train_dropped": drop_within,
        "keep": keep,
    }
    Path(a.out).write_text(json.dumps(report, indent=1))
    print(f"train functions: {len(train)} | test functions: {len(test)}")
    print(f"train<->test near-duplicates (J>={THRESHOLD}): {len(overlap)}")
    for k, hits in list(overlap.items())[:15]:
        print(f"   {k}  ~  {hits[0][0]} ({hits[0][1]})")
    print(f"within-train clusters: {len(multi)} ({cross_game} span ports), dropped {len(drop_within)}")
    print(f"kept: {len(keep)} unique training functions -> {a.out}")


if __name__ == "__main__":
    main()
