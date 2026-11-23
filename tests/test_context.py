"""Context builder: only external declarations, no locals; extraction of the target definition."""
from gamedecomp import context
from gamedecomp.generate import extract_function
from gamedecomp.prompts import make_prompt

HEADER = """typedef int fixed_t;
typedef struct mobj_s { fixed_t x; struct mobj_s *target; } mobj_t;
extern int gameskill;
int helper_table[4] = {1, 2, 3, 4};
fixed_t FixedMul(fixed_t a, fixed_t b);
void unused(void);
"""
FUNC = """fixed_t P_Thing(mobj_t *mo, int scale)
{
    int local_count = helper_table[gameskill];
    return FixedMul(mo->x, scale) + local_count;
}
"""


def test_context_has_externals_only(tmp_path):
    (tmp_path / "src").mkdir()
    (tmp_path / "src" / "defs.h").write_text(HEADER)
    (tmp_path / "src" / "thing.c").write_text('#include "defs.h"\n' + FUNC)
    idx = context.Index(tmp_path, dirs=["src"])
    rec = {"name": "P_Thing", "decl_file": "src/thing.c", "source": FUNC}
    ctx = context.build(rec, idx)
    assert "typedef int fixed_t;" in ctx and "mobj_t;" in ctx
    assert "extern int gameskill;" in ctx
    assert "extern int helper_table[4];" in ctx          # initializer dropped
    assert "fixed_t FixedMul(fixed_t a, fixed_t b);" in ctx
    assert "unused" not in ctx and "local_count" not in ctx and "scale" not in ctx


def test_prompt_template_is_exact():
    assert make_prompt("int g;", "void f(void) {}\n") == \
        "# This is the assembly code:\nint g;\n\nvoid f(void) {}\n# What is the source code?\n"


def test_extract_target_definition_only():
    out = '#include <stdio.h>\nstatic int h(int x) { return x; }\nint P_Thing(int a)\n{\n  return h(a);\n}\nint main(void) { return 0; }\n'
    assert extract_function(out, "P_Thing") == "int P_Thing(int a)\n{\n  return h(a);\n}"
    assert extract_function("int other(void) { return 1; }", "P_Thing") is None


def test_context_v2_adds_macros_and_used_enum_constants(tmp_path):
    (tmp_path / "src").mkdir()
    big = ",\n".join(f"    S_X{i}" for i in range(400))
    (tmp_path / "src" / "defs.h").write_text(
        "#define FRACBITS 16\n#define FRACUNIT (1<<FRACBITS)\n#define UNUSED_M 3\n"
        "typedef enum { BT_ATTACK = 1, BT_USE = 2 } buttons_t;\n"
        f"typedef enum {{\n{big}\n}} statenum_t;\nvoid P_Set(int s);\n")
    fn = "int f(int b)\n{\n    if (b & BT_USE) P_Set(S_X7);\n    return FRACUNIT;\n}\n"
    (tmp_path / "src" / "f.c").write_text('#include "defs.h"\n' + fn)
    idx = context.Index(tmp_path, dirs=["src"])
    rec = {"name": "f", "decl_file": "src/f.c", "source": fn}
    v1, v2 = context.build(rec, idx), context.build(rec, idx, version=2)
    assert "FRACUNIT" not in v1 and "BT_USE" not in v1
    assert "#define FRACUNIT (1<<FRACBITS)" in v2 and "#define FRACBITS 16" in v2   # macro inside macro
    assert "UNUSED_M" not in v2
    assert "BT_ATTACK = 1, BT_USE = 2" in v2                                         # short enum whole
    assert "/* 400 members, used: */ S_X7 }" in v2 and "S_X8" not in v2              # long enum: used only
