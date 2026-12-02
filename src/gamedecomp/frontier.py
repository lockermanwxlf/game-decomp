"""H3 frontier run: Claude Opus 5.5 as tool-less Claude Code subagents (pre-registered in docs/PLAN.md).

  python -m gamedecomp.frontier prepare      sample 100 functions per (game, opt) from the v2 function
                                             sets (seed 0), write data/h3/batches/bNN.md (10 per batch)
                                             + data/h3/manifest.jsonl
  python -m gamedecomp.frontier collect      data/h3/out/bNN/I.c -> runs/frontier/<game>-gcc-<opt>.cand.jsonl
  (score each cand file with gamedecomp.score into runs/frontier/<game>-gcc-<opt>.jsonl)
  python -m gamedecomp.frontier analyze      H3 test as pre-registered -> docs/H3.md

  --model sonnet|haiku (exploratory size sweep, pre-registered 2026-12-02): same tasks, few-shot and batch text,
  only the answer paths differ: data/h3/{batches,out,manifest}-<model>, runs/frontier-<model>, docs/H3-<model>.md.
  Default --model opus = the original H3 run (unsuffixed paths).

Each batch file holds a fixed instruction, the same 3 few-shot examples (training pairs, never test code)
and 10 tasks. A task's text is exactly the v2 prompt every other v2 model got (runs/prompts-v2). The
subagent writes one answer file per task; demo/guard.py in "h3" mode allows only reading batch files,
writing answer files and the final hand-back. Scoring is the normal `gamedecomp.score` on the cand files.
"""
from __future__ import annotations

import argparse
import json
import random
import re
from pathlib import Path

import numpy as np

from gamedecomp.generate import extract_function
from gamedecomp.prompts import make_prompt
from gamedecomp.results import GAMES, rows_for

REPO = Path(__file__).resolve().parents[2]
H3 = REPO / "data/h3"
SETS = [("doom", "O0"), ("doom", "O2"), ("lanternfall", "O0"), ("lanternfall", "O2")]
MODELS = {"opus": "Claude Opus 5.5", "sonnet": "Claude Sonnet 5.5", "haiku": "Claude Haiku 5.5"}
V2_MODELS = ["9b-v2-ctx2", "game-lora-v2", "nongame-lora", "yi-game-lora-v2"]   # results.py v2 section
N, PER_BATCH, SEED = 100, 10, 0
FENCE = "~~~~"

INSTRUCTION = """# Decompilation batch {batch}

You are a decompiler. Each task below is a prompt in the LLM4Decompile-Ref format: Ghidra's pseudo-C for one
function of a stripped C program (it says "assembly code" but it is pseudo-C), preceded by a context block with
the real names, types, macros and prototypes of the things the function references. Write the original C source
of that one function, the way the original programmers wrote it: use the context's names, types and macros,
and choose readable local variable names.

Rules:
- Answer every task independently. Write ONLY the function definition (no #include, no other functions,
  no comments about your reasoning, no Markdown fences) to the file named in the task, with the Write tool.
- Do not use any other tool, and do not read any file other than this one. You get no compiler feedback.
- When all {n} files are written, finish with the one line: done {batch}: {n} files

The three examples below show the format (they come from other programs).
"""


def sample() -> list[dict]:
    rng = random.Random(SEED)
    out = []
    for game, opt in SETS:
        keys = set.intersection(*(set(rows_for(d, game, opt)) for d in V2_MODELS))
        prompts = {(r["decl_file"], r["name"]): r for r in map(json.loads, open(REPO / f"runs/prompts-v2/{game}-gcc-{opt}.jsonl"))}
        pick = rng.sample(sorted(keys), N)
        out += [{"game": game, "opt": opt, **{k: prompts[key][k] for k in ("name", "decl_file", "decl_line", "prompt")}}
                for key in pick]
    return out


def few_shot() -> list[dict]:
    rng = random.Random(SEED)
    rows = [json.loads(l) for l in open(REPO / "data/pairs-v2/train.jsonl")]
    ok = [r for r in rows if 300 <= len(r["pseudo_c"]) <= 1200 and 150 <= len(r["target_source"]) <= 900
          and len(r["context"]) <= 1200]
    return [rng.choice([r for r in ok if r["opt"] == o]) for o in ("O0", "O2", "O3")]


def paths(model: str) -> dict:
    """Per-model locations; opus keeps the original H3 paths."""
    sfx = "" if model == "opus" else f"-{model}"
    return {"batches": H3 / f"batches{sfx}", "out": H3 / f"out{sfx}", "manifest": H3 / f"manifest{sfx}.jsonl",
            "runs": f"frontier{sfx}", "doc": REPO / f"docs/H3{sfx}.md", "label": MODELS[model] + ", 3-shot"}


def prepare(a):
    P = paths(a.model)
    tasks, shots = sample(), few_shot()
    P["batches"].mkdir(parents=True, exist_ok=True)
    head = []
    for i, s in enumerate(shots, 1):
        head += [f"## Example {i}", "", FENCE, make_prompt(s["context"], s["pseudo_c"]).rstrip("\n"), FENCE, "",
                 f"Answer {i}:", "", FENCE, s["target_source"].rstrip("\n"), FENCE, ""]
    with open(P["manifest"], "w") as man:
        for b in range(len(tasks) // PER_BATCH):
            batch = f"b{b:02d}"
            chunk = tasks[b * PER_BATCH:(b + 1) * PER_BATCH]
            assert len({(t["game"], t["opt"]) for t in chunk}) == 1
            body = [INSTRUCTION.format(batch=batch, n=len(chunk))] + head + ["# Tasks", ""]
            (P["out"] / batch).mkdir(parents=True, exist_ok=True)
            for i, t in enumerate(chunk, 1):
                path = P["out"] / batch / f"{i}.c"
                body += [f"## Task {i}: write the function to {path}", "", FENCE, t["prompt"].rstrip("\n"), FENCE, ""]
                man.write(json.dumps({"batch": batch, "task": i, "file": str(path),
                                      **{k: t[k] for k in ("game", "opt", "name", "decl_file", "decl_line")}}) + "\n")
            (P["batches"] / f"{batch}.md").write_text("\n".join(body))
    print(f"{len(tasks)} tasks in {len(tasks) // PER_BATCH} batches; few-shot: "
          + ", ".join(f"{s['game']} {s['opt']} {s['func_key']}" for s in shots))


def collect(a):
    P = paths(a.model)
    out = REPO / "runs" / P["runs"]
    out.mkdir(parents=True, exist_ok=True)
    files = {}
    for m in map(json.loads, open(P["manifest"])):
        p = Path(m["file"])
        raw = p.read_text(errors="replace") if p.exists() else ""
        text = extract_function(raw, m["name"]) if raw else None
        reason = None if text else ("missing" if not raw else "no_function")
        if (m["game"], m["opt"]) not in files:
            files[m["game"], m["opt"]] = open(out / f"{m['game']}-gcc-{m['opt']}.cand.jsonl", "w")
        f = files[m["game"], m["opt"]]
        f.write(json.dumps({"name": m["name"], "decl_file": m["decl_file"], "decl_line": m["decl_line"],
                            "text": text, "reason": reason, "batch": m["batch"]}) + "\n")
    for (g, o), f in files.items():
        f.close()
        rows = [json.loads(l) for l in open(out / f"{g}-gcc-{o}.cand.jsonl")]
        print(f"{g} {o}: {sum(r['text'] is not None for r in rows)}/{len(rows)} extracted, "
              f"{sum(r['reason'] == 'missing' for r in rows)} missing")


B, METRICS = 10_000, ["asm exact", "behavior", "compiles"]
COMPARE = [("9b-v2-ctx2", "un-tuned 9B-v2"), ("game-lora-v2", "game LoRA v2")]
TABLE = [("ghidra", "Ghidra"), ("9b-v2-ctx2", "un-tuned 9B-v2 (ctx v2)"), ("game-lora-v2", "game LoRA v2")]


def outcome(row: dict, metric: str) -> float:
    if metric == "compiles":
        return float(row["compiles"])
    if metric == "asm exact":
        return float(bool(row["asm_exact"]))
    return float(row["behavior"] == "pass")


def norm(src: str) -> str:
    src = re.sub(r"/\*.*?\*/|//[^\n]*", "", src, flags=re.S)
    return re.sub(r"\s+", "", src)


def analyze(a):
    P = paths(a.model)
    table = TABLE + [("frontier", P["label"])]
    rng = np.random.default_rng(SEED)
    lines = [f"# H3: frontier model on famous vs unseen code ({MODELS[a.model]})", "",
             "Generated by `python -m gamedecomp.frontier analyze`; pre-registered in docs/PLAN.md. 100 sampled functions "
             "per test set and opt level (seed 0, v2 function sets). Behavior is over replay-covered functions "
             "(not compiling = fail).", ""]
    per_game = {}
    for game in GAMES:
        executed = set(json.load(open(REPO / GAMES[game][1])))
        diffs = {m: {d: [] for d, _ in COMPARE} for m in METRICS}
        for opt in ("O0", "O2"):
            fr = rows_for(P["runs"], game, opt)
            keys = sorted(fr)
            runs = {d: rows_for(d, game, opt) for d, _ in TABLE} | {"frontier": fr}
            src = {(r["decl_file"], r["name"]): r["source"]
                   for r in map(json.loads, open(REPO / f"data/funcs/{game}-gcc-{opt}.joined.jsonl"))}
            cand = {(r["decl_file"], r["name"]): r["text"]
                    for r in map(json.loads, open(REPO / "runs" / P["runs"] / f"{game}-gcc-{opt}.cand.jsonl"))}
            verbatim = sum(bool(cand.get(k)) and norm(cand[k]) == norm(src[k]) for k in keys)
            cov = [k for k in keys if k[1] in executed]
            lines += [f"## {GAMES[game][0]} -{opt} ({len(keys)} functions, {len(cov)} replay-covered)", "",
                      "| system | compiles | asm exact | behavior |", "|---|---|---|---|"]
            for d, label in table:
                r = runs[d]
                c = sum(r[k]["compiles"] for k in keys)
                e = sum(bool(r[k]["asm_exact"]) for k in keys)
                b = sum(r[k]["behavior"] == "pass" for k in cov)
                lines.append(f"| {label} | {c}/{len(keys)} ({100*c/len(keys):.0f}%) | {e}/{len(keys)} ({100*e/len(keys):.0f}%) "
                             f"| {b}/{len(cov)} ({100*b/max(1,len(cov)):.0f}%) |")
            lines += ["", f"Frontier outputs equal to the original source modulo whitespace and comments: "
                          f"{verbatim}/{len(keys)}.", ""]
            for m in METRICS:
                ks = cov if m == "behavior" else keys
                for d, _ in COMPARE:
                    diffs[m][d] += [outcome(fr[k], m) - outcome(runs[d][k], m) for k in ks]
        per_game[game] = {m: {d: np.array(v) for d, v in dd.items()} for m, dd in diffs.items()}
    lines += ["## H3 test (pooled -O0 + -O2)", "",
              "Lead = frontier − system, paired per function. DiD = lead(Doom) − lead(Lanternfall); 95% bootstrap CI, "
              f"functions resampled within each game ({B:,} resamples, seed {SEED}). **\\*** = CI excludes 0.", "",
              "| metric | vs | lead Doom | lead Lanternfall | DiD Doom − Lanternfall |", "|---|---|---|---|---|"]
    verdict = None
    for m in METRICS:
        for d, label in COMPARE:
            a, b = per_game["doom"][m][d], per_game["lanternfall"][m][d]
            da = a[rng.integers(0, len(a), (B, len(a)))].mean(1)
            db = b[rng.integers(0, len(b), (B, len(b)))].mean(1)
            lo, hi = np.percentile(da - db, [2.5, 97.5])
            ci = lambda x: np.percentile(x, [2.5, 97.5])
            la, lb = ci(da), ci(db)
            star = " **\\***" if lo > 0 or hi < 0 else ""
            lines.append(f"| {m} | {label} | {100*a.mean():+.1f} [{100*la[0]:+.1f}, {100*la[1]:+.1f}] "
                         f"| {100*b.mean():+.1f} [{100*lb[0]:+.1f}, {100*lb[1]:+.1f}] "
                         f"| {100*(a.mean()-b.mean()):+.1f} [{100*lo:+.1f}, {100*hi:+.1f}]{star} |")
            if m == "asm exact" and d == "9b-v2-ctx2":
                verdict = lo > 0
    lines += ["", f"**H3 (primary: asm exact vs un-tuned 9B-v2): {'supported' if verdict else 'not supported'}.**"]
    P["doc"].write_text("\n".join(lines) + "\n")
    print("\n".join(lines))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name, fn in (("prepare", prepare), ("collect", collect), ("analyze", analyze)):
        sp = sub.add_parser(name)
        sp.add_argument("--model", choices=MODELS, default="opus")
        sp.set_defaults(fn=fn)
    a = ap.parse_args(argv)
    a.fn(a)


if __name__ == "__main__":
    main()
