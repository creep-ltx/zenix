/* SPDX-License-Identifier: GPL-2.0-only */
/* graphics' drawing calls over a RastPort's layer (DESIGN D57, docs/d57-zine-guest.md 14.3): bdraw.c's primitives once per
 * rectangle of the clip region (GL_EACH), then the change told (gx_drew). In the guest runtime, and in the whole-machine
 * mode's layers.library (libs/tlayers.c, docs/d29-zine.md 16.25), so it asks nothing of windows. Moved out of gintui.c
 * unchanged. Written from the RKRM and the autodocs; never from AmigaOS code. */
#include "guest.h"

void g_RectFill(u8 *rp, s16 x0, s16 y0, s16 x1, s16 y1);
u32 g_Text(u8 *rp, const u8 *str, u16 n)
{
    if (!rp || n >= 0x8000)             /* (a count of -1 draws nothing on AmigaOS 3.1: req.library's, 23.54) */
        return 0;
    int x = S16(rp, RP_cp_x), y = S16(rp, RP_cp_y), h = P16(rp, 58), base = P16(rp, 62);
    u32 w = c_TextLength(rp, (const char *)str, n), r = 0;
    GL_EACH(rp, r = c_Text(rp, str, n));
    int ex = P8(rp, 56) & 7 ? h / 2 + 8 : 1;       /* (a style's letters reach out of their cells) */
    gx_drew(rp, x - ex, y - base - 1, x + (int)w + ex + 1, y - base + h + 1);
    return r;
}
void g_RectFill(u8 *rp, s16 x0, s16 y0, s16 x1, s16 y1)
{
    GL_EACH(rp, c_RectFillPat(rp, x0, y0, x1, y1));
    gx_drew(rp, x0, y0, x1 + 1, y1 + 1);
}
void g_SetRast(u8 *rp, u8 pen)
{
    GL_EACH(rp, c_SetRast(rp, pen));
    gx_drew(rp, -30000, -30000, 30000, 30000);
}
void g_Draw(u8 *rp, s16 x, s16 y)
{
    int x0 = rp ? S16(rp, RP_cp_x) : 0, y0 = rp ? S16(rp, RP_cp_y) : 0;
    GL_EACH(rp, c_Draw(rp, x, y));
    gx_drew(rp, (x0 < x ? x0 : x), (y0 < y ? y0 : y), (x0 > x ? x0 : x) + 1, (y0 > y ? y0 : y) + 1);
}
void g_PolyDraw(u8 *rp, s16 n, const s16 *xy)
{
    if (!rp || !xy || n <= 0)
        return;
    int a = S16(rp, RP_cp_x), b = S16(rp, RP_cp_y), c = a, d = b;
    for (s32 k = 0; k < n && k < 4096; k++) {
        int x = xy[2 * k], y = xy[2 * k + 1];
        if (x < a) a = x;
        if (x > c) c = x;
        if (y < b) b = y;
        if (y > d) d = y;
    }
    GL_EACH(rp, c_PolyDraw(rp, n, xy));
    gx_drew(rp, a, b, c + 1, d + 1);
}
s32 g_WritePixel(u8 *rp, s16 x, s16 y)
{
    s32 r = gx_dot(rp, x, y);
    if (r <= 0)
        return r;
    r = -1;                             /* -1 unless some rectangle of the clip held the pixel */
    GL_EACH(rp, if (c_WritePixel(rp, x, y) == 0) r = 0);
    gx_drew(rp, x, y, x + 1, y + 1);
    return r;
}
/* EraseRect(rp a1, xmin d0, ymin d1, xmax d2, ymax d3) (-810): the window's background */
void g_EraseRect(u8 *rp, s16 x0, s16 y0, s16 x1, s16 y1)
{
    if (!rp)
        return;
    u8 *l = (u8 *)P32(rp, RP_Layer);
    u32 hook = gx_layer_ok(l) ? P32(l, LY_BackFill) : 0;
    if (hook) {                         /* the layer's backfill hook, or nothing (g47.c, 23.2) */
        s16 r[4] = { (s16)x0, (s16)y0, (s16)x1, (s16)y1 };
        l_DoHookClipRects(hook, rp, r);
        return;
    }
    u8 fg = P8(rp, RP_FgPen), md = P8(rp, RP_DrawMode);
    P8(rp, RP_FgPen) = (u8)gx_pens[7], P8(rp, RP_DrawMode) = 1;
    g_RectFill(rp, x0, y0, x1, y1);
    P8(rp, RP_FgPen) = fg, P8(rp, RP_DrawMode) = md;
}
/* ClearEOL(rp a1) (-42): from the place to the right edge, the font's height; colour 0, or BgPen when the mode is JAM2 */
void g_ClearEOL(u8 *rp)
{
    if (!rp)
        return;
    const u8 *l = (const u8 *)P32(rp, 0), *bm = (const u8 *)P32(rp, RP_BitMap);
    s32 w = l ? S16(l, 20) - S16(l, 16) : bm ? (s32)zbm_width(bm) - 1 : -1;     /* (a Layer's bounds; a BitMap's bytes a row) */
    s32 x = S16(rp, RP_cp_x), y = S16(rp, RP_cp_y) - P16(rp, 62);
    u8 fg = P8(rp, RP_FgPen), md = P8(rp, RP_DrawMode);
    P8(rp, RP_FgPen) = md & 1 ? P8(rp, RP_BgPen) : 0, P8(rp, RP_DrawMode) = 1;
    if (x <= w)
        g_RectFill(rp, x, y, w, y + P16(rp, 58) - 1);
    P8(rp, RP_FgPen) = fg, P8(rp, RP_DrawMode) = md;
}
void g_SetWriteMask(u8 *rp, u32 m) { if (rp) P8(rp, RP_Mask) = (u8)m; }

/* SetSoftStyle(rp a1, style d0, enable d1) (-90): the style bits the font has no own glyphs for, kept in AlgoStyle (56);
 * AskSoftStyle (-84) the bits that may be set (bold, italic, underlined) */
u32 g_SetSoftStyle(u8 *rp, u32 st, u32 en)
{
    if (!rp)
        return 0;
    P8(rp, 56) = (u8)((P8(rp, 56) & ~en) | (st & en & 7));
    u8 *f = (u8 *)P32(rp, RP_Font);
    return (u32)P8(rp, 56) | (f ? P8(f, 22) : 0);
}
u32 g_AskSoftStyle(u8 *rp) { (void)rp; return 7; }
/* TextExtent(rp a1, string a0, count d0, textExtent a2) (-690): te_Width 0, te_Height 2, te_Extent 4 (MinX, MinY,
 * MaxX, MaxY) */
u32 g_TextExtent(u8 *rp, const char *s, u16 n, s16 *te)
{
    u32 w = c_TextLength(rp, s, n);
    int h = rp ? P16(rp, 58) : 8, base = rp ? P16(rp, 62) : 6;
    if (te)
        te[0] = (s16)w, te[1] = (s16)h, te[2] = 0, te[3] = (s16)-base, te[4] = (s16)(w ? w - 1 : 0), te[5] = (s16)(h - 1 - base);
    return 0;
}
void g_InitRastPort(u8 *rp)
{
    zmemset(rp, 0, RP_SIZEOF);
    P8(rp, RP_Mask) = 0xFF;
    P8(rp, RP_FgPen) = P8(rp, 27) = 1;  /* (AOlPen) */
    P8(rp, RP_DrawMode) = 1;
    P32(rp, RP_linpatcnt) = 0x0F000001, P16(rp, RP_LinePtrn) = 0xFFFF;  /* a solid line, from its first dot */
    c_SetFont(rp, (u8 *)P32(G.gfx, ZO_GfxBase_DefaultFont));
}
/* the 8 bytes before the plane pointers only, as AmigaOS does (the autodoc: "The Planes[8] are not initialized"): a program
 * may own a cut-short BitMap, or call with A0 on its stack (Telekommando, 29.7) */
void g_InitBitMap(u8 *bm, u8 depth, u16 w, u16 h)
{
    P16(bm, ZO_BitMap_BytesPerRow) = (u16)((w + 15) / 16 * 2);
    P16(bm, ZO_BitMap_Rows) = (u16)h;
    P8(bm, ZO_BitMap_Flags) = 0;
    P8(bm, ZO_BitMap_Depth) = (u8)depth;
    P16(bm, ZO_BitMap_pad) = 0;
}
u32 g_GetAPen(u8 *rp) { return rp ? P8(rp, RP_FgPen) : 0; }
u32 g_GetBPen(u8 *rp) { return rp ? P8(rp, RP_BgPen) : 0; }
u32 g_GetDrMd(u8 *rp) { return rp ? P8(rp, RP_DrawMode) : 0; }
void g_SetABPenDrMd(u8 *rp, u32 a, u32 b, u32 m) { c_SetAPen(rp, a), c_SetBPen(rp, b), c_SetDrMd(rp, m); }
/* SetRPAttrsA (-1038), GetRPAttrsA (-1044): RPTAG_Font, APen, BPen, DrMd, OutlinePen, WriteMask, MaxPen */
void g_SetRPAttrsA(u8 *rp, u32 *tags)
{
    zu32 *l = (zu32 *)tags;
    u32 *t;
    while (rp && (t = (u32 *)c_NextTagItem(&l)))
        switch (t[0]) {
        case 0x80000000u: c_SetFont(rp, (u8 *)t[1]); break;
        case 0x80000002u: P8(rp, RP_FgPen) = (u8)t[1]; break;
        case 0x80000003u: P8(rp, RP_BgPen) = (u8)t[1]; break;
        case 0x80000004u: P8(rp, RP_DrawMode) = (u8)t[1]; break;
        case 0x80000005u: P8(rp, 27) = (u8)t[1]; break;
        case 0x80000006u: P8(rp, RP_Mask) = (u8)t[1]; break;
        }
}
void g_GetRPAttrsA(u8 *rp, u32 *tags)
{
    zu32 *l = (zu32 *)tags;
    u32 *t;
    while (rp && (t = (u32 *)c_NextTagItem(&l))) {
        u32 *st = (u32 *)t[1];
        switch (t[0]) {
        case 0x80000000u: *st = P32(rp, RP_Font); break;
        case 0x80000002u: *st = P8(rp, RP_FgPen); break;
        case 0x80000003u: *st = P8(rp, RP_BgPen); break;
        case 0x80000004u: *st = P8(rp, RP_DrawMode); break;
        case 0x80000005u: *st = P8(rp, 27); break;
        case 0x80000006u: *st = P8(rp, RP_Mask); break;
        case 0x80000007u: {                                 /* RPTAG_MaxPen: its BitMap's colours */
            u8 *bm = (u8 *)P32(rp, RP_BitMap);
            *st = 1u << (bm ? P8(bm, ZO_BitMap_Depth) : gx_depth);
            break;
        }
        }
    }
}
