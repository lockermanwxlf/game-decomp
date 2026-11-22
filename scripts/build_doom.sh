#!/usr/bin/env bash
# Build Chocolate Doom (test set) for every compiler x opt level, with DWARF, plus a stripped copy.
#   bash scripts/build_doom.sh [O0 O1 O2 O3]
# Output: data/builds/chocolate-doom/<cc>-<opt>/{chocolate-doom, chocolate-doom.stripped}
# Verified 2026-11-22 for gcc -O0/-O2 (gcc 13, Ubuntu 24.04) and gcc/clang -O0/-O2 (gcc 15, clang 21, Ubuntu 26.04).
# Flags must match gamedecomp.splice.c_flags.
set -euo pipefail
cd "$(dirname "$0")/.."
# WSL appends Windows dirs (/mnt/c/...) to PATH; CMake probing them makes configure ~60x slower.
PATH="$(echo "$PATH" | tr : '\n' | grep -v '^/mnt/' | paste -sd:)"
SRC=data/src/chocolate-doom
SRC_ABS="$(realpath "$SRC")"
OPTS=("${@:-O0 O1 O2 O3}"); OPTS=(${OPTS[*]})

for cc in gcc clang; do
  for opt in "${OPTS[@]}"; do
    out="data/builds/chocolate-doom/$cc-$opt"
    bdir="$out/cmake"
    # FluidSynth (MIDI) is disabled: its CMake config is broken on some Ubuntu installs and it isn't needed.
    # -fmacro-prefix-map: __FILE__ becomes relative, so the binary doesn't depend on where the tree lives
    # (splice workspaces are copies elsewhere and must rebuild byte-identical).
    cmake -S "$SRC" -B "$bdir" -G Ninja \
      -DCMAKE_C_COMPILER="$cc" \
      -DCMAKE_BUILD_TYPE=None \
      -DCMAKE_C_FLAGS="-$opt -g -fno-omit-frame-pointer -fmacro-prefix-map=$SRC_ABS/=" \
      -DCMAKE_DISABLE_FIND_PACKAGE_FluidSynth=ON >/dev/null
    cmake --build "$bdir" --target chocolate-doom >/dev/null
    cp "$bdir/src/chocolate-doom" "$out/chocolate-doom"
    strip -R .note.gnu.build-id -o "$out/chocolate-doom.stripped" "$out/chocolate-doom"
    echo "built $out"
  done
done
