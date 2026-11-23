"""Non-game LoRA data (step 10 control): LLM4Binary/decompile-ghidra-100k -> pairs.

Each row is {instruction: Ghidra pseudo-C, output: source}. The dataset has no
source tree, so there is no external-symbol context (the context block is empty);
opt levels are not labelled. Same treatment as the fixed-variant game pairs
otherwise: exact Ref prompt (prompts.make_prompt), `static`/inline stripped from
the target head (pairs.strip_static), prompt + target + EOS <= 4096 tokens.

Before sampling, every row is MinHash-checked against the Doom and Lanternfall
test functions (dedup.py, same threshold); near-duplicates are dropped and counted.
Then a seeded sample of N train pairs and 1,000 val pairs (disjoint rows).

  python -m gamedecomp.nongame --n 15000
  -> data/nongame/train.jsonl, data/nongame/val.jsonl, data/nongame/stats.json
"""
from __future__ import annotations

import argparse
import json
import random
from pathlib import Path

from gamedecomp.dedup import TEST_SETS, THRESHOLD, minhash
from gamedecomp.join import load
from gamedecomp.pairs import strip_static
from gamedecomp.prompts import MAX_TOKENS, TOKENIZER, make_prompt

REPO = Path(__file__).resolve().parents[2]
OUT = REPO / "data/nongame"
PARQUET = OUT / "hf/data/train-00000-of-00001.parquet"


def main(argv=None):
    import pandas as pd
    from datasketch import MinHashLSH
    from transformers import AutoTokenizer

    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--n", type=int, default=15000)
    ap.add_argument("--val", type=int, default=1000)
    ap.add_argument("--seed", type=int, default=0)
    a = ap.parse_args(argv)

    df = pd.read_parquet(PARQUET)
    tok = AutoTokenizer.from_pretrained(TOKENIZER)

    lsh = MinHashLSH(threshold=THRESHOLD, num_perm=128)
    test_hash = {}
    for g, path in TEST_SETS.items():
        for r in load(path):
            k = f"{g}::{r['decl_file']}::{r['name']}"
            test_hash[k] = minhash(r["source"])
            lsh.insert(k, test_hash[k])

    rows, near_dup, too_long = [], 0, 0
    for i, (pseudo, src) in enumerate(zip(df["instruction"], df["output"])):
        mh = minhash(src)
        if any(mh.jaccard(test_hash[t]) >= THRESHOLD for t in lsh.query(mh)):
            near_dup += 1
            continue
        target = strip_static(src)
        prompt = make_prompt("", pseudo)
        n_prompt = len(tok(prompt).input_ids)
        n_target = len(tok(target, add_special_tokens=False).input_ids) + 1
        if n_prompt + n_target > MAX_TOKENS:
            too_long += 1
            continue
        rows.append({"game": "nongame", "func_key": f"row{i}", "pseudo_c": pseudo, "context": "",
                     "target_source": target, "prompt": prompt,
                     "prompt_tokens": n_prompt, "target_tokens": n_target, "fits": True})

    rng = random.Random(a.seed)
    rng.shuffle(rows)
    train, val = rows[:a.n], rows[a.n:a.n + a.val]
    for name, part in (("train", train), ("val", val)):
        with open(OUT / f"{name}.jsonl", "w") as f:
            for r in part:
                f.write(json.dumps({**r, "split": name}) + "\n")
    stats = {"rows": len(df), "near_dup_of_test": near_dup, "too_long": too_long, "usable": len(rows),
             "train_pairs": len(train), "val_pairs": len(val),
             "train_tokens": sum(r["prompt_tokens"] + r["target_tokens"] for r in train)}
    (OUT / "stats.json").write_text(json.dumps(stats, indent=1))
    print(json.dumps(stats, indent=1))


if __name__ == "__main__":
    main()
