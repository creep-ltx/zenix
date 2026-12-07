/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's intuition and the window side of graphics (DESIGN D57, docs/d57-zine-guest.md 12.5-12.6): the
 * public screen is the desktop; each Amiga window is a desktop window of kind WK_GUEST whose whole picture, the Amiga
 * frame included, is a planar canvas in the guest's memory, drawn by the CPU (bdraw.c) and shown by DPY_CANVAS; the
 * desktop's events become IDCMP messages. Written from the RKRM's intuition autodocs and the NDK's names and numbers. */
#include "guest.h"
#include "../../display/display.h"

#define NWIN 8
struct gw {
    u8 *w;                              /* the Window (0: a free slot) */
    int id;                             /* the desktop's window */
    u8 *rp, *bm, *layer;
    u8 *planes;                         /* the canvas: depth planes of psize bytes, one after another */
    u32 bytes;                          /* planes' allocation */
    u16 cw, ch, bpr;                    /* its size; a plane's line */
    u32 psize;
    s16 dx0, dy0, dx1, dy1;             /* the changed rectangle (dx1 <= dx0: none) */
    u8 closing;                         /* the left button went down on the close gadget */
    u8 *port;                           /* the UserPort the runtime made (0: the program's own, or none) */
};
static struct gw wins[NWIN];
static int dpy_ok, depth;
static u8 *pubscr, *dri;
static u16 pens[12];
static u32 last_flush;
static const u32 zero_keys;             /* RAWKEY's IAddress: no earlier keys (dead keys) */

int gx_dpy_port(void) { return dpy_ok ? dpy_port() : -1; }

void gx_intui_init(void) {}

/* the Workbench's pens on the desktop: the desktop palette's nearest colours to Workbench 3.1's first eight */
static int nearest(const u16 *pal, int n, u16 want)
{
    int best = 0, bd = 1 << 30;
    for (int i = 0; i < n; i++) {
        int dr = (pal[i] >> 8 & 15) - (want >> 8 & 15), dg = (pal[i] >> 4 & 15) - (want >> 4 & 15),
            db = (pal[i] & 15) - (want & 15), d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
        if (d < bd)
            bd = d, best = i;
    }
    return best;
}

static int display(void)
{
    if (dpy_ok)
        return 0;
    int r = dpy_open(G.name);
    if (r < 0) {
        gx_say("the desktop: %s", zwhy(r == -ECONNREFUSED ? "no display service" : "cannot be opened"));
        return r;
    }
    dpy_ok = 1;
    depth = dpy_depth > 4 ? 4 : dpy_depth;
    u16 pal[16];
    int n = 1 << depth;
    memset(pal, 0, sizeof pal);
    dpy_palette(pal, n);
    static const u16 wb[4] = { 0xAAA, 0x000, 0xFFF, 0x68B };    /* grey, black, white, blue */
    int g = nearest(pal, n, wb[0]), k = nearest(pal, n, wb[1]), w = nearest(pal, n, wb[2]), b = nearest(pal, n, wb[3]);
    /* DETAIL BLOCK TEXT SHINE SHADOW FILL FILLTEXT BACKGROUND HIGHLIGHTTEXT BARDETAIL BARBLOCK BARTRIM */
    u16 p[12] = { (u16)g, (u16)k, (u16)k, (u16)w, (u16)k, (u16)b, (u16)k, (u16)g, (u16)w, (u16)k, (u16)w, (u16)k };
    memcpy(pens, p, sizeof p);
    return 0;
}

/* ---- the public screen (12.6) ---- */
u32 g_LockPubScreen(const char *name)
{
    if (name && strcmp(name, "Workbench"))
        return 0;
    if (display() < 0)
        return 0;
    if (!pubscr) {
        u8 *s = (u8 *)gx_alloc(SC_SIZEOF + ZO_TextAttr_SIZEOF + 12 * 2 + 2 + DRI_SIZEOF, MEMF_PUBLIC | MEMF_CLEAR);
        if (!s)
            return 0;
        u8 *ta = s + SC_SIZEOF, *pn = ta + ZO_TextAttr_SIZEOF, *d = pn + 26;
        P32(ta, ZO_TextAttr_ta_Name) = (u32)"topaz.font";
        P16(ta, ZO_TextAttr_ta_YSize) = 8;
        P16(s, SC_Width) = dpy_w;
        P16(s, SC_Height) = dpy_h;
        P32(s, SC_Title) = P32(s, SC_DefaultTitle) = (u32)"Zenix desktop";
        P8(s, SC_BarHeight) = 10;
        P8(s, SC_WBorTop) = 2, P8(s, SC_WBorLeft) = 4, P8(s, SC_WBorRight) = 4, P8(s, SC_WBorBottom) = 2;
        P32(s, SC_Font) = (u32)ta;
        u8 *bm = s + SC_BitMap;         /* the true size and depth, no planes: drawing there draws nothing */
        P16(bm, ZO_BitMap_BytesPerRow) = (u16)((dpy_w + 15) / 16 * 2);
        P16(bm, ZO_BitMap_Rows) = dpy_h;
        P8(bm, ZO_BitMap_Depth) = (u8)depth;
        P32(s, SC_RastPort + RP_BitMap) = (u32)bm;
        P32(s, SC_RastPort + RP_Font) = P32(G.gfx, ZO_GfxBase_DefaultFont);
        for (int i = 0; i < 12; i++)
            P16(pn, 2 * i) = pens[i];
        P16(pn, 24) = 0xFFFF;
        P16(d, 0) = 2;                  /* dri_Version */
        P16(d, 2) = 12;                 /* dri_NumPens */
        P32(d, 4) = (u32)pn;
        P32(d, 8) = P32(G.gfx, ZO_GfxBase_DefaultFont);
        P16(d, 12) = (u16)depth;
        P16(d, 14) = 44, P16(d, 16) = 44;
        P32(d, 18) = 1;                 /* DRIF_NEWLOOK */
        pubscr = s;
        dri = d;
    }
    return (u32)pubscr;
}
void g_UnlockPubScreen(const char *name, u32 s) { (void)name, (void)s; }
u32 g_GetScreenDrawInfo(u8 *s) { return s && s == pubscr ? (u32)dri : 0; }
void g_FreeScreenDrawInfo(u8 *s, u8 *d) { (void)s, (void)d; }

/* ---- the canvas ---- */
static struct gw *gw_of(u8 *w)
{
    for (int i = 0; i < NWIN; i++)
        if (w && wins[i].w == w)
            return &wins[i];
    return 0;
}

static void dirty(struct gw *g, int x0, int y0, int x1, int y1)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g->cw) x1 = g->cw;
    if (y1 > g->ch) y1 = g->ch;
    if (x1 <= x0 || y1 <= y0)
        return;
    if (g->dx1 <= g->dx0) {
        g->dx0 = (s16)x0, g->dy0 = (s16)y0, g->dx1 = (s16)x1, g->dy1 = (s16)y1;
        return;
    }
    if (x0 < g->dx0) g->dx0 = (s16)x0;
    if (y0 < g->dy0) g->dy0 = (s16)y0;
    if (x1 > g->dx1) g->dx1 = (s16)x1;
    if (y1 > g->dy1) g->dy1 = (s16)y1;
}

/* the rectangle shown (12.5): one band a request, at most 16 KB of planes */
static void show(struct gw *g, int x0, int y0, int x1, int y1)
{
    if (!g->id || x1 <= x0 || y1 <= y0)
        return;
    int wx0 = x0 & ~15, wx1 = (x1 + 15) & ~15;
    u32 rowb = (u32)(wx1 - wx0) / 8 * (u32)depth;
    int band = (int)(16384 / (rowb ? rowb : 1));
    if (band < 1)
        band = 1;
    for (int y = y0; y < y1; y += band) {
        int h = y1 - y < band ? y1 - y : band;
        struct dpycanvas c = { sizeof c, (u32)g->planes, g->psize, g->bpr, (u16)depth, (s16)x0, (s16)y, (u16)(x1 - x0),
                               (u16)h };
        int r = dpy_call(DPY_CANVAS, (u32)g->id, (u32)&c, 0, 0);
        if (r < 0) {
            static u8 said;
            if (!said++)
                gx_say("the desktop refused the window's picture (%s)", zwhy(r == -EINVAL ? "invalid argument" :
                       r == -EFAULT ? "bad address" : r == -E2BIG ? "too big" : "an error"));
            return;
        }
    }
}

static void flush(struct gw *g)
{
    if (g->dx1 > g->dx0)
        show(g, g->dx0, g->dy0, g->dx1, g->dy1);
    g->dx1 = g->dx0 = 0;
}

/* the program draws through graphics' calls straight into the canvas (bdraw.c), and its calls do not say where: the
 * stubs of the drawing calls set gx_drawn (gstub.S CFD), and then every window counts as changed at the next show */
u8 gx_drawn;
static void mark_all(void)
{
    for (int i = 0; i < NWIN; i++)
        if (wins[i].w)
            dirty(&wins[i], 0, 0, wins[i].cw, wins[i].ch);
}

void gx_flush_all(void)
{
    if (!dpy_ok)
        return;
    if (gx_drawn) {
        gx_drawn = 0;
        mark_all();
    }
    for (int i = 0; i < NWIN; i++)
        if (wins[i].w)
            flush(&wins[i]);
    last_flush = gx_now();
}

/* ---- the frame (12.5): drawn into the canvas from the DrawInfo's pens ---- */
static void frame(struct gw *g)
{
    u8 *w = g->w, *rp = g->rp;
    u32 fl = P32(w, WD_Flags);
    int W = g->cw, H = g->ch, bl = P8(w, WD_BorderLeft), bt = P8(w, WD_BorderTop), br = P8(w, WD_BorderRight),
        bb = P8(w, WD_BorderBottom);
    if (fl & WFLG_BORDERLESS)
        return;
    u8 fg = P8(rp, RP_FgPen), bg = P8(rp, RP_BgPen), md = P8(rp, RP_DrawMode);
    s16 cx = S16(rp, RP_cp_x), cy = S16(rp, RP_cp_y);
    int act = (fl & WFLG_WINDOWACTIVE) != 0;
    int shine = pens[3], shadow = pens[4], fill = act ? pens[5] : pens[7], bgp = pens[7];
    P8(rp, RP_DrawMode) = 1;
    c_SetAPen(rp, (u32)bgp);            /* the borders */
    c_RectFill(rp, 0, 0, W - 1, bt - 1);
    c_RectFill(rp, 0, 0, bl - 1, H - 1);
    c_RectFill(rp, W - br, 0, W - 1, H - 1);
    c_RectFill(rp, 0, H - bb, W - 1, H - 1);
    c_SetAPen(rp, (u32)fill);           /* the title bar */
    if (bt > 2)
        c_RectFill(rp, 1, 1, W - 2, bt - 2);
    c_SetAPen(rp, (u32)shine);          /* the raised edge: light top left, dark bottom right */
    c_Move(rp, 0, (u32)(H - 1)), c_Draw(rp, 0, 0), c_Draw(rp, W - 1, 0);
    c_SetAPen(rp, (u32)shadow);
    c_Draw(rp, W - 1, H - 1), c_Draw(rp, 0, H - 1);
    if (bt > 2) {                       /* the inside's sunken edge */
        c_Move(rp, (u32)(bl - 1), (u32)(H - bb)), c_Draw(rp, bl - 1, bt - 1), c_Draw(rp, W - br, bt - 1);
        c_SetAPen(rp, (u32)shine);
        c_Draw(rp, W - br, H - bb), c_Draw(rp, bl - 1, H - bb);
    }
    int gx0 = 1;
    if ((fl & WFLG_CLOSEGADGET) && bt > 6) {    /* the close gadget: a raised box with a dot */
        int s = bt - 2;
        c_SetAPen(rp, (u32)shine), c_Move(rp, 1, (u32)(bt - 2)), c_Draw(rp, 1, 1), c_Draw(rp, s + 1, 1);
        c_SetAPen(rp, (u32)shadow), c_Draw(rp, s + 1, bt - 2), c_Draw(rp, 1, bt - 2);
        c_SetAPen(rp, (u32)shine);
        c_RectFill(rp, s / 2 - 1, bt / 2 - 2, s / 2 + 3, bt / 2 + 1);
        c_SetAPen(rp, (u32)shadow);
        c_Move(rp, (u32)(s / 2 - 1), (u32)(bt / 2 + 1)), c_Draw(rp, s / 2 - 1, bt / 2 - 2), c_Draw(rp, s / 2 + 3, bt / 2 - 2);
        gx0 = s + 3;
    }
    int gx1 = W - 2;
    if ((fl & WFLG_DEPTHGADGET) && bt > 6) {    /* the depth gadget: two overlapping boxes */
        int s = bt - 2, x = W - 2 - s;
        c_SetAPen(rp, (u32)shine), c_Move(rp, (u32)x, (u32)(bt - 2)), c_Draw(rp, x, 1), c_Draw(rp, x + s, 1);
        c_SetAPen(rp, (u32)shadow), c_Draw(rp, x + s, bt - 2), c_Draw(rp, x, bt - 2);
        c_Move(rp, (u32)(x + 3), 3), c_Draw(rp, x + s - 6, 3), c_Draw(rp, x + s - 6, bt - 6), c_Draw(rp, x + 3, bt - 6),
            c_Draw(rp, x + 3, 3);
        c_SetAPen(rp, (u32)shine), c_RectFill(rp, x + 6, 5, x + s - 3, bt - 4);
        gx1 = x - 2;
    }
    if (fl & WFLG_SIZEGADGET) {         /* the size gadget at the bottom right */
        int x = W - br, y = H - bb;
        c_SetAPen(rp, (u32)shadow);
        c_Move(rp, (u32)(x + 2), (u32)(H - 3)), c_Draw(rp, W - 3, H - 3), c_Draw(rp, W - 3, y + 2);
        c_Draw(rp, x + 2, H - 3);
    }
    const char *t = (const char *)P32(w, WD_Title);
    if (t && bt > 8) {
        u32 n = strlen(t), room = gx1 > gx0 + 4 ? (u32)(gx1 - gx0 - 4) / 8 : 0;
        P8(rp, RP_DrawMode) = 0;        /* JAM1 */
        c_SetAPen(rp, act ? pens[6] : pens[2]);
        c_Move(rp, (u32)(gx0 + 4), (u32)((bt - 8) / 2 + 6));
        c_Text(rp, (const u8 *)t, n < room ? n : room);
    }
    P8(rp, RP_FgPen) = fg, P8(rp, RP_BgPen) = bg, P8(rp, RP_DrawMode) = md;
    S16(rp, RP_cp_x) = cx, S16(rp, RP_cp_y) = cy;
    dirty(g, 0, 0, W, H);
}

/* the canvas at the window's size: allocated (fast RAM where there is some), the old pixels kept where they fit */
static int canvas(struct gw *g, int W, int H)
{
    u32 bpr = (u32)(W + 15) / 16 * 2, ps = bpr * (u32)H, bytes = ps * (u32)depth;
    u8 *p = (u8 *)gx_alloc(bytes ? bytes : 2, MEMF_PUBLIC | MEMF_CLEAR);
    if (!p)
        return -ENOMEM;
    if (pens[7])
        for (int k = 0; k < depth; k++)
            if (pens[7] >> k & 1)
                memset(p + (u32)k * ps, 0xFF, ps);
    if (g->planes) {                    /* the old inside kept (not its right and bottom borders: drawn again) */
        int ow = g->cw - P8(g->w, WD_BorderRight), oh = g->ch - P8(g->w, WD_BorderBottom);
        u32 cb = (u32)(ow > 0 ? ow : 0) / 8;
        if (cb > bpr)
            cb = bpr;
        int ch = H < oh ? H : oh;
        for (int k = 0; k < depth; k++)
            for (int y = 0; y < ch; y++)
                memcpy(p + (u32)k * ps + (u32)y * bpr, g->planes + (u32)k * g->psize + (u32)y * g->bpr, cb);
        zx_FreeMem((u32)g->planes, g->bytes);
    }
    g->planes = p, g->bytes = bytes ? bytes : 2, g->cw = (u16)W, g->ch = (u16)H, g->bpr = (u16)bpr, g->psize = ps;
    u8 *bm = g->bm;
    P16(bm, ZO_BitMap_BytesPerRow) = (u16)bpr;
    P16(bm, ZO_BitMap_Rows) = (u16)H;
    P8(bm, ZO_BitMap_Depth) = (u8)depth;
    for (int k = 0; k < 8; k++)
        P32(bm, ZO_BitMap_Planes + 4 * k) = k < depth ? (u32)(p + (u32)k * ps) : 0;
    u8 *w = g->w;
    P16(w, WD_Width) = (u16)W, P16(w, WD_Height) = (u16)H;
    P16(w, WD_GZZWidth) = (u16)(W - P8(w, WD_BorderLeft) - P8(w, WD_BorderRight));
    P16(w, WD_GZZHeight) = (u16)(H - P8(w, WD_BorderTop) - P8(w, WD_BorderBottom));
    S16(g->layer, LY_MinX + 4) = (s16)(W - 1), S16(g->layer, LY_MinX + 6) = (s16)(H - 1);
    return 0;
}

/* ---- windows (12.6) ---- */
#define TAG(n) (0x80000063u + (n))      /* WA_Dummy + n */
u32 g_OpenWindowTagList(const u8 *nw, const u32 *tags)
{
    s32 x = 0, y = 0, W = 0, H = 0, iw = 0, ih = 0, minw = 0, minh = 0, maxw = 0, maxh = 0;
    u32 idcmp = 0, fl = 0;
    const char *title = 0;
    if (nw) {
        x = S16(nw, 0), y = S16(nw, 2), W = S16(nw, 4), H = S16(nw, 6);
        idcmp = P32(nw, 10), fl = P32(nw, 14), title = (const char *)P32(nw, 26);
        minw = S16(nw, 38), minh = S16(nw, 40), maxw = P16(nw, 42), maxh = P16(nw, 44);
        if (P16(nw, 46) != 1 && P16(nw, 46) != 0)  /* Type: WBENCHSCREEN 1 or a custom screen 15 */
            return gx_say("a window on a custom screen: guest mode has the public screen only"), 0;
    }
    for (const u32 *t = tags; t; t += 2) {
        u32 tag = t[0], d = t[1];
        if (tag == 0)
            break;
        if (tag == 1)
            continue;
        if (tag == 2) {
            if (!d)
                break;
            t = (const u32 *)d - 2;
            continue;
        }
        if (tag == 3) {
            t += 2 * d;
            continue;
        }
        switch (tag - 0x80000063u) {
        case 1: x = (s32)d; break;
        case 2: y = (s32)d; break;
        case 3: W = (s32)d; break;
        case 4: H = (s32)d; break;
        case 7: idcmp = d; break;
        case 8: fl = d; break;
        case 0xB: title = (const char *)d; break;
        case 0xD: return gx_say("a window on a custom screen: guest mode has the public screen only"), 0;
        case 0xF: minw = (s32)d; break;
        case 0x10: minh = (s32)d; break;
        case 0x11: maxw = (s32)d; break;
        case 0x12: maxh = (s32)d; break;
        case 0x13: iw = (s32)d; break;
        case 0x14: ih = (s32)d; break;
        case 0x1E: fl = d ? fl | WFLG_SIZEGADGET : fl & ~WFLG_SIZEGADGET; break;
        case 0x1F: fl = d ? fl | WFLG_DRAGBAR : fl & ~WFLG_DRAGBAR; break;
        case 0x20: fl = d ? fl | WFLG_DEPTHGADGET : fl & ~WFLG_DEPTHGADGET; break;
        case 0x21: fl = d ? fl | WFLG_CLOSEGADGET : fl & ~WFLG_CLOSEGADGET; break;
        case 0x23: fl = d ? fl | 0x200 : fl & ~0x200u; break;          /* WA_ReportMouse */
        case 0x25: fl = d ? fl | WFLG_BORDERLESS : fl & ~WFLG_BORDERLESS; break;
        case 0x26: fl = d ? fl | WFLG_ACTIVATE : fl & ~WFLG_ACTIVATE; break;
        case 0x27: fl = d ? fl | 0x10000 : fl & ~0x10000u; break;      /* WA_RMBTrap */
        case 0x2E: fl = d ? fl | WFLG_GIMMEZEROZERO : fl & ~WFLG_GIMMEZEROZERO; break;
        default: break;
        }
    }
    if (fl & WFLG_GIMMEZEROZERO)
        return gx_say("a GimmeZeroZero window, which guest mode does not have yet"), 0;
    u8 *s = (u8 *)g_LockPubScreen(0);
    if (!s)
        return 0;
    struct gw *g = 0;
    for (int i = 0; i < NWIN && !g; i++)
        if (!wins[i].w)
            g = &wins[i];
    if (!g)
        return gx_say("more than %d windows", NWIN), 0;
    u8 *m = (u8 *)gx_alloc(WD_SIZEOF + RP_SIZEOF + ZO_BitMap_SIZEOF + LY_SIZEOF, MEMF_PUBLIC | MEMF_CLEAR);
    if (!m)
        return 0;
    memset(g, 0, sizeof *g);
    u8 *w = m;
    g->w = w, g->rp = m + WD_SIZEOF, g->bm = g->rp + RP_SIZEOF, g->layer = g->bm + ZO_BitMap_SIZEOF;
    /* the borders as AmigaOS's: the title bar the screen's WBorTop + the font's height + 1 (review B 11) */
    int deco = (fl & (WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET)) || title;
    int bl = 4, br = 4, bt = deco ? P8(s, SC_WBorTop) + 8 + 1 : P8(s, SC_WBorTop), bb = 2;
    if (fl & WFLG_SIZEGADGET) {
        if (fl & 0x10)                  /* WFLG_SIZEBRIGHT */
            br = 18;
        else
            bb = 10;
    }
    if (fl & WFLG_BORDERLESS)
        bl = br = bt = bb = 0;
    P8(w, WD_BorderLeft) = (u8)bl, P8(w, WD_BorderTop) = (u8)bt, P8(w, WD_BorderRight) = (u8)br, P8(w, WD_BorderBottom) = (u8)bb;
    if (iw)
        W = iw + bl + br;
    if (ih)
        H = ih + bt + bb;
    if (W <= 0)
        W = dpy_w - x;
    if (H <= 0)
        H = dpy_h - y;
    if (W < bl + br + 8) W = bl + br + 8;
    if (H < bt + bb + 4) H = bt + bb + 4;
    if (W > dpy_w) W = dpy_w;
    if (H > dpy_h) H = dpy_h;
    P32(w, WD_Flags) = fl & ~WFLG_WINDOWACTIVE;
    P32(w, WD_Title) = (u32)title;
    P32(w, WD_WScreen) = (u32)s;
    P32(w, WD_RPort) = (u32)g->rp;
    P32(w, WD_IFont) = P32(G.gfx, ZO_GfxBase_DefaultFont);
    P32(w, WD_WLayer) = (u32)g->layer;
    P16(w, WD_MinWidth) = (u16)minw, P16(w, WD_MinHeight) = (u16)minh;
    P16(w, WD_MaxWidth) = (u16)maxw, P16(w, WD_MaxHeight) = (u16)maxh;
    S16(w, WD_LeftEdge) = (s16)x, S16(w, WD_TopEdge) = (s16)y;
    u8 *rp = g->rp;
    P32(rp, RP_Layer) = (u32)g->layer;
    P32(rp, RP_BitMap) = (u32)g->bm;
    P8(rp, RP_Mask) = 0xFF;
    P8(rp, RP_FgPen) = 1;
    P8(rp, RP_BgPen) = (u8)pens[7];     /* the window's background (the DrawInfo's BACKGROUNDPEN, 12.5) */
    P8(rp, RP_DrawMode) = 1;            /* JAM2 */
    c_SetFont(rp, (u8 *)P32(G.gfx, ZO_GfxBase_DefaultFont));
    P32(g->layer, 12) = (u32)rp;        /* the Layer's rp */
    if (canvas(g, W, H) < 0) {
        zx_FreeMem((u32)m, WD_SIZEOF + RP_SIZEOF + ZO_BitMap_SIZEOF + LY_SIZEOF);
        g->w = 0;
        return 0;
    }
    struct dpywin d;
    memset(&d, 0, sizeof d);
    d.kind = WK_GUEST;
    d.x = (short)x, d.y = (short)y, d.w = (unsigned short)W, d.h = (unsigned short)H;
    if (fl & WFLG_SIZEGADGET) {
        d.minw = (unsigned short)(minw > 0 ? minw : bl + br + 40);
        d.minh = (unsigned short)(minh > 0 ? minh : bt + bb + 10);
        d.maxw = (unsigned short)(maxw > 0 && maxw < 4096 ? maxw : 0);
        d.maxh = (unsigned short)(maxh > 0 && maxh < 4096 ? maxh : 0);
    } else
        d.minw = d.maxw = (unsigned short)W, d.minh = d.maxh = (unsigned short)H;
    snprintf(d.title, sizeof d.title, "%s", title ? title : G.name);
    int id = dpy_newwin(&d);
    if (id < 0) {
        gx_say("the desktop refused the window (%s)", zwhy(id == -ENOMEM ? "out of memory" : "an error"));
        zx_FreeMem((u32)g->planes, g->bytes);
        zx_FreeMem((u32)m, WD_SIZEOF + RP_SIZEOF + ZO_BitMap_SIZEOF + LY_SIZEOF);
        g->w = 0;
        return 0;
    }
    g->id = id;
    S16(w, WD_LeftEdge) = d.x, S16(w, WD_TopEdge) = d.y;
    if (idcmp) {
        g->port = (u8 *)c_CreateMsgPort();
        P32(w, WD_UserPort) = (u32)g->port;
    }
    P32(w, WD_IDCMPFlags) = idcmp;
    frame(g);
    return (u32)w;
}

u32 g_OpenWindow(const u8 *nw) { return g_OpenWindowTagList(nw, 0); }

/* an IntuiMessage: 52 bytes, then the runtime's mark and the window (gx_imsg_reply knows its own by them) */
static int dbg = -1;                    /* $ZINE_GDEBUG: every desktop event said on the error output */
#define IM_MARK 0x47494D53u             /* "GIMS" */
static void post(struct gw *g, u32 cls, u32 code, u32 qual, u32 iaddr, s32 mx, s32 my)
{
    u8 *w = g->w, *port = (u8 *)P32(w, WD_UserPort);
    if (dbg > 0)
        dprintf(2, "zine: post %x to %x (idcmp %x)\n", cls, (u32)port, P32(w, WD_IDCMPFlags));
    if (!port || !(P32(w, WD_IDCMPFlags) & cls))
        return;
    u8 *m = (u8 *)gx_alloc(IM_SIZEOF + 8, MEMF_PUBLIC | MEMF_CLEAR);
    if (!m)
        return;
    P16(m, ZO_Message_mn_Length) = IM_SIZEOF;
    P32(m, IM_Class) = cls;
    P16(m, IM_Code) = (u16)code;
    P16(m, IM_Qualifier) = (u16)qual;
    P32(m, IM_IAddress) = iaddr;
    S16(m, IM_MouseX) = (s16)mx, S16(m, IM_MouseY) = (s16)my;
    u32 t = sys_time(), tk = gx_now();
    P32(m, IM_Seconds) = t > 252460800u ? t - 252460800u : 0;
    P32(m, IM_Micros) = tk % 100 * 10000;
    P32(m, IM_IDCMPWindow) = (u32)w;
    P32(m, IM_SIZEOF) = IM_MARK;
    P32(m, IM_SIZEOF + 4) = (u32)w;
    P8(m, ZO_Node_ln_Type) = NT_MESSAGE;
    c_AddTail((struct zlist *)(port + ZO_MsgPort_mp_MsgList), (struct znode *)m);
    gx_wake((u8 *)P32(port, ZO_MsgPort_mp_SigTask), 1u << (P8(port, ZO_MsgPort_mp_SigBit) & 31));
}

int gx_imsg_reply(u8 *m)
{
    if (P32(m, IM_SIZEOF) != IM_MARK || P16(m, ZO_Message_mn_Length) != IM_SIZEOF ||
        c_TypeOfMem((u32)m + IM_SIZEOF + 7) == 0)
        return 0;
    P32(m, IM_SIZEOF) = 0;
    zx_FreeMem((u32)m, IM_SIZEOF + 8);
    return 1;
}

void g_CloseWindow(u8 *w)
{
    struct gw *g = gw_of(w);
    if (!g)
        return;
    if (g->id)
        dpy_destroy(g->id);
    u8 *port = (u8 *)P32(w, WD_UserPort);
    if (port) {                         /* its messages not yet taken go with it */
        struct zlist *l = (struct zlist *)(port + ZO_MsgPort_mp_MsgList);
        for (struct znode *n = l->head, *nx; n->succ; n = nx) {
            nx = n->succ;
            if (P32(n, IM_SIZEOF) == IM_MARK && P32(n, IM_SIZEOF + 4) == (u32)w) {
                c_Remove(n);
                gx_imsg_reply((u8 *)n);
            }
        }
    }
    if (g->port)
        c_DeleteMsgPort(g->port);
    zx_FreeMem((u32)g->planes, g->bytes);
    zx_FreeMem((u32)w, WD_SIZEOF + RP_SIZEOF + ZO_BitMap_SIZEOF + LY_SIZEOF);
    g->w = 0;
}

u32 g_ModifyIDCMP(u8 *w, u32 f)
{
    struct gw *g = gw_of(w);
    if (!g)
        return 0;
    if (f && !P32(w, WD_UserPort)) {
        g->port = (u8 *)c_CreateMsgPort();
        P32(w, WD_UserPort) = (u32)g->port;
    }
    P32(w, WD_IDCMPFlags) = f;
    return 1;
}

void g_SetWindowTitles(u8 *w, const char *t, const char *st)
{
    (void)st;
    struct gw *g = gw_of(w);
    if (!g || t == (const char *)-1)
        return;
    P32(w, WD_Title) = (u32)t;
    if (g->id)
        dpy_title(g->id, t ? t : "");
    frame(g);
}
void g_RefreshWindowFrame(u8 *w) { struct gw *g = gw_of(w); if (g) frame(g); }
void g_ActivateWindow(u8 *w) { (void)w; }
void g_BeginRefresh(u8 *w) { (void)w; }
void g_EndRefresh(u8 *w, u32 done) { (void)w, (void)done; }
void g_DisplayBeep(u8 *s) { (void)s; dprintf(1, "\a"); }
u32 g_WindowLimits(u8 *w, s32 a, s32 b, u32 c, u32 d)
{
    if (!w)
        return 0;
    if (a) P16(w, WD_MinWidth) = (u16)a;
    if (b) P16(w, WD_MinHeight) = (u16)b;
    if (c) P16(w, WD_MaxWidth) = (u16)c;
    if (d) P16(w, WD_MaxHeight) = (u16)d;
    return 1;
}
/* SizeWindow, ChangeWindowBox: the new size asked of the desktop (WS_SIZE; zdesk decides), NEWSIZE when it comes */
void g_SizeWindow(u8 *w, s32 dx, s32 dy)
{
    struct gw *g = gw_of(w);
    if (g && g->id)
        dpy_resize(g->id, g->cw + dx, g->ch + dy);
}
void g_ChangeWindowBox(u8 *w, s32 x, s32 y, s32 W, s32 H)
{
    (void)x, (void)y;
    struct gw *g = gw_of(w);
    if (g && g->id)
        dpy_resize(g->id, W, H);
}
void g_CurrentTime(u32 *s, u32 *us)
{
    u32 t = sys_time(), tk = gx_now();
    if (s)
        *s = t > 252460800u ? t - 252460800u : 0;
    if (us)
        *us = tk % 100 * 10000;
}

/* ---- graphics' calls that need the runtime ---- */
u32 g_OpenFont(const u8 *ta)
{
    u8 *tf = (u8 *)P32(G.gfx, ZO_GfxBase_DefaultFont);
    const char *n = ta ? (const char *)P32(ta, ZO_TextAttr_ta_Name) : 0;
    if (n && strcmp(n, "topaz.font"))
        return 0;                       /* other fonts: step (b) */
    P16(tf, ZO_TextFont_tf_Accessors)++;
    return (u32)tf;
}
void g_InitRastPort(u8 *rp)
{
    zmemset(rp, 0, RP_SIZEOF);
    P8(rp, RP_Mask) = 0xFF;
    P8(rp, RP_FgPen) = 1;
    P8(rp, RP_DrawMode) = 1;
    c_SetFont(rp, (u8 *)P32(G.gfx, ZO_GfxBase_DefaultFont));
}
void g_InitBitMap(u8 *bm, u32 depth, u32 w, u32 h)
{
    zmemset(bm, 0, ZO_BitMap_SIZEOF);
    P16(bm, ZO_BitMap_BytesPerRow) = (u16)((w + 15) / 16 * 2);
    P16(bm, ZO_BitMap_Rows) = (u16)h;
    P8(bm, ZO_BitMap_Depth) = (u8)depth;
}
void g_WaitTOF(void) { c_Delay(1); }
void g_SetABPenDrMd(u8 *rp, u32 a, u32 b, u32 m) { c_SetAPen(rp, a), c_SetBPen(rp, b), c_SetDrMd(rp, m); }

/* ---- the desktop's events into IDCMP (12.6) ---- */
static int in_close(struct gw *g, int x, int y)
{
    u8 *w = g->w;
    int bt = P8(w, WD_BorderTop);
    return (P32(w, WD_Flags) & WFLG_CLOSEGADGET) && bt > 6 && x >= 0 && x < bt && y >= 0 && y < bt;
}

static void event(const struct dpyev *e)
{
    if (dbg < 0)
        dbg = getenv("ZINE_GDEBUG") != 0;
    if (dbg)
        dprintf(2, "zine: event %d win %d code %x qual %x arg %d at %d,%d\n", e->type, e->win, e->code, e->qual, e->arg,
                e->x, e->y);
    struct gw *g = 0;
    for (int i = 0; i < NWIN && !g; i++)
        if (wins[i].w && wins[i].id == e->win)
            g = &wins[i];
    if (!g)
        return;
    u8 *w = g->w;
    switch (e->type) {
    case EV_KEY: {
        u32 code = e->code, ch = e->ch[0];
        if (ch >= 0xC2 && ch <= 0xC3 && (e->ch[1] & 0xC0) == 0x80)   /* a Latin-1 character in UTF-8 */
            ch = (ch & 0x1F) << 6 | (e->ch[1] & 0x3F);
        else if (ch >= 0x80)
            ch = 0;
        if (!(code & 0x80) && ch && (P32(w, WD_IDCMPFlags) & IDCMP_VANILLAKEY))
            post(g, IDCMP_VANILLAKEY, ch, e->qual, 0, e->x, e->y);
        else
            post(g, IDCMP_RAWKEY, code, e->qual, (u32)&zero_keys, e->x, e->y);
        break;
    }
    case EV_BUTTON: {
        int up = e->code & 0x80, b = e->code & 0x7F;
        S16(w, WD_MouseX) = e->x, S16(w, WD_MouseY) = e->y;
        if (b == 1 && !up && in_close(g, e->x, e->y)) {
            g->closing = 1;
            break;
        }
        if (b == 1 && up && g->closing) {
            g->closing = 0;
            if (in_close(g, e->x, e->y))
                post(g, IDCMP_CLOSEWINDOW, 0, e->qual, 0, e->x, e->y);
            break;
        }
        if (b == 1)
            post(g, IDCMP_MOUSEBUTTONS, up ? 0xE8 : 0x68, e->qual, 0, e->x, e->y);
        else if (b == 2 && (P32(w, WD_Flags) & 0x10000))     /* WFLG_RMBTRAP: the right button is the program's */
            post(g, IDCMP_MOUSEBUTTONS, up ? 0xE9 : 0x69, e->qual, 0, e->x, e->y);
        break;
    }
    case EV_RESIZE: {
        int bigger = e->w > g->cw || e->h > g->ch;
        if (e->w != g->cw || e->h != g->ch) {
            if (canvas(g, e->w, e->h) < 0) {
                gx_say("no memory for the window's new size");
                break;
            }
            frame(g);
        }
        post(g, IDCMP_NEWSIZE, 0, 0, 0, 0, 0);
        if (bigger)
            post(g, IDCMP_REFRESHWINDOW, 0, 0, 0, 0, 0);
        break;
    }
    case EV_EXPOSE:
        dirty(g, e->x, e->y, e->x + e->w, e->y + e->h);
        break;
    case EV_FOCUS:
        if (e->arg)
            P32(w, WD_Flags) |= WFLG_WINDOWACTIVE;
        else
            P32(w, WD_Flags) &= ~WFLG_WINDOWACTIVE;
        frame(g);
        post(g, e->arg ? IDCMP_ACTIVEWINDOW : IDCMP_INACTIVEWINDOW, 0, 0, 0, 0, 0);
        break;
    case EV_CLOSE:
        post(g, IDCMP_CLOSEWINDOW, 0, 0, 0, 0, 0);
        break;
    default:
        break;
    }
}

void gx_pump(void)
{
    if (!dpy_ok)
        return;
    struct dpyev e;
    while (dpy_next(&e, 0) == 1)
        event(&e);
    if (dpy_lost())                     /* events dropped: every window shown again */
        mark_all();
    u32 now = gx_now();
    if ((s32)(now - last_flush) >= 2)   /* a program that polls is shown at most every 2 ticks (12.5) */
        gx_flush_all();
}
