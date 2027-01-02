/* SPDX-License-Identifier: GPL-2.0-only */
/* tintui.library's windows (docs/d29-zine.md 16.73): a window that asks for something to see gets its frame and its gadgets, drawn
 * and worked by the window mode's own files (gframe.h, ggad.c, gimage.c) built once more, with what they ask of the runtime given
 * here. The blob makes and frees the Window; tw_open finishes it: a layer at its place in the screen's BitMap (layers.library,
 * which this opens, clips and moves all that is drawn through its RastPort), the border, and what was under it kept until it closes.
 *
 * The program's own calls work the gadgets: the vertical blank (tw_ev, tw_frame) puts aside only what one may want, wakes the task
 * that opened the window with SIGF_INTUITION, and that task's Wait, WaitPort, GetMsg or SetSignal does the rest on a stack of the
 * library's own. What no gadget can want goes to the program at once, as without this file.
 *
 * Written from the RKRM (Libraries: Intuition's windows, screens and gadgets), the autodocs and the NDK 3.2's names and numbers;
 * never from AmigaOS code. */
#include "../guest.h"
#include "tintui.h"

extern u8 *zl_sys, *zl_dos;
u32 zl_call(void *base, s32 lvo, u32 *r);
#define D(n) (n)
#define A(n) (8 + (n))
#define T tt_t
#define SIGF_INTUITION 32u
#define STACK 4096
#define LAYERINFO 104
#define NOBACKFILL 1
#define RAWMOUSE 2                      /* IECLASS_RAWMOUSE */

struct gstate G;
const struct zs_ops *gx_zs;
u16 gx_pens[12];

/* ---- what the shared files call: graphics' and exec's vectors ---- */
#define CALL(base, lvo, ...) ({ u32 r_[14] = { __VA_ARGS__ }; zl_call(base, lvo, r_); })
#define GFX(lvo, ...) CALL(G.gfx, lvo, __VA_ARGS__)
#define SYS(lvo, ...) CALL(zl_sys, lvo, __VA_ARGS__)
void c_Move(zu8 *rp, zu16 x, zu16 y) { GFX(-240, [A(1)] = (u32)rp, [D(0)] = x, [D(1)] = y); }
void c_Draw(zu8 *rp, int16_t x, int16_t y) { GFX(-246, [A(1)] = (u32)rp, [D(0)] = (u32)x, [D(1)] = (u32)y); }
void c_SetAPen(zu8 *rp, zu8 p) { P8(rp, RP_FgPen) = p; }
zu32 c_Text(zu8 *rp, const zu8 *s, zu16 n) { return GFX(-60, [A(1)] = (u32)rp, [A(0)] = (u32)s, [D(0)] = n); }
void c_SetFont(zu8 *rp, zu8 *f) { GFX(-66, [A(1)] = (u32)rp, [A(0)] = (u32)f); }
void c_CloseFont(zu8 *f) { GFX(-78, [A(1)] = (u32)f); }
void c_RectFill(zu8 *rp, int16_t x0, int16_t y0, int16_t x1, int16_t y1)
{
    GFX(-306, [A(1)] = (u32)rp, [D(0)] = (u32)x0, [D(1)] = (u32)y0, [D(2)] = (u32)x1, [D(3)] = (u32)y1);
}
void c_RectFillPat(zu8 *rp, int32_t x0, int32_t y0, int32_t x1, int32_t y1) { c_RectFill(rp, (s16)x0, (s16)y0, (s16)x1, (s16)y1); }
int32_t c_WritePixel(zu8 *rp, int16_t x, int16_t y) { return (int32_t)GFX(-324, [A(1)] = (u32)rp, [D(0)] = (u32)x, [D(1)] = (u32)y); }
void zd_line(zu8 *rp, int32_t x0, int32_t y0, int32_t x1, int32_t y1, zu8 pen, zu8 mode)       /* (only level and upright ones here) */
{
    P8(rp, RP_DrawMode) = mode;
    c_SetAPen(rp, pen);
    c_RectFillPat(rp, x0, y0, x1, y1);
}
void c_DrawBorder(zu8 *rp, const zu8 *b, int16_t x, int16_t y) { CALL(G.intui, -108, [A(0)] = (u32)rp, [A(1)] = (u32)b, [D(0)] = (u32)x, [D(1)] = (u32)y); }
void g_BltBitMapRastPort(const u8 *s, s16 sx, s16 sy, u8 *rp, s16 dx, s16 dy, s16 w, s16 h, u8 mt)
{
    GFX(-606, [A(0)] = (u32)s, [D(0)] = (u32)sx, [D(1)] = (u32)sy, [A(1)] = (u32)rp, [D(2)] = (u32)dx, [D(3)] = (u32)dy, [D(4)] = (u32)w,
        [D(5)] = (u32)h, [D(6)] = mt);
}
void g_InitRastPort(u8 *rp) { GFX(-198, [A(1)] = (u32)rp); }
u32 g_OpenFont(const u8 *ta) { return GFX(-72, [A(0)] = (u32)ta); }
zu32 c_TypeOfMem(zu32 a) { return a ? SYS(-534, [A(1)] = a) : 0; }
u32 gx_alloc(u32 n, u32 f) { return SYS(-198, [D(0)] = n, [D(1)] = f); }
static void freem(u32 p, u32 n) { if (p) SYS(-210, [A(1)] = p, [D(0)] = n); }
static u32 me(void) { return SYS(-294, 0); }    /* FindTask(0) */
size_t strlen(const char *s) { const char *p = s; while (*p) p++; return (size_t)(p - s); }
char *strcpy(char *d, const char *s) { char *p = d; while ((*p++ = *s++)) ; return d; }
void *memmove(void *d, const void *s, size_t n)
{
    u8 *a = d;
    const u8 *b = s;
    if (a < b)
        return memcpy(d, s, n);         /* (zlibc.c's goes upwards) */
    while (n--)
        a[n] = b[n];
    return d;
}
void gx_say(const char *f, ...)         /* the text as it is */
{
    u32 fh = CALL(zl_dos, -60, 0);      /* Output */
    const char *t[3] = { "ZINE: ", f, "\n" };
    for (int i = 0; fh && i < 3; i++)
        CALL(zl_dos, -48, [D(1)] = fh, [D(2)] = (u32)t[i], [D(3)] = strlen(t[i]));
}
/* no classes, no window of a desktop's, no screens of the runtime's */
u32 gx_dometh(u8 *obj, const u32 *msg) { (void)obj, (void)msg; return 0; }
u8 *gx_dri_rp(u8 *rp) { (void)rp; return 0; }
void gx_drew(u8 *rp, int x0, int y0, int x1, int y1) { (void)rp, (void)x0, (void)y0, (void)x1, (void)y1; }
void gx_gdirty(struct gw *g, int x0, int y0, int x1, int y1) { (void)g, (void)x0, (void)y0, (void)x1, (void)y1; }
u32 gx_now(void) { return T->n; }
struct gw *gx_req_find(const struct gw *p, const u8 *r) { (void)p, (void)r; return 0; }

/* ---- the windows ---- */
struct tw {
    struct gw g;                        /* (first: ggad.c's) */
    struct tw *next;                    /* the one opened before it */
    u32 task;                           /* who opened it */
    u32 save, savesz, p0;               /* what was under it; its screen's first plane then */
    s16 x, y;                           /* its place on the screen */
    u8 bare;                            /* a window taken in for its gadgets: no frame, its RastPort the screen's */
    u8 act;                             /* the active one when last worked (its frame is drawn so) */
    u8 rel[32];                         /* for ggad.c: a GimmeZeroZero window's inside, in the window's own coordinates */
    u8 dri[DRI_SIZEOF];
    u16 pens[13];
};
static struct tw *list;
static struct room { struct ring ring; u8 li[LAYERINFO], rp[RP_SIZEOF]; u8 stack[STACK]; } *R;       /* while there is a window */
static struct ptr sp;                   /* the pointer's sprite, and the screen it is shown on */
static u32 spon;
static u8 *Lay;
volatile u8 tw_go;                      /* something to work (tintui.S looks at it) */
static u8 busy, said_gt, said_bar;
static struct gw *drawn;                /* the window gx_rp was asked for last */

static int screen_open(const u8 *s)
{
    for (const u8 *q = (const u8 *)P32(G.intui, IB_FirstScreen); q; q = (const u8 *)P32(q, 0))
        if (q == s)
            return 1;
    return 0;
}
static struct tw *find(const u8 *w)
{
    struct tw *t = list;
    while (t && t->g.w != w)
        t = t->next;
    return t;
}
struct gw *gx_gw_of(u8 *w)              /* (none once its screen is closed: nothing is drawn any more) */
{
    struct tw *t = find(w);
    return t && screen_open(t->g.scr) ? &t->g : 0;
}
struct gw *gx_req_gw(u8 *w, u8 *req, const u8 *gad)     /* (a Requester's gadgets are not here yet) */
{
    return req && gad && P16(gad, GG_Type) & GTYP_REQGADGET ? 0 : gx_gw_of(w);
}
struct gw *gx_gw_rp(u8 *rp) { (void)rp; return drawn; }
u16 gx_wpen(const struct gw *g, int i) { return g->pens[i]; }
u8 *gx_rp(struct gw *g)                 /* a RastPort of the library's own on the window */
{
    drawn = g;
    g_InitRastPort(R->rp);
    P32(R->rp, RP_Layer) = (u32)g->layer, P32(R->rp, RP_BitMap) = (u32)g->bm;
    return R->rp;
}
void gx_post(struct gw *g, u32 cls, u32 code, u32 qual, u32 iaddr) { T->idcmp(g->w, cls, (u16)code, (u16)qual, 0, iaddr); }

/* GadTools' gadgets: gt_is is nobody's here, and ggad.c leaves the marked ones out (GTYP_OUT) */
int gt_is(const u8 *gad) { (void)gad; return 0; }
void gt_draw(struct gw *g, u8 *gad) { (void)g, (void)gad; }
void gt_press(struct gw *g, u8 *gad, int x, int y, u32 q) { (void)g, (void)gad, (void)x, (void)y, (void)q; }
void gt_move(struct gw *g, u8 *gad, int x, int y, u32 q) { (void)g, (void)gad, (void)x, (void)y, (void)q; }
void gt_release(struct gw *g, u8 *gad, int x, int y, u32 q) { (void)g, (void)gad, (void)x, (void)y, (void)q; }
void gt_tick(struct gw *g, u8 *gad) { (void)g, (void)gad; }
void gt_strdone(struct gw *g, u8 *gad, u32 code, u32 q) { (void)g, (void)gad, (void)code, (void)q; }
static void gt_look(const u8 *q)
{
    for (int k = 0; q && k < 512 && !said_gt; k++, q = (const u8 *)P32(q, GG_Next))
        if (P16(q, GG_Type) & GTYP_GADTOOLS)
            said_gt = 1, gx_say("GadTools gadgets are left out in this mode");
}

static u8 *scr_font(u8 *s)
{
    u8 *f = (u8 *)P32(s + SC_RastPort, RP_Font);
    return f ? f : (u8 *)P32(G.gfx, ZO_GfxBase_DefaultFont);
}
#define dirty(g, x0, y0, x1, y1) ((void)(g))
#include "../gframe.h"

/* the screen's pens as its DrawInfo has them: SA_Pens (~0 ends), the missing ones the new look's; without them the old look, as
 * measured on 3.1 (libs/zscreen.c has the same) */
static void pens(struct tw *t, const u8 *s)
{
    static const u8 newlook[13] = { 0, 1, 1, 2, 1, 3, 1, 0, 2, 1, 2, 1, 1 }, old[13] = { 0, 1, 1, 1, 1, 1, 0, 0, 1, 0, 1, 1, 1 };
    const u16 *given = (const u16 *)P32(s, TT_PENS);
    u32 dp = P8(s, SC_DetailPen), bp = P8(s, SC_BlockPen), line = dp == bp ? 1 : bp ? bp : dp, on = dp == bp || !bp ? 0 : dp;
    u32 n = 0, yes = given && !((u32)given & 1) && c_TypeOfMem((u32)given);
    while (yes && n < 12 && given[n] != 0xFFFF)
        n++;
    if (n == 12)                        /* (no end: the array is gone) */
        n = 0;
    for (u32 i = 0; i < 13; i++)
        t->pens[i] = yes ? i < n ? given[i] & 255 : newlook[i] : i == 7 ? 0 : old[i] ? line : on;
    P32(t->dri, 18) = yes != 0;         /* DRIF_NEWLOOK */
}

static u8 *layer(struct tw *t, u32 x0, u32 y0, u32 x1, u32 y1, u32 keep)
{
    u8 *l = (u8 *)CALL(Lay, -186, [A(0)] = (u32)R->li, [A(1)] = (u32)t->g.bm, [D(0)] = x0, [D(1)] = y0, [D(2)] = x1, [D(3)] = y1,
                       [A(3)] = keep ? NOBACKFILL : 0);
    P32(R->li, 0) = 0;                  /* (each alone: two of them lie on one another) */
    if (l)
        P32(l, 40) = (u32)t->g.w;
    return l;
}
static void layer_end(u8 *l)
{
    if (l)
        P32(l, 0) = P32(l, 4) = 0, CALL(Lay, -90, [A(1)] = (u32)l);
}

/* what lies under it, kept (to 0) or put back: whole bytes, and only its own bits put back */
static void under(struct tw *t, int back)
{
    const u8 *bm = t->g.bm;
    u32 a = (u32)t->x >> 3, b = (u32)(t->x + t->g.cw - 1) >> 3, n = b - a + 1, rows = P16(bm, ZO_BitMap_Rows), bpr = P16(bm, 0);
    u8 *p = (u8 *)t->save, m0 = (u8)(0xFF >> (t->x & 7)), m1 = (u8)(0xFF << (7 - ((t->x + t->g.cw - 1) & 7)));
    u32 y1 = (u32)(t->y + t->g.ch) < rows ? (u32)(t->y + t->g.ch) : rows;
    if (n == 1)
        m0 &= m1, m1 = m0;
    GFX(-228, 0);                       /* WaitBlit */
    for (u32 k = 0; k < t->g.depth; k++)
        for (u32 y = (u32)t->y; y < y1; y++, p += n) {
            u8 *d = (u8 *)P32(bm, ZO_BitMap_Planes + 4 * k) + y * bpr + a;
            if (!back) {
                memcpy(p, d, n);
                continue;
            }
            d[0] = (u8)((d[0] & ~m0) | (p[0] & m0));
            if (n > 2)
                memcpy(d + 1, p + 1, n - 2);
            if (n > 1)
                d[n - 1] = (u8)((d[n - 1] & ~m1) | (p[n - 1] & m1));
        }
}

int tw_any(void) { return list != 0; }
static void room_end(void)
{
    if (list || !R)
        return;
    u32 spr = sp.spr;
    u16 i = irq_off();
    if (spon)
        T->spr0(0);
    spon = 0, sp.spr = 0;
    tw_go = 0;
    irq_on(i);
    tt_hooks();
    if (spr)
        tt_beam();                      /* (sprite DMA is off its words) */
    freem(spr, SPRSZ);
    freem((u32)R, sizeof *R);
    R = 0;
}
struct tz_call { s32 lvo; void (*fn)(void); };
extern const struct tz_call tz_table[];
static u32 set(u8 *lib, s32 lvo, void (*fn)(void)) { return SYS(-420, [A(1)] = (u32)lib, [A(0)] = (u32)lvo, [D(0)] = (u32)fn); }
static void slots(void)
{
    for (const struct tz_call *t = tz_table; t->fn; t++)
        set(G.intui, t->lvo, t->fn);
}
static int room(void)
{
    if (!Lay) {
        if (!(Lay = (u8 *)SYS(-552, [A(1)] = (u32)"layers.library", [D(0)] = 0)))
            return 0;
        slots();                        /* (again: it has some of these too) */
    }
    if (!R) {
        R = (struct room *)gx_alloc(sizeof *R, MEMF_PUBLIC | MEMF_CLEAR);
        sp.spr = gx_alloc(SPRSZ, MEMF_CHIP | MEMF_CLEAR);       /* (none: no pointer) */
        sp.data = ~0u;
    }
    return R != 0;
}
static struct tw *tw_new(u8 *w)
{
    u8 *s = (u8 *)P32(w, WD_WScreen);
    if (!s || !screen_open(s) || !room())
        return 0;
    struct tw *t = (struct tw *)gx_alloc(sizeof *t, MEMF_PUBLIC | MEMF_CLEAR);
    if (!t) {
        room_end();
        return 0;
    }
    struct gw *g = &t->g;
    t->task = me();
    g->w = w, g->scr = s, g->bm = (u8 *)P32(s + SC_RastPort, RP_BitMap), g->dri = t->dri, g->pens = t->pens;
    g->depth = P8(g->bm, ZO_BitMap_Depth) < 8 ? P8(g->bm, ZO_BitMap_Depth) : 8;
    t->p0 = P32(g->bm, ZO_BitMap_Planes);
    pens(t, s);
    return t;
}
static void tw_free(struct tw *t)
{
    layer_end(t->g.ilayer ? (u8 *)P32(t->g.irp, RP_Layer) : 0);
    layer_end(t->g.layer);
    freem(t->save, t->savesz);
    freem((u32)t, sizeof *t);
    room_end();
}
static void listed(struct tw *t)
{
    u16 i = irq_off();
    t->next = list, list = t;
    irq_on(i);
    tt_hooks();
    void tw_patch(void);
    tw_patch();
}

/* the blob's window, made as OpenWindow makes one with something to see. (The values as window mode's, g_OpenWindowTagList) */
static void finish(u8 *w, const u8 *nw, const u32 *tags)
{
    s32 x = 0, y = 0, W = 0, H = 0, iw = 0, ih = 0;
    u32 fl = 0, title = 0, gads = 0, stitle = 0, dpen = 255, bpen = 255, placed = nw != 0;
    if (nw)
        x = S16(nw, 0), y = S16(nw, 2), W = S16(nw, 4), H = S16(nw, 6), dpen = P8(nw, 8), bpen = P8(nw, 9), fl = P32(nw, 14),
        gads = P32(nw, 18), title = P32(nw, 26);
    for (const u32 *t = tags; t && t[0]; t += 2) {
        u32 d = t[1];
        if (t[0] == 2) {
            if (!d)
                break;
            t = (const u32 *)d - 2;
            continue;
        }
        if (t[0] == 3) {
            t += 2 * d;
            continue;
        }
        static const struct { u8 tag; u32 fl; } bits[] = { { 0x1E, WFLG_SIZEGADGET }, { 0x1F, WFLG_DRAGBAR }, { 0x20, WFLG_DEPTHGADGET },
            { 0x21, WFLG_CLOSEGADGET }, { 0x22, 0x100 }, { 0x23, WFLG_REPORTMOUSE }, { 0x25, WFLG_BORDERLESS }, { 0x26, WFLG_ACTIVATE },
            { 0x27, WFLG_RMBTRAP }, { 0x2E, WFLG_GIMMEZEROZERO } };
        for (u32 i = 0; i < sizeof bits / sizeof bits[0]; i++)
            if (t[0] - 0x80000063u == bits[i].tag)
                fl = d ? fl | bits[i].fl : fl & ~bits[i].fl;
        switch (t[0] - 0x80000063u) {
        case 1: x = (s32)d; break;
        case 2: y = (s32)d, placed = 1; break;
        case 3: W = (s32)d; break;
        case 4: H = (s32)d; break;
        case 5: dpen = (u8)d; break;
        case 6: bpen = (u8)d; break;
        case 8: fl = d; break;
        case 9: gads = d; break;
        case 0xB: title = d; break;
        case 0xC: stitle = d; break;
        case 0x13: iw = (s32)d; break;
        case 0x14: ih = (s32)d; break;
        }
    }
    struct tw *t = tw_new(w);
    if (!t)
        return;
    struct gw *g = &t->g;
    u8 *s = g->scr, *f = scr_font(s);
    int deco = (fl & (WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET)) || title, th = P16(f, ZO_TextFont_tf_YSize) + 1;
    int bl = 4, br = 4, bt = deco ? 2 + th : 2, bb = 2, sw = P16(s, SC_Width), sh = P16(s, SC_Height);       /* (WBorLeft ...: every screen's) */
    if (fl & WFLG_SIZEGADGET) {
        if (fl & 0x20)
            bb = 10;
        if ((fl & 0x10) || !(fl & 0x20))
            br = 18;
        fl |= WFLG_HASZOOM;
    }
    if (fl & WFLG_BORDERLESS)
        bl = bb = 0, br = fl & WFLG_SIZEGADGET ? br : 0, bt = deco ? th : 0;
    border_room((const u8 *)gads, W ? W : iw ? iw + bl + br : sw - x, H ? H : ih ? ih + bt + bb : sh - y, &bl, &bt, &br, &bb);
    if (iw) W = iw + bl + br;
    if (ih) H = ih + bt + bb;
    if (W <= 0) W = sw - x;
    if (H <= 0) H = sh - y;
    if (W < bl + br + 8) W = bl + br + 8;
    if (H < bt + bb + 4) H = bt + bb + 4;
    if (W > sw) W = sw;
    if (H > sh) H = sh;
    if (!placed) y = 11;                /* (under a screen's title bar) */
    if (x > sw - W) x = sw - W;
    if (y > sh - H) y = sh - H;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    t->x = (s16)x, t->y = (s16)y, g->cw = (u16)W, g->ch = (u16)H;
    t->savesz = (((u32)(x + W - 1) >> 3) - ((u32)x >> 3) + 1) * (u32)H * g->depth;
    if ((t->save = gx_alloc(t->savesz, MEMF_PUBLIC)))
        under(t, 0);
    g->layer = layer(t, (u32)x, (u32)y, (u32)(x + W - 1), (u32)(y + H - 1), 0);
    u8 *il = g->layer && fl & WFLG_GIMMEZEROZERO ?
        layer(t, (u32)(x + bl), (u32)(y + bt), (u32)(x + W - 1 - br), (u32)(y + H - 1 - bb), 1) : 0;
    if (!g->layer || (fl & WFLG_GIMMEZEROZERO && !il)) {
        tw_free(t);
        return;
    }
    u8 *rp = g->rp = (u8 *)P32(g->layer, 12);
    P8(rp, RP_Mask) = 0xFF, P8(rp, RP_FgPen) = 1, P8(rp, RP_BgPen) = (u8)t->pens[7], P8(rp, RP_DrawMode) = 1;
    c_SetFont(rp, f);
    if (il) {
        g->irp = (u8 *)P32(il, 12);
        memcpy(g->irp, rp, RP_SIZEOF);
        P32(g->irp, RP_Layer) = (u32)il;
        g->ilayer = t->rel;
        S16(t->rel, LY_MinX) = (s16)bl, S16(t->rel, LY_MinX + 2) = (s16)bt;
        S16(t->rel, LY_MinX + 4) = (s16)(W - 1 - br), S16(t->rel, LY_MinX + 6) = (s16)(H - 1 - bb);
        P32(w, WD_BorderRPort) = (u32)rp;
    }
    P32(w, WD_RPort) = (u32)(il ? g->irp : rp);
    P32(w, WD_WLayer) = (u32)(il ? il : g->layer);
    P32(w, WD_IFont) = (u32)f;
    P8(w, WD_BorderLeft) = (u8)bl, P8(w, WD_BorderTop) = (u8)bt, P8(w, WD_BorderRight) = (u8)br, P8(w, WD_BorderBottom) = (u8)bb;
    S16(w, WD_LeftEdge) = (s16)x, S16(w, WD_TopEdge) = (s16)y, P16(w, WD_Width) = (u16)W, P16(w, WD_Height) = (u16)H;
    P16(w, WD_GZZWidth) = (u16)(W - bl - br), P16(w, WD_GZZHeight) = (u16)(H - bt - bb);
    P32(w, WD_Flags) = (fl & ~WFLG_WINDOWACTIVE) | (P32(w, WD_Flags) & WFLG_WINDOWACTIVE);
    P32(w, WD_Title) = title, P32(w, WD_ScreenTitle) = stitle;
    P8(w, WD_DetailPen) = dpen == 255 ? P8(s, SC_DetailPen) : (u8)dpen;
    P8(w, WD_BlockPen) = bpen == 255 ? P8(s, SC_BlockPen) : (u8)bpen;
    t->act = (P32(w, WD_Flags) & WFLG_WINDOWACTIVE) != 0;
    listed(t);
    gt_look((const u8 *)gads);
    frame(g);
    if (gads) {
        P32(w, WD_FirstGadget) = gads;
        gx_gads_draw(g, (u8 *)gads, -1);
    }
}

/* ---- on the library's own stack ---- */
void tz_on(void (*fn)(void), void *top);
static u32 args[3];
static int user(void)                   /* not in an interrupt and not in supervisor mode, no Disable */
{
    u32 here;
    return *T->stk - (u32)&here >= 8192 && (s8)P8(zl_sys, ZO_ExecBase_IDNestCnt) < 0;
}
static int own_stack(void (*fn)(void))  /* 0: it is in use */
{
    u16 i = irq_off();
    u8 was = busy;
    busy = 1;
    irq_on(i);
    if (was)
        return 0;
    tz_on(fn, R->stack + STACK);
    busy = 0;
    return 1;
}
static void finish1(void) { finish((u8 *)args[0], (const u8 *)args[1], (const u32 *)args[2]); }
static void tw_open(u8 *w, const u8 *nw, const u32 *tags)
{
    if (!room())
        return;
    if (!busy) {
        args[0] = (u32)w, args[1] = (u32)nw, args[2] = (u32)tags;
        own_stack(finish1);
    } else
        finish(w, nw, tags);
    room_end();
}

/* ---- the vertical blank's part ---- */
static void wake(u32 task)
{
    tw_go = 1;
    SYS(-324, [A(1)] = task, [D(0)] = SIGF_INTUITION);
}
static u8 *under_pointer(s16 x, s16 y)  /* of the shown screen's windows there the one opened last */
{
    u8 *best = 0;
    for (u32 i = 0; i < *T->nwin; i++) {
        u8 *w = T->wins[i];
        if (P32(w, WD_WScreen) == *T->shown && x >= S16(w, WD_LeftEdge) && x < S16(w, WD_LeftEdge) + S16(w, WD_Width) &&
            y >= S16(w, WD_TopEdge) && y < S16(w, WD_TopEdge) + S16(w, WD_Height) && (!best || (s16)(P16(w, TT_WSEQ) - P16(best, TT_WSEQ)) > 0))
            best = w;
    }
    return best;
}
/* 1: put aside for the window's own task, as a gadget or the frame may want it, or something before it waits there */
static u32 tw_ev(const void *ie)
{
    u32 cls = P8(ie, 4), c = P16(ie, 6), q = P16(ie, 8);
    s32 x = T->x, y = T->y;
    if (!list || tt_asking())
        return 0;
    u8 *w = *T->nwin ? T->wins[*T->nwin - 1] : 0;
    if (!w)
        return 0;
    int move = cls == RAWMOUSE && P32(ie, 10);
    if (move) {
        const u8 *s = (const u8 *)P32(w, WD_WScreen);
        s32 sw = s ? P16(s, SC_Width) : 320, sh = s ? P16(s, SC_Height) : 200;
        x += S16(ie, 10), y += S16(ie, 12);
        x = x < 0 ? 0 : x >= sw ? sw - 1 : x, y = y < 0 ? 0 : y >= sh ? sh - 1 : y;
    }
    if (cls == RAWMOUSE && c == LMB) {
        u8 *u = under_pointer((s16)x, (s16)y);
        if (u && u != w)
            T->activate(u), w = u;
    }
    struct tw *t = find(w);
    if (!t)
        return 0;
    struct gw *g = &t->g;
    u32 want = g->agad || g->press;
    for (u32 k = 0; k < R->ring.n && !want; k++)
        want = R->ring.e[k].w == (u32)w;
    if (!want && cls == RAWMOUSE && c == LMB)
        want = P32(w, WD_FirstGadget) || (!t->bare && (x - t->x < P8(w, WD_BorderLeft) || y - t->y < P8(w, WD_BorderTop) + 2 ||
               x - t->x >= g->cw - P8(w, WD_BorderRight) || y - t->y >= g->ch - P8(w, WD_BorderBottom)));
    if (!want)
        return 0;
    struct tev e = { (u16)c, (u16)q, (s16)x, (s16)y, (u32)w, t->task };
    if (cls == RAWMOUSE) {
        if (move) {
            T->x = (s16)x, T->y = (s16)y;
            e.code = MOVE;
            tt_put(&R->ring, &e);
            e.code = (u16)c;
        }
        if ((c & 0x7F) != LMB && (c & 0x7F) != RMB)
            goto woken;
    }
    tt_put(&R->ring, &e);
woken:
    wake(t->task);
    return 1;
}

/* every frame: a window that is the active one now, or not any more, is drawn so; the pointer on a screen with a window of ours */
void tw_frame(void)
{
    u32 s = 0;
    for (struct tw *t = list; t; t = t->next) {
        if (t->act != ((P32(t->g.w, WD_Flags) & WFLG_WINDOWACTIVE) != 0))
            wake(t->task);
        if ((u32)t->g.scr == *T->shown)
            s = *T->shown;
    }
    u16 *c = s ? (u16 *)P32(s, TT_LIST) : 0;
    if (!c || !sp.spr) {
        if (spon)
            T->spr0(0), spon = 0;
        return;
    }
    sp.sx = c[41] >> 15, sp.sy = c[41] >> 2 & 1;
    u8 *w = (u8 *)P32(G.intui, IB_ActiveWindow);
    if (w && P32(w, WD_WScreen) != s)
        w = 0;
    if (spon != s) {
        if (!T->spr0(sp.spr)) {         /* (the program's own sprite) */
            spon = 0;
            return;
        }
        if (P8(P32(s + SC_RastPort, RP_BitMap), ZO_BitMap_Depth) < 5)
            for (int k = 4; k < 7; k++)
                COLOR(13 + k) = tt_cols[k];
        DMACON = 0x8020;
        spon = s;
    }
    tt_pointer(&sp, w, T->x, T->y);
}
void tw_ptr_gone(void) { spon = 0; }

/* ---- the program's own call: what was put aside ---- */
static int fg_at(const struct tw *t, int x, int y)      /* 1 the close gadget, 2 another part of the frame, 0 neither */
{
    const u8 *w = t->g.w;
    u32 fl = P32(w, WD_Flags);
    int bt = P8(w, WD_BorderTop), gh = (fl & WFLG_BORDERLESS) && bt ? bt + 2 : bt, W = t->g.cw, H = t->g.ch;
    if (t->bare || x < 0 || y < 0 || x >= W || y >= H)
        return 0;
    if ((fl & WFLG_SIZEGADGET) && x >= W - BF_SIZE_W && y >= H - BF_SIZE_H)
        return 2;
    if (y < gh && gh > 6) {
        if ((fl & WFLG_CLOSEGADGET) && x < BF_CLOSE_W)
            return 1;
        if (x >= W - (fl & WFLG_DEPTHGADGET ? BF_WIDE_W : 0) - (fl & WFLG_HASZOOM ? BF_WIDE_W : 0))
            return 2;
    }
    return (fl & WFLG_DRAGBAR) && y < bt ? 2 : 0;
}
static void one(const struct tev *e)
{
    struct tw *t = find((u8 *)e->w);
    if (!t || !screen_open(t->g.scr))
        return;
    struct gw *g = &t->g;
    u8 *w = g->w;
    int x = e->x - t->x, y = e->y - t->y;
    u32 fl = P32(w, WD_Flags);
    S16(w, WD_MouseX) = (s16)x, S16(w, WD_MouseY) = (s16)y;
    if (e->code == MOVE) {
        if (g->agad)
            gx_gad_motion(g, x, y, e->qual);
        if (fl & WFLG_REPORTMOUSE)
            T->idcmp(w, IDCMP_MOUSEMOVE, 0, e->qual, 1, 0);
    } else if (e->code == LMB) {
        int f = fg_at(t, x, y);
        if (f) {
            gx_gad_end(g);
            g->press = (u8)f;
            if (f == 2 && !said_bar++)
                gx_say("the program's windows stay where they are in this mode: the drag bar, the depth, zoom and size gadgets do nothing");
        } else if (gx_gad_button(g, 1, x, y, e->qual))
            g->swallow = 1;
        else
            gx_post(g, IDCMP_MOUSEBUTTONS, LMB, e->qual, 0);
    } else if (e->code == (LMB | UP)) {
        int f = g->press, sw = g->swallow;
        g->press = g->swallow = 0;
        if (f) {
            if (f == 1 && fg_at(t, x, y) == 1)
                gx_post(g, IDCMP_CLOSEWINDOW, 0, e->qual, 0);
        } else if (!gx_gad_button(g, 0, x, y, e->qual) && !sw)
            gx_post(g, IDCMP_MOUSEBUTTONS, LMB | UP, e->qual, 0);
    } else if ((e->code & 0x7F) == RMB) {       /* (as binput.c) */
        if (fl & WFLG_RMBTRAP)
            gx_post(g, IDCMP_MOUSEBUTTONS, e->code, e->qual, 0);
        else if (e->code & UP)
            gx_post(g, IDCMP_MENUPICK, MENUNULL, e->qual, 0);
    } else {
        u8 b[4];
        u32 n = T->key(e->code, e->qual, b), ch = n == 1 ? b[0] : 0;
        if (gx_gad_key(g, e->code, ch, e->qual))
            return;
        if (n == 1 && P32(w, WD_IDCMPFlags) & IDCMP_VANILLAKEY)
            gx_post(g, IDCMP_VANILLAKEY, ch, e->qual, 0);
        else
            gx_post(g, IDCMP_RAWKEY, e->code, e->qual, 0);
    }
}
static void work(void)
{
    struct tev e;
    u32 task = me(), last = 0;
    for (struct tw *t = list; t; t = t->next) {
        int on = (P32(t->g.w, WD_Flags) & WFLG_WINDOWACTIVE) != 0;
        if (t->task == task && t->act != on) {
            t->act = (u8)on;
            if (!t->bare && screen_open(t->g.scr))
                frame(&t->g);
        }
    }
    while (tt_take(&R->ring, &e, task))
        one(&e), last = e.w;
    for (struct tw *t = list; t; t = t->next)   /* a string gadget ends with its window's turn */
        if (t->task == task && !t->act && t->g.agad && t->g.amode == AM_STR && screen_open(t->g.scr))
            gx_gad_end(&t->g);
    struct tw *t = last ? find((u8 *)last) : 0;
    if (t)
        S16(t->g.w, WD_MouseX) = (s16)(T->x - t->x), S16(t->g.w, WD_MouseY) = (s16)(T->y - t->y);
}
static int mine(void)
{
    u32 task = me();
    struct tw *t = list;
    while (t && t->task != task)
        t = t->next;
    return t != 0;
}
void tw_enter(void)                     /* (from GetMsg, SetSignal; the caller keeps the registers) */
{
    if (!user() || !list || !mine())
        return;
    tw_go = 0;
    if (!own_stack(work) || R->ring.n)  /* (another task's too) */
        tw_go = 1;
}

/* exec's calls, patched once there is a window */
u32 tw_owait, tw_ogetmsg, tw_osetsig, tw_oclose;
u32 tz_owait(u32 sigs);
static u32 waitfor(u32 sigs)
{
    u32 got;
    do {
        if (tw_go)
            tw_enter();
        got = tz_owait(sigs | SIGF_INTUITION);
    } while (!(got & sigs));
    return got & sigs;
}
u32 tw_wait(u32 sigs) { return list && user() && mine() ? waitfor(sigs) : tz_owait(sigs); }
u32 tw_waitport(u8 *port)
{
    for (;;) {
        int ours = list && user() && mine();
        if (ours && tw_go)
            tw_enter();
        u32 m = P32(port, 20);          /* mp_MsgList's first */
        if (P32(m, 0))
            return m;
        u32 sig = P8(port, 15) < 32 ? 1u << P8(port, 15) : 0;
        tz_owait(ours ? sig | SIGF_INTUITION : sig);
    }
}

/* ---- Intuition's calls ---- */
void tw_close(u8 *w)                    /* before the blob frees the Window */
{
    struct tw *t = find(w), **p = &list;
    if (!t)
        return;
    u16 i = irq_off();
    while (*p != t)
        p = &(*p)->next;
    *p = t->next;
    for (u32 k = 0; k < R->ring.n;)
        if (R->ring.e[k].w == (u32)w) {
            for (u32 j = k + 1; j < R->ring.n; j++)
                R->ring.e[j - 1] = R->ring.e[j];
            R->ring.n--;
        } else
            k++;
    irq_on(i);
    if (t->save && screen_open(t->g.scr) && P32(t->g.scr + SC_RastPort, RP_BitMap) == (u32)t->g.bm && P32(t->g.bm, ZO_BitMap_Planes) == t->p0)
        under(t, 1);
    tw_free(t);
}
/* a bare window gets its first gadgets: a layer for what the library draws, the program's own RastPort stays the screen's */
static void take_in(u8 *w)
{
    struct tw *t = 0;
    for (u32 i = 0; w && !find(w) && i < *T->nwin && !t; i++)
        if (T->wins[i] == w)
            t = tw_new(w);
    if (!t)
        return;
    t->bare = 1, t->act = (P32(w, WD_Flags) & WFLG_WINDOWACTIVE) != 0;
    t->x = S16(w, WD_LeftEdge), t->y = S16(w, WD_TopEdge), t->g.cw = P16(w, WD_Width), t->g.ch = P16(w, WD_Height);
    t->g.layer = layer(t, (u32)t->x, (u32)t->y, (u32)(t->x + t->g.cw - 1), (u32)(t->y + t->g.ch - 1), 1);
    if (t->g.layer) {
        t->g.rp = (u8 *)P32(t->g.layer, 12);
        listed(t);
    } else
        tw_free(t);
}
u32 g_AddGList(u8 *w, u8 *gad, u16 pos, s16 num, u8 *req);
u32 tw_AddGList(u8 *w, u8 *gad, u16 pos, s16 num, u8 *req)
{
    take_in(w);
    gt_look(gad);
    return g_AddGList(w, gad, pos, num, req);
}
u32 tw_AddGadget(u8 *w, u8 *gad, u16 pos) { return tw_AddGList(w, gad, pos, 1, 0); }
/* only in the active window and while no other kind of gadget is held, as the autodoc says */
u32 g_ActivateGadget(u8 *gad, u8 *w, u8 *req);
u32 tw_ActivateGadget(u8 *gad, u8 *w, u8 *req)
{
    struct gw *g = gx_gw_of(w);
    if (!g || !gad || P16(gad, GG_Type) & GTYP_OUT || (P16(gad, GG_Type) & GTYP_GTYPEMASK) != GTYP_STRGADGET ||
        !(P32(w, WD_Flags) & WFLG_WINDOWACTIVE) || g->press || (g->agad && g->amode != AM_STR))
        return 0;
    return g_ActivateGadget(gad, w, req);
}
void g_NewModifyProp(u8 *gad, u8 *w, u8 *req, u16 fl, u16 hp, u16 vp, u16 hb, u16 vb);
void tw_NewModifyProp(u8 *gad, u8 *w, u8 *req, u16 fl, u16 hp, u16 vp, u16 hb, u16 vb)  /* (GadTools' own: not drawn) */
{
    g_NewModifyProp(gad, gad && P16(gad, GG_Type) & GTYP_OUT ? 0 : w, req, fl, hp, vp, hb, vb);
}
void tw_SetWindowTitles(u8 *w, u32 t, u32 st)   /* -1: as it is */
{
    struct gw *g = gx_gw_of(w);
    if (!w)
        return;
    if (t != ~0u)
        P32(w, WD_Title) = t;
    if (st != ~0u)
        P32(w, WD_ScreenTitle) = st;
    if (g && t != ~0u && !((struct tw *)g)->bare)
        frame(g);
}
void tw_RefreshWindowFrame(u8 *w)
{
    struct gw *g = gx_gw_of(w);
    if (g && !((struct tw *)g)->bare)
        frame(g);
}
void tw_MoveWindow(u8 *w, s16 dx, s16 dy)       /* (a window with a frame stays where it is) */
{
    struct tw *t = find(w);
    if (w && (!t || t->bare))
        S16(w, WD_LeftEdge) += dx, S16(w, WD_TopEdge) += dy;
}

extern void tz_Wait(void), tz_WaitPort(void), tz_GetMsg(void), tz_SetSignal(void), tz_CloseWindow(void);
void tw_patch(void)
{
    if (tw_owait)
        return;
    u16 i = irq_off();
    tw_owait = set(zl_sys, -318, tz_Wait);
    irq_on(i);
    set(zl_sys, -384, tz_WaitPort);
    i = irq_off();
    tw_ogetmsg = set(zl_sys, -372, tz_GetMsg);
    tw_osetsig = set(zl_sys, -306, tz_SetSignal);
    tw_oclose = set(G.intui, -72, tz_CloseWindow);
    irq_on(i);
}
void tw_start(u8 *gfx, u8 *intui)
{
    G.exec = zl_sys, G.gfx = gfx, G.intui = intui;
    slots();
    T->open = tw_open;
    T->ev = tw_ev;
}
