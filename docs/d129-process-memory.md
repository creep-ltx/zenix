# D129: a program in several blocks, and regions without the limit of 16 (design note)

Status: **built on branch `fixkern` (2026-12-24)**, from the audit of 2026-12-24 (finding K-06: "a program must fit
in ONE free piece"). Marks: *read* (from the source), *verified* (built, ran, measured; FS-UAE figures are the
emulator's). Section 9 is "as built", with the measurements.

## 1. In plain words

- Before: every program was loaded into **one** block of memory: its code, its data, its stack and its arguments
  together. Memory cannot be moved on a machine without an MMU, so what counts is the biggest free *piece*, not how
  much is free. `zenith-web` needed 1.5 MB in one piece; on an 8 MB machine with megabytes free it did not start
  when 15 KB more was resident.
- Before: a process could hold at most 16 extra memory regions, so `malloc` had to ask for ever bigger chunks (up
  to megabytes in one piece) to be sure never to run out of regions. Those chunks are the second source of big holes.
- Now: a big program is loaded in up to **three blocks**: its code, its data (with its zeroed memory and its
  library's data), and its stack. Each may lie anywhere. `zenith-web`: about 1.1 MB + 0.3 MB + its stack instead
  of 1.5 MB in one piece.
- Now: a process may hold up to 1,024 regions; `malloc` grows the heap in steps of at most 256 KB.
- Small programs (under 64 KB in all) are loaded exactly as before, in one block: splitting them would cost memory
  (a header a block; with memory protection on, a page a block) and gain nothing.
- Old program files keep working unchanged on the new kernel (their stack is still split off when they are big).
  New program files keep working unchanged on an old kernel (it loads them in one block, as before). The system
  interface level (`ZENIX_ABI`) is raised for one added flag value (section 7).

## 2. What exists (*read*, `5d31054d`)

- `proc_load` (kernel/proc.c): `span = image + bss (+ the library's data) + stack + arguments`, one
  `mem_alloc(span, MEM_USER, pid)`. A ZEX2 program's code is a block of its own already (shared, seg.c); a ZEXE or
  ZEXL program's code is inside the one block. All 25 `zenith-*` programs are ZEXL.
- A ZEXE/ZEXL file is a flat image linked at address 0 and a table of the offsets of the 32-bit words that hold
  addresses; the loader adds the block's address to each. Nothing in the file says whether such a word points into
  code or into data, so the loader cannot put the two apart.
- `struct proc` has `base`/`span` (the one block), `ustk` (the stack's bottom inside it; its top is `base + span`),
  and `reg[NREG]`, 16 slots for `SYS_memalloc`'s regions. Every check of a user pointer walks them (`user_ok_wr`).

## 3. The file format: a split record after the tables (tools/mkzexe.py)

A ZEXE or ZEXL file may end with 16 more bytes, directly after its relocation table (ZEXL: after its imports):

    +0   'ZSPL' (0x5A53504C)
    +4   u32 text_size    the image's first text_size bytes are code and constants; from there on data.
                          Even, at least the header's size, at most image_size
    +8   u32 nrel_code    the table's first nrel_code relocations point into the code part, the others into
                          the data part
    +12  u32 flags        1: the data part in chip RAM (DESIGN D139 14, 2026-12-31; until then reserved, 0); a loader
                          refuses any other value

- The header, the image and the table are **unchanged**: a loader that does not know the record (every kernel before
  this one, zenixboot, `zld`'s own output read back) sees an ordinary file, because the table is only put in another
  order (targets in code first), and no loader depended on its order (`zexe_relocs_ok` checks each entry alone).
- `tools/mkzexe.py --split` (the Makefile's rules for programs started from files) writes the record: `text_size`
  is where the first writable section (`.data`, else `.bss`) starts, and **every relocation is classified by the
  section of its target symbol**, never by its value (gcc makes addresses like `table - 4`: their value lies outside
  the part they belong to). The link script and the image's layout are not changed (so `zld` still writes the same
  bytes as ld + mkzexe.py without `--split`). It writes **no record** (and says why) when a read-only section lies
  above a writable one, or a PC-relative reference crosses `text_size` (code that reaches data relative to the PC
  must stay glued to it): the program is then an ordinary one-block program. Nothing is ever refused because of the
  split.
- The kernel image (`--delta`), kernel modules, card drivers, ZINE's blob, the boot programs and the programs built
  into the kernel get no record (their rules do not pass `--split`).
- ZEX2 and ZLB1 are not changed: their code is a block of its own already.
- Programs linked on Zenix itself (`zld`) get no record yet: they are loaded in one block as before (their stack
  still split off when big). A follow-up for `zld`; nothing depends on it.

## 4. The loader (kernel/proc.c `proc_load`)

    whole = image + bss (+ library data) + stack + arguments         (what one block took before)
    whole < 64 KB (SPLIT_MIN)  ->  one block, exactly as before
    else                       ->  the stack and the arguments in a block of their own, and, if the file has a
                                   valid split record, the code part in a block of its own

- The record is untrusted input: read only when the file is long enough, and a record whose magic is right but
  whose fields are impossible refuses the program (-ENOEXEC, said in the kernel log), as every other header field.
- Relocation with a split (`fill_split`): every place must be a whole even word inside **one** part (not across
  `text_size`); all are checked before the first is applied. A word in the code part is patched in the code block, one
  in the data part in the data block. The data block starts at link address `text_size` rounded down to 16 (so every
  address keeps its alignment; at most 15 unused bytes at its start); the first `nrel_code` relocations get the code
  block's address added, the others the data block's minus that rounded address. Where a relocated word then points is the program's own business, as before. A ZEXL
  program's imports are patched the same way (place below `text_size`: in the code block).
- The relocation table is read and applied 8 KB at a time (since the first run on the small machine, 2026-12-24: the
  table of `zenith-web` is 132 KB, and read whole it was one more big piece, wanted at the moment when the program's own
  three blocks had just taken the memory: the browser did not start on 8 MB although all its blocks fitted).
- The start contract (frozen) is kept: the entry is the image's first byte (now the code block's), the stack
  pointer at entry points at `argc, argv` at the top of the stack, `a5` is 0 (ZEXE), the data part (ZEX2) or the
  library's data part (ZEXL: it follows the program's own data and bss, in the data block). No program may assume
  that its stack follows its bss; none in the tree does (*read*: crt0.S, crt0-zl.S, libz, the C library; ZINE's
  blob checks its own image only).
- The code block is the process's own memory, writable as before (a program that writes into its string constants
  keeps working). Making it read-only under memory protection is possible later (it is what a ZEX2 program's private
  copy has) and is left to a decision of its own.
- No fork exists in Zenix (spawn only: libc/zenix/spawn.c), so no copy of a process's blocks is ever needed.

## 5. The process record (kernel/kernel.h `struct proc`)

- `base`/`span` stay "the process's data block" (the whole program when it is not split).
- `reg` becomes a pointer to a table of `{base, size}` sorted by address, `nreg` entries in use of `creg`; the
  table is a kernel block owned by the process (freed with it), 8 entries at the start, doubled when full, at most
  `NREG_MAX` = 1,024 entries (8 KB). A slot of the process table is 104 bytes smaller (64 slots: 6.7 KB less resident
  memory); a process pays 80 bytes for its table.
- The code block and the stack block are entries of that table (`xcode`/`xsize` and `sblk` say which), so everything
  that walks a process's memory sees them without new code: the pointer checks, memory protection's view of a
  process (`view`, `own_page`, the check after ZINE), `ps`'s memory count. `SYS_memfree`, `SYS_shm` and the display's
  hold refuse them (they are not regions `SYS_memalloc` gave).
- `stop`: the top of the user stack (it was `base + span`). The stack guard, the signal frame's room check and the
  crash line's frame chain use `ustk`..`stop`.
- `user_ok_wr`/`rd`: the data block first, then a binary search of the table (10 steps for 1,024 regions; it was a
  walk of 16).

## 6. Memory protection, the debugger, crash lines

- **Memory protection (D41/D60):** a process's tree is made from its record (`view`: `base`/`span`, the table, its
  shared code), and a `MEM_USER` block made later is put into the tree at once (`mmu_block_`). Both are unchanged; the
  loader fills the table before the process is ever switched to. Every block is whole pages, so a split program takes
  up to two pages more than before (that is why small programs are not split).
- **The debugger (D54):** a breakpoint may be set in the code block (`in_image`). `struct udbginfo` grows at its end
  by `xcode`, `xsize` (0, 0 for a program in one block); `zdb` places a symbol below `xsize` in the code block and
  one above it in the data block, and reads the same two numbers from the crash line `[kernel] pid N split: code
  ADDR SIZE` for its post-mortem view.
- **Crash lines:** `(image+OFF)` is printed for a program counter in the code block, the offset being the one
  `addr2line` wants, as before.

## 7. Regions: the limit, and malloc (user/zmalloc.c)

- `SYS_memalloc` answers 0 when the process holds `NREG_MAX` regions or its table cannot grow.
- A program must work on a kernel with the old limit (packages are installed live on the running system, D76), so
  the allocator asks: `SYS_memalloc(0, MEMA_NREG)` answers the limit on this kernel and 0 on every older one (a size
  of 0 was always answered with 0). That is one new flag value in a frozen call: `MEMA_NREG` 0x100 is claimed in
  docs/claims.md and docs/frozen-interfaces.md, and `ZENIX_ABI` goes from 5 to 7 (6 is the local-time branch's, released first) because `tools/abi.py` asks for it whenever
  those headers change (so the packages of the release that carries this wait for its system once, as D76 says; the
  programs themselves would run on the old kernel).
- With the old limit the allocator behaves as before. With the new one: a chunk grows by 1.41 a chunk up to 256 KB and
  stays there; a block of 64 KB or more is a region of its own (given back at once when freed); the "at least the
  heap so far" rule starts only at 5/8 of the limit (640 regions), which no program on a real Amiga reaches.

## 8. What it costs

- Kernel code: the loader's split path, the table's four small functions (measured in section 9).
- A split program: two more kernel blocks (32 bytes; with protection up to two pages).
- Starting a program: one more read of 16 bytes from the file for a ZEXE/ZEXL program of 64 KB or more.

## 10. Limits for users, and something kept for root (audit findings K-04, K-05)

(Numbered 10 so that section 9, "as built", stays the last word on sections 1-8.)

Before: nothing limited what one user may take. A single program of any user could take every byte, process slot or
open file; root could then not even start `ps` or `kill` (*verified* on the old kernel: with memory full, root's
spawn of `/bin/true` answered -ENOMEM). Now, with as little machinery as does the job:

- **Memory:** `mem_keep` bytes are kept for root and the kernel: a request made for a user who is not root
  (`SYS_memalloc`, the blocks of a program he starts, his table of regions, a pipe, a pseudo-terminal) is refused when
  it would leave less than that free in all (chip and fast), and, when less than four reserves are free, when no
  piece of three quarters of it, at most 64 KB, would be left (92 KB in scraps did not start root's program: kern-test oom). With memory protection on, the kernel's own blocks must
  be fast RAM, so a quarter of the reserve is also kept in the fast pool, in one piece. The default is 1/64 of the machine's
  memory, at least 48 KB and at most 256 KB (2 MB: 48 KB; 6 MB: 96 KB; 10 MB: 160 KB): enough for a login, a shell,
  `ps` and `kill`. Root is the effective user id 0; a server started by the service manager is root's.
- **Processes:** the last 4 slots are root's, and one user has at most `lim_uprocs` processes (three quarters of the
  slots: 48 of 64, 24 of 32), counted by real user id at each spawn.
- **Tables:** the last 8 of the 64 open files, 2 of the 16 ordinary ports and 1 of the 8 pseudo-terminals are root's
  (sockets already kept 4).
- **Changing them:** system call 106 `limit(which, value)` (root sets, anyone asks); init reads `/etc/limits`
  (`reserve KB`, `processes N`) at every start. No new command.
- **Said, not silent:** the refused call fails as on a full machine; the kernel log names the user and what he met
  (`limit: uid N (pid, name): ...`), at most once a minute.
- **Not built** (said in docs/limits.md): a cap on the memory all of one user's processes hold together (it needs a
  sum over every process at every request; the reserve covers the rescue), CPU time limits, anything against root's
  own programs.

## 9. As built (2026-12-24)

Built as sections 3 to 7 say. What differs from the first draft: the split point is not aligned and the link script
is not changed (the data block starts at the split address rounded down to 16); `ZENIX_ABI` is 7 (6 is the
local-time branch's).

**Programs:** 229 of the 244 ZEXE/ZEXL programs in the build carry the record; the 15 without are the boot programs,
the programs built into the kernel, ZINE's blob and the file-system servers with rules of their own (their stack is
still split off when they are big). No program was refused a record by mkzexe.py (no PC-relative reference between
the parts, no read-only section above a writable one). `zenith-web`: one piece of 1,503,660 bytes + 128 KB of stack
before; now code 1,169,320, data 334,340 (with libzt's), stack.

**Measured (FS-UAE figures are the emulator's):**
- *verified, FS-UAE 68020 without protection* (`tools/kern-test.sh split`, 32 checks): with memory cut up so that no
  free piece is over 100 KB, a 378 KB program is refused (-ENOMEM); with three free pieces of 200 KB it starts
  (before: it needed 378 KB in one piece); 200 regions of 4 KB taken, written and given back; five damaged records
  refused, each said in the kernel log; a file with a wrong magic, a cut record or none runs in one block.
- *verified on the PC* (`tools/zmalloc-test.sh`): the allocator with 1,024 regions: 2.9 MB of 16-200 byte blocks
  hold 3,447 KB in 23 regions, the biggest 256 KB (with 16 regions: 7,455 KB in 14, the biggest 4,970 KB); a million
  random calls hold 8,488 KB at the peak instead of 11,821 KB; the ten recorded programs' traces within their
  budgets with either limit.
- The kernel: `proc.o` + 1.75 KB for the loader and the table; a slot of the process table 104 bytes smaller.
- MEASUREMENTS-PENDING
