/* SPDX-License-Identifier: GPL-2.0-only */
/* The pictures in a window's frame gadgets, one drawing for all who show them: the guest's frame (gintui.c), the
 * sysiclass images (libs/boopsi.c) and a screen's bar (libs/zscreen.c). Sizes and shapes measured, pixel by pixel, on a
 * screenshot of an AmigaOS 3.2 Workbench (docs/d57-zine-guest.md 23.3). The includer gives BF_FILL(rp, pen, x0, y0, x1, y1). */
#define BF_CLOSE_W 19                   /* the gadgets' widths; the height is the title bar's (11 with an 8-line font) */
#define BF_WIDE_W 23                    /* zoom, depth, iconify */
#define BF_SIZE_W 18
#define BF_SIZE_H 10
enum { BF_CLOSE, BF_ZOOM, BF_DEPTH, BF_ICONIFY, BF_SIZE };
/* a box: its edge ed (sides sx pixels wide) and its inside */
static void bf_box(u8 *rp, u32 ed, u32 in, int x0, int y0, int x1, int y1, int sx)
{
    BF_FILL(rp, ed, x0, y0, x1, y1);
    BF_FILL(rp, in, x0 + sx, y0 + 1, x1 - sx, y1 - 1);
}
/* the picture in the gadget at x, y, h lines high: dark its edges, light what is lit (an active window's: the shine pen,
 * else the background's), bar the gadget's own colour, back the background's */
static void bf_glyph(u8 *rp, int which, int x, int y, int h, u32 dark, u32 light, u32 bar, u32 back)
{
#define BFY(v) (y + ((v) * (h - 1) + 5) / 10)
    switch (which) {
    case BF_CLOSE:
        bf_box(rp, dark, light, x + 7, BFY(3), x + 11, BFY(7), 1);
        break;
    case BF_ZOOM:
        bf_box(rp, dark, bar, x + 5, BFY(2), x + 17, BFY(8), 1);
        bf_box(rp, dark, light, x + 5, BFY(2), x + 11, BFY(5), 2);
        break;
    case BF_DEPTH:
        bf_box(rp, dark, back, x + 4, BFY(2), x + 14, BFY(6), 1);
        bf_box(rp, dark, light, x + 8, BFY(4), x + 18, BFY(8), 1);
        break;
    case BF_ICONIFY:
        bf_box(rp, dark, bar, x + 5, BFY(2), x + 17, BFY(8), 1);
        bf_box(rp, dark, light, x + 5, BFY(6), x + 10, BFY(8), 1);
        break;
    case BF_SIZE:                       /* (always 18 x 10) */
        BF_FILL(rp, dark, x + 4, y + 7, x + 14, y + 7);
        for (int i = 0; i < 5; i++) {
            int l = x + 12 - 2 * i;
            BF_FILL(rp, dark, l, y + 2 + i, x + 14, y + 2 + i);
            if (i)
                BF_FILL(rp, light, l + 2, y + 2 + i, x + 13, y + 2 + i);
        }
        break;
    }
#undef BFY
}
