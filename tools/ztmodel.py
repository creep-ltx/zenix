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
        serial log SERIAL) against the card's bytes in DUMP (BPP 4: A8R8G8B8), the pointer's picture left out
  ztmodel.py png DUMP W H BPP OUT.png           the dump as a true-size picture"""
import os
import re
import sys

import numpy as np
from PIL import Image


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
            if w[1].startswith('#') and w[0] not in ('classic',):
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
        self.pics = {}

    def pic(self, name):
        if name not in self.pics:
            p = os.path.join(self.dir, name + '.png')
            if not os.path.exists(p):
                self.pics[name] = None
            else:
                a = np.asarray(Image.open(p).convert('RGBA')).astype(np.int64)
                al = a[..., 3]
                self.pics[name] = al << 24 | mul(a[..., 0], al) << 16 | mul(a[..., 1], al) << 8 | mul(a[..., 2], al)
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
    raw = np.frombuffer(open(path, 'rb').read(), np.uint8)
    if raw.size != W * H * bpp:
        return None
    if bpp == 4:
        a = raw.reshape(H, W, 4).astype(np.int64)
        return a[..., 1] << 16 | a[..., 2] << 8 | a[..., 3]
    a = raw.reshape(H, W, 2).astype(np.int64)
    v = a[..., 0] << 8 | a[..., 1]
    return ((v >> 11) * 255 // 31) << 16 | ((v >> 5 & 63) * 255 // 63) << 8 | (v & 31) * 255 // 31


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
    W, H, bpp = int(W), int(H), int(bpp)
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
    if out:
        save_png(got, out)
    th = Theme(os.path.join(themes, theme))
    want = model(th, wins, btns, W, H)
    if bpp == 2:
        want = ((want >> 19 & 31) * 255 // 31) << 16 | ((want >> 10 & 63) * 255 // 63) << 8 | (want >> 3 & 31) * 255 // 31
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
            save_png(np.where(bad, 0xFF00FF, got), out.replace('.png', '-diff.png'))
        return 1
    print('PASS %s: every pixel of the %dx%d card is the model\'s (%d windows, %s; the pointer\'s 40 x 40 left out)' %
          (theme, W, H, len(wins), ', '.join('button %s' % ('pressed' if b[5] and b[4] else 'hover' if b[4] else
                                                             'normal') + (' focused' if b[6] else '') for b in btns)))
    return 0


def main():
    a = sys.argv[1:]
    if a[:1] == ['check']:
        sys.exit(check(a[1:]))
    if a[:1] == ['png'] and len(a) == 6:
        px = load_dump(a[1], int(a[2]), int(a[3]), int(a[4]))
        if px is None:
            sys.exit(1)
        save_png(px, a[5])
        sys.exit(0)
    sys.exit(__doc__)


if __name__ == '__main__':
    main()
