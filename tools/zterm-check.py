#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/zterm-test.sh's checks (DESIGN D70 stage 11, docs/d70-zenith.md 27): the card's dumps against the cells
tools/mkansi.py wrote, the clipboard's round trip, the scrolling's times and the scrollback's titles.
  zterm-check.py OUT SERIAL THEMES"""
import json
import os
import re
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ztmodel import load_dump  # noqa: E402

OUT, SER, THEMES = sys.argv[1:4]
VGA = [0x000000, 0xAA0000, 0x00AA00, 0xAA5500, 0x0000AA, 0xAA00AA, 0x00AAAA, 0xAAAAAA,
       0x555555, 0xFF5555, 0x55FF55, 0xFFFF55, 0x5555FF, 0xFF55FF, 0x55FFFF, 0xFFFFFF]
bad = 0


def check(ok, what, detail=""):
    global bad
    print(("PASS " if ok else "FAIL ") + what + ("" if ok else ": " + str(detail)[:600]))
    bad += not ok


def mix(a, b, k):
    return sum((((a >> s & 255) * k + (b >> s & 255) * (4 - k) + 2) // 4) << s for s in (0, 8, 16))


text = open(SER, encoding="utf-8", errors="replace").read()
cells_re = re.compile(r"zenith-term: cells at (\d+),(\d+), (\d+) x (\d+) of (\d+) x (\d+), (\S+) (\d+)( smooth)?, tab (\d+) of (\d+)")


def layout_for(name):
    """the last cells line before NAME's dump: x, y, cols, rows, cw, ch, font, smooth, tab, tabs"""
    at = text.find("ztgallery: dump /root/zt/%s.raw" % name)
    if at < 0:
        return None
    ms = [m for m in cells_re.finditer(text[:at])]
    if not ms:
        return None
    m = ms[-1].groups()
    return dict(x=int(m[0]), y=int(m[1]), cols=int(m[2]), rows=int(m[3]), cw=int(m[4]), ch=int(m[5]), font=m[6],
                size=int(m[7]), smooth=bool(m[8]), tab=int(m[9]), tabs=int(m[10]))


ART = {k: json.load(open(os.path.join(OUT, "data", k + ".json"))) for k in ("art", "art-small", "amiga")}


def check_art(name, what, W=800, H=600, art_name="art"):
    art = ART[art_name]
    L = layout_for(name)
    px = load_dump(os.path.join(OUT, name + ".raw"), W, H, 4)
    if L is None or px is None:
        check(False, what, "no dump or no layout line (%s)" % name)
        return
    cw, ch, f8 = L["cw"], L["ch"], L["font"] == "topaz" and L["size"] == 8
    errs, n, tested = [], 0, 0
    for r, c, v, fg, bg in art:
        if c >= L["cols"] or r >= L["rows"]:
            continue
        x, y = L["x"] + c * cw, L["y"] + r * ch
        if x + cw > W or y + ch > H:
            continue
        cell = px[y:y + ch, x:x + cw]
        F, B = VGA[fg], VGA[bg]
        tested += 1
        if v == 0x20:                   # (a smooth glyph's ink may reach a pixel into its neighbours)
            ok = (cell[:, 1:-1] == B).all() if L["smooth"] else (cell == B).all()
        elif v == 0x2588:
            ok = (cell == F).all()
        elif v in (0x2580, 0x2584):
            h2 = ch // 2
            top, bot = cell[:h2], cell[h2:]
            if v == 0x2584:             # (the lower half: 4/8 of the height, rounded)
                h = (ch * 4 + 4) // 8
                top, bot = cell[:ch - h], cell[ch - h:]
                ok = (top == B).all() and (bot == F).all()
            else:
                ok = (top == F).all() and (bot == B).all()
        elif v in (0x2591, 0x2592, 0x2593):
            k = v - 0x2590
            if f8:                      # (the 8 x 8's own dithered glyph: about k quarters of its pixels)
                share = (cell == F).mean()
                ok = abs(share - k / 4) < 0.2 and ((cell == F) | (cell == B)).all()
            else:
                ok = (cell == mix(F, B, k)).all()
        elif 0x2500 <= v < 0x2580:      # a line through the cell's middle, the corners the background's
            mid = cell[ch // 2 - 1:ch // 2 + 2, cw // 2 - 1:cw // 2 + 2]
            ok = (mid == F).any() and cell[0, 0] in (B, F) and cell[-1, -1] in (B, F)
            if v in (0x2550, 0x2500, 0x2501):   # horizontal: the cell's left and right edges carry the line
                ok = ok and (cell[:, 0] == F).any() and (cell[:, -1] == F).any()
            if v in (0x2551, 0x2502, 0x2503):
                ok = ok and (cell[0, :] == F).any() and (cell[-1, :] == F).any()
        else:                           # a letter: a pixel nearer its colour than the background's, and background
            d = lambda c, k: sum((((c >> s) & 255) - ((k >> s) & 255)) ** 2 for s in (0, 8, 16))
            ok = bool((d(cell, F) < d(cell, B)).any()) and (cell == B).any()
        if not ok:
            errs.append((r, c, hex(v)))
    check(not errs and tested > {"art": 1600, "art-small": 1200, "amiga": 150}[art_name], "%s: %d cells, each as drawn (%s %d%s, cells %d x %d)" %
          (what, tested, L["font"], L["size"], " smooth" if L["smooth"] else "", cw, ch), errs[:12])
    return L


def touching(name, what, W=800, H=600):
    """the logo's columns of full blocks: one colour from the first row's top to the last row's bottom, no gap"""
    L = layout_for(name)
    px = load_dump(os.path.join(OUT, name + ".raw"), W, H, 4)
    if L is None or px is None:
        check(False, what, name)
        return
    # 'Z''s left column (rows 3-9 at column 12 hold the Z's top, its slash, its foot); 'E' at column 24: rows 3-9
    c = 24
    x = L["x"] + c * L["cw"] + L["cw"] // 2
    col = px[L["y"] + 3 * L["ch"]:L["y"] + 10 * L["ch"], x]
    check((col == VGA[11]).all(), "%s: the E's stem, 7 rows of full blocks, is one unbroken line (%d pixels)" %
          (what, len(col)), np.unique(col)[:6])


La = check_art("a-day", "Daylight, the board's screen")
touching("a-day", "Daylight")
Lt = layout_for("a-tab2")
check(Lt is not None and Lt["tabs"] == 2 and Lt["tab"] == 2, "the right Amiga key and T opened a second tab", Lt)
Lb = check_art("a-tab1", "back to the first tab: the board's screen again, under the tab bar")
check(La is not None and Lb is not None and Lb["y"] > La["y"], "the cells moved down by the tab bar", (La, Lb))
Lh = check_art("a-her", "Heritage")
check(Lh is not None and Lh["font"] == "topaz" and Lh["cw"] == 8 and Lh["ch"] == 8,
      "Heritage's terminal font is the Amiga's 8 x 8 Topaz (crisp, its rows touching: 8 lines a row)", Lh)
touching("a-her", "Heritage (Topaz)")
check_art("a-und", "Undercity")
L6 = check_art("a-640", "640 x 256 in the 8 x 8 (the art's first 21 rows, 76 columns)", 640, 256, "art-small")
check_art("a-amiga", "an Amiga board's Latin-1 bytes with the 8-bit rule (OSC 7730), each a cell", 640, 256, "amiga")
check(L6 is not None and L6["cols"] >= 76, "640 x 256: as many columns as fit (%s)" % (L6 and L6["cols"]), L6)

# the font's size by the keys, the size presets (the shell window of s5: the layout lines after t-day's dump)
at = text.find("ztgallery: dump /root/zt/t-day.raw")
seq = [m.groups() for m in cells_re.finditer(text[at:text.find("ztgallery: dump /root/zt/t-her.raw")])] if at >= 0 else []
fonts = [(g[6], g[7]) for g in seq]
sizes = [(g[2], g[3]) for g in seq]
check(("go-mono", "16") in fonts and ("go-mono", "14") in fonts[fonts.index(("go-mono", "16")):] if ("go-mono", "16") in fonts else False, "RA+= and RA+-: the font a size larger "
      "(go-mono 16, made by ttf2font) and back", fonts)
check(("80", "32") in sizes and ("80", "25") in sizes[sizes.index(("80", "32")):] if ("80", "32") in sizes else False,
      "RA+H and RA+G: 80 x 32, then 80 x 25", sizes)

# the clipboard: the shell's first line selected, copied, pasted into cat
want = "root@zenix:/root# ls --color /"
got = open(os.path.join(OUT, "pasted.txt"), encoding="utf-8", errors="replace").read() if \
    os.path.exists(os.path.join(OUT, "pasted.txt")) else None
check(got is not None and got.strip() == want, "a line selected by the mouse, copied and pasted into a program: the "
      "same text (the session's clipboard)", repr(got))
check(re.search(r"zenith-term: copied \d+ bytes \(\d+\)", text) is not None and
      "zenith-term: pasting" in text, "the copy went to the server's clipboard (DPY_CLIP) and the paste came from it")

# the scrollback: paged back twice and a line, then to the end
m = re.findall(r"zenith-term: title (.*)", text)
back = [t for t in m if "lines back" in t]
check(any("(49 lines back)" in t for t in back), "the scrollback: two pages (24 lines each) and a line back, said in "
      "the title", back[-4:])
check(any("lines back" not in t and "sh" in t for t in (m[m.index(back[-1]):] if back else [])), "and back to the live screen",
      m[-4:])
check(any("(9 lines back)" in t for t in back) and any("(3 lines back)" in t for t in back),
      "the mouse's wheel: three steps back 9 lines, two forward 3 lines back (then to the end)", back[-4:])
V = {n: load_dump(os.path.join(OUT, n + ".raw"), 800, 600, 4) for n in ("v-before", "v-1", "v-back", "v-live")}
Lv = layout_for("v-1")
if all(v is not None for v in V.values()) and Lv:
    x0, y0, cw, ch, R = Lv["x"], Lv["y"], Lv["cw"], Lv["ch"], Lv["rows"]
    x1 = x0 + Lv["cols"] * cw
    rows = lambda p, a, b: p[y0 + a * ch:y0 + b * ch, x0:x1]
    # (the cursor's cell is on the live screen only: the last row of "before" holds it; compare the rows above it)
    check((rows(V["v-1"], 1, R) == rows(V["v-before"], 0, R - 1)).all() and not (rows(V["v-1"], 0, 1) == rows(V["v-before"], 0, 1)).all(),
          "a line back: the screen's rows one row lower, pixel for pixel (copied), the line above drawn")
    check((rows(V["v-live"], 0, R) == rows(V["v-before"], 0, R)).all(),
          "paged back 49 lines and forward again, and by the wheel: every pixel of the cells as before")
    check(not (rows(V["v-back"], 0, R) == rows(V["v-before"], 0, R)).all(), "paged back: other lines on view")
else:
    check(False, "the scrollback's dumps", [k for k, v in V.items() if v is None])

# the scrolling's times (an emulator's figures)
times = {}
for t in ("smooth", "topaz", "term"):
    p = os.path.join(OUT, "time-%s.txt" % t)
    s = open(p).read() if os.path.exists(p) else ""
    mm = re.search(r"real\s+(\d+)m(\d+)\.(\d+)s", s)
    if mm:
        times[t] = int(mm.group(1)) * 60 + int(mm.group(2)) + int(mm.group(3)) / 1000
check(len(times) == 3, "2,000 lines through cat in zenith-term (Go Mono 14, Topaz 8) and term, timed", times)
if len(times) == 3:
    print("     (FS-UAE's A1200, 68EC020 14 MHz, an emulator's figures: 2,000 lines of 84 characters: zenith-term Go Mono "
          "14 %.1f s, Topaz 8 %.1f s; term %.1f s)" % (times["smooth"], times["topaz"], times["term"]))
sys.exit(1 if bad else 0)
