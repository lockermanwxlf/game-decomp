# AI use log (for the report's disclosure section)

Course policy (CSCI 4845, Tier B): AI assistance is permitted with disclosure; every submitted line
must be explainable by the author.

| Date | Tool | What it did |
|---|---|---|
| 2026-10 | Claude (claude.ai) | Topic brainstorming, proposal drafting, function counts over source repos |
| 2026-11-22 | Claude (claude.ai) | Initial repo scaffold: setup scripts, DWARF extractor + tests, Ghidra export script, docs |
| 2026-11-22 | Claude Code (Opus 5.5) | Ran environment setup on the 5090 machine; switched JDK 21→25 for Ghidra 12.2; added Zone.Identifier ignore rule |
| 2026-11-22 | Claude Code (Opus 5.5) | Step 2: ran Doom builds + Ghidra export; diagnosed low join rate; wrote `eh_frame.py` seeding, `join.py`, thunk fix in `ExportDecompiled.java`, tests |
| 2026-11-22 | Claude Code (Opus 5.5) | Step 3: wrote `splice.py`, `roundtrip.py`, tests; found `__FILE__` path and WSL PATH issues and fixed build flags/scripts; re-ran export/join |
| 2026-11-22 | Claude Code (Opus 5.5) | Step 4: wrote `harness/doom/statehash.c`, `doom_build.py`, `demo_oracle.py`, tests; diagnosed wipe + ASLR nondeterminism; ran no-op/broken-function/gcov checks |
| 2026-11-22 | Claude Code (Opus 5.5) | Step 5: wrote `symbols.py`, `asm.py`, `score.py`, `candidates.py`, `ghidra_prelude.h`, tests; ran Ghidra baseline + original-source control |
| 2026-11-22 | Claude Code (Opus 5.5) | Step 6: wrote `context.py`, `prompts.py`, `generate.py`, tests; ran vLLM + 9B-v2 on Doom gcc -O0/-O2; scoring robustness fixes |
| 2026-11-22 | Claude Code (Opus 5.5) | Step 7: wrote the synthetic test game Lanternfall (synth/lanternfall, all 40 files) incl. autoplayer and hash oracle; sanitizer/determinism/coverage checks; `games.py` and `--game` support in splice/roundtrip/score/prompts |
| 2026-11-22 | Claude Code (Opus 5.5) | Step 8: DW_AT_ranges fix + test; wrote `ports.py`, `trainprep.py`, `pairs.py`, `dedup.py`, `split.py`, tests; built and processed ioq3 + yquake2 |
| 2026-11-22/23 | Claude Code (Opus 5.5) | Step 9: wrote `train_lora.py` + `configs/lora.yaml`, trained the game LoRA, served it in vLLM, generated + scored Doom/Lanternfall (and un-tuned 9B-v2 on Lanternfall); diagnosed the undeclared-macro and `static` failure modes |
| 2026-11-23 | Claude Code (Opus 5.5) | Step 9 fixed variant (Jake approved, post-hoc): context v2 (macros + enum constants) in `context.py`, `--context`/`--strip-static` in prompts/pairs/split, test; `results.py` -> `docs/RESULTS.md` incl. paired behavior comparison |
| 2026-11-23/24 | Claude Code (Opus 5.5) | Step 10: wrote `nongame.py` (HF data -> pairs, near-dup drop) and `show.py` viewer; trained non-game and Yi-Coder LoRAs, generated + scored both; added them to `results.py`; A_FaceTarget coverage experiment; `docs/CHECKIN.md` |
| 2026-11-24 | Claude Code (Opus 5.5) | Moved `.venv` to uv-managed deps (`pyproject.toml`, `uv.lock`) after `uv sync` emptied it; `docs/NUMBERS.md` |
| 2026-12-01 | Claude Code (Opus 5.5) | Step 12: wrote `stats.py` (paired bootstrap CIs) and `figures.py`; `--context 0` in `prompts.py` and the no-context ablation runs; drafted the slide deck |
| 2026-12-01 | Claude Code (Opus 5.5) | H4 rejection sampling: wrote `rfs.py` (training-game verifier, sampler, dataset build) and `tests/test_rfs.py`; ran verifier controls and two pilots; pre-registration and amendment in PLAN; launched the full run; no-context ablation write-up; GitHub repo setup |
| 2026-12-01 | Claude Code (Opus 5.5) | H4 full run: fixed the half-installed `.venv` packages, resumed training from a checkpoint after a GPU-memory slowdown, scored the rejection-sampling LoRA; added the compiled-by-all paired-behavior CI table to `stats.py`; H4 write-up in PLAN, NUMBERS row |
| 2026-12-01 | Claude Code (Opus 5.5) | Demo: wrote `demo/q.py` (query tool), `demo/guard.py` (hook isolating the agent), `demo/verify.py` and `demo/speed.py` (gdb speed probe); ran 4 Claude subagents as the reverse-engineering agent; README write-up |
| 2026-12-01 | Claude Code (Opus 5.5) | H3: pre-registration, `gamedecomp.frontier` (sampling, batches, collect, pre-registered analysis -> docs/H3.md), guard `h3` mode; ran 40 Claude Opus 5.5 subagents as the frontier model |
| 2026-12-02 | Claude Code (Opus 5.5) | H3 model-size sweep: pre-registration, `frontier --model`, guard path change; ran 40 Claude Sonnet 5.5 + 40 Claude Haiku 5.5 tool-less subagents on the same 400 H3 tasks; scored and analyzed (docs/H3-sonnet.md, docs/H3-haiku.md) |
| 2026-12-02 | Claude Code (Opus 5.5) | Compile-feedback retries: pre-registration, `gamedecomp.retry` (feedback prompt, retry loop, analysis), sampling option in `generate.complete`; ran greedy and (exploratory) sampled retries for un-tuned 9B-v2 and game LoRA v2; docs/RETRY.md, docs/RETRY-sampled.md |
