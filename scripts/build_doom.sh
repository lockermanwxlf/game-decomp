#!/usr/bin/env bash
# Build Chocolate Doom (test set) for every compiler x opt level, with DWARF, plus a stripped copy.
#   bash scripts/build_doom.sh [O0 O1 O2 O3]
# Output: data/builds/chocolate-doom/<cc>-<opt>/{chocolate-doom, chocolate-doom.stripped}
# Flags, the demo oracle (harness/doom/statehash.c) and the WSL PATH fix live in
# src/gamedecomp/doom_build.py, shared with the splice workspaces.
# Verified 2026-11-22: gcc 15.2 / clang 21.1.8 at -O0/-O2 (Ubuntu 26.04); earlier gcc 13 / Ubuntu 24.04.
set -euo pipefail
cd "$(dirname "$0")/.."
OPTS=("${@:-O0 O1 O2 O3}"); OPTS=(${OPTS[*]})
.venv/bin/python -m gamedecomp.doom_build --cc gcc clang --opt "${OPTS[@]}"
