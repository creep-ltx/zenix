/* SPDX-License-Identifier: GPL-2.0-only */
/* The calls AmigaOS 3.5 to 3.2 added to the libraries in the ROM (V45 to V47), for the guest runtime (DESIGN D57,
 * docs/d57-zine-guest.md 23.2): exec NewMinList; intuition ShowWindow, HideWindow, IntuitionControlA; gadtools' layout by
 * the font's size; layers' hidden layers. gx_v47 makes those libraries say 47, which AmigaOS 3.2's own programs ask for.
 * Written from the autodocs and the NDK's names and numbers; never from AmigaOS code. */
#include "guest.h"

u32 g_OpenFont(const u8 *ta);
u32 gx_hook(u32 hook, const void *obj, const void *msg);
void g_EraseRect(u8 *rp, s16 x0, s16 y0, s16 x1, s16 y1);
void g_WindowToFront(u8 *w);
void g_WindowToBack(u8 *w);

void gx_v47(void)
{
    for (int i = 0; i < G.nlib; i++)
        if (P16(G.lib[i], ZO_Library_lib_Version) == 40)        /* (the ones built in: every other says its own) */
            P16(G.lib[i], ZO_Library_lib_Version) = 47;
}
void g_NewMinList(u32 *l) { l[0] = (u32)(l + 1), l[1] = 0, l[2] = (u32)l; }

/* the desktop has no hidden windows for a program to ask for: hidden is behind them all, shown in front (or behind) */
void g_HideWindow(u8 *w) { g_WindowToBack(w); }
void g_ShowWindow(u8 *w, u32 other)
{
    if (other)                          /* (1 the front, a window: on top of it) */
        g_WindowToFront(w);
    else
        g_WindowToBack(w);
}

/* a layer's backfill hook (V36, V39): what EraseRect and WA_BackFill clear a window with. Kept in the Layer; 0 the
 * window's background, 1 (LAYERS_NOBACKFILL) nothing */
u32 l_InstallLayerHook(u8 *l, u32 hook)
{
    if (!gx_layer_ok(l))
        return 0;
    u32 old = P32(l, LY_BackFill);
    P32(l, LY_BackFill) = hook;
    return old;
}
/* the same for the ground behind all of a Layer_Info's layers (V36): kept there, and the one before it is the answer.
 * A guest's screen has no such ground of its own (its windows are drawn on the screen's bitmap), so it is not called */
#define LI_BlankHook 94            /* graphics/layers.h */
u32 l_InstallLayerInfoHook(u8 *li, u32 hook)
{
    if (!li)
        return 0;
    u32 old = P32(li, LI_BlankHook);
    P32(li, LI_BlankHook) = hook;
    return old;
}
/* the hook once for each rectangle of the layer's clip inside r (its own coordinates; 0: all of it). A hook may draw,
 * and so begin a clip of its own: the rectangles are copied first */
void l_DoHookClipRects(u32 hook, u8 *rp, const s16 *r)
{
    struct { u32 layer; s16 b[4]; s32 ox, oy; } m;
    if (!rp || hook == 1)
        return;
    u8 *l = (u8 *)P32(rp, RP_Layer);
    if (!gx_layer_ok(l)) {              /* no layer: the rectangle as it was given */
        if (!r)
            return;
        m.layer = 0, memcpy(m.b, r, 8), m.ox = r[0], m.oy = r[1];
        if (hook)
            gx_hook(hook, rp, &m);
        else
            g_EraseRect(rp, r[0], r[1], r[2], r[3]);
        return;
    }
    s32 lx = S16(l, LY_MinX), ly = S16(l, LY_MinX + 2);
    if (!hook) {
        u32 own = P32(l, LY_BackFill);
        P32(l, LY_BackFill) = 0;
        g_EraseRect(rp, r ? r[0] : 0, r ? r[1] : 0, r ? r[2] : S16(l, LY_MinX + 4) - lx, r ? r[3] : S16(l, LY_MinX + 6) - ly);
        P32(l, LY_BackFill) = own;
        return;
    }
    s16 c[NCR][4];
    int n = gl_begin(rp), k = 0;
    for (int i = 0; i < n && i < gl_seen; i++) {
        gl_rect(i);
        s32 a = zd_clip.x0, b = zd_clip.y0, x = zd_clip.x1, y = zd_clip.y1;
        if (r) {
            if (a < lx + r[0]) a = lx + r[0];
            if (b < ly + r[1]) b = ly + r[1];
            if (x > lx + r[2]) x = lx + r[2];
            if (y > ly + r[3]) y = ly + r[3];
        }
        if (a <= x && b <= y)
            c[k][0] = (s16)a, c[k][1] = (s16)b, c[k][2] = (s16)x, c[k][3] = (s16)y, k++;
    }
    gl_end();
    for (int i = 0; i < k; i++) {
        m.layer = (u32)l, memcpy(m.b, c[i], 8), m.ox = c[i][0] - lx, m.oy = c[i][1] - ly;
        gx_hook(hook, rp, &m);
        gx_drew(rp, m.ox, m.oy, c[i][2] - lx + 1, c[i][3] - ly + 1);
    }
}

/* gadtools' grid (NG_GRIDLAYOUT): a VisualInfo is the screen, its DrawInfo, then the cell and the grid's corner */
#define VI_CELLW 8
#define VI_CELLH 10
#define VI_LEFT 12
#define VI_TOP 14
#define GT(n) (0x80080000u + (n))
#define NG_GRIDLAYOUT 0x80
u32 g_SetDesignFontA(u8 *v, u8 *ta, const u32 *tags)
{
    if (!v || !ta)
        return 0;
    u8 *f = (u8 *)g_OpenFont(ta);
    if (!f)
        return 0;
    u32 w = P16(f, 24), h = P16(f, 20), mw = c_GetTagData(GT(100), 0, (zu32 *)tags), mh = c_GetTagData(GT(101), 0, (zu32 *)tags);
    c_CloseFont(f);
    P16(v, VI_CELLW) = (u16)(w > mw ? w : mw), P16(v, VI_CELLH) = (u16)(h > mh ? h : mh);
    P16(v, VI_LEFT) = (u16)c_GetTagData(GT(96), P16(v, VI_LEFT), (zu32 *)tags);
    P16(v, VI_TOP) = (u16)c_GetTagData(GT(97), P16(v, VI_TOP), (zu32 *)tags);
    return 1;
}
static s32 cells(u16 x, u32 cell)       /* the upper 12 bits quarters of a cell, the lower 4 pixels, -8 to 7 */
{
    s32 px = x & 15;
    return ((s16)x >> 4) * (s32)cell / 4 + (px > 7 ? px - 16 : px);
}
u32 g_ScaleGadgetRectA(u8 *ng, const u32 *tags)
{
    if (!ng || !(P32(ng, 18) & NG_GRIDLAYOUT))
        return 0;
    const u8 *v = (const u8 *)P32(ng, 22);
    u32 cw = v ? P16(v, VI_CELLW) : 8, ch = v ? P16(v, VI_CELLH) : 8;
    u16 x = P16(ng, 0), y = P16(ng, 2), w = P16(ng, 4), h = P16(ng, 6);
    s32 l = cells(x, cw), t = cells(y, ch);
    s32 pw = c_GetTagData(GT(98), 0, (zu32 *)tags) ? cells((u16)(x + w), cw) - l : cells(w, cw);
    s32 ph = c_GetTagData(GT(99), 0, (zu32 *)tags) ? cells((u16)(y + h), ch) - t : cells(h, ch);
    P16(ng, 0) = (u16)(l + (v ? P16(v, VI_LEFT) : 0)), P16(ng, 2) = (u16)(t + (v ? P16(v, VI_TOP) : 0));
    P16(ng, 4) = (u16)pw, P16(ng, 6) = (u16)ph;
    P32(ng, 18) &= ~(u32)NG_GRIDLAYOUT;
    return 1;
}
