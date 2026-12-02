# CLAUDE.md — game-decomp

Jake's solo final project for CSCI 4845 (NLP, Saint Louis University, Fall 2026), research track.
Read `docs/PLAN.md` for status and next tasks, `docs/proposal.md` for the approved plan.

## The question

Can a LoRA fine-tune of **LLM4Decompile-Ref 9B-v2** on source-released game code turn Ghidra's
pseudo-C for stripped functions from held-out games (-O0..-O3) into correct C — measured by
recompile rate, assembly similarity and behavioral correctness — compared against raw Ghidra,
the un-tuned model, a non-game LoRA, Yi-Coder-9B + the same game LoRA, and a frontier model?

- H1: game LoRA beats un-tuned 9B-v2 and the non-game LoRA on held-out games.
- H2: every model degrades sharply at -O2/-O3.
- H3: the frontier model's lead is larger on famous code (Doom) than unseen code (synthetic game).
- Negative results are fine and grade the same. Never tune anything on the test sets.

## Hard deadlines (America/Chicago)

| Date | What |
|---|---|
| Wed Nov 25 | Presentation-day assignments posted (Dec 3 or Dec 8) |
| Wed Dec 2 / Mon Dec 7, 11:59 AM | Slides due (day-1 / day-2 teams) |
| Thu Dec 3 or Tue Dec 8 | 8 min talk + 2 min Q&A |
| Fri Dec 11, 11:59 PM | Final report, ACL format, 4–6 pages (solo) |

No late days on any project deliverable. Prefer a smaller finished result over a broad unfinished one.

## Design decisions — fixed, ask Jake before changing

1. **Input = Ghidra pseudo-C** (Refine setting), not raw assembly. Prompt format must match
   LLM4Decompile-Ref exactly: `"# This is the assembly code:\n" + pseudo_c + "\n# What is the source code?\n"`
   (yes, it says "assembly" even for pseudo-C — that is what the model was trained on). Strip
   Ghidra's leading comment block. Max total length 4096 tokens; functions that don't fit are
   dropped *and counted* per opt level.
2. **External-symbol context**: every model also gets names + signatures of the callees, globals
   and struct types the function references. Local variable names are NOT given. Same context for
   every model. Rationale: splice-in compile success must not depend on memorizing Doom's names.
   *Clarified with Jake 2026-11-22:* Ghidra's placeholders (`FUN_<addr>`, `DAT_<addr>`, `PTR_DAT_<addr>`, …)
   whose address is exactly a `.symtab` symbol of the unstripped build are renamed to the real name in the
   pseudo-C, and the function gets its own name back, before ANY model, the Ghidra baseline, or a training
   pair sees it (`gamedecomp.symbols`). Addresses inside a symbol stay as Ghidra printed them.
   Every spliced candidate (all models alike) is preceded by `harness/ghidra_prelude.h` (Ghidra types/macros).
3. **Split by whole game.** Test = Chocolate Doom `src/doom/` + a synthetic game. Heretic, Hexen,
   Strife (same repo) and anything Doom-derived never enter training. Run a MinHash near-dup check
   train↔test before training; report the result.
4. **Synthetic test game**: written fresh with AI assistance, C89-ish style (globals, fixed-point,
   long functions), deterministic (seeded RNG, input replay, per-tick state hash). Freeze it and
   record its sha256 in `docs/PLAN.md` BEFORE any training run.
5. **Evaluation = splice-and-rebuild**: replace the original function in its real source file with
   the model output, rebuild with the same flags, then score (a) compiles, (b) normalized assembly
   edit similarity + exact match vs. original, (c) behavior (demo replay checksum; differential
   fuzzing for leaf functions). Secondary: local-variable name match + LLM-judge readability (200-fn sample).
6. **Models** (Hugging Face): `LLM4Binary/llm4decompile-9b-v2` (main), `01-ai/Yi-Coder-9B` (control).
   Non-game LoRA data: HF dataset `LLM4Binary/decompile-ghidra-100k` (same format as 9B-v2 training).
   All LoRAs train on the same-size subsample (10–20k pairs) with the same hyperparameters.
   No model larger than 9B (22B-v2 scores below 9B-v2 per the LLM4Decompile README).
7. One attempt per function in the main comparison (greedy decoding). Retries/feedback loops are a
   separate, optional setting.

## Environment

- WSL2 Ubuntu 26.04 on Windows (gcc 15, clang 21; earlier counts were on 24.04/gcc 13); RTX 5090 32 GB (Blackwell, sm_120). The NVIDIA driver lives on
  Windows — never install a Linux NVIDIA driver inside WSL.
- Keep everything under `~/game-decomp` (ext4). Never build or train from `/mnt/c`.
- `.venv` = data + training, managed by uv: `uv sync` / `uv run` (pinned deps + cu128 torch index in
  `pyproject.toml`, `uv.lock`). `.venv-vllm` = inference server only
  (vLLM pins its own torch). Don't `pip install vllm` into `.venv`.
- `scripts/check_gpu.py` must pass in both envs before any GPU work.
- Occasional GPU drop-outs (Xid 79) have happened at PCIe 5.0 on this machine; if training jobs die
  with the GPU vanishing, tell Jake — the fix is forcing PCIe Gen 4 in BIOS, not code changes.
  Checkpoint training runs so a crash costs minutes, not hours.

## Layout

```
configs/sources.yaml          pinned game repos, roles (train/test/reference), function counts
scripts/setup_wsl.sh          apt deps, uv, GPU visibility check          [verified, Ubuntu 26.04 + GPU]
scripts/setup_python.sh       .venv + .venv-vllm                          [verified on the 5090]
scripts/install_ghidra.sh     latest Ghidra -> tools/ghidra               [verified, 12.2, needs JDK 25]
scripts/fetch_sources.sh      clone pinned train+test repos -> data/src   [verified]
scripts/build_doom.sh         wrapper for gamedecomp.doom_build           [verified gcc+clang O0/O2]
scripts/ghidra_export.sh      stripped binary -> per-function pseudo-C    [verified, seeds from .eh_frame]
ghidra_scripts/ExportDecompiled.java   headless post-script, JSONL out    [verified, Ghidra 12.2]
src/gamedecomp/dwarf_funcs.py DWARF -> function offsets, inline status, source text  [verified + tests]
src/gamedecomp/count_funcs.py tree-sitter function counter                [verified]
src/gamedecomp/eh_frame.py    .eh_frame FDE starts -> Ghidra function seeds [verified + tests]
src/gamedecomp/join.py        DWARF <-> Ghidra join on offset, join-rate report [verified + tests]
src/gamedecomp/doom_build.py  Doom configure/build: flags + oracle link    [verified]
src/gamedecomp/games.py       per-game build + oracle adapters (doom, lanternfall) [verified]
src/gamedecomp/ports.py       training-port build recipes + game-code path filters [verified]
src/gamedecomp/trainprep.py   DWARF/Ghidra/join over all training binaries      [verified]
src/gamedecomp/pairs.py       training pairs, same prompt as test               [verified]
src/gamedecomp/dedup.py       MinHash near-dup train<->test and within train    [verified + tests]
src/gamedecomp/split.py       function-level val split + opt-balanced subsample [verified + tests]
src/gamedecomp/train_lora.py  LoRA training (configs/lora.yaml, shared by all adapters) [smoke-tested]
configs/lora.yaml             the one set of LoRA hyperparameters (decision 6)
src/gamedecomp/splice.py      Workspace: copy tree, replace one function, rebuild [verified + tests]
src/gamedecomp/demo_oracle.py replay DEMO1-3 headless, per-tic hash streams [verified + tests]
harness/doom/statehash.c      --wrap'd G_Ticker/I_FinishUpdate state+frame hashes [verified]
harness/ghidra_prelude.h      Ghidra types/macros, prepended to every candidate [verified]
src/gamedecomp/symbols.py     .symtab names -> rename FUN_/DAT_ in pseudo-C   [verified + tests]
src/gamedecomp/asm.py         per-function normalized objdump + edit similarity [verified + tests]
src/gamedecomp/candidates.py  candidate files: ghidra baseline, original control [verified]
src/gamedecomp/score.py       splice + compile + asm + demo behavior per function [verified + tests]
src/gamedecomp/context.py     external-symbol context block from original source [verified + tests]
src/gamedecomp/prompts.py     Ref-template prompts + 4096-token fit filter     [verified + tests]
src/gamedecomp/generate.py    vLLM client (greedy) + target-function extraction [verified + tests]
src/gamedecomp/roundtrip.py   splice originals back, require byte-identical binary [verified]
src/gamedecomp/retry.py       compile-feedback retries (decision 7 optional setting) [tests]
synth/lanternfall/            synthetic test game, FROZEN (sha256 in PLAN.md)  [verified]
scripts/synth_sha256.sh       freeze hash of synth/lanternfall
tests/                        pytest (test_synth_frozen.py guards the freeze)
data/ runs/ models/           gitignored outputs / weights
```

## Data contracts (JSONL, one function per line)

- `dwarf_funcs` → `{name, decl_file, decl_line, external, ranges:[[start,end]], inlined_sites, status, source}`
  `status ∈ {out_of_line, inlined_only, no_code}`; offsets are relative to the ELF load base.
- `ExportDecompiled.java` → `{name, entry, offset, size, c, error}`; `offset = entry - imageBase`.
- `join` → dwarf record + `{offset, ghidra_name, pseudo_c, ghidra_error}` (matched functions only).
- Join on `dwarf.ranges[i][0] == ghidra.offset`. Report join rate; investigate if < 95% of
  `out_of_line` functions match (GCC `.constprop/.isra/.part` clones show up as extra ranges).
- Candidates (score input): `{name, decl_file, decl_line, text}`; score output adds
  `{compiles, error_kind, error, asm_sim, asm_exact, behavior ∈ pass|fail|not_covered, divergence}`.
- Pairs file (to build): `{game, compiler, opt, func_key, pseudo_c, context, target_source, split}`.

## Measured so far (2026-11-22, gcc 13 / clang, Ubuntu 24.04)

- Chocolate Doom `src/doom/`: 725 functions with machine code at -O0, 640 at -O2 (82 fully inlined).
- Train ports total ~34.1k unique functions (≥5 lines, exact-dedup across games); see sources.yaml.
  The proposal's ~36k used the original releases, most of which don't build on Linux — the report
  should cite the port numbers.

## Working with Jake

- Course AI policy: AI help is allowed with disclosure, but Jake must be able to explain every line
  he submits. When you write non-trivial code, explain it briefly and keep it readable. Keep a running
  log of AI-assisted work in `docs/AI_USE.md` for the report's disclosure.
- He is a strong engineer: be terse, show numbers, don't over-explain basics.
- Generic Ubuntu/Debian Linux instructions only.
- After each milestone, update `docs/PLAN.md` (status + numbers) and commit.
- Stop and ask before: changing a fixed design decision, spending money (cloud GPU, large API runs),
  or touching test-set code after it's frozen.
