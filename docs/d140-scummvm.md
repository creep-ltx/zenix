# D140: ScummVM for Zenix, a study

**Status: a study (2026-12-31), nothing built. The partner wished for it ("ScummVM needs to be available for Zenix"); building
waits for a go-ahead on section 6.**

## 1. In plain words

- ScummVM plays the old point and click adventures (Monkey Island, Day of the Tentacle, the free Beneath a Steel Sky)
  from their data files, with a program of its own instead of the game's.
- It can be done. The program would be 1.7 MB with Beneath a Steel Sky's engine alone and 2.8 MB with the
  LucasArts games too; Zenix's largest program today, the web browser, is a file of 1.3 MB.
- Three things are needed first: a C++ compiler for Zenix's programs, the right version (the licence), and a measurement
  of its speed on a real 68k.

## 2. Which version: 2.5.1

- ScummVM is "GPL version 3 or later" since 2.6.0 (its NEWS). Zenix is GPL version 2 only (D9), and so are the client
  libraries a program is linked with (`display/lib`, `user/sndlib.c`): the two licences do not go into one program.
- **2.5.1 (January 2022) is the last under "version 2 or later"**, which does. It has every engine and game this note is
  about.
- ScummVM's own Atari version (2.7 and later) is made for a 68030 with bitplanes, the closest there is to what Zenix
  needs. It is version 3: read for ideas, its code not copied. The chunky to planar routines it
  uses are Mikael Kalms', public domain, and can be had from their author.
- A later ScummVM could be used only if the partner gave those client libraries a second licence. Not proposed.

## 3. Its size, measured

Compiled for a 68030 without a sound or picture part, `-Os`, unused functions dropped by the linker, with the Amiga
GCC 6.5 this PC has (Zenix's own compiler has no C++). Bytes:

| Version | Engines | Code and constants | Data | Cleared data |
|---|---|---|---|---|
| 2.5.1 | Sky | 1,626,244 | 24,420 | 21,256 |
| 2.5.1 | Sky, SCUMM | 2,767,260 | 28,616 | 22,688 |
| 2.9.1 | Sky | 1,664,400 | 6,044 | 21,672 |
| 2.9.1 | Sky, SCUMM | 3,036,044 | 18,040 | 23,128 |

- The Sky engine itself is about 118 KB; the rest is what ScummVM brings along: its own menus, fonts, picture and
  sound formats. Some of it can be left out later; how much is not measured.
- What a game needs of memory while it runs is **not measured**. The Atari version's authors ask for 32 MB of fast
  RAM for theirs with nearly all engines.

## 4. Its speed: not known

- The Atari version's authors call theirs "in some cases usable even on plain 32 MHz Atari TT" (a 68030).
- They also say what is slow: music played by an emulated sound chip ("out of question" on that machine), and the
  mixing of samples to 8 bits. Sky's speech and effects are samples; its music would be left out at first.
- A stock A1200 (14 MHz, no fast RAM) cannot run it: the program alone is larger than its free memory.
- Nothing is claimed here from an emulator. The first build is to be measured on a real 68k before more is made of it.

## 5. What Zenix has and lacks

| Needed | Zenix |
|---|---|
| A 320x200 picture in 256 colours | own screens (D55) with 8 bitplanes on AGA, changed only where the game drew; on a card, a window's pixels (`DPY_PIXELS`) |
| Chunky to planar | to be written or taken from Kalms' public domain set |
| Mouse, keys | yes, the screen's events |
| Sound | sndd plays streams of samples |
| Files, saved games | yes (picolibc, `~/.local`) |
| A C++ compiler | **no**: the cross compiler is built for C alone. It must be built again with C++ |
| C++ at run time | small: ScummVM is compiled without exceptions and uses no containers of the C++ library. `new`, `delete` and a few helpers; to be confirmed by the first link |

## 6. The proposal

1. The cross compiler with C++, and "hello" in C++ as a Zenix program, checked by a test.
2. ScummVM 2.5.1 in `ports/scummvm` (unchanged, our part beside it), Sky only: picture, mouse, keys. A test plays the
   free game's opening and compares the picture.
3. Sound effects and speech through sndd.
4. Its speed and memory measured on the A1200 and, when it can be had, a real 68060. Then the SCUMM engine, or a stop.
5. A package of its own, never part of the base system; the game's files are not ours to ship with it.

**The other road, there already:** the Amiga version from Aminet (ScummVM 1.6.0, `game/misc/ScummVM_ECS_030`) in
ZINE: section 7. A native one would be a third of its size, with 256 colours and sound.

## 7. The Amiga version in ZINE

- **It works in a window in Zenith** (2026-12-31, *verified* in FS-UAE, 68040, 64 MB, at stock speed): the Aminet ScummVM 1.6.0 plays the free Beneath a Steel Sky
  (floppy version 1.3) through its opening into the first room, in its own colours. Started from its icon
  (`zine -w`) it shows its list of games; from the shell (`zine -g ./ScummVM -p games/sky sky`) it starts the game.
- **With sound since 2027-01-02:** it plays through `ahi.device`, from the package `ahi` (d141-ahi.md); Sky's music was recorded from the emulator.
- It needs 9.6 MB for the program alone: every engine is in it. It shows 64 colours (Extra Half-Brite), as it is made
  for the older chips. How fast it is on a real Amiga is not known.
- With the whole machine (`zine -t`) it ends by itself after writing an `error.log`, which that mode does not keep: not
  looked into, as the window is the better place for it.
- On AmigaOS 3.1 in the emulator it plays too, also silently without AHI.
