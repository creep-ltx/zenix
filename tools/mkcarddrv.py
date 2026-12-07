#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""A graphics card's driver (DESIGN D65, docs/d65-native-rtg.md 4): the ZEXE image of card/start.S, card/con.c and the
card's own file, with the CRC32 of the whole file written into its "ZCRD" header (offset 32: magic, layout, CRC, flags,
the matches, the name; the CRC is taken with its own four bytes zero). gfxcard refuses a driver whose CRC is wrong.
DESIGN D69 11a: with the ELF given, the end of its code and constants (.text and .rodata: what never changes after the
relocation) goes into the ZEXE header's +28 (the stage0 field, which no card driver has) before the CRC: the kernel
sums those bytes at the load and ZINE's check compares the sum after a session, as for the debugger's part (D68).

usage: mkcarddrv.py in.zx out.card [in.elf]
"""
import struct
import sys
import zlib



def ro_end(elf):
    """the highest end of an allocated section before .data (ELF32 big-endian, linked at 0 by link/user.ld)"""
    e = open(elf, "rb").read()
    if e[:4] != b"\x7fELF" or e[4] != 1 or e[5] != 2:
        sys.exit(f"{elf}: not a 32-bit big-endian ELF")
    shoff, = struct.unpack(">I", e[32:36])
    shentsize, shnum, shstrndx = struct.unpack(">HHH", e[46:52])
    sec = [struct.unpack(">IIIIIIIIII", e[shoff + i * shentsize: shoff + i * shentsize + 40]) for i in range(shnum)]
    strtab = sec[shstrndx][4]
    end = 0
    for name, typ, flags, addr, off, size, *_ in sec:
        n = e[strtab + name: e.index(b"\0", strtab + name)].decode()
        if n in (".text", ".rodata") and flags & 2:
            end = max(end, addr + size)
    return end


src, out = sys.argv[1:3]
d = bytearray(open(src, "rb").read())
if d[4:8] != b"ZEXE" or d[32:36] != b"ZCRD":
    sys.exit(f"{src}: not a card driver (no ZEXE and ZCRD headers)")
image, mem, nrel, roff = struct.unpack(">IIII", d[8:24])
# the header must not be relocated (the kernel reads it before relocating)
for i in range(nrel):
    (o,) = struct.unpack(">I", d[roff + 4 * i: roff + 4 * i + 4])
    if 32 <= o < 96:
        sys.exit(f"{src}: a relocation inside the ZCRD header (offset {o})")
if len(sys.argv) > 3:
    image = struct.unpack(">I", d[8:12])[0]
    r = ro_end(sys.argv[3])
    if not 96 <= r <= image:
        sys.exit(f"{src}: code and constants end at {r}, outside the image of {image} bytes")
    d[28:32] = struct.pack(">I", r)
d[40:44] = bytes(4)
d[40:44] = struct.pack(">I", zlib.crc32(bytes(d)) & 0xFFFFFFFF)
open(out, "wb").write(d)
name = d[80:96].split(b"\0")[0].decode()
print(f"{out}: card driver {name}, image {image} bytes, memory {mem} bytes")
