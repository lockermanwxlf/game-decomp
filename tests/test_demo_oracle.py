"""first_divergence reports the first reference line that differs, or a length mismatch."""
from gamedecomp.demo_oracle import DemoRun, first_divergence


def run(lines):
    return DemoRun("demo1", True, lines, "")


def test_identical_streams():
    assert first_divergence(run(["T 1 a", "F 2 b"]), run(["T 1 a", "F 2 b"])) is None


def test_first_differing_line_is_reported():
    ref = run(["T 1 a", "F 2 b", "T 2 c"])
    assert first_divergence(ref, run(["T 1 a", "F 2 x", "T 2 y"])) == "F 2 b"


def test_truncated_stream_is_a_divergence():
    # e.g. a spliced function that crashes the game part-way through the demo
    assert first_divergence(run(["T 1 a", "F 2 b"]), run(["T 1 a"])) == "length"
