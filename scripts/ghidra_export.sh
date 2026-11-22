#!/usr/bin/env bash
# Decompile every function of a (stripped) binary with Ghidra headless -> JSONL.
#   bash scripts/ghidra_export.sh data/builds/chocolate-doom/gcc-O2/chocolate-doom.stripped out.jsonl
# Join to DWARF records (src/gamedecomp/dwarf_funcs.py) on `offset`.
set -euo pipefail
cd "$(dirname "$0")/.."
BIN="$(realpath "$1")"; OUT="$(realpath -m "$2")"
PROJ="$(mktemp -d)"
# Seed function starts from .eh_frame: stripped binaries hide pointer-only functions from Ghidra.
SEEDS="$PROJ/seeds.txt"
.venv/bin/python -m gamedecomp.eh_frame "$BIN" > "$SEEDS"
tools/ghidra/support/analyzeHeadless "$PROJ" proj \
  -import "$BIN" \
  -scriptPath "$PWD/ghidra_scripts" \
  -postScript ExportDecompiled.java "$OUT" 60 "$SEEDS" \
  -deleteProject
rm -rf "$PROJ"
