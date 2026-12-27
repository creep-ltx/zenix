#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Every Zenix Desktop theme file (rootfs/etc/zdesk/themes) can be read at 16, 8 and 4 colours: each line is one the
reader knows (display/zdesk/conf.c), and what is written stands out from what it stands on, worked out as conf.c does
(map8, four, the nearest colour, pen_over)."""
import glob, os, sys
TOP = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ON = dict(barfg="bar", bardim="bar", clock="bar", logo="bar", barcur="barcurbg", iconfg="desk", winfg="winbg",
          btnfg="btn", menufg="menubg", selfg="selbg")
LEAST = dict(bardim=1.8, iconfg=3.0)      # (dim is meant to be dim)
def lum(c):
    f = lambda v: v / 12.92 if v <= 0.03928 else ((v + 0.055) / 1.055) ** 2.4
    return 0.2126 * f((c >> 8) / 15) + 0.7152 * f((c >> 4 & 15) / 15) + 0.0722 * f((c & 15) / 15)
def contrast(a, b):
    a, b = sorted((lum(a), lum(b)))
    return (b + 0.05) / (a + 0.05)
def near(c, pal, four):
    d = lambda q: 3 * ((c >> 8) - (q >> 8)) ** 2 + 4 * ((c >> 4 & 15) - (q >> 4 & 15)) ** 2 + 2 * ((c & 15) - (q & 15)) ** 2
    return min(range(4), key=lambda k: (d(pal[four[k]]), k))
want = sys.argv[2:] if sys.argv[1:2] == ["colours"] else None     # colours NAME DEPTH: the desktop, the active title, its lines
bad = n = 0
def check(ok, what):
    global bad, n
    n += 1
    if not ok:
        bad += 1
        print("FAIL", what)
for path in sorted(glob.glob(os.path.join(TOP, "rootfs/etc/zdesk/themes/*.theme"))):
    name, d, role, rows = os.path.basename(path)[:-6], {"four": ["0", "1", "2", "3"]}, {}, {}
    g = None
    check(len(name) < 16, name + ": its name fits")
    for l in open(path):
        w = l.split()
        if l[0] == "|":
            rows[g].append(l[1:].rstrip("\n"))
        elif w and w[0] == "role": role[w[1]] = w[2]
        elif w and w[0] == "gadget":
            g = w[1]; rows[g] = []
            check(g in ("close", "min", "zoom") and w[2] in ("left", "right") and 0 < int(w[3]) <= 120, "%s: gadget %s" % (name, g))
        elif w and w[0] == "bar": pass
        elif w and w[0] != "#" and l[0] != "#": d[w[0]] = w[1:]
    size = dict(palette=16, map8=16, four=4, frame=8, pens=10, menus=1, drag=1)
    for k in d: check(k in size and len(d[k]) == size[k], "%s: the line %s" % (name, k))
    check(len(role) == 24, "%s: 24 roles, %d found" % (name, len(role)))
    for g, r in rows.items():
        check(0 < len(r) <= int(d["frame"][4]) and len(set(map(len, r))) == 1 and len(r[0]) <= 15, "%s: the picture of %s fits the title bar" % (name, g))
    pal, m8, four = [int(x, 16) for x in d["palette"]], [int(x) for x in d["map8"]], [int(x) for x in d["four"]]
    check(m8[:8] == list(range(8)) and max(m8) < 8, name + ": map8 keeps the first eight")
    check(all(near(pal[p], pal, four) == p for p in (1, 2)), name + ": with 4 colours the programs' pens 1 and 2 stay theirs")
    for depth in (4, 3, 2):
        # a pen as shown (its number), its colour; what stands on b
        shown = lambda p: p if depth == 4 else m8[p] if depth == 3 else near(pal[p], pal, four)
        col = lambda q: pal[four[q]] if depth == 2 else pal[q]
        light = lambda q: 3 * (col(q) >> 8) + 6 * (col(q) >> 4 & 15) + (col(q) & 15)
        def over(p, b):
            q = shown(p)
            return max(range(4), key=lambda i: ((light(i) - light(b)) ** 2, -i)) if depth == 2 and q == b else q
        def bg(r):
            p = int(role[r])
            return over(p, shown(int(role["bar" if r == "barcurbg" else "menubg"]))) if r in ("barcurbg", "selbg") else shown(p)
        for fg, b in ON.items():
            if fg == "iconfg" and role["labelbg"] != "none": b = "labelbg"
            q = bg(b)
            c = contrast(col(over(int(role[fg]), q)), col(q))
            check(c >= LEAST.get(fg, 3.5), "%s, %d colours: %s on %s: contrast %.1f" % (name, 1 << depth, fg, b, c))
        pens = [int(x) for x in d["pens"]]
        for i, what in ((0, "an inactive"), (1, "the active")):
            q = shown(pens[2 + i])
            patch = shown(pens[2]) if i and shown(pens[9]) else q      # a lined title's text stands on the other title's colour
            c = contrast(col(over(pens[4 + i], q)), col(patch))
            check(c >= (1.8, 3.5)[i], "%s, %d colours: %s title: contrast %.1f" % (name, 1 << depth, what, c))
        check(shown(pens[2]) != shown(pens[3]) or shown(pens[0]) != shown(pens[1]) or shown(pens[9]),
              "%s, %d colours: the active window's title looks different" % (name, 1 << depth))
        if want == [name, str(depth)]:
            print("%03X %03X %03X" % (col(shown(0)), col(shown(pens[3])), col(shown(pens[9]) or shown(pens[3]))))
            sys.exit(0)
print("zdeskthemes-check: %d checks, %d failed" % (n, bad))
sys.exit(1 if bad else 0)
