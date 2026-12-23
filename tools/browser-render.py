#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# tools/browser-render.sh's comparison (DESIGN D94, docs/d94-render.md): Zenix's layout (the headless front end's
# "box" lines, measured with Zenix's own Go fonts) against Firefox's (tools/browser-render-ff.cjs), element by element.
#   browser-render.py DIR FONTDIR [SCALE]   (DIR holds NAME.ff.txt, NAME.ff.png, NAME.zw.txt, NAME.zj.txt)
# An element matches when its left, top, width and height are each within max(3 px, 5 %) of Firefox's (top: of the
# element's own height or 3 px); "size" counts width and height only (an error above shifts everything below it, so
# both are said). Writes DIR/NAME.zw.png and NAME.zj.png (the drawing orders painted with the same fonts),
# DIR/NAME.side.png (Firefox | zenith-web-js), DIR/report.txt (per page and per element) and prints the table.
import os, re, sys
from PIL import Image, ImageChops, ImageDraw, ImageFont

D, FONTS = sys.argv[1], sys.argv[2]
SCALE = int(sys.argv[3]) if len(sys.argv) > 3 else 100
FILES = ["go.ttf", "go-medium.ttf", "go-mono.ttf"]
SPAN, UPEM = 2367, 2048             # (zfont.h: the Go family's Latin-1 extent in its em)
_fonts = {}


def font(idx, lines):
    k = (idx, lines)
    if k not in _fonts:
        _fonts[k] = ImageFont.truetype(os.path.join(FONTS, FILES[idx]), max(1, round(lines * UPEM / SPAN)))
    return _fonts[k]


# (D116) the symbols font's code points (ports/netsurf/zenix/zsymtab.h) and the font, at the text's em
SYMS = set(int(v, 16) for v in re.findall(r"0x([0-9A-F]{4})", open(os.path.join(os.path.dirname(os.path.abspath(
    __file__)), "../ports/netsurf/zenix/zsymtab.h")).read().split("{", 1)[1]))


def symfont(lines):
    k = ("sym", lines)
    if k not in _fonts:
        _fonts[k] = ImageFont.truetype(os.path.join(FONTS, "zenix-symbols.ttf"), max(1, round(lines * UPEM / SPAN)))
    return _fonts[k]


def runs(text):
    """text cut where it goes from the main font to the symbols font: (run, from the symbols font)"""
    out = []
    for ch in text:
        sym = ord(ch) in SYMS
        if out and out[-1][1] == sym:
            out[-1][0] += ch
        else:
            out.append([ch, sym])
    return out


def boxes(path):
    b = {}
    if not os.path.exists(path):
        return b
    for l in open(path, encoding="utf-8", errors="replace"):
        p = l.split()
        if len(p) == 6 and p[0] == "box" and p[1] not in b:
            b[p[1]] = tuple(float(v) for v in p[2:])
    return b


def raster(path, png, w):
    """the host's drawing orders as a picture (rect, text in Zenix's font, bitmap as its first pixel's colour)"""
    lines = open(path, encoding="utf-8", errors="replace").read().split("\n")
    h = 600
    for l in lines:
        if l.startswith("extent "):
            h = max(h, int(l.split()[2]))
            break
    h = min(h, 4000)
    im = Image.new("RGB", (w, h), (255, 255, 255))
    dr = ImageDraw.Draw(im)
    clip = (0, 0, w, h)
    zf = (0, 16)
    for l in lines:
        if l == "done":
            break
        p = l.split(" ")
        try:
            if p[0] == "clip":
                clip = tuple(int(v) for v in p[1:5])
            elif p[0] == "rect":
                x0, y0, x1, y1 = (int(v) for v in p[1:5])
                x0, y0, x1, y1 = max(x0, clip[0]), max(y0, clip[1]), min(x1, clip[2]), min(y1, clip[3])
                if x1 > x0 and y1 > y0:
                    dr.rectangle([x0, y0, x1 - 1, y1 - 1], fill="#" + p[5])
            elif p[0] == "bitmap":
                x, y, bw, bh = (int(v) for v in p[1:5])
                x0, y0, x1, y1 = max(x, clip[0]), max(y, clip[1]), min(x + bw, clip[2]), min(y + bh, clip[3])
                if x1 > x0 and y1 > y0 and len(p) > 8 and bw > 0 and bh > 0:
                    # (D116) the picture's own pixels (BMPPIX), stretched and laid over what is under it
                    pic = Image.frombytes("RGBA", (int(p[6]), int(p[7])), bytes.fromhex(p[8])).resize((bw, bh), Image.BILINEAR)
                    layer = Image.new("RGBA", im.size, (0, 0, 0, 0))
                    layer.paste(pic, (x, y))
                    m = Image.new("L", im.size, 0)
                    ImageDraw.Draw(m).rectangle([x0, y0, x1 - 1, y1 - 1], fill=255)
                    lay = Image.composite(layer, Image.new("RGBA", im.size, (0, 0, 0, 0)), m)
                    im.paste(Image.alpha_composite(im.convert("RGBA"), lay).convert("RGB"))
                elif x1 > x0 and y1 > y0:
                    dr.rectangle([x0, y0, x1 - 1, y1 - 1], fill="#" + p[5])
            elif p[0] == "disc" and len(p) > 4:     # (D106: round dots)
                x, y, rr = (int(v) for v in p[1:4])
                dr.ellipse([x - rr, y - rr, x + rr, y + rr], fill="#" + p[4])
            elif p[0] == "polygon" and len(p) > 3:
                pts = [int(v) for v in p[3:]]
                layer = im.copy()
                ImageDraw.Draw(layer).polygon(list(zip(pts[0::2], pts[1::2])), fill="#" + p[2])
                mask = Image.new("L", im.size, 0)
                ImageDraw.Draw(mask).rectangle([clip[0], clip[1], clip[2] - 1, clip[3] - 1], fill=255)
                im.paste(layer, (0, 0), mask)
                dr = ImageDraw.Draw(im)
            elif p[0] == "line":
                dr.line([int(p[1]), int(p[2]), int(p[3]), int(p[4])], fill="#" + p[5])
            elif p[0] == "span" and len(p) > 5:     # (round 14) an SVG path's run as zplot.c draws it (zpath.c)
                x0, y, x1, c = (int(v) for v in p[1:5])
                x0, x1 = max(x0, clip[0]), min(x1, clip[2])
                if clip[1] <= y < clip[3] and x1 > x0:
                    col = tuple(int(p[5][i:i + 2], 16) for i in (0, 2, 4))
                    if c >= 256:
                        dr.line([x0, y, x1 - 1, y], fill=col)
                    else:
                        for x in range(x0, x1):
                            o = im.getpixel((x, y))
                            im.putpixel((x, y), tuple((o[i] * (256 - c) + col[i] * c) // 256 for i in range(3)))
            elif p[0] == "path" and len(p) > 6:     # (D113) a filled SVG path's pieces: even-odd over the clip
                fill = p[5]
                pieces = [[tuple(int(v) for v in q.split(",")) for q in piece.split()] for piece in " ".join(p[6:]).split("|")]
                pieces = [q for q in pieces if len(q) > 2]
                xs = [x for q in pieces for x, _ in q]
                ys = [y for q in pieces for _, y in q]
                bx0, by0 = max(min(xs or [0]), clip[0]), max(min(ys or [0]), clip[1])
                bx1, by1 = min(max(xs or [0]) + 1, clip[2]), min(max(ys or [0]) + 1, clip[3])
                if fill != "1000000" and pieces and bx1 > bx0 and by1 > by0:
                    size = (bx1 - bx0, by1 - by0)     # (the path's box inside the clip only)
                    mask = Image.new("1", size, 0)
                    for q in pieces:
                        m1 = Image.new("1", size, 0)
                        ImageDraw.Draw(m1).polygon([(x - bx0, y - by0) for x, y in q], fill=1)
                        mask = ImageChops.logical_xor(mask, m1)
                    im.paste(Image.new("RGB", size, "#" + fill), (bx0, by0), mask)
                if p[4] != "1000000":
                    for q in pieces:
                        if len(q) > 1:
                            dr.line(q, fill="#" + p[4])
            elif p[0] == "zfont":
                zf = (int(p[1]), int(p[2]))
            elif p[0] == "text":
                m = re.match(r"text (-?\d+) (-?\d+) (\d+) (\d+) (\w+) '(.*)'$", l)
                if m:
                    x, y = int(m[1]), int(m[2])
                    layer = Image.new("RGB", im.size, (255, 255, 255))
                    t = font(*zf)
                    sub = im.crop(clip) if clip[2] > clip[0] and clip[3] > clip[1] else None
                    if sub is not None:
                        d2 = ImageDraw.Draw(sub)
                        tx = x - clip[0]
                        for run, sym in runs(m[6]):   # (D116: the symbols font's characters from it, as zplot.c)
                            f2 = symfont(zf[1]) if sym else t
                            d2.text((tx, y - clip[1]), run, font=f2, fill="#" + m[5], anchor="ls")
                            tx += f2.getlength(run)
                        im.paste(sub, clip[:2])
        except (ValueError, IndexError):
            pass
    im.save(png)
    return im


def tiles(a, b, n=8):
    """the share of n x n tiles whose mean colours differ by more than 40 (on the overlap): text antialiasing and a
    pixel's shift wash out, a missing background, gradient, rounded corner or shadow does not"""
    w, h = min(a.width, b.width), min(a.height, b.height, 4000)
    a = a.convert("RGB").crop((0, 0, w, h)).resize((max(1, w // n), max(1, h // n)), Image.BOX)
    b = b.convert("RGB").crop((0, 0, w, h)).resize((max(1, w // n), max(1, h // n)), Image.BOX)
    pa, pb = a.load(), b.load()
    bad = tot = 0
    for y in range(a.height):
        for x in range(a.width):
            tot += 1
            if max(abs(pa[x, y][i] - pb[x, y][i]) for i in range(3)) > 40:
                bad += 1
    return 100.0 * (1 - bad / tot) if tot else 0.0


def ok(f, z, tol_pos):
    tw = max(3, 0.05 * f[2]); th = max(3, 0.05 * f[3])
    size = abs(f[2] - z[2]) <= tw and abs(f[3] - z[3]) <= th
    pos = size and abs(f[0] - z[0]) <= max(3, tol_pos * f[2]) and abs(f[1] - z[1]) <= max(3, tol_pos * f[3])
    return pos, size


pages = sorted(n[:-7] for n in os.listdir(D) if n.endswith(".ff.txt"))
rep = open(os.path.join(D, "report.txt"), "w")
rows = []
for name in pages:
    ff = boxes(os.path.join(D, name + ".ff.txt"))
    row = [name]
    for kind in ("zw", "zj"):
        zt = os.path.join(D, "%s.%s.txt" % (name, kind))
        z = boxes(zt)
        npos = nsize = 0
        for i, f in ff.items():
            if i in z:
                p, s = ok(f, z[i], 0.05)
            else:
                p = s = not any(f)      # (D109: an element Firefox does not draw (display: none) and no box here: a match)
            npos += p; nsize += s
            if kind == "zj":
                rep.write("%-12s %-8s %s ff %s zj %s\n" % (name, i, "ok  " if p else ("SIZE" if s else "BAD "),
                          " ".join("%.0f" % v for v in f), " ".join("%.0f" % v for v in z[i]) if i in z else "-"))
        n = max(1, len(ff))
        pix = 0.0
        if os.path.exists(zt) and os.path.exists(os.path.join(D, name + ".ff.png")):
            ffim = Image.open(os.path.join(D, name + ".ff.png"))
            zim = raster(zt, os.path.join(D, "%s.%s.png" % (name, kind)), ffim.width * SCALE // 100)
            if SCALE != 100:
                zim = zim.resize((ffim.width, zim.height * 100 // SCALE))
            pix = tiles(ffim, zim)
            if kind == "zj":
                side = Image.new("RGB", (ffim.width * 2 + 10, max(ffim.height, zim.height)), (120, 120, 120))
                side.paste(ffim.convert("RGB"), (0, 0))
                side.paste(zim, (ffim.width + 10, 0))
                side.save(os.path.join(D, name + ".side.png"))
        row += [100.0 * npos / n, 100.0 * nsize / n, pix]
    rows.append(row)
rep.close()
print("%-12s %21s   %21s" % ("", "zenith-web", "zenith-web-js"))
print("%-12s %6s %6s %7s   %6s %6s %7s" % ("page", "boxes", "sizes", "pixels", "boxes", "sizes", "pixels"))
for r in rows:
    print("%-12s %5.0f%% %5.0f%% %6.0f%%   %5.0f%% %5.0f%% %6.0f%%" % tuple(r))
if rows:
    avg = [sum(r[i] for r in rows) / len(rows) for i in range(1, 7)]
    print("%-12s %5.0f%% %5.0f%% %6.0f%%   %5.0f%% %5.0f%% %6.0f%%" % tuple(["mean"] + avg))
