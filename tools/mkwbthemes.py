#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Zenith's three Workbench themes (DESIGN D122, docs/d122-workbench-themes.md 3.7), drawn by tools/mkthemes.py:
WB 1.3 (four colours, single-pixel lines), WB 3.x (grey, 3D bevels, eight colours) and WB 4.x (soft gradients). The
look of each Workbench, drawn here from rectangles, lines and numbers: no picture, icon, pointer or font of
Commodore's, Hyperion's or anyone else's was copied, extracted, traced or looked at to draw these. WB 1.3 and 3.x are
pixel art drawn at 1x and doubled for 2x; WB 4.x is drawn at each scale with smooth edges.

Not run on its own: tools/mkthemes.py imports it (THEMES, PAL8, the pointers and the wallpapers)."""
import numpy as np

from mkthemes import (Pic, Theme, blur, disc, lines, paint_grad, poly, rect, rgb, ring, rr, save_rgb, vgrad)


# ------------------------------------------------------------------------------------------- pixel art (1x, doubled)
class PX:
    """straight RGBA pixels, drawn with whole-pixel rectangles"""

    def __init__(self, w, h, fill=None):
        self.w, self.h = w, h
        self.a = np.zeros((h, w, 4), np.float32)
        if fill:
            self.r(0, 0, w, h, fill)

    def r(self, x0, y0, x1, y1, col, alpha=1.0):
        """[x0, x1) x [y0, y1); negative ends count from the right or the bottom"""
        x0, x1 = (x0 + self.w if x0 < 0 else x0), (x1 + self.w if x1 <= 0 else x1)
        y0, y1 = (y0 + self.h if y0 < 0 else y0), (y1 + self.h if y1 <= 0 else y1)
        if col is None:
            self.a[y0:y1, x0:x1] = 0
            return
        c = rgb(col)
        self.a[y0:y1, x0:x1, :3] = c
        self.a[y0:y1, x0:x1, 3] = alpha

    def p(self, x, y, col):
        self.r(x, y, x + 1, y + 1, col)

    def bits(self, x, y, rows, col):
        """a little picture: rows of '#' (col) and '.' (left as it is)"""
        for j, row in enumerate(rows):
            for i, ch in enumerate(row):
                if ch == '#':
                    self.p(x + i, y + j, col)

    def frame(self, x0, y0, x1, y1, tl, br=None):
        """a one-pixel outline: tl on the top and the left, br (else tl) on the bottom and the right"""
        br = br or tl
        x1 = x1 + self.w if x1 <= 0 else x1
        y1 = y1 + self.h if y1 <= 0 else y1
        self.r(x0, y1 - 1, x1, y1, br)
        self.r(x1 - 1, y0, x1, y1, br)
        self.r(x0, y0, x1 - 1, y0 + 1, tl)
        self.r(x0, y0 + 1, x0 + 1, y1 - 1, tl)

    def pic(self, s):
        a = np.repeat(np.repeat(self.a, s, 0), s, 1)
        p = Pic(self.w * s, self.h * s)
        p.a = np.concatenate([a[..., :3] * a[..., 3:4], a[..., 3:4]], axis=2).astype(np.float32)
        return p


def put(t, s, name, px, ins=(0, 0, 0, 0), outset=0):
    t.part(name, px.pic(s), tuple(v * s for v in ins), outset * s)


# ================================================================================================== WB 1.3
B13, W13, K13, O13 = '#0055AA', '#FFFFFF', '#000022', '#FF8800'


def wb13(s):
    t = Theme('wb13', s)
    B, W, K, O = B13, W13, K13, O13
    # the frame: left 2, title 11, right 16 (the size gadget's column), bottom 2; a white outline; the title bar white,
    # the active one with two dotted blue stripes along it (the title itself on its own white: title-textbg)
    for act in (1, 0):
        p = PX(19, 14, B)
        p.frame(0, 0, 19, 14, W)
        p.r(1, 1, 18, 10, W)
        if act:
            for y in (3, 4, 6, 7):      # (two stripes of a fine dither, each two rows)
                for x in range(1, 18):
                    if (x + y) % 2 == 0:
                        p.p(x, y, B)
        p.r(-16, 11, -15, 13, W)        # the right column's edge (the size gadget's column)
        put(t, s, 'frame-active' if act else 'frame-inactive', p, (2, 11, 16, 2))
    # gadgets 9 high on the title bar (gadget-y 1), on its white, a blue line at each side: close (a blue square with a
    # dark dot) at the left; to front (an outlined square behind a filled one) and to back (a filled one behind an
    # outlined one) at the right. Under the pointer orange, pressed the colours turned round
    def gad(name, wd, glyph):
        for st in ('n', 'h', 'p'):
            bg, ink, fill = {'n': (W, B, K), 'h': (O, B, K), 'p': (K, O, W)}[st]
            p = PX(wd, 9, bg)
            p.r(0, 0, 1, 9, B)
            p.r(-1, 0, 0, 9, B)
            glyph(p, wd, ink, fill, bg)
            put(t, s, 'gad-%s-%s' % (name, st), p)

    def g_close(p, wd, ink, fill, bg):  # a square outline with a dark dot
        x = wd // 2 - 4
        p.frame(x, 1, x + 8, 8, ink)
        p.r(x + 3, 3, x + 5, 6, fill)

    def g_front(p, wd, ink, fill, bg):  # an outlined square behind, a filled one in front
        x = wd // 2 - 7
        p.frame(x, 1, x + 9, 6, ink)
        p.r(x + 5, 3, x + 14, 8, fill)

    def g_back(p, wd, ink, fill, bg):   # a filled square behind, an outlined one in front
        x = wd // 2 - 7
        p.r(x, 1, x + 9, 6, fill)
        p.r(x + 5, 3, x + 14, 8, bg)
        p.frame(x + 5, 3, x + 14, 8, ink)

    def g_zoom(p, wd, ink, fill, bg):   # (not placed by the theme: a user may add it) a square with a small one
        x = wd // 2 - 6
        p.frame(x, 1, x + 12, 8, ink)
        p.r(x + 1, 2, x + 5, 5, fill)

    def g_iconify(p, wd, ink, fill, bg):    # (not placed) a small filled square at the bottom left of a square
        x = wd // 2 - 6
        p.frame(x, 1, x + 12, 8, ink)
        p.r(x + 1, 5, x + 5, 7, fill)

    def g_min(p, wd, ink, fill, bg):    # (not placed) a bar at the bottom
        p.r(wd // 2 - 4, 6, wd // 2 + 4, 8, fill)
    gad('close', 20, g_close)
    gad('front', 19, g_front)
    gad('back', 19, g_back)
    gad('zoom', 19, g_zoom)
    gad('iconify', 19, g_iconify)
    gad('min', 19, g_min)
    gad('depth', 19, g_front)           # (the depth toggle, for a user's gadget line: drawn as to-front)
    # the size gadget: the right column's bottom 9 rows, white, a blue edge, two small squares (a corner growing)
    for st in ('n', 'h', 'p'):
        bg, ink, fill = {'n': (W, B, K), 'h': (O, B, K), 'p': (K, O, W)}[st]
        p = PX(16, 9, bg)
        p.frame(0, 0, 16, 9, B)
        p.frame(4, 2, 12, 7, ink)
        p.r(4, 2, 8, 5, fill)
        put(t, s, 'gad-size-%s' % st, p)

    # controls: single-pixel outlines on the blue, as Workbench 1.3 drew its gadgets
    def box(name, face, edge, ins=1, size=3, inner=None):
        p = PX(size, size, face)
        p.frame(0, 0, size, size, edge)
        if inner:
            p.frame(1, 1, size - 1, size - 1, inner)
        put(t, s, name, p, (ins,) * 4)
    box('button-normal', B, W)
    box('button-hover', B, O)
    box('button-pressed', O, K)
    box('button-disabled', B, K)
    box('default', B, W, 2, 5, O)
    box('default-hover', B, O, 2, 5, O)
    box('default-pressed', O, K, 2, 5, K)
    box('field', B, W, 2, 5, K)
    box('field-disabled', B, K, 2, 5)
    box('field-focus', B, O, 2, 5, K)
    box('list', B, W)
    box('group', B, W)
    box('menu', B, W)
    box('scroll-track', B, W)
    box('scroll-thumb', W, K)
    box('scroll-thumb-hover', O, K)
    box('progress-track', B, W)
    box('progress-fill', O, K)
    box('tooltip', W, K)
    p = PX(3, 3)
    p.frame(0, 0, 3, 3, O)
    put(t, s, 'focus', p, (1, 1, 1, 1), 1)
    # the slider: a track 8 high, filled orange, a white knob with a dark notch
    for name, face, edge in (('slider-track', B, W), ('slider-fill', O, K)):
        p = PX(3, 8, face)
        p.frame(0, 0, 3, 8, edge)
        put(t, s, name, p, (1, 1, 1, 1))
    for name, face in (('slider-knob', W), ('slider-knob-hover', O)):
        p = PX(8, 12, face)
        p.frame(0, 0, 8, 12, K)
        p.r(3, 3, 5, 9, K)
        put(t, s, name, p)
    # check boxes (16 x 10) and radio buttons (12 x 10): white outlines, a check or a dot when on
    for on in (0, 1):
        for hov in (0, 1):
            p = PX(16, 10, B)
            p.frame(0, 0, 16, 10, O if hov else W)
            if on:
                p.bits(3, 2, ["..........##", ".........##.", "##.....##..", ".##...##...", "..##.##....",
                              "...###....."], W)
            put(t, s, 'check-%s%s' % ('on' if on else 'off', '-hover' if hov else ''), p)
            p = PX(12, 10)
            ring_ = ["...######...", ".##......##.", "#..........#", "#..........#", "#..........#",
                     "#..........#", "#..........#", "#..........#", ".##......##.", "...######..."]
            fill = ["............", "...######...", ".##########.", ".##########.", ".##########.",
                    ".##########.", ".##########.", ".##########.", "...######...", "............"]
            p.bits(0, 0, fill, B)
            p.bits(0, 0, ring_, O if hov else W)
            if on:
                p.bits(3, 3, ["######", "######", "######", "######"][:4], W)
                p.bits(3, 3, ["#....#", "......", "......", "#....#"], B)
            put(t, s, 'radio-%s%s' % ('on' if on else 'off', '-hover' if hov else ''), p)
    # tabs: outlined; the chosen one joined to its page (no line under it)
    p = PX(5, 13)
    p.r(0, -1, 5, 0, W)
    put(t, s, 'tab-bar', p, (2, 0, 2, 2))
    for name, face, edge, joined in (('tab', B, K, False), ('tab-hover', B, O, False), ('tab-active', B, W, True)):
        p = PX(5, 12, face)
        p.r(0, 0, 5, 1, edge)
        p.r(0, 0, 1, 12, edge)
        p.r(-1, 0, 0, 12, edge)
        if not joined:
            p.r(0, -1, 5, 0, W)
        put(t, s, name, p, (2, 2, 2, 2))
    for name, col in (('row-select', O), ('row-hover', K), ('menu-select', O)):
        put(t, s, name, PX(3, 3, col), (1, 1, 1, 1))
    return t


# ================================================================================================== WB 3.x
G3, K3, W3, BL3, LG3, DG3, BR3, RD3 = '#AAAAAA', '#000000', '#FFFFFF', '#6688BB', '#CCCCCC', '#777777', '#AA7755', \
    '#DD4433'


def bevel(p, x0, y0, x1, y1, up=True, light=W3, dark=K3):
    """a one-pixel bevel round [x0, x1) x [y0, y1): raised (light top and left) or sunken"""
    p.frame(x0, y0, x1, y1, light if up else dark, dark if up else light)


def wb3(s):
    t = Theme('wb3', s)
    G, K, W, BL, LG, DG = G3, K3, W3, BL3, LG3, DG3
    # the frame: left 4, title 11, right 18 (the size gadget's), bottom 2; filled blue when active, grey when not;
    # raised outside, the inside sunken into it (a dark line over and left of it, a light one under and right)
    for act in (1, 0):
        p = PX(23, 14, BL if act else G)
        bevel(p, 0, 0, 23, 14)
        p.r(3, 10, -17, 11, K)          # over the inside
        p.r(3, 10, 4, 13, K)            # left of it
        p.r(-18, 10, -17, 13, W)        # right of it
        put(t, s, 'frame-active' if act else 'frame-inactive', p, (4, 11, 18, 2))
    # gadgets 9 high (gadget-y 1) on the title bar's own colour, see-through: an etched line (dark, then light)
    # parts each from the title (at the close gadget's right, at the left of the others); the glyphs black outlines:
    # close a small white box, zoom a frame with a small white box in its corner, depth two overlapping boxes (the
    # back one grey, the front one white). Pressed: the inside darker, the glyph a pixel down and right
    def gad(name, wd, glyph, left=False):
        for st in ('n', 'p'):
            p = PX(wd, 9)
            o = 0 if st == 'n' else 1
            if o:
                p.r(0, 0, wd, 9, DG, 0.5)
            if left:
                p.r(-2, 0, -1, 9, K)
                p.r(-1, 0, 0, 9, W)
            else:
                p.r(0, 0, 1, 9, K)
                p.r(1, 0, 2, 9, W)
            glyph(p, wd, o)
            put(t, s, 'gad-%s-%s' % (name, st), p)

    def box(p, x0, y0, x1, y1, fill):
        if fill:
            p.r(x0, y0, x1, y1, fill)
        p.frame(x0, y0, x1, y1, K)

    def g_close(p, wd, o):
        x = wd // 2 - 3 + o
        box(p, x, 2 + o, x + 5, 7 + o, W)

    def g_zoom(p, wd, o):
        x = wd // 2 - 6 + o
        box(p, x, 1 + o, x + 13, 8 + o, None)
        box(p, x, 1 + o, x + 6, 5 + o, W)

    def g_depth(p, wd, o):
        x = wd // 2 - 7 + o
        box(p, x, 1 + o, x + 10, 6 + o, G)
        box(p, x + 5, 3 + o, x + 15, 8 + o, W)

    def g_front(p, wd, o):
        x = wd // 2 - 7 + o
        box(p, x, 1 + o, x + 10, 6 + o, None)
        box(p, x + 5, 3 + o, x + 15, 8 + o, W)

    def g_back(p, wd, o):
        x = wd // 2 - 7 + o
        box(p, x + 5, 3 + o, x + 15, 8 + o, None)
        box(p, x, 1 + o, x + 10, 6 + o, W)

    def g_iconify(p, wd, o):
        x = wd // 2 - 6 + o
        box(p, x, 1 + o, x + 13, 8 + o, None)
        box(p, x, 4 + o, x + 6, 8 + o, W)

    def g_min(p, wd, o):
        x = wd // 2 - 5 + o
        box(p, x, 5 + o, x + 11, 8 + o, W)
    gad('close', 20, g_close, left=True)
    gad('zoom', 23, g_zoom)
    gad('depth', 23, g_depth)
    gad('iconify', 23, g_iconify)
    gad('min', 23, g_min)
    gad('front', 23, g_front)
    gad('back', 23, g_back)
    # the size gadget: 18 x 10 in the right column's foot, raised; a white right triangle, its long side rising
    tri, fill = [], []                  # (7 rows: the long side two pixels a row, from the bottom left up)
    for y in range(7):
        hx = 12 - 2 * y
        tri.append(''.join('#' if x == 12 or y == 6 or x in (hx, hx + 1) else '.' for x in range(13)))
        fill.append(''.join('#' if hx + 1 < x < 12 and y < 6 else '.' for x in range(13)))
    for st in ('n', 'p'):
        up = st == 'n'
        p = PX(18, 10)
        if not up:
            p.r(1, 1, 17, 9, DG, 0.5)
        p.frame(0, 0, 18, 10, W if up else K, K if up else W)
        o = 0 if up else 1
        p.bits(3 + o, 1 + o, fill, W)
        p.bits(3 + o, 1 + o, tri, K)
        put(t, s, 'gad-size-%s' % st, p)

    # controls: grey with one-pixel bevels; string fields in a ridge (a raised edge round a sunken one)
    def box(name, face, up=True, size=3, ins=1, ridge=False, outline=None, light=W, dark=K):
        p = PX(size, size, face)
        if ridge:
            bevel(p, 0, 0, size, size, True, light, dark)
            bevel(p, 1, 1, size - 1, size - 1, False, light, dark)
        elif outline:
            p.frame(0, 0, size, size, outline)
            bevel(p, 1, 1, size - 1, size - 1, up, light, dark)
        else:
            bevel(p, 0, 0, size, size, up, light, dark)
        put(t, s, name, p, (ins,) * 4)
    box('button-normal', G)
    box('button-hover', LG)
    box('button-pressed', BL, up=False)
    box('button-disabled', G, light=LG, dark=DG)
    box('default', G, size=5, ins=2, outline=K)
    box('default-hover', LG, size=5, ins=2, outline=K)
    box('default-pressed', BL, up=False, size=5, ins=2, outline=K)
    box('field', G, size=5, ins=2, ridge=True)
    box('field-disabled', G, size=5, ins=2, ridge=True, light=LG, dark=DG)
    box('field-focus', W, size=5, ins=2, ridge=True)
    box('list', G, up=False)
    box('menu', W, size=3, ins=1, outline=None, light=K, dark=K)
    box('scroll-track', G, up=False)
    box('scroll-thumb', G)
    box('scroll-thumb-hover', LG)
    box('progress-track', G, up=False)
    box('progress-fill', BL)
    box('tooltip', K, light=K, dark=K)
    p = PX(5, 5, G)                     # the group: an etched line (a groove), its inside the window's grey
    p.frame(0, 0, 5, 5, DG, W)
    p.frame(1, 1, 4, 4, W, DG)
    put(t, s, 'group', p, (2, 2, 2, 2))
    p = PX(3, 3)
    p.frame(0, 0, 3, 3, BL)
    put(t, s, 'focus', p, (1, 1, 1, 1), 1)
    for name, face, up in (('slider-track', G, False), ('slider-fill', BL, False)):
        p = PX(5, 10, face)
        bevel(p, 0, 0, 5, 10, up)
        put(t, s, name, p, (2, 2, 2, 2))
    for name, face in (('slider-knob', G), ('slider-knob-hover', LG)):
        p = PX(10, 10, face)
        bevel(p, 0, 0, 10, 10)
        p.r(4, 2, 5, 8, DG)
        p.r(5, 2, 6, 8, W)
        put(t, s, name, p)
    # check boxes 20 x 11 (raised, a black check when on) and radio buttons 15 x 9 (raised rounded; sunken with a
    # black dot when on)
    chk = ["..........##", ".........##.", "##.....##...", ".##...##....", "..##.##.....", "...###......"]
    for on in (0, 1):
        for hov in (0, 1):
            p = PX(20, 11, LG if hov else G)
            bevel(p, 0, 0, 20, 11)
            if on:
                p.bits(4, 2, chk, K)
            put(t, s, 'check-%s%s' % ('on' if on else 'off', '-hover' if hov else ''), p)
            p = PX(15, 9)
            shape = ["...#########...", ".#############.", "###############", "###############", "###############",
                     "###############", "###############", ".#############.", "...#########..."]
            hi = ["...#########...", ".##............", "##.............", "#..............", "#..............",
                  "#..............", "##.............", ".##............", "..............."]
            lo = ["...............", "............##.", ".............##", "..............#", "..............#",
                  "..............#", ".............##", "............##.", "...#########..."]
            p.bits(0, 0, shape, LG if hov else G)
            p.bits(0, 0, hi, K if on else W)
            p.bits(0, 0, lo, W if on else K)
            if on:
                p.bits(5, 3, [".###.", "#####", ".###."], K)
            put(t, s, 'radio-%s%s' % ('on' if on else 'off', '-hover' if hov else ''), p)
    # tabs: raised; the chosen one the window's grey, joined to its page
    p = PX(5, 13)
    p.r(0, -1, 5, 0, W)
    put(t, s, 'tab-bar', p, (2, 0, 2, 2))
    for name, face, joined in (('tab', '#9A9A9A', False), ('tab-hover', LG, False), ('tab-active', G, True)):
        p = PX(5, 12, face)
        p.r(0, 0, 5, 1, W)
        p.r(0, 0, 1, 12, W)
        p.r(-1, 1, 0, 12, K)
        if not joined:
            p.r(0, -1, 5, 0, W)
        put(t, s, name, p, (2, 2, 2, 2))
    for name, col in (('row-select', BL), ('row-hover', LG), ('menu-select', BL)):
        put(t, s, name, PX(3, 3, col), (1, 1, 1, 1))
    return t


# ================================================================================================== WB 4.x
F4 = dict(desktop='#5D7FA8', window='#DCDCDC', field='#FAFAFA', text='#101010', dim='#4E4E4E', accent='#3B6DB4',
          accent_text='#FFFFFF', select='#A9C2E6', select_text='#0E1420', border='#8A8A8A', ta0='#4F79BD',
          ta1='#7FA2D8', ti0='#F1F1F1', ti1='#D9D9D9', ttext_a='#000000', ttext_i='#3A3A3A', panel='#E6E6E6')


def wb4(s):
    t = Theme('wb4', s)
    S = lambda v: v * s                         # noqa: E731
    D = F4
    # the frame: a title bar 24 high, a gradient (the active one blue, darker at its top; the inactive one light
    # grey), its top corners rounded (5); borders 6 (the right one 12: the size gadget's) in the bar's colour, a dark
    # outline round it all and a dark line round the inside, a light line just inside the outline
    for act in (1, 0):
        w, h = S(6 + 9 + 12), S(24 + 5 + 6)
        p = Pic(w, h)
        shp = np.clip(rr(w, h, 0, 0, w, h + S(6), S(5)) * rect(w, h, 0, 0, w, h) + rect(w, h, 0, h - S(8), w, h), 0, 1)
        top, bot = ('#4F79BD', '#A8C3EA') if act else ('#F1F1F1', '#CDCDCD')
        paint_grad(p, shp * rect(w, h, 0, 0, w, S(24)), vgrad(w, h, top, bot, 0, S(24)))
        paint_grad(p, shp * rect(w, h, 0, S(24), w, h), vgrad(w, h, '#7FA2D8' if act else '#D9D9D9',
                                                             '#6C91CC' if act else '#CFCFCF', S(24), h))
        p.paint(shp * rect(w, h, s, s, w - s, S(2)), '#FFFFFF', 0.55)          # (the light line under the top)
        edge = np.clip(shp - np.clip(rr(w, h, s, s, w - s, h + S(6), S(4)) * rect(w, h, 0, 0, w, h - s), 0, 1), 0, 1)
        p.paint(edge, '#1E3560' if act else '#8C8C8C')
        p.paint(rect(w, h, S(6) - s, S(24) - s, w - S(12) + s, h - S(6) + s) -
                rect(w, h, S(6), S(24), w - S(12), h - S(6)), '#2B4A80' if act else '#9C9C9C')
        t.part('frame-active' if act else 'frame-inactive', p, (S(6), S(24), S(12), S(6)))
    # gadgets 18 x 18 (gadget-y 3): no box, a glyph of squares with a dark outline and a light, softly shaded fill;
    # under the pointer a faint light patch behind it, pressed a faint dark one. Close at the left; iconify, zoom and
    # depth at the right
    INK = '#2C3340'

    def sq(p, w, h, x0, y0, x1, y1, fill=True, alpha=1.0):
        body = rr(w, h, S(x0), S(y0), S(x1), S(y1), 0.8 * s)
        if fill:
            paint_grad(p, body, vgrad(w, h, '#FCFCFC', '#C6CBD3', int(S(y0)), int(S(y1))), alpha)
        p.paint(ring(w, h, S(x0), S(y0), S(x1), S(y1), 0.8 * s, 1.4 * s), INK)

    def glyph(p, w, h, g):
        if g == 'close':
            sq(p, w, h, 4.5, 4.5, 13.5, 13.5)
        elif g == 'zoom':
            sq(p, w, h, 2.5, 2.5, 15.5, 15.5)
            sq(p, w, h, 2.5, 2.5, 9.5, 9.5)
        elif g in ('depth', 'front'):
            sq(p, w, h, 2.5, 2.5, 11.5, 11.5, False)
            sq(p, w, h, 6.5, 6.5, 15.5, 15.5, True, 0.85)
        elif g == 'back':
            sq(p, w, h, 6.5, 6.5, 15.5, 15.5, False)
            sq(p, w, h, 2.5, 2.5, 11.5, 11.5, True, 0.85)
        elif g == 'iconify':
            sq(p, w, h, 2.5, 2.5, 15.5, 15.5, False)
            sq(p, w, h, 2.5, 9.5, 9.5, 15.5)
        elif g == 'min':
            sq(p, w, h, 3.5, 11.5, 14.5, 15.5)
    for g in ('close', 'iconify', 'zoom', 'depth', 'min', 'front', 'back'):
        for st in ('n', 'h', 'p'):
            w = h = S(18)
            p = Pic(w, h)
            if st != 'n':
                p.paint(rr(w, h, 0, 0, w, h, S(4)), '#FFFFFF' if st == 'h' else '#1E3560', 0.35 if st == 'h' else 0.25)
            glyph(p, w, h, g)
            t.part('gad-%s-%s' % (g, st), p)
    # the size gadget: 12 x 12 in the right border's foot, a right triangle (its long side rising), outlined
    for st in ('n', 'h', 'p'):
        w = h = S(12)
        p = Pic(w, h)
        tri = poly(w, h, [(S(1.5), S(10.5)), (S(10.5), S(10.5)), (S(10.5), S(1.5))])
        inner = poly(w, h, [(S(3.6), S(9.4)), (S(9.4), S(9.4)), (S(9.4), S(3.6))])
        paint_grad(p, tri, vgrad(w, h, '#FFFFFF' if st != 'p' else '#C0C6D0', '#B8BFCA' if st != 'h' else '#DCE2EA'))
        p.paint(np.clip(tri - inner, 0, 1), INK)
        t.part('gad-size-%s' % st, p)

    # controls: soft gradients, radius 3, a darker foot to the edge
    def control(name, top, bot, edge, r=3, h=20, shade=True, size_w=None):
        w, H = S(2 * r + 1) if not size_w else S(size_w), S(h)
        p = Pic(w, H)
        body = rr(w, H, 0, 0, w, H, S(r))
        paint_grad(p, body, vgrad(w, H, top, bot))
        p.paint(ring(w, H, 0, 0, w, H, S(r), s), edge)
        if shade:
            p.paint(rr(w, H, s, s, w - s, H, S(r - 1)) * rect(w, H, S(2), s, w - S(2), S(2)), '#FFFFFF', 0.8)
        t.part(name, p, (S(r),) * 4)
    control('button-normal', '#FBFCFD', '#D5DBE3', '#8B95A3')
    control('button-hover', '#FFFFFF', '#E4EAF2', '#5D7FB3')
    control('button-pressed', '#BFC8D4', '#D5DCE5', '#6A7584', shade=False)
    control('button-disabled', '#EDEFF2', '#E6E9ED', '#C1C6CE', shade=False)
    control('default', '#6E95D2', '#3B6DB4', '#2D558F', shade=False)
    control('default-hover', '#7FA4DC', '#4878BE', '#2D558F', shade=False)
    control('default-pressed', '#3A66A6', '#4A76B8', '#24477A', shade=False)
    control('field', '#FFFFFF', '#FFFFFF', '#8B95A3', shade=False)
    control('field-disabled', '#F1F2F4', '#F1F2F4', '#C1C6CE', shade=False)
    control('list', '#FFFFFF', '#FFFFFF', '#8B95A3', shade=False)
    control('group', '#E3E6EA', '#E3E6EA', '#B0B7C1', shade=False)
    control('menu', '#F7F8FA', '#E9ECF0', '#7D8693', shade=False)
    control('tooltip', '#2B323C', '#1E242C', '#11151A', shade=False)
    o, r, H, w = S(2), S(3), S(20), S(7)
    W2, H2 = w + 2 * o, H + 2 * o
    p = Pic(W2, H2)
    p.paint(rr(W2, H2, 0, 0, W2, H2, r + o) - rr(W2, H2, o, o, W2 - o, H2 - o, r), D['accent'], 0.35)
    p.paint(rr(W2, H2, o, o, W2 - o, H2 - o, r), '#FFFFFF')
    p.paint(ring(W2, H2, o, o, W2 - o, H2 - o, r, s), D['accent'])
    t.part('field-focus', p, (r + o,) * 4, 2)
    w = h = S(2 * 5 + 1)
    p = Pic(w, h)
    p.paint(ring(w, h, 0, 0, w, h, S(5), S(2)), D['accent'], 0.6)
    t.part('focus', p, (S(5),) * 4, 2)
    for kind in ('check', 'radio'):
        for on in (0, 1):
            for hov in (0, 1):
                w = h = S(15)
                p = Pic(w, h)
                body = rr(w, h, 0, 0, w, h, S(3)) if kind == 'check' else disc(w, h, w / 2, h / 2, w / 2)
                paint_grad(p, body, vgrad(w, h, '#FFFFFF' if hov else '#FBFCFD', '#DCE2EA' if hov else '#D3D9E2'))
                edge = ring(w, h, 0, 0, w, h, S(3), s) if kind == 'check' else \
                    np.clip(body - disc(w, h, w / 2, h / 2, w / 2 - s), 0, 1)
                p.paint(edge, '#5D7FB3' if hov else '#7D8693')
                if on and kind == 'check':
                    p.paint(lines(w, h, [[(3.5 * s, 7.6 * s), (6.2 * s, 10.4 * s), (11.6 * s, 4.4 * s)]], 2.1 * s),
                            D['accent'])
                elif on:
                    p.paint(disc(w, h, w / 2, h / 2, S(3.5)), D['accent'])
                t.part('%s-%s%s' % (kind, 'on' if on else 'off', '-hover' if hov else ''), p)
    for name, top, bot, edge in (('scroll-track', '#D3D8DF', '#E3E7EC', '#B5BCC6'),
                                 ('scroll-thumb', '#FBFCFD', '#CDD4DE', '#7D8693'),
                                 ('scroll-thumb-hover', '#FFFFFF', '#DCE4EF', '#5D7FB3')):
        w, h = S(12), S(13)
        p = Pic(w, h)
        body = rr(w, h, 0, 0, w, h, S(3))
        paint_grad(p, body, vgrad(w, h, top, bot))
        p.paint(ring(w, h, 0, 0, w, h, S(3), s), edge)
        t.part(name, p, (S(3), S(4), S(3), S(4)))
    for name, top, bot in (('slider-track', '#C9CFD8', '#DDE1E7'), ('slider-fill', '#6E95D2', '#3B6DB4'),
                           ('progress-track', '#D3D8DF', '#E6E9EE'), ('progress-fill', '#6E95D2', '#3B6DB4')):
        h = S(6) if name.startswith('slider') else S(12)
        w = h + s
        p = Pic(w, h)
        body = rr(w, h, 0, 0, w, h, h // 3)
        paint_grad(p, body, vgrad(w, h, top, bot))
        p.paint(ring(w, h, 0, 0, w, h, h // 3, s), '#7D8693', 0.6)
        t.part(name, p, (h // 2, 0, h // 2, 0))
    for hov in (0, 1):
        w, h = S(12), S(18)
        p = Pic(w, h)
        body = rr(w, h, 0, 0, w, h, S(3))
        paint_grad(p, body, vgrad(w, h, '#FFFFFF' if hov else '#FBFCFD', '#D0D7E1'))
        p.paint(ring(w, h, 0, 0, w, h, S(3), s), '#5D7FB3' if hov else '#6A7584')
        p.paint(rect(w, h, S(5), S(5), S(7), S(13)), '#8B95A3')
        t.part('slider-knob-hover' if hov else 'slider-knob', p)
    w, h = S(9), S(24)
    p = Pic(w, h)
    p.paint(rect(w, h, 0, h - s, w, h), '#8B95A3')
    t.part('tab-bar', p, (S(4), 0, S(4), S(2)))
    for name, top, bot, joined in (('tab', '#D2D7DE', '#C3C9D2', False), ('tab-hover', '#E4E8EE', '#D2D8E0', False),
                                   ('tab-active', '#FBFCFD', D['window'], True)):
        w, h = S(9), S(22)
        p = Pic(w, h)
        body = np.clip(rr(w, h, 0, 0, w, h + S(4), S(4)), 0, 1)     # (rounded at the top only)
        paint_grad(p, body, vgrad(w, h, top, bot))
        p.paint(ring(w, h, 0, 0, w, h + S(4), S(4), s) * rect(w, h, 0, 0, w, h), '#8B95A3')
        if not joined:
            p.paint(rect(w, h, 0, h - s, w, h), '#8B95A3')
        t.part(name, p, (S(4),) * 4)
    for name, col in (('row-select', D['select']), ('row-hover', '#E6EBF2'), ('menu-select', D['accent'])):
        w = h = S(7)
        p = Pic(w, h)
        p.paint(rr(w, h, 0, 0, w, h, S(2)), col)
        t.part(name, p, (S(3),) * 4)
    return t


# ================================================================================================== the pointers
def pointer13(s):
    """a pointer of our own in the four colours: an arrow, its body orange, a black edge, a white highlight"""
    edge = ["##.........", "#O#........", "#OO#.......", "#OOO#......", "#OOOO#.....", "#OOOOO#....", "#OOOOOO#...",
            "#OOOOOOO#..", "#OOOO####..", "#O##OO#....", "##..#OO#...", "....#OO#...", ".....#OO#..", ".....####.."]
    p = PX(16, 16)
    for y, row in enumerate(edge):
        for x, ch in enumerate(row):
            if ch == '#':
                p.p(x, y, K13)
            elif ch == 'O':
                p.p(x, y, O13)
    for y in range(2, 7):               # (a white line down its left: the light on it)
        p.p(1, y, W13)
    return p.pic(s)


def pointer3(s):
    """a pointer of our own in the eight colours: a red arrow, a black edge, a light grey highlight"""
    edge = ["#..........", "##.........", "#R#........", "#RR#.......", "#RRR#......", "#RRRR#.....", "#RRRRR#....",
            "#RRRRRR#...", "#RRRRRRR#..", "#RRRR#####.", "#RR#RR#....", "#R#.#RR#...", "##..#RR#...", ".....#RR#..",
            ".....#RR#..", "......##..."]
    p = PX(16, 18)
    for y, row in enumerate(edge):
        for x, ch in enumerate(row):
            if ch == '#':
                p.p(x, y, K3)
            elif ch == 'R':
                p.p(x, y, RD3)
    for y in range(3, 8):
        p.p(1, y, LG3)
    return p.pic(s)


# ================================================================================================== the wallpapers
def wall3(path):
    """WB 3.x's backdrop: the grey with a fine pattern of our own (a lighter and a darker dot, staggered)"""
    w = h = 8
    a = np.zeros((h, w, 3))
    a[:, :] = rgb('#999999')
    for y in range(h):
        for x in range(w):
            if (x, y) in ((1, 1), (5, 5)):
                a[y, x] = rgb('#A3A3A3')
            elif (x, y) in ((5, 1), (1, 5)):
                a[y, x] = rgb('#909090')
    save_rgb(a, path)


# ================================================================================================== the theme files
_FONT8 = ['font-ui classic 8', 'font-bold classic 8', 'font-title classic 8', 'font-mono classic 8',
          'font-small classic 8', 'font-head classic 8', 'font-italic classic 8', 'size-fixed yes']
THEMES = {
    'wb13': dict(fn=wb13, title='WB 1.3', dark='no', gamma=10, colours=dict(
        desktop=B13, window=B13, text=W13, **{'text-dim': '#BCD4F0'}, accent=O13,
        **{'accent-text': K13, 'select-text': K13, 'field-text': W13, 'panel-text': B13, 'title-active': W13,
           'title-inactive': W13, 'title-text': B13, 'title-text-inactive': B13},
        select=O13, field=B13, border=K13, panel=W13, danger=O13, ok=W13, warn=O13, shadow=K13, group=B13),
        metrics=['radius 0', 'border 1', 'scrollbar 3',
                 'frame 2 11 16 2', 'title 11', 'corners 0 0', 'title-centre no', 'title-pad 4',
                 'gadget close left 1', 'gadget front right 38', 'gadget back right 19', 'gadget-y 1',
                 'gadget-gap 0', 'title-band 2 8', 'title-textbg yes', 'default-text text',
                 '', '# the look this theme is drawn for (a user\'s own lines win)',
                 'scroll-arrows yes', 'title-height 11', 'panel-height 11', 'menu-row 10',
                 '', '# suggested, never set by the theme: zenith-look\'s Themes page writes them on a click',
                 'suggest panel-menus held', 'suggest panel-title Zenith Workbench'],
        fonts=_FONT8,
        term=dict(palette=[B13, '#FF4422', '#44CC44', O13, '#99BBFF', '#CC44CC', '#44CCCC', W13,
                           K13, '#FF7755', '#88EE88', '#FFAA44', '#CCDDFF', '#EE88EE', '#88EEEE', W13],
                  cursor=O13, select=O13, font='classic 8'),
        syntax=dict(keyword=O13, type=W13, comment=K13, string='#FFCC88', number=O13, preproc=O13, special=W13,
                    add=W13, delete=O13, line='#004A96', gutter=K13),
        pointer_fn=pointer13, hot=(0, 0), wallpaper=None,
        classic=[B13, W13, K13, O13, B13, W13, K13, O13, W13, O13, W13, O13, B13, O13, W13, K13]),
    'wb3': dict(fn=wb3, title='WB 3.x', dark='no', gamma=10, colours=dict(
        desktop='#999999', window=G3, text=K3, **{'text-dim': '#383838'}, accent=BL3,
        **{'accent-text': K3, 'select-text': K3, 'field-text': K3, 'panel-text': K3, 'title-active': BL3,
           'title-inactive': G3, 'title-text': K3, 'title-text-inactive': K3},
        select=BL3, field=G3, border=K3, panel=W3, danger=RD3, ok='#336633', warn=BR3, shadow=K3, group=G3),
        metrics=['radius 0', 'border 1', 'scrollbar 3',
                 'frame 4 11 18 2', 'title 11', 'corners 0 0', 'title-centre no', 'title-pad 4',
                 'gadget close left 1', 'gadget zoom right 46', 'gadget depth right 23', 'gadget-y 1',
                 'gadget-gap 0', 'title-band 2 8',
                 '', '# the look this theme is drawn for (a user\'s own lines win)',
                 'scroll-arrows yes', 'title-height 11', 'panel-height 11', 'menu-row 10',
                 'background-menu #FFFFFF',
                 '', '# suggested, never set by the theme: zenith-look\'s Themes page writes them on a click',
                 'suggest panel-menus held', 'suggest panel-title Zenith Workbench'],
        fonts=_FONT8,
        term=dict(palette=[G3, '#AA2211', '#226622', '#664411', '#223377', '#773377', '#225566', K3,
                           '#333333', '#991100', '#115511', '#553300', '#112266', '#662266', '#114455', W3],
                  cursor=BL3, select=BL3, font='classic 8'),
        syntax=dict(keyword='#223388', type='#663388', comment=DG3, string='#225522', number='#884422',
                    preproc='#992211', special='#225566', add='#225522', delete='#992211', line='#B8B8B8',
                    gutter=DG3),
        pointer_fn=pointer3, hot=(0, 0), wallpaper='wallpaper tile wallpaper.png', wall_fn=wall3,
        classic=[G3, K3, W3, BL3, DG3, LG3, BR3, RD3, G3, RD3, '#336633', BR3, BL3, '#884488', '#226677', K3]),
    'wb4': dict(fn=wb4, title='WB 4.x', dark='no', gamma=13, colours=dict(
        desktop=F4['desktop'], window=F4['window'], text=F4['text'], **{'text-dim': F4['dim']},
        accent=F4['accent'],
        **{'accent-text': F4['accent_text'], 'select-text': F4['select_text'], 'field-text': F4['text'],
           'panel-text': F4['text'], 'title-active': F4['ta1'], 'title-inactive': F4['ti1'],
           'title-text': F4['ttext_a'], 'title-text-inactive': F4['ttext_i']},
        select=F4['select'], field=F4['field'], border=F4['border'], panel=F4['panel'], danger='#C8423A',
        ok='#3E8E4E', warn='#D08A1E', shadow='#1A2333', group='#E4E4E4'),
        metrics=['radius 3', 'border 1',
                 'frame 6 24 12 6', 'title 24', 'corners 5 0', 'title-centre yes', 'title-pad 6',
                 'gadget close left 6', 'gadget depth right 22', 'gadget zoom right 42', 'gadget iconify right 62',
                 'gadget-y 3', 'gadget-gap 2', 'title-band 6 18', 'menu-text accent',
                 '', '# the look this theme is drawn for (a user\'s own lines win)',
                 'scroll-arrows yes', 'title-height 24', 'background-panel gradient #F6F6F6 #D6D6D6'],
        fonts=['font-ui go 13', 'font-bold go-medium 13', 'font-title go-medium 13', 'font-mono go-mono 13',
               'font-small go 11', 'font-head go-medium 17', 'font-italic go-italic 13'],
        term=dict(palette=['#1B2230', '#E0605A', '#6CC070', '#E8C25A', '#6C9BE0', '#C282D8', '#5CC0CC', '#D8DDE4',
                           '#5A6475', '#FF8A84', '#98E09A', '#FFDE88', '#9CC0FF', '#E0A8F0', '#8CE0EA', '#FFFFFF'],
                  cursor='#86A3CF', select='#3B5A8A', font='go-mono 13'),
        syntax=dict(keyword='#2D558F', type='#7A3A9A', comment='#7A828E', string='#2E7A3E', number='#A0581A',
                    preproc='#B0352C', special='#1E7480', add='#2E7A3E', delete='#B0352C', line='#EAF0F8',
                    gutter='#8B95A3'),
        pointer=('#1B2230', '#FFFFFF', '#1A2333'), hot=(2, 2),
        wallpaper='wallpaper gradient #4A6890 #8FA8C6 #C4CCD8',
        classic=[F4['window'], '#000000', '#FFFFFF', F4['accent'], '#8B95A3', '#B5BBC5', '#6B7E9C', '#FFFFFF',
                 F4['window'], '#C8423A', '#3E8E4E', '#D08A1E', F4['select'], '#7A3A9A', '#1E7480', '#15191E']),
}

PAL8 = {
    'wb13': (8, [([B13, W13], 120), ([K13, O13], 120), ([B13, '#BCD4F0'], 200)]),
    'wb3': (10, [(['#000000', '#383838', '#555555', '#777777', '#8C8C8C', '#999999', '#A6A6A6', '#AAAAAA', '#B8B8B8', '#CCCCCC',
                   '#FFFFFF'], 200), ([BL3, '#334488', '#223388'], 200), ([BR3, RD3, '#992211', '#336633'], 200)]),
    'wb4': (18, [(['#000000', '#0E1420', '#101010', '#2C3340', '#3A3A3A', '#4E4E4E', '#6E6E6E', '#8A8A8A', '#9C9C9C',
                   '#B8B8B8', '#CDCDCD', '#D9D9D9', '#DCDCDC', '#E4E4E4', '#E6E6E6', '#F1F1F1', '#FAFAFA', '#FFFFFF'], 24),
                 (['#1E3560', '#24477A', '#3B6DB4', '#4F79BD', '#7FA2D8', '#A9C2E6', '#E6EBF2'], 20),
                 (['#4A6890', '#5D7FA8', '#8FA8C6', '#C4CCD8'], 14),
                 (['#FFFFFF', '#C8423A'], 50), (['#FFFFFF', '#3E8E4E'], 60), (['#FFFFFF', '#D08A1E'], 60)]),
}
