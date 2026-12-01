"""Measure how fast the player actually moves, by reading its position every tick under gdb.

  python demo/speed.py [--cruise] NAME=PATCHES.jsonl ... [--truth]
      (an empty patch file = the unpatched game; --truth adds the ground-truth source-edit build)

Default (autoplayer) mode:
A gdb Python breakpoint on G_Ticker reads lf_player and lf_ents[lf_player].{x,y} (fixed 16.16) once per
tick, in all 5 autoplayer scenarios. Addresses come from the unstripped reference build's symbols and
DWARF (.text/.data/.bss layout is identical in the stripped copy; patches change bytes, not layout).
Per-tick step = distance moved between ticks in tiles. Reported: the 99th percentile and the max of
the step, i.e. the player's top speed in practice. gdb disables ASLR, so the PIE base is fixed.

--cruise: the autoplayer rarely walks straight long enough to reach top speed, so this mode also
overrides the input each tick (a breakpoint at the player-move function writes a held direction into
lf_input.buttons: right, left, up, down for 150 ticks each, 1200 ticks per scenario) and reports the
highest per-tick step that occurs on at least 10 ticks, i.e. the speed the player settles at.
"""
from __future__ import annotations

import json
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from verify import G, REF, TRUTH, apply     # noqa: E402

REPO = Path(__file__).resolve().parent.parent
BASE = 0x555555554000
G_TICKER, LF_PLAYER, LF_ENTS, ENT_SIZE = 0x300e, 0x29014, 0xa2760, 0xec

GDB_PY = f"""
import gdb, json
pos = []
inf = None
class B(gdb.Breakpoint):
    def stop(self):
        m = gdb.selected_inferior()
        p = int.from_bytes(m.read_memory({BASE + LF_PLAYER:#x}, 4).tobytes(), "little", signed=True)
        if p >= 0:
            a = {BASE + LF_ENTS:#x} + p * {ENT_SIZE:#x}
            raw = m.read_memory(a, 24).tobytes()
            kind = int.from_bytes(raw[0:4], "little", signed=True)
            x = int.from_bytes(raw[8:12], "little", signed=True)
            y = int.from_bytes(raw[12:16], "little", signed=True)
            pos.append([p, kind, x, y])
        else:
            pos.append(None)
        return False
gdb.execute("set pagination off")
gdb.execute("starti")
B("*{BASE + G_TICKER:#x}")
gdb.execute("continue")
json.dump(pos, open("pos.json", "w"))
"""


INPUT, PL_HANDLE_MOVE = 0x29090, 0xdc9b

CRUISE_PY = f"""
import gdb, json
pos = []
class M(gdb.Breakpoint):
    def stop(self):
        m = gdb.selected_inferior()
        b = int.from_bytes(m.read_memory({BASE + INPUT:#x}, 4).tobytes(), "little") & ~15
        m.write_memory({BASE + INPUT:#x}, (b | [8, 4, 1, 2][(len(pos) // 150) % 4]).to_bytes(4, "little"))
        p = int.from_bytes(m.read_memory({BASE + LF_PLAYER:#x}, 4).tobytes(), "little", signed=True)
        raw = m.read_memory({BASE + LF_ENTS:#x} + p * {ENT_SIZE:#x}, 16).tobytes()
        pos.append([p, 1, int.from_bytes(raw[8:12], "little", signed=True), int.from_bytes(raw[12:16], "little", signed=True)])
        return len(pos) >= 1200
gdb.execute("set pagination off")
gdb.execute("starti")
M("*{BASE + PL_HANDLE_MOVE:#x}")
gdb.execute("continue")
json.dump(pos, open("pos.json", "w"))
"""


def trace(binary: Path, scenario: str, script: str = GDB_PY) -> list:
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp) / "t.py").write_text(script)
        subprocess.run(["gdb", "-batch", "-nx", "-x", "t.py", "--args", str(binary.resolve()), "--scenario", scenario],
                       cwd=tmp, capture_output=True, text=True, timeout=900)
        return json.loads((Path(tmp) / "pos.json").read_text())


def steps(pos: list) -> np.ndarray:
    out = []
    for a, b in zip(pos, pos[1:]):
        if a and b and a[0] == b[0] and a[1] == b[1] == 1:          # same player entity on both ticks
            out.append(np.hypot(b[2] - a[2], b[3] - a[3]) / 65536)
    return np.array(out)


def cruise(name: str, binary: Path) -> dict:
    s = np.concatenate([steps(trace(binary, r, CRUISE_PY)) for r in G.oracle_runs])
    v, c = np.unique(np.round(s[s < 2], 4), return_counts=True)
    row = {"name": name, "mode": "cruise", "cruise": float(v[c >= 10].max())}
    print(f"{name:<14} cruising speed {row['cruise']:.4f} tiles/tick", flush=True)
    return row


def measure(name: str, binary: Path) -> dict:
    s = np.concatenate([steps(trace(binary, r)) for r in G.oracle_runs])
    moving = s[s > 0.01]
    row = {"name": name, "ticks": len(s), "moving": len(moving),
           "p50": float(np.percentile(moving, 50)), "p99": float(np.percentile(moving, 99)), "max": float(s.max())}
    print(f"{name:<14} top speed (p99) {row['p99']:.3f} tiles/tick  max {row['max']:.3f}  median moving {row['p50']:.3f}"
          f"  ({row['moving']}/{row['ticks']} ticks moving)", flush=True)
    return row


if __name__ == "__main__":
    args = sys.argv[1:]
    fn = cruise if "--cruise" in args else measure
    rows = []
    with tempfile.TemporaryDirectory() as tmp:
        for spec in (a for a in args if a != "--cruise"):
            if spec == "--truth":
                rows.append(fn("source edit", TRUTH / G.binary))
                continue
            name, path = spec.split("=", 1)
            exe = Path(tmp) / name
            apply(Path(path), exe)
            rows.append(fn(name, exe))
    out = REPO / ("data/demo/cruise.json" if fn is cruise else "data/demo/speed.json")
    out.write_text(json.dumps(rows, indent=1))
