"""v1 (context v1) evaluation results for the slides -> data/media/fig-v1-results.png (+ -by-set.png)

Pooled over Doom/Lanternfall x -O0/-O2: each system's counts summed over the four test sets (same functions
for every system within a set; numbers from runs/<system>/*.jsonl, as in docs/RESULTS.md).

  uv run python scripts/v1_results_figure.py
"""
import json
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

from gamedecomp.results import GAMES, rows_for

REPO = Path(__file__).resolve().parent.parent
OUT = REPO / "data/media"
SYSTEMS = [("ghidra", "Ghidra", "#9aa0a6"), ("9b-v2", "9B-v2", "#2a78d6"), ("game-lora", "9B-v2 + game LoRA", "#eb6834")]
METRICS = ["Compiles", "Identical\nmachine code", "Replay passes", "Replay passes\n(if it compiles)"]
SETS = [("doom", "O0"), ("doom", "O2"), ("lanternfall", "O0"), ("lanternfall", "O2")]
INK, MUTED, GRID = "#1f2328", "#57606a", "#e6e8eb"


def counts(game, opt):
    executed = set(json.load(open(REPO / GAMES[game][1])))
    runs = {d: rows_for(d, game, opt) for d, _, _ in SYSTEMS}
    keys = set.intersection(*(set(runs[d]) for d in ("9b-v2", "game-lora")))
    out = {}
    for d, _, _ in SYSTEMS:
        r = [runs[d][k] for k in keys]
        cov = [x for x in r if x["name"] in executed]
        out[d] = np.array([sum(x["compiles"] for x in r), len(r), sum(bool(x["asm_exact"]) for x in r), len(r),
                           sum(x["behavior"] == "pass" for x in cov), len(cov),
                           sum(x["behavior"] == "pass" for x in cov), sum(x["compiles"] for x in cov)])
    return out


def rates(c):
    return 100 * c[0::2] / c[1::2]


def bars(ax, vals, labels=True):
    x = np.arange(len(METRICS))
    w = 0.26
    for i, (d, name, col) in enumerate(SYSTEMS):
        b = ax.bar(x + (i - 1) * w, vals[d], w - 0.02, color=col, label=name, zorder=2)
        if labels:
            ax.bar_label(b, fmt="%.0f%%", padding=4, fontsize=13, color=INK)
    ax.set_xticks(x, METRICS, fontsize=14, color=INK)
    ax.set_ylim(0, 100)
    ax.set_yticks([0, 25, 50, 75, 100], ["0%", "25%", "50%", "75%", "100%"], fontsize=12, color=MUTED)
    ax.grid(axis="y", color=GRID, zorder=0)
    for s in ("top", "right", "left"):
        ax.spines[s].set_visible(False)
    ax.spines["bottom"].set_color("#c9ced4")
    ax.tick_params(length=0)


per_set = {s: counts(*s) for s in SETS}
pooled = {d: rates(sum(per_set[s][d] for s in SETS)) for d, _, _ in SYSTEMS}

fig, ax = plt.subplots(figsize=(13, 6))
bars(ax, pooled)
ax.legend(loc="upper left", bbox_to_anchor=(0, 1.12), ncol=3, frameon=False, fontsize=14)
OUT.mkdir(parents=True, exist_ok=True)
fig.savefig(OUT / "fig-v1-results.png", dpi=170, bbox_inches="tight", facecolor="white")

fig, axes = plt.subplots(2, 2, figsize=(16, 9), sharey=True)
for ax, (g, o) in zip(axes.flat, SETS):
    bars(ax, {d: rates(per_set[(g, o)][d]) for d, _, _ in SYSTEMS})
    ax.set_title(f"{GAMES[g][0]} -{o}", fontsize=16, weight="bold", color=INK, loc="left")
axes[0, 0].legend(loc="upper left", bbox_to_anchor=(0, 1.32), ncol=3, frameon=False, fontsize=14)
fig.tight_layout(h_pad=3)
fig.savefig(OUT / "fig-v1-results-by-set.png", dpi=150, bbox_inches="tight", facecolor="white")
for d, name, _ in SYSTEMS:
    print(f"{name:20s}", " ".join(f"{v:5.1f}" for v in pooled[d]))


def table_png(path, header, rows):
    """Plain light table: bold header, thin rules, no other text."""
    from PIL import Image, ImageDraw, ImageFont
    reg = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 30)
    bold = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 30)
    d0 = ImageDraw.Draw(Image.new("RGB", (1, 1)))
    cells = [header] + rows
    widths = [max(d0.textlength(r[c], font=bold if i == 0 else reg) for i, r in enumerate(cells)) + 56
              for c in range(len(header))]
    RH, PAD = 66, 20
    img = Image.new("RGB", (int(sum(widths)) + 2 * PAD, RH * len(cells) + 2 * PAD), "white")
    d = ImageDraw.Draw(img)
    for i, r in enumerate(cells):
        y = PAD + i * RH
        x = PAD
        for c, txt in enumerate(r):
            anchor = ("lm", x + 16) if c == 0 else ("mm", x + widths[c] / 2)
            d.text((anchor[1], y + RH / 2), txt, font=bold if i == 0 else reg, fill=INK, anchor=anchor[0])
            x += widths[c]
        d.line((PAD, y + RH, img.width - PAD, y + RH), fill="#1f2328" if i == 0 else "#d0d7de", width=3 if i == 0 else 1)
    img.save(path)


table_png(OUT / "table-v1-results.png", ["", "Compiles", "Identical machine code", "Replay passes"],
          [[name] + [f"{v:.0f}%" for v in pooled[d][:3]] for d, name, _ in SYSTEMS])
print(OUT / "table-v1-results.png")
