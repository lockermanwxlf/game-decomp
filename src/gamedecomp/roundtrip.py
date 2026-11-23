"""Round-trip check: splice each original function back in unchanged, rebuild, compare.

If the splice tool is correct, the stripped binary must be byte-identical to the
workspace's baseline build (identical bytes => identical behavior). Functions that
fail are excluded from the test set and counted.

  python -m gamedecomp.roundtrip data/funcs/doom-gcc-O0.joined.jsonl --game chocolate-doom \
      --cc gcc --opt O0 --workers 8 --out data/roundtrip/doom-gcc-O0.jsonl

status: identical | binary_differs | compile_error | not_found
"""
from __future__ import annotations

import argparse
import json
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from gamedecomp import games
from gamedecomp.join import load
from gamedecomp.splice import Workspace


def run_shard(i: int, recs: list[dict], a) -> list[dict]:
    ws = Workspace(Path(a.work) / f"{a.tag}-{i}", games.get(a.game), a.cc, a.opt)
    baseline = ws.setup()
    out = []
    for r in recs:
        res = ws.replace(r["decl_file"], r["name"], r["decl_line"], r["source"])
        status = res.status
        if status == "built":
            status = "identical" if res.sha256 == baseline else "binary_differs"
        out.append({"name": r["name"], "decl_file": r["decl_file"], "decl_line": r["decl_line"],
                    "status": status, "log": res.log})
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("joined")
    ap.add_argument("--game", default="chocolate-doom")
    ap.add_argument("--cc", required=True)
    ap.add_argument("--opt", required=True)
    ap.add_argument("--workers", type=int, default=8)
    ap.add_argument("--work", default="data/work", help="parent dir for per-worker workspaces")
    ap.add_argument("--out", required=True)
    a = ap.parse_args(argv)
    a.tag = f"{a.game}-{a.cc}-{a.opt}"

    recs = load(a.joined)
    shards = [recs[i::a.workers] for i in range(a.workers)]
    with ProcessPoolExecutor(a.workers) as ex:
        results = [r for part in ex.map(run_shard, range(a.workers), shards, [a] * a.workers) for r in part]

    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    with open(a.out, "w") as f:
        for r in sorted(results, key=lambda r: (r["decl_file"], r["decl_line"])):
            f.write(json.dumps(r) + "\n")
    c = Counter(r["status"] for r in results)
    print(f"{a.tag}: {len(results)} functions | " + " | ".join(f"{k}: {v}" for k, v in c.most_common())
          + f" | pass rate {100 * c['identical'] / max(len(results), 1):.1f}%")


if __name__ == "__main__":
    main()
