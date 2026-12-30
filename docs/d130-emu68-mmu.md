# D130: memory protection on the PiStorm, with a private Emu68 that has enough of an MMU

Revision 1, 2026-12-24. **Approved 2026-12-24 (section 8), built and reviewed 2026-12-25 (`kernel/mmu.c`).** The partner asked for it on 2026-12-24 (a private
Emu68 for their own PiStorm A1200, for Zenix's memory protection). Written from reading D41, D60, `kernel/mmu.c` and
Emu68's source (upstream 61a61f7); nothing in it has been run. Number: D128 and D129 are in use on other branches.

## 1. What the partner gets, in plain words

Today the PiStorm A1200 runs Zenix without memory protection, because Emu68 has no MMU. With this, a program there
that touches memory that is not its own is stopped, as on a 68030, 68040 or 68060 (D60). It needs a special Emu68
file on the SD card. With an ordinary Emu68, Zenix runs as it does today.

## 2. Limits

- **Nothing in Zenix may depend on it** (CLAUDE.md, target hardware). Zenix sees a 68040 whose MMU passes the probe.
- **It is not a complete 68040 MMU**: no restart of a faulted instruction, no used/modified bits, no `PTEST`. Linux,
  NetBSD, MuForce and VMM would not work on it.
- **Private**: Emu68's AGENTS.md says pull requests for 68040 MMU emulation, "or parts of it, will not be merged".
- **Known risk: a private bit in someone else's register.** The unlock is bit 16 of Emu68's `JITCTRL2`, unused upstream
  (61a61f7, 2026-11-10). Zenix sets it on every Emu68 for the length of the probe and clears it afterwards. Should
  upstream give that bit a meaning, an ordinary Emu68 would get it set and cleared at each start. Look at the register's
  bits (`include/M68k.h`, `docs/internals/ControlRegisters.md`) with every new Emu68 release; the bit is named in two
  places only, `E68_OPEN` in `kernel/mmu.c` and `JC2B_MMU` in the private Emu68.
- **DMA is not checked** (D60 6.3). The Pi's network and USB controllers can reach all memory, so their drivers
  stay trusted.

## 3. What Zenix asks of the MMU, and what that means for Emu68

| Zenix (read) | Emu68 (proposed) |
|---|---|
| A user fault kills the process (`exc_c`, main.c); its frame is never returned from | No instruction restart, no write-backs. Registers may be half updated at the fault: only the crash report sees it |
| The fault line reads the format 7 frame: address +0x14, SSW +0x0C (RW 0x100, TM) | A 60-byte format 7 frame with those fields right and the rest zero |
| One tree per process: `URP` and `PFLUSHAN` at a switch (D60 4) | A shadow table for the user view, emptied at a switch, or one kept per root (section 5) |
| Identity mapped, except bounce pages: a server sees a copy page at the client's address (D60 5.3) | The shadow entry takes the descriptor's physical address. It is data only: translated code is keyed by 68k address, and no program runs from a bounce page |
| Window and page changes: `PFLUSH (An)` with `DFC` 1; otherwise `PFLUSHA`, `PFLUSHAN` | All three empty shadow entries. A single page can be done exactly |
| U and M preset, W for read only, G for shared code, 4 KB pages | U, M and G can be ignored. W gives a read-only entry. The ARM page is 4 KB too |
| The kernel runs through the windows, supervisor only (D41 4) | Supervisor accesses keep today's full table. Difference from a 68040: a stray kernel access is not caught through `SRP` |
| The probe reads two pages with `MOVES` as user data, and its fault is caught and returned from | `MOVES` with a user function code goes through a software walk, with an exact PC |

## 4. The Emu68 side

1. **Registers.** `TC`'s E bit is kept. `TC`, `URP`, `SRP`, `ITT0/1`, `DTT0/1` and the flushes take effect, in the
   translator and in the interpreter.
2. **Two views of the 68k's half of the address space (`TTBR0`).** The full one is today's table. The user one starts
   empty, is used only in user mode with E set, and has its own ASID. A user access that a transparent window
   matches (its S field) is allowed as in the full view.
3. **Filling the user view.** An ARM abort there walks the 68k tree. A valid page of ordinary RAM gets an ARM entry
   and the ARM instruction runs again, unseen by the 68k. A valid page of chip RAM or registers gets no entry: the
   handler makes the bus access as today, at the translated address. An invalid page, or a write to a W page, is a
   68k fault.
4. **Changing views.** At every change of the S bit: exceptions, interrupts, `RTE`, and `MOVE`, `ANDI`, `ORI`, `EORI`
   to `SR`. A missed place is a hole or a crash, so each is listed from the source and tested.
5. **Leaving a translated block at a fault.** The 68k's data and address registers and `SR` are in fixed ARM
   registers. The handler drops the block, resets the ARM stack to the main loop's, clears the exclusive monitor,
   builds the frame and goes to vector 2. To check in the source first: that no block keeps a newer A7 or S bit
   anywhere else at a memory access.
6. **The PC in the frame.** The translator writes the PC late, so it can be some instructions behind. The kernel's
   crash line, `zdb` and the shared-code check use it, so stage 4 makes it exact: the faulting block is translated
   again, recording which ARM instruction belongs to which 68k instruction. That costs nothing while no fault happens.
7. **Emu68's own handlers** (chip RAM, misaligned and exclusive accesses, the C helpers for FPU operands) must check
   the user's view too, never reach memory through the full one for a user.
8. **Instruction fetches.** The translator reads code through the full view and checks the page in the tree when it
   translates for user mode. **Hole:** a block already translated for one program is found by its address, so a jump
   from another program into it is not stopped at the jump. Its data accesses are still the jumper's own. The fix, if
   wanted, is a check of the page at the block lookup in user mode, whose cost has to be measured.

## 5. Speed

Not known; to be measured on the PiStorm, protection on and off, same Emu68 build. The costs to expect: a view change
at each system call and interrupt, and an abort for each page first touched after a switch between programs. If the
second one shows, the last few roots keep their shadow tables, each with an ASID, and `URP` picks one. `PFLUSHAN` after
every `URP` write stands in the way of that, since it cannot be told from a flush that matters without a rule for it.
These figures say nothing about a real 68k (CLAUDE.md).

## 6. The Zenix side

More than removing one line:

1. `mmu_setup` stops at `HW_DT` ("Emu68"). It would go on to the probe instead. An ordinary Emu68 is expected to fail
   it (E reads back 0, reads are untranslated): to be tested, since that is the partner's machine today.
2. `cache_setup` leaves the data cache off under Emu68 (its own), so `cache_dmode` is off, the descriptors need no push
   and the pages are write-through cachable. The shadow table must use Emu68's own memory type for each page and
   ignore the `CM` bits.
3. `mmu_setup` refuses a board above 16 MB outside the fast RAM's block. Where the Pi's devices and the A1200's fast
   RAM fall in that test under Emu68 has to be read from a real boot log.
   (2026-12-27: Emu68's own ROM boards, manufacturer 0x6D73, are left out of the test, `cache_block`: on a Pi 3 they lie
   outside the block and turned protection off; nothing in Zenix uses them.)
4. **`genet` and `usbd` have never run under protection.** They are processes; the claims and DMA memory they already
   use (`DRV_CLAIM`, `DRV_DMAMEM`, D60 6.2) give their pages in general, so perhaps nothing has to change: run them and
   fix what faults. The SD card (`emmc.c`) and the graphics card part (`card.c`) are in the kernel, which the user view
   does not restrict. (Corrected 2026-12-24: revision 1 counted those two in and called this the larger part.)

## 7. The build, in stages

| Stage | What | Shown by |
|---|---|---|
| 0 | Unmodified Emu68 built here boots the A1200: AmigaOS, NVMe, network, USB, the C790 picture, Zenix | The partner's A1200, as today |
| 1 | Registers, the software walk, `MOVES`, the flushes; translation has no other effect | Small 68k programs in Emu68's `virt` target under QEMU, if that target runs (not tried) |
| 2 | The user view, the fill, the view changes, vector 2 | The same, then the probe passing on the A1200 |
| 3 | Zenix's side: the probe under Emu68, `genet` and `usbd` | `tools/mmu-test.sh`'s cases on the A1200; network, USB and the desktop with protection on |
| 4 | The exact PC; the speed measured; section 4 item 8's check decided | `bench mmu`, `zdb` on a crash |

FS-UAE and Amiberry cannot run Emu68, so stages 0, 2 and 3 need the partner's A1200. The way back is always the working
kernel file, still on the card, and one line in `config.txt`. Behaviour is compared with D60's tests in the emulators.

### 7.1 As built (2026-12-24, the Emu68 side)

- Stage 0 done: the unmodified build runs AmigaOS on the partner's A1200 (RTG, NVMe, network). Zenix not tried on it yet.
- Stages 1 and 2 are built and pass 126 checks in QEMU, with the exact PC (planned for stage 4) and the code page
  check at every user block (section 4 item 8's hole closed). Not run on the A1200.
- **Zenix must unlock it**: set bit 16 of `JITCTRL2` (`MOVEC` 0x1E0, read-modify-write), only when `HW_DT` says Emu68,
  before the probe. Without it `TC`'s E bit reads back 0, so AmigaOS never meets a half MMU.
- `TC`, `URP`, the windows' and every `PFLUSH*` empty more than asked (global pages too).
- The MMU build runs AmigaOS and Zenix 0.2.151 on the partner's A1200 with the MMU locked, as before (2026-12-24).
- **Zenix's side, first part** (`kernel/mmu.c`, on fixkern's db9d7b8b): under `HW_DT` `mmu_setup` goes on to the probe.
  `mmu_regs_load` writes Emu68's `JITCTRL2` from the image's `e68`: opened with `on`, locked with `off` (a failed
  probe, ZINE's session, a reset), so AmigaOS never finds it open. Section 6 item 3 turned out not to be a refusal: the
  fast RAM's block is 0 to 2 GB there. The Pi's devices lie above every window, which matters on a real 68040 only:
  Emu68 does not hold supervisor accesses back. Within the size budgets as they were.
- The register routines and the probe, taken from `kernel/mmu.c` and run in Emu68 under QEMU: 3 (passed) with the MMU,
  0 with an Emu68 that has none, which is then left as it was.
- Emulator: `mmu-test` 040 and 060, `zine-guest-test`, `mmu-suite 040` pass (2026-12-25; 060 and 030 running).

### 7.2 On the partner's A1200 (2026-12-25, PiStorm32-lite, CM4, Emu68 3591abc; the kernel with main 4584840f)

Started from AmigaOS with `zenixboot KERNEL=FILE`, `MMU=OFF` first, then on. With protection on: the boot line "memory
protection on: 68040"; `genet` (DHCP, 8 MB both ways identical), `usbd` (its controller's self-test; no device was
plugged in), `zfsd`, `displayd-zenith` with the login screen, `wasabid`, all confined and with no fault of their own.
Neither driver needed a change. Eleven deliberate accesses (another process, the kernel, 0, the chips, GENET's and the SD
card's registers, free memory, the Zorro III board, own shared code) each ended their program with the right line; the
victim's pattern stayed intact, no memory was lost. Not tried: a login and the desktop, sound, a USB device, ZINE.

Speed, off and on (`bench`; PiStorm figures, they say nothing about a real 68k):

| | off | on |
|---|---|---|
| computing (cpu loop) | 644 us | 645 us |
| message round trip | 4 us | 12 us |
| `stat` through the file server | 52 us | 335 us |
| 50 small files made | 16 ms | 97 ms |
| `/bin/sh` read, cached | 4,999 KB/s | 4,447 KB/s |
| network to the Amiga (one run each) | 18.5 MB/s | 5.8 MB/s |

The likely cause (section 5, not measured apart): every switch between programs empties the shadow table, and each page
touched after it costs an ARM abort. Next step: keep the shadow tables of the last few roots.

**A trap for test kernels:** a kernel built without `ZVNUM` carries 2026103000, older than the card's base, and `zup`
then puts the previous version of the root back at boot. Build with `ZVNUM=` the installed release's number.

### 7.3 Where the time goes, and what helps (2026-12-25)

The partner: "make it as fast (if possible) as no MMU. We do not want a slow 030/MMU to come to a crawl."

**In Emu68** (counted ARM instructions, QEMU `-icount`; MMU off, first version, now): a call into another code page and
back 126, 219, 126; a system call 198, 304, 215; a switch of trees with a short run 491, 1,921, 949; computing and loads
the same in all three. The first guess (section 7.2: the shadow table lost at each switch) was wrong: keeping it gained
8% on the A1200. What cost most was code that jumps between pages (a program and libz). To be measured on the A1200.

**In Zenix, on any CPU** (FS-UAE 68030, `bench mmu`, off -> on): nothing on computing (but see the ATC below); `stat`
x1.13, `ls -laR /` x1.13, `read4k` x1.37, a server call x1.66. The price is per request: the record, the copies, the
windows, two switches. It has not grown since November (4a786cf7 to db2dd54b measured on the 040; only pipes without
protection became much faster).

**So: fewer requests.** `cat` and `cp` moved 1 KB a request (`md5sum` too, `tar` 512 bytes). With 16 KB of their own
memory (`zbigbuf`, libz.h; whole pages, lent as they are, no copy page), 68030, `/bin/tcc` (387 KB):

| | old, off | old, on | new, off | new, on |
|---|---|---|---|---|
| `cat` to /dev/null | 0.60 s | 1.15 s | 0.35 s | 0.46 s |
| pipe (`cat` into a reader) | 294 KB/s | 180 KB/s | 466 KB/s | 390 KB/s |
| `cp` into /tmp | 11.0 s | 14.9 s | 10.0 s | 12.6 s |

`tar` (12.9 -> 17.6 s) and `md5sum` (3.9 -> 4.3 s) are as they were: the same change is to be made there, and in every
program that moves whole files.

**Not in any figure here: a real 68030's address cache** (22 entries, 88 KB with 4 KB pages; about 35-45 clocks a
search, MC68030UM 11.7). With protection off `TT0` covers everything and nothing is searched. Ways to spare it,
*proposed*, none measured (no emulator charges it, no 68030 is among the test machines):
1. `TT1` is free on the 030. Set to match every user *instruction* fetch (function code 2), code would never take an
   entry and the 22 would be the data's. What it gives up: a program could run, and by PC-relative addressing read,
   memory that is not its own. It still could not write any. A decision for the partner.
2. 8 KB pages (`MMU_PAGE8`): twice the reach, more memory lost to rounding.

### 7.4 The A1200 again, Emu68 8f6c251 (2026-12-25)

The same kernel and measurements as 7.2, one run each, the 11 stray accesses stopped again.

| | off | on, first version | on, now |
|---|---|---|---|
| `stat` | 52 us | 310 us | 83 us |
| `ls -laR /` | 3.3 s | 6.8 s | 3.9 s |
| 50 small files made | 16 ms | 97 ms | 24 ms |
| `read4k` | 10.6 us | 51 us | 23 us |
| a server call | 4.3 us | 12.1 us | 9.1 us |
| pipe | 4,372 KB/s | 2,654 KB/s | 3,133 KB/s |
| big file read | 7,008 KB/s | 6,203 KB/s | 6,544 KB/s |
| network to / from the Amiga | 18.6 / 29.3 MB/s | 5.8 / 10.3 MB/s | 11.4 / 21.2 MB/s |

What is left is mostly the price per request of section 7.3, and the switch of trees.

### 7.5 The desktop under protection (2026-12-25, the A1200, Emu68 8f6c251)

The partner's own session: windows, Files, the monitor, the player, the external renderer; no crash. Then, driven over
the network in their session: zenith-web drawing a page itself with JavaScript (aminet.net, 120,000 blocks of memory),
zenith-term, an NFS place read and written (`nfscd` confined), an AmigaOS program as a guest (`zine -g`) and with the
whole machine: "memory protection paused for ZINE", 2 s, "back on, the kernel checked"; afterwards four stray accesses
were stopped as before, so Emu68's MMU is locked and opened again with the register image. No program was stopped but
those meant to be. Not tried: a USB device.

### 7.6 The suites before the merge (2026-12-25, main 3e0f356d merged in)

`mmu-test` all 10 models; `mmu-suite` on the 030, 040 and 060, 8 of 9 tests on each; `zine-guest-test` 11 of 12 parts.
The two that fail are main's: `mounttest` expects 16 ordinary ports where there are 28 now, `zine-guest-test a` found
that new windows were not told they are active (fixed on focusfix).

- **Emu68 z33 refuses the kernel too** (2026-12-30): from z33 supervisor accesses are translated as a real 68040 does it,
  where z21 let every one through. The kernel stopped at its start on the partner's A1200 (vector 2 in `rnd_init`, the
  Pi's RNG200 at 0xF2104000): no window covered the Pi's hardware. `DTT1` covers every address under Emu68 now (D41
  section 4). A release before this one needs z21, or `MMU=OFF` (from the code, not tried).

## 8. Approval

- 2026-12-24: the feature approved ("Yes", to "Do you approve this as a new Zenix feature, and when should it be done?").
- 2026-12-25: **on in the partner's normal Zenix**, after their desktop test on the A1200 with protection on ("I can't
  find any crash or things behaving differently"): "Sure, let's have it on. It could be a great way to test it and find
  bugs." As proposed to them: after the bigger file blocks (branch speed-files), all tests once more, then as an ordinary
  release with "Zenix (previous)" to go back to; the left mouse button at the start or `MMU=OFF` turns it off.

It takes the partner's own Emu68 on the card (8f6c251 or later: 7.4). Any other Emu68 stays unprotected, as before.
