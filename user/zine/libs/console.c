/* SPDX-License-Identifier: GPL-2.0-only */
/* console.device for the guest runtime, loaded when a program opens a unit bound to a window (DESIGN D57,
 * docs/d57-zine-guest.md 22.9; CONU_LIBRARY stays the runtime's own small base). The window's inside is a grid of
 * characters in its font; CMD_WRITE draws text and does the ANSI and private sequences, CMD_READ gets the keys the
 * window's IDCMP did not take, with the reports a program asks for (the cursor's place, the bounds, raw events). There
 * is no memory of the text: a unit of any type is CONU_STANDARD (a guest's window keeps its picture, so it is never
 * asked to draw it again; a resize does not wrap lines anew). Written from the RKRM Devices ("Console Device"), the
 * console.device autodoc, the NDK's names and numbers (devices/console.h, conunit.h) and the knowledge base's console
 * protocol note; never from AmigaOS code. */
#include "zlib.h"

#define IO_Device 20
#define IO_Unit 24
#define IO_Command 28
#define IO_Flags 30
#define IO_Error 31
#define IO_Actual 32
#define IO_Length 36
#define IO_Data 40
#define IOF_QUICK 1
#define IOERR_OPENFAIL (-1)
#define IOERR_ABORTED (-2)
#define IOERR_NOCMD (-3)
#define IOERR_BADLENGTH (-4)

/* struct ConUnit */
#define CU_Window 34
#define CU_XCP 38                       /* the character's place */
#define CU_YCP 40
#define CU_XMax 42                      /* the last place */
#define CU_YMax 44
#define CU_XRSize 46                    /* a character's size */
#define CU_YRSize 48
#define CU_XROrigin 50
#define CU_YROrigin 52
#define CU_XRExtant 54
#define CU_YRExtant 56
#define CU_XCCP 62                      /* the cursor's place */
#define CU_YCCP 64
#define CU_TabStops 98
#define CU_Mask 258
#define CU_FgPen 259
#define CU_BgPen 260
#define CU_DrawMode 262
#define CU_Font 276
#define CU_AlgoStyle 280
#define CU_TxHeight 282
#define CU_TxWidth 284
#define CU_TxBaseline 286
#define CU_SIZE 296
#define NTAB 80

/* struct Window, RastPort, TextFont */
#define WD_BorderLeft 54
#define WD_RPort 50
#define RP_SIZE 100

#define QMAX 512
#define NARG 16
struct unit {
    u8 cu[CU_SIZE];                     /* (io_Unit: the program may read it) */
    struct unit *next;
    u8 *win, *rd, *rdtail;              /* the window; CMD_READs waiting, a chain by ln_Succ */
    u8 rp[RP_SIZE] __attribute__((aligned(4)));     /* a RastPort of its own on the window's layer */
    s16 x, y;                           /* the cursor; x may be XMax + 1: the wrap waits for the next character */
    u8 fg, bg, back, style, inverse, conceal, wrap, scroll, lnm, cursor, shown, so;
    u8 st, pn, priv;                    /* the sequence being read: 0 text, 1 after ESC, 2 in CSI */
    u8 inter;
    s16 arg[NARG];                      /* -1: left out */
    u8 pen0, pen1;                      /* what colours 0 and 1 are drawn in (pens()) */
    s16 plen, llen, loff, toff;         /* set by the program, -1: from the window */
    u32 raw;                            /* the raw event classes asked for */
    u8 q[QMAX];
    u16 qh, qt;
};
static struct unit *units;
static u8 *gfx, *intui, *libbase;       /* libbase: the runtime's base with RawKeyConvert */

static u32 call(void *b, s32 lvo, u32 d0, u32 d1, u32 a0, u32 a1)
{
    u32 r[14] = { [D(0)] = d0, [D(1)] = d1, [A(0)] = a0, [A(1)] = a1 };
    return zl_call(b, lvo, r);
}
static void done(u8 *io, s32 err)
{
    P8(io, IO_Error) = (u8)err;
    if (!(P8(io, IO_Flags) & IOF_QUICK))
        call(zl_sys, -378, 0, 0, 0, (u32)io);   /* ReplyMsg */
}

/* On the desktop colours 0 and 1, a console's ground and text, are the desktop's window ground and text pens (its own
 * pen 0 is the desktop's ground, where its text could not be read); a program's own screen has its colours as they are */
static void pens(struct unit *u)
{
    u8 *s = (u8 *)P32(u->win, 46), *d, *p;
    u->pen0 = 0, u->pen1 = 1;
    if (!s || (P16(s, 20) & 15) != 1 || !(d = (u8 *)call(intui, -690, 0, 0, (u32)s, 0)) || !(p = (u8 *)P32(d, 4)))
        return;                         /* (WBENCHSCREEN; GetScreenDrawInfo's dri_Pens) */
    u->pen0 = (u8)P16(p, 14), u->pen1 = (u8)P16(p, 4);          /* BACKGROUNDPEN, TEXTPEN */
}
static u32 pen(const struct unit *u, u8 c) { return c == 0 ? u->pen0 : c == 1 ? u->pen1 : c; }

/* ---- the grid ---- */
static void layout(struct unit *u)
{
    u8 *w = u->win, *c = u->cu;
    int gzz = (P32(w, 24) & 0x400) != 0, bl = (s8)P8(w, 54), bt = (s8)P8(w, 55), br = (s8)P8(w, 56), bb = (s8)P8(w, 57);
    int x = gzz ? 0 : bl, y = gzz ? 0 : bt, W = P16(w, 8) - bl - br, H = P16(w, 10) - bt - bb;
    if (u->loff >= 0) W -= u->loff - (gzz ? 0 : bl) > 0 ? u->loff - x : 0, x = u->loff;
    if (u->toff >= 0) H -= u->toff - y > 0 ? u->toff - y : 0, y = u->toff;
    int cw = P16(c, CU_XRSize), ch = P16(c, CU_YRSize);
    int cols = u->llen > 0 && u->llen * cw <= W ? u->llen : W / cw, rows = u->plen > 0 && u->plen * ch <= H ? u->plen : H / ch;
    if (cols < 1) cols = 1;
    if (rows < 1) rows = 1;
    P16(c, CU_XROrigin) = (u16)x, P16(c, CU_YROrigin) = (u16)y;
    P16(c, CU_XRExtant) = (u16)(x + cols * cw - 1), P16(c, CU_YRExtant) = (u16)(y + rows * ch - 1);
    P16(c, CU_XMax) = (u16)(cols - 1), P16(c, CU_YMax) = (u16)(rows - 1);
    if (u->x > cols) u->x = (s16)(cols - 1);
    if (u->y >= rows) u->y = (s16)(rows - 1);
}
#define COLS(u) (P16((u)->cu, CU_XMax) + 1)
#define ROWS(u) (P16((u)->cu, CU_YMax) + 1)
static int px(const struct unit *u, int x) { return P16(u->cu, CU_XROrigin) + x * P16(u->cu, CU_XRSize); }
static int py(const struct unit *u, int y) { return P16(u->cu, CU_YROrigin) + y * P16(u->cu, CU_YRSize); }
static void rect(struct unit *u, int pen, int mode, int x0, int y0, int x1, int y1)     /* characters, x1 and y1 not in it */
{
    if (x1 <= x0 || y1 <= y0)
        return;
    u32 r[14] = { [D(0)] = (u32)px(u, x0), [D(1)] = (u32)py(u, y0), [D(2)] = (u32)px(u, x1) - 1,
                  [D(3)] = (u32)py(u, y1) - 1, [A(1)] = (u32)u->rp };
    call(gfx, -354, (u32)mode, 0, 0, (u32)u->rp);       /* SetDrMd */
    call(gfx, -342, (u32)pen, 0, 0, (u32)u->rp);        /* SetAPen */
    zl_call(gfx, -306, r);              /* RectFill */
}
static void blank(struct unit *u, int x0, int y0, int x1, int y1) { rect(u, (int)pen(u, u->back), 0, x0, y0, x1, y1); }
/* the block of the cursor: the same drawing shows it and takes it away */
static void cursor(struct unit *u, int on)
{
    on = on && u->cursor;
    if (on == u->shown)
        return;
    int x = u->x < COLS(u) ? u->x : COLS(u) - 1;
    rect(u, 1, 2, x, u->y, x + 1, u->y + 1);    /* COMPLEMENT */
    u->shown = (u8)on;
}
/* the rectangle's characters moved by dx, dy (up and left positive), what is left free blank */
static void shift(struct unit *u, int dx, int dy, int x0, int y0, int x1, int y1)
{
    if (x1 <= x0 || y1 <= y0)
        return;
    int w = x1 - x0, h = y1 - y0;
    if (dx >= w || -dx >= w || dy >= h || -dy >= h) {
        blank(u, x0, y0, x1, y1);
        return;
    }
    u32 r[14] = { [D(0)] = (u32)(dx * P16(u->cu, CU_XRSize)), [D(1)] = (u32)(dy * P16(u->cu, CU_YRSize)), [D(2)] = (u32)px(u, x0),
                  [D(3)] = (u32)py(u, y0), [D(4)] = (u32)px(u, x1) - 1, [D(5)] = (u32)py(u, y1) - 1, [A(1)] = (u32)u->rp };
    call(gfx, -354, 1, 0, 0, (u32)u->rp);
    call(gfx, -348, pen(u, u->back), 0, 0, (u32)u->rp); /* SetBPen */
    zl_call(gfx, -396, r);              /* ScrollRaster */
}
static void down(struct unit *u)
{
    if (u->y < ROWS(u) - 1)
        u->y++;
    else if (u->scroll)
        shift(u, 0, 1, 0, 0, COLS(u), ROWS(u));
}
static void upl(struct unit *u)
{
    if (u->y > 0)
        u->y--;
    else if (u->scroll)
        shift(u, 0, -1, 0, 0, COLS(u), ROWS(u));
}
static void text(struct unit *u, const u8 *s, int n)
{
    int cols = COLS(u);
    u8 t[80];
    while (n > 0) {
        if (u->x >= cols) {
            if (!u->wrap)
                u->x = (s16)(cols - 1);
            else {
                u->x = 0;
                down(u);
            }
        }
        int k = cols - u->x;
        if (k > n) k = n;
        if (k > (int)sizeof t) k = sizeof t;
        for (int i = 0; i < k; i++)
            t[i] = u->conceal ? ' ' : u->so ? s[i] | 0x80 : s[i];
        call(gfx, -354, 1, 0, 0, (u32)u->rp);           /* JAM2 */
        call(gfx, -342, pen(u, u->inverse ? u->bg : u->fg), 0, 0, (u32)u->rp);
        call(gfx, -348, pen(u, u->inverse ? u->fg : u->bg), 0, 0, (u32)u->rp);
        call(gfx, -90, u->style, 7, 0, (u32)u->rp);     /* SetSoftStyle */
        call(gfx, -240, (u32)px(u, u->x), (u32)py(u, u->y) + P16(u->cu, CU_TxBaseline), 0, (u32)u->rp);        /* Move */
        call(gfx, -60, (u32)k, 0, (u32)t, (u32)u->rp);  /* Text */
        u->x = (s16)(u->x + k);
        s += k, n -= k;
    }
}

/* ---- what the program reads ---- */
static u16 qlen(const struct unit *u) { return (u16)((u->qh - u->qt + QMAX) % QMAX); }
static void serve(struct unit *u)
{
    while (u->rd && u->qh != u->qt) {
        u8 *io = u->rd, *d = (u8 *)P32(io, IO_Data);
        u32 n = 0, max = P32(io, IO_Length);
        while (n < max && u->qh != u->qt)
            d[n++] = u->q[u->qt], u->qt = (u16)((u->qt + 1) % QMAX);
        P32(io, IO_Actual) = n;
        u->rd = (u8 *)P32(io, 0);
        done(io, 0);
    }
}
static void give(struct unit *u, const u8 *s, int n)    /* whole or not at all: never half a report */
{
    if (n > QMAX - 1 - qlen(u))
        return;
    while (n--)
        u->q[u->qh] = *s++, u->qh = (u16)((u->qh + 1) % QMAX);
}
static u8 *dec(u8 *p, u32 v)
{
    u8 t[10];
    int n = 0;
    do t[n++] = (u8)('0' + v % 10); while ((v /= 10));
    while (n) *p++ = t[--n];
    return p;
}

/* ---- sequences ---- */
static void reset(struct unit *u)
{
    u->fg = 1, u->bg = u->back = 0, u->style = u->inverse = u->conceal = u->so = 0;
    u->wrap = u->scroll = u->lnm = u->cursor = 1;
    u->plen = u->llen = u->loff = u->toff = -1;
    u->raw = 0, u->st = 0;
    for (int i = 0; i < NTAB; i++)
        P16(u->cu, CU_TabStops + 2 * i) = i < NTAB - 1 ? (u16)(8 * i) : 0xFFFF;
}
static int next_tab(struct unit *u, int x)
{
    for (int i = 0; i < NTAB && P16(u->cu, CU_TabStops + 2 * i) != 0xFFFF; i++)
        if (P16(u->cu, CU_TabStops + 2 * i) > x)
            return P16(u->cu, CU_TabStops + 2 * i) < COLS(u) ? P16(u->cu, CU_TabStops + 2 * i) : COLS(u) - 1;
    return COLS(u) - 1;
}
static int prev_tab(struct unit *u, int x)
{
    int b = 0;
    for (int i = 0; i < NTAB && P16(u->cu, CU_TabStops + 2 * i) != 0xFFFF; i++)
        if (P16(u->cu, CU_TabStops + 2 * i) < x)
            b = P16(u->cu, CU_TabStops + 2 * i);
    return b;
}
static void tab_edit(struct unit *u, int x, int set)    /* the stops kept in order, 0xFFFF after the last */
{
    u16 *t = (u16 *)(u->cu + CU_TabStops);
    int n = 0, i;
    while (n < NTAB && t[n] != 0xFFFF) n++;
    for (i = 0; i < n && t[i] < x; i++) ;
    int here = i < n && t[i] == x;
    if (set && !here && n < NTAB - 1) {
        for (int k = n + 1; k > i; k--) t[k] = t[k - 1];
        t[i] = (u16)x;
    } else if (!set && here)
        for (; i < n; i++) t[i] = t[i + 1];
}
static void sgr(struct unit *u, int a)
{
    switch (a) {
    case 0: u->fg = 1, u->bg = 0, u->style = u->inverse = u->conceal = 0; break;
    case 1: u->style |= 2; break;       /* FSF_BOLD, FSF_ITALIC, FSF_UNDERLINED */
    case 3: u->style |= 4; break;
    case 4: u->style |= 1; break;
    case 7: u->inverse = 1; break;
    case 8: u->conceal = 1; break;
    case 22: u->style &= (u8)~2; break;
    case 23: u->style &= (u8)~4; break;
    case 24: u->style &= (u8)~1; break;
    case 27: u->inverse = 0; break;
    case 28: u->conceal = 0; break;
    case 39: u->fg = 1; break;
    case 49: u->bg = 0; break;
    default:
        if (a >= 30 && a <= 37) u->fg = (u8)(a - 30);
        if (a >= 40 && a <= 47) u->bg = (u8)(a - 40);
    }
}
static void csi(struct unit *u, u8 f)
{
    int n = u->arg[0], N = n > 0 ? n : 1, m = u->arg[1], C = COLS(u), R = ROWS(u), x = u->x < C ? u->x : C - 1, y = u->y;
    int na = u->pn + 1 < NARG ? u->pn + 1 : NARG;
    u8 b[40], *p = b;
    if (u->inter == ' ') {
        if (f == 'p')
            u->cursor = n != 0;
        else if (f == 'q') {            /* the window's bounds, on the input */
            *p++ = 0x9B, *p++ = '1', *p++ = ';', *p++ = '1', *p++ = ';';
            p = dec(p, (u32)R), *p++ = ';', p = dec(p, (u32)C), *p++ = ' ', *p++ = 'r';
            give(u, b, (int)(p - b));
        }
        return;
    }
    switch (f) {
    case '@': shift(u, -N, 0, x, y, C, y + 1); break;
    case 'A': u->y = (s16)(y > N ? y - N : 0), u->x = (s16)x; break;
    case 'B': u->y = (s16)(y + N < R ? y + N : R - 1), u->x = (s16)x; break;
    case 'C': u->x = (s16)(x + N < C ? x + N : C - 1); break;
    case 'D': u->x = (s16)(x > N ? x - N : 0); break;
    case 'E': for (u->x = 0; N-- > 0 && N < R; ) down(u); break;
    case 'F': for (u->x = 0; N-- > 0 && N < R; ) upl(u); break;
    case 'H': case 'f':
        if (m < 1) m = 1;
        u->y = (s16)((N < R ? N : R) - 1), u->x = (s16)((m < C ? m : C) - 1);
        break;
    case 'I': while (N-- > 0 && u->x < C - 1) u->x = (s16)next_tab(u, u->x); break;
    case 'Z': while (N-- > 0 && u->x > 0) u->x = (s16)prev_tab(u, u->x); break;
    case 'J': blank(u, x, y, C, y + 1), blank(u, 0, y + 1, C, R); break;
    case 'K': blank(u, x, y, C, y + 1); break;
    case 'L': shift(u, 0, -N, 0, y, C, R); u->x = 0; break;
    case 'M': shift(u, 0, N, 0, y, C, R); u->x = 0; break;
    case 'P': shift(u, N, 0, x, y, C, y + 1); break;
    case 'S': shift(u, 0, N, 0, 0, C, R); break;
    case 'T': shift(u, 0, -N, 0, 0, C, R); break;
    case 'W':
        if (n <= 0) tab_edit(u, x, 1);
        else if (n == 2) tab_edit(u, x, 0);
        else if (n == 5) P16(u->cu, CU_TabStops) = 0xFFFF;
        break;
    case 'h': case 'l': {
        u8 on = f == 'h';
        if (u->priv == '?' && n == 7) u->wrap = on;
        else if (u->priv == '>' && n == 1) u->scroll = on;
        else if (!u->priv && n == 20) u->lnm = on;
        break;
    }
    case 'm':
        for (int i = 0; i < na; i++) {
            int a = u->arg[i];
            if (u->priv == '>' && i == na - 1) {        /* >N: the background of all */
                if (a >= 0 && a < 8) u->back = (u8)a;
            } else
                sgr(u, a < 0 ? 0 : a);
        }
        break;
    case 'n':
        if (n == 6) {                   /* the cursor's place, on the input */
            *p++ = 0x9B, p = dec(p, (u32)y + 1), *p++ = ';', p = dec(p, (u32)x + 1), *p++ = 'R';
            give(u, b, (int)(p - b));
        }
        break;
    case 't': u->plen = (s16)n; layout(u); break;
    case 'u': u->llen = (s16)n; layout(u); break;
    case 'x': u->loff = (s16)n; layout(u); break;
    case 'y': u->toff = (s16)n; layout(u); break;
    case '{': case '}':
        for (int i = 0; i < na; i++)
            if (u->arg[i] > 0 && u->arg[i] < 32) {
                if (f == '{') u->raw |= 1u << u->arg[i];
                else u->raw &= ~(1u << u->arg[i]);
            }
        break;
    }
}
static void control(struct unit *u, u8 c)
{
    int x = u->x < COLS(u) ? u->x : COLS(u) - 1;
    switch (c) {
    case 7: call(intui, -96, 0, 0, P32(u->win, 46), 0); break;  /* DisplayBeep(the window's screen) */
    case 8: u->x = (s16)(x > 0 ? x - 1 : 0); break;
    case 9: u->x = (s16)next_tab(u, x); break;
    case 10: if (u->lnm) u->x = 0; down(u); break;
    case 11: upl(u); break;
    case 12: blank(u, 0, 0, COLS(u), ROWS(u)); u->x = u->y = 0; break;
    case 13: u->x = 0; break;
    case 14: u->so = 0; break;          /* (the manual's order: SHIFT IN 0E undoes SHIFT OUT 0F) */
    case 15: u->so = 1; break;
    case 0x84: down(u); break;
    case 0x85: u->x = 0; down(u); break;
    case 0x88: tab_edit(u, x, 1); break;
    case 0x8D: upl(u); break;
    }
}
static int plain(u8 c) { return (c >= 0x20 && c < 0x7F) || c >= 0xA0; }
static void write(struct unit *u, const u8 *s, u32 n)
{
    cursor(u, 0);
    layout(u);
    for (u32 i = 0; i < n; ) {
        u8 c = s[i];
        if (u->st == 0 && plain(c)) {
            u32 k = i;
            while (k < n && k - i < 4096 && plain(s[k])) k++;
            text(u, s + i, (int)(k - i));
            i = k;
            continue;
        }
        i++;
        if (c == 0x9B || (u->st == 1 && c == '[')) {
            u->st = 2, u->pn = 0, u->priv = u->inter = 0;
            for (int k = 0; k < NARG; k++) u->arg[k] = -1;
        } else if (c == 0x1B)
            u->st = 1;
        else if (u->st == 1) {
            u->st = 0;
            if (c == 'c') {
                reset(u);
                layout(u);
                control(u, 12);
            } else if (c == 'D' || c == 'E' || c == 'H' || c == 'M')
                control(u, (u8)(c + 0x40));
        } else if (u->st == 2) {
            if (c >= '0' && c <= '9') {
                if (u->pn < NARG) {
                    s16 *a = &u->arg[u->pn];
                    *a = (s16)(*a < 0 ? c - '0' : *a < 1000 ? *a * 10 + c - '0' : *a);
                }
            } else if (c == ';') {
                if (u->pn < NARG) u->pn++;
            } else if (c == '?' || c == '>')
                u->priv = c;
            else if (c == ' ')
                u->inter = c;
            else if (c >= 0x40 && c <= 0x7E) {
                u->st = 0;
                csi(u, c);
            } else if (c < 0x20)        /* (a control inside a sequence: done, the sequence goes on) */
                control(u, c);
            else
                u->st = 0;
        } else
            control(u, c);
    }
    cursor(u, 1);
    P16(u->cu, CU_XCP) = P16(u->cu, CU_XCCP) = (u16)(u->x < COLS(u) ? u->x : COLS(u) - 1);
    P16(u->cu, CU_YCP) = P16(u->cu, CU_YCCP) = (u16)u->y;
    P8(u->cu, CU_FgPen) = u->fg, P8(u->cu, CU_BgPen) = u->bg, P8(u->cu, CU_AlgoStyle) = u->style;
}

/* ---- the device's calls ---- */
static struct unit *unit_of(const u8 *io)
{
    struct unit *u = units;
    while (u && (u32)u != P32(io, IO_Unit)) u = u->next;
    return u;
}
static void open_it(u8 *io)
{
    static u32 rq[8];                   /* (an IORequest for the runtime's library base) */
    struct unit *u;
    u8 *w = (u8 *)P32(io, IO_Data), *f;
    P8(io, IO_Error) = (u8)IOERR_OPENFAIL;
    P32(io, IO_Unit) = 0;
    if (!gfx) gfx = (u8 *)call(zl_sys, -552, 36, 0, 0, (u32)"graphics.library");
    if (!intui) intui = (u8 *)call(zl_sys, -552, 36, 0, 0, (u32)"intuition.library");
    if (!libbase && !call(zl_sys, -444, 0xFFFFFFFFu, 0, (u32)"console.device", (u32)rq))
        libbase = (u8 *)rq[5];
    if (!w || !gfx || !intui || !P32(w, WD_RPort) || !(f = (u8 *)P32(P32(w, WD_RPort), 52)))
        return;
    if (!(u = (struct unit *)AllocVec(sizeof *u, MEMF_PUBLIC | MEMF_CLEAR)))
        return;
    u8 *c = u->cu;
    zl_copy(u->rp, (void *)P32(w, WD_RPort), RP_SIZE);
    P32(u->rp, 8) = 0;                  /* (no area pattern of the program's) */
    P8(u->rp, 24) = 0xFF, P8(u->rp, 29) = 0;
    if (P8(f, 23) & 0x20) {             /* FPF_PROPORTIONAL: no grid in it; topaz 8 */
        static const u32 ta[2] = { (u32)"topaz.font", 0x00080000 };
        u8 *t = (u8 *)call(gfx, -72, 0, 0, (u32)ta, 0);
        if (t) f = t;
    }
    call(gfx, -66, 0, 0, (u32)f, (u32)u->rp);   /* SetFont */
    u->win = w;
    P32(c, CU_Window) = (u32)w, P32(c, CU_Font) = (u32)f;
    P16(c, CU_YRSize) = P16(c, CU_TxHeight) = P16(f, 20);
    P16(c, CU_XRSize) = P16(c, CU_TxWidth) = P16(f, 24) ? P16(f, 24) : 8;
    P16(c, CU_TxBaseline) = P16(f, 26);
    P8(c, CU_Mask) = 0xFF, P8(c, CU_FgPen) = 1, P8(c, CU_DrawMode) = 1;
    pens(u);
    reset(u);
    layout(u);
    u->next = units, units = u;
    P32(io, IO_Unit) = (u32)u;
    P8(io, IO_Error) = 0;
    cursor(u, 1);
}
void c_CnAbortIO(u8 *io)
{
    struct unit *u = io ? unit_of(io) : 0;
    if (!u)
        return;
    u8 *p = 0;
    for (u8 *r = u->rd; r; p = r, r = (u8 *)P32(r, 0))
        if (r == io) {
            if (p) P32(p, 0) = P32(r, 0);
            else u->rd = (u8 *)P32(r, 0);
            done(io, IOERR_ABORTED);
            return;
        }
}
void c_CnUnit(u32 on, u8 *io)
{
    if (on) {
        open_it(io);
        return;
    }
    struct unit *u = unit_of(io), **l = &units;
    if (!u)
        return;
    while (u->rd) c_CnAbortIO(u->rd);
    while (*l != u) l = &(*l)->next;
    *l = u->next;                       /* (nothing drawn: the window may be closed already) */
    P32(io, IO_Unit) = 0;
    FreeVec(u);
}
void c_CnBeginIO(u8 *io)
{
    struct unit *u = unit_of(io);
    P8(io, 8) = 5;                      /* NT_MESSAGE: in progress */
    P8(io, IO_Error) = 0;
    P32(io, IO_Actual) = 0;
    if (!u) {
        done(io, IOERR_NOCMD);
        return;
    }
    switch (P16(io, IO_Command)) {
    case 2:                             /* CMD_READ */
        if (!P32(io, IO_Data) || !P32(io, IO_Length)) {
            done(io, 0);
            return;
        }
        if (u->qh == u->qt)
            P8(io, IO_Flags) &= (u8)~IOF_QUICK;
        P32(io, 0) = 0;
        if (u->rd) {
            u8 *r = u->rd;
            while (P32(r, 0)) r = (u8 *)P32(r, 0);
            P32(r, 0) = (u32)io;
        } else
            u->rd = io;
        serve(u);
        return;
    case 3: {                           /* CMD_WRITE */
        const u8 *s = (const u8 *)P32(io, IO_Data);
        u32 n = P32(io, IO_Length);
        if (s && n == 0xFFFFFFFFu)
            n = zl_strlen((const char *)s);
        if (s && n)
            write(u, s, n);
        P32(io, IO_Actual) = n;
        done(io, 0);
        serve(u);                       /* (a report asked for) */
        return;
    }
    case 1:                             /* CMD_RESET */
        cursor(u, 0);
        reset(u);
        layout(u);
        cursor(u, 1);
        /* fall through */
    case 5:                             /* CMD_CLEAR: the input not read yet */
        u->qh = u->qt;
        done(io, 0);
        return;
    case 8:                             /* CMD_FLUSH */
        for (u8 *r = u->rd; r; ) {
            u8 *n = (u8 *)P32(r, 0);
            done(r, IOERR_ABORTED);
            r = n;
        }
        u->rd = 0;
        /* fall through */
    case 4: case 6: case 7:             /* CMD_UPDATE, STOP, START */
    case 10: case 12:                   /* CD_SETKEYMAP, CD_SETDEFAULTKEYMAP: the desktop's keymap stays */
        done(io, 0);
        return;
    default:                            /* (CD_ASKKEYMAP among them: there is no struct KeyMap to give) */
        done(io, IOERR_NOCMD);
    }
}
s32 c_CnRawKeyConvert(u32 ie, u32 buf, u32 len, u32 map)
{
    u32 r[14] = { [A(0)] = ie, [A(1)] = buf, [D(1)] = len, [A(2)] = map };
    return libbase ? (s32)zl_call(libbase, -48, r) : 0;
}
/* the runtime's event for a window (gintui.c): {window, class, code, qualifier, x, y}: a key its IDCMP did not take
 * (IECLASS_RAWKEY 1), a mouse button (2), its close gadget (11), its new size (12) */
void c_CnEvent(const u32 *e)
{
    u8 b[64], *p = b;
    for (struct unit *u = units; u; u = u->next) {
        if ((u32)u->win != e[0])
            continue;
        if (e[1] == 12) {
            cursor(u, 0);               /* (at the old place, then again in the new grid) */
            layout(u);
            cursor(u, 1);
        }
        if (u->raw >> e[1] & 1) {       /* CSI class;subclass;code;qualifiers;x;y;seconds;microseconds| */
            u32 tv[2] = { 0, 0 };
            call(intui, -84, 0, 0, (u32)&tv[0], (u32)&tv[1]);   /* CurrentTime */
            const u32 v[8] = { e[1], 0, e[2], e[3], e[4], e[5], tv[0], tv[1] };
            *p++ = 0x9B;
            for (int i = 0; i < 8; i++)
                p = dec(p, v[i]), *p++ = i < 7 ? ';' : '|';
            give(u, b, (int)(p - b));
        } else if (e[1] == 1 && !(e[2] & 0x80)) {
            u32 ie[6] = { 0, 0x01000000u | e[2], e[3] << 16, 0, 0, 0 };        /* struct InputEvent */
            s32 n = c_CnRawKeyConvert((u32)ie, (u32)b, sizeof b, 0);
            if (n > 0)
                give(u, b, n);
        }
        serve(u);
    }
}
