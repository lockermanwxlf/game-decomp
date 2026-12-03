"""Record Lanternfall gameplay as an animated GIF/WebP, for slides.

  .venv/bin/python demo/record.py [--scenario 0] [--seconds 60] [--start 0] [--scale 3] [--every 1] \
      --out data/media/lanternfall.gif
  uv run --with imageio-ffmpeg python demo/record.py ... --out data/media/lanternfall.mp4   (H.264, small)

Lanternfall is headless: it renders every tick into lf_screen (320x200 palette indices) and never displays
it. This reads the framebuffer under gdb at each G_Ticker call (= the frame drawn on the previous tick) of the
unstripped reference build, while the scenario's autoplayer plays. Nothing in synth/lanternfall is changed.
The palette (lf_palette, built once in RD_Init) is read with the frames. 30 ticks = 1 s of game time.
"""
from __future__ import annotations

import argparse
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

REPO = Path(__file__).resolve().parent.parent
BIN = REPO / "data/builds/lanternfall/gcc-O0/lanternfall"
W, H, TPS = 320, 200, 30

GDB_PY = """
import gdb
start, stop, every = {start}, {stop}, {every}
out = open("frames.raw", "wb")
state = {{"tick": 0}}
class B(gdb.Breakpoint):
    def stop(self):
        t = state["tick"]; state["tick"] += 1
        if t >= stop:
            return True
        if t >= start and (t - start) % every == 0:
            m = gdb.selected_inferior()
            if t == start:
                open("palette.raw", "wb").write(m.read_memory(int(gdb.parse_and_eval("(long)&lf_palette")), 768).tobytes())
            out.write(m.read_memory(int(gdb.parse_and_eval("(long)&lf_screen")), {size}).tobytes())
        return False
gdb.execute("set pagination off")
B("G_Ticker")
gdb.execute("run")
out.close()
gdb.execute("kill")
"""


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--scenario", default="0")
    ap.add_argument("--start", type=float, default=0, help="seconds of game time to skip")
    ap.add_argument("--seconds", type=float, default=60)
    ap.add_argument("--every", type=int, default=1, help="keep every Nth tick (2 = 15 fps)")
    ap.add_argument("--scale", type=int, default=3)
    ap.add_argument("--out", default="data/media/lanternfall.gif")
    a = ap.parse_args()
    start = int(a.start * TPS)
    stop = start + int(a.seconds * TPS)
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp) / "rec.py").write_text(GDB_PY.format(start=start, stop=stop, every=a.every, size=W * H))
        subprocess.run(["gdb", "-batch", "-nx", "-x", "rec.py", "--args", str(BIN), "--scenario", a.scenario],
                       cwd=tmp, capture_output=True, text=True, timeout=1800)
        pal = np.frombuffer((Path(tmp) / "palette.raw").read_bytes(), np.uint8).reshape(256, 3)
        raw = np.frombuffer((Path(tmp) / "frames.raw").read_bytes(), np.uint8).reshape(-1, H, W)
    # palette is 6-bit (VGA style) if every entry is < 64
    if pal.max() < 64:
        pal = (pal.astype(np.uint16) * 255 // 63).astype(np.uint8)
    flat = pal.reshape(-1).tolist()
    frames = []
    for f in raw:
        im = Image.fromarray(f, mode="P")
        im.putpalette(flat)
        frames.append(im.resize((W * a.scale, H * a.scale), Image.NEAREST))
    out = REPO / a.out
    out.parent.mkdir(parents=True, exist_ok=True)
    ms = round(1000 * a.every / TPS)
    if out.suffix == ".mp4":                       # needs imageio-ffmpeg (bundled ffmpeg binary)
        import imageio_ffmpeg
        size = (W * a.scale, H * a.scale)
        w = imageio_ffmpeg.write_frames(str(out), size, fps=TPS / a.every, codec="libx264", quality=7,
                                        pix_fmt_out="yuv420p", macro_block_size=8)
        w.send(None)
        for im in frames:
            w.send(np.asarray(im.convert("RGB")).tobytes())
        w.close()
        print(f"{out}: {len(frames)} frames, {len(frames) * ms / 1000:.0f} s, {out.stat().st_size / 1e6:.1f} MB")
        return
    frames[0].save(out, save_all=True, append_images=frames[1:], duration=ms, loop=0, optimize=False,
                   **({"lossless": True} if out.suffix == ".webp" else {}))
    print(f"{out}: {len(frames)} frames, {len(frames) * ms / 1000:.0f} s, {out.stat().st_size / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
