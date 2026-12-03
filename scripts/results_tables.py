"""Plain result tables for the slides -> data/media/table-v1-results.png, table-v2-results.png

Pooled over Doom/Lanternfall x -O0/-O2. Within each test set every system is scored on the same functions (the
intersection of the model systems' function sets, as in docs/RESULTS.md); counts are summed over the four sets.

  uv run python scripts/results_tables.py
"""
import json
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

from gamedecomp.results import GAMES, rows_for

REPO = Path(__file__).resolve().parent.parent
OUT = REPO / "data/media"
SETS = [("doom", "O0"), ("doom", "O2"), ("lanternfall", "O0"), ("lanternfall", "O2")]
INK = "#1f2328"
TABLES = {
    "table-v1-results.png": [("ghidra", "Ghidra"), ("9b-v2", "9B-v2"), ("game-lora", "9B-v2 + game LoRA")],
    "table-v2-results.png": [("ghidra", "Ghidra"), ("9b-v2-ctx2", "9B-v2"), ("game-lora-v2", "9B-v2 + game LoRA"),
                             ("nongame-lora", "9B-v2 + non-game LoRA"), ("yi-game-lora-v2", "Yi-Coder-9B + game LoRA")],
    # compile-feedback retries (pre-registered greedy run): up to 2 extra attempts for non-compiling functions
    "table-retry-results.png": [("9b-v2-ctx2", "9B-v2"), ("retry-9b-v2-ctx2", "9B-v2 + retries"),
                                ("game-lora-v2", "9B-v2 + game LoRA"), ("retry-game-lora-v2", "9B-v2 + game LoRA + retries")],
    # H4: LoRA trained on the model's own verified samples
    "table-rfs-results.png": [("9b-v2-ctx2", "9B-v2"), ("game-lora-v2", "9B-v2 + game LoRA"),
                              ("rfs-lora", "9B-v2 + rejection-sampling LoRA")],
}


def pooled(systems):
    tot = {d: [0, 0, 0, 0, 0] for d, _ in systems}      # compiles, exact, n, behavior pass, covered
    for game, opt in SETS:
        executed = set(json.load(open(REPO / GAMES[game][1])))
        runs = {d: rows_for(d, game, opt) for d, _ in systems}
        keys = set.intersection(*(set(runs[d]) for d, _ in systems if d != "ghidra"))
        for d, _ in systems:
            r = [runs[d][k] for k in keys]
            cov = [x for x in r if x["name"] in executed]
            t = tot[d]
            t[0] += sum(x["compiles"] for x in r); t[1] += sum(bool(x["asm_exact"]) for x in r); t[2] += len(r)
            t[3] += sum(x["behavior"] == "pass" for x in cov); t[4] += len(cov)
    return {d: (100 * t[0] / t[2], 100 * t[1] / t[2], 100 * t[3] / t[4]) for d, t in tot.items()}


def table_png(path, header, rows, bold_max=False, groups=None):
    """Plain light table: bold header, thin rules, no other text; bold_max bolds the best value per column."""
    reg = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 30)
    bold = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 30)
    d0 = ImageDraw.Draw(Image.new("RGB", (1, 1)))
    cells = [header] + rows
    best = {c: max(float(r[c].rstrip("%")) for r in rows) for c in range(1, len(header))} if bold_max else {}
    is_bold = lambda i, c, txt: i == 0 or (c in best and float(txt.rstrip("%")) == best[c])
    widths = [max(d0.textlength(r[c], font=bold if i == 0 else reg) for i, r in enumerate(cells)) + 56
              for c in range(len(header))]
    RH, PAD = 66, 20
    G = RH if groups else 0                       # optional row of group labels spanning columns
    img = Image.new("RGB", (int(sum(widths)) + 2 * PAD, RH * len(cells) + 2 * PAD + G), "white")
    d = ImageDraw.Draw(img)
    if groups:                                    # [(label, first col, last col)]
        for label, c0, c1 in groups:
            x0, x1 = PAD + sum(widths[:c0]), PAD + sum(widths[:c1 + 1])
            d.text(((x0 + x1) / 2, PAD + G / 2), label, font=bold, fill=INK, anchor="mm")
            d.line((x0 + 14, PAD + G - 6, x1 - 14, PAD + G - 6), fill="#8c959f", width=2)
    for i, r in enumerate(cells):
        y = PAD + G + i * RH
        x = PAD
        for c, txt in enumerate(r):
            pos, anchor = ((x + 16, "lm") if c == 0 else (x + widths[c] / 2, "mm"))
            d.text((pos, y + RH / 2), txt, font=bold if is_bold(i, c, txt) else reg, fill=INK, anchor=anchor)
            x += widths[c]
        d.line((PAD, y + RH, img.width - PAD, y + RH), fill=INK if i == 0 else "#d0d7de", width=3 if i == 0 else 1)
    img.save(path)


FRONTIER = [("9b-v2-ctx2", "9B-v2"), ("game-lora-v2", "9B-v2 + game LoRA"), ("frontier-haiku", "Claude Haiku 5.5"),
            ("frontier-sonnet", "Claude Sonnet 5.5"), ("frontier", "Claude Opus 5.5")]


def frontier_table():
    """H3 sample: 100 functions per game and opt level (200 per game), the same functions for every system."""
    res = {d: {} for d, _ in FRONTIER}
    for game in ("doom", "lanternfall"):
        executed = set(json.load(open(REPO / GAMES[game][1])))
        for d, _ in FRONTIER:
            comp = ex = cov = passed = n = 0
            for opt in ("O0", "O2"):
                keys = set(rows_for("frontier", game, opt))
                r = rows_for(d, game, opt)
                for k in keys:
                    n += 1; ex += bool(r[k]["asm_exact"]); comp += r[k]["compiles"]
                    if k[1] in executed:
                        cov += 1; passed += r[k]["behavior"] == "pass"
            res[d][game] = (100 * comp / n, 100 * ex / n, 100 * passed / cov)
    rows = [[label] + [f"{res[d][g][m]:.0f}%" for m in range(3) for g in ("doom", "lanternfall")]
            for d, label in FRONTIER]
    table_png(OUT / "table-frontier-results.png", [""] + ["Doom", "Lanternfall"] * 3, rows,
              groups=[("Compiles", 1, 2), ("Identical machine code", 3, 4), ("Replay passes", 5, 6)])
    print(OUT / "table-frontier-results.png")
    for r in rows:
        print("  ", r)


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    frontier_table()
    for name, systems in TABLES.items():
        res = pooled(systems)
        rows = [[label] + [f"{v:.0f}%" for v in res[d]] for d, label in systems]
        table_png(OUT / name, ["", "Compiles", "Identical machine code", "Replay passes"], rows,
                  bold_max=name.startswith("table-v2"))
        print(OUT / name)
        for r in rows:
            print("  ", r)
