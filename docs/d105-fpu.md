# D105: the FPU for ordinary processes (design note)

Status: **revision 2, decided (section 16); the kernel's part and the FPU builds built and merged (`SYS_fpu`,
`make FPU=1`, the package `zenith-web-js-fpu`); the FPSP kernel parts for a real 68040/060 (step 2) built 2026-12-31,
as section 18 says, checked in Amiberry, not yet on a real one. The kernel's part is not yet measured on the PiStorm.** (revision 1 2026-12-18; revision 2 the same day, after the two
independent reviews, section 17) (the partner 2026-12-18, docs/decisions.md "programs use the machine's
hardware": "Zenix programs should use every tool the machine has ... in a safe manner. First step: the FPU for
processes (68881/2, 68040/060 with Motorola's FPSP), designed in a note with two independent reviews before any kernel
code"). A deep core change (the switch, the exception path, a new system call, kernel code loaded on demand): two
independent design reviews before it is built (section 17). Sources: Zenix's own code (named by file, main at
`776ff7a`), D57 12.3 (K3, today's guest FPU), D29 16.14-16.16 (ZINE's FPSP and task switch), D68 (kernel code loaded on
demand), D41/D60 (protection), the CPU manuals in the knowledge base (`manuals/text/MC68040UM.txt`, `MC68060UM.txt`,
`MC68881UM.txt`), the knowledge base's `amiga/` notes, and Emu68's public source (michalsc/Emu68, read for its FSAVE,
FRESTORE and FMOVEM). No AmigaOS source was read. Marks: *read* (from source or a manual), *verified* (built, ran,
measured), *proposed*.

## 1. In plain words

- A program built for the FPU (the first one: `zenith-web-js`, the browser with JavaScript) does its arithmetic with
  floating-point hardware instead of the C library's slow software routines. Every other program stays as it is and
  pays nothing for it.
- The kernel arbitrates the FPU like the CPU: a program says once, at its start, "I use the FPU" (a new system call);
  the kernel then keeps that program's FPU registers safe whenever other FPU programs run in between. When only one
  FPU program runs (the usual case: the browser), the kernel never saves or loads anything.
- The 68040 and 68060 lack some FPU instructions and number formats in hardware (tiny "denormal" numbers above all,
  which sound code meets as a note fades out). Motorola's free Floating-Point Software Package (FPSP), which ZINE
  already carries, fills them in. For Zenix programs it becomes a kernel part loaded from disk the first time an FPU
  program runs on a real 68040/060 (as the debugger's kernel part is, D68), never on a 68020/030 or the PiStorm.
- A machine without an FPU runs the normal build of the same program, as today. The FPU build is a second file the
  normal one hands over to when the machine and the kernel allow it.
- What it buys: on the PiStorm the cracktro's JavaScript sound mixer is expected to run roughly 1.3 to 2 times as
  fast (section 13; not measured yet, and section 13 says how to measure it before the kernel work starts). On a real
  68060 or 68030 + 68882 the floating-point parts run several times faster.

## 2. What exists today (*read*, main `776ff7a`)

- **Every Zenix program and the kernel are soft-float** (`-m68020-60 -msoft-float`, Makefile `CFLAGS`, `UCFLAGS`,
  `LIBC_PFLAGS`). No Zenix program touches the FPU, so the kernel keeps no FPU state for them.
- **ZINE guests (D57 K3)** are the only FPU users: `GUEST_ON` (`kernel/proc.c` `guest_call`) on a machine whose
  AttnFlags have an FPU allocates `GFPU_BYTES` (328) of kernel heap into `struct proc`'s `fpu`; `schedule()` saves
  **eagerly** (`gfpu_save(old->fpu)`: FSAVE first, then FMOVEM of FP0-7 and FPCR/FPSR/FPIAR when the frame is not
  null, then the FPU reset by a null FRESTORE) and restores on the way in (`kernel/gfpu.S`). Two tests per switch for
  everyone. `proc_exit` resets the FPU and frees the area. A full 68060 whose FPU AmigaOS left off has it switched on
  at the first `GUEST_ON` (`gfpu_on060`, PCR's DFP bit cleared).
- **Faults** (`kernel/main.c` `exc_c`): any user-mode exception kills the process with status 139 (D16: faults have
  no handlers), except a guest's illegal/privilege/line-A/line-F (K2: SIGILL to its own handler) and the debugger's.
  The FPU vectors 48-55 and 60 are faults like any other.
- **The FPSP** exists only in ZINE's take-over mode (D29 16.14): `/lib/zine/sp040` (41,016 bytes) and `sp060`
  (61,340, with the 060's integer package), user-mode files the blob installs in supervisor mode for a session, with
  ZINE's call-outs, which copy memory without checks (ZINE owns the machine then). Guest mode has none (D57 12.3: such a
  guest stops).
- **Kernel code loaded on demand** (D68): `/lib/zdb/dbg.kmod`, linked against this very kernel (`tools/mkkmod.py`),
  accepted only if its BLAKE2s-256 matches the hash built into the kernel. The other way kernel code arrives is D65's
  graphics card driver (`/lib/card/NAME.card`, loaded by root through init only, checked but not hash-pinned,
  `kernel/card.c`); nothing else.
- **Preemption** happens only when the interrupted code was user mode (`kernel/main.c` level-2 handler, `proc.c`
  1021-1040): kernel code is never switched away from mid-way except where it calls `schedule()` itself.
- **No fork, no exec**: processes are made by `spawn`; `SYS_exit`'s second argument hands a child to the parent
  (D18). `zenith-web` already hands itself over to `/bin/zenith-web-js` this way (`ports/netsurf/zenix/zweb.c` OTHER).
- **The kernel's room**: `kernel.bin` 246,888 bytes (main's build of 2026-12-17) against the budget TOTAL 247,300
  (`tools/ksize-budget`, raised in the commit that grows a part); the RAM floppy leaves 11,160 bytes (`KERNEL_MAX`
  with `RAMDISK_K` 627). Each process has 4 KB of kernel stack (`KSTACK`, `proc.c`).

## 3. The hardware (*read* from the manuals and Emu68's source unless marked)

| CPU / FPU | FPU instructions in hardware | can the first FPU instruction trap? | FSAVE frames | needs the FPSP for |
|---|---|---|---|---|
| 68020/030 + 68881 | all (the full 68881 set) | **no**: a coprocessor that answers runs every instruction; there is no "disabled" bit | null 4, idle 28, busy 184 bytes | nothing |
| 68020/030 + 68882 | all | **no** | null 4, idle 60, busy 216 | nothing |
| 68020/030 without FPU | none | yes (line F, every time) | - | - (soft build) |
| 68040 (full) | all but transcendentals, FINT/FINTRZ, FMOVECR, FMOD/FREM, FSCALE, FGETEXP/FGETMAN, packed decimal | **no** (no PCR, no disable bit) | null 4, idle 4, unimp 52, busy 100 | the missing instructions **and denormal/unnormal operands** (vector 55); a denormal *result* is a non-maskable underflow (vector 51), MC68040UM 9.6.2 |
| 68LC040/EC040 | none | yes (line F) | - | - (soft build) |
| 68060 (full, PCR $0430) | as the 040 (but FINT/FINTRZ *are* implemented, MC68060UM table 6-11), minus FScc/FDBcc/FTRAPcc, plus no extended/packed immediates, no FMOVEM.L #imm of 2-3 control registers, no dynamic FMOVEM.X lists (vector 60, MC68060UM 6.5.3) | **yes**: PCR's DFP bit makes every FPU instruction trap (line F, format 4); **cleared at reset** (MC68060UM PCR); AmigaOS sets it until 68060.library runs, and Zenix inherits it so | 12 bytes (null: byte 2 = 0) | as the 040: missing instructions, **denormals** (55), the EAs (60) |
| 68LC060/EC060 (PCR $0431) | none | yes | - | - (soft build) |
| Emu68 (the PiStorm) | all, including the transcendentals (knowledge base `amiga/emu68-and-pistorm.md`); AttnFlags $807F say 68040 + FPU; **the FP registers are 64-bit doubles** | **no** (no PCR; Emu68's FPU is either on or off for the whole machine) | FSAVE always writes the long $41000000 (an "idle" 040 frame, 4 bytes); FRESTORE of a frame whose first byte is 0 resets: FP0-7 to NaN, FPCR = FPSR = FPIAR = 0 (Emu68 `src/M68k_LINEF.c`) | nothing |

Consequences for the design:
- **The classic lazy "trap on first FPU use" does not work here.** Only the 68060 can be made to trap (DFP). On a
  68881/2, a 68040 and Emu68 an FPU instruction simply runs. So the kernel cannot *discover* FPU users; programs
  must *declare* themselves (section 4.1), and on the 060 alone the kernel can also *enforce* it (section 5.7).
- **On a 68040/060 the FPSP is required for correctness, not just for rare instructions**: whatever the compiler
  emits, data can be denormal (a sound's decay multiplied towards zero reaches the denormal range: 0.99^n passes 1e-308
  after about 70,000 samples, 1.6 s at 44.1 kHz). Without the FPSP such a program would be killed by vector 55 or 51.
- **The compiler can avoid every missing instruction** (section 8.1, *verified*), so on the 040/060 the FPSP is
  entered only for data, not in every loop.

## 4. The choices weighed

### 4.1 How the kernel knows a process uses the FPU

| | way | for | against |
|---|---|---|---|
| (a) | first-use trap (line F) | nothing to declare | impossible on 68881/2, 68040 and Emu68 (section 3); only the 060 |
| (b) | a flag in the program header | known before loading | ZEXE/ZEX2/ZEXL headers have no flags word (architecture.md 4); a new header word is a frozen format change, and an older kernel would run the program without keeping its state, silently |
| (c) | **a system call at the start** (`fpu(FPU_ON)`, from the FPU build's start code before any FPU instruction) | no format change; an older kernel answers -ENOSYS and the program refuses to start (safe); the kernel can answer "no FPU" / "the FPSP is needed" and the program says so; the same call serves `GUEST_ON` | a program could use the FPU without the call (section 5.7) |

**Chosen: (c).** Plus, on the 68060, enforcement by DFP (5.7).

### 4.2 Eager or lazy saving

- *Eager* (today's K3): save at every switch away from an FPU user and reset the FPU. Isolation is complete, but a
  browser that alternates with displayd, sndd and tcpd (the usual pattern: every redraw and every sound buffer is a
  message) pays a save and a restore on almost every switch: on a 68030 + 68882 roughly 300-600 cycles each way
  (*proposed* estimate from the 68882's FMOVEM of 8 extended registers plus the 60- or 216-byte frame; to be measured).
- *Lazy*: the FPU keeps its owner's registers while non-FPU processes run; they are saved only when a *different* FPU
  user is switched in. With one FPU program: no FPU work at all; each switch costs the `n->fpu` test that exists today plus
  one byte test (two on a 060: its DFP shadow, 5.2), in place of today's two tests.

**Chosen: lazy**, with the owner's state flushed whenever something else might see or change the FPU (5.4). The price:
on 68881/2, 68040 and Emu68 a process that did *not* make the call but executes FPU instructions anyway (hand-written
assembly; the compiler emits none in a soft-float build, and the build checks it, 8.4) runs on the owner's registers.
Section 5.7 weighs this and offers an option for the partner (section 16, decision 1).

## 5. The kernel's design (built; step 2's differences: section 18)

### 5.1 State

- `struct proc`'s `fpu` (exists: K3's area, kernel heap, 0 = not an FPU user). Its size per CPU, chosen at boot:
  112 bytes of registers (as `GFPU_BYTES` lays them out: kept flag, FPCR/FPSR/FPIAR, FP0-7, pad) plus the largest frame
  of the FPU family: 216 for any 68881/2 (never sized from a probe, so a misread probe cannot let a 68882's busy frame
  overrun the area), 100 for the 040, 12 for the 060, 4 for Emu68. So 328 bytes on a 6888x machine, 212 on a 040, 124
  on a 060, 116 on Emu68.
- One new kernel word: `fpu_owner`, the process whose registers are in the FPU now (0: the FPU holds no one's
  state: reset, or the owner's state is saved).
- One byte: `fpu_kind` (none, 68881, 68882, 040, 060, Emu68), set at boot from AttnFlags (the probe only when they say an FPU),
  the hardware table's `HW_DT` first (Emu68, as `cache.c` tells it: Emu68's FSAVE answers $41000000 and must not be
  taken for a 68040's), then the PCR (`cpu_pcr`), then FSAVE (after one non-conditional FPU instruction such as
  `fmove.l #0,fpcr`: until one has run, FSAVE gives a null frame, MC68040UM 9.x). With an old loader (no hardware
  table) Emu68 looks like a full 040 and would load the 040 part: harmless, 41 KB, said in the boot log. The existing
  `gfpu_060` becomes part of it. One more byte, `dfp_now`, shadows the 060's DFP bit.

### 5.2 The switch (`schedule`, `kernel/proc.c`)

```
if (__builtin_expect(fpu_kind == FK_060, 0) && dfp_now != (n->fpu == 0))
    fpu_dfp(n->fpu == 0);       /* 5.7: DFP set for a non-FPU process, cleared for an FPU user (only on a change) */
if (__builtin_expect(n->fpu != 0, 0) && fpu_owner != n)
    fpu_take(n);                /* gfpu.S: fpu_owner's state saved into its area (if any), n's restored, owner = n */
else if (__builtin_expect(fpu_eager, 0) && fpu_owner && !n->fpu)
    fpu_flush();                /* 5.7, only if decision 1 says eager-when-protected: the owner saved, the FPU reset */
```

replacing today's two tests (`old->fpu`, `n->fpu`). The DFP test is separate from `fpu_take` (review A B1: inside it,
an owner coming back after a non-FPU process would find DFP still set and be killed at its next FPU instruction).
`fpu_take` is `gfpu_save` without the reset, then `gfpu_restore`. Nothing else in the switch changes; `switch_to` never
touches the FPU. On a machine without an FPU `fpu_kind` is 0 and `fpu_eager` 0: the cost is the existing `n->fpu` test
and one byte test; on a 060 one more compare.
**One rule for every kernel touch of the FPU** (review A B1): FSAVE, FRESTORE and FMOVEM in the kernel happen only
inside `gfpu.S`'s helpers (`fpu_take`, `fpu_flush`, `fpu_sync`, `fpu_reset`), and each clears DFP first on a 060 when
`dfp_now` says it is set (exit's reset, the flush before a take-over, the reset after ZINE's resume, the kill path,
`FPU_ON`), then lets the switch put it back. The kernel never executes FNOP or any FPU instruction other than these:
the manual asks for an FNOP before DFP is set, so that pending exceptions are taken, but in the kernel that FNOP would
take the lazy owner's pending exception in supervisor mode (a panic). It is not needed: once DFP is cleared again, the
first FPU instruction is either the owner's own (which takes its own exception, as it should) or the kernel's FSAVE,
which reports nothing and keeps the exception in the frame for the owner.
The save/restore code is today's `gfpu.S` (FSAVE first: it takes no pending exception and leaves the FPU idle, so the
FMOVEM after it cannot raise one in the kernel; null test byte 0, byte 2 on a 060).

### 5.3 The system call `fpu` (104; claimed in docs/claims.md in its own commit before use)

`fpu(op, a, b)`:
- `FPU_INFO` 0: the FPU's kind (5.1) in bits 0-7, bit 8 "usable now" (an FPU exists and, on a real 040/060, the FPSP
  part is loaded), bit 9 "the FPSP part is needed and not loaded". Any process, no effect. A soft-float program (the
  chooser, section 9) uses it to decide.
- `FPU_ON` 1: the caller becomes an FPU user: its area allocated and zeroed (a null frame: the FPU as after a reset
  when it first comes in), and the FPU taken for it at once (`fpu_take`), so the call returns with the FPU in its reset
  state (FPCR 0). The FPU is taken last, with interrupts masked, after everything that can fail. Answers 0; -ENODEV (no FPU, or an LC/EC part); -EAGAIN (a real 040/060 whose FPSP part is not loaded:
  the caller loads it with `FPU_LOAD` and asks again); -ENOMEM; -EBUSY never (a second call is a no-op returning 0).
- `FPU_LOAD` 2 (a: buffer, b: length): the FPSP part for this CPU (section 6), checked against the hash built into the
  kernel before anything of it runs, as D68's `DBG_LOAD`; any process may hand it in (the hash, not the caller, is the
  trust), loaded once per boot, never unloaded. Answers 0 (also when it was already loaded), -ENOEXEC (not the
  pinned file), -ENODEV (this CPU needs none), -ENOMEM.
- The start code of every FPU build (crt0 for FPU programs, section 8) calls `FPU_INFO`, loads
  `/lib/fpu/fpsp040.kmod` or `fpsp060.kmod` when bit 9 says so, then `FPU_ON`, then sets FPCR's rounding precision to
  double (8.2), all before `main` and before any constructor. A refusal prints "PROG: this build needs an FPU (REASON)"
  and exits 126. A program never meets an FPU it did not ask for.
- `GUEST_ON` (D57) uses the same internal "take the FPU" function (not `FPU_ON` itself: that refuses on a 040/060
  without the FPSP part, and `GUEST_ON`'s answer is frozen; review A S2), so guests become ordinary FPU users and K3's
  eager code goes. This **reverses D57 K3 review A3's choice of eager saving**: the guarantees A3/A4 asked for (no other
  process sees or changes a guest's registers; no pointer to a dead area) hold on the 060 (DFP) and, with decision 1's
  eager-when-protected, on the protected 030/040; on the machines without protection lazy saving adds no gap (5.7).
  Once any program has loaded the FPSP part, guests on that machine reach it too (they are FPU users): D57's "a guest
  that needs a missing FPU instruction stops" ends for free. `GUEST_ON`'s own failure path (no grant for page 0) gives
  the FPU back (`fpu_owner` cleared) before freeing the area.

### 5.4 Every place the owner's state must be flushed or dropped

- **Exit** (`proc_exit`, where K3 frees today): if `fpu_owner == p`, the FPU is reset (null FRESTORE, nothing saved)
  and `fpu_owner = 0`; then the area is freed. No pointer to a freed area can remain (K3 review A18's concern): the
  owner pointer is cleared before the free, with interrupts masked (the switch reads it).
- **Spawn**: a new process is never an FPU user (nothing inherited: there is no fork); a child of an FPU program is
  one only if it calls `FPU_ON` itself. `SYS_exit`'s hand-over (D18) moves no FPU state.
- **ZINE take-over** (`kernel/zine.c` `go`, before `zine_enter`): `fpu_flush()` (the owner's state saved, the FPU
  reset, `fpu_owner = 0`). The blob then owns the FPU; on resume the kernel resets the FPU again (whatever the session
  left), and the next FPU user is restored from its area. The PCR is ZINE's to change during the session; the resume
  path already puts Zenix's back (`zb_mmu_back`, D29 16.14); `fpu_kind`'s DFP rule (5.7) is applied again at the next
  switch.
- **The debugger** (D54/D68) and any future reader of a process's FP registers (a crash dump, `zdb`'s registers):
  call `fpu_sync(p)` first (if `fpu_owner == p`: FSAVE, FMOVEM out, then FRESTORE of that same frame straight back,
  since FSAVE changes the FPU's internal state). A debugger that *writes* FP registers flushes instead (the next switch
  reloads them from the area). A fault held for the debugger (D54) resets the FPU only after the hold, so zdb sees the
  real registers. Not built in this step; the hook is named so the module's later code finds one way to do it.
- **Reboot, halt, panic**: nothing (no state survives); the panic path must not use the FPU.
- **Suspend of the system for card/RTG hand-overs (D65) and the display grab (D38)**: none touch the FPU. Checked in
  the review of the code, listed in 17.

### 5.5 Exceptions

- **FP arithmetic exceptions** (vectors 48 BSUN ... 54 SNAN) reach the kernel only when the program enabled them in
  FPCR (the default FPCR 0 enables none: IEEE non-stop arithmetic) on a 6888x and Emu68. On the 040 the package takes
  the non-maskable underflow/overflow and the unsupported data type with FPCR 0 too, and absorbs them (5.6). They stay **faults**, as an integer
  division by zero (vector 5) is today: the process is killed, status 139, the line names it ("an FPU exception:
  divide by zero"). Before the kill: if the faulting process is the owner, the FPU is reset (null FRESTORE: on a
  6888x the exception is pending in the FPU and would otherwise be taken by the next FPU instruction, perhaps someone
  else's) and `fpu_owner` cleared. If it is *not* the owner (a stray FPU instruction in a non-FPU process on a 6888x or
  040, lazy, unprotected; review A S1) the FPU's exceptional frame is discarded (FSAVE into scratch), the registers are
  saved into the owner's area with FMOVEM, the area is marked kept with an idle frame recorded at boot (not a null one:
  `gfpu_restore` restores the registers before the frame, and a null FRESTORE would reset them to NaN), then the FPU is
  reset and `fpu_owner` cleared. The owner goes on with its own values. (On a 6888x the stray may also take the
  owner's own pending enabled exception and be killed for it; the owner's exception is then lost. Only possible
  without protection or with lazy saving under protection: one more argument for decision 1.) No SIGFPE handler: D16's "faults have no handlers" holds; SIGFPE, SIGSEGV and SIGBUS handlers together
  would be a later, separate decision (section 15).
- **On a 68040/060 with the FPSP part loaded**, vectors 11, 48-55 and 60 point at the part's entries. Each entry first
  tests the stacked SR's S bit (an exception in supervisor mode goes straight to `exc_common`: the package never runs
  for the kernel), then `current == fpu_owner && current->fpu` (always true for a running FPU user, by 5.2): any other
  process goes to `exc_common` exactly as today (killed, or K2 for a guest's non-FPU line F); only FPU users reach the
  package. The stubs' entry addresses join `exc_c`'s list of supervisor-mode places where a trace is expected
  (`trap0_entry`, `exc_common`, main.c), because the 020-040 take a pending trace at the first instruction of the
  handler: zdb stepping over an FPU instruction that traps would otherwise look like a kernel exception (review A S3).
  The packages' `_real_trace` and `_real_trap` go to `exc_common` as vectors 9 and 7, so D54's holds see them. The 060
  package's `_real_fpu_disabled` (DFP set when it should not be) clears DFP and restarts the instruction if the
  process is the owner, else it is a fault. The package's IEEE handling then runs; what it cannot
  absorb (an enabled exception, its "real" call-outs) comes back to `exc_common` as a fault (the FPU reset first, as
  above). Every way out of the package into `exc_common` has the stack pointer back at the hardware frame (the 060
  call-outs do; the 040 path after `unlk`; the 040 failure path of 5.6 unwinds explicitly), because `exc_c` may block
  (the debugger's hold, `proc_exit`'s file closes) and must run on an unwound stack (review A S7).
- **The way back to user mode**: the package's `_fpsp_done` does not end in a bare `rte`: it tests `need_resched` and
  the signal work as the system call and interrupt returns do and leaves through the same path, so a denormal-heavy
  loop (a fading mixer: much of its time in the package) is still preempted, and Ctrl-C and alarms still arrive
  (review A S4).
- **Line F for a non-FPU instruction** (the 030's MMU no-ops in a guest, Emu68's cache opcodes): unchanged
  (the 060 package passes them on through `_060_real_fline`, the 040 one through its `fline` call-out).
- **An FPU user on an 040/060 with no FPSP part**: impossible: `FPU_ON` refuses (-EAGAIN) until it is loaded.

### 5.6 What runs in supervisor mode for a process, and its safety

The FPSP runs in supervisor mode on the process's 4 KB kernel stack, entered from user mode. Its call-outs are the
kernel's, written for this (not ZINE's):
- `_imem_read*` (fetching the faulting instruction and its extension words) and `_dmem_read*/_dmem_write*` (its
  operands): **the rule is "exactly what the process's own instruction could reach"** (review A S5: the plain
  `user_ok_rd`/`user_ok_wr` are stricter than the hardware: under D60 a process may also touch its message windows,
  shared-memory holds, granted chip RAM, a guest's read-only page 0). Two ways, the implementation picks one and says
  why: (a) the `user_ok_call_*` checks plus, with protection on, the MMU view's own answer; (b) the accesses made with
  MOVES under SFC/DFC = user data, so the MMU judges them as it judges user code, with a fault fix-up in `exc_c` for
  exactly those MOVES instructions (new: `exc_c` has none today). (b) is exact with protection on; without an MMU
  every address is reachable by the process anyway, so (a)'s range checks are what stop a stray chip-register access.
  **Recommended: (a) without an MMU, (b) with protection on.** An operand outside is killed 139, "an FPU operand
  outside its memory".
- **The failure path differs between the packages** (review A B2): the 060 package's memory call-outs return a
  failure (d1 not 0) and the package builds an access-error frame and leaves through `_real_access` (fpsp.doc). The
  040 package's `mem_read`/`mem_write` have no error return (msp/040 util.S, x_fline.S, x_store.S, res_func.S,
  x_operr.S, x_snan.S call them unconditionally). So the 040 entry stubs record their entry stack pointer in a kernel
  word; a failed check unwinds to it (leaving only the hardware frame), drops the FPU's exceptional state (FSAVE into
  scratch, a null FRESTORE), clears `fpu_owner` and enters `exc_common` as an access fault. Tested on the 040 machine
  (10.1 "FPSP safety").
- The package's own data lives on the kernel stack: 192 bytes of locals (060 `src/fpsp.S`, 040 `fpsp.h`) plus a
  frame of up to 100 bytes and saved registers, entered on an otherwise empty kernel stack (from user mode). That fits
  the 4 KB with room for nested interrupts; the depth is measured with the stack guard's high-water mark in the tests.
- **No switch inside the package**: interrupts stay enabled while it runs, and they never touch the FPU; preemption
  only happens at a return to user mode (section 2), and no call-out sleeps (no paging: an access either works or
  fails). So the FPU's state is never taken from under the package.
- The 040 package's E1/E3 flags and the 68040 inexact bug are handled as ZINE's `zsp040.S` does, in the kernel
  part's own call-out file.
- **ZINE's take-over must not overwrite the part unseen** (review A S6): `zine_bad` (mmu.c) checks the kernel's sum,
  `dbg_part_bad()` and `card_part_bad()` after a session; the FPSP part is added (after a session the kernel's vectors
  point into it). D68's "no writable data in the image" binds the part's call-out table too: ZINE's blob-written hooks
  (`h_fline`, `h_crash`) become relocated constants.

### 5.7 Isolation: what the switch can and cannot promise

- **68060**: the kernel sets DFP whenever the running process is not an FPU user and clears it for FPU users (one
  `movec` only when it changes; `fpu_take` clears it before FSAVE, which itself would trap with DFP set). A non-FPU
  process's FPU instruction then traps (line F, format 4) and is killed 139 with "an FPU instruction without
  fpu(FPU_ON)". Complete isolation.
- **68881/2, 68040, Emu68**: there is no way to make a non-FPU process's FPU instruction trap (section 3). With lazy
  saving such a process would compute on, and could change, the owner's registers. Who can do that: only code written
  in assembly or built against the build checks (8.4), because every soft-float Zenix program contains no FPU
  instruction (checked at every build). What it can reach: the owner's FP registers (wrong numbers in the owner, or a
  read of its values) and its FPCR (a stray could set enable bits so that the owner is then *killed* by an exception it
  never asked for; review A S1), never memory. Without an MMU (the stock A1200, the PiStorm) any process can already write any
  memory, so this adds nothing there. With the MMU and protection on (a 68030 + 6888x, a 68040), it is a real gap in
  D60's "full protection".
- **Option for the 030/040 with protection on** (decision 1): *eager-when-protected*: on those machines, a switch
  from the FPU owner to a non-FPU process saves the owner and resets the FPU (today's K3 behaviour), so a stray FPU
  instruction sees only zeros and changes nothing anyone keeps; a switch back restores. Isolation complete, at the cost
  of section 4.2's save/restore on such switches (about 0.3-1 % of a 50 MHz 030's time at 500 switches a second,
  *proposed* estimate). Lazy stays on the machines without protection (where it adds no gap) and on the 060 (DFP).
  **Recommended**, because D60 promises full protection where it is on; the switch's code is the same functions with
  one more test.
- **Emu68** (2026-12-30): its MMU came after this was written, and `fpu_eager` left it out: with protection on a stray
  changed the owner's registers (*seen* on the real PiStorm A1200, `fputorture stray-protected`). Now every FPU but the
  68060's is saved at the switch when protection is on. `tools/fpu-test.sh 040` checks the same kernel path in FS-UAE (its
  68040 runs FSIN itself, which the kernel takes as Emu68's kind).
- **Emu68 as another CPU** (2026-12-31): the partner's Emu68 can pose as each CPU type, with what that type lacks. The
  kernel then goes by the PCR and the idle frame there too: as a 68060 its FPU is a 68060's (DFP, the package needed),
  as a 68020/030 with a 68882 its idle frame is 60 bytes and gets a 6888x's area (as "Emu68's" the area was 60 - 4
  bytes too short). Only a 68040's frame there is "Emu68's FPU". `zine -t` loads the 68060's package on such a 68060.
- **Emu68 as a 68060: saved at the switch, no DFP** (2027-01-01). Two faults of Emu68 (z46, z47; found by this kernel's
  benchmarks and confirmed in its source): each change of DFP throws away the code it has translated, 200 us, so a
  message from a program that had used the FPU took 484 us and not 88 (the PiStorm A1200 as a 68060 at 50 MHz); and FPU
  code translated before goes on running with DFP set, so the enforcement had a hole. `fpu_dfps` is set for a real
  68060 alone; the emulated one is `fpu_eager` with protection on, and lazy without enforcement otherwise, as Emu68's
  68040.

### 5.8 The kernel never uses the FPU

The kernel stays `-msoft-float`; FPU instructions exist only in `gfpu.S` and in the FPSP part. A build check (as
`tools/check-68020-60.sh` does for 64-bit multiplies) disassembles `kernel.elf` and every `.kmod` and refuses an FPU
opcode (F-line with coprocessor ID 1) outside `gfpu.S`'s functions and the FPSP part. No interrupt handler, no kwork,
no panic path uses floating point.

### 5.9 Signals: no kernel change

`struct sigframe` (frozen, 84 bytes) does not grow. The handler runs in the same process, so the FPU state is already
the right one; what a handler could damage is only what the m68k calling convention lets a called function change: FP0
and FP1 (FP2-FP7 are saved by any function that uses them) and FPCR/FPSR. So the FPU build's signal entry,
in the assembly `_zsigentry` of `user/zsig.c` (not in C: the compiler could touch FP registers before the save), saves
FP0-FP1 and FPCR/FPSR/FPIAR on the user stack (36 bytes), **loads the default FPCR** (double precision, round to
nearest, no traps) for the handler, and restores everything before `sigreturn` (review B S4: gcc's double-to-int
sequence switches FPCR to round-to-zero for two instructions, and a signal inside that window would otherwise run the
handler, and anything it `longjmp`s to, in round-to-zero). A handler that `longjmp`s out: the FPU build's `setjmp`
and `longjmp` save and restore FP2-FP7 and FPCR. picolibc's m68k `setjmp.S` does **not** do that today (review B S3:
its `fmovem` is only in `setjmp_68881`, under an `M68881` nobody defines; `_JBLEN` 34 has the room), so the FPU build
gets its own, and ZEXL's `zlsetjmp.S` the same. (The browser itself calls no `setjmp`; this is for future programs.) The soft-float build is unchanged. A signal can never arrive inside the FPSP
(it runs in the kernel; signals are delivered at the return to user mode, after it).

### 5.10 Memory

Per FPU process: the area (116-328 bytes of kernel heap, 5.1). Resident kernel: one word and a byte of data. The FPSP
part, only on a real 68040/060 while any FPU program has run since the boot: about 41 KB (040) or 55 KB (060: the
FPSP's 54.4 KB without the integer package, which Zenix programs never need: they are built without 64-bit MULU.L) of
kernel memory, never on the 68020/030, the PiStorm or a floppy. No other process pays anything.

## 6. The FPSP as kernel parts (built: section 18)

- Two files, `/lib/fpu/fpsp040.kmod` and `/lib/fpu/fpsp060.kmod`, built as D68's part is (`tools/mkkmod.py`, linked
  against this very kernel, their BLAKE2s-256 pinned into `kernel.bin`; mkkmod and the loader generalised from "the
  debugger's part" to "part N of a small table": the pin symbol becomes `kmod_pin[3]` for the debugger's and the two
  FPSP parts, the loader one function for all; the card drivers keep D65's own door, which is not changed here). Sources: Motorola's packages as ZINE carries them (`user/zine/msp/040`, `msp/060/fpsp.sa`, their notice kept),
  with new kernel call-out files `kernel/fpsp040.S`, `kernel/fpsp060.S` (the call-out table, the vector stubs of 5.5,
  the checked memory call-outs of 5.6). The packages themselves are not changed.
- Loaded by the first FPU program's start code (5.3) on a real 040/060 (`fpu_kind` 040 or 060, not Emu68). Not
  unloaded (as D68: proving no kernel stack holds a return address into it costs more than the memory).
- In the root image and the base package beside the kernel they belong to, not on the floppies (as `dbg.kmod`).
- ZINE's own `sp040`/`sp060` stay for take-over sessions (a session owns the vectors; the kernel's are put back at
  resume). A later step may let guests use the kernel part (they are FPU users after 5.3), which would end D57's "a
  guest that needs a missing FPU instruction stops" for free.

## 7. Emu68 (the PiStorm)

- *Read* from Emu68's source: FSAVE writes $41000000 (not null), so `gfpu_save` saves the registers; FRESTORE of a
  null frame resets the FPU (FP0-7 NaN, control registers 0); FMOVEM.X to and from (d16,An) works (the dynamic-list
  forms are not implemented, nor are they used). FP registers are doubles: an FMOVEM.X round trip of a double is exact;
  `long double` in an FPU program has only double precision there (QuickJS uses `double`).
- No FPSP part (Emu68 implements every instruction), no DFP (no PCR; but see 5.7 for Emu68 as a 68060): Emu68 is "lazy without enforcement" (5.7);
  it has no MMU protection, so that adds nothing.
- **Caution, as `amiga/emu68-muls-lsr-shift.md` taught**: Emu68's JIT may translate a particular FPU sequence wrongly
  where FS-UAE and real chips agree. So: (1) the FPU self-check program of 10.1 runs on the PiStorm before the browser
  is tried there, (2) the browser's own test corpus (D90: 162 of 165 checks) must give the same results in the soft and
  the FPU build on the PiStorm, (3) the FPU build's instruction mix is kept to what gcc emits for the flags of 8.1
  (no hand-written FPU code but the start code and the signal entry), and (4) a difference found is isolated to a
  two-instruction case and reported upstream, as the MULS/LSR one.
- Emu68 does not raise FP arithmetic exceptions as far as its source shows (*read*, not tested): a program that
  enables them gets IEEE results there instead of a fault. Documented, harmless.

## 8. The build (*verified* where marked, gcc 16.1 `m68k-elf`)

### 8.1 One FPU build for every FPU: `-m68020-60 -m68881`

*Verified* 2026-12-18 by compiling a test file (compare, double-to-int, trunc/floor/rint, double and float constants,
sqrt, sin, fabs, long long, unsigned-to-double, a compare loop, a mixer loop) with seven flag sets and disassembling:
- `-m68020-60 -m68881` (with -O2 or -Os, **without** `-ffast-math`) emits only FPU instructions that every 68881/2,
  68040 and 68060 implements in hardware: FMOVE, FADD, FMUL, FSGLMUL, FCMP, FBcc, FABS, FSQRT, FMOVEM.X with static
  lists, FMOVE.L of FPCR, and **double and single immediates only** (`fmuld #...`, `fadds #...`: implemented on the
  060; only extended and packed immediates are not). No FScc, FINTRZ, FMOVECR or transcendental; trunc, floor, rint,
  sin are library calls.
- `-m68020 -m68881` / `-m68030 -m68881` emit FScc, FINTRZ and FMOVECR (traps on the 040/060); `-m68020-40` emits
  FScc (traps on the 060); `-m68040` emits FSADD/FDMUL (not on a 68881/2); `-m68060` emits FINTRZ (traps on the 040);
  `-ffast-math` adds FSIN. So `-m68020-60 -m68881` is the one build; `-ffast-math` is refused for FPU builds.

### 8.2 Precision

The 68881/2/040/060 compute in extended precision; gcc keeps intermediate results in FP registers (like the x87).
JavaScript and most C code expect each operation rounded to double. The start code sets FPCR's rounding precision to
double (FPCR bits 6-7 = %10) after `FPU_ON`. With that, every operation is rounded to double in both mantissa and
exponent and overflow/underflow are detected at double's range (MC68881UM 6.1.4, MC68040UM 9.7.5; review A): the
results are correctly rounded doubles, except that a result in the denormal range is rounded twice (rare, last
place). Emu68 computes in doubles and is exact. Two more rules (review B S1):
- **`-fexcess-precision=standard` for every FPU object.** gcc's `__FLT_EVAL_METHOD__` is 2; with the default `fast`,
  `float` expressions become FADD.S then **FSGLMUL**/FSGLDIV, which ignore the rounding precision, keep the extended
  exponent and whose accuracy the 68881 manual does not guarantee for operands wider than 24 bits (the hard-built
  picolibc alone has 368 `fsglmul` and 84 `fsgldiv`; NetSurf and libsvgtiny compute in `float`). `standard` emits
  FMUL/FDIV and rounds at assignments and casts: +706 bytes on QuickJS (*verified* by review B).
- **The C library's `fesetenv(FE_DFL_ENV)` and friends** must give the double-precision FPCR, not 0, or they would
  silently undo this.
- PREC = double makes the 68882 wait for its arithmetic unit at FMOVE (MC68881UM): a small cost, measured on the 030
  machine. `long double` keeps only double precision in an FPU program on every FPU (not only on Emu68).
The self-check of 10.1 compares the FPU results with the soft-float routines bit for bit over the normal range and
gives the denormal, NaN and out-of-range cases their own expected answers.

### 8.3 Libraries

- **libgcc** (revised after review B B2): the toolchain's default multilib (68020 + 68881) cannot be used: its
  integer helpers use 64-bit MULU.L (not on a 060; knowledge base `amiga/zenix-d27-c-library-sizes.md`) and its
  float helpers contain FINTRZ (`_fixunsdfdi`, `_fixunssfdi`, `_fixunsdfsi`), FMOVECR (`_powidf2`, `_muldc3`,
  `_divdc3`) and FScc (*verified* by review B). The `m68060` multilib uses 040/060-only instructions. So the FPU build
  links the integer helpers from the `m68060/softfp` libgcc as today. **Which helpers differ in ABI**: only those that
  *return* floating point (a double or float comes back in FP0 with `-m68881`, in D0/D1 with soft-float; arguments
  travel on the stack in both): `__floatdidf`, `__floatundidf`, `__floatdisf`, `__floatundisf` (QuickJS calls
  `__floatdidf` at 19 places). `__fixdfdi` and its kind return a 64-bit integer in D0/D1 in both and are compatible.
  These conversions are written as **Zenix's own GPL-2 C** (`libc/zenix/fltdi.c`, as `libc/zenix/divdi3.c` already is:
  libgcc's own source is GPL-3 with the runtime exception, and not on this PC for gcc 16.1), compiled into the FPU C
  libraries with `-m68881 -ffixed-a5`, host-tested in `tools/libc-host-test.sh`. Because the soft and the FPU helpers
  share their names, "linked first" would not do (a library member pulled in later resolves to the last archive);
  they live *inside* the FPU C library, and the link check (8.4 c) reads the linker's map (which archive member
  defined each helper) instead of the symbol names.
- **The C library**: picolibc compiled a second time with `-m68881` for the FPU build (`libc-fpu.a`, and `libc-zl-fpu.a`
  for ZEXL programs such as `zenith-web-js`). **It does not build today** (review B B1: 232 of 686 sources fail,
  because `machine/m68k/machine/fenv.h` includes `machine/fenv-fp.h`, which `tools/libc-vendor.sh` did not copy, and
  libm's `fdlibm.h` includes `fenv.h`): the missing m68k header is vendored from picolibc 1.8.10 (or written), and the
  vendoring script learns the `-m68881` include set. libm's arithmetic then uses the FPU, but picolibc's `sqrt`/`sqrtf`
  are fdlibm's integer loops and `fabs` is bit work: the FPU build gives them FSQRT and FABS (QuickJS calls `sqrt`,
  `fabs`, `floor`, `trunc`, `round`); tinystdio's number conversions (`__dtoa_engine`, `__atod_engine`) are integer
  code and gain nothing (review B S9). Build time only; nothing new on any disk but the FPU programs themselves.
- **libzt** (the kit's shared library) stays soft-float and is shared by both builds: its interface has no float or
  double (*read*: `display/zt/zt.h`), arguments travel on the stack in both conventions, and it never touches the FPU,
  so an FPU program's registers survive calls into it. Its imports from the program (`malloc`, `free`, `calloc`,
  `realloc`) return no double, and its callbacks take and return none (*verified* by review B). A build check keeps
  it so (8.4).
- **Every object of an FPU program must be an FPU object** (review B S2): objects carry no float-ABI mark (`readelf
  -A` shows none), and a soft-float function that only passes or returns a float calls no `__*df3`, so a mixed link
  is invisible by symbols. NetSurf has such functions across files (`browser_window_get_scale`,
  `html_canvas_measure_text` called from the canvas binding, `svgtiny_parse_length`). So the FPU objects are compiled
  with `-frecord-gcc-switches` in a tree of their own (`$(NSB)-fpu`), and the check requires `-m68881` in every input
  object and archive member.

### 8.4 Checks at every build

- `tools/check-fpu.sh`: (a) the kernel and every object assembled from a `.S` file contain no FPU opcode outside the
  allowed list (`gfpu.S`'s functions, the FPSP parts, the FPU start code and signal entry); C compiled with
  `-msoft-float` is trusted to emit none (scanning whole soft programs would raise false alarms: jump tables sit in
  `.text`, and a table word between $F200 and $F3FF disassembles as an FPU instruction, review B S7; the FPU builds use
  `-fno-jump-tables` so that (b) can scan them); (b) FPU programs contain none of the instructions a 040/060 lacks (FScc, FDBcc,
  FTRAPcc, FINT/FINTRZ, the transcendentals, FMOVECR, FMOD/FREM, FSCALE, FGETEXP/FGETMAN, packed operands, extended
  immediates, FMOVEM.L immediates of several registers, dynamic FMOVEM lists), so the FPSP is entered only for data;
  (c) in FPU programs every float-returning helper came from the FPU C library (the linker map) and every input was
  built with `-m68881` (the recorded switches); (d) libzt's exports return no floating point: the export list has no
  types, so prototypes are generated with `gcc -aux-info` over `zt.h` and libz's header and a `float`/`double` return
  is refused. Found on opcode bits, as `check-68020-60.sh` does; the existing 64-bit multiply check runs on FPU builds too.

### 8.5 What is built twice: `zenith-web-js` only

`zenith-web-js-fpu` (`ports/netsurf/netsurf.mk`: the same objects compiled with `-m68881` instead of `-msoft-float`,
`libc-zl-fpu.a` with its conversion helpers, `-fexcess-precision=standard -fno-jump-tables -frecord-gcc-switches`,
every NetSurf rule (libraries, core, the JavaScript core, the front end, SVG, audio) per float ABI, the import list
`libzt-lua.imp.ld` regenerated from `libc-zl-fpu.a`, crt0-zl's FPU variant; mkzexe's libgcc exemption list learns
the new helpers' names, which live in the C library and are compiled `-ffixed-a5`). Other candidates later, each measured first: `zenith-lua`,
`zenith-view`/image decoders with float maths, the TrueType rasteriser (D51) if it uses floats, the player's resampler.
Not the base system: no tool in `/bin` gains from it.

## 9. Packaging and choosing the build (*proposed*)

- **The files**: `/bin/zenith-web-js` stays the soft build (every machine). The FPU build is
  `/usr/lib/fpu/zenith-web-js` (one directory for every future FPU build: `/usr/lib/fpu/NAME`).
- **The package** (decision 2): a separate package `zenith-web-js-fpu` (depends on `zenith-web-js`) that the user
  installs on an FPU machine (2 MB more on disk only there), *or* the FPU build inside `zenith-web-js` itself (2 MB more
  on every machine, nothing to choose). Recommended: the separate package; zpkg learns no CPU condition in this step
  (a manifest field "needs an FPU" would be a frozen format growth, later if more FPU packages come).
- **Choosing at run time** (revised after review B S5): the choice is made *before* the 2 MB load wherever possible.
  `zenith-web`'s own switch to JavaScript (`zweb.c` OTHER, a `sys_spawn` and its own `return 0`, *not* D18's exit
  hand-over) asks first: `fpu(FPU_INFO)` says usable (or "FPSP needed", which the FPU build's start loads), the FPU
  build exists, is executable and carries the same build stamp as the soft one (a version skew after `zpkg -S
  zenith-web-js` alone is refused: zpkg's dependencies are minimum versions only); then it starts the FPU build, and
  sizes its memory check (`ask_handover`, now `stat(OTHER)`) by the file it actually starts. The launchers' entries
  and the desktop start `zenith-web`, so the usual path loads one program. A `zenith-web-js` typed in a shell runs the
  soft build and, at the start of `main`, makes the same choice: it spawns the FPU build with its arguments, streams
  and terminal and exits with D18's hand-over (`sys_exit_handing`), so a shell or init sees the job end only when the
  browser does; if the spawn fails (two copies briefly need 2 MB + 320 KB more), the soft build carries on itself. The
  helper `fpu_prefer(path)` lives in the C library's shared part (LIBZ_SHARED, so the ZEXL browser and every later FPU
  program have the same one). `ZENIX_NOFPU=1` in the environment forces the soft build (for comparisons and as an
  escape hatch).
- **The FPSP file from the start code** (review B M1): reading the 56 KB part and calling `FPU_LOAD` happens before the
  C library is up, in a small C pre-main using raw system calls; code without floating point emits no FPU instruction,
  so it is safe to run before `FPU_ON`.
- The FPU build refuses to run where the FPU is not usable (5.3): a disk moved from an Apollo 1260 machine to a stock
  A1200 still runs the soft build, and the FPU build named directly says why it will not start.

## 10. Tests (*proposed*)

### 10.1 Programs

- **`fputest`** (a test program in `tools/tests/`, built as an FPU program): every FPU operation gcc emits for 8.1's
  flags (add, sub, mul, div, sqrt, compares, conversions to and from int, long long, float) on a fixed pseudo-random
  set of 100,000 operand pairs, compared bit for bit with libgcc's soft-float routines linked into the same program
  under other names (objcopy `--prefix-symbols`; declared with integer return types, since they return in D0/D1);
  denormal, infinity, NaN, signed-zero and out-of-range conversion cases separately, with the expected answers written
  in (a 68881's OPERR result and the soft routine's differ by design). On a 040/060 this exercises the FPSP part (denormals); on the PiStorm Emu68's JIT.
- **`fputorture`**: N processes (8 and 24), each loading its own pattern into FP0-FP7, FPCR (rounding modes differ per
  process) and FPSR, then looping: a chain of operations whose exact result is known, a `yield`/`sleep`/pipe round
  trip with a non-FPU partner process, then all eight registers and the control registers compared with the expected
  values. 60 s; any difference names the process, the register and the round. Run alone (one FPU user: no saving ever)
  and mixed. On the 060 also a non-FPU process that executes one FPU instruction: killed with the line of 5.7, the
  others unaffected.
- **Signals mid-calculation**: an FPU process with a SIGALRM handler (`alarm` every tick) that itself computes with
  FP0/FP1 and changes FPCR's rounding; the main loop's long chain (with double-to-int conversions, whose FPCR window
  the signals hit) must give the same result as a run without signals; a handler that `longjmp`s out leaves the
  rounding the `setjmp` saw.
- **Exceptions**: an FPU process enables divide-by-zero in FPCR and divides by zero: killed 139 with "an FPU
  exception: divide by zero"; a second FPU process running at the same time finishes with correct registers; an FPU
  process started afterwards finds the FPU reset.
- **Exit while owner**: an FPU process ends while it owns the FPU; the next FPU process starts with a reset FPU (all
  registers NaN or 0 as its CPU's reset gives, FPCR 0 before the start code sets precision).
- **FPSP safety** (040 and 060 separately, protection on and off): an FPU instruction with a denormal operand at an
  address outside the process (the kernel's memory, another process's) is killed 139 with "an FPU operand outside its
  memory", and a marker word at that address is unchanged; the same as a write (FMOVE to memory of a value that needs
  the package); a denormal operand in its own memory, in a message window and in a shared-memory hold gives the right
  answer (5.6's rule). The kernel stack's high-water mark is reported.
- **The package is really entered** (review B S6): `FPU_INFO` (or a debug line) gives a count of package entries, and
  the 040/060 tests require it above 0; the new FPU configs set FS-UAE's `fpu_softfloat` and its log is checked (FS-UAE
  is not yet proven to raise vector 55 for denormals by default; zfpux's right denormal answer does not prove the
  package ran).
- **The 060's DFP**: an FPU process, a non-FPU process, the FPU process again, many times (review A B1's case); a ZINE
  take-over while the FPU process lives; an exit and a kill while DFP is set.
- **Stepping**: zdb single-steps over an FPU instruction that enters the package (denormal operand) on the 040 and the
  060 (review A S3).
- **Preemption inside the package**: a denormal-heavy FPU loop and a second process; the second still gets its share,
  and Ctrl-C ends the loop (review A S4).
- **A stray on a 6888x** (unprotected, lazy): a non-FPU test process with one hand-written FPU instruction that
  divides by zero with traps enabled, while an FPU owner computes: the stray is killed, the owner's registers survive
  (review A S1's path).
- **Unchanged behaviour**: a soft-float program still never makes the call and pays nothing; `FPU_ON` on a machine
  without an FPU answers -ENODEV and the FPU build exits 126 with its line; an older kernel's -ENOSYS likewise.
- **ZINE**: D57's guest tests (part `f`: two FPU guests keep their registers) and the take-over FPU tests (`zfpux`,
  `zfpu`) pass unchanged; a take-over session started while an FPU process owns the FPU leaves that process's
  registers as they were (`fputorture` running across a `zine -t` session).
- **The browser**: the D90 corpus (`tools/tests/browser/modern/`) gives the same results in `zenith-web-js` and
  `zenith-web-js-fpu` in FS-UAE's three FPU machines, then on the PiStorm; the chooser starts the FPU build where
  usable and the soft one with `ZENIX_NOFPU=1`.

### 10.2 Machines

- FS-UAE (headless, `tools/run-test.sh`'s slots): **68020 + 68881** and **68030 + 68882** (new configs
  `fsuae/fpu/a1200-020-881.fs-uae`, `a1200-030-882.fs-uae`, protection on the 030 one), **68040 + FPU** and **68060 +
  FPU** (the existing `fsuae/zine/a1200-040fpu.fs-uae`, `a1200-060fpu.fs-uae`, with protection on), and the plain
  68020 without FPU (the soft path and the refusals). Registered in `tools/check.sh` (fast mode: no test pairs with
  the PC's clock).
- Real hardware, scarce, so only with a build ready for it: the PiStorm (Emu68: `fputest`, `fputorture`, the corpus,
  the cracktro's speed) and the Apollo 1260's 68060 (the FPSP part, DFP). Speeds are said only from these.
- Host side: the hash pinning and refusals of the new parts in `tools/kmod-host-test.sh` (as D68's).

## 11. Size

| Part | Estimate (*proposed*; measured at the build, the budget lines raised in the commit) |
|---|---|
| `schedule`: one test instead of two, the call | about 0 |
| `gfpu.S`: `fpu_take`, `fpu_flush`, `fpu_sync`, the DFP helper and its shadow test in `schedule`, the boot probe, the stray path of 5.5 | +250-400 bytes (on today's 172) |
| `SYS_fpu` (`FPU_INFO`, `FPU_ON`, `FPU_LOAD` through the generalised loader) | +250-400 |
| D68's loader made general (a second part, its pin) | +100-200 (dbg.c) |
| exit, ZINE take-over/resume and `zine_bad`, exception lines (the names of vectors 48-55, 60), the stubs in exc_c's trace list, the return-to-user path for the package | +200-350 |
| `guest_call`'s own allocation removed (it uses `FPU_ON`'s function) | -100 |
| **resident total** | **about +0.8 to +1.3 KB** of the RAM floppy's 11,160 bytes left (the vector stubs, call-outs and the 040 unwinding are in the parts, not resident) |
| `/lib/fpu/fpsp040.kmod`, `fpsp060.kmod` | about 42 and 56 KB on the root disk; in memory only on a real 040/060 after an FPU program ran |
| per FPU process | 116-328 bytes of kernel heap |
| `zenith-web-js-fpu` | about the soft build's 1.97 MB (inline FPU instructions replace calls; the soft-float routines go), measured at its first build |

## 12. Frozen and claimed (in docs/claims.md and docs/frozen-interfaces.md, a commit of their own first)

The system call `fpu` 104, its ops 0-2 and their answers, `FPU_INFO`'s bits and kind numbers; the files
`/lib/fpu/fpsp040.kmod`, `/lib/fpu/fpsp060.kmod`; the place `/usr/lib/fpu/NAME` for FPU builds and the environment
variable `ZENIX_NOFPU`; the package name `zenith-web-js-fpu`; the exit status 126 and the line of an FPU build that may
not run; the kill lines' wording ("an FPU exception: ...", "an FPU instruction without fpu(FPU_ON)", "an FPU operand
outside its memory"). D16's "faults have no handlers" is unchanged. `struct sigframe` is unchanged.

## 13. The expected gain, and measuring it first

- **The cracktro** (`modplayer.js` `mix`): per output frame and channel about ten floating-point operations in the
  interpreter (a compare of the position, `pos | 0`, a Float32Array read, the volume multiply, `out[k] +=` with its
  float conversions, the peak compare, the position add), plus about twelve per frame for the stereo pass. Review B
  counted the soft-float calls of the inner loop: about 11 per sample and channel (`__floatsidf` + `__gedf2`,
  `__fixdfsi`, two `__extendsfdf2`, `__muldf3`, two `__adddf3`, `__truncdfsf2`, `__floatsidf` + `__ltdf2`, `__gtdf2`),
  each a function of 50-150 68k instructions, against about 25 bytecodes, 3 property reads and 2 typed-array
  accesses. (QuickJS-ng's own "is it an int" test, `double_is_int32`, is 64-bit integer bit work, not soft-float.)
  With the FPU every double-to-int becomes three FPCR accesses (two writes, serialising on the 060); their cost on
  Emu68 is unknown. Measured today on the PiStorm: 11,000-16,000 frames a second of script time
  (knowledge base `amiga/zenix-d90-modern-web.md`); needed 11,025 (now) or 22,050.
- *Proposed estimate*: soft-float is a third to a half of the mixer's script time (the rest is QuickJS's interpreter:
  dispatch, property reads, typed-array checks). With the FPU (on Emu68 an FPU instruction becomes one or two ARM
  floating-point instructions) that part almost vanishes: **about 1.3 to 2 times the frames a second, so roughly
  15,000-30,000**. 11 kHz then has a clear margin; 22 kHz becomes possible but is not promised. Whole pages with
  JavaScript gain the same way where they compute with numbers (layout's own maths in NetSurf is fixed-point and does
  not change).
- On a real 68060 and a 68030 + 68882 the gain for float-heavy code is far larger (a soft-float double add is hundreds
  of cycles on a 68020/030, an FADD a few on the 060's pipelined FPU), but those machines' interpreters are slower
  overall; said only once measured there.
- **Measure before building the kernel part** (step 0, section 14): today a *single* FPU process is already safe in
  practice on the PiStorm (no other Zenix process touches the FPU, D57 12.3's remark), so a hard-float
  `zenith-web-js-fpu` started by hand there, without any kernel change, gives the real number. Its start code skips the
  call while the kernel lacks it (`-ENOSYS` accepted in this experimental build only, never merged that way). It
  holds only while no ZINE guest runs (today's K3 resets the FPU when a guest leaves the CPU). If the gain is small,
  the partner can stop or re-order D105 before the kernel work.
- **The speed rule** (CLAUDE.md: speed is judged on real 68k CPUs, never Emu68 alone; review B S8): the PiStorm figure
  decides only whether the cracktro gets its 11/22 kHz; the claim "the FPU makes Zenix programs faster" is made only
  from the Apollo 1260's 060. Step 0 can measure the 060 too, without kernel work, if the experimental build calls
  today's `GUEST_ON` (it switches the 060's FPU on and keeps its state eagerly); its side effects (page 0 readable,
  address 4 written while it runs) are checked first, and the cracktro's 8-bit samples should not reach denormals
  (there is no FPSP for it then). Proposed as an option, not required.

## 14. The order of work and the estimate (my own hours)

| Step | What | Hours |
|---|---|---|
| 0 | the FPU build of `zenith-web-js` (8.1-8.5: the vendored `fenv-fp.h`, `libc-zl-fpu.a`, the conversion helpers with their host test, every NetSurf rule per float ABI, the regenerated import list, crt0-zl's FPU variant, `tools/check-fpu.sh` on opcode bits and the linker map), `fputest`; run by the partner on the PiStorm: `fputest` and the cracktro's frames a second, soft against FPU | 8-12 (4-6 in revision 1; review B S10) |
| 1 | the kernel: `fpu_kind`, lazy `fpu_take`, `SYS_fpu` (`FPU_INFO`, `FPU_ON`), exit, take-over, exceptions as faults, DFP on the 060, eager-when-protected if decided, guests moved onto it; claims, frozen, architecture.md, limits.md; one kernel code review | 7-10 |
| 2 | the FPSP parts: the call-out files with checked memory access, the vector stubs, mkkmod and the loader generalised, `FPU_LOAD`, the stack depth measured | 10-15 |
| 3 | the user side: the signal entry, setjmp, `fpu_prefer` and `zenith-web`'s chooser, the package `zenith-web-js-fpu`, the man pages (`zenith-web-js`, a new `fpu(2)`-style page in the system call list) | 3-5 |
| 4 | the tests of 10.1 on the four FS-UAE FPU machines, `make check`; then the PiStorm and the 060 by the partner | 8-12 |
| | **total** | **about 40-55 hours** |

## 15. The next hardware steps this decision opens (*proposals only*, each its own note and approval)

The rule for all of them is the decision's: the kernel owns and arbitrates the part, a process reaches it only through
a claimed interface with checks, and a machine without the part runs the same program as before.
- **The blitter for programs** (copies and fills in chip RAM, a font's text, a picture's scaling on OCS/AGA): today
  only displayd drives it, through D69's checked records on MMU machines. Proposal: programs never touch the blitter;
  they send blit requests to displayd (or the kernel's D69 checker), which checks every byte read and written lies in
  memory the caller owns (D69's rule extended from "the server's chip RAM" to "the caller's chip RAM given to the
  server") and queues them with its own. Safety: the same checker as D69; no new kernel power.
- **The Copper for programs** (raster effects, split screens, a demo's colour bars in a window or a full screen):
  through D55's screens and D69's checked Copper lists: a program hands a list for *its own* screen; the kernel or
  displayd checks each instruction (only colour and the screen's own display registers, waits inside the screen's
  lines, no DMA, interrupt or blitter registers), as D69 does for displayd's lists. A full-screen program gets a
  screen of its own while it is in front.
- **Paula's DMA** (the four sound channels, already shared by sndd, D40): a program that wants a channel's raw DMA
  (a tracker player with its own mixing, 8-bit samples straight from chip RAM) gets a channel *lease* from sndd with
  its samples in chip RAM it owns; sndd writes the channel's registers after checking the sample's address and length
  lie in that memory. No program writes Paula's registers.
- **The 68060's and 68040's caches and MOVE16** for bulk copies: already the kernel's (D37); a `memcpy` using MOVE16
  in libz for 16-aligned blocks is a user-mode choice with no safety question (MOVE16 is unprivileged).
- **A chip-RAM vs fast-RAM choice for programs** (blits and sound need chip RAM): the existing memory call's flags,
  made consistent with the leases above.
- **SIGFPE/SIGSEGV/SIGBUS handlers** (D16 today: faults have no handlers): a separate decision; would let an FPU
  program catch an enabled FP exception.
- **The AGA chipset's extra modes and the PiStorm's RTG** are D62/D63/D65's already.

## 16. Decisions

**Decided 2026-12-18 by the main session (delegated by the partner's "programs use the machine's hardware", decisions.md;
recorded as delegated decisions):** 1 eager-when-protected: **yes**; 2 a separate package `zenith-web-js-fpu`: **yes**;
3 step 0 first: **yes, as a measurement build only** (run from `/tmp` on the PiStorm, nothing installed, nothing ships
without the kernel part); 4 both FPSP parts: **yes**; 5 the Apollo 1260 at step 0: **not now** (it needs the partner at
the machine; asked separately). The questions as they were put:


1. **Isolation on a 68030/68040 with protection on** (5.7): eager-when-protected (complete isolation, a little time on
   those machines; recommended) or lazy everywhere (faster there; a hand-written program could disturb another's FP
   registers, never its memory).
2. **Packaging** (9): a separate package `zenith-web-js-fpu` (recommended) or both builds in `zenith-web-js`.
3. **Step 0 first** (13): build the FPU browser and measure it on the PiStorm before the kernel work (recommended:
   about 5 hours, and it tells whether D105 pays for the cracktro).
4. **The FPSP parts' scope** (6): both 040 and 060 now (recommended: the Apollo 1260 is a 060 and the 040 is FS-UAE's
   test machine), or the 060 only first (the 040 part is the one needing the explicit unwinding of 5.6).
5. **Measuring the 060 at step 0** (13): also run the experimental FPU browser on the Apollo 1260 through today's
   `GUEST_ON` (a real-68k figure before the kernel work, as CLAUDE.md's speed rule asks), or wait for step 1.
   Recommended: yes, if its side effects check out; it costs the partner one more hardware run.

## 17. Review (2026-12-18, two independent reviews of revision 1)

Review A looked at the kernel's correctness and safety (sections 3-7), review B at the build, packaging and tests
(8-14); each was given only this note and the code, and checked them against the code, the manuals and Emu68's source
(B also by compiling QuickJS-ng, picolibc and test files with gcc 16.1). Everything below is folded into revision 2.

**Taken (review A):**
- B1 (blocker): the 060's DFP is now tested in `schedule` on its own, not only inside `fpu_take` (an owner coming
  back after a non-FPU process would have been killed); every kernel touch of the FPU clears DFP first; the kernel never
  runs FNOP, and why that is safe; `_real_fpu_disabled` defined; section 3's "DFP set at reset" corrected (it is
  cleared at reset; AmigaOS sets it). 5.2, 5.5.
- B2 (blocker): the 040 package's memory routines have no failure return, so the checked call-outs unwind explicitly
  to the stub's recorded stack pointer; the 060's own failure protocol is used there. 5.6, test in 10.1.
- S1: a stray process's FPU exception on a 6888x/040 saves the owner's registers before the reset (with a boot-recorded
  idle frame); a stray can also set the owner's FPCR enables. 5.5, 5.7, test.
- S2: `GUEST_ON` uses an internal function without the FPSP requirement (its answer is frozen); the reversal of D57
  K3 review A3's eager choice is said, with where its guarantees still hold; guests reach the FPSP once loaded. 5.3.
- S3: the stubs' addresses join `exc_c`'s supervisor-trace list; `_real_trace`/`_real_trap` go to the debugger's path.
  5.5, test.
- S4: the package's way back to user mode checks `need_resched` and signals. 5.5, test.
- S5: the address rule is "exactly what the process's own instruction could reach" (message windows, shm holds,
  granted chip RAM, a guest's page 0), with two ways to do it and a recommendation. 5.6.
- S6: `zine_bad` checks the FPSP part after a take-over; the part has no writable data (ZINE's blob-written hooks
  become constants); section 2 and 6 now name D65's card drivers as the other kernel code that arrives later.
- S7: every exit into `exc_common` is on an unwound stack; the stack-depth wording corrected (`KSP_SLACK` is the
  switch's 64 bytes, not headroom; 192 bytes of package locals plus frame). 5.5, 5.6.
- Minor, all taken: the stub's S-bit and owner test; 5.5's "only when enabled" true only on 6888x and Emu68; the
  040 unimp frame is 52 bytes; the 060 implements FINT/FINTRZ; 8.2's exponent claim corrected (with PREC = double the
  exponent is rounded too; only FSGLMUL/FSGLDIV keep the extended one); the boot probe runs one FPU instruction first,
  is gated on AttnFlags, tests Emu68 first, and the 6888x area is always 216 + 112; `fpu_sync` FRESTOREs the frame back,
  a debugger write flushes, the reset after a debugger hold; `GUEST_ON`'s failure path clears the owner; the switch's
  test count restated; `longjmp` restores FPCR.

**Taken (review B):**
- B1 (blocker): picolibc's m68k `fenv.h` needs `fenv-fp.h`, which was never vendored: 232 of 686 sources fail with
  `-m68881`. Vendored or written, and `FE_DFL_ENV` gives the double-precision FPCR. 8.2, 8.3.
- B2 (blocker): the libgcc plan rewritten: the default multilib's helpers contain FINTRZ/FMOVECR/FScc; only the
  float-*returning* helpers differ in ABI (`__floatdidf` and three more; `__fixdfdi` was wrongly listed); they become
  Zenix's own GPL-2 C inside the FPU C library (libgcc's source is GPL-3 and not here); the link check reads the
  linker map, since the names are the same. 8.3, 8.4.
- S1: `-fexcess-precision=standard` for FPU objects (FSGLMUL/FSGLDIV on wider operands). 8.2.
- S2: every input object must be an FPU object (`-frecord-gcc-switches`, a separate build tree, the check); NetSurf has
  float-returning functions across files. 8.3.
- S3, S4: picolibc's `setjmp` saves no FP registers (the FPU build gets its own, with FPCR); the signal entry is
  assembly, saves FP0/FP1 and the control registers and loads the default FPCR for the handler. 5.9.
- S5: the chooser matched to the code: `zweb.c` spawns and returns (no D18 hand-over), so the choice is made in
  `zenith-web` before the load; a typed `zenith-web-js` uses `sys_exit_handing`, falls back on spawn failure, checks
  a build stamp against version skew; the helper lives in the C library's shared part. 9.
- S6: the tests require a count of package entries above 0, and FS-UAE's `fpu_softfloat` in the new configs. 10.1.
- S7: the opcode scan is limited to the FPU builds (built `-fno-jump-tables`), the kernel and `.S` objects; soft C is
  trusted to its compiler flag. 8.4.
- S8: the gain's mechanism restated with B's count of 11 soft-float calls per sample and channel; the FPCR cost of
  double-to-int named; the speed rule (real 68k, not Emu68 alone) and a way to measure the 060 at step 0; step 0's
  "no ZINE guest" condition. 13, decision 5.
- S9: FSQRT/FABS for `sqrt`/`fabs`; tinystdio's conversions gain nothing. 8.3.
- S10: step 0 is 8-12 hours, the total about 40-55. 14.
- Minor, all taken: the FPSP loader before the C library (a raw pre-main); fputest's soft routines declared with
  integer returns and the out-of-range cases given expected answers; check (d) with generated prototypes; mkzexe's
  libgcc list learns the new helpers.

**Confirmed by the reviews** (no change): `-m68020-60 -m68881` emits nothing a 040/060 lacks in QuickJS-ng (with the
browser's own flags), all of picolibc and the test files; `-ffixed-a5` and `-fno-jump-tables` do not conflict with
hard float; the calling-convention facts (FP0 vs D0/D1 returns, stack arguments in both, FP2-FP7 callee-saved); libzt
has no float in its interface or callbacks; QuickJS's text is about the same size hard-float (543,485 against 547,555
bytes); `fpu_owner` is only touched with interrupts masked; exit clears the owner before the free; no preemption
inside the package; VBR is restored first at a ZINE resume; FSAVE before FMOVEM cannot fault; the 060's null test at
byte 2 and the 6888x frame sizes; Emu68's FSAVE/FRESTORE/FMOVEM behaviour; 104 is the next free system call.

**Rejected**: nothing. One point needed a choice between the reviews: A said PREC = double also rounds the exponent
(MC68881UM 6.1.4's note, checked: it does, except FSGLMUL/FSGLDIV), B's M5 said the exponent range stays wider in
registers; A is right per the manual, and B's remaining point (a denormal result is rounded twice) is kept.

## 18. Step 2 as built (2026-12-31)

A real 68040 or 68060 now does every FPU instruction a 68881 has, in Zenix's own FPU programs and in AmigaOS programs in
a window (`zine -w`, `-g`). Sections 5.5, 5.6 and 6 hold, but for this:

- **The files:** `kernel/fpsp.h` (the parts' header, the vector stubs, the ways out), `fpsp040.S` and `fpsp060.S` (the
  packages' call-outs), `fpspmod.c` (their C half). `/lib/fpu/fpsp040.kmod` is 42,324 bytes (39,632 in memory),
  `fpsp060.kmod` 56,084 (55,864), both in base with Motorola's licences. `dbg.c`'s `kmod_load` takes any of the three
  parts by its pin (`kmod_pin`), `kmod_bad` sums the loaded ones after a ZINE session. The kernel grew by about 520 bytes.
- **On a ZenixFS root too** (2027-01-01): `kernel-zfs` was built without the parts, so a 68060 on a PiStorm card had no
  package; the same files now fit both kernels (D68 section 4). `fpu-test.sh sp40z sp60z` runs the checks with it.
- **Who loads it:** the first FPU program after a start: an FPU build's start code (`crt0-zl.S`), the browser's JavaScript,
  `bench`, and ZINE before a guest starts (`user/fpupart.h`). `FPU_LOAD` a second time does nothing.
- **Operands (5.6) without MOVES:** with protection on the kernel asks the program's own tree where an access of its goes
  (`mmu_ops->phys`, with the write permission) and copies there; an operand over a page's edge asks for both pages before
  a byte moves. The answer is the same as MOVES's and no fault fix-up in `exc_c` is needed. Without protection: the
  `user_ok_call_*` checks.
- **The 68040's failure** (`f_fail`): the registers and the stack as the CPU's frame came, the FPU's state dropped, and
  an access error's frame (format 7) in place of it, so the usual fault line follows "an FPU operand outside its memory".
  For a guest the access is marked a locked one, which its handler never retries.
- **A frame the package does not know** (`fpsp_fmt_error`) unwinds the same way. The review found it: a program whose
  first FPU instruction is one the 68040 lacks leaves a null frame, and `exc_common` would have read the program's D0 as
  the CPU's frame (a panic). *read* from the manual (9.7, the null state) and the package; Amiberry runs that
  instruction itself, so `spnull` only checks that nothing worse happens.
- **The way back** (`fsp_ret`) also does the queued keyboard and serial work (`kwork`), not only the switch and signals.
- **The count of entries:** `fpu(FPU_INFO, 1)`, for the tests.
- **Known, left:** a 2-byte line-F instruction that is no FPU one, in the last 2 bytes of a program's memory, is reported
  as an operand outside it (the package reads 4).

**Which emulator (*verified*).** The packages compute with the FPU, so they need its 80 bits and the exact FSAVE frames.
FS-UAE 3.2.35 runs the missing instructions itself unless `fpu_no_unimplemented` is set; then it has 53 bits (1995 stored as
packed decimal came out with a wrong last digit), or, with `fpu_softfloat`, wrong sums (2^3 became about 2^137). Amiberry
with `fpu_softfloat` gives sin(1), e and arctan(1) right to the last bit. Its 8.5.0 leaves FPTEMP empty when a 68040's
store underflows, where the manual's table 9-16 has the number, so a denormal is stored as 0; fixed in its source on
2026-12-25, and all is right with 8.6.1. `tools/fpu-test.sh sp40 sp60` therefore runs in Amiberry (`ZENIX_AMIBERRY`: another
one than the installed).

**Tests:** `fputorture`'s `sp` (six answers, the entries counted), `spnull`, `spmem` (a read and a write of another process's
memory: killed, the memory unchanged), `spsig` (two processes always in the package, one with a signal every tick: every
answer right, both get their share), the older checks beside them, and `zfpux` in a window (38 instructions). Stepping with
zdb over such an instruction is not tested. **Next:** the Apollo 1260's 68060, and the PiStorm posing as a 68060.

**Emu68:** its FPU registers have 64 bits, too few for the packages' own sums (its session saw sin(700) = -3.6e30 with
another package, 2026-12-31). It does FSIN, the logarithms and packed decimal itself and they never trap by default, so
the package is not asked for them; posing as a 68060 it lets FScc, FMOVECR, FMOD, FSCALE and the like trap, which are safe.
Its session ran 25eac1f1 so in its simulator (2026-12-31): `zfpux`'s 38 answers right, `spmem`, `spsig` and the rest as here.
It first stopped the kernel: Emu68 had left FPIAR at an earlier instruction, so the package decoded the wrong one and jumped
into its own table (mended in its 8abf2ee9). The packages trust FPIAR, which a real CPU sets at the trap (MC68060UM 6.5.1);
an Emu68 posing as a 68060 needs that mend.
