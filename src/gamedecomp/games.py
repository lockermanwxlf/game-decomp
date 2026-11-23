"""Per-game adapters: how to build a test game and how to run its behavioral oracle.

splice/roundtrip/score/prompts take a game name and use these, so every test
game goes through exactly the same pipeline.

  chocolate-doom  CMake + Ninja out-of-tree build; oracle = DEMO1-3 replays
                  through the --wrap'd statehash harness (demo_oracle.py)
  lanternfall     plain make inside a copy of synth/lanternfall; oracle = the
                  game's own --hash output for its 5 autoplayer scenarios

Reference builds for Lanternfall (Doom's are made by scripts/build_doom.sh):
  python -m gamedecomp.games build lanternfall --cc gcc clang --opt O0 O2
"""
from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import tempfile
from dataclasses import dataclass
from pathlib import Path

from gamedecomp import demo_oracle, doom_build
from gamedecomp.demo_oracle import DemoRun

REPO = Path(__file__).resolve().parents[2]


@dataclass(frozen=True)
class Game:
    name: str
    src: Path                    # pristine source tree
    kind: str                    # "cmake" | "make"
    binary: str                  # file name of the built executable
    scope: str                   # decl_file prefix of test-set functions ("" = whole tree)
    context_dirs: tuple          # directories indexed for the external-symbol context
    oracle_runs: tuple           # replay ids
    executed: Path               # gcov list of functions the replays execute

    def build_dir(self, root: Path) -> Path:
        """Where a workspace rooted at `root` builds."""
        return root / "build" if self.kind == "cmake" else root / "src"

    def binary_path(self, build_dir: Path) -> Path:
        return build_dir / "src" / self.binary if self.kind == "cmake" else build_dir / self.binary

    def configure(self, src: Path, build_dir: Path, cc: str, opt: str, env: dict) -> None:
        if self.kind == "cmake":
            if not (build_dir / "build.ninja").exists():
                doom_build.configure(src, build_dir, cc, opt, env)

    def build(self, src: Path, build_dir: Path, cc: str, opt: str, env: dict, jobs: int | None = None):
        if self.kind == "cmake":
            return doom_build.build(build_dir, env, jobs)
        cmd = ["make", "-C", str(build_dir), f"-j{jobs or os.cpu_count()}", f"CC={cc}",
               f"CFLAGS={doom_build.c_flags(opt, src)}", self.binary]
        p = subprocess.run(cmd, capture_output=True, text=True, env=env)
        return p.returncode == 0, p.stdout + p.stderr

    def run_oracle(self, binary: Path, run: str, timeout: float = 60) -> DemoRun:
        if self.kind == "cmake":
            return demo_oracle.run_demo(binary, run, timeout=timeout)
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "hash.txt"
            try:
                p = subprocess.run([str(Path(binary).resolve()), "--scenario", run, "--hash", str(out)],
                                   cwd=tmp, capture_output=True, text=True, errors="replace", timeout=timeout)
                log = p.stdout + p.stderr
                ok = p.returncode == 0 and log.startswith("scenario")
            except subprocess.TimeoutExpired:
                log, ok = f"timeout after {timeout}s", False
            lines = out.read_text(errors="replace").splitlines() if out.exists() else []
        return DemoRun(run, ok, lines, log[-2000:])

    def run_all(self, binary: Path) -> dict[str, DemoRun]:
        return {r: self.run_oracle(binary, r) for r in self.oracle_runs}


GAMES = {
    "chocolate-doom": Game(
        name="chocolate-doom", src=REPO / "data/src/chocolate-doom", kind="cmake", binary="chocolate-doom",
        scope="src/doom/", context_dirs=("src", "src/doom"), oracle_runs=tuple(demo_oracle.DEMOS),
        executed=REPO / "data/funcs/doom-demo-executed.json"),
    "lanternfall": Game(
        name="lanternfall", src=REPO / "synth/lanternfall", kind="make", binary="lanternfall",
        scope="", context_dirs=(".",), oracle_runs=("0", "1", "2", "3", "4"),
        executed=REPO / "data/funcs/lanternfall-executed.json"),
}


def get(name: str) -> Game:
    if name not in GAMES:
        raise SystemExit(f"unknown game {name!r}; known: {', '.join(GAMES)}")
    return GAMES[name]


def copy_tree(game: Game, dest: Path) -> None:
    """Copy the pristine sources, without VCS data or build products."""
    shutil.copytree(game.src, dest, ignore=shutil.ignore_patterns(".git", "*.o", game.binary, "*.gcda", "*.gcno"))


def build_reference(game: Game, cc: str, opt: str, out_root: Path) -> Path:
    """data/builds/<game>/<cc>-<opt>/{<binary>, <binary>.stripped}; returns the build dir."""
    out = out_root / game.name / f"{cc}-{opt}"
    src = out / "src"
    if src.exists():
        shutil.rmtree(src)
    out.mkdir(parents=True, exist_ok=True)
    copy_tree(game, src)
    env = doom_build.clean_env()
    game.configure(src, game.build_dir(out), cc, opt, env)
    ok, log = game.build(src, game.build_dir(out), cc, opt, env)
    if not ok:
        raise SystemExit(f"build failed: {out}\n{log[-3000:]}")
    exe = game.binary_path(game.build_dir(out))
    shutil.copy2(exe, out / game.binary)
    subprocess.run(["strip", "-R", ".note.gnu.build-id", "-o", str(out / f"{game.binary}.stripped"),
                    str(out / game.binary)], check=True)
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("build")
    b.add_argument("game")
    b.add_argument("--cc", nargs="+", default=["gcc", "clang"])
    b.add_argument("--opt", nargs="+", default=["O0", "O1", "O2", "O3"])
    b.add_argument("--out", default="data/builds")
    a = ap.parse_args(argv)
    game = get(a.game)
    for cc in a.cc:
        for opt in a.opt:
            print(f"built {build_reference(game, cc, opt, Path(a.out))}")


if __name__ == "__main__":
    main()
