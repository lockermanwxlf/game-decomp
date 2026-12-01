"""Check a binary patch against the source-level ground truth by replaying the game.

  python demo/verify.py truth                      build the ground-truth edit (a temporary copy of the
                                                   frozen source with the player's speed doubled) -> data/demo/truth-O0/
  python demo/verify.py check NAME=PATCHES.jsonl ...  apply each patch set to a copy of the stripped
                                                   binary, replay all 5 scenarios, compare per-tick hashes

Each scenario writes per-tick state hashes ("T tick hash"), frame hashes ("F ...") and a final line.
A patch is judged against the ground-truth build: identical hash streams in every scenario = same
behavior as the intended source change. Also reported: the first tick where it differs from the
unpatched game (did the patch change anything at all?). The frozen tree synth/lanternfall is only read.
"""
from __future__ import annotations

import json
import shutil
import sys
import tempfile
from pathlib import Path

from gamedecomp import doom_build, games

REPO = Path(__file__).resolve().parent.parent
G = games.get("lanternfall")
REF = REPO / "data/builds/lanternfall/gcc-O0/lanternfall.stripped"
TRUTH = REPO / "data/demo/truth-O0"
OLD = "{ 100, FRACUNIT * 3/8, FRACUNIT / 9, "
NEW = "{ 100, FRACUNIT * 3/8, 2 * FRACUNIT / 9, "     # the intended change: player speed x2


def build_truth() -> Path:
    if TRUTH.exists():
        shutil.rmtree(TRUTH)
    src = TRUTH / "src"
    TRUTH.mkdir(parents=True)
    games.copy_tree(G, src)
    f = src / "lf_ent.c"
    text = f.read_text()
    row = next(l for l in text.splitlines() if "/* PLAYER */" in l)
    edited = row.replace("FRACUNIT / 9,   ", "2 * FRACUNIT / 9,", 1)
    assert edited != row, row
    f.write_text(text.replace(row, edited, 1))
    env = doom_build.clean_env()
    ok, log = G.build(src, src, "gcc", "O0", env)
    if not ok:
        sys.exit(log[-3000:])
    shutil.copy2(src / G.binary, TRUTH / G.binary)
    print(f"truth: {edited.strip()}\n  -> {TRUTH / G.binary}")
    return TRUTH / G.binary


def apply(patches: Path, out: Path) -> list[dict]:
    data = bytearray(REF.read_bytes())
    recs = [json.loads(l) for l in patches.read_text().splitlines() if l.strip()]
    for r in recs:
        o, old, new = r["file_offset"], bytes.fromhex(r["old"]), bytes.fromhex(r["new"])
        assert data[o:o + len(old)] == old, (r, data[o:o + len(old)].hex())
        data[o:o + len(new)] = new
    out.write_bytes(data)
    out.chmod(0o755)
    return recs


def first_diff(a: list[str], b: list[str]) -> str:
    for x, y in zip(a, b):
        if x != y:
            return x.split()[1]                         # tick number
    return "same" if len(a) == len(b) else f"length {len(a)} vs {len(b)}"


def runs(binary: Path) -> dict:
    return {r: G.run_oracle(binary, r) for r in G.oracle_runs}


def check(named: list[str]) -> list[dict]:
    truth, ref = runs(TRUTH / G.binary), runs(REF)
    assert all(d.ok for d in truth.values()) and all(d.ok for d in ref.values())
    rows = [{"name": "ground truth vs unpatched", "vs_truth": {r: first_diff(ref[r].lines, truth[r].lines) for r in truth}}]
    with tempfile.TemporaryDirectory() as tmp:
        for spec in named:
            name, path = spec.split("=", 1)
            exe = Path(tmp) / name
            recs = apply(Path(path), exe)
            got = runs(exe)
            rows.append({"name": name, "patches": recs,
                         "ok": all(d.ok for d in got.values()),
                         "vs_truth": {r: first_diff(got[r].lines, truth[r].lines) for r in truth},
                         "vs_unpatched": {r: first_diff(got[r].lines, ref[r].lines) for r in truth},
                         "summary": {r: got[r].log.splitlines()[0] for r in got}})
    for row in rows:
        same = sum(v == "same" for v in row["vs_truth"].values())
        print(f"{row['name']:<28} matches truth in {same}/5 scenarios  first differing tick vs truth: {row['vs_truth']}"
              + (f"\n{'':<28} vs unpatched: {row['vs_unpatched']}" if "vs_unpatched" in row else ""))
    return rows


if __name__ == "__main__":
    if sys.argv[1] == "truth":
        build_truth()
    elif sys.argv[1] == "check":
        out = check(sys.argv[2:])
        (REPO / "data/demo/verify.json").write_text(json.dumps(out, indent=1))
