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
