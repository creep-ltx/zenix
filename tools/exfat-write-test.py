#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Writing exFAT (DESIGN D67, docs/d67-usb-writes.md): the exFAT server (user/exfatd.c) built for the PC writes volumes
that the PC's mkfs.exfat made; every volume is then judged by the PC's fsck.exfat -n and by tools/exfat-check.py (a
reader from the specification: checksums, NameHash by the volume's up-case table, the bitmap against the clusters held),
and every file is compared with a model of what was written. Creating, writing in odd pieces, gaps, overwriting,
O_TRUNC, unlink, rename (in and across directories, over a file, only the case, a directory into itself), mkdir, rmdir,
a directory grown past its cluster, 300 files, names in Swedish, Greek, Cyrillic, Japanese and past the BMP, long names,
names refused; contiguous files staying NoFatChain, fragmented free space forcing chains, a full volume; open files
unlinked and renamed; VolumeDirty while changes wait and after a cut, clear after umount; a dirty volume mounted read-only
and with -o force (its mark kept); 512-byte and 32 MB clusters, 4096-byte sectors; power cuts after every Nth sector, in
order and with the disk reordering what was not flushed (HOSTDISK_REORDER): no cross-linked or free-but-held cluster, every
file committed before the cut whole, and fsck.exfat -y on the PC repairs the rest.
usage: tools/exfat-write-test.py [cut-step]   (default 7). SKIP without mkfs.exfat and fsck.exfat."""
import json, os, random, shutil, struct, subprocess, sys, tempfile, zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.chdir(ROOT)
CF = "-m32 -D_FILE_OFFSET_BITS=64 -DZHOST -DZFSD -DEXFATD -Wall -Wextra -Wno-builtin-declaration-mismatch -Wno-unused-function -O1 -g -Iuser".split()
SAN = "-fsanitize=address,undefined -fno-sanitize-recover=undefined".split()
STEP = int(sys.argv[1]) if len(sys.argv) > 1 else 7
T = tempfile.mkdtemp(prefix="zenix-exfatw.")
EXE = os.path.join(T, "exfatd")
fails = passes = 0


def check(name, ok, extra=""):
    global fails, passes
    if ok:
        passes += 1
        print("PASS", name, flush=True)
    else:
        fails += 1
        print("FAIL", name, str(extra)[:2000], flush=True)


def run(img, script, env=None, timeout=300):
    e = dict(os.environ, TZ="UTC0", HOSTDISK=img, HOSTDISK_COUNT="1", ASAN_OPTIONS="detect_leaks=0")
    if env:
        e.update(env)
    r = subprocess.run([EXE], input=script.encode(), stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=e, timeout=timeout)
    return r.returncode, r.stdout.decode(errors="replace") + r.stderr.decode(errors="replace")


def mkfs(img, size, *opts):
    if os.path.exists(img):
        os.unlink(img)
    with open(img, "wb") as f:
        f.truncate(size)
    r = subprocess.run(["mkfs.exfat", "-q"] + list(opts) + [img], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode:
        raise SystemExit("mkfs.exfat failed: " + r.stdout.decode(errors="replace"))


def fsck(img, fix=False):
    r = subprocess.run(["fsck.exfat", "-y" if fix else "-n", img], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return r.returncode == 0, r.stdout.decode(errors="replace")


def judge(img):
    r = subprocess.run([sys.executable, "-I", "tools/exfat-check.py", img, "--json"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    try:
        return json.loads(r.stdout.decode())
    except ValueError:
        return {"errors": ["exfat-check: " + r.stdout.decode(errors="replace")[-500:]], "files": {}, "dirs": [], "lost": 0, "dirty": 1}


def patt(n):
    """what fsd-host's "write INO OFF @N" writes"""
    return bytes(97 + i % 23 for i in range(n))


def crc(b):
    return zlib.crc32(b) & 0xFFFFFFFF


class W:
    """a script for the server and the model of the volume it should leave"""
    def __init__(self, files=None, dirs=None):
        self.lines, self.files, self.dirs, self.nopen = [], dict(files or {}), set(dirs or ()), 0
        self.handles = {}
        self.renames = []                      # (old, new): a cut between a rename's two writes leaves both (d67 5.3)

    def cmd(self, s):
        self.lines.append(s)

    @staticmethod
    def arg(p):
        return p.replace(" ", "+")

    def create(self, path, data=b""):
        """a new file: open c, written in odd pieces (pattern or text), closed"""
        self.cmd(f"open {self.arg(path)} wct")
        self.nopen += 1
        h = f"%{self.nopen}"
        self.files[path] = bytearray()
        self.write(h, path, 0, data)
        self.cmd(f"close {h}")

    def write(self, h, path, off, data):
        if isinstance(data, int):              # N bytes of the pattern, in pieces of odd sizes
            pos, n, k = 0, data, 0
            sizes = (1, 100, 777, 4096, 513, 65536, 3, 20000)
            while pos < n:
                m = min(sizes[k % len(sizes)], n - pos)
                self.cmd(f"write {h} {off + pos} @{m}")
                self._put(path, off + pos, patt(m))
                pos += m
                k += 1
        elif data:
            data = data.replace(b"\n", b"")           # (a script line carries no newline)
            self.cmd(f"write {h} {off} {data.decode()}")
            self._put(path, off, data)

    def _put(self, path, off, data):
        f = self.files[path]
        if len(f) < off:
            f.extend(bytes(off - len(f)))
        f[off:off + len(data)] = data

    def open(self, path, flags="rw"):
        self.cmd(f"open {self.arg(path)} {flags}")
        self.nopen += 1
        if "t" in flags or path not in self.files:
            self.files[path] = bytearray()
        return f"%{self.nopen}"

    def mkdir(self, p):
        self.cmd(f"mkdir {self.arg(p)}")
        self.dirs.add(p)

    def unlink(self, p):
        self.cmd(f"unlink {self.arg(p)}")
        del self.files[p]

    def rmdir(self, p):
        self.cmd(f"rmdir {self.arg(p)}")
        self.dirs.discard(p)

    def rename(self, a, b):
        self.cmd(f"rename {self.arg(a)} {self.arg(b)}")
        self.renames.append((a, b))
        if a in self.files:
            self.files[b] = self.files.pop(a)
        else:
            for p in list(self.files):
                if p == a or p.startswith(a + "/"):
                    self.files[b + p[len(a):]] = self.files.pop(p)
            for d in list(self.dirs):
                if d == a or d.startswith(a + "/"):
                    self.dirs.discard(d)
                    self.dirs.add(b + d[len(a):])

    def script(self, mount="mount", end="umount"):
        return "\n".join([mount] + self.lines + ([end] if end else []) + ["quit"]) + "\n"


def compare(name, img, w, allow_lost=False):
    j = judge(img)
    got = {p: v for p, v in j["files"].items()}
    want = {p: [len(d), crc(bytes(d))] for p, d in w.files.items()}
    miss = [p for p in want if got.get(p) != want[p]]
    extra = [p for p in got if p not in want]
    dmiss = [d for d in w.dirs if d not in j["dirs"]]
    check(f"{name}: every file as written ({len(want)}), every directory ({len(w.dirs)}), nothing else", not miss and not extra and not dmiss,
          {"missing or different": miss[:8], "extra": extra[:8], "dirs missing": dmiss[:8], "got": [(p, got.get(p), want.get(p)) for p in miss[:3]]})
    check(f"{name}: exfat-check: no error{'' if allow_lost else ', no lost cluster'}, VolumeDirty clear",
          not j["errors"] and (allow_lost or j["lost"] == 0) and j["dirty"] == 0, {k: j[k] for k in ("errors", "lost", "dirty")})
    ok, why = fsck(img)
    check(f"{name}: fsck.exfat -n clean", ok, why)
    return j


def main():
    if not shutil.which("mkfs.exfat") or not shutil.which("fsck.exfat"):
        print("SKIP exfat-write-test: no mkfs.exfat / fsck.exfat (exfatprogs)")
        return 0
    r = subprocess.run(["gcc"] + CF + SAN + ["tools/host/fsd-host.c", "tools/host/hostdisk.c", "user/ztz.c", "-o", EXE], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode:
        print("FAIL build:", r.stdout.decode(errors="replace")[-3000:])
        return 1

    # ---- dates (DESIGN D128): local time with its offset in quarters of an hour, as Windows and Linux write them; a stamp
    # without an offset (a camera's) is local time ----
    import calendar, struct
    img = os.path.join(T, "d.img")
    mkfs(img, 16 << 20, "-L", "STICK")
    wt, su = calendar.timegm((2026, 1, 15, 11, 20, 31)), calendar.timegm((2026, 7, 14, 12, 0, 22))
    sto = {"TZ": "CET-1CEST,M3.5.0,M10.5.0/3"}
    dates = f"stat /w\nstat /s\numount\nquit\n"
    rc, out, *_ = run(img, f"mount rw\nopen /w wc\nclose %1\nopen /s wc\nclose %2\nutimes /w {wt}\nutimes /s {su}\n" + dates, env=sto)
    raw = bytearray(open(img, "rb").read())
    sets = [i for i in range(0, len(raw) - 96, 32) if raw[i] == 0x85 and raw[i + 32] == 0xC0 and raw[i + 64] == 0xC1 and raw[i + 66:i + 70] in (b"w\0\0\0", b"s\0\0\0")]
    def stamp(i):
        v = struct.unpack_from("<I", raw, i + 12)[0]
        return (chr(raw[i + 66]), 1980 + (v >> 25), v >> 21 & 15, v >> 16 & 31, v >> 11 & 31, v >> 5 & 63, (v & 31) * 2 + raw[i + 21] // 100, raw[i + 23])
    got = sorted(stamp(i) for i in sets)
    check("dates: in Stockholm's local time with its offset, summer + 2 h, winter + 1 h",
          got == [("s", 2026, 7, 14, 14, 0, 22, 0x88), ("w", 2026, 1, 15, 12, 20, 31, 0x84)], (got, out))
    check("dates: read back as set", f"mtime {wt}" in out and f"mtime {su}" in out, out)
    rc, out, *_ = run(img, "mount ro\n" + dates, env={"TZ": "EST5EDT,M3.2.0,M11.1.0"})
    check("dates: the same moments with another zone here (the offset is in the stamp)", f"mtime {wt}" in out and f"mtime {su}" in out, out)
    for i in sets:                                         # the offset taken out, the set's checksum made again
        raw[i + 23] = 0
        n = (raw[i + 1] + 1) * 32
        c = 0
        for k in range(n):
            if k not in (2, 3):
                c = ((c << 15 | c >> 1) + raw[i + k]) & 0xFFFF
        struct.pack_into("<H", raw, i + 2, c)
    open(img, "wb").write(raw)
    rc, out, *_ = run(img, "mount ro\n" + dates, env=sto)
    check("dates: without an offset they are local time", f"mtime {wt}" in out and f"mtime {su}" in out, out)

    # ---- the main workload on a 64 MB volume ----
    img = os.path.join(T, "v.img")
    mkfs(img, 64 << 20, "-L", "STICK")
    w = W()
    w.create("/hello.txt", b"hello from Zenix\n")
    w.create("/empty")
    for n in (1, 511, 512, 513, 4095, 4096, 4097, 32768, 70001, 300001):
        w.create(f"/size{n}.bin", n)
    w.mkdir("/Mapp")
    w.mkdir("/Mapp/Under")
    w.create("/Mapp/Under/deep.txt", b"deep\n")
    names = ["RÄKSMÖRGÅS.TXT", "smörgås å ä ö.txt", "ΕΛΛΗΝΙΚΆ.txt", "Кириллица.txt", "日本語のファイル.txt", "astral 😀 file.txt",
             "A long name with spaces and more words in it, past sixty-three bytes of UTF-8.txt",
             "N" * 236 + ".txt"]                         # 19 entries: a set across two sectors
    w.mkdir("/Namn")
    for k, nm in enumerate(names):
        w.create("/Namn/" + nm, 100 + k)
    h = w.open("/size4096.bin", "rw")                      # an overwrite in the middle, and an extension past the end
    w.write(h, "/size4096.bin", 1000, b"OVERWRITE")
    w.write(h, "/size4096.bin", 4096, 5000)
    w.cmd(f"close {h}")
    h = w.open("/gap.bin", "wc")                           # a write past the end: the gap reads as zeros
    w.write(h, "/gap.bin", 10000, b"after-the-gap")
    w.cmd(f"close {h}")
    h = w.open("/size70001.bin", "wt")                     # O_TRUNC, then new contents
    w.write(h, "/size70001.bin", 0, 2000)
    w.cmd(f"close {h}")
    w.unlink("/size300001.bin")
    w.rename("/size1.bin", "/Mapp/moved.bin")             # across directories
    w.rename("/hello.txt", "/HELLO.TXT")                  # only the case
    w.rename("/size511.bin", "/size512.bin")              # over an existing file
    w.rename("/Mapp/Under", "/Under2")                    # a directory moved
    w.mkdir("/Tom")
    w.rmdir("/Tom")
    w.mkdir("/Many")
    for i in range(300):                                   # the directory grows past its cluster many times
        w.create(f"/Many/file number {i:03d}.txt", b"%d\n" % i)
    w.cmd("statfs")
    sc = w.script()
    rc, out = run(img, sc)
    check("main: the server ran it all (no crash, every request answered)", rc == 0 and "unknown command" not in out and "runtime error" not in out
          and "ERROR" not in out, out[-1500:])
    bad = [l for l in out.splitlines() if " -> -" in l]
    check("main: no request failed", not bad, bad[:10])
    compare("main", img, w)
    # read back through the server itself, after the umount (a fresh mount)
    rc, out = run(img, "mount ro\ntree /\nquit\n", env={"HOSTDISK_RDONLY": "1"})
    check("main: a fresh mount reads every file back the same (CRCs as the PC's reader; a name past 63 bytes by its ~ form)",
          all(f"{crc(bytes(d)):08x} " + p + " #" in out for p, d in w.files.items() if len(p.rsplit("/", 1)[1].encode()) <= 63), out[-800:])

    # refusals and errors a PC would see
    sc = "\n".join(["mount", "mkdir /bad:name", "open /a*b wc", "open /trail. wc", "open /CON wc", "open /con.txt wc", "open /LPT1 wc",
                    "rename /Mapp /Mapp/Under3/x", "mkdir /Mapp/sub", "rename /Mapp /Mapp/sub/inner", "rmdir /Mapp", "unlink /Mapp",
                    "rmdir /HELLO.TXT", "open /Mapp w", "mkdir /Namn", "link /HELLO.TXT /l", "symlink x /s", "chown /HELLO.TXT 5 5",
                    "rmdir /Mapp/sub", "umount", "quit"]) + "\n"
    rc, out = run(img, sc)
    cmds = sc.splitlines()
    L = [c + " -> " + l.split(" -> ", 1)[1] for c, l in zip(cmds, [l for l in out.splitlines() if " -> " in l])]
    want = [("mkdir /bad:name", "-22"), ("open /a*b", "-22"), ("open /trail.", "-22"), ("open /CON", "-22"), ("open /con.txt", "-22"),
            ("open /LPT1", "-22"), ("rename /Mapp /Mapp/Under3/x", "-2"), ("rename /Mapp /Mapp/sub/inner", "-22"), ("rmdir /Mapp ", "-39"),
            ("unlink /Mapp", "-21"), ("rmdir /HELLO.TXT", "-20"), ("open /Mapp w", "-21"), ("mkdir /Namn", "-17"),
            ("link /HELLO.TXT", "-1"), ("symlink x", "-1"), ("chown /HELLO.TXT", "-1")]
    miss = [(c, e) for c, e in want if not any(l.startswith(c) and l.split(" -> ")[1].split()[0] == e for l in L)]
    check("names a PC cannot open refused (EINVAL: : * trailing dot, CON, con.txt, LPT1); a directory into itself (EINVAL); "
          "rmdir of a full one (ENOTEMPTY); unlink of a directory (EISDIR); links (EPERM)", not miss, (miss, L))
    w.dirs.discard("/Mapp/sub")
    compare("after the refusals", img, w)

    # ---- open files: unlinked and renamed while open, their clusters at the last close ----
    sc = "\n".join(["mount", "statfs", "open /size32768.bin r", "unlink /size32768.bin", "read %1 0 10", "statfs", "close %1", "statfs",
                    "open /size4097.bin r", "rename /size4097.bin /Mapp/renamed-open.bin", "read %2 4090 7", "fstat %2", "close %2",
                    "umount", "quit"]) + "\n"
    rc, out = run(img, sc)
    fr = [int(l.split("bfree ")[1]) for l in out.splitlines() if l.startswith("statfs -> 0")]
    check("an open file unlinked: still read through its handle, its clusters free only after the last close",
          "read -> 10 " + bytes(w.files["/size32768.bin"][:10]).decode() in out and len(fr) == 3 and fr[1] == fr[0] and fr[2] > fr[1], out[-900:])
    check("an open file renamed: read on through its handle at its new name", "read -> 7 " in out, out[-600:])
    del w.files["/size32768.bin"]
    w.files["/Mapp/renamed-open.bin"] = w.files.pop("/size4097.bin")
    compare("open files", img, w)

    # ---- VolumeDirty: set while changes may be on the way, a volume left so mounted read-only, -o force keeps it ----
    def vflags(p):
        with open(p, "rb") as f:
            f.seek(106)
            return struct.unpack("<H", f.read(2))[0]
    d2 = os.path.join(T, "dirty.img")
    shutil.copy(img, d2)
    rc, out = run(d2, "mount\nopen /new-before-cut.txt wc\nwrite %1 0 abc\ncommit\nquit\n")    # no umount: as a stick pulled out
    check("VolumeDirty set on the disk while mounted with changes, and left so without an umount", vflags(d2) & 2 == 2, out)
    rc, out = run(d2, "mount\nopen /x wc\nquit\n")
    check("a volume left dirty: mounted read-only, the PC's check named, changes refused (EROFS)",
          "mount -> 0 readonly" in out and "was not removed safely" in out and "fsck.exfat" in out and "open -> -30" in out, out)
    rc, out = run(d2, "mount force\nopen /x wc\nclose %1\numount\nquit\n")
    check("-o force: mounted writable, said; someone else's VolumeDirty is never cleared (d67 2.7)",
          "mount -> 0\n" in out and "stays marked for a check" in out and vflags(d2) & 2 == 2, out)
    ok, why = fsck(d2, fix=True)
    check("... a PC's fsck.exfat -y repairs it, after which it is clean", ok or "clean" in why, why)
    ok, why = fsck(d2)
    check("... and fsck.exfat -n says clean", ok, why)
    j = judge(img)
    want_pct = (j["nclus"] - j["nfree"]) * 100 // j["nclus"]
    check("PercentInUse written at the clean moment (floor of used x 100 / clusters)", j["percent"] == want_pct, (j["percent"], want_pct))

    # ---- a write-protected device: read-only, -o rw refused ----
    rc, out = run(img, "mount\nopen /y wc\nquit\n", env={"HOSTDISK_CAPRO": "1"})
    check("on a write-protected device: mounted read-only, a create refused (EROFS), nothing written",
          "mount -> 0 readonly" in out and "open -> -30" in out and "hostdisk-write-attempts 0" in out, out)

    # ---- fragmented free space forces chains; a full volume; contiguous files stay NoFatChain ----
    small = os.path.join(T, "small.img")
    mkfs(small, 8 << 20, "-c", "4096")
    w2 = W()
    for i in range(200):
        w2.create(f"/f{i:03d}", 4096 * (1 + i % 3))
    for i in range(0, 200, 2):
        w2.unlink(f"/f{i:03d}")
    w2.create("/big-fragmented.bin", 600000)
    rc, out = run(small, w2.script())
    check("fragmented free space: a big file written as a FAT chain, nothing failed", rc == 0 and not [l for l in out.splitlines() if " -> -" in l], out[-800:])
    compare("fragmented", small, w2)
    # an open directory grows into fragmented space (it becomes a chain): listed through the handle held, all there
    mkfs(small, 8 << 20, "-c", "4096")
    w4 = W()
    for i in range(300):
        w4.create(f"/s{i:03d}", 4096)
    for i in range(0, 300, 2):
        w4.unlink(f"/s{i:03d}")
    w4.mkdir("/G")
    w4.cmd("open /G r")
    w4.nopen += 1
    hg = w4.nopen
    w4.create("/blocker", 4096 * 3)
    for i in range(150):
        w4.create(f"/G/entry with a longish name {i:03d}.txt", b"x")
    w4.cmd(f"lsino %{hg}")
    w4.cmd("rdx /G 120")
    rc, out = run(small, w4.script())
    check("an open directory grown past fragmented space (a chain): listed whole through the handle held, and in batches",
          "lsino -> 150 0" in out and "rdx-total -> 150 records, 150 stats, 0 bad" in out and not [l for l in out.splitlines() if " -> -" in l],
          [l for l in out.splitlines() if "lsino" in l or "rdx-total" in l or " -> -" in l][:10])
    compare("grown open directory", small, w4)
    mkfs(small, 8 << 20, "-c", "4096")
    rc, out = run(small, "mount\nopen /fill.bin wc\n" + "".join(f"write %1 {i << 20} @1048576\n" for i in range(9)) +
                  "close %1\nstatfs\nopen /more wc\nwrite %2 0 @5000\nclose %2\nunlink /fill.bin\nstatfs\nopen /after wc\nwrite %3 0 @100000\nclose %3\numount\nquit\n")
    ws = [l for l in out.splitlines() if l.startswith("write ")][:9]
    check("a full volume: of nine 1 MB writes into 8 MB, one comes short or answers ENOSPC (-28)",
          any(l.endswith("-> -28") for l in ws) or any(not l.endswith("-> 1048576") for l in ws), ws)
    check("... space freed by an unlink is used again", "write -> 100000" in out.replace("write %3 0 @100000 -> 100000", "write -> 100000") or
          "-> 100000" in out, out[-600:])
    j = judge(small)
    check("... the full volume judged: no error, no lost cluster", not j["errors"] and j["lost"] == 0, {k: j[k] for k in ("errors", "lost")})
    ok, why = fsck(small)
    check("... fsck.exfat -n clean", ok, why)

    # ---- other geometries ----
    for name, size, opts, n in (("512-byte clusters", 32 << 20, ("-c", "512"), 40), ("32 MB clusters", 1 << 30, ("-c", "32M"), 3),
                                ("4096-byte sectors", 64 << 20, ("-s", "4096"), 40)):
        g = os.path.join(T, "geo.img")
        mkfs(g, size, *opts)
        wg = W()
        wg.mkdir("/D")
        for i in range(n):
            wg.create(f"/D/file {i}.bin", 1 + 1337 * i)
        wg.create("/big.bin", 200000)
        wg.rename("/D/file 1.bin", "/moved.bin")
        wg.unlink("/D/file 2.bin")
        rc, out = run(g, wg.script(), timeout=600)
        check(f"{name}: nothing failed", rc == 0 and not [l for l in out.splitlines() if " -> -" in l], out[-800:])
        compare(name, g, wg)
        os.unlink(g)

    # ---- damaged volumes written to: no crash, no hang (ASan, UBSan); a change answers or fails, never writes outside ----
    rnd = random.Random(67)
    crashes = []
    with open(img, "rb") as f:
        good = f.read(4 << 20)
    fz = os.path.join(T, "fuzz.img")
    shutil.copy(img, fz)
    for it in range(150):
        with open(fz, "r+b") as f:
            f.write(good)
            for _ in range(rnd.randint(1, 40)):
                f.seek(rnd.randrange(24 * 512, len(good)))
                f.write(bytes([rnd.randrange(256)]))
        sc = ("mount force\nls /\nls /Many\nopen /fz.txt wc\nwrite %1 0 @70000\nclose %1\nmkdir /FZ\nrename /fz.txt /FZ/f\n"
              "unlink /HELLO.TXT\nopen /size4096.bin rw\nwrite %2 100 @9000\nclose %2\nrmdir /Under2\nunlink /Under2/deep.txt\n"
              "rename /Many /M2\nstatfs\numount\nquit\n")
        try:
            rc, out = run(fz, sc, timeout=60)
        except subprocess.TimeoutExpired:
            crashes.append((it, "hang"))
            continue
        if rc != 0 or "runtime error" in out or "AddressSanitizer" in out:
            crashes.append((it, out[-600:]))
    check("150 damaged volumes mounted writable and changed: no crash, no hang", not crashes, crashes[:2])

    # ---- power cuts: in order, and with the disk reordering what was not flushed ----
    base = os.path.join(T, "cutbase.img")
    mkfs(base, 16 << 20, "-c", "4096")
    pre = W()
    pre.create("/keep.txt", b"committed before\n")
    pre.mkdir("/K")
    pre.create("/K/inner.bin", 9000)
    rc, out = run(base, pre.script())
    wl = W(pre.files, pre.dirs)
    wl.cmd("sync")
    phases = []                                            # (the model's files after a sync)
    wl.create("/a.bin", 20000)
    wl.mkdir("/New")
    wl.create("/New/b.txt", b"phase one\n")
    wl.cmd("sync")
    wl.cmd("writes")
    phases.append(dict((p, bytes(d)) for p, d in wl.files.items()))
    wl.rename("/a.bin", "/New/a-moved.bin")
    h = wl.open("/keep.txt", "rw")
    wl.write(h, "/keep.txt", 5, b"XYZ")
    wl.cmd(f"close {h}")
    wl.unlink("/K/inner.bin")
    for i in range(40):
        wl.create(f"/New/n{i}.txt", b"%d\n" % i)
    wl.mkdir("/New/D2")
    for i in range(24):                                    # 6-entry sets: some across two sectors; the directory grows
        wl.create(f"/New/D2/a name of fifty-two characters, or very nearly {i:02d}.txt", b"%d" % i)
    h = wl.open("/K2.bin", "wct")                          # written, then another file after it, then grown: a chain
    wl.write(h, "/K2.bin", 0, 9000)
    wl.cmd(f"close {h}")
    wl.create("/after-K2.bin", 5000)
    h = wl.open("/K2.bin", "rw")
    wl.write(h, "/K2.bin", 9000, 20000)
    wl.cmd(f"close {h}")
    h = wl.open("/New/b.txt", "wt")                         # O_TRUNC
    wl.write(h, "/New/b.txt", 0, b"truncated and rewritten")
    wl.cmd(f"close {h}")
    wl.rename("/New/n1.txt", "/New/n2.txt")                 # over an existing file
    wl.cmd("sync")
    wl.cmd("writes")
    phases.append(dict((p, bytes(d)) for p, d in wl.files.items()))
    sc = wl.script(end="umount")
    full = os.path.join(T, "full.img")
    shutil.copy(base, full)
    rc, out = run(full, sc)
    marks = [int(l.split(" -> ")[1]) for l in out.splitlines() if l.startswith("writes -> ")]
    total = int([l for l in out.splitlines() if l.startswith("hostdisk-writes")][0].split()[1])
    check(f"cuts: the workload runs whole ({total} sectors written, syncs after {marks})", rc == 0 and len(marks) == 2, out[-600:])
    compare("cuts: the uncut workload", full, wl)
    stats = {"cuts": 0, "bad": 0}
    for mode in ("in order", "reordered"):
        for k in range(1, total, STEP):
            c = os.path.join(T, "cut.img")
            shutil.copy(base, c)
            env = {"HOSTDISK_CUT": str(k)}
            if mode == "reordered":
                env["HOSTDISK_REORDER"] = str(k * 7 + 3)
            rc, out = run(c, sc, env=env)
            j = judge(c)
            stats["cuts"] += 1
            done = [ph for m, ph in zip(marks, phases) if m <= k]
            want = done[-1] if done else None
            # the one thing a cut may leave besides lost space: both names of a rename on the same clusters, for the
            # moment between its two directory writes (d67 5.3; D30's rule); fsck.exfat -y below settles it
            probs = [e for e in j["errors"] if not any(f"held by {a} and {b}" in e or f"held by {b} and {a}" in e for a, b in wl.renames)]
            if want:
                # a file committed in the last finished phase and not touched since must be whole; what later phases
                # changed may be in its old or new form
                for p, d in want.items():
                    later = [ph.get(p) for ph in phases[len(done):]]
                    got = j["files"].get(p)
                    forms = [[len(d), crc(d)]] + [[len(x), crc(x)] for x in later if x is not None]
                    if got not in forms and not any(x is None for x in later):
                        probs.append(f"{p}: {got}, wanted one of {forms}")
            if probs:
                stats["bad"] += 1
                if stats["bad"] <= 3:
                    print(f"    cut {mode} at {k}: {probs[:4]}")
            fx = os.path.join(T, "fix.img")
            shutil.copy(c, fx)
            fsck(fx, fix=True)
            ok, why = fsck(fx)
            if not ok:
                stats["bad"] += 1
                if stats["bad"] <= 3:
                    print(f"    cut {mode} at {k}: fsck.exfat -y did not leave it clean: {why[-300:]}")
        check(f"power cuts ({mode}, every {STEP}th of {total} sectors): no cluster cross-linked or held while free, every committed "
              f"file whole, a PC's fsck.exfat -y leaves each clean", stats["bad"] == 0, stats)
        stats = {"cuts": 0, "bad": 0}

    # ---- audit 2026-12-24 FS-05: a file whose stream names the volume's own clusters ----
    # (the allocation bitmap's, the up-case table's: removing the file freed them - the next file's data then lands on
    # the bitmap - and writing it wrote over them). Now such a stream is damage: EIO, no more changes, the tables whole
    import importlib.util
    spec = importlib.util.spec_from_file_location("exfat_img", os.path.join(os.path.dirname(os.path.abspath(__file__)), "exfat-img.py"))
    xi = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(xi)

    def sysvol(kind):
        """a volume with /victim.bin (and /keep.txt); KIND: how victim's stream is made to name the tables' clusters"""
        im = os.path.join(T, "sys.img")
        mkfs(im, 16 << 20)
        xi.build(im, [("/keep.txt", b"keep\n", {}), ("/victim.bin", b"V" * 9000, {"nofat": kind == "run"}), ("/other.bin", b"O" * 3000, {})])
        v = xi.Volume(im)
        up_first = None
        rootd = bytearray(b"".join(v.rd(v.cl(c), v.cb) for c in v.root_chain))
        for o in range(0, len(rootd), 32):
            if rootd[o] == 0x82:
                up_first = struct.unpack_from("<I", rootd, o + 20)[0]
        info = dict(bm=v.bm_first, up=up_first, cb=v.cb, heap=v.heap, fat=v.fat)
        o = 0
        while o < len(rootd):                               # victim's set: its stream entry's first cluster, the checksum
            if rootd[o] == 0x85:
                n = rootd[o + 1]
                st = rootd[o:o + 32 * (n + 1)]
                name = b"".join(st[64 + 32 * k + 2:64 + 32 * k + 32] for k in range(n - 1)).decode("utf-16-le")[:st[32 + 3]]
                if name == "victim.bin":
                    first = struct.unpack_from("<I", st, 32 + 20)[0]
                    if kind == "first":                     # its first cluster is the bitmap's
                        struct.pack_into("<I", st, 32 + 20, v.bm_first)
                    elif kind == "run":                     # a contiguous run from the bitmap's first over the up-case table
                        struct.pack_into("<I", st, 32 + 20, v.bm_first)
                    elif kind == "chain":                   # its chain's second cluster is the bitmap's
                        v.wr(v.fat + first * 4, struct.pack("<I", v.bm_first))
                    struct.pack_into("<H", st, 2, xi._sum16(st))
                    rootd[o:o + len(st)] = st
                o += 32 * (n + 1)
            else:
                o += 32
        if kind == "bit":                                   # the bitmap says its own first cluster is free
            v.close()
            v = xi.Volume(im)
            b0 = bytearray(v.rd(v.cl(v.bm_first), 512))
            b0[(v.bm_first - 2) // 8] &= ~(1 << ((v.bm_first - 2) % 8))
            v.wr(v.cl(v.bm_first), bytes(b0))
            v.f.close()
            return im, info
        v.put(v.root_chain, bytes(rootd))
        v.close()
        return im, info

    def tables(im, info):
        d = open(im, "rb").read()
        bm = info["heap"] + (info["bm"] - 2) * info["cb"]
        up = info["heap"] + (info["up"] - 2) * info["cb"]
        own = d[bm + (info["bm"] - 2) // 8] >> ((info["bm"] - 2) % 8) & 1, d[bm + (info["up"] - 2) // 8] >> ((info["up"] - 2) % 8) & 1
        return own, d[bm:bm + info["cb"]], d[up:up + 4096]

    for kind, sc, what in (
            ("first", "mount\nunlink /victim.bin\nopen /n1 wc\nwrite %1 0 @20000\nclose %1\numount\n", "a file whose first cluster is the bitmap's, removed"),
            ("first", "mount\nopen /victim.bin rw\nwrite %1 0 @4096\nclose %1\nopen /n1 wc\numount\n", "... written"),
            ("chain", "mount\nopen /victim.bin rw\nread %1 5000 100\nwrite %1 5000 @3000\nclose %1\nunlink /victim.bin\nopen /n1 wc\nwrite %2 0 @20000\numount\n",
             "a file whose chain runs into the bitmap, read, written and removed"),
            ("run", "mount\nunlink /victim.bin\nopen /n1 wc\nwrite %1 0 @20000\numount\n", "a contiguous file that runs into the up-case table, removed"),
            ("bit", "mount\nopen /n1 wc\n" + "".join(f"write %1 {k * 200000} @200000\n" for k in range(90)) + "umount\n",
             "a bitmap that says its own cluster is free, and the volume filled")):
        im, info = sysvol(kind)
        own0, bm0, up0 = tables(im, info)
        rc, out = run(im, sc)
        own1, bm1, up1 = tables(im, info)
        intact = own1 == (1, 1) if kind != "bit" else b"abcdefghijklmnopqrstuvw" not in bm1    # (bit: no file's bytes on the bitmap)
        ok = rc == 0 and "runtime error" not in out and "ERROR" not in out and intact and up1 == up0
        said = "volume's own tables" in out
        rc2, out2 = run(im, "mount ro\nopen /keep.txt r\nread %1 0 5\nopen /other.bin r\nread %2 0 4\nquit\n", env={"HOSTDISK_RDONLY": "1"})
        check(f"FS-05: {what}: the bitmap's and the up-case table's clusters stay used and unwritten, the damage is said, the other files read",
              ok and said and "read -> 5 keep" in out2 and "read -> 4 OOOO" in out2, out[-900:] + out2[-300:] + repr((own0, own1)))

    print(f"exfat-write-test: {passes} passed, {fails} failed")
    if fails:
        print("kept for a look:", T)
    else:
        shutil.rmtree(T)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
