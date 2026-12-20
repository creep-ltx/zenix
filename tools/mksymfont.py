#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# The browser's symbols font (D116, docs/d94-render.md section 23): the arrows, checks, crosses, stars, menu bars,
# triangles, circles, warnings and the like that pages write as text and the Go fonts lack, cut from DejaVu Sans
# (Bitstream Vera's licence and DejaVu's public-domain changes: display/ttf/zenix-symbols.LICENSE) and renamed
# "Zenix Symbols" as that licence asks of a changed font. Its hinting is left out (Zenix draws without it).
# Writes display/ttf/zenix-symbols.ttf and ports/netsurf/zenix/zsymtab.h (its code points, which zplot.c and the PC's
# render harness look up before they load the font: a page without such a character never reads it).
# (D117) The media controls and a few emoji-like signs DejaVu Sans lacks (⏩-⏺, ⭐, ⬛, ⬜, ⭕) come from Noto Sans Symbols 2
# (SIL Open Font License 1.1: display/ttf/zenix-symbols.LICENSE), scaled to DejaVu's 2048 units an em and merged in.
# Run once by hand; both results are committed:
#   python3 tools/mksymfont.py /usr/share/fonts/TTF/DejaVuSans.ttf [NotoSansSymbols2-Regular.ttf]   (fontTools)
import os, sys
from fontTools import subset
from fontTools.ttLib import TTFont

# the wanted symbols (a page's icon text: Firefox finds them in a system font); kept only when DejaVu Sans has one
# and the Go font's smooth file (display/ttf/ttfont.c's zaf_ranges with go.ttf's characters) does not
WANT = [
    # arrows
    *range(0x2190, 0x219A), 0x21A9, 0x21AA, 0x21B5, 0x21BA, 0x21BB, 0x21C4, 0x21C6, *range(0x21D0, 0x21D6),
    0x21E6, 0x21E7, 0x21E8, 0x21E9, 0x2794, 0x2798, 0x2799, 0x279A, 0x279C, 0x27A4, 0x27F5, 0x27F6, 0x27F7,
    0x2B05, 0x2B06, 0x2B07,
    # checks, crosses, boxes
    0x2610, 0x2611, 0x2612, 0x2713, 0x2714, 0x2715, 0x2716, 0x2717, 0x2718, 0x274C, 0x274E,
    # stars, flowers, asterisks
    0x2605, 0x2606, 0x2726, 0x2727, 0x272A, 0x272F, 0x2731, 0x2733, 0x2736, 0x273F, 0x2740, 0x2B50,
    # menus, ellipses, math the pages use as icons
    0x2630, 0x2261, 0x22EE, 0x22EF, 0x2219, 0x2212, 0x2248, 0x2260, 0x2264, 0x2265, 0x221E, 0x221A, 0x2295,
    0x2297, 0x2302, 0x2303, 0x2304, 0x2318, 0x2325, 0x2326, 0x232B, 0x23CE, 0x23CF, 0x2139, 0x24D8, 0x2116,
    # geometric shapes: squares, triangles, diamonds, circles
    0x25A0, 0x25A1, 0x25AA, 0x25AB, 0x25AC, 0x25AE, *range(0x25B2, 0x25C6), 0x25C6, 0x25C7, 0x25C8, 0x25CA,
    0x25CB, 0x25CE, 0x25CF, 0x25C9, 0x25D0, 0x25D1, 0x25E2, 0x25E3, 0x25E4, 0x25E5, 0x25EF, 0x2B24, 0x2B1B,
    0x2B1C,
    # media controls
    0x23E9, 0x23EA, 0x23EB, 0x23EC, 0x23ED, 0x23EE, 0x23EF, 0x23F4, 0x23F5, 0x23F6, 0x23F7, 0x23F8, 0x23F9,
    0x23FA,
    # misc symbols and dingbats
    0x2600, 0x2601, 0x2602, 0x2603, 0x260E, 0x260F, 0x261B, 0x261E, 0x2620, 0x2622, 0x2639, 0x263A, 0x263B,
    0x2640, 0x2642, 0x2660, 0x2661, 0x2662, 0x2663, 0x2665, 0x2666, 0x266A, 0x266B, 0x2690, 0x2691, 0x2699,
    0x26A0, 0x26A1, 0x26AA, 0x26AB, 0x2702, 0x2706, 0x2709, 0x270E, 0x270F, 0x2710, 0x2712, 0x2753, 0x2757,
    0x2764, 0x2795, 0x2796, 0x2797, 0x276E, 0x276F, 0x2770, 0x2771, 0x2B55,
]
# display/ttf/ttfont.c's zaf_ranges: what ttf2font -a keeps of the main font
ZAF = [(0x20, 0x7E), (0xA0, 0xFF), (0x100, 0x17F), (0x370, 0x3FF), (0x400, 0x4FF), (0x2010, 0x203A), (0x2044, 0x2044),
       (0x20AC, 0x20AC), (0x2116, 0x2116), (0x2122, 0x2122), (0x2190, 0x2195), (0x2212, 0x2212), (0x2260, 0x2265),
       (0x25A0, 0x25A1), (0x25B2, 0x25BC), (0x25CB, 0x25CF)]


# (D117) from Noto Sans Symbols 2, when DejaVu Sans lacks them
WANT2 = [*range(0x23E9, 0x23F0), *range(0x23F4, 0x23FB), 0x2B1B, 0x2B1C, 0x2B50, 0x2B55]


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit("usage: tools/mksymfont.py DejaVuSans.ttf [NotoSansSymbols2-Regular.ttf]")
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    src = TTFont(sys.argv[1])
    have = src.getBestCmap()
    gocm = set()
    for f in ("go.ttf", "go-medium.ttf", "go-mono.ttf"):     # (the main faces: a glyph one of them lacks is ours)
        cm = TTFont(os.path.join(root, "display/ttf", f)).getBestCmap()
        gocm.add(frozenset(c for c in cm if any(a <= c <= b for a, b in ZAF)))
    in_all = frozenset.intersection(*gocm)
    want = sorted(set(WANT))
    keep = [c for c in want if c in have and c not in in_all and c >= 0x2000]
    gone = [c for c in want if c not in have]
    print("%d wanted, %d kept, %d not in the source: %s" % (len(want), len(keep), len(gone),
                                                           " ".join("U+%04X" % c for c in gone)))
    out = os.path.join(root, "display/ttf/zenix-symbols.ttf")
    opt = subset.Options()
    opt.hinting = False
    opt.drop_tables += ["DSIG", "GPOS", "GSUB", "GDEF", "kern", "FFTM", "MATH"]
    opt.name_IDs = [0, 1, 2, 3, 4, 5, 6]
    opt.layout_features = []
    opt.notdef_outline = False
    sub = subset.Subsetter(opt)
    sub.populate(unicodes=keep)
    sub.subset(src)
    # renamed, as the Bitstream Vera licence asks of a changed font
    for r in src["name"].names:
        if r.nameID in (1, 4, 16, 18):
            r.string = "Zenix Symbols"
        elif r.nameID == 3:
            r.string = "Zenix Symbols (from DejaVu Sans 2.37)"
        elif r.nameID == 6:
            r.string = "ZenixSymbols"
        elif r.nameID == 0:
            r.string = ("Copyright (c) 2003 by Bitstream, Inc. All Rights Reserved. DejaVu changes are in public "
                        "domain. Cut and renamed for Zenix (tools/mksymfont.py).")
    if len(sys.argv) == 3:              # (D117) the second font's glyphs merged in
        from fontTools import merge
        from fontTools.ttLib.scaleUpem import scale_upem
        n = TTFont(sys.argv[2])
        hn = n.getBestCmap()
        add = [c for c in WANT2 if c in hn and c not in have and c not in in_all]
        o2 = subset.Options()
        o2.hinting = False
        o2.drop_tables += ["DSIG", "GPOS", "GSUB", "GDEF", "kern", "FFTM", "MATH"]
        o2.name_IDs = [0, 1, 2, 3, 4, 5, 6]
        o2.layout_features = []
        o2.notdef_outline = False
        sb = subset.Subsetter(o2)
        sb.populate(unicodes=add)
        sb.subset(n)
        scale_upem(n, src["head"].unitsPerEm)
        # the glyphs copied over (outlines, advances, their components), each under a name of its own
        gs, hm, cm = src["glyf"], src["hmtx"], n.getBestCmap()
        order = src.getGlyphOrder()
        def copy(name):
            new = "zn_" + name
            if new in gs.glyphs:
                return new
            g = n["glyf"][name]
            if g.isComposite():
                for c in g.components:
                    c.glyphName = copy(c.glyphName)
            gs.glyphs[new] = g
            hm.metrics[new] = n["hmtx"][name]
            order.append(new)
            return new
        names = {c: copy(cm[c]) for c in add}
        src.setGlyphOrder(order)
        gs.glyphOrder = order
        for t in src["cmap"].tables:
            if t.isUnicode():
                t.cmap.update(names)
        src["maxp"].numGlyphs = len(order)
        for r in src["name"].names:
            if r.nameID == 0:
                r.string = ("Copyright (c) 2003 by Bitstream, Inc. All Rights Reserved. DejaVu changes are in public "
                            "domain. Copyright 2022 The Noto Project Authors (Noto Sans Symbols 2, SIL OFL 1.1). Cut, "
                            "merged and renamed for Zenix (tools/mksymfont.py).")
        keep = sorted(keep + add)
        print("%d from %s: %s" % (len(add), os.path.basename(sys.argv[2]), " ".join("U+%04X" % c for c in add)))
    src.save(out)
    print("%s: %d bytes, %d glyphs" % (out, os.path.getsize(out), len(keep)))
    h = os.path.join(root, "ports/netsurf/zenix/zsymtab.h")
    with open(h, "w") as f:
        f.write("/* SPDX-License-Identifier: GPL-2.0-only */\n")
        f.write("/* made by tools/mksymfont.py: the code points of display/ttf/zenix-symbols.ttf (rising) */\n")
        f.write("static const unsigned short zsym_cps[%d] = {" % len(keep))
        for i, c in enumerate(keep):
            f.write(("\n    " if i % 12 == 0 else " ") + "0x%04X," % c)
        f.write("\n};\n")
    print(h)


main()
