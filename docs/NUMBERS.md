# Numbers

Each cell: **compiles % / asm exact % / behavior pass %** (behavior is out of replay-covered functions). Within a table, every system is scored on the same functions. gcc, greedy decoding, one attempt per function. Source: `docs/RESULTS.md`.

## v1 (pre-registered main comparison)

| system | Doom -O0 | Doom -O2 | Lanternfall -O0 | Lanternfall -O2 |
|---|---|---|---|---|
| Ghidra | 17.3 / 5.4 / 10.8 | 10.3 / 6.5 / 7.3 | 18.8 / 4.2 / 15.9 | 10.9 / 6.1 / 10.8 |
| 9B-v2 | 64.0 / 21.2 / 38.0 | 54.4 / 18.6 / 29.5 | 75.8 / 27.8 / 52.3 | 65.5 / 24.0 / 39.5 |
| 9B-v2 + game LoRA | 37.4 / 14.7 / 24.3 | 30.6 / 10.9 / 18.7 | 40.5 / 23.8 / 36.0 | 38.5 / 23.4 / 32.2 |

## v2 (post-hoc fixed variant: + macros and enum constants in context, `static` stripped from training targets)

| system | Doom -O0 | Doom -O2 | Lanternfall -O0 | Lanternfall -O2 |
|---|---|---|---|---|
| Ghidra | 17.7 / 5.5 / 11.1 | 10.6 / 6.7 / 7.6 | 18.9 / 4.2 / 16.0 | 10.9 / 6.2 / 10.9 |
| 9B-v2, context v2 | 65.6 / 21.7 / 42.3 | 54.5 / 20.4 / 31.8 | 79.9 / 28.3 / 55.4 | 68.3 / 25.5 / 41.1 |
| 9B-v2 + game LoRA v2 | 73.4 / 20.8 / 42.9 | 67.5 / 21.2 / 34.1 | 88.8 / 35.1 / 61.6 | 84.5 / 34.2 / 52.2 |
| 9B-v2 + non-game LoRA | 66.6 / 20.7 / 41.0 | 53.6 / 19.2 / 29.5 | 76.7 / 27.1 / 53.1 | 68.1 / 26.4 / 41.8 |
| Yi-Coder-9B + game LoRA v2 | 67.7 / 17.7 / 34.3 | 65.4 / 17.5 / 28.5 | 88.8 / 27.7 / 54.3 | 82.5 / 30.5 / 48.5 |
| 9B-v2 + rejection-sampling LoRA (H4) | 72.1 / 23.2 / 41.4 | 69.1 / 21.8 / 37.4 | 87.5 / 35.7 / 64.0 | 84.3 / 34.6 / 51.7 |

The H4 row is on the same function sets as the rest of the v2 table (`docs/RESULTS.md`, H4 section).
