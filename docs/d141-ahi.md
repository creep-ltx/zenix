# D141: AHI sound for Amiga programs in ZINE

**Status: built for window mode (2027-01-02); the whole-machine mode is section 7. Approved by the partner 2027-01-02
(docs/decisions.md, number 4: "AHI gets a design first").**

## 1. In plain words

- AHI is the sound system newer Amiga programs use instead of the sound chip: they hand it 16-bit sounds, as many at once as they
  like, and it mixes them for whatever plays sound in the machine. It is a device in a file, `DEVS:ahi.device`, with a small
  driver for each kind of sound hardware.
- Until now a program that opened it in ZINE was told that it is not there, and went on silent or ended.
- Now `ahi.device` itself is a package, `ahi`, and ZINE brings the driver, `zenix.audio`. The sounds come out next to those of
  Zenix's own programs.

## 2. The choice

| Way | Judged |
|---|---|
| ZINE gets an `ahi.device` of its own | No. Its interface is large (the device's, and a library's of 22 calls with hooks), and the mixer would have to be written and proved once more. |
| `ahi.device` from a file, its Paula driver | No. That driver writes the chip and takes its interrupts: one program at a time, with rights to the chip. |
| **`ahi.device` from a file, a driver that plays through `audio.device`** | **Taken.** ZINE has `audio.device` (d57 23.27), which needs no rights and mixes with the other programs. The driver is 2.8 KB and knows nothing of Zenix. |

The package's is AHI 6 (GNU Library GPL 2). Any other `ahi.device` of version 4 or later in the user's own `SYS/Devs`
is found first.

## 3. The files

- `DEVS:` has a second folder, **`/lib/zine/ahi`** (after the prefix's `SYS/Devs`, as `LIBS:` has OpenMUI's).
- The package `zine` puts there `AHI/zenix.audio` (`user/zine/libs/zenixaudio.c`, `.S`) and `AudioModes/ZENIX` (`tools/mkahimode.py`):
  the modes 0x005A0001 "Zenix:stereo++" and 0x005A0002 "Zenix:mono", numbers in the range AHI leaves free.
- The package `ahi` puts there `ahi.device` (`tools/ahi-build.sh`, a pinned commit, built for the 68020 and up). Which
  source is named with `ZENIX_AHI_REPO`, without a default; without it the build leaves the package out and says so, and a
  release build stops, as for the other two (`ZENIX_AHI=0` leaves it out on purpose).
- AHI reads its modes from the first `DEVS:AudioModes` there is. A user who has AHI's own folder in `SYS/Devs` copies `ZENIX` and
  `AHI/zenix.audio` into it.
- Without settings (`ENV:Sys/ahi.prefs`) AHI takes the best mode by itself: this one.
- A program that asks for it and has none is told what to install, on the error stream, and in the window for a missing file when it
  closes at once (d57 24).

## 4. The driver

- AHI mixes 16-bit frames when the driver calls its mixer, as many as the program's player rate makes. The driver fills a block of 40 ms with such passes,
  takes the high bytes, and writes the left half to one channel and the right half to another (`CMD_WRITE`). Three blocks in turn.
- **In a soft interrupt**, the port the writes come back to (`PA_SOFTINT`). A process was tried first: in ZINE a task is taken
  from a busy program each 100 ms only, and the sound broke up. Interrupts come on time.
- Rates 11,025, 16,000, 22,050 and 27,778; the lowest it takes is 9,860 (below, `audio.device` would double it), the highest 28,000, Paula's.
- A block with an odd number of frames keeps its last one for the next block (a write's length is even).
- No recording, no volume or output controls.
- It works on AmigaOS as well (3.2.1 in FS-UAE, with the real `audio.device`): a way to compare.

## 5. What had to change in ZINE

- **`audio.device` left gaps between double-buffered writes.** It mixed silence behind a write whose next one was still to come, and replied only
  when the sound had been heard, so the next came after the silence. Players that write two blocks in turn had sound half the time. Now:
  - a write with another one queued behind it is replied 70 ms before its end, a last one when it has been heard, as before;
  - where every channel ends, nothing is mixed for what follows: the server fills up with silence if the next write comes too late.
- **The sound server fetches the sound itself** (`SND_RING`, d40-sound.md 5.1). Before, ZINE wrote each half to it, and a guest's interrupt
  inside another server's call may ask the kernel for nothing but the time: while a game redrew its window for 100 ms, no sound could be
  handed over. In a recording of ScummVM the music was silent for 15 ms twice a second, and longer buffers or more blocks did not cure it.
  Now `audio.device` mixes into a ring in the guest's own memory, 90 ms ahead, and nobody waits for anybody. It also saves the two calls a
  half, and the buffers need not grow any more (they went up to 240 ms).
- **A soft interrupt's port** is served at once, also when the message comes from an interrupt, and with no task switch until it ends.
- **A waiting task could be put on the list of ready ones** when a better task became ready in the idle loop; it then ran for ever
  (AHI's own process). It is left where it is.
- **A task that an interrupt wakes runs at once**, also when the running one only computes. Its signal was kept until the busy program
  made a call of exec's: in the test the interrupt came 8,691 times and the task never ran. ScummVM fills AHI's buffers from such a
  task. Where the switch cannot be made (the program is inside a library), it is tried again 20 ms later, not 100 (d57 23.46).
- **Cheaper:** a channel at the stream's own rate and full volume is copied, not mixed; the server is asked nothing while it plays;
  a look falls on the half's end instead of every 20 ms.

## 6. Measured

FS-UAE, the machines' own speeds (no claim for a real Amiga), one looping 16-bit stereo sound at 22 kHz, the part of the processor's time used:

| Machine | Before section 5's "cheaper" | Now |
|---|---|---|
| 68030 with protection | 88 % | 51 % |
| 68060 with protection | not measured | 33 % |

Four such sounds take 70 and 44 %. Four seconds of sound take 4.05 to 4.09 s, also with four sounds (5.3 to 8 s before). On AmigaOS 3.2.1 the
same driver takes 16 to 17 % on the 68020: the rest is ZINE's `audio.device`, the sound server and the switches between them.

Sizes: `zenix.audio` 2,792 bytes, `AudioModes/ZENIX` 190, `ahi.device` 74,480 (loaded by the programs that open it only).

## 7. Not there

- **`zine -t`** (the whole machine) has no devices from files, so no AHI: the next step.
- **A whole picture drawn anew** (a fade, a new scene) can keep the display server busy for 80 ms at a stretch. The sound that is mixed goes on,
  but a program that fills its buffers from a task is not let in meanwhile, and with short buffers that is heard: a few holes of 10 to
  60 ms (one of 140) in the first second of a scene in the recording of Beneath a Steel Sky, none after it.
- `AUDIO:` (AHI's handler) and AHI's preferences program are not in the package.

**Checks:** `gahid` in parts p and q of `tools/zine-guest-test.sh` plays `ahi.device`'s part against the driver (so no AHI is needed for it): the frames
asked for in 4 s, the same under a busy program, stop, and again. `gaud` holds `audio.device`, gcalls' `an interrupt's task` the task switch. With AHI itself it is tried by hand: its own test programs,
and the Amiga ScummVM 1.6.0 with Beneath a Steel Sky in a window in Zenith (FS-UAE, 68040), whose music is heard.
**Reviewed** once (2027-01-02); what it found is fixed: a short write's own message could come after its reply, AHI 4's struct has no hooks
at the end, odd blocks lost a frame, a stream closed from an interrupt could stay open.
A second review of the ring and the task switch the same day, also fixed: the stream could still stay open when the last sound ended inside another
server's call; channels taken by other programs were mistaken for such a call, and the program waited for ever; a write sent while `CMD_FLUSH`
was under way could be replied twice; one program could have named another's ring. When the sound server ends, the sound goes on with the next one after
a second (*seen*: `sndd` killed under AHI's own player).
