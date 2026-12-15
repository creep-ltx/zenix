# SPDX-License-Identifier: GPL-2.0-only
"""tools/png68k-test.sh's PC side (DESIGN D71 12): the two test screens made from the themes' own pictures, and the
check of what pngbench wrote on the 68020.
    png68k-test.py make DIR                      daylight.rgb and undercity.rgb (800 x 600, RGB)
    png68k-test.py check LOG DIR PNGDIR MODE...  the PNGs read back, the times and sizes said"""
import os
import random
import re
import sys
import zlib

W, H = 800, 600


def screen(theme, bg):
    from PIL import Image, ImageDraw
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "display", "zt", "themes", theme)
    im = Image.new("RGB", (W, H), bg)
    wp = os.path.join(root, "wallpaper.png")
    if os.path.exists(wp):
        t = Image.open(wp).convert("RGB")
        for y in range(0, H, t.height):
            for x in range(0, W, t.width):
                im.paste(t, (x, y))
    art = Image.open(os.path.join(root, "art.png")).convert("RGB")
    im.paste(art, (W - art.width - 20, H - art.height - 20))
    d = ImageDraw.Draw(im)
    d.rectangle((0, 0, W - 1, 27), fill=(40, 40, 48))
    d.text((8, 8), "Programs   Files   Terminal          12:34", fill=(230, 230, 230))
    random.seed(1)
    for wx, wy, ww, wh in ((60, 70, 420, 300), (300, 200, 440, 330)):
        d.rectangle((wx, wy, wx + ww, wy + wh), fill=(245, 245, 247), outline=(90, 90, 90))
        d.rectangle((wx, wy, wx + ww, wy + 24), fill=(70, 110, 200))
        for i in range(14):
            d.text((wx + 12, wy + 34 + i * 18), "file-%03d.txt   %d KB   2026-12-%02d" % (
                random.randint(0, 999), random.randint(1, 900), random.randint(1, 28)), fill=(20, 20, 20))
    return im


def sub_rows(raw):
    out = bytearray()
    for y in range(H):
        r = raw[y * W * 3:(y + 1) * W * 3]
        out.append(1)
        out += bytes((r[i] - (r[i - 3] if i >= 3 else 0)) & 255 for i in range(W * 3))
    return bytes(out)


def main():
    if sys.argv[1] == "make":
        for t, bg in (("daylight", (200, 210, 230)), ("undercity", (10, 10, 20))):
            open(os.path.join(sys.argv[2], t + ".rgb"), "wb").write(screen(t, bg).tobytes())
        return 0
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from screenlog import Log
    from PIL import Image
    L = Log(sys.argv[2])
    d, pd, modes = sys.argv[3], sys.argv[4], sys.argv[5:]
    rows = []
    for s in ("daylight", "undercity"):
        raw = open(os.path.join(d, s + ".rgb"), "rb").read()
        mc = re.search(r"pngbench: rows-only (\d+)\.(\d+) s", L.text[L.text.find("==end-%s-c" % s) - 400:])
        conv = mc and int(mc.group(1)) + int(mc.group(2)) / 100
        for m in modes:
            name = s + m
            mn = re.search(r"pngbench: \(not written\) \S+ (\d+)\.(\d+) s (\d+) bytes\n(?:[^\n]*\n){0,2}?==end-%s-n%s$"
                           % (s, re.escape(m)), L.text, re.M)
            alone = mn and int(mn.group(1)) + int(mn.group(2)) / 100
            size = mn and int(mn.group(3))
            mw = re.search(r"pngbench: \S+ (\d+)\.(\d+) s \d+ bytes\n[^\n]*%s\.png" % re.escape(name), L.text)
            withfile = mw and int(mw.group(1)) + int(mw.group(2)) / 100
            p = os.path.join(pd, name + ".png")
            ok = False
            if m == "-l0":
                rl = (W * 3 + 1) * H        # the rows; stored blocks (5 bytes each), IDATs of 32 KB (12 each)
                ok = size is not None and rl + 51 < size < rl + 51 + 5 * 64 + 12 * 64
                what = "%s: the stored PNG's size is the rows' and its frames' (not written: the test disk is small)" % name
            elif m == "-t":
                try:
                    ok = zlib.decompress(open(p, "rb").read()[33:]) == sub_rows(raw)
                except (zlib.error, OSError):
                    ok = False
                what = "%s: batch 1's tdefl stream inflates to the filtered rows" % name
            else:
                try:
                    im = Image.open(p)
                    ok = im.size == (W, H) and im.convert("RGB").tobytes() == raw and os.path.getsize(p) == size
                except Exception:
                    ok = False
                what = "%s: zdefl's PNG read back by PIL is the screen, pixel for pixel" % name
            L.check(ok and alone is not None, what, (alone, withfile, size))
            rows.append((name, alone, conv, withfile, size))
    for m in re.finditer(r"^pngbench: part (\w+) (\d+) ticks", L.text, re.M):
        print("     a piece over the 1.44 MB of a screen: %-7s %.2f s" % (m.group(1), int(m.group(2)) / 100))
    print("     the PNG of an 800 x 600 screen (FS-UAE's A1200, 68EC020 14 MHz, cycle exact: an emulator's figures):")
    print("       %-16s %10s %12s %14s %10s" % ("", "PNG alone", "(the rows)", "file written", "bytes"))
    for n, a_, c_, w_, z_ in rows:
        print("       %-16s %8s s %10s s %12s s %10s" % (n, a_, c_, w_ if w_ is not None else "-", z_))
    L.waits()
    L.done()


sys.exit(main())
