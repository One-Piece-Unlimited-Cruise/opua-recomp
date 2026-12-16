# One Piece: Recompiled Adventure: one loop iteration

The recompilation is driven by repeated iterations of this protocol, by the main session (`/loop` with this
file as the prompt, or a Ralph loop) and by `opua-recomp` worker agents for scoped sub-tasks. Each iteration
moves one milestone in [STATUS.md](STATUS.md) or removes one blocker. It never ends without updating STATUS.md.

The game is One Piece Unlimited Adventure (Wii NTSC-U `RIPEAF`); its inputs are in `projects/opua/` and every tool
defaults to that project (`build.ps1 -Project`, `--project` on the node tools). Every guest address in
`runtime/src/hle/**` that came with the Unlimited Cruise 2 code base (2026-12-07) is a UC2 (`RIUPAF`) address: a
candidate only, never evidence for OPUA until confirmed in Ghidra project `opua`. STATUS.md lists what is ported.

## Starting the loop

In a Claude Code session in this repo. Ghidra does not have to be running: when `list_instances` has no `opua`,
the session (or the worker that needs Ghidra) starts it on the project as `.claude/ghidra-mcp/project.md`
"Starting Ghidra" says.

```text
/loop Run one iteration of programs/Recomp/LOOP.md for One Piece: Recompiled Adventure.
```

`/loop` without an interval lets each iteration pace the next one. A Ralph loop (`/ralph-loop`) with the same
prompt works too. Cloud routines cannot reach Ghidra, Dolphin or the disc dump, so the loop runs locally.

## Tools

| Command | What it proves |
|---|---|
| `node programs/Recomp/tools/status.mjs` | metrics block in STATUS.md (map, rebind, translate, compile, last run) |
| `powershell -File programs/Recomp/tools/build.ps1 [-Stage map|rebind|translate|configure|compile]` | pipeline; logs in `build/logs/` |
| `powershell -File programs/Recomp/tools/run.ps1 -Seconds 20 [-Headless]` | bounded run; `build/logs/run.log` |
| `node programs/Recomp/tools/check-bindings.mjs [--list]` | every HLE binding sits on a function start whose OPUA name matches the MKWii symbol, or on a cited override; no address bound twice |

A crash naming a guest address `0xF0xxxxxx` is an `OPUA_TODO` poison: the runtime used an MKWii address
`0x80xxxxxx` that has no OPUA counterpart yet (`projects/opua/rebind_report.md`).

## Iteration

1. **Orient.** `node programs/Recomp/tools/status.mjs` and read `programs/Recomp/STATUS.md`
   (current blocker, next steps, temporary debug edits).
2. **Pick one target**: the current blocker, else the first open next step. Register it in the open-points ledger
   (`node .claude/hooks/opua-loop.mjs add "<target>" --test "<check that fails today>"`).
3. **Reproduce.** Run the cheapest check that shows the failure today: a build stage
   (`powershell -File programs/Recomp/tools/build.ps1 -Stage <stage>`), a run (`tools/run.ps1` once it exists),
   or a translator test. Keep the failing output in `build/logs/`.
4. **Read before guessing.** For runtime behaviour, read the game's code in Ghidra (project `opua`, through the
   `ghidra-mcp:ghidra-agent-mcp` agent) and the upstream (MKWii) HLE it replaces. When the recomp and the game
   disagree, run the same moment in Dolphin (`programs/DolphinHarness`) and compare RAM.
5. **Fix the cause in the right layer**, never in `generated/`:
   - wrong/missing function start → `projects/opua/MAP.txt` inputs (Ghidra export, `sdk_names.tsv`)
   - MKWii address with no OPUA match → `projects/opua/rebind_overrides.tsv` + `build.ps1 -Stage rebind`
   - OPUA-specific SDK/engine behaviour → OPUA HLE in `runtime/src/hle/opua/`
   - wrong lifted instruction → translator + a translator test
6. **Prove it.** Rerun the failing check; it passes now. After any rebind change, `check-bindings.mjs` must exit 0. Mark the ledger point done with the command and result,
   then spawn `opua-verifier` with the id.
7. **Record.**
   - `node programs/Recomp/tools/status.mjs` (metrics block), then edit STATUS.md: milestone state, new current
     blocker, next steps, temporary debug edits.
   - New game facts (SDK globals, addresses, struct offsets) go into the vault page `entities/main-dol-layout`
     (or the page that owns the subsystem) and `obsidian-wiki memory sync`, as CLAUDE.md requires.

## Parallel work for workers

Hand `opua-recomp` agents work that does not touch the same files:

- **rebind batch**: resolve up to 20 TODO addresses from one library section of `projects/opua/rebind_report.md`
  ("Open rows per library": OS, VI, DVD, GX, AX/DSP/AI, NAND/ISFS/IOS, SC, EXI/SI/PAD, WPAD/KPAD/BT) by reading
  the game's SDK functions in Ghidra (project `opua`); output rows for `projects/opua/rebind_overrides.tsv`.
- **SDK naming batch**: name ambiguous Dolphin matches (`projects/opua/dsy_matches.txt`) in one SDK library
  range; output rows for `projects/opua/sdk_names.tsv`.
- **HLE module**: port one UC2 engine module in `runtime/src/hle/opua/` to OPUA (or prove OPUA lacks it), behind a
  switch.

Only the main session edits STATUS.md, runs the full build and merges worker output.
