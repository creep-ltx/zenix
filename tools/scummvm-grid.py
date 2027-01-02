#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""scummvm-grid.py NAME PICTURE.png OUT.txt: the picture (its black border left out) as 16 x 10 mean colours, compared
with NAME's in tools/tests/scummvm.grid; written to OUT.txt as such a line, to be looked at and added by hand. Exit
status 0: at most one cell in eight differs (people and smoke move), and the picture is not of one colour."""
import os, sys
from PIL import Image

name, pic, out = sys.argv[1:4]
im = Image.open(pic).convert("RGB")
box = im.point(lambda v: 255 if v > 16 else 0).getbbox() or (0, 0) + im.size
im = im.crop(box).resize((16, 10), Image.BOX)
g = [im.getpixel((x, y)) for y in range(10) for x in range(16)]
open(out, "w").write(name + " " + " ".join("%02x%02x%02x" % p for p in g) + "\n")
ref = None
f = os.path.join(os.path.dirname(os.path.abspath(__file__)), "tests", "scummvm.grid")
for line in open(f) if os.path.exists(f) else ():
    w = line.split()
    if w and w[0] == name:
        ref = [tuple(bytes.fromhex(x)) for x in w[1:]]
if not ref:
    sys.exit("scummvm-grid: no picture %s to compare with (this one is in %s)" % (name, out))
bad = sum(max(abs(a - b) for a, b in zip(p, q)) > 32 for p, q in zip(g, ref))
print("scummvm-grid: %s: %d of %d cells differ" % (name, bad, len(g)))
sys.exit(0 if bad <= len(g) // 8 and len(set(g)) > 8 else 1)
