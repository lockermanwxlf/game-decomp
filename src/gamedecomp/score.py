"""Splice-and-score candidates for the test functions (design decision 5).

Input: candidates JSONL, one {name, decl_file, decl_line, text} per function
(text = a full C function definition from Ghidra or a model). For each one:
  1. splice harness/ghidra_prelude.h + text in place of the original, rebuild
     -> compiles, error_kind (first compiler/linker error, bucketed)
  2. normalized disassembly of the function vs. the reference build
     -> asm_sim (instruction edit similarity), asm_exact
  3. if the game's replays execute this function (gcov list): replay them and
     compare the hash streams to the reference build (games.py: Doom demos or
     Lanternfall scenarios)
     -> behavior: pass | fail | not_covered
Only functions present in the candidates file are scored (length-dropped ones are
absent); a candidate with text=null is a failure with error_kind = its `reason`.

  python -m gamedecomp.score CANDIDATES --joined data/funcs/doom-gcc-O0.joined.jsonl \
      --game chocolate-doom --cc gcc --opt O0 --out runs/ghidra/doom-gcc-O0.jsonl
"""
from __future__ import annotations

import argparse
import json
import re
import statistics
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from gamedecomp import asm, demo_oracle, games
from gamedecomp.join import load
from gamedecomp.splice import Workspace

REPO = Path(__file__).resolve().parents[2]
PRELUDE = (REPO / "harness" / "ghidra_prelude.h").read_text()

ERROR_KINDS = [  # (bucket, regex on the first error line); first match wins
    ("conflicting_types", r"conflicting types|redefinition of|previous (definition|declaration)"),
    ("undeclared", r"undeclared|implicit declaration|unknown type name"),
    ("bad_member", r"has no member named|is a pointer; did you mean|pointer to pointer; did you mean"),
    # gcc >= 14 makes int<->pointer conversions and incompatible pointer types errors by default
    ("type_mismatch", r"incompatible|invalid (operands|type argument|use)|subscripted value|"
                      r"request for member|not a structure|dereferencing|lvalue|cannot convert|"
                      r"makes (pointer|integer) from|array type"),
    ("arity", r"too (many|few) arguments"),
    ("syntax", r"expected|stray|unterminated|missing terminating"),
    ("link", r"undefined reference|multiple definition|ld returned"),
]


def classify(log: str) -> tuple[str, str]:
    first = next((l for l in log.splitlines() if "error" in l), log.strip().splitlines()[-1] if log.strip() else "")
    for kind, pat in ERROR_KINDS:
        if re.search(pat, first):
            return kind, first.strip()
    return "other", first.strip()


def score_shard(i: int, jobs: list[dict], a) -> list[dict]:
    ws = Workspace(Path(a.work) / f"{a.tag}-{i}", games.get(a.game), a.cc, a.opt)
    ws.setup()
    probe = ws.root / "candidate.bin"
    out = []
    for job in jobs:
        try:
            out.append(score_one(ws, probe, job, a))
        except Exception as e:          # one bad candidate must not lose the whole run
            out.append({"name": job["rec"]["name"], "decl_file": job["rec"]["decl_file"], "compiles": False,
                        "error_kind": "scorer_error", "error": f"{type(e).__name__}: {e}"[:500],
                        "asm_sim": None, "asm_exact": None, "behavior": None, "divergence": None})
    return out


def score_one(ws, probe, job, a) -> dict:
    """Score one candidate. The workspace file is always restored by replace()."""
    r, text = job["rec"], job["text"]
    row = {"name": r["name"], "decl_file": r["decl_file"], "compiles": False, "error_kind": None,
           "error": None, "asm_sim": None, "asm_exact": None, "behavior": None, "divergence": None}
    if text is None:
        row.update(error_kind=job["reason"] or "missing")
        return row
    res = ws.replace(r["decl_file"], r["name"], r["decl_line"], text, keep_binary=probe, prefix=PRELUDE)
    if res.status != "built":
        row["error_kind"], row["error"] = ("not_found", None) if res.status == "not_found" else classify(res.log)
        return row
    row["compiles"] = True
    got = asm.function_asm(str(probe), r["name"])
    ref = job["ref_asm"]
    if got is not None and ref is not None:
        row["asm_sim"], row["asm_exact"] = asm.similarity(ref, got), ref == got
    if r["name"] in a.executed:
        runs = ws.game.run_all(probe)
        divs = {d: demo_oracle.first_divergence(a.ref_streams[d], runs[d]) for d in ws.game.oracle_runs}
        bad = {d: v for d, v in divs.items() if v or not runs[d].ok}
        row["behavior"] = "fail" if bad else "pass"
        row["divergence"] = bad or None
    else:
        row["behavior"] = "not_covered"
    return row


def summarize(rows: list[dict], tag: str) -> str:
    n = len(rows)
    comp = [r for r in rows if r["compiles"]]
    sims = [r["asm_sim"] for r in rows if r["asm_sim"] is not None]
    cov = [r for r in rows if r["behavior"] in ("pass", "fail")]
    beh = Counter(r["behavior"] for r in rows)
    errs = Counter(r["error_kind"] for r in rows if not r["compiles"])
    pct = lambda x, d: f"{100 * x / d:.1f}%" if d else "n/a"
    return "\n".join([
        f"{tag}: {n} functions",
        f"  compiles:        {len(comp)}/{n} ({pct(len(comp), n)})",
        f"  asm exact:       {sum(bool(r['asm_exact']) for r in rows)}/{n} ({pct(sum(bool(r['asm_exact']) for r in rows), n)})",
        f"  asm similarity:  mean over compiled {statistics.mean(sims):.3f}, over all (0 if not compiled) "
        f"{sum(sims) / n:.3f}" if sims else "  asm similarity:  n/a",
        f"  behavior:        pass {beh['pass']} / fail {beh['fail']} / not covered {beh['not_covered']} "
        f"| pass among demo-covered compiled: {pct(beh['pass'], len(cov))}",
        f"  compile errors:  " + ", ".join(f"{k} {v}" for k, v in errs.most_common()),
    ])


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("candidates")
    ap.add_argument("--joined", required=True)
    ap.add_argument("--game", default="chocolate-doom")
    ap.add_argument("--cc", required=True)
    ap.add_argument("--opt", required=True)
    ap.add_argument("--executed", help="gcov list of replay-executed functions (default: the game's)")
    ap.add_argument("--workers", type=int, default=8)
    ap.add_argument("--work", default="data/work")
    ap.add_argument("--out", required=True)
    a = ap.parse_args(argv)
    game = games.get(a.game)
    a.tag = f"{game.name}-{a.cc}-{a.opt}"
    a.executed = set(json.load(open(a.executed or game.executed)))

    ref_bin = f"data/builds/{game.name}/{a.cc}-{a.opt}/{game.binary}"
    a.ref_streams = game.run_all(Path(ref_bin))
    assert all(r.ok for r in a.ref_streams.values()), "reference demo run failed"

    cands = {(c["decl_file"], c["name"]): c for c in load(a.candidates)}
    jobs = [{"rec": r, "text": c["text"], "reason": c.get("reason"), "ref_asm": asm.function_asm(ref_bin, r["name"])}
            for r in load(a.joined) if (c := cands.get((r["decl_file"], r["name"]))) is not None]
    shards = [jobs[i::a.workers] for i in range(a.workers)]
    with ProcessPoolExecutor(a.workers) as ex:
        rows = [x for part in ex.map(score_shard, range(a.workers), shards, [a] * a.workers) for x in part]
    rows.sort(key=lambda r: (r["decl_file"], r["name"]))

    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    with open(a.out, "w") as f:
        for r in rows:
            f.write(json.dumps(r) + "\n")
    s = summarize(rows, f"{Path(a.candidates).stem} @ {a.tag}")
    Path(a.out).with_suffix(".summary.txt").write_text(s + "\n")
    print(s)


if __name__ == "__main__":
    main()
