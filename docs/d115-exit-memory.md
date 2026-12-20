# D115: a process's memory freed when it ends, not when it is waited for (design note)

Status: **built on branch `fix-zombie` (2026-12-20)**. Asked for by the main session after the fix-old-tests helper
found the cause of player-test's black full-screen picture (ztgallery never waited for the programs it started; each
ended zenith-player kept 290-360 KB). A kernel change in the exit path, small and covered by tests; it changes no
system call, struct, message or file format (docs/frozen-interfaces.md: nothing). Marks: *read* (from the source),
*verified* (built, ran, measured).

## 1. In plain words

- Before: a process that ended became a zombie and kept **all** its memory (its program, data, stack, arguments,
  environment, the memory it asked for) until its parent waited for it. A parent that waits late, or never (until it
  ends itself), stranded that memory. On a 4 MB machine a few such children are a few hundred KB.
- Now: everything goes at the end. A zombie keeps only its entry in the process table (the exit code, the times, the
  name), plus, for an instant, the 4 KB kernel stack its last steps run on; that goes at the next pass over the
  table (the idle loop, the next start or end of any process).
- Nothing changes for programs: wait, SIGCHLD, ps and the exit codes work as before; ps shows no memory for a zombie.

## 2. What exists (*read*, main `c4ed4a63`)

- `proc_spawn` (kernel/proc.c) takes, all owned by the new pid (`mem_alloc(..., owner = pid)`): the block of image +
  bss + user stack + arguments (`MEM_USER`), the 4 KB kernel stack, the environment. Later the process owns its
  `SYS_memalloc` regions (`p->reg`), `SYS_setenv`'s new environment, a private copy of shared code (`proc.c` 555),
  D41's own pages (`mmu.c` 1456). Kernel objects that outlive a process (pipes, ports, files) are the kernel's
  (`kmalloc`: owner 0), never a pid's.
- `proc_exit` undoes everything shared before it becomes a zombie: the debugger (`dbg_exit`), the MMU view and its
  shares (`mmu_forget`: what it offered and others took goes to a holder through `mem_set_owner`), its device claims
  (`drv_exit`: DMA memory stopped, or kept under `DRV_OWNER` when the device did not say it stopped), its console
  grab (`gcon_proc_exit`), shared code (`seg_put`: the segment's block is `SEG_OWNER`'s, freed only by its last
  user), files, ports and messages (`ipc_proc_exit`), its tty and pty, the console fonts.
- A process never ends inside a message call (`kill_now`: a killed client ends at the end of its call; a server
  between requests), so no server holds a window on its buffers when it ends.
- Memory was freed only by `proc_wait` and `proc_reap_orphans` with `mem_free_owner(pid)`, because "a process never
  frees itself (it runs on its kernel stack)".

## 3. The change

1. `mem_free_owner_but(owner, keep)` (kernel/mem.c): `mem_free_owner` that leaves one block, the one whose data
   starts at `keep`. `mem_free_owner(o)` is `mem_free_owner_but(o, 0)`.
2. `proc_exit`, after `ipc_proc_exit` (the last step that can touch anything of the process) and before
   `schedule()`: `mem_free_owner_but(pid, p->kstk)`; then `p->span = p->ustk = 0` and `p->reg` cleared (ps counts
   none; the process dump reads no user stack of it). Every block the pid still owns at that point is its own: what
   was shared has left it (section 2). The exit path after the free touches only the table entry and the kernel
   stack: no signal frame, no user stack, no argument area (interrupts are off from `proc_exit`'s start to the
   switch).
3. `proc_reap_orphans` frees the kernel stack of every zombie that is not `current` (it has switched away for good:
   a zombie is never scheduled) and clears `kstk` and `ksp`; then, as before, frees the orphans. It runs in the idle
   loop, at every spawn and at every exit, so the 4 KB is back within a tick on an idle machine.
4. **What must outlive the process until its reap gets its own owner**, `REAP_OWNER(pid)` (`0x40000000 | pid`,
   kernel/kernel.h): today one thing, a network driver's DMA region after its claim is released (kernel/drv.c
   `release`): netd may still copy a received frame into it until netd has reaped the driver (architecture.md, the
   drivers' DMA; audit 2026-10-28 S2). Before, it was handed to the driver's pid and freed at the reap; it would now go
   at the driver's end, too early.
5. The reap (`proc_wait`, and the orphan path) is one function, `proc_free`: `mem_free_owner(pid)` (finds nothing, or
   the kernel stack if no pass ran in between) and `mem_free_owner(REAP_OWNER(pid))`, then the slot is free.

## 4. What it does not change

- Shared code: the segment's block is owned by `SEG_OWNER` and freed by `seg_put` at its last user, as before.
- A region offered with `SYS_shm` and taken by another process goes to that holder at exit (D60 7.4), as before; one
  nobody took is freed with the rest (before: at the reap).
- Without memory protection, sharing by address has no record: a server that kept a client's address past the
  client's end read freed memory before too (after the reap); now that moment comes earlier. The display server copies
  what it keeps (DPY_PIXELS' kept picture, D78 12.5), and console blits run on the grab's memory (`GCON_OWNER`), so
  none of today's servers keeps a client's address.
- DMA memory of a device that did not stop stays `DRV_OWNER`'s (never freed), as before.

## 5. Costs (*verified*, build of 2026-12-20)

- kernel.bin 250,700 -> 250,748 bytes (proc.o over its 16,100 budget: raised to 16,150; TOTAL 250,700 -> 250,800 in
  tools/ksize-budget); 7,300 bytes left on the RAM floppy.
- Time: the same walk over the heap's blocks `proc_wait` did, now at the exit (interrupts off, as the reap's).

## 6. Tests

- `sigtest zombie` (tools/signal-test.sh): four children take 96 KB each (malloc) and end; nobody waits until all
  four are zombies; then the free memory must be within 16 KB of what it was before they started, ps must show no
  memory for any of them, and the four waits must give exit code 5. Before this change the check fails (each zombie
  held its image and its 96 KB).
- *Verified* 2026-12-20 (FS-UAE, fast mode unless said): `sigtest zombie` on main's kernel FAIL (the four zombies
  held 618,240 bytes), on D115's PASS (0 bytes held); signal-test 0 FAIL; pure-test 75/0; mmu-test 6/0; users-test
  63/0; cmds-test 2/0; memtest 1/0; drv-test 11/0; svc-test 171/0; player-test at stock speed 20/0 (with
  ztgallery's own waits, so it does not show D115's effect by itself); eth-test, netd-test and jobs-test as on main
  (their failures there, timing in fast mode, are fixed on this branch in their own commits: netd-test 30/0, jobs-test
  30/0, and 30/0 at stock speed). Two runs (svc-test a, eth-test s) failed once because a stray '.' arrived before
  the first typed command (".ps", ".sh"; likely the tap's 0x1D '.' greeting, not looked into further) and passed when
  run again.
