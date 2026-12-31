/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's gadtools.library (DESIGN D57, docs/d57-zine-guest.md 13.3): the twelve kinds made as real
 * Intuition Gadgets with their state behind them, drawn in the classic look into the window's canvas, and answered
 * by the runtime's input code with the messages GadTools gives after GT_GetIMsg (so GT_GetIMsg is GetMsg); its menus
 * (CreateMenusA: Menu and MenuItem lists with IntuiTexts from a NewMenu array); bevel boxes and the visual info.
 * Written from the RKRM's gadtools autodocs and Libraries manual and the NDK's names and numbers. */
#include "guest.h"
#include "../../display/display.h"

#define GT_TB 0x80080000u
#define GTCB_Checked (GT_TB + 4)
#define GTLV_Top (GT_TB + 5)
#define GTLV_Labels (GT_TB + 6)
#define GTLV_ReadOnly (GT_TB + 7)
#define GTLV_ScrollWidth (GT_TB + 8)
#define GTMX_Labels (GT_TB + 9)
#define GTMX_Active (GT_TB + 10)
#define GTTX_Text (GT_TB + 11)
#define GTTX_CopyText (GT_TB + 12)
#define GTNM_Number (GT_TB + 13)
#define GTCY_Labels (GT_TB + 14)
#define GTCY_Active (GT_TB + 15)
#define GTPA_Depth (GT_TB + 16)
#define GTPA_Color (GT_TB + 17)
#define GTPA_ColorOffset (GT_TB + 18)
#define GTPA_IndicatorWidth (GT_TB + 19)
#define GTPA_IndicatorHeight (GT_TB + 20)
#define GTSC_Top (GT_TB + 21)
#define GTSC_Total (GT_TB + 22)
#define GTSC_Visible (GT_TB + 23)
#define GTSL_Min (GT_TB + 38)
#define GTSL_Max (GT_TB + 39)
#define GTSL_Level (GT_TB + 40)
#define GTSL_MaxLevelLen (GT_TB + 41)
#define GTSL_LevelFormat (GT_TB + 42)
#define GTSL_LevelPlace (GT_TB + 43)
#define GTSL_DispFunc (GT_TB + 44)
#define GTSL_MaxPixelLen (GT_TB + 80)
#define GTSL_Justification (GT_TB + 81)
#define GTNM_Format (GT_TB + 75)
#define GTST_String (GT_TB + 45)
#define GTST_MaxChars (GT_TB + 46)
#define GTIN_Number (GT_TB + 47)
#define GTIN_MaxChars (GT_TB + 48)
#define GTBB_Recessed (GT_TB + 51)
#define GTLV_ShowSelected (GT_TB + 53)
#define GTLV_Selected (GT_TB + 54)
#define GTTX_Border (GT_TB + 57)
#define GTNM_Border (GT_TB + 58)
#define GTSC_Arrows (GT_TB + 59)
#define GTMX_Spacing (GT_TB + 61)
#define GT_Underscore (GT_TB + 64)
#define GTLV_MakeVisible (GT_TB + 78)
#define GTLV_ItemHeight (GT_TB + 79)
#define GTLV_CallBack (GT_TB + 83)
#define GTPA_NumColors (GT_TB + 70)
#define GA_Disabled 0x8003000Eu
#define GA_Immediate 0x80030015u
#define GA_RelVerify 0x80030016u
#define GA_TabCycle 0x80030024u
#define PGA_Freedom 0x80031001u
#define LORIENT_VERT 2

enum { BUTTON = 1, CHECKBOX, INTEGER, LISTVIEW, MX, NUMBER, CYCLE, PALETTE, SCROLLER, SLIDER = 11, STRING, TEXT };
#define PLACETEXT_LEFT 1
#define PLACETEXT_RIGHT 2
#define PLACETEXT_ABOVE 4
#define PLACETEXT_BELOW 8
#define PLACETEXT_IN 0x10
#define NG_HIGHLABEL 0x20

#define ZGT 0x5A475431u                 /* "ZGT1": behind a gadget made here */
struct gtx {
    u32 mark;
    u8 kind, place, under, vert;        /* place: PLACETEXT_*; under: the underscore character or 0 */
    u8 imm, rel, ro, showsel;
    u8 arrows, border, depth, maxlen, lplace, part, n, just;
    s16 v, min, max, total, visible, off;    /* the state: checked/active/level/top/number/colour, the bounds */
    s16 numcol;
    s32 num;                            /* NUMBER_KIND's number (a long) */
    u32 tlen;                           /* GTTX_CopyText: the copy's size (freed with the gadget) */
    const char *label;
    const char **labels;                /* cycle, mx */
    u8 *list;                           /* listview: a struct List of Nodes */
    const char *text, *fmt;
    u8 *si;                             /* string, integer: the StringInfo (and its buffers after it) */
    u32 hook;                           /* listview: GTLV_CallBack, it draws the rows (23.15); slider: GTSL_DispFunc */
    s16 lw, mpix;                       /* slider: the level's width when it was made; GTSL_MaxPixelLen, 0 none */
    s16 itemh;                          /* ... and their height */
    u32 lvstr;                          /* listview: GTLV_ShowSelected's string gadget, the chosen row's text in it */
    s16 px;                             /* a dragged knob's offset under the pointer */
    u8 im[20];                          /* GadgetRender: a struct Image, for the pictures a program hangs on it (23.5) */
};
#define X(gad) ((struct gtx *)((u8 *)(gad) + GG_SIZEOF))
#define ZGENERIC (ZGT ^ 0xFF)            /* a GENERIC_KIND gadget: made and freed here, else the program's */
static int generic(const u8 *gad) { return gad && (P16(gad, GG_Type) & GTYP_GADTOOLS) && X(gad)->mark == ZGENERIC; }
int gt_is(const u8 *gad) { return gad && (P16(gad, GG_Type) & GTYP_GADTOOLS) && X(gad)->mark == ZGT; }

#define SHINE GWPEN(g, 3)
#define SHADOW GWPEN(g, 4)
#define BGPEN GWPEN(g, 7)
#define TEXTP GWPEN(g, 2)
#define FILLP GWPEN(g, 5)
#define HITEXT GWPEN(g, 8)

/* a list view's arrows' height: 8, in a low one a quarter of it (AmigaOS 3.2.1's gadgets, 23.18) */
#define LV_ARROW(h) ((h) < 32 ? (h) / 4 : 8)
static int gt_change;                   /* drawn because the program changed it (GT_SetGadgetAttrs) */
static void fillr(u8 *rp, int pen, int x0, int y0, int x1, int y1)
{
    if (x1 < x0 || y1 < y0)
        return;
    P8(rp, RP_DrawMode) = 1;
    c_SetAPen(rp, (u32)pen);
    c_RectFill(rp, x0, y0, x1, y1);
}
static void patr(u8 *rp, int pen, int x0, int y0, int x1, int y1) { c_SetAPen(rp, (u32)pen), c_RectFillPat(rp, x0, y0, x1, y1); }
#define BS_FILL(rp, pen, x0, y0, x1, y1) fillr(rp, (int)(pen), x0, y0, x1, y1)
#define BS_PAT(rp, pen, x0, y0, x1, y1) patr(rp, (int)(pen), x0, y0, x1, y1)
#include "bscroll.h"
static void text_at(u8 *rp, int x, int y, int pen, const char *t, int n, int under)
{
    P8(rp, RP_FgPen) = (u8)pen, P8(rp, RP_DrawMode) = 0;
    int cx = x;
    for (int i = 0; i < n; i++) {
        if (under && t[i] == under && i + 1 < n) {      /* the next letter underlined: GadTools' keyboard hint */
            zd_line(rp, cx, y + 8, cx + 7, y + 8, (u8)pen, 1);
            continue;
        }
        c_Move(rp, (u32)cx, (u32)(y + 6));
        c_Text(rp, (const u8 *)t + i, 1);
        cx += 8;
    }
    P8(rp, RP_DrawMode) = 1;
}
static int text_w(const char *t, int under)
{
    int n = 0;
    for (; t && *t; t++)
        if (!(under && *t == under && t[1]))
            n += 8;
    return n;
}
/* a text centred in a box, cut to it */
static void text_in(u8 *rp, int x, int y, int w, int h, int pen, const char *t, int under)
{
    if (!t)
        return;
    int n = (int)strlen(t), tw = text_w(t, under);
    if (tw > w - 4) {
        n = (w - 4) / 8;
        tw = n * 8;
    }
    text_at(rp, x + (w - tw) / 2, y + (h - 8) / 2, pen, t, n, under);
}

/* the label (ng_GadgetText) where ng_Flags put it */
static void label(struct gw *g, u8 *gad, int x, int y, int w, int h)
{
    struct gtx *t = X(gad);
    int in = (t->place & 0x1F) == PLACETEXT_IN;     /* (a button drew its own; a text gadget is often only its label) */
    if (!t->label || (in && t->kind != TEXT && t->kind != NUMBER))
        return;
    u8 *rp = gx_rp(g);
    int tw = text_w(t->label, t->under), lx, ly;
    switch (t->place & 0x1F) {
    case PLACETEXT_RIGHT: lx = x + w + 8, ly = y + (h - 8) / 2; break;
    case PLACETEXT_ABOVE: lx = x + (w - tw) / 2, ly = y - 10; break;
    case PLACETEXT_BELOW: lx = x + (w - tw) / 2, ly = y + h + 2; break;
    case PLACETEXT_IN: lx = x + (w - tw) / 2, ly = y + (h - 8) / 2; break;
    default: lx = x - tw - 8, ly = y + (h - 8) / 2; break;
    }
    text_at(rp, lx, ly, t->place & NG_HIGHLABEL ? HITEXT : TEXTP, t->label, (int)strlen(t->label), t->under);
    gx_gdirty(g, lx, ly, lx + tw, ly + 10);
}

static void box(struct gw *g, u8 *gad, int *x, int *y, int *w, int *h) { gx_gad_box(g, gad, x, y, w, h); }

/* ---- the knob of sliders, scrollers and the list view's scroller ---- */
/* the track (the gadget without its arrows) and the knob in it, along the moving axis */
static void track(struct gw *g, u8 *gad, int *tx, int *ty, int *tw, int *th)
{
    struct gtx *t = X(gad);
    int x, y, w, h;
    box(g, gad, &x, &y, &w, &h);
    if (t->kind == LISTVIEW)            /* its scroller: the right 16 pixels, two arrows at the bottom */
        x = x + w - 16, w = 16, h -= 2 * LV_ARROW(h);
    else if (t->arrows) {
        if (t->vert)
            h -= 2 * t->arrows;
        else
            w -= 2 * t->arrows;
    }
    *tx = x, *ty = y, *tw = w, *th = h;
}
static int range(struct gtx *t) { return t->kind == SLIDER ? t->max - t->min + 1 : t->total; }
static int vis(struct gtx *t) { return t->kind == SLIDER ? 1 : t->visible; }
static int topv(struct gtx *t) { return t->kind == SLIDER ? t->v - t->min : t->v; }
static void knob(struct gw *g, u8 *gad, int *ko, int *ks, int *len)
{
    struct gtx *t = X(gad);
    int tx, ty, tw, th, vert = t->vert || t->kind == LISTVIEW;
    track(g, gad, &tx, &ty, &tw, &th);
    int in = vert ? 2 : 4, l = (vert ? th : tw) - 2 * in, r = range(t), v = vis(t), top = topv(t);
    if (l < 4) l = 4;
    int k = r > 0 && v < r ? l * v / r : l;
    if (k < 6) k = 6;
    if (k > l) k = l;
    int span = r - v;
    *ko = in + (span > 0 ? (l - k) * (top < 0 ? 0 : top > span ? span : top) / span : 0);
    *ks = k;
    *len = l;
}
static void draw_track(struct gw *g, u8 *gad)
{
    struct gtx *t = X(gad);
    u8 *rp = gx_rp(g);
    int tx, ty, tw, th, ko, ks, l, vert = t->vert || t->kind == LISTVIEW;
    track(g, gad, &tx, &ty, &tw, &th);
    knob(g, gad, &ko, &ks, &l);
    /* (23.3) a raised box, in it the dotted trough and a raised knob, filled while held */
    int kx = vert ? tx + 4 : tx + ko, ky = vert ? ty + ko : ty + 2, kw = vert ? tw - 8 : ks, kh = vert ? ks : th - 4;
    bs_box(rp, (u32)SHINE, (u32)SHADOW, (u32)BGPEN, tx, ty, tw, th, 2);
    bs_dots(rp, (u32)SHADOW, (u32)BGPEN, tx + 4, ty + 2, tx + tw - 5, ty + th - 3);
    bs_box(rp, (u32)SHINE, (u32)SHADOW, (u32)(t->part == 1 ? FILLP : BGPEN), kx, ky, kw, kh, 2);
    gx_gdirty(g, tx, ty, tx + tw, ty + th);
}
/* the arrows: two small raised boxes, after the track */
static void arrow(u8 *rp, int x, int y, int w, int h, int dir)  /* dir 0 up, 1 down, 2 left, 3 right */
{
    struct gw *g = gx_gw_rp(rp);
    fillr(rp, BGPEN, x, y, x + w - 1, y + h - 1);
    gx_bevel(rp, x, y, w, h, 0);
    static const u8 to[4] = { 1, 3, 0, 2 };
    bs_arrow(rp, (u32)SHADOW, x, y, w, h, to[dir], 1);
}
static int arrows_at(struct gw *g, u8 *gad, int *ax, int *ay, int *aw, int *ah)  /* the first arrow's box */
{
    struct gtx *t = X(gad);
    int x, y, w, h;
    box(g, gad, &x, &y, &w, &h);
    if (t->kind == LISTVIEW) {
        *ax = x + w - 16, *ay = y + h - 2 * LV_ARROW(h), *aw = 16, *ah = LV_ARROW(h);
        return 1;
    }
    if (!t->arrows)
        return 0;
    if (t->vert)
        *ax = x, *ay = y + h - 2 * t->arrows, *aw = w, *ah = t->arrows;
    else
        *ax = x + w - 2 * t->arrows, *ay = y, *aw = t->arrows, *ah = h;
    return 1;
}
static void draw_arrows(struct gw *g, u8 *gad)
{
    struct gtx *t = X(gad);
    int ax, ay, aw, ah;
    if (!arrows_at(g, gad, &ax, &ay, &aw, &ah))
        return;
    u8 *rp = gx_rp(g);
    int vert = t->vert || t->kind == LISTVIEW;
    arrow(rp, ax, ay, aw, ah, vert ? 0 : 2);
    if (vert)
        arrow(rp, ax, ay + ah, aw, ah, 1);
    else
        arrow(rp, ax + aw, ay, aw, ah, 3);
    gx_gdirty(g, ax, ay, ax + (vert ? aw : 2 * aw), ay + (vert ? 2 * ah : ah));
}

/* ---- drawing each kind ---- */
static int nlist(u8 *list)               /* a List's nodes */
{
    int n = 0;
    if (!list || list == (u8 *)~0u)
        return 0;
    for (u8 *nd = (u8 *)P32(list, 0); nd && P32(nd, 0) && n < 32767; nd = (u8 *)P32(nd, 0))
        n++;
    return n;
}
static void str_set(struct gtx *t, const char *s)       /* a string gadget's text */
{
    char *b = (char *)P32(t->si, SI_Buffer);
    u32 max = P16(t->si, SI_MaxChars);
    strncpy(b, s, max - 1);
    b[max - 1] = 0;
    P16(t->si, SI_BufferPos) = P16(t->si, SI_DispPos) = 0;
}
static const char *lnode(u8 *list, int i)
{
    if (!list || list == (u8 *)~0u)
        return 0;
    u8 *nd = (u8 *)P32(list, 0);
    for (int k = 0; nd && P32(nd, 0); nd = (u8 *)P32(nd, 0), k++)
        if (k == i)
            return (const char *)P32(nd, ZO_Node_ln_Name);
    return 0;
}
extern u32 gx_hook(u32 hook, const void *obj, const void *msg);        /* gmore.S */
static int lv_rows(const struct gtx *t, int h) { return (h - 4) / t->itemh; }
struct nbuf { char *b; u32 n, max; };
static void nb_put(void *u, zu32 c)
{
    struct nbuf *b = u;
    if (b->n + 1 < b->max)
        b->b[b->n++] = (char)c;
}
static int num_text(char *b, u32 max, const char *fmt, s32 v)      /* a long as an exec format says (%lD: 9,600) */
{
    struct nbuf nb = { b, 0, max };
    zl_fmt(fmt, (const zu8 *)&v, nb_put, &nb);
    b[nb.n] = 0;
    return (int)nb.n;
}
static int level_text(u8 *gad, char *b, u32 max)        /* GTSL_DispFunc: the level to show, its arguments on the stack */
{
    struct gtx *t = X(gad);
    s32 v = t->hook ? (s32)gx_stkcall((u32)t->hook, (u32)gad, (u32)t->v) : t->v;
    return num_text(b, max, t->fmt, v);
}
/* GTLV_ShowSelected's string gadget: the chosen row's text, none without one */
static void lv_text(struct gw *g, const struct gtx *t)
{
    u8 *st = (u8 *)t->lvstr;
    if (!gt_is(st) || X(st)->kind != STRING)
        return;
    const char *s = t->min >= 0 ? lnode(t->list, t->min) : 0;
    if (g && g->agad == st)
        gx_gad_end(g);
    str_set(X(st), s ? s : "");
    if (g)
        gt_draw(g, st);
}
/* a row drawn by the program's GTLV_CallBack: its struct LVDrawMsg, the Node the object */
static void lv_hook(u8 *rp, const struct gtx *t, int i, int hi, int x0, int y0, int x1)
{
    u8 *nd = (u8 *)P32(t->list, 0);
    while (i-- > 0 && nd && P32(nd, 0))
        nd = (u8 *)P32(nd, 0);
    if (!nd || !P32(nd, 0))
        return;
    struct { u32 id, rp, dri; s16 b[4]; u32 state; } m = { 0x202, (u32)rp, (u32)gx_dri_rp(rp),      /* LV_DRAW */
        { (s16)x0, (s16)y0, (s16)x1, (s16)(y0 + t->itemh - 1) }, (u32)hi };                         /* LVR_NORMAL, _SELECTED */
    gx_hook(t->hook, nd, &m);
}

/* a small picture, a character a pixel: # the text's pen (or the shadow), o the shine, + the fill, else left as it is;
 * the shapes measured on an AmigaOS 3.2 screenshot (23.3) */
static void picture(u8 *rp, const char *const *row, int n, int x, int y, int dark)
{
    struct gw *g = gx_gw_rp(rp);        /* (its screen's pens) */
    for (int k = 0; k < n; k++)
        for (int i = 0, e; row[k][i]; i = e) {
            char c = row[k][i];
            for (e = i + 1; row[k][e] == c; e++)
                ;
            if (c != '.')
                fillr(rp, c == '#' ? dark : c == 'o' ? SHINE : FILLP, x + i, y + k, x + e - 1, y + k);
        }
}
static void check_mark(u8 *rp, int x, int y, int w, int h, int pen)
{
    static const char *const t[] = { "...........###", "..........##..", ".........##...", ".###....##....", "..###..##.....",
                                     "...#####......", "....###......." };
    picture(rp, t, 7, x + (w - 14) / 2, y + (h - 7) / 2, pen);
}
static void cycle_mark(u8 *rp, int x, int y, int pen)
{
    static const char *const t[] = { ".#######.....", "##.....##....", "##.....##....", "##...######..", "##....####...",
                                     "##.....##....", "##...........", "##.....##....", ".#######....." };
    picture(rp, t, 9, x, y, pen);
}
static void radio(u8 *rp, int x, int y, int w, int h, int on)
{
    static const char *const off_[] = { "..oooooooooooo#..", ".oo...........##.", "oo.............##", "oo.............##",
        "oo.............##", "oo.............##", "oo.............##", ".oo...........##.", "..o############.." };
    static const char *const on_[] = { "..############o..", ".##...........oo.", "##...+++++++...oo", "##..+++++++++..oo",
        "##..+++++++++..oo", "##..+++++++++..oo", "##...+++++++...oo", ".##...........oo.", "..#oooooooooooo.." };
    struct gw *g = gx_gw_rp(rp);
    if (w == 17 && h == 9) {
        picture(rp, on ? on_ : off_, 9, x, y, SHADOW);
        return;
    }
    gx_bevel(rp, x, y, w, h, on);       /* another size: a box */
    if (on)
        fillr(rp, FILLP, x + 3, y + 2, x + w - 4, y + h - 3);
}

void gt_draw(struct gw *g, u8 *gad)
{
    struct gtx *t = X(gad);
    u8 *rp = gx_rp(g);
    int x, y, w, h;
    box(g, gad, &x, &y, &w, &h);
    if (t->kind == BUTTON || t->kind == CHECKBOX || t->kind == CYCLE)   /* the picture as it was made: a program widens the
                                         * gadget itself so that its text can be clicked too (TweakWB, 23.31) */
        w = P16(t->im, 4), h = P16(t->im, 6);
    int sel = (P16(gad, GG_Flags) & GFLG_SELECTED) != 0, off = (P16(gad, GG_Flags) & GFLG_DISABLED) != 0;
    switch (t->kind) {
    case BUTTON:
        fillr(rp, sel ? FILLP : BGPEN, x, y, x + w - 1, y + h - 1);
        gx_bevel(rp, x, y, w, h, sel);
        text_in(rp, x, y, w, h, t->place & NG_HIGHLABEL ? HITEXT : TEXTP, t->label, t->under);
        break;
    case CHECKBOX:
        fillr(rp, BGPEN, x, y, x + w - 1, y + h - 1);
        gx_bevel(rp, x, y, w, h, 0);
        if (t->v)
            check_mark(rp, x, y, w, h, TEXTP);
        break;
    case CYCLE: {
        fillr(rp, sel ? FILLP : BGPEN, x, y, x + w - 1, y + h - 1);
        gx_bevel(rp, x, y, w, h, sel);
        int cx = x + 6;                 /* the cycle mark: a loop with an arrow head, then a divider */
        cycle_mark(rp, cx, y + (h - 9) / 2, TEXTP);
        zd_line(rp, cx + 14, y + 2, cx + 14, y + h - 3, (u8)SHADOW, 1);
        zd_line(rp, cx + 15, y + 2, cx + 15, y + h - 3, (u8)SHINE, 1);
        const char *s = t->labels && t->v >= 0 && t->v < t->n ? t->labels[t->v] : "";
        text_in(rp, cx + 17, y, w - (cx + 17 - x), h, TEXTP, s, 0);
        break;
    }
    case MX:
        h = t->max;                     /* a button's height; total the text's, off the space after it */
        for (int i = 0; i < t->n; i++) {
            const char *s = t->labels ? t->labels[i] : 0;
            int iy = y + i * (t->total + t->off), n = s ? (int)strlen(s) : 0;
            fillr(rp, BGPEN, x, iy, x + w - 1, iy + h - 1);
            radio(rp, x, iy, w, h, i == t->v);
            int tw = 8 * n, tx = (t->place & 0x1F) == PLACETEXT_RIGHT ? x + w + 8 : x - 8 - tw;    /* (the left without a flag) */
            if (n) {
                text_at(rp, tx, iy + (h - 7) / 2, TEXTP, s, n, 0);
                gx_gdirty(g, tx, iy, tx + tw, iy + h + 1);
            }
        }
        gx_gdirty(g, x, y, x + w, y + h + (t->n > 1 ? t->n - 1 : 0) * (t->total + t->off));
        break;
    case NUMBER:
    case TEXT: {
        char nb[16];
        const char *s = t->text;
        if (t->kind == NUMBER) {
            num_text(nb, sizeof nb, t->fmt ? t->fmt : "%ld", t->num);
            s = nb;
        }
        /* over what is there, the inside not filled: a program may have its own background under it (reqtools' message
         * has); only a changed text's old place is cleared (measured on Kickstart 3.1, d57 22.4). total: its characters */
        int in = t->border ? 4 : 0, n = s ? (int)strlen(s) : 0, room = (w - 2 * in) / 8, ty = y + (h - 8) / 2;
        if (gt_change && t->total > 0)
            fillr(rp, BGPEN, x + in, ty, x + in + t->total * 8 - 1, ty + 7);
        if (t->border)
            gx_bevel(rp, x, y, w, h, 1);
        if (n > room)
            n = room > 0 ? room : 0;
        if (n)
            text_at(rp, x + in, ty, TEXTP, s, n, 0);
        t->total = (s16)n;
        break;
    }
    case PALETTE: {
        int n = t->numcol ? t->numcol : 1 << t->depth, iw = t->min, cols = 1;
        fillr(rp, BGPEN, x, y, x + w - 1, y + h - 1);
        gx_bevel(rp, x, y, w, h, 1);
        int px = x + 2, pw = w - 4;
        if (iw > 0) {                   /* the indicator: the chosen colour at the left */
            fillr(rp, t->v, x + 3, y + 2, x + iw - 2, y + h - 3);
            px = x + iw + 2, pw = w - iw - 4;
        }
        while (cols * cols < n * pw / (h > 4 ? h - 4 : 1) && cols < n)
            cols++;
        int rows = (n + cols - 1) / cols, cw = pw / cols, ch = (h - 4) / (rows ? rows : 1);
        for (int i = 0; i < n; i++) {
            int cx = px + (i % cols) * cw, cy = y + 2 + (i / cols) * ch;
            fillr(rp, t->off + i, cx + 1, cy + 1, cx + cw - 2, cy + ch - 2);
            if (t->off + i == t->v) {
                zd_line(rp, cx, cy, cx + cw - 1, cy, (u8)TEXTP, 1);
                zd_line(rp, cx, cy + ch - 1, cx + cw - 1, cy + ch - 1, (u8)TEXTP, 1);
                zd_line(rp, cx, cy, cx, cy + ch - 1, (u8)TEXTP, 1);
                zd_line(rp, cx + cw - 1, cy, cx + cw - 1, cy + ch - 1, (u8)TEXTP, 1);
            }
        }
        break;
    }
    case SCROLLER:
    case SLIDER:
        draw_track(g, gad);
        draw_arrows(g, gad);
        if (t->kind == SLIDER && t->fmt) {      /* the level, where GTSL_LevelPlace says */
            char lb[40];
            int n = level_text(gad, lb, sizeof lb);
            if (n > t->maxlen)
                n = t->maxlen;          /* (cut to its room; none asked for: no level) */
            /* as measured on AmigaOS 3.2.1 (23.16): its place from GTSL_MaxPixelLen, else from the first level's width;
             * GTSL_Justification within GTSL_MaxPixelLen, else GTSL_MaxLevelLen characters, from there */
            int pw = t->mpix ? t->mpix : t->lw, jw = t->mpix ? t->mpix : t->maxlen * 8, ly = y + (h - 8) / 2;
            int lx = t->lplace == PLACETEXT_RIGHT ? x + w + 7 : t->lplace & (PLACETEXT_ABOVE | PLACETEXT_BELOW) ? x + (w - pw) / 2 :
                                                                              x - pw - 8;
            if (t->lplace == PLACETEXT_ABOVE) ly = y - 12;
            if (t->lplace == PLACETEXT_BELOW) ly = y + h + 3;
            int x1 = lx + (jw > pw ? jw : pw), tx = lx + (t->just == 1 ? jw - n * 8 : t->just == 2 ? (jw - n * 8) / 2 : 0);
            fillr(rp, BGPEN, lx, ly, (lx < x && x1 > x && ly >= y && ly < y + h ? x : x1) - 1, ly + 7);
            text_at(rp, tx, ly, TEXTP, lb, n, 0);
            gx_gdirty(g, lx, ly, x1, ly + 8);
        }
        break;
    case LISTVIEW: {
        int lw = w - 16, rows = lv_rows(t, h), n = nlist(t->list);
        fillr(rp, BGPEN, x, y, x + lw - 1, y + h - 1);
        gx_bevel(rp, x, y, lw, h, t->ro);
        for (int r = 0; r < rows; r++) {
            int i = t->v + r;
            const char *s = i < n ? lnode(t->list, i) : 0;
            int ry = y + 2 + r * t->itemh, hi = t->showsel && i == t->min && t->min >= 0;
            if (t->hook && i < n) {
                lv_hook(rp, t, i, hi, x + 2, ry, x + lw - 3);
                rp = gx_rp(g);          /* (its pens and mode ours again) */
                continue;
            }
            if (hi)
                fillr(rp, FILLP, x + 2, ry, x + lw - 3, ry + t->itemh - 1);
            if (s) {
                int k = (int)strlen(s), room = (lw - 8) / 8;
                text_at(rp, x + 4, ry, hi ? GWPEN(g, 6) : TEXTP, s, k < room ? k : room, 0);
            }
        }
        t->total = (s16)n, t->visible = (s16)rows;
        draw_track(g, gad);
        draw_arrows(g, gad);
        break;
    }
    case STRING:
    case INTEGER: {
        int bx = x - 6, by = y - t->off, bw = w + 12, bh = t->total;   /* the ridge around the editing box */
        fillr(rp, BGPEN, bx, by, bx + bw - 1, by + bh - 1);
        gx_bevel(rp, bx, by, bw, bh, 0);
        gx_bevel(rp, bx + 2, by + 1, bw - 4, bh - 2, 1);
        gx_str_draw(g, gad);
        x = bx, y = by, w = bw, h = bh;
        break;
    }
    default:
        break;
    }
    if (P32(gad, GG_Render) == (u32)t->im && P32(t->im, 16))    /* its NextImage: the program's own, over ours */
        gx_image(rp, (const u8 *)P32(t->im, 16), x, y);
    if (off && t->kind != LISTVIEW && !t->si) {     /* ghosted (a list view may not be disabled: the autodoc; a string
                                         * gadget is inside its ridge, by gx_str_draw, 29.33) */
        P8(rp, RP_FgPen) = (u8)SHADOW;
        for (int yy = 0; yy < h; yy++)
            for (int xx = (yy & 1) * 2; xx < w; xx += 4)
                c_WritePixel(rp, x + xx, y + yy);
    }
    gx_gdirty(g, x, y, x + w, y + h);
    label(g, gad, x, y, w, h);
}

/* ---- input ---- */
static void post(struct gw *g, u8 *gad, u32 cls, s32 code, u32 qual) { gx_post(g, cls, (u32)(code & 0xFFFF), qual, (u32)gad); }
static int inbox(struct gw *g, u8 *gad, int px, int py)
{
    int x, y, w, h;
    box(g, gad, &x, &y, &w, &h);
    return px >= x && px < x + w && py >= y && py < y + h;
}
/* a value along the track for the pointer at p (the knob's left or top edge at p - t->px) */
static void drag_to(struct gw *g, u8 *gad, int px, int py, u32 qual)
{
    struct gtx *t = X(gad);
    int tx, ty, tw, th, ko, ks, l, vert = t->vert || t->kind == LISTVIEW;
    track(g, gad, &tx, &ty, &tw, &th);
    knob(g, gad, &ko, &ks, &l);
    int pos = (vert ? py - ty : px - tx) - t->px - (vert ? 2 : 4), span = range(t) - vis(t);
    if (span <= 0 || l - ks <= 0)
        return;
    int nv = (pos * span + (l - ks) / 2) / (l - ks);
    if (nv < 0) nv = 0;
    if (nv > span) nv = span;
    if (t->kind == SLIDER)
        nv += t->min;
    if (nv == t->v)
        return;
    t->v = (s16)nv;
    if (t->kind == LISTVIEW)
        gt_draw(g, gad);
    else {
        draw_track(g, gad);
        if (t->kind == SLIDER && t->fmt)
            gt_draw(g, gad);
        post(g, gad, IDCMP_MOUSEMOVE, t->v, qual);  /* only when the level changed (the autodoc) */
    }
}
static void step(struct gw *g, u8 *gad, int d)
{
    struct gtx *t = X(gad);
    int lo = t->kind == SLIDER ? t->min : 0, hi = t->kind == SLIDER ? t->max : range(t) - vis(t);
    int nv = t->v + d;
    if (nv > hi) nv = hi;
    if (nv < lo) nv = lo;
    t->v = (s16)nv;
    gt_draw(g, gad);
}

void gt_press(struct gw *g, u8 *gad, int px, int py, u32 qual)
{
    struct gtx *t = X(gad);
    int x, y, w, h;
    box(g, gad, &x, &y, &w, &h);
    t->part = 0;
    g->arep = 0;
    switch (t->kind) {
    case BUTTON:
    case CYCLE:
        P16(gad, GG_Flags) |= GFLG_SELECTED;
        gt_draw(g, gad);
        break;
    case MX: {
        int i = (py - y) / (t->total + t->off > 0 ? t->total + t->off : 1);
        if (i >= 0 && i < t->n && i != t->v) {
            t->v = (s16)i;
            gt_draw(g, gad);
        }
        if (i >= 0 && i < t->n)
            post(g, gad, IDCMP_GADGETDOWN, t->v, qual);
        break;
    }
    case SCROLLER:
    case SLIDER:
    case LISTVIEW: {
        int ax, ay, aw, ah, vert = t->vert || t->kind == LISTVIEW;
        if (arrows_at(g, gad, &ax, &ay, &aw, &ah) && px >= ax && py >= ay &&
            px < ax + (vert ? aw : 2 * aw) && py < ay + (vert ? 2 * ah : ah)) {
            int second = vert ? py >= ay + ah : px >= ax + aw;
            t->part = (u8)(second ? 3 : 2);
            step(g, gad, second ? 1 : -1);
            g->arep = gx_now() + 25;    /* held: repeats after a quarter second */
            if (t->kind != LISTVIEW)
                post(g, gad, IDCMP_GADGETDOWN, t->v, qual);
            break;
        }
        if (t->kind == LISTVIEW && px < x + w - 16) {      /* a row: chosen at the release */
            t->part = 4;
            break;
        }
        int tx, ty, tw, th, ko, ks, l;
        track(g, gad, &tx, &ty, &tw, &th);
        knob(g, gad, &ko, &ks, &l);
        int p = vert ? py - ty : px - tx;
        if (p >= ko && p < ko + ks) {   /* the knob: dragged */
            t->part = 1;
            t->px = (s16)(p - ko);
            draw_track(g, gad);         /* (its knob filled while held) */
            if (t->imm)
                post(g, gad, IDCMP_GADGETDOWN, t->v, qual);
        } else {                        /* the track: a page (a slider's a level) toward the pointer */
            step(g, gad, (p < ko ? -1 : 1) * (t->kind == SLIDER ? 1 : (vis(t) > 1 ? vis(t) - 1 : 1)));
            t->part = 5;
            if (t->imm)
                post(g, gad, IDCMP_GADGETDOWN, t->v, qual);
        }
        break;
    }
    case PALETTE:
    case CHECKBOX:
    default:
        break;
    }
}

void gt_move(struct gw *g, u8 *gad, int px, int py, u32 qual)
{
    struct gtx *t = X(gad);
    if (t->kind == BUTTON || t->kind == CYCLE) {
        int in = inbox(g, gad, px, py), sel = (P16(gad, GG_Flags) & GFLG_SELECTED) != 0;
        if (in != sel) {
            P16(gad, GG_Flags) ^= GFLG_SELECTED;
            gt_draw(g, gad);
        }
    } else if (t->part == 1)
        drag_to(g, gad, px, py, qual);
}

void gt_tick(struct gw *g, u8 *gad)
{
    struct gtx *t = X(gad);
    if (t->part != 2 && t->part != 3) {
        g->arep = 0;
        return;
    }
    step(g, gad, t->part == 3 ? 1 : -1);
    g->arep = gx_now() + 5;
}

void gt_release(struct gw *g, u8 *gad, int px, int py, u32 qual)
{
    struct gtx *t = X(gad);
    int in = inbox(g, gad, px, py), x, y, w, h;
    box(g, gad, &x, &y, &w, &h);
    switch (t->kind) {
    case BUTTON:
        P16(gad, GG_Flags) &= ~GFLG_SELECTED;
        gt_draw(g, gad);
        if (in)
            post(g, gad, IDCMP_GADGETUP, 0, qual);
        else                            /* let go outside: SELECTUP, as Intuition's own (ggad.c) */
            gx_post(g, IDCMP_MOUSEBUTTONS, 0xE8, qual, 0);
        break;
    case CHECKBOX:
        if (in) {
            t->v = !t->v;
            gt_draw(g, gad);
            post(g, gad, IDCMP_GADGETUP, t->v, qual);
        }
        break;
    case CYCLE:
        P16(gad, GG_Flags) &= ~GFLG_SELECTED;
        if (in && t->n) {               /* Shift: the previous one */
            t->v = (s16)((t->v + ((qual & (GQ_LSHIFT | GQ_RSHIFT)) ? t->n - 1 : 1)) % t->n);
            gt_draw(g, gad);
            post(g, gad, IDCMP_GADGETUP, t->v, qual);
        } else
            gt_draw(g, gad);
        break;
    case PALETTE:
        if (in) {
            int n = t->numcol ? t->numcol : 1 << t->depth, iw = t->min, cols = 1, pw = w - 4 - (iw > 0 ? iw : 0);
            int px0 = x + 2 + (iw > 0 ? iw : 0);
            while (cols * cols < n * pw / (h > 4 ? h - 4 : 1) && cols < n)
                cols++;
            int rows = (n + cols - 1) / cols, cw = pw / cols, ch = (h - 4) / (rows ? rows : 1);
            int c = cw && ch ? (py - y - 2) / ch * cols + (px - px0) / cw : -1;
            if (px >= px0 && c >= 0 && c < n) {
                t->v = (s16)(t->off + c);
                gt_draw(g, gad);
                post(g, gad, IDCMP_GADGETUP, t->v, qual);
            }
        }
        break;
    case LISTVIEW:
        if (t->part == 4 && in && !t->ro) {
            int r = (py - y - 2) / t->itemh, i = t->v + r;
            if (r >= 0 && r < lv_rows(t, h) && i < nlist(t->list)) {
                t->min = (s16)i;        /* (min holds the chosen one) */
                gt_draw(g, gad);
                lv_text(g, t);
                post(g, gad, IDCMP_GADGETUP, i, qual);
            }
        }
        break;
    case SCROLLER:
    case SLIDER:
        if (t->rel || t->part == 2 || t->part == 3)
            post(g, gad, IDCMP_GADGETUP, t->v, qual);
        break;
    default:
        break;
    }
    int held = t->part == 1;
    t->part = 0;
    g->arep = 0;
    if (held)
        draw_track(g, gad);
}

/* a string or integer gadget ended (ggad.c): its GADGETUP with the ending key's code */
void gt_strdone(struct gw *g, u8 *gad, u32 code, u32 qual)
{
    struct gtx *t = X(gad);
    if (t->kind == INTEGER && t->si)
        t->v = (s16)P32(t->si, SI_LongInt);
    post(g, gad, IDCMP_GADGETUP, (s32)code, qual);
}

/* ---- the calls ---- */
static u8 *gnew(u32 extra)
{
    u8 *g = (u8 *)gx_alloc(GG_SIZEOF + sizeof(struct gtx) + extra + 4, MEMF_PUBLIC | MEMF_CLEAR);
    if (g) {
        P32(g, GG_SIZEOF + sizeof(struct gtx) + extra) = extra;     /* (the size at the end, for FreeGadgets) */
        X(g)->mark = ZGT;
        P16(g, GG_Type) = GTYP_GADTOOLS | GTYP_BOOLGADGET;
        P16(g, GG_Flags) = GFLG_GADGHNONE;
    }
    return g;
}

/* CreateContext(glistptr a0) (-114): the list's first, an invisible gadget */
u32 g_CreateContext(u32 *gl)
{
    u8 *g = gnew(0);
    if (!g)
        return 0;
    X(g)->kind = 0;
    if (gl)
        *gl = (u32)g;
    return (u32)g;
}

static void setattrs(u8 *gad, const u32 *tags, int create)
{
    struct gtx *t = X(gad);
    for (zu32 *tp = (zu32 *)tags, *ti; (ti = (zu32 *)c_NextTagItem(&tp));) {
        u32 d = ti[1];
        switch (ti[0]) {
        case GA_Disabled:
            if (d) P16(gad, GG_Flags) |= GFLG_DISABLED; else P16(gad, GG_Flags) &= ~GFLG_DISABLED;
            break;
        case GA_Immediate: t->imm = d != 0; break;
        case GA_RelVerify: t->rel = d != 0; break;
        case GA_TabCycle: if (d) P16(gad, GG_Flags) |= GFLG_TABCYCLE; else P16(gad, GG_Flags) &= ~GFLG_TABCYCLE; break;
        case PGA_Freedom: t->vert = d == LORIENT_VERT; break;
        case GTCB_Checked: if (t->kind == CHECKBOX) t->v = d != 0; break;
        case GTCY_Active: case GTMX_Active: if (t->kind == CYCLE || t->kind == MX) t->v = (s16)d; break;   /* (clamped below) */
        case GTCY_Labels: case GTMX_Labels:
            if (t->kind == CYCLE || t->kind == MX) {
                t->labels = (const char **)d;
                t->n = 0;
                while (t->labels && t->n < 64 && t->labels[t->n])
                    t->n++;
            }
            break;
        case GTMX_Spacing: if (t->kind == MX) t->off = (s16)d; break;
        case GTTX_Text:
            if (t->kind != TEXT)
                break;
            if (t->tlen) {              /* the earlier copy goes */
                zx_FreeMem((u32)t->text, t->tlen);
                t->tlen = 0;
            }
            t->text = (const char *)d;
            if (d && c_GetTagData(GTTX_CopyText, 0, (zu32 *)tags)) {   /* a copy of its own: the program's may go */
                u32 l = strlen((const char *)d) + 1;
                char *c = (char *)gx_alloc(l, MEMF_PUBLIC);
                if (c) {
                    memcpy(c, (const char *)d, l);
                    t->text = c, t->tlen = l;
                }
            }
            break;
        case GTTX_Border: case GTNM_Border: t->border = d != 0; break;
        case GTNM_Number: if (t->kind == NUMBER) t->num = (s32)d; break;
        case GTPA_Depth: t->depth = (u8)d; break;
        case GTPA_Color: if (t->kind == PALETTE) t->v = (s16)d; break;
        case GTPA_ColorOffset: if (t->kind == PALETTE) t->off = (s16)d; break;
        case GTPA_NumColors: t->numcol = (s16)d; break;
        case GTPA_IndicatorWidth: if (t->kind == PALETTE) t->min = (s16)d; break;
        case GTSC_Top: if (t->kind == SCROLLER) t->v = (s16)d; break;
        case GTSC_Total: if (t->kind == SCROLLER) t->total = (s16)d; break;
        case GTSC_Visible: if (t->kind == SCROLLER) t->visible = (s16)d; break;
        case GTSC_Arrows: if (create) t->arrows = (u8)d; break;
        case GTSL_Min: if (t->kind == SLIDER) t->min = (s16)d; break;
        case GTSL_Max: if (t->kind == SLIDER) t->max = (s16)d; break;
        case GTSL_Level: if (t->kind == SLIDER) t->v = (s16)d; break;
        case GTSL_LevelFormat: t->fmt = (const char *)d; break;
        case GTSL_MaxLevelLen: t->maxlen = (u8)d; break;
        case GTSL_LevelPlace: t->lplace = (u8)d; break;
        case GTSL_DispFunc: if (t->kind == SLIDER) t->hook = d; break;
        case GTSL_MaxPixelLen: if (create && t->kind == SLIDER) t->mpix = (s16)d; break;
        case GTSL_Justification: if (create && t->kind == SLIDER) t->just = (u8)d; break;
        case GTNM_Format: if (t->kind == NUMBER) t->fmt = (const char *)d; break;
        case GTLV_Labels: if (t->kind == LISTVIEW) t->list = (u8 *)d; break;
        case GTLV_Top: if (t->kind == LISTVIEW) t->v = (s16)d; break;
        case GTLV_MakeVisible:
            if (t->kind == LISTVIEW && (s16)d >= 0)
                t->v = (s16)d < t->v || !t->visible ? (s16)d : (s16)d >= t->v + t->visible ? (s16)((s16)d - t->visible + 1) : t->v;
            break;
        case GTLV_CallBack: if (create && t->kind == LISTVIEW) t->hook = d; break;
        case GTLV_ItemHeight: if (create && t->kind == LISTVIEW && (s16)d > 0) t->itemh = (s16)d; break;
        case GTLV_ReadOnly: if (create) t->ro = d != 0; break;
        case GTLV_ShowSelected: if (create && t->kind == LISTVIEW) t->showsel = 1, t->lvstr = d; break;
        case GTLV_Selected: if (t->kind == LISTVIEW) t->min = (s16)d; break;
        case GTST_String:
            if (t->kind == STRING && t->si && d)
                str_set(t, (const char *)d);
            break;
        case GTIN_Number:
            if (t->kind == INTEGER && t->si) {
                snprintf((char *)P32(t->si, SI_Buffer), P16(t->si, SI_MaxChars), "%d", (int)(s32)d);
                P32(t->si, SI_LongInt) = d;
                t->v = (s16)d;
            }
            break;
        case GT_Underscore: t->under = (u8)d; break;
        default: break;
        }
    }
    if ((t->kind == CYCLE || t->kind == MX) && (t->v < 0 || t->v >= t->n))
        t->v = 0;
    if (t->kind == SLIDER && t->max < t->min)
        t->max = t->min;
    if (t->kind == SLIDER && (t->v < t->min || t->v > t->max))
        t->v = t->v < t->min ? t->min : t->max;
}

/* CreateGadgetA(kind d0, previous a0, newgad a1, tags a2) (-30): the gadget after previous; 0 when previous is 0 (the
 * autodoc's chaining). The new one ends the list, whatever previous had behind it (ChemicalDB, d57 29.31) */
u32 g_ScaleGadgetRectA(u8 *ng, const u32 *tags);   /* g47.c */
u32 g_CreateGadgetA(u32 kind, u8 *prev, const u8 *ng, const u32 *tags)
{
    if (!prev || !ng || kind > 13 || kind == 10)
        return 0;
    u8 grid[30];
    if (P32(ng, 18) & 0x80) {           /* NG_GRIDLAYOUT: the place in the font's cells made pixels, the caller's kept */
        memcpy(grid, ng, sizeof grid);
        g_ScaleGadgetRectA(grid, tags);
        ng = grid;
    }
    u32 max = kind == STRING ? c_GetTagData(GTST_MaxChars, 64, (zu32 *)tags) + 1 :
              kind == INTEGER ? c_GetTagData(GTIN_MaxChars, 10, (zu32 *)tags) + 2 : 0;
    if (max > 4096)
        max = 4096;
    u32 extra = max ? SI_SIZEOF + SEX_SIZEOF + 2 * ((max + 3) & ~3u) : 0;
    u8 *g = gnew(extra);
    if (!g)
        return 0;
    struct gtx *t = X(g);
    t->kind = (u8)kind;
    P16(g, GG_Left) = P16(ng, 0), P16(g, GG_Top) = P16(ng, 2), P16(g, GG_Width) = P16(ng, 4), P16(g, GG_Height) = P16(ng, 6);
    P16(g, GG_ID) = P16(ng, 16);
    P32(g, GG_UserData) = P32(ng, 26);
    if (kind == CHECKBOX && !c_GetTagData(0x80080000u + 68, 0, (zu32 *)tags))  /* GTCB_Scaled: else CHECKBOX_WIDTH x _HEIGHT */
        P16(g, GG_Width) = 26, P16(g, GG_Height) = 11;
    if (kind == MX && !c_GetTagData(0x80080000u + 69, 0, (zu32 *)tags))        /* GTMX_Scaled: else MX_WIDTH x _HEIGHT (23.4) */
        P16(g, GG_Width) = 17, P16(g, GG_Height) = 9;
    if (!kind) {                        /* GENERIC_KIND: the program fills in the rest; Intuition's gadget, not ours (22) */
        t->mark = ZGENERIC;
        P16(g, GG_Type) = GTYP_GADTOOLS;
        P16(g, GG_Flags) = 0;
        P32(g, GG_Next) = 0;
        P32(prev, GG_Next) = (u32)g;
        return (u32)g;
    }
    t->label = kind == MX ? 0 : (const char *)P32(ng, 8);      /* (radio buttons: ignored, RKRM) */
    u32 nf = P32(ng, 18);
    t->place = (u8)(nf & 0x1F ? nf : nf | (kind == BUTTON ? PLACETEXT_IN : kind == LISTVIEW ? PLACETEXT_ABOVE : PLACETEXT_LEFT));
    t->rel = kind == SCROLLER || kind == SLIDER ? 0 : 1;
    t->v = -1;
    t->itemh = 8;                       /* the font's height: topaz 8 */
    if (kind != LISTVIEW && kind != PALETTE)
        t->v = 0;
    t->min = kind == LISTVIEW ? -1 : 0;
    t->max = 15, t->depth = 1, t->total = 0, t->visible = 2, t->off = 0;
    if (kind == MX)
        t->off = 1;
    if (kind == LISTVIEW)
        t->v = 0;
    if (kind == SLIDER)
        t->lplace = PLACETEXT_LEFT;
    if (max) {                          /* string, integer: an Intuition string gadget inside the ridge */
        u8 *si = (u8 *)t + sizeof(struct gtx);
        t->si = si;
        P32(si, SI_Buffer) = (u32)(si + SI_SIZEOF + SEX_SIZEOF);
        P32(si, SI_Undo) = (u32)(si + SI_SIZEOF + SEX_SIZEOF + ((max + 3) & ~3u));
        P16(si, SI_MaxChars) = (u16)max;
        P32(si, SI_Extension) = (u32)(si + SI_SIZEOF);  /* there on AmigaOS, pens 1 and 0: Intra sets its own in it (29.33) */
        P8(si, SI_SIZEOF + SEX_Pens) = P8(si, SI_SIZEOF + SEX_ActivePens) = 1;
        P32(g, GG_Special) = (u32)si;
        P16(g, GG_Type) = GTYP_GADTOOLS | GTYP_STRGADGET;
        P16(g, GG_Activation) = (u16)(GACT_RELVERIFY | GACT_STRINGEXTEND | (kind == INTEGER ? GACT_LONGINT : 0) |
                                  (c_GetTagData(0x80032010u, 0, (zu32 *)tags) & (GACT_STRINGCENTER | GACT_STRINGRIGHT)));   /* STRINGA_Justification */
        int oh = (s16)P16(g, GG_Height), ih = oh > 14 ? oh - 6 : 8;    /* (a line of text at least: 12 high has 2 above, 23.18) */
        t->total = (s16)oh, t->off = (s16)(oh > ih ? (oh - ih + 1) / 2 : 0);        /* the ridge's height and its room above */
        P16(g, GG_Left) = (u16)(P16(g, GG_Left) + 6), P16(g, GG_Top) = (u16)(P16(g, GG_Top) + t->off);
        P16(g, GG_Width) = (u16)(P16(g, GG_Width) - 12);
        P16(g, GG_Height) = (u16)ih;
        P16(g, GG_Flags) = GFLG_TABCYCLE;
        if (kind == INTEGER)
            strcpy((char *)P32(si, SI_Buffer), "0");
    }
    if (kind == SLIDER || kind == SCROLLER)
        t->vert = 0;
    setattrs(g, tags, 1);
    if (kind == SLIDER && t->fmt) {
        char lb[40];
        t->lw = (s16)(8 * level_text(g, lb, sizeof lb));
    }
    if (kind == LISTVIEW) {             /* whole rows, GTLV_ShowSelected's string gadget right under them (23.18) */
        u8 *st = gt_is((u8 *)t->lvstr) && X(t->lvstr)->kind == STRING ? (u8 *)t->lvstr : 0;
        int h = (s16)P16(g, GG_Height), sh = st ? X(st)->total : 0;
        if (st && P16(st, GG_Width) + 12 != P16(g, GG_Width)) {     /* not as wide as the list: refused, as there */
            t->mark = 0;
            zx_FreeMem((u32)g, GG_SIZEOF + sizeof(struct gtx) + extra + 4);
            return 0;
        }
        h = h - sh > 4 ? (h - sh - 4) / t->itemh * t->itemh + 4 : 4;
        P16(g, GG_Height) = (u16)h;
        t->lvstr = (u32)st;
        if (st) {
            P16(st, GG_Left) = (u16)(P16(g, GG_Left) + 6), P16(st, GG_Top) = (u16)(P16(g, GG_Top) + h + 3);
            lv_text(0, t);
        }
    }
    if (kind == MX) {                   /* the gadget covers every choice, a line of text and GTMX_Spacing apart */
        int h = P16(g, GG_Height);
        t->max = (s16)h, t->total = (s16)(h == 9 || h < 8 ? 8 : h);
        P16(g, GG_Height) = (u16)((t->n > 1 ? t->n - 1 : 0) * (t->total + t->off) + h);
    }
    /* AmigaOS's have an image here, and programs link their own to it (ReAction's preferences: 23.5); ours draws nothing */
    if (kind == BUTTON || kind == CHECKBOX || kind == CYCLE || kind == PALETTE || kind == MX) {
        P16(t->im, 4) = P16(g, GG_Width), P16(t->im, 6) = kind == MX ? (u16)t->max : P16(g, GG_Height);
        P32(g, GG_Render) = (u32)t->im;
    }
    P32(g, GG_Next) = 0;
    P32(prev, GG_Next) = (u32)g;
    return (u32)g;
}

/* FreeGadgets(gad a0) (-36): the list's gadgets made here */
void g_FreeGadgets(u8 *g)
{
    for (int n = 0; g && n < 4096; n++) {
        u8 *next = (u8 *)P32(g, GG_Next);
        if (gt_is(g) || generic(g)) {
            if (X(g)->tlen)
                zx_FreeMem((u32)X(g)->text, X(g)->tlen);
            u32 extra = X(g)->si ? SI_SIZEOF + SEX_SIZEOF + 2 * ((P16(X(g)->si, SI_MaxChars) + 3) & ~3u) : 0;
            X(g)->mark = 0;
            zx_FreeMem((u32)g, GG_SIZEOF + sizeof(struct gtx) + extra + 4);
        }
        g = next;
    }
}

/* GT_SetGadgetAttrsA(gad a0, win a1, req a2, tags a3) (-42): drawn again when it is in a window */
void g_GT_SetGadgetAttrsA(u8 *gad, u8 *w, u8 *req, const u32 *tags)
{
    if (!gt_is(gad))
        return;
    struct gw *g = gx_req_gw(w, req, gad);
    if (g && g->agad == gad && X(gad)->si)
        gx_gad_end(g);
    setattrs(gad, tags, 0);
    if (!g && X(gad)->kind == LISTVIEW)
        lv_text(0, X(gad));
    if (g) {
        gt_change = 1;
        gt_draw(g, gad);
        if (X(gad)->kind == LISTVIEW && c_GetTagData(GTLV_Selected, 0x10000, (zu32 *)tags) != 0x10000)
            lv_text(g, X(gad));
        gt_change = 0;
    }
}

/* GT_GetGadgetAttrsA(gad a0, win a1, req a2, tags a3) (-174): each tag's ti_Data a place for the value; the count */
u32 g_GT_GetGadgetAttrsA(u8 *gad, u8 *w, u8 *req, const u32 *tags)
{
    (void)w, (void)req;
    if (!gt_is(gad))
        return 0;
    struct gtx *t = X(gad);
    u32 n = 0;
    for (zu32 *tp = (zu32 *)tags, *ti; (ti = (zu32 *)c_NextTagItem(&tp));) {
        u32 *d = (u32 *)ti[1], v;
        switch (ti[0]) {
        case GA_Disabled: v = (P16(gad, GG_Flags) & GFLG_DISABLED) != 0; break;
        case GTCB_Checked: case GTCY_Active: case GTMX_Active: case GTSL_Level: case GTSC_Top: case GTLV_Top:
        case GTPA_Color: v = (u32)(s32)t->v; break;
        case GTNM_Number: v = (u32)t->num; break;
        case GTSL_Min: v = (u32)(s32)t->min; break;
        case GTSL_Max: v = (u32)(s32)t->max; break;
        case GTSC_Total: v = (u32)(s32)t->total; break;
        case GTSC_Visible: v = (u32)(s32)t->visible; break;
        case GTLV_Selected: v = (u32)(s32)t->min; break;
        case GTLV_Labels: v = (u32)t->list; break;
        case GTCY_Labels: case GTMX_Labels: v = (u32)t->labels; break;
        case GTTX_Text: v = (u32)t->text; break;
        case GTST_String: v = t->si ? P32(t->si, SI_Buffer) : 0; break;
        case GTIN_Number: v = t->si ? P32(t->si, SI_LongInt) : 0; break;
        default: continue;
        }
        if (d)
            *d = v;
        n++;
    }
    return n;
}

u32 g_GT_GetIMsg(u8 *port) { return c_GetMsg(port); }
void g_GT_ReplyIMsg(u8 *m)
{
    if (m && P8(m, ZO_Node_ln_Type) == NT_MESSAGE)      /* (PhoneWizard hands over its gtlayout handle: not a message) */
        c_ReplyMsg(m);
}
u32 g_GT_FilterIMsg(u8 *m) { return (u32)m; }
u32 g_GT_PostFilterIMsg(u8 *m) { return (u32)m; }
void g_GT_RefreshWindow(u8 *w, u8 *req)
{
    (void)req;
    struct gw *g = gx_gw_of(w);
    if (!g)
        return;
    for (u8 *q = (u8 *)P32(w, WD_FirstGadget); q; q = (u8 *)P32(q, GG_Next))
        if (gt_is(q))                   /* (GadTools' own only, as on Kickstart 3.1) */
            gt_draw(g, q);
}
void g_GT_BeginRefresh(u8 *w) { (void)w; }
void g_GT_EndRefresh(u8 *w, u16 done) { (void)w, (void)done; }

/* DrawBevelBoxA(rport a0, left d0, top d1, width d2, height d3, tags a1) (-120): a raised or recessed box; GTBB_Scale's
 * place in the design font's cells (as NG_GRIDLAYOUT's), GTBB_FrameType's ridge (a string gadget's double edge) and
 * V47's context frame: a groove with its headline in the middle of the top line (23.2) */
#define GTBB_FrameType (GT_TB + 77)
#define GTBB_Scale (GT_TB + 92)
#define GTBB_Headline (GT_TB + 93)
#define GTBB_HeadlinePen (GT_TB + 94)
#define GTBB_HeadlineFont (GT_TB + 95)
#define GT_VisualInfo (GT_TB + 52)
#define BBFT_RIDGE 2
#define BBFT_ICONDROPBOX 3
#define BBFT_CTXTFRAME 7
u32 g_ScaleGadgetRectA(u8 *ng, const u32 *tags);
void g_RectFill(u8 *rp, s16 x0, s16 y0, s16 x1, s16 y1);
u32 g_Text(u8 *rp, const u8 *str, u16 n);
u32 g_OpenFont(const u8 *ta);
void g_DrawBevelBoxA(u8 *rp, s16 x, s16 y, s16 w, s16 h, const u32 *tags)
{
    if (!rp)
        return;
#define BBT(t, d) c_GetTagData((t), (d), (zu32 *)tags)
    u8 *vi = (u8 *)BBT(GT_VisualInfo, 0);
    if (BBT(GTBB_Scale, 0)) {
        u8 ng[30];
        memset(ng, 0, sizeof ng);
        P16(ng, 0) = (u16)x, P16(ng, 2) = (u16)y, P16(ng, 4) = (u16)w, P16(ng, 6) = (u16)h;
        P32(ng, 18) = 0x80, P32(ng, 22) = (u32)vi;
        g_ScaleGadgetRectA(ng, 0);
        x = S16(ng, 0), y = S16(ng, 2), w = S16(ng, 4), h = S16(ng, 6);
    }
    u8 fg = P8(rp, RP_FgPen), md = P8(rp, RP_DrawMode);
    u32 type = BBT(GTBB_FrameType, 1), rec = BBT(GTBB_Recessed, 0) != 0;
    if (type == BBFT_CTXTFRAME)
        rec = !rec;                     /* (a groove unless it asks for the other) */
    gx_bevel(rp, x, y, w, h, (int)rec);
    if ((type == BBFT_RIDGE || type == BBFT_CTXTFRAME) && w > 4 && h > 2)
        gx_bevel(rp, x + 1 + (type == BBFT_RIDGE), y + 1, w - 2 - 2 * (type == BBFT_RIDGE), h - 2, !rec);
    else if (type == BBFT_ICONDROPBOX && w > 12 && h > 6)
        gx_bevel(rp, x + 4, y + 2, w - 8, h - 4, !rec);
    gx_drew(rp, x, y, x + w, y + h);
    const char *t = type == BBFT_CTXTFRAME ? (const char *)BBT(GTBB_Headline, 0) : 0;
    if (t && *t) {
        const u16 *pens = vi && P32(vi, 4) ? (const u16 *)P32(P32(vi, 4), 4) : gx_pens;
        u8 *ta = (u8 *)BBT(GTBB_HeadlineFont, 0), *old = (u8 *)P32(rp, RP_Font), *f = ta ? (u8 *)g_OpenFont(ta) : 0;
        s16 px = S16(rp, RP_cp_x), py = S16(rp, RP_cp_y);
        if (f)
            c_SetFont(rp, f);
        u32 n = strlen(t);
        s32 tw = c_TextLength(rp, t, n), ys = P16(rp, 58), tx = x + (w - tw) / 2, ty = y + 1 - ys / 2;
        if (tw + 8 <= w) {
            P8(rp, RP_DrawMode) = 1;
            c_SetAPen(rp, pens[7]);
            g_RectFill(rp, tx - 4, y, tx + tw + 3, y + 1);
            P8(rp, RP_DrawMode) = 0;
            c_SetAPen(rp, BBT(GTBB_HeadlinePen, pens[8]) & 0xFF);
            c_Move(rp, (u32)tx, (u32)(ty + P16(rp, 62)));
            g_Text(rp, (const u8 *)t, n);
        }
        if (f)
            c_SetFont(rp, old), c_CloseFont(f);
        S16(rp, RP_cp_x) = px, S16(rp, RP_cp_y) = py;
    }
#undef BBT
    P8(rp, RP_FgPen) = fg, P8(rp, RP_DrawMode) = md;
}

#define VI_BYTES 16
/* GetVisualInfoA(screen a0, tags a1) (-126): the screen and its DrawInfo; FreeVisualInfo (-132) */
u32 g_GetVisualInfoA(u8 *s, const u32 *tags)
{
    (void)tags;
    extern u32 g_GetScreenDrawInfo(u8 *s);
    u32 *v = (u32 *)gx_alloc(VI_BYTES, MEMF_PUBLIC | MEMF_CLEAR);
    if (v) {
        v[0] = (u32)s, v[1] = g_GetScreenDrawInfo(s);
        v[2] = 8u << 16 | 8;            /* NG_GRIDLAYOUT's cell and corner (g47.c, SetDesignFontA) */
        if (s)
            v[3] = (u32)P8(s, SC_WBorLeft) << 16 | (P8(s, SC_WBorTop) + (P32(s, SC_Font) ? P16(P32(s, SC_Font), 4) : 8) + 1u);
    }
    return (u32)v;
}
void g_FreeVisualInfo(u8 *v) { if (v) zx_FreeMem((u32)v, VI_BYTES); }

/* ---- menus: CreateMenusA(newmenu a0, tags a1) (-48), FreeMenus (-54), LayoutMenusA (-66), LayoutMenuItemsA (-60).
 * NewMenu: nm_Type 0 (NM_TITLE 1, NM_ITEM 2, NM_SUB 3, MENU_IMAGE 0x80, NM_IGNORE 0x40, NM_END 0), nm_Label 2
 * (NM_BARLABEL -1), nm_CommKey 6, nm_Flags 10, nm_MutualExclude 12, nm_UserData 16; 20 bytes. Each Menu and MenuItem
 * has its user data behind it (GTMENU_USERDATA), an item its IntuiText after that. ---- */
#define ZMNU 0x5A4D4E55u                /* "ZMNU" */
#define NMI_BYTES (MI_SIZEOF + 4 + IT_SIZEOF)
static u8 *mnew(u32 size)
{
    u8 *m = (u8 *)gx_alloc(size + 4, MEMF_PUBLIC | MEMF_CLEAR);
    if (m)
        P32(m, size) = ZMNU;
    return m;
}
u32 g_CreateMenusA(const u8 *nm, const u32 *tags)
{
    (void)tags;
    u8 *first = 0, *menu = 0, *item = 0, *sub = 0, *lastm = 0, *lasti = 0, *lasts = 0;
    for (int k = 0; nm && k < 2048; k++, nm += 20) {
        u8 type = P8(nm, 0);
        if (type == 0)
            break;
        if (type & 0x40)
            continue;
        const char *lab = (const char *)P32(nm, 2), *key = (const char *)P32(nm, 6);
        u16 fl = P16(nm, 10);
        if (type == 1) {
            u8 *m = mnew(MU_SIZEOF + 4);
            if (!m)
                return (u32)first;
            P32(m, MU_Name) = (u32)lab;
            P16(m, MU_Flags) = (u16)(MENUENABLED & ~fl);    /* NM_MENUDISABLED: the sense inverted */
            P32(m, MU_SIZEOF) = P32(nm, 16);         /* GTMENU_USERDATA: right after the Menu */
            if (lastm)
                P32(lastm, MU_Next) = (u32)m;
            else
                first = m;
            lastm = menu = m;
            lasti = item = 0;
            continue;
        }
        if (!menu)
            continue;
        u8 *it = mnew(NMI_BYTES);
        if (!it)
            return (u32)first;
        u8 *itx = it + MI_SIZEOF + 4;
        P32(it, MI_SIZEOF) = P32(nm, 16);           /* GTMENUITEM_USERDATA: right after the item */
        P32(it, MI_Exclude) = P32(nm, 12);
        u16 f = (u16)(ITEMENABLED | (fl & (CHECKIT | MENUTOGGLE | CHECKED | COMMSEQ)));
        if (fl & ITEMENABLED)
            f &= (u16)~ITEMENABLED;     /* NM_ITEMDISABLED */
        if (lab != (const char *)-1 && !(type & 0x80)) {
            P8(itx, IT_FrontPen) = (u8)gx_pens[9];
            P8(itx, IT_DrawMode) = 1;
            P32(itx, IT_Text) = (u32)lab;
            P32(it, MI_Fill) = (u32)itx;
            f |= ITEMTEXT;
        } else if (type & 0x80)
            P32(it, MI_Fill) = (u32)lab;            /* an image */
        else
            f &= (u16)~ITEMENABLED;     /* a bar */
        f &= (u16)~COMMSEQ;
        if (key && !(fl & COMMSEQ)) {   /* (NM_COMMANDSTRING: a text to show, not a key: no shortcut here) */
            P8(it, MI_Command) = (u8)key[0];
            f |= COMMSEQ;
        }
        P16(it, MI_Flags) = f;
        if ((type & 0x7F) == 2) {
            if (lasti)
                P32(lasti, MI_Next) = (u32)it;
            else
                P32(menu, MU_First) = (u32)it;
            lasti = item = it;
            lasts = sub = 0;
        } else if ((type & 0x7F) == 3 && item) {
            if (lasts)
                P32(lasts, MI_Next) = (u32)it;
            else
                P32(item, MI_Sub) = (u32)it;
            lasts = sub = it;
        } else {                        /* a sub-item without its item, a type unknown: not kept */
            P32(it, NMI_BYTES) = 0;
            zx_FreeMem((u32)it, NMI_BYTES + 4);
        }
    }
    (void)sub;
    return (u32)first;
}
static void free_items(u8 *it)
{
    for (int n = 0; it && n < 4096; n++) {
        u8 *nx = (u8 *)P32(it, MI_Next);
        if (P32(it, NMI_BYTES) == ZMNU) {
            free_items((u8 *)P32(it, MI_Sub));
            P32(it, NMI_BYTES) = 0;
            zx_FreeMem((u32)it, NMI_BYTES + 4);
        }
        it = nx;
    }
}
void g_FreeMenus(u8 *m)
{
    for (int n = 0; m && n < 64; n++) {
        u8 *nx = (u8 *)P32(m, MU_Next);
        free_items((u8 *)P32(m, MU_First));
        if (P32(m, MU_SIZEOF + 4) == ZMNU) {
            P32(m, MU_SIZEOF + 4) = 0;
            zx_FreeMem((u32)m, MU_SIZEOF + 8);
        }
        m = nx;
    }
}
/* the places Intuition would draw them at (the bar draws them; programs read Width and Height now and then) */
static void lay_items(u8 *it)
{
    int y = 0;
    for (int n = 0; it && n < 64; n++, it = (u8 *)P32(it, MI_Next)) {
        u8 *itx = (u8 *)P32(it, MI_Fill);
        const char *t = (P16(it, MI_Flags) & ITEMTEXT) && itx ? (const char *)P32(itx, IT_Text) : 0;
        S16(it, MI_Top) = (s16)y, S16(it, MI_Left) = 0;
        S16(it, MI_Width) = (s16)(t ? (int)strlen(t) * 8 + 40 : 80), S16(it, MI_Height) = 9;
        y += 9;
        lay_items((u8 *)P32(it, MI_Sub));
    }
}
u32 g_LayoutMenuItemsA(u8 *it, u8 *vi, const u32 *tags) { (void)vi, (void)tags; lay_items(it); return 1; }
u32 g_LayoutMenusA(u8 *m, u8 *vi, const u32 *tags)
{
    (void)vi, (void)tags;
    int x = 0;
    for (int n = 0; m && n < 64; n++, m = (u8 *)P32(m, MU_Next)) {
        const char *t = (const char *)P32(m, MU_Name);
        S16(m, MU_Left) = (s16)x, S16(m, MU_Width) = (s16)(t ? (int)strlen(t) * 8 + 8 : 8);
        x += S16(m, MU_Width);
        lay_items((u8 *)P32(m, MU_First));
    }
    return 1;
}
