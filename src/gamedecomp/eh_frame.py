"""List function start offsets from .eh_frame (survives `strip`).

Ghidra misses functions in stripped binaries that are only reached through
function pointers (callbacks, dispatch tables). Every function GCC/clang emit
with default unwind tables has an FDE whose initial_location is its entry, so
these offsets are used to seed Ghidra's function list. No symbols or DWARF
debug info are read, so this is information a real reverse engineer has too.

Output: one offset per line, relative to the ELF load base (same convention as
dwarf_funcs.py and ExportDecompiled.java).

Usage:
  python -m gamedecomp.eh_frame BINARY > seeds.txt
"""
from __future__ import annotations

import sys

from elftools.dwarf.callframe import FDE
from elftools.elf.elffile import ELFFile


def fde_starts(binary: str) -> list[int]:
    with open(binary, "rb") as fh:
        elf = ELFFile(fh)
        base = min(s["p_vaddr"] for s in elf.iter_segments() if s["p_type"] == "PT_LOAD")
        if elf.get_section_by_name(".eh_frame") is None:
            return []
        entries = elf.get_dwarf_info().EH_CFI_entries()
        return sorted({e.header["initial_location"] - base for e in entries if isinstance(e, FDE)})


def main(argv=None):
    argv = argv if argv is not None else sys.argv[1:]
    if len(argv) != 1:
        sys.exit(__doc__)
    for off in fde_starts(argv[0]):
        print(off)


if __name__ == "__main__":
    main()
