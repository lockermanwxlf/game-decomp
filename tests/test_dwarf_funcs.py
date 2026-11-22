"""DWARF extraction on a tiny program: out-of-line, inlined-away, and source matching."""
import json
import shutil
import subprocess

import pytest

from gamedecomp import dwarf_funcs

SRC = r"""
static int square(int x) { return x * x; }

int sum_squares(int n)
{
    int total = 0;
    for (int i = 0; i < n; i++)
        total += square(i);
    return total;
}

int main(void)
{
    return sum_squares(4) == 14 ? 0 : 1;
}
"""


@pytest.mark.skipif(shutil.which("gcc") is None, reason="gcc not installed")
@pytest.mark.parametrize("opt", ["O0", "O2"])
def test_extract(tmp_path, opt):
    src_dir = tmp_path / "src"
    src_dir.mkdir()
    (src_dir / "prog.c").write_text(SRC)
    binary = tmp_path / "prog"
    subprocess.run(["gcc", f"-{opt}", "-g", "-o", str(binary), str(src_dir / "prog.c")], check=True)
    out = tmp_path / "funcs.jsonl"
    dwarf_funcs.main([str(binary), "--src-root", str(src_dir), "--out", str(out), "--with-source"])

    recs = {r["name"]: r for r in map(json.loads, out.read_text().splitlines())}
    assert set(recs) == {"square", "sum_squares", "main"}
    assert recs["sum_squares"]["status"] == "out_of_line"
    assert recs["sum_squares"]["source"].lstrip().startswith("int sum_squares")
    assert recs["sum_squares"]["decl_file"] == "prog.c"
    if opt == "O0":
        assert recs["square"]["status"] == "out_of_line"
    else:
        assert recs["square"]["status"] == "inlined_only"
