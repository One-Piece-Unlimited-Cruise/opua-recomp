<img width="1651" height="430" alt="One Piece: Recompiled Adventure" src="docs/banner.png" />

# One Piece: Recompiled Adventure

<p align="center">
  <img alt="Windows 10 / 11, x64" src="https://img.shields.io/badge/Windows-10%20%2F%2011%20%C2%B7%20x64-0078D4">
  <img alt="Linux, x86_64 / aarch64" src="https://img.shields.io/badge/Linux-x86__64%20%2F%20aarch64-FCC624">
  <img alt="macOS 12+, arm64 / x86_64" src="https://img.shields.io/badge/macOS-12%2B%20%C2%B7%20arm64%20%2F%20x86__64-555555">
  <img alt="PowerPC static recompilation" src="https://img.shields.io/badge/PowerPC-static%20recompilation-FF9F0A">
  <img alt="Status: complete" src="https://img.shields.io/badge/status-complete-2EA44F">
  <a href="LICENSE"><img alt="License: GPLv3" src="https://img.shields.io/badge/license-GPLv3-2EA44F?logo=gnu&amp;logoColor=white"></a>
</p>

A native PC build of **One Piece: Unlimited Adventure** (Wii, NTSC-U `RIPEAF` or Japanese `RIPJAF` disc), made with static recompilation:
the game's `main.dol` is translated to C++ ahead of time and compiled into a normal executable for Windows, Linux or
macOS.

There is no emulator in the loop, no interpreter, no JIT and no PowerPC code at run time.

> [!IMPORTANT]
> There is no game code, no assets and no game data anywhere in this repository.
> You need your own dump of the NTSC-U or Japanese disc. The translation runs on your machine against your dump, and nothing in this
> project uploads anything.

---

## What it does

**Runs the whole game natively.** All 15,404 functions of `main.dol` are translated; the build runs the game's own
startup (OSInit, IOS, SYSCONF, DVD), the Wii Remote strap screen, the logos and the title menu at 60 FPS, and from
there the game itself: every milestone in [STATUS.md](STATUS.md) (M0 to M10) is done.

**Saves to a host folder.** The NAND is a directory on disk. A new save (banner, system and user files) is created on
first boot, and Continue on the title loads a saved record into the camp. An installed game keeps it in its own folder,
beside Config.toml, logs and cache (`%LOCALAPPDATA%\One Piece Recompiled Adventure\NAND`; `~/.local/share/...` on
Linux, `~/Library/Application Support/...` on macOS).

**Plays the game.** A new game plays the opening cutscenes and hands control to you on the island. From there the
field, battles (Vs. Mode included), the events, the camp with its menus and Development, and the pause menu all run
natively.

**Sound.** The Wii's audio DSP is replaced by a native AX mixer, and the game's music, sounds and voices play through
the PC's audio device. Sounds the game sends only to the Wii Remote speaker are not played.

**Controls: keyboard, mouse and gamepad.** A virtual Wii Remote + Nunchuk is driven by the keyboard, the mouse and every
connected gamepad together. The layout at first:

| Action | Keyboard and mouse | Gamepad (Xbox names) |
|---|---|---|
| Move (Nunchuk stick) | W A S D (Caps Lock: walk) | Left stick |
| Turn the camera | Mouse (on the field; hold Alt to free the cursor) | Right stick |
| Attack, talk (A) | Left mouse button, J; E, Enter | X |
| Jump (B) | Space, K | A |
| Swing the remote (shake) | Right mouse button, L (hold) | Y |
| Dodge / dash | Shift (tap / hold) | B (tap / hold) |
| Skills | Q (C, then C + A), R (C, then C + shake) | LB, RB |
| Lock on (Z); next target (Z double tap) | Middle mouse button, T; mouse wheel | LT; RT |
| Shake the Nunchuk (struggle) | O | Right stick press |
| Look around (1) | V | Left stick press |
| Items (D-pad) | 1 - 4, arrow keys | D-pad |
| Pause menu (+); choose character (−) | Esc or Tab; C or X | Menu; View |
| Menus: confirm, back | E or Enter; Esc, Backspace or right click | A; B |
| Menus: change view (C), discard (−) | Shift; X | Y; X |

In menus W A S D and the left stick also move the cursor. With a pickaxe or net in the hand, hold the shake input and drag
the mouse (or push the right stick) to swing it. On Nintendo pads the menus confirm with A and go back with B. A GameCube
controller and a single Joy-Con have fewer inputs, so some actions start without one: a GameCube controller has no second
skill, next target, struggle and look around, a single Joy-Con no camera, D-pad, next target and look around.

Everything can be changed under **F10 > Controls**: click an input and press the new one. Every action takes up to two
inputs, and an input may do one thing on the field and another in menus. Each kind of gamepad keeps its own layout. The
game's own button pictures follow: tutorials, prompts and menu help show the input that is really bound, for the device
used last (keyboard and mouse, Xbox, PlayStation, Nintendo Switch, GameCube or Steam). The same page fixes one kind of
picture or brings the Wii's back.

**Made for a PC.** Not in the original; the first three can be switched off under F10 > Game:

- **Mouse camera:** the mouse turns the field camera (sensitivity, invert vertical).
- **Cheats and Debug in the pause menu:** Cheats has General (Infinite HP / SP, Always Break Shot, No Knockdown,
  Freeze Enemies, Instant Level Up) and Items (add any item); Debug has an enemy AI view (rings, target lines, an
  inspector, the CharaAI planner, a decision log).
- **PC fishing:** cast with a power bar on the left mouse button, hook with the right, reel, lean and raise the rod
  with the keys; the fishing guides show those keys. `OPUA_HLE_FISHING_PC=0` switches it off.

**An in-game settings bar.** Press **F10** in the game window for the runtime settings bar: graphics (resolution,
aspect, VSync, FPS counter), audio (master, music, sound effects, UI and voice volume), a Controls page (see above) that
can also set up a gamepad SDL does not recognise, and the Game page above. Changes go to `Config.toml`.

**Offline only.** The game has no online features, so the runtime has no network stack: no sockets, TLS or
WiiConnect24 service, and it never connects to the internet. The two local WiiConnect24 requests the game's SDK makes at
boot (scheduler suspend, RTC counter) are answered on the spot.

> [!NOTE]
> The recompilation is complete: boot, graphics, input, saves, audio, the field, battles, events and menus are all
> done. The runtime is ported to `RIPEAF` from the Unlimited Cruise 2 recompilation (One Piece: Unlimited
> Recompilation Episode 2). [STATUS.md](STATUS.md) has the milestone table and the remaining follow-up checks.

## Requirements

- One of:
  - Windows 10 (1903 or newer) or 11, x64, with a GPU that supports Vulkan, Direct3D 12 or Direct3D 11
  - Linux, x86_64 or aarch64, with a GPU that supports Vulkan or OpenGL
  - macOS 12 or later, Apple silicon (arm64) or Intel (x86_64), with Metal
- Free disk space: about 20 GB for the setup (it checks before it starts: the extracted disc, the local build and a
  margin; most of it is freed once the game is installed unless you keep the build files), or about 4.5 GB for a
  source build (about 3 GB for the extracted disc, about 1 GB for the translated sources and the build)
- A clean, unmodified disc image of One Piece: Unlimited Adventure, dumped by you: **NTSC-U `RIPEAF`** or
  **Japanese `RIPJAF`**. `main.dol` is checked by SHA-256 (`projects/opua/recomp.yml`, `projects/opua-jp/recomp.yml`);
  any other region or a modified executable is rejected. Both releases have the same PC additions; on the Japanese
  release their texts are in Japanese. The setup reads the image as you have it, no conversion needed: ISO/GCM (also
  split into `.iso.1` / `.part1.iso` files), RVZ, WIA, GCZ, CISO, WBFS (also split into `.wbf1` files) or NKit
  (`.nkit.iso`, `.nkit.gcz`).

> [!NOTE]
> Nobody here will tell you where to get the game. Dumping your own disc is on you, and links to game files won't be
> provided or tolerated.

## Installing with the setup

The setup in [`launcher/`](launcher/README.md) is the player-facing way in: one file per platform
(`opua-recomp-setup.exe`, an AppImage, a macOS .pkg) that carries the translator and a portable compiler toolchain
but no game code. Run it, pick your NTSC-U `RIPEAF` or Japanese `RIPJAF` disc image in any of the formats above, and it checks
the image, extracts it (it reads every format itself, NKit included), translates and
compiles the game on your machine (a one-time wait), installs it with shortcuts, and starts it. If you have a Wii
`SYSCONF` (system settings) in a Dolphin user folder, setup copies it into the game's NAND; without one the game still
starts. Started again (or from the shortcut) it
launches the game, and a newer setup updates the installation in place.

Build the Windows setup with `powershell -ExecutionPolicy Bypass -File launcher/Build-Installer.ps1`; see
[`launcher/README.md`](launcher/README.md) for the command line and the other platforms.

## Building from source

Owning the game is still required even if you compile everything yourself.

The steps below are for Windows. On Linux and macOS, `launcher/local-build.sh` and `launcher/local-build-macos.command`
run the same translate → configure → compile chain with the host's clang; see [`launcher/README.md`](launcher/README.md).

On Windows you'll need: .NET 11 SDK, Node.js 20+, CMake 3.25+, Ninja and LLVM-MinGW clang
(`winget install MartinStorsjo.LLVM-MinGW.UCRT`, or point `OPUA_LLVM_MINGW` at its `bin` folder).

1. Extract your disc into `data/extract/DATA` at the repository root (for example with
   `wit extract <your image> data/extract`, or on Linux/macOS with the setup itself,
   `opua-recomp-setup extract-disc --game <your image> --out data/extract/DATA`, which reads every format the setup
   takes, NKit included); the Japanese disc goes to `data/extract_jp/DATA` and every command below takes
   `-Project opua-jp`. `data/` is ignored by git; it can be a folder or a directory link.
2. Copy a Wii `SYSCONF` from a Dolphin user folder (`Wii/shared2/sys/SYSCONF`) and point `OPUA_SYSCONF` at it, or place
   it at `data/dolphin-user/Wii/shared2/sys/SYSCONF`. Optional: without one the SC library's NANDOpen fails and the game
   still boots (the runtime answers SCCheckStatus itself).
3. Translate and compile:

```powershell
powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Stage translate
powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Stage configure
powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Stage compile
```

4. Run it (portable layout: config, NAND and logs go to `build/native/UserData`):

```powershell
powershell -ExecutionPolicy Bypass -File tools/run.ps1 -Seconds 600
```

The full pipeline is `map` → `rebind` → `translate` → `configure` → `compile` (`tools/build.ps1` with no `-Stage`
runs all of them). `map` and `rebind` regenerate files that are already committed: `map` needs Dolphin's
`Sys/totaldb.dsy` (`data/totaldb.dsy` or `OPUA_DOLPHIN_DSY`) and the Ghidra function list
`projects/opua/ghidra_functions.txt`. Logs go to `build/logs/<stage>.log`.

The translator builds and tests on its own, with no game data:

```powershell
dotnet build translator/Translator.sln -c Release
dotnet test translator/Translator.sln -c Release
```

### Layout

| Path | What |
|---|---|
| `translator/` | C# translator: DOL → IR/SSA → one C++ function per guest function |
| `runtime/` | C++ runtime: HLE of the RVL SDK and IOS, Ganbarion-engine HLE in `runtime/src/hle/opua/` |
| `third_party/aurora/` | aurora (GX/VI rendering and the window on WebGPU through Dawn, input and audio output through SDL3) |
| `projects/opua/recomp.yml` | translator manifest: DOL hash, memory, SDA bases, entry, function map |
| `projects/opua/MAP.txt` | generated function map (Ghidra names + Dolphin SDK signatures + thunk families) |
| `projects/opua/rebind_overrides.tsv` | manual SDK address overrides (`MKWADDR<TAB>OPUAADDR\|unbound<TAB>note`) |
| `projects/opua/rebind_report.md` | generated: mapped / unbound / TODO runtime addresses |
| `projects/mkwii-reference/MAP.txt` | reference SDK symbol map, used only to rebind the runtime's SDK addresses |
| `tools/` | build, run, map, rebind and status scripts (developer checkout) |
| `launcher/` | the player setup and launcher: disc check, local build with a bundled toolchain, install, launch |
| `docs/` | design notes ([reference-study.md](docs/reference-study.md)) and the README banner |
| `generated/`, `build/` | outputs, never committed: they contain translated game code |

## FAQ

**Is this an emulator?**
No. Everything is compiled to native code before you press play. At run time nothing emulates a Wii CPU or GPU.

**Do you provide the game or a prebuilt executable?**
No. The translated code is derived from the game, so it is never committed or released. You build it from your own dump.

**Which game version works?**
The NTSC-U release `RIPEAF` and the Japanese release `RIPJAF`, one translation project each. The runtime names guest
addresses by their NTSC-U address; `tools/release-port.mjs` maps them to the other release
(`projects/opua-jp/address_map.tsv`). Translating any other executable would give a subtly broken game, so it is refused.

| Release | Game ID | Disc revision | Project |
|---|---|---|---|
| NTSC-U (USA) | `RIPEAF` | 0 | `projects/opua` |
| NTSC-J (Japan) | `RIPJAF` | 0 | `projects/opua-jp` |

**Which disc image formats work?**
Every common Wii format, read by the setup itself (no nodtool, Dolphin or wit needed): ISO/GCM (also split), RVZ
(uncompressed, Zstandard, bzip2, LZMA, LZMA2), WIA (uncompressed, bzip2, LZMA, LZMA2), GCZ, CISO, WBFS (single-disc,
also split) and legacy NKit images (`.nkit.iso`, `.nkit.gcz`), whose compacted layout is restored so the installed files
are the same as from the clean disc. Not supported: WIA "purge" compression, multi-disc WBFS containers and newer NKit
formats; convert those to ISO or RVZ first (for example with Dolphin, or with NKit for NKit images).

**The game crashed or stopped with an error.**
Errors are loud on purpose. Open an issue with `build/logs/run.log` (or the log in the user data folder) attached.

**Will you fix original bugs?**
No. Behaviour identical to the original game on real hardware is the goal; the PC extras above are optional and can
be switched off. Report only things where this build differs from the game.

**Is it done?**
Yes. Every milestone in [STATUS.md](STATUS.md) is done; what is left there is follow-up checks and clean-up.

## AI usage

AI coding tools were used during development of this project. Game behaviour is checked against the original game
running in Dolphin.

## Credits

- **[WiiCompiled](https://github.com/patchzyy/wiicompiled)** - the basis of this project: its translator, runtime,
  aurora fork and setup (`launcher/`) were taken as the starting point and adjusted for this game. GPL-3.0.
- **[aurora](https://github.com/encounter/aurora)** - the GX rendering / windowing backend. MIT.
- **[Dawn](https://dawn.googlesource.com/dawn)** - Google's WebGPU implementation behind aurora's Direct3D, Vulkan,
  Metal and OpenGL backends.
- **[Dolphin Emulator](https://github.com/dolphin-emu/dolphin)** - the reference for Wii hardware behaviour, the RVL SDK
  signature database used to name SDK functions, and the source of the free DSP coefficient ROM bundled with the
  runtime.

Bundled third-party components and their licenses are listed in [`THIRD-PARTY-NOTICES.md`](THIRD-PARTY-NOTICES.md).

## License

One Piece: Recompiled Adventure is free software: you can redistribute it and/or modify it under the terms
of the [GNU General Public License, version 3](LICENSE) as published by the Free Software Foundation.

It is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

Not affiliated with, endorsed by, or associated with Nintendo, Bandai Namco, Ganbarion, Eiichiro Oda, Shueisha or Toei
Animation. One Piece is a trademark of its respective owners. No game code, assets or other intellectual property of
those companies is contained in, distributed with, or obtainable through this project.
