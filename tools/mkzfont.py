#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""ZINE's stand-in for the ROM's topaz 8 (docs/d29-zine.md 16.12): user/zine/zfont.h, the glyphs 32-126 of
Linux's font_8x8.c (tools/font_8x8.c, GPL-2.0, its notice tools/font_8x8.COPYING), a box for every character the font
lacks, as a ROM font draws one, and Latin-1's 160-255: that font's own (it is CP437's), an accent put on its letter,
or drawn here (OWN). The ROM's own topaz is Kickstart's, not ZINE's to copy.
    mkzfont.py SRC.c OUT.h       write it
    mkzfont.py --check SRC.c H   the committed header is what SRC makes"""
import os
import sys
import unicodedata

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mkpsf import read_glyphs  # noqa: E402

BOX = bytes([0x00, 0x7E, 0x42, 0x42, 0x42, 0x42, 0x7E, 0x00])


# an accent's rows: over a small letter (rows 0 and 1) and over a capital (row 0; the capital is made a row lower)
ACC = {"\u0300": ("..##....", "...##..."), "\u0301": ("....##..", "...##..."), "\u0302": ("...##...", ".##..##."),
       "\u0303": (".###.##.", "##.###.."), "\u0308": ("##...##.", "........")}
CAPACC = {"\u0300": "..##....", "\u0301": "....##..", "\u0302": ".##.##..", "\u0303": ".##.##..", "\u0308": "##...##."}
OWN = {     # drawn for this font: eight rows, # set
    "¤": "........ ##...##. .#####.. .##.##.. .#####.. ##...##. ........ ........",
    "¦": "...##... ...##... ...##... ........ ...##... ...##... ...##... ........",
    "§": ".#####.. ##...... .####... ##..##.. .####... ....##.. #####... ........",
    "¨": ".##.##.. .##.##.. ........ ........ ........ ........ ........ ........",
    "©": ".######. #......# #..###.# #.##...# #..###.# #......# .######. ........",
    "\u00ad": "........ ........ ........ .######. ........ ........ ........ ........",
    "®": ".######. #......# #.###..# #.#.##.# #.###..# #.#.##.# .######. ........",
    "¯": ".######. ........ ........ ........ ........ ........ ........ ........",
    "³": ".###.... ...##... ..##.... ...##... .###.... ........ ........ ........",
    "´": "....##.. ...##... ........ ........ ........ ........ ........ ........",
    "¶": ".#######  ##.##.## ##.##.## .####.## ...##.## ...##.## ...##.## ........",
    "¸": "........ ........ ........ ........ ........ ........ ...##... .###....",
    "¹": "..##.... .###.... ..##.... ..##.... .####... ........ ........ ........",
    "¾": "###...#. .##..#.. ###.#... ...#.##. ..#.###. .#..###. ......#. ........",
    "Ð": "#####... .##.##.. .##..##. ####.##. .##..##. .##.##.. #####... ........",
    "×": "........ ##...##. .##.##.. ..###... .##.##.. ##...##. ........ ........",
    "Ø": ".#####.# ##...##. ##..###. ##.#.##. ###..##. ##...##. #.####.. ........",
    "Þ": "####.... .##..... .#####.. .##..##. .#####.. .##..... ####.... ........",
    "ð": ".##.##.. ..###... .##.##.. ....###. .######. ##...##. .#####.. ........",
    "ø": "........ .......# .#####.. ##..###. ##.#.##. ###..##. .#####.. #.......",
    "þ": "###..... .##..... .#####.. .##..##. .#####.. .##..... ####.... ........"}


def bits(r):
    return int(r.replace("#", "1").replace(".", "0"), 2)


def latin(g, c):
    """Latin-1's character c (160-255) as eight bytes"""
    ch = chr(c)
    if ch in OWN:
        return bytes(bits(r) for r in OWN[ch].split())
    at = lambda x: g[x.encode("cp437")[0] * 8:x.encode("cp437")[0] * 8 + 8]
    try:
        return at(ch)
    except UnicodeEncodeError:
        pass
    letter, acc = unicodedata.normalize("NFD", ch)
    r = at(letter)
    if letter.islower():
        return bytes([bits(ACC[acc][0]), bits(ACC[acc][1])]) + r[2:]
    r = list(r[:7])                     # a capital: seven rows made six (one of two equal rows next to each other out)
    k = next((i for i in range(5, 0, -1) if r[i] == r[i - 1]), 3)
    del r[k]
    return bytes([bits(CAPACC[acc])] + r + [0])


def make(src):
    g = read_glyphs(src)
    rows = [g[c * 8:(c + 1) * 8] for c in range(32, 127)] + [BOX] + [latin(g, c) for c in range(160, 256)]
    o = ["/* SPDX-License-Identifier: GPL-2.0-only */",
         "/* Made by tools/mkzfont.py from tools/font_8x8.c (Linux's lib/fonts/font_8x8.c, GPL-2.0; notice in",
         " * tools/font_8x8.COPYING): ZINE's topaz 8, the glyphs 32-126, a box for the others, then 160-255. Do",
         " * not edit. */",
         "#pragma once", "#define ZF_LO 32", "#define ZF_HI 255", "#define ZF_BOX 95   /* the box's glyph, 160-255 after it */", "#define ZF_N 192",
         "#define ZF_CHARS 225 /* ZF_LO to ZF_HI and every other */", "#define ZF_ROWS 8", "#define ZF_BASE 6",
          "static const unsigned char zfont[ZF_N][ZF_ROWS] = {"]
    for i, r in enumerate(rows):
        o.append("    { " + ", ".join("0x%02x" % b for b in r) + " },%s" % ("" if i != 95 else "  /* the box */"))
    o.append("};")
    return "\n".join(o) + "\n"


if __name__ == "__main__":
    a = sys.argv[1:]
    if a[0] == "--check":
        if open(a[2]).read() != make(a[1]):
            sys.exit("mkzfont: " + a[2] + " is not what " + a[1] + " makes")
    else:
        open(a[1], "w").write(make(a[0]))
