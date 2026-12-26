/* SPDX-License-Identifier: GPL-2.0-only */
/* The colours a text cell is drawn in, shared by the console's two drawing files (gfx.c 8 x 8, row7.c 7 x 7) and
 * their host tests. */
#ifndef GFXPEN_H
#define GFXPEN_H
#define HOT __attribute__((optimize("O2")))     /* the files are built -Os (cold set-up code); drawing is not */
#define STRIDE  80                      /* bytes per plane per line */

/* 2 planes: what each of the eight ANSI colours becomes (warm ones red, cool ones cyan) */
static const u8 map2[8] = { 0, 1, 2, 1, 2, 1, 2, 3 };

/* the colours a cell is drawn in at this depth (more than one plane): *fg, *bg; bold added for a bright colour at 2
 * or 3 planes, and inverse applied -> the attributes then */
static inline __attribute__((always_inline)) HOT u32 pens(u32 attr, u32 colour, u32 *fgp, u32 *bgp)
{
    u32 fg = colour & 15, bg = colour >> 4;
    if (gfx_depth < 4) {
        if (fg >= 8) {
            fg = fg == 8 ? 7 : fg & 7;
            attr |= 4;
        }
        bg &= 7;
        if (gfx_depth == 2)
            fg = map2[fg], bg = map2[bg];
    }
    if (attr & 1) {
        u32 t = fg;
        if (fg == bg)
            t = gfx_depth == 2 ? 3 : 7, bg = 0;
        fg = bg;
        bg = t;
    }
    *fgp = fg;
    *bgp = bg;
    return attr;
}
#endif
