"""splice_text replaces exactly one definition, chosen by name and decl_line."""
from gamedecomp.splice import splice_text

SRC = b"""static int helper(int x)
{
    return x + 1;
}

int target(int x)
{
    return helper(x) * 2;
}

int other(void) { return 0; }
"""


def test_replaces_only_the_named_definition():
    out = splice_text(SRC, "f.c", "target", 6, "int target(int x) { return x; }")
    assert out == SRC.replace(b"int target(int x)\n{\n    return helper(x) * 2;\n}",
                              b"int target(int x) { return x; }")


def test_identity_splice_is_a_no_op():
    original = "int target(int x)\n{\n    return helper(x) * 2;\n}"
    assert splice_text(SRC, "f.c", "target", 6, original) == SRC


def test_wrong_line_or_name_is_not_found():
    assert splice_text(SRC, "f.c", "target", 1, "x") is None     # line 1 is helper
    assert splice_text(SRC, "f.c", "missing", 6, "x") is None


def test_prefix_keeps_original_line_numbers():
    out = splice_text(SRC, "f.c", "target", 6, "int target(int x) { return __LINE__; }", prefix="/* p */\n/* q */")
    lines = out.decode().splitlines()
    i = lines.index("#line 6")
    assert lines[i - 2:i] == ["/* p */", "/* q */"] and lines[i + 1].startswith("int target")
