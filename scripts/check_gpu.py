"""Fail loudly if torch can't actually run kernels on the GPU (common with Blackwell + old wheels)."""
import sys

import torch

if not torch.cuda.is_available():
    sys.exit(f"CUDA not available (torch {torch.__version__}, built for CUDA {torch.version.cuda}).")
name = torch.cuda.get_device_name(0)
cap = torch.cuda.get_device_capability(0)
free, total = torch.cuda.mem_get_info()
x = torch.randn(4096, 4096, device="cuda", dtype=torch.bfloat16)
y = (x @ x).float().sum().item()  # raises if no sm_120 kernels
print(f"OK: {name} sm_{cap[0]}{cap[1]} | torch {torch.__version__} CUDA {torch.version.cuda} | "
      f"{free / 2**30:.1f}/{total / 2**30:.1f} GiB free | matmul ok")
