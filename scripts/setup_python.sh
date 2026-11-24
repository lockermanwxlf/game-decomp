#!/usr/bin/env bash
# Two Python envs, because vLLM pins its own torch version:
#   .venv        data pipeline + training (torch, transformers, peft, trl, bitsandbytes)
#   .venv-vllm   inference server only
# RTX 5090 = Blackwell (sm_120): torch needs CUDA 12.8+ wheels. Older cu12x wheels
# install fine but fail at runtime with "no kernel image is available".
set -euo pipefail
cd "$(dirname "$0")/.."

# .venv is managed by uv: pyproject.toml (pinned deps, torch from the cu128 index) + uv.lock.
# `uv sync` / `uv run` reuse the uv cache, so re-syncing does not re-download wheels.
uv sync
uv run python scripts/check_gpu.py

uv venv .venv-vllm --python 3.12
uv pip install --python .venv-vllm/bin/python vllm
.venv-vllm/bin/python scripts/check_gpu.py

mkdir -p env
uv pip freeze --python .venv/bin/python > env/train.lock
uv pip freeze --python .venv-vllm/bin/python > env/vllm.lock
echo "Envs ready. Versions recorded in env/*.lock (commit them)."
