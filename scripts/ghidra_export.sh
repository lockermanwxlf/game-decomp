#!/usr/bin/env bash
# Decompile every function of a (stripped) binary with Ghidra headless -> JSONL.
#   bash scripts/ghidra_export.sh data/builds/chocolate-doom/gcc-O2/chocolate-doom.stripped out.jsonl
# Join to DWARF records (src/gamedecomp/dwarf_funcs.py) on `offset`.
set -euo pipefail
cd "$(dirname "$0")/.."
BIN="$(realpath "$1")"; OUT="$(realpath -m "$2")"
PROJ="$(mktemp -d)"
tools/ghidra/support/analyzeHeadless "$PROJ" proj \
  -import "$BIN" \
  -scriptPath "$PWD/ghidra_scripts" \
  -postScript ExportDecompiled.java "$OUT" 60 \
  -deleteProject
rm -rf "$PROJ"
