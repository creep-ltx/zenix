# D140: ScummVM for Zenix, a study

**Status: built 2027-01-02 (approved that day, `docs/decisions.md`): the optional package `scummvm`, ScummVM 2.5.1 with the engine of the
free Beneath a Steel Sky. Sections 1 to 7 are the study of 2026-12-31, kept as it was but for what has been answered since; section 8 is what
was built, section 9 its speed.**

## 1. In plain words

- ScummVM plays the old point and click adventures (Monkey Island, Day of the Tentacle, the free Beneath a Steel Sky)
  from their data files, with a program of its own instead of the game's.
- It can be done. The program would be 1.7 MB with Beneath a Steel Sky's engine alone and 2.8 MB with the
  LucasArts games too; Zenix's largest program today, the web browser, is a file of 1.3 MB.
- Three things were needed first (all done, section 8): a C++ compiler for Zenix's programs, the right version (the licence), and a measurement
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
- What a game needs of memory while it runs: section 9 (Sky: 3.7 MB, the program's own included). The Atari version's authors ask for 32 MB of fast
  RAM for theirs with nearly all engines.

## 4. Its speed: what was known before it was built

- The Atari version's authors call theirs "in some cases usable even on plain 32 MHz Atari TT" (a 68030).
- They also say what is slow: music played by an emulated sound chip ("out of question" on that machine), and the
  mixing of samples to 8 bits. Sky's speech and effects are samples; its music would be left out at first.
- A stock A1200 (14 MHz, no fast RAM) cannot run it: the program alone is larger than its free memory.
- Nothing is claimed here from an emulator. The measurements: section 9.

## 5. What Zenix has and lacks

| Needed | Zenix |
|---|---|
| A 320x200 picture in 256 colours | own screens (D55) with 8 bitplanes on AGA, changed only where the game drew; on a card, a window's pixels (`DPY_PIXELS`) |
| Chunky to planar | to be written or taken from Kalms' public domain set |
| Mouse, keys | yes, the screen's events |
| Sound | sndd plays streams of samples |
| Files, saved games | yes (picolibc, `~/.local`) |
| A C++ compiler | beside the cross compiler, which is for C alone: section 8 |
| C++ at run time | small: ScummVM is compiled without exceptions and uses no containers of the C++ library. `new`, `delete` and a few helpers (`rt.cpp`) |

## 6. The proposal (approved 2027-01-02; steps 1 to 5 done but for the SCUMM engine)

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

## 8. What was built

**The package** (`tools/mkzup.py`, `scummvm_package`): `/bin/scummvm`, its manual page, `/usr/share/scummvm/sky.cpt` (the engine's own table
of the game's versions, from ScummVM), a launcher entry for Zenith, the licence. 1.6 MB of program, 836 KB packed. No game is in it. Never on an image.

**The build** (`tools/scummvm-build.sh`, called by the Makefile's `pkg/list` as for the other optional packages): ScummVM 2.5.1's archive is fetched
from scummvm.org once, checked against a fixed SHA-256, unpacked in a cache outside the repository, patched
(`ports/scummvm/scummvm.diff`) and built there. Without the compiler or the archive the package is left out with a line; a release build stops;
`ZENIX_SCUMMVM=0` leaves it out on purpose. The time in its version line is fixed, so the same source makes the same program.

**The C++ compiler:** GCC 16.1.0 built for `m68k-elf` with `--enable-languages=c,c++ --enable-initfini-array --without-headers --with-newlib
--disable-nls --disable-shared --disable-threads --disable-libssp --disable-libquadmath --disable-libatomic --disable-libgomp --disable-hosted-libstdcxx`, in `~/opt/m68k-elf-cxx` or wherever `ZENIX_CXX` says; it uses the ordinary
cross tools' assembler and linker. Only ScummVM is built with it. The run-time libraries are taken as made for a 68060:
those for a 68020 have the 64-bit multiply a 68060 lacks. No exceptions, no run-time C++ library but `new`, `delete` and the pure-virtual
helper (`rt.cpp`); the headers `<cmath>` and so on are six lines each over Zenix's C library (`inc/`).

**The backend** (`ports/scummvm/zenix`): `zenix.cpp` is ScummVM's side (its `OSystem`), `zscumm.c` Zenix's, in C over the unchanged client
libraries of the display and the sound server; `zscumm.h` between them is all either knows of the other.

- **No threads.** ScummVM expects its timers and its mixer to interrupt the game. Here they run when the game waits, asks for
  input or asks the time, and never while it holds one of ScummVM's locks (which are only counted).
- **The picture** is 8 bits a pixel, composed in memory (the game, the pointer, ScummVM's menus over it), and only what changed is pushed, in at
  most 16 rectangles. *In a window* (`WK_GUEST` with the server's frame, no pointer of its own) with `DPY_PIXELS`: at a whole scale by the
  short way, else stretched. *On a screen of its own* (D55) 320 x 256 in 256 colours, or 640 x 512 interlaced for a game that wants more than 320: the
  changed columns made into planes, 32 pixels at a time. A palette change costs a push of the whole picture in a window and nothing on a screen.
- **Which of the two:** a window where the desktop has more than 256 colours, else the screen; `-f`, `-F` and Alt+Return choose. Over a
  card's desktop the screen is asked for with `DPYSF_OVERCARD` (D139). What cannot be had is said, and the other is used.
- **Sound** is the ring of D141 (`snd_ring`): mixed 200 ms ahead at 22,050 Hz, 16 bits cut to the 8 the chips play.
  The server plays on while a game draws or loads, as long as the 200 ms last. Without a stream (another program has the channels, the
  server ended) it is mixed for nobody at the clock's pace and asked for again each second: a game waits for its voices to end.
- **Changed in ScummVM itself:** the emulated AdLib chip (MAME's, `mame.cpp`): its tables are made when it is built, not in half a
  minute of soft floating point at every start, and its loop takes a block of samples a channel, with the envelopes and the slow
  modulation stepped every fourth sample; silent channels are skipped. Compared with the original on the PC over the game's music: the level
  within 2 %, each band's within 0.11 dB (the median). A fatal error ends the program with its message and status 1; ScummVM would open its
  debugger.

**Not done:** other engines; a joystick; CD audio; MP3, Ogg and FLAC sound (the CD version's speech is none of them); ScummVM's picture themes
(the built-in plain one is used); a picture larger than twice the game's in a new window (it can be made larger by hand).
Started from a text console with no desktop running, a window has no keys until it is clicked, as every program's there.

**Tests:** `tools/scummvm-test.sh` (FS-UAE): the options and exit statuses, ScummVM's own window on an AGA screen, and with the game's
files (`ZENIX_SKY`, a folder with `sky.dnr` and `sky.dsk`) the opening, the first room and the game's panel compared with pictures kept, the sound
counted, the game without a sound server and with the display server killed under it, and `-f`, Alt+Return both ways over a graphics card's desktop.

## 9. Its speed, measured on the A1200

2027-01-02, the PiStorm set to a 68060 at 50 MHz by its own means, Zenith on the card, the game's opening in a window of 640 x 400, 60
seconds (`ZENIX_SCUMMVM_STATS=1` says these numbers at the end). Such a 68060 has the PiStorm's memory, not a real card's: near, not the same.

| | the CPU used, of 60 s |
|---|---|
| no music (`-e null`) | 6.9 s |
| music at 11,025 Hz | 12.0 s |
| music at 22,050 Hz (the default) | 19.6 s |
| the same before the chip's loop was changed | all of it, and the sound in pieces |

- A push of the whole window takes 135 ms, and the game's fades are made of them. With 200 ms mixed ahead seven gaps were left in the 60
  seconds, three while the game starts and four at a change of scene.
- At the PiStorm's full speed: one gap, at the start.
- Memory with the game running: 3.7 MB.
- A screen of its own beside the card's desktop opens on the A1200 (seen with release 2027010205: the display server says a program's screen is in
  front). That release also took one when nobody asked: the server tells a program four bit planes on a card too (the desktop's 16 pens), so
  ScummVM now asks what the server can draw (DPY_CAPS); and `-F` was not heard, its options being looked for under a wrong name.
- Not measured: a 68030, a real 68060.

## 10. The review

An independent review of the first version (2027-01-02) found fifteen things, all put right the same day. The ones a player would have met: the game
ended with an assertion when another program had the sound channels; a display server that died was never noticed; music lost
on the way left a game waiting for ever; Ctrl or Alt with the keyboard's bottom row gave the neighbour's letter; back from a game the
launcher asked for a window on a 256-colour screen's machine; events dropped while a game loads left a button held. In the build: a cache
shared by several trees could give one tree's backend to another, and a build script killed from outside passed in silence.
