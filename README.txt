CPC 464 RECOMPILER
==================

Turns Amstrad CPC 464 games (.dsk disk images, .cdt/.tzx tape images) into
standalone Windows programs (.exe) or Nintendo Switch homebrew (.nro). One
file per game: no emulator, no ROM files, no installer.
Source and updates: see the GitHub page this came from. MIT licence,
(c) 2026 Piggl3s (see LICENSE); the Amstrad ROMs are covered by NOTICE.

QUICK START
-----------
1. (Recommended) Install the free LLVM toolchain once, so games can be
   recompiled to native code:
       winget install LLVM.LLVM
   Without it, the tool still makes a working standalone .exe, but the game
   runs on the built-in Z80 interpreter instead of recompiled code.
2. Run CPCRecompiler.exe and drag a .dsk / .cdt / .tzx onto the window.
3. Check the start command it guessed (for example  ~~run"TERRAMEX\n ).
   Press "Test run" to make sure the game starts.
4. Pick what to build in "Build for" (Windows .exe or Nintendo Switch .nro),
   adjust the controller buttons if you like (hover over the ? to see them
   all), and press "Build". The game, named after its title, appears next to
   the disk/tape file.

GAME ICONS
----------
Each game can have its own icon. Click "Choose..." next to Icon (or drop a
PNG/JPG/BMP/GIF/ICO onto the window), then pick:
  Fit   - the whole picture, with clear (Windows) or black (Switch) bars if
          it isn't square. Good for box art.
  Fill  - covers the whole square, cropping the edges. Good for screenshots.
The preview shows the result. The tool makes the sizes each platform needs:
  Switch .nro  - a 256x256 JPEG for the homebrew menu
  Windows .exe - 16, 32, 48 and 256 px icons (Explorer, taskbar, window)
Small pixel art is enlarged with sharp pixels. If a picture with the game's
title or the disk's name (e.g. Terramex.png) sits next to the disk image, it
is picked up automatically. "Default" goes back to the standard icon.
(Custom .exe icons need LLVM; an interpreter-only .exe keeps the standard icon.)

MULTI-DISK GAMES
----------------
Drop disk 1 and the tool finds the other disks itself, as long as they are
named the usual way, e.g. "Golden Axe (...)(Disk 1 of 2).dsk" /
"(Disk 2 of 2)", or "(Side A)" / "(Side B)". You can also drop all the disks
onto the window at once. Up to 8 disks (or tapes) go into one .exe.

When the game asks for the other disk:
* Automatic: most loaders keep re-reading the disk directory while they wait
  for a disk. After three such reads in a row the game's next disk goes in by
  itself, with an on-screen DISK 2 OF 2 INSERTED. It works both ways, e.g.
  back to disk 1 after Game Over. A loader that asks for a sector that is only
  on another disk also gets that disk.
* By hand: press F6 to put in the next disk (or tape side). The window title
  shows which disk is in the drive.
During building, the trace plays the game until it switches disks, so code
loaded from every disk gets recompiled.

HOW IT WORKS
------------
* The tool contains a full CPC 464 model: Z80 CPU, Gate Array, CRTC, AY sound
  chip, keyboard, tape deck (CDT/TZX) and DDI-1 disk drive (DSK and extended
  DSK), plus the real 464 OS, BASIC 1.0 and AMSDOS ROMs.
* Building boots the 464, types the start command, loads the game, then plays
  it with random key presses for 3 sessions (3 minutes each by default) to find
  every piece of code that runs, including the ROM routines it calls.
* Every block of Z80 code found is translated into C and compiled with clang
  into the game .exe.
* At run time, each recompiled block first checks that memory still holds the
  exact bytes it was compiled from. Code that was never seen, or that the game
  unpacks, decrypts or rewrites, runs on the built-in interpreter instead, so
  loaders, protection and self-modifying code keep working.
* Recompiled and interpreted execution are bit-for-bit identical (checked on
  Roland in the Caves, Back to the Future, Terramex, Golden Axe and the
  two-disk CP/M game 20000 Lieues sous les Mers, including their disk swaps).
* Tape games run on a plain 464 (no disk ROM), as on the real machine.
* The emulated 464 has a 64K memory expansion fitted (128K in total, banked
  the same way as a CPC 6128), so games that need 128K work too. Games that
  don't use the extra memory never notice it.
* CP/M games: disks in CP/M (system) format with .COM programs start with
  |CPM, which boots CP/M from the disk; the disk's configuration normally
  starts the game. If it only shows the A> prompt, add the program name to
  the start command, e.g.  ~~|cpm\n~~~~~~LOADER\n

GAME CONTROLS
-------------
  PC keyboard        = CPC keyboard (UK layout; Alt = COPY, Home = CLR,
                       Backspace/Delete = DEL, F1-F4 and keypad = CPC f-keys)
  Arrow keys         = CPC cursor keys
  F5                 = toggle "arrows + Right Ctrl = joystick"
  F6                 = next disk / tape side (multi-disk games)
  F7                 = screen size: full picture / zoom / stretch
  F8                 = pause          F9 (hold) = fast forward
  F11 / Alt+Enter    = fullscreen     F12 = reset and reload the game
Loading from tape or disk runs at high speed automatically.

Xbox-style (XInput) controllers: the first pad uses the "Pad buttons" list
set when the game was built (default: A=FIRE B=FIRE2 X=SPACE Y=RETURN LB=1
RB=2 LT=Y RT=N START=ESC BACK=DISK; d-pad and left stick = joystick).
  BACK + RB (or LB)  = screen size     BACK + START = quit the game
  BACK on its own does its job when you let go.
A second pad is CPC joystick 2 (any of A/B/X/Y = fire).
The screen size is remembered in <game>.cfg next to the .exe.
Button names are the same as for the Switch (see below); Xbox names
(LB RB LT RT START BACK) and Switch names (L R ZL ZR PLUS MINUS) both work.

START COMMANDS
--------------
The command is typed into the 464 after it boots:
  ~   waits one second        \n  presses RETURN
Disk: ~~run"NAME\n   (the tool picks DISC, else the first BASIC file, else the
      first binary; CP/M disks get ~~|cpm\n)
Tape: ~~run"\n~~\n   (RUN", then any key to start the tape)

NINTENDO SWITCH (homebrew)
--------------------------
Building with "Nintendo Switch .nro" selected makes a homebrew .nro for a Switch running custom
firmware (Atmosphere + the homebrew menu). It needs devkitPro, installed once:
  1. Download the devkitPro installer (devkitProUpdater) from
     github.com/devkitPro/installer/releases, run it, keep C:\devkitPro, and
     tick "Switch Development".
  2. Open "MSYS2" from the devkitPro Start menu folder and run:
         pacman -S switch-dev switch-sdl2
     (answer Y; press Enter to accept "all" for the group).
  3. Back in the tool, load a game, choose "Nintendo Switch .nro" in
     "Build for", and press Build.
The tool traces the game as usual, writes a devkitPro project to
"<game folder>\<title> (Switch)\", compiles it, and puts <title>.nro next to
the disk image. Copy it to /switch/ on the SD card and start it from the
homebrew menu (hold R while starting a game for full memory if launched
from the album). If devkitPro is missing, the project is still written: open
MSYS2 in that folder and type make.

Switch controls (left stick or d-pad = joystick):
  Default: A=FIRE B=FIRE2 X=SPACE Y=RETURN L=1 R=2 ZL=Y ZR=N PLUS=ESC MINUS=DISK
  MINUS + R (or MINUS + L) changes the screen size:
      FULL PICTURE (whole monitor, with border) -> ZOOM (border cut off,
      shape kept, fills the height) -> STRETCH (border cut off, fills the
      whole screen). Games that draw into the border are cropped less.
      The choice is remembered (saved as <game>.nro.cfg next to the .nro).
  PLUS + MINUS together quits back to the homebrew menu.
  MINUS on its own still swaps disks (it acts when you let go).
Change the "Switch buttons" box (shown when Switch is selected) before building, e.g. "A=FIRE X=Q Y=P".
Hover over (or click) the ? next to the box to see every Switch control for
the current list; names it doesn't recognise are marked "not recognised".
Names: FIRE FIRE2 SPACE RETURN ESC DISK (next disk) TURBO PAUSE SCREEN, JUP JDOWN
JLEFT JRIGHT (joystick), CUP CDOWN CLEFT CRIGHT (cursor keys), F0-F9, COPY,
CLR, DEL, TAB, SHIFT, CTRL, CAPS, any single letter or digit, the keypad keys
KP0-KP9 (also F0-F9), KP. and KPENTER (= ENTER, the small one), or a symbol
key (main keyboard; 0-9 and . on their own are the main keyboard ones):
\ [ ] - ^ @ ; : / .  (or BACKSLASH DASH SEMICOLON COLON SLASH DOT, and COMMA
for the comma key, since a comma can't go in the list). Buttons: A B X Y L R ZL ZR PLUS MINUS UP DOWN LEFT RIGHT.
The same project also builds on Linux/macOS with SDL2: run build_desktop.sh
(F7 changes the screen size there).

LIMITATIONS
-----------
* The machine is a CPC 464 (with 128K). Games that need the 6128's own
  firmware or BASIC 1.1 (e.g. some disk utilities) may not work.
* Disk copy protection that relies on exact drive timing or weak sectors may
  not load.
* The trace only finds code that random play reaches. Anything else still runs,
  but on the interpreter.
* The CPC is slow by modern standards, so a recompiled game is not noticeably
  faster than an interpreted one. Both run at the original speed.

FILES
-----
  CPCRecompiler.exe               the tool (also runs games built without clang)
  Examples\                       games built with the tool (Roland in the Caves,
                                  and the two-disk Golden Axe)
  CPCRecompiler_source.zip        full source: emulator core, recompiler,
                                  Windows front end, and build scripts

The Amstrad CPC 464 firmware, BASIC and AMSDOS ROMs are included. Amstrad
have kindly given their permission for the redistribution of their
copyrighted material but retain that copyright. Parts are copyright
Locomotive Software. Games remain the property of their owners; only use
games you own or that are freely distributable.
