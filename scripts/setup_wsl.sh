#!/usr/bin/env bash
# System packages for the whole pipeline. Run once inside WSL (Ubuntu 24.04).
#   bash scripts/setup_wsl.sh
set -euo pipefail

if grep -qi microsoft /proc/version 2>/dev/null; then
  echo "WSL detected."
  case "$PWD" in
    /mnt/*) echo "WARNING: repo is on the Windows drive ($PWD). Move it under ~ (ext4); builds on /mnt/c are many times slower." ;;
  esac
fi

sudo apt-get update
sudo apt-get install -y \
  build-essential gcc clang lld gdb binutils cmake ninja-build make scons pkg-config \
  git curl unzip jq \
  python3 python3-venv python3-dev \
  openjdk-25-jdk \
  libsdl2-dev libsdl2-mixer-dev libsdl2-net-dev libpng-dev libcurl4-openssl-dev \
  libopenal-dev libjpeg-dev zlib1g-dev libgl-dev

# uv: fast Python env manager used by scripts/setup_python.sh
if ! command -v uv >/dev/null; then
  curl -LsSf https://astral.sh/uv/install.sh | sh
fi

echo
echo "GPU check (driver comes from Windows; do NOT install an NVIDIA driver inside WSL):"
if command -v nvidia-smi >/dev/null; then
  nvidia-smi --query-gpu=name,driver_version,memory.total --format=csv
else
  echo "nvidia-smi not found. Update the NVIDIA driver on Windows, then run 'wsl --shutdown' from PowerShell and reopen."
fi
