"""Final training set: keep deduplicated pairs that fit, split by function, subsample.

  - only pairs whose function survived dedup.py (no near-duplicate of a test
    function, one representative per within-train cluster) and that fit 4096 tokens
  - split by function: a stable hash of "<port>::<func_key>" puts ~VAL_PCT% of
    functions (all their opt levels) in `val`, used only to monitor training
  - the train split is subsampled to --n pairs, as evenly as possible across opt
    levels (levels with fewer pairs give all they have; the rest is shared out)

  python -m gamedecomp.split ioq3 yquake2 --n 15000
  -> data/pairs/train.jsonl, data/pairs/val.jsonl, data/pairs/split_stats.json
"""
from __future__ import annotations

import argparse
import hashlib
import json
import random
from collections import Counter, defaultdict
from pathlib import Path

from gamedecomp.join import load

PAIRS = Path(__file__).resolve().parents[2] / "data/pairs"
VAL_PCT = 5
OPTS = ["O0", "O1", "O2", "O3"]


def is_val(key: str) -> bool:
    return int(hashlib.sha256(key.encode()).hexdigest(), 16) % 100 < VAL_PCT


def allocate(available: dict[str, int], n: int) -> dict[str, int]:
    """Even split of n over levels, capped by availability, leftovers redistributed."""
    take = {o: 0 for o in available}
    left = n
    while left > 0:
        open_levels = [o for o in available if take[o] < available[o]]
        if not open_levels:
            break
        share = max(1, left // len(open_levels))
        for o in open_levels:
            add = min(share, available[o] - take[o], left)
            take[o] += add
            left -= add
            if left == 0:
                break
    return take


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("ports", nargs="+")
    ap.add_argument("--n", type=int, default=15000)
    ap.add_argument("--seed", type=int, default=0)
    ap.add_argument("--dir", default=str(PAIRS), help="pairs directory (data/pairs-v2 for the fixed variant)")
    ap.add_argument("--dedup", default=str(PAIRS / "dedup.json"), help="keep list from dedup.py (function keys)")
    a = ap.parse_args(argv)
    pairs = Path(a.dir)

    keep = set(json.loads(Path(a.dedup).read_text())["keep"])
    by_opt, val, dropped = defaultdict(list), [], Counter()
    for p in a.ports:
        for opt in OPTS:
            f = pairs / f"{p}-gcc-{opt}.jsonl"
            if not f.exists():
                continue
            for r in load(f):
                key = f"{p}::{r['func_key']}"
                if key not in keep:
                    dropped["dedup"] += 1
                    continue
                if not r["fits"]:
                    dropped[f"too_long_{opt}"] += 1
                    continue
                if is_val(key):
                    r["split"] = "val"
                    val.append(r)
                else:
                    r["split"] = "train"
                    by_opt[opt].append(r)

    rng = random.Random(a.seed)
    take = allocate({o: len(by_opt[o]) for o in OPTS}, a.n)
    train = []
    for o in OPTS:
        train += rng.sample(by_opt[o], take[o])
    rng.shuffle(train)

    for name, rows in (("train", train), ("val", val)):
        with open(pairs / f"{name}.jsonl", "w") as f:
            for r in rows:
                f.write(json.dumps(r) + "\n")
    stats = {
        "available_train_pairs": {o: len(by_opt[o]) for o in OPTS},
        "train_pairs_by_opt": dict(Counter(r["opt"] for r in train)),
        "train_pairs_by_game": dict(Counter(r["game"] for r in train)),
        "train_unique_functions": len({(r["game"], r["func_key"]) for r in train}),
        "val_pairs": len(val), "val_unique_functions": len({(r["game"], r["func_key"]) for r in val}),
        "dropped": dict(dropped),
        "train_tokens": sum(r["prompt_tokens"] + r["target_tokens"] for r in train),
    }
    (pairs / "split_stats.json").write_text(json.dumps(stats, indent=1))
    print(json.dumps(stats, indent=1))


if __name__ == "__main__":
    main()
