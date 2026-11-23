"""Training ports: build recipes and which source paths count as game code.

Each port is built with CMake at every requested opt level with the project's
fixed flags (doom_build.c_flags: -O<n> -g -fno-omit-frame-pointer + prefix map)
and CMAKE_BUILD_TYPE=None so no project default overrides the opt level.
Only one binary per distinct body of code is kept (e.g. ioq3's baseq3 game
modules, not the missionpack copies built from the same files).

  python -m gamedecomp.ports build ioq3 yquake2 --opt O0 O1 O2 O3
  -> data/builds/<port>/gcc-<opt>/<binary name>{,.stripped}
"""
from __future__ import annotations

import argparse
import shutil
import subprocess
from dataclasses import dataclass
from pathlib import Path

from gamedecomp.doom_build import c_flags, clean_env

REPO = Path(__file__).resolve().parents[2]


@dataclass(frozen=True)
class Port:
    name: str
    cmake_args: tuple
    binaries: tuple          # outputs relative to the build dir (also the Ninja targets)
    exclude: tuple           # source path prefixes that are not game code
    context_dirs: tuple      # dirs indexed for the external-symbol context (recursive)

    @property
    def src(self) -> Path:
        return REPO / "data/src" / self.name

    def is_game_code(self, rel: str) -> bool:
        return not any(rel.startswith(p) for p in self.exclude)


PORTS = {
    "ioq3": Port(
        name="ioq3",
        cmake_args=("-DBUILD_GAME_QVMS=OFF", "-DBUILD_SERVER=OFF", "-DUSE_INTERNAL_LIBS=OFF",
                    "-DUSE_CODEC_OPUS=OFF", "-DUSE_VOIP=OFF", "-DUSE_MUMBLE=OFF", "-DUSE_HTTP=OFF"),
        # ioq3 puts outputs under a directory named after the build type
        binaries=("None/ioquake3", "None/renderer_opengl1.so", "None/renderer_opengl2.so",
                  "None/baseq3/cgame.so", "None/baseq3/qagame.so", "None/baseq3/ui.so"),
        exclude=("code/thirdparty/", "code/tools/", "code/web/", "code/asm/", "code/null/"),
        context_dirs=("code/**",)),
    "yquake2": Port(
        name="yquake2",
        cmake_args=("-DSDL3_SUPPORT=OFF", "-DGLES3_RENDERER=OFF", "-DGLES1_RENDERER=OFF",
                    "-DSYSTEMWIDE_SUPPORT=OFF"),
        binaries=("release/quake2", "release/baseq2/game.so", "release/ref_gl1.so",
                  "release/ref_gl3.so", "release/ref_soft.so"),
        exclude=("src/client/refresh/gl3/glad/", "src/client/refresh/gl1/glad/", "src/client/curl/",
                 "src/common/unzip/", "src/client/sound/header/", "src/client/refresh/files/stb"),
        context_dirs=("src/**",)),
}


def get(name: str) -> Port:
    if name not in PORTS:
        raise SystemExit(f"unknown port {name!r}; known: {', '.join(PORTS)}")
    return PORTS[name]


def build(port: Port, cc: str, opt: str, out_root: Path) -> Path:
    out = out_root / port.name / f"{cc}-{opt}"
    bdir = out / "cmake"
    env = clean_env()
    out.mkdir(parents=True, exist_ok=True)
    subprocess.run(["cmake", "-S", str(port.src), "-B", str(bdir), "-G", "Ninja",
                    f"-DCMAKE_C_COMPILER={cc}", "-DCMAKE_BUILD_TYPE=None",
                    f"-DCMAKE_C_FLAGS={c_flags(opt, port.src)}", *port.cmake_args],
                   check=True, capture_output=True, env=env)
    p = subprocess.run(["cmake", "--build", str(bdir), "--target", *port.binaries],
                       capture_output=True, text=True, env=env)
    if p.returncode != 0:
        raise SystemExit(f"build failed: {port.name} {cc}-{opt}\n{(p.stdout + p.stderr)[-4000:]}")
    for rel in port.binaries:
        src = bdir / rel
        name = rel.removeprefix("None/").removeprefix("release/").replace("/", "_")
        shutil.copy2(src, out / name)
        subprocess.run(["strip", "-R", ".note.gnu.build-id", "-o", str(out / f"{name}.stripped"), str(out / name)],
                       check=True)
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("build")
    b.add_argument("ports", nargs="+")
    b.add_argument("--cc", nargs="+", default=["gcc"])
    b.add_argument("--opt", nargs="+", default=["O0", "O1", "O2", "O3"])
    b.add_argument("--out", default="data/builds")
    a = ap.parse_args(argv)
    for name in a.ports:
        for cc in a.cc:
            for opt in a.opt:
                print(f"built {build(get(name), cc, opt, Path(a.out))}", flush=True)


if __name__ == "__main__":
    main()
