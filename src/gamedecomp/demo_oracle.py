"""Behavioral oracle: replay doom1.wad's DEMO1-3 headless and collect per-tic hashes.

Each run writes the harness/doom/statehash.c stream (T = game state per tic,
F = first frame after each tic). Two binaries behave the same on a demo iff the
streams are identical; the first differing line says where they diverged.

  python -m gamedecomp.demo_oracle data/builds/chocolate-doom/gcc-O0/chocolate-doom --runs 3
"""
from __future__ import annotations

import argparse
import hashlib
import os
import subprocess
import tempfile
from dataclasses import dataclass
from pathlib import Path

DEMOS = ["demo1", "demo2", "demo3"]
WAD = Path("data/wad/doom1.wad")
WAD_MD5 = "f0cefca49926d00903cf57551d901abe"   # shareware v1.9


@dataclass
class DemoRun:
    demo: str
    ok: bool            # finished with timedemo's "timed N gametics" report
    lines: list[str]    # hash stream
    log: str

    @property
    def sha256(self) -> str:
        return hashlib.sha256("\n".join(self.lines).encode()).hexdigest()


def run_demo(binary: Path, demo: str, wad: Path = WAD, timeout: float = 60) -> DemoRun:
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp) / "hash.txt"
        env = dict(os.environ, HOME=tmp, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy",
                   DOOM_STATEHASH=str(out))
        # ASLR off: the renderer occasionally reads past a texture into zone-allocator
        # headers (pointers), so with ASLR a few pixels change run to run.
        cmd = ["setarch", "x86_64", "-R",
               str(Path(binary).resolve()), "-iwad", str(Path(wad).resolve()), "-timedemo", demo,
               "-noblit", "-nosound", "-nomusic"]
        try:
            # a broken candidate can print arbitrary bytes, so never fail on decoding
            p = subprocess.run(cmd, cwd=tmp, env=env, capture_output=True, text=True, errors="replace",
                               timeout=timeout)
            log = p.stdout + p.stderr
            # timedemo ends by calling I_Error with its timing report, so exit status is 255
            ok = "gametics in" in log
        except subprocess.TimeoutExpired:
            log, ok = f"timeout after {timeout}s", False
        lines = out.read_text(errors="replace").splitlines() if out.exists() else []
    return DemoRun(demo, ok, lines, log[-2000:])


def run_all(binary: Path, wad: Path = WAD) -> dict[str, DemoRun]:
    return {d: run_demo(binary, d, wad) for d in DEMOS}


def first_divergence(ref: DemoRun, got: DemoRun) -> str | None:
    """None if identical, else the reference line where `got` first differs (or 'length')."""
    for a, b in zip(ref.lines, got.lines):
        if a != b:
            return a
    return None if len(ref.lines) == len(got.lines) else "length"


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("binary")
    ap.add_argument("--runs", type=int, default=1)
    a = ap.parse_args(argv)
    md5 = hashlib.md5(WAD.read_bytes()).hexdigest()
    if md5 != WAD_MD5:
        raise SystemExit(f"{WAD}: md5 {md5}, expected shareware v1.9 {WAD_MD5}")
    for r in range(a.runs):
        res = run_all(Path(a.binary))
        print(f"run {r + 1}: " + " | ".join(
            f"{d}: {'ok' if x.ok else 'FAIL'} {len(x.lines)} lines {x.sha256[:12]}" for d, x in res.items()))


if __name__ == "__main__":
    main()
