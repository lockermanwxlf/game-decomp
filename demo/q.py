"""Query tool for the reverse-engineering demo agent.

The agent's ONLY way to see the program: a stripped binary plus Ghidra's raw export of it
(Ghidra's own FUN_/DAT_ names: no symbol renaming, no context block, no source). The target
and the log directory come from data/demo/active (written by the experimenter, not the agent);
no command takes a file path, so the agent cannot point this at anything else.

  demo/q help
  demo/q funcs [WORD]              list functions (address, size, signature), optionally filtered
  demo/q show FUNC                 Ghidra pseudo-C of a function (FUN_xxxxxxxx or hex address)
  demo/q callees FUNC              functions a function calls/references
  demo/q callers FUNC              functions whose pseudo-C references FUNC
  demo/q refs ADDR                 functions whose pseudo-C mentions a data address (DAT_/PTR_/hex)
  demo/q strings [WORD]            printable strings in read-only data, with addresses
  demo/q bytes ADDR [N]            N bytes (default 64) at a virtual address, hex + int32 view
  demo/q disasm FUNC               objdump of the function, with instruction bytes
  demo/q lift FUNC                 the game LoRA's C rendering of the function (if enabled)
  demo/q patch ADDR OLDHEX NEWHEX  record a byte patch (checks OLDHEX is there; does not modify the binary)
  demo/q patches                   show recorded patches
"""
from __future__ import annotations

import json
import re
import subprocess
import sys
import time
from pathlib import Path

from elftools.elf.elffile import ELFFile

REPO = Path(__file__).resolve().parent.parent
ACTIVE = json.loads((REPO / "data/demo/active").read_text())   # {"target": dir, "run": dir, "lift": bool}
TARGET = REPO / ACTIVE["target"]
RUN = REPO / ACTIVE["run"]
BIN = TARGET / "binary.stripped"
FUNCS = [json.loads(l) for l in open(TARGET / "ghidra.jsonl")]
BY_NAME = {f["name"]: f for f in FUNCS}
BY_ENTRY = {f["entry"]: f for f in FUNCS}
TOKEN = re.compile(r"\b(?:FUN|DAT|PTR_DAT|PTR_FUN|LAB|s_\w+?)_([0-9a-f]{8})\b")
FUNTOK = re.compile(r"\bFUN_[0-9a-f]{8}\b")
MAXOUT = 12000
BASE = FUNCS[0]["entry"] - FUNCS[0]["offset"]   # Ghidra image base; all addresses shown are Ghidra's


def find(ref: str) -> dict:
    if ref in BY_NAME:
        return BY_NAME[ref]
    try:
        a = int(ref.removeprefix("FUN_"), 16)
    except ValueError:
        sys.exit(f"no function {ref!r}")
    for f in FUNCS:
        if f["entry"] <= a < f["entry"] + max(f["size"], 1):
            return f
    sys.exit(f"no function contains {ref}")


def signature(f: dict) -> str:
    for line in f["c"].splitlines():
        if line.strip() and not line.startswith("/*"):
            return line.strip()
    return f["name"]


def elf_read(va: int, n: int) -> tuple[bytes, str]:
    va -= BASE
    with open(BIN, "rb") as fh:
        elf = ELFFile(fh)
        for s in elf.iter_sections():
            a, size = s["sh_addr"], s["sh_size"]
            if a and a <= va < a + size:
                if s["sh_type"] == "SHT_NOBITS":
                    return b"", f"{s.name} (zero-initialized at load, no bytes in the file)"
                fh.seek(s["sh_offset"] + va - a)
                return fh.read(min(n, a + size - va)), s.name
    return b"", "not in any section"


def file_offset(va: int) -> int:
    va -= BASE
    with open(BIN, "rb") as fh:
        for seg in ELFFile(fh).iter_segments():
            if seg["p_type"] == "PT_LOAD" and seg["p_vaddr"] <= va < seg["p_vaddr"] + seg["p_filesz"]:
                return seg["p_offset"] + va - seg["p_vaddr"]
    sys.exit(f"{va:#x} is not file-backed")


def cmd(argv: list[str]) -> str:
    c, args = (argv[0], argv[1:]) if argv else ("help", [])
    if c == "help":
        return __doc__
    if c == "funcs":
        rows = [f"{f['entry']:#x} {f['size']:6d}  {signature(f)}" for f in FUNCS
                if not args or args[0].lower() in f["c"].lower()]
        return f"{len(rows)} functions\n" + "\n".join(rows)
    if c == "show":
        return find(args[0])["c"]
    if c == "callees":
        f = find(args[0])
        names = sorted(set(FUNTOK.findall(f["c"])) - {f["name"]})
        return "\n".join(f"{n}  {signature(BY_NAME[n]) if n in BY_NAME else ''}" for n in names) or "(none)"
    if c == "callers":
        n = find(args[0])["name"]
        hits = [g for g in FUNCS if g["name"] != n and re.search(rf"\b{n}\b", g["c"])]
        return "\n".join(signature(g) for g in hits) or "(none)"
    if c == "refs":
        a = int(args[0].split("_")[-1], 16)
        pat = re.compile(rf"\b\w*_{a:08x}\b|\b0x{a:x}\b")
        hits = [g for g in FUNCS if pat.search(g["c"])]
        return "\n".join(f"{signature(g)}\n    " + "\n    ".join(
            l.strip() for l in g["c"].splitlines() if pat.search(l))[:600] for g in hits) or "(none)"
    if c == "strings":
        out = []
        with open(BIN, "rb") as fh:
            elf = ELFFile(fh)
            for s in elf.iter_sections():
                if s.name not in (".rodata", ".data"):
                    continue
                data = s.data()
                for m in re.finditer(rb"[\x20-\x7e]{4,}", data):
                    txt = m.group().decode()
                    if not args or args[0].lower() in txt.lower():
                        out.append(f"{BASE + s['sh_addr'] + m.start():#x}  {txt!r}")
        return f"{len(out)} strings\n" + "\n".join(out)
    if c == "bytes":
        va, n = int(args[0].split("_")[-1], 16), int(args[1]) if len(args) > 1 else 64
        b, sec = elf_read(va, min(n, 1024))
        lines = [f"{va:#x} in {sec}"]
        for i in range(0, len(b), 16):
            chunk = b[i:i + 16]
            ints = [int.from_bytes(chunk[j:j + 4], "little", signed=True) for j in range(0, len(chunk) - 3, 4)]
            lines.append(f"{va + i:#x}  {chunk.hex(' '):<48}  int32: {ints}")
        return "\n".join(lines)
    if c == "disasm":
        f = find(args[0])
        r = subprocess.run(["objdump", "-d", "-w", f"--adjust-vma={BASE:#x}", f"--start-address={f['entry']:#x}",
                            f"--stop-address={f['entry'] + f['size']:#x}", str(BIN)],
                           capture_output=True, text=True)
        return "\n".join(re.sub(r" <[^>]*>", "", l) for l in r.stdout.splitlines() if re.match(r"\s+[0-9a-f]+:", l))
    if c == "lift":
        if not ACTIVE.get("lift"):
            return "lift is not available in this run"
        f = find(args[0])
        prompt = "# This is the assembly code:\n" + f["c"].strip() + "\n# What is the source code?\n"
        import urllib.request
        req = urllib.request.Request("http://localhost:8000/v1/completions", headers={"Content-Type": "application/json"},
                                     data=json.dumps({"model": ACTIVE["lift_model"], "prompt": prompt,
                                                      "max_tokens": 2048, "temperature": 0}).encode())
        return json.load(urllib.request.urlopen(req, timeout=300))["choices"][0]["text"]
    if c == "patch":
        va, old, new = int(args[0], 16), bytes.fromhex(args[1]), bytes.fromhex(args[2])
        if len(old) != len(new):
            return "OLDHEX and NEWHEX must be the same length"
        got, sec = elf_read(va, len(old))
        if got != old:
            return f"bytes at {va:#x} are {got.hex()}, not {old.hex()}; nothing recorded"
        rec = {"va": va, "file_offset": file_offset(va), "old": old.hex(), "new": new.hex(), "section": sec}
        with open(RUN / "patches.jsonl", "a") as fh:
            fh.write(json.dumps(rec) + "\n")
        return f"recorded: {rec}"
    if c == "patches":
        p = RUN / "patches.jsonl"
        return p.read_text() if p.exists() else "(none)"
    return f"unknown command {c!r}\n" + __doc__


def main():
    RUN.mkdir(parents=True, exist_ok=True)
    try:
        out = cmd(sys.argv[1:])
    except SystemExit as e:
        out = str(e)
    except (IndexError, ValueError) as e:
        out = f"bad arguments ({e}); see: demo/q help"
    if len(out) > MAXOUT:
        out = out[:MAXOUT] + f"\n... [{len(out) - MAXOUT} more characters cut; narrow the query]"
    with open(RUN / "log.jsonl", "a") as fh:
        fh.write(json.dumps({"t": time.time(), "argv": sys.argv[1:], "out": out}) + "\n")
    print(out)


if __name__ == "__main__":
    main()
