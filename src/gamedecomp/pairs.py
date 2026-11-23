"""Build training pairs from the joined training binaries (data contract in CLAUDE.md).

For every (port, opt, source function): the prompt is made exactly like the test
prompts (prompts.make_prompt: Ref template, external-symbol context above the
renamed Ghidra pseudo-C), the target is the original source text. A function
compiled into several binaries of a port at the same opt level (shared files
like q_shared.c) yields one pair, from the first binary in the port's list.
Pairs that do not fit 4096 tokens (prompt + target + EOS) are kept with
fits=false so they are counted, and never trained on.

  python -m gamedecomp.pairs ioq3 yquake2 --opt O0 O1 O2 O3
  -> data/pairs/<port>-gcc-<opt>.jsonl

Fixed variant (step 9, post-hoc): --context 2 --strip-static --out-dir data/pairs-v2
  context v2 adds macros + enum constants; --strip-static removes `static` and
  inline keywords from the target's head, since Ghidra's pseudo-C cannot show
  linkage and the step-9 LoRA learned to add `static` to non-static functions.
     {game, compiler, opt, binary, func_key, pseudo_c, context, target_source,
      prompt, prompt_tokens, target_tokens, fits, split}
"""
from __future__ import annotations

import argparse
import json
import re
from collections import Counter
from pathlib import Path

from gamedecomp import context, ports
from gamedecomp.join import load
from gamedecomp.prompts import MAX_TOKENS, TOKENIZER, make_prompt
from gamedecomp.symbols import clean, rename, symtab
from gamedecomp.trainprep import OUT, binaries

PAIRS = Path(__file__).resolve().parents[2] / "data/pairs"


LINKAGE = re.compile(r"\b(static|inline|__inline__|__inline|ID_INLINE|INLINE)\b[ \t]*")


def strip_static(source: str) -> str:
    """Drop linkage/inline keywords before the function's parameter list."""
    head, sep, rest = source.partition("(")
    return LINKAGE.sub("", head) + sep + rest


def image_base(ghidra_jsonl: str) -> int:
    for g in load(ghidra_jsonl):
        return g["entry"] - g["offset"]
    return 0x100000


def build_port(port: ports.Port, opt: str, tok, cc: str = "gcc", ctx_version: int = 1,
               no_static: bool = False) -> list[dict]:
    index = context.Index(port.src, dirs=port.context_dirs)
    seen, rows = set(), []
    for binary, stem in binaries(port, cc, opt):
        joined = Path(f"{stem}.joined.jsonl")
        if not joined.exists():
            continue
        syms = symtab(str(binary))
        base = image_base(f"{stem}.ghidra.jsonl")
        for r in load(joined):
            key = f"{r['decl_file']}::{r['name']}"
            if key in seen or not r.get("source") or r["pseudo_c"] is None:
                continue
            seen.add(key)
            pseudo, _, _ = rename(clean(r["pseudo_c"]), base, syms, r["offset"], r["name"])
            ctx = context.build(r, index, ctx_version)
            prompt = make_prompt(ctx, pseudo)
            target = strip_static(r["source"]) if no_static else r["source"]
            n_prompt = len(tok(prompt).input_ids)
            n_target = len(tok(target, add_special_tokens=False).input_ids) + 1
            rows.append({"game": port.name, "compiler": cc, "opt": opt, "binary": binary.name, "func_key": key,
                         "pseudo_c": pseudo, "context": ctx, "target_source": target, "prompt": prompt,
                         "prompt_tokens": n_prompt, "target_tokens": n_target,
                         "fits": n_prompt + n_target <= MAX_TOKENS, "split": None})
    return rows


def main(argv=None):
    from transformers import AutoTokenizer
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("ports", nargs="+")
    ap.add_argument("--opt", nargs="+", default=["O0", "O1", "O2", "O3"])
    ap.add_argument("--tokenizer", default=TOKENIZER)
    ap.add_argument("--context", type=int, default=1, choices=[1, 2])
    ap.add_argument("--strip-static", action="store_true")
    ap.add_argument("--out-dir", default=str(PAIRS))
    a = ap.parse_args(argv)
    tok = AutoTokenizer.from_pretrained(a.tokenizer)
    out_dir = Path(a.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    for name in a.ports:
        for opt in a.opt:
            rows = build_port(ports.get(name), opt, tok, ctx_version=a.context, no_static=a.strip_static)
            out = out_dir / f"{name}-gcc-{opt}.jsonl"
            with open(out, "w") as f:
                for r in rows:
                    f.write(json.dumps(r) + "\n")
            c = Counter(r["fits"] for r in rows)
            print(f"{out.name}: {len(rows)} pairs, {c[True]} fit, {c[False]} too long", flush=True)


if __name__ == "__main__":
    main()
