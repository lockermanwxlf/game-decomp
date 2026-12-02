from gamedecomp.retry import clean_error, feedback_prompt


def test_clean_error_strips_path_and_position():
    row = {"name": "f", "error_kind": "undeclared",
           "error": "/home/x/data/work/doom-1/src/src/doom/am_map.c:558:6: error: ‘lastlevel’ undeclared"}
    assert clean_error(row) == "error: ‘lastlevel’ undeclared"


def test_clean_error_linker_and_missing():
    row = {"name": "f", "error_kind": "link", "error": "/usr/bin/ld: p_map.o:(.text+0x12): undefined reference to `g'"}
    assert "undefined reference to `g'" in clean_error(row)
    assert clean_error({"name": "f", "error_kind": "no_function", "error": None}) == \
        "error: no definition of f in the output"


def test_feedback_prompt_layout():
    p = feedback_prompt("# This is the assembly code:\nX\n# What is the source code?\n", "int f(void)\n{ }\n",
                        "error: boom")
    assert p.endswith("int f(void)\n{ }\n# This source code does not compile:\n# error: boom\n"
                      "# What is the source code?\n")
