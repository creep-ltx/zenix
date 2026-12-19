#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""A model of Zenith's frames, shadows and widgets (DESIGN D70 stages 4-5, docs/d70-zenith.md 21) for tools/zt-test.sh:
what the display server must show for ztgallery's check scene, pixel for pixel, written from deep.h's formulas and
the frozen rules (docs/frozen-interfaces.md, D70 stages 4-5), not from the server's code:

  - a nine-part picture: its corners as they are, edges and middle stretched by the nearest pixel (column X shows
    source column sx + floor((X - dx) * sw / dw)), insets shrunk in proportion on a smaller rectangle;
  - a premultiplied picture "over" what is there, every product round(x k / 255);
  - a window's frame: its picture written as it is (opaque) over the frame but its inside and its four corner squares
    (rtop at the top, rbot at the bottom, at most half the frame's width and height), the gadgets blended over it in
    the title bar; the inside the window's colour, the button's part blended, the focus ring (hollow) blended;
  - the overlay band, back to front: the shadow's picture over the frame grown by sext, then the frame's picture, where
    neither the window's own opaque part nor any higher window's opaque part is.

  ztmodel.py check SERIAL DUMPNAME DUMP THEMES W H BPP [--png OUT]
        the scene ztgallery described before it dumped DUMPNAME (its "win", "btn", "pointer ... theme" lines in the
        serial log SERIAL) against the card's bytes in DUMP, the pointer's picture left out. BPP: 4 A8R8G8B8, 2
        R5G6B5, 2p R5G6B5PC (the Picasso II's order), 1 the 8-bit fallback (a palette index: the 16 pens exactly,
        else the 4 x 4 ordered dither into the 6 x 6 x 6 cube and the grey ramp, docs/d70-zenith.md 4.3 and 23)
  ztmodel.py png DUMP W H BPP OUT.png [THEMEDIR]  the dump as a true-size picture (BPP 1: the theme's pens)"""
import os
import re
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pal8 as pal8m  # noqa: E402


def mul(a, k):
    t = a * k + 128
    return (t + (t >> 8)) >> 8


def scale3(d, k):
    return mul(d >> 16 & 255, k) << 16 | mul(d >> 8 & 255, k) << 8 | mul(d & 255, k)


def over(s, d):
    a = s >> 24
    blend = ((s & 0xFFFFFF) + scale3(d, 255 - a)) & 0xFFFFFF
    return np.where(a == 255, s & 0xFFFFFF, np.where(a == 0, d, blend))


def hexc(s):
    return int(s.lstrip('#'), 16) & 0xFFFFFF


class Theme:
    def __init__(self, tdir):
        self.dir = tdir
        self.col, self.inset, self.outset, self.gad = {}, {}, {}, {}
        self.frame, self.title, self.corners, self.sext, self.gady = (0, 0, 0, 0), 0, (0, 0), (0, 0, 0, 0), 0
        for ln in open(os.path.join(tdir, 'theme')):
            w = ln.split() if not ln.lstrip().startswith('#') else []
            if not w or len(w) < 2:
                continue
            if w[0] == 'classic':
                self.classic = [hexc(v) for v in w[1:17]]
            elif w[1].startswith('#'):
                self.col[w[0]] = hexc(w[1])
            elif w[0] == 'frame':
                self.frame = tuple(int(v) for v in w[1:5])
            elif w[0] == 'title':
                self.title = int(w[1])
            elif w[0] == 'corners':
                self.corners = (int(w[1]), int(w[2]))
            elif w[0] == 'shadow':
                self.sext = tuple(int(v) for v in w[1:5])
            elif w[0] == 'gadget-y':
                self.gady = int(w[1])
            elif w[0] == 'gadget':
                x = int(w[3])
                self.gad[w[1]] = 128 + x if w[2] == 'right' else x
            elif w[0] == 'inset':
                self.inset[w[1]] = tuple(int(v) for v in w[2:6])
            elif w[0] == 'outset':
                self.outset[w[1]] = int(w[2])
            elif w[0] == 'title-band' and len(w) >= 3:
                self.band = (int(w[1]), int(w[2]))
        self.pics = {}
        self.dh = 0
        # D108 step 4 / D112 step 5 (display/zt/theme.c): the title bar as tall as its font + the step + 4 (14-line text:
        # 22), at least the gadgets' pictures + 2; the frame pictures' band rows repeated or dropped
        band = getattr(self, 'band', None)
        if band and self.title:
            F = int(os.environ.get('ZT_MODEL_FONT', '14'))
            step = max(2, (F + 2) // 4)
            g = self.pic('gad-close-n')
            want = max(F + step + 4, (g.shape[0] if g is not None else 0) + 2)
            bl = band[1] - band[0] + 1
            dh = want - self.title
            dh = max(dh, 1 - bl)
            dh = min(dh, 64 - self.frame[1], 64 - self.title)
            if dh:
                self.frame = (self.frame[0], self.frame[1] + dh, self.frame[2], self.frame[3])
                self.title += dh
                self.gady = max(0, self.gady + int(dh / 2))     # (C's division: towards 0)
                for n in ('frame-active', 'frame-inactive'):
                    i = self.inset.get(n)
                    if i and i[1] > band[1]:
                        self.inset[n] = (i[0], i[1] + dh, i[2], i[3])
                self.dh = dh

    def pens(self):
        """the 16 pens as the server holds them: the theme's classic colours cut to 4 bits a gun (DPY_WM_STYLE's
        12-bit palette), each nibble times 17; with the theme's 8-bit ramps (DPY_WM_PAL8, its pal8 lines, read as
        the kit reads them) in .ent and .lim (D70 stage 8)"""
        c = getattr(self, 'classic', [0] * 16)
        p = Pens(((v >> 20 & 15) * 17) << 16 | ((v >> 12 & 15) * 17) << 8 | (v >> 4 & 15) * 17 for v in c)
        p.ent, p.lim = [], 24
        for ln in open(os.path.join(self.dir, 'theme')):
            w = ln.split()
            if len(w) >= 2 and w[0] == 'pal8-limit':
                p.lim = max(0, min(255, int(w[1])))
            elif w and w[0] in ('pal8', 'pal8+'):
                first = w[0] == 'pal8'
                for v in w[1:]:
                    if v.startswith('#') and len(v) == 1:
                        break
                    if v.startswith('#') and len(v) in (7, 9) and len(p.ent) < pal8m.PAL8MAX:
                        p.ent.append((int(v[1:], 16) & 0xFFFFFF) | (pal8m.START if first else 0))
                        first = False
        return p

    def pic(self, name):
        if name not in self.pics:
            p = os.path.join(self.dir, name + '.png')
            if not os.path.exists(p):
                self.pics[name] = None
            else:
                a = np.asarray(Image.open(p).convert('RGBA')).astype(np.int64)
                al = a[..., 3]
                self.pics[name] = al << 24 | mul(a[..., 0], al) << 16 | mul(a[..., 1], al) << 8 | mul(a[..., 2], al)
                if getattr(self, 'dh', 0) and name in ('frame-active', 'frame-inactive'):
                    y0, y1 = self.band
                    px, bl, dh = self.pics[name], y1 - y0 + 1, self.dh
                    rows = [y if y < y0 else y0 + (y - y0) % bl if y < y0 + bl + dh else y - dh
                            for y in range(px.shape[0] + dh)]
                    self.pics[name] = px[rows]
        return self.pics[name]


def insets(n, a, b):
    if a + b <= n or a + b <= 0:
        return a, b
    A = n * a // (a + b)
    return A, n - A


def axis(lo, n, size, a, b):
    """for each of n pixels from lo: its source index, whether drawn, whether in the middle part"""
    A, B = insets(n, a, b)
    ss, sw = [0, a, size - b], [a, size - a - b, b]
    ds, dw = [lo, lo + A, lo + n - B], [A, n - A - B, B]
    idx, ok, mid = np.zeros(n, np.int64), np.zeros(n, bool), np.zeros(n, bool)
    for k in range(n):
        X = lo + k
        for i in range(3):
            if dw[i] > 0 and ds[i] <= X < ds[i] + dw[i]:
                if sw[i] > 0:
                    idx[k] = ss[i] + (X - ds[i]) * sw[i] // dw[i]
                    ok[k] = True
                    mid[k] = i == 1
                break
    return idx, ok, mid


class Screen:
    def __init__(self, W, H, bg):
        self.W, self.H = W, H
        self.px = np.full((H, W), bg, np.int64)

    def rect(self, x0, y0, x1, y1):
        m = np.zeros((self.H, self.W), bool)
        m[max(y0, 0):max(min(y1, self.H), 0), max(x0, 0):max(min(x1, self.W), 0)] = True
        return m

    def nine(self, img, ins, r, mask, copy=False, hollow=False):
        if img is None:
            return
        x0, y0, x1, y1 = r
        if x1 <= x0 or y1 <= y0:
            return
        ih, iw = img.shape
        l, t, rr, bb = ins
        ix, xok, xm = axis(x0, x1 - x0, iw, l, rr)
        iy, yok, ym = axis(y0, y1 - y0, ih, t, bb)
        src = img[iy[:, None], ix[None, :]]
        drawn = yok[:, None] & xok[None, :]
        if hollow:
            drawn &= ~(ym[:, None] & xm[None, :])
        cx0, cy0, cx1, cy1 = max(x0, 0), max(y0, 0), min(x1, self.W), min(y1, self.H)
        if cx1 <= cx0 or cy1 <= cy0:
            return
        sub = src[cy0 - y0:cy1 - y0, cx0 - x0:cx1 - x0]
        m = drawn[cy0 - y0:cy1 - y0, cx0 - x0:cx1 - x0] & mask[cy0:cy1, cx0:cx1]
        d = self.px[cy0:cy1, cx0:cx1]
        new = sub & 0xFFFFFF if copy else over(sub, d)
        self.px[cy0:cy1, cx0:cx1] = np.where(m, new, d)

    def fill(self, c, mask):
        self.px = np.where(mask, c, self.px)


def model(th, wins, btns, W, H):
    s = Screen(W, H, th.col['desktop'])
    L, T, R, Bm = th.frame
    sh = any(th.sext) and th.pic('shadow-active') is not None
    geo = []
    for (fx, fy, ix, iy, iw, ihh, act) in wins:
        f = (fx, fy, ix + iw + R, iy + ihh + Bm)
        inside = (ix, iy, ix + iw, iy + ihh)
        fw, fh = f[2] - f[0], f[3] - f[1]
        m = min(fw, fh) // 2
        rt, rb = min(th.corners[0], m), min(th.corners[1], m)
        opq = s.rect(*f)
        for (cx, cy, r) in ((f[0], f[1], rt), (f[2] - rt, f[1], rt), (f[0], f[3] - rb, rb), (f[2] - rb, f[3] - rb, rb)):
            if r:
                opq &= ~s.rect(cx, cy, cx + r, cy + r)
        shr = (f[0] - th.sext[0], f[1] - th.sext[1], f[2] + th.sext[2], f[3] + th.sext[3]) if sh else f
        geo.append((f, inside, opq, shr, act))
    # the opaque parts, back to front
    for (f, inside, opq, shr, act) in geo:
        border = opq & ~s.rect(*inside)
        fp = th.pic('frame-active' if act else 'frame-inactive')
        if fp is not None:
            s.nine(fp, th.inset.get('frame-active', (0, 0, 0, 0)), f, border, copy=True)
        else:
            s.fill(th.col['title-active' if act else 'title-inactive'], border)
        bar = s.rect(f[0], f[1], f[2], f[1] + th.title) & opq
        for g, x in th.gad.items():
            gp = th.pic('gad-%s-n' % g)
            if gp is None:
                continue
            gx = f[2] - (x - 128) if x >= 128 else f[0] + x
            gy = f[1] + th.gady
            s.nine(gp, (0, 0, 0, 0), (gx, gy, gx + gp.shape[1], gy + gp.shape[0]), bar)
        ins_m = s.rect(*inside)
        s.fill(th.col['window'], ins_m)
        for (bx, by, bw, bh, hot, down, foc) in btns:
            if not (inside[0] <= bx < inside[2] and inside[1] <= by < inside[3]):
                continue
            part = 'button-pressed' if down and hot else 'button-hover' if hot else 'button-normal'
            o = th.outset.get(part, 0)
            s.nine(th.pic(part), th.inset.get(part, (0, 0, 0, 0)), (bx - o, by - o, bx + bw + o, by + bh + o), ins_m)
            if foc:
                o = th.outset.get('focus', 0)
                s.nine(th.pic('focus'), th.inset.get('focus', (0, 0, 0, 0)),
                       (bx - o, by - o, bx + bw + o, by + bh + o), ins_m, hollow=True)
    # the overlay band, back to front
    for k, (f, inside, opq, shr, act) in enumerate(geo):
        band = s.rect(*shr) & ~opq
        for g in geo[k + 1:]:
            band &= ~g[2]
        if sh:
            s.nine(th.pic('shadow-active' if act else 'shadow-inactive'), th.inset.get('shadow-active', (0, 0, 0, 0)),
                   shr, band)
        fp = th.pic('frame-active' if act else 'frame-inactive')
        fb = band & s.rect(*f)
        if fp is not None:
            s.nine(fp, th.inset.get('frame-active', (0, 0, 0, 0)), f, fb)
        else:
            s.fill(th.col['title-active' if act else 'title-inactive'], fb)
    return s.px


def load_dump(path, W, H, bpp):
    """the card's pixels: RGB for 4, 2 and 2p (16 bits widened by v * 255 // max), the palette index for 1"""
    bpp = str(bpp)
    nb = 2 if bpp in ('2', '2p') else int(bpp)
    raw = np.frombuffer(open(path, 'rb').read(), np.uint8)
    if raw.size != W * H * nb:
        return None
    if bpp == '4':
        a = raw.reshape(H, W, 4).astype(np.int64)
        return a[..., 1] << 16 | a[..., 2] << 8 | a[..., 3]
    if bpp == '1':
        return raw.reshape(H, W).astype(np.int64)
    a = raw.reshape(H, W, 2).astype(np.int64)
    v = a[..., 0] << 8 | a[..., 1] if bpp == '2' else a[..., 1] << 8 | a[..., 0]
    return ((v >> 11) * 255 // 31) << 16 | ((v >> 5 & 63) * 255 // 63) << 8 | (v & 31) * 255 // 31


# the 8-bit fallback, from docs/d70-zenith.md 4.3 and the knowledge note's rule: 0-15 the pens, 16-231 the cube
# (each gun 0, 51 .. 255), 232-255 greys 8, 18 .. 238; a grey uses the ramp of those greys and the cube's own six
BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]], np.int64)
GREY_LV = sorted(set([8 + 10 * i for i in range(24)] + [0, 51, 102, 153, 204, 255]))


def grey_ix(v):
    return 16 + v // 51 * 43 if v % 51 == 0 else 232 + (v - 8) // 10


class Pens(list):
    """the 16 pens, and the theme's ramps for the 8-bit palette (tools/pal8.py)"""
    ent, lim = [], 24


def pal8(pens):
    if getattr(pens, 'ent', None):
        return np.array(pal8m.palette(pens, pens.ent), np.int64)
    p = list(pens[:16])
    p += [(i // 36 * 51) << 16 | (i // 6 % 6 * 51) << 8 | (i % 6 * 51) for i in range(216)]
    p += [(8 + 10 * i) * 0x010101 for i in range(24)]
    return np.array(p, np.int64)


def dither8(rgb, pens):
    """each pixel's index: the lowest pen of exactly its colour, else the 4 x 4 ordered dither (threshold t: the
    upper level when (v - lo) * 32 > (2t + 1) * (hi - lo)); with a theme's ramps, tools/pal8.py's rule"""
    if getattr(pens, 'ent', None):
        return pal8m.dither(rgb, pens, pens.ent, pens.lim)
    H, W = rgb.shape
    t = BAYER[np.arange(H)[:, None] & 3, np.arange(W)[None, :] & 3]
    r, g, b = rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255

    def step(v, lo, hi):
        return (v - lo) * 32 > (2 * t + 1) * (hi - lo)
    lv = [((v // 51) + step(v, v // 51 * 51, v // 51 * 51 + 51)) for v in (r, g, b)]
    out = 16 + lv[0] * 36 + lv[1] * 6 + lv[2]
    gl = np.array(GREY_LV, np.int64)
    k = np.clip(np.searchsorted(gl, r, side='right') - 1, 0, len(gl) - 2)
    lo, hi = gl[k], gl[k + 1]
    gix = np.array([grey_ix(v) for v in GREY_LV], np.int64)
    gi = np.where(r >= hi, gix[k + 1], np.where(step(r, lo, hi), gix[k + 1], gix[k]))
    out = np.where((r == g) & (g == b), gi, out)
    for i in range(15, -1, -1):
        out = np.where(rgb == pens[i], i, out)
    return out


def to_card(want, bpp, pens=None):
    """the model's RGB as load_dump gives the card's pixels back"""
    bpp = str(bpp)
    if bpp in ('2', '2p'):
        return ((want >> 19 & 31) * 255 // 31) << 16 | ((want >> 10 & 63) * 255 // 63) << 8 | (want >> 3 & 31) * 255 // 31
    if bpp == '1':
        return dither8(want, pens)
    return want


def save_png(px, out):
    a = np.stack([px >> 16 & 255, px >> 8 & 255, px & 255], axis=2).astype(np.uint8)
    Image.fromarray(a, 'RGB').save(out)


def check(argv):
    out = None
    if '--png' in argv:
        k = argv.index('--png')
        out = argv[k + 1]
        argv = argv[:k] + argv[k + 2:]
    serial, name, dump, themes, W, H, bpp = argv[:7]
    W, H = int(W), int(H)
    lines = open(serial, errors='replace').read().split('\n')
    end = next((i for i, ln in enumerate(lines) if ('ztgallery: dump %s ' % name) in ln), None)
    if end is None:
        print('FAIL ztgallery did not dump %s' % name)
        return 1
    start = max((i for i, ln in enumerate(lines[:end]) if 'ztgallery: dump ' in ln), default=-1) + 1
    wins, btns, ptr, theme = [], [], None, None
    for ln in lines[start:end]:
        m = re.search(r'ztgallery: win "[^"]*" frame (-?\d+) (-?\d+) inside (-?\d+) (-?\d+) (\d+) (\d+) active (\d)', ln)
        if m:
            wins.append(tuple(int(v) for v in m.groups()))
        m = re.search(r'ztgallery: btn (-?\d+) (-?\d+) (\d+) (\d+) hot (\d) down (\d) focus (\d)', ln)
        if m:
            btns.append(tuple(int(v) for v in m.groups()))
        m = re.search(r'ztgallery: pointer (-?\d+) (-?\d+) theme (\w+)', ln)
        if m:
            ptr, theme = (int(m.group(1)), int(m.group(2))), m.group(3)
    if not wins or not theme:
        print('FAIL no scene described before the dump %s' % name)
        return 1
    got = load_dump(dump, W, H, bpp)
    if got is None:
        print('FAIL the dump %s has the wrong size' % dump)
        return 1
    th = Theme(os.path.join(themes, theme))
    shown = pal8(th.pens())[got] if bpp == '1' else got
    if out:
        save_png(shown, out)
    want = to_card(model(th, wins, btns, W, H), bpp, th.pens())
    skip = np.zeros((H, W), bool)
    if ptr:
        skip[max(ptr[1] - 4, 0):ptr[1] + 36, max(ptr[0] - 4, 0):ptr[0] + 36] = True
    bad = (got != want) & ~skip
    n = int(bad.sum())
    if n:
        ys, xs = np.nonzero(bad)
        print('FAIL %s: %d of %d pixels differ from the model (the first at %d,%d: %06X, the model %06X)' %
              (theme, n, W * H, xs[0], ys[0], got[ys[0], xs[0]], want[ys[0], xs[0]]))
        if out:
            save_png(np.where(bad, 0xFF00FF, shown), out.replace('.png', '-diff.png'))
        return 1
    print('PASS %s: every pixel of the %dx%d card is the model\'s (%d windows, %s; the pointer\'s 40 x 40 left out)' %
          (theme, W, H, len(wins), ', '.join('button %s' % ('pressed' if b[5] and b[4] else 'hover' if b[4] else
                                                             'normal') + (' focused' if b[6] else '') for b in btns)))
    return 0


def main():
    a = sys.argv[1:]
    if a[:1] == ['check']:
        sys.exit(check(a[1:]))
    if a[:1] == ['png'] and len(a) in (6, 7):
        px = load_dump(a[1], int(a[2]), int(a[3]), a[4])
        if px is None:
            sys.exit(1)
        if a[4] == '1':
            px = pal8(Theme(a[6]).pens() if len(a) == 7 else [0] * 16)[px]
        save_png(px, a[5])
        sys.exit(0)
    sys.exit(__doc__)


if __name__ == '__main__':
    main()
