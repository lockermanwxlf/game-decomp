"""Query a vLLM OpenAI-compatible server for every prompt that fits (greedy, one attempt).

Raw completions are saved first; turning them into score candidates is a separate,
deterministic step (`extract`) so it can be re-run without the GPU.

  # server (inference env):  .venv-vllm/bin/vllm serve models/llm4decompile-9b-v2 --max-model-len 4096
  python -m gamedecomp.generate run runs/prompts/doom-gcc-O0.jsonl --model models/llm4decompile-9b-v2 \
      --out runs/9b-v2/doom-gcc-O0.raw.jsonl
  python -m gamedecomp.generate extract runs/9b-v2/doom-gcc-O0.raw.jsonl --out runs/9b-v2/doom-gcc-O0.cand.jsonl

Extraction: the target's definition is the function_definition named like the
original (tree-sitter); anything else the model wrote (includes, helpers, a main)
is discarded. No definition with that name -> text=None, reason=no_function.
"""
from __future__ import annotations

import argparse
import json
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from gamedecomp.context import _declarator_name as decl_name
from gamedecomp.dwarf_funcs import _defs_in_bytes
from gamedecomp.join import load
from gamedecomp.prompts import MAX_TOKENS


def complete(url: str, model: str, prompt: str, max_tokens: int, timeout: float = 600,
             temperature: float = 0.0, top_p: float = 1.0, seed: int | None = None) -> dict:
    req_body = {"model": model, "prompt": prompt, "max_tokens": max_tokens,
                "temperature": temperature, "top_p": top_p, "n": 1}
    if seed is not None:                            # per-request seed: sampled retries are reproducible
        req_body["seed"] = seed
    body = json.dumps(req_body).encode()
    req = urllib.request.Request(f"{url}/v1/completions", body, {"Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        out = json.load(resp)
    ch = out["choices"][0]
    return {"completion": ch["text"], "finish_reason": ch["finish_reason"],
            "completion_tokens": out["usage"]["completion_tokens"]}


def run(a):
    rows = [r for r in load(a.prompts) if r["fits"]]
    done = {}
    if Path(a.out).exists():                        # resume after a crash
        done = {(r["decl_file"], r["name"]): r for r in load(a.out)}
    todo = [r for r in rows if (r["decl_file"], r["name"]) not in done]
    print(f"{len(rows)} prompts, {len(done)} already done, {len(todo)} to go")

    def one(r):
        res = complete(a.url, a.model, r["prompt"], MAX_TOKENS - r["prompt_tokens"])
        return {"name": r["name"], "decl_file": r["decl_file"], "decl_line": r["decl_line"], **res}

    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    with open(a.out, "a") as f, ThreadPoolExecutor(a.concurrency) as ex:
        for i, res in enumerate(ex.map(one, todo), 1):
            f.write(json.dumps(res) + "\n"); f.flush()
            if i % 50 == 0:
                print(f"  {i}/{len(todo)}")


def extract_function(completion: str, name: str) -> str | None:
    src = completion.encode("latin-1", errors="replace")
    for d in _defs_in_bytes(src, "out.c"):
        nm = decl_name(d.child_by_field_name("declarator"))
        if nm is not None and src[nm.start_byte:nm.end_byte].decode() == name:
            return src[d.start_byte:d.end_byte].decode("latin-1")
    return None


def extract(a):
    n = found = 0
    with open(a.out, "w") as f:
        for r in load(a.raw):
            text = extract_function(r["completion"], r["name"])
            n += 1; found += text is not None
            f.write(json.dumps({"name": r["name"], "decl_file": r["decl_file"], "decl_line": r["decl_line"],
                                "text": text, "reason": None if text else "no_function",
                                "finish_reason": r["finish_reason"]}) + "\n")
    print(f"{a.out}: target function found in {found}/{n} completions")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run")
    r.add_argument("prompts")
    r.add_argument("--model", required=True, help="model name as served by vLLM")
    r.add_argument("--url", default="http://localhost:8000")
    r.add_argument("--concurrency", type=int, default=32)
    r.add_argument("--out", required=True)
    e = sub.add_parser("extract")
    e.add_argument("raw")
    e.add_argument("--out", required=True)
    a = ap.parse_args(argv)
    run(a) if a.cmd == "run" else extract(a)


if __name__ == "__main__":
    main()
