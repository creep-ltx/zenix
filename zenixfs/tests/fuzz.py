#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""A long fuzz run of ZenixFS's library, check and repair on the PC (audit 2026-12-24, round 2).

  python3 zenixfs/tests/fuzz.py [-r ROUNDS] [-s SEED] [-k] [--busy]

Builds zenixfs-tool with AddressSanitizer and UBSan, makes two volumes (1 KB and 4 KB blocks) with a tree of files,
directories, links and a file of many extents, and for each round damages a copy: one to three of its blocks that carry
the format's header (superblock, commit records, map pages, tree nodes and leaves, old copies too) get a few bytes
changed - in the header's fields, in the item headers, in a commit record's numbers, anywhere - and, three times of
four, their checksum made right again, so that the structure checks and not the checksum must stop the damage. Then:

  fsck, ls -l of the tree, cat of some files, a file written (put), repair, fsck again, salvage

each with a time limit. A crash (a sanitizer report, a signal), a hang (20 s; 60 s for salvage) and a repair that says
"clean" on a volume that then fails fsck are counted. A repair that refuses is right; so is a mount that fails.
One job at a time: it waits while the load is above 16 (not with --busy) or less than 6 GB of memory is available;
the program under test may take 2 GB at most. -k keeps each failure's image in $TMPDIR/zenixfs-fuzz-failures."""
import argparse
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ZD = os.path.dirname(HERE)
ENV = dict(os.environ, ASAN_OPTIONS="detect_leaks=0:allocator_may_return_null=1:hard_rss_limit_mb=2000", UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1")


def csum(b):
    s = 0x5A4E4653
    for (w,) in struct.iter_unpack(">I", b[4:]):
        s = (((s << 1) | (s >> 31)) + w) & 0xFFFFFFFF
    return s


def mem_gb():
    for l in open("/proc/meminfo"):
        if l.startswith("MemAvailable:"):
            return int(l.split()[1]) // (1024 * 1024)
    return 99


def run(tool, *a, timeout=20):
    try:
        p = subprocess.run([tool, *a], capture_output=True, text=True, errors="replace", env=ENV, timeout=timeout, stdin=subprocess.DEVNULL)
    except subprocess.TimeoutExpired:
        return None, ""
    return p.returncode, p.stdout + p.stderr


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-r", type=int, default=1000)
    ap.add_argument("-s", type=int, default=1)
    ap.add_argument("-k", action="store_true")
    ap.add_argument("--busy", action="store_true")
    a = ap.parse_args()
    T = tempfile.mkdtemp(prefix="zfsfuzz.")
    tool = os.path.join(T, "zenixfs-tool")
    r = subprocess.run(["gcc", "-std=gnu11", "-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-o", tool,
                        os.path.join(ZD, "tools/zenixfs-tool.c"), os.path.join(ZD, "tools/zenixfs-carve.c"), os.path.join(ZD, "zenixfs.c"),
                        os.path.join(ZD, "host/zdev.c")], capture_output=True, text=True)
    if r.returncode:
        sys.exit("build failed: " + r.stderr[-2000:])
    rnd = random.Random(a.s)
    src = os.path.join(T, "src")
    os.makedirs(os.path.join(src, "d1", "d2"))
    for i in range(150):
        open(os.path.join(src, f"f{i:03d}.txt"), "wb").write(rnd.randbytes(rnd.choice([0, 5, 100, 190, 200, 3000])))
    for i in range(40):
        open(os.path.join(src, "d1", f"g{i}"), "wb").write(rnd.randbytes(rnd.choice([10, 5000])))
    open(os.path.join(src, "d1", "d2", "big"), "wb").write(rnd.randbytes(300000))
    open(os.path.join(src, "put-me"), "wb").write(b"new" * 3000)
    bases = []
    for bs in (10, 12):
        img = os.path.join(T, f"base{bs}.img")
        for cmd in (["mkfs", img, "6" if bs == 10 else "16", "-b", str(bs)], ["put", img, "-r", src, "/t"], ["ln", img, "/t/f001.txt", "/t/sym"],
                    ["ln", img, "-h", "/t/f002.txt", "/t/hard"], ["rm", img, "/t/f003.txt"], ["mkdir", img, "/t/empty"]):
            rc, o = run(tool, *cmd)
            if rc:
                sys.exit(f"base volume: {cmd}: {o}")
        d = open(img, "rb").read()
        B = 1 << bs
        blocks = [n for n in range(len(d) // B) if d[n * B + 4:n * B + 6] == b"ZB" or n == 0]
        bases.append((d, B, blocks))
    n = dict(crash=0, hang=0, lie=0, mount_refused=0, fsck_clean=0, fsck_problems=0, repaired=0, repair_refused=0)
    first = []
    keep = os.path.join(os.environ.get("TMPDIR", "/tmp"), "zenixfs-fuzz-failures")
    img = os.path.join(T, "fz.img")
    out = os.path.join(T, "out")
    t0 = time.time()

    def fail(kind, rd, what, o):
        n[kind] += 1
        if len(first) < 8:
            first.append(f"round {rd} ({what}): {kind}\n" + "\n".join(o.splitlines()[-20:]))
        if a.k:
            os.makedirs(keep, exist_ok=True)
            shutil.copy(img, os.path.join(keep, f"{kind}-s{a.s}-r{rd}.img"))

    for rd in range(a.r):
        if not rd % 50:
            waited = 0
            while (os.getloadavg()[0] > 16 and not a.busy) or mem_gb() < 6:
                if not waited % 600:
                    print(f"load above 16 or less than 6 GB of memory available at round {rd}: waiting", flush=True)
                time.sleep(10)
                waited += 10
        base, B, blocks = bases[rd % 2]
        d = bytearray(base)
        what = []
        for _ in range(rnd.choice([1, 1, 2, 3])):
            blk = rnd.choice(blocks) if rnd.random() < 0.9 else rnd.randrange(len(d) // B)
            o = blk * B
            typ = d[o + 6]
            for _ in range(rnd.choice([1, 1, 2, 4])):
                k = rnd.randrange(6)
                if k == 0:
                    at = rnd.randrange(4, 32)                 # the header: magic, type, level, self, generation, counts
                elif k == 1:
                    at = 32 + rnd.randrange(0, 64)            # the first item headers / a commit record's or the superblock's numbers
                elif k == 2:
                    nitems = struct.unpack_from(">H", d, o + 24)[0]
                    at = 32 + 16 * rnd.randrange(max(1, min(nitems, (B - 32) // 16))) + rnd.randrange(16)
                elif k == 3:
                    at = rnd.randrange(B - 300, B)            # item bodies at the block's end (inodes, extents, names)
                else:
                    at = rnd.randrange(4, B)
                v = rnd.choice([0, 1, 0xFF, 0x7F, 0x80, rnd.randrange(256), d[o + at] ^ (1 << rnd.randrange(8)), (d[o + at] + 1) & 255])
                if rnd.random() < 0.3:                         # a whole 32-bit number
                    at = min(at & ~3, B - 4)
                    struct.pack_into(">I", d, o + at, rnd.choice([0, 1, 0xFFFFFFFF, 0x7FFFFFFF, len(d) // B, len(d) // B - 1, rnd.randrange(1 << 32),
                                                                 rnd.randrange(len(d) // B)]))
                else:
                    d[o + at] = v
            if rnd.random() < 0.75:
                struct.pack_into(">I", d, o, csum(bytes(d[o:o + B])))
            what.append(f"blk{blk}(type {typ})")
        open(img, "wb").write(d)
        what = ",".join(what)
        steps = [("fsck", ["fsck", img], 20), ("ls", ["ls", img, "-l", "/t"], 20), ("ls2", ["ls", img, "-l", "/t/d1/d2"], 20),
                 ("cat", ["cat", img, "/t/d1/d2/big"], 20), ("cat2", ["cat", img, "/t/f010.txt"], 20), ("stat", ["stat", img, "/t/sym"], 20),
                 ("put", ["put", img, os.path.join(src, "put-me"), "/t/new-file"], 20), ("rm", ["rm", img, "/t/f020.txt"], 20),
                 ("repair", ["repair", img], 60), ("fsck-after", ["fsck", img], 20)]
        if rd % 10 == 0:
            shutil.rmtree(out, ignore_errors=True)
            steps.append(("salvage", ["salvage", img, out], 60))
        repaired_clean = False
        for name, cmd, tmo in steps:
            rc, o = run(tool, *cmd, timeout=tmo)
            if rc is None:
                fail("hang", rd, what + " " + name, "")
                break
            if rc < 0 or rc > 100 or "Sanitizer" in o or "runtime error" in o:
                fail("crash", rd, what + " " + name, o)
                break
            if name == "fsck":
                n["mount_refused" if rc and "problem" not in o else "fsck_clean" if rc == 0 else "fsck_problems"] += 1
            if name == "repair":
                repaired_clean = rc == 0
                n["repaired" if rc == 0 else "repair_refused"] += 1
            if name == "fsck-after" and repaired_clean and rc != 0:
                fail("lie", rd, what + " repair said done, fsck then not clean", o)
        if rd and not rd % 500:
            print(f"{rd} rounds, {time.time() - t0:.0f} s: {n}", flush=True)
    print(f"zenixfs-fuzz: {a.r} rounds, seed {a.s}: {n}")
    for f in first:
        print(f)
    bad = n["crash"] + n["hang"] + n["lie"]
    shutil.rmtree(T, ignore_errors=True)
    print("zenixfs-fuzz: " + ("PASS" if not bad else f"FAIL ({bad})"))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
