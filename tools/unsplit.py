#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""unsplit.py IN OUT: a ZEXE or ZEXL program without its split record (docs/d129-process-memory.md 3), as tools/mkzexe.py
writes it without --split and as zld writes it: the record cut off, the relocation table in ascending order again. Any
other file is copied as it is. For tools/zld-host-test.sh."""
import struct
import sys

d = open(sys.argv[1], "rb").read()
if d[4:8] in (b"ZEXE", b"ZEXL") and d[-16:-12] == b"ZSPL":
    n, off = struct.unpack(">II", d[16:24])
    rel = sorted(struct.unpack(">%dI" % n, d[off:off + 4 * n]))
    d = d[:off] + struct.pack(">%dI" % n, *rel) + d[off + 4 * n:-16]
open(sys.argv[2], "wb").write(d)
