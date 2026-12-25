#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Recursion against the 68k's small stacks (audit 2026-12-24, desktop-03, -04 and section 6: two parsers of outside
data called themselves without a limit on a 16 KB stack, and no test saw it, because every parser test runs on the PC
with 8 MB). This compiles the desktop's code for the 68k with gcc's -fstack-usage and -fcallgraph-info, finds every
group of functions that can call itself (a cycle in the call graph) and holds each against tools/stack-limits.tab:

    FILE FUNCTION LEVELS STACK   # why the depth is bounded, and where the code says so

FUNCTION is any member of the cycle, LEVELS the depth the code itself allows (its counter), STACK the bytes of the
smallest stack it runs on (the Makefile's STACK_name, 16384 by default). The check fails when
  - a cycle is not in the file (new recursion: give it a counter and a line, or take the recursion out), or
  - LEVELS x the cycle's frames + the deepest chain of calls below it + ABOVE is more than STACK, or
  - a line of the file names no cycle any more (taken out: delete the line).
ABOVE (3072 bytes; 1024 in the display server, which has no kit over it) stands for what is on the stack before the
code is reached (main, the kit's loop, a callback). The deepest chain of calls under every file is held against its
program's stack the same way, recursion or not.
The call graph has no calls through pointers, so a cycle through a callback is not seen: those are few and named in
the file's comments. Frames are those of -Os, the flags the desktop is built with.

usage: tools/stack-check.py [-v] [-o DIR]      (CC: the cross compiler, default as the Makefile's)
"""
import glob, os, re, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ABOVE = 3072
UNITS = ["display/*/*.c", "net/mail/*.c", "net/cal/*.c", "user/libz*.c", "user/cfgfile.c", "user/arc*.c"]
# the stacks (the Makefile's STACK_name; 16384 where nothing is said), by the start of a file's path
STACKS = {"display/server/": 8192, "display/ztools/pdf": 24576, "display/ttf/": 8192, "user/": 65536}
# ... and what is above the code looked at: the display server and the helpers have no kit and no callbacks over them
ABOVES = {"display/server/": 1024, "display/ttf/": 1024}
SKIP = ("display/test/", "display/dev/", "display/intro/")     # (tests, examples, the intro: no outside data)
FLAGS = ("-m68020-60 -msoft-float -ffreestanding -fno-builtin -nostdlib -Os -w -fno-strict-aliasing -fno-common "
         "-DZENITH -Iuser -Idisplay -Idisplay/zt -Idisplay/lib -Idisplay/img -Idisplay/office -Idisplay/server "
         "-Idisplay/ttf -Idisplay/ztools -Idisplay/zenith -Iuser/miniz/shim -Iuser/miniz -Iports/ahiru/upstream/core "
         "-DDIW_V=0x2c -DFMT_PNG -Inet -Inet/fx -Inet/mail -Inet/cal -Inet/http -Ikernel -Icrypto -fstack-usage -fcallgraph-info=su -c").split()

def cc():
    if os.environ.get("CC68K"):
        return os.environ["CC68K"]
    r = subprocess.run(["make", "-s", "-C", ROOT, "--eval", "print-cc:\n\t@echo $(TOOLPREFIX)gcc", "print-cc"], capture_output=True, text=True)
    return r.stdout.strip().splitlines()[-1] if r.returncode == 0 and r.stdout.strip() else "m68k-elf-gcc"

def main():
    verbose = "-v" in sys.argv
    out = sys.argv[sys.argv.index("-o") + 1] if "-o" in sys.argv else None
    tmp = None
    if not out:
        tmp = tempfile.TemporaryDirectory(prefix="zenix-stack.")
        out = tmp.name
    os.makedirs(out, exist_ok=True)
    comp = cc()
    # (the console's width table is made by the build: kernel/cwidth.h includes it)
    subprocess.run(["make", "-s", "-C", ROOT, "BUILD=" + out, os.path.join(out, "conwidth.h")], capture_output=True)
    files = sorted(f for g in UNITS for f in glob.glob(os.path.join(ROOT, g)))
    files = [os.path.relpath(f, ROOT) for f in files]
    files = [f for f in files if not f.startswith(SKIP)]
    def build(f):
        o = os.path.join(out, f.replace("/", "_")[:-2] + ".o")
        r = subprocess.run([comp] + FLAGS + ["-I" + out, f, "-o", o], cwd=ROOT, capture_output=True, text=True)
        return f, o[:-2] + ".ci", r.returncode
    with ThreadPoolExecutor(max_workers=4) as ex:
        built = list(ex.map(build, files))
    nobuild = [f for f, _, rc in built if rc]
    size, edges, unit_of, label = {}, {}, {}, {}
    for f, ci, rc in built:
        if rc or not os.path.exists(ci):
            continue
        loc = {}
        lines = open(ci, errors="replace").read().splitlines()
        for line in lines:
            m = re.match(r'node: \{ title: "([^"]+)" label: "([^"]+)"', line)
            if not m:
                continue
            t, lab = m.groups()
            name = lab.split("\\n")[0]
            key = f + ":" + name if ":" in t else name       # (a static stays its file's)
            loc[t] = key
            b = re.search(r"(\d+) bytes", lab)
            if b:                                            # (a definition: its frame)
                size[key] = int(b.group(1)) + 4              # (+ the return address)
                unit_of[key] = f
                label[key] = name
        for line in lines:
            m = re.match(r'edge: \{ sourcename: "([^"]+)" targetname: "([^"]+)"', line)
            if m:
                a, b = m.groups()
                edges.setdefault(loc.get(a, a), set()).add(loc.get(b, b))
    # the cycles (Tarjan, without recursion of its own)
    index, low, on, stack, sccs, n = {}, {}, set(), [], [], 0
    for root in list(size):
        if root in index:
            continue
        work = [(root, iter(sorted(edges.get(root, ()))))]
        index[root] = low[root] = n; n += 1; stack.append(root); on.add(root)
        while work:
            v, it = work[-1]
            for w in it:
                if w not in size:
                    continue
                if w not in index:
                    index[w] = low[w] = n; n += 1; stack.append(w); on.add(w)
                    work.append((w, iter(sorted(edges.get(w, ())))))
                    break
                if w in on:
                    low[v] = min(low[v], index[w])
            else:
                work.pop()
                if work:
                    low[work[-1][0]] = min(low[work[-1][0]], low[v])
                if low[v] == index[v]:
                    c = []
                    while True:
                        w = stack.pop(); on.discard(w); c.append(w)
                        if w == v:
                            break
                    if len(c) > 1 or v in edges.get(v, ()):
                        sccs.append(sorted(c))
    scc_of = {v: i for i, c in enumerate(sccs) for v in c}
    limits, fails, used = [], 0, set()
    lf = os.path.join(ROOT, "tools/stack-limits.tab")
    for ln, line in enumerate(open(lf), 1):
        w = line.split("#")[0].split()
        if not w:
            continue
        if len(w) != 4:
            print("FAIL tools/stack-limits.tab:%d: FILE FUNCTION LEVELS STACK wanted" % ln); fails += 1; continue
        limits.append((w[0], w[1], int(w[2]), int(w[3]), ln))
    lim_of = {}
    for i, c in enumerate(sccs):
        for k, (lfile, fn, lev, stk, ln) in enumerate(limits):
            if any(label[v] == fn and unit_of[v] == lfile for v in c):
                lim_of[i] = (lev, stk, ln); used.add(k)
    # the deepest chain from each function down: its frame and its deepest callee's; a cycle entered from outside
    # costs its levels x its frames, then the deepest chain out of it (a cycle inside a cycle's callees too)
    sys.setrecursionlimit(20000)
    memo = {}
    def out_of(members):
        best = 0
        ms = set(members)
        for x in members:
            for w in edges.get(x, ()):
                if w in size and w not in ms:
                    best = max(best, cost(w))
        return best
    def cost(v):
        if v in memo:
            return memo[v]
        memo[v] = 0                     # (never met again on the way down: a cycle is one node here)
        if v in scc_of:
            c = sccs[scc_of[v]]
            r = lim_of.get(scc_of[v], (1, 0, 0))[0] * sum(size[x] for x in c) + out_of(c)
            for x in c:
                memo[x] = r
        else:
            r = size[v] + out_of([v])
        memo[v] = r
        return r
    rows = []
    for i, c in enumerate(sccs):
        frames = sum(size[v] for v in c)
        deepest = out_of(c)
        lim = lim_of.get(i)
        names = ", ".join("%s(%d)" % (label[v], size[v]) for v in c)
        unit = unit_of[c[0]]
        if not lim:
            print("FAIL %s: recursion without a line in tools/stack-limits.tab: %d bytes a level (+ %d below): %s" %
                  (unit, frames, deepest, names)); fails += 1
            continue
        ab = min([ABOVES[k] for k in ABOVES if unit.startswith(k)] or [ABOVE])
        need = lim[0] * frames + deepest + ab
        rows.append((unit, need, lim, frames, deepest, names))
        if need > lim[1]:
            print("FAIL %s: %d levels x %d bytes + %d below + %d above = %d, more than the stack's %d: %s" %
                  (unit, lim[0], frames, deepest, ab, need, lim[1], names)); fails += 1
    # every chain of calls, recursion or not: the deepest under each file against the stack its program has
    tops = {}
    for v in size:
        u = unit_of[v]
        if cost(v) > tops.get(u, (0, ""))[0]:
            tops[u] = (cost(v), label[v])
    for u, (c, fn) in sorted(tops.items()):
        stk = max([STACKS[k] for k in STACKS if u.startswith(k)] or [16384])
        if verbose and c > 4096:
            print("  deepest %-30s %6d + %d of %6d  from %s" % (u, c, ABOVE, stk, fn))
        ab = min([ABOVES[k] for k in ABOVES if u.startswith(k)] or [ABOVE])
        if c + ab > stk:
            print("FAIL %s: the chain of calls under %s is %d bytes + %d above, more than the stack's %d" % (u, fn, c, ab, stk)); fails += 1
    for k, (lfile, fn, lev, stk, ln) in enumerate(limits):
        if k not in used:
            print("FAIL tools/stack-limits.tab:%d: %s %s is in no cycle any more: delete the line" % (ln, lfile, fn)); fails += 1
    if verbose:
        for unit, need, lim, frames, deepest, names in sorted(rows):
            print("  %-28s %2d x %5d + %5d + %d = %6d of %6d  %s" % (unit, lim[0], frames, deepest, ABOVE, need, lim[1], names[:150]))
    for f in nobuild:
        print("FAIL %s does not compile with the check's flags (tools/stack-check.py FLAGS)" % f); fails += 1
    if not fails:
        print("PASS %d files, %d functions, %d cycles, each within its stack (tools/stack-limits.tab)" % (len(files) - len(nobuild), len(size), len(sccs)))
    return 1 if fails else 0

if __name__ == "__main__":
    sys.exit(main())
