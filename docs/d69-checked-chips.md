# D69: the checked blitter and Copper (D60 stage 7)

Revision 2, 2026-12-07: revision 1 after its two independent design reviews, every finding folded in or answered
(section 16); built on branch `d60st7` (section 15). It changes the kernel's display hand-over, a frozen call's meaning
and the display server's drawing. The partner's words: "the memory
protection should be like real full memory protection, like you expect from a modern operating system" (2026-11-17),
"Full memory protection, yes" (2026-12-06, decisions.md "Five approvals", item 5: D60 stage 7). This note closes the
limit D60 left after 1.0 (d60 sections 6.3, 14 stage 7, 20.1 "What is still trusted"): the display server holds the
custom chips, so through the blitter and the Copper it reaches all chip RAM. Sources: the Amiga Hardware Reference
Manual 3rd edition (the knowledge base's `manuals/`: the Copper's instructions and its danger bit, pp. 23-27 and
appendix C's ECS `COPCON`; "do not read write-only registers", appendix A), D60, D41, D55, D65, D67, D68 and Zenix's
own code (named by file). No other system's code was read.

## 1. In plain words

- On a machine with an MMU and protection on, **no process programs the blitter or the Copper itself any more**, the
  display server included. It hands the kernel each blit as a small record, and the kernel checks that every byte the
  blit will read or write lies in the server's own chip RAM before it starts it. Its Copper lists live in memory the
  kernel owns and the server cannot write; it changes them through the kernel, which checks every instruction: only
  the display's own registers, every bitplane and sprite pointer into the server's chip RAM (or a screen it was lent),
  never the blitter, the DMA and interrupt switches, Paula, the disk or the beam's timing, and no jump to a list the
  kernel has not checked.
- So a broken or hostile display server can no longer write a byte of the kernel's, another program's or the floppy's
  chip RAM, nor stop the machine's interrupts, nor make the blitter or Copper do it for it. It is confined like every
  other process (D60 section 3.1), and with it the last trusted process of D60 goes.
- **What it costs**: on machines without an MMU (the stock A1200, the PiStorm), the display server drives the chips
  itself as before; the kernel keeps 1.9 KB more resident (free memory on the stock A1200 1,356 -> 1,354 KB) and displayd's file is 4.4 KB bigger (both
  paths in one program); the new kernel code lies in the memory protection span, given back at boot. On MMU machines
  CPU time per blit and per Copper change: in the emulators a window's raise costs 8-42% more and a move 44-142%, and
  a screen whose Copper list changes every frame (zintro) runs at about a fifth of its frame rate (section 15: FS-UAE
  runs these CPUs without caches at the A1200's pace; the Apollo 1260 must judge it against D60's +10%).
- **What stays honestly unprotected** (section 10): the Copper can still make *chip RAM visible on the screen* in a few
  roundabout ways (a pointer it does not reload each frame runs on through memory), never readable or writable by any
  process; ZINE's take-over (it suspends all protection on purpose, as before); bus-master cards.

## 2. The hole today

`CON_GRAB` (kernel/gcon.c) maps the custom chips' page (0xDFF000) into the display server's tree (D60 stage 3) and checks
its Copper list once, at the grab, for its end. From then on the server (display/server/draw.c, displayd.c, screen.c):

- writes `BLTCONx`, the four pointers, the modulos and `BLTSIZE` itself: **the blitter writes any chip RAM** it is
  pointed at: the kernel's console planes and Copper list, the floppy's track buffer, the kernel log's area, the sound
  server's buffers, a client's screen, any process's chip RAM, the memory manager's block headers (which the kernel
  only bounds-checks, d60 21.1);
- rewrites its Copper lists in its own chip RAM at any time (the jump words, colours, pointers). A Copper list can write
  every register from $080 up without the danger bit (`DMACON`, `INTENA`, `INTREQ`, Paula's and the bitplanes' and
  sprites' pointers, `COP1LC`/`COP2LC`), and **on ECS and AGA, by the AHRM's appendix C, also the blitter's registers
  ($040-$07E) with the danger bit clear** ("if this bit is clear, the Copper can access the address range from $DFF03E
  through $DFF07E"; the knowledge base's AGA note reads the AGA register list the other way, so this note trusts
  neither: a Copper word the kernel has not checked is a blit the kernel has not checked);
- reads `DMACONR` (the blitter's busy bit) and `VPOSR`/`VHPOSR` (the beam) itself.

Mapping the page read only would not help: the chips are "read-only or write-only", and reading a write-only register
"may trash the register and crash the system" (AHRM appendix A): a read of `BLTSIZE`'s address could start a blit.

## 3. The choice: three ways weighed

**(a) A kernel blit call and a kernel-checked Copper.** The server describes each blit in a record; the kernel checks
the record's whole reach and writes the registers. The Copper lists live in kernel-owned chip RAM, changed only by a
call that checks each instruction. *Speed*: one system call per blit (a batch of up to 8), its checks a few dozen
instructions; the Copper's changes rare (a flip, a palette, a window drag's step). *Size*: about 6 KB of kernel code
(measured, 15), nearly all of it in the protection span (D45 13), so a machine without an MMU carries little of it
after the boot. *Simplicity*:
one place checks everything; the server keeps its drawing logic and only changes how it hands the work over.

**(b) A tiny trusted blit and Copper server** (a user process that keeps the chips' page and serves blit and Copper
requests from displayd). It moves the trust, it does not remove it: the small server can still reach all chip RAM, so
"no process is trusted" (D60 3.1) would still be false; and each blit costs a message round trip (two switches, D60
section 9: 4-10 times a system call). Rejected.

**(c) The MMU maps the chips' page read only and the kernel emulates trapped writes.** Binary compatible, but reads
are not harmless (section 2), every register write becomes an access fault (a blit is 10-12 writes: 10-12 faults,
each a bus error frame, decoding the instruction and finishing it by hand on three CPUs whose fault frames differ;
the 060's access errors need the instruction emulated), and the Copper lists in the server's memory would still have
to be write-protected and every write to them trapped too. Slow and the most code of the three. Rejected.

**Chosen: (a).** It is the way Linux's DRM closed the same hole for X (the kernel validates the command streams of a
GPU that can DMA), and the way D60 stage 4 already closed Paula (`DRV_AUDIO`).

## 4. The blitter: `CON_BLIT`

`SYS_console` op `CON_BLIT` (15) on the grab's descriptor (op word `CON_BLIT | (fd + 1) << 8`), a2 an array of
`struct ublit`, a3 their count (0 to `UBLIT_MAX` 8) `| CONB_WAIT` (0x100: return when every record has ended; a count
of 0 with it: only wait, the server's `blit_idle`). Other bits of a3: -EINVAL (kept for growth).

```c
struct ublit {               /* 40 bytes, fixed (frozen, kernel/chipsproto.h) */
    u16 con0, con1;          /* BLTCON0, BLTCON1 */
    u16 afwm, alwm;          /* BLTAFWM, BLTALWM */
    u32 apt, bpt, cpt, dpt;  /* the channels' pointers (a channel off in con0: not read) */
    s16 amod, bmod, cmod, dmod;
    u16 adat, bdat, cdat;    /* BLTxDAT */
    u16 size;                /* BLTSIZE: height << 6 | width (0 = 1024 lines, 0 = 64 words) */
};
```

- **Checked whole before any is queued** (as `DRV_AUDIO`): the batch is copied into the kernel first. `con1`'s `LINE`
  bit (line mode) is refused (-EINVAL: the server draws no lines, and line mode uses the pointers and modulos as slope
  terms); so is an odd pointer or modulo, and a record of more than `UBLIT_AREA` (32,768) words, width times lines, so
  that even a blitter the display starves of bus cycles ends a record well within the kernel's 500 ms (review A 2: a
  timeout must never be followed by writing the blitter's registers over a running blit). For each channel that `con0`
  turns on (USEA bit 11, USEB 10, USEC 9, USED 8): with `W` words a line, `H` lines, the modulo `M`, the line's step
  `S = 2W + M`, ascending line r covers `[P + rS, P + rS + 2W)`, descending (`con1` bit 1, `P` the last word)
  `[P - rS - 2W + 2, P - rS + 2)`: the ends of the first and the last line bound everything the channel touches (the
  lines are an arithmetic run; fill mode and the shifts move no address). That span, computed in 32 bits with every
  overflow refused, must lie in **one** block of the caller's own memory (`user_ok_rd` for A, B and C, `user_ok_wr`
  for D: its block or one memalloc region, never two neighbours, whose header lies between) and in chip RAM
  (`chip_ok`). A taken shared region, a window, the Copper arenas, a held screen's planes are not the caller's own
  memory and are refused (-EFAULT): the server blits only into its own bitmaps. The block of the last check is kept
  (its process, its index, its bounds) and a span inside it, the block unchanged, passes without the search.
- **A queue, run by the blitter's interrupt**: the checked records go into a queue of 32 in the grab's kernel state;
  if the blitter is free the first starts at once (interrupts masked from the busy test to `BLTSIZE`), and each
  blit's end (`INTREQ` BLIT, level 3, enabled only during a checked grab; main.c's `irq3_c`) starts the next: a few
  register writes in the interrupt, as the vertical blank writes the pointer's two control words (gcon.c). So the call
  returns at once, the server's CPU work overlaps its blits and the blitter runs them back to back. With the queue
  full, or with `CONB_WAIT`, the caller waits: for 2 ms it looks at the blitter every ~30 us (timed by the CIA: a CPU
  reading the chips without a pause would take the blitter's bus cycles), then sleeps until the interrupt moves the
  queue (kwork wakes it) or a tick passes; a free blitter with records left is started by hand (an interrupt masked
  or lost). 500 ms without progress: "the blitter did not finish" (said once), -ETIMEDOUT; a killed caller: -EINTR.
- **Memory that changes hands under a queued blit**: the kernel keeps one span covering every queued and running
  record (`cbl_lo`, `cbl_hi`, `cbl_on`). `mem.c`'s `free_blk` and `mem_set_owner` call `cblit_freed(lo, hi)` when
  `cbl_on` is set (one resident byte test, as `aud_valid` is for Paula): a block that overlaps it waits until the
  queue has run to its end, starting the records by hand when interrupts are masked. `proc_exit` runs the queue to its
  end before it masks interrupts (review A 7), and so does the kernel's own console blit (gfx.c's `blit_wait`), so its
  register writes never meet a queued record.
- **Who**: the grab's own process, in a checked grab (5.1); -EBADF otherwise. Allowed whether or not the console is
  shown: the kernel serialises the server's blits with its own, which ends D38's reason for a forced switch's CPU
  drawing in a checked grab.
- Without protection: -EOPNOTSUPP (the server writes the chips itself, section 8).

## 5. The Copper: lists the kernel owns

### 5.1 The checked grab

A `CON_GRAB` with `cop` 0 (refused with -EFAULT until now: a growth) is a **checked grab**, only with protection on
and not `MMU=D41` (-EINVAL otherwise). The kernel then:

- allocates the **stubs**: a small kernel block of chip RAM in one 64 KB unit, with two stub lists (the long and the
  short field of an interlaced screen) and a blank list. Each stub is
  `WAIT line X; MOVE COP2LCH, hi(entry); MOVE COP2LCL, lo(entry); MOVE COPJMP2`, where `entry` is the server's first
  list for that field (at first the blank list: `MOVE BPLCON0, $0200` and the end);
- shows stub 0 (`gfx_hand`: with protection on the Copper is stopped, `COPEN` off and a dummy read so a MOVE under way
  lands, while the kernel's own interlace list and `COP1LC` are rewritten, then strobed onto the stub and started:
  review A 1, the kernel's two-halved writes of `COP1LC` never mixed with a list's);
- maps **no** chips' page into the server's tree;
- writes `COPCON` 0 (the danger bit clear; the rules below hold either way) and enables the blitter's interrupt.

The server asks for its list memory in **arenas** (5.2), fills them (5.3), and names its entries (`COPA_ENTRY`).

### 5.2 Arenas

`CON_COPPER` (16) on the grab's descriptor, a2 the request, a3 its argument:

| Request | Argument | Answer |
|---|---|---|
| `COPA_INFO` 0 | `struct ucopinfo *` (16 bytes: size, stub0, stub1, line X) | 0 |
| `COPA_NEW` 1 | bytes (1 .. 64 KB) | the arena's address, or -ENOMEM, -EBUSY (`NARENA` 6 held) |
| `COPA_FREE` 2 | an arena's address | 0, -EBUSY (a stub or a jump pair in another arena still names it), -EINVAL |
| `COPA_WRITE` 3 | `struct ucopw *` | 0, or -EINVAL / -EFAULT (nothing written), -ETIMEDOUT, -EINTR |
| `COPA_ENTRY` 4 | `struct ucopent *` (entry0, entry1) | 0, -EINVAL |
| `COPA_BEAM` 5 | - | `(VPOSR & 0x7FFF) << 16 | VHPOSR`, read consistently (never negative) |

An arena is kernel memory: chip RAM in whole pages (`MEM_USER` with a kernel owner `GCON_OWNER`, so page aligned and in
nobody's tree), filled with the Copper's end (`WAIT $FFFF,$FFFE`) when made; its last 8 bytes stay that end for good
(a list that runs off its arena's end stops there). **The server cannot write it** (it is not in its tree: a write
ends it with the protection line) and never reads it (it keeps a shadow). Arenas go with the grab. `NARENA` 6: the
desktop's lists and one for each of D55's four screens; all of a grab's arenas together at most 256 KB.

`struct ucopw` (4 + 12 n bytes): `n` (1 to `UCOPW_MAX` 8), then `n` disjoint segments `{ dst, src, words }`: `words`
16-bit words from the caller's own memory at `src` to the arena address `dst` (even, inside one arena, never its last
8 bytes), written **in the caller's order** (a flip after its build: review B 5). At most 8,192 words a call. `src`
must be the caller's own memory (no shared region another process could rewrite meanwhile) and must not overlap the
grab's sprite, whose control words the vertical blank writes (review A 4); the kernel waits for the caller's queued
blits to end first; so the words it checks are the words it writes, although it reads them twice.

### 5.3 The rules: what an arena may hold

The arena is read as instructions of two words at offsets 0, 4, 8... from its start. An instruction is valid if:

- **`WAIT`** (first word bit 0 set, second bit 0 clear): always. **`SKIP`** (both set): never (a skip could step over
  the first half of a pair below).
- **`MOVE`** (first word bit 0 clear, bits 15-9 clear: the register is bits 8-1; a word like $8096 is `DMACON` to the
  chip) to one of:
  - the display's own registers: `DIWSTRT`, `DIWSTOP`, `DDFSTRT`, `DDFSTOP` ($08E-$094); `BPLCON0` ($100) without
    `ERSY` (bit 1: the beam stopped), `LPEN` (bit 3: the beam's position latched, the window below never seen: review
    A 5) and `UHRES` (bit 7: pointers of its own the kernel never checks); `BPLCON1`-`BPLCON3`, `BPL1MOD`, `BPL2MOD`,
    `BPLCON4` ($102-$10C); `BPLxDAT` ($110-$11E); the sprites' `POS`, `CTL`, `DATA`, `DATB` ($140-$17E); the colours
    ($180-$1BE); `DIWHIGH` ($1E4); `FMODE` ($1FC); `NOOP` ($1FE);
  - `COPJMP1` ($088): it jumps where `COP1LC` says, always a stub;
  - `COPJMP2` ($08A) only right after a jump pair (review B 4: `COP2LC` is whole anyway; this is defence in depth);
  - `COP1LCH` ($080) with the stubs' high word, `COP1LCL` ($082) with stub 0's or stub 1's low word: the server's
    lists choose the next field's stub (the interlace scheme D38 uses), never anything else, whatever halves combine;
  - **a jump pair**: `COP2LCH` ($084) at an offset that is a multiple of 8 and `COP2LCL` ($086) right after it, their
    address in one of the grab's arenas, at a multiple of 8 from its start (never the stubs' block). A lone half is
    invalid;
  - **a pointer pair**: a bitplane's or sprite's high pointer word (`BPLxPTH` $0E0-$0FC, `SPRxPTH` $120-$13C, by 4)
    and its low word right after it (any offset), the address in the caller's chip RAM: its own memory (`user_ok_rd`
    and `chip_ok`) or a region it holds for a screen (`CON_HOLD`). A lone half is invalid.
- Everything else is refused (-EINVAL, the first one named in the log): the blitter's registers, `DMACON`, `INTENA`,
  `INTREQ`, `ADKCON`, Paula, the disk, the serial port, `CLXCON`, the beam's timing (`BEAMCON0`, `HTOTAL`...),
  `COPINS`.

Why these suffice for every byte's integrity (no memory written by DMA the server did not own): the Copper writes
registers, never memory; a blit needs a blitter register, which no valid instruction names; and the Copper only runs
instructions in checked memory, because:

- every frame starts at `COP1LC`, which is always a stub (the kernel sets it with the Copper stopped; a list can only
  name a stub; both stubs share their high word, so any mix of halves is a stub), and so does every `COPJMP1` (the
  kernel's strobe or a list's);
- the stub sets both halves of `COP2LC` before its jump, so nothing of an earlier frame's `COP2LC` survives;
- inside a frame `COP2LC` changes only by a whole jump pair: the Copper reaches a pair's second half only through its
  first (jump targets are multiples of 8, pairs start at multiples of 8, no `SKIP`), and a frame's restart, or the
  kernel's strobe, lands in a stub, which writes both halves again before any jump;
- every pair is always wholly old or wholly new when the Copper may run it (5.4), the old and new pairs taken as a
  union (an instruction that is a pair's first half before or after the change is written with its second);
- an arena is freed only when no stub and no jump pair names it, and only after the Copper has been sent to a stub
  (5.5); the grab's end stops the Copper before `COP1LC` is changed and the arenas freed.

A pointer pair's rule catches a pointer simply set to another's memory; it does not bound what the display reads
(section 10).

### 5.4 Writing while the Copper runs: the stubs' window

**At once** when every changed instruction of a `COPA_WRITE` changes in one word only and keeps its kind: an
instruction valid alone before and after (a colour, a modulo, a scroll, `BPLCON0`'s value, a WAIT's place, the next
field's stub), a pointer half's value, or a jump half's value while its other half stays. Each change is one 16-bit
write, so every state between is checked for integrity: a jump pair is never half new; a pointer pair may be half new
for a frame, which only moves what the screen shows (section 10's class). This keeps D55's colours every frame
(`SS_COLOURS`), a screen's flip (`SS_PLANES`) and a drag's step (the same list shape, new places and pointers) off the
window; measured necessary (13): through the window they took most of a second a frame in FS-UAE. Every other `COPA_WRITE`, and every
`COPA_ENTRY` and `COPA_FREE`, is applied **in the window**: from line 1 to line X of a frame, before
the picture, the kernel makes the Copper wait in a stub. It sleeps until a frame's start (as `CON_VBLANK` does), checks
with interrupts masked that the beam is between line 1 and X - 2, strobes `COPJMP1` (the Copper jumps to `COP1LC`,
always a stub, whose `WAIT` holds it until line X, whatever the hardware's own restart did; the AHRM says both "the
start" and "the end" of the vertical blank), and writes group by group: at most 8 instructions with interrupts masked,
a pair (old or new) always in one group, reading the beam before each (and the time since the strobe: a group never
starts past line X - 1 of that frame). A call longer than one window goes on in the next frames; every group is whole
when the Copper may see it, so a frame between two groups sees only checked states (the picture may show a mix for a
frame; displayd builds its new lists in a buffer not shown). The server's lists run from line X anyway, so the strobe
cuts nothing of theirs (displayd's interlace choice of the next field's stub is made at its frame's last line).

- **X = 14** (review B 9: sprite DMA reads its first control words at the vertical blank's end, which is short on
  NTSC): 0.8 ms of window a frame. The server's lists have from line 14 to the display window's first line (`DIW_V`,
  0x2C) for what must happen before the picture: 30 lines. D55's check (screen.c, `VBLINE * (DIW_V - X - 2)`) counts
  with them.
- **A busy machine** (review A 6): the woken caller may come after line X - 2. After two frames missed in a row the kernel stops
  the Copper instead (`COPEN` off, a dummy read so a MOVE under way lands), writes the group, and starts it again at its
  stub (a strobe, `COPEN` on, a strobe: an instruction run between them finds `COP2LC` rewritten by the stub before
  any jump through it); that frame shows the lists from their start mid-frame, once. So the call always progresses.
- **A grab not on show** runs the kernel's list, never the server's, and so does a chipset that shows no server list
  (a graphics card's desktop, D65: the chipset not up): the words are written at once, no strobe (review B 8: a strobe
  would restart the text console's list; a strobe for a list nobody sees is wasted).
- Writing a word costs a few us; a desktop flip or a drag step (tens of instructions) fits one window; a D55 screen's
  list of 4,000 moves takes some frames to build.

### 5.5 Freeing, the grab's end, a panic

- `COPA_FREE`: refused while a stub's entry or a jump pair in another arena names it (a scan of the grab's arenas, a
  rare call); then the Copper is sent to a stub (5.4) and the arena freed.
- The grab's end (`end_grab`, also with interrupts off in `proc_exit`): `gfx_hand(0)`'s `reclaim` stops the Copper,
  points `COP1LC` at the kernel's list, strobes and starts it; the kernel's lists never strobe `COPJMP2`; the queue of
  blits runs to its end; then the arenas and the stubs are freed and the blitter's interrupt is disabled. A switch
  away (`let_go`) runs the kernel's list the same way and keeps the arenas; the return shows stub 0 again.
- A panic (`gfx_reclaim`) as today.

## 6. The display server

With full protection (`prot_full`, libz) displayd asks for the checked grab, and falls back to the old one when the
kernel refuses it (review B 11: the new displayd started on the old kernel before an update's restart); without
protection everything stays as it is (the same source, the direct writes; section 8).

- **Blits** (draw.c): `blit_rect`, `blit_copy` and `blit_block1` fill a `struct ublit`; `blit_go` writes the registers
  (no protection) or queues it, 8 a call, cut into pieces of at most `UBLIT_AREA` words. `blit_idle`, which every
  drawing by the CPU and every wait for the beam calls first, sends the queue with `CONB_WAIT`, and makes no call when
  nothing is out. `dpy_beam` reads `COPA_BEAM`.
- **Bitmaps**: with a checked grab every planar bitmap has 8 bytes of displayd's own memory before and after it (the
  window drag's playfield 1 points 8 bytes before the screen, review B 2; a shifted copy reads one word past a line's
  end, past the last plane's last line too: found by the kernel's check).
- **Copper lists**: in arenas: the desktop's fixed lists, the changing part's four lists and D55's trampolines in one
  arena (2 KB asked); each D55 screen's lists in one of their own. displayd writes a **shadow** of each arena (`SH`), and
  `cw_flush` hands what changed (`cdirty` ranges, in the order written; a range joins the one before it when it starts
  at or after it, within 64 words, so a pointer pair's halves go
  together) to `COPA_WRITE` where a change must take effect (a flip, a palette, a build's end). Without protection `SH`
  is the list itself and `cw_flush` nothing.
- **Pads**: a jump pair must start at a multiple of 8: the fixed lists put a `NOOP` move before `COP2LCH` when needed,
  the trampolines are 8 words, and every list starts at a multiple of 8. The screens' bodies have no jump pairs, so
  D55's per-line budget is unchanged.
- **`COP1LC`**: the lists' `COP1LC` moves name stub 0 or stub 1 (`COPA_INFO`) instead of `copl[0]`/`copl[1]`, whose
  addresses become the stubs' entries (`COPA_ENTRY`).
- A screen given back first turns its trampolines into ends, so its arena may be freed.

## 7. Old display servers, `MMU=STRICT`, `MMU=D41`

An update's first boot may meet the previous release's displayd (D15: the kernel is never older than the programs, and
the root half may have failed). An **old grab** (`cop` not 0) with protection on:

- with `MMU=D41`: as today (the server is a D41 system process; it writes the chips itself);
- with `MMU=STRICT`: refused (-EPERM, said once);
- otherwise allowed as today (the chips' page granted, "an old display server holds the chips: chip RAM unprotected"
  in the log) **only on a boot that brought an update bundle** (the kernel's copy of the bootinfo's `upd_size`, which
  no process can change) **and only until the first checked grab of that boot** (review B 1: root registering any
  program as the display service could otherwise get the chips on any boot). A failed update's old displayd still
  shows its desktop; every other old grab is -EPERM.

## 8. Machines without an MMU

Nothing changes: no checked grab (`cop` 0 is -EINVAL there, displayd never asks), `CON_BLIT` and `CON_COPPER` answer
-EOPNOTSUPP, displayd writes the chips itself exactly as today. The kernel code of sections 4-5 lies in the protection
span (`.zhwmmu`, through `mmu_ops`), given back at the boot. Resident: the checked grab's tests and the old-grab rule
in gcon.c, `cblit_freed`, `chips_wake` and their tests in mem.c, gfx.c, proc.c and main.c's level-3 interrupt, section
11's two items (measured in section 15). displayd: one flag test a blit and a word.

## 9. Speed

The cost is CPU time per blit record and per Copper change, never the blits themselves: a system call per 8 records
(or at `blit_idle`), a check of each record's channels (a few dozen instructions with the last block kept), the queue
run by the interrupt. Copper changes wait for the next frame's window, as displayd's flips already waited for the
frame (`dyn_settle`). Measured in section 15; the budget is D60 9.4's (+10% for a redraw and a window drag), and as
for D60 the emulators give ratios and the Apollo 1260 the truth.

## 10. What stays outside, honestly (for limits.md)

1. **The screen can show any chip RAM; the pointer rule catches accidents only** (review A 8). The display's DMA only
   reads, and no process can read back what the screen shows (no register page, so no collision bits; the blitter is
   checked; nothing in the chips turns the picture into memory). But a server that wants to can make the picture show
   memory that is not its: a pointer the lists do not reload in a frame runs on through memory, a modulo of up to
   ±32 KB a line moves it, a jump to a multiple of 8 can land on a pointer pair's low half, a frame's restart can fall
   between a pair's halves, `FMODE` widens the fetch, and a pointer checked when written keeps showing a block that is
   freed later (the server's own, or a screen's region given back). Closing that would need the kernel to follow
   every list through a frame. Bounded: on an MMU machine with fast RAM only chip buffers live in chip RAM (D60 6.3).
2. **ZINE's take-over** (D29, D60 7.3) is not covered and is not meant to be: root at the Amiga's own console gives an
   AmigaOS program the whole machine, the chips, the MMU and all memory, with translation off. It stays an explicit,
   logged mode ("memory protection paused for ZINE", "back on, the kernel checked"): ZINE refuses while a display
   server holds a console; Zenix's chip RAM is copied away and back (D29 4.1); every used block, the kernel image and
   the records are summed before and checked after (D29 4.4, D60 7.3), the debugger's loaded part (D68) and now a
   graphics card's driver too (section 11); damage ends the session with a reset. That finds accidents, not intent.
3. **Bus masters**: a Zorro or PC Card bus master reaches all memory; none is in use on an MMU machine.
4. **Time, not memory**: the display server can use up the blitter's and the Copper's time (a busy screen, a Copper
   that hammers moves), as any process can use up CPU time; a starved record still ends within `UBLIT_AREA`'s bound.
5. **`CON_HOLD`** (D55) holds any process's chip region the display service names, without that process's consent
   (review B 10): the screen may show it (item 1) and its owner's `memfree` is -EBUSY until the hold ends. A display
   server that is not the service cannot hold anything; the rule stays D55's.
6. A word of the arena is checked as it is written; the kernel relies on chip RAM being uncached on the 040/060 (the
   kernel's transparent translation, D41) and on each arena word being written with one 16-bit write.

## 11. Two related gaps

**(a) A graphics card's driver in ZINE's check** (D68 section 13): D65's card drivers are kernel code in a kernel block,
outside the kernel's own sum. As D68 did for the debugger's part: `card.c` sums the driver's code and constants after
relocation (`card_part_bad`, resident: `zine_bad` calls it), and `zine_bad` (mmu.c) compares it. The length comes
from the driver file: `tools/mkcarddrv.py` writes the end of `.text` and `.rodata` (from the driver's ELF) into the ZEXE
header's unused `+28` (its `stage0` field, which no card driver has) before the CRC; the kernel sums
`[image, image + that)` when it is not 0 and not past the image (an older driver file with 0: not summed, as before).

**(b) usbd's bounce buffer after its end** (D67 sections 4 and 11a): diskd copies sectors into and out of usbd's DMA
memory (the Pi: no MMU). It checks that usbd lives just before each copy, but a usbd that ends in between would leave
the copy in freed memory (another process's, once reused). The kernel change D67 asked for: `SYS_drv` op `DRV_HOLD`
(11), the disk server only (the `priv` process): a1 the DMA memory's address (the claim of the `usb` service), a2 1
hold or 0 let go. While held, the claim's end hands the block to the holder (`mem_set_owner`) instead of the driver,
so it stays allocated; diskd holds the buffer when `UR_ADD` names it, lets go of an older one when `UR_ADD` names
another (a restarted usbd), and lets go when the stick goes (`UR_DEL`) or usbd's post fails; the kernel frees a handed
block then, or at diskd's end with its memory. One hold at a time (one stick). A kernel without it (-EINVAL) leaves
diskd as before. With an MMU the handed block is in nobody's tree (usbd runs only on the Pi).

## 12. Interfaces (claims.md, frozen-interfaces.md)

- `SYS_console` op 15 `CON_BLIT` (the grab's descriptor; `struct ublit` 40 bytes fixed, `UBLIT_MAX` 8, `CONB_WAIT`
  0x100, `UBLIT_AREA` 32,768; other bits of a3 -EINVAL; -EOPNOTSUPP without protection, -EBADF not a checked grab's
  descriptor, -EINVAL line mode, an odd pointer or modulo, too big; -EFAULT a span outside the caller's chip RAM,
  -ETIMEDOUT, -EINTR).
- op 16 `CON_COPPER` (the grab's descriptor; requests `COPA_INFO` 0 .. `COPA_BEAM` 5; `struct ucopinfo` 16 bytes,
  `struct ucopw` 4 + 12 n, `UCOPW_MAX` 8 segments, `UCOPW_WORDS` 8,192 words a call, `struct ucopent` 8 bytes;
  `NARENA` 6, `COPA_MAXBYTES` 64 KB).
- `CON_GRAB`: `cop` 0 is a checked grab (with full protection; -EINVAL without, where it was -EFAULT). With protection
  on, an old grab is -EPERM but on a boot that brought an update, before its first checked grab, and under `MMU=D41`:
  a change of a frozen call's meaning, accepted under the partner's "Full memory protection, yes" as D60's `CON_GRAB`
  narrowing was.
- `SYS_drv` op 11 `DRV_HOLD` (the disk server; a1 the address, a2 1 or 0; -EPERM, -ENOENT, -EBUSY).
- The card driver file's ZEXE `+28`: the length of its code and constants (0: unknown), a growth of D65's file format.
- Internal: the stubs, the arenas' owner `GCON_OWNER`, the line X, the window, the queue (32), `cbl_*`, `CHIPS_*`.

## 13. Tests

- **mmu-test** (every model with protection; `+strict`, `+d41`): `msgpingd -dpy`, registered as the service `display`
  (svctest reg), takes a checked grab of console 1 and tries, each answer printed and checked: blits with D in the
  kernel's chip RAM, past its own block's end, in its fast RAM, descending below its block, A from the kernel's chip
  RAM (-EFAULT), in line mode and of more than `UBLIT_AREA` words (-EINVAL); a fill of its own chip buffer (done, the
  bytes read back); Copper writes of a pointer pair at the kernel's chip RAM, a jump pair out of the arenas, a lone
  pointer half, a jump pair at an offset not a multiple of 8, `COP1LC` at an arena, `DMACON`, `INTENA`, `BLTSIZE`,
  `BLTCON0`, `BLTAPT`, `AUD0LCH`, `BEAMCON0`, `BPLCON0` with `ERSY`, a `SKIP`, a MOVE with bits 15-9 set, a write into
  the arena's last 8 bytes (all -EINVAL); a valid list (a colour, its own plane, a jump in its arena, `COPJMP2`; done)
  and its entries; an arena freed while a stub names it (-EBUSY) and after the stubs moved (0); then an old grab
  (-EPERM: no update this boot); last a CPU write to `COLOR00` (ended with the protection line). `msgpingd -dpyarena`:
  a CPU write into its arena ends it with the protection line.
- **dpy-mmu-test** (new, `tools/dpy-mmu-test.sh`): dpy-test, zdesk-test, drag-test (a window dragged by the Copper's
  playfield 2, the beam-timed shows), screen-test (D55's screens) and intro-test (a screen's colours every frame) on
  the matrix A1200 with a 68040 and protection (`DPY_CONF`, a setting those scripts grew), displayd in the checked
  grab: the same pixels, protection on, nothing refused. Two checks rest on the 68020's pace and are said there, not
  failed (`timed`): drag-test's mid-drag screenshots pixel for pixel (the pointer's place against a window that lags
  it) and intro-test's count of the module's channels at a fixed time (the module advances with zintro's frames); the
  same scripts on main pass both on the same machine, so this is the checked path's cost in the emulator (15). Its first run found two things the checks were right to
  refuse: the drag's playfield-1 pointer 8 bytes before the screen and a shifted copy reading one word past a bitmap
  (both fixed by displayd's pads, 6), and a list shorter than the one before it leaving a lone half (fixed: the rest of
  the buffer ends); and that a screen's colours changed every frame, each change going through the window in calls of
  scattered segments, ran zintro at a frame every 16 (fixed: neighbours within 64 words joined, and such changes
  written at once, 5.4).
- **Without an MMU**: gcon-test, dpy-test, zdesk-test, mouse-test, card-test, rtg-test, screenprefs-test as before.
- **disk-host-test**: diskd holds the bounce buffer while the stick is there and lets go when it goes (`DRV_HOLD`, the
  host's stub of the kernel).
- The regression list: mmu-test, dpy-test, zdesk-test, gcon-test, con-test, mouse-test, card-test, rtg-test,
  screenprefs-test, the ZINE tests, zdb-test, usb-test, exfat-test, mounttest, cmds2-test, zup-host-test, zpkg-test.
- **Not tested**: the card driver's sum after a ZINE session (read from the code: no ZINE test runs with a card
  driver loaded), `DRV_HOLD`'s hand-over at a real usbd's end (the Pi), the window's fallback (a missed window; read),
  any real CPU.

## 14. Packaging

No file moves between packages: the kernel, `displayd` (package `desktop`), `diskd` (built into the kernel), `msgpingd`
(zenix-tests), the card drivers (`/lib/card`, base) change in place; `zpkg -Syu` and one restart apply it (D22
amendment 3). The old-grab rule (7) covers a first boot whose root half failed.

## 15. As built (2026-12-07, branch d60st7)

**Files.** `kernel/chips.c` (new: the checks, the blit queue, the arenas, stubs, rules and window; all but
`cblit_freed`, `chips_wake` and a few bytes of BSS in the protection span), `kernel/chipsproto.h` (new, the frozen
structs), `kernel/gcon.c` (the checked grab, `CON_BLIT`/`CON_COPPER` dispatch, the old grab through `CHIPS_POLICY`),
`kernel/gfx.c` (the Copper stopped while `COP1LC` changes; the kernel's blits wait for the queue), `kernel/main.c`
(the blitter's interrupt on level 3), `kernel/mem.c`, `kernel/proc.c` (the hooks), `kernel/term.c`, `kernel/mmu.c`/
`mmu.h` (`mmu_ops->chips`, `card_part_bad` in `zine_bad`), `kernel/card.c` and `tools/mkcarddrv.py` (11a),
`kernel/drv.c`, `kernel/netproto.h`, `user/diskd.c` (11b), `display/server/{draw,displayd,screen,win}.c` and `dpyd.h`
(6), `user/msgpingd.c` (`-dpy`, `-dpyarena`), `user/usys.h` (`sys_conblit`, `sys_concopper`); tests
`tools/mmu-test.sh`, `tools/dpy-mmu-test.sh` (new) with `DPY_CONF` in dpy-, zdesk-, drag-, screen-, intro- and
screenprefs-test, `tools/disk-host-test.sh` and `tools/host/diskd-host.c`.

**Where the code differs from sections 2-12:** nothing left; the reviews' changes are in the sections above. Kept in
mind for later: the check costs CPU time per record (below); a record naming registered bitmaps by number instead of
addresses would make the check a few compares, an interface change left for the 1260's verdict.

**Size.** kernel.bin 235,552 -> 244,100 bytes (+8,548): `chips` 6,949 bytes of code (in the span, given back at the boot
without an MMU, but `cblit_freed` and `chips_wake`), `gcon` 5,042 -> 5,342, `drv` +211 (`DRV_HOLD`), `card` +55, `mem`
+67, `main` +63, `gfx` +63, the built-in diskd +172, the rest a few bytes; the mount tests' RAM disk 645 -> 639 KB (the
floppy keeps 1,728 bytes, the 800 kept; the RAM floppy 704). Resident on a machine without an MMU: 1,872 bytes of kernel (measured after the boot's give-backs: gcon's checked-grab tests, the hooks, `DRV_HOLD`, the card's sum, the built-in diskd). displayd 93,664 -> 99,028 bytes on
disk (text +4.4 KB, bss +0.5 KB: both paths in one file; it runs only with the desktop); msgpingd +4.1 KB (tests);
diskd +208 bytes. **Free memory on the stock A1200** (FS-UAE, 2 MB chip RAM, no fast RAM, one login, `free`): 1,356 KB before, 1,354 KB after.

**Speed** (`dpytest time A 40`: a window raised and moved 40 times each, the mean round trip; emulator figures, ratios
only: neither emulator charges the 040/060's caches, and FS-UAE runs the matrix CPUs at the A1200's own cycle-exact
pace, so CPU time per blit weighs far more there than on a real 25-50 MHz 030/040/060):

| Machine | before (main; protection on, displayd holding the chips) | after (the checked grab) |
|---|---|---|
| FS-UAE 68020, no MMU (direct path both) | raise 50.8 ms, move 42.1 ms | 51.5 ms (+1.5%), 42.0 ms (+0%) |
| FS-UAE 68030 | 48.7, 42.8 | 69.1 (+42%), 103.8 (+142%) |
| FS-UAE 68040 / 68060 | 29.4, 25.2 | 38.0 (+29%), 54.4 (+116%) |
| Amiberry 68030 | 25.5, 18.2 | 30.6 (+20%), 34.5 (+90%) |
| Amiberry 68040 / 68060 | 24.4, 14.6 | 26.3 (+8%), 21.0 (+44%) |

(These figures are of the build before the code review's changes and the Copper speed work below; the blit path did
not change after them.) **Copper-heavy programs**: zintro (D55, 167 colours and a screen flip every frame) on FS-UAE's
040 draws 50 frames a second on main (its two requests to the server 5.8 ms a frame) and about 11 with the checked grab
(67 ms a frame: some 8 ms in the kernel for each change of the lists, the rest the server's shadows and calls), after the
work this section's last paragraph names; the window drag follows the pointer a few frames late. Both are emulator
figures on a CPU FS-UAE runs without caches at the A1200's pace; dpy-mmu-test reports the two checks that rest on the
68020's pace (13) instead of failing them. The same build with protection off (`MMU=OFF`, the direct path) on FS-UAE's 040: 29.1 and 25.7 ms, so the cost is the
checked path's, not protection's. Where it goes (FS-UAE 040, measured with counters): a window's raise or move is about
97 blit records; the kernel's check of a record (copy, three channels) costs about 76 us there, the system calls (one
per 8 records) and the queue the rest; the blitter's work is unchanged. Tried and dropped (no measurable change):
polling the blitter less often, skipping unchanged blitter registers, waking waiters only when someone sleeps, 16
records a call. **Against D60 9.4's +10% for the desktop this misses in both emulators** (move most); as for D60, the
emulators charge CPU time the real 1260 will not, and the real 68060 must judge it before 1.0 is declared for the
desktop. Copper speed work, measured on zintro in dpy-mmu-test: writes that change one word of an instruction and keep
its kind go at once (5.4: colours, places, pointers, jump targets; through the window a frame took most of a second);
only changed instructions and their neighbours are checked, an instruction valid alone needing no neighbour; displayd
writes a screen's colours and pointers into its shadow and sends one range a list. Tried and dropped: a kernel mirror of
each arena in fast RAM (to avoid reading chip RAM; it broke zintro's run and was taken out unfinished).

**Reviews and tests**: section 16 (design), the code review below; the tests as section 13 lists, results:
all of section 13's list passed in a full `tools/check.sh` run of them (mmu-test on every model with protection,
dpy-mmu-test's five, zdb, mouse, gcon, dpy, zdesk, rtg, screenprefs, con, mounttest, bootmem, disk-host, usb, exfat,
zine-emu, zine, cmds2, zup-host, zpkg, card-host, kmod-host) but card-test's part 3 (a 68030 with a card and
protection), which failed in about half of the runs under check.sh (passing when run alone) and never on main (6 of
6). All but one of the failures are FS-UAE's Gayle IDE hang (`ide: no answer ... status d0`, BSY for good; Knowledge
`amiga/fs-uae-speed-settings.md` has it on non-cycle-exact models), and in two of the runs it came right after the boot's network
probe, before the display server started: no D69 code had run (no grab, so the queue and the window were never used,
the hooks return at `cbl_on`). The other one: `/tmp`'s directory read back damaged from the disk (ext2) after the display server started on the card. Why this build's runs hit it and main's did not is not known (timing: the disk image's
layout, the kernel's size); it stays open: most likely the emulator's IDE, but a write into a disk buffer is not ruled out.

## 16. Reviews

Two independent reviews of revision 1 (2026-12-07), each a fresh read of the note against D60, the AHRM and the code
(revision 1 was written while a first draft of the code already stood in the tree; both reviewers read it too).

**Review A** (the custom chips and the 68k mechanics). The argument (no `SKIP`, jump pairs at multiples of 8, `COP1LC`
only ever a stub, the Copper writes registers, never memory) holds; it breaks in four places:
1. *Must*: the kernel wrote `COP1LC` in two halves (gfx.c's `reclaim`, `gfx_hand`) while a server's list may write its
   halves too, so a mix could point the Copper at memory a colluding process owns, or keep running freed arenas: the
   Copper is stopped (`COPEN` off and a dummy read) while the kernel changes `COP1LC` and its interlace list, then
   strobed and started (5.1, 5.5).
2. *Must*: a timeout followed by register writes or a free (a starved blitter's live pointers redirected): every
   record is at most `UBLIT_AREA` words, so even a starved blitter ends far within 500 ms; the queue runs to its end
   before memory changes hands and before `proc_exit` masks interrupts (4).
3. *Must*: blitter register sequences not atomic: interrupts masked from the busy test to `BLTSIZE`; no blit starts in
   an interrupt but the queue's own, which the kernel's console waits for (4).
4. *Must*: the words checked were read again when written, and the vertical blank writes the sprite's control words:
   `src` must be the caller's own memory, never near the sprite, and the caller's blits end first (5.2).
5. *Should*: `LPEN` latches the beam (the window never seen): refused, and `UHRES` with it (5.3).
6. *Should*: the window opened from process context misses under load: after two frames the Copper is stopped
   instead (5.4).
7. *Should*: the free hook waiting with interrupts masked: `proc_exit` drains first (4).
8. *Should*: 10.1 overstated: rewritten ("the screen can show any chip RAM; the pointer rule catches accidents only").
9-13. Notes taken: chip RAM's cache mode and 16-bit writes said (10.6); the register list confirmed; the blitter's span
   arithmetic confirmed; `CONB_WAIT` in the text. Not taken: clamping `chip_ok` to the Agnus's address width (the
   bootinfo's chip regions already lie inside it).

**Review B** (the interfaces, the security model, size and speed, the tests).
1. *Must*: "old grabs until the first checked one" let root register any program as the display service on a boot
   without a desktop and get the chips: old grabs only on a boot that brought an update (7).
2. *Must*: the drag's playfield-1 pointer is 8 bytes before the screen's block: 8-byte pads (6; the test found it too).
3. *Must*: the mount tests' floppy: kernel.bin grows about 7.4 KB with the span (15); the RAM disk 645 -> 640 KB.
   Not taken: the debugger's load-on-demand pattern for this code (the span already costs a machine without an MMU
   nothing in RAM; the floppy's few KB were the cheaper answer).
4. *Should*: the "at once" rule was ambiguous: narrowed to second words of instructions valid alone, first words the
   same (no pair touched; 5.4); `COPJMP2` only after a jump pair, as defence (5.3).
5. *Should*: segments sorted by address could show a flip before its build: written in the caller's order (5.2).
6. *Should*: the window's latency and the segment limit: the window kept (a flip waits for the frame anyway); colour
   writes join into one segment when within 64 words, and colour-like changes go at once (5.4; dpy-mmu-test's zintro
   showed the need). Not taken: writing unreachable runs at once (the reachability argument is fragile).
7. *Should*: batching from the start: done (8 a call, and the kernel's queue).
8. *Should*: no strobe while the grab is not shown (5.4).
9. *Should*: the stub line and sprite DMA: X = 14 (5.4).
10. *Should*: `CON_HOLD` without the owner's consent: written as a limit (10.5); D55's rule unchanged.
11. *Should*: displayd falls back to the old grab when the kernel refuses the checked one (6).
12-18. Notes taken: the interfaces checked growth-only (12); `DRV_HOLD`'s re-hold on a new `UR_ADD` written (11b); the
   interrupt invariant stated; 10.1 completed; the resident size measured (15); `dpy-mmu-test` added (the drag and a
   D55 screen with colours every frame among its tests). Not taken: the 030 in dpy-mmu-test by default (`DPY_MMU_CPUS`
   adds it; it doubles the run's time).

**The code review** (one, on the build, 2026-12-07; taken): a write group could still begin late in the window (the
beam was looked at once a chunk of 8, and a chunk's work could pass line X): now the group's words are worked out with
interrupts open and the beam looked at before every group (and the window opened only before line X - 3); after the
1 s drain bound a still-running record could go on writing a freed block: the queue now holds at most 65,536 words
(a drain always fits), and after a drop the running record is waited for; `cblit_freed` polled the chips without a
pause (now ~28 us by the CIA); displayd's dirty ranges could overlap or join across arenas (now a range joins only the one
before it, in the same arena and after it, so the order written is the order sent: a flip never goes before its build;
an overlap sends what is pending first); displayd kept stale arenas after a failed start (`cop_reset`); the empty line
`scr_zero` held the probe's end words (cleared); a refused `COPA_FREE` lost displayd's shadow (kept); `ARENA_ALL` 256
-> 288 KB (four screens of the largest lists and the desktop's); kwork asked only when someone sleeps; a signal no
longer ends a blit call half queued; `DRV_HOLD` the disk service's alone (`svc_pid("disk")`); a card driver's sum
leaves out its headers. Noted, not changed: a disabled channel's pointer written to the blitter (no DMA, harmless);
`qwait`'s registration bit left set (the waiters re-check); the window assumes 15,625 Hz lines (displayd shows only
PAL and NTSC modes).
