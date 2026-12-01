"""Report/slide figures -> docs/figures/*.pdf (report) and *.png (slides).

  fig1_main      compiles / asm exact / behavior per system and test set, 95% bootstrap CI whiskers
  fig2_opt       -O0 -> -O2 change per system (H2)
  fig3_errors    why outputs fail to compile, Doom -O0: v1 vs v2 (the post-hoc diagnosis)

Rates and function sets match docs/RESULTS.md (fixed-variant section for fig1/fig2).
Colors: fixed categorical order from the dataviz reference palette; Ghidra is neutral gray.

  python -m gamedecomp.figures
"""
from __future__ import annotations

import json

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

from gamedecomp.results import GAMES, OPTS, REPO, rows_for
from gamedecomp.stats import SECTIONS, outcomes

OUT = REPO / "docs/figures"
INK, INK2, GRID, SURFACE = "#0b0b0b", "#52514e", "#e4e3df", "#fcfcfb"
SERIES = ["#2a78d6", "#eb6834", "#1baf7a", "#eda100"]          # categorical slots 1-4, fixed order
SYSTEMS = [("Ghidra", "ghidra", "#a3a29c"), ("9B-v2", "9b-v2-ctx2", SERIES[0]),
           ("9B-v2 + game LoRA", "game-lora-v2", SERIES[1]), ("9B-v2 + non-game LoRA", "nongame-lora", SERIES[2]),
           ("Yi-Coder + game LoRA", "yi-game-lora-v2", SERIES[3])]
METRICS = ["compiles", "asm exact", "behavior"]
METRIC_TITLE = {"compiles": "Compiles", "asm exact": "Assembly exact match", "behavior": "Behavior pass (replay)"}

plt.rcParams.update({"font.family": "sans-serif", "font.size": 8, "axes.edgecolor": GRID, "axes.labelcolor": INK2,
                     "xtick.color": INK2, "ytick.color": INK2, "text.color": INK, "axes.titlesize": 9,
                     "axes.titleweight": "bold", "figure.facecolor": "white", "axes.facecolor": "white",
                     "svg.fonttype": "none", "pdf.fonttype": 42})


def rate_ci(x: np.ndarray, rng, b: int = 10_000):
    m = x[rng.integers(0, len(x), size=(b, len(x)))].mean(1)
    return 100 * x.mean(), *np.percentile(100 * m, [2.5, 97.5])


def v2_cells():
    """{(game, opt): (runs, keys)} for the fixed-variant section."""
    cells = {}
    for g in GAMES:
        for o in OPTS:
            runs = {d: rows_for(d, g, o) for _, d, _ in SYSTEMS}
            keys = sorted(set.intersection(*(set(runs[d]) for d in SECTIONS["v2"])))
            cells[g, o] = runs, keys
    return cells


def style(ax):
    ax.spines[["top", "right", "left"]].set_visible(False)
    ax.yaxis.grid(True, color=GRID, lw=0.6)
    ax.set_axisbelow(True)
    ax.tick_params(length=0)


def save(fig, name):
    OUT.mkdir(parents=True, exist_ok=True)
    fig.savefig(OUT / f"{name}.pdf", bbox_inches="tight")
    fig.savefig(OUT / f"{name}.png", dpi=220, bbox_inches="tight")
    plt.close(fig)


def fig1(cells, executed, rng):
    sets = [(g, o) for g in GAMES for o in OPTS]
    fig, axes = plt.subplots(1, 3, figsize=(7.0, 2.4), sharey=True)
    w = 0.16
    for ax, m in zip(axes, METRICS):
        for i, (label, d, color) in enumerate(SYSTEMS):
            vals = [rate_ci(outcomes(cells[s][0][d], cells[s][1], m, executed[s[0]]), rng) for s in sets]
            x = np.arange(len(sets)) + (i - 2) * w
            mid = np.array([v[0] for v in vals])
            err = np.array([[v[0] - v[1], v[2] - v[0]] for v in vals]).T
            ax.bar(x, mid, w * 0.88, color=color, label=label, zorder=2)
            ax.errorbar(x, mid, yerr=err, fmt="none", ecolor=INK2, elinewidth=0.7, capsize=0, zorder=3)
        ax.set_xticks(range(len(sets)), [f"-{o}" for g, o in sets])
        for j, g in enumerate(GAMES):                      # game name under each -O0/-O2 pair
            ax.text(2 * j + 0.5, -0.12, GAMES[g][0], transform=ax.get_xaxis_transform(), ha="center",
                    va="top", color=INK2)
        ax.set_title(METRIC_TITLE[m], loc="left")
        ax.set_ylim(0, 100)
        style(ax)
    axes[0].set_ylabel("% of functions")
    axes[0].legend(ncols=5, loc="lower left", bbox_to_anchor=(0, 1.12), frameon=False, fontsize=7.5,
                   handlelength=1, columnspacing=1.2)
    save(fig, "fig1_main")


def fig2(cells, executed):
    fig, axes = plt.subplots(1, 4, figsize=(7.0, 2.2), sharey=True)
    panels = [(g, m) for m in ["compiles", "behavior"] for g in GAMES]
    for ax, (g, m) in zip(axes, panels):
        for label, d, color in SYSTEMS:
            y = [100 * outcomes(cells[g, o][0][d], cells[g, o][1], m, executed[g]).mean() for o in OPTS]
            ax.plot([0, 1], y, color=color, lw=2, marker="o", ms=4, label=label)
        ax.set_xticks([0, 1], ["-O0", "-O2"])
        ax.set_xlim(-0.3, 1.3)
        ax.set_ylim(0, 100)
        ax.set_title(f"{GAMES[g][0]}\n{m}", loc="left", fontsize=8.5)
        style(ax)
    axes[0].set_ylabel("% of functions")
    axes[0].legend(ncols=5, loc="lower left", bbox_to_anchor=(0, 1.32), frameon=False, fontsize=7.5,
                   handlelength=1.5, columnspacing=1.2)
    save(fig, "fig2_opt")


def error_class(r) -> str | None:
    if r["compiles"]:
        return None
    if r["error_kind"] == "undeclared":
        return "undeclared name"
    if r["error_kind"] == "other" and "static declaration" in (r["error"] or ""):
        return "static conflict"
    if r["error_kind"] in ("type_mismatch", "bad_member", "conflicting_types", "arity"):
        return "type / member / signature"
    return "other (link, syntax, no function)"


def fig3():
    classes = ["undeclared name", "static conflict", "type / member / signature", "other (link, syntax, no function)"]
    rows = [("9B-v2, context v1", "9b-v2"), ("game LoRA v1", "game-lora"),
            ("9B-v2, context v2", "9b-v2-ctx2"), ("game LoRA v2", "game-lora-v2")]
    runs = {d: rows_for(d, "doom", "O0") for _, d in rows}
    sec = {d: SECTIONS["v1"] if d in ("9b-v2", "game-lora") else SECTIONS["v2"] for d in runs}
    fig, ax = plt.subplots(figsize=(3.4, 1.9))
    for y, (label, d) in enumerate(rows):
        keys = set.intersection(*(set(rows_for(x, "doom", "O0")) for x in sec[d]))
        rs = [runs[d][k] for k in keys]
        left = 0.0
        for c, color in zip(classes, SERIES):
            v = 100 * sum(error_class(r) == c for r in rs) / len(rs)
            ax.barh(y, v, left=left, height=0.62, color=color, edgecolor="white", linewidth=1, label=c if y == 0 else None)
            left += v
        ax.text(left + 1, y, f"{left:.0f}% fail", va="center", fontsize=7, color=INK2)
    ax.set_yticks(range(len(rows)), [r[0] for r in rows])
    ax.invert_yaxis()
    ax.set_xlim(0, 75)
    ax.set_xlabel("% of Doom -O0 functions that do not compile")
    ax.spines[["top", "right", "left"]].set_visible(False)
    ax.xaxis.grid(True, color=GRID, lw=0.6)
    ax.set_axisbelow(True)
    ax.tick_params(length=0)
    ax.legend(ncols=2, loc="lower left", bbox_to_anchor=(-0.45, 1.02), frameon=False, fontsize=7, handlelength=1)
    save(fig, "fig3_errors")


def main():
    rng = np.random.default_rng(0)
    executed = {g: set(json.load(open(REPO / f))) for g, (_, f) in GAMES.items()}
    cells = v2_cells()
    fig1(cells, executed, rng)
    fig2(cells, executed)
    fig3()
    print("\n".join(str(p) for p in sorted(OUT.iterdir())))


if __name__ == "__main__":
    main()
