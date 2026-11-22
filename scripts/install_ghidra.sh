#!/usr/bin/env bash
# Install Ghidra into tools/ghidra (needs JDK 25 from setup_wsl.sh; Ghidra 12.x requires Java 25).
#   bash scripts/install_ghidra.sh            # latest release
#   GHIDRA_TAG=Ghidra_12.2_build bash scripts/install_ghidra.sh
# Newest tag seen on 2026-11-22: Ghidra_12.2_build. Record whichever you use in env/ghidra.version.
set -euo pipefail
cd "$(dirname "$0")/.."
TAG="${GHIDRA_TAG:-$(curl -fsSL https://api.github.com/repos/NationalSecurityAgency/ghidra/releases/latest | jq -r .tag_name)}"
URL=$(curl -fsSL "https://api.github.com/repos/NationalSecurityAgency/ghidra/releases/tags/$TAG" \
      | jq -r '.assets[] | select(.name | endswith(".zip")) | .browser_download_url' | head -1)
[ -n "$URL" ] || { echo "No zip asset for $TAG"; exit 1; }

mkdir -p tools env
curl -fL "$URL" -o tools/ghidra.zip
rm -rf tools/ghidra && mkdir tools/ghidra_tmp
unzip -q tools/ghidra.zip -d tools/ghidra_tmp
mv tools/ghidra_tmp/ghidra_* tools/ghidra && rmdir tools/ghidra_tmp && rm tools/ghidra.zip
echo "$TAG" > env/ghidra.version
echo "Ghidra $TAG installed: tools/ghidra/support/analyzeHeadless"
