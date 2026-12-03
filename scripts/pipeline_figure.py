"""Minimal pipeline diagram for the slides -> data/media/fig-pipeline.{png,svg}.

  uv run python scripts/pipeline_figure.py
"""
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import FancyArrowPatch, FancyBboxPatch

OUT = Path(__file__).resolve().parent.parent / "data/media"
INK, MUTED = "#1f2328", "#57606a"
BIN = ("#eef1f4", "#8c959f")        # fill, edge: things derived from the binary
MODEL = ("#ddeaff", "#2f6fd6")
ORACLE = ("#fff1dc", "#d08300")     # comes from the original source, not the binary
EVAL = ("#e3f4e6", "#2a8a43")

fig, ax = plt.subplots(figsize=(20.4, 6))
ax.set_xlim(0, 20.4)
ax.set_ylim(0, 6)
ax.axis("off")


def box(x, y, w, h, text, colors, sub=None, dashed=False):
    ax.add_patch(FancyBboxPatch((x, y), w, h, boxstyle="round,pad=0.02,rounding_size=0.12",
                                fc=colors[0], ec=colors[1], lw=2.2, ls="--" if dashed else "-"))
    ty = y + h / 2 + (0.16 if sub else 0)
    ax.text(x + w / 2, ty, text, ha="center", va="center", fontsize=14.5, weight="bold", color=INK)
    if sub:
        ax.text(x + w / 2, y + h / 2 - 0.24, sub, ha="center", va="center", fontsize=12.5, color=MUTED)


def arrow(x0, y0, x1, y1, label=None, dashed=False, color=INK, ly=0.22):
    ax.add_patch(FancyArrowPatch((x0, y0), (x1, y1), arrowstyle="-|>", mutation_scale=18, lw=2, color=color,
                                 ls="--" if dashed else "-"))
    if label:
        ax.text((x0 + x1) / 2, (y0 + y1) / 2 + ly, label, ha="center", va="bottom", fontsize=12, color=MUTED, linespacing=1.3)


Y, H, W, GAP = 3.1, 1.15, 2.25, 1.25
xs = [0.2 + i * (W + GAP) for i in range(6)]
box(xs[0], Y, W, H, "Game source", BIN, "C files")
box(xs[1], Y, W, H, "Stripped binary", BIN, "symbols removed")
box(xs[2], Y, W, H, "Pseudo-C", BIN, "one per function")
box(xs[3], Y, W, H, "Prompt", MODEL, "≤ 4096 tokens")
box(xs[4], Y, W, H, "LLM", MODEL, "9B-v2 ± LoRA")
box(xs[5], Y, W, H, "Score", EVAL, "rebuild the game")

mid = Y + H / 2
for i, lab in enumerate(["gcc -O0/-O2\n+ strip", "Ghidra\n(headless)", "Ref\ntemplate", "greedy",
                         "splice into\nsource"]):
    arrow(xs[i] + W + 0.04, mid, xs[i + 1] - 0.04, mid, lab)

ax.text(xs[5] + W / 2, Y - 0.2, "1. compiles?\n2. identical machine code?\n3. same gameplay replay?",
        ha="center", va="top", fontsize=12, color=EVAL[1], linespacing=1.55)

# oracle inputs: from the original source / unstripped build, not from the stripped binary
ox, oy, ow, oh = xs[1], 0.45, xs[3] + W - xs[1], 1.45
ax.add_patch(FancyBboxPatch((ox, oy), ow, oh, boxstyle="round,pad=0.02,rounding_size=0.12",
                            fc=ORACLE[0], ec=ORACLE[1], lw=2.2, ls="--"))
ax.text(ox + ow / 2, oy + oh - 0.35, "Context block + real names", ha="center", va="center", fontsize=15,
        weight="bold", color=INK)
ax.text(ox + ow / 2, oy + 0.5, "types, globals, callee prototypes (v2: + macros, enum constants)\n"
        "FUN_/DAT_ placeholders renamed from the symbol table", ha="center", va="center", fontsize=12,
        color=MUTED, linespacing=1.5)
arrow(xs[0] + W / 2, Y - 0.04, ox + 0.35, oy + oh + 0.04, dashed=True, color=ORACLE[1])
arrow(xs[3] + W / 2, oy + oh + 0.04, xs[3] + W / 2, Y - 0.04, dashed=True, color=ORACLE[1])
ax.text(ox + ow + 0.25, oy + oh / 2, "oracle: taken from the original\nsource, identical for every model",
        ha="left", va="center", fontsize=12, color=ORACLE[1], style="italic", linespacing=1.4)

ax.text(0.2, 5.55, "From binary to model output", fontsize=22, weight="bold", color=INK, va="center")
OUT.mkdir(parents=True, exist_ok=True)
for ext in ("png", "svg"):
    fig.savefig(OUT / f"fig-pipeline.{ext}", dpi=170, bbox_inches="tight", facecolor="white")
print(OUT / "fig-pipeline.png")
