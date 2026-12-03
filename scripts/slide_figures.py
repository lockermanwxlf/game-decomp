"""Code-comparison figures for the slides -> data/media/fig-*.png.

  uv run python scripts/slide_figures.py

Every code panel is taken verbatim from the project's files (training pairs, prompts, model candidate files,
scored runs); only the long entity_t struct in the E_Get prompt is abridged, and that panel says so.
"""
from __future__ import annotations

import json
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont
from pygments import highlight
from pygments.formatters import ImageFormatter
from pygments.lexers import CLexer

REPO = Path(__file__).resolve().parent.parent
OUT = REPO / "data/media"
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"
BOLD = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
SANS = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
BG, PANEL_BG, FG = (250, 250, 250), (40, 44, 52), (30, 30, 30)
GOOD, BAD, MEH = (24, 128, 56), (192, 28, 40), (176, 110, 0)
GAP, PAD = 24, 28


def load(path):
    return [json.loads(l) for l in open(REPO / path)]


def find(path, name):
    return next(r for r in load(path) if r["name"] == name)


def comment_style():
    """one-dark, but comments bold yellow: used where the point is that comments were reproduced."""
    from pygments.styles import get_style_by_name
    from pygments.token import Comment
    base = get_style_by_name("one-dark")
    return type("CommentPop", (base,), {"styles": {**base.styles, Comment: "bold #ffd866",
                                                    Comment.Single: "bold #ffd866"}})


def code_image(code: str, size=22, style="one-dark") -> Image.Image:
    png = highlight(code.rstrip("\n").expandtabs(4), CLexer(),
                    ImageFormatter(style=style, font_name="DejaVu Sans Mono", font_size=size,
                                   line_numbers=False, image_pad=18, line_pad=4))
    from io import BytesIO
    return Image.open(BytesIO(png)).convert("RGB")


def status_short(row: dict) -> tuple[str, tuple]:
    """Few-word status for the light, low-text figures."""
    if not row["compiles"]:
        err = (row.get("error") or "").split("error:")[-1].strip()
        err = err.replace(" (first use in this function)", "")
        return f"✗ {err}" if err else "✗ does not compile", BAD
    if row["asm_exact"]:
        return "✓ exact match", GOOD
    return ("✗ wrong behavior" if row["behavior"] == "fail" else "✗ different code"), MEH


def status(row: dict | None) -> tuple[str, tuple]:
    """One line under a model panel, from its scored row."""
    if row is None:
        return "", FG
    if not row["compiles"]:
        err = (row.get("error") or row.get("error_kind") or "").split("error:")[-1].strip()
        return f"✗ does not compile: {err}", BAD
    if row["asm_exact"]:
        return "✓ compiles · ✓ identical machine code" + (" · ✓ replay matches" if row["behavior"] == "pass" else ""), GOOD
    beh = {"pass": " · ✓ replay matches", "fail": " · ✗ replay diverges"}.get(row["behavior"], "")
    return "✓ compiles · ✗ different machine code" + beh, MEH


def wrap(d, text, font, width):
    words, lines, cur = text.split(" "), [], ""
    for w in words:
        t = (cur + " " + w).strip()
        if d.textlength(t, font=font) > width and cur:
            lines.append(cur); cur = w
        else:
            cur = t
    return lines + [cur] if cur else lines


def figure(title: str, left: tuple, right: list[tuple], out: str, note: str = "", rcols: int = 1,
           style="one-dark", light=False):
    """left: (heading, code, status) shown tall on the left (the model input); right: output panels in a grid
    of rcols columns. status = (text, color). Every panel in a grid column gets the column's width."""
    tf, hf, sf = ImageFont.truetype(BOLD, 34), ImageFont.truetype(BOLD, 24), ImageFont.truetype(SANS, 20)
    d0 = ImageDraw.Draw(Image.new("RGB", (1, 1)))
    HEAD, STAT = 40, 62
    if light:
        style = "xcode"
    li = code_image(left[1], style="xcode" if light else "one-dark")   # input panel: plain style
    li_w = max(li.width, int(d0.textlength(left[0], font=hf)) + 12)
    ri = [code_image(c, style=style) for _, c, _ in right]
    rows = [ri[k:k + rcols] for k in range(0, len(ri), rcols)]
    colw = [max(max(r[c].width for r in rows if c < len(r)), 420,
                max(int(d0.textlength(right[k][0], font=hf)) + 12 for k in range(c, len(right), rcols)))
            for c in range(rcols)]
    rowh = [max(i.height for i in r) for r in rows]
    right_w = sum(colw) + GAP * (rcols - 1)
    right_h = sum(HEAD + h + STAT for h in rowh)
    body_h = max(HEAD + li.height + STAT, right_h)
    top = PAD + (60 if title else 0)
    W = PAD * 2 + li_w + GAP * 2 + right_w
    H = top + body_h + (36 if note else 0) + PAD
    fig = Image.new("RGB", (W, H), "white" if light else BG)
    d = ImageDraw.Draw(fig)
    if title:
        d.text((PAD, PAD), title, font=tf, fill=FG)

    def panel(x, y, head, im, w, h, st):
        d.text((x, y + 4), head, font=hf, fill=FG)
        d.rectangle((x, y + HEAD, x + w, y + HEAD + h), fill="white" if light else PANEL_BG,
                    outline=(200, 205, 212) if light else None, width=2)
        fig.paste(im.crop((0, 0, min(im.width, w - 4), min(im.height, h - 4))) if light else im,
                  (x + (2 if light else 0), y + HEAD + (2 if light else 0)))
        if light:                                  # border drawn last so the code image cannot cover it
            d.rectangle((x, y + HEAD, x + w, y + HEAD + h), outline=(200, 205, 212), width=2)
        for k, ln in enumerate(wrap(d, st[0], sf, w)[:2]):
            d.text((x, y + HEAD + h + 8 + 24 * k), ln, font=sf, fill=st[1])

    panel(PAD, top, left[0], li, li_w, body_h - HEAD - STAT, left[2])
    x0 = PAD + li_w + GAP * 2
    d.line((x0 - GAP, top + HEAD, x0 - GAP, top + body_h - STAT), fill=(180, 180, 180), width=3)
    y = top
    k = 0
    for r, h in zip(rows, rowh):
        x = x0
        for c, im in enumerate(r):
            panel(x, y, right[k][0], im, colw[c], h, right[k][2])
            x += colw[c] + GAP
            k += 1
        y += HEAD + h + STAT
    if note:
        d.text((PAD, H - PAD - 26), note, font=sf, fill=(90, 90, 90))
    fig.save(OUT / out)
    print(OUT / out, fig.size, f"aspect {fig.size[0] / fig.size[1]:.2f}")


def training_pair():
    from gamedecomp.prompts import make_prompt
    rows = load("data/pairs-v2/train.jsonl")
    i, p = next((i, r) for i, r in enumerate(rows)
                if r["func_key"] == "code/game/g_trigger.c::hurt_use" and r["opt"] == "O0")
    samp = next(x for x in load("runs/rfs/full.samples.jsonl") if x["id"] == i and x["sample"] == 0)
    ver = next(x for x in load("runs/rfs/full.verified.jsonl") if x["id"] == i and x["sample"] == 0)
    st = ("✓ compiles · ✗ different machine code (guessed field s.modelindex)" if ver["compiles"] and not ver["exact"]
          else "")
    figure("Training pair: ioq3 (Quake III) game code, gcc -O0",
           ("Input: Ref prompt (context + Ghidra pseudo-C)", make_prompt(p["context"], p["pseudo_c"]), ("", FG)),
           [("Target: original source", p["target_source"], ("", FG)),
            ("Un-tuned 9B-v2 (greedy)", samp["text"], (st, MEH))],
           "fig-training-pair.png",
           note="gentity_t is opaque in the context, so the target's field name (r.linked) is visible nowhere in "
                "the input; fine-tuning teaches the model to produce such names.")


ABRIDGED = """typedef struct {
    int kind;
    int flags;
    fixed x, y;
    /* ... 21 more fields ... */
} entity_t;"""


def e_get():
    g, o, name = "lanternfall", "O0", "E_Get"
    src = find(f"data/funcs/{g}-gcc-{o}.joined.jsonl", name)["source"]
    run = lambda d: (find(f"runs/{d}/{g}-gcc-{o}.cand.jsonl", name)["text"], find(f"runs/{d}/{g}-gcc-{o}.jsonl", name))

    def prompt(path):
        p = find(path, name)["prompt"]
        start = p.index("typedef struct {")
        end = p.index("} entity_t;") + len("} entity_t;")
        return p[:start] + ABRIDGED + p[end:]

    u1, gl1 = run("9b-v2"), run("game-lora")
    figure("Context v1",
           ("Input", prompt(f"runs/prompts/{g}-gcc-{o}.jsonl"), ("", FG)),
           [("Original", src, ("", FG)),
            ("9B-v2", u1[0], status_short(u1[1])),
            ("9B-v2 + game LoRA", gl1[0], status_short(gl1[1]))],
           "fig-eget-v1.png", light=True)
    u2, gl2, hk, op = run("9b-v2-ctx2"), run("game-lora-v2"), run("frontier-haiku"), run("frontier")
    p2 = prompt(f"runs/prompts-v2/{g}-gcc-{o}.jsonl")
    p2 = p2[:p2.index("undefined *")].rstrip() + "\n..."
    figure("Context v2",
           ("Input (top)", p2, ("", FG)),
           [("9B-v2", u2[0], status_short(u2[1])),
            ("9B-v2 + game LoRA", gl2[0], status_short(gl2[1])),
            ("Claude Haiku", hk[0], status_short(hk[1])),
            ("Claude Opus", op[0], status_short(op[1]))],
           "fig-eget-v2.png", rcols=2, light=True)


def doom_recall():
    g, o, name = "doom", "O0", "A_SkelMissile"
    src = find(f"data/funcs/{g}-gcc-{o}.joined.jsonl", name)["source"]
    run = lambda d: (find(f"runs/{d}/{g}-gcc-{o}.cand.jsonl", name)["text"], find(f"runs/{d}/{g}-gcc-{o}.jsonl", name))
    p = find(f"runs/prompts-v2/{g}-gcc-{o}.jsonl", name)["prompt"]
    fn = p.index("void A_SkelMissile(long")
    shown = (p[:p.index("\n") + 1] + "[context block: FRACUNIT, mobj_t (36 fields),\n mobjtype_t (138 values), 2 prototypes]\n\n"
             + p[fn:])
    op, hk, u2 = run("frontier"), run("frontier-haiku"), run("9b-v2-ctx2")
    figure("Doom A_SkelMissile, -O0: the frontier model remembers the source",
           ("Input (context block abridged)", shown, ("", FG)),
           [("Original source (Chocolate Doom)", src, ("", FG)),
            ("Claude Opus 5.5 (3-shot)", op[0], status(op[1])),
            ("Claude Haiku 5.5 (3-shot)", hk[0], status(hk[1])),
            ("Un-tuned 9B-v2", u2[0], status(u2[1]))],
           "fig-doom-recall.png", rcols=2, style=comment_style(),
           note="Comments are not in the binary, yet Opus and Haiku reproduce them word for word. Opus reproduced an "
                "original comment in 30 of 115 sampled Doom functions that have one, and in 0 of 29 on Lanternfall.")


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    training_pair()
    e_get()
    doom_recall()
