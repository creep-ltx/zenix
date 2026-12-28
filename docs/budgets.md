# The size budgets

Every place in the tree where a size is held to a number, with what is measured, the ceiling, the room left and how
the ceiling has moved. Written 2026-12-24 for the audit of that day (SYS-10: "budgets are raised when they are
hit"). The measurements are of one build of that day (m68k-elf-gcc, `make`, the tree at commit e1c6fc4f plus this
branch); they are *measured* unless a line says otherwise. A budget that is changed gets its line in the history
here, in the same commit. The measured figures are a snapshot of that day; the current ceilings are the ones in
`tools/ksize-budget` and the Makefile.

## 1. In plain words

- There are 8 kinds of size limit in the tree (section 2's table). Two are physical (a floppy holds 901,120 bytes): they never move.
  The others are numbers somebody chose, and all but two of those were set "just above what is built" and raised
  each time the code grew past them.
- The kernel's is the one that matters. Its total was raised 58 times in eight weeks, from 165,000 to 254,850
  bytes (+54 %); since the audit of 2026-11-14 the kernel grew from 206,060 to 254,792 bytes (+48,732, +24 %). It
  has 58 bytes of room against its own total and 3 bytes in its tightest part, so every kernel change today starts
  by raising a number. That is a diary, not a limit.
- Most of that growth is not a cost on a small Amiga: about 29 of the 49 KB are memory protection and graphics card code
  that a machine without an MMU or a card gives back at boot (section 3). A stock A1200 keeps about 20 KB more
  kernel than it did on 2026-11-14.
- Two budgets are broken today: `mail` is 92,264 bytes against its 92,160 (104 bytes over), so mail-test's size
  part fails on this build, and the C library's "hello with printf" is 8,468 against 8,450 (18 over), so
  `tools/libc-size.sh` fails. Neither was raised here: that is the partner's call (section 2).
- The proposal (section 5): two numbers for each part. The measured size moves freely and is printed by every
  build; the ceiling is set once with real room and is raised only by the partner.

## 2. Every budget

| What | Checked by | Measured | Ceiling | Room | Set, and raised |
|---|---|---|---|---|---|
| The kernel image `kernel.bin` | `tools/ksize-check.sh` (the `kernel.bin` rule), `TOTAL` in `tools/ksize-budget` | 254,792 | 254,850 | 58 | 165,000 on 2026-10-29; changed 65 times, 58 of them raises (section 4) |
| Each of the kernel's 38 parts (37 in the image and the module `dbgmod`), code + data and BSS | the same, its line in `tools/ksize-budget` | 252,148 together | the lines add up to 254,430 | 3 (mem) to 158 (sock); section 3 | raised with the total, in the commit that grows the part |
| The kernel on the RAM floppy `zenix-ram.adf` (880 KB: bootblock, kernel, a RAM disk of `RAMDISK_K` = 627 KB) | the same (`KERNEL_MAX`, the Makefile) and `tools/mkadf.py` | 254,792 | 258,048, less the 800 bytes kept (`ROOM`) | 2,456 | physical; the RAM disk was cut 22 times, 712 KB to 627 KB, to give the kernel room (the Makefile's comment at `RAMDISK_K`) |
| The C library's size table (`tools/tests/libc-size`): a raw program | `tools/libc-size.sh` | 552 | 600 | 48 | set 2026-10-29, never raised |
| hello without streams (dprintf / oputs) | the same | 2,676 / 2,476 | 2,800 | 124 / 324 | never raised |
| hello with printf | the same | **8,468** | 8,450 | **-18: over** | 6,600 on 2026-10-29; raised 4 times (section 4) |
| a stdio + malloc + qsort tool | the same | 12,092 | 12,100 | 8 | 10,400; raised 4 times |
| the time functions, over hello | the same | 11,872 | 14,300 | 2,428 | never raised |
| floating point, over hello | the same | 13,572 | 16,300 | 2,728 | never raised |
| the UTF-8 functions, over hello | the same | 6,540 | 6,700 | 160 | 5,800; raised once |
| the library's data + BSS per process | the same | 458 | 1,024 | 566 | never raised |
| `mail` (`mail.zx`) | `tools/host/mail-test.sh`, part size | **92,264** | 92,160 ("90 KB") | **-104: over** | set 2026-11-17, never raised |
| `irc` (`irc.zx`) | `tools/host/irc-test.sh`, part size | 57,620 | 61,440 ("60 KB") | 3,820 | set 2026-11-17, never raised |
| `calsync` | `tools/cal-host-test.sh` | 73,460 | 76,800 ("75 KB") | 3,340 | set 2026-12-16 "just above what is built" (72,668 then) |
| `zenith-calendar` | `tools/cal-host-test.sh` | 78,576 | 81,920 ("80 KB") | 3,344 | set 2026-12-16 the same way (77,820 then) |
| Memory held at the peak by 10 recorded programs (the allocator; KB) | `tools/zmalloc-test.sh` | not measured here | ahiru 188, ahiru-lha 206, maki 102, markdown 65, netd-loopback 20, netd-nfs 12, nfscd 65, sh 5, sumi 53, wasabid 20 | set with "about 5 % room" | set 2026-10-30, not raised since |
| The demo floppies (`make demo`: 901,120 bytes DD, 1,802,240 HD) | `tools/mkdemo.py` refuses an image that is over | not built here | physical | | physical; the partner asked to leave the demo floppies alone (2026-11-23) |
| A package list of zpkg (`INDEX_MAX`, 256 KB) | `tools/mkrepo.py` | not measured here | 262,144 | | a protocol limit (zpkg refuses a bigger list), not a growth budget |

Not budgets, though the names suggest it: `tools/usize-test.sh` freezes the *first sizes of structures* the kernel
writes into a program's memory (an interface check); `tools/mmubench-test.sh`'s "budget" is of speed and is
"reported, never failed on".

**What has no ceiling and perhaps should** (the working rule is "nothing may grow `/lib/libzt.1`, the kernel, or
any program that is always in memory"): `/lib/libzt.1` (122,564 bytes; no test holds it), `displayd` and
`displayd-zenith`, `zenith` (the session), `sh`, `netd`, `fsd`, `init`, the browser `zenith-web`. Their sizes are
written into notes when they change, and nothing fails when they grow.

## 3. The kernel, part by part

`KSIZE_TABLE=1 tools/ksize-check.sh BUILD BUILD/kernel.bin 258048` prints this table for any build (since
2026-12-24 every build's line also says the room left and the tightest part). "Then" is the part's ceiling on
2026-11-14 (commit d3b3f5ed, total 206,000; the measured sizes of that day are not kept, the ceilings were as tight
as today's). "Stays" is what a stock A1200 keeps in memory after the boot: the rest is boot-only code (`.zinit`),
the protection span (`.zhwmmu`, given back when no MMU is in use) or the card and CD spans (`.zhwcard`, `.zhwcd`,
given back when the machine has no such hardware), DESIGN D45.

| Part | Now | Ceiling | Room | Then | Grew by | Stays (A1200, no MMU, no card) | What grew |
|---|---|---|---|---|---|---|---|
| mmu | 25,721 | 25,850 | 129 | 5,700 | +20,021 | 1,587 | D60: full memory protection (stages 1-6) |
| chips | 6,901 | 7,000 | 99 | new | +6,901 | 449 | D69: the checked blitter and Copper |
| proc | 16,349 | 16,450 | 101 | 10,650 | +5,699 | 15,587 | D72 (programs bound to the shared library), D105 (the FPU for processes), D57 (ZINE's guests), D115, 64 process slots, D111's process table on the serial port |
| drv | 7,741 | 7,800 | 59 | 3,100 | +4,641 | 4,871 | D60 stage 4 (sound and the plipbox through the kernel), DRV_HOLD, DRV_TESTFB |
| card | 3,969 | 4,000 | 31 | new | +3,969 | 1,135 | D65, D66: graphics card drivers loaded into the kernel |
| embed (fsd, diskd, boot inside the image) | 51,444 | 51,600 | 156 | 49,900 | +1,544 | 43,692 | D46/D67 (USB sticks in diskd), D49 |
| gcon | 5,424 | 5,450 | 26 | 4,250 | +1,174 | 5,424 | D61, D62: the mouse, the video standard |
| term | 15,454 | 15,550 | 96 | 14,500 | +954 | 15,454 | D65, D66: the consoles on a card, bigger cells |
| gfx | 9,907 | 10,000 | 93 | 9,050 | +857 | 8,635 | the same |
| ipc | 4,991 | 5,000 | 9 | 4,150 | +841 | 4,991 | D60's copies |
| mem | 4,897 | 4,900 | 3 | 4,250 | +647 | 3,519 | D115, memory wins of the 2026-11-23 audit |
| random | 4,363 | 4,450 | 87 | 3,800 | +563 | 3,959 | D126: more sources for the pool |
| rtc | 2,083 | 2,150 | 67 | 1,550 | +533 | 713 | D121: local time, daylight saving |
| emmc | 5,329 | 5,350 | 21 | 4,900 | +429 | 2,547 | |
| signal, serial, main, vfs, ide, zine, seg, tty, event, input | 42,798 | 43,300 | 13-99 each | 41,000 | +1,798 | 37,370 | many small ones |
| gfpu | 262 | 300 | 38 | new | +262 | 262 | D57: a guest's FPU state |
| start, floppy, audio, a3000, blk, confont, kbd, svc, sock, cache | 31,748 | 32,330 | 8-158 each | 32,330 | 0 | 26,156 | nothing (their ceilings did not move) |
| syscall | 7,970 | 8,050 | 80 | 10,300 | -2,330 | 7,970 | the system call switch built for size (2026-12-06) |
| dbg | 1,171 | 1,200 | 29 | 4,100 | -2,929 | 1,171 | D68: the debugger's kernel part became the module `/lib/zdb/dbg.kmod` (3,626 bytes, not in the image) |

The image by kind (from `kernel.elf`'s sections): code that stays 123,136; constants that stay 60,964 (43,692 of
them the built-in `fsd` and `diskd`); data 1,090; boot-only 27,856; the CD span 752; the card span 2,880; the
protection span 31,536; BSS (memory, not in the file) 30,656.

The "grew by" column adds up to 45.0 KB; the other 3.7 KB of the 48.7 are the room the ceilings had on 2026-11-14
and library code. What stays on a stock A1200 is 185,492 bytes of the parts' code and data (the image also holds
27,822 boot-only, 31,498 of protection and 3,540 of card and CD code).

**Where the growth went:** protection about 30 KB (mmu +20.0, chips +6.9, 2.9 of drv's: almost all of it given back
at boot without an MMU), cards 4.0 KB (2.8 KB given back without a card), processes 5.7 KB, drivers' requests that
stay 1.8 KB, the built-in servers 1.5 KB, the rest about 7.5 KB in thirty small steps. The two shrinks (system
calls for size, the debugger as a module) gave 5.3 KB back.

## 4. The history of raises

**The kernel's total** (`git log -- tools/ksize-budget`: 88 commits, 65 changes of `TOTAL`; the file's own 246
comment lines hold each raise's reason, part by part):

| When | Total, from -> to | What it was raised for |
|---|---|---|
| 2026-10-29 | new: 165,000 -> 162,000 -> 172,000 | the budget made (audit B2-13); dead code removed (-3,000); D28, UTF-8 in the console (+10,000) |
| 2026-11-04 | 172,000 -> 183,600 | D37 the data cache, pseudo-terminals, D38 the console handed to the display server, the console's ring of rows (13 changes in one day) |
| 2026-11-12 | 183,600 -> 197,400 | D41 memory protection (+6,900), D44 CD-ROMs (+2,400), D45, D46 USB (+3,350) |
| 2026-11-13 and 14 | 197,400 -> 206,000 | D49, D53, ZINE's disk map, D54 the debugger (+4,800), the vertical blank's count |
| 2026-11-17 and 18 | 206,000 -> 206,200 | protection on by default, the full audit's fixes |
| 2026-11-22 to 24 | 206,200 -> 235,200 | D60, full memory protection, in six stages (+29,000 in three days) |
| 2026-11-27 to 12-06 | 235,200 -> 238,500 | D62, D63, D65 native RTG, D66, D67 |
| 2026-12-07 | 238,500 -> 245,400 | D68 the debugger as a module (-2,900), D69 the checked blitter (+8,600), D57 guests (+1,200) |
| 2026-12-14 and 15 | 245,400 -> 247,100 | a loadable keymap, D72 the shared library |
| 2026-12-18 to 24 | 247,100 -> 254,850 | D96 (+200), D105 the FPU (+2,100), D111's process table (+1,300), SLIP, D115, D121 (+700), an IDE fix (+200), 64 process slots (+1,700), DRV_TESTFB (+500), D126 (+850): 11 raises in 7 days |
| 2026-12-26 | 267,350 -> 268,000 -> 272,600 | D133, consoles of 7 x 7 cells, 91 x 36 (+4,408 bytes of kernel.bin after step 1's 700) |
| 2026-12-26 | 272,600 -> 272,900 | D133: a typed character and the cursor drawn at once (+300 bytes, less than half the time a key) |

No request to raise it was ever refused, and no raise names the partner: each is in the commit that needed it
("accepted by the main session" where anybody is named).

**The C library's table** (`tools/libc-size.sh`; hello with printf / the stdio + malloc + qsort tool / UTF-8 over
hello; the other six never moved):

| When | hello with printf | sort tool | UTF-8 | Reason given |
|---|---|---|---|---|
| 2026-10-29 | 6,600 | 10,400 | 5,800 | set at build step 1 of the port |
| 2026-10-30 | 6,600 | 10,400 | 6,700 | D28: setlocale reads the environment |
| 2026-10-30 | 7,600 | 11,400 | | the allocator, one policy for every program |
| 2026-10-30 | 8,100 | 11,700 | | audit B3-11 and the environment fix |
| 2026-11-13 | 8,300 | 11,900 | | fflush(NULL) done right (+200) |
| 2026-12-18 | 8,450 | 12,100 | | the heap past 13 MB for the browser (+124), "honest budgets" |

Measured today: 8,468 and 12,092.

(A further "+80 B" for hello with printf, commit ef500c89 of 2026-12-24, is on another branch and not in this
tree: the audit saw 8,468 against 8,450.)

**mail, irc:** 92,160 and 61,440 since 2026-11-17, never raised; mail has since grown past its number.
**calsync, zenith-calendar:** one commit, 2026-12-16, "the size guards just above what is built".

## 5. What could be given back (for the partner; nothing here is done)

Estimates from the object files of the measured build; "RAM" is on a stock A1200 after the boot, "file" is
`kernel.bin`. None of it was built or tried.

| # | What | Gives back | How, and what it costs |
|---|---|---|---|
| 1 | The built-in `fsd` and `diskd` are kept in the kernel image after their processes have their own copies | about 36 KB of RAM (the 2026-11-14 audit's figure, *read*, its proposal 1, still open) | run them from the image, or give the image's copy back after the start and read `/sbin/fsd` from the disk for a restart (a restart of the root's own server cannot read the disk: that is the hard part) |
| 2 | The network's kernel part (`sock.o` 4,542, what stays of `drv.o` 4,871, 2,146 of BSS) is in every machine, with or without a network | about 9.4 KB of RAM and file, 2.1 KB of BSS | a module loaded when netd starts, the way `dbg.kmod` is (a hash pinned in the kernel). Needs SYS-17 first (netd is started at every boot today, so it would be loaded anyway) |
| 3 | `gcon.o` (5,424): the console handed to a display server | 5.4 KB on a machine that never starts a desktop | a module loaded by the first display server. Little use where the desktop is the point |
| 4 | Disk drivers for hardware the machine does not have: `emmc.o` (the Pi's SD card: 2,547 stay + 621 BSS), `a3000.o` (1,670 stay), `ide.o` on an A3000 (2,521) | 4.2 KB of RAM on an A1200, no change of the file | sections of their own given back at boot, exactly as the card span is today (DESIGN D45): no new mechanism, small work |
| 5 | ZINE's kernel part: `zine.o` 2,007, `gfpu.o` 262 | 2.3 KB of RAM and file | a module loaded by the first `zine` |
| 6 | Debugging aids in the resident kernel: D111's process table on the serial port (about 1.3 KB of `proc.o`: `proc_dump` and its strings) | 1.3 KB | into `dbg.kmod` |
| 7 | The protection span (31,536 bytes) and the card span (2,880) are in every kernel file although only a 68030+ or a card uses them | 0 of RAM (already given back); 34 KB of the file, which is what the RAM floppy's limit counts | two modules read at boot. The protection one must be in memory before the first process starts, and it is the most security-critical code there is: only worth it if the floppy's room is the goal |

Honest sum for a stock A1200: items 2, 4, 5 and 6 are about 17 KB of memory with known mechanisms; item 1 is 36 KB
and needs a design. Against 6 MB that is 0.9 %: worth doing for the rule's sake, not because the machine is short.

## 6. Proposed: two numbers per part

1. **Measured** (moves freely, never fails a build): printed by every build (done for the kernel, 2026-12-24:
   `ksize-check` says the size, the room left and the tightest part; `KSIZE_TABLE=1` prints all parts). The same
   line for the other budgets: each test prints "NAME: measured N, ceiling C, room R".
2. **Ceiling** (fails the build; only the partner raises it): set once, with real room, so that ordinary work does
   not meet it: for the kernel's total the RAM floppy's physical limit less `ROOM` (257,248 today: 2,456 bytes of
   room, or more if the test floppy's RAM disk is cut again); for each part its size today plus 5 %, rounded; for
   the programs the round number already there (mail: decide between 90 KB and what it now is).
3. A raise is a line in this file's history with the date, from, to, the reason and "the partner, DATE", in the
   commit that raises it; `tools/docs-check.sh --staged` can refuse a commit that changes a ceiling line of
   `tools/ksize-budget`, `tools/libc-size.sh` or a test's size check without changing this file (not built: it
   would have stopped the other work of this day; three lines once the partner says yes).
4. Ceilings for what has none: `/lib/libzt.1`, `displayd`, `displayd-zenith`, `zenith`, `sh`, `netd`, `init`.
5. `tools/ksize-budget`'s 246 comment lines are the history of 2026-10-29 to 2026-12-24; with this file they can
   move to `git log` (the partner's call: it is a big cut of a file every kernel change touches).
