#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""A model of Zenith's session screen (DESIGN D70 stage 6, docs/d70-zenith.md 22) for tools/zsession-test.sh: the
wallpaper the session draws (the theme's gradient, each gun from the top's to the bottom's rounded, or its tile, or
the desktop colour), the windows it placed with their frames, gadgets, shadows and see-through corners (tools/ztmodel.py's
model, written from deep.h's formulas and the frozen rules), and the panel's frame (its colour and the 1-pixel border
line under it). Compared with the card's bytes pixel for pixel, except what the model does not draw: the windows'
insides and title text (the kit's and the server's text), the panel's text and buttons, open menus and the pointer.

  zsmodel.py check SERIAL DUMPNAME DUMP THEMES W H BPP [--png OUT]     (BPP as tools/ztmodel.py's: 4, 2, 2p, 1)"""
import os
import re
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ztmodel as zm  # noqa: E402


def wallpaper(th, W, H):
    """the session's wallpaper (display/zenith/desk.c's rule, D70 stages 6 and 8): a gradient of 2-4 colours evenly
    from the top row to the bottom one (row y between stops p0 and p1: each gun (a (p1 - y) + b (y - p0) + d // 2) // d,
    d = p1 - p0, the stops at s (H - 1) // (n - 1)), or the tile repeated over black, or the desktop colour; then the
    theme's art (wallpaper-art, premultiplied) over its bottom rows, repeated across from x 0"""
    kind, stops, tile, art = None, [], None, None
    for ln in open(os.path.join(th.dir, 'theme')):
        w = ln.split()
        if len(w) >= 3 and w[0] == 'wallpaper':
            if w[1] == 'gradient' and 4 <= len(w) <= 6:
                kind, stops = 'g', [zm.hexc(v) for v in w[2:]]
            elif w[1] == 'tile':
                kind, tile = 't', w[2]
        elif len(w) >= 2 and w[0] == 'wallpaper-art':
            art = w[1]
    if kind == 'g':
        n = len(stops)
        c = np.zeros(H, np.int64)
        for y in range(H):
            sg = 0
            while sg + 1 < n - 1 and y > (sg + 1) * (H - 1) // (n - 1):
                sg += 1
            p0, p1 = sg * (H - 1) // (n - 1), (sg + 1) * (H - 1) // (n - 1)
            d = max(p1 - p0, 1)
            if p1 == p0:
                c[y] = stops[sg]
                continue
            v = 0
            for k in (0, 8, 16):
                ca, cb = stops[sg] >> k & 255, stops[sg + 1] >> k & 255
                v |= ((ca * (p1 - y) + cb * (y - p0) + d // 2) // d) << k
            c[y] = v
        base = np.repeat(c[:, None], W, axis=1)
    elif kind == 't':
        pre = premul(os.path.join(th.dir, tile))
        th_, tw_ = pre.shape
        rep = np.tile(pre, ((H + th_ - 1) // th_, (W + tw_ - 1) // tw_))[:H, :W]
        base = zm.over(rep, np.zeros((H, W), np.int64))
    else:
        base = np.full((H, W), th.col['desktop'], np.int64)
    if art and os.path.exists(os.path.join(th.dir, art)):
        ap = premul(os.path.join(th.dir, art))
        ah, aw = ap.shape
        y0, cy = H - ah, 0
        if y0 < 0:
            cy, y0 = -y0, 0
        rep = np.tile(ap[cy:], (1, (W + aw - 1) // aw))[:, :W]
        base[y0:] = zm.over(rep, base[y0:])
    return base


def premul(path):
    im = np.asarray(Image.open(path).convert('RGBA')).astype(np.int64)
    al = im[..., 3]
    return al << 24 | zm.mul(im[..., 0], al) << 16 | zm.mul(im[..., 1], al) << 8 | zm.mul(im[..., 2], al)


def model(th, wins, W, H):
    """ztmodel's frames and shadows over the wallpaper (its desktop colour replaced by the picture)"""
    base = wallpaper(th, W, H)
    # (ztmodel's model with the wallpaper under it: the overlay band is blended over the screen's pixels at the push)
    s = zm.Screen(W, H, 0)
    s.px = base.copy()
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
    return s.px, geo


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
    wins, ptr, theme, menus = [], None, None, []
    for ln in lines[start:end]:
        m = re.search(r'ztgallery: win "[^"]*" frame (-?\d+) (-?\d+) inside (-?\d+) (-?\d+) (\d+) (\d+) active (\d)', ln)
        if m:
            wins.append(tuple(int(v) for v in m.groups()))
        m = re.search(r'ztgallery: pointer (-?\d+) (-?\d+) theme (\w+)', ln)
        if m:
            ptr, theme = (int(m.group(1)), int(m.group(2))), m.group(3)
    # the menus opened since the last dump ("zenith: menu M at X Y W H", a sub-menu's too): skipped whole
    for ln in lines[start:end]:
        m = re.search(r'zenith: menu (\S+) at (-?\d+) (-?\d+) (\d+) (\d+)', ln)
        if m:
            menus.append(tuple(int(v) for v in m.groups()[1:]))
    if not wins or not theme:
        print('FAIL no scene described before the dump %s' % name)
        return 1
    got = zm.load_dump(dump, W, H, bpp)
    if got is None:
        print('FAIL the dump %s has the wrong size' % dump)
        return 1
    th = zm.Theme(os.path.join(themes, theme))
    shown = zm.pal8(th.pens())[got] if bpp == '1' else got
    if out:
        zm.save_png(shown, out)
    want, geo = model(th, wins, W, H)
    # the panel's height as the session said it last before the dump (D108 step 3, D112: from the font and the
    # settings); an older session's log: 8 units
    ph, py = 32, 0
    for ln in lines[:end]:
        m = re.search(r'zenith: panel (\d+) high at (\d+)', ln)
        if m:
            ph, py = int(m.group(1)), int(m.group(2))
    skip = np.zeros((H, W), bool)
    if ptr:
        skip[max(ptr[1] - 4, 0):ptr[1] + 36, max(ptr[0] - 4, 0):ptr[0] + 36] = True
    for (f, inside, opq, shr, act) in geo:
        skip[inside[1]:inside[3], inside[0]:inside[2]] = True
        # the title's text: between the gadgets, the title bar's height
        tb = np.zeros((H, W), bool)
        tb[max(f[1] + 1, 0):max(f[1] + th.title - 1, 0), max(f[0] + 8, 0):max(f[2] - 80, 0)] = True
        skip |= tb
    for (x, y, w, h) in menus:
        skip[max(y, 0):y + h, max(x, 0):x + w] = True
    # the panel: its own model is its colour and the border line; its text and buttons are skipped (what is checked:
    # the line, the left margin, the right margin)
    o = 1 if py else 0                  # (D112 step 6: at the bottom, its line on top)
    want[py + o:py + o + ph - 1, :] = th.col['panel']
    want[py if py else ph - 1, :] = th.col['border']
    pskip = np.zeros((H, W), bool)
    pskip[py + o:py + o + ph - 1, 8:W - 8] = True
    skip |= pskip
    want = zm.to_card(want, bpp, th.pens())
    bad = (got != want) & ~skip
    n = int(bad.sum())
    checked = int((~skip).sum())
    if n:
        ys, xs = np.nonzero(bad)
        print('FAIL %s: %d of %d checked pixels differ from the model (the first at %d,%d: %06X, the model %06X)' %
              (theme, n, checked, xs[0], ys[0], got[ys[0], xs[0]], want[ys[0], xs[0]]))
        if out:
            zm.save_png(np.where(bad, 0xFF00FF, shown), out.replace('.png', '-diff.png'))
        return 1
    print('PASS %s: %d pixels (the wallpaper, %d windows\' frames and shadows, the panel\'s line) are the model\'s' %
          (theme, checked, len(wins)))
    return 0


def main():
    a = sys.argv[1:]
    if a[:1] == ['check']:
        sys.exit(check(a[1:]))
    sys.exit(__doc__)


if __name__ == '__main__':
    main()
