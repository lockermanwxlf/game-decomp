"""Show one test function end to end: prompt input, each system's output + score, original.

  python -m gamedecomp.show doom O0 A_FaceTarget
  python -m gamedecomp.show lanternfall O2 AI_Alert --systems ghidra 9b-v2-ctx2 game-lora-v2
  python -m gamedecomp.show pair data/pairs-v2/train.jsonl 3      # one training pair
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path

from gamedecomp.join import load

REPO = Path(__file__).resolve().parents[2]
DEFAULT_SYSTEMS = ["ghidra", "9b-v2-ctx2", "game-lora-v2"]
BAR = "=" * 78


def score_line(s: dict | None) -> str:
    if s is None:
        return "(not scored)"
    if not s["compiles"]:
        err = (s.get("error") or "").strip().splitlines()
        return f"DOES NOT COMPILE [{s['error_kind']}] {err[0][:120] if err else ''}"
    return (f"compiles | asm sim {s['asm_sim']:.3f}{' (EXACT)' if s['asm_exact'] else ''} | "
            f"behavior {s['behavior']}")


def show_function(game: str, opt: str, name: str, systems: list[str], prompts_dir: str):
    prompt = next((r for r in load(REPO / prompts_dir / f"{game}-gcc-{opt}.jsonl") if r["name"] == name), None)
    joined = next(r for r in load(REPO / f"data/funcs/{game}-gcc-{opt}.joined.jsonl") if r["name"] == name)
    print(f"{BAR}\n{game} gcc -{opt}  {joined['decl_file']}::{name}\n{BAR}")
    if prompt:
        print(f"MODEL INPUT ({prompt['prompt_tokens']} tokens; context + renamed Ghidra pseudo-C):\n")
        print(prompt["prompt"])
    for sysname in systems:
        cand = next((c for c in load(REPO / f"runs/{sysname}/{game}-gcc-{opt}.cand.jsonl")
                     if c["name"] == name), None)
        scored = REPO / f"runs/{sysname}/{game}-gcc-{opt}.jsonl"
        s = next((r for r in load(scored) if r["name"] == name), None) if scored.exists() else None
        print(f"{BAR}\n{sysname}: {score_line(s)}\n{BAR}")
        print((cand or {}).get("text") or "(no output)")
    print(f"{BAR}\nORIGINAL SOURCE\n{BAR}\n{joined['source']}")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("game", help="doom | lanternfall | pair")
    ap.add_argument("opt", help="O0 | O2, or the pairs file for `pair`")
    ap.add_argument("name", help="function name, or row index for `pair`")
    ap.add_argument("--systems", nargs="+", default=DEFAULT_SYSTEMS)
    ap.add_argument("--prompts", default="runs/prompts-v2")
    a = ap.parse_args(argv)
    if a.game == "pair":
        r = load(a.opt)[int(a.name)]
        print(f"{BAR}\n{r['game']} gcc -{r.get('opt', '?')}  {r['func_key']}\n{BAR}\nPROMPT:\n{r['prompt']}")
        print(f"{BAR}\nTARGET:\n{BAR}\n{r['target_source']}")
        return
    show_function(a.game, a.opt, a.name, a.systems, a.prompts)


if __name__ == "__main__":
    main()
