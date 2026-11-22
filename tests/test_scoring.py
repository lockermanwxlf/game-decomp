"""Placeholder renaming, asm normalization/similarity, and compile-error buckets."""
from gamedecomp.asm import normalize, similarity
from gamedecomp.score import classify
from gamedecomp.symbols import clean, rename

BASE = 0x100000


def test_rename_resolves_exact_addresses_only():
    syms = {0x5000: "P_Random", 0x9000: "gametic", 0x9100: "lumpinfo"}
    src = ("int FUN_00101000(void) { FUN_00105000(); thunk_FUN_00105000(); "
           "return DAT_00109000 + DAT_00109004 + *PTR_DAT_00109100 + _DAT_00109000; }")
    out, ok, missing = rename(src, BASE, syms, own_offset=0x1000, own_name="G_Foo")
    assert out == ("int G_Foo(void) { P_Random(); P_Random(); "
                   "return gametic + DAT_00109004 + *lumpinfo + gametic; }")
    assert (ok, missing) == (6, 1)       # DAT_00109004 points inside a symbol: left alone


def test_clean_drops_leading_warning_comments():
    c = "\n/* WARNING: Unknown calling convention */\n/* WARNING: x */\n\nvoid f(void)\n{\n  return;\n}\n\n"
    assert clean(c) == "void f(void)\n{\n  return;\n}\n"


def test_normalize_removes_addresses():
    assert normalize("call   1a2b <P_Random>", "G_Foo") == "call <P_Random>"
    assert normalize("jmp    5678 <G_Foo+0x2a>", "G_Foo") == "jmp <.L>"
    assert normalize("mov    0x1234(%rip),%eax        # 9abc <gametic>", "G_Foo") == "mov <gametic>,%eax"
    assert normalize("mov    -0x8(%rbp),%rax", "G_Foo") == "mov -0x8(%rbp),%rax"


def test_similarity():
    a = ["push %rbp", "mov %rsp,%rbp", "pop %rbp", "ret"]
    assert similarity(a, a) == 1.0
    assert similarity(a, a[:2] + a[3:]) == 0.75            # one deletion out of 4
    assert similarity(a, []) == 0.0


def test_classify_compile_errors():
    log = "p_inter.c:700:6: error: conflicting types for 'P_DamageMobj'; have 'void(long int, ...)'\n"
    assert classify(log)[0] == "conflicting_types"
    assert classify("x.c:3:5: error: 'in_R9' undeclared (first use in this function)")[0] == "undeclared"
    assert classify("ld: x.o: in function `f': undefined reference to `g'\ncollect2: error: ld returned 1")[0] == "link"
