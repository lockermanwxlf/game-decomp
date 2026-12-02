# Plan and status

Last updated 2026-11-22. Update this file after every milestone.

> Status below only reflects what was built and verified in this repo. If Jake did work elsewhere
> (check-in results, a recorded baseline number, a started synthetic game), add it here first.

## Done (verified)

- [x] Pinned source list for test + train games (`configs/sources.yaml`)
- [x] Fetch script clones all 8 repos at pinned commits
- [x] Chocolate Doom builds with gcc and clang at -O0/-O2, with DWARF + stripped copies
- [x] DWARF extractor maps every function to offset / inline status / source text (pytest passing)
- [x] Function counts for all train ports
- [x] **Step 1, environment (2026-11-22).** Machine is Ubuntu 26.04.1, gcc 15.2, clang 21.1.8, JDK 25.
  `check_gpu.py` OK in both envs: `.venv` torch 2.11.0+cu128, `.venv-vllm` torch 2.14.0+cu130 / vLLM 0.34.0.
  Ghidra 12.2 (requires Java 25, so setup_wsl.sh now installs openjdk-25-jdk); headless smoke test passes.
  Locks: `env/train.lock`, `env/vllm.lock`, `env/ghidra.version`.

- [x] **Step 2, Ghidra export on Doom (2026-11-22).** gcc 15 reproduces the gcc 13 counts exactly
  (`src/doom/` out-of-line: 725 at -O0; 640 + 82 inlined-only at -O2). DWARF↔Ghidra join on
  `src/doom/` out-of-line functions: **gcc-O0 725/725 (100%), gcc-O2 640/640 (100%)**, 0 decompile failures.
  Two fixes were needed:
  - Without help, Ghidra found only 89.7% (-O0) / 64.4% (-O2): stripped binaries hide functions reached
    only via pointers (DEH handlers, menu callbacks, action functions). Fix: seed function starts from
    `.eh_frame` FDEs (`gamedecomp.eh_frame`), which survive `strip`; FDEs cover 100% of DWARF starts.
    **Report this as part of the method** (it uses no symbols or debug info).
  - 5 one-line tail-call wrappers at -O2 (`endbr64; jmp`) were skipped as thunks; now only thunks
    to external/PLT functions are skipped.
  Sanity check: Ghidra function size == DWARF range size for 725/725 at -O0; at -O2 Ghidra is never
  larger (gap = inter-block alignment `nop`s, median 5 bytes).
  Outputs (gitignored): `data/funcs/doom-gcc-O{0,2}.{dwarf,joined}.jsonl`, `data/ghidra/`.
  Ghidra run time: ~2–4 min per binary. clang -O0/-O2 Doom builds exist but are not exported yet.

- [x] **Step 3, splice tool + round-trip (2026-11-22).** `gamedecomp.splice.Workspace` = private copy
  of the tree + its own Ninja build; `replace()` swaps one definition (same tree-sitter locator as
  extraction), rebuilds, restores. `gamedecomp.roundtrip` splices every original function back:
  **gcc-O0 725/725, gcc-O2 640/640 byte-identical stripped binaries (100%)**; 0 excluded.
  ~1 min per opt level with 8 workers (~0.7 s per splice+rebuild).
  Negative control: inserting a no-op `volatile` local changes the binary for 20/20 sampled functions.
  Fixes found along the way:
  - `__FILE__` embedded absolute paths (z_zone.h / m_misc.h macros), so a copy of the tree built a
    different binary. Added `-fmacro-prefix-map=<src>/=` to the build flags and drop `.note.gnu.build-id`
    when stripping. Workspace baselines are now byte-identical to `data/builds/` (all 16).
    Doom binaries were rebuilt and steps 2's export/join re-run: still 725/725 and 640/640.
  - WSL appends 16 Windows `/mnt/c` dirs to PATH; CMake configure took 3 min each. Scripts now strip
    them (configure 3 s, all 4 Doom builds 20 s). Permanent fix (Jake's call): `appendWindowsPath=false`
    under `[interop]` in `/etc/wsl.conf`.
  **For step 5:** a model output with a different line count shifts `__LINE__` in later `Z_ChangeTag`
  calls in the same file, so whole-binary identity is too strict for model outputs. Score assembly
  per function (the spliced function's bytes), not whole-binary hashes.

- [x] **Step 4, behavioral oracle (2026-11-22).** `doom1.wad` from Ubuntu's `doom-wad-shareware`
  (md5 `f0cefca49926d00903cf57551d901abe` = shareware v1.9, checked by `demo_oracle`).
  `-statdump` is useless here: it records only *completed* levels and DEMO1–3 end mid-level (0 captured).
  Instead `harness/doom/statehash.c` is linked into every build with `-Wl,--wrap` (no game source
  edited; inert unless `DOOM_STATEHASH` is set): per tic it hashes RNG indices, every mobj, the
  player, and sector heights/light (T lines); per tic it also hashes the first frame drawn
  (320x200 buffer + palette, F lines). `gamedecomp.demo_oracle` runs DEMO1–3 headless
  (`-timedemo -noblit -nosound`, SDL dummy driver): 5026/3836/2134 tics, ~11 s for all three.
  - **Stable:** identical streams over 3 runs for gcc/clang × -O0/-O2. gcc-O0, gcc-O2 and clang-O0
    even agree with each other; clang-O2 matches on game state but differs in ~30% of frames
    (likely renderer UB). Irrelevant for scoring: spliced builds are compared to the same build config.
  - Two nondeterminism sources fixed: (1) wipe frames depend on wall-clock time, so they're never
    hashed (`--wrap=wipe_ScreenWipe`); (2) **ASLR**: the renderer occasionally reads past a texture
    into zone-allocator headers (pointers), changing 2 px in a few frames per run. Demos now run under
    `setarch -R`. False-failure check: behavior-neutral but size-changing splices (a `volatile` local)
    in 40 random -O0 + 80 random -O2 functions: **0/120 oracle differences**.
  - **Sensitive:** deliberately broken P_AproxDistance, A_Chase (game state, diverge by tic 68–440),
    ST_calcPainOffset and R_DrawColumn (frames only) are all flagged in all 3 demos.
    R_DrawColumnLow (low detail never used) and M_ChangeDetail (menu) are not, as expected.
  - **Coverage (gcov):** the demos execute **347/725 (47.9%)** gcc-O0 and **331/640 (51.7%)** gcc-O2
    test functions (`data/funcs/doom-demo-executed.json`). Behavior is "not covered", not "pass", for
    the rest; differential fuzzing of leaf functions is the only other behavioral signal.
  Because the harness changed the binaries, step 2–3 outputs were regenerated: join still 725/725 and
  640/640, round-trip still 100%. Builds now go through `gamedecomp.doom_build` (single source of
  truth for flags, shared with the splice workspaces); `build_doom.sh` is a thin wrapper.
  Possible follow-up for the report: operator-mutation sweep over executed functions to give the
  oracle's detection rate (~17 min per opt level with 8 workers).

- [x] **Step 5, Ghidra baseline (2026-11-22).** First real result. Input = Ghidra pseudo-C, leading
  comments stripped, placeholders renamed (`gamedecomp.symbols`, decided with Jake: 95% of FUN_/DAT_
  placeholders resolve; 580/725 functions fully). Every candidate is spliced after
  `harness/ghidra_prelude.h` + a `#line` directive (keeps `__LINE__` for Z_ChangeTag). Scored by
  `gamedecomp.score`: compile, per-function normalized asm (instruction edit similarity, exact),
  DEMO1–3 behavior for demo-covered functions.

  | gcc | compiles | asm exact | asm sim (compiled / all) | behavior pass (covered+compiled / all covered) |
  |---|---|---|---|---|
  | -O0 | 122/725 (16.8%) | 38 (5.2%) | 0.805 / 0.135 | 36/43 (83.7%) / 36/347 (10.4%) |
  | -O2 | 63/640 (9.8%) | 40 (6.2%) | 0.833 / 0.082 | 23/27 (85.2%) / 23/331 (6.9%) |

  Compile errors (-O0 / -O2): type_mismatch 354/307 (mostly int<->pointer: Ghidra types pointers as
  `long`, and **gcc ≥14 makes `-Wint-conversion` an error** — note for the report), conflicting_types
  150/145 (Ghidra signature vs. the header prototype), undeclared 73/58 (`in_R9`, `unaff_*`, unresolved
  `DAT_`), syntax 23/32, arity 2/33 (-O2: calls to `.constprop`/`.isra` clones). 6 of 7 -O0 behavior
  failures crash (stream cut short); ST_Ticker draws wrong frames.
  **Control:** original source through the same scorer, gcc-O0: 725/725 compile, 724/725 asm exact,
  347/347 behavior pass. The one miss (R_GenerateComposite, `__LINE__` shifted by the prelude) led to the
  `#line` fix; re-scored after it, all 14 r_data.c functions are exact (full -O0 re-run not repeated).
  gcc-O2 (after the `#line` fix): 640/640 compile, 638/640 asm exact, 331/331 behavior pass; the 2 misses
  had no asm score because their only out-of-line copy is an `.isra` clone. `asm.func_ranges` now falls
  back to clones; re-scored, both are exact. Ghidra -O2 numbers unchanged by that fix.
  Outputs in `runs/{ghidra,control}/` (gitignored).
  Runtime: ~2 min per opt level for Ghidra; up to ~10 min when everything compiles (demo replays).

- [x] **Step 6, un-tuned 9B-v2 (2026-11-22).** `LLM4Binary/llm4decompile-9b-v2` @ `8b6d6add` in
  `models/` (gitignored), vLLM 0.34 server (bf16, max-model-len 4096, ~120k-token KV cache). Greedy,
  one attempt, `max_tokens = 4096 - prompt_tokens`. ~2.6 min generation per opt level.
  Prompt (`gamedecomp.prompts`): the exact Ref template; inside it, the external-symbol context
  (`gamedecomp.context`: types used, globals with their types, callee prototypes, parsed from the
  original function; no locals/params; types >2500 chars stubbed) as plain C above the renamed
  pseudo-C. Context median ~200 tokens, p90 ~660. **Length limit:** prompt + target + EOS ≤ 4096 keeps
  706/725 (-O0) and 612/640 (-O2); 19 / 28 dropped (D_DoomMain, M_Responder, G_BuildTiccmd, ...).
  Extraction (`generate extract`): the definition with the target's name; none in 8 / 22 outputs.

  Same function sets for both systems (706 at -O0, 612 at -O2):

  | gcc | system | compiles | asm exact | asm sim (compiled / all) | behavior pass / demo-covered |
  |---|---|---|---|---|---|
  | -O0 | Ghidra | 122 (17.3%) | 38 (5.4%) | 0.805 / 0.139 | 36/334 (10.8%) |
  | -O0 | 9B-v2  | 452 (64.0%) | 150 (21.2%) | 0.813 / 0.520 | 127/334 (38.0%) |
  | -O2 | Ghidra | 63 (10.3%) | 40 (6.5%) | 0.833 / 0.086 | 23/315 (7.3%) |
  | -O2 | 9B-v2  | 333 (54.4%) | 114 (18.6%) | 0.704 / 0.383 | 93/315 (29.5%) |

  9B-v2 compile errors (-O0 / -O2): bad_member 75/83 (hallucinated struct fields), type_mismatch 60/53,
  undeclared 58/59, conflicting_types 45/44, no_function 8/22, arity 5/12. Behavior failures among
  compiled+covered: -O0 83 (47 game-state divergence, 19 frames only, 17 crash/hang), -O2 85 (50/14/21).
  **Memorization signal (for H3):** 4.6% (-O0) / 4.1% (-O2) of extracted outputs equal Doom's source
  modulo whitespace and comments; ~10% are ≥0.95 char-similar. Outputs often copy Doom's own formatting.
  Robustness fixes: demo output decoded with `errors="replace"` (a candidate printed raw bytes and
  crashed the first run); per-candidate exceptions become `scorer_error` (0 occurred).
  No bootstrap CIs yet (step 12).

- [x] **Step 7, synthetic test game "Lanternfall" (2026-11-22). FROZEN: sha256 `2788a4cd72d5152702a91099276e562a54931c81b0e08ad67f5b7d969d6851cd`.**
  `synth/lanternfall/`: 40 files, ~10.8k lines, original top-down colony-defense game (keep lamps lit,
  light-fearing "gloom" creatures attack at night). C89 style (globals, 16.16 fixed point, integer-only
  math incl. sine/atan tables, long switch-heavy functions), gnu99, no external libraries, headless
  320x200 software renderer + 8 kHz synthesized audio. Written with AI assistance (see AI_USE.md).
  - **Size:** 507 functions with machine code at gcc -O0 (436 with ≥5 lines); 450 at -O2 + 55 fully
    inlined. Ghidra join 507/507 and 450/450. Round-trip 100% at both levels.
  - **Oracle built in:** `lanternfall --scenario N --hash FILE` writes per-tick T (state), F (frame +
    palette) and A (audio) FNV-1a hashes. Five scenarios (seeds/difficulty/map style/script/weather),
    input from a deterministic closed-loop autoplayer with its own RNG; scripted menu tours cover
    crafting, options, save/load, quit-to-title, shop, upgrades, victory→restart. ~12 s for all five.
  - **Coverage:** the five scenarios execute **500/507 (98.6%)** of -O0 test functions, 444/450 at -O2
    (Doom demos: ~50%).
  - **Determinism:** identical streams across reruns, gcc vs clang, -O0..-O3, and an ASan+UBSan build;
    sanitizers clean. Two issues fixed before freezing: negative left shifts (UB) in `INT2FIX`, and
    unspecified argument evaluation order (two RNG draws in one call, gcc≠clang).
  - **Oracle checks (gcc -O2):** 0/24 behavior-neutral size-changing splices change any stream;
    6/8 deliberately broken functions caught (frames, audio or state, within a few hundred ticks);
    the 2 misses are tie-break tweaks with no effect in these runs.
  - **Pipeline is game-generic now:** `gamedecomp.games` (build kind, binary, scope, context dirs,
    oracle runs); `splice`, `roundtrip`, `score`, `prompts` take `--game`. Doom round-trip re-verified.
  - **Control on the frozen game** (original source through `gamedecomp.score`): gcc-O0 507/507 compile,
    507/507 asm exact, 500/500 covered behavior pass; gcc-O2 450/450, 450/450, 444/444.
  - Scorer control found one clash, fixed before freezing: a file-scope array named `code` collided with
    the prelude's Ghidra `code` typedef (renamed `program`; locals named like Ghidra types are fine).
  - Test scope = whole program, including the autoplayer and the 8 oracle hash functions (lf_hash.c);
    analysis can exclude lf_hash.c if wanted (still ≥495 functions).

- [x] **Step 8, training data (2026-11-22).** gcc -O0..-O3 builds of ioq3 (client, GL1/GL2 renderers,
  baseq3 cgame/qagame/ui) and yquake2 (client, game, GL1/GL3/soft renderers) via `gamedecomp.ports`
  (CMAKE_BUILD_TYPE=None, project's fixed flags; system libs instead of ioq3's bundled codecs;
  third-party paths excluded: thirdparty/, glad/, curl/, unzip/, stb). One binary per body of code
  (no missionpack/dedicated-server/GLES duplicates). 44 binaries; all builds 40 s.
  - `gamedecomp.trainprep`: DWARF + Ghidra + join for every binary. **Join ≥ 99.2% on all 44**
    (ioq3 100% everywhere; yquake2 99.2–100% at -O2/-O3); 9 decompile failures in total.
    `data/train/join_report.tsv`. Ghidra wall time ~50 min with 6 parallel jobs.
  - Fixed the known DW_AT_ranges issue first: hot/cold-split functions now use their entry range
    (test added). Doom's `src/doom/` joined sets are unchanged by it.
  - `gamedecomp.pairs`: one pair per (port, opt, source function), prompt built exactly like the test
    prompts. 22,135 pairs, of which 20,020 fit 4096 tokens. Median prompt ~680 tokens, target ~160.
    Context lookup now prefers the declaration nearest the function's directory (ioq3 has duplicate
    names across renderers/modules); Doom test prompts are byte-identical under the new rule.
  - **Near-dup check (`gamedecomp.dedup`, MinHash 128 perms, 5-token shingles):** 8,111 training
    functions vs. 1,232 test functions (Doom src/doom + Lanternfall): **0 near-duplicates at J ≥ 0.8**,
    and still 0 at J ≥ 0.5. Within train: 325 clusters (27 span both ports), 399 functions dropped,
    7,712 kept.
  - **Final set (`gamedecomp.split`):** split by function (5% val by stable hash), train subsampled
    evenly over opt levels: **15,000 pairs** (O0 4,062 / O1 4,062 / O2 3,648 / O3 3,228; ioq3 7,538 /
    yquake2 7,462), 5,853 unique functions, 17.5M tokens. Val: 1,017 pairs, 390 functions.
    Dropped: 1,098 dedup, 2,019 too long. sha256 train.jsonl `e0f9b063…49dc3`,
    val.jsonl `9b6eb769…7b45` (files gitignored; regenerate with the commands above).
  - Limitation: a forward typedef (`typedef struct edict_s edict_t;`) does not pull in the struct body;
    very large structs would be stubbed by the 2500-char cap anyway. Same rule for train and test.
  - quakespasm/C++ ports not needed for 10–20k pairs; available if more data is wanted.

- [x] **Step 9, game LoRA (2026-11-23). H1 not supported: the game LoRA is worse than un-tuned 9B-v2.**
  bf16 LoRA (not 4-bit QLoRA: the 9B base fits in 32 GB with gradient checkpointing, and bf16 is faster
  and loses nothing), r=16, alpha=32, dropout 0.05, all attention+MLP projections, lr 2e-4 cosine, 3% warmup,
  1 epoch, effective batch 16, loss on target+EOS only (`configs/lora.yaml`, shared by every adapter).
  54.5M trainable params. 938 steps, ~3 h 55 min, GPU ~30-32 GB, no crashes.
  Val loss (200 fixed val pairs): 0.49 before -> 0.255 (step 200) -> 0.238 (step 400) -> **0.234** final.
  Served with vLLM `--enable-lora --max-lora-rank 16`; same prompts, greedy, one attempt.
  Target function found in the output: Doom 701/706, 597/612; Lanternfall 502/504, 439/441.

  Same function sets per row (fits subset; Doom Ghidra row from step 5 on the same subset).
  asm sim = mean over compiled / over all (0 if not compiled); behavior = pass / replay-covered.

  | game | gcc | system | compiles | asm exact | asm sim | behavior pass |
  |---|---|---|---|---|---|---|
  | Doom | -O0 | Ghidra | 122 (17.3%) | 38 (5.4%) | 0.805 / 0.139 | 36/334 (10.8%) |
  | Doom | -O0 | 9B-v2 | 452 (64.0%) | 150 (21.2%) | 0.813 / 0.520 | 127/334 (38.0%) |
  | Doom | -O0 | 9B-v2 + game LoRA | 264 (37.4%) | 104 (14.7%) | 0.853 / 0.319 | 81/334 (24.3%) |
  | Doom | -O2 | Ghidra | 63 (10.3%) | 40 (6.5%) | 0.833 / 0.086 | 23/315 (7.3%) |
  | Doom | -O2 | 9B-v2 | 333 (54.4%) | 114 (18.6%) | 0.704 / 0.383 | 93/315 (29.5%) |
  | Doom | -O2 | 9B-v2 + game LoRA | 187 (30.6%) | 67 (10.9%) | 0.772 / 0.199 | 59/315 (18.7%) |
  | Lanternfall | -O0 | Ghidra | 95 (18.8%) | 21 (4.2%) | 0.722 / 0.136 | 79/497 (15.9%) |
  | Lanternfall | -O0 | 9B-v2 | 382 (75.8%) | 140 (27.8%) | 0.821 / 0.622 | 260/497 (52.3%) |
  | Lanternfall | -O0 | 9B-v2 + game LoRA | 204 (40.5%) | 120 (23.8%) | 0.882 / 0.357 | 179/497 (36.0%) |
  | Lanternfall | -O2 | Ghidra | 48 (10.9%) | 27 (6.1%) | 0.767 / 0.084 | 47/435 (10.8%) |
  | Lanternfall | -O2 | 9B-v2 | 289 (65.5%) | 106 (24.0%) | 0.715 / 0.468 | 172/435 (39.5%) |
  | Lanternfall | -O2 | 9B-v2 + game LoRA | 170 (38.5%) | 103 (23.4%) | 0.822 / 0.317 | 140/435 (32.2%) |

  When the LoRA output compiles it is better: higher asm similarity, and behavior pass among
  replay-covered compiled functions 76% vs 61% (Doom -O0), 88% vs 69% (Lanternfall -O0). It compiles far less:
  - **Undeclared identifiers** (Doom -O0: 207 vs 58 for 9B-v2; Lanternfall -O0: 181 vs 57). The LoRA writes
    project-style macro/enum names it cannot see (`SHIFT16XYZ`, `ARRLEN`, `QF_ALIVE`, `FL_INUSE`, ...).
    Cause in the training data: 1864/1983 sampled training targets that use ALL_CAPS names use at least one
    that is absent from the prompt, because the external-symbol context (decision 2) lists types, globals and
    callee prototypes but not `#define`s or enum constants. Fine-tuning teaches "emit the project's macro".
  - **`static` on non-static functions** (74 Doom / 78 Lanternfall "static declaration follows non-static"):
    29% of training targets start with `static` (Quake ports); the LoRA writes `static` on 56% of Doom and
    29% of Lanternfall outputs, un-tuned 9B-v2 on 0%. Ghidra's pseudo-C cannot show linkage.
  Both diagnoses come from test-set outputs; any change to training data or context would be a post-hoc
  change and must be reported as such (asked Jake before changing anything).
  Outputs in `runs/game-lora/`, un-tuned Lanternfall in `runs/9b-v2/lanternfall-*` (gitignored).

- [x] **Step 9b, fixed variant (2026-11-23, POST-HOC, approved by Jake after seeing step-9 test results).**
  Changes, applied to every model alike: context v2 = v1 + object/function-like macros and enum
  constants the function uses (whole enum, or only the used constants if > 2500 chars; macros used by
  those macros, two levels) -- `context.build(..., version=2)`, `--context 2`. Training targets with
  `static`/inline keywords stripped from the function head (`pairs --strip-static`). Same LoRA
  hyperparameters, same 15k-pair size: `data/pairs-v2/` train `7b118a4a…c7f0` (5,785 functions, 18.2M
  tokens), val `840cbb27…30a0`. Unseen ALL_CAPS names in training targets 94% -> 37% (rest: NULL,
  comment words, GL/AL constants, #ifdef switches). Test fits: Doom 691/725, 593/640; Lanternfall
  502/507, 439/450. Val loss 0.206 -> 0.188 (step 800) -> 0.189 final (not comparable to v1: different val
  prompts/targets). Training ~4 h 10 min, no crashes.
  Results in `docs/RESULTS.md` (`python -m gamedecomp.results`), compared with un-tuned 9B-v2 given the
  SAME context v2:

  | | compiles 9B-v2 -> LoRA v2 | asm exact | behavior pass (of covered) | paired pass (both compile) |
  |---|---|---|---|---|
  | Doom -O0 | 65.6% -> 73.4% | 21.7% -> 20.8% | 42.3% -> 42.9% | 68.0% vs 66.3% (n=169) |
  | Doom -O2 | 54.5% -> 67.5% | 20.4% -> 21.2% | 31.8% -> 34.1% | 60.6% vs 53.3% (n=137) |
  | Lanternfall -O0 | 79.9% -> 88.8% | 28.3% -> 35.1% | 55.4% -> 61.6% | 70.4% vs 68.7% (n=371) |
  | Lanternfall -O2 | 68.3% -> 84.5% | 25.5% -> 34.2% | 41.1% -> 52.2% | 62.7% vs 62.7% (n=268) |

  Reading: with the context fixed, the game LoRA compiles more often everywhere (+8 to +16 points) and
  wins clearly on the unseen game (Lanternfall behavior +6 / +11 points, asm exact +7 / +9), barely on Doom.
  On functions both compile, behavior is equal or slightly worse: the gain is "more outputs build",
  not "each built output is more correct". Context v2 alone moves un-tuned 9B-v2 by +0-4 compile points.
  Outputs in `runs/9b-v2-ctx2/`, `runs/game-lora-v2/`, adapter `runs/lora/game-9b-v2-v2/final` (gitignored).

- [x] **Step 10, controls (2026-11-24), fixed-variant setting (context v2, no-static targets).**
  Non-game LoRA: 9B-v2 on 15k pairs from `LLM4Binary/decompile-ghidra-100k` (`gamedecomp.nongame`; 4 near-dups
  of test dropped; no symbol context available; train `5a85e5cc…d669`), final val loss 0.143.
  Yi-Coder-9B (rev bc6e63fd) + game LoRA on `data/pairs-v2`, final val loss 0.212 (9B-v2 game LoRA v2: 0.189).
  Same `configs/lora.yaml`. Full tables in `docs/RESULTS.md`. compiles / asm exact / behavior:

  | set | 9B-v2 | 9B-v2 + game LoRA | 9B-v2 + non-game LoRA | Yi-Coder + game LoRA |
  |---|---|---|---|---|
  | Doom -O0 | 65.6 / 21.7 / 42.3 | 73.4 / 20.8 / 42.9 | 66.6 / 20.7 / 41.0 | 67.7 / 17.7 / 34.3 |
  | Doom -O2 | 54.5 / 20.4 / 31.8 | 67.5 / 21.2 / 34.1 | 53.6 / 19.2 / 29.5 | 65.4 / 17.5 / 28.5 |
  | Lanternfall -O0 | 79.9 / 28.3 / 55.4 | 88.8 / 35.1 / 61.6 | 76.7 / 27.1 / 53.1 | 88.8 / 27.7 / 54.3 |
  | Lanternfall -O2 | 68.3 / 25.5 / 41.1 | 84.5 / 34.2 / 52.2 | 68.1 / 26.4 / 41.8 | 82.5 / 30.5 / 48.5 |

  Reading: the non-game LoRA ≈ un-tuned (the gain is from game data, though the non-game data lacks the
  context block). Yi + game LoRA matches the compile gain on Lanternfall but is worse on exact/behavior
  everywhere; paired behavior 47–62% vs 55–72% for the 9B-v2 systems -> decompilation pretraining matters.
  Outputs in `runs/nongame-lora/`, `runs/yi-game-lora-v2/` (gitignored).

> **Toolchain changed.** The Doom counts (725 / 640 / 82) and the build verification were done on
> Ubuntu 24.04 + gcc 13. This machine has gcc 15 (defaults to C23) and clang 21. Re-measured in step 2:
> identical counts, no `-std` pin needed. Report the toolchain used (gcc 15.2, clang 21.1.8).

## Next tasks, in order

Each task lists the evidence that counts as done.

1. ~~**Environment on the 5090.**~~ Done. Run `setup_wsl.sh`, `setup_python.sh`, `install_ghidra.sh`.
   Done when `check_gpu.py` passes in `.venv` and `.venv-vllm`, and `env/*.lock` + `env/ghidra.version` are committed.
2. ~~**Ghidra export on Doom.**~~ Done. Run `ghidra_export.sh` on `gcc-O0` and `gcc-O2` stripped binaries.
   Fix `ExportDecompiled.java` if needed (it has never been run). Done when the DWARF↔Ghidra join
   rate on `src/doom/` out-of-line functions is ≥ 95%, reported per opt level.
3. ~~**Round-trip check (riskiest assumption).**~~ Done. Splice each *original* Doom function back in
   unchanged via the splice tool, rebuild, confirm the binary is behavior-identical. Done when the
   splice tool exists and the round-trip pass rate is reported. Functions that fail round-trip are
   excluded from the test set and counted.
4. ~~**Behavioral oracle.**~~ Done. Get `doom1.wad` (shareware v1.9, freely redistributable) into `data/wad/`.
   Its built-in DEMO1–3 replay under Chocolate Doom. Run headless (`SDL_VIDEODRIVER=dummy`,
   `-nosound`, `-timedemo`/`-nodraw`); check `-statdump` output first since Chocolate Doom
   ships it for regression testing, then add a per-tic state hash (player mobj x/y/z/angle +
   P_Random index) if statdump is too coarse. Verify these flags exist in the pinned version.
   Done when the original build produces a stable hash across 3 runs and a deliberately
   broken function changes it.
5. ~~**Ghidra baseline number.**~~ Done. Raw Ghidra pseudo-C spliced in (plus a small header typedef'ing
   Ghidra types like `undefined4`). Report compile rate and demo pass rate for gcc -O0/-O2.
   This is the first real result.
6. ~~**Un-tuned 9B-v2 number.**~~ Done. vLLM server, exact LLM4Decompile-Ref prompt, external-symbol
   context, greedy decoding, same splice-and-score. Doom gcc -O0/-O2 first.
7. ~~**Synthetic test game.**~~ Done, frozen. ≥ 500 functions, deterministic, input replay + per-tick hash.
   Freeze and record its sha256 here: `SHA256 = 2788a4cd72d5152702a91099276e562a54931c81b0e08ad67f5b7d969d6851cd` (frozen 2026-11-22, before any training;
   `bash scripts/synth_sha256.sh`, guarded by `tests/test_synth_frozen.py`). Must happen before step 9.
8. ~~**Training data.**~~ Done. Build all train ports at -O0..-O3 (gcc first; clang if time), DWARF extract,
   Ghidra export, build pairs, MinHash near-dup within train and train↔test, subsample 10–20k pairs.
   Start with ioq3 + yquake2 (C, cmake/make, least friction); add C++ ports after.
9. ~~**Game LoRA on 9B-v2**~~ Done (bf16 LoRA, not QLoRA; v1 negative, v2 post-hoc variant). Score on both test sets.
10. ~~**Controls**~~ Done: non-game LoRA (decompile-ghidra-100k subsample, same size), then Yi-Coder-9B + game LoRA.
11. ~~**Frontier baseline**~~ Done 2026-12-01: 200 functions per test set, Claude Opus 5.5 tool-less subagents; H3 supported (see H3 sections below).
12. **Analysis**: model × opt level × test set table with bootstrap CIs; readability metrics; figures.
    Done 2026-12-01: `gamedecomp.stats` -> `docs/STATS.md` (paired bootstrap, 10k resamples), `gamedecomp.figures` ->
    `docs/figures/` (fig1 main, fig2 -O0 vs -O2, fig3 compile-error types v1 vs v2). Readability: cut.
    No-context ablation (`--context 0`, `runs/prompts-noctx/`; placeholders still renamed), same functions as v2:
    removing the context block costs the un-tuned 9B-v2 21-46 pts compiles, 6-10 exact, 15-26 behavior; the game LoRA
    loses ~47-50 pts compiles. Without context the game LoRA is WORSE than un-tuned on Doom (compiles -10/-13,
    exact -3; undeclared errors 146 -> 233 at -O0: it invents names again) and only slightly better on Lanternfall
    (compiles +4/+6, exact n.s.). Non-game LoRA = un-tuned here too. -> The LoRA's gain is mostly learning to use
    the provided symbol context; absolute numbers are an assisted upper bound.
    Findings: game LoRA v2 − un-tuned compiles +7.8..+16.2 (all CIs exclude 0); exact/behavior gain significant on
    Lanternfall only; non-game LoRA ≈ un-tuned; H2 holds for compiles/behavior, not for asm exact.
13. **Slides, then report.** Presenting Dec 8; backup slides due Dec 2 11:59 AM (draft deck made 2026-12-01).

## Pre-registered before running: H4, rejection-sampling fine-tuning (2026-12-01)

Written before any sample was drawn. **H4: a LoRA trained on the game LoRA v2's own training-set outputs that
compile to exactly the original machine code beats game LoRA v2 on asm exact and on paired behavior
(functions every compared system compiles), on both test sets.** Setup: sample k outputs per training pair
(train split of `data/pairs-v2`, context v2) from game LoRA v2; splice each into its training game's source file
and compile that one file with the port's own flags minus LTO (`-flto` objects hold no machine code), both
original and candidate the same way; keep a sample iff its normalized function assembly (relocation targets
included) equals the original's. New LoRA from the base 9B-v2: verified samples first, topped up with original
targets to 15,000 pairs; same `configs/lora.yaml`. Compared with game LoRA v2 and un-tuned 9B-v2 on the v2
function sets, same scorer. Test sets are used only for the final scoring. Pilot first (500 pairs) to measure yield;
if yield is near 0 the experiment is reported as infeasible at this scale.

**H4 amendment after the pilot (2026-12-01 03:55, before the full run and before any test scoring).** Pilot,
500 training pairs × 4 samples (1 greedy + 3 at T=0.8). Sampler = game LoRA v2: 330/495 verifiable pairs have an
exact sample, but 689/1077 exact samples are verbatim copies of the training target (41% of greedy outputs are
verbatim): the LoRA memorized its own training set, so filtering its samples mostly returns the originals. Sampler =
un-tuned 9B-v2 (never trained on these pairs): 119/495 pairs (24%) exact (O0 37/129, O1 38/146, O2 22/118, O3
22/102), 83/365 exact samples verbatim. **Changed: samples come from the un-tuned 9B-v2.** Everything else as
pre-registered (verified sample replaces the target where one exists, lowest sample index first, `static` stripped as
in v2; originals elsewhere; 15,000 pairs; same hyperparameters; compared with game LoRA v2 and un-tuned 9B-v2).
Verifier checks: original targets 291/291 verifiable pairs exact (9 defined in headers, unverifiable); a volatile
probe is exact 1/117; whitespace + comment 116/117.

**H4 full run (2026-12-01).** Sampling 03:52-08:16, verification 11 min. 14,780/15,000 pairs verifiable (220 defined
in headers or not found). 3,593 pairs (24.3%) have an exact sample (greedy alone: 2,835); by opt O0 1159/4022,
O1 1226/4026, O2 670/3578, O3 538/3154; ioq3 1782/7462, yquake2 1811/7318. 8,469 pairs had at least one sample that
compiled. Of the 3,593 self-generated targets in `data/pairs-rfs`, 716 (20%) equal the original modulo whitespace,
so 2,877 are new text that compiles to the original machine code. The first training attempt died on a half-installed
`peft`/`trl` (left over from the interrupted `.venv` reinstall of 2026-11-30); reinstalled from the uv cache and
restarted training at 08:29, no change to data or hyperparameters.
Training slowed from ~18 to ~39 s/step after step ~560 (GPU memory full, 113 W at 98% util: most likely WDDM
spilling to system RAM); restarted from `checkpoint-700` at 13:30 (back to ~16 s/step). Final val loss 0.210
(game LoRA v2: 0.189; the val set is original targets, which this LoRA no longer trains on for 24% of pairs).

**H4 result (2026-12-01, scored on the v2 function sets): not supported as pre-registered.** rejection-sampling LoRA −
game LoRA v2, paired bootstrap 95% CIs (`docs/STATS.md`):

| | Doom -O0 | Doom -O2 | Lanternfall -O0 | Lanternfall -O2 |
|---|---|---|---|---|
| asm exact | **+2.3 [+0.4, +4.3]** | +0.5 [-1.7, +2.7] | +0.6 [-2.2, +3.6] | +0.5 [-2.3, +3.2] |
| behavior, compiled by all | +0.0 [-5.0, +5.0] (n=159) | **+9.1 [+3.0, +15.2]** (n=132) | **+4.4 [+1.1, +7.7]** (n=363) | +0.4 [-2.7, +3.4] (n=262) |
| compiles | -1.3 [-3.8, +1.2] | +1.7 [-1.0, +4.4] | -1.4 [-3.8, +1.0] | -0.2 [-2.7, +2.3] |

3 of 8 pre-registered comparisons significant, all positive; none negative. H4 needed both metrics on both test sets.
Exploratory (not pre-registered): on functions every system compiles (v2-section sets, n=109-338), game LoRA v2 is *below* un-tuned 9B-v2 on
behavior (Doom -O2 -8.3 [-14.7, -1.8]; others -1.3 to -2.2, n.s.), i.e. its compile gains come partly from
functions it gets wrong. The rejection-sampling LoRA keeps the compile gains (+6.5 to +15.9 vs un-tuned, all
significant) and is at or above un-tuned on that behavior subset (-1.9 to +3.0, n.s.). One reading: training on
targets the model can itself produce from the pseudo-C, rather than human source, costs nothing and may reduce the
"compiles but wrong" outputs. One run, one seed; not claimed.

## Pre-registered before running: H3 frontier run (2026-12-01)

Written before any function was sampled or any frontier output seen. **Model:** Claude Opus 5.5 (`claude-opus-5-5`)
as Claude Code subagents ("tool-less": a PreToolUse hook, `demo/guard.py` in `h3` mode, lets a subagent read only
its own batch file and write only its own answer files; no compiler, no source, no search, no feedback).
**Functions:** seeded random sample (seed 0) of 100 functions per test set and opt level (Doom -O0, Doom -O2,
Lanternfall -O0, Lanternfall -O2; 400 total) from the v2 function sets (prompts that fit 4096 tokens for every
v2 model). **Input:** the exact v2 prompt every other v2 model got (`runs/prompts-v2`, context v2), preceded by
the same 3 few-shot examples for every function (fixed, drawn from the *training* pairs `data/pairs-v2/train`,
seed 0: one -O0, one -O2, one -O3) and a fixed instruction to output only the function definition. 10 functions
per subagent (same game and opt level), each answered independently; one attempt per function. **Deviation from
decision 7:** decoding cannot be set to greedy for subagents (default sampling). **Scoring:** the same
splice-and-rebuild scorer as every other system; a missing or unextractable answer counts as not compiling.

**H3 test.** Lead = frontier − un-tuned 9B-v2 (context v2), paired on the sampled functions, pooled over -O0
and -O2 (200 functions per game). Primary metric: asm exact; secondary: behavior (replay-covered functions,
non-compiling = fail) and compiles. **H3 is supported if lead(Doom) − lead(Lanternfall) > 0 on asm exact with
a 95% bootstrap CI excluding 0** (functions resampled within each game, 10,000 resamples, seed 0). The same
difference is also reported against game LoRA v2. Memorization signal reported per game: share of frontier
outputs equal to the original source modulo whitespace and comments. Caveat stated up front: subagents load
the project `CLAUDE.md`, which names both test games (no code).

**H3 result (2026-12-01): supported** (`docs/H3.md`). 400/400 answers extracted; guard log: 481 calls, all
allowed (40 batch reads, 401 writes, 40 hand-backs), none denied. Claude Opus 5.5, 3-shot (compiles / asm exact /
behavior): Doom -O0 100 / 97 / 100%, Doom -O2 99 / 94 / 100%, Lanternfall -O0 94 / 49 / 91%, Lanternfall -O2
94 / 61 / 91% (un-tuned 9B-v2 on the same functions: 62/16/31, 49/18/27, 78/33/55, 70/25/38). Lead over un-tuned
9B-v2 on asm exact: Doom +78.5, Lanternfall +26.0; **DiD +52.5 [+43.0, +61.5]**. Also significant vs game LoRA v2
(+60.5) and on behavior (+26.1) and compiles (+24.0). Memorization: 84/100 and 88/100 Doom answers equal the
original source modulo whitespace/comments (median 21-23 lines; 9B models: 2-4), vs 25 and 22 on Lanternfall
(median 6 lines, short functions recoverable from the pseudo-C; 9B models: 6-7). Subagents said so themselves
("written largely from recall"). The frontier model is still far ahead on unseen code: +26 exact, +45 behavior.
Caveats: sampling not greedy; CLAUDE.md visible to subagents; Claude wrote Lanternfall (same model family).

## Pre-registered before running: H3 model-size sweep (2026-12-02, exploratory)

Written before any Sonnet or Haiku output was produced. **Models:** Claude Sonnet 5.5 and Claude Haiku 5.5 as
Claude Code subagents (`model: sonnet` / `model: haiku`; the model ID each subagent actually ran is read from its
transcript metadata and reported). **Everything else is the H3 run unchanged:** same 400 functions, same batch
text and 3 few-shot examples (batch files identical to Opus's except the answer paths), same tool-less guard,
same subagent prompt, one attempt, same scorer, same analysis (`frontier analyze --model sonnet|haiku` ->
`docs/H3-sonnet.md`, `docs/H3-haiku.md`). Exploratory: no new hypothesis; reported whatever the outcome.
**Readouts, per model:** (1) memorization: share of Doom answers equal to the original source modulo
whitespace/comments, next to Lanternfall's; (2) the H3 DiD on asm exact vs un-tuned 9B-v2 with its CI (does H3
hold at each size?); (3) lead over un-tuned 9B-v2 and over game LoRA v2 on Lanternfall alone (pooled -O0+-O2,
asm exact and behavior, 95% CI), i.e. does a smaller general model beat the 9B decompiler on unseen code.
Expectation written down, not tested: Doom verbatim share falls with model size faster than Lanternfall's.
Same caveats as H3 (non-greedy sampling, CLAUDE.md visible, Claude wrote Lanternfall).

**H3 model-size sweep result (2026-12-02).** 400/400 answers extracted per model; every subagent transcript
records the intended model (40 batches `claude-haiku-5-5`, 40 `claude-sonnet-5-5`). Guard: 968 calls allowed, 3
denied (2 task-list tool calls, 1 Edit that the subagent redid as a Write). Per set, compiles / asm exact / behavior
(%), and verbatim = answers equal to the original source modulo whitespace/comments:

| model | Doom -O0 | Doom -O2 | LF -O0 | LF -O2 | verbatim Doom / LF (of 200) |
|---|---|---|---|---|---|
| Opus 5.5 | 100/97/100 | 99/94/100 | 94/49/91 | 94/61/91 | 172 / 47 |
| Sonnet 5.5 | 98/89/100 | 96/84/96 | 87/45/80 | 83/48/79 | 140 / 31 |
| Haiku 5.5 | 93/53/94 | 89/54/93 | 84/25/80 | 67/26/60 | 42 / 14 |
| un-tuned 9B-v2 | 62/16/31 | 49/18/27 | 78/33/55 | 70/25/38 | (2-4 / 6-7 per set) |

(1) Memorization falls with size, much faster on Doom: verbatim Doom 86% -> 70% -> 21%, Lanternfall 24% -> 16% -> 7%.
(2) The H3 DiD on asm exact vs un-tuned 9B-v2 is significant at every size: Opus +52.5 [+43.0, +61.5], Sonnet +52.0
[+42.5, +61.5], Haiku +40.0 [+30.5, +50.0]. (3) Lanternfall only, pooled lead (asm exact / behavior): Sonnet vs
un-tuned +17.5* / +33.2*, vs game LoRA v2 +12.0* / +24.1*; **Haiku vs un-tuned -3.5 [-10.0, +3.0] / +23.6*, vs game
LoRA v2 -9.0 [-15.0, -3.0]* / +14.6***; compiles: Haiku vs game LoRA -8.0*. So on unseen code the smallest Claude
model no longer beats the 9B decompilers on exact reconstruction (the game LoRA is significantly ahead of it), but
it still produces behaviorally correct code far more often. Haiku's Doom lead (+36.5 exact) with only 21% verbatim
says partial recall (names, structure) helps even when the text isn't reproduced. Full tables: `docs/H3-sonnet.md`,
`docs/H3-haiku.md`. Same caveats as H3.

## Pre-registered before running: compile-feedback retries (2026-12-02)

Written before any retry was generated. Decision 7's optional setting, reported separately from the one-attempt
main comparison. **Models:** un-tuned 9B-v2 (context v2, `runs/9b-v2-ctx2`) and 9B-v2 + game LoRA v2
(`runs/game-lora-v2`), one vLLM server (LoRA via `--lora-modules`), greedy. **Functions:** all functions of the v2
sets (Doom/Lanternfall x -O0/-O2); only those whose one-attempt candidate does not compile are retried. **Rounds:**
up to 2 extra attempts (3 in total). **Prompt for attempt k+1** (`gamedecomp.retry`): the unchanged Ref prompt, then
the model's previous function (or its raw output if no function was extracted), then
`# This source code does not compile:` / `# <first compiler error, path and line numbers removed>` /
`# What is the source code?`. Only the latest attempt is shown. If the prompt no longer leaves room for a
completion as long as the original fit rule allowed (target tokens + EOS within 4096), the function keeps its failed
candidate and is counted ("no room"). Every round is scored by the unchanged splice-and-rebuild scorer. The compiler
error comes from building in the original source tree, i.e. the same build the scorer uses; nothing from the
original function body is shown. **Readouts** (`docs/RETRY.md`, paired bootstrap, 10,000 resamples, seed 0):
(1) per model and set, gain from retries in compiles, asm exact and behavior (replay-covered, non-compiling = fail);
(2) game LoRA v2 − un-tuned 9B-v2 with 1 attempt vs with up to 3 (does the LoRA's compile advantage survive
retries?); (3) the same pooled over the four sets. No hypothesis is claimed; expectation written down: retries
raise compiles for both models clearly, asm exact much less, and shrink the LoRA's compile lead.

**Added 2026-12-02 during the greedy run, before running it: exploratory sampled-retry variant.** Seen so far
(un-tuned 9B-v2, Doom -O0 round 1): 156/218 greedy retries repeat the failed function byte for byte and 185/218
hit the same first error; 14/218 compile. Greedy decoding plus a feedback format the model was never trained on
mostly reproduces the previous answer. Variant: identical protocol and prompts, but each retry is sampled
(temperature 0.8 as in H4's sampling, top_p 0.95, per-request seed = crc32 of function key and round), up to 2
rounds, same two models and sets (`retry run --temperature 0.8` -> `runs/retry-s08-*`, `docs/RETRY-sampled.md`).
Same readouts. Exploratory and labeled as such; the greedy run stays the pre-registered result.

**Compile-feedback retry result (2026-12-02): retries barely help** (`docs/RETRY.md`, sampled variant
`docs/RETRY-sampled.md`). Pooled over the four v2 sets (2,225 functions per model), gain from up to 2 extra attempts:

| | compiles | asm exact | behavior |
|---|---|---|---|
| un-tuned 9B-v2, greedy retries | +2.3 [+1.7, +3.0] | +0.7 [+0.4, +1.1] | +1.6 [+1.0, +2.3] |
| game LoRA v2, greedy retries | +0.9 [+0.5, +1.3] | +0.3 [+0.1, +0.6] | +0.5 [+0.1, +0.8] |
| un-tuned 9B-v2, sampled retries (exploratory) | +3.1 [+2.4, +3.8] | +0.9 [+0.5, +1.3] | +2.3 [+1.5, +3.0] |
| game LoRA v2, sampled retries (exploratory) | +1.5 [+1.0, +2.0] | +0.3 [+0.1, +0.5] | +0.6 [+0.3, +1.0] |

All gains are significant but small; the largest single-set gain is +5.0 compiles (un-tuned, Lanternfall -O2, greedy).
Why: the models ignore the feedback. Of the first-round retries, 67% (un-tuned) / 72% (LoRA) repeat the failed
function byte for byte under greedy decoding, and 84% / 82% fail with the same first error; sampling at T=0.8 lowers
the exact repeats to 39% / 57% but the same-error rate stays at 79% / 78%. Neither model was trained on a feedback
format, and many errors name things the prompt never shows (file-static variables such as Doom's `fuck` counter in
`AM_drawFline`), which no retry can fix. 54 (un-tuned) / 38 (LoRA) failing functions had no room for a retry (greedy run).
The game LoRA's lead over un-tuned 9B-v2 survives retries in every set where it was significant: pooled compiles
+11.1 -> +9.7 (greedy) / +9.5 (sampled), asm exact +3.2 -> +2.8 / +2.5, behavior +5.7 -> +4.5 / +4.0, all CIs > 0.
Expectation written down beforehand ("retries raise compiles clearly") was wrong; the lead did shrink slightly.
For the report: one paragraph + this table; with an off-the-shelf Ref model, compile feedback needs a model trained to
use it (or a model that follows instructions, cf. H3), not just a retry loop.

## Demo: agent patches stripped Lanternfall (2026-12-01, case study, not pre-registered)

Details, numbers and reproduction in `demo/README.md`. Task: "make the player move twice as fast; nothing
else should change". A general-purpose Claude subagent sees only the stripped -O0 binary through `demo/q`
(raw Ghidra export, disassembly, bytes; no symbols, no context block); a PreToolUse hook (`demo/guard.py`)
denies every other tool and command. 2 runs Ghidra-only (A1, A2), 2 runs with `lift` = game LoRA v2 on raw
pseudo-C (B1, B2). Verified by measuring the player's speed under gdb with a held direction, and by
replaying the 5 scenarios (all complete).

- The intended source edit (speed stat x2) only gives 1.69x: a shared 0x8000 velocity clamp caps it
  (0.2962 -> 0.5000 tiles/tick). All 4 runs found that from the code and added a player-only clamp change;
  all 4 patches give exactly 2.000x (0.5924-0.5925). 46-60 queries, about 4 minutes each.
- All 4 runs noticed Ghidra prints a .rodata table read as a literal (0x1c71) and folds speed*2/3 (0x12f6).
- `lift` misled both B runs every call and was never used (invented Quake/emulator/audio names, wrong
  constants). The no-context ablation in miniature; the demo says nothing in the LoRA's favour.
- Caveats: one task; Claude wrote Lanternfall and is the agent; subagents load CLAUDE.md (names Lanternfall).

## Cut list (drop from the top when time runs short)

Already cut (2026-11-23): agent-harness/WebAssembly stretch goal; extra training ports (quakespasm, Wolf4SDL,
OpenJK, dxx-rebirth, Vanilla-Conquer -- training is ioq3 + yquake2 only, a stated limitation: one engine
family); clang builds; -O1/-O3 on the test sets (H2 tested as -O0 vs -O2).

Not cut (Jake, 2026-11-30): compile-feedback retries (decision 7's optional separate setting). Done 2026-12-02, see the retry result below.

Next, in order:
1. LLM-judge readability (200-fn sample)
2. Local-variable name match
3. Frontier runs beyond ~200 functions per test set
4. Yi-Coder-9B control (already training; cut only its analysis)

Never cut: Ghidra baseline, un-tuned 9B-v2, game LoRA, both test sets, behavioral eval on Doom.

## Calendar

| Target | Milestone |
|---|---|
| Nov 24 | Steps 1–5 (environment, Ghidra join, round-trip, oracle, Ghidra baseline number) |
| Nov 27 | Step 6 (un-tuned number) and step 7 (synthetic game frozen) |
| Nov 30 | Step 8 (training data) and step 9 (game LoRA trained and scored) |
| Dec 1 | Draft slides with whatever results exist (day-1 slides due Dec 2, 11:59 AM) |
| Dec 2–6 | Steps 10–12 |
| Dec 7–11 | Final report |
