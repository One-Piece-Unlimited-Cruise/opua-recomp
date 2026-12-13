# One Piece: Recompiled Adventure: status

The hand-off between sessions. Read this first; update it last. One iteration of the loop is described in
[LOOP.md](LOOP.md). Measured numbers live in the metrics block below (rewritten by `node programs/Recomp/tools/status.mjs`).

**Release 1.0.1 (2026-12-13, tag `v1.0.1`).** Cheats > General gets a sixth switch, Instant Level Up (every skill level
needs 1 XP, so each skill-XP award levels the skill once; the max and skill-level-limit gates stay), ported from the
Unlimited Cruise recompilations onto RIPEAF's GetExpNeed 8002A848 (entry below). Not yet seen: a level-up from a real
enemy hit (the runs drive the game's own award 8002992C with a built hit).

**Release 1.0.0 (2026-12-11, tag `v1.0.0`).** The pause menu gets a Debug row with the Enemy AI view (Debug > AI:
mob / zone rings, target lines, inspector, CharaAI planner, decision log; the mob side is not checked on live field enemies
yet). Right click is back again in the camp menu, Development and the camp Yes / No boxes, and leaves the camp list.
Every `opuc` name in the recompilation is now `opua`: environment variables (`OPUA_INPUT_SCRIPT`, `OPUA_TRACE_INPUT`, ...),
`runtime/src/hle/opua/`, CMake targets and log tags. Battles (M10) are not checked yet.

**Release 0.9.1 (2026-12-10, tag `v0.9.1`).** PC button art in menus, prompts and tutorials, the PC fishing controls,
the pause menu's Cheats entry (General switches, Items grid with all 225 items) and dodge / sprint while locked on.
Continuing a saved record reaches the camp (seen 2026-12-10). Battles (M10) and a real-enemy lock-on are not checked yet.

**Release 0.9.0 (2026-12-09, tag `v0.9.0`).** First tagged release: boots to the title, plays the opening with sound
and reaches player control on the island; saved-record loading (M7) and battles (M10) are not checked yet.

**Baseline (2026-12-07, version 0.1.0, scaffold).** The recompilation targets One Piece Unlimited Adventure (NTSC-U
`RIPEAF`, project `projects/opua/`). The code base is a copy of the tracked tree of *One Piece: Unlimited Recompilation
Episode 2* 1.0.0 (Unlimited Cruise 2, `RIUPAF`), which itself began as the Unlimited Cruise 1 recompilation (0.9.10).
Product names, ids, the launcher (`OpuaRecomp.Setup.*`), the CMake target (`opua_recomp` → `opua-recomp.exe`), the NAND
title (`00010000/52495045`), the region facts in `runtime/include/guest_abi/guest_region.h` and the version
(`launcher/Directory.Build.props`) are set for OPUA. The UC2 project data was not copied.

**Ported to OPUA (2026-12-07).** Every guest address the runtime uses now comes from the `opua` Ghidra project:
the translator map (`projects/opua/MAP.txt`, three SDK spans in `map_config.json` `sdkRanges`), the SDK bindings
(`rebind_overrides.tsv`, 326 cited rows; `check-bindings.mjs` 300/300), and the engine modules in
`runtime/src/hle/opua/` (UC2 addresses kept only in `/*uc2:…*/` comments). The UC1/UC2 PC additions are removed:
PC button / PlayGuide pictures (`pc_pictures`, `pc_art.inc`, `tools/pcart_gen`, `tools/fishing_glyphs`), the
Cheats / Debug pause entries (`dev_menu`, `dev_pages`, `ai_view`) and the UC2 PC fishing module (`fishing_pc`;
OPUA's fishing 800519d4 differs). Kept: the keyboard / mouse virtual Wii Remote + Nunchuk (`wiimote_opua`) and the
mouse camera on OPUA's BattleCamera. Engine modules can be switched off at run time with `OPUA_HLE_<NAME>=0`
(`opua_hle_switch.h`).

**PC button art back, for OPUA (2026-12-09).** Every OPUA picture that shows a Wii Remote / Nunchuk button (60, vault
`entities/button-art`) is redrawn with the key `wiimote_opua` sends for it ([game] `pc_button_art`, default on;
`OPUA_HLE_PC_ART=0` off). `tools/pcart_gen` (node `serve.mjs` + the browser page; UC1 Play tab recipes and glyphs,
OPUA specs in `specs.js`) writes `runtime/src/hle/opua/pc_art.inc` (geometry ops + glyph layers, no game pixels).
`hle/opua/pc_pictures.cpp` wraps `LoadAltx` 80269d5c (OPUA keeps these pictures as frames of shared ALTX atlases: the
root gets a rebuilt G5A3 sheet, moved frames get new child rects), `LoadById` 80268918 (standalone ALIGs, GC32) and
tutorial page 1 800dca0c (one dash key) and the Break Shot rows 800bdb4c (rows 7 "C + A" / 8 "C + shake" shown as the
one key Q / R that does them: Shift never sends a plain C in the field). Seen in runs: title "PRESS [E]", the window prompt as E; the log lists the
common, pause, Break Shot, status, camp, tutorial and title atlases. Fishing guides keep their Remote motions: fishing
is camera mode 4, which wiimote_opua treats as a menu, so no key shakes or tilts the Remote there.

**PC fishing back, for OPUA (2026-12-09).** `hle/opua/fishing_pc.cpp` (+ `fishing_pc_opua.inc`) ports the UC2 / UC1 Play
tab "Simple input": hold LMB in the wind-up for a power bar (release = a rod throw into the accelerometer, so the game's
AnalyzeSwing decides), RMB hooks (rod jerk), hold LMB reels, A / D lean, W raises, Space = B (with the line out; the
game's B also ends the fishing action) and with the line in = D-pad Right (rod away). It wraps CharaFishing::Update
800519d4 (state +0x14, step +0x1C, line +0x48, rod row +0x80); while it runs, wiimote_opua clears `ui`. OPUA tilt
(full lean |x| 0.35 g, raise clamp((z + 0.4) / -0.68)) and an OPUA flight fit (landing ~ speed - 1.43, two casts on
land) size the bar: bar 0.58 landed 11.9 of a 15 line, 0.98 snapped it. The fishing PlayGuides (0xA00040-44) are
rebuilt with these keys (pcart_gen `guide` kind, a port of pcguide.js: game caption letters via an ink filter, op kind 2).
Test aid: `OPUA_FISHING_GRANT_ROD=1` puts the Fishing Rod (item 7) in tool slot 0 (arrow Up equips it). Not yet seen:
a bite / hook / fight (no fishing spot reached in the tests). New natives need a literal address in
REGISTER_NATIVE_WRAPPER_AS (the shards scanner reads it) and `build.ps1 -Stage translate`.

**Pause menu Cheats > General, for OPUA (2026-12-09).** `hle/opua/dev_menu.cpp` puts the 7 pause rows 32 apart instead
of 40 (pitch 0x8044CC84 swapped around BuildRows / ReturnToTop) and adds an 8th row "Cheats" (menu allocated 0xE0,
row 7 at +0xD8, decide callback through the TreasureMapMenuSelectFunc wrapper). Its page is the game's Monument List
(WindowSteleList) pointed at a table in code cave CC-001: Cheats > General > five switches, A opens / toggles, B goes
back, + closes the menu. `hle/opua/dev_pages.cpp` has the switches: Infinite HP / SP (PlayStatus setters + SP drain),
Always Break Shot (CharaBreakShot::Update), No Knockdown (ApplyHitWork / EnterFromHitWork), Freeze Enemies
(EnemyManager +0xC58 each frame). `[game] dev_menu`, `OPUA_HLE_DEV_MENU=0` off; `OPUA_CHEATS=hp,sp,break,knockdown,freeze`
and `OPUA_CHEATS_SELFTEST=<s>` are test aids (vault entities/pause-menu, entities/player-status). Self-test: a
kind-5 hit took HP 170 -> 160 and gave state 4 (launch) with the switches off; with them on HP stays 170 and the
state is 0 (stagger). Not yet seen in a real fight: a Break Shot firing, enemies frozen (no enemies reached by script).

**Cheats > Items, for OPUA (2026-12-10).** "Items >" under Cheats opens the game's own Convert Pts grid
(WindowMenuItem kind 0, mode 1) on a fake 35-slot ItemBag: all 225 real items (item_src.bin 1..229 minus the
placeholders 195, 213, 214, 229) with their icons and the name / description panel, 7 pages, the cursor wrapping past
the last / first row flips the page. A opens the game's count window as "Add how many?" (1-99, no "Is this OK?"),
which grants through CharaManager::GrantItemById 800186E4 (cm, id, n, 0, 1); cells show the owned count. B goes back
to the Cheats list, + closes the menu. The close callback is a native at the slot 0x80003FF0 (projects/opua/native_entries.tsv). Vault
entities/items. Seen: Heal Drink x3 granted, shown 3 in the game's Item page with New!.

**Cheats > General > Instant Level Up, for OPUA (2026-12-13).** Ported from the UC1 / UC2 recompilations onto RIPEAF's own
skill XP code (vault entities/skill-leveling; UC2's getters 800748A8 / 800748D8 have no byte match here). `dev_pages.cpp`
wraps GetExpNeed 8002A848 (param = chara +0xB4, slot, level: u16 of chara/exp_<chara>.bin, 8 slots x 9 needs) and
answers 1 for any need above 1 except the unused-slot marker 255 (the 8-slot count at 801265B4 skips 255), so every award
of the award 8002992C (+1 XP per hit, callers 8002647C, 80026C84) levels the skill once; the max and skill-level-limit
gates stay. General has 6 rows. Test aids: `OPUA_CHEATS=levelup`, `OPUA_TRACE_SKILLXP=1` (=all: every GetExpNeed call),
`OPUA_SKILLXP_SELFTEST=<s>[,<gap>]` (drives the real award with a built hit on the first equipped slot). Needed
`build.ps1 -Stage translate`. Seen on a continued save (camp, Zoro; build/logs/levelup_evidence): off, 10 awards left slot 0
at level 2 (XP 1 -> 10, need 30); on, 2 -> 3 -> 4 -> 5 (needs 30 / 40 / 60 answered 1), then the award returns 0 at the
skill level limit 5; switched on from the menu (PLUS, UP UP, A, A, DOWN x5, A; run_79 / run_86.png shows [ON]) the same.
Save files unchanged (MD5). Not yet seen: a level-up from a real enemy hit (no scripted run reaches field enemies yet).

**Right click = back in the camp (2026-12-11).** The 2026-12-10 lock-on change wrapped 8000F364 as "mode 8" and counted it as field camera; it is mode 9, the camp menu camera (BattleCamera_SetMode 80009158 gives modes 7 and 8 the same row, 8000DB50). So the camp menu, Development and the camp Yes / No boxes used the field scheme (right click = Remote shake, Esc = +). The wrapper is gone; mode 9 is "ui" again and right click is B. The camp list only moves the cursor to Back on B, so `OpuaInput_CampMenuPad` (wrapper on 800F9C8C) also fires Back (800FC82C) on a right-click press (`OPUA_HLE_RCLICK_BACK=0` off). Runs: camp list closes, Development returns, "Save current data?" picks No (`build/logs/rmb_evidence`; vault `entities/camp-menu`). Not checked: Yes / No boxes outside the camp while a field camera runs (still the field scheme there).

**Debug > AI, for OPUA (2026-12-11).** The pause menu has a 9th row "Debug" under "Cheats" (menu allocated 0xE8,
row 8 at +0xE0 / +0xE4, pitch 30, ring 6-7-8-0); its list holds "AI >", the Unlimited Cruise recompilations' Enemy AI
view switches (View, Mob / Group / Boss rings, Target lines, Labels, Inspector, Planner, Decision log, Timeline).
`hle/opua/ai_view.cpp` is a new port onto RIPEAF's own AI (vault entities/enemy-ai): wrappers on EnemyManager::UpdateSpawnZones
800887B8, EnemyTransList::EvaluateNode 80095398, MapEventToState 8008D020, ChangeState 8008D1D4, RandMT::NextU32
8025AB84 and CharaAI::Update 8012C914, plus the existing EnemyObj::TaskUpdate wrapper. World marks are drawn by the
overlay (settings_overlay.cpp -> OpuaDev_DrawOverlays) projected with the ALCameraGC view / projection, not with ALPrim3D.
`OPUA_AI_VIEW=1` (or `marks`) and `OPUA_TRACE_AI=1` are test aids. Seen in Vs. Mode vs a CPU (planner panel with
behaviour ids, decision log, target line and distance ring; build/logs/aiview_evidence/vs4, vs5). Not yet seen: the mob
side on live enemies (the only record is in the prologue, area 0, which has no enemy zones; Survival is locked).

**Dodge and dash while locked on, for OPUA (2026-12-10).** The keyboard scheme counted only the follow / first-person
cameras (modes 0 / 1) as "on the field", so locking on (LockOn::Update 800101F4 -> camera mode 7, near the target
mode 8) switched the keys to the menu scheme: the Shift tap sent C instead of A + B and the Shift hold no dash. The
game allows both while locked on (dodge = action 13, check 800207B8: A + B triggered; dash = action 5,
CheckDashStart 80020088; neither tests the lock-on flag 0x40000). wiimote_opua.cpp now also wraps the mode 7 / 8
updates 8000DB50 / 8000F364 (OPUA_HLE_LOCKON_FIELD=0 = old behaviour). Test aid OPUA_TEST_LOCKON="<from>,<to>" holds
lock-on on the leader where no enemy is in reach. Seen in the camp (continued save, no enemies on the map): before,
tap = C only and hold = no dash (SP 100 stays); after, tap = A + B -> action 13, hold = C, C -> action 5, SP 100 ->
99.625. Not yet seen: a lock-on on a real enemy.

<!-- metrics:begin (tools/status.mjs) -->
```json
{
  "measured": "2026-12-11T21:25:37.138Z",
  "mapStarts": 15270,
  "mapNamed": 1755,
  "mapSdkNamed": 1197,
  "rebindMappedDistinct": 397,
  "rebindUnbound": 63,
  "rebindTodoDistinct": 5,
  "translatedFunctions": 15404,
  "translateOk": true,
  "compileErrors": 0,
  "compileLastLine": "[165/166] Linking CXX executable opua-recomp.exe",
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
| P3 | Engine HLE modules in `runtime/src/hle/opua/` ported to OPUA or disabled | no UC2 address left in `runtime/src/hle/opua/` | done (vi_opua unregistered: OPUA has no VIGetScanMode) |
| M0 | Whole main.dol translates to C++ with unsupported instructions disallowed | `build/logs/translate.log` exit 0 | done (15,214 functions) |
| M1 | Native build links `build/native/opua-recomp.exe` | `build.ps1 -Stage compile` exit 0 | done |
| M2 | Boots to `main` | run log: `OSExceptionInit: skipped` (OSInit ran) and `[opua] milestone main` (first GXInit) | done |
| M3 | First frame presented (VI/GX init, strap screen draw) | `[opua] milestone first-draw` + `frame`, `run.ps1 -Shot` screenshot | done (strap screen, 60 copies/s) |
| M4 | Disc reads from `data/extract/DATA`, AAR packs load | `[opua] dvd read` lines | done |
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
- OPUA's KPADInit busy-waits on the WUD status; `wpad_info_opua.cpp` wraps WUDGetStatus 802D718C to service alarms
  while it is not 3 (OPUA_HLE_WUD_PUMP=0 turns it off). Without it the boot stops before GXInit.
- `OPUA_TRACE_NATIVE=1` now arms the native-hit table and the status line at process start (milestones.cpp).
- EFB copies survive DC flush / store / invalidate made in the same frame (gx_objects.cpp
  `GxNotifyGuestRamCacheMaintenance`, gx_copy.cpp `g_efbCopyFrame`): OPUA flushes most copy destinations right after
  `GXCopyTex` (8009bb78 / 8009ab70: DCFlushRange, once also DCStoreRange), which used to retire the GPU copy and show stale RAM as coloured noise over 3D scenes.
  `OPUA_TRACE_TEX=1` also logs each distinct `GXCopyTex` destination.
- Once-per-frame yield to READY peers of equal or higher priority at the end of OPUA's GXSetDrawDone HLE
  (`OS_HLE_YieldToReadyPeers`, os_scheduler.cpp; `OPUA_HLE_FRAME_YIELD=0` turns it off): the main thread busy-waits for
  draw done and never blocks on the loading screen, so the priority-16 ALStream worker never ran and a new game stayed
  at NOW LOADING. On hardware the 3 ms sound-thread preemption gives it turns.
- `tools/build-function-map.mjs` pass 7 adds back-to-back `li/addi; b` thunk runs after a known thunk start (190 on
  OPUA, e.g. 800a2c68 entered through ctr at 801ffa90).
- `OPUA_AUDIO_DUMP=<path>` writes the mixed output (raw stereo S16LE, 32 kHz) handed to SDL (audio_backend.cpp), for
  level checks against a Dolphin `soundcheck` capture (`programs/DolphinHarness`).
- AX quit: the AX HLE delivers the DSP done callback (+0x30) once after DSPCancelTask set the cancel bit (ax_mix.cpp
  `ServiceCancelledTask`), and AIStopDMA 8019b91c has an HLE (sound_opua.cpp -> audio.cpp `Audio_HLE_StopDma`);
  `__AXOutQuit` sleeps until that callback, so AXQuit (game shutdown 80043e10) used to hang.
- The test NAND save of earlier runs was moved to `build/native/UserData/nand/title/00010000/52495045/data.bak-p11`.

## Temporary debug edits

None.
