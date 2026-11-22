# game-decomp

Does fine-tuning LLM4Decompile on source-released game code make it better at decompiling game
binaries, and how much of a frontier model's apparent skill on famous games is memorization?
CSCI 4845 final project (research track). Plan: `docs/proposal.md`. Status: `docs/PLAN.md`.

## Setup on Windows + WSL2 (RTX 5090)

### 1. Windows side (PowerShell)

- Update the NVIDIA Game Ready or Studio driver. WSL uses the Windows driver; don't install one in Linux.
- Install Ubuntu 24.04 under WSL2: `wsl --install -d Ubuntu-24.04`
- Give WSL enough memory. Training plus parallel Ghidra jobs will exceed the default cap.
  Create `%UserProfile%\.wslconfig`:

  ```ini
  [wsl2]
  memory=48GB      # leave ~16 GB for Windows on a 64 GB machine
  processors=16
  swap=32GB
  ```

  Then run `wsl --shutdown` and reopen Ubuntu.
- Disk: budget roughly 150 GB free on the drive holding the WSL disk. Each 9B checkpoint is ~18 GB in
  bf16 (two base models plus the Hugging Face cache), and the builds and Ghidra outputs add more.

### 2. Get the repo into WSL

Keep it on the Linux filesystem, not `/mnt/c`. Builds there are many times slower.

```bash
cd ~
unzip /mnt/c/Users/<you>/Downloads/game-decomp.zip   # or git clone your own remote
cd game-decomp
```

### 3. Install everything

```bash
bash scripts/setup_wsl.sh        # apt packages, JDK 21, uv; prints nvidia-smi
bash scripts/setup_python.sh     # .venv (train) + .venv-vllm (serve); runs a GPU matmul check in each
bash scripts/install_ghidra.sh   # latest Ghidra into tools/ghidra
bash scripts/fetch_sources.sh    # pinned game repos into data/src
bash scripts/build_doom.sh O0 O2 # test-set binaries (gcc + clang), debug + stripped
.venv/bin/pytest -q
```

Sanity check that should match the numbers in `CLAUDE.md`:

```bash
.venv/bin/python -m gamedecomp.dwarf_funcs data/builds/chocolate-doom/gcc-O2/chocolate-doom \
  --src-root data/src/chocolate-doom/src --out /tmp/doom_O2.jsonl --with-source
```

### 4. Move to Claude Code

Install Claude Code **inside WSL**, not from PowerShell. Use the Linux install instructions at
<https://code.claude.com/docs/en/setup>. Then:

```bash
cd ~/game-decomp
git add -A && git commit -m "Environment set up on 5090"   # if setup produced env/*.lock
claude
```

`CLAUDE.md` loads automatically and holds the project context, fixed design decisions, and gotchas.
A good first prompt:

> Read CLAUDE.md and docs/PLAN.md. Then do task 2: run the Ghidra export on the Doom gcc-O0 and
> gcc-O2 stripped builds, fix ExportDecompiled.java if needed, and report the DWARF↔Ghidra join rate.

## Troubleshooting

| Symptom | Fix |
|---|---|
| `nvidia-smi` missing in WSL | Update the Windows driver, `wsl --shutdown`, reopen |
| `no kernel image is available for execution` | torch built for older CUDA; reinstall from the cu128 (or newer) index |
| GPU disappears mid-run (Xid 79) | Set the GPU slot to PCIe Gen 4 in BIOS; resume from the last checkpoint |
| Chocolate Doom CMake fails in FluidSynth | Already handled: `build_doom.sh` disables it |
| Builds or `git status` crawl | Repo is on `/mnt/c`; move it under `~` |
