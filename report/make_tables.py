"""Generate every results table in the report from the scored runs -> report/tables/*.tex

  cd report && uv run python make_tables.py

Conventions (same as docs/RESULTS.md and docs/STATS.md):
- Within a block, every system is scored on the same functions: the intersection of the model systems'
  function sets in each test set; "pooled" sums the four test sets (Doom/Lanternfall x gcc -O0/-O2).
- compiles and asm exact are over all functions in the block; behavior is over replay-covered functions,
  with a non-compiling candidate counted as a fail.
- Paired differences: per-function 0/1 outcomes, 95% bootstrap CI over functions (10,000 resamples, seed 0),
  functions resampled jointly across the four sets.
"""
from __future__ import annotations

import json
import re
from pathlib import Path

import numpy as np

from gamedecomp.frontier import norm
from gamedecomp.results import GAMES, rows_for

REPO = Path(__file__).resolve().parent.parent
OUT = Path(__file__).resolve().parent / "tables"
SETS = [("doom", "O0"), ("doom", "O2"), ("lanternfall", "O0"), ("lanternfall", "O2")]
EXECUTED = {g: set(json.load(open(REPO / GAMES[g][1]))) for g in GAMES}
B, SEED = 10_000, 0
METRICS = ("compiles", "exact", "behavior")


def outcome(row, m):
    return float(row["compiles"] if m == "compiles" else bool(row["asm_exact"]) if m == "exact"
                 else row["behavior"] == "pass")


def block(systems, sets=SETS, also=()):
    """{system: {metric: np.array of 0/1}} over the shared functions, concatenated over sets.
    `also`: extra systems whose function sets are intersected too (not returned)."""
    out = {d: {m: [] for m in METRICS} for d in systems}
    n = {"funcs": 0, "covered": 0}
    for g, o in sets:
        runs = {d: rows_for(d, g, o) for d in list(systems) + list(also)}
        keys = sorted(set.intersection(*(set(runs[d]) for d in runs if d != "ghidra")))
        cov = [k for k in keys if k[1] in EXECUTED[g]]
        n["funcs"] += len(keys); n["covered"] += len(cov)
        for d in systems:
            for m in METRICS:
                out[d][m] += [outcome(runs[d][k], m) for k in (cov if m == "behavior" else keys)]
    return {d: {m: np.array(v) for m, v in mm.items()} for d, mm in out.items()}, n


def ci(diff, rng):
    lo, hi = np.percentile(diff[rng.integers(0, len(diff), (B, len(diff)))].mean(1), [2.5, 97.5])
    star = "$^\\ast$" if lo > 0 or hi < 0 else ""
    return f"{100*diff.mean():+.1f} [{100*lo:+.1f}, {100*hi:+.1f}]{star}"


def pct(x):
    return f"{100*x.mean():.1f}"


def write(name, text):
    OUT.mkdir(exist_ok=True)
    (OUT / name).write_text(text)
    print(f"--- {name}\n{text}")


# ---------------------------------------------------------------- main table (pooled)
V1 = [("ghidra", "Ghidra"), ("9b-v2", "9B-v2"), ("game-lora", "9B-v2 + game LoRA")]
V2 = [("ghidra", "Ghidra"), ("9b-v2-ctx2", "9B-v2"), ("game-lora-v2", "9B-v2 + game LoRA"),
      ("nongame-lora", "9B-v2 + non-game LoRA"), ("yi-game-lora-v2", "Yi-Coder-9B + game LoRA")]
NOCTX = [("9b-v2-noctx", "9B-v2"), ("game-lora-v2-noctx", "9B-v2 + game LoRA"),
         ("nongame-lora-noctx", "9B-v2 + non-game LoRA")]


def main_table():
    lines = [r"\begin{table}[t]", r"\centering\small", r"\setlength{\tabcolsep}{4pt}",
             r"\begin{tabular}{lrrr}", r"\toprule", r"System & Compiles & Exact & Behavior \\", r"\midrule"]
    for title, systems, also in (("Context v1 (pre-registered)", V1, ()), ("Context v2 (post hoc)", V2, ()),
                                 ("Context v2 prompts, context block removed", NOCTX, [d for d, _ in V2])):
        res, n = block([d for d, _ in systems], also=also)
        lines.append(rf"\multicolumn{{4}}{{l}}{{\emph{{{title}}}, $n$={n['funcs']:,}/{n['covered']:,}}} \\")
        best = {m: max(res[d][m].mean() for d, _ in systems) for m in METRICS}
        for d, label in systems:
            cells = [(rf"\textbf{{{pct(res[d][m])}}}" if res[d][m].mean() == best[m] else pct(res[d][m])) for m in METRICS]
            lines.append(f"{label} & " + " & ".join(cells) + r" \\")
        lines.append(r"\midrule")
    lines[-1] = r"\bottomrule"
    lines += [r"\end{tabular}",
              r"\caption{Main results, pooled over the four test sets (Doom and Lanternfall at gcc -O0 and -O2). "
              r"Percent of functions whose spliced candidate compiles, whose function assembly is identical to the "
              r"original build (Exact), and, over replay-covered functions, whose gameplay replay matches the "
              r"original tick for tick (Behavior; non-compiling counts as a fail). $n$ = functions / "
              r"replay-covered functions; the bottom block is scored on the same functions as the v2 block. Bold: best in block. "
              r"Per-set numbers in Table~\ref{tab:perset}.}",
              r"\label{tab:main}", r"\end{table}", ""]
    write("main.tex", "\n".join(lines))


def paired_table():
    rng = np.random.default_rng(SEED)
    comps = [("v1", V1, "game-lora", "9b-v2", "Game LoRA $-$ 9B-v2"),
             ("v2", V2, "game-lora-v2", "9b-v2-ctx2", "Game LoRA $-$ 9B-v2"),
             ("v2", V2, "game-lora-v2", "nongame-lora", "Game LoRA $-$ non-game LoRA"),
             ("v2", V2, "nongame-lora", "9b-v2-ctx2", "Non-game LoRA $-$ 9B-v2"),
             ("v2", V2, "game-lora-v2", "yi-game-lora-v2", "Game LoRA $-$ Yi-Coder + game LoRA"),
             ("none", NOCTX, "game-lora-v2-noctx", "9b-v2-noctx", "Game LoRA $-$ 9B-v2")]
    cache = {}
    lines = [r"\begin{table*}[t]", r"\centering\small", r"\begin{tabular}{llccc}", r"\toprule",
             r"Context & Comparison & Compiles & Exact & Behavior \\", r"\midrule"]
    for ctx, systems, a, b, label in comps:
        key = ctx
        if key not in cache:
            cache[key] = block([d for d, _ in systems], also=[d for d, _ in V2])[0]
        res = cache[key]
        cells = [ci(res[a][m] - res[b][m], rng) for m in METRICS]
        lines.append(f"{ctx} & {label} & " + " & ".join(cells) + r" \\")
    lines += [r"\bottomrule", r"\end{tabular}",
              r"\caption{Paired differences in percentage points, pooled over the four test sets, with 95\% "
              r"bootstrap confidence intervals over functions (10,000 resamples). Differences are computed from unrounded "
              r"rates, so they can differ by 0.1 from subtracting the rounded values in Table~\ref{tab:main}. "
              r"$^\ast$: interval excludes 0.}",
              r"\label{tab:paired}", r"\end{table*}", ""]
    write("paired.tex", "\n".join(lines))


def perset_table():
    lines = [r"\begin{table*}[t]", r"\centering\footnotesize", r"\setlength{\tabcolsep}{3pt}",
             r"\begin{tabular}{l" + "ccc" * 4 + "}", r"\toprule",
             r" & \multicolumn{3}{c}{Doom -O0} & \multicolumn{3}{c}{Doom -O2} & \multicolumn{3}{c}{Lanternfall -O0} "
             r"& \multicolumn{3}{c}{Lanternfall -O2} \\",
             r"System" + r" & C & E & B" * 4 + r" \\", r"\midrule"]
    for title, systems in (("Context v1", V1), ("Context v2", V2 + [("rfs-lora", "9B-v2 + rejection-sampling LoRA")]),
                           ("No context", NOCTX)):
        per = [block([d for d, _ in systems], [s], also=[d for d, _ in V2] if systems is NOCTX else ())[0]
               for s in SETS]
        lines.append(rf"\multicolumn{{13}}{{l}}{{\emph{{{title}}}}} \\")
        for d, label in systems:
            lines.append(label + " & " + " & ".join(pct(p[d][m]) for p in per for m in METRICS) + r" \\")
        lines.append(r"\midrule")
    lines[-1] = r"\bottomrule"
    lines += [r"\end{tabular}", r"\caption{Per test set: C = compiles, E = exact assembly match, "
              r"B = behavior pass (\%). Same function sets and definitions as Table~\ref{tab:main}.}",
              r"\label{tab:perset}", r"\end{table*}", ""]
    write("perset.tex", "\n".join(lines))


# ---------------------------------------------------------------- frontier (H3)
FRONTIER = [("9b-v2-ctx2", "9B-v2"), ("game-lora-v2", "9B-v2 + game LoRA"), ("frontier-haiku", "Claude Haiku 5.5"),
            ("frontier-sonnet", "Claude Sonnet 5.5"), ("frontier", "Claude Opus 5.5")]
CAND_DIR = {"frontier": "frontier", "frontier-haiku": "frontier-haiku", "frontier-sonnet": "frontier-sonnet",
            "9b-v2-ctx2": "9b-v2-ctx2", "game-lora-v2": "game-lora-v2"}


def frontier_table():
    rng = np.random.default_rng(SEED)
    res = {}
    comment_recall = {}
    for d, _ in FRONTIER:
        res[d] = {}
        for g in ("doom", "lanternfall"):
            c = e = n = bp = bc = verb = 0
            for o in ("O0", "O2"):
                keys = set(rows_for("frontier", g, o))
                r = rows_for(d, g, o)
                src = {(x["decl_file"], x["name"]): x["source"]
                       for x in map(json.loads, open(REPO / f"data/funcs/{g}-gcc-{o}.joined.jsonl"))}
                cand = {(x["decl_file"], x["name"]): x["text"]
                        for x in map(json.loads, open(REPO / f"runs/{CAND_DIR[d]}/{g}-gcc-{o}.cand.jsonl"))}
                for k in keys:
                    n += 1; c += r[k]["compiles"]; e += bool(r[k]["asm_exact"])
                    t = cand.get(k) or ""
                    verb += bool(t) and norm(t) == norm(src[k])
                    if k[1] in EXECUTED[g]:
                        bc += 1; bp += r[k]["behavior"] == "pass"
                    if d == "frontier":
                        cs = [x for x in re.findall(r"/\*.*?\*/|//[^\n]*", src[k], re.S) if len(x) > 8]
                        tot = comment_recall.setdefault(g, [0, 0])
                        tot[0] += bool(cs); tot[1] += bool(cs) and any(x in t for x in cs)
            res[d][g] = (100 * c / n, 100 * e / n, 100 * bp / bc, 100 * verb / n)
    # DiD on asm exact vs un-tuned 9B-v2, per frontier model (same computation as gamedecomp.frontier analyze)
    did = {}
    for d in ("frontier-haiku", "frontier-sonnet", "frontier"):
        lead = {}
        for g in ("doom", "lanternfall"):
            diffs = []
            for o in ("O0", "O2"):
                keys = sorted(rows_for("frontier", g, o))
                a, b = rows_for(d, g, o), rows_for("9b-v2-ctx2", g, o)
                diffs += [outcome(a[k], "exact") - outcome(b[k], "exact") for k in keys]
            lead[g] = np.array(diffs)
        rng = np.random.default_rng(SEED)
        x, y = lead["doom"], lead["lanternfall"]
        dx = x[rng.integers(0, len(x), (B, len(x)))].mean(1)
        dy = y[rng.integers(0, len(y), (B, len(y)))].mean(1)
        lo, hi = np.percentile(dx - dy, [2.5, 97.5])
        did[d] = f"{100*(x.mean()-y.mean()):+.1f} [{100*lo:+.1f}, {100*hi:+.1f}]"
    lines = [r"\begin{table*}[t]", r"\centering\small", r"\begin{tabular}{lcccccccc}", r"\toprule",
             r" & \multicolumn{4}{c}{Doom (famous)} & \multicolumn{4}{c}{Lanternfall (unseen)} \\",
             r"\cmidrule(lr){2-5}\cmidrule(lr){6-9}",
             r"System & Comp. & Exact & Behav. & Verbatim & Comp. & Exact & Behav. & Verbatim \\", r"\midrule"]
    for d, label in FRONTIER:
        lines.append(label + " & " + " & ".join(f"{v:.0f}" for g in ("doom", "lanternfall") for v in res[d][g]) + r" \\")
    lines += [r"\bottomrule", r"\end{tabular}",
              r"\caption{Frontier comparison (H3) on 200 sampled functions per game (100 each at -O0 and -O2, "
              r"seed 0), the same functions and v2 prompts for every system; Claude models get 3 training-set "
              r"examples and no compiler or other tools. Behavior is over the 96 (Doom) and 199 (Lanternfall) replay-covered "
              r"functions. Verbatim: output equal to the original source up to whitespace and comments (\%).}",
              r"\label{tab:frontier}", r"\end{table*}", ""]
    write("frontier.tex", "\n".join(lines))
    write("frontier_numbers.tex", "\n".join(
        [f"% DiD on exact vs un-tuned 9B-v2 (Doom lead - Lanternfall lead), 95% CI:"] +
        [f"% {d}: {v}" for d, v in did.items()] +
        [f"% Opus: functions with an original comment (>8 chars) / reproduced one verbatim: {comment_recall}", ""]))


# ---------------------------------------------------------------- negative results
def negative_table():
    systems = [("9b-v2-ctx2", "9B-v2"), ("retry-9b-v2-ctx2", "\\quad + retries (greedy)"),
               ("retry-s08-9b-v2-ctx2", "\\quad + retries (sampled)"),
               ("game-lora-v2", "9B-v2 + game LoRA"), ("retry-game-lora-v2", "\\quad + retries (greedy)"),
               ("retry-s08-game-lora-v2", "\\quad + retries (sampled)"),
               ("rfs-lora", "9B-v2 + rej.-sampling LoRA")]
    res, n = block([d for d, _ in systems])
    lines = [r"\begin{table}[t]", r"\centering\small", r"\setlength{\tabcolsep}{4pt}",
             r"\begin{tabular}{lrrr}", r"\toprule", r"System & Compiles & Exact & Behavior \\", r"\midrule"]
    for d, label in systems:
        lines.append(f"{label} & " + " & ".join(pct(res[d][m]) for m in METRICS) + r" \\")
    lines += [r"\bottomrule", r"\end{tabular}",
              rf"\caption{{Compile-feedback retries (up to two extra attempts per non-compiling function) and "
              rf"the rejection-sampling LoRA, pooled over the four test sets ({n['funcs']:,} functions; "
              rf"context v2).}}", r"\label{tab:negative}", r"\end{table}", ""]
    write("negative.tex", "\n".join(lines))
    rng = np.random.default_rng(SEED)
    write("negative_numbers.tex", "\n".join([
        "% pooled paired CIs",
        f"% retry gain 9B-v2 greedy: " + " | ".join(ci(res['retry-9b-v2-ctx2'][m] - res['9b-v2-ctx2'][m], rng) for m in METRICS),
        f"% retry gain LoRA greedy: " + " | ".join(ci(res['retry-game-lora-v2'][m] - res['game-lora-v2'][m], rng) for m in METRICS),
        f"% rfs - game LoRA: " + " | ".join(ci(res['rfs-lora'][m] - res['game-lora-v2'][m], rng) for m in METRICS), ""]))


if __name__ == "__main__":
    main_table()
    paired_table()
    perset_table()
    frontier_table()
    negative_table()
