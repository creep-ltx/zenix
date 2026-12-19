/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's font sizes (DESIGN D82 section 5, D94 docs/d94-render.md): which of the display server's fonts a page's
 * text size takes. Shared by the drawing (zplot.c) and the PC's headless front end (tools/host/browser-host.c with
 * ZFONTS), so the render harness measures exactly what Zenix draws.
 * A server font's "size" is its height in lines: ttf2font fits the Latin-1 characters' whole extent (accents on
 * capitals included) into it, which for the Go family is 2367 font units of a 2048-unit em: a 16-line Go has a
 * 13.8-pixel em. CSS sizes are ems. */
#ifndef ZFONT_H
#define ZFONT_H

#define ZFONT_SPAN 2367                 /* the Go family's Latin-1 extent in units of its 2048-unit em */
#define ZFONT_UPEM 2048

/* the font in lines for a size in pt * PLOT_STYLE_SCALE (NetSurf's plot style; CSS pixels = pt * 4/3): the font whose
 * em is the size (D94: before, the size in pixels was taken as the lines, so every text was drawn 13.5 % small, and
 * snapped to seven sizes). Every line up to 24 (20-pixel text), every second up to 40, every fourth above, at most
 * 64 (the server's tallest): each size is a ttf2font run once and a cached file, so the big ones are shared. */
static inline int zfont_lines(long size_pt_scaled, int radix)
{
    long px_u = size_pt_scaled * 4 / 3;                 /* pixels << radix */
    int l = (int)((px_u * ZFONT_SPAN / ZFONT_UPEM + (1L << (radix - 1))) >> radix);
    if (l > 24) l = l > 40 ? (l + 2) / 4 * 4 : (l + 1) / 2 * 2;
    return l < 8 ? 8 : l > 64 ? 64 : l;
}

/* (D107) the stretch that makes a font of `lines` advance as the font of the CSS size would (O_RTEXT's TA_FRAC: x
 * k / 2048, k 1792-2303): its em is lines * 2048 / 2367 pixels, the size's px; so k = 2048 px / em */
static inline int zfont_stretch(long size_pt_scaled, int radix, int lines)
{
    long px_u = size_pt_scaled * 4 / 3;
    long k = (px_u * ZFONT_SPAN / lines + (1L << (radix - 1))) >> radix;
    return k < 1792 ? 1792 : k > 2303 ? 2303 : (int)k;
}
/* the pen's step in 1/64 pixel for a glyph whose exact advance is a64 (1/64), stretched by k (the server's rule) */
static inline int zfont_step(int a64, int k) { return k == 2048 ? a64 : (a64 * k + 1024) >> 11; }

#endif
