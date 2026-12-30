# D138: running disk images (ADF), games and demos alike

**Status: a plan and a trial (2026-12-30). Nothing here is built, and nothing is until the partner has read it and said
yes.**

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
