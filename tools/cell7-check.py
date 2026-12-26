#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""A terminal window's 7 x 7 text on a screenshot against the font file (tools/con7-test.sh desk, DESIGN D133).
usage: cell7-check.py SHOT.png GEOM FONT.zcf TEXT ROWS COLS [desk X Y]
TEXT: the lines the window must show, the last ROWS - 1 of them (its last row holds the cursor and is not compared); a
line starting with ^B, ^U or ^I (those two characters) is bold, underlined or inverse. The window's inside is looked
for around the screen; every pixel of its text must fit. Prints where it was found."""
import collections
import os
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import importlib
dt = importlib.import_module("dpy-test")


def main(a):
    at = dt.load(a[0], a[1])
    d = open(a[2], "rb").read()
    be = lambda o: d[o] << 8 | d[o + 1]
    pages = be(12)

    def glyph(ch):
        o = ord(ch)
        p = d[32 + (o >> 7)]
        e = be(544 + 256 * (p - 1) + 2 * (o & 127)) if p else 0
        g = 544 + 256 * pages + 8 * (e - 256 if e else 0)
        return d[g:g + 7]
    rows, cols = int(a[4]), int(a[5])
    lines = open(a[3], encoding="utf-8").read().split("\n")[:-1][-(rows - 1):]
    want = []
    for ln in lines:
        m, s = (ln[1], ln[2:]) if ln[:1] == "^" and ln[1:2] in "BUI" and len(ln) > 1 else ("", ln)
        g = [glyph(c) for c in s]
        for r in range(7):
            row = []
            for x in range(cols * 7):
                k, b = divmod(x, 7)
                v = k < len(g) and (g[k][r] >> (7 - b) & 1 or (m == "B" and b and g[k][r] >> (8 - b) & 1))
                if k < len(g) and m == "U" and r == 6:
                    v = 1
                if k < len(g) and m == "I":
                    v = not v
                row.append(1 if v else 0)
            want.append(row)
    h, w = len(want), cols * 7
    px = [[at(x, y) for x in range(640)] for y in range(256)]
    ink = [(x, y) for y in range(h) for x in range(w) if want[y][x]]
    probe = ink[::max(1, len(ink) // 60)]
    best = None
    for y0 in range(8, 256 - h + 1):
        for x0 in range(0, 640 - w + 1):
            c = px[y0 + probe[0][1]][x0 + probe[0][0]]
            if any(px[y0 + y][x0 + x] != c for x, y in probe):
                continue
            bg = collections.Counter(px[y0 + y][x0 + x] for y in range(0, h, 5) for x in range(0, w, 9)
                                     if not want[y][x]).most_common(1)[0][0]
            bad = sum(px[y0 + y][x0 + x] != (c if want[y][x] else bg) for y in range(h) for x in range(w))
            if bg != c and (best is None or bad < best[0]):
                best = (bad, x0, y0, c, bg)
    if not best:
        print("cell7-check: the text is nowhere on the screen")
        return 1
    print("cell7-check: %d x %d pixels at %d,%d: %d wrong, %d with ink" % (w, h, best[1], best[2], best[0], len(ink)))
    return best[0] != 0


sys.exit(main(sys.argv[1:]))
