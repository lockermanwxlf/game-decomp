"""Pipeline figure for the slides -> data/media/fig-pipeline.png

source snippet -> [stripped binary] -> Ghidra snippet -> model output (Lanternfall E_Get, -O0, game LoRA v2).

  uv run python scripts/pipeline_figure.py
"""
import json
from io import BytesIO
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont
from pygments import highlight
from pygments.formatters import ImageFormatter
from pygments.lexers import CLexer

REPO = Path(__file__).resolve().parent.parent
OUT = REPO / "data/media"
BOLD = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
G, O, NAME = "lanternfall", "O0", "E_Get"
EDGE, INK = (200, 205, 212), (40, 44, 52)


def find(path):
    return next(r for r in map(json.loads, open(REPO / path)) if r["name"] == NAME)


def snippet(code):
    png = highlight(code.strip().expandtabs(4), CLexer(),
                    ImageFormatter(style="xcode", font_name="DejaVu Sans Mono", font_size=22, line_numbers=False,
                                   image_pad=22, line_pad=5))
    im = Image.open(BytesIO(png)).convert("RGB")
    framed = Image.new("RGB", (im.width + 4, im.height + 4), EDGE)
    framed.paste(im, (2, 2))
    return framed


source = find(f"data/funcs/{G}-gcc-{O}.joined.jsonl")["source"]
prompt = find(f"runs/prompts-v2/{G}-gcc-{O}.jsonl")["prompt"]
ghidra = prompt[prompt.index("undefined * E_Get"):prompt.index("# What is the source code?")]
output = find(f"runs/game-lora-v2/{G}-gcc-{O}.cand.jsonl")["text"]

src, ghi, out = snippet(source), snippet(ghidra), snippet(output)
font = ImageFont.truetype(BOLD, 30)
d0 = ImageDraw.Draw(Image.new("RGB", (1, 1)))
bw = int(d0.textlength("Stripped binary", font=font)) + 60
bh = 110
ARROW, PAD, HEAD = 110, 40, 56
hfont = ImageFont.truetype(BOLD, 28)
HEADERS = {id(src): "Source", id(ghi): "Ghidra", id(out): "Model output"}
H = max(src.height, ghi.height, out.height, bh) + 2 * PAD + 2 * HEAD
W = PAD * 2 + src.width + bw + ghi.width + out.width + 3 * ARROW
fig = Image.new("RGB", (W, H), "white")
d = ImageDraw.Draw(fig)
mid = H // 2


def arrow(x0, x1):
    d.line((x0 + 18, mid, x1 - 26, mid), fill=INK, width=6)
    d.polygon([(x1 - 14, mid), (x1 - 34, mid - 15), (x1 - 34, mid + 15)], fill=INK)


x = PAD
for item in (src, "box", ghi, out):
    if item == "box":
        d.rounded_rectangle((x, mid - bh // 2, x + bw, mid + bh // 2), radius=16, fill=(238, 241, 244),
                            outline=(140, 149, 159), width=4)
        d.text((x + bw / 2, mid), "Stripped binary", font=font, fill=INK, anchor="mm")
        x += bw
    else:
        top = mid - item.height // 2
        fig.paste(item, (x, top))
        d.text((x, top - 14), HEADERS[id(item)], font=hfont, fill=INK, anchor="ls")
        x += item.width
    if x < W - PAD:
        arrow(x, x + ARROW)
        x += ARROW

OUT.mkdir(parents=True, exist_ok=True)
fig.save(OUT / "fig-pipeline.png")
(OUT / "fig-pipeline.svg").unlink(missing_ok=True)
print(OUT / "fig-pipeline.png", fig.size)
