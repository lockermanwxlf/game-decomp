"""Build model prompts for the test functions (design decisions 1 + 2).

  prompt = "# This is the assembly code:\\n" + (context + "\\n\\n" + pseudo_c).strip()
           + "\\n# What is the source code?\\n"

The template is LLM4Decompile-Ref's, byte for byte. The external-symbol context
(gamedecomp.context) is plain C placed above the pseudo-C inside the template;
pseudo_c is Ghidra's output, cleaned and with placeholders renamed (symbols.py).

Length limit: a function is kept iff prompt tokens + target source
tokens + EOS <= 4096, so the same rule works for training pairs. Dropped
functions are written with fits=false and counted.

  python -m gamedecomp.prompts --game chocolate-doom --joined data/funcs/doom-gcc-O0.joined.jsonl \
      --binary data/builds/chocolate-doom/gcc-O0/chocolate-doom --out runs/prompts/doom-gcc-O0.jsonl
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path

from gamedecomp import context, games
from gamedecomp.candidates import GHIDRA_IMAGE_BASE
from gamedecomp.join import load
from gamedecomp.symbols import clean, rename, symtab

BEFORE = "# This is the assembly code:\n"
AFTER = "\n# What is the source code?\n"
MAX_TOKENS = 4096
TOKENIZER = "models/llm4decompile-9b-v2"


def make_prompt(ctx: str, pseudo_c: str) -> str:
    body = (ctx + "\n\n" + pseudo_c) if ctx else pseudo_c
    return BEFORE + body.strip() + AFTER


def main(argv=None):
    from transformers import AutoTokenizer
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--joined", required=True)
    ap.add_argument("--binary", required=True, help="unstripped build, for symbol names")
    ap.add_argument("--game", default="chocolate-doom")
    ap.add_argument("--tokenizer", default=TOKENIZER)
    ap.add_argument("--context", type=int, default=1, choices=[0, 1, 2],
                    help="context version (context.py); 0 = no context block (ablation)")
    ap.add_argument("--out", required=True)
    a = ap.parse_args(argv)

    tok = AutoTokenizer.from_pretrained(a.tokenizer)
    game = games.get(a.game)
    index = context.Index(game.src, dirs=game.context_dirs)
    syms = symtab(a.binary)
    rows = []
    for r in load(a.joined):
        pseudo, _, _ = rename(clean(r["pseudo_c"]), GHIDRA_IMAGE_BASE, syms, r["offset"], r["name"])
        ctx = context.build(r, index, a.context) if a.context else ""
        prompt = make_prompt(ctx, pseudo)
        n_prompt = len(tok(prompt).input_ids)                                   # tokenizer adds no BOS
        n_target = len(tok(r["source"], add_special_tokens=False).input_ids) + 1  # + EOS
        rows.append({"name": r["name"], "decl_file": r["decl_file"], "decl_line": r["decl_line"],
                     "prompt": prompt, "context_tokens": len(tok(ctx, add_special_tokens=False).input_ids),
                     "prompt_tokens": n_prompt, "target_tokens": n_target,
                     "fits": n_prompt + n_target <= MAX_TOKENS})
    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    with open(a.out, "w") as f:
        for row in rows:
            f.write(json.dumps(row) + "\n")
    fit = sum(r["fits"] for r in rows)
    ctx_t = sorted(r["context_tokens"] for r in rows)
    print(f"{a.out}: {fit}/{len(rows)} fit in {MAX_TOKENS} tokens, {len(rows) - fit} dropped | "
          f"context tokens median {ctx_t[len(ctx_t) // 2]}, p90 {ctx_t[int(.9 * len(ctx_t))]}")


if __name__ == "__main__":
    main()
