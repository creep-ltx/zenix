# D138: running disk images (ADF), games and demos alike

**Status: steps 1 and 2 of section 6 approved by the partner on 2026-12-31 ("yes, it's okay for you to start on the
ADF"); steps 3 and 4 are not. The design is section 8; what is built says so there.**

The wish (partner, 2026-12-30, dictated): "add a collection of ADFs, say one game that comes on ADF files, and the game
has like 5 disks [...] select which one is the first one, give it a name, and then run it in a window or full screen,
and when it wants a floppy change, it will automatically get the correct floppy". And: "an ADF is an ADF, and if it
contains a game or a demo, it shouldn't really matter."

## 1. The two kinds of disk

- **File disks:** an ordinary AmigaDOS disk, whose startup-sequence starts a program. Everything on it is a file.
- **Own-loader disks:** the boot block starts code that drives the floppy hardware itself (Paula's disk DMA, the CIAs),
  past trackdisk.device and AmigaOS. There is often no file system on the disk at all.

What separates them is not game or demo but who made the disk and when: see the trial.

## 2. The trial

158 disk images: 59 from Aminet (30 games, 29 demos, taken by lot) and 99 from the partner's collection of popular demos
and intros (every OCS demo of the Top 100 that is a disk, 4 AGA ones, every third intro). A1200 with Kickstart 3.2,
2 MB chip and 8 MB fast RAM, in FS-UAE; judged from three pictures each. No commercial game was among them.

- **Floppy:** the disk in DF0, as on any Amiga. The measure for the rest: a disk that does not start here either counts
  for nothing.
- **From memory:** the disk's picture in fast RAM, trackdisk.device's requests answered from it, the disk's own boot
  block started. No drive is touched.
- **As files:** the disk unpacked into a folder, and the program its startup-sequence starts run with today's
  `zine -t`. Only for the 41 Aminet disks whose startup-sequence names one program.

| Disks | start from the floppy | of those, from memory | as files (`zine -t`, today) |
|---|---|---|---|
| Aminet games | 22 of 30 | 22 | 18 of the 19 tried |
| Aminet demos | 28 of 29 | 27 | 9 of the 16 tried |
| popular OCS demos | about 63 of 75 | about 25 | not tried |
| popular AGA demos | 4 of 4 | 1 | not tried |
| intros (64k, 40k, 4k) | 16 of 20 | 16 | not tried |

- Six more disks that do not start from the floppy on this machine were tried as files; one works (Home-Coming).
- The popular demos that fail from memory make one read or none through trackdisk and then use the drive's hardware.
- Commercial games were not tried. Most from 1987-1994 have loaders of their own, so expect them to behave as the
  popular demos (*proposed*, not measured).
- cyberTRON works since a fix the same evening (d29 16.30). CyberRace looks for its own boot block and shows red without it:
  a disk for B.
- Not found out yet, as files: Swaptro (it crashes), nst0002, TEKCrapBox,
  DUMMM (EasyAMOS stops at Clip), HO-PA 100. beatZombie and 303bcn stay white; their startup-sequences copy a file to
  RAM: or set assigns first, which the trial left out.
- Nine Aminet demo disks are packs whose startup-sequence puts programs on the function keys of a Shell.

## 3. The ways

| Way | Covers | Where | In a window | Cost |
|---|---|---|---|---|
| **A. As files**: ZINE reads the disk itself (OFS and FFS) and runs its startup-sequence | file disks | every Amiga Zenix runs on | those programs that already work in one | small: the programs already run |
| **B. From memory**: ZINE's own trackdisk.device, the disk's boot block | A's, and own-loader disks that use trackdisk | every Amiga, whole machine | no | middling |
| **C. A drive inside Emu68**: the CPU's accesses to the floppy hardware answered by Emu68 | nearly every ADF | the PiStorm only | no: the disk owns the machine, the way back is a restart | large; see below |
| **D. An emulator** (UAE, GPL-2) as a Zenix program | nearly every ADF | only where the CPU is fast enough: not a 68020, perhaps the PiStorm | **yes, the only way for own-loader disks** | large; its speed is not known |
| **E. WHDLoad** through `zine -t` | the games and demos it has an installer for | needs its own test | no | a program that is not ours; some titles want a Kickstart image |
| **F. A Gotek or GoDRIVE** on the floppy cable | every ADF | any Amiga that has one | no | nothing to build: works today, outside Zenix |

- **C** was judged by the Emu68 session from the source: every access of the CPU's already reaches one function, the
  disk interrupts can be raised through INTREQ, and only the index pulse is hard. Its guess is 800-1,500 lines and more
  test work than code. **It breaks a written rule of the Emu68 project** (no emulated hardware, no virtual floppy
  drives), so it could only live in the private version and could never be offered to the project.
- **An own-loader disk may still fail** with C, D or a real floppy because the CPU is too fast, or because it was made
  for a 68000, OCS or Kickstart 1.3.
- Catching the hardware accesses with the MMU of a real 68030 or 68040 is too slow to be of use (*proposed*).

## 4. Disk changes

- **File disks:** every disk of the set is there at once, each under its own volume name. A program that wants
  `Game2:` finds it, so nothing is ever changed.
- **From memory (B):** the disks after the first can also stand in DF1: to DF3:, which many games look at. For a game
  that insists on DF0:, ZINE gives the next disk when the game has waited for a change and then reads the drive again.
  That is a guess at what the game wants, so a key also changes the disk by hand. How often the guess is right needs a
  trial with real multi-disk games.

## 5. The library of disks

In Zenith's **Amiga Programs**: "Add disks...", choose the ADF files, put them in order (the first one boots; names
ending in 1, 2, 3 or A, B, C are ordered by themselves), a name, whole screen or window. It then stands in the list as
any program, with the same settings window. In the shell: `zine Game1.adf Game2.adf`. The ADFs are only read; what a
program writes goes to a folder of its own, so the originals stay as they were.

## 6. What is proposed, in order

1. **A, with the library of section 5.** The best return: it works on every Amiga and most of it is already proven.
2. **B**, for own-loader disks that use trackdisk, and disks in DF1:-DF3:.
3. **A trial of D on the PiStorm**: only how fast UAE runs an A500 game there, before anything is decided. Without it
   there is no window for the famous titles.
4. **Then choose for the rest**: C, D or E, or leave them to the GoDRIVE.

Steps 3 and 4 are questions for later; a yes to 1 and 2 binds nobody to them.

## 7. Left out

- **Code that survives a reset inside AmigaOS** (ColdCapture, CoolCapture, KickTags) to feed the ROM a disk: decided
  against on 2026-10-30, and not needed by any step here.
- **Copy-protected originals:** an ADF holds only what AmigaDOS's format can; a disk with its own format needs another
  kind of image (IPF, extended ADF). A cracked or re-released ADF is an ordinary own-loader disk.

## 8. The design of step 1: disks as files (2026-12-31, revision 2 after one review)

### 8.1 In plain words
Adding a set of disks unpacks each one, once, into a folder of its own in the user's Amiga folder. From then on it is a
program like any other: a line in the Amiga menu, settings, uninstall. The ADFs are only read, at the adding. Starting it
runs the first disk's `S/Startup-Sequence`; every other disk is there at once under its volume name and as `DF1:`...

**Built in this order:** (1) the reader and the install, (2) the whole machine, (3) writes kept, (4) Zenith's window, (5) sets in
windows, (6) starting without installing. Each stands by itself.

### 8.2 On the disk
`zine install DISK1.adf DISK2.adf ... [NAME]` makes, in the prefix:

    Work/NAME/disks         the set (text, below)
    Work/NAME/1/ 2/ 3/ ...  each disk's files, 1 the one that boots
    Work/NAME/1.adf ...     a copy of the image, for a disk step 2 may need it for

`disks` is a text file: `#` lines are comments, a line whose first word is not known is skipped. `disk NUMBER KINDS VOLUME`: KINDS
is `files`, `adf` or `files,adf`; VOLUME the disk's name in UTF-8 to the line's end, `-` without one. At most 12 disks. The folders
have numbers and not names, because two disks of a set can have one name. `start files` or `start disk` says which way the set
starts (step 2; without the line: files when disk 1 has them and a startup-sequence).

**The image is kept** when the boot code is not AmigaDOS's own, when there is no startup-sequence on disk 1, or when the file system is
missing or damaged (then the disk is `adf` only, with a warning; the install goes on).

An image is 901,120 or 1,802,240 bytes, whatever its name. Without NAME the first file's name is taken, less `.adf` and a trailing disk
number. `Installed/NAME` lists the set as any program. **A second install over a set is refused**: the saved games are in it.

### 8.3 Reading the disk
`ports/ahiru/upstream/core/adf.c` (ours, MIT): OFS and FFS, all variants, bounds and chains checked. The prefix tool links it and runs as
the user. A disk is somebody else's data, so while unpacking:
- a name that is empty, `.` or `..`, or holds a control character (0-31, 127-159), `/` or `:` is left out, and said;
- a link to a folder is never entered; links are left out, and said;
- at most 8 folders deep, 2,000 entries, and twice the image's size in bytes a disk;
- a folder's list is finished before anything in it is read; files are made with `O_EXCL`; it all happens in `.inst-N`, then one rename;
- the owner always gets read and write (a folder: search too); only `x` comes from the disk's protection bits.

### 8.4 Starting, and the disk's script
PROGRAM may be a set's folder: `zine -t Work/NAME`. A new set's line in the menu is `zine -t`: most disks take the machine.
What runs is **`/lib/zine/diskstart`**, a small AmigaOS program of ours, the same file in both modes. It reads `S:Startup-Sequence` and does
each line by its own table first:
- **Done by it:** `CD`, `Echo`, `If`/`Else`/`EndIf` (`EXISTS`, `NOT`, `WARN`, `ERROR`, `FAIL`), `Skip`/`Lab`, `FailAt`, `Quit`, `EndCLI`,
  `EndShell`, `Execute FILE`, `Copy` and `MakeDir` in their simple forms, `Delete`, `Wait`, `Stack`, `Failat`.
- **Taken as done, return code 0:** what sets up a Workbench or a Shell: `SetPatch`, `LoadWB`, `IPrefs`, `BindDrivers`, `AddBuffers`,
  `SetClock`, `Path`, `Resident`, `Prompt`, `Mount`, `CPU`, ...
- **All else** goes to dos's own `SystemTagList`, which knows `Assign`, `Run`, redirections and programs, and tells the return code.

It says nothing of its own but an error. A script that starts no program (it ends in `LoadWB`): at the install, the programs of disk 1 with a
tool icon get the menu's lines instead, and a program that lies inside a set's folder gets that set's disks.

### 8.5 The other disks: the whole machine
`zine` gets a program and a top apart from each other: the top is disk 1's folder, the program `diskstart` (path B: it never enters the
volume). The volume block (zvol.h) gets more than one root: each other disk is an entry marked as a root (`dir` 2). One function, `zv_root(ent)`,
says which disk an entry is on, and one name stands for each disk everywhere inside (`DF0:` ... `DF11:`). These must know it:
- `zv_find`: a volume's name or `DFn:` starts at its root; `:` and an empty device mean the current disk's root; `/` at a root fails;
- `zv_next`, `child`: a root is in no directory; `cd_path` and `za_key` write `DFn:`, so `DF1:x`, `Game2:x` and a relative `x` are one file;
- `ParentDir` ends at a root; `NameFromLock` and `Examine` give the disk's real name (`ST_ROOT`); `SameLock` tells the disks apart;
- `Info`, `fl_Volume`, `GetDeviceProc` and the DOS list have each disk as a volume and its `DFn` as a device.

Two disks of one name: the lower number. A disk named as something ZINE has itself (`RAM`, `SYS`, `C`, `T`...) is reached as `DFn:` only. **A name
not found on `DF0:`, or a volume no disk has, is looked for on the other disks in order** (a game that says "insert disk 2 in DF0:"), said once.

Memory: as now (48 MB, half the free fast RAM, files of 64 KB and more left on an IDE disk), but the program counted for is disk 1's largest. A set
that does not fit is refused with a sentence, never started with files missing.

### 8.6 What the program writes
Today every file written on the whole machine is gone at the end. For a set, what was written on its disks is kept. When the program has
ended and the machine is Zenix's again, the blob writes a table (disk number, path, written / deleted / folder, size, bytes) over the volume's file data,
which nobody needs any more; `zine` gives up root and puts it into the set's folders:
- every number, size and offset is checked against the block; every name passes the rules of 8.3; each folder on the way must be a real one;
- an existing file is found without case; a new one is written beside it, then renamed;
- after a crash, a restart or a table that does not check out, nothing is kept, and that is said. What did not fit is named.

### 8.7 Sets in windows (built after 8.4-8.6)
`zine -g Work/NAME`. The guest needs real volumes too, not only assigns: a small table (root path, name, DOS list entry), with RAM: as one of its
rows, used by `Examine`, `ParentDir`, `NameFromLock`, `Info`, `SameLock`, `Lock` and the DOS list. The script's own `Assign`s are handed to the
programs it starts. `SYS:` is disk 1; `C:` `S:` `L:` `LIBS:` `FONTS:` `DEVS:` are disk 1's folders first and the usual ones after. Writes go straight
into the set's folders.

### 8.8 Settings, menu, uninstall
`zine set` takes a set's folder as PROGRAM, and that folder is the key of its settings; `menu_line` can write `-t`. Uninstall takes the saved games
with it, and says so.

### 8.9 In Zenith
Amiga Programs gets **"Add disks..."**: a list, "Add file..." (the file window), up, down, remove, a name, and whole screen or window. Files added
are sorted by a trailing number or letter, and can be moved. "Add" runs `zine install`. Opening an `.adf` in the file view offers the same window.

### 8.10 Without installing
`zine DISK1.adf DISK2.adf ...` unpacks into `Work/.inst-N` (N the waiting zine's own number), runs it and removes it; what was written is gone. A restart
from within the game leaves the folder, and the next start or install clears it.

### 8.11 Tests
The unpacking on the host against images a small writer in the test makes, hostile ones among them (`..`, a link to its own parent, blocks shared by many
files, a loop). In the emulator: a set of two disks whose first starts a program that reads a file on the second by its volume name and by `DF1:`, lists
it, walks up from it, checks its name, and writes, replaces and deletes a file; then the files are looked at from Zenix. Then the 41
Aminet disks of the trial: the count must not go down.

### 8.12 Built so far (2026-12-31)
Parts (1), (2) and (3): `user/zine/disks.c` and `dkset.c` (the reader, the set's file), `prefix.c`, `zine.c`, `zvol.c`, `blibs.c`, `bnext.c`,
`diskstart.c`, `dksave.c`. As designed, with these exact choices:
- a disk's name of ZINE's own (`RAM`, `SYS`, `C`, ...) is found by `zv_named`; the lookup on the other disks is `other_disk` in blibs.c. A command's
  name is looked for in the current folder and `C:` before the other disks;
- the set's file says `start disk` only when disk 1 has no startup-sequence and boot code of its own, or no files at all;
- `diskstart PROGRAM ARGS` runs one program from its own folder; that is how a program inside a set's folder gets the set's disks;
- a command of the script that is missing or cannot be loaded is said, and the script goes on (a Shell would stop): more disks work so. What
  diskstart does itself never fails harder than a warning (5);
- what was written is kept after a return, an Exit and a program's own restart (`ZH_REBOOT`), not after a crash or a call ZINE lacks. The records
  (`struct zv_save`) start right after the volume's header; 64 KB beside the files is there for them (`SAVEROOM`), and the 32 files ZINE keeps
  in a session are the other limit. `zine` takes them as the user (`dksave.c`): deletions, then folders, then files;
- dos `Rename` was missing in the whole-machine mode and is there now, for files (games write a new file and rename it over the old one);
- `Run` in a script runs to its end, as ZINE's Execute always did: a menu disk that starts a program in the background and goes on stops there
  (Ho-Pac90). A disk that opens the Workbench says so and points at the menu.
- `Info` says a validated disk (82), as a floppy that takes writes does.

**Real disks (FS-UAE, 2026-12-31):** of twelve of the trial's Aminet disks eleven have files; eight start by their script as they come
(Jump Besi Jump, Italy in Lockdown, L'Abbaye des Morts, beatZombie EP, Xenopew, Nuclear Disaster, Home-Coming, Gioco del 15); Ho-Pac90 as above;
LumberjackPlatform ends with its engine's own error, as in the trial. Dust Digger opens the Workbench. Team Hoi Saga 1 starts itself (step 2).

## 9. The design of step 2: disks from memory
Written when step 1 stands. The set's file already has its place: `N.adf`, KINDS `adf`, `start disk`.
