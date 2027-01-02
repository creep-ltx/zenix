# D136. A benchmark: `bench`

The partner's wish of 2026-12-29 (docs/decisions.md): a benchmark as SysSpeed, SysInfo and StoneBench are for AmigaOS,
no graphical interface at first, "but we need to have a really good engine running underneath it".

## 1. What it is for

Three questions: how fast is this machine beside a stock A1200; what does Zenix itself cost (a system call, a message, a
program's start); did a change make anything faster or slower. The old `bench` answered the second in part, with one
run a line and no comparison. It grew into this one; there is no second program.

It is not a demonstration (no graphics yet), and it is not a stress test, though it does find a machine that computes
wrongly.

## 2. The engine (`user/bench/engine.c`)

- **A test is one table entry**: a name (`cpu.sort`), what it is, its unit, how many operations one round has, and a
  function that does `n` rounds and returns how many came out wrong.
- **The clock** is the CIA's E-clock (709,379 Hz on PAL, `sys_hrtime`). What reading it costs is measured first and
  taken away. On an NTSC machine the clock is 715,909 Hz: every figure is 0.9 % low there (a program cannot ask yet).
- **As many rounds as a run needs**: the count grows until a run is an eighth of the time asked for (100 ms, `-t`), and
  is then set from that. So one program serves a 14 MHz 68020 and a PiStorm.
- **The best of five runs** (`-n`): an interrupt, another process or a refresh only ever makes a run longer. The spread
  (how much longer the middle run took) is shown when it is over 5 %, or always with `-v`.
- **Every result is checked.** The processor and floating-point tests have one right answer each, made on a PC by the
  same C (`want-cpu.h`, `want-flt.h`). Wrong: "WRONG RESULT", no figure, status 1.
- **Every time is checked too.** The first version said that branches ran 2^32 times too fast: the compiler had seen
  that a round always gives the same answer and did it once. The work is opaque to it now (`WORK`, gcc's `noipa`), and
  when ever more rounds take no more time the line says "WRONG TIME".
- **No floating point in the engine**: thousandths in 64 bits, the geometric mean through a whole-number logarithm.

## 3. The tests

| Group | Tests |
|---|---|
| `cpu` | shifts and adds, multiplications, divisions, unpredictable branches, calls, sieve, heap sort, a matrix, a tree, text, CRC-32, unpacking |
| `fpu` | add, multiply, divide, square root, a matrix, the Mandelbrot set, four bodies' orbits: by the FPU |
| `soft` | the same seven in software: what every ordinary Zenix program's floating point costs |
| `mem` | reading, writing, copying (MOVEM); one load's time in blocks of 128 bytes to 4 MB (the caches show as steps); the same in chip memory |
| `sys` | a system call, malloc, memory from the system, a message to a server and back, pipes, stat, a cached read, a program's start |

- **`fpu` and `soft` are one source** (`flt.c`) built twice. The FPU's object is entered only after `fpu(FPU_ON)` (D105)
  and only whole numbers pass its border, as in `fputorture`: so one `bench` runs on every machine. With the FPU
  rounding to double both must give the same bits, and those of the PC.
- **A load's time** comes from a ring of addresses in a mixed order, 32 bytes apart: each load needs the one before, so
  nothing can be fetched ahead.
- **The clock frequency** comes from a chain of `add.l d0,d0`, each waiting for the last: 2 clocks each on a 68020 and
  68030, 1 on a 68040 and 68060 (the user's manuals' timing tables). Two loops that differ only in the chain's length
  are timed, so the loop itself cancels out. Under Emu68 the figure says what a real one would need for its additions.
- **A buffer larger than the caches** where memory allows: 4 MB with 16 MB free, else 256 KB, else 32 KB. The figures of
  machines with different buffers compare with that in mind; the size is printed.

## 4. Comparing

Each line ends with "x": how many times as fast as a stock A1200, and each group with the geometric mean of its lines
(no single test can carry a group). The built-in figures are in `user/bench/ref.h`, which `tools/bench-ref.py` makes
from `bench -r`. **They come from FS-UAE's cycle-exact A1200 until a real one has been measured**, and the heading says
so. The FPU's lines compare with the A1200's software: that is what an FPU replaces.

`bench -r` writes one line a test, `bench: NAME VALUE UNIT SPREAD`, and `bench -c FILE` compares with such a file: a
machine before and after a change, or two machines.

## 5. The older parts

`bench files` and `bench screen` keep the disk's and the terminal's lines (timed once, as a disk is), `bench dir` (D49)
and `bench mmu` (D60) are unchanged. Plain `bench` runs the five groups, in about a minute on a stock A1200.

**The package.** `bench` was in `zenix-tests`. It is about 64 KB, so it is a package of its own, `bench`, which takes the
program and its page from `zenix-tests` (D22 8.4.4). `zenix-tests` depends on it, so whoever had it keeps it.

## 6. Tests

- `tools/bench-host-test.sh`, on the PC in seconds: the answers made again, the software square root against the PC's,
  and the built 68k program itself in Musashi (`tools/bench-sim.py`, where the Python package machine68k is installed).
- `tools/bench-test.sh`, in FS-UAE: every test timed and none wrong on a stock A1200, a 68020 with a 68881 and a 68030
  with a 68882; the FPU's answers the same as the software's; the options and their refusals.

## 7. Limits, and what could come

- No MOVE16, no graphics, no disk in the groups.
- A window for it in Zenith would show the same table; `bench -r` is what it would read.

## 8. Figures from the A1200 with the PiStorm (Emu68 z46, memory protection on, 2027-01-01)

The same machine as Emu68's full-speed 68040 and posing as a 68060 at 50 MHz. The first column of each pair is release
2027010109, the second 2027010118. They are a PiStorm's figures, not a real accelerator's.

| | 68040, full speed | | 68060, 50 MHz | |
|---|---|---|---|---|
| a system call | 462 ns | 448 ns | 13.7 us | 4.15 us |
| a message to a server and back | 9.61 us | 7.84 us | 197 us | 88 us |
| a byte to `cat` and back | 11.2 us | 10.2 us | 227 us | 98 us |
| `stat`, cached | 67.3 us | 36.6 us | 1.10 ms | 519 us |
| reading a file, cached | 92.1 MB/s | 111 MB/s | 4.03 MB/s | 4.61 MB/s |
| starting a program | 1.84 ms | 1.68 ms | 12.0 ms | 10.8 ms |

- **The filesystem** (`stat`, reading) reads the numbers in its tables whole (D42 6b).
- **The 68060's** kernel memory was marked uncached under Emu68, which its clock charges for (D41 section 4).
- **After a program had used the FPU** the 68060's message took 484 us, and everything measured after `bench`'s FPU group
  with it (`stat` 1.12 ms): each switch wrote the DFP bit, which makes Emu68 throw its translated code away. Found by
  these runs; since the release after, the registers are saved instead (D105 5.7). Measured the same evening, as a
  68060 at 50 MHz, after an FPU program had run:

| | z46, 2027010118 | z48, 2027010118 | z48, 2027010119 |
|---|---|---|---|
| a message to a server and back | 484 us | 146 us | 93 us |
| a byte to `cat` and back | 481 us | 155 us | 105 us |
| `stat`, cached | 1.12 ms | 638 us | 529 us |
| starting a program | | 8.60 ms | 8.19 ms |

  Emu68 z48 made the write of that bit itself cheaper. Before any FPU use a message is 87 us on 2027010118 and 93 us
  on 2027010119.

**As a 68030 with FPU at 50 MHz** (Emu68 z49, 2027010122, memory protection on, 2027-01-02, one start): a system call
25 us, a message to a server and back 0.42-0.51 ms, a byte to `cat` and back 0.53-0.58 ms, `stat` cached 2.6 ms, reading
a file cached 1.87 MB/s, starting a program 24.7 ms. Its data cache is off in Zenix (D37 section 7), so every read goes
to memory. The kernel's figures are all
five to six times the 68060's above (a system call 6, a message and `cat` 5 to 6, `stat` 5), so no one path stands out:
it is read as the CPU's own difference (one instruction at a time, a 256-byte instruction cache), not proven by a
profile. Not done: the 68030's data cache. It is told apart by function code (MC68030UM 6.1), so what the kernel writes
into a program's memory would leave the program's own cached copy old, and it would have to be cleared at each return to
a program; the gain is small (section 7 of D37). Instruction bursts are not modelled by Emu68, so they cannot be measured
there.

## 9. The desktop's answers: `deskbench` (2027-01-02)

The partner's wish of 2026-12-29 left graphics out; on 2027-01-02 it was asked for (docs/decisions.md): how long does the
desktop take to do what a person asks of it, with Zenith on a graphics card and zdesk on the chipset, and what is the
slowest machine it is still pleasant on.

- **It is a person with a stopwatch.** It puts mouse and key events into the console (`CON_INPUT`, root only) and owns a
  window or two. A thing is over when the display server's counters (`DPY_STAT`: pixels, glyphs, copies, pixels sent to the
  card) have stood still for 300 ms; the time is up to their last change. An
  action that draws nothing is said to be not measured, never 0.0 ms. So everything counts that the action caused: the
  program's drawing, the window manager's, the panel's.
- **It stays out of the way**: nice 19, as it asks the counters all the time. The terminal it starts gets the normal
  priority back (the first version forgot: the terminal's lines looked 1.5 times as slow as they are).
- **The words** (at once under 50 ms, quick under 100, can be felt up to 250) are for a reader without a feeling for
  milliseconds. 50 ms is about where a click and its answer stop being one thing.
- `make UDIAG="-DZT_PROFILE -DDB_PROFILE"` builds a server and a deskbench that write where the time went to the kernel's
  log, a block a test.

### What it found, and what was done

**On the chipset** the time was in chip RAM, where a write costs the same whether it is one byte or four (about 0.6 us on
this A1200) and a read two to three times that:

1. **Text in the 8 x 8 font** was written glyph by glyph, a byte a plane a line, and off an 8-pixel column read first. A run
   is now put together in fast RAM and written four bytes at a time (`run8`, `bm_mask`), only its two ends read.
2. **An icon with a mask** was drawn a pixel and a plane at a time, a read and a write each. Now 32 pixels of a plane at once,
   and nothing read where the mask is full (`bm_image`).
3. **Filling**: text waited for the blitter to finish the background under it, at 2.4 MB/s; this CPU writes 6.8 MB/s. Which is
   faster depends on the machine, so the server fills 4 KB both ways when it first gets the screen and takes the CPU where it is
   clearly (1.5 times) faster (`fill_measure`). On a stock A1200 the blitter stays.
4. **`memset`** (user/libz.c, every program's) wrote byte by byte all the way from an address that is not a multiple of four.

**On the card** the time was in pixels sent: a 1600 x 1200 picture of 32 bits is 7.7 MB.

5. **A window was sent twice**, empty and then with its contents. The screen is now held, at most 120 ms, until the programs
   asked to draw have drawn (`HOLD_SHORT`).
6. **The panel** was drawn whole up to three times for every window that came or went. It now looks first and draws only the
   third that changed, once a round (display/zenith/panel.c).
7. Copies in memory use `move16` where both ends lie alike in a cache line (`copy32`), which they now do.

Not done: the card's picture in the 68k's own byte order, which took a push from 16 to about 11 clocks a pixel here. Emu68's
VideoCore.card and Linux's vc4 name different orders for it, and nobody has seen the picture; it waits for a look.

### Measured (2027-01-02, the A1200 with the PiStorm, Emu68 z51 set to a slower CPU, memory protection on)

Milliseconds, the average. Our A1200 *set to* these processors: no real accelerator's figures. Chip RAM and the card are the
machine's own at every setting. "Before" is release 2027010201. Its two terminal rows were measured before the
terminal had its normal priority back (above), so they look slower than they were.

**zdesk on the chipset** (640 x 256, 16 colours):

| | 68060/50 before | 68060/50 | 68040/40 | 68040/25 |
|---|---|---|---|---|
| a window of 400 x 150 opens | 166 | 49 | 78 | 107 |
| it closes | 47 | 31 | 40 | 51 |
| its inside drawn again | 134 | 24 | 39 | 52 |
| dragged, a step | 9 | 9 | 10 | 11 |
| sized, a step | 195 | 89 | 114 | 139 |
| brought to the front | 86 | 83 | 101 | 109 |
| one as large as the screen opens | 299 | 84 | 122 | 144 |
| it closes | 99 | 42 | 54 | 65 |
| the menu opens | 17 | 22 | 25 | 30 |
| a terminal starts | 260-1593 | 146 | 846 | 330 |
| a typed key | 2 | 15 | 4 | 6 |
| 100 lines in the terminal | 355-449 | 170 | 341 | 494 |

**Zenith on the card** (the HDMI's own 1600 x 1200 unless said):

| | 68060/50 before | 68060/50 | the same, 1280 x 960 | the same, 1024 x 768, 16 bits | 68040/25 |
|---|---|---|---|---|---|
| a window of 400 x 150 opens | 197 | 161 | 165 | 150 | 463 |
| it closes | 119 | 116 | 98 | 79 | 216 |
| its inside drawn again | 60 | 58 | 59 | 56 | 190 |
| dragged, a step | 130 | 121 | 120 | 119 | 259 |
| sized, a step | 127 | 123 | 120 | 116 | 336 |
| brought to the front | - | 233 | 218 | 206 | - |
| one as large as the screen opens | 1894 | 1396 | 975 | 631 | 3418 |
| it closes | 1824 | 1314 | 855 | 495 | 1823 |
| the menu opens | 52 | 43 | 32 | 31 | 107 |
| a terminal starts | 1195 | 660 | 411 | 388 | 1724 |
| a typed key | 4 | 4 | 3 | 11 | 9 |
| 100 lines in the terminal | 450 | 324 | 299 | 282 | 911 |

**Where the limit is, so far.** zdesk answers everything everyday at once or quickly down to a 68040 of 25 MHz, where sizing a
window can be felt. Zenith at 1600 x 1200 wants a faster processor than a 68060 of 50 MHz: windows and menus are fine, anything as large as
the screen takes over a second. A smaller picture helps exactly there (1024 x 768: half), and the number of bits hardly does, as
the time is in making the pixels, not in the bytes. Not measured: a 68020 and a 68030 (a start as a 68030 once hung, so somebody
has to be at the machine), and less memory.

**What would help next** in Zenith: a dragged window as a picture of its own that the Pi's hardware moves (docs/d63-pistorm-gfx.md), and the
shadows, which cost a fifth of a drag's step.
