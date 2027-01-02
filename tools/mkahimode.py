#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""mkahimode.py OUT: DEVS:AudioModes/ZENIX, the modes ahi.device offers for zenix.audio (docs/d141-ahi.md 3): an IFF AHIM
with the driver's name (AUDN) and one AUDM for each mode, a tag list whose AHIDB_Name is an offset from its start. The ids
0x005A0001 and 2 are in AHI's free range (its MODE_ID.md)."""
import struct
import sys

DB = 0x80000000                         # AHIDB_*: devices/ahi.h's numbers


def mode(ident, stereo, name):
    tags = [DB + 100, ident,            # AudioID
            DB + 103, 1,                # Volume
            DB + 104, 1,                # Panning
            DB + 105, stereo,           # Stereo
            DB + 106, 0,                # HiFi
            DB + 108, 0,                # MultTable
            DB + 0x8000 + 109, 0,       # Name: an offset
            0]
    tags[13] = 4 * len(tags)
    body = struct.pack(">%dI" % len(tags), *tags) + name.encode() + b"\0"
    return b"AUDM" + struct.pack(">I", len(body)) + body + b"\0" * (len(body) & 1)


drv = b"zenix\0"
form = b"AHIM" + b"AUDN" + struct.pack(">I", len(drv)) + drv
form += mode(0x005A0001, 1, "Zenix:stereo++") + mode(0x005A0002, 0, "Zenix:mono")
with open(sys.argv[1], "wb") as f:
    f.write(b"FORM" + struct.pack(">I", len(form)) + form)
