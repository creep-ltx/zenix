# D138: running disk images (ADF), games and demos alike

**Status: steps 1 and 2 of section 6 approved by the partner on 2026-12-31 ("yes, it's okay for you to start on the
ADF"). Step 3, an emulator, is dropped (the partner, 2026-12-31); step 4 is not approved. The design is section 8; what is built says so there.**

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
3. ~~A trial of D on the PiStorm.~~ **Dropped 2026-12-31: Zenix gets no Amiga emulator** ("The computer already is an
   Amiga, so we shouldn't emulate an Amiga", the partner). Programs run on the real processor and chips. The price is
   known: own-loader disks never run in a window, and Zenix has no use for a Kickstart file.
4. **For the rest, a question for later**: C or E, or leave them to the GoDRIVE, which runs them all today.

A yes to 1 and 2 binds nobody to step 4.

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
is `files`, `adf` or `files,adf`; VOLUME the disk's name in UTF-8 to the line's end, `-` without one. At most 20 disks (12 until
2026-12-31: large adventures came on 15). The folders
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
says which disk an entry is on, and one name stands for each disk everywhere inside (`DF0:` ... `DF19:`). These must know it:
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

### 8.7 Sets in windows (built 2026-12-31)
`zine -g Work/NAME`. The guest needs real volumes too, not only assigns: a small table (root path, name, DOS list entry), with RAM: as one of its
rows, used by `Examine`, `ParentDir`, `NameFromLock`, `Info`, `SameLock`, `Lock` and the DOS list. The script's own `Assign`s are handed to the
programs it starts. `SYS:` is disk 1; `C:` `S:` `L:` `LIBS:` `FONTS:` `DEVS:` are disk 1's folders first and the usual ones after. Writes go straight
into the set's folders.

**As built** (`gdos.c` `gx_set`): a set's folder given to the guest runs `diskstart`, a program inside one runs itself, and both have the disks. The table
holds each disk's root, name and entry in dos's list. `DF0:` is an assign of all the disks in order, which gives "a name not on `DF0:` is
looked for on the others" for nothing; `DFn` are devices in the list. A volume no disk has is taken as the first disk that holds what is asked for.
`/` never climbs over a disk's root. The programs a script starts are guests of their own: they get the set (`ZINE_SET`) and the script's assigns
(`ZINE_SETAS`) in the environment; both are between ZINE's own parts, not frozen. RAM: is no row of the table (it was a folder of its own already).
A first disk that starts itself is refused with a sentence (`trackdisk.device` is the whole machine's). `zine install -g` and Add disks' "In a window"
write the menu line with `-g`; a disk's programs with tool icons get `-w` lines, since they are the Workbench's.

**Real disks (2026-12-31):** of ten games and demos of the trial none runs in a window: nearly all take the display themselves. A window suits
disks made for the Workbench. The message says how to start the set on the whole machine.

**Found on the way:** the guest's `Rename` wrote over a file that was there. AmigaDOS refuses (203), and so does ZINE now.

### 8.8 Settings, menu, uninstall
`zine set` takes a set's folder as PROGRAM, and that folder is the key of its settings; `menu_line` can write `-t`. Uninstall takes the saved games
with it, and says so.

### 8.9 In Zenith
Amiga Programs gets **"Add disks..."**: a list, "Add file..." (the file window), up, down, remove, a name, and whole screen or window. Files added
are sorted by a trailing number or letter, and can be moved. "Add" runs `zine install`. Opening an `.adf` in the file view offers the same window.

### 8.10 Without installing
`zine DISK1.adf DISK2.adf ...` (built 2026-12-31): zine hands every PROGRAM ending in `.adf` to the prefix tool (`run`, its own word), which unpacks the set
as the user into `Work/.inst-N/NAME` (N the tool's own process number, NAME as an install would call it), runs `zine -t` on that folder without holding
the install lock, and removes it. What was written is gone, and zine says so. A restart from within the game leaves the folder, and the next start or
install clears it (`stale()`).

### 8.11 Tests
The unpacking on the host against images a small writer in the test makes, hostile ones among them (`..`, a link to its own parent, blocks shared by many
files, a loop). In the emulator: a set of two disks whose first starts a program that reads a file on the second by its volume name and by `DF1:`, lists
it, walks up from it, checks its name, and writes, replaces and deletes a file; then the files are looked at from Zenix. Then the 41
Aminet disks of the trial: the count must not go down.

### 8.12 Built so far (2026-12-31)
Parts (1) to (4). Parts (1), (2) and (3): `user/zine/disks.c` and `dkset.c` (the reader, the set's file), `prefix.c`, `zine.c`, `zvol.c`, `blibs.c`, `bnext.c`,
`diskstart.c`, `dksave.c`. As designed, with these exact choices:
- a disk's name of ZINE's own (`RAM`, `SYS`, `C`, ...) is found by `zv_named`; the lookup on the other disks is `other_disk` in blibs.c. A command's
  name is looked for in the current folder and `C:` before the other disks;
- the set's file says `start disk` when disk 1 has boot code of its own, or no files at all (9.2);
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
- (4), Zenith's window: `display/ztools/amidisk.c`, with `user/zine/dkname.c` (shared with the tool: the game's name out of an image's name, the
  order of names, which images are disks of one game). Beyond 8.9: when the first image is picked, the others of its game in the same folder come along;
  files can be dropped on it. The choice "whole screen or window" waits for (5); `zine set SET start window` is refused until then.

**Real disks (FS-UAE, 2026-12-31):** of twelve of the trial's Aminet disks eleven have files; eight start by their script as they come
(Jump Besi Jump, Italy in Lockdown, L'Abbaye des Morts, beatZombie EP, Xenopew, Nuclear Disaster, Home-Coming, Gioco del 15); Ho-Pac90 as above;
LumberjackPlatform ends with its engine's own error, as in the trial. Dust Digger opens the Workbench. Team Hoi Saga 1 starts itself (9.8).

## 9. The design of step 2: disks that start themselves (2026-12-31, revision 2 after one review; built)

### 9.1 In plain words
Such a disk has a small program in its first two sectors, the boot block. The Amiga's ROM loads it and runs it, and it loads the rest, by sector
numbers and not by files. ZINE does the ROM's part, and gives the program a `trackdisk.device` that reads and writes the disk's image in memory.
Disks that go past `trackdisk.device` to the drive's hardware still do not work (section 2: about two thirds of the popular demos); ZINE cannot see
that beforehand, so it is said at the install, and Ctrl-Amiga-Amiga comes back as for every program. Most games of this kind never end by themselves,
and then what they wrote is lost with the restart (9.7).

### 9.2 Which images are kept
As in 8.2, and: when disk 1 has boot code of its own or no files, **every** disk's image is kept (`files,adf`), since such a program reads disk 2 by
sectors too. The copies are the set's own; the user's ADF files are never written. `start disk` is written whenever disk 1 has boot code of its own,
also with a startup-sequence beside it (a set with a disk without files keeps every image too, 9.9): CyberRace's program looks for what its boot block left behind, and a boot block that wants AmigaDOS says so (9.5).

### 9.3 The images in the volume
A set started from its boot block gets its images into ZINE's volume (a set started by its files gets them only when a disk has no files, 9.9; else its programs find no `trackdisk.device`). They
have no entries; the header has a table (`zv_hdr.img[12]`: place, size, runs), and they lie last in the block, after `save_end`, where the records of what was
saved (8.6) have to stop. `zine` keeps its own copy of the table from before the hand-over, since the program can write over the volume's.
The images come first in the budget (half the free fast RAM), disk 1 before the others. One that does not fit is left on an IDE disk and read in the session
(d29 16.23), and is then write-protected; where that cannot be, disk 1 starts by its files if it has any, else it is refused with a sentence, and a later disk is said
to be missing. The disks' files go in only when they fit beside the images. An image is taken only when it is a regular file the user can read, of 880 KB or 1,760 KB.

### 9.4 trackdisk.device (`user/zine/btrack.c`, public interface: devices/trackdisk.h, the RKRM Devices manual)
There only for such a set and those of 9.9; else `OpenDevice` fails as before. Units 0-3 are disks 1-4 (9.6 for more); a unit without a disk of the set does not
open. Everything is done inside BeginIO, at once. Commands:
- `CMD_READ`, `CMD_WRITE`, `TD_FORMAT` and their `ETD_` forms: length and offset multiples of 512, inside the image, else
  `IOERR_BADLENGTH`, `IOERR_BADADDRESS`; no bytes is no error. The buffer must be even and the program's to write (chip RAM, or fast RAM in its memory plan: `zb_mine`), else
  `IOERR_BADADDRESS`, said once. After a read the
  caches are flushed: what was read is often code. An `ETD_` command with `iotd_Count` below the change count is `TDERR_DiskChanged`; `iotd_SecLabel` gets 16
  zeros a sector. A write marks the image as changed; to a disk left on the IDE drive it is `TDERR_WriteProt`;
- `TD_MOTOR` answers the old state, on at the start as the ROM leaves it; `TD_CHANGENUM`, `TD_CHANGESTATE`, `TD_PROTSTATUS`, `TD_GETDRIVETYPE`, `TD_GETNUMTRACKS`,
  `TD_GETGEOMETRY` as the image is (11 or 22 sectors, 2 heads, 80 cylinders); `TD_ADDCHANGEINT`'s request stays in an exec list (old programs take it off with
  `Remove`) until `TD_REMCHANGEINT`, `AbortIO` or `CloseDevice`; `TD_REMOVE` sets the old one interrupt, 0 clears it; `CMD_RESET`, `CMD_UPDATE`, `CMD_CLEAR`, `CMD_STOP`,
  `CMD_START`, `CMD_FLUSH`, `TD_SEEK` succeed;
- `TD_RAWREAD`, `TD_RAWWRITE`, `TD_EJECT` and all else: `IOERR_NOCMD`.

### 9.5 Starting (`diskstart -b`)
`zine -t SET` with `start disk` runs `diskstart -b`, as the ROM's strap does: `trackdisk.device` unit 0 opened with an `IOExtTD` and a port, 1024 bytes of
chip RAM from the top (loaders use fixed places low down), sectors 0 and 1 read, `DOS` and the sum checked, the caches flushed, then a call to byte 12 with the request in
A1 and ExecBase in A6. D0 not 0 is said and ends the session (20). With D0 0, A0 is what comes next: `dos.library`'s `rt_Init` (or 0) is AmigaDOS, and the script of
8.4 is run if the disk has one; any other address is the disk's own next part and is called, and may go on with AmigaDOS in its turn (Electric Lifeforms).
`FindResident("dos.library")` answers a RomTag of ZINE's for such a set, and `FindResident("intuition.library")` one with the Workbench screen's name after it: boot blocks
that hide the first Shell window search the ROM for that name from there on, without an end.

Real boot blocks asked for more than the rules promise (*verified* with the disks named; now so in every ZINE program):
- `SuperState`, `UserState`, `DoIO`, `SendIO` and `WaitIO` keep A1 (MiniDemo sends one request again and again without loading it);
- `AddIntServer` switches a chain's interrupt on with its first server, and `RemIntServer` the copper's off after the last, as the autodocs say (MiniDemo's copper server);
- while no screen is shown Copper list 1 only goes on with list 2, as AmigaOS's own does: a program that sets `COP2LC` alone is seen (Interference);
- intuition `OpenIntuition` (-30) does nothing (Rewardision).

### 9.6 Changing disks
Every disk of a set with up to four disks is in a drive of its own, and many programs look there. For one that wants the next disk in DF0:, ZINE changes the disk
itself, only while the program waits. That is: it has read from the disk in DF0:, and then for three seconds, five times at least, it only asks for the drive's state or
count, or reads one place again and again. Then DF0: is empty for half a second (count +1, the interrupts caused) and the next disk is in (count +1, caused again); after the
last, disk 1. One change for each wait: the new disk has to be read before the next can come. It never happens after a write to the disk in DF0:, when the program has opened another drive,
or once a hand has changed a disk: **Amiga+F1 to F10** put disk 1 to 10 into DF0:, with Shift disk 11 to 20.
A disk put in stays also in its own drive. The time is the frame counter's; a program that never calls the device while it waits gets nothing changed
(the keys are for that, while ZINE's keyboard handler lives).
This is a guess about programs we have not seen: a real multi-disk game decides whether it stays.

### 9.7 What is written
A changed image (`zv_hdr.dirty`, a bit a disk) goes back into the set's own `NUMBER.adf` with 8.6's care: size checked, written beside it, renamed. Only after a normal
end, `Exit`, a program's own restart or a stop by hand (d29 16.38), as in 8.6; Ctrl-Amiga-Amiga keeps nothing. The volume's files of the same disk are not made new from it, nor the image from files
written: a disk that starts itself uses one of the two.

### 9.8 Tests
The host: images in the volume (`zine-core-test`: order, limits, a damaged table), images written back (`adf-host-test`). The emulator (`zine-disks-test`): a set of three
disks whose boot block (`tools/tests/zine/zboot.S`, `zboot.c`) loads its second part from
sectors, tries each command and each refusal, waits for the disk change by asking, by interrupt and by reading, compares sectors of DF0: and DF1:, writes one, and gives a next
part; the written sector is then looked at from Zenix. Boot code of its own that gives AmigaDOS as its next part goes on with the script.

**Real disks (FS-UAE, 2026-12-31):** of the trial's 42 disks with boot code of their own 12 run: FASTER, FASTER AGA, c0man, CyberRace, Rogue Declan, MiniDemo, Rewardision, TEK CrapBox 21,
Interference, Antitrax's and Dragons' Megademos, Electric Lifeforms. Rubbur loads all and crashes as its music starts (its low memory writes meet
ExecBase, d29 16.23; not looked into further). Nearly all the others drive the floppy hardware (Team Hoi Saga 1, Karmelia 4, and most of the
popular demos): for those the count can only grow with step 4.

**A correction to section 2's "from memory" column:** the disk itself was also in DF1: there, and a loader that looks through the drives by hardware found it (Rink a Dink, HAM
Eager). The number for popular OCS demos is too high by those.

### 9.9 A program from a file, the other disks by sectors (2026-12-31)
Some games have a first disk with files and a startup-sequence, and data disks without a filesystem. When any disk of a set has no files, every
disk's image is kept, and a program of the set gets `trackdisk.device` also when it was started from its file. The set still starts by its script:
- its files are counted first, then the images, those of the disks without files before the others;
- a disk whose files are there is write protected by sectors: its files are what is kept. The others are written and kept as in 9.7;
- the disk change of 9.6 starts from a disk 1 that counts as read. A refused write is no write;
- `FindResident`'s two answers (9.5) are for a start from the boot block only.

A set installed before this has no image of disk 1: its DF0: is empty for such a program until it is added again. Not in a window: a guest has no `trackdisk.device`.

**A real one (FS-UAE):** Nippon Safes, Inc. (Dynabyte 1992, freeware, five disks, from ScummVM's page). Before, it asked for disk 2 for ever. Now it finds its
disks through the device, then loads by the drive's hardware and gives up (code 10): from floppies it needs step 4. Its own installer (inside its program) makes a file of each
data disk and an empty file HARDDISK, and reads the disks by hardware too. With those files made by hand it starts under `zine -t`, to its choice of language.
So a game's own installation can be what runs where its floppies cannot; an installer that copies through AmigaDOS or the device has not been tried yet.

### 9.10 Left out of step 2
Raw reads (MFM), the drive's hardware (step 4), and DMS images.
