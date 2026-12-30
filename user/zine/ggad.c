/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's Intuition gadgets (DESIGN D57, docs/d57-zine-guest.md 13.3): a window's gadget list, drawn into
 * its canvas (borders, images, IntuiTexts, the highlights, the ghosting of disabled ones), and the input that works
 * them: boolean gadgets (toggles, GADGETDOWN, GADGETUP when let go over them), proportional gadgets (the knob dragged,
 * the container clicked a page) and string gadgets (editing, Return, Tab). GadTools' gadgets are real Gadgets whose
 * kind ggt.c draws and answers. Written from the RKRM's intuition autodocs and Libraries manual (behaviour) and the
 * NDK's names and numbers. */
#include "guest.h"
#include "../../display/display.h"
#include "bprop.h"

#define AM_BOOL 1
#define AM_PROP 2
#define AM_STR 3
#define AM_GT 4
#define AM_CUST 5                       /* a BOOPSI gadget (GTYP_CUSTOMGADGET) is active (16.4) */
#define GM_HITTEST 0
#define GM_RENDER 1
#define GM_GOACTIVE 2
#define GM_HANDLEINPUT 3
#define GM_GOINACTIVE 4
#define GM_LAYOUT 6
#define GMR_GADGETHIT 4
#define GMR_NOREUSE 2
#define GMR_REUSE 4
#define GMR_VERIFY 8
#define GMR_NEXTACTIVE 0x10
#define GMR_PREVACTIVE 0x20
#define GFLG_REL 0x4078                 /* RELBOTTOM, RELRIGHT, RELWIDTH, RELHEIGHT, RELSPECIAL: any gets GM_LAYOUT */
#define GACT_BORDERS 0x00F0             /* GACT_RIGHT/LEFT/TOP/BOTTOMBORDER */
#define IECLASS_RAWKEY 1
#define IECLASS_RAWMOUSE 2
#define IECLASS_TIMER 6
#define GI_SIZE 58
#define SHINE GWPEN(g, 3)
#define SHADOW GWPEN(g, 4)
#define BGPEN GWPEN(g, 7)
#define TEXTP GWPEN(g, 2)
#define FILLP GWPEN(g, 5)

static int gtype(const u8 *gad) { return P16(gad, GG_Type) & GTYP_GTYPEMASK; }

/* a gadget's box in the window, its edges relative to the window's right and bottom where its flags say */
void gx_gad_box(struct gw *g, const u8 *gad, int *x, int *y, int *w, int *h)
{
    u16 f = P16(gad, GG_Flags);
    int ox = 0, oy = 0, cw = g->cw, ch = g->ch;
    if (g->ilayer && !(P16(gad, GG_Type) & 0x2000)) {  /* a GZZ window: the inside's, unless GTYP_GZZGADGET (14.3) */
        ox = S16(g->ilayer, LY_MinX), oy = S16(g->ilayer, LY_MinX + 2);
        cw = S16(g->ilayer, LY_MinX + 4) - ox + 1, ch = S16(g->ilayer, LY_MinX + 6) - oy + 1;
    }
    *x = ox + S16(gad, GG_Left) + (f & GFLG_RELRIGHT ? cw - 1 : 0);
    *y = oy + S16(gad, GG_Top) + (f & GFLG_RELBOTTOM ? ch - 1 : 0);
    *w = S16(gad, GG_Width) + (f & GFLG_RELWIDTH ? cw : 0);
    *h = S16(gad, GG_Height) + (f & GFLG_RELHEIGHT ? ch : 0);
}

static void fillr(u8 *rp, int pen, int x0, int y0, int x1, int y1)
{
    if (x1 < x0 || y1 < y0)
        return;
    P8(rp, RP_DrawMode) = 1;
    c_SetAPen(rp, (u32)pen);
    c_RectFill(rp, x0, y0, x1, y1);
}
static void line(u8 *rp, int pen, int x0, int y0, int x1, int y1) { zd_line(rp, x0, y0, x1, y1, (u8)pen, 1); }

/* a GadTools bevel: two pixels wide at the sides, one at the top and bottom; raised (light top left) or recessed */
void gx_bevel(u8 *rp, int x, int y, int w, int h, int recessed)
{
    struct gw *g = gx_gw_rp(rp);        /* (its screen's pens) */
    int a = recessed ? SHADOW : SHINE, b = recessed ? SHINE : SHADOW;
    if (w < 4 || h < 2)
        return;
    line(rp, a, x, y, x + w - 2, y);
    line(rp, a, x, y, x, y + h - 1);
    line(rp, a, x + 1, y, x + 1, y + h - 2);
    line(rp, b, x + 1, y + h - 1, x + w - 1, y + h - 1);
    line(rp, b, x + w - 1, y, x + w - 1, y + h - 1);
    line(rp, b, x + w - 2, y + 1, x + w - 2, y + h - 1);
}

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

static void complement(u8 *rp, int x0, int y0, int x1, int y1)
{
    P8(rp, RP_DrawMode) = 2;            /* COMPLEMENT */
    c_RectFill(rp, x0, y0, x1, y1);
    P8(rp, RP_DrawMode) = 1;
}

/* a disabled gadget: a dot pattern in the shadow pen over it (Intuition's ghosting) */
static void ghost(u8 *rp, int x, int y, int w, int h)
{
    struct gw *g = gx_gw_rp(rp);
    P8(rp, RP_FgPen) = (u8)SHADOW;
    P8(rp, RP_DrawMode) = 1;
    for (int yy = 0; yy < h; yy++)
        for (int xx = (yy & 1) * 2; xx < w; xx += 4)
            c_WritePixel(rp, x + xx, y + yy);
}

/* ---- string gadgets ---- */
static void str_scroll(u8 *si, int chars)
{
    int pos = P16(si, SI_BufferPos), disp = P16(si, SI_DispPos);
    if (chars < 1)
        chars = 1;
    if (pos < disp)
        disp = pos;
    if (pos >= disp + chars)
        disp = pos - chars + 1;
    P16(si, SI_DispPos) = (u16)disp;
    P16(si, SI_DispCount) = (u16)chars;
}
void gx_str_draw(struct gw *g, u8 *gad)
{
    u8 *si = (u8 *)P32(gad, GG_Special), *rp = gx_rp(g);
    int x, y, w, h;
    gx_gad_box(g, gad, &x, &y, &w, &h);
    if (!si || w <= 0 || h <= 0)
        return;
    char *buf = (char *)P32(si, SI_Buffer);
    int chars = w / 8, n = buf ? (int)strlen(buf) : 0, act = g->agad == gad;
    str_scroll(si, chars);
    int disp = P16(si, SI_DispPos), pos = P16(si, SI_BufferPos);
    /* (23.19) Intuition's own: the text at the gadget's top whatever its height, whole characters and one line cleared;
     * GadTools' in the middle of a cleared box */
    int gt = P16(gad, GG_Type) & 0x100, ty = gt ? y + (h - 8) / 2 : y;
    int fg = gt ? TEXTP : 1, bg = gt ? BGPEN : 0;       /* Intuition's: pens 1 and 0, whatever the screen's are (25.2, measured) */
    fillr(rp, bg, x, y, x + (gt ? w : chars * 8) - 1, y + (gt ? h : 8) - 1);
    P8(rp, RP_FgPen) = (u8)fg, P8(rp, RP_BgPen) = (u8)bg, P8(rp, RP_DrawMode) = 1;
    if (n > disp) {
        int k = n - disp < chars ? n - disp : chars;
        c_Move(rp, (u32)x, (u32)(ty + 6));
        c_Text(rp, (const u8 *)buf + disp, (u32)k);
    }
    if (act && pos - disp < chars)      /* the cursor: the character under it in reverse */
        complement(rp, x + (pos - disp) * 8, ty, x + (pos - disp) * 8 + 7, ty + 7);
    if (P16(gad, GG_Flags) & GFLG_DISABLED)
        ghost(rp, x, y, w, h);
    gx_gdirty(g, x, y, x + w, y + (h > 8 ? h : 8));
}

static void str_start(struct gw *g, u8 *gad, int px)
{
    u8 *si = (u8 *)P32(gad, GG_Special);
    if (!si || !P32(si, SI_Buffer))
        return;
    char *buf = (char *)P32(si, SI_Buffer), *undo = (char *)P32(si, SI_Undo);
    u32 max = P16(si, SI_MaxChars);
    if (max)
        buf[max - 1] = 0;
    int n = (int)strlen(buf), x, y, w, h;
    if (undo && undo != buf && max) {   /* the undo buffer is MaxChars long too */
        memcpy(undo, buf, (u32)n + 1);
    }
    gx_gad_box(g, gad, &x, &y, &w, &h);
    int pos = px < 0 ? P16(si, SI_BufferPos) : P16(si, SI_DispPos) + (px - x) / 8;
    P16(si, SI_BufferPos) = (u16)(pos < 0 ? 0 : pos > n ? n : pos);
    P16(si, SI_NumChars) = (u16)n;
    g->agad = gad;
    g->amode = AM_STR;
    P16(gad, GG_Flags) |= GFLG_SELECTED;
    gx_str_draw(g, gad);
}

static s32 str_long(const char *b)
{
    int neg = 0;
    s32 v = 0;
    while (*b == ' ')
        b++;
    if (*b == '-' || *b == '+')
        neg = *b++ == '-';
    while (*b >= '0' && *b <= '9')
        v = v * 10 + (*b++ - '0');
    return neg ? -v : v;
}

static void str_end(struct gw *g, int msg, u32 code, u32 qual)
{
    u8 *gad = g->agad, *si = gad ? (u8 *)P32(gad, GG_Special) : 0;
    g->agad = 0;
    g->amode = 0;
    if (!gad)
        return;
    P16(gad, GG_Flags) &= ~GFLG_SELECTED;
    if (si && (P16(gad, GG_Activation) & GACT_LONGINT) && P32(si, SI_Buffer))
        P32(si, SI_LongInt) = (u32)str_long((const char *)P32(si, SI_Buffer));
    gx_str_draw(g, gad);
    if (!msg)
        return;
    if (gt_is(gad))
        gt_strdone(g, gad, code, qual);
    else if (P16(gad, GG_Activation) & GACT_RELVERIFY)
        gx_post(g, IDCMP_GADGETUP, code, qual, (u32)gad);
}
static void cg_abort(struct gw *g);
static u32 cg_input(struct gw *g, u8 *gad, u32 method, u32 cls, u32 code, u32 qual, int px, int py);
static int gad_activate(struct gw *g, u8 *gad);
void gx_gad_end(struct gw *g)
{
    if (g->agad && g->amode == AM_STR)
        str_end(g, 0, 0, 0);
    cg_abort(g);
}

/* the next (or previous) string or custom gadget with GFLG_TABCYCLE after gad */
static u8 *tab_next(struct gw *g, u8 *gad, int back)
{
    u8 *list[64], *first = (u8 *)P32(g->w, WD_FirstGadget);
    int n = 0, me = -1;
    for (u8 *q = first; q && n < 64; q = (u8 *)P32(q, GG_Next)) {
        if (q == gad)
            me = n;
        if ((gtype(q) == GTYP_STRGADGET || gtype(q) == GTYP_CUSTOMGADGET) && (P16(q, GG_Flags) & GFLG_TABCYCLE) &&
            !(P16(q, GG_Flags) & GFLG_DISABLED))
            list[n++] = q;
        else if (q == gad)
            list[n++] = q;
    }
    if (me < 0 || n < 2)
        return 0;
    return list[(me + (back ? n - 1 : 1)) % n];
}

int gx_gad_key(struct gw *g, u32 code, u32 ch, u32 qual)
{
    if (g->agad && g->amode == AM_CUST) {      /* a BOOPSI gadget takes the keys while it is active (strgclass); one
                                                 * that ends with GMR_REUSE gives the key to the window (17.7) */
        u32 r = cg_input(g, g->agad, GM_HANDLEINPUT, IECLASS_RAWKEY, code, qual, S16(g->w, WD_MouseX), S16(g->w, WD_MouseY));
        return !(r & GMR_REUSE);
    }
    if (!g->agad || g->amode != AM_STR)
        return 0;
    if (code & 0x80)
        return 1;                       /* its key-ups too */
    u8 *gad = g->agad, *si = (u8 *)P32(gad, GG_Special);
    char *buf = (char *)P32(si, SI_Buffer), *undo = (char *)P32(si, SI_Undo);
    int max = P16(si, SI_MaxChars);
    if (max < 1)
        return 1;
    buf[max - 1] = 0;                   /* (the program's buffer may have changed under it) */
    int n = (int)strlen(buf), pos = P16(si, SI_BufferPos);
    if (pos > n)
        pos = n;
    int shift = (qual & (GQ_LSHIFT | GQ_RSHIFT)) != 0;
    if (code == 0x44 || code == 0x43) { /* Return, Enter */
        str_end(g, 1, 0, qual);
        return 1;
    }
    if (code == 0x42) {                 /* Tab: the next string gadget, or the end */
        u8 *nx = (P16(gad, GG_Flags) & GFLG_TABCYCLE) ? tab_next(g, gad, shift) : 0;
        str_end(g, 1, 9, qual);
        if (nx && !g->agad)
            gad_activate(g, nx);
        return 1;
    }
    if (code == 0x45) {                 /* Esc: the edit undone, the gadget left, and the key given to the window
                                         * as VANILLAKEY 27 when it asks (15.15: a requester's Esc cancels it) */
        if (undo && undo != buf)
            strcpy(buf, undo);
        str_end(g, 0, 0, qual);
        gx_post(g, IDCMP_VANILLAKEY, 27, qual, 0);
        return 1;
    }
    if (qual & GQ_RAMIGA) {
        if (ch == 'x' || ch == 'X')
            buf[0] = 0, pos = 0;
        else if ((ch == 'q' || ch == 'Q') && undo && undo != buf) {
            strcpy(buf, undo);
            pos = (int)strlen(buf);
        } else
            return 1;
    } else if (code == 0x4F)            /* Left (Shift: the start) */
        pos = shift ? 0 : pos > 0 ? pos - 1 : 0;
    else if (code == 0x4E)
        pos = shift ? n : pos < n ? pos + 1 : n;
    else if (code == 0x41) {            /* Backspace (Shift: to the start) */
        int from = shift ? 0 : pos - 1;
        if (from >= 0 && pos > 0) {
            memmove(buf + from, buf + pos, (u32)(n - pos + 1));
            pos = from;
        }
    } else if (code == 0x46) {          /* Del (Shift: to the end) */
        if (pos < n) {
            if (shift)
                buf[pos] = 0;
            else
                memmove(buf + pos, buf + pos + 1, (u32)(n - pos));
        }
    } else if (ch >= 32 && ch != 127 && ch < 256) {
        if ((P16(gad, GG_Activation) & GACT_LONGINT) && !((ch >= '0' && ch <= '9') || ch == '-' || ch == '+'))
            return 1;
        if (n + 1 < max) {
            memmove(buf + pos + 1, buf + pos, (u32)(n - pos + 1));
            buf[pos++] = (char)ch;
        }
    } else
        return 1;
    P16(si, SI_BufferPos) = (u16)pos;
    P16(si, SI_NumChars) = (u16)strlen(buf);
    gx_str_draw(g, gad);
    return 1;
}

/* ---- proportional gadgets ---- */
/* the inside, as Kickstart 3.1 measures it: 4,2 in from the frame's corner, 1,1 with the 2.0 look, all of it without a
 * frame; Intuition writes it into the PropInfo */
static void prop_inner(struct gw *g, u8 *gad, int *x, int *y, int *w, int *h)
{
    u8 *pi = (u8 *)P32(gad, GG_Special);
    gx_gad_box(g, gad, x, y, w, h);
    if (!pi)
        return;
    u16 f = P16(pi, PI_Flags);
    int bx = f & PROPBORDERLESS ? 0 : f & PROPNEWLOOK ? 1 : 4, by = f & PROPBORDERLESS ? 0 : f & PROPNEWLOOK ? 1 : 2;
    P16(pi, PI_CWidth) = (u16)*w, P16(pi, PI_CHeight) = (u16)*h;
    P16(pi, PI_LeftBorder) = (u16)bx, P16(pi, PI_TopBorder) = (u16)by;
    P16(pi, PI_HPotRes) = zp_page(P16(pi, PI_HBody)), P16(pi, PI_VPotRes) = zp_page(P16(pi, PI_VBody));
    *x += bx, *y += by, *w -= 2 * bx, *h -= 2 * by;
}
/* the knob's place. Intuition keeps it in the gadget's Image, relative to the inside: an AUTOKNOB's whole, a program's
 * own picture only along the ways it moves (its size, and its place along the other, are the program's) */
static void prop_knob(struct gw *g, u8 *gad, int *kx, int *ky, int *kw, int *kh)
{
    u8 *pi = (u8 *)P32(gad, GG_Special), *im = (u8 *)P32(gad, GG_Render);
    int x, y, w, h, own;
    prop_inner(g, gad, &x, &y, &w, &h);
    u16 f = P16(pi, PI_Flags);
    if (im && !c_TypeOfMem((u32)im))
        im = 0;
    own = im && !(f & AUTOKNOB);
    int ox = own ? S16(im, 0) : 0, oy = own ? S16(im, 2) : 0;
    *kw = own ? S16(im, 4) : w, *kh = own ? S16(im, 6) : h;
    if (f & FREEHORIZ) {
        if (own)
            ox = zp_off(w, *kw, P16(pi, PI_HPot));
        else
            zp_knob(w, P16(pi, PI_HBody), P16(pi, PI_HPot), &ox, kw);
    }
    if (f & FREEVERT) {
        if (own)
            oy = zp_off(h, *kh, P16(pi, PI_VPot));
        else
            zp_knob(h, P16(pi, PI_VBody), P16(pi, PI_VPot), &oy, kh);
    }
    if (im) {
        P16(im, 0) = (u16)ox, P16(im, 2) = (u16)oy;
        if (!own)
            P16(im, 4) = (u16)*kw, P16(im, 6) = (u16)*kh;
    }
    *kx = x + ox, *ky = y + oy;
}
static int in_border(struct gw *g, u8 *q);
static void patr(u8 *rp, int pen, int x0, int y0, int x1, int y1) { c_SetAPen(rp, (u32)pen), c_RectFillPat(rp, x0, y0, x1, y1); }
#define BS_FILL(rp, pen, x0, y0, x1, y1) fillr(rp, (int)(pen), x0, y0, x1, y1)
#define BS_PAT(rp, pen, x0, y0, x1, y1) patr(rp, (int)(pen), x0, y0, x1, y1)
#include "bscroll.h"
static void prop_draw(struct gw *g, u8 *gad)
{
    u8 *pi = (u8 *)P32(gad, GG_Special), *rp = gx_rp(g);
    int x, y, w, h, kx, ky, kw, kh;
    if (!pi)
        return;
    gx_gad_box(g, gad, &x, &y, &w, &h);
    /* (23.3) in a window's border the bar has the border's colour, its knob too, light while held; elsewhere always light */
    u16 f = P16(pi, PI_Flags);
    int ix, iy, iw, ih, bord = in_border(g, gad), hit = (f & KNOBHIT) != 0;
    int back = bord && (P32(g->w, WD_Flags) & 0x2000) ? FILLP : BGPEN;      /* WFLG_WINDOWACTIVE */
    prop_inner(g, gad, &ix, &iy, &iw, &ih);
    prop_knob(g, gad, &kx, &ky, &kw, &kh);
    if (!(f & AUTOKNOB))
        kx = ix, ky = iy, kw = kh = 0;  /* (the program's own picture, below) */
    int o[4] = { x, y, w, h }, k[4] = { kx, ky, kw, kh };
    bs_prop(rp, (f & PROPNEWLOOK ? BS_NEW : 0) | (f & PROPBORDERLESS ? 0 : BS_FRAME) | (f & FREEVERT ? BS_VERT : 0) | (hit ? BS_HELD : 0),
            o, k, (u32)SHINE, f & PROPNEWLOOK ? (u32)SHADOW : P8(g->w, WD_BlockPen),    /* (23.19) the old look: the window's pens */
            f & PROPNEWLOOK ? (u32)back : P8(g->w, WD_DetailPen), (u32)(bord && !hit ? back : SHINE));
    if (!(f & AUTOKNOB) && P32(gad, GG_Render))
        gx_image(rp, (const u8 *)P32(gad, GG_Render), ix, iy);        /* its place is in it */
    gx_gdirty(g, x, y, x + w, y + h);
}
/* ---- BOOPSI gadgets (16.4): Intuition's side; the methods sent through the gadget's class ---- */

/* a GadgetInfo for gad in w (the NDK's cghooks.h): the domain the whole window, or a GimmeZeroZero window's inside
 * for its inside's gadgets, with its RastPort and layer */
int gx_ginfo(u8 *w, u8 *req, u8 *gad, u8 *gi)
{
    struct gw *g = gx_req_gw(w, req, gad);
    if (!g || !gi)
        return 0;
    if (g->parent)                      /* a requester's gadget: the window it is on, the Requester (23.28) */
        w = g->parent->w, req = g->req;
    memset(gi, 0, GI_SIZE);
    u8 *rp = g->rp, *ly = g->layer;
    s16 d[4] = { 0, 0, (s16)g->cw, (s16)g->ch };
    if (g->ilayer && gad && !(P16(gad, GG_Type) & 0x2000)) {        /* GTYP_GZZGADGET: the border's */
        rp = g->irp, ly = g->ilayer;
        d[0] = S16(ly, LY_MinX), d[1] = S16(ly, LY_MinX + 2);
        d[2] = (s16)(S16(ly, LY_MinX + 4) - d[0] + 1), d[3] = (s16)(S16(ly, LY_MinX + 6) - d[1] + 1);
    }
    P32(gi, 0) = P32(w, WD_WScreen), P32(gi, 4) = (u32)w, P32(gi, 8) = (u32)req;
    P32(gi, 12) = (u32)rp, P32(gi, 16) = (u32)ly;
    memcpy(gi + 20, d, 8);
    P8(gi, 28) = P8(w, WD_DetailPen), P8(gi, 29) = P8(w, WD_BlockPen);
    P32(gi, 30) = (u32)g->dri;
    return 1;
}
/* the GadgetInfo, the InputEvent and GM_RENDER's RastPort (a copy of the window's, so its pens stay the program's):
 * in the guest's arenas, where the shared code's pointer checks (TypeOfMem: RawKeyConvert's) accept them; one set a
 * level, so a method that sends another (a notification drawing a second gadget) does not change the first's */
#define CG_LEVELS 4
#define CG_SET (GI_SIZE + 2 + 24 + RP_SIZEOF)
static u8 *cg_mem;
static int cg_lv;
static u8 *cg_enter(void)               /* the next level's set (gi; ie at +60; rp at +84), 0 when out of them */
{
    if (!cg_mem && !(cg_mem = (u8 *)gx_alloc(CG_SET * CG_LEVELS, MEMF_PUBLIC | MEMF_CLEAR)))
        return 0;
    if (cg_lv >= CG_LEVELS) {
        static int said;
        if (!said++)
            gx_say("BOOPSI gadgets' methods nested more than %d deep: the deeper ones not sent", CG_LEVELS);
        return 0;
    }
    return cg_mem + CG_SET * (u32)cg_lv++;
}
#define CG_IE(set) ((set) + GI_SIZE + 2)
#define CG_RP(set) ((set) + GI_SIZE + 2 + 24)
static void cg_render(struct gw *g, u8 *gad, u32 how)
{
    u8 *set = cg_enter();
    if (!set)
        return;
    gx_ginfo(g->w, 0, gad, set);
    u8 *rp = CG_RP(set);                /* as Intuition's (22.19, measured on 3.1): JAM1, pens 1 and 0, no pattern */
    memcpy(rp, (u8 *)P32(set, 12), RP_SIZEOF);
    P32(rp, 8) = 0, P32(rp, RP_Mask) = 0xFF010001, P32(rp, RP_DrawMode) = 0x00000F00;
    P16(rp, 32) = 1, P16(rp, RP_LinePtrn) = 0xFFFF;
    u32 m[4] = { GM_RENDER, (u32)set, (u32)rp, how };
    gx_dometh(gad, m);
    cg_lv--;
}
static int cg_hit(struct gw *g, u8 *gad, int px, int py)
{
    int x, y, w, h;
    u8 *set = cg_enter();
    if (!set)
        return 0;
    gx_gad_box(g, gad, &x, &y, &w, &h);
    gx_ginfo(g->w, 0, gad, set);
    u32 m[3] = { GM_HITTEST, (u32)set, (u32)((px - x) & 0xFFFF) << 16 | (u32)((py - y) & 0xFFFF) };
    int r = gx_dometh(gad, m) == GMR_GADGETHIT;
    cg_lv--;
    return r;
}
static void cg_inactive(struct gw *g, u8 *gad, u32 abort)
{
    u8 *set = cg_enter();
    if (!set)
        return;
    gx_ginfo(g->w, 0, gad, set);
    u32 m[3] = { GM_GOINACTIVE, (u32)set, abort };
    gx_dometh(gad, m);
    cg_lv--;
}
/* GM_GOACTIVE or GM_HANDLEINPUT with one input event (none: cls 0, ActivateGadget's and the TAB cycle's GM_GOACTIVE);
 * the gadget's answer (GMR_*) acted on: it stays active (0 back), or it ends (GMR_NOREUSE, GMR_REUSE, GMR_NEXTACTIVE,
 * GMR_PREVACTIVE; with GMR_VERIFY IDCMP_GADGETUP with its termination code), gets GM_GOINACTIVE and its answer comes
 * back: the caller gives a REUSE'd event to the window again (17.7). NEXT/PREVACTIVE activate the next (previous)
 * gadget with GFLG_TABCYCLE */
static u32 cg_input(struct gw *g, u8 *gad, u32 method, u32 cls, u32 code, u32 qual, int px, int py)
{
    int x, y, w, h;
    u32 term = 0;
    u8 *set = cg_enter();
    if (!set)
        return 0;
    gx_gad_box(g, gad, &x, &y, &w, &h);
    gx_ginfo(g->w, 0, gad, set);
    u8 *ie = CG_IE(set);
    memset(ie, 0, 22);
    P8(ie, 4) = (u8)cls, P16(ie, 6) = (u16)code, P16(ie, 8) = (u16)qual;
    u32 m[6] = { method, (u32)set, cls ? (u32)ie : 0, (u32)&term,
                 (u32)((px - x) & 0xFFFF) << 16 | (u32)((py - y) & 0xFFFF), 0 };
    u32 r = gx_dometh(gad, m);
    cg_lv--;
    if (!(r & (GMR_NOREUSE | GMR_REUSE | GMR_NEXTACTIVE | GMR_PREVACTIVE)) || g->agad != gad)
        return 0;                       /* still active (or another gadget took over meanwhile) */
    g->agad = 0, g->amode = 0, g->arep = 0;
    if ((r & GMR_VERIFY) && (P16(gad, GG_Activation) & GACT_RELVERIFY))
        gx_post(g, IDCMP_GADGETUP, term & 0xFFFF, qual, (u32)gad);
    cg_inactive(g, gad, 0);
    if ((r & (GMR_NEXTACTIVE | GMR_PREVACTIVE)) && !g->agad && (P16(gad, GG_Flags) & GFLG_TABCYCLE)) {
        u8 *nx = tab_next(g, gad, (r & GMR_PREVACTIVE) != 0);
        if (nx)
            gad_activate(g, nx);
    }
    return r;
}
/* a gadget made the active one without a click (ActivateGadget, the TAB cycle): a string gadget its cursor, a custom
 * one GM_GOACTIVE with no event */
static int gad_activate(struct gw *g, u8 *gad)
{
    if (gtype(gad) == GTYP_STRGADGET) {
        str_start(g, gad, -1);
        return 1;
    }
    if (gtype(gad) != GTYP_CUSTOMGADGET)
        return 0;
    g->agad = gad, g->amode = AM_CUST, g->arep = gx_now() + 10;
    g->ax = S16(g->w, WD_MouseX), g->ay = S16(g->w, WD_MouseY);
    cg_input(g, gad, GM_GOACTIVE, 0, 0, 0, g->ax, g->ay);
    return 1;
}
static void cg_abort(struct gw *g)
{
    u8 *gad = g->agad;
    if (!gad || g->amode != AM_CUST)
        return;
    g->agad = 0, g->amode = 0, g->arep = 0;
    cg_inactive(g, gad, 1);
}
static void cg_layout1(struct gw *g, u8 *q, int initial)
{
    u8 *set;
    if (gtype(q) != GTYP_CUSTOMGADGET || !(P16(q, GG_Flags) & GFLG_REL) || !(set = cg_enter()))
        return;
    gx_ginfo(g->w, 0, q, set);
    u32 m[3] = { GM_LAYOUT, (u32)set, (u32)initial };
    gx_dometh(q, m);
    cg_lv--;
}
void gx_cg_layout(struct gw *g, int initial)
{
    u8 *q = (u8 *)P32(g->w, WD_FirstGadget);
    for (int k = 0; q && k < 512; k++, q = (u8 *)P32(q, GG_Next))
        cg_layout1(g, q, initial);
}
static void gads_draw(struct gw *g, u8 *first, int n, int only);
void gx_border_gads(struct gw *g)
{
    gads_draw(g, (u8 *)P32(g->w, WD_FirstGadget), -1, GACT_BORDERS);
}

/* ---- drawing a gadget ---- */
void gx_gad_draw(struct gw *g, u8 *gad)
{
    u16 t = P16(gad, GG_Type), f = P16(gad, GG_Flags);
    if (t & GTYP_SYSGADGET)
        return;
    if (gt_is(gad)) {
        gt_draw(g, gad);
        return;
    }
    if ((t & 7) == GTYP_STRGADGET) {
        gx_str_draw(g, gad);
        u8 *rp = gx_rp(g);
        int x, y, w, h;
        gx_gad_box(g, gad, &x, &y, &w, &h);
        if (P32(gad, GG_Render))
            c_DrawBorder(rp, (const u8 *)P32(gad, GG_Render), x, y);
        if (P32(gad, GG_Text))
            gx_itext(rp, (const u8 *)P32(gad, GG_Text), x, y);
        gx_gdirty(g, x - 8, y - 8, x + w + 8, y + h + 8);
        return;
    }
    if ((t & 7) == GTYP_PROPGADGET) {
        prop_draw(g, gad);
        return;
    }
    if ((t & 7) == GTYP_CUSTOMGADGET) { /* a BOOPSI gadget draws itself (16.4) */
        int x, y, w, h;
        cg_render(g, gad, 1);
        gx_gad_box(g, gad, &x, &y, &w, &h);
        gx_gdirty(g, x, y, x + w, y + h);
        return;
    }
    u8 *rp = gx_rp(g);
    int x, y, w, h;
    gx_gad_box(g, gad, &x, &y, &w, &h);
    int sel = (f & GFLG_SELECTED) != 0;
    u8 *r = (u8 *)P32(gad, sel && (f & 3) == GFLG_GADGHIMAGE && P32(gad, GG_Select) ? GG_Select : GG_Render);
    if (r) {
        if (f & GFLG_GADGIMAGE)
            gx_image(rp, r, x, y);
        else
            c_DrawBorder(rp, r, x, y);
    }
    if (P32(gad, GG_Text))
        gx_itext(rp, (const u8 *)P32(gad, GG_Text), x, y);
    if (sel && (f & 3) == GFLG_GADGHCOMP)
        complement(rp, x, y, x + w - 1, y + h - 1);
    if (f & GFLG_DISABLED)
        ghost(rp, x, y, w, h);
    if (r || P32(gad, GG_Text) || sel || f & GFLG_DISABLED)     /* (a mere place to click draws nothing: what the program put on
                                                                 * its screen there stays, LightView's picture of buttons) */
        gx_gdirty(g, x - 4, y - 12, x + w + 4, y + h + 12);      /* its text may lie around it */
}

/* n gadgets from first (-1: all), the last one first: where two overlap the first in the list, which gets the click too, is on
 * top (measured on Kickstart 3.1, d57 22.4: reqtools' background is its list's last gadget) */
/* does the gadget reach into the window's border? The frame drawn again covers it, whatever its flags say (MultiView's scroll
 * arrows; RefreshWindowFrame on AmigaOS draws every gadget again) */
static int in_border(struct gw *g, u8 *q)
{
    int x, y, w, h;
    gx_gad_box(g, q, &x, &y, &w, &h);
    return w > 0 && h > 0 && (x < P8(g->w, WD_BorderLeft) || y < P8(g->w, WD_BorderTop) || x + w > g->cw - P8(g->w, WD_BorderRight) ||
                              y + h > g->ch - P8(g->w, WD_BorderBottom));
}
static void gads_draw(struct gw *g, u8 *first, int n, int only)      /* only: those with this activation flag, or in the border */
{
    enum { CH = 32 };                   /* (gathered in pieces: a program's stack may be 4 KB) */
    u8 *v[CH], *q = first;
    int m = 0;
    while (q && m < 512 && (n < 0 || m < n)) m++, q = (u8 *)P32(q, GG_Next);
    while (m > 0) {
        int a = (m - 1) / CH * CH, k = 0;
        for (q = first; q && k < m; k++, q = (u8 *)P32(q, GG_Next))
            if (k >= a) v[k - a] = q;
        for (; k > a; k--)              /* (a list a drawing gadget shortened: what is left of it) */
            if (!only || P16(v[k - 1 - a], GG_Activation) & only || in_border(g, v[k - 1 - a])) gx_gad_draw(g, v[k - 1 - a]);
        m = a;
    }
}
void gx_gads_draw(struct gw *g, u8 *first, int n) { gads_draw(g, first, n, 0); }

/* a boolean's highlight on or off (the press, the pointer leaving or coming back) */
static void bool_hi(struct gw *g, u8 *gad, int on)
{
    u16 f = P16(gad, GG_Flags);
    int sel = (f & GFLG_SELECTED) != 0;
    if (sel == on)
        return;
    u8 *rp = gx_rp(g);
    int x, y, w, h;
    gx_gad_box(g, gad, &x, &y, &w, &h);
    if (on)
        P16(gad, GG_Flags) |= GFLG_SELECTED;
    else
        P16(gad, GG_Flags) &= ~GFLG_SELECTED;
    switch (f & 3) {
    case GFLG_GADGHCOMP:
        complement(rp, x, y, x + w - 1, y + h - 1);
        gx_gdirty(g, x, y, x + w, y + h);
        break;
    case GFLG_GADGHBOX:
        complement(rp, x - 4, y - 2, x + w + 3, y + h + 1);
        complement(rp, x, y, x + w - 1, y + h - 1);
        gx_gdirty(g, x - 4, y - 2, x + w + 4, y + h + 2);
        break;
    case GFLG_GADGHIMAGE:
        gx_gad_draw(g, gad);
        break;
    default:
        break;
    }
}

static int hit(struct gw *g, u8 *gad, int px, int py)
{
    int x, y, w, h;
    gx_gad_box(g, gad, &x, &y, &w, &h);
    return px >= x && px < x + w && py >= y && py < y + h;
}

/* ---- input ---- */
/* a press while a BOOPSI gadget is active goes to it (GM_HANDLEINPUT): 1 when it took it (it stays active, or ends
 * without GMR_REUSE); 0 when none is active or it ended with GMR_REUSE, the press then the window's like any other
 * (another gadget, the frame's gadgets, the program: 17.7; gintui.c asks before the frame) */
int gx_cust_press(struct gw *g, int px, int py, u32 qual)
{
    if (!g->agad || g->amode != AM_CUST)
        return 0;
    u32 r = cg_input(g, g->agad, GM_HANDLEINPUT, IECLASS_RAWMOUSE, 0x68, qual, px, py);
    return (g->agad && g->amode == AM_CUST) || !(r & GMR_REUSE);
}
int gx_gad_button(struct gw *g, int down, int px, int py, u32 qual)
{
    if (!down) {
        u8 *gad = g->agad;
        if (gad && g->amode == AM_CUST) {
            cg_input(g, gad, GM_HANDLEINPUT, IECLASS_RAWMOUSE, 0xE8, qual, px, py);
            return 1;
        }
        if (!gad || g->amode == AM_STR)
            return 0;
        int in = hit(g, gad, px, py);
        int mode = g->amode;
        g->agad = 0;
        g->amode = 0;
        g->arep = 0;
        if (mode == AM_GT) {
            gt_release(g, gad, px, py, qual);
            return 1;
        }
        if (mode == AM_PROP) {
            u8 *pi = (u8 *)P32(gad, GG_Special);
            if (pi)
                P16(pi, PI_Flags) &= ~KNOBHIT;
            prop_draw(g, gad);
            if (P16(gad, GG_Activation) & GACT_RELVERIFY)
                gx_post(g, IDCMP_GADGETUP, 0, qual, (u32)gad);
            return 1;
        }
        if (!(P16(gad, GG_Activation) & GACT_TOGGLESELECT))
            bool_hi(g, gad, 0);
        if (in && (P16(gad, GG_Activation) & GACT_RELVERIFY))
            gx_post(g, IDCMP_GADGETUP, 0, qual, (u32)gad);
        else if (in && g->parent && (P16(gad, GG_Activation) & GACT_ENDGADGET))
            g->reqend = 1;
        else                            /* the release outside, and a GADGETDOWN-only gadget's: SELECTUP (RKRM; a list
                                         * that follows the button waits for it: reqtools') */
            gx_post(g, IDCMP_MOUSEBUTTONS, 0xE8, qual, 0);
        return 1;
    }
    if (gx_cust_press(g, px, py, qual))
        return 1;
    u8 *gad = 0;
    u8 *q = (u8 *)P32(g->w, WD_FirstGadget);
    for (int k = 0; q && !gad && k < 512; k++, q = (u8 *)P32(q, GG_Next))
        if (!(P16(q, GG_Type) & GTYP_SYSGADGET) && !(P16(q, GG_Flags) & GFLG_DISABLED) && hit(g, q, px, py) &&
            (gtype(q) != GTYP_CUSTOMGADGET || cg_hit(g, q, px, py)))
            gad = q;
    if (g->agad && g->amode == AM_STR && g->agad != gad)
        str_end(g, 0, 0, qual);         /* a click elsewhere ends it, without a message */
    if (!gad)
        return 0;
    u16 act = P16(gad, GG_Activation);
    if (gtype(gad) == GTYP_STRGADGET) {
        if (g->agad == gad) {           /* a click inside the active one moves the cursor */
            u8 *si = (u8 *)P32(gad, GG_Special);
            int x, y, w, h;
            gx_gad_box(g, gad, &x, &y, &w, &h);
            int n = (int)strlen((const char *)P32(si, SI_Buffer)), pos = P16(si, SI_DispPos) + (px - x) / 8;
            P16(si, SI_BufferPos) = (u16)(pos > n ? n : pos);
            gx_str_draw(g, gad);
            return 1;
        }
        str_start(g, gad, px);
        if (act & GACT_IMMEDIATE)
            gx_post(g, IDCMP_GADGETDOWN, 0, qual, (u32)gad);
        return 1;
    }
    g->agad = gad;
    g->ax = (s16)px, g->ay = (s16)py;
    if (gtype(gad) == GTYP_CUSTOMGADGET) {
        g->amode = AM_CUST;
        g->arep = gx_now() + 10;        /* IECLASS_TIMER at Intuition's ticks while it is held */
        if (act & GACT_IMMEDIATE)
            gx_post(g, IDCMP_GADGETDOWN, 0, qual, (u32)gad);
        cg_input(g, gad, GM_GOACTIVE, IECLASS_RAWMOUSE, 0x68, qual, px, py);
        return 1;
    }
    if (gt_is(gad)) {
        g->amode = AM_GT;
        gt_press(g, gad, px, py, qual);
        return 1;
    }
    if (gtype(gad) == GTYP_PROPGADGET) {
        u8 *pi = (u8 *)P32(gad, GG_Special);
        int kx, ky, kw, kh;
        g->amode = AM_PROP;
        if (!pi) {
            g->agad = 0;
            return 1;
        }
        prop_knob(g, gad, &kx, &ky, &kw, &kh);
        if (px >= kx && px < kx + kw && py >= ky && py < ky + kh) {
            P16(pi, PI_Flags) |= KNOBHIT;
            g->ax = (s16)(px - kx), g->ay = (s16)(py - ky);
        } else {                        /* a page toward the click */
            u16 f = P16(pi, PI_Flags);
            if (f & FREEHORIZ) {
                u32 p = P16(pi, PI_HPot), b = P16(pi, PI_HPotRes);
                p = px < kx ? (p > b ? p - b : 0) : (p + b > 0xFFFF ? 0xFFFF : p + b);
                P16(pi, PI_HPot) = (u16)p;
            }
            if (f & FREEVERT) {
                u32 p = P16(pi, PI_VPot), b = P16(pi, PI_VPotRes);
                p = py < ky ? (p > b ? p - b : 0) : (p + b > 0xFFFF ? 0xFFFF : p + b);
                P16(pi, PI_VPot) = (u16)p;
            }
            g->ax = -1;
        }
        prop_draw(g, gad);
        if (act & GACT_IMMEDIATE)
            gx_post(g, IDCMP_GADGETDOWN, 0, qual, (u32)gad);
        return 1;
    }
    g->amode = AM_BOOL;
    if (act & GACT_TOGGLESELECT) {
        u16 f = P16(gad, GG_Flags);
        bool_hi(g, gad, !(f & GFLG_SELECTED));
    } else
        bool_hi(g, gad, 1);
    if (act & GACT_IMMEDIATE)
        gx_post(g, IDCMP_GADGETDOWN, 0, qual, (u32)gad);
    return 1;
}

void gx_gad_motion(struct gw *g, int px, int py, u32 qual)
{
    u8 *gad = g->agad;
    if (!gad)
        return;
    if (g->amode == AM_CUST) {
        cg_input(g, gad, GM_HANDLEINPUT, IECLASS_RAWMOUSE, 0xFF, qual, px, py);   /* IECODE_NOBUTTON */
        return;
    }
    if (g->amode == AM_GT) {
        gt_move(g, gad, px, py, qual);
        return;
    }
    if (g->amode == AM_BOOL && !(P16(gad, GG_Activation) & GACT_TOGGLESELECT)) {
        bool_hi(g, gad, hit(g, gad, px, py));
        return;
    }
    if (g->amode == AM_PROP && g->ax >= 0) {
        u8 *pi = (u8 *)P32(gad, GG_Special);
        int x, y, w, h, kx, ky, kw, kh;
        prop_inner(g, gad, &x, &y, &w, &h);
        prop_knob(g, gad, &kx, &ky, &kw, &kh);
        u16 f = P16(pi, PI_Flags);
        if (f & FREEHORIZ)
            P16(pi, PI_HPot) = (u16)zp_pot_at(px - g->ax - x, w, kw);
        if (f & FREEVERT)
            P16(pi, PI_VPot) = (u16)zp_pot_at(py - g->ay - y, h, kh);
        prop_draw(g, gad);
        if (P16(gad, GG_Activation) & GACT_FOLLOWMOUSE)
            gx_post(g, IDCMP_MOUSEMOVE, 0, qual, (u32)gad);
    }
}

void gx_gad_tick(struct gw *g)
{
    if (g->agad && g->amode == AM_CUST) {
        g->arep = gx_now() + 10;
        cg_input(g, g->agad, GM_HANDLEINPUT, IECLASS_TIMER, 0xFE, 0, S16(g->w, WD_MouseX), S16(g->w, WD_MouseY));
    } else if (g->agad && g->amode == AM_GT)
        gt_tick(g, g->agad);
    else
        g->arep = 0;
}

/* ---- the calls (13.3) ---- */
static void unlink_from(u8 *w, u8 *gad)
{
    for (u8 *q = (u8 *)P32(w, WD_FirstGadget), *pv = 0; q; pv = q, q = (u8 *)P32(q, GG_Next))
        if (q == gad) {
            if (pv)
                P32(pv, GG_Next) = P32(q, GG_Next);
            else
                P32(w, WD_FirstGadget) = P32(q, GG_Next);
            return;
        }
}
/* AddGList(window a0, gadget a1, position d0, numgad d1, requester a2) (-438): numgad gadgets (-1: the rest of the
 * list) put at position (-1 or past the end: the end); the position where they went */
u32 g_AddGList(u8 *w, u8 *gad, u16 pos, s16 num, u8 *req)
{
    if (!w || !gad)
        return 0;
    /* a Requester's list: of one shown, its window's too; of one not yet shown, its own (23.28) */
    struct gw *g = gx_gw_of(w), *c = req && g ? gx_req_find(g, req) : 0;
    u8 *lw = c ? c->w : w;
    u32 *head = req && !c && P16(gad, GG_Type) & GTYP_REQGADGET ? &P32(req, RQ_ReqGadget) : &P32(lw, WD_FirstGadget);
    if (c)
        g = c;
    u8 *last = gad;
    int n = 1;
    while ((num < 0 || n < num) && P32(last, GG_Next) && n < 512)
        last = (u8 *)P32(last, GG_Next), n++;
    u32 p = 0;
    u8 *prev = 0, *q = (u8 *)*head;
    while (q && p < pos) {
        prev = q;
        q = (u8 *)P32(q, GG_Next);
        p++;
    }
    P32(last, GG_Next) = (u32)q;
    if (prev)
        P32(prev, GG_Next) = (u32)gad;
    else
        *head = (u32)gad;
    if (c)
        P32(req, RQ_ReqGadget) = *head;
    for (u8 *r = gad; g && r && (c || head == &P32(w, WD_FirstGadget)); r = r == last ? 0 : (u8 *)P32(r, GG_Next))
        cg_layout1(g, r, 1);            /* GM_LAYOUT at AddGList time to the new ones (16.4) */
    return p;
}
u32 g_AddGadget(u8 *w, u8 *gad, u16 pos) { return g_AddGList(w, gad, pos, 1, 0); }
/* RemoveGList(window a0, gadget a1, numgad d0) (-444): the position the first was at, -1 if not there */
u32 g_RemoveGList(u8 *w, u8 *gad, s16 num)
{
    if (!w || !gad)
        return (u32)-1;
    struct gw *g = gx_req_gw(w, 0, gad);        /* (a shown requester's gadget: in its list, 23.28) */
    if (g)
        w = g->w;
    u32 p = 0;
    u8 *q = (u8 *)P32(w, WD_FirstGadget);
    while (q && q != gad)
        q = (u8 *)P32(q, GG_Next), p++;
    if (!q)
        return (u32)-1;
    if (g && g->agad) {                 /* the active gadget among them: it ends first (a BOOPSI one aborted) */
        u8 *r = gad;
        for (int n = 0; r && (num < 0 || n < num) && n < 512; n++, r = (u8 *)P32(r, GG_Next))
            if (r == g->agad) {
                gx_gad_end(g);
                g->agad = 0, g->amode = 0;
                break;
            }
    }
    for (int n = 0; gad && (num < 0 || n < num) && n < 512; n++) {
        u8 *nx = (u8 *)P32(gad, GG_Next);
        if (g && g->agad == gad)
            g->agad = 0, g->amode = 0;
        unlink_from(w, gad);
        if (num >= 0 && n + 1 == num)
            P32(gad, GG_Next) = 0;
        gad = nx;
    }
    if (g && g->parent)
        P32(g->req, RQ_ReqGadget) = P32(w, WD_FirstGadget);
    return p;
}
u32 g_RemoveGadget(u8 *w, u8 *gad) { return g_RemoveGList(w, gad, 1); }
/* RefreshGList(gadgets a0, window a1, requester a2, numgad d0) (-432), RefreshGadgets (-222): drawn again */
void g_RefreshGList(u8 *gad, u8 *w, u8 *req, s16 num)
{
    struct gw *g = gx_req_gw(w, req, gad);
    if (g)
        gx_gads_draw(g, gad, num);
}
void g_RefreshGadgets(u8 *gad, u8 *w, u8 *req) { g_RefreshGList(gad, w, req, -1); }
static void onoff(u8 *gad, u8 *w, u8 *req, int off)
{
    if (!gad)
        return;
    if (off)
        P16(gad, GG_Flags) |= GFLG_DISABLED;
    else
        P16(gad, GG_Flags) &= ~GFLG_DISABLED;
    struct gw *g = gx_req_gw(w, req, gad);
    if (g) {
        if (!off && !gt_is(gad) && gtype(gad) == GTYP_BOOLGADGET) {     /* the ghosting gone: the box cleared */
            int x, y, wd, h;
            gx_gad_box(g, gad, &x, &y, &wd, &h);
            fillr(gx_rp(g), BGPEN, x, y, x + wd - 1, y + h - 1);
            gx_gdirty(g, x, y, x + wd, y + h);
        }
        gx_gad_draw(g, gad);
    }
}
void g_OnGadget(u8 *gad, u8 *w, u8 *req) { onoff(gad, w, req, 0); }
void g_OffGadget(u8 *gad, u8 *w, u8 *req) { onoff(gad, w, req, 1); }
/* ActivateGadget(gadget a0, window a1, requester a2) (-462): a string gadget made the active one */
u32 g_ActivateGadget(u8 *gad, u8 *w, u8 *req)
{
    struct gw *g = gx_req_gw(w, req, gad);
    if (!g || !gad || (gtype(gad) != GTYP_STRGADGET && gtype(gad) != GTYP_CUSTOMGADGET) ||
        (P16(gad, GG_Flags) & GFLG_DISABLED))
        return 0;
    gx_gad_end(g);
    return gad_activate(g, gad);
}
/* NewModifyProp(gadget a0, window a1, requester a2, flags d0, horizPot d1, vertPot d2, horizBody d3, vertBody d4,
 * numgad d5) (-468); ModifyProp the same without numgad (-156) */
void g_NewModifyProp(u8 *gad, u8 *w, u8 *req, u16 fl, u16 hp, u16 vp, u16 hb, u16 vb)
{
    u8 *pi = gad ? (u8 *)P32(gad, GG_Special) : 0;
    if (!pi)
        return;
    P16(pi, PI_Flags) = (u16)((fl & ~KNOBHIT) | (P16(pi, PI_Flags) & KNOBHIT));
    P16(pi, PI_HPot) = (u16)hp, P16(pi, PI_VPot) = (u16)vp, P16(pi, PI_HBody) = (u16)hb, P16(pi, PI_VBody) = (u16)vb;
    struct gw *g = gx_req_gw(w, req, gad);
    if (g)
        prop_draw(g, gad);
}
/* DrawBorder (-108), DrawImage (-114), PrintIText (-216): onto any RastPort; a window's changed rectangle added */
#define drew_rp(rp, a, b, c, d) gx_drew(rp, 0, 0, 30000, 30000)     /* its window, whole */
void g_DrawBorder(u8 *rp, const u8 *b, s16 x, s16 y) { c_DrawBorder(rp, b, x, y); drew_rp(rp, 0, 0, 0, 0); }
void g_DrawImage(u8 *rp, const u8 *im, s16 x, s16 y) { if (rp) gx_image(rp, im, x, y); drew_rp(rp, 0, 0, 0, 0); }
void g_PrintIText(u8 *rp, const u8 *it, s16 x, s16 y)
{
    if (!rp)
        return;
    u8 fg = P8(rp, RP_FgPen), bg = P8(rp, RP_BgPen), md = P8(rp, RP_DrawMode);
    s16 cx = S16(rp, RP_cp_x), cy = S16(rp, RP_cp_y);
    gx_itext(rp, it, x, y);
    P8(rp, RP_FgPen) = fg, P8(rp, RP_BgPen) = bg, P8(rp, RP_DrawMode) = md;
    S16(rp, RP_cp_x) = cx, S16(rp, RP_cp_y) = cy;
    drew_rp(rp, 0, 0, 0, 0);
}
/* IntuiTextLength(itext a0) (-330): the first IntuiText's width in its font, or the system's */
u32 g_IntuiTextLength(const u8 *it)
{
    const char *t = it ? (const char *)P32(it, IT_Text) : 0;
    if (!t)
        return 0;
    u8 rp[RP_SIZEOF], *f = P32(it, IT_Font) ? (u8 *)g_OpenFont((const u8 *)P32(it, IT_Font)) : 0;
    P32(rp, RP_Font) = f ? (u32)f : P32(G.gfx, ZO_GfxBase_DefaultFont);
    u32 n = c_TextLength(rp, t, (u16)strlen(t));
    if (f)
        c_CloseFont(f);
    return n;
}
