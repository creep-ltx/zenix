#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Zenith's themes in the look of other classic desktops (docs/zenith-themes.md 7), drawn by tools/mkthemes.py:
W2K (Windows 2000: warm grey, two-pixel bevels, blue title gradients, the panel at the bottom), Platinum (Mac OS 8:
light grey, pinstriped title bars, rounded buttons), NeXTSTEP (black titles, four greys), CDE (the Unix workstations'
Motif: mitred bevels in blue-grey, a rose active frame), GEM (the Atari's:
black lines on white) Warp (OS/2 Warp 4: grey, a petrol title, notebook tabs of coloured paper) and
BeOS (a yellow tab as wide as its title over a grey frame). The look of each, drawn here from rectangles, lines and numbers:
no picture, icon, pointer, logo or font of Microsoft's, Apple's or anyone else's was copied, extracted or traced.
Pixel art drawn at 1x and doubled for 2x.

Not run on its own: tools/mkthemes.py imports it (THEMES, PAL8)."""
from mkthemes import Theme
from mkwbthemes import PX, put

K, W = '#000000', '#FFFFFF'


def mix(a, b, k):
    """the colour k (0 to 1) of the way from a to b"""
    pa, pb = (int(a[1:], 16), int(b[1:], 16))
    return '#%02X%02X%02X' % tuple(int((pa >> s & 255) * (1 - k) + (pb >> s & 255) * k + 0.5) for s in (16, 8, 0))


def cut(p, n=1):
    """n pixels of each corner, a staircase, see-through"""
    for y in range(n):
        for x in range(n - y):
            for px, py in ((x, y), (p.w - 1 - x, y), (x, p.h - 1 - y), (p.w - 1 - x, p.h - 1 - y)):
                p.a[py, px] = 0


def fills(t, s, cols):
    for name, col in cols:
        put(t, s, name, PX(3, 3, col), (1, 1, 1, 1))


# ================================================================================================== Windows 2000
WF, WS, WD, WB = '#D4D0C8', '#808080', '#404040', '#0A246A'     # the face, its shadow, the dark shadow, the blue
WA1, WI0, WI1, WT = '#A6CAF0', '#747474', '#C0C0C0', '#FFFFE1'  # the title gradients' ends, a tool tip


def edge2(p, x0, y0, x1, y1, how):
    """a two-pixel edge round [x0, x1) x [y0, y1): a button's (up), pressed (down), a field's (in), a window's (win)"""
    o_tl, o_br, i_tl, i_br = {'up': (W, WD, WF, WS), 'down': (WD, W, WS, WF), 'in': (WS, W, WD, WF),
                              'win': (WF, WD, W, WS)}[how]
    p.frame(x0, y0, x1, y1, o_tl, o_br)
    p.frame(x0 + 1, y0 + 1, x1 - 1, y1 - 1, i_tl, i_br)


def w2k(s):
    t = Theme('w2k', s)
    # the frame: borders 4 (a window's edge and two lines of the face), the title 18 high inside them with one line of
    # the face under it: a gradient from the left to the right in 64 steps, stretched with the window
    n = 64
    for act in (1, 0):
        p = PX(n + 8, 31, WF)
        edge2(p, 0, 0, n + 8, 31, 'win')
        a, b = (WB, WA1) if act else (WI0, WI1)
        for x in range(n + 2):
            p.r(3 + x, 3, 4 + x, 22, mix(a, b, min(max(x - 1, 0) / (n - 1), 1)))
        put(t, s, 'frame-active' if act else 'frame-inactive', p, (4, 23, 4, 4))
    # the gadgets, 16 x 14: small buttons with black glyphs, pressed a pixel down and right
    X = ["##....##", ".##..##.", "..####..", "...##...", "..####..", ".##..##.", "##....##"]

    def win(p, x0, y0, x1, y1, fill=None):      # (a little window: an outline, its top line double)
        if fill:
            p.r(x0, y0, x1, y1, fill)
        p.frame(x0, y0, x1, y1, K)
        p.r(x0, y0, x1, y0 + 2, K)
    glyphs = {
        'close': lambda p, o: p.bits(4 + o, 3 + o, X, K),
        'min': lambda p, o: p.r(4 + o, 9 + o, 10 + o, 11 + o, K),
        'zoom': lambda p, o: win(p, 3 + o, 2 + o, 12 + o, 11 + o),
        'iconify': lambda p, o: (p.frame(3 + o, 2 + o, 12 + o, 11 + o, K), p.r(5 + o, 7 + o, 9 + o, 9 + o, K)),
        'depth': lambda p, o: (win(p, 5 + o, 2 + o, 12 + o, 8 + o), win(p, 3 + o, 5 + o, 10 + o, 11 + o, WF)),
        'front': lambda p, o: (p.frame(3 + o, 2 + o, 9 + o, 7 + o, K), p.r(6 + o, 5 + o, 12 + o, 11 + o, K)),
        'back': lambda p, o: (p.frame(6 + o, 5 + o, 12 + o, 11 + o, K), p.r(3 + o, 2 + o, 9 + o, 7 + o, K)),
    }
    for g, draw in glyphs.items():
        for st in ('n', 'p'):
            p = PX(16, 14, WF)
            edge2(p, 0, 0, 16, 14, 'up' if st == 'n' else 'down')
            draw(p, 0 if st == 'n' else 1)
            put(t, s, 'gad-%s-%s' % (g, st), p)

    def box(name, face, how, outline=False):
        z = 7 if outline else 5
        p = PX(z, z, face)
        if outline:
            p.frame(0, 0, z, z, K)
            edge2(p, 1, 1, z - 1, z - 1, how)
        else:
            edge2(p, 0, 0, z, z, how)
        put(t, s, name, p, ((3 if outline else 2),) * 4)
    LF = '#DEDBD5'                      # (the face a little lighter: under the pointer)
    for name, face, how in (('button-normal', WF, 'up'), ('button-hover', LF, 'up'), ('button-pressed', WF, 'down'),
                            ('button-disabled', WF, 'up'), ('field', W, 'in'), ('field-disabled', WF, 'in'),
                            ('field-focus', W, 'in'), ('list', W, 'in'), ('menu', WF, 'win'),
                            ('scroll-thumb', WF, 'win'), ('scroll-thumb-hover', LF, 'win')):
        box(name, face, how)
    for name, face, how in (('default', WF, 'up'), ('default-hover', LF, 'up'), ('default-pressed', WF, 'down')):
        box(name, face, how, True)
    fills(t, s, (('scroll-track', '#EAE8E3'), ('row-select', WB), ('row-hover', '#E6EAF2'), ('menu-select', WB)))
    for name, face in (('progress-track', WF), ('progress-fill', WB)):
        p = PX(3, 3, face)
        p.frame(0, 0, 3, 3, WS, W)
        put(t, s, name, p, (1, 1, 1, 1))
    p = PX(3, 3, WT)
    p.frame(0, 0, 3, 3, K)
    put(t, s, 'tooltip', p, (1, 1, 1, 1))
    p = PX(5, 5, WF)                    # the group: an etched line
    p.frame(0, 0, 5, 5, WS, W)
    p.frame(1, 1, 4, 4, W, WS)
    put(t, s, 'group', p, (2, 2, 2, 2))
    p = PX(3, 3)
    p.frame(0, 0, 3, 3, K)
    put(t, s, 'focus', p, (1, 1, 1, 1), 1)
    # the slider: a thin sunken channel, a knob with its point down
    for name, face in (('slider-track', WF), ('slider-fill', WB)):
        p = PX(5, 5, face)
        edge2(p, 0, 0, 5, 5, 'in')
        put(t, s, name, p, (2, 2, 2, 2))
    for name, face in (('slider-knob', WF), ('slider-knob-hover', LF)):
        p = PX(11, 19)
        for y in range(19):
            i = max(0, y - 13)          # (the point: a pixel in from each side a row)
            p.r(i, y, 11 - i, y + 1, WD)
            if i < 5:
                p.r(i, y, 10 - i, y + 1, WS)
                p.r(i, y, i + 1, y + 1, W)
            if i < 4:
                p.r(i + 1, y, 9 - i, y + 1, face)
        p.r(0, 0, 10, 1, W)
        put(t, s, name, p)
    tick = ["......#", ".....##", "#...###", "##.###.", "#####..", ".###...", "..#...."]
    ro = ["....####....", "..##....##..", ".#........#.", ".#........#.", "#..........#", "#..........#",
          "#..........#", "#..........#", ".#........#.", ".#........#.", "..##....##..", "....####...."]
    ri = ["............", "....####....", "..##....##..", "..#......#..", ".#........#.", ".#........#.",
          ".#........#.", ".#........#.", "..#......#..", "..##....##..", "....####....", "............"]
    for on in (0, 1):
        for hov in (0, 1):
            nm = '%s%s' % ('on' if on else 'off', '-hover' if hov else '')
            face = '#EEF2FA' if hov else W
            p = PX(13, 13, face)
            edge2(p, 0, 0, 13, 13, 'in')
            if on:
                p.bits(3, 3, tick, K)
            put(t, s, 'check-' + nm, p)
            p = PX(12, 12)
            for y in range(12):         # (two rings: dark at the top left of the falling diagonal, light under it)
                for x in range(12):
                    tl = x + y < 11
                    if ro[y][x] == '#':
                        p.p(x, y, WS if tl else W)
                    elif ri[y][x] == '#':
                        p.p(x, y, WD if tl else WF)
                    elif (x - 5.5) ** 2 + (y - 5.5) ** 2 < 20.5:
                        p.p(x, y, face)
            if on:
                p.bits(4, 4, [".##.", "####", "####", ".##."], K)
            put(t, s, 'radio-' + nm, p)
    # tabs: raised, their top corners cut; the chosen one joined to its page
    p = PX(5, 13)
    p.r(0, -1, 5, 0, W)
    put(t, s, 'tab-bar', p, (2, 0, 2, 2))
    for name, face, joined in (('tab', WF, False), ('tab-hover', LF, False), ('tab-active', WF, True)):
        p = PX(9, 12)
        p.r(0, 2, 9, 12, face)
        p.r(1, 1, 8, 2, face)
        p.r(2, 0, 7, 1, W)
        p.p(1, 1, W)
        p.r(0, 2, 1, 12, W)
        p.r(7, 2, 8, 12, WS)
        p.r(8, 2, 9, 12, WD)
        p.p(7, 1, WD)
        if not joined:
            p.r(0, -1, 9, 0, W)
        put(t, s, name, p, (3, 3, 3, 2))
    return t


# ================================================================================================== Mac OS 8
PF, PD, PL, PM, PS, PB = '#DDDDDD', '#CCCCCC', '#EEEEEE', '#999999', '#777777', '#333399'
PV = ('#CCCCFF', '#9999FF', '#6666CC', '#333366')       # the lavender of thumbs, bars and knobs, light to dark


def platinum(s):
    t = Theme('platinum', s)
    # the frame: a black outline, a light line inside it, the darker grey, a shadow line and a black line round the
    # inside; six pinstripes along an active title (the title on its own fill: title-textbg), only between the
    # gadgets (the picture's middle: its sides are wide); an inactive one plain
    for act in (1, 0):
        o, f = (K, PD) if act else (PS, PF)
        n = 23 + 5 + 41
        p = PX(n, 31, f)
        p.frame(0, 0, n, 31, o)
        p.frame(1, 1, n - 1, 30, W if act else PL, PM if act else PD)
        if act:
            for y in range(5, 17, 2):
                p.r(23, y, n - 41, y + 1, W)
                p.r(23, y + 1, n - 41, y + 2, PS)
        p.frame(4, 20, n - 4, 27, PM if act else PD, W if act else PL)
        p.frame(5, 21, n - 5, 26, o)
        put(t, s, 'frame-active' if act else 'frame-inactive', p, (23, 22, 41, 6))
    # the gadgets: 13 x 13 boxes in a hollow, shaded from the top left, two see-through pixels at each side
    glyphs = {'close': lambda p: None,
              'zoom': lambda p: p.frame(3, 1, 10, 8, K),
              'min': lambda p: (p.r(4, 5, 13, 6, K), p.r(4, 7, 13, 8, K)),
              'iconify': lambda p: p.r(4, 8, 9, 11, K),
              'depth': lambda p: (p.frame(5, 3, 10, 8, K), p.frame(7, 5, 12, 10, K)),
              'front': lambda p: (p.frame(5, 3, 10, 8, K), p.r(7, 5, 12, 10, K)),
              'back': lambda p: (p.frame(7, 5, 12, 10, K), p.r(5, 3, 10, 8, K))}
    for g, draw in glyphs.items():
        for st in ('n', 'p'):
            p = PX(17, 13)
            p.frame(2, 0, 15, 13, PM, W)
            p.frame(3, 1, 14, 12, K)
            for y in range(9):
                for x in range(9):
                    k = (x + y) / 16
                    p.p(4 + x, 2 + y, mix(PM, PL, k) if st == 'n' else mix('#555555', PM, k))
            draw(p)
            put(t, s, 'gad-%s-%s' % (g, st), p)

    def button(p, x0, y0, x1, y1, face, light, dark, edge=K):
        """a rounded button: an outline with its corners cut, a light and a dark line inside it"""
        p.r(x0 + 1, y0, x1 - 1, y1, edge)
        p.r(x0, y0 + 1, x1, y1 - 1, edge)
        p.r(x0 + 1, y0 + 1, x1 - 1, y1 - 1, face)
        for x, y in ((x0 + 1, y0 + 1), (x1 - 2, y0 + 1), (x0 + 1, y1 - 2), (x1 - 2, y1 - 2)):
            p.p(x, y, edge)
        p.r(x0 + 2, y0 + 1, x1 - 2, y0 + 2, light)
        p.r(x0 + 1, y0 + 2, x0 + 2, y1 - 2, light)
        p.r(x0 + 2, y1 - 2, x1 - 2, y1 - 1, dark)
        p.r(x1 - 2, y0 + 2, x1 - 1, y1 - 2, dark)
    for name, face, light, dark, edge in (
            ('button-normal', PF, W, PM, K), ('button-hover', PL, W, PM, K), ('button-pressed', '#888888', '#666666', PM, K),
            ('button-disabled', PF, PF, PF, PM)):
        p = PX(9, 9)
        button(p, 0, 0, 9, 9, face, light, dark, edge)
        put(t, s, name, p, (4, 4, 4, 4))
    for name, face, light, dark in (('default', PF, W, PM), ('default-hover', PL, W, PM),
                                    ('default-pressed', '#888888', '#666666', PM)):
        p = PX(13, 13)                  # (the ring round the button Return works)
        button(p, 0, 0, 13, 13, PD, PD, PD)
        button(p, 2, 2, 11, 11, face, light, dark)
        put(t, s, name, p, (6, 6, 6, 6))
    for name, face, o, tl, br in (('field', W, K, PM, W), ('field-disabled', PL, PM, PD, W), ('list', W, K, PM, W)):
        p = PX(5, 5, face)
        p.frame(0, 0, 5, 5, tl, br)
        p.frame(1, 1, 4, 4, o)
        put(t, s, name, p, (2, 2, 2, 2))
    p = PX(5, 5, W)
    p.frame(0, 0, 5, 5, PB)
    p.frame(1, 1, 4, 4, PB)
    put(t, s, 'field-focus', p, (2, 2, 2, 2))
    p = PX(5, 5, PF)
    p.frame(0, 0, 5, 5, K)
    p.frame(1, 1, 4, 4, W, PM)
    put(t, s, 'menu', p, (2, 2, 2, 2))
    p = PX(5, 5, PF)                    # the group: an etched line
    p.frame(0, 0, 5, 5, PM, W)
    p.frame(1, 1, 4, 4, W, PM)
    put(t, s, 'group', p, (2, 2, 2, 2))
    p = PX(5, 5)
    p.frame(0, 0, 5, 5, PB)
    p.frame(1, 1, 4, 4, PV[1])
    put(t, s, 'focus', p, (2, 2, 2, 2), 2)
    p = PX(3, 3, '#FFFFCC')
    p.frame(0, 0, 3, 3, K)
    put(t, s, 'tooltip', p, (1, 1, 1, 1))
    # the bars: a grey hollow, a lavender thumb; the progress bar the same, shaded across
    for name in ('scroll-track', 'progress-track'):
        p = PX(5, 5, '#AAAAAA')
        p.frame(0, 0, 5, 5, K)
        p.frame(1, 1, 4, 4, PS, PD)
        put(t, s, name, p, (2, 2, 2, 2))
    for name, face in (('scroll-thumb', PV[1]), ('scroll-thumb-hover', '#B3B3FF')):
        p = PX(5, 5, face)
        p.frame(0, 0, 5, 5, K)
        p.frame(1, 1, 4, 4, PV[0], PV[2])
        put(t, s, name, p, (2, 2, 2, 2))
    p = PX(3, 12, PV[1])
    for y, c in enumerate((K, PV[2], PV[1], PV[0], W, W, PV[0], PV[1], PV[1], PV[2], PV[3], K)):
        p.r(0, y, 3, y + 1, c)
    p.r(0, 0, 1, 12, K)
    p.r(2, 0, 3, 12, K)
    put(t, s, 'progress-fill', p, (1, 5, 1, 5))
    for name, face in (('slider-track', '#AAAAAA'), ('slider-fill', PV[1])):
        p = PX(7, 7, face)
        p.frame(0, 0, 7, 7, K)
        p.frame(1, 1, 6, 6, PS if face == '#AAAAAA' else PV[0], PD if face == '#AAAAAA' else PV[2])
        cut(p)
        put(t, s, name, p, (3, 3, 3, 3))
    for name, face in (('slider-knob', PV[1]), ('slider-knob-hover', '#B3B3FF')):
        p = PX(13, 15)
        button(p, 0, 0, 13, 15, face, PV[0], PV[2])
        for x in (4, 6, 8):
            p.r(x, 4, x + 1, 11, PV[3])
        put(t, s, name, p)
    tick = ["........##", ".......##.", "......##..", "#....##...", "##..##....", ".####.....", "..##......"]
    ro = ["....####....", "..##....##..", ".#........#.", ".#........#.", "#..........#", "#..........#",
          "#..........#", "#..........#", ".#........#.", ".#........#.", "..##....##..", "....####...."]
    for on in (0, 1):
        for hov in (0, 1):
            nm = '%s%s' % ('on' if on else 'off', '-hover' if hov else '')
            face = PL if hov else PF
            p = PX(14, 13)
            p.r(0, 1, 12, 13, face)
            p.frame(0, 1, 12, 13, K)
            p.frame(1, 2, 11, 12, W, PM)
            if on:
                p.bits(3, 2, tick, K)
            put(t, s, 'check-' + nm, p)
            p = PX(12, 12)
            for y in range(12):
                for x in range(12):
                    if ro[y][x] == '#':
                        p.p(x, y, K)
                    elif (x - 5.5) ** 2 + (y - 5.5) ** 2 < 28:
                        edge = (x - 5.5) ** 2 + (y - 5.5) ** 2 > 17
                        p.p(x, y, (W if x + y < 11 else PM) if edge else face)
            if on:
                p.bits(4, 4, [".##.", "####", "####", ".##."], K)
            put(t, s, 'radio-' + nm, p)
    # tabs: rounded at the top; the chosen one the window's grey and joined to its page, the others darker
    p = PX(5, 13)
    p.r(0, -1, 5, 0, K)
    put(t, s, 'tab-bar', p, (2, 0, 2, 2))
    for name, face, joined in (('tab', '#BBBBBB', False), ('tab-hover', PD, False), ('tab-active', PF, True)):
        p = PX(11, 12, face)
        p.frame(0, 0, 11, 13, K)
        p.r(1, 1, 10, 2, W)
        p.r(1, 1, 2, 12, W)
        p.r(9, 2, 10, 12, PM)
        for x in (0, 1, 9, 10):         # (its top corners round: a pixel, then two)
            p.a[0, x] = 0
        p.a[1, 0] = p.a[1, 10] = 0
        for x in (1, 9):
            p.p(x, 1, K)
        if not joined:
            p.r(0, -1, 11, 0, K)
        put(t, s, name, p, (4, 4, 4, 2))
    fills(t, s, (('row-select', PV[0]), ('row-hover', PL), ('menu-select', PB)))
    return t


# ================================================================================================== the theme files
# ================================================================================================== NeXTSTEP
NG, ND = '#AAAAAA', '#555555'           # the light and the dark grey: with black and white all the colours it has


def nxup(p, x0, y0, x1, y1, face=NG):
    """raised: white at the top left, black at the bottom right with a dark line inside it"""
    p.r(x0, y0, x1, y1, face)
    p.frame(x0, y0, x1, y1, W, K)
    p.r(x0 + 1, y1 - 2, x1 - 1, y1 - 1, ND)
    p.r(x1 - 2, y0 + 1, x1 - 1, y1 - 1, ND)


def nxin(p, x0, y0, x1, y1, face=W):
    """sunken: dark, then black at the top left, white and light at the bottom right"""
    p.r(x0, y0, x1, y1, face)
    p.frame(x0, y0, x1, y1, ND, W)
    p.frame(x0 + 1, y0 + 1, x1 - 1, y1 - 1, K, NG)


def nextstep(s):
    t = Theme('nextstep', s)
    # the frame: a black line round it, the title bar raised in black (light grey when inactive), and the bar at the
    # bottom the window is sized by, its two ends parted off
    for act in (1, 0):
        n, h = 30 + 5 + 30, 23 + 5 + 9
        p = PX(n, h, NG)
        p.frame(0, 0, n, h, K)
        p.r(1, 1, n - 1, 22, K if act else NG)
        p.frame(1, 1, n - 1, 22, NG if act else W, ND)
        p.r(1, 22, n - 1, 23, K)
        p.r(1, h - 9, n - 1, h - 8, K)
        p.frame(1, h - 8, n - 1, h - 1, W, ND)
        for x in (29, n - 31):
            p.r(x, h - 7, x + 1, h - 2, ND)
            p.r(x + 1, h - 7, x + 2, h - 2, W)
        put(t, s, 'frame-active' if act else 'frame-inactive', p, (31, 23, 31, 9))
    # the gadgets: 15 x 15 raised boxes with small dark glyphs, white ones pressed
    X = ["##...##", "###.###", ".#####.", "..###..", ".#####.", "###.###", "##...##"]
    glyphs = {
        'close': lambda p, c: p.bits(4, 4, X, c),
        'min': lambda p, c: (p.frame(3, 3, 12, 12, c), p.r(3, 3, 12, 6, c)),
        'zoom': lambda p, c: (p.frame(3, 3, 12, 12, c), p.r(3, 3, 9, 4, c), p.frame(3, 3, 9, 9, c)),
        'iconify': lambda p, c: p.frame(5, 5, 10, 10, c),
        'depth': lambda p, c: (p.frame(3, 3, 9, 9, c), p.frame(6, 6, 12, 12, c)),
        'front': lambda p, c: (p.frame(3, 3, 9, 9, c), p.r(6, 6, 12, 12, c)),
        'back': lambda p, c: (p.frame(6, 6, 12, 12, c), p.r(3, 3, 9, 9, c)),
    }
    for g, draw in glyphs.items():
        for st in ('n', 'p'):
            p = PX(15, 15)
            nxup(p, 0, 0, 15, 15)
            if st == 'p':
                nxin(p, 0, 0, 15, 15, ND)
            draw(p, K if st == 'n' else W)
            put(t, s, 'gad-%s-%s' % (g, st), p)
    p5 = (2, 2, 2, 2)
    for name, face, up in (('button-normal', NG, 1), ('button-hover', NG, 1), ('button-pressed', W, 0),
                           ('button-disabled', NG, 1), ('menu', NG, 1), ('scroll-thumb', NG, 1),
                           ('scroll-thumb-hover', NG, 1), ('field', W, 0), ('field-focus', W, 0), ('list', W, 0),
                           ('field-disabled', NG, 0)):
        p = PX(5, 5)
        (nxup if up else nxin)(p, 0, 0, 5, 5, face)
        put(t, s, name, p, p5)
    # the default button: the mark of the Return key at its right end
    ret = ["......##", "......##", "..#...##", ".#######", "########", ".#######", "..#....."]
    for name, face in (('default', NG), ('default-hover', NG), ('default-pressed', W)):
        p = PX(20, 13)
        (nxup if face == NG else nxin)(p, 0, 0, 20, 13, face)
        p.bits(8, 3, ret, '#666666')
        put(t, s, name, p, (3, 3, 14, 9))
    fills(t, s, (('scroll-track', '#808080'), ('row-select', NG), ('row-hover', '#D8D8D8'), ('menu-select', W),
                 ('progress-fill', ND)))
    p = PX(3, 3, '#808080')
    p.frame(0, 0, 3, 3, K, W)
    put(t, s, 'progress-track', p, (1, 1, 1, 1))
    p = PX(3, 3, W)
    p.frame(0, 0, 3, 3, K)
    put(t, s, 'tooltip', p, (1, 1, 1, 1))
    p = PX(5, 5, NG)                    # the group: an etched line
    p.frame(0, 0, 5, 5, ND, W)
    p.frame(1, 1, 4, 4, W, ND)
    put(t, s, 'group', p, p5)
    p = PX(3, 3)
    p.frame(0, 0, 3, 3, K)
    put(t, s, 'focus', p, (1, 1, 1, 1), 1)
    for name, face in (('slider-track', '#808080'), ('slider-fill', '#808080')):
        p = PX(5, 5, face)
        p.frame(0, 0, 5, 5, K, W)
        put(t, s, name, p, p5)
    for name in ('slider-knob', 'slider-knob-hover'):
        p = PX(19, 15)
        nxup(p, 0, 0, 19, 15)
        for x in range(6, 12):          # (its dimple)
            for y in range(4, 10):
                d = (x - 8.5) ** 2 + (y - 6.5) ** 2
                if d < 8.6:
                    p.p(x, y, (K if x + y < 15 else W) if d > 4 else ND if x + y < 15 else NG)
        put(t, s, name, p)
    tick = ["........#", ".......#.", "......##.", "#....##..", "##..##...", ".####....", "..##....."]
    ro = ["....####....", "..##....##..", ".#........#.", ".#........#.", "#..........#", "#..........#",
          "#..........#", "#..........#", ".#........#.", ".#........#.", "..##....##..", "....####...."]
    for on in (0, 1):
        for hov in (0, 1):
            nm = '%s%s' % ('on' if on else 'off', '-hover' if hov else '')
            p = PX(14, 14)
            nxup(p, 0, 0, 14, 14)
            if on:
                p.bits(2, 3, tick, W)
                p.bits(2, 2, tick, K)
            put(t, s, 'check-' + nm, p)
            p = PX(12, 12)
            for y in range(12):
                for x in range(12):
                    d = (x - 5.5) ** 2 + (y - 5.5) ** 2
                    if ro[y][x] == '#':
                        p.p(x, y, ND if x + y < 11 else W)
                    elif d < 28:
                        p.p(x, y, (K if x + y < 11 else NG) if d > 17 else W if on and d < 9 else NG)
            put(t, s, 'radio-' + nm, p)
    # tabs: raised, their top corners cut; the chosen one joined to its page
    p = PX(5, 13)
    p.r(0, -1, 5, 0, W)
    put(t, s, 'tab-bar', p, (2, 0, 2, 2))
    for name, face, joined in (('tab', '#808080', False), ('tab-hover', '#999999', False), ('tab-active', NG, True)):
        p = PX(9, 12, face)
        p.r(0, 0, 9, 1, W)
        p.r(0, 0, 1, 12, W)
        p.r(7, 1, 8, 12, ND)
        p.r(8, 1, 9, 12, K)
        p.a[0, 0] = p.a[0, 8] = p.a[0, 7] = p.a[1, 8] = 0
        if not joined:
            p.r(0, -1, 9, 0, W)
        put(t, s, name, p, (3, 3, 3, 2))
    return t


# ================================================================================================== CDE
CF, CL, CD, CA, CAL, CAD = '#AEB2C3', '#DCDEE5', '#5D6069', '#B24D7A', '#E0A9C1', '#5E2540'  # the face and its two
                                        # edges, the active window's colour and its two
CT, CTR = '#C6C9D6', '#9094A6'          # a field's face, a scroll bar's channel


def motif(p, x0, y0, x1, y1, face, up=True, l=CL, d=CD, n=2):
    """a face with n lines of edge, mitred: light at the top left and dark at the bottom right, or the other way"""
    p.r(x0, y0, x1, y1, face)
    for i in range(n):
        p.frame(x0 + i, y0 + i, x1 - i, y1 - i, l if up else d, d if up else l)


def cde(s):
    t = Theme('cde', s)
    # the frame: a raised border 6 wide, sunken again round the inside, each corner's piece parted off by a notch 26 from
    # the corner; the title bar and its gadgets raised in the same colour
    for act in (1, 0):
        f, l, d = (CA, CAL, CAD) if act else (CF, CL, CD)
        n, h = 28 + 5 + 28, 28 + 5 + 28
        p = PX(n, h, f)
        motif(p, 0, 0, n, h, f, True, l, d)
        p.frame(5, 5, n - 5, h - 5, d, l)
        motif(p, 6, 6, n - 6, 26, f, True, l, d, 1)
        for a, b in ((26, l), (25, d)):
            for x in (a, n - 2 - a + (1 if b == l else -1) + 1):
                p.r(x, 1, x + 1, 5, b)
                p.r(x, h - 5, x + 1, h - 1, b)
            y = h - 2 - a + (1 if b == l else -1) + 1
            p.r(1, y, 5, y + 1, b)
            p.r(n - 5, y, n - 1, y + 1, b)
        put(t, s, 'frame-active' if act else 'frame-inactive', p, (28, 26, 28, 28))
    # the gadgets, 20 x 20 and part of the title bar: a bar for the window's menu (it closes), a small and a big square
    glyphs = {'close': (5, 8, 15, 12), 'min': (8, 8, 12, 12), 'zoom': (5, 5, 15, 15)}
    for g in ('close', 'min', 'zoom', 'iconify', 'depth', 'front', 'back'):
        for st in ('n', 'p'):
            p = PX(20, 20)
            up = st == 'n'
            motif(p, 0, 0, 20, 20, CF if up else CTR, up, CL, CD, 1)
            if g in glyphs:
                motif(p, *glyphs[g], CF if up else CTR, up, CL, CD, 1)
            elif g == 'iconify':
                motif(p, 7, 10, 13, 15, CF, up, CL, CD, 1)
            else:
                a, b = (4, 4, 12, 12), (8, 8, 16, 16)
                for q, fill in ((a, g == 'back'), (b, g == 'front')):
                    motif(p, *q, CD if fill else CF, True, CL, CD, 1)
            put(t, s, 'gad-%s-%s' % (g, st), p)
    p5 = (2, 2, 2, 2)
    for name, face, up in (('button-normal', CF, 1), ('button-hover', CF, 1), ('button-pressed', CTR, 0),
                           ('button-disabled', CF, 1), ('menu', CF, 1), ('scroll-thumb', CF, 1),
                           ('scroll-thumb-hover', CT, 1), ('field', CT, 0), ('field-focus', CT, 0), ('list', CT, 0),
                           ('field-disabled', CF, 0), ('scroll-track', CTR, 0), ('progress-track', CTR, 0),
                           ('slider-track', CTR, 0), ('slider-fill', CTR, 0)):
        p = PX(5, 5)
        motif(p, 0, 0, 5, 5, face, up)
        put(t, s, name, p, p5)
    for name, face, up in (('default', CF, 1), ('default-hover', CT, 1), ('default-pressed', CTR, 0)):
        p = PX(11, 11, CF)              # (the default button stands in a hollow of its own)
        p.frame(0, 0, 11, 11, CD, CL)
        motif(p, 3, 3, 8, 8, face, up)
        put(t, s, name, p, (5, 5, 5, 5))
    fills(t, s, (('row-select', CD), ('row-hover', CL), ('menu-select', CT), ('progress-fill', CA)))
    p = PX(5, 5, CT)                    # (a menu's chosen row is raised)
    motif(p, 0, 0, 5, 5, CD, True, CL, K)
    put(t, s, 'menu-select', p, p5)
    p = PX(3, 3, '#FFF7E9')
    p.frame(0, 0, 3, 3, K)
    put(t, s, 'tooltip', p, (1, 1, 1, 1))
    p = PX(5, 5, CF)
    p.frame(0, 0, 5, 5, CD, CL)
    p.frame(1, 1, 4, 4, CL, CD)
    put(t, s, 'group', p, p5)
    p = PX(3, 3)
    p.frame(0, 0, 3, 3, K)
    put(t, s, 'focus', p, (1, 1, 1, 1), 1)
    for name, face in (('slider-knob', CF), ('slider-knob-hover', CT)):
        p = PX(25, 15)
        motif(p, 0, 0, 25, 15, face)
        p.r(11, 2, 12, 13, CD)
        p.r(12, 2, 13, 13, CL)
        put(t, s, name, p)
    tick = ["........#", ".......##", "......##.", "#....##..", "##..##...", ".####....", "..##....."]
    for on in (0, 1):
        for hov in (0, 1):
            nm = '%s%s' % ('on' if on else 'off', '-hover' if hov else '')
            p = PX(13, 13)
            motif(p, 0, 0, 13, 13, CT if on or hov else CF, not on)
            if on:
                p.bits(2, 3, tick, K)
            put(t, s, 'check-' + nm, p)
            p = PX(13, 13)              # (Motif's radio button is a lozenge)
            for y in range(13):
                w = 6 - abs(6 - y)
                p.r(6 - w, y, 7 + w, y + 1, CA if on else CT if hov else CF)
                for i in (0, 1):
                    if w >= i:
                        a, b = (CL, CD) if (y < 6) != bool(on) else (CD, CL)
                        p.p(6 - w + i, y, CD if on and y < 6 else CL if not on and y < 7 else a if y < 6 else CD if not on else CL)
                        p.p(6 + w - i, y, CD if on and y < 6 else CL if not on and y < 6 else CD if not on else CL)
            put(t, s, 'radio-' + nm, p)
    p = PX(5, 13)
    p.r(0, -1, 5, 0, CL)
    put(t, s, 'tab-bar', p, (2, 0, 2, 2))
    for name, face, joined in (('tab', CTR, False), ('tab-hover', CT, False), ('tab-active', CF, True)):
        p = PX(11, 12, face)
        for i in (0, 1):
            p.r(i, i, 11 - i, i + 1, CL)
            p.r(i, i, i + 1, 12, CL)
            p.r(10 - i, i + 1, 11 - i, 12, CD)
        for x in (0, 1, 9, 10):
            p.a[0, x] = 0
        p.a[1, 0] = p.a[1, 10] = 0
        if not joined:
            p.r(0, -1, 11, 0, CL)
        put(t, s, name, p, (4, 3, 4, 2))
    return t


# ================================================================================================== GEM
def gem(s):
    t = Theme('gem', s)

    def box(p, x0, y0, x1, y1, face=W, line=K, n=1):
        p.r(x0, y0, x1, y1, line)
        p.r(x0 + n, y0 + n, x1 - n, y1 - n, face)
    # the frame: black lines on white; an active title lined across, the title on its own white
    for act in (1, 0):
        n, h = 22 + 8 + 22, 20 + 4 + 2
        p = PX(n, h, W)
        box(p, 0, 0, n, h)
        p.r(1, 18, n - 1, 19, K)
        if act:
            for y in range(3, 17, 2):   # (whole lines: the middle of a frame's picture is stretched)
                p.r(22, y, n - 22, y + 1, K)
        p.r(1, h - 2, n - 1, h - 1, K)
        p.r(n - 2, 1, n - 1, h - 1, K)
        put(t, s, 'frame-active' if act else 'frame-inactive', p, (22, 19, 22, 2))
    bow = ["#.......#", "##.....##", "#.#...#.#", "#..#.#..#", "#...#...#", "#..#.#..#", "#.#...#.#", "##.....##",
           "#.......#"]
    full = ["....#....", "...###...", "..#####..", ".#######.", "...###...", "...###...", "...###...", "...###...",
            "........."]
    glyphs = {
        'close': lambda p, c: p.bits(5, 4, bow, c),
        'zoom': lambda p, c: p.bits(5, 4, full, c),
        'min': lambda p, c: p.r(5, 11, 14, 13, c),
        'iconify': lambda p, c: p.r(7, 7, 12, 12, c),
        'depth': lambda p, c: (p.frame(5, 4, 11, 10, c), p.frame(8, 7, 14, 13, c)),
        'front': lambda p, c: (p.frame(5, 4, 11, 10, c), p.r(8, 7, 14, 13, c)),
        'back': lambda p, c: (p.frame(8, 7, 14, 13, c), p.r(5, 4, 11, 10, c)),
    }
    for g, draw in glyphs.items():
        for st in ('n', 'p'):
            p = PX(19, 17, W if st == 'n' else K)   # (a cell of the title bar with a line at each side)
            if g != 'close':
                p.r(0, 0, 1, 17, K)     # (close: the frame's own line is at its left)
            p.r(18, 0, 19, 17, K)
            draw(p, K if st == 'n' else W)
            put(t, s, 'gad-%s-%s' % (g, st), p)
    one, two = (1, 1, 1, 1), (2, 2, 2, 2)
    for name, face in (('button-normal', W), ('button-hover', W), ('button-pressed', '#BBBBBB'), ('field', W), ('list', W),
                       ('menu', W), ('tooltip', W), ('scroll-thumb', W), ('scroll-thumb-hover', W), ('progress-track', W),
                       ('slider-track', W), ('slider-fill', K)):
        p = PX(3, 3)
        box(p, 0, 0, 3, 3, face)
        put(t, s, name, p, one)
    for name in ('button-disabled', 'field-disabled'):
        p = PX(3, 3)
        box(p, 0, 0, 3, 3, W, '#888888')
        put(t, s, name, p, one)
    for name, face in (('default', W), ('default-hover', W), ('default-pressed', '#BBBBBB')):
        p = PX(7, 7)                    # (its line three thick)
        box(p, 0, 0, 7, 7, face, K, 3)
        put(t, s, name, p, (3, 3, 3, 3))
    p = PX(5, 5)
    box(p, 0, 0, 5, 5, W, K, 2)
    put(t, s, 'field-focus', p, two)
    p = PX(3, 3, W)
    p.frame(0, 0, 3, 3, K)
    put(t, s, 'group', p, one)
    p = PX(3, 3)
    p.frame(0, 0, 3, 3, K)
    put(t, s, 'focus', p, one, 2)
    fills(t, s, (('row-select', K), ('row-hover', '#CCCCCC'), ('menu-select', K), ('progress-fill', K),
                 ('scroll-track', '#AAAAAA')))
    for name in ('slider-knob', 'slider-knob-hover'):
        p = PX(13, 15)
        box(p, 0, 0, 13, 15)
        p.r(6, 3, 7, 12, K)
        put(t, s, name, p)
    ro = ["....####....", "..##....##..", ".#........#.", ".#........#.", "#..........#", "#..........#",
          "#..........#", "#..........#", ".#........#.", ".#........#.", "..##....##..", "....####...."]
    for on in (0, 1):
        for hov in (0, 1):
            nm = '%s%s' % ('on' if on else 'off', '-hover' if hov else '')
            p = PX(12, 12)
            box(p, 0, 0, 12, 12)
            if on:
                for i in range(12):
                    p.p(i, i, K)
                    p.p(11 - i, i, K)
            put(t, s, 'check-' + nm, p)
            p = PX(12, 12)
            for y in range(12):
                for x in range(12):
                    if ro[y][x] == '#':
                        p.p(x, y, K)
                    elif (x - 5.5) ** 2 + (y - 5.5) ** 2 < 28:
                        p.p(x, y, W)
            if on:
                p.bits(3, 3, [".####.", "######", "######", "######", "######", ".####."], K)
            put(t, s, 'radio-' + nm, p)
    p = PX(5, 13)
    p.r(0, -1, 5, 0, K)
    put(t, s, 'tab-bar', p, (2, 0, 2, 2))
    for name, face, joined in (('tab', '#CCCCCC', False), ('tab-hover', '#DDDDDD', False), ('tab-active', W, True)):
        p = PX(5, 12, face)
        p.frame(0, 0, 5, 13, K)
        if not joined:
            p.r(0, -1, 5, 0, K)
        put(t, s, name, p, (2, 2, 2, 2))
    return t


# ================================================================================================== Warp
OF, OL, OD, OT, OTL, OTD = '#CCCCCC', W, '#808080', '#0A5A78', '#5C9CB4', '#063848'     # the face and its edges, the
                                        # active title's colour and its two


def warp(s):
    t = Theme('warp', s)
    # the frame: a raised grey border 4 wide in a dark line; the title a sunken bar of its own up to the gadgets
    for act in (1, 0):
        n, h = 8 + 8 + 68, 25 + 4 + 5
        p = PX(n, h, OF)
        p.frame(0, 0, n, h, '#404040')
        p.frame(1, 1, n - 1, h - 1, OL, OD)
        p.r(4, 24, n - 4, 25, OD)
        p.r(4, 4, n - 65, 24, OT if act else OF)
        p.frame(4, 4, n - 65, 24, *((OTD, OTL) if act else (OD, OL)))
        put(t, s, 'frame-active' if act else 'frame-inactive', p, (8, 25, 68, 5))
    bar = ["##########", "#........#", "##########"]
    cross = ["##....##", ".##..##.", "..####..", "...##...", "..####..", ".##..##.", "##....##"]
    glyphs = {
        'close': lambda p, c: p.bits(6, 6, cross, c),
        'min': lambda p, c: p.frame(8, 8, 12, 12, c),
        'zoom': lambda p, c: (p.frame(5, 5, 15, 15, c), p.r(5, 6, 15, 7, c)),
        'iconify': lambda p, c: p.bits(5, 11, bar, c),
        'depth': lambda p, c: (p.frame(4, 4, 12, 12, c), p.frame(8, 8, 16, 16, c)),
        'front': lambda p, c: (p.frame(4, 4, 12, 12, c), p.r(8, 8, 16, 16, c)),
        'back': lambda p, c: (p.frame(8, 8, 16, 16, c), p.r(4, 4, 12, 12, c)),
    }
    for g, draw in glyphs.items():
        for st in ('n', 'p'):
            p = PX(20, 20)
            motif(p, 0, 0, 20, 20, OF, st == 'n', OL, OD, 1)
            draw(p, '#202020')
            put(t, s, 'gad-%s-%s' % (g, st), p)
    p5 = (3, 3, 3, 3)
    for name, face, up, line in (('button-normal', OF, 1, '#404040'), ('button-hover', OF, 1, '#404040'),
                                 ('button-pressed', '#B0B0B0', 0, '#404040'), ('button-disabled', OF, 1, OD),
                                 ('default', OF, 1, K), ('default-hover', OF, 1, K),
                                 ('default-pressed', '#B0B0B0', 0, K)):
        p = PX(9, 9)                    # (a dark line with its corners off, a bevel inside; black and thick: the default)
        d = name.startswith('default')
        motif(p, 0, 0, 9, 9, face, up, OL, OD, 3)
        p.frame(0, 0, 9, 9, line)
        if d:
            p.frame(1, 1, 8, 8, K)
        cut(p)
        put(t, s, name, p, (4, 4, 4, 4))
    for name, face, up in (('menu', OF, 1), ('scroll-thumb', OF, 1), ('scroll-thumb-hover', '#D8D8D8', 1), ('field', W, 0),
                           ('field-focus', W, 0), ('list', W, 0), ('field-disabled', OF, 0), ('scroll-track', '#A8A8A8', 0),
                           ('progress-track', '#E4E4E4', 0), ('slider-track', '#A8A8A8', 0), ('slider-fill', OTL, 0)):
        p = PX(5, 5)
        motif(p, 0, 0, 5, 5, face, up, OL, OD, 1 if name.startswith('s') else 2)
        put(t, s, name, p, (2, 2, 2, 2))
    fills(t, s, (('row-select', '#5C5C5C'), ('row-hover', '#E4E4E4'), ('progress-fill', OT)))
    p = PX(5, 5, '#5C5C5C')
    motif(p, 0, 0, 5, 5, '#5C5C5C', False, OL, '#404040', 1)
    put(t, s, 'menu-select', p, (1, 1, 1, 1))
    p = PX(3, 3, '#FFFFCC')
    p.frame(0, 0, 3, 3, K)
    put(t, s, 'tooltip', p, (1, 1, 1, 1))
    p = PX(5, 5, OF)
    p.frame(0, 0, 5, 5, OD, OL)
    p.frame(1, 1, 4, 4, OL, OD)
    put(t, s, 'group', p, (2, 2, 2, 2))
    p = PX(4, 4)                        # (the focus: a dotted line)
    p.frame(0, 0, 4, 4, '#404040')
    put(t, s, 'focus', p, (1, 1, 1, 1), 2)
    for name, face in (('slider-knob', OF), ('slider-knob-hover', '#D8D8D8')):
        p = PX(13, 17)
        motif(p, 0, 0, 13, 17, face, True, OL, OD, 2)
        p.frame(0, 0, 13, 17, '#404040')
        cut(p)
        p.r(6, 4, 7, 13, OT)
        put(t, s, name, p)
    tick = ["........#", ".......##", "......##.", "#....##..", "##..##...", ".####....", "..##....."]
    for on in (0, 1):
        for hov in (0, 1):
            nm = '%s%s' % ('on' if on else 'off', '-hover' if hov else '')
            p = PX(13, 13)
            motif(p, 0, 0, 13, 13, '#E4E4E4' if hov else OF, not on, OL, OD, 2)
            if on:
                p.bits(2, 3, tick, K)
            put(t, s, 'check-' + nm, p)
            p = PX(13, 13)
            for y in range(13):
                for x in range(13):
                    r, k = ((x - 6) ** 2 + (y - 6) ** 2) ** 0.5, (x + y < 12) != bool(on)
                    if r < 6.6:
                        p.p(x, y, (OL if k else OD) if r > 4.6 else '#E4E4E4' if hov else OF)
            if on:
                p.bits(4, 4, [".###.", "#####", "#####", "#####", ".###."], OT)
            put(t, s, 'radio-' + nm, p)
    p = PX(5, 13)
    p.r(0, -1, 5, 0, OL)
    put(t, s, 'tab-bar', p, (2, 0, 2, 2))
    for name, face, joined in (('tab', '#E0DCA0', False), ('tab-hover', '#F0ECB8', False), ('tab-active', OF, True)):
        p = PX(11, 12, face)            # (a notebook's tabs: coloured paper, their corners off)
        p.r(0, 0, 11, 1, OL)
        p.r(0, 0, 1, 12, OL)
        p.r(10, 1, 11, 12, '#404040')
        p.r(9, 1, 10, 12, OD)
        cut(p, 2)
        p.p(1, 1, OL)
        p.p(9, 1, '#404040')
        if not joined:
            p.r(0, -1, 11, 0, OL)
        put(t, s, name, p, (4, 3, 4, 2))
    return t


# ================================================================================================== BeOS
BF, BL, BD, BK, BY, BYL, BYD = '#D8D8D8', W, '#989898', '#585858', '#FFCB00', '#FFEE90', '#C89000'    # the face, its
                                        # light, its shadow, the outline; the tab's yellow, its light and its shadow


def beos(s):
    t = Theme('beos', s)
    # the frame: 19 lines of a tab (its picture's right end is drawn at the tab's right end: title-tab), under it a
    # border 5 wide: an outline, light, the face, shadow, and a dark line at the inside
    for act in (1, 0):
        n, h = 24 + 8 + 24, 19 + 5 + 4 + 5
        p = PX(n, h, BF)
        face, l, d = (BY, BYL, BYD) if act else ('#E8E8E8', W, '#B8B8B8')
        p.r(0, 0, n, 19, BK)
        p.r(1, 1, n - 1, 19, l)
        p.r(2, 2, n - 1, 19, d)
        p.r(2, 2, n - 2, 19, face)
        p.frame(0, 19, n, h, BK)
        p.frame(1, 20, n - 1, h - 1, BL, BD)
        p.frame(4, 23, n - 4, h - 4, BK if act else BD)
        if act:
            p.frame(3, 22, n - 3, h - 3, BD, BL)
        put(t, s, 'frame-active' if act else 'frame-inactive', p, (24, 24, 24, 5))

    def sq(p, x, y, n, st):             # (a little raised square, sunken when pressed, its face shaded to a corner)
        for j in range(n):
            for i in range(n):
                k = (i + j) / (2 * n - 2)
                p.p(x + i, y + j, mix('#FFF4B0', '#E0A800', k if st == 'n' else 1 - k))
        p.frame(x, y, x + n, y + n, BYD, W)
        p.frame(x + 1, y + 1, x + n - 1, y + n - 1, W if st == 'n' else BYD, BYD if st == 'n' else W)
    glyphs = {
        'close': lambda p, st: sq(p, 0, 0, 13, st),
        'zoom': lambda p, st: (sq(p, 0, 0, 8, st), sq(p, 4, 4, 9, st)),
        'min': lambda p, st: sq(p, 3, 6, 7, st),
        'iconify': lambda p, st: sq(p, 3, 3, 7, st),
        'depth': lambda p, st: (sq(p, 4, 4, 9, st), sq(p, 0, 0, 9, st)),
        'front': lambda p, st: (sq(p, 4, 4, 9, st), sq(p, 0, 0, 9, 'n' if st == 'p' else 'p')),
        'back': lambda p, st: (sq(p, 0, 0, 9, st), sq(p, 4, 4, 9, 'n' if st == 'p' else 'p')),
    }
    for g, draw in glyphs.items():
        for st in ('n', 'p'):
            p = PX(13, 13)
            draw(p, st)
            put(t, s, 'gad-%s-%s' % (g, st), p)
    for name, face, up, line in (('button-normal', '#E8E8E8', 1, BK), ('button-hover', '#F4F4F4', 1, BK),
                                 ('button-pressed', '#B0B0B0', 0, BK), ('button-disabled', '#E8E8E8', 1, BD),
                                 ('default', '#E8E8E8', 1, K), ('default-hover', '#F4F4F4', 1, K),
                                 ('default-pressed', '#B0B0B0', 0, K)):
        d = 2 if name.startswith('default') else 0
        p = PX(7 + 2 * d, 7 + 2 * d)    # (a dark line with its corners off, a bevel; the default one in a hollow)
        if d:
            p.frame(0, 0, 11, 11, BD, BL)
            p.r(1, 1, 10, 10, BF)
        motif(p, d, d, 7 + d, 7 + d, face, up, BL, BD, 2)
        p.frame(d, d, 7 + d, 7 + d, line)
        if not d:
            cut(p)
        put(t, s, name, p, (3 + d, 3 + d, 3 + d, 3 + d))
    for name, face, up in (('menu', BF, 1), ('scroll-thumb', BF, 1), ('scroll-thumb-hover', '#E8E8E8', 1), ('field', W, 0),
                           ('list', W, 0), ('field-disabled', BF, 0), ('scroll-track', '#B8B8B8', 0),
                           ('progress-track', W, 0), ('slider-track', '#B8B8B8', 0), ('slider-fill', '#3296FF', 0)):
        p = PX(5, 5)
        motif(p, 0, 0, 5, 5, face, up, BL, BD, 1 if name.startswith('s') else 2)
        if name in ('menu', 'scroll-thumb', 'scroll-thumb-hover'):
            p.frame(0, 0, 5, 5, BK)
            p.frame(1, 1, 4, 4, BL, BD)
        put(t, s, name, p, (2, 2, 2, 2))
    p = PX(5, 5, W)
    p.frame(0, 0, 5, 5, '#0000E5')      # (the keyboard's focus is blue)
    p.frame(1, 1, 4, 4, '#0000E5')
    put(t, s, 'field-focus', p, (2, 2, 2, 2))
    fills(t, s, (('row-select', '#B0B0B0'), ('row-hover', '#E8E8E8'), ('progress-fill', '#3296FF')))
    put(t, s, 'menu-select', PX(5, 5, '#989898'), (1, 1, 1, 1))
    p = PX(3, 3, '#FFFFCC')
    p.frame(0, 0, 3, 3, K)
    put(t, s, 'tooltip', p, (1, 1, 1, 1))
    p = PX(5, 5, BF)
    p.frame(0, 0, 5, 5, BD, BL)
    p.frame(1, 1, 4, 4, BL, BD)
    put(t, s, 'group', p, (2, 2, 2, 2))
    p = PX(4, 4)
    p.frame(0, 0, 4, 4, '#0000E5')
    put(t, s, 'focus', p, (1, 1, 1, 1), 2)
    for name, face in (('slider-knob', '#E8E8E8'), ('slider-knob-hover', W)):
        p = PX(11, 15)
        motif(p, 0, 0, 11, 15, face, True, BL, BD, 2)
        p.frame(0, 0, 11, 15, BK)
        cut(p)
        p.r(5, 4, 6, 11, BD)
        put(t, s, name, p)
    for on in (0, 1):
        for hov in (0, 1):
            nm = '%s%s' % ('on' if on else 'off', '-hover' if hov else '')
            p = PX(13, 13)
            motif(p, 0, 0, 13, 13, '#F4F4F4' if hov else W, False, BL, BD, 2)
            if on:                      # (a blue cross)
                for i in range(7):
                    p.r(3 + i, 3 + i, 4 + i + (i < 6), 4 + i, '#0000E5')
                    p.r(9 - i, 3 + i, 10 - i + (i > 0), 4 + i, '#0000E5')
            put(t, s, 'check-' + nm, p)
            p = PX(13, 13)
            for y in range(13):
                for x in range(13):
                    r = ((x - 6) ** 2 + (y - 6) ** 2) ** 0.5
                    if r < 6.6:
                        p.p(x, y, (BD if x + y < 12 else BL) if r > 4.9 else '#F4F4F4' if hov else W)
            if on:
                p.bits(4, 4, [".###.", "#####", "#####", "#####", ".###."], '#0000E5')
            put(t, s, 'radio-' + nm, p)
    p = PX(5, 13)
    p.r(0, -1, 5, 0, BK)
    put(t, s, 'tab-bar', p, (2, 0, 2, 2))
    for name, face, joined in (('tab', '#C0C0C0', False), ('tab-hover', '#CCCCCC', False), ('tab-active', BF, True)):
        p = PX(11, 12, face)
        p.frame(0, 0, 11, 13, BK)
        p.r(1, 1, 10, 2, BL)
        p.r(1, 1, 2, 12, BL)
        p.r(9, 2, 10, 12, BD)
        cut(p, 2)
        p.p(1, 1, BK)
        p.p(9, 1, BK)
        if not joined:
            p.r(0, -1, 11, 0, BK)
        put(t, s, name, p, (4, 3, 4, 2))
    return t


THEMES = {
    'w2k': dict(fn=w2k, title='W2K', dark='no', gamma=10, colours=dict(
        desktop='#3A6EA5', window=WF, text=K, **{'text-dim': '#555555'}, accent=WB,
        **{'accent-text': W, 'select-text': W, 'field-text': K, 'panel-text': K, 'title-active': WB,
           'title-inactive': WI0, 'title-text': W, 'title-text-inactive': '#D4D0C8'},
        select=WB, field=W, border=WS, panel=WF, danger='#C00000', ok='#008000', warn='#A06000', shadow=K, group=WF),
        metrics=['radius 0', 'border 1', 'scrollbar 3',
                 'frame 4 23 4 4', 'title 23', 'corners 0 0', 'title-centre no', 'title-pad 4',
                 'gadget close right 22', 'gadget zoom right 40', 'gadget min right 56', 'gadget-y 5',
                 'gadget-gap 0', 'title-band 6 20', 'menu-text accent', 'default-text text',
                 '', '# the look this theme is drawn for (a user\'s own lines win)',
                 'scroll-arrows yes', 'title-height 23', 'panel-position bottom',
                 '', '# suggested, never set by the theme: zenith-look\'s Themes page writes it on a click',
                 'suggest panel-menus window'],
        fonts=['font-ui go 12', 'font-bold go-medium 12', 'font-title go-medium 12', 'font-mono go-mono 12',
               'font-small go 11', 'font-head go-medium 16', 'font-italic go-italic 12'],
        term=dict(palette=[K, '#E04040', '#30C030', '#C0A000', '#5080F0', '#D050D0', '#30C0C0', '#C0C0C0',
                           WS, '#FF6060', '#60FF60', '#FFFF60', '#80A8FF', '#FF80FF', '#60FFFF', W],
                  cursor='#C0C0C0', select=WB, font='go-mono 12'),
        syntax=dict(keyword='#0000C0', type='#205080', comment='#007000', string='#A01515', number='#804000',
                    preproc='#0000C0', special='#800080', add='#007000', delete='#C00000', line='#EEF2FA', gutter='#606060'),
        pointer=(W, K, K), hot=(1, 1), wallpaper=None,
        classic=[WF, K, W, WB, WS, '#E8E6E0', '#A6CAF0', '#C00000', WF, '#C00000', '#008000', '#A06000', WB,
                 '#800080', '#008080', K]),
    'platinum': dict(fn=platinum, title='Platinum', dark='no', gamma=10, colours=dict(
        desktop='#666699', window=PF, text=K, **{'text-dim': '#555555'}, accent=PB,
        **{'accent-text': W, 'select-text': K, 'field-text': K, 'panel-text': K, 'title-active': PD,
           'title-inactive': PF, 'title-text': K, 'title-text-inactive': PS},
        select=PV[0], field=W, border=PS, panel=PF, danger='#CC0000', ok='#006600', warn='#996600', shadow=K, group=PF),
        metrics=['radius 0', 'border 1', 'scrollbar 3',
                 'frame 6 22 6 6', 'title 22', 'corners 0 0', 'title-centre yes', 'title-pad 6',
                 'gadget close left 6', 'gadget zoom right 40', 'gadget min right 23', 'gadget-y 4',
                 'gadget-gap 0', 'title-band 5 17', 'title-textbg yes', 'menu-text accent', 'default-text text',
                 '', '# the look this theme is drawn for (a user\'s own lines win)',
                 'scroll-arrows yes', 'title-height 22'],
        fonts=['font-ui go 12', 'font-bold go-medium 12', 'font-title go-medium 12', 'font-mono go-mono 12',
               'font-small go 11', 'font-head go-medium 16', 'font-italic go-italic 12'],
        term=dict(palette=[W, '#BB1111', '#117711', '#886600', PB, '#882288', '#116677', K,
                           '#666666', '#DD2222', '#228822', '#996600', '#4444CC', '#AA33AA', '#227788', '#333333'],
                  cursor=PV[2], select=PV[0], font='go-mono 12'),
        syntax=dict(keyword=PB, type='#663399', comment='#777777', string='#116611', number='#994400',
                    preproc='#AA1111', special='#116677', add='#116611', delete='#AA1111', line='#EEEEFF', gutter=PS),
        pointer=(K, W, K), hot=(1, 1), wallpaper=None,
        classic=[PF, K, W, PV[1], PS, PL, PB, '#CC0000', PF, '#CC0000', '#006600', '#996600', PB, '#882288',
                 '#116677', K]),
    'nextstep': dict(fn=nextstep, title='NeXTSTEP', dark='no', gamma=10, colours=dict(
        desktop=ND, window=NG, text=K, **{'text-dim': '#333333'}, accent=ND,
        **{'accent-text': W, 'select-text': K, 'field-text': K, 'panel-text': K, 'title-active': K,
           'title-inactive': NG, 'title-text': W, 'title-text-inactive': K},
        select=W, field=W, border=ND, panel=NG, danger='#800000', ok='#004000', warn='#603000', shadow=K, group=NG),
        metrics=['radius 0', 'border 1', 'scrollbar 4',
                 'frame 1 23 1 9', 'title 23', 'corners 0 0', 'title-centre yes', 'title-pad 4',
                 'gadget min left 4', 'gadget zoom right 38', 'gadget close right 19', 'gadget-y 4',
                 'gadget-gap 0', 'title-band 3 20', 'default-text text',
                 '', '# the look this theme is drawn for (a user\'s own lines win)',
                 'scroll-arrows yes', 'title-height 23'],
        fonts=['font-ui go 12', 'font-bold go-medium 12', 'font-title go-medium 12', 'font-mono go-mono 12',
               'font-small go 11', 'font-head go-medium 16', 'font-italic go-italic 12'],
        term=dict(palette=[W, '#800000', '#005000', '#604000', '#303060', '#602060', '#205050', K,
                           '#555555', '#A01010', '#107010', '#705000', '#404090', '#803080', '#306868', '#333333'],
                  cursor=ND, select=NG, font='go-mono 12'),
        syntax=dict(keyword=K, type='#303060', comment='#666666', string='#404040', number='#602060',
                    preproc='#800000', special='#205050', add='#005000', delete='#800000', line='#E8E8E8', gutter=ND),
        pointer=(K, W, K), hot=(1, 1), wallpaper=None,
        classic=[NG, K, W, ND, ND, W, '#808080', '#800000', NG, '#800000', '#004000', '#603000', ND, '#602060',
                 '#205050', K]),
    'cde': dict(fn=cde, title='CDE', dark='no', gamma=10, colours=dict(
        desktop='#4A6B80', window=CF, text=K, **{'text-dim': '#3E4046'}, accent=CD,
        **{'accent-text': W, 'select-text': W, 'field-text': K, 'panel-text': K, 'title-active': CA,
           'title-inactive': CF, 'title-text': W, 'title-text-inactive': K},
        select=CD, field=CT, border=CD, panel=CF, danger='#8E1010', ok='#004A20', warn='#5A3400', shadow=K, group=CF),
        metrics=['radius 0', 'border 1', 'scrollbar 4',
                 'frame 6 26 6 6', 'title 26', 'corners 0 0', 'title-centre yes', 'title-pad 4',
                 'gadget close left 6', 'gadget min right 46', 'gadget zoom right 26', 'gadget-y 6',
                 'gadget-gap 0', 'title-band 8 24', 'default-text text',
                 '', '# the look this theme is drawn for (a user\'s own lines win)',
                 'scroll-arrows yes', 'title-height 26',
                 '', '# suggested, never set by the theme: zenith-look\'s Themes page writes it on a click',
                 'suggest panel-menus window'],
        fonts=['font-ui go 12', 'font-bold go-medium 12', 'font-title go-medium 12', 'font-mono go-mono 12',
               'font-small go 11', 'font-head go-medium 16', 'font-italic go-italic 12'],
        term=dict(palette=[W, '#A01818', '#106030', '#705000', '#30489A', '#802868', '#106068', K,
                           '#5D6069', '#C02020', '#188040', '#806000', '#4058B0', '#9A3880', '#187880', '#333333'],
                  cursor=CA, select='#C8CCDA', font='go-mono 12'),
        syntax=dict(keyword='#30489A', type='#106068', comment='#5D6069', string='#106030', number='#802868',
                    preproc='#A01818', special='#705000', add='#106030', delete='#A01818', line='#F0F1F5', gutter=CD),
        pointer=(K, W, K), hot=(1, 1), wallpaper=None,
        classic=[CF, K, W, CA, CD, CL, CT, '#A01818', CF, '#8E1010', '#004A20', '#5A3400', '#30489A', '#802868',
                 '#106068', K]),
    'gem': dict(fn=gem, title='GEM', dark='no', gamma=10, colours=dict(
        desktop='#00AA00', window=W, text=K, **{'text-dim': '#555555'}, accent=K,
        **{'accent-text': W, 'select-text': W, 'field-text': K, 'panel-text': K, 'title-active': W,
           'title-inactive': W, 'title-text': K, 'title-text-inactive': '#555555'},
        select=K, field=W, border=K, panel=W, danger='#AA0000', ok='#006600', warn='#884400', shadow=K, group=W),
        metrics=['radius 0', 'border 1', 'scrollbar 4',
                 'frame 1 19 2 2', 'title 19', 'corners 0 0', 'title-centre yes', 'title-pad 4',
                 'gadget close left 1', 'gadget min right 37', 'gadget zoom right 19', 'gadget-y 1',
                 'gadget-gap 0', 'title-band 2 17', 'title-textbg yes', 'menu-text accent', 'default-text text',
                 '', '# the look this theme is drawn for (a user\'s own lines win)',
                 'scroll-arrows yes', 'title-height 19'],
        fonts=['font-ui go 12', 'font-bold go-medium 12', 'font-title go-medium 12', 'font-mono go-mono 12',
               'font-small go 11', 'font-head go-medium 16', 'font-italic go-italic 12'],
        term=dict(palette=[W, '#AA0000', '#007700', '#775500', '#0000AA', '#880088', '#007777', K,
                           '#555555', '#CC0000', '#008800', '#886600', '#2222DD', '#AA00AA', '#008888', '#333333'],
                  cursor=K, select='#CCCCCC', font='go-mono 12'),
        syntax=dict(keyword=K, type='#0000AA', comment='#666666', string='#007700', number='#880088',
                    preproc='#AA0000', special='#007777', add='#007700', delete='#AA0000', line='#EEEEEE', gutter='#666666'),
        pointer=(K, W, K), hot=(1, 1), wallpaper=None,
        classic=[W, K, W, K, '#555555', '#CCCCCC', '#AAAAAA', '#AA0000', W, '#AA0000', '#006600', '#884400', '#0000AA',
                 '#880088', '#007777', K]),
    'warp': dict(fn=warp, title='Warp', dark='no', gamma=10, colours=dict(
        desktop='#2C6C7C', window=OF, text=K, **{'text-dim': '#404040'}, accent=OT,
        **{'accent-text': W, 'select-text': W, 'field-text': K, 'panel-text': K, 'title-active': OT,
           'title-inactive': OF, 'title-text': W, 'title-text-inactive': '#404040'},
        select='#5C5C5C', field=W, border=OD, panel=OF, danger='#900000', ok='#004C10', warn='#603800', shadow=K,
        group=OF),
        metrics=['radius 0', 'border 1', 'scrollbar 4',
                 'frame 4 25 4 4', 'title 25', 'corners 0 0', 'title-centre yes', 'title-pad 6',
                 'gadget min right 64', 'gadget zoom right 44', 'gadget close right 24',
                 'gadget-y 4', 'gadget-gap 0', 'title-band 7 21', 'default-text text',
                 '', '# the look this theme is drawn for (a user\'s own lines win)',
                 'scroll-arrows yes', 'title-height 25',
                 '', '# suggested, never set by the theme: zenith-look\'s Themes page writes it on a click',
                 'suggest panel-menus window'],
        fonts=['font-ui go 12', 'font-bold go-medium 12', 'font-title go-medium 12', 'font-mono go-mono 12',
               'font-small go 11', 'font-head go-medium 16', 'font-italic go-italic 12'],
        term=dict(palette=[W, '#A00000', '#006820', '#705000', '#103C90', '#802080', OT, K,
                           '#606060', '#C00000', '#008030', '#806000', '#2050B0', '#A030A0', '#107890', '#333333'],
                  cursor=OT, select='#CCCCCC', font='go-mono 12'),
        syntax=dict(keyword='#103C90', type=OT, comment='#606060', string='#006820', number='#802080',
                    preproc='#A00000', special='#705000', add='#006820', delete='#A00000', line='#EEEEEE', gutter='#666666'),
        pointer=(W, K, K), hot=(1, 1), wallpaper=None,
        classic=[OF, K, W, OT, OD, '#E4E4E4', '#A8A8A8', '#A00000', OF, '#900000', '#004C10', '#603800', '#103C90',
                 '#802080', OTL, K]),
    'beos': dict(fn=beos, title='BeOS', dark='no', gamma=10, colours=dict(
        desktop='#336698', window=BF, text=K, **{'text-dim': '#505050'}, accent='#0040B0',
        **{'accent-text': W, 'select-text': K, 'field-text': K, 'panel-text': K, 'title-active': BY,
           'title-inactive': '#E8E8E8', 'title-text': K, 'title-text-inactive': '#505050'},
        select='#B0B0B0', field=W, border=BD, panel=BF, danger='#A00000', ok='#005000', warn='#603800', shadow=K,
        group=BF),
        metrics=['radius 0', 'border 1', 'scrollbar 4',
                 'frame 5 24 5 5', 'title 19', 'corners 0 0', 'title-tab yes', 'title-centre no', 'title-pad 8',
                 'gadget close left 4', 'gadget zoom right 17',
                 'gadget-y 3', 'gadget-gap 2', 'title-band 5 16', 'default-text text',
                 '', '# the look this theme is drawn for (a user\'s own lines win)',
                 'scroll-arrows yes', 'title-height 19',
                 '', '# suggested, never set by the theme: zenith-look\'s Themes page writes it on a click',
                 'suggest panel-menus window'],
        fonts=['font-ui go 12', 'font-bold go-medium 12', 'font-title go-medium 12', 'font-mono go-mono 12',
               'font-small go 11', 'font-head go-medium 16', 'font-italic go-italic 12'],
        term=dict(palette=[W, '#A00000', '#006820', '#705000', '#0040B0', '#802080', '#006878', K,
                           '#606060', '#C00000', '#008030', '#806000', '#2050D0', '#A030A0', '#107890', '#333333'],
                  cursor='#0040B0', select='#CCCCCC', font='go-mono 12'),
        syntax=dict(keyword='#0040B0', type='#006878', comment='#606060', string='#006820', number='#802080',
                    preproc='#A00000', special='#705000', add='#006820', delete='#A00000', line='#EEEEEE', gutter='#666666'),
        pointer=(W, K, K), hot=(1, 1), wallpaper=None,
        classic=[BF, K, W, '#0040B0', BD, '#E8E8E8', '#B0B0B0', '#A00000', BF, '#A00000', '#005000', '#603800', BY,
                 '#802080', '#3296FF', K]),
}

PAL8 = {
    'w2k': (12, [([K, WD, '#555555', WI0, WS, '#A0A0A0', WI1, W], 30), ([WF, '#DEDBD5', '#EAE8E3', W], 12),
                 ([WB, WA1, W], 14), ([WT, WT], 40), (['#3A6EA5', '#3A6EA5'], 40), ([W, '#C00000'], 60),
                 ([W, '#008000'], 60), ([W, '#A06000', '#404000'], 60)]),
    'platinum': (12, [([K, '#333333', '#555555', '#666666', PS, '#888888', PM, '#AAAAAA', '#BBBBBB', PD, PF, PL, W], 20),
                      ([PV[3], PV[2], PV[1], '#B3B3FF', PV[0], W], 24), ([PB, PV[2]], 40), (['#666699', '#666699'], 40),
                      (['#FFFFCC', '#FFFFCC'], 40), ([W, '#CC0000'], 60), ([W, '#006600'], 60), ([W, '#996600'], 60)]),
    'nextstep': (12, [([K, '#111111', '#222222', '#333333', '#444444', ND, '#666666', '#777777', '#808080', '#999999', NG,
                       '#BBBBBB', '#CCCCCC', '#DDDDDD', '#EEEEEE', W], 20),
                      ([W, '#800000'], 60), ([W, '#004000'], 60), ([W, '#603000'], 60)]),
    'cde': (12, [([K, '#1F2023', '#3E4046', CD, '#777B88', CTR, CF, CT, CL, W], 20),
                 ([K, CAD, CA, CAL, W], 24), ([K, '#253640', '#4A6B80', '#A5B5C0', W], 24), ([W, '#8E1010'], 60),
                 ([W, '#004A20'], 60), ([W, '#5A3400'], 60)]),
    'gem': (12, [([K, '#333333', '#555555', '#777777', '#888888', '#AAAAAA', '#BBBBBB', '#CCCCCC', '#DDDDDD', W], 20),
                 ([W, '#00AA00', K], 50), ([W, '#AA0000'], 60), ([W, '#006600'], 60), ([W, '#884400'], 60)]),
    'warp': (12, [([K, '#202020', '#404040', '#5C5C5C', OD, '#A8A8A8', '#B0B0B0', OF, '#D8D8D8', '#E4E4E4', W], 24),
                  ([K, OTD, OT, OTL, W], 40), ([K, '#163640', '#2C6C7C', '#95B5BD', W], 40), ([K, '#E0DCA0', W], 60),
                  ([W, '#900000'], 60), ([W, '#004C10'], 60), ([W, '#603800'], 60)]),
    'beos': (12, [([K, '#303030', '#505050', BK, '#707070', BD, '#B0B0B0', '#B8B8B8', '#C0C0C0', '#CCCCCC', BF, '#E8E8E8',
                    '#F4F4F4', W], 24),
                  ([BYD, '#E0A800', BY, BYL, '#FFF4B0', W], 30), ([K, '#0040B0', W], 50), ([W, '#0000E5'], 90),
                  ([K, '#336698', '#99B3CC', W], 40), ([W, '#3296FF'], 60),
                  ([W, '#A00000'], 60), ([W, '#005000'], 60), ([W, '#603800'], 60)]),
}
