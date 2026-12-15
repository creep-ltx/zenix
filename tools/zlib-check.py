#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Load a ZLB1 library and a ZEXL program as the kernel does (kernel/proc.c: lib_open, fill_v2, lib_bind) and check
every import against the program's ELF (DESIGN D72, tools/zlib-host-test.sh).

  tools/zlib-check.py LIB.elf LIB PROG.elf PROG.zx
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mkzexe  # noqa: E402

CODE, BASE = 0x400000, 0x100000         # where the "kernel" puts the library's code and the program's block


def u32(b, o):
    return struct.unpack(">I", b[o:o + 4])[0]


def fail(msg):
    sys.exit("FAIL " + msg)


def main():
    lelf, lib, pelf, prog = sys.argv[1:5]
    L = open(lib, "rb").read()
    if L[4:8] != b"ZLB1" or L[0:2] != b"\x4a\xfc":
        fail(f"{lib}: no ZLB1 header")
    ts, ds, ms, nrc, nrd, roff, exp_off, nexp = struct.unpack(">8I", L[8:40])
    if ts % 16 or ts > len(L) or ds > len(L) - ts or roff < ts + ds or (nrc + nrd) * 4 > len(L) - roff \
            or ms < ds or exp_off & 3 or exp_off < 40 or exp_off + 4 * nexp > ts:
        fail(f"{lib}: header out of its rules")
    names = [n.strip() for n in open(os.path.join(os.path.dirname(lelf), "zl", "libzt.list")) if n.strip()]
    if len(names) != nexp:
        fail(f"{lib}: {nexp} exports, the list has {len(names)}")
    LE = mkzexe.Elf(lelf)
    lsym = {s["name"]: s["value"] for s in LE.syms if s["name"] and s["bind"] in (1, 2)}
    ex = [u32(L, exp_off + 4 * i) for i in range(nexp)]
    for i, n in enumerate(names):
        if lsym.get(n) != ex[i]:
            fail(f"{lib}: slot {i} ({n}) holds {ex[i]:#x}, the symbol is at {lsym.get(n)}")

    P = bytearray(open(prog, "rb").read())
    if P[4:8] != b"ZEXL":
        fail(f"{prog}: no ZEXL header")
    isz, msz, nrel, roff, stack, nimp = struct.unpack(">6I", P[8:32])
    path = bytes(P[32:56]).split(b"\0")[0].decode()
    if path != "/lib/libzt.1" or nimp > isz // 4 or roff + 4 * nrel + 8 * nimp > len(P):
        fail(f"{prog}: header out of its rules (library {path!r})")
    rel = [u32(P, roff + 4 * i) for i in range(nrel)]
    imp = [(u32(P, roff + 4 * nrel + 8 * i), u32(P, roff + 4 * nrel + 8 * i + 4)) for i in range(nimp)]
    img = bytearray(P[:isz])
    for r in rel:                                   # fill_fs: the image relocated
        struct.pack_into(">I", img, r, (u32(img, r) + BASE) & 0xFFFFFFFF)
    ldata = BASE + ((msz + 15) & ~15)
    bound = {}
    for at, v in imp:                               # lib_bind
        s, add = v >> 16, (v & 0xFFFF) - (0x10000 if v & 0x8000 else 0)
        if s >= nexp or at > isz - 4 or at & 1:
            fail(f"{prog}: import at {at:#x} slot {s} refused by the kernel's rules")
        e = ex[s]
        bound[at] = ((CODE + e if e < ts else ldata + e - ts) + add) & 0xFFFFFFFF
        struct.pack_into(">I", img, at, bound[at])
    if set(bound) & set(rel):
        fail(f"{prog}: a place both relocated and imported")

    # every reference the ELF makes to an import: bound to that symbol in the library
    PE = mkzexe.Elf(pelf)
    seen, tails = 0, 0
    for sec, off, typ, sym, add in PE.relas():
        v = sym["value"]
        if not (sym["shndx"] == mkzexe.SHN_ABS and mkzexe.IMP_BASE <= v < mkzexe.IMP_BASE + 0x10000000):
            continue
        name = sym["name"]
        a = lsym[name]
        want = ((CODE + a if a < ts else ldata + a - ts) + add) & 0xFFFFFFFF
        if typ == 4:                                # a tail call or bsr.l: now jmp/jsr abs.l
            if bytes(img[off - 2:off]) not in (b"\x4e\xf9", b"\x4e\xb9"):
                fail(f"{prog}: the branch to {name} at {off:#x} was not rewritten")
            tails += 1
        if bound.get(off) != want:
            fail(f"{prog}: {name}+{add} at {off:#x} bound to {bound.get(off)}, wanted {want:#x}")
        seen += 1
    if seen != nimp:
        fail(f"{prog}: {nimp} imports in the file, {seen} references in the ELF")
    print(f"{nimp} imports bound as the kernel binds them ({tails} branches made jmp/jsr abs.l), "
          f"{nrel} relocations; the library: {nexp} exports, {ts} bytes shared")


if __name__ == "__main__":
    main()
