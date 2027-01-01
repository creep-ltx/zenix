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
