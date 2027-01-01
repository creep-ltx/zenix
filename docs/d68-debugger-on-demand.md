# D68: the debugger's kernel part loaded only when a debugger is used

The partner, 2026-11-17 (decisions.md "New approvals", item 5: "loading debugger only when used") and 2026-12-06
("Five approvals", item 3: "Debugger, yes": the debugger, its kernel part loaded only when used). D54's kernel part
(`SYS_debug`, the holds in the exception path, breakpoints, register access, the private copy of shared code) leaves
the resident kernel and becomes a file the kernel loads the first time a debugger asks for it. A change to the kernel's
exception path, its loader and a system call: two independent design reviews before it is built (section 14). Revision
2, after the reviews (section 14); built on branch `dbgdemand` (section 12).

## 1. In plain words

- `zdb` works exactly as before. The first time anyone runs it after a start, it hands the kernel the file
  `/lib/zdb/dbg.kmod` (4 KB, in the base system beside the kernel it belongs to); the kernel checks that the file is,
  byte for byte, the one built together with this kernel, and only then runs it. From then on the debugger's kernel part is in
  memory until the next restart.
- A machine where no debugger runs never has that code in memory: about 2.9 KB more free memory on every machine
  (section 12), and the hot paths are as they were (they never ran any of it).
- Nobody, root included, can load anything else this way: the kernel carries the file's BLAKE2s-256 hash, fixed when
  the kernel was built. A changed, damaged or foreign file is refused. So the D65 rule "loading kernel code is not one
  of root's raw powers" holds: this door loads no new code, only the kernel's own part, later.
- The crash lines (`[kernel] pid N regs: ...`, `frames: ...`) stay in the resident kernel: `zdb -c` after a crash
  works on every machine, whether a debugger was ever used or not.

## 2. What is resident today (main at 958cebc, measured)

| Part | Bytes |
|---|---|
| `kernel/dbg.c` (`dbg.o`, -Os) | 4,024 code, 17 bss |
| of it kept resident by this design: `dbg_readable` 120, `dbg_crash` 270 | 390 |
| the hooks elsewhere (`exc_c`, `proc.c`, `signal.c`, `syscall.c`, `zine.c`, `start.S`'s `rte`) | stay as they are, a few change (section 6) |
| `kernel.bin` | 238,420 (the budget `tools/ksize-budget` TOTAL 238,500) |

## 3. The choice, and the options weighed

**(a) A boot-time opt-in** (a line in `/etc`, a `zenixboot` option, or the module loaded at boot when the `devel`
package is installed), inside D65's door: simple (D45's span mechanism, or D65's loader at init). But it is not "only
when used": a machine with the development tools installed pays at every boot, whether a debugger ever runs or not, and
a user who wants to debug must first change a setting and restart. Rejected: it misses the partner's wish.

**(b) A later load, checked narrowly.** Two forms:
- *(b1) root only, a fixed path, no pin*: whoever can replace the file as root can put any code into the kernel at any
  time. That is exactly what D65's door and D60 section 8 forbid ("loading kernel code is not one of root's raw
  powers"). Rejected.
- *(b2) the kernel's own bytes, pinned by a hash built into the kernel*: the kernel accepts only the one file whose
  BLAKE2s-256 hash it was built with (the build links the part against this very kernel, hashes it and writes the
  hash into the kernel image). What gets loaded is the code that would otherwise be resident, unchanged; nothing else
  can be. **Chosen.** The kernel already has BLAKE2s (RFC 7693, `kernel/random.c`, the entropy pool), so the check
  costs a call, not a hash function.

**(c) Something else:** the debugger code in a span given back at boot and read again from `kernel.bin` later (the
same check is needed, plus finding the file; no gain over b2); unloading the part when the last debugger ends (needs
proof that no kernel stack holds a return address into it and no process is held; more resident code than it saves
for a session's few KB; not done, section 13).

**Why b2.** *Security:* equal to today's resident code (the same bytes; the same `SYS_debug` rules), better on
machines that never debug (the code is not there to attack); no new power for root; the check runs on the kernel's own
copy of the file (no window between check and use), with a collision-resistant hash. *Simplicity:* one new operation,
one small loader (copy, hash, relocate, call), no new door state, no `/etc` setting, no boot step. *The partner's
wish:* loaded exactly when a debugger is first used, transparently.

**Who may load.** Anyone: today anyone may call `SYS_debug`, and the loaded code is what every kernel had resident.
The only effect of a load is about 3.6 KB of kernel memory, once per start (a second load answers 0 at once); a wrong
length is refused before anything is copied or hashed, so a loop of bad loads costs nothing (review 2, finding 4). Full
protection (D60) does not change this: the code is the kernel's own; D60 section 8 gets a row (section 7).

## 4. The file: `/lib/zdb/dbg.kmod`

- **Built with the kernel, linked against it.** `kernel/dbgmod.c` (D54's code minus the resident part, section 6) is
  compiled as the kernel's other files are (-Os), then linked at address 0 with the kernel's symbols (`ld
  --just-symbols build/kernel.elf`, `-q` for the relocations). It calls the kernel's functions and reads its data
  directly: no table of services, so the kernel spends nothing on one.
- **The kernel keeps what the part uses.** The kernel is linked with `--gc-sections`: a function only the part calls
  (`seg_disown`, ...) would be dropped. The build writes `build/dbgmod-keep.ld` (`EXTERN(...)` of every symbol
  `dbgmod.o` leaves undefined) and links the kernel with it.
- **The format:** the layout of a ZEXE image (`struct zexe`: `bra.w` to the entry at 0, the magic, sizes, the
  relocation table after the image) with the magic `ZKMD` (never taken for a program), no writable data in the image
  (only bss: section 7's sum), and one rule of its own: a relocation offset with bit 0 set is a word to which the **kernel's** load
  address is added (a reference to a kernel symbol: its link address, the kernel being linked at 0), bit 0 clear the
  **part's** address (its own code and data). The entry returns its table of operations (`struct dbgops`, section 6).
- **No sibling calls in the part** (`-fno-optimize-sibling-calls`): at -Os gcc turns a call at a function's end into
  `bra.l`, PC-relative, which cannot reach a kernel that moves independently (review 1, finding 1).
- **The host tool `tools/mkkmod.py`** makes the file and refuses, naming the symbol: a reference to a kernel symbol
  inside a span (`.zinit*`, `.zhwcd`, `.zhwcard`, `.zhwmmu*`: given back at boot, D45) or to a symbol the kernel does
  not define (looked up among the kernel's globals only); a PC-relative reference into the kernel; any relocation
  type but `R_68K_32` and PC32/16/8 inside the part; an undefined symbol; a global the part's object defines other
  than its entry (with `--just-symbols` the part's own `ndbg` would silently win inside the part while the kernel's
  stayed 0: review 1, finding 2); writable data in the image. Then it hashes the file (BLAKE2s-256, Python's
  `hashlib.blake2s`) and writes the hash and the file's length into `kernel.elf` at the symbol `dbgmod_pin` (36 bytes
  of `.rodata`, linked as zeros, read by the kernel through a volatile pointer so no compiler folds them); `kernel.bin`
  is made from that. The hash's bytes change no
  address, so the part's links into the kernel stay right. One make step makes both (`kernel.elf`'s recipe), so they
  can never come from two builds.
- **The kernel for a ZenixFS root** (`kernel-zfs.bin`, a PiStorm card's) has its symbols at other addresses. Since 2027-01-01 it takes
  the same files: `mkkmod.py --also kernel-zfs.elf` adds, after the relocation table, that kernel's value for each word
  that names a kernel symbol (their number in the header's word at 28), and writes the hash into both kernels. Its
  `kmod_load` puts those values in place of the word, then adds its own address. Before, it was linked without the
  parts: no live debugger, and no FPU package for a 68060 (found by `bench` on the A1200).
- **Other kernels.** Any kernel whose `kmod_pin` was never written keeps zeros: `DBG_LOAD` answers `-ENOSYS` at once (no hash) and zdb says "this kernel
  has no debugger part" (review 2, finding 5). A build in
  another build directory (`CARDTEST=1`, `DIAG=...`) builds its own part with its own hash.
- **The check scripts** `tools/check-68020-60.sh` runs on the part's ELF too.

## 5. The kernel interface: `DBG_LOAD` (15)

`debug(DBG_LOAD, len, buf)`: `d2` the file's length, `d3` the caller's buffer holding it.
- Returns 0 when the part is loaded now **or was already** (then nothing is read); `-ENOSYS` a kernel built without a
  part; `-ENOEXEC` a length other than the pinned one (before anything is copied) or a hash that differs (not the part
  built with this kernel: a damaged file, or a file of another build, section 9); `-EFAULT` the buffer outside the
  caller's memory; `-ENOMEM`.
- Steps: copy the file into a kernel block (every check on the kernel's copy); its BLAKE2s-256 against `dbgmod_sum`
  (compared in full, every byte); then a second block of `mem_size` (`kmalloc`, owner the kernel; what the D41/D60
  trees keep from every process, as any kernel block), the image copied, the bss part zeroed, the relocations applied
  (bit 0: the kernel's address `_start`, else the block's), the instruction cache flushed (`cache_flush_code()`: CACR
  CI on 020/030, `cpusha bc` on 040/060, never `cinva`), the entry called; it returns `struct dbgops *` (0: the block
  freed, `-ENOEXEC`), the image's sum taken (section 7), and only then `dbgm` set; the copy freed. A log line: `dbg: the debugger's kernel part loaded (N bytes)`. The kernel
  is not preempted (D16) and nothing in the load blocks (`kmalloc` never waits; the caller's buffer was checked with
  `user_ok_rd`), so two loads cannot interleave: the second finds `dbgm` set and answers 0.
- Since the hash pins the file, the loader trusts the header's sizes and the relocation table only after the hash
  matched: no field is read before (no parsing of an unchecked file at all).
- **Every other operation while the part is not loaded answers `-ENOSYS`** ("not implemented"); an unknown op (0, 16
  and up) `-EINVAL` with the part or without (review findings 6 and 10). Nothing else changes: ops 1-14, their structs
  and rules are D54's. This is a change of meaning of a frozen call, written down as one in docs/frozen-interfaces.md
  ("one accepted change of meaning", as B7 and D28's): a program calling `SYS_debug` takes `-ENOSYS` as "load the
  part, then ask again"; zdb and dbgcheck are the only callers and come in the same update (review 2, finding 1).

## 6. What stays, what moves

**Resident** (`kernel/dbg.c`, -Os):
- `dbg_sys`: the dispatch stub - an unknown op `-EINVAL`; op 15 the loader; else `-ENOSYS` while `dbgm` is 0; else
  `dbgm->sys(op, pid, arg)`.
- `dbg_readable` (every spawn's `nodebug` bit: the bit must be right before any debugger exists, D54 section 4) and the
  `nodebug` setting in `proc.c` and `SYS_setuid`; `mmu.c`'s use of `SYS_debug`'s rule for D60's lends (`DBGF_NODEBUG`).
- `dbg_crash` (the two crash lines, D54 section 17), so `zdb -c` needs no part.
- The stray trace rule (D54 section 8): a user-mode vector 9 in a process without `DBGF_TRACED` clears T1/T0 and
  returns; the supervisor-mode trace at `trap0_entry`/`exc_common` stays in `exc_c` as is. (Without the part nothing
  can set T1; the rule stays resident because it is three instructions and keeps the part's absence trivially safe.)
- `ndbg` (1 byte: `proc_exit`'s test stays one byte test), `dbgm` (4 bytes), `dbgmod_pin` (36 bytes), the loader
  and the stub (472 bytes), the part's sum for ZINE's check (`dbg_part_bad`, 12 bytes of bss).
- `struct proc`'s `dbgf` byte and the `DBGF_*` bits; `start.S`'s `rte` path of `exc_common` (a few bytes; moving it
  would gain nothing).

**In the part** (`kernel/dbgmod.c`): the debug blocks (`dbgs[]`), `SYS_debug`'s 14 operations, the holds
(`hold`, `dbg_exc` for a traced process), `dbg_stopped`, `dbg_held`, `dbg_sigint`, `dbg_jobstop`, `dbg_exit`,
`dbg_pending`, `dbg_entry`, `dbg_link`, the permission checks (`may`), the shared-code disown (`own_code`; `seg_disown`
stays in `seg.c`, kept by section 4's list).

**The hooks** call through `dbgm` (`dbgm->stopped(p)`, ...). Each is reached only behind a bit only the part sets:
`DBGF_TRACED` or `DBGF_NEXT` in `dbgf`, or `ndbg` (the part's blocks): so `dbgm` is never 0 there and needs no test.
One hook changes its guard: `proc_wait`'s `c->dbgf && dbg_held(c)` becomes `(c->dbgf & DBGF_TRACED) && ...` (a
`nodebug` bit alone may now be set with no part loaded); `exc_c`'s `(current->dbgf || vec == 9)` becomes: traced ->
`dbgm->exc(...)`, else vector 9 -> the stray rule, else on to the kill (the same behaviour as D54's `dbg_exc` with no
block). `struct dbgops` is kernel-internal (`kernel/kernel.h`): the part and the kernel are one build, pinned.

## 7. Security, D41/D60, the MMU and no MMU

- **D60 section 8's table** gets the row: "Kernel code: the debugger's part (D68) - `SYS_debug`'s `DBG_LOAD`, anyone,
  only the file whose BLAKE2s-256 and length the kernel was built with, checked on the kernel's copy; once a start."
- **Integrity:** the check is on the kernel's copy; the hash is in the kernel's read-only data (`.rodata`, below
  `__kro_end`: ZINE's check covers it, D60 7.3); a part loaded is a kernel block no process can map (D41/D60: kernel
  blocks are in no process's tree; supervisor accesses use the transparent windows, d41 section 3).
- **ZINE's check covers the loaded part too** (review 1 finding 3, review 2 finding 6): the loader takes the part's
  image's sum (code and constants: the add-and-rotate of `mmu.c`'s `ksum`; no writable data lies in the image), and
  the check after a ZINE session (`zine_bad`, memory protection on) compares it beside the kernel's own: a changed part
  ends the session as damaged (`KLOG_END_ZINE_DAMAGED`), as changed kernel code does. (D65's card drivers have the
  same gap; not changed here, noted in section 13.)
- **No MMU:** every program can already write anywhere, the kernel included (D41's limits); a loaded part adds nothing
  to that.
- **The protection span (`.zhwmmu`)** is never referenced by the part (section 4's refusal); `user_ok_rd`/`wr` and
  the other kernel functions it calls are resident.
- **ZINE:** the part is a kernel heap block, kept across a ZINE session as every kernel block is (D29's planner works
  on the range table and the blocks); `ZINE_GO` from a traced process stays `-EBUSY`.
- **Denial of service:** a load costs one block once; repeated loads cost nothing; a failed load frees both blocks.

## 8. zdb and dbgcheck

- **zdb** asks for its first operation (`DBG_NEXT` or `DBG_ATTACH`) as before; only on `-ENOSYS` it reads the file,
  calls `DBG_LOAD` and asks once more (review 2, finding 2: so the same zdb works on a kernel from before D68, whose
  op 15 would be an unknown pid's `-ESRCH`, and never reads the file again once the part is loaded). The reading and
  the load are one libz helper, `zdbgload()` (zdb and dbgcheck both use it). `zdb -c` never calls the kernel: it reads
  only the log. Its messages, one system's form (`prog: object: reason` from the error table), with one plain line:
  - file missing: `zdb: /lib/zdb/dbg.kmod: no such file or directory` and `zdb: the debugger's kernel part is
    missing: it comes with the base system (zpkg -Syu puts it back)`, exit 1;
  - refused: `zdb: /lib/zdb/dbg.kmod: not a Zenix program` and `zdb: the debugger's kernel part was not built with
    the running kernel: restart after an update`, exit 1;
  - a kernel without a part: `zdb: this kernel has no debugger part (a test kernel)`, exit 1;
  - any other refusal (out of memory): `zdb: /lib/zdb/dbg.kmod: out of memory`, exit 1.
  Its manual page says so (FILES, NOTES).
- **dbgcheck** (the test program) loads the part the same way before its checks when nobody did; `dbgcheck absent`
  (run as a user, before any load) checks: ops 1 and 14 `-ENOSYS`, ops 0 and 16 `-EINVAL`, a wrong length and a
  changed copy `-ENOEXEC`, a buffer outside the caller `-EFAULT`, nothing loaded by them (`-ENOSYS` still), then the
  load by that user, a second load 0, and the part answering (a user's attach to pid 1: `-EPERM`).

## 9. Packaging and updates

- `/lib/zdb/dbg.kmod` (mode 644) goes into the **base** package, as D65's card drivers do (review 2, finding 3): it
  travels in the system bundle with the kernel it is pinned to, in one boot's transaction (D22 amendment 3), and in
  the previous set too, so "Zenix (previous)" boots a kernel with its own part. A new file, not a move: mkrepo and zup
  need nothing new; `zpkg -Syu` and one restart apply it. The cost is 4 KB of disk on every machine, no memory.
  mkroot stages it on every image that carries zdb.
- **Kernel and part come from one build** (section 4) and one transaction. Only a changed file (damage, or a hand
  copy from another build) is refused, with zdb's "restart" line. `zup-host-test` passes with the file in base; the
  build makes the same bytes from the same sources (checked: two clean builds, section 12).

## 10. Sizes and memory (budgets; the as-built figures in section 12)

- Resident kernel: D54's 4,041 bytes (code and bss) -> about 1.2 KB (stub, loader, readable, crash lines, the part's
  sum, `dbgm`, `ndbg`, the pin): about 2.9 KB less `kernel.bin` and resident memory on every machine (section 12).
  `tools/ksize-budget`'s `dbg` line and TOTAL go down, and the part gets a line of its own (`dbgmod`, review 1
  finding 5); the mount tests' RAM disk gets the room back only if a later change needs it.
- The part: about 3.6 KB of kernel heap after the first use, until the restart (in the file the relocation table
  besides, freed after the load).
- Hot paths: unchanged (D54 section 16's byte tests; the hooks' calls through `dbgm` run only while debugging).
- The load: one BLAKE2s over about 4.5 KB and the relocations: a few tens of milliseconds on a 14 MHz 68020 (not
  measured on hardware).

## 11. Tests

- `tools/zdb-test.sh` (020, 060, mmu): every D54 check as before, with the part loaded by zdb; new, at the start of
  the run, before any load: no load line in the log; `zdb -c` reads a crash's lines (nothing loaded by it); zdb with the
  file moved away (its two lines, status 1); zdb with a changed copy (refused: its two lines, status 1); `dbgcheck
  absent` as a user (section 8: 11 checks, the first load a user's); `free` before and after the load (the drop
  between 2 and 6 KB); at the end the load line exactly once after every zdb run of the script.
- `tools/zdb-test.sh stock` (the stock A1200: 68EC020, 2 MB chip RAM only, `fsuae/a1200-020.fs-uae`,
  `tools/tests/zdb-stock.txt`): `dbgcheck absent` with `free` before and after, and a short session (a breakpoint by
  name, a variable read, the program's end) on the smallest machine.
- `free` on the stock A1200 against main's build, booted the same way (recorded in section 12; run by hand once, as
  D65's figure was).
- `tools/kmod-host-test.sh` (host, in `tools/check.sh`'s host list): the hash and the length in `kernel.bin` are the
  file's, the magic `ZKMD`, every relocation inside the image; mkkmod refuses a tail call into the kernel, a reference
  into a span (`kmain`), a symbol the kernel lacks (the link), a global of the part's own (`u8 ndbg`), writable data;
  and accepts the build's part.
- The suite: mmu-test (all its CPU models), card-test, card-host-test, rtg-test, cmds2-test, mounttest, zup-host-test,
  zpkg-test, bootmem-test (spans and `check-init`), signal-test, jobs-test, svc-test, pure-test, usize-test, through
  `tools/check.sh`.

## 12. As built (branch dbgdemand, 2026-12-06/07, FS-UAE)

**What runs.** The kernel boots without the part; the first zdb (or `dbgcheck absent`, as a user) loads it once
(`dbg: the debugger's kernel part loaded (3620 bytes)`), and every D54 check passes with it on the 68020, the 68060,
the 68030 with memory protection on and the stock A1200 (`tools/zdb-test.sh`, 165 checks); `zdb -c` reads a crash
before any load; zdb without the file and with a changed one says so and exits 1.

**Found while building:** the test script's first line of D68 checks was longer than the shell's input line and was
cut (split in four); dbgcheck loaded the part for its `as1000` helper too (now only before its own full checks).

**Sizes** (bytes; main at 958cebc against this branch, `make`):

| What | Before | After | Note |
|---|---|---|---|
| `kernel/dbg.c` resident (code + bss) | 4,041 | 1,188 | stub and loader 472, crash lines 270, `dbg_readable` 120, the pin 36, the rest small |
| the hooks (`main.o`, `proc.o`, `signal.o`, `mmu.o`) | | +56 | calls through `dbgm` |
| `kernel.bin` | 238,420 | 235,552 | -2,868 |
| kernel memory (`mem_size`, code + data + bss) | 274,884 | 272,068 | -2,816 |
| `/lib/zdb/dbg.kmod` | - | 4,032 | 107 relocations, 54 of them into the kernel; 3,620 bytes of kernel memory once loaded |

**Free memory** on the stock A1200 (2 MB chip, FS-UAE, `free` after the boot, the same image built from each):
1,354 KB on main, 1,356 KB on this branch (KB rounded down; 2,816 bytes). After the first zdb the part takes 3 KB
(1,356 -> 1,353 KB in `tools/zdb-test.sh stock`). The same drop of 3-4 KB on the other machines.

**Reproducible:** a clean build in another directory gives `kernel.bin` and `dbg.kmod` byte for byte.

**Tests run** (`tools/check.sh`, fast mode): zdb-test, kmod-host-test, mmu-test, card-test, card-host-test, rtg-test,
cmds2-test, mounttest, bootmem-test, jobs-test, svc-test, pure-test, zup-host-test, zpkg-test, usize-test,
mkzexe-test, docs-check: all pass. signal-test fails one check (`sigtest pipenb`), the same on main at 958cebc
(checked with main's build): not this change's.

## 13. Limits and later

- The part stays until the restart once loaded (as a card driver). Unloading would need the proof of section 3 (c).
- Not on `kernel-zfs.bin` (a test kernel) unless it gets its own part.
- D65's card drivers are kernel heap code too, outside ZINE's check: the same sum would close that gap (not done here;
  done since DESIGN D69 11a: `card_part_bad`).
- The load's time (one BLAKE2s over 4 KB with the kernel not preempted) is not measured on a real 68020.
- A machine that wants no debugging at all (a locked-down server) has no switch to forbid the load; deleting
  `/lib/zdb/dbg.kmod` (or not installing `devel`) does it in practice. A setting could come later with D60's wishes.

## 14. The reviews (two, independent, 2026-12-06, on revision 1)

**Review 1 (the kernel's mechanics; it linked a stand-in part to check the link).** Found, all taken into revision 2:
1. (must) gcc's sibling calls at -Os are `bra.l` with a PC-relative relocation into the kernel: refused by mkkmod, so
   the part would not build. Now `-fno-optimize-sibling-calls`, the refusal kept as the guard, a host test.
2. A global defined by the part and the kernel links silently, the part's own winning inside it (a leftover `ndbg`
   would leave the kernel's at 0 and a dying debugger's target traced). Now refused, read in the part's object.
3. ZINE's check did not cover the part in the kernel heap. Now its sum (section 7).
4. mkkmod's symbol lookup could take a static of the same name. Now the kernel's globals only.
5. The part had no size budget. Now `dbgmod` in `tools/ksize-budget`.
6.-10. Unknown ops the same answer with or without the part; the entry's 0 a failure and `dbgm` set last; the pin read
   through a volatile pointer; the Makefile's two outputs one grouped rule; the load's time not claimed.
Found sound: every hook behind a bit only the part sets; never unloading keeps the return addresses on held stacks
valid; every kernel symbol the part uses outside the spans; the keep file; `_start` as the kernel's base; the order
hash, copy, flush; the patch moving no address (ZINE's `ksum0` is computed at run time); no race (no preemption,
nothing blocks); `kmalloc`'s owner 0 in no process's tree.

**Review 2 (security, interfaces, packaging, tests).** Found, all taken into revision 2:
1. (must) `-ENOSYS` for ops 1-14 is a change of meaning of a frozen call: now written down as one in
   frozen-interfaces.md, `DBG_LOAD` and the path frozen, the file's format internal.
2. (must) A new zdb on a kernel from before D68 (the previous set) would get `-ESRCH` for op 15. Now zdb asks first and
   loads only on `-ENOSYS`.
3. In `devel` the part could meet another build's kernel (a failed staged install, the previous set). Now in base.
4. Any user could make the kernel hash up to 16 KB again and again, unpreempted. Now the length is pinned and checked
   first.
5. A kernel without a part should say so. Now `-ENOSYS` and zdb's line.
6. ZINE's check (as review 1's 3).
7. Images with zdb but without the devel tree's staging lacked the file. Now staged wherever zdb is.
8.-9. More tests (a user's first load, `-EFAULT`, a wrong length, the stock machine's config named, reproducibility)
   and the full list of documents.
10.-13. Unknown ops, a marker of its own (`ZKMD`), `main.c`'s place named, the `-S devel` case gone with 3.
Found sound: b2 over a, b1 and c; any user may load (a root-only load breaks a user's first zdb and protects nothing);
the order of the checks; BLAKE2s-256; the hooks' guards; the resident `nodebug` rule and crash lines; no-MMU machines;
mkkmod's refusals; the hot paths unchanged.

## 15. The code review (one, independent, 2026-12-07)

Found no bug. Taken: the images and the packages now depend on `dbg.kmod` in the Makefile (a deleted file would
otherwise have gone unnoticed) and mkroot refuses an image with zdb but no part; frozen-interfaces.md says that an
unknown op answers -EINVAL whatever the pid (before: -ESRCH for a pid not traced); kmod-host-test takes its span
symbol from the kernel. Not taken: "dd truncates the changed copy" (Zenix's `dd` with `seek=` keeps the file whole,
so zdb's refusal is the hash's); a PC-relative reference to an absolute kernel number (none can arise from C).

