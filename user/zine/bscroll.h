/* SPDX-License-Identifier: GPL-2.0-only */
/* Scroll bars, one drawing for all who show them: Intuition's proportional gadgets (ggad.c), GadTools' sliders, scrollers
 * and list views (ggt.c), propgclass and the arrow images (libs/boopsi.c). Every rule and shape measured, pixel by pixel,
 * on AmigaOS 3.2.1 (docs/d57-zine-guest.md 23.3). The includer gives BS_FILL(rp, pen, x0, y0, x1, y1) and
 * BS_PAT(rp, pen, x0, y0, x1, y1), the same through the RastPort's area pattern. */
/* the trough: every other pixel dark, the next line's between them (the RastPort's own pattern kept) */
static void bs_dots(u8 *rp, u32 dark, u32 back, int x0, int y0, int x1, int y1)
{
    static const u16 dots[2] = { 0x5555, 0xAAAA };
    if (x1 < x0 || y1 < y0)
        return;
    BS_FILL(rp, back, x0, y0, x1, y1);
    u32 op = P32(rp, 8);                /* AreaPtrn, AreaPtSz */
    u8 os = P8(rp, 29);
    P32(rp, 8) = (u32)dots, P8(rp, 29) = 1, P8(rp, 28) = 0;     /* JAM1 */
    BS_PAT(rp, dark, x0, y0, x1, y1);
    P32(rp, 8) = op, P8(rp, 29) = os, P8(rp, 28) = 1;
}
/* a raised box, its sides sx wide */
static void bs_box(u8 *rp, u32 shine, u32 dark, u32 in, int x, int y, int w, int h, int sx)
{
    int x1 = x + w - 1, y1 = y + h - 1;
    BS_FILL(rp, shine, x, y, x1 - 1, y);
    BS_FILL(rp, shine, x, y, x + sx - 1, y1 - (sx > 1));
    BS_FILL(rp, dark, x1, y, x1, y1);
    BS_FILL(rp, dark, x1 - sx + 1, y + 1, x1, y1);
    BS_FILL(rp, dark, x + (sx > 1), y1, x1, y1);
    if (sx > 1)
        BS_FILL(rp, shine, x, y1, x, y1);
    BS_FILL(rp, in, x + sx, y + 1, x1 - sx, y1 - 1);
}
/* Intuition's proportional gadget. look: BS_NEW PROPNEWLOOK (dots, a light knob; plain: an even trough, a solid dark
 * knob), BS_FRAME not PROPBORDERLESS, BS_VERT it moves up and down, BS_HELD. back: the trough's colour, in: the knob's */
enum { BS_NEW = 1, BS_FRAME = 2, BS_VERT = 4, BS_HELD = 8 };
static __attribute__((unused)) void bs_prop(u8 *rp, int look, const int *o, const int *k, u32 shine, u32 dark, u32 back, u32 in)
{
    int x = o[0], y = o[1], w = o[2], h = o[3], kx = k[0], ky = k[1], kw = k[2], kh = k[3], nw = look & BS_NEW;
    if (look & BS_FRAME) {
        int s = nw ? 1 : 2;
        BS_FILL(rp, dark, x, y, x + w - 1, y);
        BS_FILL(rp, dark, x, y + h - 1, x + w - 1, y + h - 1);
        BS_FILL(rp, dark, x, y, x + s - 1, y + h - 1);
        BS_FILL(rp, dark, x + w - s, y, x + w - 1, y + h - 1);
        x += s, y++, w -= 2 * s, h -= 2;
    }
    if (!nw) {
        BS_FILL(rp, back, x, y, x + w - 1, y + h - 1);
        BS_FILL(rp, look & BS_HELD ? shine : dark, kx, ky, kx + kw - 1, ky + kh - 1);
        return;
    }
    bs_dots(rp, dark, back, x, y, x + w - 1, y + h - 1);
    if (look & BS_FRAME) {              /* a dark line before and after the knob, the way it moves */
        int v = (look & BS_VERT) != 0;
        BS_FILL(rp, dark, kx, ky, kx + kw - 1, ky + kh - 1);
        BS_FILL(rp, in, kx + !v, ky + v, kx + kw - 1 - !v, ky + kh - 1 - v);
    } else
        bs_box(rp, shine, dark, in, kx, ky, kw, kh, 1);
}
/* a scroll arrow in the middle of a box: dir 0 left, 1 up, 2 right, 3 down; two spans a row. In a window's border 10
 * wide, GadTools' (small) 8 */
static __attribute__((unused)) void bs_arrow(u8 *rp, u32 pen, int x, int y, int w, int h, int dir, int small)
{
    static const s8 v[2][5][4] = { { { 4, 5, 4, 5 }, { 3, 6, 3, 6 }, { 2, 7, 2, 7 }, { 1, 3, 6, 8 }, { 0, 1, 8, 9 } },
                                   { { 3, 4, 3, 4 }, { 2, 5, 2, 5 }, { 2, 3, 5, 6 }, { 1, 2, 5, 6 }, { 0, 1, 6, 7 } } };
    static const s8 l[4][2] = { { 4, 7 }, { 0, 4 }, { 0, 3 }, { 3, 7 } };
    if (dir & 1) {
        x += (w - (small ? 8 : 10)) / 2, y += (h - 5) / 2;
        for (int k = 0; k < 5; k++) {
            const s8 *r = v[small != 0][dir == 1 ? k : 4 - k];
            BS_FILL(rp, pen, x + r[0], y + k, x + r[1], y + k);
            if (r[2] > r[1])
                BS_FILL(rp, pen, x + r[2], y + k, x + r[3], y + k);
        }
        return;
    }
    x += (w - 8) / 2, y += (h - 4) / 2;
    for (int k = 0; k < 4; k++)
        BS_FILL(rp, pen, dir ? x + 7 - l[k][1] : x + l[k][0], y + k, dir ? x + 7 - l[k][0] : x + l[k][1], y + k);
}
