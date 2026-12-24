#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Checks for tools/dpy-test.sh (DESIGN D38 steps 3-4) on screenshots taken by tools/shot.py, with the geometry that
tools/colour-test.py columns found ("x0 x1 yc h": an Amiga pixel is (x1 - x0 + 1) / 640 wide, a line h / 8 tall).

  dpy-test.py px SHOT GEOM X,Y,RGB ...   each Amiga pixel X, Y has the 12-bit colour RGB (within the screenshot's
                                         blur: the middle of the pixel, a tolerance of 40 a channel)
  dpy-test.py same A B GEOM [-x X,Y,W,H]... [-in X,Y,W,H]
                                         every Amiga pixel of shot B as in shot A (a tolerance of 40), outside the
                                         -x rectangles; with -in: also some pixel inside that rectangle differs
  dpy-test.py whole SHOT GEOM RGB W H    the pixels of colour RGB form one rectangle of W x H: its box H lines tall
                                         and W pixels wide within 2 (the screenshot's scaling blurs the sides), at
                                         least 98% of it that colour - a window's inside whole at one place (W 0: only
                                         its place and size printed)
  dpy-test.py moved A B GEOM X,Y,W,H NX,NY
                                         the rectangle X,Y,W,H of shot A is in shot B at line NY and the column
                                         nearest NX a multiple of 8 from X (a window's step), pixel for pixel inside its
                                         outermost ring (which blurs into what is around it): the screenshot's
                                         scaling samples a moved picture at another phase, so each pixel of B is
                                         a blend of A's pixels within 2 across and 1 up or down (each channel in their range,
                                         40 of tolerance: a shift of 2 pixels or more shows); the pointer, a box of
                                         at most 32 x 16 where the two differ, is left out - a window's picture the
                                         same at two places
  dpy-test.py title SHOT GEOM X0 X1 Y    the title bar's lines Y+2 .. Y+9: columns X0 .. X1-1 (the gap after a
                                         gadget) one colour, and the 12 columns after X1 hold another (the title)
  dpy-test.py differ A B GEOM X,Y,W,H    some Amiga pixel of the rectangle differs between shots A and B (a tolerance
                                         of 40): a clock's seconds moved on (D57 14.8)
  dpy-test.py samerect A B GEOM X,Y,W,H  every Amiga pixel of the rectangle as in shot A (a tolerance of 40)
  dpy-test.py colours SHOT GEOM X,Y,W,H N RGB...
                                         the rectangle holds each colour RGB (within 40) on at least N pixels
  dpy-test.py dbuf SHOT GEOM             gdbuf's frame (D57 21.1, a lores screen: two desktop pixels a pixel): the
                                         white box on line 115 at lores x, both bands (lines 4 and 251, sampled at
                                         eight places) in pen 1 + (x / 2) % 14 of gdbuf's palette; a torn picture (two
                                         frames) shows two pens or a band not the box's
  dpy-test.py truesize SHOT GEOM OUT     the screen as the Amiga has it, 640 x LINES, each pixel sampled at its middle
                                         (the true-size picture for the partner)
  dpy-test.py clock SHOT GEOM DIGITS X,Y,W,H HH:MM [ADD]
                                         the time drawn somewhere in the rectangle (five 8 x 8 cells) read against
                                         the shot DIGITS, whose first text line is "0123456789:" in the same font;
                                         it must be HH:MM plus ADD minutes, or a minute later (the shot comes after)
Prints what it found and exits 1 on a failure."""
import os
import sys
from PIL import Image

LINES = int(os.environ.get("DPY_LINES", "256"))   # the screen's lines (512 interlaced)
# DPY_FIELD 0 or 1: whole and moved look only at that field's lines of an interlaced screen (even or odd): a moving
# picture is in one place in each field, but the screenshot weaves two fields, which may show two places
FIELD = int(os.environ.get("DPY_FIELD", "-1"))


def geometry(path):
    x0, x1, yc, h = (float(v) for v in open(path).read().split()[:4])
    return x0, (x1 - x0 + 1) / 640, yc - 7.5 * h, h / 8


def rgb12(v):
    v = int(v, 16)
    return tuple(((v >> s) & 15) * 17 for s in (8, 4, 0))


def load(path, geom):
    im = Image.open(path).convert("RGB")
    x0, pw, top, lh = geometry(geom)
    px = im.load()
    return lambda x, y: px[int(x0 + (x + 0.5) * pw), int(top + (y + 0.5) * lh)]


def rect(v):
    x, y, w, h = (int(t) for t in v.split(","))
    return x, y, x + w, y + h


def same(a):
    A, B = load(a[0], a[2]), load(a[1], a[2])
    ex, inside, i = [], None, 3
    while i < len(a):
        if a[i] == "-x":
            ex.append(rect(a[i + 1]))
        elif a[i] == "-in":
            inside = rect(a[i + 1])
        i += 2
    bad, changed = [], 0
    for y in range(LINES):
        for x in range(640):
            pa, pb = A(x, y), B(x, y)
            diff = any(abs(p - q) > 40 for p, q in zip(pa, pb))
            if inside and inside[0] <= x < inside[2] and inside[1] <= y < inside[3]:
                changed += diff
                continue
            if diff and not any(r[0] <= x < r[2] and r[1] <= y < r[3] for r in ex):
                bad.append((x, y, pa, pb))
    print(f"same: {len(bad)} pixels differ outside" + (f", {changed} inside" if inside else "") +
          (f", e.g. {bad[:3]}" if bad else ""))
    return 1 if bad or (inside and not changed) else 0


def moved(a):
    A, B = load(a[0], a[2]), load(a[1], a[2])
    x0, y0, x1, y1 = rect(a[3])
    nx, ny = (int(t) for t in a[4].split(","))
    dx, dy = (nx - x0 + 4) // 8 * 8, ny - y0       # the window moves in 8-pixel steps across
    if not (0 <= x0 + dx and x1 + dx <= 640 and 0 <= y0 + dy and y1 + dy <= LINES):
        print("moved: not inside the screen")
        return 1
    bad = []
    for y in range(y0 + 1, y1 - 1):    # the outermost ring blurs into what is around it, different in A and B
        if FIELD >= 0 and (y + dy) % 2 != FIELD:
            continue
        for x in range(x0 + 1, x1 - 1):
            b, n = B(x + dx, y + dy), [A(x + u, y + v) for u in (-2, -1, 0, 1, 2) for v in (-1, 0, 1)]
            if any(c < min(q[k] for q in n) - 48 or c > max(q[k] for q in n) + 48 for k, c in enumerate(b)):
                bad.append((x, y))
    bx = (min(p[0] for p in bad), min(p[1] for p in bad), max(p[0] for p in bad) + 1, max(p[1] for p in bad) + 1) \
        if bad else None
    ptr = bx and bx[2] - bx[0] <= 32 and bx[3] - bx[1] <= 16
    print(f"moved: at {x0 + dx},{y0 + dy}, {len(bad)} pixels differ" +
          (f" in {bx[2] - bx[0]}x{bx[3] - bx[1]} at {bx[0]},{bx[1]}" if bad else "") + (" (the pointer)" if ptr else ""))
    return 0 if not bad or ptr else 1


def title(a):
    P = load(a[0], a[1])
    x0, x1, y = int(a[2]), int(a[3]), int(a[4])
    gap = {P(x, yy) for x in range(x0, x1) for yy in range(y + 2, y + 10)}
    ref = P(x0, y + 5)
    after = [P(x, yy) for x in range(x1, x1 + 12) for yy in range(y + 2, y + 10)]
    other = [c for c in after if any(abs(p - q) > 40 for p, q in zip(c, ref))]
    near = all(all(abs(p - q) <= 40 for p, q in zip(c, ref)) for c in gap)
    print(f"title: the gap {x0}..{x1 - 1} {'one colour' if near else 'not one colour: ' + str(sorted(gap)[:4])}, "
          f"{len(other)} title pixels after it")
    return 0 if near and other else 1


def whole(a):
    P = load(a[0], a[1])
    want, w, h = rgb12(a[2]), int(a[3]), int(a[4])
    xs, ys, n = [], [], 0
    for y in range(LINES):
        if FIELD >= 0 and y % 2 != FIELD:
            continue
        for x in range(640):
            if all(abs(p - q) <= 40 for p, q in zip(P(x, y), want)):
                xs.append(x)
                ys.append(y)
                n += 1
    if not n:
        print("whole: no pixel of that colour")
        return 1
    x0, y0, x1, y1 = min(xs), min(ys), max(xs) + 1, max(ys) + 1
    if FIELD >= 0:                      # the field's lines: h is the box's height in all lines, within one either way
        fill = n / ((x1 - x0) * ((y1 - y0 + 1) // 2))
        print(f"whole: at {x0},{y0} {x1 - x0}x{y1 - y0} in field {FIELD} ({fill:.0%} of it the colour)")
        tol = int(os.environ.get("DPY_TOL", "1"))
        # (DPY_TOL over 1: the other field's lines blend in, a move's step across, 8 pixels, and 93% filled: the comb)
        return 0 if abs(x1 - x0 - w) <= (2 if tol <= 1 else 8) and abs(y1 - y0 - h) <= tol and \
            fill >= (0.98 if tol <= 1 else 0.93) else 1
    fill = n / ((x1 - x0) * (y1 - y0))
    print(f"whole: at {x0},{y0} {x1 - x0}x{y1 - y0} ({fill:.0%} of it the colour)")
    return 0 if abs(x1 - x0 - w) <= 2 and y1 - y0 == h and fill >= 0.98 else 1


def differ(a):
    A, B = load(a[0], a[2]), load(a[1], a[2])
    x0, y0, x1, y1 = rect(a[3])
    n = sum(any(abs(p - q) > 40 for p, q in zip(A(x, y), B(x, y))) for y in range(y0, y1) for x in range(x0, x1))
    print(f"differ: {n} pixels differ")
    return 0 if n else 1


def samerect(a):
    return 1 - differ(a)


def colours(a):
    P = load(a[0], a[1])
    x0, y0, x1, y1 = rect(a[2])
    need, bad = int(a[3]), 0
    for c in a[4:]:
        want = rgb12(c)
        n = sum(all(abs(p - q) <= 40 for p, q in zip(P(x, y), want)) for y in range(y0, y1) for x in range(x0, x1))
        print(f"colours: {c} on {n} pixels")
        bad |= n < need
    return bad


DBUF = [0x000000, 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFF00, 0xFF00FF, 0x00FFFF, 0x800000,
        0x008000, 0x000080, 0x808000, 0x800080, 0x008080, 0xFF8000, 0x8000FF, 0xFFFFFF]


def dbuf(a):
    P = load(a[0], a[1])
    near = lambda p, c: all(abs(u - ((c >> s) & 255)) <= 40 for u, s in zip(p, (16, 8, 0)))
    xs = [x for x in range(0, 640, 2) if near(P(x, 115), 0xFFFFFF)]
    if not xs:
        print("dbuf: no box on line 115")
        return 1
    lx = xs[0] // 2
    want = DBUF[1 + (lx // 2) % 14]
    bad = 0
    for y in (4, 251):
        for x in range(40, 640, 80):
            p = P(x, y)
            if not near(p, want):
                print(f"dbuf: box at {lx}: line {y} x {x} is {p}, wanted {want:06x}")
                bad = 1
    if not bad:
        print(f"dbuf: one whole frame (the box at {lx}, pen {1 + (lx // 2) % 14})")
    return bad


def truesize(a):
    P = load(a[0], a[1])
    out = Image.new("RGB", (640, LINES))
    px = out.load()
    for y in range(LINES):
        for x in range(640):
            px[x, y] = P(x, y)
    out.save(a[2])
    return 0


def clock(a):
    import numpy as np
    x0g, pw, top, lh = geometry(a[1])

    def shot(path):                     # the screenshot's brightness
        return np.asarray(Image.open(path).convert("L"), float)

    def cell(P, x, y):                  # an 8 x 8 cell, each Amiga pixel at 3 places across it, made even in contrast
        c = np.array([P[min(int(top + (y + j + 0.5) * lh), P.shape[0] - 1), int(x0g + (x + (i + 0.5) / 3) * pw)]
                      for j in range(8) for i in range(24)])
        return (c - c.mean()) / (c.std() * len(c) ** 0.5) if c.max() - c.min() > 60 else None

    def read(P, x, y):                  # the most alike digit, when alike enough
        c = cell(P, x, y)
        return max(((float(c @ r), d) for d, r in ref)) if c is not None else (0, "?")
    P, R = shot(a[0]), shot(a[2])
    ref = [(d, cell(R, i * 8, 0)) for i, d in enumerate("0123456789:")]
    if any(r is None for _, r in ref):
        print("clock: the digits' shot has no 0123456789: on its first line")
        return 1
    x0, y0, x1, y1 = rect(a[3])
    h, m = (int(v) for v in a[4].split(":"))
    want = [(h * 60 + m + int(a[5] if len(a) > 5 else 0) + k) % 1440 for k in (0, 1)]
    best = (0, "", 0, 0)
    for y in range(y0, y1 - 7):
        for x in range(x0, x1 - 39):
            t = [read(P, x + 8 * i, y) for i in range(5)]
            s = "".join(d for _, d in t)
            if s[2] == ":" and "?" not in s and s.count(":") == 1:
                best = max(best, (min(c for c, _ in t), s, x, y))
    if best[0] < 0.6:
        print(f"clock: no time found (best {best})")
        return 1
    got = int(best[1][:2]) * 60 + int(best[1][3:])
    print(f"clock: {best[1]} at {best[2]},{best[3]} (alike {best[0]:.2f}), wanted {want[0] // 60:02}:{want[0] % 60:02} or a minute later")
    return 0 if got in want else 1


def main(a):
    if a[0] == "clock":
        return clock(a[1:])
    if a[0] == "differ":
        return differ(a[1:])
    if a[0] == "samerect":
        return samerect(a[1:])
    if a[0] == "colours":
        return colours(a[1:])
    if a[0] == "dbuf":
        return dbuf(a[1:])
    if a[0] == "truesize":
        return truesize(a[1:])
    if a[0] == "whole":
        return whole(a[1:])
    if a[0] == "same":
        return same(a[1:])
    if a[0] == "moved":
        return moved(a[1:])
    if a[0] == "title":
        return title(a[1:])
    if a[0] != "px":
        sys.exit(__doc__)
    im = Image.open(a[1]).convert("RGB")
    px, (x0, pw, top, lh) = im.load(), geometry(a[2])
    bad = 0
    for spec in a[3:]:
        x, y, want = spec.split(",")
        got = px[int(x0 + (int(x) + 0.5) * pw), int(top + (int(y) + 0.5) * lh)]
        ok = all(abs(p - q) <= 40 for p, q in zip(got, rgb12(want)))
        if not ok:
            print(f"px: {x},{y} is {got}, wanted {rgb12(want)} ({want})")
            bad = 1
    if not bad:
        print(f"px: {len(a) - 3} pixels as wanted")
    return bad


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
