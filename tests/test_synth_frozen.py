"""The synthetic test game is frozen: any edit to synth/lanternfall fails this test.

Recorded in docs/PLAN.md before any training run. Do not update the hash unless Jake
explicitly unfreezes the test set (and then no model may have been trained yet).
"""
import subprocess
from pathlib import Path

FROZEN_SHA256 = "2788a4cd72d5152702a91099276e562a54931c81b0e08ad67f5b7d969d6851cd"


def test_lanternfall_is_frozen():
    script = Path(__file__).resolve().parents[1] / "scripts" / "synth_sha256.sh"
    got = subprocess.run(["bash", str(script)], capture_output=True, text=True, check=True).stdout.strip()
    assert got == FROZEN_SHA256
