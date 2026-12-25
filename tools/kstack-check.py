#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""The kernel stack's budget, the build's part (audit 2026-12-24 K-07): every process has a 4 KB kernel stack, only a
guard word found an overflow afterwards, and the documents' "about 2.1 KB deepest" had grown to about 2.9 KB unseen:
single frames of 656 and 1,660 bytes had come in.

  tools/kstack-check.py BUILD            the gate (the Makefile's kernel.bin rule): no frame over FRAME_MAX
  tools/kstack-check.py BUILD --chains   also the deepest chain the call graph allows (a report, not a gate)

Reads the call graphs gcc wrote beside the kernel's objects (BUILD/*.ci: -fcallgraph-info=su, each function's frame
and its calls; the Makefile's rule for kernel/*.c). The gate fails the build when a function's frame is bigger than
FRAME_MAX bytes and is not listed in BIG with its reason: a path buffer or a work area belongs in a kernel block
(kmalloc) or the caller's, not on a 4 KB stack.

How deep the stack really goes is measured, not derived: every kernel stack carries marks (kernel/proc.c ks_marks),
the kernel says so in its log when a process used over three quarters, and that line fails any emulator test
(tools/serial-tap.py). The call graph alone cannot bound it: it holds chains that never happen (every kind of file's
close below every open, a service loaded inside the load of a service), which --chains prints with their sum so a
reader can judge them. What --chains cannot follow it says:
 - calls through a table (mmu_ops->x, the debugger's part, proc_load's fill): every function the table's sources
   name for that member;
 - a graphics card's driver and a module's entry are code outside the kernel: CARD_ALLOW bytes;
 - schedule() ends a chain (the process sleeps there; others run on their own stacks), except that a killed process
   ends in it: proc_exit's own chain is added once on top of the deepest way to schedule();
 - recursion: only what RECURSION names, with its depth.
"""
import glob
import os
import re
import sys

FRAME_MAX = 450                 # bytes of one function's frame
BIG = {                         # the frames allowed to be bigger, each with its reason
    "kernel/chips.c:cwrite": "the checked Copper write's work area; the display server's own system call, three calls deep",
    "kernel/syscall.c:sys_path2": "two paths copied in (rename, link, symlink): the hot path of those calls, two calls deep",
}
KSTACK = 4096
GUARD = 16                      # the guard words at the stack's bottom (proc.c)
MARGIN = 256                    # must stay free below the deepest chain
TRAP = 60 + 4 + 8               # trap0_entry: d0-d7/a0-a6, the block's address, the CPU's frame
IRQ_ENTRY = {"irq1_c": 16 + 4 + 8, "irq2_c": 60 + 4 + 8, "irq3_c": 16 + 8, "irq5_c": 16 + 8}
CALL = 4                        # the return address of each call
CARD_ALLOW = 384                # a card driver's or a module's code under one of its calls
ASM = {"switch_to": 48}         # assembly the graph has no frame for (others: 16)
ASM_DEFAULT = 16
# recursion that is bounded by the code: function -> how many frames of it at most
RECURSION = {"kernel/proc.c:prio_set": 9}       # (depth < 8 in prio_set)
# what an interrupt that cut into kernel code never calls (only on the way back to user mode: main.c irq2_c)
NESTED_SKIP = {"kwork", "schedule", "sig_deliver", "resched", "proc_exit", "stack_fail", "sched_tick"}
# boot-only and never on a process's kernel stack (pid 0's 8 KB boot stack; the panic path stops the machine)
ROOT = "syscall_c"


def load(build):
    size, calls, indirect = {}, {}, {}
    for f in sorted(glob.glob(os.path.join(build, "*.ci"))):
        for line in open(f, errors="replace"):
            m = re.match(r'node: \{ title: "([^"]+)" label: "([^"]*)"', line)
            if m:
                s = re.search(r"\\n(\d+) bytes", m.group(2))
                if s:
                    size[m.group(1)] = int(s.group(1))
                continue
            m = re.match(r'edge: \{ sourcename: "([^"]+)" targetname: "([^"]+)" label: "([^"]*)"', line)
            if m:
                if m.group(2) == "__indirect_call":
                    indirect.setdefault(m.group(1), []).append(m.group(3))
                else:
                    calls.setdefault(m.group(1), set()).add(m.group(2))
    return size, calls, indirect


def tables():
    """member -> functions, from the sources' designated initialisers (.member = function)"""
    t = {}
    for name, files in (("mmu", ["kernel/mmu.c"]), ("dbg", ["kernel/dbgmod.c", "kernel/dbg.c"])):
        d = t.setdefault(name, {})
        for f in files:
            for m in re.finditer(r"\.(\w+)\s*=\s*&?(\w+)", open(f).read()):
                d.setdefault(m.group(1), set()).add(m.group(2))
    return t


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("-")]
    verbose = True
    build = args[0] if args else "build"
    size, calls, indirect = load(build)
    if ROOT not in size:
        sys.exit(f"kstack-check: no call graph in {build} (the kernel's objects are built with -fcallgraph-info=su)")
    over = sorted(((v, k) for k, v in size.items() if v > FRAME_MAX and k not in BIG), reverse=True)
    for v, k in over:
        print(f"kstack-check: {k}: a frame of {v} bytes on the 4 KB kernel stack (over {FRAME_MAX}): put its buffer in a "
              f"kernel block, or list it in tools/kstack-check.py with the reason")
    for k in BIG:
        if k not in size or size[k] <= FRAME_MAX:
            print(f"kstack-check: {k} is listed as a big frame and is none any more: take it off the list")
            over.append((0, k))
    top = sorted(((v, k) for k, v in size.items()), reverse=True)[:3]
    print("kstack-check: " + ("FAILED" if over else "no frame over %d bytes but the %d listed" % (FRAME_MAX, len(BIG))) +
          "; the biggest: " + ", ".join(f"{k.split(':')[-1]} {v}" for v, k in top))
    if "--chains" not in sys.argv:
        sys.exit(1 if over else 0)
    tab = tables()
    bad = []

    def name_of(fn):                    # a table names a function; the graph may know it as file:name (static)
        if fn in size:
            return [fn]
        return [k for k in size if k.endswith(":" + fn)] or [fn]

    for src, labels in indirect.items():
        for lab in labels:
            f, ln, col = lab.rsplit(":", 2)
            try:
                text = open(f).read().splitlines()[int(ln) - 1]
            except (OSError, IndexError):
                bad.append(f"{src}: an indirect call at {lab}: no such source line")
                continue
            got = None
            best = None
            for m in re.finditer(r"(\w+)->(\w+)\s*\(", text):
                if best is None or abs(m.start() - int(col)) < abs(best.start() - int(col)):
                    best = m
            if best and best.group(1) == "mmu_ops":
                got = [n for fn in tab["mmu"].get(best.group(2), ()) for n in name_of(fn)]
            elif best and best.group(1) in ("dbgm", "o") and f.endswith("dbg.c"):
                got = [n for fn in tab["dbg"].get(best.group(2), ()) for n in name_of(fn)] or ["@card"]
            elif best and best.group(1) in ("cops", "cardcon"):
                got = ["@card"]
            elif re.search(r"\bdbg_(\w+)\s*\(", text):
                got = []
                for m in re.finditer(r"\bdbg_(\w+)\s*\(", text):
                    got += [n for fn in tab["dbg"].get(m.group(1), ()) for n in name_of(fn)]
                got = got or ["@card"]          # (the debugger's part: a module)
            elif re.search(r"\bfill\s*\(", text):
                got = name_of("fill_fs") + name_of("fill_mem")
            elif "card_entry_fn" in text or "dbgops *(*)" in text:
                got = ["@card"]
            if not got:
                bad.append(f"{src}: an indirect call at {lab} that kstack-check.py cannot follow: {text.strip()[:70]}")
                continue
            calls.setdefault(src, set()).update(got)
    size["@card"] = CARD_ALLOW

    def fsize(n):
        if n in size:
            return size[n] * RECURSION.get(n, 1)
        return ASM.get(n, ASM_DEFAULT)

    def depths(root, skip=frozenset(), leaf=frozenset()):
        """the deepest chain below root -> (bytes, chain); schedule and the names in leaf end a chain"""
        memo, path = {}, []

        def d(n):
            if n in memo:
                return memo[n]
            if n in path:
                if n not in RECURSION:
                    bad.append("recursion kstack-check.py does not know: " + " -> ".join(path[path.index(n):] + [n]))
                return 0, []
            path.append(n)
            best, chain = 0, []
            if n not in leaf:
                for c in sorted(calls.get(n, ())):
                    if c in skip or c == n:
                        continue
                    v, ch = d(c)
                    if v + CALL > best:
                        best, chain = v + CALL, ch
            path.pop()
            memo[n] = (fsize(n) + best, [n] + chain)
            return memo[n]
        return d(root)

    # the deepest chain that ends in schedule() and the deepest that does not
    full, chain = depths(ROOT, leaf={"schedule"}, skip={"proc_exit"})

    def to_sched(root):
        memo = {}

        def d(n, seen):
            if n == "schedule":
                return fsize(n), [n]
            if n in memo:
                return memo[n]
            if n in seen:
                return None
            best = None
            for c in sorted(calls.get(n, ())):
                if c == "proc_exit" or c == n:
                    continue
                r = d(c, seen | {n})
                if r and (best is None or r[0] > best[0]):
                    best = r
            memo[n] = (fsize(n) + CALL + best[0], [n] + best[1]) if best else None
            return memo[n]
        return d(root, frozenset())

    ts = to_sched(ROOT)
    pe, pchain = depths("proc_exit", leaf={"schedule"})
    exits = (ts[0] + CALL + pe, ts[1] + ["(killed: ends here)"] + pchain) if ts else (0, [])
    # a process's end reached directly (SYS_exit, a fault's exit): proc_exit's chain below syscall_c's frame
    direct = (fsize(ROOT) + CALL + pe, [ROOT] + pchain)
    worst = max([(full, chain), exits, direct], key=lambda x: x[0])
    nested, ntext = 0, []
    for r, entry in IRQ_ENTRY.items():
        v, ch = depths(r, skip=NESTED_SKIP)
        nested += entry + v
        ntext.append(f"{r} {entry} + {v}")
    total = TRAP + worst[0] + nested
    room = KSTACK - GUARD - total
    for b in sorted(set(bad)):
        print("kstack-check: " + b)
    if verbose or room < MARGIN or bad:
        print("kstack-check: the deepest chain:")
        for n in worst[1]:
            print(f"    {fsize(n) if not n.startswith('(') else '':>5}  {n}")
        print("kstack-check: an interrupt of every level on top: " + ", ".join(ntext))
    print(f"kstack-check: the kernel stack's deepest chain {worst[0]} bytes ({len(worst[1])} frames) + the entry's {TRAP}"
          f" + interrupts {nested} = {total} of {KSTACK - GUARD}; {room} free (at least {MARGIN})")
    sys.exit(1 if over else 0)


if __name__ == "__main__":
    main()
