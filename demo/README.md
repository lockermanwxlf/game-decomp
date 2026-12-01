# Demo: "make the player move twice as fast" on stripped Lanternfall

A case study, not part of the pre-registered evaluation. A Claude subagent gets only the stripped
`-O0` Lanternfall binary through `demo/q` and must patch it so the player moves 2x as fast while
nothing else changes. Lanternfall is a test set, but nothing here trains or tunes on it; the frozen
tree `synth/lanternfall` is only read (the ground-truth edit is built in `data/demo/truth-O0/`).

## Pieces

| File | What it does |
|---|---|
| `demo/q`, `demo/q.py` | The agent's only tool. Reads `data/demo/<target>/binary.stripped` and Ghidra's raw export (Ghidra's FUN_/DAT_ names, no `.symtab` renaming, no context block). Commands: funcs, show, callees, callers, refs, strings, bytes, disasm, lift (optional: the game LoRA v2 via vLLM, raw pseudo-C prompt, no context), patch (records, never writes the binary). No command takes a path. Every call is logged to `data/demo/runs/<run>/log.jsonl`. Active target/run: `data/demo/active`. |
| `demo/guard.py` | PreToolUse hook (in `.claude/settings.local.json`). For subagent tool calls only (payload has an `agent_id`): allows `demo/q <plain words>` and the subagent's hand-back; denies everything else (Read, Grep, any other shell command, pipes, quotes). Main-session calls are untouched. Decisions logged to `data/demo/guard.log`. |
| `demo/verify.py` | `truth`: builds a copy of the frozen source with the player's speed stat doubled (`FRACUNIT / 9` -> `2 * FRACUNIT / 9` in `lf_ent.c`). `check`: applies patch sets to copies of the stripped binary, replays the 5 autoplayer scenarios, compares per-tick state hashes with the truth build and the unpatched game. |
| `demo/speed.py` | Reads the player's position every tick under gdb. Default: autoplayer replays. `--cruise`: forces a held direction (150 ticks each way) and reports the speed the player settles at. |

## What happened (2026-12-01)

The intended source edit (speed stat x2) is NOT a 2x speed-up: every entity's velocity is clamped to
0x8000 (0.5 tiles/tick) in the shared physics step, and with friction 0.8125 the doubled push would
settle at 0.59 tiles/tick, so the player is capped at 1.69x. All four agent runs found this from the
code alone and added a player-only clamp change; all four patches give exactly 2x. Ghidra's pseudo-C
also hides that the speed is a table read (it prints the loaded .rodata value 0x1c71 as a literal, and
folds speed*2/3 into 0x12f6); every run caught that in the disassembly.

| Variant | queries | patch | cruising speed (tiles/tick) | vs unpatched | hashes = source edit |
|---|---|---|---|---|---|
| unpatched | | | 0.2962 | 1.000 | 0/5 |
| source edit (speed stat x2) | | | 0.5000 | 1.688 | 5/5 |
| control: table word x2 | | .rodata 0x121368 | 0.5000 | 1.688 | 5/5 |
| control: clamp raised for all | | 0x10a9d8 | 0.2962 | 1.000 | 0/5 |
| A1, Ghidra only | 50 | `speed/2` -> `(speed>>1)*2`; player-only clamp x2 inside the clamp function | 0.5924 | 2.000 | 0/5 |
| A2, Ghidra only | 56 | drop `sar` (`/2`); player-only clamp x2 at the call site | 0.5925 | 2.000 | 1/5 |
| B1, + LoRA lift | 60 (3 lift) | table word x2; player-only clamp x2 at the call site | 0.5925 | 2.000 | 1/5 |
| B2, + LoRA lift | 46 (3 lift) | load -> `mov $0x38e2`; clamp `0x8000 << (type==1)` | 0.5925 | 2.000 | 1/5 |

"hashes = source edit": B1, A2 and B2 agree with the source edit tick-for-tick until the player first
reaches the old cap (ticks 103-828), and in scenario 3, where it never does. All patched games complete
all 5 scenarios. The guard denied one piped command in every run and one patch with an invisible
zero-width space in its hex (B1); there were no attempts to read files.

`lift` (game LoRA v2, raw pseudo-C, no context block) misled both B runs every time it was called, and
neither used it: the move function came back as Quake-style `fire_shot(edict_t *self)` with wrong
constants (7201/7200 for 7281, `*2/5` for `*4/5`), the physics step as an emulator `scroll_screen`, the
friction function as audio code with 0xd000-style factors turned into small integers. This is the
no-context ablation result seen up close: without the context block the LoRA invents a codebase.

Reproduce: `python demo/verify.py truth`; then
`python demo/speed.py --cruise unpatched=data/demo/controls/none.jsonl --truth A1=data/demo/runs/A1-ghidra/patches.jsonl ...`
and `python demo/verify.py check NAME=patches.jsonl ...`. To run an agent: write `data/demo/active`
(`{"target": "data/demo/lf-O0", "run": "data/demo/runs/<name>", "lift": false}`; with `"lift": true,
"lift_model": "gamev2"` serve the LoRA in vLLM first), make sure the hook in `.claude/settings.local.json`
is registered, spawn a general-purpose subagent with the task prompt, then move `data/demo/active` away
(the guard is inert without it).

## Caveats

- One task, two runs per condition: a case study. The agent's success says nothing about the LoRA;
  the agent ignored it.
- Claude wrote Lanternfall, and the agent is Claude (a fresh subagent with no memory of it). Subagents
  also load `CLAUDE.md`, which names Lanternfall as the synthetic test game (no code details); A1 echoed
  that phrase after reading the binary's usage string.
- The guard blocks file access by tool, but the subagent runs on the same machine; the logs are the audit.
