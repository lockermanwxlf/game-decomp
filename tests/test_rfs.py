from gamedecomp.rfs import ADDR_OPERAND, restore_linkage


def test_restore_linkage_puts_original_static_back():
    orig = "static void G_Foo(int x)\n{\n}"
    assert restore_linkage("void G_Foo(int x) { }", orig) == "static void G_Foo(int x) { }"
    assert restore_linkage("static void G_Foo(int x) { }", orig) == "static void G_Foo(int x) { }"
    assert restore_linkage("void G_Bar(void) { }", "void G_Bar(void)\n{\n}") == "void G_Bar(void) { }"


def test_address_operands_are_dropped():
    assert ADDR_OPERAND.sub("<T>", "call   1a <G_Foo+0x1a>") == "call   <T>"
