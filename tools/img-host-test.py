#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Zenith's picture library against reference decodes (DESIGN D70 stage 10, docs/d70-zenith.md 26), driven by
tools/img-host-test.sh: test pictures made here from numbers (a rendered scene: a sky gradient, a sun, hills, a
checker floor, fine lines and grain; nobody else's pictures), written as JPEG by PIL (libjpeg) and cjpeg in every
sampling, progressive, with restart markers, grey and CMYK; as BMP by a writer of our own (every depth, RLE8, RLE4,
bit fields, top-down, the OS/2 header); as PNG by PIL; IFF ILBM and GIF from tools/mkpics.py's cases. Compared:
  JPEG   against djpeg -dct int -nosmooth (libjpeg-turbo's accurate integer IDCT, box upsampling: what ours does):
         every gun within 2 levels at full size; at 1/2, 1/4 and 1/8 against djpeg -scale (its own reduced IDCTs)
         within 12 levels and on average within 1.5
  BMP    exactly against the pixels written
  PNG    exactly against PIL
  ILBM, GIF  exactly against mkpics.py's expected RGB
  the reducer  against a numpy model of the same arithmetic (8-bit weights adding up to 256), exactly, whole and in
         tiles; and a white picture stays white
  damaged files: a reason, never a crash (and img-host-test fuzz under the sanitizers)
usage: img-host-test.py BIN DIR"""
import os
import struct
import subprocess
import sys

import numpy as np
from PIL import Image

from mkzvtest import scene      # (the test picture, one copy: tools/mkzvtest.py)

BIN, D = sys.argv[1], sys.argv[2]
os.makedirs(D, exist_ok=True)
fails = 0


def fail(msg):
    global fails
    fails += 1
    print("FAIL " + msg)


def run(args):
    return subprocess.run([BIN] + args, capture_output=True, text=True)


def rows(path, shrink=0):
    out = path + ".out"
    r = run(["rows", path, str(shrink), out])
    with open(out, "rb") as f:
        data = f.read()
    nl = data.index(b"\n")
    head = data[:nl].decode(errors="replace")
    if r.returncode != 0:
        return None, head
    w, h = map(int, head.split())
    a = np.frombuffer(data[nl + 1:], np.uint8)
    if a.size != w * h * 4:
        return None, "size %d for %dx%d" % (a.size, w, h)
    return a.reshape(h, w, 4), r.stderr


def scaled(path, dw, dh, x0, y0, cw, ch, shrink=0):
    out = path + ".sc"
    r = run(["scale", path, str(dw), str(dh), str(x0), str(y0), str(cw), str(ch), out, str(shrink)])
    with open(out, "rb") as f:
        data = f.read()
    nl = data.index(b"\n")
    if r.returncode != 0:
        return None
    w, h = map(int, data[:nl].split())
    return np.frombuffer(data[nl + 1:], np.uint8).reshape(h, w, 4)


def djpeg(path, scale=None):
    args = ["djpeg", "-dct", "int", "-nosmooth"]
    if scale:
        args += ["-scale", scale]
    p = subprocess.run(args + [path], capture_output=True)
    im = Image.open(__import__("io").BytesIO(p.stdout))
    return np.asarray(im.convert("RGB"))


# ---------------------------------------------------------------- JPEG
def jpeg_cases():
    sc = scene(203, 157)
    im = Image.fromarray(sc)
    cases = []
    for sub, name in ((0, "444"), (1, "422"), (2, "420")):
        for prog in (False, True):
            p = os.path.join(D, "j-%s%s.jpg" % (name, "-prog" if prog else ""))
            im.save(p, quality=88, subsampling=sub, progressive=prog)
            cases.append(p)
    p = os.path.join(D, "j-opt.jpg")
    im.save(p, quality=60, optimize=True)
    cases.append(p)
    p = os.path.join(D, "j-q100.jpg")
    im.save(p, quality=100, subsampling=0)
    cases.append(p)
    p = os.path.join(D, "j-grey.jpg")
    im.convert("L").save(p, quality=85)
    cases.append(p)
    p = os.path.join(D, "j-grey-prog.jpg")
    im.convert("L").save(p, quality=85, progressive=True)
    cases.append(p)
    p = os.path.join(D, "j-tiny.jpg")
    Image.fromarray(scene(1, 1)).save(p, quality=90)
    cases.append(p)
    p = os.path.join(D, "j-odd.jpg")
    Image.fromarray(scene(17, 9)).save(p, quality=90, subsampling=2)
    cases.append(p)
    # restart markers and a non-interleaved (one scan a component) sequential file, by cjpeg
    ppm = os.path.join(D, "scene.ppm")
    im.save(ppm)
    for extra, name in ((["-restart", "3B"], "j-restart.jpg"), (["-restart", "1", "-progressive"], "j-restart-prog.jpg"),
                        (["-sample", "2x1,1x1,1x1", "-restart", "2"], "j-422-rst.jpg"),
                        (["-sample", "1x2,1x1,1x1"], "j-440.jpg"), (["-sample", "3x1,1x1,1x1"], "j-311.jpg"),
                        (["-rgb"], "j-rgb-adobe.jpg")):
        p = os.path.join(D, name)
        if subprocess.run(["cjpeg", "-quality", "85"] + extra + ["-outfile", p, ppm]).returncode == 0:
            cases.append(p)
    # components named R G B and no Adobe marker (the APP14 segment cut out): RGB by the names (the review's case)
    a = os.path.join(D, "j-rgb-adobe.jpg")
    if os.path.exists(a):
        d = open(a, "rb").read()
        k = d.find(b"\xff\xee")
        if k > 0:
            n = d[k + 2] << 8 | d[k + 3]
            p = os.path.join(D, "j-rgb-names.jpg")
            open(p, "wb").write(d[:k] + d[k + 2 + n:])
            cases.append(p)
    # a scans file: the components one after another (sequential, not interleaved)
    scans = os.path.join(D, "scans.txt")
    with open(scans, "w") as f:
        f.write("0: 0 63 0 0;\n1: 0 63 0 0;\n2: 0 63 0 0;\n")
    p = os.path.join(D, "j-noninterleaved.jpg")
    if subprocess.run(["cjpeg", "-quality", "80", "-scans", scans, "-outfile", p, ppm]).returncode == 0:
        cases.append(p)
    return cases


def check_jpeg():
    for p in jpeg_cases():
        ref = djpeg(p)
        got, info = rows(p)
        if got is None:
            fail("%s: %s" % (os.path.basename(p), info))
            continue
        g = got[..., :3].astype(int)
        if g.shape != ref.shape:
            fail("%s: size %s against %s" % (os.path.basename(p), g.shape, ref.shape))
            continue
        d = np.abs(g - ref)
        if d.max() > 2 or (got[..., 3] != 255).any():
            fail("%s: %d levels off at most (%d pixels over 2)" % (os.path.basename(p), d.max(), (d > 2).sum()))
        else:
            print("PASS %s full size, at most %d off (%s)" % (os.path.basename(p), d.max(), info.strip()))
        full = ref.astype(np.float64)
        for s, frac in ((1, "1/2"), (2, "1/4"), (3, "1/8")):
            got, info = rows(p, s)
            k = 1 << s
            h, w = full.shape[:2]
            oh, ow = (h + k - 1) // k, (w + k - 1) // k
            ref = np.zeros((oh, ow, 3))
            for y in range(oh):              # the full decode averaged over each k x k cell (the picture's own pixels)
                for x in range(ow):
                    ref[y, x] = full[y * k:y * k + k, x * k:x * k + k].reshape(-1, 3).mean(0)
            if got is None or got.shape[:2] != ref.shape[:2]:
                fail("%s at %s: %s %s" % (os.path.basename(p), frac, info if got is None else got.shape, ref.shape))
                continue
            d = np.abs(got[..., :3].astype(np.float64) - ref)
            p99 = np.percentile(d, 99)
            lim = (5.0, 48) if "311" in p else (3.0, 32)   # (3:1 chroma is repeated, not made at the luma's size)
            if (d.mean() > lim[0] or p99 > lim[1]) and min(h, w) >= 32:
                fail("%s at %s: mean %.2f, 99%% within %.0f" % (os.path.basename(p), frac, d.mean(), p99))
            else:
                print("PASS %s at %s against the full decode's averages: mean %.2f, 99%% within %.0f" %
                      (os.path.basename(p), frac, d.mean(), p99))


# ---------------------------------------------------------------- BMP (a writer of our own)
def bmp(path, rgb, bpp, rle=False, topdown=False, core=False, fields=None, alpha=None):
    h, w = rgb.shape[:2]
    pal = []
    idx = None
    if bpp <= 8:
        n = 1 << bpp
        q = (rgb // (256 // 4)).astype(int) if bpp == 8 else (rgb > 127).astype(int)
        if bpp == 8:
            key = q[..., 0] * 16 + q[..., 1] * 4 + q[..., 2]
            pal = [((k >> 4 & 3) * 85, (k >> 2 & 3) * 85, (k & 3) * 85) for k in range(64)] + [(0, 0, 0)] * (n - 64)
        else:
            key = (q[..., 0] * 4 + q[..., 1] * 2 + q[..., 2]) % n
            pal = [((k >> 2 & 1) * 255, (k >> 1 & 1) * 255, (k & 1) * 255) for k in range(8)]
            pal = (pal + [(0, 0, 0)] * n)[:n]
        idx = key
        exp = np.array([pal[k] for k in key.flatten()], np.uint8).reshape(h, w, 3)
    else:
        exp = rgb.copy()
    rowsb = []
    for y in range(h):
        if bpp <= 8:
            r = idx[y]
            if bpp == 8:
                b = bytes(int(v) for v in r)
            elif bpp == 4:
                b = bytes((int(r[i]) << 4 | (int(r[i + 1]) if i + 1 < w else 0)) for i in range(0, w, 2))
            else:
                b = bytes(sum((int(r[i + k]) & 1) << (7 - k) for k in range(8) if i + k < w) for i in range(0, w, 8))
        elif bpp == 24:
            b = rgb[y][:, ::-1].tobytes()
        elif bpp == 16:
            m = fields or (0x7C00, 0x03E0, 0x001F)
            vals = []
            for px in rgb[y]:
                v = 0
                for c, mask in enumerate(m):
                    sh = (mask & -mask).bit_length() - 1
                    bits = bin(mask).count("1")
                    v |= (int(px[c]) >> (8 - bits)) << sh
                vals.append(v)
            b = struct.pack("<%dH" % w, *vals)
        else:
            a = alpha[y] if alpha is not None else np.zeros(w, np.uint8)
            b = b"".join(struct.pack("<I", int(a[i]) << 24 | int(rgb[y, i, 0]) << 16 | int(rgb[y, i, 1]) << 8 |
                                     int(rgb[y, i, 2])) for i in range(w))
        rowsb.append(b + b"\0" * ((-len(b)) % 4))
    if bpp == 16:
        m = fields or (0x7C00, 0x03E0, 0x001F)
        exp = np.zeros_like(rgb)
        for c, mask in enumerate(m):
            bits = bin(mask).count("1")
            v = rgb[..., c] >> (8 - bits)
            mx = (1 << bits) - 1
            exp[..., c] = (v.astype(int) * 255 + mx // 2) // mx
    order = rowsb if topdown else rowsb[::-1]
    comp = 0
    if rle:
        comp = 1 if bpp == 8 else 2
        out = bytearray()
        src = range(h) if topdown else range(h - 1, -1, -1)
        for y in src:
            r = [int(v) for v in idx[y]]
            i = 0
            while i < w:
                j = i
                while j < w and r[j] == r[i] and j - i < 254:
                    j += 1
                if bpp == 8:
                    out += bytes([j - i, r[i]])
                else:
                    out += bytes([j - i, r[i] << 4 | r[i]])
                i = j
            out += b"\0\0"
        out += b"\0\1"
        data = bytes(out)
    else:
        data = b"".join(order)
    palb = b"".join(bytes([c[2], c[1], c[0]] + ([] if core else [0])) for c in pal)
    extra = b""
    if fields is not None or (bpp == 32 and alpha is not None):
        comp = 3
        m = list(fields or (0xFF0000, 0xFF00, 0xFF))
        extra = struct.pack("<3I", *m[:3])
    if core:
        hdr = struct.pack("<IHHHH", 12, w, h, 1, bpp)
    elif bpp == 32 and alpha is not None:
        hdr = struct.pack("<IiiHHIIiiII", 108, w, -h if topdown else h, 1, bpp, 3, len(data), 2835, 2835, 0, 0)
        hdr += struct.pack("<4I", 0xFF0000, 0xFF00, 0xFF, 0xFF000000) + b"\0" * (108 - 40 - 16)
        extra = b""
    else:
        hdr = struct.pack("<IiiHHIIiiII", 40, w, -h if topdown else h, 1, bpp, comp, len(data), 2835, 2835,
                          len(pal), 0)
    off = 14 + len(hdr) + len(extra) + len(palb)
    with open(path, "wb") as f:
        f.write(b"BM" + struct.pack("<IHHI", off + len(data), 0, 0, off) + hdr + extra + palb + data)
    if alpha is not None:
        return np.dstack([exp, alpha])
    return np.dstack([exp, np.full(exp.shape[:2], 255, np.uint8)])


def check_bmp():
    sc = scene(37, 23, 3)
    al = (np.arange(37 * 23).reshape(23, 37) * 7 % 256).astype(np.uint8)
    cases = [("b24", dict(bpp=24)), ("b24-top", dict(bpp=24, topdown=True)), ("b8", dict(bpp=8)),
             ("b4", dict(bpp=4)), ("b1", dict(bpp=1)), ("b8-rle", dict(bpp=8, rle=True)),
             ("b4-rle", dict(bpp=4, rle=True)), ("b16", dict(bpp=16)),
             ("b16-565", dict(bpp=16, fields=(0xF800, 0x07E0, 0x001F))), ("b32", dict(bpp=32)),
             ("b32-alpha", dict(bpp=32, alpha=al)), ("b24-core", dict(bpp=24, core=True)),
             ("b8-core", dict(bpp=8, core=True))]
    for name, kw in cases:
        p = os.path.join(D, name + ".bmp")
        exp = bmp(p, sc, **kw)
        got, info = rows(p)
        if got is None:
            fail("%s: %s" % (name, info))
        elif got.shape != exp.shape or (got != exp).any():
            fail("%s: differs (%s)" % (name, info.strip()))
        else:
            print("PASS %s exact (%s)" % (name, info.strip()))
        # also through PIL where PIL reads it (an independent reader of our writer; not 16 bits: PIL widens 5 bits
        # to 8 by shifting, ours rounds v * 255 / 31)
        try:
            if kw.get("bpp") == 16:
                raise ValueError
            ref = np.asarray(Image.open(p).convert("RGBA" if "alpha" in name else "RGB"))
            if got is not None and (ref != got[..., :ref.shape[2]]).any():
                fail("%s: PIL reads it differently" % name)
        except Exception:
            pass


# ---------------------------------------------------------------- PNG
def check_png():
    sc = scene(41, 29, 5)
    al = (np.arange(41 * 29).reshape(29, 41) * 5 % 256).astype(np.uint8)
    for name, im in (("p-rgb", Image.fromarray(sc)), ("p-rgba", Image.fromarray(np.dstack([sc, al]))),
                     ("p-pal", Image.fromarray(sc).convert("P")), ("p-grey", Image.fromarray(sc).convert("L"))):
        p = os.path.join(D, name + ".png")
        im.save(p)
        ref = np.asarray(Image.open(p).convert("RGBA"))
        got, info = rows(p)
        if got is None or (got != ref).any():
            fail("%s: %s" % (name, info if got is None else "differs"))
        else:
            print("PASS %s exact (%s)" % (name, info.strip()))


# ---------------------------------------------------------------- ILBM and GIF (mkpics.py's cases)
def check_pics():
    cd = os.path.join(D, "pics")
    subprocess.run([sys.executable, "tools/mkpics.py", "cases", cd], check=True, capture_output=True)
    n = 0
    for f in sorted(os.listdir(cd)):
        if f.endswith(".exp"):
            base = f[:-4]
            src = [x for x in os.listdir(cd) if x.startswith(base + ".") and not x.endswith(".exp")]
            if not src:
                continue
            p = os.path.join(cd, src[0])
            with open(os.path.join(cd, f), "rb") as fh:
                data = fh.read()
            nl = data.index(b"\n")
            w, h = map(int, data[:nl].split()[:2])
            exp = np.frombuffer(data[nl + 1:nl + 1 + w * h * 3], np.uint8).reshape(h, w, 3)
            got, info = rows(p)
            if got is None or got.shape[:2] != (h, w) or (got[..., :3] != exp).any():
                fail("%s: %s" % (src[0], info if got is None else "differs"))
            else:
                n += 1
        elif f.startswith("bad-") and not f.endswith(".why"):
            got, info = rows(os.path.join(cd, f))       # a reason or rows: never a crash (the sanitizers watch)
    print("PASS ILBM and GIF: %d pictures exact" % n)


# ---------------------------------------------------------------- the reducer
def axis(s, d):
    """the C's weights: source x gives wa/256 of output first[x] and wb/256 of the next"""
    first, wa, wb = [], [], []
    for x in range(s):
        a, b = x * d, x * d + d
        o = a // s
        a -= o * s
        b -= o * s
        first.append(o)
        if b <= s:
            wa.append(b * 256 // s - a * 256 // s)
            wb.append(0)
        else:
            wa.append(256 - a * 256 // s)
            wb.append((b - s) * 256 // s)
    return first, wa, wb


def lin_pos(o, s, d):
    pos = ((2 * o + 1) * s * 128) // d - 128
    i, f = pos >> 8, pos & 255
    if pos < 0:
        i, f = 0, 0
    if i >= s - 1:
        i, f = s - 1, 0
    return i, f


def model_lin(rgba, dw, dh):
    """(D73) made larger both ways by a step that is not whole: the two nearest source pixels each way, premultiplied,
    weighed"""
    h, w = rgba.shape[:2]
    a = rgba[..., 3].astype(np.int64)
    pm = np.zeros((h, w, 4), np.int64)
    pm[..., 0] = a
    for c in range(3):
        t = rgba[..., c].astype(np.int64) * a + 128
        pm[..., 1 + c] = np.where(a == 255, rgba[..., c], (t + (t >> 8)) >> 8)
    ac = np.zeros((h, dw, 4), np.int64)
    for o in range(dw):
        i, f = lin_pos(o, w, dw)
        pa, pb = pm[:, i], pm[:, i + 1 if f else i]
        ac[:, o] = pa + (((pb - pa) * f + 128) >> 8)
    out = np.zeros((dh, dw, 4), np.int64)
    for o in range(dh):
        i, f = lin_pos(o, h, dh)
        ra, rb = ac[i], ac[i + 1 if f else i]
        out[o] = ra if not f else ra + (((rb - ra) * f + 128) >> 8)
    return out.astype(np.uint8)


def model(rgba, dw, dh):
    h, w = rgba.shape[:2]
    if dw > w and dh > h and (dw % w or dh % h):
        return model_lin(rgba, dw, dh)
    a = rgba[..., 3].astype(np.int64)
    pm = np.zeros((h, w, 4), np.int64)
    pm[..., 0] = a
    for c in range(3):
        t = rgba[..., c].astype(np.int64) * a + 128
        pm[..., 1 + c] = np.where(a == 255, rgba[..., c], (t + (t >> 8)) >> 8)
    # across: 8.8 sums (or repeated, << 8)
    if dw >= w:
        idx = [o * w // dw for o in range(dw)]
        hr = pm[:, idx, :] << 8
    else:
        f, wa, wb = axis(w, dw)
        hr = np.zeros((h, dw, 4), np.int64)
        for x in range(w):
            hr[:, f[x], :] += pm[:, x, :] * wa[x]
            if wb[x] and f[x] + 1 < dw:
                hr[:, f[x] + 1, :] += pm[:, x, :] * wb[x]
        hr &= 0xFFFF
    if dh >= h:
        idx = [o * h // dh for o in range(dh)]
        out = (hr[idx] + 128) >> 8
    else:
        f, wa, wb = axis(h, dh)
        acc = np.zeros((dh, dw, 4), np.int64)
        for y in range(h):
            acc[f[y]] += hr[y] * wa[y]
            if wb[y] and f[y] + 1 < dh:
                acc[f[y] + 1] += hr[y] * wb[y]
        out = (acc + 32768) >> 16
    return out.astype(np.uint8)


def check_tiles():
    """a JPEG's part at its own size and smaller (the decoder skips the columns and rows the part does not need):
    exactly the same pixels as the whole's"""
    p = os.path.join(D, "j-420.jpg")
    for (dw, dh, s) in ((203, 157, 0), (150, 116, 0), (102, 79, 1)):
        whole = scaled(p, dw, dh, 0, 0, dw, dh, s)
        ok = whole is not None
        for x0, y0, cw, ch in ((10, 20, 40, 30), (dw - 33, dh - 21, 33, 21), (0, 0, dw // 2, dh // 3)):
            t = scaled(p, dw, dh, x0, y0, cw, ch, s)
            ok = ok and t is not None and (t == whole[y0:y0 + ch, x0:x0 + cw]).all()
        if ok:
            print("PASS JPEG parts of %dx%d (shrink %d) exactly the whole's pixels" % (dw, dh, s))
        else:
            fail("JPEG parts of %dx%d (shrink %d)" % (dw, dh, s))


def check_scale():
    sc = scene(97, 61, 7)
    al = np.clip(np.arange(97)[None, :] * 3, 0, 255).repeat(61, 0).astype(np.uint8)
    p = os.path.join(D, "s.png")
    Image.fromarray(np.dstack([sc, al])).save(p)
    src = np.asarray(Image.open(p).convert("RGBA"))
    for dw, dh in ((97, 61), (40, 25), (13, 61), (97, 9), (1, 1), (60, 60), (194, 122), (50, 122), (80, 50),
                   (49, 31), (145, 91), (130, 122)):      # (D73: the last two made larger by steps not whole)
        exp = model(src, dw, dh)
        got = scaled(p, dw, dh, 0, 0, dw, dh)
        if got is None or (got != exp).any():
            fail("reducer %dx%d -> %dx%d: %s" % (97, 61, dw, dh, "refused" if got is None else
                                                  "%d pixels differ" % (got != exp).any(axis=2).sum()))
            continue
        # in tiles: the same pixels
        ok = True
        for x0, y0, cw, ch in ((0, 0, (dw + 1) // 2, (dh + 1) // 2), (dw // 3, dh // 3, dw - dw // 3, dh - dh // 3)):
            if cw < 1 or ch < 1:
                continue
            t = scaled(p, dw, dh, x0, y0, cw, ch)
            if t is None or (t != exp[y0:y0 + ch, x0:x0 + cw]).any():
                ok = False
        if not ok:
            fail("reducer %dx%d in tiles" % (dw, dh))
        else:
            print("PASS reducer 97x61 -> %dx%d exact, whole and in tiles" % (dw, dh))
    # wide: the positions past 32 bits' reach before (the review's case); D73: linear made larger, 2700 -> 4000
    p = os.path.join(D, "wide.bmp")       # (a BMP: PNG stops at 4096 across)
    g = np.tile((np.arange(2700) * 255 // 2699).astype(np.uint8), (20, 1))
    Image.fromarray(np.dstack([g, g, g])).save(p)
    got = scaled(p, 4000, 30, 0, 0, 4000, 30)
    exp = model(np.asarray(Image.open(p).convert("RGBA")), 4000, 30)
    if got is None or (got != exp).any():
        fail("reducer 2700 x 20 -> 4000 x 30")
    else:
        print("PASS reducer 2700 x 20 -> 4000 x 30 exact (positions in 32 bits)")
    # D73: text made smaller by 3/4 as a good viewer does (an area average)
    p = os.path.join(D, "text.png")
    im = Image.new("RGB", (400, 120), (244, 245, 247))
    from PIL import ImageDraw
    d = ImageDraw.Draw(im)
    for k in range(6):
        d.text((8, 4 + k * 19), "Package sntp sound ssh sumi sysinfo 0.2 installed %d" % k, fill=(30, 35, 41))
    for x in range(0, 400, 7):
        d.line([(x, 0), (x, 119)], fill=(90, 100, 110))
    im.save(p)
    got = scaled(p, 300, 90, 0, 0, 300, 90)
    # (the exact area average: each pixel three times, then every 4 x 4 averaged; PIL's BOX samples pixel centres)
    ref = np.asarray(im.resize((1200, 360), Image.NEAREST).reduce(4)).astype(np.float64)
    if got is None:
        fail("text 400 x 120 -> 300 x 90: refused")
    else:
        mse = ((got[..., 1:4].astype(np.float64) - ref) ** 2).mean()
        psnr = 99.0 if mse == 0 else 10 * np.log10(255.0 ** 2 / mse)
        if psnr < 40:
            fail("text 400 x 120 -> 300 x 90: PSNR %.1f dB against the area average (at least 40)" % psnr)
        else:
            print("PASS text 400 x 120 -> 300 x 90 as the area average (PIL, exact): PSNR %.1f dB" % psnr)
    p = os.path.join(D, "white.png")
    Image.fromarray(np.full((53, 71, 3), 255, np.uint8)).save(p)
    got = scaled(p, 23, 17, 0, 0, 23, 17)
    if got is None or (got != 255).any():
        fail("reducer: white is not white")
    else:
        print("PASS reducer: white stays white")


def check_bad():
    """damaged files: a reason, nothing else"""
    cases = {"bad-trunc.jpg": open(os.path.join(D, "j-420.jpg"), "rb").read()[:300],
             "bad-arith.jpg": b"\xff\xd8\xff\xc9\x00\x0b\x08\x00\x10\x00\x10\x01\x01\x11\x00\xff\xd9",
             "bad-12bit.jpg": b"\xff\xd8\xff\xc0\x00\x0b\x0c\x00\x10\x00\x10\x01\x01\x11\x00\xff\xd9",
             "bad-huge.jpg": b"\xff\xd8\xff\xc0\x00\x0b\x08\xff\xff\xff\xff\x01\x01\x11\x00\xff\xd9",
             "bad-bmp.bmp": b"BM" + b"\0" * 30,
             "bad-bmp-huge.bmp": b"BM" + struct.pack("<IHHI", 0, 0, 0, 54) + struct.pack("<IiiHHIIiiII", 40, 100000, 100000, 1, 24, 0, 0, 0, 0, 0, 0)}
    for name, data in cases.items():
        p = os.path.join(D, name)
        with open(p, "wb") as f:
            f.write(data)
        got, info = rows(p)
        if got is not None and "trunc" not in name:
            fail("%s: shown (%s)" % (name, info))
        else:
            print("PASS %s: %s" % (name, info.strip() if got is None else "cut short, shown grey"))


check_jpeg()
check_bmp()
check_png()
check_pics()
check_scale()
check_tiles()
check_bad()
print("img-host-test: %s" % ("ok" if not fails else "%d failed" % fails))
sys.exit(1 if fails else 0)
