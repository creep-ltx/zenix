#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# Archives for zine install's test (DESIGN D57, docs/d57-zine-guest.md 15.12 and 15.14): packed with tools/mkarc.py's
# writer, nobody's programs (the "programs" are a hunk header and a few bytes; nothing of them is run by the test).
#   evil.lha   a tool whose name would run a command if a menu line were not quoted (and its tool icon)
#   badname.lha  a name with a newline (refused)
#   loose.lha  a tool with a library, HippoPlayer.group and an S folder beside it (each to its SYS: folder)
#   deep.lha   two folders, the tool (with its icon) in one of them, a program without an icon in the other
#   Tool.lzx   an LZX archive: a folder with a program and no icon (a "zine -g" menu entry)
# usage: tools/zine-arcs.py FOLDER
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mkarc

HUNK = struct.pack(">IIIIIII", 0x3F3, 0, 1, 0, 0, 1, 0x3E9) + struct.pack(">II", 1, 0x4E754E75) + struct.pack(">I", 0x3F2)


def icon(tool=True):
    """A DiskObject (78 bytes) of a tool (WBTOOL 3) or a drawer (2), no images, nothing after it."""
    d = bytearray(78)
    d[0:4] = b"\xe3\x10\x00\x01"
    d[48] = 3 if tool else 2
    struct.pack_into(">I", d, 74, 4096)
    return bytes(d)


def main(out):
    os.makedirs(out, exist_ok=True)
    evil = b"x';touch BAD;'"
    with open(os.path.join(out, "evil.lha"), "wb") as f:
        f.write(mkarc.lha_member(evil, HUNK) + mkarc.lha_member(evil + b".info", icon()) + b"\0")
    with open(os.path.join(out, "badname.lha"), "wb") as f:
        f.write(mkarc.lha_member(b"two\nlines", HUNK) + b"\0")
    with open(os.path.join(out, "loose.lha"), "wb") as f:
        f.write(b"".join(mkarc.lha_member(n, d) for n, d in (
            (b"Loose", HUNK), (b"Loose.info", icon()), (b"loose.library", HUNK), (b"HippoPlayer.group", b"group\n"),
            (b"S/Loose.prefs", b"prefs\n"))) + b"\0")
    with open(os.path.join(out, "deep.lha"), "wb") as f:
        f.write(b"".join(mkarc.lha_member(n, d) for n, d in (
            (b"Deep/Deep", HUNK), (b"Deep/Deep.info", icon()), (b"Deep/deep.library", HUNK),
            (b"Support/Other", HUNK))) + b"\0")
    with open(os.path.join(out, "Tool.lzx"), "wb") as f:
        f.write(mkarc.LZX_HEAD + mkarc.lzx_member(b"Tool/Tool", HUNK, mode=0) +
                mkarc.lzx_member(b"Tool/Tool.readme", b"a test tool\n", mode=0))


if __name__ == "__main__":
    main(sys.argv[1])
