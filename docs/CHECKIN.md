# Milestone check-in — game-decomp (Jake, solo, research track) · Tue Nov 24

**Question.** Can a LoRA on LLM4Decompile-Ref 9B-v2, trained on source-released game code, turn Ghidra's
pseudo-C for stripped functions from *held-out* games into C that recompiles, matches the assembly, and
behaves the same? Scored by splicing each output back into the real source, rebuilding, and replaying.

## 1. Data in hand
| | what | size |
|---|---|---|
| Train | ioq3 + yquake2, gcc -O0..-O3, Ghidra pseudo-C → original function (DWARF-joined, ≥99% join) | 15,000 pairs (20,020 fit 4096 tok) |
| Test 1 | Chocolate Doom `src/doom/`, stripped, gcc -O0 / -O2 | 725 / 640 functions |
| Test 2 | Lanternfall — synthetic C89 game written for this project, frozen (sha256) before training | 507 / 450 functions |
| Leak check | MinHash train↔test, J ≥ 0.8 (also checked at 0.5) | 0 near-duplicates |

Show: `python -m gamedecomp.show pair data/pairs-v2/train.jsonl 0` (a training pair: Quake II `misc_blackhole_think`, -O1) ·
`python -m gamedecomp.show lanternfall O0 P_ClampSpeed` (test input → every system → original)

## 2. Baseline, end to end (real numbers, `docs/RESULTS.md`)
Raw Ghidra pseudo-C spliced in: compiles **17% / 10%** (Doom -O0 / -O2), **19% / 11%** (Lanternfall).
Un-tuned 9B-v2: compiles **64% / 54%** (Doom), **76% / 66%** (Lanternfall); demo behavior pass 38% / 30% (Doom).

## 3. Main method — preliminary numbers
**As pre-registered: negative.** Game LoRA compiled *less* than the un-tuned model (Doom -O0 37% vs 64%).
Diagnosed: it invented macro names it never saw in the prompt (94% of training targets used such names) and
added `static` (Quake style). **Post-hoc fix** (labelled as such): give every model macros + enum constants in
the context; strip `static` from training targets. Same hyperparameters, same 15k size:

| un-tuned 9B-v2 → game LoRA (same context) | compiles | asm exact | behavior pass |
|---|---|---|---|
| Doom -O0 / -O2 | 66→**73%** / 55→**68%** | 22→21% / 20→21% | 42→43% / 32→34% |
| Lanternfall -O0 / -O2 | 80→**89%** / 68→**85%** | 28→**35%** / 26→**34%** | 55→**62%** / 41→**52%** |

Gain is "more outputs build", not "each built output is more correct" (paired check: equal or slightly worse).
Clear on the unseen game, small on Doom — consistent with H3 (base model has seen Doom).
Controls (same context, size, hyperparameters; compiles / asm exact / behavior, Lanternfall -O0): non-game LoRA
76.7 / 27.1 / 53.1% (≈ un-tuned → the gain comes from game data); Yi-Coder-9B + game LoRA 88.8 / 27.7 / 54.3%
(builds as often, less correct → decompilation pretraining matters). All sets in `docs/RESULTS.md`.

## 4. Plan · done / left / cut
**Done:** steps 1–9 (pipeline, oracles, synthetic game, training data, game LoRA ×2), both controls (step 10) trained and scored.
**Left (all Jake):** frontier model on ~200 fns/test set (needs API $ — ask) ·
bootstrap CIs + figures (Nov 26–30) · slides (Dec 2 or 7) · report (Dec 11).
**Already cut:** C++ / extra training ports (only Quake-family code: a stated limitation), -O1/-O3 and clang on
the test sets (H2 = -O0 vs -O2), retries/feedback loops.
**Cut next, in order:** LLM-judge readability → local-variable-name metric → frontier beyond 200 fns.

## Evaluation risks to discuss
- **Behavior coverage:** demos run ~half of Doom's functions (Lanternfall ~99%); a pass only means "no divergence
  on the replay". Example: LoRA's `A_FaceTarget` passes with a wrong flag on a branch the demos never take.
- **Post-hoc fix chosen after looking at test outputs** → report v1 as the main result, v2 as a variant.
- **Doom memorization** by the base model (4.6% verbatim outputs) — Lanternfall exists to control for it.
- Non-game control data has no symbol context and ~3× shorter functions (same pair count).

Presentation-day preference: ______ (Dec 3 / Dec 8)
