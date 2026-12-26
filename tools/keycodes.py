#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Text as Amiga raw key codes for `gcontest keys` (the desktop's tests, DESIGN D38): each character's key down and
up, with Shift around it when the keymap needs it, read from the keymap's file (rootfs/usr/share/keymaps/NAME.keymap; sv is the kernel's built-in one).

usage: keycodes.py [-m sv|us|gb|de] [-c N] TEXT  ->  lines of hex codes, each at most N codes (-c), split only between
                                               characters ("\\n" in TEXT is Return)"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def keymap(name):
    """the plain and Shift layers of /usr/share/keymaps/NAME.keymap as the image has it (rootfs/; tools/mkkeymaps.py
    checks that sv is the kernel's built-in table)"""
    layers = {}
    for line in open(os.path.join(ROOT, "rootfs", "usr", "share", "keymaps", name + ".keymap")):
        w = line.split()
        if w and w[0].rstrip("+") in ("plain", "shift"):
            layers.setdefault(w[0].rstrip("+"), []).extend(int(x, 16) for x in w[1:])
    return [layers["plain"], layers["shift"]]


def codes(text, name="sv", chunk=0):
    normal, shifted = keymap(name)
    out = []
    lines = []
    for ch in text:
        if chunk and len(out) + 4 > chunk:      # a line ends between two characters: never inside Shift's codes
            lines.append(out)
            out = []
        if ch == "\n":
            out += [0x44, 0xC4]
            continue
        if ch == " ":
            out += [0x40, 0xC0]
            continue
        if ch == "\t":
            out += [0x42, 0xC2]
            continue
        o = ord(ch)
        if o in normal:
            k = normal.index(o)
            out += [k, k | 0x80]
        elif o in shifted:
            k = shifted.index(o)
            out += [0x60, k, k | 0x80, 0xE0]
        else:
            sys.exit("keycodes: %r is not on the %s keymap's plain or Shift layer" % (ch, name))
    lines.append(out)
    return "\n".join(" ".join("%02x" % c for c in l) for l in lines if l)


if __name__ == "__main__":
    a = sys.argv[1:]
    m, chunk = "sv", 0
    while a[:1] in (["-m"], ["-c"]):
        if a[0] == "-m":
            m = a[1]
        else:
            chunk = int(a[1])
        a = a[2:]
    print(codes(" ".join(a).replace("\\n", "\n"), m, chunk))
