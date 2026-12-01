"""Rejection-sampling fine-tuning (H4, docs/PLAN.md): sample, verify on the TRAINING games, keep exact matches.

Verification never touches the test sets. For a training pair (port, opt, binary, func_key):
  1. find the compile command of func_key's source file for that binary (`ninja -t compdb` in the
     port's build dir, data/builds/<port>/gcc-<opt>/cmake);
  2. compile the file twice with that command, minus LTO (-flto objects hold no machine code) and
     plus -ffunction-sections (one section per function): once unchanged (reference), once with the
     function replaced by the candidate (splice.py, original static/inline restored, no Ghidra prelude);
  3. disassemble the function's section with relocations (objdump -dr) and normalize: addresses
     dropped, every relocation target named (so a call to the wrong function never matches);
  4. exact = identical normalized instruction lists; sim = instruction edit similarity (asm.py).
Both sides use the same compiler and flags, so exact => the candidate compiles to the same code.
The temporary file lives in a scratch dir; `-iquote <original dir>` keeps "x.h" includes working.

  python -m gamedecomp.rfs check  --n 300                     # originals must verify (sanity)
  python -m gamedecomp.rfs sample --n 500 --k 4 --out runs/rfs/pilot.samples.jsonl   (vLLM serving game2)
  python -m gamedecomp.rfs verify runs/rfs/pilot.samples.jsonl --out runs/rfs/pilot.verified.jsonl
  python -m gamedecomp.rfs build runs/rfs/full.samples.jsonl runs/rfs/full.verified.jsonl --out data/pairs-rfs
    -> train.jsonl: every training pair; target = the lowest-index exact sample (static stripped, as in v2)
       where one exists, else the original target. val.jsonl = data/pairs-v2/val.jsonl unchanged.
"""
from __future__ import annotations

import argparse
import json
import os
import random
import re
import shlex
import subprocess
import tempfile
import urllib.request
from collections import Counter, defaultdict
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor
from functools import lru_cache
from pathlib import Path

from gamedecomp.asm import similarity
from gamedecomp.generate import extract_function
from gamedecomp.join import load
from gamedecomp.pairs import LINKAGE, strip_static
from gamedecomp.prompts import MAX_TOKENS
from gamedecomp.splice import splice_text

REPO = Path(__file__).resolve().parents[2]
PAIRS = REPO / "data/pairs-v2/train.jsonl"
TARGET_DIR = {  # binary (as in the pairs file) -> CMake target dir of its objects
    ("ioq3", "ioquake3"): "ioquake3.dir", ("ioq3", "baseq3_qagame.so"): "qagame_baseq3.dir",
    ("ioq3", "baseq3_ui.so"): "ui_baseq3.dir", ("ioq3", "baseq3_cgame.so"): "cgame_baseq3.dir",
    ("ioq3", "renderer_opengl1.so"): "renderer_opengl1.dir", ("ioq3", "renderer_opengl2.so"): "renderer_opengl2.dir",
    ("yquake2", "quake2"): "quake2.dir", ("yquake2", "baseq2_game.so"): "game.dir",
    ("yquake2", "ref_gl1.so"): "ref_gl1.dir", ("yquake2", "ref_gl3.so"): "ref_gl3.dir",
    ("yquake2", "ref_soft.so"): "ref_soft.dir",
}
INSN = re.compile(r"^\s*[0-9a-f]+:\s+(.*?)\s*$")
RELOC = re.compile(r"^\s*[0-9a-f]+:\s+(R_\S+)\s+(\S+)")
ADDR_OPERAND = re.compile(r"\b[0-9a-f]+ <[^>]+>")


# ---------- compile + disassemble ----------

@lru_cache(maxsize=None)
def compdb(port: str, opt: str) -> dict:
    bdir = REPO / f"data/builds/{port}/gcc-{opt}/cmake"
    out = subprocess.run(["ninja", "-t", "compdb"], cwd=bdir, capture_output=True, text=True, check=True).stdout
    return {(e["file"], e["output"].split("/")[1] if e["output"].startswith("CMakeFiles/") else ""): e
            for e in json.loads(out)}


@lru_cache(maxsize=None)
def decl_lines(port: str, opt: str, binary: str) -> dict:
    f = REPO / f"data/train/{port}/gcc-{opt}/{binary}.joined.jsonl"
    return {(r["decl_file"], r["name"]): (r["decl_line"], r["source"]) for r in load(f)}


def restore_linkage(candidate: str, original: str) -> str:
    """Put the original definition's static/inline keywords back on the candidate.

    v2 training targets have them stripped (pairs.strip_static) because they break splicing into
    Doom; but linkage changes code generation (a static function can get a private calling
    convention), so on the training games both sides must have the original linkage."""
    kws = [m.group(1) for m in LINKAGE.finditer(original.partition("(")[0])]
    return (" ".join(kws) + " " + strip_static(candidate)) if kws else candidate


def compile_args(port: str, opt: str, binary: str, src_file: Path, tmp_c: Path, tmp_o: Path) -> tuple[list, str]:
    e = compdb(port, opt)[(str(src_file), TARGET_DIR[(port, binary)])]
    args, out, skip = [], [], 0
    for a in shlex.split(e["command"]):
        if skip:
            skip -= 1
            continue
        if a in ("-MT", "-MF", "-o"):
            skip = 1
            continue
        if a in ("-MD", "-c", "-fno-fat-lto-objects") or a.startswith("-flto") or a == str(src_file):
            continue
        out.append(a)
    args = out + ["-ffunction-sections", "-w", "-iquote", str(src_file.parent), "-c", str(tmp_c), "-o", str(tmp_o)]
    return args, e["directory"]


def function_sections(obj: Path, name: str) -> list[str]:
    secs = subprocess.run(["objdump", "-h", "-w", str(obj)], capture_output=True, text=True, check=True).stdout
    names = [ln.split()[1] for ln in secs.splitlines() if ln.strip()[:1].isdigit()]
    exact = [s for s in names if s == f".text.{name}"]
    clones = [s for s in names if s.startswith(f".text.{name}.") and not s.endswith(".cold")]
    return exact or clones


def disasm(obj: Path, section: str) -> list[str]:
    out = subprocess.run(["objdump", "-d", "-r", "-w", "--no-show-raw-insn", "-j", section, str(obj)],
                         capture_output=True, text=True, check=True).stdout
    insns = []
    for line in out.splitlines():
        r = RELOC.match(line)
        if r and insns:                                   # name what the previous instruction refers to
            insns[-1] += f" @{r.group(2)}"
            continue
        m = INSN.match(line)
        if m and m.group(1) and not m.group(1).startswith("(bad)"):
            insns.append(re.sub(r"\s+", " ", ADDR_OPERAND.sub("<T>", m.group(1))).strip())
    return insns


def compile_function(port, opt, binary, src_file: Path, content: bytes, name: str, tmp: Path):
    """-> (ok, error text, normalized insns or None)."""
    tmp_c, tmp_o = tmp / src_file.name, tmp / (src_file.name + ".o")
    tmp_c.write_bytes(content)
    tmp_o.unlink(missing_ok=True)
    args, cwd = compile_args(port, opt, binary, src_file, tmp_c, tmp_o)
    p = subprocess.run(args, cwd=cwd, capture_output=True, text=True)
    if p.returncode != 0:
        return False, p.stderr, None
    secs = function_sections(tmp_o, name)
    if len(secs) != 1:
        return True, f"function sections: {secs}", None
    return True, "", disasm(tmp_o, secs[0])


@lru_cache(maxsize=4096)
def reference(port, opt, binary, decl_file, name):
    src_file = REPO / "data/src" / port / decl_file
    with tempfile.TemporaryDirectory() as t:
        ok, err, insns = compile_function(port, opt, binary, src_file, src_file.read_bytes(), name, Path(t))
    return insns if ok else None


def verify_one(job: dict) -> dict:
    """job: pair fields + candidate `text`. Returns {compiles, exact, sim, status}."""
    port, opt, binary = job["game"], job["opt"], job["binary"]
    decl_file, name = job["func_key"].split("::")
    base = {"id": job["id"], "sample": job.get("sample")}
    if (str(REPO / "data/src" / port / decl_file), TARGET_DIR[(port, binary)]) not in compdb(port, opt):
        return {**base, "status": "no_reference", "compiles": None, "exact": None, "sim": None}  # e.g. defined in a .h
    ref = reference(port, opt, binary, decl_file, name)
    if ref is None:
        return {**base, "status": "no_reference", "compiles": None, "exact": None, "sim": None}
    if not job.get("text"):
        return {**base, "status": "no_function", "compiles": False, "exact": False, "sim": 0.0}
    src_file = REPO / "data/src" / port / decl_file
    line, original = decl_lines(port, opt, binary).get((decl_file, name), (0, ""))
    # no Ghidra prelude here: its typedefs (e.g. `code`) clash with some training files' globals,
    # and a sample that needs Ghidra types is not one we want to train on anyway
    new = splice_text(src_file.read_bytes(), decl_file, name, line, restore_linkage(job["text"], original))
    if new is None:
        return {**base, "status": "splice_failed", "compiles": None, "exact": None, "sim": None}
    with tempfile.TemporaryDirectory() as t:
        ok, err, insns = compile_function(port, opt, binary, src_file, new, name, Path(t))
    if not ok:
        first = next((ln for ln in err.splitlines() if "error" in ln), err.strip()[:200])
        return {**base, "status": "compile_error", "compiles": False, "exact": False, "sim": 0.0, "error": first[:300]}
    if insns is None:
        return {**base, "status": "no_section", "compiles": True, "exact": False, "sim": 0.0, "error": err}
    return {**base, "status": "ok", "compiles": True, "exact": insns == ref, "sim": round(similarity(insns, ref), 4)}


def run_verify(jobs: list[dict], workers: int) -> list[dict]:
    jobs = sorted(jobs, key=lambda j: (j["game"], j["opt"], j["binary"], j["func_key"]))  # warm per-worker caches
    with ProcessPoolExecutor(workers) as ex:
        return list(ex.map(verify_one, jobs, chunksize=8))


# ---------- sampling ----------

def pilot_pairs(n: int, seed: int) -> list[dict]:
    rows = [dict(r, id=i) for i, r in enumerate(load(PAIRS))]
    random.Random(seed).shuffle(rows)
    return rows[:n]


def sample_pair(url: str, model: str, r: dict, k: int, temperature: float) -> list[dict]:
    budget = MAX_TOKENS - r["prompt_tokens"]
    outs = []
    for n, temp in ((1, 0.0), (k - 1, temperature)):          # 1 greedy + (k-1) sampled
        if n <= 0:
            continue
        body = json.dumps({"model": model, "prompt": r["prompt"], "max_tokens": budget, "n": n,
                           "temperature": temp, "top_p": 1.0 if temp == 0 else 0.95, "seed": r["id"]}).encode()
        req = urllib.request.Request(f"{url}/v1/completions", body, {"Content-Type": "application/json"})
        with urllib.request.urlopen(req, timeout=900) as resp:
            outs += [(temp, c["text"], c["finish_reason"]) for c in json.load(resp)["choices"]]
    name = r["func_key"].split("::")[1]
    return [{"id": r["id"], "sample": j, "temperature": t, "finish_reason": fr,
             "text": extract_function(c, name)} for j, (t, c, fr) in enumerate(outs)]


def summarize(pairs: dict, ver: list[dict]) -> dict:
    by = defaultdict(list)
    for v in ver:
        by[v["id"]].append(v)
    rows = []
    for pid, vs in by.items():
        p = pairs[pid]
        rows.append((p["game"], p["opt"], any(v["exact"] for v in vs), any(v["compiles"] for v in vs),
                     any(v["exact"] for v in vs if v["sample"] == 0), all(v["status"] == "no_reference" for v in vs)))
    out = {"pairs": len(rows), "unverifiable": sum(r[5] for r in rows)}
    ok = [r for r in rows if not r[5]]
    out["any_exact"] = sum(r[2] for r in ok); out["greedy_exact"] = sum(r[4] for r in ok)
    out["any_compiles"] = sum(r[3] for r in ok); out["verifiable"] = len(ok)
    out["by_opt"] = {o: f"{sum(r[2] for r in ok if r[1] == o)}/{sum(1 for r in ok if r[1] == o)}"
                     for o in ("O0", "O1", "O2", "O3")}
    out["by_game"] = {g: f"{sum(r[2] for r in ok if r[0] == g)}/{sum(1 for r in ok if r[0] == g)}"
                      for g in ("ioq3", "yquake2")}
    out["status"] = dict(Counter(v["status"] for v in ver))
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("check"); c.add_argument("--n", type=int, default=300); c.add_argument("--seed", type=int, default=1)
    c.add_argument("--workers", type=int, default=18)
    s = sub.add_parser("sample"); s.add_argument("--n", type=int, default=500); s.add_argument("--k", type=int, default=4)
    s.add_argument("--seed", type=int, default=0); s.add_argument("--temperature", type=float, default=0.8)
    s.add_argument("--model", default="game2"); s.add_argument("--url", default="http://localhost:8000")
    s.add_argument("--concurrency", type=int, default=16); s.add_argument("--out", required=True)
    b = sub.add_parser("build"); b.add_argument("samples"); b.add_argument("verified"); b.add_argument("--out", required=True)
    v = sub.add_parser("verify"); v.add_argument("samples"); v.add_argument("--out", required=True)
    v.add_argument("--workers", type=int, default=18)
    a = ap.parse_args(argv)
    pairs = {i: dict(r, id=i) for i, r in enumerate(load(PAIRS))}

    if a.cmd == "check":            # the original (static-stripped) targets must verify as exact
        rows = pilot_pairs(a.n, a.seed)
        res = run_verify([dict(r, sample=0, text=r["target_source"]) for r in rows], a.workers)
        print(json.dumps(summarize(pairs, res), indent=1))
        for r in [x for x in res if x["status"] not in ("ok", "no_reference") or x["exact"] is False][:12]:
            p = pairs[r["id"]]
            print(p["game"], p["opt"], p["func_key"], r["status"], r.get("sim"), (r.get("error") or "")[:160])
    elif a.cmd == "sample":
        rows = pilot_pairs(a.n, a.seed)
        done = {json.loads(l)["id"] for l in open(a.out)} if Path(a.out).exists() else set()
        todo = [r for r in rows if r["id"] not in done]
        print(f"{len(rows)} pairs, {len(done)} done, {len(todo)} to go", flush=True)
        Path(a.out).parent.mkdir(parents=True, exist_ok=True)
        with open(a.out, "a") as f, ThreadPoolExecutor(a.concurrency) as ex:
            for i, outs in enumerate(ex.map(lambda r: sample_pair(a.url, a.model, r, a.k, a.temperature), todo), 1):
                for o in outs:
                    f.write(json.dumps(o) + "\n")
                f.flush()
                if i % 50 == 0:
                    print(f"  {i}/{len(todo)}", flush=True)
    elif a.cmd == "build":
        text = {(x["id"], x["sample"]): x["text"] for x in load(a.samples)}
        best = {}
        for v in load(a.verified):
            if v["exact"] and (v["id"] not in best or v["sample"] < best[v["id"]]):
                best[v["id"]] = v["sample"]
        out = Path(a.out); out.mkdir(parents=True, exist_ok=True)
        n_self = Counter()
        with open(out / "train.jsonl", "w") as f:
            for i, r in pairs.items():
                r = {k: v for k, v in r.items() if k != "id"}
                if i in best:
                    r["target_source"], r["rfs_sample"] = strip_static(text[(i, best[i])]), best[i]
                    n_self[r["opt"]] += 1
                f.write(json.dumps(r) + "\n")
        (out / "val.jsonl").write_text((REPO / "data/pairs-v2/val.jsonl").read_text())
        stats = {"pairs": len(pairs), "self_generated": sum(n_self.values()), "by_opt": dict(n_self)}
        (out / "stats.json").write_text(json.dumps(stats, indent=1))
        print(json.dumps(stats))
    else:
        samples = load(a.samples)
        res = run_verify([dict(pairs[s["id"]], sample=s["sample"], text=s["text"]) for s in samples], a.workers)
        with open(a.out, "w") as f:
            for r in res:
                f.write(json.dumps(r) + "\n")
        summ = summarize(pairs, res)
        Path(a.out).with_suffix(".summary.json").write_text(json.dumps(summ, indent=1))
        print(json.dumps(summ, indent=1))


if __name__ == "__main__":
    main()
