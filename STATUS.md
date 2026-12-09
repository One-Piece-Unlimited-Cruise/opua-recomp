# One Piece: Recompiled Adventure: status

The hand-off between sessions. Read this first; update it last. One iteration of the loop is described in
[LOOP.md](LOOP.md). Measured numbers live in the metrics block below (rewritten by `node programs/Recomp/tools/status.mjs`).

**Release 0.9.0 (2026-12-09, tag `v0.9.0`).** First tagged release: boots to the title, plays the opening with sound
and reaches player control on the island; saved-record loading (M7) and battles (M10) are not checked yet.

**Baseline (2026-12-07, version 0.1.0, scaffold).** The recompilation targets One Piece Unlimited Adventure (NTSC-U
`RIPEAF`, project `projects/opua/`). The code base is a copy of the tracked tree of *One Piece: Unlimited Recompilation
Episode 2* 1.0.0 (Unlimited Cruise 2, `RIUPAF`), which itself began as the Unlimited Cruise 1 recompilation (0.9.10).
Product names, ids, the launcher (`OpuaRecomp.Setup.*`), the CMake target (`opua_recomp` → `opua-recomp.exe`), the NAND
title (`00010000/52495045`), the region facts in `runtime/include/guest_abi/guest_region.h` and the version
(`launcher/Directory.Build.props`) are set for OPUA. The UC2 project data (`projects/opuc2/`) was not copied.

**Ported to OPUA (2026-12-07).** Every guest address the runtime uses now comes from the `opua` Ghidra project:
the translator map (`projects/opua/MAP.txt`, three SDK spans in `map_config.json` `sdkRanges`), the SDK bindings
(`rebind_overrides.tsv`, 326 cited rows; `check-bindings.mjs` 300/300), and the engine modules in
`runtime/src/hle/opuc/` (UC2 addresses kept only in `/*uc2:…*/` comments). The UC1/UC2 PC additions are removed:
PC button / PlayGuide pictures (`pc_pictures`, `pc_art.inc`, `tools/pcart_gen`, `tools/fishing_glyphs`), the
Cheats / Debug pause entries (`dev_menu`, `dev_pages`, `ai_view`) and the UC2 PC fishing module (`fishing_pc`;
OPUA's fishing 800519d4 differs). Kept: the keyboard / mouse virtual Wii Remote + Nunchuk (`wiimote_opuc`) and the
mouse camera on OPUA's BattleCamera. Engine modules can be switched off at run time with `OPUA_HLE_<NAME>=0`
(`opua_hle_switch.h`).

<!-- metrics:begin (tools/status.mjs) -->
```json
{
  "measured": "2026-12-07T23:19:01.922Z",
  "mapStarts": 15270,
  "mapNamed": 1755,
  "mapSdkNamed": 1197,
  "rebindMappedDistinct": 397,
  "rebindUnbound": 63,
  "rebindTodoDistinct": 5,
  "translatedFunctions": 15404,
  "translateOk": true,
  "compileErrors": 0,
  "compileLastLine": "[15/16] Linking CXX executable opua-recomp.exe",
  "executables": [
    "opua-recomp.exe"
  ],
  "runMilestones": [
    "M2 guest code ran OSInit",
    "M2 reached main",
    "M3 first GX draw",
    "M3 first GXCopyDisp (not yet a presented frame)",
    "M4 disc file read"
  ],
  "runFatal": null
}
```
<!-- metrics:end -->

## Milestones

| # | Milestone | Proof | State |
|---|---|---|---|
| P0 | Project inputs: `recomp.yml` (DOL hash, SDA bases, entry), `map_config.json` (`sdkRange`, fixed boot symbols) | files in `projects/opua/` | done: `sdkRanges` (80182ad4-801cab78, 802c7e38-80310054, 80322ac4-8034a120) |
| P1 | Function map: `ghidra_functions.txt` exported from Ghidra `opua`, `dsy_matches.txt`, `MAP.txt` | `build.ps1 -Stage map` exit 0 | done (15,080 starts, 1,755 named) |
| P2 | Rebind: SDK bindings point at OPUA addresses; `rebind_overrides.tsv`, `sdk_names.tsv`, `native_entries.tsv` | `build.ps1 -Stage rebind`, `check-bindings.mjs` exit 0 | done (397 mapped, 63 unbound with reasons, 5 TODO in unreachable HLE bodies) |
| P3 | Engine HLE modules in `runtime/src/hle/opuc/` ported to OPUA or disabled | no UC2 address left in `runtime/src/hle/opuc/` | done (vi_opuc unregistered: OPUA has no VIGetScanMode) |
| M0 | Whole main.dol translates to C++ with unsupported instructions disallowed | `build/logs/translate.log` exit 0 | done (15,214 functions) |
| M1 | Native build links `build/native/opua-recomp.exe` | `build.ps1 -Stage compile` exit 0 | done |
| M2 | Boots to `main` | run log: `OSExceptionInit: skipped` (OSInit ran) and `[opuc] milestone main` (first GXInit) | done |
| M3 | First frame presented (VI/GX init, strap screen draw) | `[opuc] milestone first-draw` + `frame`, `run.ps1 -Shot` screenshot | done (strap screen, 60 copies/s) |
| M4 | Disc reads from `data/extract/DATA`, AAR packs load | `[opuc] dvd read` lines | done |
| M5 | Strap and logo screens look like Dolphin's | screenshot vs `programs/DolphinHarness` capture | title screen matches Dolphin (data/harness-out/ref_title.png vs a recomp run); strap/logo not compared pixel-wise |
| M6 | Input: virtual Wii Remote + Nunchuk (KPAD) from keyboard/gamepad | scripted A passes the strap screen | done for menus: scripted left click = A passes strap, save prompt, title menu |
| M7 | Title menu, NAND save create/load | save written under the NAND root, reloads | save created on NAND (system.bin, user00-02.bin, banner.bin) and read back on the next boot; load of a record not checked |
| M8 | Audio: AX/AXFX mixing, nw4r snd, BGM streams | strap BGM audible, no underruns in log | title call / BGM match Dolphin (envelope corr 0.86, -18.3 vs -18.4 dB); intro cutscene audio continuous, no dropouts; AXQuit no longer hangs |
| M9 | Adventure field loads, player moves, camera follows | harness scenario parity | field loads (Plains to Adventure, camp), player control, follow camera; mouse camera turns it (P8) |
| M10 | Battles, events, menus; full playthrough parity with Dolphin | sweep reports | open |

## Current blocker

None known on the path tried so far: a new game plays the opening cutscenes with sound and reaches player control on
the island (camp tutorial). Not yet checked: loading a saved record (M7), battles and events beyond the intro (M10).

## Next steps (in order)

1. M7: load a saved record (Continue) and check it.
2. M10: first battle, events, menus; compare with Dolphin (`programs/DolphinHarness`).

## Known facts and decisions

- DOL, sections, SDA bases and code caves: vault `entities/main-dol-layout` (workspace `wiki/`).
- Disc, region and file census: vault `entities/disc-layout`.
- The save banner is `memcard/banner.tpl` (the only file in `memcard/`); `tools/make-icon.mjs` reads it.
- `tools/build.ps1` passes `0x8000403C` to `translate-recursive`; OPUA's entry point is the same address.
- The runtime still reads the UC1 save path `/title/00010000/524f5550/data/share` for UC2's save takeover
  (`runtime/include/runtime_config.h`). OPUA does not read the UC1 save. The managed NAND is the game's own
  (`One Piece Recompiled Adventure\NAND`), not the folder the Unlimited Cruise recompilations share.
- `runtime/src/hle/storage/dvd.cpp`, `nand_fs.cpp` and `runtime/src/hle/wc24/` comments describe UC2 behaviour
  (`memcard/data_comment_ep2.*.bin`, `/tmp` listing). Recheck each on OPUA.
- SDK globals, layouts and the 2006/2007 SDK differences: vault `entities/main-dol-layout` (SDK functions, globals and
  layouts); engine fibers / frame loop / save files: `entities/engine-runtime`; pad and camera: `entities/pad-input-and-camera`.
- OPUA's KPADInit busy-waits on the WUD status; `wpad_info_opuc.cpp` wraps WUDGetStatus 802D718C to service alarms
  while it is not 3 (OPUA_HLE_WUD_PUMP=0 turns it off). Without it the boot stops before GXInit.
- `OPUC_TRACE_NATIVE=1` now arms the native-hit table and the status line at process start (milestones.cpp).
- EFB copies survive DC flush / store / invalidate made in the same frame (gx_objects.cpp
  `GxNotifyGuestRamCacheMaintenance`, gx_copy.cpp `g_efbCopyFrame`): OPUA flushes most copy destinations right after
  `GXCopyTex` (8009bb78 / 8009ab70: DCFlushRange, once also DCStoreRange), which used to retire the GPU copy and show stale RAM as coloured noise over 3D scenes.
  `OPUC_TRACE_TEX=1` also logs each distinct `GXCopyTex` destination.
- Once-per-frame yield to READY peers of equal or higher priority at the end of OPUA's GXSetDrawDone HLE
  (`OS_HLE_YieldToReadyPeers`, os_scheduler.cpp; `OPUA_HLE_FRAME_YIELD=0` turns it off): the main thread busy-waits for
  draw done and never blocks on the loading screen, so the priority-16 ALStream worker never ran and a new game stayed
  at NOW LOADING. On hardware the 3 ms sound-thread preemption gives it turns.
- `tools/build-function-map.mjs` pass 7 adds back-to-back `li/addi; b` thunk runs after a known thunk start (190 on
  OPUA, e.g. 800a2c68 entered through ctr at 801ffa90).
- `OPUC_AUDIO_DUMP=<path>` writes the mixed output (raw stereo S16LE, 32 kHz) handed to SDL (audio_backend.cpp), for
  level checks against a Dolphin `soundcheck` capture (`programs/DolphinHarness`).
- AX quit: the AX HLE delivers the DSP done callback (+0x30) once after DSPCancelTask set the cancel bit (ax_mix.cpp
  `ServiceCancelledTask`), and AIStopDMA 8019b91c has an HLE (sound_opuc.cpp -> audio.cpp `Audio_HLE_StopDma`);
  `__AXOutQuit` sleeps until that callback, so AXQuit (game shutdown 80043e10) used to hang.
- The test NAND save of earlier runs was moved to `build/native/UserData/nand/title/00010000/52495045/data.bak-p11`.

## Temporary debug edits

None.
