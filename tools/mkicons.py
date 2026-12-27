#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Zenith's icons (DESIGN D70 7.1, 9.4; docs/d70-zenith.md 24): every icon drawn here from shapes on a 32-unit grid,
one description each, rendered in each theme's own style, so all of it is ours and can be drawn again.

  Daylight   flat and light: soft vertical shading, a darker edge of the object's own colour, a faint drop shadow
  Heritage   an Amiga flavour of our own: four-colour-like flat fills, a hard black edge, no smoothing (pixels)
  Undercity  dark glass with neon edges: the object near-black, its edge and marks in the theme's cold teal, hot
             colours sparingly, a faint glow

usage: tools/mkicons.py [OUTDIR]   (default display/zt/themes; normally run by tools/mkthemes.py)

Each theme folder gets icons/16, icons/32 and icons/64 (the 2x of 32; 2x of 16 is the 32), NAME.png in each, the
names of display/zt/theme.c's zt_iconname (the list is part of the theme format)."""
import os
import sys

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter

SS = 4
NAMES = ["home", "folder", "folder-open", "disk", "floppy", "cd", "ram", "network", "trash",
         "file", "text", "picture", "sound", "module", "archive", "program", "script", "font", "package", "config",
         "document",
         "terminal", "files", "settings", "screen", "mouse", "editor", "viewer", "player", "search", "zenith", "info",
         # D73 (docs/d73-zenith-clock.md 7): the small tools' own and the calendar's
         "calculator", "monitor", "camera", "software", "help", "markdown", "archiver", "pdf", "calendar",
         # D77 (docs/d77-zenith-mail.md 3): Zenith Mail
         "mail",
         # D77 (docs/d77-zenith-irc.md): Zenith IRC
         "chat"]


def rgb(h):
    h = h.lstrip('#')
    return np.array([int(h[i:i + 2], 16) / 255 for i in (0, 2, 4)], np.float32)


def mixc(a, b, k):
    return rgb(a) * (1 - k) + rgb(b) * k


# ------------------------------------------------------------------------------------------------- the styles' colours
ROLES = {
    'daylight': dict(folder='#5D9BEA', back='#3F7FD4', paper='#FFFFFF', ink='#5A6470', accent='#2F6FDB',
                     green='#2E9E5B', red='#D2453C', amber='#E9A72C', purple='#8E5BC2', pink='#D9508A',
                     teal='#2A9DB5', dark='#2B3139', grey='#8F99A6', light='#E4E8EE', sky='#9CCBF5', leaf='#46A86E',
                     brown='#C08544', metal='#C3CAD3', white='#FFFFFF'),
    'heritage': dict(folder='#4A6FA5', back='#2F4F80', paper='#FFFFFF', ink='#000000', accent='#E8892A',
                     green='#3C8A4A', red='#B3302A', amber='#E8892A', purple='#9A5BB0', pink='#E8892A',
                     teal='#3A9AAA', dark='#1A1A1A', grey='#8E939C', light='#C8CCD2', sky='#8FAAD0', leaf='#3C8A4A',
                     brown='#9A6A3A', metal='#B4B8C0', white='#FFFFFF'),
    # D122: four colours (blue, white, black, orange), eight (the greys, blue, brown, red), and WB 4.x's soft ones
    'wb13': dict(folder='#FF8800', back='#0055AA', paper='#FFFFFF', ink='#000022', accent='#FF8800',
                 green='#0055AA', red='#FF8800', amber='#FF8800', purple='#0055AA', pink='#FF8800',
                 teal='#0055AA', dark='#000022', grey='#FFFFFF', light='#FFFFFF', sky='#0055AA', leaf='#FFFFFF',
                 brown='#FF8800', metal='#FFFFFF', white='#FFFFFF'),
    'wb3': dict(folder='#AA7755', back='#776655', paper='#FFFFFF', ink='#000000', accent='#6688BB',
                green='#558855', red='#DD4433', amber='#DDAA55', purple='#886699', pink='#DD4433',
                teal='#6688BB', dark='#555555', grey='#AAAAAA', light='#CCCCCC', sky='#6688BB', leaf='#558855',
                brown='#AA7755', metal='#AAAAAA', white='#FFFFFF'),
    'wb4': dict(folder='#5C8BD0', back='#3B6DB4', paper='#FFFFFF', ink='#4A5260', accent='#3B6DB4',
                green='#3E8E4E', red='#C8423A', amber='#E0A030', purple='#7A50B0', pink='#C8508A',
                teal='#2A8EA0', dark='#2B3441', grey='#8B95A3', light='#E2E6EC', sky='#9CC0EE', leaf='#4CA060',
                brown='#B07A40', metal='#C0C8D2', white='#FFFFFF'),
    # Windows 2000's yellow folders and bright colours; Mac OS 8's lavender ones
    'w2k': dict(folder='#F5D36B', back='#D9A93A', paper='#FFFFFF', ink='#404A5A', accent='#2C5FB8',
                green='#2E8B3E', red='#C83232', amber='#F0B020', purple='#7A4FA8', pink='#C8508A',
                teal='#2A8E9E', dark='#30343C', grey='#8A8A8A', light='#E4E1DA', sky='#A6CAF0', leaf='#4CA060',
                brown='#A8743A', metal='#C4C0B8', white='#FFFFFF'),
    'platinum': dict(folder='#A9A9F0', back='#7F7FD0', paper='#FFFFFF', ink='#333333', accent='#4A4AB8',
                     green='#339966', red='#CC3333', amber='#E8B030', purple='#7A50B0', pink='#CC5590',
                     teal='#338899', dark='#333333', grey='#888888', light='#EEEEEE', sky='#BBD0FF', leaf='#55A070',
                     brown='#AA7744', metal='#BBBBBB', white='#FFFFFF'),
    # NeXTSTEP's four greys
    'nextstep': dict(folder='#AAAAAA', back='#555555', paper='#FFFFFF', ink='#000000', accent='#555555',
                     green='#555555', red='#555555', amber='#AAAAAA', purple='#555555', pink='#AAAAAA',
                     teal='#555555', dark='#000000', grey='#555555', light='#FFFFFF', sky='#AAAAAA', leaf='#555555',
                     brown='#555555', metal='#AAAAAA', white='#FFFFFF'),
    'cde': dict(folder='#C0A070', back='#8A7048', paper='#FFFFFF', ink='#3E4046', accent='#B24D7A',
                green='#4A8A60', red='#A03838', amber='#C89840', purple='#7A5090', pink='#B24D7A',
                teal='#4A8090', dark='#30323A', grey='#777B88', light='#DCDEE5', sky='#9CB4C8', leaf='#5A8A60',
                brown='#8A6848', metal='#AEB2C3', white='#FFFFFF'),
    'warp': dict(folder='#D8C890', back='#A89860', paper='#FFFFFF', ink='#404040', accent='#0A5A78',
                 green='#2C7C4C', red='#A03030', amber='#D0A030', purple='#705090', pink='#C07090',
                 teal='#2C6C7C', dark='#202020', grey='#808080', light='#E4E4E4', sky='#A0C4D0', leaf='#4C8C5C',
                 brown='#806040', metal='#B0B0B0', white='#FFFFFF'),
    'beos': dict(folder='#F0C850', back='#C89020', paper='#FFFFFF', ink='#404040', accent='#336698',
                 green='#3C8C4C', red='#C04030', amber='#FFCB00', purple='#7058A0', pink='#C06090',
                 teal='#2C7C8C', dark='#303030', grey='#989898', light='#E8E8E8', sky='#9CC0E0', leaf='#4C9C5C',
                 brown='#906840', metal='#B8B8B8', white='#FFFFFF'),
    'gem': dict(folder='#FFFFFF', back='#FFFFFF', paper='#FFFFFF', ink='#000000', accent='#000000',
                green='#00AA00', red='#AA0000', amber='#FFFFFF', purple='#000000', pink='#FFFFFF',
                teal='#00AA00', dark='#000000', grey='#AAAAAA', light='#FFFFFF', sky='#FFFFFF', leaf='#00AA00',
                brown='#AAAAAA', metal='#FFFFFF', white='#FFFFFF'),
    'undercity': dict(folder='#1FB8A6', back='#14796E', paper='#7D8793', ink='#8B96A3', accent='#1FB8A6',
                      green='#3FB950', red='#E5484D', amber='#D29922', purple='#B072D1', pink='#E0559A',
                      teal='#39C5CF', dark='#2A3038', grey='#5A636E', light='#C9D1D9', sky='#2B8F9E', leaf='#3FB950',
                      brown='#D29922', metal='#6E7681', white='#E6EDF3'),
}


# D122: the Workbench themes' icons are drawn in an existing style with colours of their own: WB 1.3 and 3.x as
# Heritage (flat fills, a hard black edge, pixels: in their four and eight colours), WB 4.x as Daylight (soft)
FAMILY = {'wb13': 'heritage', 'wb3': 'heritage', 'wb4': 'daylight', 'w2k': 'daylight', 'platinum': 'daylight',
          'nextstep': 'heritage', 'cde': 'daylight', 'gem': 'heritage', 'warp': 'daylight', 'beos': 'daylight'}


class Icon:
    """one icon at n pixels: shapes on the 32-unit grid drawn SS times larger, styled by the theme, reduced"""

    def __init__(self, style, n):
        self.style, self.n = FAMILY.get(style, style), n
        self.small = n <= 16
        self.k = n * SS / 32                    # units -> hi-res pixels
        self.px = SS * max(1, n // 32)          # one screen pixel (two at 64) in hi-res pixels
        self.col = ROLES[style]         # (the theme's own colours, its family's way of drawing)
        self.layers = []                        # (premultiplied h x w x 4 float), back to front
        self.union = Image.new('L', (n * SS, n * SS), 0)

    # ---- shapes (hi-res 'L' images)
    def _im(self):
        return Image.new('L', (self.n * SS, self.n * SS), 0)

    def rect(self, x0, y0, x1, y1, r=0):
        im = self._im()
        k = self.k
        box = [x0 * k, y0 * k, x1 * k - 1, y1 * k - 1]
        if self.style == 'undercity' and r > 0:          # chamfered, never round
            c = min(r, (x1 - x0) / 2, (y1 - y0) / 2) * k
            pts = [(box[0] + c, box[1]), (box[2] - c, box[1]), (box[2], box[1] + c), (box[2], box[3] - c),
                   (box[2] - c, box[3]), (box[0] + c, box[3]), (box[0], box[3] - c), (box[0], box[1] + c)]
            ImageDraw.Draw(im).polygon(pts, fill=255)
        elif r > 0 and self.style != 'heritage':
            ImageDraw.Draw(im).rounded_rectangle(box, radius=r * k, fill=255)
        elif r > 0:                                      # heritage: a corner pixel cut, not a curve
            c = min(r * 0.5, 2) * k
            pts = [(box[0] + c, box[1]), (box[2] - c, box[1]), (box[2], box[1] + c), (box[2], box[3] - c),
                   (box[2] - c, box[3]), (box[0] + c, box[3]), (box[0], box[3] - c), (box[0], box[1] + c)]
            ImageDraw.Draw(im).polygon(pts, fill=255)
        else:
            ImageDraw.Draw(im).rectangle(box, fill=255)
        return im

    def poly(self, pts):
        im = self._im()
        ImageDraw.Draw(im).polygon([(x * self.k, y * self.k) for x, y in pts], fill=255)
        return im

    def circ(self, cx, cy, r):
        im = self._im()
        k = self.k
        ImageDraw.Draw(im).ellipse([(cx - r) * k, (cy - r) * k, (cx + r) * k - 1, (cy + r) * k - 1], fill=255)
        return im

    def ring(self, cx, cy, r, w):
        return ImageChops.subtract(self.circ(cx, cy, r), self.circ(cx, cy, r - w))

    def line(self, pts, w=1.5, cap=True):
        im = self._im()
        k = self.k
        wpx = max(self.px, w * k) if not self.small else max(SS, w * k * 1.25)
        d = ImageDraw.Draw(im)
        d.line([(x * k, y * k) for x, y in pts], fill=255, width=int(round(wpx)), joint='curve')
        if cap:
            for x, y in (pts[0], pts[-1]):
                rr = wpx / 2
                d.ellipse([x * k - rr, y * k - rr, x * k + rr, y * k + rr], fill=255)
        return im

    @staticmethod
    def sub(a, b):
        return ImageChops.subtract(a, b)

    @staticmethod
    def add(a, b):
        return ImageChops.lighter(a, b)

    @staticmethod
    def mul(a, b):
        return ImageChops.multiply(a, b)

    # ---- painting
    def _mask(self, im):
        m = np.asarray(im.reduce(SS), np.float32) / 255
        if self.style == 'heritage':                     # pixels: no smoothing
            m = (m >= 0.5).astype(np.float32)
        return m

    def _layer(self, mask, colour, alpha=1.0):
        c = colour if isinstance(colour, np.ndarray) and colour.ndim == 3 else \
            np.broadcast_to(rgb(colour) if isinstance(colour, str) else colour, mask.shape + (3,))
        m = (np.clip(mask, 0, 1) * alpha)[..., None]
        self.layers.append(np.concatenate([c * m, m], axis=2).astype(np.float32))

    def _edge(self, im):
        """the inner edge of a shape, one screen pixel wide"""
        e = im.filter(ImageFilter.MinFilter(2 * self.px + 1))
        return ImageChops.subtract(im, e)

    def body(self, im, role, edge=None, flat=False):
        """the object itself: filled in its colour, with an edge"""
        c = self.col[role] if role in self.col else role
        self.union = ImageChops.lighter(self.union, im)
        n = self.n
        if self.style == 'daylight':
            top, bot = mixc(c, '#FFFFFF', 0.16), mixc(c, '#000000', 0.05)
            t = np.linspace(0, 1, n, dtype=np.float32)[:, None, None]
            grad = np.broadcast_to(top * (1 - t) + bot * t, (n, n, 3))
            self._layer(self._mask(im), np.ascontiguousarray(grad) if not flat else rgb(c))
            ec = edge or (mixc(c, '#1E2329', 0.34) if c.upper() != '#FFFFFF' else rgb('#A9B3BF'))
            self._layer(self._mask(self._edge(im)), ec)
        elif self.style == 'heritage':
            self._layer(self._mask(im), c)
            self._layer(self._mask(self._edge(im)), edge or '#000000')
        else:
            fill = mixc('#0B0E12', c, 0.10)
            self._layer(self._mask(im), fill, 0.94)
            e = self._edge(im)
            glow = np.asarray(e.filter(ImageFilter.GaussianBlur(self.px * 1.6)).reduce(SS), np.float32) / 255
            self._layer(np.clip(glow * 2.2, 0, 1), edge or c, 0.30)
            self._layer(self._mask(e), edge or c)

    def mark(self, im, role, alpha=1.0):
        """a detail on the object: flat, no edge"""
        c = self.col[role] if role in self.col else role
        self._layer(self._mask(im), c, alpha)

    def done(self):
        n = self.n
        out = np.zeros((n, n, 4), np.float32)
        if self.style == 'daylight':                     # a faint shadow under the whole icon
            sh = np.asarray(self.union.filter(ImageFilter.GaussianBlur(self.px * 1.2)).reduce(SS), np.float32) / 255
            sh = np.roll(sh, max(1, n // 32), axis=0)
            sh[:max(1, n // 32)] = 0
            out = np.concatenate([np.zeros((n, n, 3), np.float32), (sh * 0.22)[..., None]], axis=2)
        for L in self.layers:
            out = L + out * (1 - L[..., 3:4])
        return out


# ------------------------------------------------------------------------------------------------------ the drawings
def page(ic, x0=6, y0=2, x1=26, y1=30, fold=6, role='paper'):
    """a sheet with a folded corner"""
    p = ic.poly([(x0, y0), (x1 - fold, y0), (x1, y0 + fold), (x1, y1), (x0, y1)])
    ic.body(p, role)
    f = ic.poly([(x1 - fold, y0), (x1 - fold, y0 + fold), (x1, y0 + fold)])
    ic.body(f, 'light' if ic.style != 'undercity' else role)


def lines(ic, x0, x1, ys, role='ink', w=1.4, short=()):
    for i, y in enumerate(ys):
        xe = x1 - (5 if i in short else 0)
        ic.mark(ic.line([(x0, y), (xe, y)], w), role)


def d_file(ic):
    page(ic)


def d_text(ic):
    page(ic)
    lines(ic, 10, 22, [12, 16, 20, 24] if not ic.small else [12, 17, 22], short=(3,) if not ic.small else (2,))


def landscape(ic, x0, y0, x1, y1):
    ic.mark(ic.rect(x0, y0, x1, y1), 'sky')
    ic.mark(ic.poly([(x0, y1), (x0 + (x1 - x0) * 0.4, y0 + (y1 - y0) * 0.35), (x0 + (x1 - x0) * 0.7, y1)]), 'leaf')
    ic.mark(ic.poly([(x0 + (x1 - x0) * 0.45, y1), (x0 + (x1 - x0) * 0.75, y0 + (y1 - y0) * 0.55), (x1, y1 - 1),
                     (x1, y1)]), 'green')
    ic.mark(ic.circ(x0 + (x1 - x0) * 0.78, y0 + (y1 - y0) * 0.28, (y1 - y0) * 0.16), 'amber')


def d_picture(ic):
    page(ic)
    ic.body(ic.rect(9, 12, 23, 26), 'sky')
    landscape(ic, 10, 13, 22, 25)


def d_sound(ic):
    page(ic)
    pts = [(9, 19), (11, 19), (12.5, 13), (14.5, 25), (16.5, 15), (18.5, 22), (20, 17.5), (21, 19), (23, 19)]
    ic.mark(ic.line(pts, 1.6), 'pink' if ic.style != 'heritage' else 'accent')


def d_module(ic):
    page(ic)
    for i, x in enumerate((10, 15, 20)):                 # a tracker's pattern: three channels of notes
        for j, y in enumerate((12, 15.5, 19, 22.5, 26)):
            if (i * 3 + j) % 4 != 3:
                ic.mark(ic.rect(x, y, x + 3.4, y + 1.8), ('purple', 'accent', 'ink')[(i + j) % 3])


def d_archive(ic):
    page(ic)
    for y in range(4, 28, 4):                            # a zip down the middle
        ic.mark(ic.rect(14, y, 16, y + 2), 'ink')
        ic.mark(ic.rect(16, y + 2, 18, y + 4), 'ink')
    ic.body(ic.rect(12, 19, 20, 27, 1), 'amber')
    ic.mark(ic.rect(14.5, 22, 17.5, 24), 'dark')


def d_program(ic):
    ic.body(ic.rect(3, 5, 29, 27, 3), 'dark' if ic.style != 'undercity' else 'accent')
    ic.mark(ic.rect(5, 10, 27, 25), 'light' if ic.style == 'daylight' else 'white' if ic.style == 'heritage' else
            '#0B0E12')
    ic.mark(ic.circ(7, 7.5, 1), 'red')
    ic.mark(ic.circ(10, 7.5, 1), 'amber')
    # a cube inside: the program's own thing
    c = [(16, 12.5), (22, 15.5), (16, 18.5), (10, 15.5)]
    ic.body(ic.poly(c), 'accent')
    ic.body(ic.poly([(10, 15.5), (16, 18.5), (16, 24), (10, 21)]), 'back')
    ic.body(ic.poly([(16, 18.5), (22, 15.5), (22, 21), (16, 24)]), 'folder')


def d_script(ic):
    page(ic)
    ic.mark(ic.line([(10, 13), (13, 16), (10, 19)], 1.6), 'green')
    ic.mark(ic.line([(15, 19), (21, 19)], 1.6), 'green')
    lines(ic, 10, 22, [24] if ic.small else [23.5, 27], w=1.2)


def d_font(ic):
    page(ic)
    ic.mark(ic.poly([(9, 27), (14.2, 11), (17.8, 11), (23, 27), (20, 27), (16, 14.5), (12, 27)]), 'red')
    ic.mark(ic.rect(12.5, 21, 19.5, 23), 'red')


def d_package(ic):
    top = [(16, 3), (29, 9), (16, 15), (3, 9)]
    ic.body(ic.poly([(3, 9), (16, 15), (16, 30), (3, 24)]), 'amber')
    ic.body(ic.poly([(16, 15), (29, 9), (29, 24), (16, 30)]), 'brown')
    ic.body(ic.poly(top), 'amber' if ic.style != 'daylight' else '#F2C14E')
    ic.mark(ic.poly([(8.5, 6.4), (21.5, 12.4), (23.5, 11.4), (10.5, 5.4)]), 'white', 0.8)


def d_config(ic):
    page(ic)
    for i, (y, k) in enumerate(((13, 18), (19, 12), (25, 16))):
        ic.mark(ic.line([(10, y), (22, y)], 1.2), 'grey')
        ic.body(ic.circ(k, y, 2.2), 'accent')


def d_document(ic):
    page(ic)
    ic.mark(ic.rect(10, 10, 21, 13), 'accent')
    lines(ic, 10, 22, [17, 20.5, 24, 27.5] if not ic.small else [18, 23], w=1.2, short=(3,))


def d_folder(ic, open_=False):
    ic.body(ic.poly([(3, 7), (12, 7), (14.5, 10), (29, 10), (29, 26), (3, 26)]), 'back')
    if open_:
        ic.body(ic.poly([(7, 13), (25, 13), (25, 24), (7, 24)]), 'paper')
        ic.body(ic.poly([(1.5, 15), (27, 15), (30.5, 28), (5, 28)]), 'folder')
    else:
        ic.body(ic.rect(3, 13, 29, 28, 2), 'folder')
        if ic.style == 'daylight':
            ic.mark(ic.rect(4, 14, 28, 15), 'white', 0.35)


def d_folder_open(ic):
    d_folder(ic, True)


def d_home(ic):
    ic.body(ic.rect(7, 14, 25, 29, 1), 'light' if ic.style != 'undercity' else 'accent')
    ic.body(ic.poly([(3, 15.5), (16, 4), (29, 15.5), (26, 17.5), (16, 8.5), (6, 17.5)]), 'red')
    ic.body(ic.rect(13.5, 20, 18.5, 29), 'brown' if ic.style != 'undercity' else 'amber')
    ic.mark(ic.rect(20.5, 18, 23.5, 21), 'sky')


def d_disk(ic):
    ic.body(ic.rect(2, 9, 30, 24, 3), 'metal')
    ic.mark(ic.rect(5, 18, 21, 19.5), 'grey')
    ic.mark(ic.circ(25.5, 18.8, 1.6), 'green')
    if not ic.small:
        ic.mark(ic.rect(5, 12, 27, 13), 'white', 0.5)


def d_floppy(ic):
    ic.body(ic.poly([(4, 4), (26, 4), (28, 6), (28, 28), (4, 28)]), 'folder' if ic.style != 'heritage' else 'dark')
    ic.body(ic.rect(10, 4, 22, 12), 'metal')
    ic.mark(ic.rect(17, 5.5, 20, 10.5), 'dark' if ic.style != 'undercity' else 'folder')
    ic.body(ic.rect(8, 16, 24, 28), 'paper')
    lines(ic, 10.5, 21.5, [20, 24] if not ic.small else [21], w=1.1)


def d_cd(ic):
    ic.body(ic.circ(16, 16, 13.5), 'metal' if ic.style != 'undercity' else 'accent')
    if ic.style == 'daylight':
        ic.mark(ic.poly([(16, 16), (5, 6), (12, 3)]), '#E6D7F5', 0.7)
        ic.mark(ic.poly([(16, 16), (27, 26), (20, 29)]), '#D6EFF5', 0.7)
    ic.body(ic.circ(16, 16, 4.5), 'light' if ic.style != 'undercity' else 'grey')
    ic.mark(ic.circ(16, 16, 1.8), 'dark')


def d_ram(ic):
    ic.body(ic.rect(4, 8, 28, 24, 1), 'green' if ic.style != 'undercity' else 'accent')
    for x in range(6, 27, 4):
        ic.mark(ic.rect(x, 25, x + 2, 28.5), 'amber')
        ic.mark(ic.rect(x, 4.5, x + 2, 8), 'amber')
    ic.body(ic.rect(8, 12, 15, 20), 'dark')
    ic.body(ic.rect(17, 12, 24, 20), 'dark')


def d_network(ic):
    ic.body(ic.circ(16, 16, 13), 'accent')
    w = 1.2
    ic.mark(ic.line([(3.5, 16), (28.5, 16)], w, False), 'white', 0.85)
    ic.mark(ic.line([(16, 3.5), (16, 28.5)], w, False), 'white', 0.85)
    e = ic._im()
    ImageDraw.Draw(e).ellipse([9.5 * ic.k, 3 * ic.k, 22.5 * ic.k, 29 * ic.k], outline=255, width=int(max(ic.px, w * ic.k)))
    ic.mark(e, 'white', 0.85)
    if not ic.small:
        for y in (9.5, 22.5):
            ic.mark(ic.line([(6, y), (26, y)], 1.0, False), 'white', 0.6)


def d_trash(ic):
    ic.body(ic.poly([(7, 10), (25, 10), (23.5, 29), (8.5, 29)]), 'grey' if ic.style != 'undercity' else 'red')
    ic.body(ic.rect(5, 6, 27, 10, 1), 'grey' if ic.style != 'undercity' else 'red')
    ic.body(ic.rect(12.5, 3.5, 19.5, 6.5, 1), 'grey' if ic.style != 'undercity' else 'red')
    for x in (12, 16, 20):
        ic.mark(ic.line([(x, 13), (x, 26)], 1.3), 'dark' if ic.style != 'undercity' else 'red', 0.7)


def d_terminal(ic):
    ic.body(ic.rect(2, 4, 30, 28, 3), 'dark')
    ic.mark(ic.line([(7, 11), (11, 15), (7, 19)], 1.8), 'green' if ic.style != 'heritage' else 'accent')
    ic.mark(ic.line([(13.5, 19), (20, 19)], 1.8), 'green' if ic.style != 'heritage' else 'accent')
    if ic.style == 'heritage':
        ic.mark(ic.rect(3, 5, 29, 7), 'folder')


def d_files(ic):
    # a cabinet of two drawers (a nod to drawers, drawn our own way)
    ic.body(ic.rect(4, 3, 28, 29, 2), 'folder' if ic.style != 'heritage' else 'light')
    for y0 in (6, 17):
        ic.body(ic.rect(7, y0, 25, y0 + 9, 1), 'light' if ic.style != 'heritage' else 'folder')
        ic.body(ic.rect(12.5, y0 + 3.5, 19.5, y0 + 5.5, 1), 'ink' if ic.style != 'undercity' else 'accent')


def gear(ic, cx, cy, r0, r1, teeth=8):
    pts = []
    for i in range(teeth * 4):
        a = i / (teeth * 4) * 2 * np.pi
        r = r1 if (i % 4) in (0, 1) else r0
        pts.append((cx + r * np.cos(a), cy + r * np.sin(a)))
    return ic.poly(pts)


def d_settings(ic):
    g = ic.sub(gear(ic, 16, 16, 10.5, 14), ic.circ(16, 16, 4.5))
    ic.body(g, 'grey' if ic.style != 'undercity' else 'accent')


def d_screen(ic):
    ic.body(ic.rect(2, 4, 30, 23, 2), 'dark')
    ic.mark(ic.rect(4.5, 6.5, 27.5, 20.5), 'accent' if ic.style != 'undercity' else '#10343A')
    if ic.style == 'daylight':
        ic.mark(ic.poly([(4.5, 20.5), (12, 13), (17, 17), (21, 12), (27.5, 18), (27.5, 20.5)]), 'sky', 0.8)
    ic.body(ic.poly([(13, 23), (19, 23), (20.5, 27), (11.5, 27)]), 'metal')
    ic.body(ic.rect(8, 27, 24, 29.5, 1), 'metal')


def d_mouse(ic):
    ic.body(ic.rect(8, 3, 24, 29, 8 if ic.style != 'undercity' else 4), 'light' if ic.style != 'undercity' else 'accent')
    ic.mark(ic.line([(16, 3.5), (16, 12)], 1.1, False), 'ink')
    ic.mark(ic.line([(8.5, 12), (23.5, 12)], 1.1, False), 'ink')
    ic.mark(ic.rect(9, 4, 15.5, 11.5, 3), 'accent' if ic.style != 'undercity' else 'pink', 0.85)


def d_editor(ic):
    page(ic, 4, 2, 24, 30)
    lines(ic, 8, 20, [10, 14, 18] if not ic.small else [11, 16], w=1.2)
    ic.body(ic.poly([(14, 27), (26, 13), (29.5, 16.5), (17.5, 30), (13, 31)]), 'amber')
    ic.mark(ic.poly([(14, 27), (17.5, 30), (13, 31)]), 'dark')
    ic.mark(ic.poly([(25, 14.2), (26, 13), (29.5, 16.5), (28.4, 17.8)]), 'red')


def d_viewer(ic):
    ic.body(ic.rect(2, 5, 27, 25, 1), 'paper')
    landscape(ic, 4.5, 7.5, 24.5, 22.5)
    ic.body(ic.ring(22, 21, 6, 2.2 if not ic.small else 2.8), 'dark' if ic.style != 'undercity' else 'accent')
    ic.mark(ic.line([(26.3, 25.3), (29.8, 28.8)], 2.6), 'dark' if ic.style != 'undercity' else 'accent')


def d_player(ic):
    ic.body(ic.circ(16, 16, 14), 'accent')
    ic.mark(ic.poly([(12.5, 9), (23.5, 16), (12.5, 23)]), 'white' if ic.style != 'undercity' else 'accent')


def d_search(ic):
    ic.body(ic.ring(13, 13, 10, 3 if not ic.small else 3.6), 'grey' if ic.style != 'undercity' else 'accent')
    ic.mark(ic.circ(13, 13, 7), 'sky', 0.45)
    ic.body(ic.poly([(19, 21.5), (21.5, 19), (29.5, 27), (27, 29.5)]), 'dark' if ic.style != 'undercity' else 'accent')


def d_zenith(ic):
    # the mark: the sun's path over the horizon, the sun at its highest point (the zenith)
    w = 2.6 if not ic.small else 3.4
    ic.body(ic.sub(ic.sub(ic.circ(16, 25, 13), ic.circ(16, 25, 13 - w)), ic.rect(0, 25, 32, 32)), 'accent')
    ic.body(ic.rect(1.5, 25, 30.5, 25 + w, 1), 'accent')
    ic.body(ic.circ(16, 12, 5.2), 'amber' if ic.style != 'undercity' else 'red')


def d_info(ic):
    ic.body(ic.circ(16, 16, 14), 'accent')
    ic.mark(ic.circ(16, 9.5, 2.2), 'white' if ic.style != 'undercity' else 'accent')
    ic.mark(ic.rect(14, 13.5, 18, 24, 1), 'white' if ic.style != 'undercity' else 'accent')


# ---- D73: the small tools' icons and the calendar's
def d_calculator(ic):
    ic.body(ic.rect(6, 2, 26, 30, 3), 'dark' if ic.style != 'undercity' else 'accent')
    ic.mark(ic.rect(9, 5, 23, 11, 1), 'sky' if ic.style == 'daylight' else 'green' if ic.style == 'heritage' else
            '#0B0E12')
    if ic.style == 'undercity':
        ic.mark(ic.rect(15, 7, 21.5, 9), 'accent')
    rows = (14, 19, 24) if ic.small else (14, 18.5, 23)
    for j, y in enumerate(rows):
        for i, x in enumerate((9, 14, 19)):
            last = i == 2 and j == len(rows) - 1
            ic.mark(ic.rect(x, y, x + 4, y + (3.6 if ic.small else 3.2), 0.6),
                    'amber' if last else 'light' if ic.style != 'undercity' else 'grey')


def d_monitor(ic):
    ic.body(ic.rect(2, 4, 30, 28, 3), 'dark')
    base = 24.5
    for k, (x, h) in enumerate(((6, 5), (10.5, 9), (15, 6.5), (19.5, 12), (24, 8))):
        ic.mark(ic.rect(x, base - h, x + 3, base), 'green' if ic.style != 'heritage' else 'accent', 0.55)
    ic.mark(ic.line([(5, 18), (9, 15), (13, 17), (17, 9), (21, 13), (27, 8)], 1.6),
            'accent' if ic.style != 'heritage' else 'white')


def d_camera(ic):
    c = 'dark' if ic.style != 'undercity' else 'accent'
    ic.body(ic.poly([(11, 6), (20, 6), (22.5, 10), (9, 10)]), c)
    ic.body(ic.rect(3, 9, 29, 27, 3), 'grey' if ic.style == 'daylight' else c)
    ic.body(ic.circ(16, 18, 7.2), 'light' if ic.style != 'undercity' else 'grey')
    ic.mark(ic.circ(16, 18, 4.6), 'dark' if ic.style != 'undercity' else '#0B0E12')
    ic.mark(ic.circ(17.5, 16.5, 1.5), 'sky' if ic.style != 'undercity' else 'accent')
    ic.mark(ic.rect(23, 11.5, 26.5, 14, 0.6), 'amber')


def d_software(ic):
    ic.body(ic.poly([(5, 10), (27, 10), (25.5, 29), (6.5, 29)]), 'accent' if ic.style != 'heritage' else 'folder')
    hd = ic._im()
    ImageDraw.Draw(hd).arc([10.5 * ic.k, 3.5 * ic.k, 21.5 * ic.k, 15 * ic.k], 180, 360, fill=255,
                           width=int(max(ic.px, 1.8 * ic.k)))
    ic.mark(hd, 'dark' if ic.style != 'undercity' else 'accent')
    ic.mark(ic.line([(16, 14.5), (16, 24)], 2.0), 'white' if ic.style != 'undercity' else 'accent')
    ic.mark(ic.line([(11.5, 20), (16, 24.5), (20.5, 20)], 2.0), 'white' if ic.style != 'undercity' else 'accent')


def d_help(ic):
    ic.body(ic.circ(16, 16, 14), 'green' if ic.style != 'undercity' else 'teal')
    w = 2.6 if not ic.small else 3.2
    q = ic._im()
    ImageDraw.Draw(q).arc([11 * ic.k, 7 * ic.k, 21 * ic.k, 17 * ic.k], 200, 400, fill=255, width=int(max(ic.px, w * ic.k)))
    ic.mark(q, 'white' if ic.style != 'undercity' else 'teal')
    ic.mark(ic.line([(18.3, 15.6), (16, 17.6), (16, 20)], w), 'white' if ic.style != 'undercity' else 'teal')
    ic.mark(ic.circ(16, 24.2, w * 0.7), 'white' if ic.style != 'undercity' else 'teal')


def d_markdown(ic):
    page(ic)
    ic.body(ic.rect(8.5, 13, 23.5, 25, 1.5), 'dark' if ic.style != 'undercity' else 'accent')
    m = 'white' if ic.style != 'undercity' else 'accent'
    ic.mark(ic.line([(11, 22.5), (11, 15.5), (13.5, 19), (16, 15.5), (16, 22.5)], 1.3, False), m)
    ic.mark(ic.line([(19.8, 15.5), (19.8, 22)], 1.3, False), m)
    ic.mark(ic.poly([(17.6, 19.6), (22, 19.6), (19.8, 22.8)]), m)


def d_archiver(ic):
    ic.body(ic.poly([(3, 10), (16, 5), (29, 10), (16, 15)]), 'amber' if ic.style != 'daylight' else '#F2C14E')
    ic.body(ic.poly([(3, 10), (16, 15), (16, 30), (3, 25)]), 'amber')
    ic.body(ic.poly([(16, 15), (29, 10), (29, 25), (16, 30)]), 'brown')
    for y in range(16, 29, 3):                           # a zip down the front edge
        ic.mark(ic.rect(14.6, y, 16, y + 1.5), 'dark')
        ic.mark(ic.rect(16, y + 1.5, 17.4, y + 3), 'dark')
    ic.body(ic.rect(13.6, 13.5, 18.4, 17.5, 1), 'metal')


def d_pdf(ic):
    page(ic)
    lines(ic, 10, 22, [8, 11.5] if not ic.small else [8], w=1.2)
    ic.body(ic.rect(4, 16, 28, 26, 1.5), 'red')
    t = 'white'
    if ic.small:
        ic.mark(ic.rect(7, 19, 25, 23), t, 0.9)
        ic.mark(ic.rect(12.5, 19, 13.5, 23), 'red')
        ic.mark(ic.rect(18.5, 19, 19.5, 23), 'red')
    else:                                                # three letters drawn as strokes: P D F
        ic.mark(ic.line([(8, 24), (8, 18), (11, 18), (11.8, 19.5), (11, 21), (8, 21)], 1.2, False), t)
        ic.mark(ic.line([(14.5, 18), (14.5, 24), (16.5, 24), (18, 22.5), (18, 19.5), (16.5, 18), (14.5, 18)], 1.2, False), t)
        ic.mark(ic.line([(25, 18), (21, 18), (21, 24)], 1.2, False), t)
        ic.mark(ic.line([(21, 21), (24, 21)], 1.2, False), t)


def d_calendar(ic):
    ic.body(ic.rect(4, 6, 28, 29, 2), 'paper')
    ic.body(ic.rect(4, 6, 28, 12.5, 2), 'red')
    for x in (10, 22):
        ic.mark(ic.rect(x - 1, 3, x + 1, 9, 1), 'dark' if ic.style != 'undercity' else 'grey')
    cells = [(7.5 + c * 4.5, 15 + r * 4) for r in range(3) for c in range(4)] if not ic.small else \
        [(8 + c * 6, 15.5 + r * 5.5) for r in range(2) for c in range(3)]
    for i, (x, y) in enumerate(cells):
        hi = i == (6 if not ic.small else 4)
        ic.mark(ic.rect(x, y, x + (3 if not ic.small else 4), y + (2.6 if not ic.small else 3.5)),
                'accent' if hi else 'grey', 1.0 if hi else 0.8)


def d_mail(ic):
    """an envelope: the flap's V in the paper, a red stamp's corner when there is room"""
    ic.body(ic.rect(3, 8, 29, 26, 2), 'paper')
    ic.mark(ic.line([(4.5, 9.5), (16, 18.5), (27.5, 9.5)], 1.6 if not ic.small else 2.0, False), 'accent')
    if not ic.small:
        ic.mark(ic.line([(4.5, 24.5), (12.5, 17.5)], 1.0, False), 'grey', 0.8)
        ic.mark(ic.line([(27.5, 24.5), (19.5, 17.5)], 1.0, False), 'grey', 0.8)


# ---- D77: Zenith IRC's icon: two speech bubbles
def d_chat(ic):
    ic.body(ic.rect(10, 4, 30, 18, 4), 'accent' if ic.style != 'heritage' else 'folder')
    ic.body(ic.poly([(23, 17), (28, 17), (27.5, 22)]), 'accent' if ic.style != 'heritage' else 'folder')
    front = 'paper' if ic.style != 'undercity' else 'dark'
    ic.body(ic.rect(2, 10, 22, 25, 4), front)
    ic.body(ic.poly([(6, 24), (11, 24), (5, 30)]), front)
    dot = 'dark' if ic.style != 'undercity' else 'accent'
    for x in ((7, 12, 17) if not ic.small else (8, 16)):
        ic.mark(ic.circ(x, 17.5, 1.6 if not ic.small else 2.2), dot)


DRAW = {n: globals()['d_' + n.replace('-', '_')] for n in NAMES}


def to_png(arr, path):
    a = arr[..., 3:4]
    c = np.where(a > 0, arr[..., :3] / np.maximum(a, 1e-6), 0)
    out = np.concatenate([c, a], axis=2)
    Image.fromarray(np.clip(out * 255 + 0.5, 0, 255).astype(np.uint8), 'RGBA').save(path, optimize=True)


def render(style, name, n):
    ic = Icon(style, n)
    DRAW[name](ic)
    return ic.done()


def write_icons(out, style):
    d = os.path.join(out, style, 'icons')
    total = 0
    for n in (16, 32, 64):
        os.makedirs(os.path.join(d, str(n)), exist_ok=True)
        for name in NAMES:
            p = os.path.join(d, str(n), name + '.png')
            if FAMILY.get(style, style) == 'heritage' and n == 64:          # pixels doubled, as a 1x picture shown at 2x
                im = Image.open(os.path.join(d, '32', name + '.png'))
                im.resize((64, 64), Image.NEAREST).save(p, optimize=True)
            else:
                to_png(render(style, name, n), p)
            total += os.path.getsize(p)
    return total


def sheet(out, style, bg, path):
    """every icon at 16, 32 and 64 on the theme's window colour, as the server draws them (for the partner)"""
    from PIL import Image as I
    cols = 8
    rows = (len(NAMES) + cols - 1) // cols
    W, H = 24 + cols * 88, 24 + rows * 120
    im = I.new('RGB', (W, H), bg)
    d = os.path.join(out, style, 'icons')
    for i, name in enumerate(NAMES):
        x, y = 24 + i % cols * 88, 24 + i // cols * 120
        for n, (dx, dy) in ((16, (0, 0)), (32, (24, 0)), (64, (0, 40))):
            p = I.open(os.path.join(d, str(n), name + '.png')).convert('RGBA')
            im.paste(p, (x + dx, y + dy), p)
    im.save(path)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(
        __file__))), 'display', 'zt', 'themes')
    for st in ROLES:
        print('mkicons: %s: %d icons, %d bytes' % (st, len(NAMES) * 3, write_icons(out, st)))


if __name__ == '__main__':
    main()
