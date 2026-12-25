#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Power cuts on ext2, on the PC (audit 2026-12-24: FS-06's write order, and what ext2 promises after a cut).

The ext2 server (tools/host/fsd-host.c) runs one operation on a prepared volume while the "disk" (tools/host/
hostdisk.c, HOSTDISK_CUT) dies after N sectors, for every N that is a block boundary of the operation, 1 KB and 4 KB
blocks. The volume's free space is full of the bytes of a deleted file ("SECRET"), so a block that reaches a file
without having been written shows. After each cut:

  1. the PC's e2fsck -fn finds at worst leaks (tools/e2safe.py): never a block in use that is marked free, a count
     below its names, a name of a deleted inode, two files in one block;
  2. no file under /work holds a block of the deleted file's bytes (a new block is in a file only after its data);
  3. fsck.ext2 -y repairs it in at most 3 runs and e2fsck -fn then finds nothing;
  4. every file the operation did not touch is byte for byte what it was, and the file it worked on is in one of the
     states the operation allows (old or new; for a write: the new bytes up to some length, then nothing or zeros).

The same once more with the power going right after the operation's answer (before the quiet second): only the free
counts may be behind.  usage: tools/ext2-cut-test.py [-v] [-k]   (-k: keep the scratch folder)"""
import hashlib
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import e2safe  # noqa: E402

CF = "-m32 -D_FILE_OFFSET_BITS=64 -DZHOST -DFSD -std=gnu11 -O1 -g -Wall -Wno-format-truncation".split()
MARK = b"SECRET-of-a-deleted-file-"
VERBOSE = "-v" in sys.argv
passed = failed = 0


def check(name, ok, detail=""):
    global passed, failed
    print(("PASS " if ok else "FAIL ") + name, flush=True)
    if ok:
        passed += 1
    else:
        failed += 1
        if detail:
            print("  " + str(detail).replace("\n", "\n  ")[:3000])


def sh(*a, **k):
    k.setdefault("stdin", subprocess.DEVNULL)
    return subprocess.run(a, capture_output=True, text=True, errors="replace", **k)


class Img:
    """just enough ext2 to read a tree off an image file"""

    def __init__(self, path):
        self.d = open(path, "rb").read()
        sb = self.d[1024:2048]
        self.bs = 1024 << struct.unpack_from("<I", sb, 24)[0]
        self.nblocks = struct.unpack_from("<I", sb, 4)[0]
        self.first = struct.unpack_from("<I", sb, 20)[0]
        self.bpg = struct.unpack_from("<I", sb, 32)[0]
        self.ipg = struct.unpack_from("<I", sb, 40)[0]
        self.isize = struct.unpack_from("<H", sb, 88)[0] if struct.unpack_from("<I", sb, 76)[0] else 128
        self.ninodes = struct.unpack_from("<I", sb, 0)[0]

    def blk(self, b):
        return self.d[b * self.bs:(b + 1) * self.bs] if 0 < b < self.nblocks else bytes(self.bs)

    def inode(self, ino):
        g, i = divmod(ino - 1, self.ipg)
        it = struct.unpack_from("<I", self.d, (self.first + 1) * self.bs + g * 32 + 8)[0]
        raw = self.d[it * self.bs + i * self.isize:][:128]
        return dict(mode=struct.unpack_from("<H", raw, 0)[0], size=struct.unpack_from("<I", raw, 4)[0],
                    links=struct.unpack_from("<H", raw, 26)[0], block=struct.unpack_from("<15I", raw, 40))

    def blocks(self, ino):
        """(data blocks in file order with holes as 0, every block the map names incl. the blocks of numbers)"""
        n = self.inode(ino)
        per = self.bs // 4
        data, every = list(n["block"][:12]), [b for b in n["block"][:12] if b]

        def ind(b, lv):
            if not b:
                data.extend([0] * per ** lv)
                return
            every.append(b)
            for e in struct.unpack_from(f"<{per}I", self.blk(b)):
                if lv > 1:
                    ind(e, lv - 1)
                else:
                    data.append(e)
                    if e:
                        every.append(e)
        if n["mode"] & 0xF000 in (0x8000, 0x4000):
            ind(n["block"][12], 1)
            if n["block"][13]:
                ind(n["block"][13], 2)
        return data, every

    def read(self, ino):
        n = self.inode(ino)
        data, _ = self.blocks(ino)
        need = (n["size"] + self.bs - 1) // self.bs
        return b"".join(self.blk(b) for b in data[:need])[:n["size"]]

    def ls(self, ino):
        out = {}
        raw = self.read(ino)
        for o0 in range(0, len(raw), self.bs):
            o = o0
            while o + 8 <= o0 + self.bs:
                i, rl, nl = struct.unpack_from("<IHB", raw, o)
                if rl < 8:
                    break
                if i:
                    out[raw[o + 8:o + 8 + nl].decode("latin-1")] = i
                o += rl
        return out

    def find(self, path):
        ino = 2
        for part in [p for p in path.split("/") if p]:
            ino = self.ls(ino).get(part)
            if not ino:
                return 0
        return ino

    def tree(self, path="/", ino=2):
        """{path: sha1 of the bytes} of every regular file"""
        out = {}
        for name, i in self.ls(ino).items():
            if name in (".", ".."):
                continue
            n = self.inode(i)
            p = path + name
            if n["mode"] & 0xF000 == 0x4000:
                out.update(self.tree(p + "/", i))
            elif n["mode"] & 0xF000 == 0x8000:
                out[p] = hashlib.sha1(self.read(i)).hexdigest()
        return out


def pattern(n):
    return bytes(ord("a") + i % 23 for i in range(n))


def prefix_then_zeros(got, want):
    """got is want up to some length (whole blocks need not be), then zeros or nothing"""
    k = 0
    m = min(len(got), len(want))
    while k < m and got[k] == want[k]:
        k += 1
    return not any(got[k:])


# name, the script, the files it touches, a judge of those files after the cut and the repair (img -> problem or "")
def ops(keep2):
    def new_is(path, want, at=0):
        def j(im):
            i = im.find(path)
            if not i:
                return ""
            got = im.read(i)
            if any(got[:at]):
                return f"{path}: bytes before the write's place are not zeros"
            return "" if prefix_then_zeros(got[at:], want) else f"{path}: not the written bytes up to a length"
        return j

    def old_or(path, old, new):
        def j(im):
            i = im.find(path)
            if not i:
                return f"{path} is gone"
            got = im.read(i)
            if got == old or got == new:
                return ""
            if len(got) >= len(old) and got[:len(old)] == old and prefix_then_zeros(got[len(old):], new[len(old):]):
                return ""                                   # an append: the old bytes, then some of the new
            return f"{path}: neither the old nor the new bytes"
        return j

    old20 = pattern(20000)
    return [
        ("a 150 KB file written in one request", "open /work/new wc\nwrite %1 0 @150000\n", ["/work/new"], new_is("/work/new", pattern(150000))),
        ("a 70 KB file copied in 1 KB pieces", "copy /keepdir/keep2 /work/c\n", ["/work/c"], new_is("/work/c", keep2)),
        ("6 KB written across the first double-indirect block", "open /work/di w\nwrite %1 272384 @6000\n", ["/work/di"],
         old_or("/work/di", DI, DI + pattern(6000))),
        ("50 KB appended to a 20 KB file", "open /work/old w\nwrite %1 20000 @50000\n", ["/work/old"],
         old_or("/work/old", old20, old20 + pattern(50000))),
        ("4 KB overwritten in place", "open /work/old w\nwrite %1 3000 @4096\n", ["/work/old"],
         lambda im: "" if (lambda g: len(g) == 20000 and g[:3000] == old20[:3000] and g[7096:] == old20[7096:])(im.read(im.find("/work/old"))) else "/work/old: bytes outside the overwritten part changed"),
        ("3000 bytes written at 500000 of a new file (a hole before them)", "open /work/sp wc\nwrite %1 500000 @3000\n", ["/work/sp"],
         new_is("/work/sp", pattern(3000), 500000)),
        ("a 120 KB file removed", "unlink /work/rm\n", ["/work/rm"], lambda im: ""),
        ("a 150 KB file truncated", "open /work/tr wt\n", ["/work/tr"], lambda im: ""),
        ("a directory made, a file written in it", "mkdir /work/d\nopen /work/d/f wc\nwrite %1 0 @9000\n", ["/work/d/f"], new_is("/work/d/f", pattern(9000))),
        ("a directory removed", "rmdir /work/empty\n", [], lambda im: ""),
        ("a file renamed over another", "rename /work/mv /work/old\n", ["/work/mv", "/work/old"],
         lambda im: "" if (lambda g: g in (old20, b"moving-file"))(im.read(im.find("/work/old")) if im.find("/work/old") else None) else "/work/old is neither file"),
        ("a long symbolic link and a hard link made", "symlink /a/very/long/target/that/does/not/fit/in/the/sixty/bytes/of/an/inode/xxxxxxxx /work/sl\nlink /keep1 /work/hl\n",
         ["/work/hl"], lambda im: ""),
        ("40 small files created", "".join(f"open /work/s{i} wc\nwrite %{i + 1} 0 small{i}\nclose %{i + 1}\n" for i in range(40)),
         [f"/work/s{i}" for i in range(40)], lambda im: ""),
    ]


DI = b""


def main():
    global DI
    T = tempfile.mkdtemp(prefix="zext2cut.")
    for out, files in (("fsd", ("tools/host/fsd-host.c", "tools/host/hostdisk.c", "kernel/ext2.c")),
                       ("fsck", ("user/fsck_ext2.c", "tools/host/hostdisk.c", "kernel/ext2.c"))):
        r = sh("gcc", *CF, "-o", os.path.join(T, out), *[os.path.join(ROOT, f) for f in files])
        if r.returncode:
            print("FAIL build " + out + "\n" + r.stderr[-2000:])
            sys.exit(1)
    rnd = random.Random(5)
    src = os.path.join(T, "src")
    os.makedirs(os.path.join(src, "keepdir"))
    keep2 = rnd.randbytes(70000)
    open(os.path.join(src, "keep1"), "wb").write(rnd.randbytes(5000))
    open(os.path.join(src, "keepdir", "keep2"), "wb").write(keep2)
    DI = rnd.randbytes(266 * 1024)                          # ends two blocks before the single-indirect block is full (1 KB)
    total_cuts = 0
    for bs, size_mb in ((1024, 6), (4096, 12)):
        base = os.path.join(T, f"base{bs}.img")
        r = sh("mke2fs", "-q", "-F", "-t", "ext2", "-b", str(bs), "-N", "256", "-d", src, base, f"{size_mb}M")
        if r.returncode:
            print("FAIL mke2fs: " + r.stderr)
            sys.exit(1)
        # the free space filled with the marker (a file as large as fits), which is then deleted; the test's files
        fill = MARK * (size_mb * 1024 * 1024 // len(MARK))
        open(os.path.join(T, "fill"), "wb").write(fill)
        open(os.path.join(T, "di"), "wb").write(DI)
        open(os.path.join(T, "s.txt"), "w").write("mount\nmkdir /work\nmkdir /work/empty\nopen /work/old wc\nwrite %1 0 @20000\nopen /work/rm wc\nwrite %2 0 @120000\n"
                                                  "open /work/tr wc\nwrite %3 0 @150000\nopen /work/mv wc\nwrite %4 0 moving-file\n"
                                                  f"copy /keepdir/keep2 /work/tmp\nunlink /work/tmp\nquit\n")
        # the marker first (debugfs writes it; it takes what is free), deleted again, then the files
        sh("debugfs", "-w", "-R", f"write {os.path.join(T, 'fill')} fill", base)
        sh("debugfs", "-w", "-R", "rm fill", base)
        r = sh(os.path.join(T, "fsd"), stdin=open(os.path.join(T, "s.txt")), env=dict(os.environ, HOSTDISK=base))
        subprocess.run(["debugfs", "-w", "-f", "-", base], input=f"cd /work\nwrite {os.path.join(T, 'di')} di\n", capture_output=True, text=True)
        e = sh("e2fsck", "-fn", base)
        im = Img(base)
        marked = sum(1 for b in range(im.first + 1, im.nblocks) if im.blk(b).startswith(MARK[:8]) or MARK in im.blk(b)[:64])
        check(f"{bs}: the prepared volume is clean and {marked} of its free blocks hold the deleted file's bytes",
              e.returncode == 0 and marked > 1000 * 1024 // bs and im.find("/work/di") and im.read(im.find("/work/di")) == DI, e.stdout + r.stdout)
        before = im.tree()
        spb = bs // 512
        for name, script, touched, judge in ops(keep2):
            bad = []
            cuts = 0
            n = 0
            finished = False
            while not finished and n < 4000:
                img = os.path.join(T, "t.img")
                shutil.copy(base, img)
                open(os.path.join(T, "o.txt"), "w").write("mount\n" + script + "crash\n")
                r = sh(os.path.join(T, "fsd"), stdin=open(os.path.join(T, "o.txt")), env=dict(os.environ, HOSTDISK=img, HOSTDISK_CUT=str(n)))
                finished = r.returncode != 99
                what = f"cut after {n} sectors" if not finished else "the power going after the answer"
                cuts += 1
                if r.returncode not in (0, 99):
                    bad.append(f"{what}: the server ended with {r.returncode}: {r.stdout[-300:]}")
                    break
                if finished and " -> -" in r.stdout:
                    bad.append(f"the operation failed without a cut: {r.stdout}")
                # 1. at worst leaks
                e = sh("e2fsck", "-fn", img)
                p = e2safe.problems(e.stdout)
                if p:
                    bad.append(f"{what}: e2fsck: {p[:3]}")
                if finished:                                # only the counts may be behind
                    rest = [l for l in e.stdout.split("\n") if l.strip() and not l.startswith(("Pass ", "e2fsck ", "Fix? no", "Free blocks count wrong", "Free inodes count wrong", "Directories count wrong"))
                            and "WARNING: Filesystem still has errors" not in l and " files (" not in l]
                    if rest:
                        bad.append(f"{what}: more than the counts is behind: {rest[:3]}")
                # 2. no block of the deleted file's bytes in a file
                im = Img(img)
                for path, ino in sorted(im.ls(im.find("/work")).items()):
                    if path in (".", ".."):
                        continue
                    todo = [("/work/" + path, ino)]
                    if im.inode(ino)["mode"] & 0xF000 == 0x4000:
                        todo += [(f"/work/{path}/{k}", v) for k, v in im.ls(ino).items() if k not in (".", "..")]
                    for pth, i in todo:
                        if im.inode(i)["mode"] & 0xF000 not in (0x8000, 0x4000):
                            continue
                        _, every = im.blocks(i)
                        st = [b for b in every if MARK[:10] in im.blk(b)]
                        if st:
                            bad.append(f"{what}: {pth} holds block {st[0]} with the deleted file's bytes ({len(st)} such)")
                # 3. fsck.ext2 -y repairs, e2fsck agrees
                rc = 1
                runs = 0
                while rc == 1 and runs < 3:
                    f = sh(os.path.join(T, "fsck"), "-y", "hd0", env=dict(os.environ, HOSTDISK=img))
                    rc = f.returncode
                    runs += 1
                e2 = sh("e2fsck", "-fn", img)
                if rc != 0 and not (rc == 1 and runs < 3) or e2.returncode != 0:
                    bad.append(f"{what}: fsck.ext2 -y ended with {rc} after {runs} run(s), e2fsck then {e2.returncode}: {f.stdout[-400:]} {e2.stdout[-300:]}")
                # 4. the files it did not touch; the one it did
                im = Img(img)
                after = im.tree()
                for path, h in before.items():
                    if path not in touched and after.get(path) != h:
                        bad.append(f"{what}: {path} changed or is gone, and the operation did not touch it")
                why = judge(im)
                if why:
                    bad.append(f"{what}: {why}")
                if len(bad) > 6:
                    break
                n += spb
            total_cuts += cuts
            check(f"{bs}: {name}: {cuts - 1} cuts and the power going after the answer: leaks at worst, no foreign bytes, fsck.ext2 repairs, other files whole",
                  not bad and finished, "\n".join(bad))
    print(f"ext2-cut-test: {total_cuts} runs; {passed} passed, {failed} failed")
    if "-k" not in sys.argv:
        shutil.rmtree(T, ignore_errors=True)
    else:
        print("kept " + T)
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
