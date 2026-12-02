# CPC Recompiler

Turns **Amstrad CPC 464** games into standalone programs:

- **Windows** — one `.exe` per game. No emulator to set up, no ROM files to find.
- **Nintendo Switch** (homebrew) — one `.nro` per game, built with devkitPro.

Drop a disk (`.dsk`) or tape (`.cdt` / `.tzx`) image onto the tool and press **Build**.
The tool runs the game, watches which Z80 code it executes, and translates that
code into C, which is then compiled to native code. Anything the trace didn't
see still runs through a built-in Z80 interpreter, so the game is never
missing code.

<p align="center"><img src="docs/builder.png" alt="The CPC 464 Recompiler builder window" width="600"></p>

## Download

Get `CPCRecompiler.exe` from the [Releases](../../releases) page. It is a single
file; nothing to install.

To build recompiled games you also need **LLVM** (clang + lld-link), which is free:

```
winget install LLVM.LLVM
```

Without LLVM the tool still works, but makes interpreter-only `.exe` files
(slower, but they run anywhere).

For Switch builds, install [devkitPro](https://github.com/devkitPro/installer/releases)
with *Switch Development* ticked, then in the devkitPro MSYS2 window run:

```
pacman -S switch-dev switch-sdl2
```

## Using it

1. Run `CPCRecompiler.exe` and drop a game onto it (or click **Open...**).
   Multi-disk games: drop all the disks, or just disk 1 if the others sit next
   to it with matching names (`... (Disk 1 of 2) ...`).
2. Check the title and the load command (usually filled in for you).
3. Pick **Build for**: *Windows .exe* or *Nintendo Switch .nro*.
4. Optionally set the controller buttons (hover the **?** to see them all) and
   choose an icon.
5. Press **Build**. The game appears next to the disk/tape image.

**Test run** plays the game straight away in the interpreter, which is handy for
checking the load command and buttons before building.

## Screenshots

Recompiled games running as Windows programs:

| Rygar | Roland in the Caves |
|---|---|
| ![Rygar loading screen running as a Windows .exe](docs/rygar.png) | ![Roland in the Caves running as a Windows .exe](docs/roland.png) |

| Harrier Attack! | Golden Axe (2 disks) |
|---|---|
| ![Harrier Attack running as a Windows .exe](docs/harrier.png) | ![Golden Axe player select running as a Windows .exe](docs/goldenaxe.png) |

## Features

- Real CPC 464 behaviour: Z80 with exact timings, Gate Array, CRTC, PPI,
  AY-3-8912 sound, µPD765 floppy controller, tape, 64K/128K RAM, CP/M disks
- Disk images: DSK and extended DSK; tapes: CDT/TZX
- Multi-disk games with automatic disk swapping
- Fast loading: tape and disk loads run at high speed
- Screen sizes: full picture, zoom (border cropped) or stretch
- Controllers: Xbox-style pads on Windows, Joy-Cons / Pro Controller on Switch,
  with every button mappable to any CPC key (including keypad keys) or an action
  such as *next disk*, *fast forward* or *screen size*
- Custom icons for both platforms (made the right sizes automatically)

## Controls (defaults)

| Windows keyboard | |
|---|---|
| PC keys | CPC keys |
| F5 | arrows + Right Ctrl act as joystick |
| F6 | next disk / tape |
| F7 | screen size |
| F8 / F9 (hold) | pause / fast forward |
| F11 / Alt+Enter | full screen |
| F12 | reset |

| Pad | Windows (Xbox names) | Switch |
|---|---|---|
| Joystick | d-pad / left stick | d-pad / left stick |
| Fire 1 / 2 | A / B | A / B |
| SPACE / RETURN | X / Y | X / Y |
| Screen size | BACK + RB | MINUS + R |
| Quit | BACK + START | MINUS + PLUS |
| Next disk | BACK | MINUS |

See [README.txt](README.txt) for the full list of button names.

## How it works

1. **Trace.** The builder boots a 464, types the load command, and plays the game
   at random for a few minutes, recording every instruction address that runs
   and which memory it came from.
2. **Recompile.** Each traced block of Z80 code becomes a C function, with an entry
   point at every instruction, interrupt and timing checks, and the exact cycle
   counts of the original.
3. **Guard.** At run time a recompiled block is only used if the bytes in memory
   still match what it was compiled from (self-modifying code, overlays and
   loaded levels are checked); anything else falls back to the interpreter.
4. **Build.** The C is compiled with clang (Windows) or devkitA64 (Switch) and
   linked with the emulated hardware and the game's disk/tape images.

The recompiled and interpreted runs are checked to stay identical (RAM and
registers compared every 50 frames) across the test games.

## Building from source

The tool is built on Linux (or WSL) with clang, lld-link and Python 3:

```
sh build_tool.sh
```

This generates the Z80 core and embedded files, then links `CPCRecompiler.exe`.
It uses its own small C runtime and Windows headers, so no Windows SDK is needed.

Layout:

| Path | |
|---|---|
| `gen/gen_z80.py` | generates the Z80 interpreter and per-instruction C templates |
| `src/cpc.c`, `fdc.c`, `tape.c` | the CPC hardware |
| `src/recomp.c`, `blocks_rt.c` | the recompiler and the block runtime |
| `src/build_core.c` | tracing and game detection |
| `src/win_builder.c` | the builder window |
| `src/win_runner.c`, `sdl_main.c` | the Windows and SDL (Switch/desktop) game runners |
| `src/padmap.c`, `screen.c`, `imgutil.c` | button mapping, screen modes, icons |
| `test/` | headless test tools (`run2`, `buildsim`, `switchsim`, `padtest`, SDL stub) |

## Licence

The CPC Recompiler source is released under the [MIT licence](LICENSE),
© 2026 Piggl3s.

It includes the Amstrad CPC 464 firmware, BASIC 1.0 and AMSDOS ROMs, which are
**not** covered by the MIT licence. Amstrad have kindly given their permission
for the redistribution of their copyrighted material but retain that copyright.
See [NOTICE](NOTICE).

Games are not included. Only use games you own or that are freely
distributable.
