/* SPDX-License-Identifier: GPL-2.0-only */
/* A window's borders and frame (docs/d57-zine-guest.md 12.5, 22.19, 23.3), for window mode (gintui.c) and the whole-machine mode's
 * tintui.library (libs/twin.c, docs/d29-zine.md 16.73). The includer has scr_font(screen) and dirty(g, x0, y0, x1, y1). */
/* the borders made wide enough for the gadgets the program puts in them, as OpenWindow does (22.19, measured on 3.1) */
static void border_room(const u8 *q, int W, int H, int *bl, int *bt, int *br, int *bb)
{
    for (int k = 0; q && k < 1000; k++, q = (const u8 *)P32(q, GG_Next)) {
        u16 a = P16(q, GG_Activation), f = P16(q, GG_Flags);
        int l = S16(q, GG_Left), t = S16(q, GG_Top), n;
        int *b = a & 0x10 ? br : a & 0x20 ? bl : a & 0x40 ? bt : a & 0x80 ? bb : 0;   /* GACT_RIGHT-, LEFT-, TOP-, BOTTOMBORDER */
        if (!b)
            continue;
        n = b == br ? (f & GFLG_RELRIGHT ? 1 : W) - l : b == bl ? l + S16(q, GG_Width) :
            b == bt ? t + S16(q, GG_Height) : (f & GFLG_RELBOTTOM ? 1 : H) - t;
        if (n > *b && n <= 127 && n < (b == br || b == bl ? W : H))     /* (the Window's border fields are BYTEs) */
            *b = n;
    }
}
/* ---- the frame (12.5, 23.3): drawn into the canvas from the DrawInfo's pens ---- */
static void bf_fill(u8 *rp, u32 pen, int x0, int y0, int x1, int y1)
{
    if (x0 <= x1 && y0 <= y1)
        c_SetAPen(rp, pen), c_RectFill(rp, x0, y0, x1, y1);
}
#define BF_FILL bf_fill
#include "bframe.h"
/* a title bar gadget x to x1: its raised edge (the bar's own top and bottom lines close it) and its picture */
static void bar_gad(u8 *rp, const u16 *pens, int act, int which, int x, int x1, int bt)
{
    if (act & 2) {                      /* the old look (23.59): one line to its neighbour, all in one pen */
        u32 in = act & 1 ? pens[5] : pens[7], line = act & 1 ? pens[7] : pens[5];
        bf_fill(rp, line, which == BF_CLOSE ? x1 : x, 1, which == BF_CLOSE ? x1 : x, bt - 2);
        bf_glyph(rp, which, x, 0, bt, line, which == BF_DEPTH ? line : in, in, in);
        return;
    }
    bf_fill(rp, pens[3], x, 0, x, bt - 2);
    bf_fill(rp, pens[4], x1, 1, x1, bt - 1);
    bf_glyph(rp, which, x, 0, bt, pens[4], act ? pens[3] : pens[7], act ? pens[5] : pens[7], pens[7]);
}
static void frame(struct gw *g)
{
    u8 *w = g->w, rp[RP_SIZEOF];
    u32 fl = P32(w, WD_Flags);
    int W = g->cw, H = g->ch, bl = P8(w, WD_BorderLeft), bt = P8(w, WD_BorderTop), br = P8(w, WD_BorderRight),
        bb = P8(w, WD_BorderBottom);
    int bare = (fl & WFLG_BORDERLESS) != 0;     /* only a title bar, one line over its font, if it asked for one (25.2) */
    if (bare && !bt && !(fl & WFLG_SIZEGADGET))
        return;
    int gh = bare && bt ? bt + 2 : bt;  /* the gadgets' height: theirs with a border too, so they hang over that bar */
    g_InitRastPort(rp);                 /* its own: the program's may have a mask, a pattern or a style set (22.16) */
    P32(rp, RP_Layer) = P32(g->rp, RP_Layer), P32(rp, RP_BitMap) = P32(g->rp, RP_BitMap);
    int act = (fl & WFLG_WINDOWACTIVE) != 0, old = g->scr && !(P32(g->dri, 18) & 1) ? 2 : 0;    /* (no DRIF_NEWLOOK) */
    const u16 *pens = g->pens;
    int gx0 = 0, gx1 = W;
    int shine = pens[3], shadow = pens[4], fill = act ? pens[5] : pens[7], bgp = pens[7];
    P8(rp, RP_DrawMode) = 1;
    if (bare) {
        bf_fill(rp, (u32)fill, 1, 1, W - 2, bt - 2);
        u32 top = (u32)(old ? pens[5] : shine);
        for (int k = 0; k < 2; k++) {   /* what the bar's edges are for its gadgets: a box of their own */
            int n = k ? (fl & WFLG_DEPTHGADGET ? BF_WIDE_W : 0) + (fl & WFLG_HASZOOM ? BF_WIDE_W : 0) +
                        (fl & WFLG_HASICONIFY ? BF_WIDE_W : 0) : fl & WFLG_CLOSEGADGET ? BF_CLOSE_W : 0;
            int x0 = k ? W - n - 1 : 0, x1 = k ? W - 1 : n;
            if (!n)
                continue;
            bf_fill(rp, top, x0, 0, x1, 0);
            bf_fill(rp, (u32)fill, x0, 1, x1, gh - 2);
            if (old || !k)
                bf_fill(rp, top, k ? x1 : x0, 0, k ? x1 : x0, gh - 1);
        }
        goto gadgets;
    }
    c_SetAPen(rp, (u32)fill);           /* the borders, the title bar: filled when the window is active */
    c_RectFill(rp, 0, 0, W - 1, bt - 1);
    c_RectFill(rp, 0, 0, bl - 1, H - 1);
    c_RectFill(rp, W - br, 0, W - 1, H - 1);
    c_RectFill(rp, 0, H - bb, W - 1, H - 1);
    c_SetAPen(rp, (u32)shine);          /* the raised edge: light top left, dark bottom right */
    c_Move(rp, 0, (u32)(H - 1)), c_Draw(rp, 0, 0), c_Draw(rp, W - 1, 0);
    c_SetAPen(rp, (u32)shadow);
    c_Move(rp, W - 1, 1), c_Draw(rp, W - 1, H - 1), c_Draw(rp, 0, H - 1);
    if (bt > 2) {                       /* the inside's sunken edge */
        c_Move(rp, (u32)(bl - 1), (u32)(H - bb)), c_Draw(rp, bl - 1, bt - 1), c_Draw(rp, W - br, bt - 1);
        c_SetAPen(rp, (u32)shine);
        c_Move(rp, W - br, bt), c_Draw(rp, W - br, H - bb), c_Draw(rp, bl - 1, H - bb);
    }
gadgets:
    if ((fl & WFLG_CLOSEGADGET) && gh > 6) {
        bar_gad(rp, pens, act | old, BF_CLOSE, 0, BF_CLOSE_W - 1, gh);
        gx0 = BF_CLOSE_W;
        bf_fill(rp, (u32)shadow, 1, gh - 1, bare ? gx0 : gx0 - 1, gh - 1);      /* its lower edge, over the frame's inner one */
        if (!old)
            bf_fill(rp, (u32)shine, gx0, 0, gx0, gh - 2);
    }
    if ((fl & WFLG_DEPTHGADGET) && gh > 6)
        gx1 -= BF_WIDE_W, bar_gad(rp, pens, act | old, BF_DEPTH, gx1, gx1 + BF_WIDE_W - 1, gh);
    if ((fl & WFLG_HASZOOM) && gh > 6)          /* (18) */
        gx1 -= BF_WIDE_W, bar_gad(rp, pens, act | old, BF_ZOOM, gx1, gx1 + BF_WIDE_W - 1, gh);
    if ((fl & WFLG_HASICONIFY) && gh > 6)       /* (23.8) */
        gx1 -= BF_WIDE_W, bar_gad(rp, pens, act | old, BF_ICONIFY, gx1, gx1 + BF_WIDE_W - 1, gh);
    if (gx1 < W)
        bf_fill(rp, (u32)shadow, gx1 - 1, gh - 1, W - 1, gh - 1);
    if (gx1 < W && !old)
        bf_fill(rp, (u32)shadow, gx1 - 1, 1, gx1 - 1, gh - 1);
    if (fl & WFLG_SIZEGADGET) {         /* the bottom right corner */
        int x = W - BF_SIZE_W, y = H - BF_SIZE_H;
        bf_fill(rp, (u32)fill, x + 1, y + 1, W - 2, H - 2);
        bf_fill(rp, (u32)shine, x, y, W - 2, y), bf_fill(rp, (u32)shine, x, y, x, H - 2);
        if (old && act)
            bf_fill(rp, (u32)bgp, x + 1, y, W - 2, y);
        bf_glyph(rp, BF_SIZE, x, y, BF_SIZE_H, (u32)(old && act ? bgp : shadow), (u32)(old ? fill : act ? shine : bgp), 0, 0);
    }
    const char *t = (const char *)P32(w, WD_Title);
    u8 *tf = scr_font((u8 *)P32(w, WD_WScreen));
    int ys = P16(tf, ZO_TextFont_tf_YSize), xs = P16(tf, ZO_TextFont_tf_XSize) ? P16(tf, ZO_TextFont_tf_XSize) : 8;
    if (t && bt > ys) {
        u32 n = strlen(t), tx = (u32)(gx0 ? gx0 + 9 : bare ? 4 : 5), room = gx1 > (int)tx ? ((u32)gx1 - tx) / (u32)xs : 0;
        n = n < room ? n : room;
        if (bare)                       /* (the letters' box goes one line under the bar) */
            bf_fill(rp, (u32)fill, (int)tx, 1, (int)(tx + n * (u32)xs) - 1, ys);
        P8(rp, RP_DrawMode) = 0;        /* JAM1 */
        c_SetAPen(rp, act ? pens[6] : pens[2]);
        c_Move(rp, tx, (u32)((bare ? 1 : (bt - ys) / 2) + P16(tf, ZO_TextFont_tf_Baseline)));
        c_SetFont(rp, tf);              /* the screen's font: topaz 8, or a custom screen's SA_Font (21.5) */
        c_Text(rp, (const u8 *)t, n);
    }
    dirty(g, 0, 0, W, H);
    gx_border_gads(g);                  /* the gadgets in the borders on top of it (MUI's scrollers, 16.4) */
}
