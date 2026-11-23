"""Run DWARF extraction, Ghidra export and the join over every training binary.

For data/builds/<port>/<cc>-<opt>/<binary> (built by gamedecomp.ports):
  data/train/<port>/<cc>-<opt>/<binary>.dwarf.jsonl    dwarf_funcs, source attached
  data/train/<port>/<cc>-<opt>/<binary>.ghidra.jsonl   scripts/ghidra_export.sh
  data/train/<port>/<cc>-<opt>/<binary>.joined.jsonl   join, game-code paths only

Each step skips outputs that already exist, so a crash costs only the binary in
flight. Join rates are printed per binary and written to data/train/join_report.tsv.

  python -m gamedecomp.trainprep all ioq3 yquake2 --opt O0 O1 O2 O3 --ghidra-jobs 6
"""
from __future__ import annotations

import argparse
import json
import subprocess
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor
from pathlib import Path

from gamedecomp import dwarf_funcs, ports
from gamedecomp.join import join, load

REPO = Path(__file__).resolve().parents[2]
OUT = REPO / "data/train"


def binaries(port: ports.Port, cc: str, opt: str):
    build = REPO / "data/builds" / port.name / f"{cc}-{opt}"
    for rel in port.binaries:
        name = rel.removeprefix("None/").removeprefix("release/").replace("/", "_")
        yield build / name, OUT / port.name / f"{cc}-{opt}" / name


def do_dwarf(job):
    binary, stem, src = job
    out = Path(f"{stem}.dwarf.jsonl")
    if not out.exists():
        out.parent.mkdir(parents=True, exist_ok=True)
        tmp = out.with_suffix(".tmp")
        dwarf_funcs.main([str(binary), "--src-root", str(src), "--out", str(tmp), "--with-source"])
        tmp.rename(out)
    return str(out)


def do_ghidra(job):
    binary, stem = job
    out = Path(f"{stem}.ghidra.jsonl")
    if out.exists():
        return str(out), 0
    tmp = Path(f"{stem}.ghidra.tmp")
    log = Path(f"{stem}.ghidra.log")
    with open(log, "w") as lf:
        rc = subprocess.run(["bash", str(REPO / "scripts/ghidra_export.sh"), f"{binary}.stripped", str(tmp)],
                            stdout=lf, stderr=subprocess.STDOUT).returncode
    if rc == 0 and tmp.exists():
        tmp.rename(out)
    return str(out), rc


def do_join(port: ports.Port, stem: Path) -> dict:
    dwarf = [d for d in load(f"{stem}.dwarf.jsonl") if port.is_game_code(d["decl_file"])]
    ghidra = load(f"{stem}.ghidra.jsonl")
    joined, unmatched = join(dwarf, ghidra)
    with open(f"{stem}.joined.jsonl", "w") as f:
        for j in joined:
            f.write(json.dumps(j) + "\n")
    n = len(joined) + len(unmatched)
    return {"binary": str(stem.relative_to(OUT)), "out_of_line": n, "matched": len(joined),
            "rate": round(100 * len(joined) / max(n, 1), 1),
            "decompile_failed": sum(j["pseudo_c"] is None for j in joined)}


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("step", choices=["dwarf", "ghidra", "join", "all"])
    ap.add_argument("ports", nargs="+")
    ap.add_argument("--cc", default="gcc")
    ap.add_argument("--opt", nargs="+", default=["O0", "O1", "O2", "O3"])
    ap.add_argument("--ghidra-jobs", type=int, default=6)
    a = ap.parse_args(argv)
    todo = [(ports.get(p), opt, b, s) for p in a.ports for opt in a.opt for b, s in binaries(ports.get(p), a.cc, opt)]

    if a.step in ("dwarf", "all"):
        with ProcessPoolExecutor(8) as ex:
            for out in ex.map(do_dwarf, [(b, s, p.src) for p, _, b, s in todo]):
                print("dwarf", out, flush=True)
    if a.step in ("ghidra", "all"):
        with ThreadPoolExecutor(a.ghidra_jobs) as ex:
            for out, rc in ex.map(do_ghidra, [(b, s) for _, _, b, s in todo]):
                print("ghidra", out, "FAILED rc=%d" % rc if rc else "ok", flush=True)
    if a.step in ("join", "all"):
        rows = [do_join(p, s) for p, _, _, s in todo]
        with open(OUT / "join_report.tsv", "w") as f:
            f.write("binary\tout_of_line\tmatched\trate\tdecompile_failed\n")
            for r in rows:
                f.write("\t".join(str(r[k]) for k in ("binary", "out_of_line", "matched", "rate", "decompile_failed")) + "\n")
                print("join", *r.values(), flush=True)


if __name__ == "__main__":
    main()
