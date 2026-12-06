#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""A graphics card's driver (DESIGN D65, docs/d65-native-rtg.md 4): the ZEXE image of card/start.S, card/con.c and the
card's own file, with the CRC32 of the whole file written into its "ZCRD" header (offset 32: magic, layout, CRC, flags,
the matches, the name; the CRC is taken with its own four bytes zero). gfxcard refuses a driver whose CRC is wrong.

usage: mkcarddrv.py in.zx out.card
"""
import struct
import sys
import zlib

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
d[40:44] = bytes(4)
d[40:44] = struct.pack(">I", zlib.crc32(bytes(d)) & 0xFFFFFFFF)
open(out, "wb").write(d)
name = d[80:96].split(b"\0")[0].decode()
print(f"{out}: card driver {name}, image {image} bytes, memory {mem} bytes")
