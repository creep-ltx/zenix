#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""An exFAT reader and checker for the tests of DESIGN D67 (tools/exfat-write-test.py), written from Microsoft's exFAT
specification (2019) alone, apart from the server it judges (user/exfatd.c) and from exfatprogs' fsck.exfat: every entry
set's checksum, its stream's numbers, its NameHash against the volume's own up-case table (decompressed whole), the
allocation bitmap against the clusters the files hold (a cluster held twice, or held while free in the bitmap: an error;
used in the bitmap and held by nothing: lost space), VolumeDirty and PercentInUse.
usage: tools/exfat-check.py IMAGE [--json]   prints one line a file ("f SIZE CRC32 PATH"), a directory ("d PATH"), then
"errors N", "lost N", "dirty 0|1", "percent N", and each error as "! WHY". Exit 0 when there is no error."""
import json, struct, sys, zlib


def rot16(s, x):
    return ((((s & 1) << 15) | (s >> 1)) + x) & 0xFFFF


def main(path, as_json=False):
    f = open(path, "rb")
    b = f.read(512)
    errors, lost = [], 0
    if b[3:11] != b"EXFAT   ":
        print("! not exFAT")
        return 1
    ss, cs_shift = b[108], b[108] + b[109]
    sec, cl = 1 << ss, 1 << cs_shift
    fat_off, fat_len, heap, ncl, rootc = struct.unpack_from("<IIIII", b, 80)
    flags, nfats, pct = struct.unpack_from("<H", b, 106)[0], b[110], b[112]
    fat_base = (fat_off + (fat_len if flags & 1 else 0)) * sec

    def rd(off, n):
        f.seek(off)
        return f.read(n)

    def fat(c):
        return struct.unpack("<I", rd(fat_base + 4 * c, 4))[0]

    def coff(c):
        return heap * sec + (c - 2) * cl

    def chain(first, n, nofat):
        out = []
        c = first
        for i in range(n):
            if not 2 <= c < ncl + 2:
                errors.append(f"cluster {c} out of range in a chain from {first}")
                break
            out.append(c)
            if i + 1 == n:
                break
            c = c + 1 if nofat else fat(c)
        return out

    def fat_chain(first):
        out, c = [], first
        while 2 <= c < ncl + 2 and len(out) <= ncl:
            out.append(c)
            c = fat(c)
        if c != 0xFFFFFFFF:
            errors.append(f"a chain from {first} ends in {c:#x}")
        return out

    held = {}

    def hold(cs, who):
        for c in cs:
            if c in held:
                errors.append(f"cluster {c} held by {held[c]} and {who}")
            held[c] = who

    def stream_bytes(cs, n):
        return b"".join(rd(coff(c), cl) for c in cs)[:n]

    # the root: its chain, its critical entries
    root_cs = fat_chain(rootc)
    hold(root_cs, "/")
    root = stream_bytes(root_cs, len(root_cs) * cl)
    bm = up = None
    for i in range(0, len(root), 32):
        t = root[i]
        if t == 0:
            break
        if t == 0x81 and (root[i + 1] & 1) == (flags & 1):
            first, ln = struct.unpack_from("<IQ", root, i + 20)
            bm = (first, ln)
        elif t == 0x82:
            first, ln = struct.unpack_from("<IQ", root, i + 20)
            up = (first, ln)
    if not bm or not up:
        print("! no bitmap or up-case table")
        return 1
    bm_cs = fat_chain(bm[0])
    hold(bm_cs, "(bitmap)")
    bitmap = stream_bytes(bm_cs, bm[1])
    up_cs = fat_chain(up[0])
    hold(up_cs, "(up-case table)")
    ub = stream_bytes(up_cs, up[1])
    upcase, ch, i = {}, 0, 0
    while i + 2 <= len(ub):
        v = struct.unpack_from("<H", ub, i)[0]
        i += 2
        if v == 0xFFFF and i + 2 <= len(ub):
            ch += struct.unpack_from("<H", ub, i)[0]
            i += 2
            continue
        upcase[ch] = v
        ch += 1

    files, dirs = [], []

    def walk(data, dpath):
        i = 0
        while i < len(data):
            t = data[i]
            if t == 0:
                return
            if t < 0x80 or t >= 0xC0 or t in (0x81, 0x82, 0x83):
                if 0xA0 <= t < 0xC0:
                    i += 32 * (1 + data[i + 1])
                    continue
                if t >= 0xC0:
                    errors.append(f"{dpath}: a secondary entry without its set at {i}")
                i += 32
                continue
            if t != 0x85:
                errors.append(f"{dpath}: an unknown primary entry {t:#x} at {i}")
                i += 32
                continue
            sc = data[i + 1]
            st = data[i:i + 32 * (sc + 1)]
            s = 0
            for k, x in enumerate(st):
                if k not in (2, 3):
                    s = rot16(s, x)
            if len(st) < 96 or s != struct.unpack_from("<H", st, 2)[0]:
                errors.append(f"{dpath}: a set at {i} whose checksum is wrong")
                i += 32
                continue
            attr = struct.unpack_from("<H", st, 4)[0]
            if st[32] != 0xC0:
                errors.append(f"{dpath}: a set at {i} without its stream entry")
                i += 32 * (sc + 1)
                continue
            gflags, nl, nh = st[33], st[35], struct.unpack_from("<H", st, 36)[0]
            vdl, first, ln = struct.unpack_from("<Q", st, 40)[0], struct.unpack_from("<I", st, 52)[0], struct.unpack_from("<Q", st, 56)[0]
            name = []
            for k in range((nl + 14) // 15):
                e = st[64 + 32 * k: 96 + 32 * k]
                if not e or e[0] != 0xC1:
                    errors.append(f"{dpath}: a set at {i} with a missing name entry")
                    break
                name += list(struct.unpack_from("<15H", e, 2))
            name = name[:nl]
            h = 0
            for u in name:
                u = upcase.get(u, u)
                h = rot16(h, u & 0xFF)
                h = rot16(h, u >> 8)
            nm = struct.pack(f"<{len(name)}H", *name).decode("utf-16-le", errors="replace")
            full = dpath.rstrip("/") + "/" + nm
            if h != nh:
                errors.append(f"{full}: NameHash {nh:#06x}, the up-case table gives {h:#06x}")
            if not gflags & 1 or vdl > ln or (first == 0) != (ln == 0):
                errors.append(f"{full}: a stream whose numbers do not fit (flags {gflags}, vdl {vdl}, first {first}, length {ln})")
            n = (ln + cl - 1) // cl
            cs = chain(first, n, gflags & 2) if first else []
            hold(cs, full)
            if attr & 0x10:
                dirs.append(full)
                if vdl != ln:
                    errors.append(f"{full}: a directory whose valid data length is not its length")
                walk(stream_bytes(cs, ln), full)
            else:
                data_ = stream_bytes(cs, min(vdl, ln)) + bytes(ln - min(vdl, ln)) if ln < (1 << 28) else b""
                files.append((ln, zlib.crc32(data_) & 0xFFFFFFFF, full, attr))
            i += 32 * (sc + 1)

    walk(root, "/")
    for c in range(2, ncl + 2):
        used = bitmap[(c - 2) >> 3] >> ((c - 2) & 7) & 1
        if c in held and not used:
            errors.append(f"cluster {c} held by {held[c]} but free in the bitmap")
        elif used and c not in held:
            lost += 1
    out = {"files": {p: [s, crc] for s, crc, p, a in files}, "dirs": dirs, "errors": errors, "lost": lost,
           "dirty": (flags >> 1) & 1, "percent": pct, "nclus": ncl, "nfree": sum(1 for c in range(2, ncl + 2) if not bitmap[(c - 2) >> 3] >> ((c - 2) & 7) & 1)}
    if as_json:
        print(json.dumps(out))
    else:
        for s, crc, p, a in files:
            print(f"f {s} {crc:08x} {p}")
        for d in dirs:
            print(f"d {d}")
        print(f"errors {len(errors)}\nlost {lost}\ndirty {out['dirty']}\npercent {pct}")
        for e in errors:
            print("!", e)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], "--json" in sys.argv[2:]))
