#!/usr/bin/env bash
# Clone every game in configs/sources.yaml at its pinned commit into data/src/<name>.
#   bash scripts/fetch_sources.sh            # train + test
#   bash scripts/fetch_sources.sh --all      # also the original reference releases
set -euo pipefail
cd "$(dirname "$0")/.."
WANT_REF="${1:-}"
mkdir -p data/src

.venv/bin/python - "$WANT_REF" <<'EOF' | while read -r name repo commit; do
import sys, yaml
want_ref = sys.argv[1] == "--all"
for g in yaml.safe_load(open("configs/sources.yaml"))["games"]:
    if g["role"] != "reference" or want_ref:
        print(g["name"], g["repo"], g["commit"])
EOF
  dest="data/src/$name"
  if [ ! -d "$dest/.git" ]; then
    git init -q "$dest"
    git -C "$dest" remote add origin "https://github.com/$repo.git"
  fi
  git -C "$dest" fetch -q --depth 1 origin "$commit"
  git -C "$dest" checkout -q --detach FETCH_HEAD
  git -C "$dest" submodule update -q --init --recursive --depth 1 || true
  echo "$name @ ${commit:0:12}"
done
