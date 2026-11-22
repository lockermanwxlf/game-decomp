#!/usr/bin/env bash
# Two Python envs, because vLLM pins its own torch version:
#   .venv        data pipeline + training (torch, transformers, peft, trl, bitsandbytes)
#   .venv-vllm   inference server only
# RTX 5090 = Blackwell (sm_120): torch needs CUDA 12.8+ wheels. Older cu12x wheels
# install fine but fail at runtime with "no kernel image is available".
set -euo pipefail
cd "$(dirname "$0")/.."
TORCH_INDEX="${TORCH_INDEX:-https://download.pytorch.org/whl/cu128}"

uv venv .venv --python 3.12
uv pip install --python .venv/bin/python torch --index-url "$TORCH_INDEX"
uv pip install --python .venv/bin/python -r requirements.txt
uv pip install --python .venv/bin/python -e .
.venv/bin/python scripts/check_gpu.py

uv venv .venv-vllm --python 3.12
uv pip install --python .venv-vllm/bin/python vllm
.venv-vllm/bin/python scripts/check_gpu.py

mkdir -p env
uv pip freeze --python .venv/bin/python > env/train.lock
uv pip freeze --python .venv-vllm/bin/python > env/vllm.lock
echo "Envs ready. Versions recorded in env/*.lock (commit them)."
