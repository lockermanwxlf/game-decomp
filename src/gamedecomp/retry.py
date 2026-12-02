"""Compile-feedback retries (decision 7's optional setting; pre-registered 2026-12-02 in docs/PLAN.md).

Starting point: a model's scored one-attempt run (runs/<model>/<game>-gcc-<opt>.jsonl, context v2 prompts).
Every function whose candidate does not compile gets up to ROUNDS more greedy attempts. Attempt k+1's prompt is
the original prompt, the model's previous (failed) function, the first compiler error and the question again:

  <original Ref prompt, ends with "# What is the source code?\\n">
  <previous function text>
  # This source code does not compile:
  # error: 'foo' undeclared (first use in this function)
  # What is the source code?

Only the latest failed attempt is shown (not the whole history). The error is the scorer's first error line with
the workspace path/line/column stripped; a missing function gets "error: no definition of <name> in the output".
The prompt must leave room for a completion as long as the original fit rule allowed (target tokens + EOS);
otherwise the function keeps its failed candidate ("no_room"). Each round's new candidates are scored by the
normal splice-and-rebuild scorer; functions that compile stop, the rest go to the next round.

  (vLLM server with the base model and the LoRA, see run_retries.sh in PLAN)
  python -m gamedecomp.retry run --base 9b-v2-ctx2 --model models/llm4decompile-9b-v2
  python -m gamedecomp.retry run --base game-lora-v2 --model game2
  python -m gamedecomp.retry analyze          -> docs/RETRY.md

Exploratory variant (added after seeing that greedy retries mostly repeat the failed attempt; pre-registered
before running it): --temperature 0.8 samples each retry (top_p 0.95, per-request seed from the function key and
round) -> runs/retry-s08-<base>, `analyze --temperature 0.8` -> docs/RETRY-sampled.md.

Output: runs/retry-<base>/<game>-gcc-<opt>.{jsonl,cand.jsonl} = the final state after all rounds (same format as
any scored run, so results/stats code reads it), plus rounds/rK.* for each round.
"""
from __future__ import annotations

import argparse
import json
import re
import zlib
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

from gamedecomp.generate import complete, extract_function
from gamedecomp.prompts import MAX_TOKENS, TOKENIZER
from gamedecomp.results import GAMES, rows_for

REPO = Path(__file__).resolve().parents[2]
SETS = [("doom", "O0"), ("doom", "O2"), ("lanternfall", "O0"), ("lanternfall", "O2")]
GAME_ARG = {"doom": "chocolate-doom", "lanternfall": "lanternfall"}
ROUNDS = 2
FEEDBACK = "\n# This source code does not compile:\n# {error}\n# What is the source code?\n"
MAX_PREV_CHARS = 6000                          # a runaway previous completion is cut, not shown whole


def clean_error(row: dict) -> str:
    """'/.../work/x/src/doom/am_map.c:558:6: error: msg' -> 'error: msg' (no path, no line numbers)."""
    err = row.get("error")
    if err and err.startswith("ninja:"):                         # no compiler line was captured
        err = None
    if not err:
        return f"error: no definition of {row['name']} in the output" if row.get("error_kind") in (
            "no_function", "missing") else f"error: {row.get('error_kind') or 'build failed'}"
    err = re.sub(r"^\S*?:\d+(:\d+)?:\s*", "", err.strip())     # compiler 'file:line:col: '
    err = re.sub(r"^\S*?\(\.text[^)]*\):\s*", "", err)          # linker 'file.o:(.text+0x..): '
    return err[:300]


def feedback_prompt(prompt: str, prev: str, error: str) -> str:
    return prompt + prev.strip()[:MAX_PREV_CHARS] + FEEDBACK.format(error=error)


def score(cand: Path, game: str, opt: str, out: Path) -> list[dict]:
    subprocess.run([sys.executable, "-m", "gamedecomp.score", str(cand),
                    "--joined", f"data/funcs/{game}-gcc-{opt}.joined.jsonl", "--game", GAME_ARG[game],
                    "--cc", "gcc", "--opt", opt, "--out", str(out)], cwd=REPO, check=True,
                   stdout=subprocess.DEVNULL)
    return [json.loads(l) for l in open(out)]


def variant(temperature: float) -> str:
    return "retry" if temperature == 0 else f"retry-s{round(10 * temperature):02d}"


def sample_seed(k: tuple, rnd: int) -> int:
    return zlib.crc32(f"{k[0]}::{k[1]}::{rnd}".encode())


def run_set(a, tok, game: str, opt: str):
    key = lambda r: (r["decl_file"], r["name"])
    out = REPO / "runs" / f"{variant(a.temperature)}-{a.base}"
    (out / "rounds").mkdir(parents=True, exist_ok=True)
    tag = f"{game}-gcc-{opt}"
    prompts = {key(r): r for r in map(json.loads, open(REPO / f"runs/prompts-v2/{tag}.jsonl"))}
    raw = {key(r): r["completion"] for r in map(json.loads, open(REPO / f"runs/{a.base}/{tag}.raw.jsonl"))}
    cand = {key(r): r for r in map(json.loads, open(REPO / f"runs/{a.base}/{tag}.cand.jsonl"))}
    scored = {key(r): r for r in map(json.loads, open(REPO / f"runs/{a.base}/{tag}.jsonl"))}
    for r in scored.values():
        r["attempts"] = 1
    prev = {k: (cand[k]["text"] or raw[k]) for k in scored}
    for rnd in range(1, ROUNDS + 1):
        todo = [k for k, r in scored.items() if not r["compiles"] and r.get("retry") != "no_room"]
        jobs = []
        for k in todo:
            p = feedback_prompt(prompts[k]["prompt"], prev[k], clean_error(scored[k]))
            n = len(tok(p).input_ids)
            if n + prompts[k]["target_tokens"] > MAX_TOKENS:
                scored[k]["retry"] = "no_room"
                continue
            jobs.append((k, p, MAX_TOKENS - n, sample_seed(k, rnd)))
        print(f"{tag} round {rnd}: {len(todo)} failing, {len(jobs)} retried, {len(todo) - len(jobs)} no room",
              flush=True)
        if not jobs:
            break
        with ThreadPoolExecutor(a.concurrency) as ex:
            if a.temperature == 0:
                res = list(ex.map(lambda j: complete(a.url, a.model, j[1], j[2]), jobs))
            else:
                res = list(ex.map(lambda j: complete(a.url, a.model, j[1], j[2], temperature=a.temperature,
                                                     top_p=0.95, seed=j[3]), jobs))
        rc = out / "rounds" / f"{tag}.r{rnd}.cand.jsonl"
        with open(rc, "w") as f:
            for (k, p, _, _), r in zip(jobs, res):
                text = extract_function(r["completion"], k[1])
                cand[k] = {"name": k[1], "decl_file": k[0], "decl_line": prompts[k]["decl_line"], "text": text,
                           "reason": None if text else "no_function", "finish_reason": r["finish_reason"]}
                prev[k] = text or r["completion"]
                f.write(json.dumps({**cand[k], "prompt": p, "completion": r["completion"]}) + "\n")
        new = score(rc, game, opt, out / "rounds" / f"{tag}.r{rnd}.jsonl")
        for r in new:
            scored[key(r)] = {**r, "attempts": rnd + 1}
        print(f"  -> {sum(r['compiles'] for r in new)}/{len(new)} now compile", flush=True)
    with open(out / f"{tag}.jsonl", "w") as f:
        for k in sorted(scored):
            f.write(json.dumps(scored[k]) + "\n")
    with open(out / f"{tag}.cand.jsonl", "w") as f:
        for k in sorted(cand):
            f.write(json.dumps(cand[k]) + "\n")


def run(a):
    from transformers import AutoTokenizer
    tok = AutoTokenizer.from_pretrained(str(REPO / TOKENIZER))
    for game, opt in SETS:
        run_set(a, tok, game, opt)


B, SEED = 10_000, 0
METRICS = ["compiles", "asm exact", "behavior"]
MODELS = [("9b-v2-ctx2", "un-tuned 9B-v2"), ("game-lora-v2", "game LoRA v2")]


def outcome(row: dict, m: str) -> float:
    return float(row["compiles"] if m == "compiles" else bool(row["asm_exact"]) if m == "asm exact"
                 else row["behavior"] == "pass")


def ci(d: np.ndarray, rng) -> str:
    lo, hi = np.percentile(d[rng.integers(0, len(d), (B, len(d)))].mean(1), [2.5, 97.5])
    star = " **\\***" if lo > 0 or hi < 0 else ""
    return f"{100*d.mean():+.1f} [{100*lo:+.1f}, {100*hi:+.1f}]{star}"


def analyze(a):
    rng = np.random.default_rng(SEED)
    v = variant(a.temperature)
    L = ["# Compile-feedback retries" + ("" if a.temperature == 0 else
                                         f" (exploratory: sampled retries, T={a.temperature}, top_p 0.95)"), "",
         "Generated by `python -m gamedecomp.retry analyze`; pre-registered in docs/PLAN.md (2026-12-02). Up to "
         f"{ROUNDS} extra greedy attempts per non-compiling function, each shown its previous attempt and first "
         "compiler error. Same functions for both models (the v2 sets). Behavior = pass / replay-covered functions "
         "(not compiling = fail). Differences are paired per function; 95% bootstrap CI, 10,000 resamples, seed 0; "
         "**\\*** = CI excludes 0.", ""]
    pooled = {(d, m, w): [] for d, _ in MODELS for m in METRICS for w in ("gain", "gap0", "gap1")}
    for game, opt in SETS:
        executed = set(json.load(open(REPO / GAMES[game][1])))
        r0 = {d: rows_for(d, game, opt) for d, _ in MODELS}
        r1 = {d: rows_for(f"{v}-{d}", game, opt) for d, _ in MODELS}
        keys = sorted(set.intersection(*(set(r) for r in r0.values())))
        cov = [k for k in keys if k[1] in executed]
        L += [f"## {GAMES[game][0]} -{opt} ({len(keys)} functions, {len(cov)} replay-covered)", "",
              "| model | attempts | compiles | asm exact | behavior | retried / no room |", "|---|---|---|---|---|---|"]
        for d, label in MODELS:
            for att, rr in (("1", r0[d]), (f"≤{ROUNDS + 1}", r1[d])):
                c = sum(rr[k]["compiles"] for k in keys)
                e = sum(bool(rr[k]["asm_exact"]) for k in keys)
                b = sum(rr[k]["behavior"] == "pass" for k in cov)
                extra = ""
                if att != "1":
                    retried = sum(rr[k]["attempts"] > 1 for k in keys)
                    extra = f"{retried} / {sum(rr[k].get('retry') == 'no_room' for k in keys)}"
                L.append(f"| {label} | {att} | {100*c/len(keys):.1f}% | {100*e/len(keys):.1f}% | "
                         f"{100*b/len(cov):.1f}% | {extra} |")
        L += ["", "| metric | retry gain, un-tuned | retry gain, game LoRA | LoRA − un-tuned, 1 attempt "
              f"| LoRA − un-tuned, ≤{ROUNDS + 1} attempts |", "|---|---|---|---|---|"]
        for m in METRICS:
            ks = cov if m == "behavior" else keys
            o = {(d, w): np.array([outcome(rr[k], m) for k in ks]) for d, _ in MODELS
                 for w, rr in (("0", r0[d]), ("1", r1[d]))}
            gain = {d: o[d, "1"] - o[d, "0"] for d, _ in MODELS}
            gap0 = o["game-lora-v2", "0"] - o["9b-v2-ctx2", "0"]
            gap1 = o["game-lora-v2", "1"] - o["9b-v2-ctx2", "1"]
            for d, _ in MODELS:
                pooled[d, m, "gain"].append(gain[d])
            pooled["game-lora-v2", m, "gap0"].append(gap0)
            pooled["game-lora-v2", m, "gap1"].append(gap1)
            L.append(f"| {m} | {ci(gain['9b-v2-ctx2'], rng)} | {ci(gain['game-lora-v2'], rng)} | "
                     f"{ci(gap0, rng)} | {ci(gap1, rng)} |")
        L.append("")
    L += ["## Pooled over the four sets (functions resampled together)", "",
          "| metric | retry gain, un-tuned | retry gain, game LoRA | LoRA − un-tuned, 1 attempt "
          f"| LoRA − un-tuned, ≤{ROUNDS + 1} attempts |", "|---|---|---|---|---|"]
    for m in METRICS:
        cat = lambda d, w: np.concatenate(pooled[d, m, w])
        L.append(f"| {m} | {ci(cat('9b-v2-ctx2', 'gain'), rng)} | {ci(cat('game-lora-v2', 'gain'), rng)} | "
                 f"{ci(cat('game-lora-v2', 'gap0'), rng)} | {ci(cat('game-lora-v2', 'gap1'), rng)} |")
    (REPO / ("docs/RETRY.md" if a.temperature == 0 else "docs/RETRY-sampled.md")).write_text("\n".join(L) + "\n")
    print("\n".join(L))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run")
    r.add_argument("--base", required=True, help="runs/<base>: the scored one-attempt run")
    r.add_argument("--model", required=True, help="model name as served by vLLM")
    r.add_argument("--url", default="http://localhost:8000")
    r.add_argument("--concurrency", type=int, default=32)
    r.add_argument("--temperature", type=float, default=0.0, help="0 = greedy (pre-registered run)")
    r.set_defaults(fn=run)
    an = sub.add_parser("analyze")
    an.add_argument("--temperature", type=float, default=0.0)
    an.set_defaults(fn=analyze)
    a = ap.parse_args(argv)
    a.fn(a)


if __name__ == "__main__":
    main()
