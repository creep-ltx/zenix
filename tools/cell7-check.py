#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""A terminal window's 7 x 7 text on a screenshot against the font file (tools/con7-test.sh desk, DESIGN D133).
usage: cell7-check.py SHOT.png GEOM FONT.zcf TEXT ROWS COLS X Y
TEXT: the lines the window must show, the last ROWS - 1 of them (its last row holds the cursor and is not compared); a
line starting with ^B, ^U or ^I (those two characters) is bold, underlined or inverse. X, Y: the window's
inside on the Amiga's screen. Every pixel of its text must fit."""
import os
import sys
import numpy as np
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import importlib
dt = importlib.import_module("dpy-test")


def main(a):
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
    # the screenshot has about 1.28 x 2.55 of its pixels to one of the Amiga's, neighbours blended across: that picture
    # is made from the wanted one, its exact scale and place fitted, and every pixel compared
    h, w = len(want), cols * 7
    pad = np.pad(np.array(want, float), ((0, 0), (3, 3)))
    im = np.array(Image.open(a[0]).convert("L"), float)
    x0, y0 = float(a[6]), float(a[7])
    left, _, top, _ = dt.geometry(a[1])
    best = None

    def fit(pw, lh, dx, dy):
        x = left + x0 * pw + dx
        s = np.arange(int(x) + 3, int(x + w * pw) - 3)
        u = (s + .5 - x) / pw - .5
        k = np.floor(u).astype(int)
        cov = (1 - (u - k)) * pad[:, k + 3] + (u - k) * pad[:, k + 4]
        got = im[(top + dy + (y0 + np.arange(h) + .5) * lh).astype(int)][:, s]
        bg, fg = np.median(got[cov < .02]), np.median(got[cov > .98])
        e = np.abs(got - (bg + (fg - bg) * cov))
        return int((e > .35 * abs(fg - bg)).sum()) if abs(fg - bg) > 60 else e.size, float(e.mean()), e.size
    for lh in np.arange(2.548, 2.566, .002):
        for dy in (-1, 0, 1):
            for pw in (1.2765, 1.278):
                for dx in np.arange(-1, 1.7, .15):
                    r = fit(pw, lh, dx, dy)
                    if best is None or r < best:
                        best = r
    print("cell7-check: %d rows of %d columns: %d of %d pixels wrong (mean difference %.1f of 255)" %
          (rows - 1, cols, best[0], best[2], best[1]))
    return best[0] > 0


sys.exit(main(sys.argv[1:]))
