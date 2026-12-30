/* SPDX-License-Identifier: GPL-2.0-only */
/* Intuition's images and texts (Image and IntuiText chains), for the window mode's gadgets and calls, and for the
 * whole-machine mode's layers.library (docs/d29-zine.md 16.25). */
#include "guest.h"

u32 g_OpenFont(const u8 *ta);
/* IntuiText chains (PrintIText's): each at its own offset, its pens and mode, in its own font (23.35) or else the
 * RastPort's; the text's top at y */
void gx_itext(u8 *rp, const u8 *it, int x, int y)
{
    for (int k = 0; it && k < 1000 && c_TypeOfMem((u32)it); k++, it = (const u8 *)P32(it, IT_Next)) {
        const char *t = (const char *)P32(it, IT_Text);
        if (!t)
            continue;
        P8(rp, RP_FgPen) = P8(it, IT_FrontPen);
        P8(rp, RP_BgPen) = P8(it, IT_BackPen);
        P8(rp, RP_DrawMode) = P8(it, IT_DrawMode);
        u8 *old = (u8 *)P32(rp, RP_Font), *f = P32(it, IT_Font) ? (u8 *)g_OpenFont((const u8 *)P32(it, IT_Font)) : 0;
        if (f)
            c_SetFont(rp, f);
        c_Move(rp, (u32)(x + S16(it, IT_Left)), (u32)(y + S16(it, IT_Top) + S16(rp, RP_TxBaseline)));
        c_Text(rp, (const u8 *)t, strlen(t));
        if (f)
            c_SetFont(rp, old), c_CloseFont(f);
    }
}

/* Image chains (DrawImage's): planar data, rows of whole words, plane after plane; PlanePick says which of the
 * canvas's planes get the next plane of data, PlaneOnOff what the others get */
void g_BltBitMapRastPort(const u8 *s, s16 sx, s16 sy, u8 *rp, s16 dx, s16 dy, s16 w, s16 h, u8 mt);
void gx_image(u8 *rp, const u8 *im, int x, int y)
{
    for (int k = 0; im && k < 1000 && c_TypeOfMem((u32)im); k++, im = (const u8 *)P32(im, 16)) {
        int w = S16(im, 4), h = S16(im, 6), d = S16(im, 8);
        if (d == -1) {                  /* a BOOPSI image (CUSTOMIMAGEDEPTH) draws itself: IM_DRAW (16.4) */
            u32 m[5] = { 0x202, (u32)rp, (u32)(x & 0xFFFF) << 16 | (u32)(y & 0xFFFF), 0, (u32)gx_dri_rp(rp) };
            gx_dometh((u8 *)im, m);
            continue;
        }
        const u8 *data = (const u8 *)P32(im, 10);
        u8 pick = P8(im, 14), onoff = P8(im, 15);
        int wpr = (w + 15) / 16 * 2, x0 = x + S16(im, 0), y0 = y + S16(im, 2);
        if (w <= 0 || h <= 0 || w > 2048 || h > 2048)
            continue;
        u8 bm[ZO_BitMap_SIZEOF];        /* a BitMap of the planes as they go in: data, all ones or all zeros (22.19) */
        memset(bm, 0, sizeof bm);
        P16(bm, ZO_BitMap_BytesPerRow) = (u16)wpr, P16(bm, ZO_BitMap_Rows) = (u16)h;
        P8(bm, ZO_BitMap_Depth) = 8;
        for (int pl = 0, src = 0; pl < 8; pl++)
            if (pick >> pl & 1) {
                P32(bm, ZO_BitMap_Planes + 4 * pl) = data && src < d ? (u32)data + (u32)src * (u32)(wpr * h) : 0;
                src++;
            } else
                P32(bm, ZO_BitMap_Planes + 4 * pl) = onoff >> pl & 1 ? ~0u : 0;
        u8 mask = P8(rp, RP_Mask);
        P8(rp, RP_Mask) = 0xFF;         /* (every plane, whatever the RastPort's write mask: measured on 3.1, 23.46) */
        g_BltBitMapRastPort(bm, 0, 0, rp, x0, y0, w, h, 0xC0);
        P8(rp, RP_Mask) = mask;
    }
}

/* DrawImage (-114), PrintIText (-216): onto any RastPort; its window changed, whole */
void g_DrawImage(u8 *rp, const u8 *im, s16 x, s16 y) { if (rp) gx_image(rp, im, x, y); gx_drew(rp, 0, 0, 30000, 30000); }
void g_PrintIText(u8 *rp, const u8 *it, s16 x, s16 y)
{
    if (!rp)
        return;
    u8 fg = P8(rp, RP_FgPen), bg = P8(rp, RP_BgPen), md = P8(rp, RP_DrawMode);
    s16 cx = S16(rp, RP_cp_x), cy = S16(rp, RP_cp_y);
    gx_itext(rp, it, x, y);
    P8(rp, RP_FgPen) = fg, P8(rp, RP_BgPen) = bg, P8(rp, RP_DrawMode) = md;
    S16(rp, RP_cp_x) = cx, S16(rp, RP_cp_y) = cy;
    gx_drew(rp, 0, 0, 30000, 30000);
}
