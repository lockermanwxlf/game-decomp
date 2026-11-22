"""Configure + build Chocolate Doom with the project's fixed flags and the demo oracle.

Single source of truth for build flags: used by scripts/build_doom.sh (reference
builds in data/builds) and by splice.Workspace (rebuilds after a splice), so the
two always produce byte-identical binaries from identical sources.

The oracle (harness/doom/statehash.c) is linked into every build via
-Wl,--wrap; it is inert unless DOOM_STATEHASH is set. No game source is edited.

  python -m gamedecomp.doom_build --cc gcc clang --opt O0 O2
"""
from __future__ import annotations

import argparse
import os
import shutil
import subprocess
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
HARNESS = REPO / "harness" / "doom" / "statehash.c"
WRAPPED = ["G_Ticker", "I_FinishUpdate", "I_SetPalette", "wipe_ScreenWipe"]
TARGET = "chocolate-doom"


def c_flags(opt: str, src_dir: Path) -> str:
    # -fmacro-prefix-map makes __FILE__ relative, so a copy of the tree in another
    # directory builds a byte-identical binary.
    return f"-{opt} -g -fno-omit-frame-pointer -fmacro-prefix-map={Path(src_dir).resolve()}/="


def clean_env() -> dict:
    """Environment without Windows PATH entries: under WSL, CMake probing /mnt/c makes configure ~60x slower."""
    env = dict(os.environ)
    env["PATH"] = ":".join(p for p in env["PATH"].split(":") if not p.startswith("/mnt/"))
    return env


def configure(src: Path, build: Path, cc: str, opt: str, env: dict | None = None) -> None:
    src, build = Path(src).resolve(), Path(build).resolve()
    env = env or clean_env()
    harness_o = build / "statehash.o"
    ldflags = " ".join(f"-Wl,--wrap={s}" for s in WRAPPED) + f" {harness_o}"
    # FluidSynth (MIDI) is disabled: its CMake config is broken on some Ubuntu installs and it isn't needed.
    cmake = ["cmake", "-S", str(src), "-B", str(build), "-G", "Ninja",
             f"-DCMAKE_C_COMPILER={cc}", "-DCMAKE_BUILD_TYPE=None",
             f"-DCMAKE_C_FLAGS={c_flags(opt, src)}",
             "-DCMAKE_DISABLE_FIND_PACKAGE_FluidSynth=ON"]
    # Pass 1 without the harness: CMake's compiler checks link with the linker flags,
    # and statehash.o can't exist before configure generates config.h.
    subprocess.run(cmake, check=True, capture_output=True, env=env)
    # The harness's own flags don't affect game code.
    subprocess.run(
        [cc, "-O2", "-g", "-I", str(src / "src"), "-I", str(src / "src" / "doom"), "-I", str(build),
         "-c", str(HARNESS), "-o", str(harness_o)],
        check=True, capture_output=True, env=env)
    # Pass 2: compiler checks are cached, so this only adds the link flags.
    subprocess.run(cmake + [f"-DCMAKE_EXE_LINKER_FLAGS={ldflags}"], check=True, capture_output=True, env=env)


def build(build: Path, env: dict | None = None, jobs: int | None = None) -> tuple[bool, str]:
    cmd = ["cmake", "--build", str(build), "--target", TARGET]
    if jobs:
        cmd += ["--", f"-j{jobs}"]
    p = subprocess.run(cmd, capture_output=True, text=True, env=env or clean_env())
    return p.returncode == 0, p.stdout + p.stderr


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--src", default="data/src/chocolate-doom")
    ap.add_argument("--out", default="data/builds/chocolate-doom")
    ap.add_argument("--cc", nargs="+", default=["gcc", "clang"])
    ap.add_argument("--opt", nargs="+", default=["O0", "O1", "O2", "O3"])
    a = ap.parse_args(argv)
    for cc in a.cc:
        for opt in a.opt:
            out = Path(a.out) / f"{cc}-{opt}"
            bdir = out / "cmake"
            configure(Path(a.src), bdir, cc, opt)
            ok, log = build(bdir)
            if not ok:
                raise SystemExit(f"build failed: {out}\n{log[-3000:]}")
            shutil.copy2(bdir / "src" / TARGET, out / TARGET)
            # build-id hashes debug info (absolute paths), so drop it from the stripped copy
            subprocess.run(["strip", "-R", ".note.gnu.build-id", "-o", str(out / f"{TARGET}.stripped"),
                            str(out / TARGET)], check=True)
            print(f"built {out}")


if __name__ == "__main__":
    main()
