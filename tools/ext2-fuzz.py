#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""A long fuzz run of the ext2 code on the PC (audit 2026-12-24 FS-03): damaged images, aimed at the structures.

  tools/ext2-fuzz.py [-r ROUNDS] [-s SEED] [-t fsck|fsd|both] [-k]

Builds fsck.ext2 and the ext2 server (tools/host/fsd-host.c) with AddressSanitizer and UBSan, makes three small
volumes with mke2fs (revision 0, modern 1 KB blocks, modern 4 KB blocks: files with indirect blocks, a directory
of 300 names, slow and fast symbolic links, hard links), and for each round damages a copy in one to four places
chosen from: a superblock field, a group descriptor field, a field or a block pointer of an inode in use, an entry
of an indirect block, a directory entry's lengths or inode number, a bitmap bit, a few random bytes of the tables.
The values are the ones that hurt: 0, 1, all ones, the sign bit, one more or less, the superblock's, the group
table's, a bitmap's or the inode table's block, another file's block, the first block past the volume.

  fsck:  fsck.ext2 -n, then -y until it stops repairing (at most 3 runs). A crash (a sanitizer report, an exit
         status other than 0, 1, 4, 8), a hang (30 s), a refusal ("nothing was changed") that changed the image, and
         a repair after which the PC's e2fsck finds more to do than before are counted.
  fsd:   the server mounts the image and reads every file, lists, writes, removes, renames, links and truncates.
         A crash, a hang, and a changed superblock geometry or group table place are counted.

One job at a time (memory and the PC's other work): it waits while the load is above 16 (not with --busy) or less
than 6 GB of memory is available; a program under test may take 2 GB at most (hard_rss_limit_mb). -k keeps the images
of every failure in the scratch folder ($TMPDIR). Exit 0 when nothing was counted."""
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
ROOT = os.path.dirname(HERE)
CF = "-m32 -D_FILE_OFFSET_BITS=64 -DZHOST -DFSD -std=gnu11 -O1 -g -Wall -Wno-format-truncation".split()
SAN = "-fsanitize=address,undefined -fno-omit-frame-pointer".split()
ENV = dict(os.environ, ASAN_OPTIONS="detect_leaks=0:allocator_may_return_null=1:hard_rss_limit_mb=2000", UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1")


def mem_gb():
    for l in open("/proc/meminfo"):
        if l.startswith("MemAvailable:"):
            return int(l.split()[1]) // (1024 * 1024)
    return 99

FSD_SCRIPT = """mount
ls /
ls /idx
stat /idx/n7
open /idx/n9 r
read %1 0 100
open /big r
read %2 0 70000
read %2 280000 30000
open /huge r
read %3 0 4096
read %3 5000000 4096
readlink /fast
readlink /slow
open /slow r
lsat / 12
lsat /idx 24
lsat /idx 1028
bmap /big @T@/runs
open /new wc
write %5 0 @5000
write %5 300000 @9000
mkdir /nd
symlink /x/y /nd/s
symlink /a/very/long/target/that/does/not/fit/in/the/sixty/bytes/of/an/inode/xxxxxxxx /nd/t
link /idx/n8 /nd/h
unlink /nd/s
unlink /nd/t
unlink /nd/h
rmdir /nd
unlink /idx/n3
rename /idx/n4 /idx/m4
rename /idx/n5 /big
open /idx/n10 wt
write %6 0 @70000
close %6
unlink /idx/n10
open /huge w
write %7 6000000 @3000
open /huge wt
unlink /hard
unlink /fast
unlink /slow
mkdir /lost+found/x
ls /idx
copy /big2 /copy
sync
quit
"""


def sh(*a, **k):
    k.setdefault("stdin", subprocess.DEVNULL)         # (e2fsck asks on a terminal when it meets some damage, -n or not)
    return subprocess.run(a, capture_output=True, text=True, errors="replace", **k)


def e2fsck(img):
    """e2fsck -fn's count of things left to fix (it can take long, or for ever, on a badly made-up image: then None)"""
    try:
        r = sh("e2fsck", "-fn", img, timeout=20)
    except subprocess.TimeoutExpired:
        return None, ""
    return (0 if r.returncode == 0 else max(1, sum(r.stdout.count(x) for x in ("? no", "ignored")))), r.stdout


def build(T):
    src = lambda *n: [os.path.join(ROOT, x) for x in n]
    for out, files in (("fsck", ("user/fsck_ext2.c", "tools/host/hostdisk.c", "kernel/ext2.c")),
                       ("fsd", ("tools/host/fsd-host.c", "tools/host/hostdisk.c", "kernel/ext2.c"))):
        r = sh("gcc", *CF, *SAN, "-o", os.path.join(T, out), *src(*files))
        if r.returncode:
            sys.exit("build failed: " + r.stderr[-2000:])


def bases(T):
    src = os.path.join(T, "src")
    os.makedirs(os.path.join(src, "idx"))
    os.makedirs(os.path.join(src, "d1", "d2", "d3"))
    rnd = random.Random(7)
    for i in range(1, 301):
        open(os.path.join(src, "idx", f"n{i}"), "w").write(str(i) * (i % 7))
    open(os.path.join(src, "big"), "wb").write(rnd.randbytes(330000))        # double indirect at 1 KB blocks
    open(os.path.join(src, "big2"), "wb").write(rnd.randbytes(90000))
    with open(os.path.join(src, "huge"), "wb") as f:                           # sparse: holes, the far indirect blocks
        f.write(b"head" * 300); f.seek(5000000); f.write(b"tail" * 2000)
    open(os.path.join(src, "d1", "d2", "d3", "deep"), "w").write("deep")
    os.symlink("/etc/motd", os.path.join(src, "fast"))
    os.symlink("/a/very/long/target/that/does/not/fit/in/the/sixty/bytes/of/an/inode/xxxxxxxx", os.path.join(src, "slow"))
    os.link(os.path.join(src, "big2"), os.path.join(src, "hard"))
    out = []
    for name, opts, size in (("rev0", ["-E", "revision=0", "-b", "1024", "-N", "512"], "3M"),
                             ("plain", ["-b", "1024", "-N", "512"], "3M"),
                             ("plain4k", ["-b", "4096", "-N", "512"], "8M"),
                             ("groups", ["-b", "1024", "-N", "512", "-g", "1024"], "5M")):   # several groups, backups
        p = os.path.join(T, name + ".img")
        r = sh("mke2fs", "-q", "-F", "-t", "ext2", *opts, "-d", src, p, size)
        if r.returncode:
            sys.exit("mke2fs: " + r.stderr)
        out.append(Vol(open(p, "rb").read()))
    return out


class Vol:
    """what a damage needs to know of a (good) volume"""

    def __init__(self, data):
        self.data = data
        d = data
        sb = d[1024:2048]
        self.bs = 1024 << struct.unpack_from("<I", sb, 24)[0]
        self.ninodes, self.nblocks = struct.unpack_from("<II", sb, 0)
        self.first = struct.unpack_from("<I", sb, 20)[0]
        self.bpg = struct.unpack_from("<I", sb, 32)[0]
        self.ipg = struct.unpack_from("<I", sb, 40)[0]
        rev = struct.unpack_from("<I", sb, 76)[0]
        self.isize = struct.unpack_from("<H", sb, 88)[0] if rev else 128
        self.ngroups = (self.nblocks - self.first + self.bpg - 1) // self.bpg
        self.gdt = (self.first + 1) * self.bs
        self.groups = [struct.unpack_from("<III", d, self.gdt + g * 32) for g in range(self.ngroups)]
        self.itb = (self.ipg * self.isize + self.bs - 1) // self.bs
        self.inodes = []                                    # (number, byte offset) of the inodes in use
        self.dirblocks, self.indblocks, self.datablocks = [], [], []
        per = self.bs // 4
        for g, (bb, ib, it) in enumerate(self.groups):
            for i in range(self.ipg):
                if d[ib * self.bs + i // 8] >> (i % 8) & 1:
                    ino = g * self.ipg + i + 1
                    off = it * self.bs + i * self.isize
                    mode, = struct.unpack_from("<H", d, off)
                    if not mode:
                        continue
                    self.inodes.append((ino, off))
                    blk = struct.unpack_from("<15I", d, off + 40)
                    if mode & 0xF000 not in (0x4000, 0x8000) and not (mode & 0xF000 == 0xA000 and struct.unpack_from("<I", d, off + 28)[0]):
                        continue
                    tgt = self.dirblocks if mode & 0xF000 == 0x4000 else self.datablocks
                    tgt += [b for b in blk[:12] if 0 < b < self.nblocks]

                    def ind(b, lv):
                        if not 0 < b < self.nblocks:
                            return
                        self.indblocks.append(b)
                        for e in struct.unpack_from(f"<{per}I", d, b * self.bs):
                            if lv > 1:
                                ind(e, lv - 1)
                            elif 0 < e < self.nblocks:
                                tgt.append(e)
                    if ino != 7:
                        for lv in (1, 2, 3):
                            ind(blk[11 + lv], lv)

    def blockno(self, r):
        """a block number that hurts"""
        g = r.randrange(self.ngroups)
        bb, ib, it = self.groups[g]
        c = r.randrange(16)
        if c == 0: return 0
        if c == 1: return self.first                        # the superblock
        if c == 2: return self.first + 1                    # the group table
        if c == 3: return bb
        if c == 4: return ib
        if c == 5: return it + r.randrange(self.itb)
        if c == 6: return self.nblocks                      # the first block past the volume
        if c == 7: return self.nblocks - 1
        if c == 8: return r.choice([0xFFFFFFFF, 0x80000000, 0x7FFFFFFF, self.nblocks + r.randrange(1 << 20)])
        if c == 9 and self.dirblocks: return r.choice(self.dirblocks)
        if c == 10 and self.indblocks: return r.choice(self.indblocks)
        if c == 11: return self.first + g * self.bpg        # a group's start (a superblock copy, or data)
        if c == 12: return self.first + g * self.bpg + 1
        if c in (13, 14) and self.datablocks: return r.choice(self.datablocks)   # another file's block
        return r.randrange(self.nblocks)

    def number(self, r, old, width):
        top = (1 << (8 * width)) - 1
        return r.choice([0, 1, top, top >> 1, (top >> 1) + 1, (old + 1) & top, (old - 1) & top, (old * 2) & top, old // 2,
                         r.randrange(top + 1), r.randrange(1 << r.randrange(1, 8 * width)), old ^ (1 << r.randrange(8 * width))])

    def damage(self, r):
        d = bytearray(self.data)
        what = []

        def put(off, width, v):
            struct.pack_into({1: "<B", 2: "<H", 4: "<I"}[width], d, off, v)

        def get(off, width):
            return struct.unpack_from({1: "<B", 2: "<H", 4: "<I"}[width], d, off)[0]

        for _ in range(r.choice([1, 1, 1, 2, 2, 3, 4])):
            k = r.randrange(100)
            if k < 12:                                      # a superblock field
                off, w = r.choice([(0, 4), (4, 4), (12, 4), (16, 4), (20, 4), (24, 4), (28, 4), (32, 4), (36, 4), (40, 4),
                                   (56, 2), (58, 2), (60, 2), (76, 4), (84, 4), (88, 2), (92, 4), (96, 4), (100, 4),
                                   (206, 2), (350, 2), (r.randrange(0, 256) & ~3, 4)])
                put(1024 + off, w, self.number(r, get(1024 + off, w), w))
                what.append(f"sb+{off}")
            elif k < 24:                                    # a group descriptor field
                g = r.randrange(self.ngroups)
                f = r.choice([0, 0, 4, 4, 8, 8, 12, 14, 16])
                if f < 12:
                    put(self.gdt + g * 32 + f, 4, r.choice([self.blockno(r), self.number(r, get(self.gdt + g * 32 + f, 4), 4)]))
                else:
                    put(self.gdt + g * 32 + f, 2, self.number(r, get(self.gdt + g * 32 + f, 2), 2))
                what.append(f"gd{g}+{f}")
            elif k < 52:                                    # an inode in use: a field or a block pointer
                ino, off = r.choice(self.inodes)
                f = r.randrange(12)
                if f < 5:
                    i = r.choice([0, 1, 11, 12, 12, 13, 13, 14, 14, r.randrange(15)])
                    put(off + 40 + i * 4, 4, self.blockno(r))
                    what.append(f"ino{ino}.block[{i}]")
                elif f == 5:
                    put(off, 2, r.choice([0, 0x4000 | 0o755, 0x8000 | 0o644, 0xA000 | 0o777, 0x2000, 0x6000, 0x1000, 0xC000,
                                          0xF000, 0x3000, self.number(r, get(off, 2), 2)]))
                    what.append(f"ino{ino}.mode")
                elif f == 6:
                    put(off + 4, 4, self.number(r, get(off + 4, 4), 4)); what.append(f"ino{ino}.size")
                elif f == 7:
                    put(off + 26, 2, self.number(r, get(off + 26, 2), 2)); what.append(f"ino{ino}.links")
                elif f == 8:
                    put(off + 28, 4, self.number(r, get(off + 28, 4), 4)); what.append(f"ino{ino}.blocks")
                elif f == 9:
                    put(off + 104, 4, self.blockno(r)); what.append(f"ino{ino}.acl")
                elif f == 10:
                    o2 = r.choice([20, 32, 108, 112, 116])
                    put(off + o2, 4, self.number(r, get(off + o2, 4), 4)); what.append(f"ino{ino}+{o2}")
                else:
                    o2 = r.randrange(0, 128)
                    d[off + o2] = r.randrange(256); what.append(f"ino{ino} byte {o2}")
            elif k < 64 and self.indblocks:                 # an entry of an indirect block
                b = r.choice(self.indblocks)
                i = r.choice([0, 1, r.randrange(self.bs // 4)])
                put(b * self.bs + i * 4, 4, self.blockno(r))
                what.append(f"ind{b}[{i}]")
            elif k < 84 and self.dirblocks:                 # a directory entry
                b = r.choice(self.dirblocks)
                o, ents = 0, []
                while o + 8 <= self.bs:
                    rl = get(b * self.bs + o + 4, 2)
                    ents.append(o)
                    if rl < 8 or rl & 3:
                        break
                    o += rl
                o = b * self.bs + r.choice(ents)
                f = r.randrange(5)
                if f == 0:
                    put(o, 4, r.choice([0, 1, 2, 7, 8, 11, self.ninodes, self.ninodes + 1, 0xFFFFFFFF, r.randrange(1, self.ninodes + 1),
                                        r.choice(self.inodes)[0]]))
                elif f == 1:
                    put(o + 4, 2, r.choice([0, 4, 8, 9, 12, 13, self.bs, self.bs + 4, 0xFFFC, self.number(r, get(o + 4, 2), 2)]))
                elif f == 2:
                    put(o + 6, 1, r.choice([0, 1, 2, 63, 64, 255, self.number(r, get(o + 6, 1), 1)]))
                elif f == 3:
                    put(o + 7, 1, r.randrange(256))
                else:
                    d[o + 8 + r.randrange(4)] = r.choice([0, 0x2F, 0x2E, r.randrange(256)])
                what.append(f"dir{b}@{o - b * self.bs}.{f}")
            elif k < 94:                                    # bitmap bits
                bb, ib, it = self.groups[r.randrange(self.ngroups)]
                blk = r.choice([bb, ib])
                for _ in range(r.choice([1, 1, 2, 8])):
                    bit = r.choice([r.randrange(self.bs * 8), r.randrange(64), r.randrange(self.ipg)])
                    d[blk * self.bs + bit // 8] ^= 1 << (bit % 8)
                what.append(f"bitmap{blk}")
            else:                                           # random bytes in the tables and first directories
                for _ in range(r.randint(1, 12)):
                    at = r.randrange(1024, min(len(d), 300 * 1024))
                    d[at] = r.randrange(256) if r.random() < 0.5 else d[at] ^ (1 << r.randrange(8))
                what.append("bytes")
        return d, ",".join(what)


def geometry(d):
    """the superblock's sizes and every group's table places: nothing may change them"""
    sb = d[1024:2048]
    bs = 1024 << min(struct.unpack_from("<I", sb, 24)[0], 2)
    first = struct.unpack_from("<I", sb, 20)[0]
    gdt = (min(first, 1) + 1) * bs
    return bytes(sb[0:12]) + bytes(sb[20:44]) + bytes(sb[56:58]) + bytes(sb[76:104]), \
        b"".join(bytes(d[gdt + g * 32:gdt + g * 32 + 12]) for g in range(4))


def crashed(rc, out, okrc):
    return rc not in okrc or "Sanitizer" in out or "runtime error" in out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-r", type=int, default=2000)
    ap.add_argument("-s", type=int, default=1)
    ap.add_argument("-t", default="both")
    ap.add_argument("-k", action="store_true")
    ap.add_argument("--busy", action="store_true", help="do not wait for the load to fall (memory is still watched)")
    a = ap.parse_args()
    T = tempfile.mkdtemp(prefix="zext2fuzz.")
    keep = os.path.join(os.environ.get("TMPDIR", "/tmp"), "ext2-fuzz-failures")
    build(T)
    vols = bases(T)
    r = random.Random(a.s)
    img = os.path.join(T, "fz.img")
    script = os.path.join(T, "fz.txt")
    open(script, "w").write(FSD_SCRIPT.replace("@T@", T))
    n = dict(fsck_crash=0, fsck_hang=0, fsck_wrote=0, fsck_worse=0, fsck_fixed=0, fsck_refused=0, fsck_clean=0, fsck_unreadable=0,
             fsd_crash=0, fsd_hang=0, fsd_geometry=0, fsd_refused=0, fsd_damage=0, fsd_quiet=0)
    slow = [0.0, 0]
    first = []

    def fail(kind, rd, what, out):
        n[kind] += 1
        if len(first) < 8:
            first.append(f"round {rd} ({what}): {kind}\n" + "\n".join(out.splitlines()[-25:]))
        if a.k:
            os.makedirs(keep, exist_ok=True)
            shutil.copy(img, os.path.join(keep, f"{kind}-s{a.s}-r{rd}.img"))

    t_start = time.time()
    for rd in range(a.r):
        if not rd % 50:
            waited = 0
            while (os.getloadavg()[0] > 16 and not a.busy) or mem_gb() < 6:
                if not waited % 600:
                    print(f"load above 16 or less than 6 GB of memory available at round {rd}: waiting", flush=True)
                time.sleep(10)
                waited += 10
        v = vols[rd % len(vols)]
        d, what = v.damage(r)
        if a.t in ("fsck", "both"):
            open(img, "wb").write(d)
            nb, _ = e2fsck(img)
            t0 = time.time()
            try:
                p = sh(os.path.join(T, "fsck"), "-n", "hd0", env=dict(ENV, HOSTDISK=img), timeout=30)
                if crashed(p.returncode, p.stdout + p.stderr, (0, 4, 8)):
                    fail("fsck_crash", rd, what + " -n", p.stdout + p.stderr)
                elif open(img, "rb").read() != d:
                    fail("fsck_wrote", rd, what + " -n wrote", p.stdout)
                rc, runs = 1, 0
                while rc == 1 and runs < 3:
                    d0 = open(img, "rb").read() if runs == 0 else None
                    p = sh(os.path.join(T, "fsck"), "-y", "hd0", env=dict(ENV, HOSTDISK=img), timeout=30)
                    rc = p.returncode
                    o = p.stdout + p.stderr
                    if crashed(rc, o, (0, 1, 4, 8)):
                        fail("fsck_crash", rd, what + " -y", o)
                        break
                    if runs == 0 and rc in (4, 8) and "repairing" not in o and open(img, "rb").read() != d0:
                        fail("fsck_wrote", rd, what + f" -y exit {rc} wrote", o)
                    runs += 1
                else:
                    if rc == 0:
                        n["fsck_fixed" if runs > 1 or "repair(s) made" in o else "fsck_clean"] += 1
                        na, aout = e2fsck(img)
                        if nb is not None and na is not None and na > nb:
                            fail("fsck_worse", rd, what + f" e2fsck {nb} -> {na}", aout)
                    elif rc == 4:
                        n["fsck_refused"] += 1
                    elif rc == 8:
                        n["fsck_unreadable"] += 1
            except subprocess.TimeoutExpired:
                fail("fsck_hang", rd, what, "")
            el = time.time() - t0
            if el > slow[0]:
                slow = [el, rd]
        if a.t in ("fsd", "both"):
            open(img, "wb").write(d)
            g0 = geometry(d)
            try:
                p = sh(os.path.join(T, "fsd"), stdin=open(script), env=dict(ENV, HOSTDISK=img, **({"HOSTDISK_NOFAST": "1"} if rd & 4 else {})), timeout=60)
                o = p.stdout + p.stderr
                if crashed(p.returncode, o, (0,)):
                    fail("fsd_crash", rd, what, o)
                elif "mount -> -1" in o:
                    n["fsd_refused"] += 1
                else:
                    n["fsd_damage" if "damaged" in o else "fsd_quiet"] += 1
                    if geometry(open(img, "rb").read()) != g0:
                        fail("fsd_geometry", rd, what, o)
            except subprocess.TimeoutExpired:
                fail("fsd_hang", rd, what, "")
        if rd and not rd % 500:
            print(f"{rd} rounds, {time.time() - t_start:.0f} s: {n}", flush=True)
    print(f"ext2-fuzz: {a.r} rounds, seed {a.s}: {n}; slowest fsck round {slow[0]:.1f} s (round {slow[1]})")
    bad = sum(n[k] for k in ("fsck_crash", "fsck_hang", "fsck_wrote", "fsck_worse", "fsd_crash", "fsd_hang", "fsd_geometry"))
    for f in first:
        print(f)
    shutil.rmtree(T, ignore_errors=True)
    print("ext2-fuzz: " + ("PASS" if not bad else f"FAIL ({bad})"))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
