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


@pytest.mark.skipif(shutil.which("gcc") is None, reason="gcc not installed")
def test_hot_cold_split_uses_entry_range(tmp_path):
    """gcc -O2 moves unlikely paths to f.cold; DWARF then uses DW_AT_ranges."""
    src_dir = tmp_path / "src"
    src_dir.mkdir()
    (src_dir / "prog.c").write_text(
        "#include <stdio.h>\n#include <stdlib.h>\n"
        "__attribute__((cold, noinline)) static void fail(int x) { fprintf(stderr, \"bad %d\\n\", x); exit(1); }\n"
        "int check(int x)\n{\n    int i, s = 0;\n    for (i = 0; i < x; i++) s += i * x;\n"
        "    if (x < 0) fail(x);\n    if (s == 12345) { fprintf(stderr, \"odd\\n\"); abort(); }\n"
        "    return s + 1;\n}\n"
        "int main(int argc, char **argv) { (void)argv; return check(argc) == 1 ? 0 : 1; }\n")
    binary = tmp_path / "prog"
    subprocess.run(["gcc", "-O2", "-g", "-o", str(binary), str(src_dir / "prog.c")], check=True)
    syms = subprocess.run(["nm", str(binary)], capture_output=True, text=True).stdout
    if "check.cold" not in syms:
        pytest.skip("compiler did not split check() into hot/cold parts")
    out = tmp_path / "funcs.jsonl"
    dwarf_funcs.main([str(binary), "--src-root", str(src_dir), "--out", str(out)])
    rec = {r["name"]: r for r in map(json.loads, out.read_text().splitlines())}["check"]
    assert rec["status"] == "out_of_line"
    entry = int([l for l in syms.splitlines() if l.endswith(" check")][0].split()[0], 16)
    assert rec["ranges"][0][0] == entry      # load base is 0 for this PIE
