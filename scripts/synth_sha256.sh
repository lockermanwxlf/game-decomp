#!/usr/bin/env bash
# sha256 of the frozen synthetic test game: sha256sum of every file (sorted by
# name, build products excluded by synth/lanternfall/.gitignore), hashed again.
#   bash scripts/synth_sha256.sh
set -euo pipefail
cd "$(dirname "$0")/../synth/lanternfall"
LC_ALL=C ls -1 | grep -vE '\.(o|gcda|gcno)$|^lanternfall$' | LC_ALL=C sort | xargs sha256sum | sha256sum | cut -d' ' -f1
