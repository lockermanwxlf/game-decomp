"""Splice a function definition into a private copy of a game's source and rebuild.

A Workspace is a copy of the source tree plus its own CMake/Ninja build dir,
configured by doom_build (the same code that makes the reference builds). `replace()` swaps one
function definition (found by name + decl_line with the same tree-sitter logic
dwarf_funcs uses), rebuilds incrementally, records the result, and always
restores the original file.

Used by roundtrip.py now, and by the scoring step for model outputs later.
"""
from __future__ import annotations

import hashlib
import shutil
import subprocess
from dataclasses import dataclass
from pathlib import Path

from gamedecomp import doom_build
from gamedecomp.dwarf_funcs import _defs_in_bytes, find_def

def splice_text(src: bytes, path: str, name: str, decl_line: int, new_text: str,
                prefix: str = "") -> bytes | None:
    """Return src with the definition of `name` replaced by new_text, or None if not found.

    `prefix` (e.g. the Ghidra-types prelude) goes before the definition, followed by a
    #line directive so new_text keeps the original line numbers: __LINE__ (used by
    Z_ChangeTag) must not move just because a prefix was inserted.
    """
    d = find_def(src, _defs_in_bytes(src, path), name, decl_line)
    if d is None:
        return None
    if prefix:
        # a directive must start a line; the definition may not (e.g. "} void f(...)")
        new_text = f"\n{prefix.rstrip()}\n#line {d.start_point[0] + 1}\n" + " " * d.start_point[1] + new_text
    return src[:d.start_byte] + new_text.encode("latin-1") + src[d.end_byte:]


def stripped_sha256(binary: Path) -> str:
    tmp = binary.with_suffix(".stripped.tmp")
    # build-id hashes debug info (absolute paths), so drop it like build_doom.sh does
    subprocess.run(["strip", "-R", ".note.gnu.build-id", "-o", str(tmp), str(binary)], check=True)
    h = hashlib.sha256(tmp.read_bytes()).hexdigest()
    tmp.unlink()
    return h


@dataclass
class SpliceResult:
    status: str          # not_found | compile_error | built
    sha256: str | None   # stripped-binary hash when built
    log: str = ""


class Workspace:
    def __init__(self, root: str | Path, src_root: str | Path, cc: str, opt: str,
                 binary: str = "src/chocolate-doom"):
        self.root, self.src_root = Path(root), Path(src_root)
        self.src, self.build_dir = self.root / "src", self.root / "build"
        self.cc, self.opt = cc, opt
        self.binary = self.build_dir / binary
        self.env = doom_build.clean_env()

    def setup(self) -> str:
        """Copy sources and configure if needed, build, return the baseline stripped hash."""
        if not self.src.exists():
            shutil.copytree(self.src_root, self.src, ignore=shutil.ignore_patterns(".git"))
        if not (self.build_dir / "build.ninja").exists():
            doom_build.configure(self.src, self.build_dir, self.cc, self.opt, self.env)
        ok, log = self.build()
        if not ok:
            raise RuntimeError(f"baseline build failed in {self.root}:\n{log[-2000:]}")
        self.baseline = stripped_sha256(self.binary)
        return self.baseline

    def build(self) -> tuple[bool, str]:
        return doom_build.build(self.build_dir, self.env, jobs=1)

    def replace(self, rel_file: str, name: str, decl_line: int, new_text: str,
                keep_binary: Path | None = None, prefix: str = "") -> SpliceResult:
        path = self.src / rel_file
        orig = path.read_bytes()
        new = splice_text(orig, str(path), name, decl_line, new_text, prefix)
        if new is None:
            return SpliceResult("not_found", None)
        try:
            path.write_bytes(new)
            ok, log = self.build()
            if not ok:
                return SpliceResult("compile_error", None, log[-4000:])
            if keep_binary is not None:
                shutil.copy2(self.binary, keep_binary)
            return SpliceResult("built", stripped_sha256(self.binary))
        finally:
            path.write_bytes(orig)
