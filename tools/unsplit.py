#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""unsplit.py IN OUT [LIKE]: a ZEXE or ZEXL program without its split record (docs/d129-process-memory.md 3), as tools/mkzexe.py
writes it without --split and as zld writes it: the record cut off, the relocation table in ascending order again. Any
other file is copied as it is. For tools/zld-host-test.sh."""
import struct
import sys

d = open(sys.argv[1], "rb").read()
if d[4:8] in (b"ZEXE", b"ZEXL") and d[-16:-12] == b"ZSPL":
    n, off = struct.unpack(">II", d[16:24])
    rel = sorted(struct.unpack(">%dI" % n, d[off:off + 4 * n]))
    img = struct.unpack(">I", d[8:12])[0]
    if len(sys.argv) > 3 and struct.unpack(">I", d[-12:-8])[0] == img:
        # no data part: --split filled the image with zeros up to where the bss starts; as long as LIKE's again
        end = struct.unpack(">I", open(sys.argv[3], "rb").read(12)[8:])[0]
        if end > img or any(d[end:img]):
            end = img
        d = d[:8] + struct.pack(">I", end) + d[12:20] + struct.pack(">I", off - img + end) + d[24:end] + d[img:]
        off -= img - end
    d = d[:off] + struct.pack(">%dI" % n, *rel) + d[off + 4 * n:-16]
open(sys.argv[2], "wb").write(d)
