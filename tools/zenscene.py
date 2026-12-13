#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Zenith's first visible proof (DESIGN D70 stages 2-3, docs/d70-zenith.md 18-19): the pictures, the scene zenproof
draws, and a model of what the display server must show, pixel for pixel.

  zenscene.py pics DIR                  the PNG pictures (drawn here: original artwork, no other source) into DIR
  zenscene.py scene W H PICS OUT        the scene for a W x H screen (PICS: the pictures' folder on the Amiga)
  zenscene.py render SCENE DIR FONTS W H OUT.png   the model's picture alone
  zenscene.py check SCENE DIR FONTS DUMP W H BPP [PX PY] [--png OUT]
                                        the scene drawn by the model (the pictures from DIR, the smooth fonts' ZAF1
                                        files from FONTS as the server read them: FONTS/go/SIZE.aa) against the card's
                                        bytes in DUMP (BPP 4: A8R8G8B8, 2: R5G6B5); the pointer's 16 x 16 at PX PY left
                                        out; the dump written as a true-size PNG

The model is written from the formulas in display/server/deep.h, not from deep.c: round(x k / 255) for every product,
"over" with premultiplied colours, the 16 mixes of a smooth glyph through the coverage's gamma table (font.c's)."""
import os
import struct
import sys

from PIL import Image, ImageDraw, ImageFilter

GAMMA = [0, 27, 48, 67, 85, 102, 119, 135, 151, 167, 182, 197, 212, 226, 241, 255]   # font.c's gamma_aa


def mul(a, k):
    t = a * k + 128
    return (t + (t >> 8)) >> 8


def premul(argb, a):
    return a << 24 | mul(argb >> 16 & 255, a) << 16 | mul(argb >> 8 & 255, a) << 8 | mul(argb & 255, a)


def over(s, d):
    a = s >> 24
    if a == 255:
        return s & 0xFFFFFF
    if a == 0:
        return d
    k = 255 - a
    return ((s & 0xFF0000) + (mul(d >> 16 & 255, k) << 16)) | ((s & 0xFF00) + (mul(d >> 8 & 255, k) << 8)) | \
        ((s & 0xFF) + mul(d & 255, k))


def fade(s, k):
    return mul(s >> 24, k) << 24 | mul(s >> 16 & 255, k) << 16 | mul(s >> 8 & 255, k) << 8 | mul(s & 255, k)


# ---- the pictures (drawn at 4 times their size and reduced: smooth edges) ----
def orb(n=96):
    S = 4 * n
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    px = im.load()
    c = S / 2
    r = S * 0.40
    for y in range(S):
        for x in range(S):
            dx, dy = (x - c) / r, (y - c) / r
            d2 = dx * dx + dy * dy
            if d2 <= 1:
                # light from the top left: a cold teal deepening to a night blue, a soft rim
                lx, ly = dx + 0.35, dy + 0.40
                l2 = min(1.0, (lx * lx + ly * ly) / 1.6)
                t = l2
                R = int(31 + (12 - 31) * t)
                G = int(184 + (48 - 184) * t)
                B = int(166 + (96 - 166) * t)
                rim = max(0.0, d2 - 0.82) / 0.18
                R, G, B = int(R + (90 - R) * rim * 0.5), int(G + (220 - G) * rim * 0.5), int(B + (230 - B) * rim * 0.5)
                px[x, y] = (R, G, B, 255)
            elif d2 <= 1.45:                       # a soft glow around it
                g = (1.45 - d2) / 0.45
                px[x, y] = (31, 184, 166, int(110 * g * g))
    hl = Image.new("RGBA", (S, S), (0, 0, 0, 0))   # the highlight: a white ellipse, blurred
    ImageDraw.Draw(hl).ellipse((c - r * 0.62, c - r * 0.78, c + r * 0.12, c - r * 0.22), fill=(255, 255, 255, 170))
    hl = hl.filter(ImageFilter.GaussianBlur(S / 40))
    im = Image.alpha_composite(im, hl)
    return im.resize((n, n), Image.LANCZOS)


def folder(n=24):
    S = 4 * n
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    u = S / 24
    d.rounded_rectangle((2 * u, 4 * u, 10 * u, 9 * u), radius=1.5 * u, fill=(214, 160, 52, 255))       # the tab
    d.rounded_rectangle((2 * u, 6 * u, 22 * u, 20 * u), radius=2 * u, fill=(226, 172, 60, 255),
                        outline=(176, 124, 30, 255), width=int(u))
    d.rounded_rectangle((2 * u, 9 * u, 22 * u, 20 * u), radius=2 * u, fill=(244, 196, 84, 255),
                        outline=(176, 124, 30, 255), width=int(u))
    d.line((4 * u, 11 * u, 20 * u, 11 * u), fill=(252, 220, 130, 255), width=int(u))
    im = im.resize((n, n), Image.LANCZOS)
    return im.quantize(colors=64, method=Image.Quantize.FASTOCTREE)     # a palette picture with tRNS


def doc(n=24):
    S = 4 * n
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    u = S / 24
    d.polygon([(5 * u, 2 * u), (15 * u, 2 * u), (20 * u, 7 * u), (20 * u, 22 * u), (5 * u, 22 * u)],
              fill=(250, 251, 252, 255), outline=(120, 130, 142, 255))
    d.polygon([(15 * u, 2 * u), (15 * u, 7 * u), (20 * u, 7 * u)], fill=(210, 216, 224, 255),
              outline=(120, 130, 142, 255))
    for k in range(4):
        d.line((8 * u, (11 + 3 * k) * u, (17 - 2 * (k == 3)) * u, (11 + 3 * k) * u), fill=(47, 111, 219, 255),
               width=int(u))
    return im.resize((n, n), Image.LANCZOS)


def shadow(w, h, spread=16, radius=6, alpha=90):
    W, H = w + 2 * spread, h + 2 * spread
    a = Image.new("L", (W, H), 0)
    ImageDraw.Draw(a).rounded_rectangle((spread, spread + 4, spread + w, spread + h + 4), radius=radius, fill=alpha)
    a = a.filter(ImageFilter.GaussianBlur(spread / 2.5))
    im = Image.new("LA", (W, H))
    im.putdata([(10, v) for v in a.tobytes()])      # a near-black, grey + alpha
    return im


WIN_A = (32, 64, 380, 300)
WIN_B = (380, 340)                      # its size; its place W - 400, H - 400


def pics(out):
    os.makedirs(out, exist_ok=True)
    orb().save(os.path.join(out, "orb.png"))
    folder().save(os.path.join(out, "folder.png"))
    doc().save(os.path.join(out, "doc.png"))
    shadow(WIN_A[2], WIN_A[3]).save(os.path.join(out, "shadow-a.png"))
    shadow(WIN_B[0], WIN_B[1]).save(os.path.join(out, "shadow-b.png"))


# ---- the scene ----
def scene(W, H, pdir):
    L = []
    a = L.append
    a("caps")
    for slot, size in ((1, 14), (2, 12), (3, 20), (4, 32), (5, 24)):
        a("font %d go %d smooth" % (slot, size))
    for i, name in enumerate(("orb", "folder", "shadow-a", "shadow-b", "doc")):
        a("png %d %s/%s.png" % (i, pdir, name))
    # the wallpaper: a slate blue (Daylight's desktop) deepening upwards, a faint name on it
    a("grad 0 0 %d %d FF2A4664 FF6F8DAD" % (W, H))
    a("img 0 %d %d 255" % (W - 132, 52))
    a("text 4 %d %d FFB9CADB 00000000 0 Zenith" % (W - 190, H - 48))
    # the panel: Daylight's window colour at 94 % over the wallpaper, its text on it
    a("fill 0 0 %d 30 F0F4F5F7" % W)
    a("fill 0 30 %d 1 50000000" % W)
    a("text 1 14 8 FF1E2329 00000000 0 Zenith")
    a("fill 76 11 1 10 FFC9CED6")
    a("text 1 88 8 FF6B7480 00000000 0 Files    Pictures    Terminal")
    a("text 1 %d 8 FF1E2329 00000000 0 21:42" % (W - 52))
    a("rrect %d 10 10 10 5 FF2E9E5B" % (W - 72))
    # window A: a folder's list
    x, y, w, h = WIN_A
    a("img 2 %d %d 255" % (x - 16, y - 16))
    a("rrect %d %d %d %d 6 FFE9ECF0" % (x, y, w, h))
    a("fill %d %d %d %d FFF4F5F7" % (x, y + 28, w, h - 34))
    a("rrect %d %d %d 12 6 FFF4F5F7" % (x, y + h - 12, w))
    a("fill %d %d %d 1 FFC9CED6" % (x, y + 28, w))
    a("text 1 %d %d FF1E2329 FFE9ECF0 0 Documents" % (x + 14, y + 7))
    for k, c in enumerate(("FFC9CED6", "FFC9CED6", "FFD2453C")):
        a("rrect %d %d 12 12 6 %s" % (x + w - 62 + 20 * k, y + 8, c))
    rows = (("Projects", "folder", "12 items"), ("Pictures", "folder", "48 items"), ("Music", "folder", "7 items"),
            ("Letters", "folder", "3 items"), ("zenith-notes.txt", "doc", "4 KB"), ("readme.txt", "doc", "2 KB"))
    for i, (name, icon, size) in enumerate(rows):
        ry = y + 36 + 32 * i
        bg = "FFF4F5F7"
        if i == 2:
            bg = "FFD6E4FB"
            a("rrect %d %d %d 30 4 %s" % (x + 8, ry, w - 16, bg))
        a("img %d %d %d 255" % (1 if icon == "folder" else 4, x + 18, ry + 3))
        a("text 1 %d %d FF1E2329 %s 0 %s" % (x + 52, ry + 7, bg, name))
        a("text 2 %d %d FF6B7480 %s 0 %s" % (x + w - 96, ry + 9, bg, size))
    a("fill %d %d %d 1 FFC9CED6" % (x + 8, y + h - 52, w - 16))
    a("rrect %d %d 84 28 6 FF2F6FDB" % (x + w - 100, y + h - 42))
    a("text 1 %d %d FFFFFFFF FF2F6FDB 0 Open" % (x + w - 74, y + h - 35))
    a("rrect %d %d 84 28 6 FFE1E5EA" % (x + w - 196, y + h - 42))
    a("text 1 %d %d FF1E2329 FFE1E5EA 0 Cancel" % (x + w - 178, y + h - 35))
    # window B: the smooth type at four sizes, a picture at two opacities, glass
    w, h = WIN_B
    x, y = W - 400, H - 400
    a("img 3 %d %d 255" % (x - 16, y - 16))
    a("rrect %d %d %d %d 6 FFE9ECF0" % (x, y, w, h))
    a("fill %d %d %d %d FFFFFFFF" % (x, y + 28, w, h - 34))
    a("rrect %d %d %d 12 6 FFFFFFFF" % (x, y + h - 12, w))
    a("fill %d %d %d 1 FFC9CED6" % (x, y + 28, w))
    a("text 1 %d %d FF1E2329 FFE9ECF0 0 Go Regular, smooth" % (x + 14, y + 7))
    for k, c in enumerate(("FFC9CED6", "FFC9CED6", "FFD2453C")):
        a("rrect %d %d 12 12 6 %s" % (x + w - 62 + 20 * k, y + 8, c))
    a("text 4 %d %d FF1E2329 FFFFFFFF 0 Zenith" % (x + 20, y + 44))
    a("text 3 %d %d FF2F6FDB FFFFFFFF 0 fast, modern and beautiful" % (x + 20, y + 86))
    a("text 1 %d %d FF1E2329 FFFFFFFF 0 The quick brown fox jumps over the lazy dog." % (x + 20, y + 120))
    a("text 2 %d %d FF6B7480 FFFFFFFF 0 ÅÄÖ åäö éèê ß ñ 0123456789 € … “quoted”" % (x + 20, y + 144))
    a("text 5 %d %d FF1E2329 FFFFFFFF 0 Anti-aliased, 4-bit coverage" % (x + 20, y + 168))
    a("img 0 %d %d 255" % (x + 24, y + 214))
    a("img 0 %d %d 110" % (x + 132, y + 214))
    a("fill %d %d %d 40 802F6FDB" % (x + 20, y + 246, w - 40))
    a("text 1 %d %d FFFFFFFF 00000000 0 glass: 50 %% accent over the pictures" % (x + 30, y + 258))
    a("text 2 %d %d FF6B7480 FFFFFFFF 0 alpha 255 / 110" % (x + 248, y + 296))
    # a notice on the wallpaper: dark glass, its text over it
    a("rrect 24 %d 300 58 8 E014171C" % (H - 84))
    a("text 1 40 %d FFE6EDF3 00000000 0 Smooth text, alpha pictures, RGB" % (H - 74))
    a("text 2 40 %d FF8B949E 00000000 0 displayd-zenith on a 68020, %dx%d" % (H - 52, W, H))
    a("mouse")
    a("bench 20")
    a("wait 20")
    return L


def load_fonts(fonts):
    f = {}
    for size in (12, 14, 20, 24, 32):
        d = open(os.path.join(fonts, "go", "%d.aa" % size), "rb").read()
        lines, base, ng = struct.unpack(">H", d[8:10])[0], struct.unpack(">H", d[10:12])[0], struct.unpack(">H", d[14:16])[0]
        g = {}
        for i in range(ng):
            r = d[32 + 16 * i: 48 + 16 * i]
            cp, off = struct.unpack(">II", r[:8])
            w, h, x0, top, adv = r[8], r[9], struct.unpack("b", r[10:11])[0], r[11], r[12]
            cs = (w + 1) // 2
            cov = [[(d[off + j * cs + i2 // 2] >> (0 if i2 & 1 else 4)) & 15 for i2 in range(w)] for j in range(h)]
            g[cp] = (w, h, x0, top, adv, cov)
        f[size] = (lines, base, g)
    return f


def model(lines, W, H, pdir, fonts):
    scr = [0] * (W * H)
    slots, pics_ = {}, {}

    def rect(x, y, w, h):
        return max(x, 0), max(y, 0), min(x + w, W), min(y + h, H)

    def fill(x, y, w, h, c):
        x0, y0, x1, y1 = rect(x, y, w, h)
        a = c >> 24
        if not a:
            return
        s = premul(c & 0xFFFFFF, a)
        for yy in range(y0, y1):
            o = yy * W
            for xx in range(x0, x1):
                scr[o + xx] = over(s, scr[o + xx])

    def image(p, x, y, ga):
        pw, ph, px = p
        x0, y0, x1, y1 = rect(x, y, pw, ph)
        for yy in range(y0, y1):
            for xx in range(x0, x1):
                s = px[(yy - y) * pw + (xx - x)]
                if ga != 255:
                    s = fade(s, ga)
                scr[yy * W + xx] = over(s, scr[yy * W + xx])

    def corner(r, c, q):
        cx, cy = (0 if q & 1 else 8 * r), (0 if q & 2 else 8 * r)
        px = []
        for j in range(r):
            for i in range(r):
                n = 0
                for t in range(4):
                    for s in range(4):
                        X, Y = 8 * i + 2 * s + 1 - cx, 8 * j + 2 * t + 1 - cy
                        n += X * X + Y * Y <= 64 * r * r
                px.append(premul(c & 0xFFFFFF, ((c >> 24) * n + 8) // 16))
        return (r, r, px)

    def text(size, x, y, fg, bg, s):
        lines_, base, g = fonts[size]
        tw = sum(g[ord(ch)][4] for ch in s)
        ba = bg >> 24
        if ba and ba < 255:
            fill(x, y, tw, lines_, bg)
            ba = 0
        if ba:
            fill(x, y, tw, lines_, bg | 0xFF000000)
        px = x
        for ch in s:
            w, h, x0, top, adv, cov = g[ord(ch)]
            for j in range(h):
                for i in range(w):
                    v = cov[j][i]
                    X, Y = px + x0 + i, y + top + j
                    if v and 0 <= X < W and 0 <= Y < H:
                        scr[Y * W + X] = over(premul(fg & 0xFFFFFF, GAMMA[v]), scr[Y * W + X])
            px += adv

    for ln in lines:
        w = ln.split(" ")
        if w[0] == "font":
            slots[int(w[1])] = int(w[3])
        elif w[0] == "png":
            im = Image.open(os.path.join(pdir, os.path.basename(w[2]))).convert("RGBA")
            b = im.tobytes()
            pics_[int(w[1])] = (im.width, im.height, [premul(b[i] << 16 | b[i + 1] << 8 | b[i + 2], b[i + 3])
                                                      for i in range(0, len(b), 4)])
        elif w[0] == "fill":
            fill(int(w[1]), int(w[2]), int(w[3]), int(w[4]), int(w[5], 16))
        elif w[0] == "grad":
            x, y, ww, hh = map(int, w[1:5])
            ca, cb = int(w[5], 16), int(w[6], 16)
            d = hh - 1 if hh > 1 else 1
            for j in range(hh):
                c = 0
                for k in (0, 8, 16, 24):
                    A, B = ca >> k & 255, cb >> k & 255
                    c |= ((A * (d - j) + B * j + d // 2) // d) << k
                fill(x, y + j, ww, 1, c)
        elif w[0] == "rrect":
            x, y, ww, hh, r = map(int, w[1:6])
            c = int(w[6], 16)
            for q in range(4):
                image(corner(r, c, q), x + ww - r if q & 1 else x, y + hh - r if q & 2 else y, 255)
            fill(x + r, y, ww - 2 * r, r, c)
            fill(x, y + r, ww, hh - 2 * r, c)
            fill(x + r, y + hh - r, ww - 2 * r, r, c)
        elif w[0] == "img":
            image(pics_[int(w[1])], int(w[2]), int(w[3]), int(w[4]))
        elif w[0] == "text":
            parts = ln.split(" ", 7)
            text(slots[int(parts[1])], int(parts[2]), int(parts[3]), int(parts[4], 16), int(parts[5], 16), parts[7])
    return scr


def check(argv):
    out_png = None
    if "--png" in argv:
        k = argv.index("--png")
        out_png = argv[k + 1]
        argv = argv[:k] + argv[k + 2:]
    scn, pdir, fonts, dump, W, H, bpp = argv[:7]
    W, H, bpp = int(W), int(H), int(bpp)
    ptr = (int(argv[7]), int(argv[8])) if len(argv) > 8 else None
    lines = [ln.rstrip("\n") for ln in open(scn, encoding="utf-8") if ln.strip() and not ln.startswith("#")]
    want = model(lines, W, H, pdir, load_fonts(fonts))
    raw = open(dump, "rb").read()
    if len(raw) != W * H * bpp:
        print("FAIL the dump is %d bytes, not %d" % (len(raw), W * H * bpp))
        return 1
    got = []
    for i in range(W * H):
        if bpp == 4:
            got.append(raw[4 * i + 1] << 16 | raw[4 * i + 2] << 8 | raw[4 * i + 3])
        else:
            v = raw[2 * i] << 8 | raw[2 * i + 1]
            got.append(v)
    bad, first = 0, None
    for i in range(W * H):
        x, y = i % W, i // W
        if ptr and ptr[0] - 2 <= x < ptr[0] + 18 and ptr[1] - 2 <= y < ptr[1] + 18:
            continue
        m = want[i]
        if bpp == 2:
            m = (m >> 19 & 31) << 11 | (m >> 10 & 63) << 5 | (m >> 3 & 31)
        if got[i] != m:
            bad += 1
            if first is None:
                first = (x, y, got[i], m)
    if out_png:
        im = Image.new("RGB", (W, H))
        if bpp == 4:
            im.putdata([(v >> 16, v >> 8 & 255, v & 255) for v in got])
        else:
            im.putdata([((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31) for v in got])
        im.save(out_png)
    if bad:
        print("FAIL %d of %d pixels differ from the model (the first at %d,%d: %06X, the model %06X)" %
              (bad, W * H, *first))
        return 1
    print("PASS every pixel of the %dx%d card (%d bytes a pixel) is the model's (%d, the pointer's 20 x 20 left out)" %
          (W, H, bpp, W * H))
    return 0


def main():
    a = sys.argv[1:]
    if a[:1] == ["pics"]:
        pics(a[1])
    elif a[:1] == ["scene"]:
        open(a[4], "w", encoding="utf-8").write("\n".join(scene(int(a[1]), int(a[2]), a[3])) + "\n")
    elif a[:1] == ["check"]:
        sys.exit(check(a[1:]))
    elif a[:1] == ["render"]:              # render SCENE DIR FONTS W H OUT.png: the model alone (for the eye)
        W, H = int(a[4]), int(a[5])
        lines = [ln.rstrip("\n") for ln in open(a[1], encoding="utf-8") if ln.strip() and not ln.startswith("#")]
        v = model(lines, W, H, a[2], load_fonts(a[3]))
        im = Image.new("RGB", (W, H))
        im.putdata([(x >> 16, x >> 8 & 255, x & 255) for x in v])
        im.save(a[6])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
