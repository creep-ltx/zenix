/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's Intuition gadgets (DESIGN D57, docs/d57-zine-guest.md 13.3): a window's gadget list, drawn into
 * its canvas (borders, images, IntuiTexts, the highlights, the ghosting of disabled ones), and the input that works
 * them: boolean gadgets (toggles, GADGETDOWN, GADGETUP when let go over them), proportional gadgets (the knob dragged,
 * the container clicked a page) and string gadgets (editing, Return, Tab). GadTools' gadgets are real Gadgets whose
 * kind ggt.c draws and answers. Written from the RKRM's intuition autodocs and Libraries manual (behaviour) and the
 * NDK's names and numbers. */
#include "guest.h"
#include "../../display/display.h"

#define AM_BOOL 1
#define AM_PROP 2
#define AM_STR 3
#define AM_GT 4
#define SHINE (gx_pens[3])
#define SHADOW (gx_pens[4])
#define BGPEN (gx_pens[7])
#define TEXTP (gx_pens[2])
#define FILLP (gx_pens[5])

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

/* IntuiText chains (PrintIText's): each at its own offset, topaz 8, its pens and mode; the text's top at y */
void gx_itext(u8 *rp, const u8 *it, int x, int y)
{
    for (int k = 0; it && k < 64 && c_TypeOfMem((u32)it); k++, it = (const u8 *)P32(it, IT_Next)) {
        const char *t = (const char *)P32(it, IT_Text);
        if (!t)
            continue;
        P8(rp, RP_FgPen) = P8(it, IT_FrontPen);
        P8(rp, RP_BgPen) = P8(it, IT_BackPen);
        P8(rp, RP_DrawMode) = P8(it, IT_DrawMode);
        c_Move(rp, (u32)(x + S16(it, IT_Left)), (u32)(y + S16(it, IT_Top) + 6));
        c_Text(rp, (const u8 *)t, strlen(t));
    }
}

/* Image chains (DrawImage's): planar data, rows of whole words, plane after plane; PlanePick says which of the
 * canvas's planes get the next plane of data, PlaneOnOff what the others get */
void gx_image(u8 *rp, const u8 *im, int x, int y)
{
    for (int k = 0; im && k < 64 && c_TypeOfMem((u32)im); k++, im = (const u8 *)P32(im, 16)) {
        int w = S16(im, 4), h = S16(im, 6), d = S16(im, 8);
        const u8 *data = (const u8 *)P32(im, 10);
        u8 pick = P8(im, 14), onoff = P8(im, 15);
        int wpr = (w + 15) / 16 * 2, x0 = x + S16(im, 0), y0 = y + S16(im, 2);
        if (w <= 0 || h <= 0 || w > 2048 || h > 2048)
            continue;
        P8(rp, RP_DrawMode) = 1;
        for (int yy = 0; yy < h; yy++)
            for (int xx = 0; xx < w; xx++) {
                u32 pen = 0;
                int src = 0;
                for (int pl = 0; pl < gx_depth; pl++) {
                    int bit;
                    if (pick >> pl & 1) {
                        bit = data && src < d ? data[(u32)src * (u32)(wpr * h) + (u32)(yy * wpr) + (u32)(xx >> 3)] >>
                                                    (7 - (xx & 7)) & 1 : 0;
                        src++;
                    } else
                        bit = onoff >> pl & 1;
                    pen |= (u32)bit << pl;
                }
                P8(rp, RP_FgPen) = (u8)pen;
                c_WritePixel(rp, x0 + xx, y0 + yy);
            }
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
    fillr(rp, BGPEN, x, y, x + w - 1, y + h - 1);
    int ty = y + (h - 8) / 2;
    P8(rp, RP_FgPen) = (u8)TEXTP, P8(rp, RP_BgPen) = (u8)BGPEN, P8(rp, RP_DrawMode) = 1;
    if (n > disp) {
        int k = n - disp < chars ? n - disp : chars;
        c_Move(rp, (u32)x, (u32)(ty + 6));
        c_Text(rp, (const u8 *)buf + disp, (u32)k);
    }
    if (act && pos - disp < chars)      /* the cursor: the character under it in reverse */
        complement(rp, x + (pos - disp) * 8, ty, x + (pos - disp) * 8 + 7, ty + 7);
    if (P16(gad, GG_Flags) & GFLG_DISABLED)
        ghost(rp, x, y, w, h);
    gx_dirty(g, x, y, x + w, y + h);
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
    int pos = px < 0 ? n : P16(si, SI_DispPos) + (px - x) / 8;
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
void gx_gad_end(struct gw *g)
{
    if (g->agad && g->amode == AM_STR)
        str_end(g, 0, 0, 0);
}

/* the next (or previous) string gadget with GFLG_TABCYCLE after gad */
static u8 *tab_next(struct gw *g, u8 *gad, int back)
{
    u8 *list[64], *first = (u8 *)P32(g->w, WD_FirstGadget);
    int n = 0, me = -1;
    for (u8 *q = first; q && n < 64; q = (u8 *)P32(q, GG_Next)) {
        if (q == gad)
            me = n;
        if (gtype(q) == GTYP_STRGADGET && (P16(q, GG_Flags) & GFLG_TABCYCLE) && !(P16(q, GG_Flags) & GFLG_DISABLED))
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
            str_start(g, nx, -1);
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
/* the knob along one axis: room len, body and pot (0..0xFFFF) -> its offset and size */
static void knob(int len, u32 body, u32 pot, int *off, int *size)
{
    int k = (int)((u32)len * body / 0xFFFFu);
    if (k < 6) k = 6;
    if (k > len) k = len;
    *size = k;
    *off = (int)((u32)(len - k) * pot / 0xFFFFu);
}
static void prop_inner(struct gw *g, u8 *gad, int *x, int *y, int *w, int *h)
{
    u8 *pi = (u8 *)P32(gad, GG_Special);
    gx_gad_box(g, gad, x, y, w, h);
    if (pi && !(P16(pi, PI_Flags) & PROPBORDERLESS))
        *x += 2, *y += 1, *w -= 4, *h -= 2;
}
static void prop_knob(struct gw *g, u8 *gad, int *kx, int *ky, int *kw, int *kh)
{
    u8 *pi = (u8 *)P32(gad, GG_Special);
    int x, y, w, h;
    prop_inner(g, gad, &x, &y, &w, &h);
    u16 f = P16(pi, PI_Flags);
    *kx = x, *ky = y, *kw = w, *kh = h;
    if (f & FREEHORIZ) {
        int o, s;
        knob(w, P16(pi, PI_HBody), P16(pi, PI_HPot), &o, &s);
        *kx = x + o, *kw = s;
    }
    if (f & FREEVERT) {
        int o, s;
        knob(h, P16(pi, PI_VBody), P16(pi, PI_VPot), &o, &s);
        *ky = y + o, *kh = s;
    }
}
static void prop_draw(struct gw *g, u8 *gad)
{
    u8 *pi = (u8 *)P32(gad, GG_Special), *rp = gx_rp(g);
    int x, y, w, h, kx, ky, kw, kh;
    if (!pi)
        return;
    gx_gad_box(g, gad, &x, &y, &w, &h);
    if (!(P16(pi, PI_Flags) & PROPBORDERLESS))
        gx_bevel(rp, x, y, w, h, 1);
    int ix, iy, iw, ih;
    prop_inner(g, gad, &ix, &iy, &iw, &ih);
    fillr(rp, BGPEN, ix, iy, ix + iw - 1, iy + ih - 1);
    prop_knob(g, gad, &kx, &ky, &kw, &kh);
    if (P16(pi, PI_Flags) & AUTOKNOB) {
        fillr(rp, (P16(pi, PI_Flags) & KNOBHIT) ? FILLP : BGPEN, kx, ky, kx + kw - 1, ky + kh - 1);
        gx_bevel(rp, kx, ky, kw, kh, 0);
    } else if (P32(gad, GG_Render))
        gx_image(rp, (const u8 *)P32(gad, GG_Render), kx, ky);
    gx_dirty(g, x, y, x + w, y + h);
}
static u32 pot_at(int pos, int len, int ksize)
{
    if (len - ksize <= 0)
        return 0;
    if (pos < 0) pos = 0;
    if (pos > len - ksize) pos = len - ksize;
    return (u32)pos * 0xFFFFu / (u32)(len - ksize);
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
        gx_dirty(g, x - 8, y - 8, x + w + 8, y + h + 8);
        return;
    }
    if ((t & 7) == GTYP_PROPGADGET) {
        prop_draw(g, gad);
        return;
    }
    if ((t & 7) == GTYP_CUSTOMGADGET)
        return;                         /* BOOPSI gadgets: step (e) */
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
    gx_dirty(g, x - 4, y - 12, x + w + 4, y + h + 12);   /* its text may lie around it */
}

/* n gadgets from first (-1: all) */
void gx_gads_draw(struct gw *g, u8 *first, int n)
{
    for (int k = 0; first && k < 512 && (n < 0 || k < n); k++, first = (u8 *)P32(first, GG_Next))
        gx_gad_draw(g, first);
}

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
        gx_dirty(g, x, y, x + w, y + h);
        break;
    case GFLG_GADGHBOX:
        complement(rp, x - 4, y - 2, x + w + 3, y + h + 1);
        complement(rp, x, y, x + w - 1, y + h - 1);
        gx_dirty(g, x - 4, y - 2, x + w + 4, y + h + 2);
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
int gx_gad_button(struct gw *g, int down, int px, int py, u32 qual)
{
    if (!down) {
        u8 *gad = g->agad;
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
        if (P16(gad, GG_Activation) & GACT_TOGGLESELECT) {
            if (in && (P16(gad, GG_Activation) & GACT_RELVERIFY))
                gx_post(g, IDCMP_GADGETUP, 0, qual, (u32)gad);
            return 1;
        }
        bool_hi(g, gad, 0);
        if (in && (P16(gad, GG_Activation) & GACT_RELVERIFY))
            gx_post(g, IDCMP_GADGETUP, 0, qual, (u32)gad);
        return 1;
    }
    u8 *gad = 0;
    u8 *q = (u8 *)P32(g->w, WD_FirstGadget);
    for (int k = 0; q && !gad && k < 512; k++, q = (u8 *)P32(q, GG_Next))
        if (!(P16(q, GG_Type) & GTYP_SYSGADGET) && !(P16(q, GG_Flags) & GFLG_DISABLED) && hit(g, q, px, py))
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
                u32 p = P16(pi, PI_HPot), b = P16(pi, PI_HBody);
                p = px < kx ? (p > b ? p - b : 0) : (p + b > 0xFFFF ? 0xFFFF : p + b);
                P16(pi, PI_HPot) = (u16)p;
            }
            if (f & FREEVERT) {
                u32 p = P16(pi, PI_VPot), b = P16(pi, PI_VBody);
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
            P16(pi, PI_HPot) = (u16)pot_at(px - g->ax - x, w, kw);
        if (f & FREEVERT)
            P16(pi, PI_VPot) = (u16)pot_at(py - g->ay - y, h, kh);
        prop_draw(g, gad);
        if (P16(gad, GG_Activation) & GACT_FOLLOWMOUSE)
            gx_post(g, IDCMP_MOUSEMOVE, 0, qual, (u32)gad);
    }
}

void gx_gad_tick(struct gw *g)
{
    if (g->agad && g->amode == AM_GT)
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
u32 g_AddGList(u8 *w, u8 *gad, u32 pos, s32 num, u8 *req)
{
    (void)req;
    if (!w || !gad)
        return 0;
    u8 *last = gad;
    int n = 1;
    while ((num < 0 || n < num) && P32(last, GG_Next) && n < 512)
        last = (u8 *)P32(last, GG_Next), n++;
    u32 p = 0;
    u8 *prev = 0, *q = (u8 *)P32(w, WD_FirstGadget);
    while (q && p < pos) {
        prev = q;
        q = (u8 *)P32(q, GG_Next);
        p++;
    }
    P32(last, GG_Next) = (u32)q;
    if (prev)
        P32(prev, GG_Next) = (u32)gad;
    else
        P32(w, WD_FirstGadget) = (u32)gad;
    return p;
}
u32 g_AddGadget(u8 *w, u8 *gad, u32 pos) { return g_AddGList(w, gad, pos, 1, 0); }
/* RemoveGList(window a0, gadget a1, numgad d0) (-444): the position the first was at, -1 if not there */
u32 g_RemoveGList(u8 *w, u8 *gad, s32 num)
{
    if (!w || !gad)
        return (u32)-1;
    u32 p = 0;
    u8 *q = (u8 *)P32(w, WD_FirstGadget);
    while (q && q != gad)
        q = (u8 *)P32(q, GG_Next), p++;
    if (!q)
        return (u32)-1;
    struct gw *g = gx_gw_of(w);
    for (int n = 0; gad && (num < 0 || n < num) && n < 512; n++) {
        u8 *nx = (u8 *)P32(gad, GG_Next);
        if (g && g->agad == gad)
            g->agad = 0, g->amode = 0;
        unlink_from(w, gad);
        if (num >= 0 && n + 1 == num)
            P32(gad, GG_Next) = 0;
        gad = nx;
    }
    return p;
}
u32 g_RemoveGadget(u8 *w, u8 *gad) { return g_RemoveGList(w, gad, 1); }
/* RefreshGList(gadgets a0, window a1, requester a2, numgad d0) (-432), RefreshGadgets (-222): drawn again */
void g_RefreshGList(u8 *gad, u8 *w, u8 *req, s32 num)
{
    (void)req;
    struct gw *g = gx_gw_of(w);
    if (g)
        gx_gads_draw(g, gad, num);
}
void g_RefreshGadgets(u8 *gad, u8 *w, u8 *req) { g_RefreshGList(gad, w, req, -1); }
static void onoff(u8 *gad, u8 *w, int off)
{
    if (!gad)
        return;
    if (off)
        P16(gad, GG_Flags) |= GFLG_DISABLED;
    else
        P16(gad, GG_Flags) &= ~GFLG_DISABLED;
    struct gw *g = gx_gw_of(w);
    if (g) {
        if (!off && !gt_is(gad) && gtype(gad) == GTYP_BOOLGADGET) {     /* the ghosting gone: the box cleared */
            int x, y, wd, h;
            gx_gad_box(g, gad, &x, &y, &wd, &h);
            fillr(gx_rp(g), BGPEN, x, y, x + wd - 1, y + h - 1);
        }
        gx_gad_draw(g, gad);
    }
}
void g_OnGadget(u8 *gad, u8 *w, u8 *req) { (void)req; onoff(gad, w, 0); }
void g_OffGadget(u8 *gad, u8 *w, u8 *req) { (void)req; onoff(gad, w, 1); }
/* ActivateGadget(gadget a0, window a1, requester a2) (-462): a string gadget made the active one */
u32 g_ActivateGadget(u8 *gad, u8 *w, u8 *req)
{
    (void)req;
    struct gw *g = gx_gw_of(w);
    if (!g || !gad || gtype(gad) != GTYP_STRGADGET || (P16(gad, GG_Flags) & GFLG_DISABLED))
        return 0;
    gx_gad_end(g);
    str_start(g, gad, -1);
    return 1;
}
/* NewModifyProp(gadget a0, window a1, requester a2, flags d0, horizPot d1, vertPot d2, horizBody d3, vertBody d4,
 * numgad d5) (-468); ModifyProp the same without numgad (-156) */
void g_NewModifyProp(u8 *gad, u8 *w, u8 *req, u32 fl, u32 hp, u32 vp, u32 hb, u32 vb)
{
    (void)req;
    u8 *pi = gad ? (u8 *)P32(gad, GG_Special) : 0;
    if (!pi)
        return;
    P16(pi, PI_Flags) = (u16)((fl & ~KNOBHIT) | (P16(pi, PI_Flags) & KNOBHIT));
    P16(pi, PI_HPot) = (u16)hp, P16(pi, PI_VPot) = (u16)vp, P16(pi, PI_HBody) = (u16)hb, P16(pi, PI_VBody) = (u16)vb;
    struct gw *g = gx_gw_of(w);
    if (g)
        prop_draw(g, gad);
}
/* DrawBorder (-108), DrawImage (-114), PrintIText (-216): onto any RastPort; a window's changed rectangle added */
#define drew_rp(rp, a, b, c, d) gx_drew(rp, 0, 0, 30000, 30000)     /* its window, whole */
void g_DrawBorder(u8 *rp, const u8 *b, s32 x, s32 y) { c_DrawBorder(rp, b, x, y); drew_rp(rp, 0, 0, 0, 0); }
void g_DrawImage(u8 *rp, const u8 *im, s32 x, s32 y) { if (rp) gx_image(rp, im, x, y); drew_rp(rp, 0, 0, 0, 0); }
void g_PrintIText(u8 *rp, const u8 *it, s32 x, s32 y)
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
/* IntuiTextLength(itext a0) (-330): the first IntuiText's width in topaz 8 */
u32 g_IntuiTextLength(const u8 *it)
{
    const char *t = it ? (const char *)P32(it, IT_Text) : 0;
    return t ? (u32)strlen(t) * 8 : 0;
}
