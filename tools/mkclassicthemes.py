#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Zenith's themes in the look of other classic desktops (docs/zenith-themes.md 7), drawn by tools/mkthemes.py:
W2K (Windows 2000: warm grey, two-pixel bevels, blue title gradients, the panel at the bottom) and Platinum (Mac OS 8:
light grey, pinstriped title bars, rounded buttons). The look of each, drawn here from rectangles, lines and numbers:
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
}

PAL8 = {
    'w2k': (12, [([K, WD, '#555555', WI0, WS, '#A0A0A0', WI1, W], 30), ([WF, '#DEDBD5', '#EAE8E3', W], 12),
                 ([WB, WA1, W], 14), ([WT, WT], 40), (['#3A6EA5', '#3A6EA5'], 40), ([W, '#C00000'], 60),
                 ([W, '#008000'], 60), ([W, '#A06000', '#404000'], 60)]),
    'platinum': (12, [([K, '#333333', '#555555', '#666666', PS, '#888888', PM, '#AAAAAA', '#BBBBBB', PD, PF, PL, W], 20),
                      ([PV[3], PV[2], PV[1], '#B3B3FF', PV[0], W], 24), ([PB, PV[2]], 40), (['#666699', '#666699'], 40),
                      (['#FFFFCC', '#FFFFCC'], 40), ([W, '#CC0000'], 60), ([W, '#006600'], 60), ([W, '#996600'], 60)]),
}
