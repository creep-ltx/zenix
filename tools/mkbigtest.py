#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""ZINE's big test program (docs/d29-zine.md 16.12): zbig, whose file and hunks do not fit in memory together on the
test machine (A1200, 2 MB chip, 4 MB fast), so `zine` loads it from its file before the hand-over; and its folder,
too big for ZINE's volume there: a small data file (in), a large one and an archive (left out). From an assembled
object (zbig.S, position-independent; its longwords at 4 and 8 are relocated to the data hunks):
    hunk 0 code; hunk 1 data in chip RAM, CHIPKB KB, longword i = 0xC0000000 | i;
    hunk 2 data in fast RAM, FASTKB KB, longword i = 0xFA000000 | i; a BSS hunk of 64 KB (any memory)
usage: mkbigtest.py zbig.o OUTDIR      (writes OUTDIR/zbig, zbig.small, zbig.huge, zbig.mid1-20, zbig.part, zbig-pack.lha)
Also OUTDIR/../lean/zlean (d29 16.19): a plain program whose file is big beside the test machine's memory (LEANKB KB,
a fast data hunk of longwords 0xFA000000 | i) but fits with its hunks, so zine loads it from its file and does not
keep the file (16.18's lean path B), its fast hunk asked for below 16 MB; it exits 0 when the hunk's first and last
longwords are right and it lies below 16 MB, 1 or 2 otherwise. Its code is assembled here (LEANSRC)."""
import os
import struct
import subprocess
import sys
import tempfile

CHIPKB, FASTKB = 1500, 1250
src, out = sys.argv[1:3]
prefix = os.environ.get("TOOLPREFIX", "m68k-elf-")
rel = subprocess.run([prefix + "readelf", "-r", src], capture_output=True, text=True, check=True).stdout
if "Relocation section" in rel:
    sys.exit(f"{src}: has relocations; the test program is position-independent (PC-relative) code only")
with tempfile.TemporaryDirectory() as d:
    b = os.path.join(d, "text.bin")
    subprocess.run([prefix + "objcopy", "-O", "binary", "-j", ".text", src, b], check=True)
    code = open(b, "rb").read()
code += bytes(-len(code) % 4)
nc, n1, n2 = len(code) // 4, CHIPKB * 256, FASTKB * 256
h = struct.pack(">IIIII", 0x3F3, 0, 4, 0, 3)
h += struct.pack(">IIII", nc, n1 | 1 << 30, n2 | 2 << 30, 16384)
h += struct.pack(">II", 0x3E9, nc) + code
h += struct.pack(">IIIIIIII", 0x3EC, 1, 1, 4, 1, 2, 8, 0) + struct.pack(">I", 0x3F2)
for n, tag, mem in ((n1, 0xC0000000, 1 << 30), (n2, 0xFA000000, 2 << 30)):
    h += struct.pack(">II", 0x3EA | mem, n)
    h += b"".join(struct.pack(">I", tag | i) for i in range(n)) + struct.pack(">I", 0x3F2)
h += struct.pack(">III", 0x3EB, 16384, 0x3F2)
os.makedirs(out, exist_ok=True)
open(os.path.join(out, "zbig"), "wb").write(h)
os.chmod(os.path.join(out, "zbig"), 0o755)
open(os.path.join(out, "zbig.small"), "wb").write(b"SMALL DATA FILE\n" * 64)
# d29 16.23: read from the disk during the session, so its longwords tell where they are: i = 0x4E000000 | i
# (400 KB since 2026-11-14: with 1.5 MB and the files below the test disk had too little room left for
# tools/ide-speed-test.sh's three 1 MB files)
open(os.path.join(out, "zbig.huge"), "wb").write(b"".join(struct.pack(">I", 0x4E000000 | i) for i in range(400 * 256)))
# d29 16.23/16.24: twenty files of 60 KB (under the 64 KB that stay on the disk anyway), together more than the volume's
# budget on the test machine (about 1 MB; 1,200 KB is the margin: should its free fast RAM grow by 200 KB, zine-emu-test
# fails loudly and more files are needed): the ones it leaves out stay on the disk instead; longword i of zbig.midK =
# 0x4D000000 | K << 20 | i
for k in range(1, 21):
    open(os.path.join(out, "zbig.mid%d" % k), "wb").write(b"".join(struct.pack(">I", 0x4D000000 | k << 20 | i)
                                                              for i in range(60 * 256)))
# d29 16.62: a program of 70 KB (larger than the files above, so it stays on the disk as the first of them): a code hunk
# (moveq #0,d0; rts) and a data hunk of longwords 0xFB000000 | i
PARTKB = 70
n = PARTKB * 256
part = struct.pack(">IIIIIII", 0x3F3, 0, 2, 0, 1, 1, n) + struct.pack(">III", 0x3E9, 1, 0x70004E75)
part += struct.pack(">III", 0x3F2, 0x3EA, n) + b"".join(struct.pack(">I", 0xFB000000 | i) for i in range(n))
open(os.path.join(out, "zbig.part"), "wb").write(part + struct.pack(">I", 0x3F2))
# an archive under 64 KB, so it is not on the disk by its size: the folder over the budget leaves it out (archives first)
open(os.path.join(out, "zbig-pack.lha"), "wb").write(b"\x00-lh5-" + bytes(40 * 1024))

# zlean (d29 16.19)
LEANKB = 420
LEANSRC = """
    .text
start:  bra.w   main
p_fast: .long   0
main:   move.l  p_fast(%%pc),%%a0
        moveq   #1,%%d0
        cmp.l   #0xFA000000,(%%a0)
        bne.s   9f
        move.l  %%a0,%%a1
        add.l   #4*%d,%%a1
        cmp.l   #0xFA000000+%d,(%%a1)
        bne.s   9f
        moveq   #2,%%d0
        cmp.l   #0x01000000,%%a1
        bcc.s   9f
        moveq   #0,%%d0
9:      rts
""" % (LEANKB * 256 - 1, LEANKB * 256 - 1)
with tempfile.TemporaryDirectory() as d:
    open(os.path.join(d, "l.s"), "w").write(LEANSRC)
    subprocess.run([prefix + "as", "-m68020", "-o", os.path.join(d, "l.o"), os.path.join(d, "l.s")], check=True)
    subprocess.run([prefix + "objcopy", "-O", "binary", "-j", ".text", os.path.join(d, "l.o"), os.path.join(d, "l.bin")],
                   check=True)
    code = open(os.path.join(d, "l.bin"), "rb").read()
code += bytes(-len(code) % 4)
nc, n = len(code) // 4, LEANKB * 256
h = struct.pack(">IIIII", 0x3F3, 0, 2, 0, 1) + struct.pack(">II", nc, n | 2 << 30)
h += struct.pack(">II", 0x3E9, nc) + code
h += struct.pack(">IIIII", 0x3EC, 1, 1, 4, 0) + struct.pack(">I", 0x3F2)   # p_fast: the longword after bra.w
h += struct.pack(">II", 0x3EA | 2 << 30, n) + b"".join(struct.pack(">I", 0xFA000000 | i) for i in range(n))
h += struct.pack(">I", 0x3F2)
lean = os.path.join(out, "..", "lean")
os.makedirs(lean, exist_ok=True)
open(os.path.join(lean, "zlean"), "wb").write(h)
os.chmod(os.path.join(lean, "zlean"), 0o755)
