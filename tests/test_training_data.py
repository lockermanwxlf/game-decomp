"""Training-data helpers: allocation across opt levels, stable val split, near-dup hashing."""
from gamedecomp.dedup import minhash, tokens
from gamedecomp.split import allocate, is_val


def test_allocate_caps_and_redistributes():
    take = allocate({"O0": 100, "O1": 100, "O2": 5, "O3": 100}, 120)
    assert take["O2"] == 5 and sum(take.values()) == 120
    assert max(take.values()) - min(v for k, v in take.items() if k != "O2") <= 1
    assert allocate({"O0": 10, "O1": 10}, 100) == {"O0": 10, "O1": 10}


def test_val_split_is_stable_and_about_five_percent():
    keys = [f"port::f{i}.c::fn{i}" for i in range(5000)]
    assert [is_val(k) for k in keys] == [is_val(k) for k in keys]
    assert 150 < sum(map(is_val, keys)) < 350


def test_minhash_ignores_comments_and_layout():
    a = "int f(int x)\n{\n    /* double it */\n    return x * 2 + 1;\n}\n"
    b = "int f(int x) { return x*2+1; }  // same body"
    c = "void g(char *s) { while (*s) putchar(*s++); }"
    assert tokens(a) == tokens(b)
    assert minhash(a).jaccard(minhash(b)) == 1.0
    assert minhash(a).jaccard(minhash(c)) < 0.3
