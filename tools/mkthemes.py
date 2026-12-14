#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Zenith's three themes (DESIGN D70 7.2, 9.3; docs/d70-zenith.md 21): every picture drawn here from shapes and
numbers, so all of it is ours and can be drawn again. Daylight (clean and light), Heritage (an Amiga flavour of our
own: blue, grey, orange, bevels, square frames), Undercity (dark and gritty, hard edges).

usage: tools/mkthemes.py [OUTDIR]       (default display/zt/themes; the result is committed with this script)

Each theme is a folder (/usr/share/themes/NAME/): `theme` (settings lines, docs/d70-zenith.md 21.3), NAME.png for
each part and 2x/NAME.png at twice the size (stored straight RGBA; the kit's loader premultiplies), pointer.png (and
2x/pointer.png), wallpaper.png when the theme's wallpaper is a tile. Paths stay within a package's 55 bytes. Shapes are drawn 4 times larger and reduced (box filter) for smooth edges; noise comes
from a fixed seed, so a run gives the same files."""
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

SS = 4                                  # supersampling for smooth edges


def rgb(h):
    h = h.lstrip('#')
    return tuple(int(h[i:i + 2], 16) / 255 for i in (0, 2, 4))


class Pic:
    """premultiplied RGBA in floats 0..1"""

    def __init__(self, w, h):
        self.w, self.h = w, h
        self.a = np.zeros((h, w, 4), np.float32)

    def over(self, layer):
        self.a = layer + self.a * (1 - layer[..., 3:4])

    def paint(self, mask, colour, alpha=1.0):
        """colour (#RRGGBB) through mask (h x w floats 0..1)"""
        r, g, b = rgb(colour) if isinstance(colour, str) else colour
        m = (np.clip(mask, 0, 1) * alpha)[..., None]      # (masks added together may pass 1 where they meet)
        layer = np.concatenate([m * r, m * g, m * b, m], axis=2).astype(np.float32)
        self.over(layer)

    def save(self, path):
        a = self.a[..., 3:4]
        c = np.where(a > 0, self.a[..., :3] / np.maximum(a, 1e-6), 0)
        out = np.concatenate([c, a], axis=2)
        Image.fromarray(np.clip(out * 255 + 0.5, 0, 255).astype(np.uint8), 'RGBA').save(path, optimize=True)


def shape(w, h, draw):
    """a smooth mask: draw(ImageDraw, k) on a picture k = SS times larger, then reduced"""
    im = Image.new('L', (w * SS, h * SS), 0)
    draw(ImageDraw.Draw(im), SS)
    return np.asarray(im.reduce(SS), np.float32) / 255


def rr(w, h, x0, y0, x1, y1, r):
    """a rounded rectangle [x0, x1) x [y0, y1), radius r (0 square)"""
    def d(dr, k):
        box = [x0 * k, y0 * k, x1 * k - 1, y1 * k - 1]
        if r > 0:
            dr.rounded_rectangle(box, radius=r * k, fill=255)
        else:
            dr.rectangle(box, fill=255)
    return shape(w, h, d)


def ring(w, h, x0, y0, x1, y1, r, t=1):
    """the edge of width t of a rounded rectangle"""
    inner = rr(w, h, x0 + t, y0 + t, x1 - t, y1 - t, max(r - t, 0)) if x1 - x0 > 2 * t and y1 - y0 > 2 * t else 0
    return np.clip(rr(w, h, x0, y0, x1, y1, r) - inner, 0, 1)


def rect(w, h, x0, y0, x1, y1):
    m = np.zeros((h, w), np.float32)
    m[max(y0, 0):max(y1, 0), max(x0, 0):max(x1, 0)] = 1
    return m


def lines(w, h, pts_list, width):
    def d(dr, k):
        for pts in pts_list:
            dr.line([(x * k, y * k) for x, y in pts], fill=255, width=max(1, round(width * k)), joint='curve')
            for x, y in (pts[0], pts[-1]):     # round ends
                rad = width * k / 2
                dr.ellipse([x * k - rad, y * k - rad, x * k + rad, y * k + rad], fill=255)
    return shape(w, h, d)


def disc(w, h, cx, cy, rad):
    return shape(w, h, lambda dr, k: dr.ellipse([(cx - rad) * k, (cy - rad) * k, (cx + rad) * k - 1,
                                                  (cy + rad) * k - 1], fill=255))


def poly(w, h, pts):
    return shape(w, h, lambda dr, k: dr.polygon([(x * k, y * k) for x, y in pts], fill=255))


def blur(m, sigma):
    if sigma <= 0:
        return m
    rad = int(sigma * 3 + 1)
    x = np.arange(-rad, rad + 1)
    g = np.exp(-x * x / (2 * sigma * sigma))
    g /= g.sum()
    m = np.apply_along_axis(lambda v: np.convolve(v, g, 'same'), 0, m)
    return np.apply_along_axis(lambda v: np.convolve(v, g, 'same'), 1, m)


def vgrad(w, h, top, bot, y0=0, y1=None):
    """a vertical gradient as colour planes (h x w x 3)"""
    y1 = h if y1 is None else y1
    t = np.clip((np.arange(h) - y0) / max(y1 - y0 - 1, 1), 0, 1)[:, None, None]
    a, b = np.array(rgb(top)), np.array(rgb(bot))
    return np.broadcast_to(a * (1 - t) + b * t, (h, w, 3))


def paint_grad(p, mask, planes, alpha=1.0):
    m = (np.clip(mask, 0, 1) * alpha)[..., None]
    p.over(np.concatenate([planes * m, m], axis=2).astype(np.float32))


def noise(w, h, seed, amp):
    return (np.random.default_rng(seed).random((h, w)).astype(np.float32) - 0.5) * 2 * amp


class Theme:
    def __init__(self, name, s):
        self.name, self.s = name, s             # s: 1 or 2 (the 2x pictures)
        self.parts = {}                          # name -> (Pic, insets, outset)

    def part(self, name, pic, ins=(0, 0, 0, 0), outset=0):
        self.parts[name] = (pic, ins, outset)


# ---------------------------------------------------------------------------------------------------------- Daylight
D = dict(desktop='#5B7A99', window='#F4F5F7', field='#FFFFFF', text='#1E2329', dim='#6B7480', accent='#2F6FDB',
         accent_text='#FFFFFF', select='#D6E4FB', border='#C9CED6', title_a='#E9ECF0', title_i='#F4F5F7',
         ttext_a='#1E2329', ttext_i='#8A929C', ok='#2E9E5B', warn='#D99A1E', danger='#D2453C')


def daylight(s):
    t = Theme('daylight', s)
    S = lambda v: v * s                         # noqa: E731
    # the frame: a rounded rectangle, the title bar flat, a hairline under it, a 1-pixel edge, a light top line
    for act in (1, 0):
        w, h = S(17), S(39)
        p = Pic(w, h)
        body = rr(w, h, 0, 0, w, h, S(6))
        p.paint(body * rect(w, h, 0, 0, w, S(29)), D['title_a'] if act else D['title_i'])
        p.paint(body * rect(w, h, 0, S(29), w, S(30)), '#D5DAE0' if act else '#E1E4E8')
        p.paint(body * rect(w, h, 0, S(30), w, h), D['window'])
        p.paint(ring(w, h, 0, 0, w, h, S(6), s), '#B9C0C9' if act else '#CDD2D9')
        p.paint(rr(w, h, s, s, w - s, h, S(5)) * rect(w, h, S(3), s, w - S(3), S(2)), '#FFFFFF', 0.8)
        t.part('frame-active' if act else 'frame-inactive', p, (S(8), S(30), S(8), S(8)))
    # the shadow: the frame's shape blurred, a little down (sext 18 14 18 24)
    for act in (1, 0):
        F, el, et, er, eb = S(49), S(18), S(14), S(18), S(24)
        w, h = el + F + er, et + F + eb
        p = Pic(w, h)
        m = rr(w, h, el, et + S(4 if act else 2), el + F, et + F + S(4 if act else 2), S(6))
        p.paint(blur(m, S(7.5) if act else S(5)), '#0B1626', 0.46 if act else 0.24)
        t.part('shadow-active' if act else 'shadow-inactive', p, (el + S(24), et + S(24), er + S(24), eb + S(24)))
    # the gadgets: a glyph on nothing, a round patch under the pointer, darker pressed; close turns red
    glyphs = {'close': [[(6.5, 6.5), (13.5, 13.5)], [(13.5, 6.5), (6.5, 13.5)]],
              'min': [[(6.5, 10.5), (13.5, 10.5)]],
              'zoom': None}
    for g, gl in glyphs.items():
        for st, bg, fg in (('n', None, '#59616C'), ('h', '#DADFE6', '#2A3038'), ('p', '#C5CCD5', '#1E2329')):
            w = h = S(20)
            p = Pic(w, h)
            if g == 'close' and st != 'n':
                bg, fg = ('#D2453C' if st == 'h' else '#B3372F'), '#FFFFFF'
            if bg:
                p.paint(disc(w, h, w / 2, h / 2, S(10)), bg)
            if gl:
                p.paint(lines(w, h, [[(x * s, y * s) for x, y in l] for l in gl], 1.5 * s), fg)
            else:
                p.paint(ring(w, h, S(6), S(6), S(14), S(14), S(2), s), fg)
            t.part('gad-%s-%s' % (g, st), p)
    # controls
    def control(name, top, bot, edge, edge_b=None, r=6, h=24, shade=True):
        w, H = S(2 * r + 1), S(h)
        p = Pic(w, H)
        body = rr(w, H, 0, 0, w, H, S(r))
        paint_grad(p, body, vgrad(w, H, top, bot))
        e = ring(w, H, 0, 0, w, H, S(r), s)
        p.paint(e, edge)
        if edge_b:
            p.paint(e * rect(w, H, 0, H - S(r), w, H) * np.linspace(0, 1, H)[:, None] ** 2, edge_b)
        if shade:
            p.paint(rr(w, H, s, s, w - s, H, S(r - 1)) * rect(w, H, S(2), s, w - S(2), S(2)), '#FFFFFF', 0.7)
        t.part(name, p, (S(r), S(r), S(r), S(r)))
    control('button-normal', '#FFFFFF', '#F8F9FB', '#C3C9D1', '#A9B1BC')
    control('button-hover', '#FFFFFF', '#F1F4F8', '#A7B0BC', '#8F99A6')
    control('button-pressed', '#E4E8EE', '#E9EDF2', '#A3ACB8', None, shade=False)
    control('button-disabled', '#F6F7F9', '#F6F7F9', '#DDE1E6', None, shade=False)
    control('default', '#3A78E2', '#2C68D2', '#2860C2', '#1F50A8', shade=False)
    control('default-hover', '#4885EA', '#3572DA', '#2C66CA', '#2156B2', shade=False)
    control('default-pressed', '#2A5FBE', '#2D63C4', '#214F9F', None, shade=False)
    control('field', '#FFFFFF', '#FFFFFF', '#C3C9D1', None, shade=False)
    control('field-disabled', '#F7F8FA', '#F7F8FA', '#DDE1E6', None, shade=False)
    control('list', '#FFFFFF', '#FFFFFF', '#C9CED6', None, shade=False)
    control('group', '#FBFBFC', '#FBFBFC', '#DCE0E5', None, shade=False)
    control('menu', '#FFFFFF', '#FFFFFF', '#C3C9D1', None, shade=False)
    # the focused field: its body and a soft accent ring 3 pixels round it (outset 3)
    o, r, H, w = S(3), S(6), S(24), S(13)
    W2, H2 = w + 2 * o, H + 2 * o
    p = Pic(W2, H2)
    p.paint(rr(W2, H2, 0, 0, W2, H2, r + o) - rr(W2, H2, o, o, W2 - o, H2 - o, r), D['accent'], 0.28)
    p.paint(rr(W2, H2, o, o, W2 - o, H2 - o, r), '#FFFFFF')
    p.paint(ring(W2, H2, o, o, W2 - o, H2 - o, r, s), D['accent'])
    t.part('field-focus', p, (r + o, r + o, r + o, r + o), 3)
    # the focus ring of other controls (hollow, outset 3)
    w = h = S(2 * 9 + 1)
    p = Pic(w, h)
    p.paint(ring(w, h, 0, 0, w, h, S(9), S(2)), D['accent'], 0.55)
    t.part('focus', p, (S(9),) * 4, 3)
    # check boxes and radio buttons, 16 x 16
    for kind in ('check', 'radio'):
        for on in (0, 1):
            for hov in (0, 1):
                w = h = S(16)
                p = Pic(w, h)
                body = rr(w, h, 0, 0, w, h, S(4)) if kind == 'check' else disc(w, h, w / 2, h / 2, S(8))
                if on:
                    p.paint(body, '#4685EC' if hov else D['accent'])
                    if kind == 'check':
                        p.paint(lines(w, h, [[(4 * s, 8.2 * s), (6.8 * s, 11 * s), (12 * s, 5.2 * s)]], 2 * s),
                                '#FFFFFF')
                    else:
                        p.paint(disc(w, h, w / 2, h / 2, S(3)), '#FFFFFF')
                else:
                    p.paint(body, '#FFFFFF')
                    edge = ring(w, h, 0, 0, w, h, S(4), s) if kind == 'check' else \
                        np.clip(body - disc(w, h, w / 2, h / 2, S(7)), 0, 1)
                    p.paint(edge, '#7F8A97' if hov else '#A9B2BD')
                t.part('%s-%s%s' % (kind, 'on' if on else 'off', '-hover' if hov else ''), p)
    # the scroll bar (vertical, 12 wide): a light track, a pill-shaped thumb
    for name, col, a in (('scroll-track', '#E9ECF0', 1.0), ('scroll-thumb', '#BDC4CD', 1.0),
                         ('scroll-thumb-hover', '#9EA7B3', 1.0)):
        w, h = S(12), S(13)
        p = Pic(w, h)
        p.paint(rr(w, h, S(2), 0, w - S(2), h, S(4)), col, a)
        t.part(name, p, (0, S(6), 0, S(6)))
    # the slider: a thin track, the filled part in the accent, a round knob with a soft shadow
    for name, col in (('slider-track', '#D3D8DF'), ('slider-fill', D['accent']), ('progress-track', '#E1E5EA'),
                      ('progress-fill', D['accent'])):
        h = S(4) if name.startswith('slider') else S(8)
        w = h + s
        p = Pic(w, h)
        p.paint(rr(w, h, 0, 0, w, h, h // 2), col)
        t.part(name, p, (h // 2, 0, h // 2, 0))
    for hov in (0, 1):
        w = h = S(20)
        p = Pic(w, h)
        p.paint(blur(disc(w, h, w / 2, h / 2 + s, S(8)), s), '#0E1B2C', 0.25)
        p.paint(disc(w, h, w / 2, h / 2, S(8)), '#FFFFFF')
        p.paint(np.clip(disc(w, h, w / 2, h / 2, S(8)) - disc(w, h, w / 2, h / 2, S(7)), 0, 1),
                D['accent'] if hov else '#B3BBC5')
        t.part('slider-knob-hover' if hov else 'slider-knob', p)
    # tabs: a segmented strip; the chosen tab a white raised pill
    w, h = S(15), S(28)
    p = Pic(w, h)
    p.paint(rr(w, h, 0, 0, w, h, S(7)), '#E3E7EC')
    t.part('tab-bar', p, (S(7),) * 4)
    for name, col, sh in (('tab-active', '#FFFFFF', True), ('tab-hover', '#D6DCE3', False)):
        w, h = S(13), S(24)
        p = Pic(w, h)
        if sh:
            p.paint(blur(rr(w, h, 0, s, w, h, S(6)), s * 0.8), '#0E1B2C', 0.18)
        p.paint(rr(w, h, 0, 0, w, h - (s if sh else 0), S(6)), col)
        t.part(name, p, (S(6),) * 4)
    # rows of lists and menus
    for name, col in (('row-select', D['select']), ('row-hover', '#EEF1F5'), ('menu-select', D['accent'])):
        w = h = S(9)
        p = Pic(w, h)
        p.paint(rr(w, h, 0, 0, w, h, S(4)), col)
        t.part(name, p, (S(4),) * 4)
    w = h = S(9)
    p = Pic(w, h)
    p.paint(rr(w, h, 0, 0, w, h, S(4)), '#2B3036', 0.95)
    t.part('tooltip', p, (S(4),) * 4)
    return t


# ---------------------------------------------------------------------------------------------------------- Heritage
H = dict(desktop='#4A6FA5', window='#B4B8C0', field='#C8CCD2', text='#000000', dim='#4A4E56', accent='#E8892A',
         accent_text='#000000', select='#4A6FA5', select_text='#FFFFFF', light='#FFFFFF', dark='#000000',
         title_a='#4A6FA5', stripe='#3B5A88', title_i='#B4B8C0')


def bevel(p, x0, y0, x1, y1, s, up=True, light=H['light'], dark=H['dark']):
    """a 1-pixel (s) bevel round [x0, x1) x [y0, y1): light top and left, dark bottom and right (sunken: swapped)"""
    w, h = p.w, p.h
    tl, br = (light, dark) if up else (dark, light)
    p.paint(rect(w, h, x0, y1 - s, x1, y1) + rect(w, h, x1 - s, y0, x1, y1 - s), br)
    p.paint(rect(w, h, x0, y0, x1 - s, y0 + s) + rect(w, h, x0, y0 + s, x0 + s, y1 - s), tl)


def heritage(s):
    t = Theme('heritage', s)
    S = lambda v: v * s                         # noqa: E731
    # the frame: square, raised, a striped title bar (active), the inside's edge sunken
    for act in (1, 0):
        w, h = S(9), S(29)
        p = Pic(w, h)
        p.paint(rect(w, h, 0, 0, w, h), H['window'])
        if act:
            for y in range(S(2), S(22)):
                p.paint(rect(w, h, S(2), y, w - S(2), y + 1), H['stripe'] if (y // s) % 2 else H['title_a'])
        bevel(p, 0, 0, w, h, s)
        bevel(p, S(2), S(2), w - S(2), S(22), s, up=False)
        bevel(p, S(3), S(23), w - S(3), h - S(3), s, up=False)
        t.part('frame-active' if act else 'frame-inactive', p, (S(4), S(24), S(4), S(4)))
    # gadgets: bevelled square boxes with a black glyph
    for g in ('close', 'min', 'zoom'):
        for st in ('n', 'h', 'p'):
            w = h = S(18)
            p = Pic(w, h)
            p.paint(rect(w, h, 0, 0, w, h), {'n': H['window'], 'h': '#C9CDD4', 'p': '#9CA1AA'}[st])
            bevel(p, 0, 0, w, h, s, up=st != 'p')
            if g == 'close':
                p.paint(rect(w, h, S(6), S(6), S(12), S(12)), H['dark'])
                p.paint(rect(w, h, S(7), S(7), S(11), S(11)), H['accent'] if st != 'n' else H['light'])
            elif g == 'min':
                p.paint(rect(w, h, S(5), S(11), S(13), S(13)), H['dark'])
            else:
                p.paint(rect(w, h, S(4), S(4), S(14), S(14)) - rect(w, h, S(5), S(6), S(13), S(13)), H['dark'])
            t.part('gad-%s-%s' % (g, st), p)

    def box(name, face, up=True, edge=None, ins=2, size=5):
        w = h = S(size)
        p = Pic(w, h)
        p.paint(rect(w, h, 0, 0, w, h), face)
        bevel(p, 0, 0, w, h, s, up)
        if edge:
            p.paint(rect(w, h, s, s, w - s, h - s) - rect(w, h, S(2), S(2), w - S(2), h - S(2)), edge)
        t.part(name, p, (S(ins),) * 4)
    box('button-normal', H['window'])
    box('button-hover', '#C3C7CE')
    box('button-pressed', '#9EA3AC', up=False)
    box('button-disabled', '#ABAFB7')
    box('default', H['accent'])
    box('default-hover', '#F09A43')
    box('default-pressed', '#C9731C', up=False)
    box('field', H['field'], up=False)
    box('field-disabled', '#B9BDC4', up=False)
    box('field-focus', '#D6D9DE', up=False, edge=H['accent'], ins=3, size=7)
    box('list', H['field'], up=False)
    box('group', H['window'], up=False, ins=2)
    box('menu', H['window'])
    box('scroll-track', '#9DA2AB', up=False)
    box('scroll-thumb', H['window'])
    box('scroll-thumb-hover', '#C3C7CE')
    box('slider-track', '#9DA2AB', up=False)
    box('slider-fill', H['accent'], up=False)
    box('progress-track', '#9DA2AB', up=False)
    box('progress-fill', H['accent'])
    for name, face in (('slider-knob', H['window']), ('slider-knob-hover', '#C3C7CE')):
        w, h = S(12), S(20)
        p = Pic(w, h)
        p.paint(rect(w, h, 0, 0, w, h), face)
        bevel(p, 0, 0, w, h, s)
        p.paint(rect(w, h, S(5), S(5), S(7), S(15)), '#6E737C')
        t.part(name, p)
    w = h = S(5)
    p = Pic(w, h)
    p.paint(rect(w, h, 0, 0, w, h) - rect(w, h, s, s, w - s, h - s), H['accent'])
    t.part('focus', p, (S(2),) * 4, 2)
    for kind in ('check', 'radio'):
        for on in (0, 1):
            for hov in (0, 1):
                w = h = S(16)
                p = Pic(w, h)
                face = '#C9CDD4' if hov else H['window']
                if kind == 'check':
                    p.paint(rect(w, h, 0, 0, w, h), face)
                    bevel(p, 0, 0, w, h, s)
                    if on:
                        p.paint(lines(w, h, [[(3.5 * s, 8 * s), (6.5 * s, 11.5 * s), (12.5 * s, 4.5 * s)]],
                                      2.2 * s), H['dark'])
                else:
                    c = w / 2
                    p.paint(disc(w, h, c, c, S(8)), H['dark'])
                    p.paint(disc(w, h, c - 0.6 * s, c - 0.6 * s, S(7)), H['light'])
                    p.paint(disc(w, h, c, c, S(6.5)), face)
                    if on:
                        p.paint(disc(w, h, c, c, S(3.5)), H['dark'])
                t.part('%s-%s%s' % (kind, 'on' if on else 'off', '-hover' if hov else ''), p)
    # tabs: raised tabs; the chosen one the window's grey, joined to its page
    w, h = S(5), S(26)
    p = Pic(w, h)
    p.paint(rect(w, h, 0, h - s, w, h), H['light'])
    t.part('tab-bar', p, (S(2), 0, S(2), S(2)))
    for name, face, up in (('tab', '#A7ACB4', True), ('tab-hover', '#BDC1C8', True), ('tab-active', H['window'], True)):
        w, h = S(5), S(24)
        p = Pic(w, h)
        p.paint(rect(w, h, 0, 0, w, h), face)
        p.paint(rect(w, h, 0, 0, w, s) + rect(w, h, 0, s, s, h), H['light'])
        p.paint(rect(w, h, w - s, s, w, h), H['dark'])
        if name != 'tab-active':
            p.paint(rect(w, h, 0, h - s, w, h), H['light'])
        t.part(name, p, (S(2), S(2), S(2), S(2)))
    for name, col in (('row-select', H['select']), ('row-hover', '#BEC2C9'), ('menu-select', H['select'])):
        w = h = S(3)
        p = Pic(w, h)
        p.paint(rect(w, h, 0, 0, w, h), col)
        t.part(name, p, (s, s, s, s))
    box('tooltip', '#E7D9A8')
    return t


# --------------------------------------------------------------------------------------------------------- Undercity
U = dict(desktop='#0B0D10', window='#14171C', field='#0E1014', text='#C9D1D9', dim='#6E7681', accent='#1FB8A6',
         accent_text='#05080A', select='#1D3B3A', select_text='#E6F1F0', border='#2A2F37', title_a='#1A1E24',
         title_i='#111418', ttext_a='#E6EDF3', ttext_i='#5A626C', danger='#E5484D')


def undercity(s):
    t = Theme('undercity', s)
    S = lambda v: v * s                         # noqa: E731
    # the frame: hard edges, a 2-pixel accent line on the active title, faint brushed grain
    for act in (1, 0):
        w, h = S(66), S(29)                 # the title 0-25, its edge 26, the sides 27 (stretched), the bottom 28
        p = Pic(w, h)
        p.paint(rect(w, h, 0, 0, w, h), U['window'])
        p.paint(rect(w, h, 0, 0, w, S(26)), U['title_a'] if act else U['title_i'])
        g = noise(w, S(24), 7 + act, 0.020 if act else 0.012)
        p.a[S(2):S(26), :, :3] = np.clip(p.a[S(2):S(26), :, :3] + g[..., None], 0, 1)
        if act:
            p.paint(rect(w, h, 0, 0, w, S(2)), U['accent'])
        p.paint(rect(w, h, 0, S(26), w, S(27)), '#07090B')
        p.paint(rect(w, h, 0, 0, s, h) + rect(w, h, w - s, 0, w, h) + rect(w, h, s, h - s, w - s, h) +
                (0 if act else rect(w, h, s, 0, w - s, s)), '#2F353E' if act else '#22262C')
        t.part('frame-active' if act else 'frame-inactive', p, (s, S(27), s, s))
    # no soft shadow: a hard dark edge, and a darker offset under it (sext 1 1 3 3)
    for act in (1, 0):
        w = h = S(13)
        p = Pic(w, h)
        p.paint(rect(w, h, S(3), S(3), w, h), '#000000', 0.55 if act else 0.4)
        p.paint(rect(w, h, 0, 0, S(11), S(11)), '#000000', 0.9)
        t.part('shadow-active' if act else 'shadow-inactive', p, (S(5),) * 4)
    for g in ('close', 'min', 'zoom'):
        for st in ('n', 'h', 'p'):
            w = h = S(18)
            p = Pic(w, h)
            bg = {'n': None, 'h': '#232830', 'p': '#0B0D10'}[st]
            fg = {'n': '#6E7681', 'h': '#E6EDF3', 'p': U['accent']}[st]
            if g == 'close' and st == 'h':
                bg, fg = U['danger'], '#0B0D10'
            if bg:
                p.paint(rect(w, h, 0, 0, w, h), bg)
            if g == 'close':
                m = np.zeros((h, w), np.float32)
                for i in range(S(8)):
                    for d in range(s):
                        m[S(5) + i, S(5) + i + d - (s - 1) // 2] = 1
                        m[S(5) + i, S(12) - i + d - (s - 1) // 2] = 1
                p.paint(np.clip(m, 0, 1), fg)
            elif g == 'min':
                p.paint(rect(w, h, S(5), S(12), S(13), S(12) + s), fg)
            else:
                p.paint(rect(w, h, S(5), S(5), S(13), S(13)) - rect(w, h, S(5) + s, S(5) + S(2), S(13) - s,
                                                                      S(13) - s), fg)
            t.part('gad-%s-%s' % (g, st), p)

    def box(name, face, edge, ins=1, size=3, top=None, inner=None):
        w = h = S(size)
        p = Pic(w, h)
        p.paint(rect(w, h, 0, 0, w, h), face)
        p.paint(rect(w, h, 0, 0, w, h) - rect(w, h, s, s, w - s, h - s), edge)
        if inner:
            p.paint(rect(w, h, s, s, w - s, h - s) - rect(w, h, S(2), S(2), w - S(2), h - S(2)), inner, 0.35)
        if top:
            p.paint(rect(w, h, 0, 0, w, S(2)), top)
        t.part(name, p, (S(ins),) * 4)
    box('button-normal', '#1C2026', '#2F353E')
    box('button-hover', '#21262D', '#2B8C80')
    box('button-pressed', '#0E1014', U['accent'])
    box('button-disabled', '#15181D', '#22262C')
    box('default', U['accent'], '#27D3BF')
    box('default-hover', '#2BCDB9', '#5BE6D5')
    box('default-pressed', '#178F81', '#1FB8A6')
    box('field', U['field'], U['border'])
    box('field-disabled', '#111317', '#1D2127')
    box('field-focus', U['field'], U['accent'], ins=2, size=5, inner=U['accent'])
    box('list', U['field'], U['border'])
    box('group', '#111419', '#22272E')
    box('menu', '#14171C', '#353B45')
    box('scroll-track', '#0E1014', '#0E1014')
    box('scroll-thumb', '#2A2F37', '#2A2F37')
    box('scroll-thumb-hover', '#3C434D', '#3C434D')
    box('slider-track', '#2A2F37', '#2A2F37')
    box('slider-fill', U['accent'], U['accent'])
    box('progress-track', '#0E1014', U['border'])
    box('progress-fill', U['accent'], U['accent'])
    for name, edge in (('slider-knob', '#4A525D'), ('slider-knob-hover', U['accent'])):
        w, h = S(10), S(20)
        p = Pic(w, h)
        p.paint(rect(w, h, 0, 0, w, h), '#2F353E')
        p.paint(rect(w, h, 0, 0, w, h) - rect(w, h, s, s, w - s, h - s), edge)
        p.paint(rect(w, h, S(4), S(6), S(6), S(14)), U['accent'] if name.endswith('hover') else '#6E7681')
        t.part(name, p)
    w = h = S(3)
    p = Pic(w, h)
    p.paint(rect(w, h, 0, 0, w, h) - rect(w, h, s, s, w - s, h - s), U['accent'])
    t.part('focus', p, (s,) * 4, 2)
    for kind in ('check', 'radio'):
        for on in (0, 1):
            for hov in (0, 1):
                w = h = S(16)
                p = Pic(w, h)
                edge = U['accent'] if on or hov else '#3A414B'
                p.paint(rect(w, h, 0, 0, w, h), U['field'])
                p.paint(rect(w, h, 0, 0, w, h) - rect(w, h, s, s, w - s, h - s), edge)
                if kind == 'check' and on:
                    p.paint(rect(w, h, S(2), S(2), w - S(2), h - S(2)), U['accent'])
                    p.paint(lines(w, h, [[(4 * s, 8 * s), (7 * s, 11 * s), (12 * s, 5 * s)]], 2 * s), '#05080A')
                elif kind == 'radio':
                    if on:
                        p.paint(rect(w, h, S(5), S(5), S(11), S(11)), U['accent'])
                t.part('%s-%s%s' % (kind, 'on' if on else 'off', '-hover' if hov else ''), p)
    w, h = S(3), S(26)
    p = Pic(w, h)
    p.paint(rect(w, h, 0, h - s, w, h), U['border'])
    t.part('tab-bar', p, (s, 0, s, s))
    for name, face, top in (('tab-hover', '#171A20', None), ('tab-active', U['title_a'], U['accent'])):
        w, h = S(5), S(24)
        p = Pic(w, h)
        p.paint(rect(w, h, 0, 0, w, h), face)
        if top:
            p.paint(rect(w, h, 0, 0, w, S(2)), top)
            p.paint(rect(w, h, 0, S(2), s, h) + rect(w, h, w - s, S(2), w, h), U['border'])
        t.part(name, p, (S(2), S(2), S(2), S(2)))
    for name, col in (('row-select', U['select']), ('row-hover', '#181C22'), ('menu-select', U['select'])):
        w = h = S(3)
        p = Pic(w, h)
        p.paint(rect(w, h, 0, 0, w, h), col)
        if name == 'row-select':
            p.paint(rect(w, h, 0, 0, s, h), U['accent'])
        t.part(name, p, (s, s, s, s))
    box('tooltip', '#05080A', U['accent'])
    return t


# ------------------------------------------------------------------------------------------------------- the pointers
ARROW = [(0, 0), (0, 16.5), (4, 12.8), (6.8, 19.2), (9.6, 18), (6.9, 11.8), (11.8, 11.8)]


def pointer(s, fill, edge, glow=None):
    """an arrow of our own: the edge colour round it, the fill inside, a soft glow under it (24 x 24, 2x: 32 x 32)"""
    w = h = 32 if s == 2 else 24
    p = Pic(w, h)
    pts = [(x * s + 1.5 * s, y * s + 1.5 * s) for x, y in ARROW]
    shp = poly(w, h, pts)
    if glow:
        p.paint(blur(shp, 1.2 * s), glow, 0.55)
    p.paint(np.clip(blur(shp, 0.7 * s) * 3, 0, 1), edge)
    p.paint(poly(w, h, [(x * s * 0.84 + 2.4 * s, y * s * 0.84 + 3.4 * s) for x, y in ARROW]) * shp, fill)
    return p


# ------------------------------------------------------------------------------------------------------- the files
THEMES = {
    'daylight': dict(fn=daylight, title='Daylight', dark='no', gamma=14, colours=dict(
        desktop=D['desktop'], window=D['window'], text=D['text'], **{'text-dim': D['dim']}, accent=D['accent'],
        **{'accent-text': D['accent_text'], 'select-text': D['text'], 'field-text': D['text'],
           'panel-text': D['text'], 'title-active': D['title_a'], 'title-inactive': D['title_i'],
           'title-text': D['ttext_a'], 'title-text-inactive': D['ttext_i']},
        select=D['select'], field=D['field'], border=D['border'], panel=D['window'], danger=D['danger'],
        ok=D['ok'], warn=D['warn'], shadow='#0E1B2C', group='#FBFBFC'),
        metrics=['unit 4', 'control 6', 'pad 2', 'gap 2', 'row 6', 'radius 6', 'border 1', 'scrollbar 3',
                 'frame 1 30 1 6', 'title 29', 'corners 6 6', 'title-centre yes', 'title-pad 10',
                 'shadow 18 14 18 24', 'gadget close right 28', 'gadget zoom right 50', 'gadget min right 72',
                 'gadget-y 5'],
        fonts=['font-ui go 14', 'font-bold go-medium 14', 'font-title go-medium 14', 'font-mono go 14',
               'font-small go 12', 'font-head go-medium 20'],
        pointer=('#1E2329', '#FFFFFF', '#0E1B2C'), hot=(2, 2),
        wallpaper='wallpaper gradient #4F6E8E #9AAFC4',
        classic=['#5B7A99', '#1E2329', '#FFFFFF', '#6B7480', '#2F6FDB', '#E9ECF0', '#8A929C', '#FFFFFF',
                 '#F4F5F7', '#D2453C', '#2E9E5B', '#D99A1E', '#D6E4FB', '#8E5BC2', '#2A9DB5', '#C9CED6']),
    'heritage': dict(fn=heritage, title='Heritage', dark='no', gamma=12, colours=dict(
        desktop=H['desktop'], window=H['window'], text=H['text'], **{'text-dim': H['dim']}, accent=H['accent'],
        **{'accent-text': H['accent_text'], 'select-text': H['select_text'], 'field-text': H['text'],
           'panel-text': H['text'], 'title-active': H['title_a'], 'title-inactive': H['title_i'],
           'title-text': '#FFFFFF', 'title-text-inactive': '#000000'},
        select=H['select'], field=H['field'], border='#000000', panel=H['window'], danger='#B3302A',
        ok='#3C8A4A', warn=H['accent'], shadow='#000000', group=H['window']),
        metrics=['unit 4', 'control 6', 'pad 2', 'gap 2', 'row 6', 'radius 0', 'border 1', 'scrollbar 4',
                 'frame 4 24 4 4', 'title 22', 'corners 0 0', 'title-centre no', 'title-pad 8',
                 'gadget close left 6', 'gadget zoom right 24', 'gadget min right 44', 'gadget-y 3'],
        fonts=['font-ui go 14', 'font-bold go-medium 14', 'font-title go-medium 14', 'font-mono go 14',
               'font-small go 12', 'font-head go-medium 20'],
        pointer=('#E8892A', '#000000', None), hot=(2, 2),
        wallpaper='wallpaper tile wallpaper.png',
        classic=['#4A6FA5', '#000000', '#FFFFFF', '#4A4E56', '#4A6FA5', '#B4B8C0', '#4A4E56', '#FFFFFF',
                 '#B4B8C0', '#B3302A', '#3C8A4A', '#E8892A', '#8FAAD0', '#9A5BB0', '#3A9AAA', '#000000']),
    'undercity': dict(fn=undercity, title='Undercity', dark='yes', gamma=11, colours=dict(
        desktop=U['desktop'], window=U['window'], text=U['text'], **{'text-dim': U['dim']}, accent=U['accent'],
        **{'accent-text': U['accent_text'], 'select-text': U['select_text'], 'field-text': U['text'],
           'panel-text': U['text'], 'title-active': U['title_a'], 'title-inactive': U['title_i'],
           'title-text': U['ttext_a'], 'title-text-inactive': U['ttext_i']},
        select=U['select'], field=U['field'], border=U['border'], panel='#0E1014', danger=U['danger'],
        ok='#3FB950', warn='#D29922', shadow='#000000', group='#111419'),
        metrics=['unit 4', 'control 6', 'pad 2', 'gap 2', 'row 6', 'radius 0', 'border 1', 'scrollbar 3',
                 'frame 1 27 1 1', 'title 26', 'corners 0 0', 'title-centre no', 'title-pad 10',
                 'shadow 1 1 3 3', 'gadget close right 24', 'gadget zoom right 44', 'gadget min right 64',
                 'gadget-y 5'],
        fonts=['font-ui go 14', 'font-bold go-medium 14', 'font-title go-medium 14', 'font-mono go 14',
               'font-small go 12', 'font-head go-medium 20'],
        pointer=('#0B0D10', '#1FB8A6', None), hot=(2, 2),
        wallpaper='wallpaper tile wallpaper.png',
        classic=['#0B0D10', '#C9D1D9', '#E6EDF3', '#05080A', '#1FB8A6', '#1A1E24', '#6E7681', '#05080A',
                 '#14171C', '#E5484D', '#3FB950', '#D29922', '#1D3B3A', '#B072D1', '#39C5CF', '#2A2F37']),
}


def wallpaper(key, path):
    if key == 'heritage':                       # a fine original dither: two blues on a 16 x 16 tile
        w = h = 16
        a = np.zeros((h, w, 3))
        c0, c1 = np.array(rgb('#4A6FA5')), np.array(rgb('#4F76AD'))
        for y in range(h):
            for x in range(w):
                a[y, x] = c1 if ((x + 2 * y) % 8 == 0 or (x * 3 + y) % 16 == 5) else c0
    else:                                       # rain on concrete, dark: noise, faint streaks, a few drops
        w = h = 128
        rng = np.random.default_rng(1966)
        base = np.array(rgb('#0B0D10'))
        n = (rng.random((h, w)) - 0.5) * 0.022
        streak = np.zeros((h, w))
        for _ in range(26):
            x, y0, ln = rng.integers(0, w), rng.integers(0, h), rng.integers(8, 40)
            for k in range(ln):
                streak[(y0 + k) % h, x] += 0.010 * (1 - k / ln)
        a = np.clip(base[None, None, :] + (n + streak)[..., None] * np.array([0.9, 1.0, 1.05]), 0, 1)
    Image.fromarray((a * 255 + 0.5).astype(np.uint8), 'RGB').save(path, optimize=True)


def write(out, key, cfg):
    d = os.path.join(out, key)
    os.makedirs(os.path.join(d, '2x'), exist_ok=True)
    t1 = cfg['fn'](1)
    t2 = cfg['fn'](2)
    for t, sub in ((t1, ''), (t2, '2x')):
        for name, (pic, _, _) in t.parts.items():
            pic.save(os.path.join(d, sub, name + '.png'))
    f, e, g = cfg['pointer']
    pointer(1, f, e, g).save(os.path.join(d, 'pointer.png'))
    pointer(2, f, e, g).save(os.path.join(d, '2x', 'pointer.png'))
    if 'tile' in cfg['wallpaper']:
        wallpaper(key, os.path.join(d, 'wallpaper.png'))
    L = ['# %s: one of Zenith\'s themes (DESIGN D70 9.3), its pictures drawn by tools/mkthemes.py: do not edit them'
         % cfg['title'], '# by hand, run the script again. The format: docs/d70-zenith.md 21.3', '',
         'name %s' % cfg['title'], 'dark %s' % cfg['dark'], 'gamma %d.%d' % divmod(cfg['gamma'], 10), '']
    L += ['%s %s' % (k, v) for k, v in cfg['colours'].items()]
    L += ['classic ' + ' '.join(cfg['classic']), '']
    L += cfg['metrics'] + [''] + cfg['fonts'] + ['']
    L += ['pointer-hot %d %d' % cfg['hot'], cfg['wallpaper'], '', '# the parts: nine-part insets (left top right '
          'bottom) at 1x; an outset draws the part that much outside its control']
    for name, (_, ins, outset) in sorted(t1.parts.items()):
        if any(ins):
            L.append('inset %s %d %d %d %d' % ((name,) + tuple(ins)))
        if outset:
            L.append('outset %s %d' % (name, outset))
    # each part's size (1x, then 2x): the kit reads these instead of opening every picture (docs/d70-zenith.md 22)
    L += ['', '# the parts\' sizes in pixels (1x, 2x): read instead of each picture\'s header']
    for name, (pic, _, _) in sorted(t1.parts.items()):
        p2 = t2.parts.get(name)
        L.append('size %s %d %d' % (name, pic.w, pic.h) +
                 (' %d %d' % (p2[0].w, p2[0].h) if p2 else ''))
    with open(os.path.join(d, 'theme'), 'w') as fh:
        fh.write('\n'.join(L) + '\n')
    return len(t1.parts)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(
        __file__))), 'display', 'zt', 'themes')
    for key, cfg in THEMES.items():
        n = write(out, key, cfg)
        print('mkthemes: %s: %d parts' % (key, n))


if __name__ == '__main__':
    main()
