#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""The names an ext2 server remembers (kernel/ext2.c nc) against a model of the tree: names made, removed, renamed,
looked up before they exist and after they are gone, folders whose number the next one gets.
    HOSTDISK=IMAGE tools/ext2-names.py FSD-HOST SEED STEPS     (an empty volume; one line, status 0 when all agree)"""
import random, subprocess, sys
fsd, seed, steps = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
R = random.Random(seed)
NAMES = ["n%d" % i for i in range(70)] + ["a-longer-name-of-23-ch%d" % i for i in range(8)] + \
        ["one-byte-too-long-to-be-kept%d" % i for i in range(6)]
root = {}               # name -> dict (a folder) or [number] (a file)
def folders(d=root, p=""):
    yield p, d
    for n, x in d.items():
        if isinstance(x, dict) and p.count("/") < 2: yield from folders(x, p + "/" + n)
cmds, want = ["mount"], []
serial = 0
def do(c, w): cmds.append(c); want.append((c, w))
def look(p, d, n):
    x = d.get(n)
    do("stat %s/%s" % (p, n), "missing" if x is None else "dir" if isinstance(x, dict) else x[0])
for _ in range(steps):
    fs = list(folders())
    p, d = R.choice(fs)
    n, op = R.choice(NAMES), R.random()
    x = d.get(n)
    if op < .45: look(p, d, n); continue
    if op < .60:
        if x is None: serial += 1; d[n] = [serial]; do("symlink %d %s/%s" % (serial, p, n), 0)     # its text is its number
        else: do("symlink 0 %s/%s" % (p, n), -17)
    elif op < .70:
        if x is None: d[n] = {}; do("mkdir %s/%s" % (p, n), 0)
        else: do("mkdir %s/%s" % (p, n), -17)
        if isinstance(d[n], dict): do("same %s/%s/.. %s/." % (p, n, p), 1)      # a new folder with an old one's number
    elif op < .80: do("unlink %s/%s" % (p, n), -2 if x is None else -21 if isinstance(x, dict) else 0); isinstance(x, list) and d.pop(n)
    elif op < .88:
        ds = [k for k, v in d.items() if isinstance(v, dict)]
        if not ds: continue
        n = R.choice(ds)
        if d[n]: do("rmdir %s/%s" % (p, n), -39)
        else:
            for k in R.sample(NAMES, 3): look(p + "/" + n, d[n], k)     # names not there, then the folder goes
            d.pop(n); do("rmdir %s/%s" % (p, n), 0)
    else:
        q, e = R.choice(fs)
        m = R.choice(NAMES)
        y = e.get(m)
        if isinstance(x, dict) and isinstance(y, list): continue
        if x is None: w = -2
        elif isinstance(x, dict) and e is not d: w = -18
        elif x is y: w = 0
        elif isinstance(y, dict): w = -21
        else: w = 0; d.pop(n); e[m] = x
        do("rename %s/%s %s/%s" % (p, n, q, m), w)
        look(p, d, n); look(q, e, m)
        continue
    look(p, d, n)
def all_(d=root, p=""):
    for n in NAMES: look(p, d, n)
    for n, x in d.items(): isinstance(x, dict) and all_(x, p + "/" + n)
all_()
# a link's own text is read, not where it leads: lstat for the kind, readlink for which one it is
run = []
for c in cmds:
    if c.startswith("stat "): run += ["l" + c, "readlink " + c[5:]]
    elif c.startswith("same "): run += ["lstat " + x for x in c.split()[1:]]
    else: run.append(c)
out = subprocess.run([fsd], input="\n".join(run) + "\n", capture_output=True, text=True).stdout.splitlines()
out = [l for l in out if l.split(" ")[0] in ("lstat", "readlink", "symlink", "mkdir", "unlink", "rmdir", "rename")]
i = bad = 0
for c, w in want:
    g = out[i].split(" "); i += 1
    if c.startswith("stat "):
        l = out[i].split(" "); i += 1
        got = "missing" if g[2] == "-2" else "dir" if g[2] == "0" and g[6].startswith("4") else int(l[3]) if g[2] == "0" and len(l) == 4 else " ".join(g + l)
    elif c.startswith("same "): got = int(g[2] == "0" and g[4] == out[i].split(" ")[4]); i += 1
    else: got = int(g[2])
    if got != w:
        bad += 1
        if bad < 6: print("ext2-names: %s: %s, should be %s" % (c, got, w))
print("ext2-names: %d requests, %d wrong" % (len(want), bad + (i != len(out))))
sys.exit(bad != 0 or i != len(out))
