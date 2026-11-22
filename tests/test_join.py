"""join.py on hand-made records, and eh_frame.py on a stripped tiny program."""
import json
import shutil
import subprocess

import pytest

from gamedecomp import dwarf_funcs, eh_frame
from gamedecomp.join import join


def _d(name, ranges, status="out_of_line", decl_file="src/doom/x.c"):
    return {"name": name, "decl_file": decl_file, "decl_line": 1, "ranges": ranges, "status": status}


def test_join_matches_any_range_and_respects_scope():
    dwarf = [
        _d("a", [[100, 120]]),
        _d("b", [[200, 220], [300, 310]]),      # clone: only the second range is in Ghidra
        _d("c", [[400, 420]]),                  # missing from Ghidra
        _d("d", [], status="inlined_only"),     # not counted
        _d("e", [[500, 520]], decl_file="src/heretic/y.c"),  # out of scope
    ]
    ghidra = [{"name": "FUN_a", "offset": 100, "c": "int a(void)", "error": None},
              {"name": "FUN_b", "offset": 300, "c": "int b(void)", "error": None},
              {"name": "FUN_e", "offset": 500, "c": "int e(void)", "error": None}]
    joined, unmatched = join(dwarf, ghidra, scope="src/doom/")
    assert [(j["name"], j["offset"]) for j in joined] == [("a", 100), ("b", 300)]
    assert [u["name"] for u in unmatched] == ["c"]


@pytest.mark.skipif(shutil.which("gcc") is None, reason="gcc not installed")
@pytest.mark.parametrize("opt", ["O0", "O2"])
def test_eh_frame_covers_dwarf_starts(tmp_path, opt):
    src = tmp_path / "src"
    src.mkdir()
    (src / "prog.c").write_text(
        "int (*fp)(int);\n"
        "static int cb(int x) { return x * 3 + 1; }\n"   # only reached through a pointer
        "int main(int argc, char **argv) { fp = cb; return fp(argc); }\n")
    binary, stripped = tmp_path / "prog", tmp_path / "prog.stripped"
    subprocess.run(["gcc", f"-{opt}", "-g", "-o", str(binary), str(src / "prog.c")], check=True)
    subprocess.run(["strip", "-o", str(stripped), str(binary)], check=True)
    out = tmp_path / "funcs.jsonl"
    dwarf_funcs.main([str(binary), "--src-root", str(src), "--out", str(out)])

    starts = set(eh_frame.fde_starts(str(stripped)))
    for rec in map(json.loads, out.read_text().splitlines()):
        for s, _ in rec["ranges"]:
            assert s in starts, rec["name"]
