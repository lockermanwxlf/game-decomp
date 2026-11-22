"""Per-function normalized disassembly and edit similarity (evaluation metric b).

A function's instructions come from objdump over its .symtab range in an
unstripped build. Normalization removes everything that moves when unrelated
code changes size: instruction addresses, absolute targets and RIP displacements.
  call 1a2b <P_Random>          -> call <P_Random>
  mov 0x1234(%rip),%eax # <gametic>  -> mov <gametic>,%eax
  jmp 5678 <G_Ticker+0x2a>      -> jmp <.L>     (branch inside the same function)
Similarity = 1 - Levenshtein(instructions) / max(len): instruction-level edit distance.
"""
from __future__ import annotations

import re
import subprocess

from elftools.elf.elffile import ELFFile
from elftools.elf.sections import SymbolTableSection

LINE = re.compile(r"^\s*[0-9a-f]+:\s*(.*?)\s*$")
TARGET = re.compile(r"\b[0-9a-f]+ <([^>]+)>")             # "1a2b <sym+0x10>" (call/jmp operand)
RIP = re.compile(r"-?0x[0-9a-f]+\(%rip\)")
COMMENT = re.compile(r"\s*#\s*[0-9a-f]+ <([^>]+)>\s*$")


def func_ranges(binary: str, name: str) -> list[tuple[int, int]]:
    """[(start, end)] of every FUNC symbol called `name` (statics may repeat).

    If there is none, fall back to GCC clones (`name.isra.0`, `name.constprop.0`, ...):
    at -O2 a static function's only out-of-line copy can be a clone. `.cold` parts are
    never used, they are not the function's entry.
    """
    exact, clones = [], []
    with open(binary, "rb") as fh:
        elf = ELFFile(fh)
        for sec in elf.iter_sections():
            if isinstance(sec, SymbolTableSection):
                for s in sec.iter_symbols():
                    if s["st_info"]["type"] != "STT_FUNC" or not s["st_size"]:
                        continue
                    span = (s["st_value"], s["st_value"] + s["st_size"])
                    if s.name == name:
                        exact.append(span)
                    elif s.name.startswith(name + ".") and not s.name.endswith(".cold"):
                        clones.append(span)
    return exact or clones


def normalize(insn: str, self_name: str) -> str:
    m = COMMENT.search(insn)
    if m:                                    # RIP-relative data: name the symbol, drop the displacement
        insn = RIP.sub(f"<{m.group(1)}>", insn[:m.start()])
    def tgt(t):
        sym = t.group(1)
        return "<.L>" if sym.split("+")[0] == self_name else f"<{sym}>"
    insn = TARGET.sub(tgt, insn)
    return re.sub(r"\s+", " ", insn).strip()


def function_asm(binary: str, name: str) -> list[str] | None:
    """Normalized instructions of `name`, or None if it has no out-of-line copy (e.g. inlined)."""
    ranges = func_ranges(binary, name)
    if len(ranges) != 1:
        return None
    lo, hi = ranges[0]
    out = subprocess.run(["objdump", "-d", "-w", "--no-show-raw-insn",
                          f"--start-address={lo}", f"--stop-address={hi}", binary],
                         capture_output=True, text=True, check=True).stdout
    insns = []
    for line in out.splitlines():
        m = LINE.match(line)
        if m and m.group(1) and not m.group(1).startswith("(bad)"):
            insns.append(normalize(m.group(1), name))
    return insns


def levenshtein(a: list[str], b: list[str]) -> int:
    if len(a) < len(b):
        a, b = b, a
    prev = list(range(len(b) + 1))
    for i, x in enumerate(a, 1):
        cur = [i]
        for j, y in enumerate(b, 1):
            cur.append(min(prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (x != y)))
        prev = cur
    return prev[-1]


def similarity(a: list[str], b: list[str]) -> float:
    if not a and not b:
        return 1.0
    return 1 - levenshtein(a, b) / max(len(a), len(b))
