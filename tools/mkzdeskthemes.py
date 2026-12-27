#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""The Zenix Desktop's classic themes (docs/decisions.md 2026-12-23; docs/man/zdesk.txt "THEMES"): rootfs/etc/zdesk/
themes/NAME.theme for wb13, w2k, system7, nextstep, cde, gem, warp and beos. Everything is drawn here, nothing copied.
Each is made for 16, 8 and 4 colours: `map8` says what the pens 8-15 become, `four` which four colours stay (always 0 1 2 first: programs
draw their text with pen 1 on pen 2; and a striped title's lines must not become pen 0, which is "no stripes").
    mkzdeskthemes.py [DIRECTORY]     (default rootfs/etc/zdesk/themes)
tools/zdeskthemes-test.sh compares the files with this program's output and checks what can be read on what."""
import os, sys
TOP = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# the pens, the same meaning in every theme: 0 the desktop, 1 black, 2 white, 3 the windows' grey, 4 a darker grey,
# 5 dark grey, 6 the accent (what is chosen), 7 a second accent, 8 red, 9 green, 10 brown, 11 blue, 12 magenta,
# 13 cyan, 14 folder yellow, 15 free
ANSI = "B22 172 860 239 828 167"
ROLES = dict(desk=0, bar=3, barline=1, barfg=1, logo=1, barcur=2, barcurbg=6, bardim=5, clock=1, iconfg=2,
             labelbg="none", ik=1, ia=14, iw=2, id=5, winbg=3, winfg=1, btn=3, btnfg=1, menubg=3, menufg=1, selbg=6, selfg=2)
ROLES["if"] = 14
ORDER = ["desk", "bar", "barline", "barfg", "logo", "barcur", "barcurbg", "bardim", "clock", "iconfg", "labelbg", "ik",
         "if", "ia", "iw", "id", "winbg", "winfg", "btn", "btnfg", "menubg", "menufg", "selbg", "selfg"]
def box(rows, edge="1"):
    """a gadget's picture inside a one-pixel edge"""
    w = len(rows[0])
    return [edge * (w + 2)] + [edge + r + edge for r in rows] + [edge * (w + 2)]
def bev(rows, light="2", dark="5", face="3"):
    """... raised: light on the left and the top, dark on the right and the bottom, on a face of its own (a button
    without one is lost on a dark title bar)"""
    w = len(rows[0])
    rows = [r.replace(".", face) for r in rows]
    return [light * (w + 1) + dark] + [light + r + dark for r in rows] + [light + dark * (w + 1)]
X = ["11...11", ".11.11.", "..111..", ".11.11.", "11...11"]
T = {}
def theme(name, about, palette, map8, four, frame, pens, gadgets, menus="click", **roles):
    r = dict(ROLES, **roles)
    p = palette.split()
    assert len(p) == 16 and len(map8.split()) == 16, name
    out = ["# " + l for l in about] + ["# Made by tools/mkzdeskthemes.py; the format is in docs/man/zdesk.txt (\"THEMES\").",
           "palette " + " ".join(p), "map8    " + map8, "four    " + four, "frame   " + frame, "pens    " + pens]
    out += ["role %s %s" % (k, r[k]) for k in ORDER]
    for g, side, off, art in gadgets:
        assert len(art) <= 12 and all(len(a) == len(art[0]) <= 15 for a in art), (name, g)
        out += ["gadget %s %s %d" % (g, side, off)] + ["|" + a for a in art]
    out += ["menus " + menus, "drag auto", "bar left zenix menus", "bar middle windows", "bar right memory clock"]
    T[name] = "\n".join(out) + "\n"

M8 = "0 1 2 3 4 5 6 7 1 5 5 6 1 6 4 4"
theme("wb13", ["Zenix Desktop's look \"WB 1.3\": the first Workbench's four colours, blue, white, black and orange; white bars",
               "with blue lines, windows as blue as the desktop, menus on the right button."],
      "05A 002 FFF F80 F80 002 F80 05A " + ANSI + " FFF AAA", "0 1 2 3 4 5 6 7 3 0 3 0 3 0 2 2", "0 1 2 3",
      "2 2 12 2 11 0 0 0", "2 2 2 0 0 1 2 2 1 2",
      [("close", "left", 3, ["0000000000", "0222222220", "0222112220", "0222112220", "0222222220", "0000000000"]),
       ("min", "right", 25, ["0000000000", "0222222220", "0222222220", "0221122220", "0221122220", "0000000000"]),
       ("zoom", "right", 13, ["0000000000", "0211111120", "0212222120", "0212222120", "0211111120", "0000000000"])],
      menus="hold", bar=2, barline=2, barfg=0, logo=0, barcur=3, barcurbg=1, bardim=0, clock=0, iconfg=2, ik=1, ia=3,
      iw=2, id=1, winbg=0, winfg=2, btn=2, btnfg=0, menubg=2, menufg=0, selbg=1, selfg=3, **{"if": 2})
theme("w2k", ["Zenix Desktop's look \"W2K\": Windows 2000's warm grey and navy, raised edges, the buttons on the right."],
      "36A 000 FFF DDC 999 777 026 89C " + ANSI + " EC6 BBA", M8, "6 1 2 3", "2 2 12 2 11 1 0 0",
      "3 3 4 6 3 2 2 5 1 0",
      [("close", "right", 12, bev(["..11..11.", "...1111..", "....11...", "...1111..", "..11..11."])),
       ("zoom", "right", 26, bev([".1111111.", ".1111111.", ".1.....1.", ".1.....1.", ".1111111."])),
       ("min", "right", 38, bev([".........", ".........", ".........", "..11111..", "........."]))], barline=5)
theme("system7", ["Zenix Desktop's look \"System 7\": the classic Mac's white windows and menus with black edges, the active title",
                  "in lines and centred, the close box on the left, the desktop grey."],
      "889 000 FFF FFF BBB 777 000 99C " + ANSI + " CCF DDD", M8, "0 1 2 4", "1 1 12 1 11 0 1 1", "1 1 2 2 5 1 2 1 1 4",
      [("close", "left", 8, box(["2222222"] * 4)),
       ("zoom", "right", 17, box(["2222122", "2222122", "1111122", "2222222"])),
       ("min", "right", 31, box(["2222222", "1111111", "2222222", "2222222"]))],
      labelbg=2, iconfg=1, id=4, bar=2, menubg=2, winbg=2, btn=2)
theme("nextstep", ["Zenix Desktop's look \"NeXTSTEP\": four greys only, a black active title, the small window on the left and the",
                   "cross on the right; the same picture with 4 colours as with 16."],
      "555 000 FFF AAA AAA 555 000 AAA " + ANSI + " AAA AAA", "0 1 2 3 4 5 6 7 5 0 5 0 5 0 3 3", "0 1 2 3",
      "1 1 12 3 11 1 0 1", "1 1 3 1 1 2 2 0 1 0",
      [("close", "right", 14, bev(["331131133", "333111333", "333111333", "331131133"])),
       ("min", "left", 4, bev(["111111111", "133333331", "133333331", "111111111"])),
       ("zoom", "right", 27, bev(["333333333", "331111133", "331111133", "333333333"]))],
      bar=3, bardim=0, id=0, selbg=2, selfg=1, barcurbg=1, barcur=2)
theme("cde", ["Zenix Desktop's look \"CDE\": the Unix workstations' desktop, blue-grey with raised edges, the active window's frame",
              "rose; the window's menu bar on the left closes."],
      "467 000 FFF AAC 88A 667 B57 9AB " + ANSI + " C95 CCE", "0 1 2 3 4 5 6 7 6 0 6 0 6 0 7 2", "0 1 2 3",
      "3 3 13 3 11 1 0 1", "3 6 3 6 1 2 15 5 1 0",
      [("close", "left", 4, bev([".........", ".fffffff.", ".5555555.", "........."], "f", face=".")),
       ("min", "right", 29, bev([".........", "...fff...", "...555...", "........."], "f", face=".")),
       ("zoom", "right", 16, bev([".fffffff.", ".f.....5.", ".f.....5.", ".5555555."], "f", face="."))],
      selbg=5, selfg=2, barcurbg=6, bardim=5)
theme("gem", ["Zenix Desktop's look \"GEM\": the Atari ST's green desktop, white windows with black edges, a lined active title."],
      "0A0 000 FFF FFF BBB 555 000 BBB " + ANSI + " FFF DDD", "0 1 2 3 4 5 6 7 5 0 5 1 5 1 2 2", "0 1 2 4",
      "1 1 12 1 11 0 0 1", "1 1 2 2 5 1 2 1 1 1",
      [("close", "left", 1, ["2222222221", "2112221121", "2121212121", "2121212121", "2112221121", "2222222221"]),
       ("zoom", "right", 11, ["1222222222", "1222212222", "1222111222", "1221111122", "1222212222", "1222212222"]),
       ("min", "right", 21, ["1222222222", "1222222222", "1222222222", "1222222222", "1221111122", "1222222222"])],
      labelbg=2, iconfg=1, bar=2, menubg=2, winbg=2, btn=2, id=4)
theme("warp", ["Zenix Desktop's look \"Warp\": OS/2 Warp 4's grey and teal, thin raised edges, the three buttons on the right."],
      "267 000 FFF CCC AAA 777 157 7AB " + ANSI + " DC8 EEE", "0 1 2 3 4 5 6 7 1 0 5 6 1 6 7 2", "0 1 2 3",
      "2 2 12 2 11 1 0 1", "3 3 3 6 5 2 2 5 1 0",
      [("close", "right", 13, bev(X)),
       ("zoom", "right", 24, bev([".11111.", ".11111.", ".1...1.", ".1...1.", ".11111."])),
       ("min", "right", 35, bev([".......", "..111..", "..1.1..", "..111..", "......."]))])
theme("beos", ["Zenix Desktop's look \"BeOS\": light grey windows on blue, the active title yellow, square gadgets shaded from the",
               "corner, the close gadget on the left."],
      "369 000 FFF DDD AAA 777 FC0 FE8 " + ANSI + " EB4 EEE", "0 1 2 3 4 5 6 7 5 5 5 0 5 0 6 2", "0 1 3 6",
      "2 2 12 2 11 1 0 0", "3 3 3 6 1 1 2 5 1 0",
      [("close", "left", 4, box(["2222277", "2222777", "2277766", "7766666"], "5")),
       ("zoom", "right", 15, ["55555......", "52225555555", "52225222775", "55555227665", "....5776665", "....5555555"]),
       ("min", "right", 28, box(["2222277", "2222777", "5555555", "7766666"], "5"))],
      selbg=0, selfg=2, barcurbg=6, barcur=1)

if __name__ == "__main__":
    d = sys.argv[1] if len(sys.argv) > 1 else os.path.join(TOP, "rootfs/etc/zdesk/themes")
    os.makedirs(d, exist_ok=True)
    for n, s in T.items():
        with open(os.path.join(d, n + ".theme"), "w") as f:
            f.write(s)
