/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's intuition and the window side of graphics (DESIGN D57, docs/d57-zine-guest.md 12.5-12.6): the
 * public screen is the desktop; each Amiga window is a desktop window of kind WK_GUEST whose whole picture, the Amiga
 * frame included, is a planar canvas in the guest's memory, drawn by the CPU (bdraw.c) and shown by DPY_CANVAS; the
 * desktop's events become IDCMP messages. Written from the RKRM's intuition autodocs and the NDK's names and numbers. */
#include "guest.h"
#include "../../display/display.h"
#include "zscreen.h"

#define NWIN 8
static struct gw wins[NWIN];
static int dpy_ok;
int gx_depth;
static u8 *pubscr, *dri;
u16 gx_pens[12];
static u8 pmap[16];                     /* the desktop's pen of each of the guest's (22.12); all 0: the same */
u32 gx_shown;
static const u32 zero_keys;
void g_InitRastPort(u8 *rp);             /* RAWKEY's IAddress: no earlier keys (dead keys) */

int gx_dpy_port(void) { return dpy_ok ? dpy_port() : -1; }

void gx_intui_init(void) {}

/* the Workbench's pens on the desktop: the desktop palette's nearest colours to Workbench 3.1's first eight */
static int nearest(const u16 *pal, int n, u16 want, u32 not)
{
    int best = 0, bd = 1 << 30;
    for (int i = 0; i < n; i++) {
        if (not >> i & 1)
            continue;
        int dr = (pal[i] >> 8 & 15) - (want >> 8 & 15), dg = (pal[i] >> 4 & 15) - (want >> 4 & 15),
            db = (pal[i] & 15) - (want & 15), d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
        if (d < bd)
            bd = d, best = i;
    }
    return best;
}

static int quiet;
static int display(void)
{
    if (dpy_ok)
        return 0;
    const char *none = getenv("ZINE_DISPLAY");          /* =none (26.2): an installer asks in the text console: it keeps its screen */
    int r = none && !strcmp(none, "none") ? -ECONNREFUSED : dpy_open(G.name);
    if (r < 0 && quiet)
        return r;
    if (r < 0) {
        gx_say("the desktop: %s", zwhy(r == -ECONNREFUSED ? "no display service" : "cannot be opened"));
        return r;
    }
    dpy_ok = 1;
    gx_depth = dpy_depth > 4 ? 4 : dpy_depth;
    u16 pal[16];
    int n = 1 << gx_depth;
    memset(pal, 0, sizeof pal);
    dpy_palette(pal, n);
    static const u16 wb[4] = { 0xAAA, 0x000, 0xFFF, 0x68B };    /* grey, black, white, blue */
    /* the guest's pens 0-3 are the Workbench's, as old programs take for granted: each the nearest colour no other of them
     * has, the desktop's other colours after them; displayd maps a window's picture as it shows it (22.12) */
    int g = 0, k = 1, w = 2, b = 3;
    if (n >= 4) {
        u32 not = 0;
        for (int i = 0; i < 4; i++)
            pmap[i] = (u8)nearest(pal, n, wb[i], not), not |= 1u << pmap[i];
        for (int i = 4, j = 0; i < n; j++)
            if (!(not >> j & 1))
                pmap[i++] = (u8)j;
    } else
        g = w = nearest(pal, n, wb[2], 0), k = b = !g;
    /* DETAIL BLOCK TEXT SHINE SHADOW FILL FILLTEXT BACKGROUND HIGHLIGHTTEXT BARDETAIL BARBLOCK BARTRIM */
    u16 p[12] = { (u16)g, (u16)k, (u16)k, (u16)w, (u16)k, (u16)b, (u16)k, (u16)g, (u16)w, (u16)k, (u16)w, (u16)k };
    memcpy(gx_pens, p, sizeof p);
    return 0;
}

/* ---- the public screen (12.6) ---- */
u8 gx_had_win;                          /* a window was opened */
static char defpub[40];                 /* SetDefaultPubScreen's name (one of the guest's public custom screens), or "" */
static u32 wb_screen(void);
/* the window IntuitionBase calls the active one while none of the guest's is: on AmigaOS there always is one (the
 * Shell the program was started from, or Workbench's own), and a program compiled with ACE Basic draws nothing and
 * ends without it. The Workbench screen's size, on no window list, nothing sent to it (d57 23.48) */
static u8 *restwin;
static void no_active(void)
{
    P32(G.intui, IB_ActiveWindow) = (u32)restwin;
}
u32 g_LockPubScreen(const char *name)
{
    u8 *p = 0;
    if (name && strcmp(name, "Workbench"))  /* a public custom screen of the guest's, by its name (20.5) */
        p = gx_zs ? gx_zs->pub(name, 0) : 0;
    else if (!name && defpub[0] && gx_zs)
        p = gx_zs->pub(defpub, 0);
    if (p) {
        gx_zs->publock(p, 1);           /* (a visitor: CloseScreen refuses until UnlockPubScreen) */
        return (u32)p;
    }
    return name && strcmp(name, "Workbench") ? 0 : wb_screen();
}
u8 *gx_wb(void) { return (u8 *)wb_screen(); }
/* CloseWorkBench (-78): yes while the guest has no window on the desktop, as AmigaOS answers (23.47); the desktop
 * stays, and the next window without a screen opens on it as before */
u32 g_CloseWorkBench(void)
{
    for (int i = 0; i < NWIN; i++)
        if (wins[i].w && !wins[i].scr)
            return 0;
    return 1;
}
static u32 wb_screen(void)
{
    if (display() < 0)
        return 0;
    if (!pubscr) {
        u8 *s = (u8 *)gx_alloc(SC_SIZEOF + ZO_TextAttr_SIZEOF + 13 * 2 + 2 + DRI_SIZEOF + CM_SIZEOF + WD_SIZEOF, MEMF_PUBLIC | MEMF_CLEAR);
        if (!s)
            return 0;
        u8 *ta = s + SC_SIZEOF, *pn = ta + ZO_TextAttr_SIZEOF, *d = pn + 28;
        P32(ta, ZO_TextAttr_ta_Name) = P32((u8 *)P32(G.gfx, ZO_GfxBase_DefaultFont), ZO_Node_ln_Name);
        P16(ta, ZO_TextAttr_ta_YSize) = 8;
        P16(s, SC_Width) = dpy_w;
        P16(s, SC_Height) = dpy_h;
        P32(s, SC_Title) = (u32)"Zenix desktop";
        P32(s, SC_DefaultTitle) = (u32)"Workbench Screen";      /* (Blitz Basic's FindScreen looks for it: Petro) */
        P8(s, SC_BarHeight) = 10, P8(s, SC_BlockPen) = 1;
        P8(s, SC_WBorTop) = 2, P8(s, SC_WBorLeft) = 4, P8(s, SC_WBorRight) = 4, P8(s, SC_WBorBottom) = 2;
        P32(s, SC_Font) = (u32)ta;
        u8 *bm = s + SC_BitMap;         /* the true size and depth, no planes: drawing there draws nothing */
        P16(bm, ZO_BitMap_BytesPerRow) = (u16)((dpy_w + 15) / 16 * 2);
        P16(bm, ZO_BitMap_Rows) = dpy_h;
        P8(bm, ZO_BitMap_Depth) = (u8)gx_depth;
        P32(s, SC_RastPort + RP_BitMap) = (u32)bm;
        P32(s, SC_RastPort + RP_Font) = P32(G.gfx, ZO_GfxBase_DefaultFont);
        for (int i = 0; i < 12; i++)
            P16(pn, 2 * i) = gx_pens[i];
        P16(pn, 24) = gx_pens[11], P16(pn, 26) = 0xFFFF;         /* BARCONTOURPEN (V47): the trim's */
        P16(s, 20) = 1;                 /* sc_Flags: WBENCHSCREEN */
        P16(d, 0) = 3;                  /* dri_Version: AmigaOS 3.2's */
        P16(d, 2) = 13;                 /* dri_NumPens */
        P32(d, 4) = (u32)pn;
        P32(d, 8) = P32(G.gfx, ZO_GfxBase_DefaultFont);
        P16(d, 12) = (u16)gx_depth;
        P16(d, 14) = 44, P16(d, 16) = 44;
        P32(d, 18) = 1;                 /* DRIF_NEWLOOK */
        P32(d, 30) = (u32)s;            /* dri_Screen (version 3) */
        u8 *cm = d + DRI_SIZEOF;        /* the ViewPort (16.14, review 8): its size and a ColorMap of the desktop's
                                         * colours, which programs (MUI) read; the bar's and menus' borders */
        P8(cm, 1) = 2, P16(cm, 2) = (u16)(1 << gx_depth);      /* cm_Type COLORMAP_TYPE_V39, cm_Count */
        P32(cm, 20) = (u32)(s + SC_ViewPort);                     /* cm_vp */
        long ci = sys_console(CON_MODE, CONM_INFO);
        P32(cm, 36) = ci > 0 && (ci & CONM_NTSC) && !(ci & CONM_PAL) ? 0x00019000 : 0x00029000;     /* cm_VPModeID: hires (22) */
        P32(s, SC_ViewPort + 4) = (u32)cm;
        P16(s, SC_ViewPort + 24) = dpy_w, P16(s, SC_ViewPort + 26) = dpy_h;
        P16(s, SC_ViewPort + 32) = 0x8000;      /* Modes: HIRES, as cm_VPModeID says */
        P8(s, 31) = 1, P8(s, 32) = 5, P8(s, 33) = 2, P8(s, 34) = 4;     /* Bar V/HBorder, Menu V/HBorder */
        P16(s, SC_RastPort + 58) = 8, P16(s, SC_RastPort + 60) = 8, P16(s, SC_RastPort + 62) = 6;
        pubscr = s;
        dri = d;
        u8 *rw = cm + CM_SIZEOF;
        P16(rw, WD_Width) = dpy_w, P16(rw, WD_Height) = dpy_h;
        P32(rw, WD_Flags) = WFLG_WINDOWACTIVE | 0x900;           /* BACKDROP, BORDERLESS */
        P32(rw, WD_Title) = (u32)"Workbench";
        P32(rw, WD_WScreen) = (u32)s, P32(rw, WD_RPort) = (u32)(s + SC_RastPort);
        restwin = rw;
        if (!P32(G.intui, IB_ActiveWindow))
            no_active();
        /* IntuitionBase's fields programs read directly (review 11): the screen list is the public screen */
        P32(G.intui, IB_FirstScreen) = P32(G.intui, IB_ActiveScreen) = (u32)s;
    }
    return (u32)pubscr;
}
/* (D137) the program has cybergraphics.library, on a desktop that can show its BitMaps: the public screen is a graphics
 * card's, 32 bits a pixel, and so is every window opened on it from now on. Its 16 pens stay */
void gx_desk_card(void)
{
    u16 pal[16];
    if (!wb_screen())
        return;
    memset(pal, 0, sizeof pal);
    dpy_palette(pal, 1 << gx_depth);
    unsigned *c = gx_cx->pal(CX_DESK);
    for (int i = 0; i < 256; i++) {
        u32 v = i < 1 << gx_depth ? pal[pmap[i]] : (u32)(i / 17) * 0x111;
        c[i] = (v >> 8 & 15) * 0x110000 | (v >> 4 & 15) * 0x1100 | (v & 15) * 0x11;
    }
    gx_cx->palnew(CX_DESK);
    u8 *bm = pubscr + SC_BitMap;
    P16(bm, ZO_BitMap_BytesPerRow) = (u16)(dpy_w * 4), P8(bm, ZO_BitMap_Depth) = 24, P16(bm, 6) = CX_PAD(CX_ARGB32, CX_DESK);
    P16(dri, 12) = 24;
}
/* the window whose BitMap bm is, and its place on the screen; else 0 */
u8 *gx_win_bm(u8 *bm, int *x, int *y)
{
    for (int i = 0; i < NWIN; i++)
        if (wins[i].w && wins[i].bm == bm) {
            *x = S16(wins[i].w, WD_LeftEdge), *y = S16(wins[i].w, WD_TopEdge);
            return wins[i].w;
        }
    return 0;
}
void g_UnlockPubScreen(const char *name, u32 s)
{
    if (!s && name && strcmp(name, "Workbench") && gx_zs)   /* (by its name when no screen is given) */
        s = (u32)gx_zs->pub(name, 0);
    if (s && gx_zs)
        gx_zs->publock((u8 *)s, -1);
}
/* at the first OpenLibrary of intuition: the public screen in IntuitionBase before the program looks (Calci reads
 * ActiveScreen first); nothing said when there is no desktop (a program that never opens a window) */
void gx_intui_opened(void)
{
    if (pubscr)
        return;
    quiet = 1;
    wb_screen();
    quiet = 0;
}
/* GetScreenData(buffer a0, size d0, type d1, screen a1) (-426): a copy of the public screen's structure, at most the
 * size asked (the Workbench's, or a "custom" screen that is the public one) */
u32 g_GetScreenData(u8 *buf, u16 size, u16 type, u8 *scr)
{
    u8 *s = (u8 *)wb_screen();
    if (type == 15 && scr && scr != s && gx_zs && gx_zs->dri(scr))  /* CUSTOMSCREEN: a custom screen's own (20.5) */
        s = scr;
    else if (!buf || !s || (type != 1 && type != 2 && scr != s))   /* WBENCHSCREEN, PUBLICSCREEN, or it */
        return 0;
    if (!buf)
        return 0;
    memcpy(buf, s, size < SC_SIZEOF ? size : SC_SIZEOF);
    return 1;
}
u32 g_GetScreenDrawInfo(u8 *s)
{
    if (s && s == pubscr)
        return (u32)dri;
    return s && gx_zs ? (u32)gx_zs->dri(s) : 0;
}
u8 *gx_dri_rp(u8 *rp);
u8 *gx_dri(void) { return dri; }         /* 0 until the public screen is made (the first window's LockPubScreen) */

/* ---- screens in front and behind (20.5): a custom screen's through its library; the Workbench is the desktop ---- */
static int is_wb(const u8 *s) { return !s || s == pubscr; }
void g_ScreenToFront(u8 *s)
{
    if (gx_zs)
        gx_zs->front(is_wb(s) ? 0 : s, 0);
}
void g_ScreenToBack(u8 *s)
{
    if (gx_zs)
        gx_zs->front(is_wb(s) ? 0 : s, 1);
}
void g_ScreenDepth(u8 *s, u32 flags, u8 *res) { (void)res; if (flags & 1) g_ScreenToBack(s); else g_ScreenToFront(s); }
u32 g_WBenchToFront(void) { g_ScreenToFront(0); return 1; }
u32 g_WBenchToBack(void) { g_ScreenToBack(0); return 1; }
/* GetDefaultPubScreen(nameBuffer a0) (-582), SetDefaultPubScreen(name a0) (-540): the default public screen, the
 * Workbench or a public custom screen of the guest's by name; NextPubScreen(screen a0, namebuf a1) (-534): the name of
 * the public screen after it (the Workbench first, then the guest's), in a buffer of MAXPUBSCREENNAME + 1 */
void g_GetDefaultPubScreen(char *buf)
{
    if (buf)
        strcpy(buf, defpub[0] && gx_zs && gx_zs->pub(defpub, 0) ? defpub : "Workbench");
}
void g_SetDefaultPubScreen(const char *name)
{
    if (name && strlen(name) >= sizeof defpub)
        gx_say("SetDefaultPubScreen: a name of %u characters: the Workbench stays the default", (u32)strlen(name));
    if (!name || !strcmp(name, "Workbench") || strlen(name) >= sizeof defpub)
        defpub[0] = 0;
    else
        strcpy(defpub, name);
}
u32 g_NextPubScreen(u8 *s, char *buf)
{
    const char *n = 0;
    if (!buf)
        return 0;
    if (is_wb(s))
        n = gx_zs && gx_zs->pub(0, 0) ? gx_zs->pubname(gx_zs->pub(0, 0)) : 0;
    else if (gx_zs)
        for (int i = 0; i < 8 && !n; i++)
            if (gx_zs->pub(0, i) == s)
                n = gx_zs->pub(0, i + 1) ? gx_zs->pubname(gx_zs->pub(0, i + 1)) : 0;
    strcpy(buf, n ? n : "Workbench");
    return (u32)buf;
}
void g_FreeScreenDrawInfo(u8 *s, u8 *d) { (void)s, (void)d; }

/* ---- the canvas ---- */
struct gw *gx_gw_of(u8 *w)
{
    for (int i = 0; i < NWIN; i++)
        if (w && wins[i].w == w)
            return &wins[i];
    return 0;
}
/* ---- a program's Requester as a window of its own (23.28): it has no border, lies on its window at LeftEdge, TopEdge
 * and follows it; what happens in it is said to the window's port (post) ---- */
struct gw *gx_req_find(const struct gw *p, const u8 *r)     /* r 0: any of p's */
{
    for (int i = 0; p && i < NWIN; i++)
        if (wins[i].w && wins[i].parent == p && (!r || wins[i].req == r))
            return &wins[i];
    return 0;
}
/* the gadget calls' window: the requester gad is in (a program may leave the req argument out), or req's, else w's; 0 for
 * a requester's gadget while it is not shown (GTYP_REQGADGET) */
struct gw *gx_req_gw(u8 *w, u8 *req, const u8 *gad)
{
    struct gw *g = gx_gw_of(w), *c = 0;
    if (!g || g->parent)
        return g;
    for (int i = 0; gad && i < NWIN; i++)
        if (wins[i].w && wins[i].parent == g) {
            const u8 *q = (const u8 *)P32(wins[i].w, WD_FirstGadget);
            for (int k = 0; q && k < 512; k++, q = (const u8 *)P32(q, GG_Next))
                if (q == gad)
                    return &wins[i];
        }
    if (!gad || !(P16(gad, GG_Type) & GTYP_REQGADGET))
        return g;
    if (req)
        c = gx_req_find(g, req);
    return req ? c : g;
}
int gx_any_win(void)
{
    for (struct gw *g = wins; g < wins + NWIN; g++)
        if (g->w)
            return 1;
    return 0;
}
struct gw *gx_gw_of_layer(u8 *ly)
{
    static struct gw *last = wins;      /* (asked several times for every pixel a program draws, 23.37) */
    if (!ly)
        return 0;
    if (last->w && (last->layer == ly || last->ilayer == ly))
        return last;
    for (struct gw *g = wins; g < wins + NWIN; g++)
        if (g->w && (g->layer == ly || g->ilayer == ly))
            return last = g;
    return 0;
}
static u8 wdirty;                       /* a window may have a changed part (gx_flush_all looks no further without: 23.41) */

/* the changed rectangles (13.4): up to GW_NRECT a window; one that overlaps or touches another joins it, a fifth
 * joins the one it grows least */
static u32 area(int x0, int y0, int x1, int y1) { return (u32)(x1 - x0) * (u32)(y1 - y0); }
void gx_dirty(struct gw *g, int x0, int y0, int x1, int y1)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g->cw) x1 = g->cw;
    if (y1 > g->ch) y1 = g->ch;
    if (x1 <= x0 || y1 <= y0)
        return;
    if (!gx_watching)
        gx_watch();
    for (int k = 0; k < g->nr; k++)     /* most often inside one already (23.37) */
        if (x0 >= g->r[k][0] && x1 <= g->r[k][2] && y0 >= g->r[k][1] && y1 <= g->r[k][3])
            return;
    int best = -1;
    u32 bestg = ~0u;
    for (int k = 0; k < g->nr; k++) {
        s16 *r = g->r[k];
        int a0 = x0 < r[0] ? x0 : r[0], b0 = y0 < r[1] ? y0 : r[1], a1 = x1 > r[2] ? x1 : r[2], b1 = y1 > r[3] ? y1 : r[3];
        u32 grow = area(a0, b0, a1, b1) - area(r[0], r[1], r[2], r[3]);
        if (x0 <= r[2] && x1 >= r[0] && y0 <= r[3] && y1 >= r[1])
            grow = 0;                   /* touching: always joined */
        if (grow < bestg)
            bestg = grow, best = k;
    }
    if (best >= 0 && (bestg == 0 || g->nr == GW_NRECT)) {
        s16 *r = g->r[best];
        if (x0 < r[0]) r[0] = (s16)x0;
        if (y0 < r[1]) r[1] = (s16)y0;
        if (x1 > r[2]) r[2] = (s16)x1;
        if (y1 > r[3]) r[3] = (s16)y1;
        return;
    }
    s16 *r = g->r[g->nr++];
    wdirty = 1;
    r[0] = (s16)x0, r[1] = (s16)y0, r[2] = (s16)x1, r[3] = (s16)y1;
}
#define dirty gx_dirty
/* ---- a window on a BitMap of the program's own, WFLG_SUPER_BITMAP (29.1) ----
 * The inside's RastPort draws into that BitMap, all of it, seen or not. What is seen is copied into the canvas (show); what the
 * runtime draws over it on the canvas, gadgets, goes the other way before the next drawing (take) */
s32 g_BltBitMap(const u8 *s, s16 sx, s16 sy, u8 *d, s16 dx, s16 dy, s16 w, s16 h, u8 mt, u8 mask, u8 *tmp);
void g_BltBitMapRastPort(const u8 *s, s16 sx, s16 sy, u8 *rp, s16 dx, s16 dy, s16 w, s16 h, u8 mt);
void gx_gdirty(struct gw *g, int x0, int y0, int x1, int y1)
{
    dirty(g, x0, y0, x1, y1);
    u8 *l = g->ilayer;
    if (!l || !LY_SBM(l) || g->cx)      /* (a card's canvas has pixels its planes could not take) */
        return;
    if (x0 < S16(l, LY_MinX)) x0 = S16(l, LY_MinX);
    if (y0 < S16(l, LY_MinX + 2)) y0 = S16(l, LY_MinX + 2);
    if (x1 > S16(l, LY_MinX + 4) + 1) x1 = S16(l, LY_MinX + 4) + 1;
    if (y1 > S16(l, LY_MinX + 6) + 1) y1 = S16(l, LY_MinX + 6) + 1;
    if (x0 >= x1 || y0 >= y1)
        return;
    s16 *t = g->tk;
    if (t[2] && (x0 > t[2] || x1 < t[0] || y0 > t[3] || y1 < t[1]))
        gx_sbm_take(l);                 /* (one apart from it: that one is drawn by now) */
    if (!t[2])
        t[0] = (s16)x0, t[1] = (s16)y0, t[2] = (s16)x1, t[3] = (s16)y1;
    if (x0 < t[0]) t[0] = (s16)x0;
    if (y0 < t[1]) t[1] = (s16)y0;
    if (x1 > t[2]) t[2] = (s16)x1;
    if (y1 > t[3]) t[3] = (s16)y1;
}
void gx_sbm_take(u8 *ly)
{
    struct gw *g = gx_gw_of_layer(ly);
    if (!g || ly != g->ilayer || !g->tk[2])
        return;
    s16 t[4];
    memcpy(t, g->tk, sizeof t);
    g->tk[2] = 0;
    if (gx_covered)
        gx_uncover(ly);
    g_BltBitMap(g->bm, t[0], t[1], LY_SBM(ly), (s16)(t[0] - LY_X0(ly)), (s16)(t[1] - LY_Y0(ly)), (s16)(t[2] - t[0]),
                (s16)(t[3] - t[1]), 0xC0, 0xFF, 0);
}
void gx_sbm_show(u8 *ly, int x0, int y0, int x1, int y1)       /* the BitMap's own coordinates */
{
    struct gw *g = gx_gw_of_layer(ly);
    if (!g || ly != g->ilayer || !LY_SBM(ly))
        return;
    int sx = S16(ly, 44), sy = S16(ly, 46), w = S16(ly, LY_MinX + 4) - S16(ly, LY_MinX) + 1;
    int h = S16(ly, LY_MinX + 6) - S16(ly, LY_MinX + 2) + 1;
    if (x0 < sx) x0 = sx;
    if (y0 < sy) y0 = sy;
    if (x1 > sx + w) x1 = sx + w;
    if (y1 > sy + h) y1 = sy + h;
    if (x0 >= x1 || y0 >= y1)
        return;
    u8 mask = P8(g->rp, RP_Mask);       /* (through the border's RastPort: its layer is the whole canvas) */
    P8(g->rp, RP_Mask) = 0xFF;
    g_BltBitMapRastPort(LY_SBM(ly), (s16)x0, (s16)y0, g->rp, (s16)(x0 + LY_X0(ly)), (s16)(y0 + LY_Y0(ly)), (s16)(x1 - x0), (s16)(y1 - y0), 0xC0);
    P8(g->rp, RP_Mask) = mask;
}
/* CopySBitMap(layer a0) (-450): the program wrote in the BitMap itself; SyncSBitMap (-444): it wants to read it */
void g_CopySBitMap(u8 *ly)
{
    if (gx_gw_of_layer(ly) && LY_SBM(ly))
        gx_sbm_take(ly), gx_sbm_show(ly, 0, 0, 0x7FFF, 0x7FFF);
}
void g_SyncSBitMap(u8 *ly)
{
    if (gx_gw_of_layer(ly) && LY_SBM(ly))
        gx_sbm_take(ly);
}

/* the rectangle shown (12.5): one band a request, at most 16 KB of planes */
u16 gx_wpen(const struct gw *g, int i) { return g ? g->pens[i] : gx_pens[i]; }
int gx_wreq(struct gw *g, int type, u32 a1, u32 a2, u32 a3)
{
    if (type == DPY_WIN_SET && a1 == WS_PLACE)
        g->placed = 1;
    if (g->scr)
        return gx_zs ? gx_zs->req(g->id, type, a1, a2, a3) : -ENOENT;
    return dpy_call(type, (u32)g->id, a1, a2, a3);
}
static u32 looks;                       /* times the desktop's events were read */
static void show(struct gw *g, int x0, int y0, int x1, int y1)
{
    if (!g->id || x1 <= x0 || y1 <= y0)
        return;
    if (g->scr) {                       /* a custom screen's window: composited by its library (20.4) */
        struct dpycanvas c = { sizeof c, (u32)g->planes, g->psize, g->bpr, g->depth, (s16)x0, (s16)y0, (u16)(x1 - x0),
                               (u16)(y1 - y0), { 0 } };
        gx_wreq(g, DPY_CANVAS, (u32)&c, 0, 0);
        return;
    }
    if (g->cx) {                        /* (D137: as it is in memory, the changed part) */
        struct dpypixels q;
        memset(&q, 0, sizeof q);
        q.size = sizeof q, q.format = PIXF_RGB32, q.scale = 1, q.data = (u32)g->planes, q.bpr = g->bpr;
        q.w = q.dw = g->cw, q.h = q.dh = g->ch;
        q.cx = (short)x0, q.cy = (short)y0, q.cw = (u16)(x1 - x0), q.ch = (u16)(y1 - y0);
        static u8 said;
        if (dpy_call(DPY_PIXELS, (u32)g->id, (u32)&q, 0, 0) < 0 && !said++)
            gx_say("the desktop refused the window's picture");
        goto pic;
    }
    int wx0 = x0 & ~15, wx1 = (x1 + 15) & ~15;
    u32 rowb = (u32)(wx1 - wx0) / 8 * (u32)gx_depth;
    int band = (int)(16384 / (rowb ? rowb : 1));
    if (band < 1)
        band = 1;
    for (int y = y0; y < y1; y += band) {
        int h = y1 - y < band ? y1 - y : band;
        struct dpycanvas c = { sizeof c, (u32)g->planes, g->psize, g->bpr, (u16)gx_depth, (s16)x0, (s16)y, (u16)(x1 - x0),
                               (u16)h, { 0 } };
        memcpy(c.map, pmap, sizeof pmap);
        int r = dpy_call(DPY_CANVAS, (u32)g->id, (u32)&c, 0, 0);
        static u32 since, seen;         /* (-EINVAL while the window's new size is not read yet: only when it lasts after that) */
        static u8 said;
        if (r < 0) {
            u32 now = sys_ticks();
            static u32 last;
            if (!since || now - last > 100)     /* (not one long ago and one now) */
                since = now | 1, seen = looks;
            last = now;
            if (!said && (r != -EINVAL || (now - since > 300 && looks - seen > 1)) && (said = 1))
                gx_say("the desktop refused the window's picture (%s)", zwhy(r == -EINVAL ? "invalid argument" :
                       r == -EFAULT ? "bad address" : r == -E2BIG ? "too big" : "an error"));
            return;
        }
        since = 0;
    }
pic:
    if (g->pic) {                       /* its true-colour picture over that part (23.11) */
        int ax = x0 > g->picx ? x0 : g->picx, ay = y0 > g->picy ? y0 : g->picy,
            bx = x1 < g->picx + g->picw ? x1 : g->picx + g->picw, by = y1 < g->picy + g->pich ? y1 : g->picy + g->pich;
        if (ax < bx && ay < by) {
            dpy_rimage(g->id, g->pic, ax - g->picx, ay - g->picy, bx - ax, by - ay, ax, ay, 255);
            dpy_flush();
        }
    }
}

static void flush(struct gw *g)
{
    int any = g->nr;
    for (int k = 0; k < g->nr; k++) {   /* (clipped to the canvas: a rectangle from before it shrank) */
        s16 *r = g->r[k];
        show(g, r[0] < 0 ? 0 : r[0], r[1] < 0 ? 0 : r[1], r[2] > g->cw ? g->cw : r[2], r[3] > g->ch ? g->ch : r[3]);
    }
    g->nr = 0;
    if (any && !g->seen) {              /* (the tests wait for a window's first picture, not a fixed time) */
        g->seen = 1;
        if (getenv("ZINE_GDEBUG"))
            gx_say("window %d shown", g->id);
    }
}
void gx_flush_now(struct gw *g) { if (dpy_ok) flush(g); }

/* the program draws through graphics' calls straight into the canvas (bdraw.c): each wrapper below adds the
 * rectangle it drew to its window's list (13.4); a call without a wrapper that may draw (CFD in gstub.S) sets gx_drawn,
 * and then every window counts as changed at the next show */
u8 gx_drawn;
static void mark_all(void)
{
    for (int i = 0; i < NWIN; i++)
        if (wins[i].w && !wins[i].thru)
            dirty(&wins[i], 0, 0, wins[i].cw, wins[i].ch);
}

/* (23.21) a blit of the program's own wrote the memory from a to b: noted (an interrupt of its may do it, in the middle of
 * anything), and at the next flush the lines of windows and screens there are the changed ones */
static struct { u32 a, b; } blq[8];
static u8 nblq;
void gx_blitted(u32 a, u32 b)
{
    int i = 0;
    while (i < nblq && (a > blq[i].b + 256 || b + 256 < blq[i].a))
        i++;
    if (i == nblq && nblq < 8)
        blq[nblq].a = a, blq[nblq++].b = b;
    else {
        i = i < 8 ? i : 7;
        blq[i].a = a < blq[i].a ? a : blq[i].a;
        blq[i].b = b > blq[i].b ? b : blq[i].b;
    }
    if (!gx_watching)
        gx_watch();
}
static void blits_shown(void)
{
    int was = gx_ints_hold(1);
    for (int i = 0; i < nblq; i++) {
        u32 a = blq[i].a, b = blq[i].b;
        for (int j = 0; j < NWIN; j++) {
            struct gw *g = &wins[j];
            u32 n = (u32)g->bpr * g->ch, p = (u32)g->planes;
            for (int k = 0; g->w && p && n && k < g->np; k++, p += g->psize)
                if (a < p + n && b > p)
                    gx_dirty(g, 0, a > p ? (int)((a - p) / g->bpr) : 0, g->cw, b < p + n ? (int)((b - p - 1) / g->bpr) + 1 : g->ch);
        }
        if (gx_zs)
            gx_zs->wrote(a, b);
    }
    nblq = 0;
    gx_ints_hold(was);
}

u32 gx_rest;                            /* ticks between two pictures of a program that polls: twice the last one's cost, 2 to 100, so
                                         * showing them takes about a third of its time (23.21; a slow picture's more: at 50 it was over half, 23.37) */
void gx_flush_all(void)
{
    if (!dpy_ok)
        return;
    if (!(nblq | gx_drawn | wdirty | (gx_zs != 0)))                           /* (tasks that only send each other messages: no system call, 23.38) */
        return;
    u32 t0 = gx_now();
    if (nblq)
        blits_shown();
    if (gx_drawn) {
        gx_drawn = 0;
        mark_all();
        if (gx_zs)
            gx_zs->bmdirty(0, 0, 0, 0, 0);    /* (every custom screen's fallback window too) */
    }
    wdirty = 0;
    for (int i = 0; i < NWIN; i++)
        if (wins[i].w) {
            flush(&wins[i]);
            if (wins[i].nr)             /* (not shown yet: looked at again) */
                wdirty = 1;
        }
    if (gx_zs)
        gx_zs->flush();
    gx_shown = gx_now();
    u32 rest = (gx_shown - t0) * 2;
    gx_rest = rest < 2 ? 2 : rest > 100 ? 100 : rest;
}

/* a screen's font (21.5): a custom screen's RastPort's (its SA_Font), else topaz 8 */
static u8 *scr_font(u8 *s)
{
    u8 *f = s && s != pubscr ? (u8 *)P32(s + SC_RastPort, RP_Font) : 0;
    return f ? f : (u8 *)P32(G.gfx, ZO_GfxBase_DefaultFont);
}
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

/* the window's BitMap on its canvas */
static void on_canvas(struct gw *g)
{
    P16(g->bm, ZO_BitMap_BytesPerRow) = g->bpr;
    P16(g->bm, 6) = g->cx;
    for (int k = 0; k < 8; k++)
        P32(g->bm, ZO_BitMap_Planes + 4 * k) = k < g->np ? (u32)(g->planes + (u32)k * g->psize) : 0;
}
/* zscreen.library: window id draws on the screen's planes, or (planes 0) on its own again (22.13) */
void gx_canvas_at(int id, u32 planes, u32 psize, u32 bpr, int top)
{
    for (int i = 0; i < NWIN; i++) {
        struct gw *g = &wins[i];
        if (!g->w || !g->scr || g->id != id || !planes == !g->oplanes)
            continue;
        if (planes) {
            g->oplanes = g->planes, g->opsize = g->psize, g->obpr = g->bpr;
            g->planes = (u8 *)planes, g->psize = psize, g->bpr = (u16)bpr;
            g->top = (u16)top, gx_barred += top != 0;
        } else
            g->planes = g->oplanes, g->psize = g->opsize, g->bpr = g->obpr, g->oplanes = 0,
            gx_barred -= g->top != 0, g->top = 0;
        on_canvas(g);
    }
}
int gx_barred;
int gx_top(const u8 *ly, const u8 *bm)
{
    for (int i = 0; i < NWIN; i++)
        if (wins[i].w && wins[i].top && wins[i].bm == bm && (!ly || gx_gw_of_layer((u8 *)ly) == &wins[i]))
            return wins[i].top;
    return 0;
}
void gx_under(const u8 *bm, int on)
{
    for (int i = 0; i < NWIN; i++) {
        struct gw *g = &wins[i];
        if (!g->w || !g->top || g->bm != bm)
            continue;
        if (!on) {
            on_canvas(g);
            continue;
        }
        P16(g->bm, ZO_BitMap_BytesPerRow) = g->obpr;
        for (int k = 0; k < g->np && k < 8; k++)
            P32(g->bm, ZO_BitMap_Planes + 4 * k) = (u32)(g->oplanes + (u32)k * g->opsize);
    }
}
int gx_covered;
void gx_cover(int d) { gx_covered += d; }
void gx_uncover(u8 *ly)
{
    struct gw *g = ly ? gx_gw_of_layer(ly) : 0;
    if (g && g->oplanes)
        gx_zs->uncover(g->id);
    for (int i = 0; !ly && i < NWIN; i++)
        if (wins[i].w && wins[i].oplanes)
            gx_zs->uncover(wins[i].id);
}
/* the canvas at the window's size: allocated (fast RAM where there is some), the old pixels kept where they fit */
static int canvas(struct gw *g, int W, int H)
{
    if (g->oplanes)
        gx_wreq(g, ZSR_DIRECT, 0, 0, 0);
    int depth = g->np, bgp = g->pens[7], sh = g->cx ? g->cx & 3 : 0;
    u32 bpr = g->cx ? (((u32)W << sh) + 3) & ~3u : (u32)(W + 15) / 16 * 2, ps = bpr * (u32)H, bytes = ps * (u32)depth;
    u8 *p = (u8 *)gx_alloc(bytes ? bytes : 2, MEMF_PUBLIC | MEMF_CLEAR);
    if (!p)
        return -ENOMEM;
    if (bpr > 0xFFFF) {
        zx_FreeMem((u32)p, bytes ? bytes : 2);
        return -ENOMEM;
    }
    if (g->cx && bytes) {               /* (the pen's colour, a program may have given pen 0 one) */
        u8 t[ZO_BitMap_SIZEOF];
        memset(t, 0, sizeof t);
        P16(t, 0) = (u16)bpr, P16(t, 2) = (u16)H, P8(t, 5) = g->depth, P16(t, 6) = g->cx, P32(t, 8) = (u32)p;
        gx_cx->fill(t, 0, 0, W - 1, H - 1, (u32)bgp, 0, 255);
    } else if (bgp)
        for (int k = 0; k < depth; k++)
            if (bgp >> k & 1)
                memset(p + (u32)k * ps, 0xFF, ps);
    if (g->planes) {                    /* the old inside kept (not its right and bottom borders: drawn again) */
        int ow = g->cw - P8(g->w, WD_BorderRight), oh = g->ch - P8(g->w, WD_BorderBottom);
        u32 cb = g->cx ? (u32)(ow > 0 ? ow : 0) << sh : (u32)(ow > 0 ? ow : 0) / 8;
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
    P16(bm, ZO_BitMap_Rows) = (u16)H;
    P8(bm, ZO_BitMap_Depth) = g->depth;
    on_canvas(g);
    u8 *w = g->w;
    P16(w, WD_Width) = (u16)W, P16(w, WD_Height) = (u16)H;
    P16(w, WD_GZZWidth) = (u16)(W - P8(w, WD_BorderLeft) - P8(w, WD_BorderRight));
    P16(w, WD_GZZHeight) = (u16)(H - P8(w, WD_BorderTop) - P8(w, WD_BorderBottom));
    S16(g->layer, LY_MinX + 4) = (s16)(W - 1), S16(g->layer, LY_MinX + 6) = (s16)(H - 1);
    if (g->ilayer) {                    /* a GZZ window's inside (14.3): its (0, 0) the inside's top left */
        u8 *l = g->ilayer;
        S16(l, LY_MinX) = (s16)P8(w, WD_BorderLeft), S16(l, LY_MinX + 2) = (s16)P8(w, WD_BorderTop);
        S16(l, LY_MinX + 4) = (s16)(W - 1 - P8(w, WD_BorderRight));
        S16(l, LY_MinX + 6) = (s16)(H - 1 - P8(w, WD_BorderBottom));
        g->tk[2] = 0;                   /* (its gadgets are drawn again) */
        if (LY_SBM(l))
            gx_sbm_show(l, 0, 0, 0x7FFF, 0x7FFF);
    }
    if (g->scr && g->id) {              /* the custom screen's library composites from the new canvas from now on */
        struct zs_canvas zc = { (u32)p, ps, (u16)bpr, g->depth, (u16)W, (u16)H, 0, (u32)w };
        gx_wreq(g, ZSR_CANVAS, (u32)&zc, 0, 0);
    }
    return 0;
}

/* ---- windows (12.6) ---- */
#define WIN_BYTES (WD_SIZEOF + 2 * RP_SIZEOF + ZO_BitMap_SIZEOF + 2 * LY_SIZEOF)   /* a GZZ window's second pair too */
#define TAG(n) (0x80000063u + (n))      /* WA_Dummy + n */
/* the pointer's picture (21.3): rows of two words (sprite 0's layout), at most 16, the hot spot at -x, -y */
static u16 busy_ptr[32];                /* WA_BusyPointer's: an hourglass of our own, made at the first use */
static void busy_make(void)
{
    static const char *const glass[16] = {
        "oooooooooooo....", "owwwwwwwwwwo....", ".owwwwwwwwo.....", "..owwwwwwo......", "...owwwwo.......",
        "....owwo........", ".....oo.........", ".....oo.........", "....o..o........", "...o.ww.o.......",
        "..o.wwww.o......", ".o.wwwwww.o.....", "owwwwwwwwwwo....", "oooooooooooo....", "................",
        "................" };
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            if (glass[y][x] == 'o') busy_ptr[2 * y] |= (u16)(0x8000 >> x);
            if (glass[y][x] == 'w') busy_ptr[2 * y + 1] |= (u16)(0x8000 >> x);
        }
}
static void pointer(struct gw *g, const u16 *rows, s32 h, s32 x, s32 y)
{
    if (rows == busy_ptr && !busy_ptr[0])
        busy_make();
    if (!g->ptr && !(g->ptr = (struct dpyptr *)zx_AllocMem(sizeof(struct dpyptr), MEMF_PUBLIC | MEMF_CLEAR)))
        return;
    struct dpyptr *p = g->ptr;
    memset(p, 0, sizeof *p);
    p->size = DPYPTR_FIRST;
    p->hotx = (signed char)(x > 0 ? 0 : x < -15 ? 15 : -x);
    p->hoty = (signed char)(y > 0 ? 0 : y < -15 ? 15 : -y);
    for (s32 i = 0; i < h && i < 16; i++)
        p->image[2 * i] = rows[2 * i], p->image[2 * i + 1] = rows[2 * i + 1];
    gx_wreq(g, DPY_WIN_SET, WS_POINTER, (u32)p, 0);
}
static struct gw *part_of;              /* the window being opened is the Requester part_req's, over this one (gx_req_open):
                                         * known from the start, its focus comes while it opens (29.13) */
static u8 *part_req;
u32 g_OpenWindowTagList(const u8 *nw, const u32 *tags)
{
    s32 x = 0, y = 0, W = 0, H = 0, iw = 0, ih = 0, minw = 0, minh = 0, maxw = 0, maxh = 0;
    u32 idcmp = 0, fl = 0;
    const char *title = 0;
    u8 *gads = 0, *target = 0, *super = 0;
    const s16 *zoom = 0;
    const char *pubname = 0, *stitle = 0;
    int fallback = 0, named = 0, busy = 0, placed = nw != 0, dpen = 255, bpen = 255;
    u32 fill = 0;
    const u32 *pic = 0;
    if (nw) {
        x = S16(nw, 0), y = S16(nw, 2), W = S16(nw, 4), H = S16(nw, 6);
        dpen = P8(nw, 8), bpen = P8(nw, 9), idcmp = P32(nw, 10), fl = P32(nw, 14), title = (const char *)P32(nw, 26), gads = (u8 *)P32(nw, 18);
        super = (u8 *)P32(nw, 34);      /* (with WFLG_SUPER_BITMAP) */
        minw = S16(nw, 38), minh = S16(nw, 40), maxw = P16(nw, 42), maxh = P16(nw, 44);
        if ((P16(nw, 46) & 0xF) == 15 || (P16(nw, 46) & 0xF) == 2)    /* Type CUSTOMSCREEN or PUBLICSCREEN: its
                                         * Screen (20.5); WBENCHSCREEN 1 or 0 the desktop */
            target = (u8 *)P32(nw, 30);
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
        case 0x80005A00u - 0x80000063u: pic = (const u32 *)d; break;    /* WA_ZPICTURE (23.11, libs/zlib.h) */
        case 1: x = (s32)d; break;
        case 2: y = (s32)d, placed = 1; break;
        case 3: W = (s32)d; break;
        case 4: H = (s32)d; break;
        case 5: dpen = (u8)d; break;                /* WA_DetailPen, WA_BlockPen (23.19) */
        case 6: bpen = (u8)d; break;
        case 7: idcmp = d; break;
        case 8: fl = d; break;
        case 9: gads = (u8 *)d; break;
        case 0xB: title = (const char *)d; break;
        case 0xD: target = (u8 *)d; break;          /* WA_CustomScreen (20.5) */
        case 0xE: super = (u8 *)d, fl = d ? fl | 0x80 : fl & ~0x80u; break;     /* WA_SuperBitMap (29.1) */
        case 0xC: stitle = (const char *)d; break;  /* WA_ScreenTitle */
        case 0x15: pubname = (const char *)d, named = 1, target = 0; break;     /* WA_PubScreenName: before
                                         * nw_Screen, whatever that holds (WBsteroids: 2) */
        case 0x16: target = d ? (u8 *)d : defpub[0] && gx_zs ? gx_zs->pub(defpub, 0) : 0; break;  /* WA_PubScreen
                                         * (0: the default public screen) */
        case 0x17: fallback = d != 0; break;        /* WA_PubScreenFallBack */
        case 0x22: fl = d ? fl | 0x100 : fl & ~0x100u; break;      /* WA_Backdrop */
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
        case 0x1A: zoom = (const s16 *)d; break;    /* WA_Zoom: ZipWindow's other box (15.9) */
        case 0x1C: fill = d; break;                 /* WA_BackFill (23.2) */
        case 0x60: fl = d ? fl | WFLG_HASICONIFY : fl & ~WFLG_HASICONIFY; break;   /* WA_IconifyGadget (23.8) */
        case 0x35: busy = d != 0; break;            /* WA_BusyPointer (21.3) */
        default: break;
        }
    }
    if (named && !target) {             /* a public screen by its name; without it the Workbench only with the fallback */
        target = (u8 *)g_LockPubScreen(pubname);
        if (target)                     /* (the lock only while opening: the window holds the screen from now on) */
            g_UnlockPubScreen(0, (u32)target);
        if (!target && !fallback)
            return 0;
    }
    u8 *s = (u8 *)wb_screen();
    if (!s)
        return 0;
    u8 *sdri = dri;
    if (target && target != s) {        /* a custom screen: its library knows it (20.4) */
        sdri = gx_zs ? gx_zs->dri(target) : 0;
        if (!sdri)
            return gx_say("a window on a screen guest mode does not know (%x)", (u32)target), 0;
        s = target;
    }
    int sw = P16(s, SC_Width), sh = P16(s, SC_Height);
    struct gw *g = 0;
    for (int i = 0; i < NWIN && !g; i++)
        if (!wins[i].w)
            g = &wins[i];
    if (!g)
        return gx_say("more than %d windows", NWIN), 0;
    u8 *m = (u8 *)gx_alloc(WIN_BYTES, MEMF_PUBLIC | MEMF_CLEAR);
    if (!m)
        return 0;
    memset(g, 0, sizeof *g);
    g->parent = part_of, g->req = part_req;
    g->scr = s == pubscr ? 0 : s;
    g->dri = sdri;
    g->pens = s == pubscr ? gx_pens : (u16 *)P32(sdri, 4);
    g->depth = (u8)(s == pubscr ? gx_depth : P16(sdri, 12));
    g->np = g->depth;
    if (gx_cx && cx_mark(s + SC_BitMap))
        g->cx = P16(s, SC_BitMap + 6), g->depth = P8(s, SC_BitMap + ZO_BitMap_Depth), g->np = 1;
    u8 *w = m;
    g->w = w, g->rp = m + WD_SIZEOF, g->bm = g->rp + RP_SIZEOF, g->layer = g->bm + ZO_BitMap_SIZEOF;
    if (fl & WFLG_GIMMEZEROZERO)
        g->irp = g->layer + LY_SIZEOF, g->ilayer = g->irp + RP_SIZEOF;
    /* the borders as AmigaOS's: the title bar the screen's WBorTop + the font's height + 1 (review B 11) */
    int deco = (fl & (WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET)) || title;
    int bl = P8(s, SC_WBorLeft), br = P8(s, SC_WBorRight),
        bt = deco ? P8(s, SC_WBorTop) + P16(scr_font(s), ZO_TextFont_tf_YSize) + 1 : P8(s, SC_WBorTop),
        bb = P8(s, SC_WBorBottom);
    if (fl & WFLG_SIZEGADGET) {         /* in the right border, unless only WFLG_SIZEBBOTTOM asks (22.19) */
        if (fl & 0x20)
            bb = 10;
        if ((fl & 0x10) || !(fl & 0x20))
            br = 18;
    }
    if (fl & WFLG_BORDERLESS)           /* no borders, but a title bar it asks for is there (25.2, measured on 3.1) */
        bl = bb = 0, br = fl & WFLG_SIZEGADGET ? br : 0, bt = deco ? P16(scr_font(s), ZO_TextFont_tf_YSize) + 1 : 0;
    border_room(gads, W ? W : iw ? iw + bl + br : sw - x, H ? H : ih ? ih + bt + bb : sh - y, &bl, &bt, &br, &bb);
    P8(w, WD_BorderLeft) = (u8)bl, P8(w, WD_BorderTop) = (u8)bt, P8(w, WD_BorderRight) = (u8)br, P8(w, WD_BorderBottom) = (u8)bb;
    if (iw)
        W = iw + bl + br;
    if (ih)
        H = ih + bt + bb;
    if (W <= 0)
        W = sw - x;
    if (H <= 0)
        H = sh - y;
    if (W < bl + br + 8) W = bl + br + 8;
    if (H < bt + bb + 4) H = bt + bb + 4;
    if (W > sw) W = sw;
    if (H > sh) H = sh;
    if (!placed && g->scr)              /* no place asked for: under the screen's title bar, or as high as it fits (23.15) */
        y = sh - H < P8(s, SC_BarHeight) + 1 ? sh - H : P8(s, SC_BarHeight) + 1;
    P32(w, WD_Flags) = fl & ~WFLG_WINDOWACTIVE;
    P32(w, WD_Title) = (u32)title;
    P32(w, WD_ScreenTitle) = (u32)stitle;
    P8(w, WD_DetailPen) = dpen == 255 ? P8(s, SC_DetailPen) : (u8)dpen;
    P8(w, WD_BlockPen) = bpen == 255 ? P8(s, SC_BlockPen) : (u8)bpen;
    P32(w, WD_WScreen) = (u32)s;
    P32(w, WD_RPort) = (u32)g->rp;
    u8 *wf = scr_font(s);               /* (the screen's font: RKRM Libraries, table 3-4; 23.35) */
    P32(w, WD_IFont) = (u32)wf;
    P32(w, WD_WLayer) = (u32)g->layer;
    P16(w, WD_MinWidth) = (u16)minw, P16(w, WD_MinHeight) = (u16)minh;
    P16(w, WD_MaxWidth) = (u16)maxw, P16(w, WD_MaxHeight) = (u16)maxh;
    S16(w, WD_LeftEdge) = (s16)x, S16(w, WD_TopEdge) = (s16)y;
    u8 *rp = g->rp;
    P32(rp, RP_Layer) = (u32)g->layer;
    P32(rp, RP_BitMap) = (u32)g->bm;
    P8(rp, RP_Mask) = 0xFF;
    P8(rp, RP_FgPen) = 1;
    P8(rp, RP_BgPen) = (u8)g->pens[7];     /* the window's background (the DrawInfo's BACKGROUNDPEN, 12.5) */
    P8(rp, RP_DrawMode) = 1;            /* JAM2 */
    P32(rp, RP_linpatcnt) = 0x0F000001, P16(rp, RP_LinePtrn) = 0xFFFF;
    c_SetFont(rp, wf);
    P32(g->layer, 12) = (u32)rp;        /* the Layer's rp and its window */
    P32(g->layer, 40) = (u32)w;
    if (g->irp) {                       /* GZZ (14.3): the program draws on the inside, the frame on the border */
        memcpy(g->irp, rp, RP_SIZEOF);
        P32(g->irp, RP_Layer) = (u32)g->ilayer;
        P32(g->ilayer, 12) = (u32)g->irp;
        P32(g->ilayer, 40) = (u32)w;
        P32(w, WD_RPort) = (u32)g->irp;
        P32(w, WD_BorderRPort) = (u32)rp;
        P32(w, WD_WLayer) = (u32)g->ilayer; /* the inner layer, as RPort's (review 10) */
        if ((fl & 0x80) && super)       /* (AmigaOS wants GIMMEZEROZERO with it; without: below) */
            P32(g->ilayer, 32) = P32(g->irp, RP_BitMap) = (u32)super;
    }
    if (canvas(g, W, H) < 0) {
        zx_FreeMem((u32)m, WIN_BYTES);
        g->w = 0;
        return 0;
    }
    struct dpywin d;
    memset(&d, 0, sizeof d);
    d.kind = WK_GUEST;
    d.flags = (u16)((fl & WFLG_REPORTMOUSE ? WF_MOTION : 0) | (fl & WFLG_RMBTRAP ? WF_RMB : 0) |
                    (fl & WFLG_ACTIVATE ? 0 : WF_NOFOCUS) |
                    ((fl & (0x100 | WFLG_ACTIVATE)) == 0x100 ? WF_BACK : 0) |    /* WFLG_BACKDROP (22.19) */
                    (part_of ? WF_PART : 0));
    d.x = (short)x, d.y = (short)y, d.w = (unsigned short)W, d.h = (unsigned short)H;
    if (fl & WFLG_SIZEGADGET) {
        P32(w, WD_Flags) |= WFLG_HASZOOM;       /* a window with a size gadget has a zoom gadget too (23.4, measured) */
        d.minw = (unsigned short)(minw > 0 ? minw : bl + br + 40);
        d.minh = (unsigned short)(minh > 0 ? minh : bt + bb + 10);
        d.maxw = (unsigned short)(maxw > 0 && maxw < 4096 ? maxw : 0);
        d.maxh = (unsigned short)(maxh > 0 && maxh < 4096 ? maxh : 0);
        if (d.minw > W) d.minw = (unsigned short)W;     /* the size it opens with is allowed, whatever its limits say */
        if (d.minh > H) d.minh = (unsigned short)H;
        if (d.maxw && d.maxw < W) d.maxw = (unsigned short)W;
        if (d.maxh && d.maxh < H) d.maxh = (unsigned short)H;
    } else
        d.minw = d.maxw = (unsigned short)W, d.minh = d.maxh = (unsigned short)H;
    if (zoom) {                         /* the desktop allows both boxes' sizes */
        s32 zw = zoom[2] > 0 ? zoom[2] : W, zh = zoom[3] > 0 ? zoom[3] : H;
        memcpy(g->zoom, zoom, 8);
        g->zoom[0] = zoom[0] < 0 ? (s16)x : zoom[0], g->zoom[1] = zoom[1] < 0 ? (s16)y : zoom[1];
        g->zoom[2] = (s16)zw, g->zoom[3] = (s16)zh;
        g->hasz = 1;
        P32(w, WD_Flags) |= WFLG_HASZOOM;
        if (zw < d.minw) d.minw = (unsigned short)zw;
        if (zh < d.minh) d.minh = (unsigned short)zh;
        if (d.maxw && zw > d.maxw) d.maxw = (unsigned short)zw;
        if (d.maxh && zh > d.maxh) d.maxh = (unsigned short)zh;
    }
    snprintf(d.title, sizeof d.title, "%s", title ? title : G.name);
    int id;
    if (g->scr) {                       /* on a custom screen: its library places it (20.4) */
        struct zs_canvas zc = { (u32)g->planes, g->psize, g->bpr, g->depth, g->cw, g->ch, 0, (u32)w };
        if (fl & 0x100)
            d.kind = WK_DESKTOP;        /* (WFLG_BACKDROP: behind the screen's other windows) */
        id = gx_zs->req(0, DPY_WIN_NEW, (u32)s, (u32)&d, (u32)&zc);
    } else
        id = dpy_newwin(&d);
    if (id < 0) {
        gx_say("the desktop refused the window (%s)", zwhy(id == -ENOMEM ? "out of memory" : "an error"));
        zx_FreeMem((u32)g->planes, g->bytes);
        zx_FreeMem((u32)m, WIN_BYTES);
        g->w = 0;
        return 0;
    }
    g->id = id;
    if (!gx_had_win)
        gx_had_win = 1, gx_seen();
    if (pic && !g->scr && pic[2]) {     /* (refused by a display without true colour: the planes it is) */
        const u32 *b = (const u32 *)pic[2];
        int pi = dpy_image_argb((int)b[0], (int)b[1], b + 2);
        if (pi > 0) {
            g->pic = pi, g->picx = (s16)pic[0], g->picy = (s16)pic[1], g->picw = (s16)b[0], g->pich = (s16)b[1];
            if (getenv("ZINE_GDEBUG"))
                gx_say("window %d has a picture %d x %d", id, g->picw, g->pich);
        }
    }
    if (g->scr)
        gx_wreq(g, ZSR_DIRECT, 1, 0, 0);
    S16(w, WD_LeftEdge) = d.x, S16(w, WD_TopEdge) = d.y;
    if (idcmp) {
        g->port = (u8 *)c_CreateMsgPort();
        P32(w, WD_UserPort) = (u32)g->port;
    }
    P32(w, WD_IDCMPFlags) = idcmp;
    P32(w, WD_NextWindow) = P32(s, SC_FirstWindow);    /* the screen's window list (review 11) */
    P32(s, SC_FirstWindow) = (u32)w;
    if (getenv("ZINE_GDEBUG"))          /* (the tests: where and how big, 14.8) */
        gx_say("window %d at %d,%d size %d x %d%s", id, d.x, d.y, W, H, fl & WFLG_GIMMEZEROZERO ? " (GZZ)" : "");
    if (fill) {                         /* before the frame, which goes on top */
        l_InstallLayerHook((u8 *)P32(w, WD_WLayer), fill);
        l_DoHookClipRects(fill, (u8 *)P32(w, WD_RPort), 0);
    }
    if ((fl & 0x80) && super && !g->irp)    /* no GIMMEZEROZERO: an ordinary window that begins with its BitMap's picture (29.26) */
        g_BltBitMapRastPort(super, 0, 0, rp, 0, 0, (s16)W, (s16)H, 0xC0);
    frame(g);
    if (gads) {
        P32(w, WD_FirstGadget) = (u32)gads;
        gx_cg_layout(g, 1);
        gx_gads_draw(g, gads, -1);
    }
    if (busy)
        pointer(g, busy_ptr, 16, 0, 0);
    if (g->scr)
        gx_wreq(g, ZSR_DIRECT, 2, 0, 0);
    return (u32)w;
}

u32 g_OpenWindow(const u8 *nw) { return g_OpenWindowTagList(nw, 0); }

/* an IntuiMessage: 52 bytes, then the runtime's mark, the window and the block's size (gx_imsg_reply knows its own by
 * them); IDCMP_IDCMPUPDATE's copy of a tag list after them in the same block */
static int dbg = -1;                    /* $ZINE_GDEBUG: every desktop event said on the error output (not when it is
                                         * "quiet") */
#define IM_MARK 0x47494D53u             /* "GIMS" */
#define IM_OWN 12
static void post(struct gw *g, u32 cls, u32 code, u32 qual, u32 iaddr, s32 mx, s32 my, const u32 *tags);
void gx_post(struct gw *g, u32 cls, u32 code, u32 qual, u32 iaddr)
{
    post(g, cls, code, qual, iaddr, S16(g->w, WD_MouseX), S16(g->w, WD_MouseY), 0);
    if (g->parent && cls == IDCMP_GADGETUP && iaddr && P16(iaddr, GG_Activation) & GACT_ENDGADGET)
        g->reqend = 1;
}
/* IDCMP_IDCMPUPDATE (16.4: a BOOPSI object's ICTARGET_IDCMP): IAddress a copy of tags (the system tags followed),
 * freed with the message when it is replied; an interim notification's Qualifier has IEQUALIFIER_REPEAT */
void gx_post_tags(u8 *w, const u32 *tags, u32 code, u32 qual)
{
    struct gw *g = gx_gw_of(w);
    if (g && tags)
        post(g, 0x00800000u, code, qual, 0, S16(w, WD_MouseX), S16(w, WD_MouseY), tags);
}
static void post(struct gw *g, u32 cls, u32 code, u32 qual, u32 iaddr, s32 mx, s32 my, const u32 *tags)
{
    if (g->parent) {                    /* a requester's: its window hears it, at its own coordinates */
        if (cls & (IDCMP_NEWSIZE | IDCMP_CHANGEWINDOW | IDCMP_REFRESHWINDOW | IDCMP_CLOSEWINDOW | IDCMP_MENUPICK) ||
            (cls & (IDCMP_RAWKEY | IDCMP_VANILLAKEY | IDCMP_MOUSEBUTTONS) && !(P16(g->req, RQ_Flags) & NOISYREQ)))
            return;
        mx += g->rx, my += g->ry;
        g = g->parent;
    }
    u8 *w = g->w, *port = (u8 *)P32(w, WD_UserPort);
    if (dbg > 0)
        dprintf(2, "zine: post %x to %x (idcmp %x) qual %x\n", cls, (u32)port, P32(w, WD_IDCMPFlags), qual);
    if (!port || !(P32(w, WD_IDCMPFlags) & cls) || cls == IDCMP_NEWSIZE)
        gx_con_event(w, cls, code, qual, mx, my);       /* what the program did not ask for is the console's (22.9) */
    if (!port || !(P32(w, WD_IDCMPFlags) & cls))
        return;
    u32 nt = 0;
    for (zu32 *l = (zu32 *)tags; tags && c_NextTagItem(&l) && nt < 257;)
        nt++;
    if (nt > 256) {                     /* a notification's tags: 256 at most (limits.md), said once */
        static int said;
        if (!said++)
            gx_say("an IDCMPUPDATE message with more than 256 tags: the first 256 sent");
        nt = 256;
    }
    u32 size = IM_SIZEOF + IM_OWN + (tags ? nt * 8 + 8 : 0);
    u8 *m = (u8 *)gx_alloc(size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!m)
        return;
    if (tags) {
        u32 *d = (u32 *)(m + IM_SIZEOF + IM_OWN), *t;
        zu32 *l = (zu32 *)tags;
        for (u32 k = 0; k < nt && (t = (u32 *)c_NextTagItem(&l)); k++)
            *d++ = t[0], *d++ = t[1];
        *d = 0;                         /* TAG_DONE (cleared memory) */
        iaddr = (u32)(m + IM_SIZEOF + IM_OWN);
    }
    P16(m, ZO_Message_mn_Length) = IM_SIZEOF;
    P32(m, IM_Class) = cls;
    P16(m, IM_Code) = (u16)code;
    P16(m, IM_Qualifier) = (u16)qual;
    P32(m, IM_IAddress) = iaddr;
    S16(m, IM_MouseX) = (s16)mx, S16(m, IM_MouseY) = (s16)my;
    gx_systime((u32 *)(m + IM_Seconds));
    P32(m, IM_IDCMPWindow) = (u32)w;
    if (cls == IDCMP_INTUITICKS)
        g->ticked = 1;
    P32(m, IM_SIZEOF) = IM_MARK;
    P32(m, IM_SIZEOF + 4) = (u32)w;
    P32(m, IM_SIZEOF + 8) = size;
    P8(m, ZO_Node_ln_Type) = NT_MESSAGE;
    c_AddTail((struct zlist *)(port + ZO_MsgPort_mp_MsgList), (struct znode *)m);
    if ((P8(port, ZO_MsgPort_mp_Flags) & 3) == 0)
        gx_wake((u8 *)P32(port, ZO_MsgPort_mp_SigTask), 1u << (P8(port, ZO_MsgPort_mp_SigBit) & 31));
    else
        gx_softint(port);               /* (a PA_SOFTINT port: workbench.library's AppIcons, 17.5) */
}

int gx_imsg_reply(u8 *m)
{
    if (P32(m, IM_SIZEOF) != IM_MARK || P16(m, ZO_Message_mn_Length) != IM_SIZEOF ||
        c_TypeOfMem((u32)m + IM_SIZEOF + IM_OWN - 1) == 0)
        return 0;
    u32 size = P32(m, IM_SIZEOF + 8);
    if (size < IM_SIZEOF + IM_OWN || c_TypeOfMem((u32)m + size - 1) == 0)
        return 0;
    P32(m, IM_SIZEOF) = 0;
    if (P32(m, IM_Class) == IDCMP_INTUITICKS) {
        struct gw *g = gx_gw_of((u8 *)P32(m, IM_SIZEOF + 4));
        if (g)
            g->ticked = 0;
    }
    zx_FreeMem((u32)m, size);
    return 1;
}

void g_CloseWindow(u8 *w)
{
    struct gw *g = gx_gw_of(w);
    if (!g)
        return;
    for (struct gw *c; !g->parent && (c = gx_req_find(g, 0));)
        gx_req_close(c);                /* its requesters go with it */
    gx_gad_end(g);                      /* an active BOOPSI gadget hears it ends (GM_GOINACTIVE, 16.4) */
    if (g->id)
        gx_wreq(g, DPY_WIN_CLOSE, 0, 0, 0);
    if (g->pic)
        dpy_image_free(g->pic), g->pic = 0;
    u8 *ws = (u8 *)P32(w, WD_WScreen);
    for (u32 *l = ws ? (u32 *)(ws + SC_FirstWindow) : 0; l && *l; l = (u32 *)(*l + WD_NextWindow))
        if (*l == (u32)w) {             /* off the screen's window list */
            *l = P32(w, WD_NextWindow);
            break;
        }
    if (P32(G.intui, IB_ActiveWindow) == (u32)w)
        no_active();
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
    if (g->menutext)
        zx_FreeMem((u32)g->menutext, g->menulen + 1);
    if (g->ptr)
        zx_FreeMem((u32)g->ptr, sizeof(struct dpyptr)), g->ptr = 0;
    if (gx_modal == g)
        gx_modal = 0;
    zx_FreeMem((u32)g->planes, g->bytes);
    zx_FreeMem((u32)w, WIN_BYTES);
    g->w = 0;
}

u32 g_ModifyIDCMP(u8 *w, u32 f)
{
    struct gw *g = gx_gw_of(w);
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
    struct gw *g = gx_gw_of(w);
    if (!g)
        return;
    if (st != (const char *)-1) {       /* the screen's title while the window is active (its custom screen's bar) */
        P32(w, WD_ScreenTitle) = (u32)st;
        if (g->scr && t == (const char *)-1)
            gx_wreq(g, DPY_WIN_SET, WS_TITLE, (u32)"", 0);
    }
    if (t == (const char *)-1)
        return;
    P32(w, WD_Title) = (u32)t;
    if (g->id)
        gx_wreq(g, DPY_WIN_SET, WS_TITLE, (u32)(t ? t : ""), 0);
    frame(g);
}
void g_RefreshWindowFrame(u8 *w)        /* (every gadget too, as on Kickstart 3.1) */
{
    struct gw *g = gx_gw_of(w);
    if (!g)
        return;
    frame(g);
    gx_gads_draw(g, (u8 *)P32(w, WD_FirstGadget), -1);
}
/* ActivateWindow (-450): on a screen of the program's own; on the desktop the user says which window has the keys */
void g_ActivateWindow(u8 *w)
{
    struct gw *g = gx_gw_of(w);
    if (g && g->id && g->scr)
        gx_wreq(g, ZSR_ACTIVE, 0, 0, 0);
}
void g_BeginRefresh(u8 *w) { (void)w; }
/* (LAYERREFRESH, set when the window grew: MUI redraws nothing without it, 25.12) */
void g_EndRefresh(u8 *w, u32 done)
{
    u8 *l = w ? (u8 *)P32(w, WD_WLayer) : 0;
    if (l && done)
        P16(l, 30) &= (u16)~0x80;
}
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
/* (the window's limits hold only one with a size gadget, measured on 3.1: 23.61) */
static s32 inlim(u8 *w, s32 v, u32 lo, u32 hi)
{
    if (!(P32(w, WD_Flags) & WFLG_SIZEGADGET))
        return v;
    if (v < P16(w, lo)) return P16(w, lo);
    return P16(w, hi) && v > P16(w, hi) ? P16(w, hi) : v;
}
/* a size asked for: wait until the desktop has given one, at most 0.3 s. On AmigaOS the input task does it while the program runs,
 * and Blitz Basic's WSize looks at the window's Width until it is there, with no call that would let the answer in (29.26) */
static struct gw *resized;              /* the window the last EV_RESIZE was for */
static u8 pumping;                      /* gx_pump_now is in event(): no events come until it returns */
static void size_wait(struct gw *g, s32 W, s32 H)
{
    if (pumping || (W == g->cw && H == g->ch))
        return;
    for (u32 t = gx_now(); resized != g && gx_now() - t < 30; ) {
        gx_pump_now();
        if (resized != g)
            sys_sleep(1);
    }
}
void g_SizeWindow(u8 *w, s16 dx, s16 dy)
{
    struct gw *g = gx_gw_of(w);
    if (!g || !g->id)
        return;
    s32 W = inlim(w, g->cw + dx, WD_MinWidth, WD_MaxWidth), H = inlim(w, g->ch + dy, WD_MinHeight, WD_MaxHeight);
    resized = 0;
    if (W > 0 && H > 0 && gx_wreq(g, DPY_WIN_SET, WS_SIZE, (u32)W << 16 | (u16)H, 0) >= 0)
        size_wait(g, W, H);
}
/* ChangeWindowBox(window a0, left d0, top d1, width d2, height d3) (V36): place and size in one request (14.2,
 * review 6); an older desktop without WS_PLACE: the size only */
void g_ChangeWindowBox(u8 *w, s16 x, s16 y, s16 W, s16 H)
{
    struct gw *g = gx_gw_of(w);
    if (!g || !g->id)
        return;
    if (W < 1 || H < 1 || W > 4095 || H > 4095)
        return;
    W = (s16)inlim(w, W, WD_MinWidth, WD_MaxWidth), H = (s16)inlim(w, H, WD_MinHeight, WD_MaxHeight);
    resized = 0;
    if (gx_wreq(g, DPY_WIN_SET, WS_PLACE, (u32)(u16)(s16)x << 16 | (u16)(s16)y, (u32)W << 16 | (u32)H) >= 0)
        S16(w, WD_LeftEdge) = x, S16(w, WD_TopEdge) = y;
    else if (gx_wreq(g, DPY_WIN_SET, WS_SIZE, (u32)W << 16 | (u32)H, 0) < 0)
        return;
    size_wait(g, W, H);
}
/* ZipWindow(window a0) (-504): to the other box (WA_Zoom's, or without one the smallest size at the same place) and
 * back; CHANGEWINDOW as for ChangeWindowBox (15.9) */
void g_ZipWindow(u8 *w)
{
    struct gw *g = gx_gw_of(w);
    if (!g || !g->id)
        return;
    s16 cur[4] = { S16(w, WD_LeftEdge), S16(w, WD_TopEdge), S16(w, WD_Width), S16(w, WD_Height) };
    if (!g->hasz) {
        g->zoom[0] = cur[0], g->zoom[1] = cur[1];
        g->zoom[2] = (s16)(P16(w, WD_MinWidth) ? P16(w, WD_MinWidth) : cur[2]);
        g->zoom[3] = (s16)(P16(w, WD_MinHeight) ? P16(w, WD_MinHeight) : cur[3]);
        g->hasz = 1;
    }
    s16 to[4];
    memcpy(to, g->zoom, 8);
    memcpy(g->zoom, cur, 8);
    g_ChangeWindowBox(w, to[0], to[1], to[2], to[3]);
}
void g_CurrentTime(u32 *s, u32 *us)
{
    u32 tv[2];
    gx_systime(tv);
    if (s)
        *s = tv[0];
    if (us)
        *us = tv[1];
}

/* ---- the drawing calls' rectangles (13.4) ---- */
static u8 *own_rp;                      /* (gx_rp's) in the arenas: the shared drawing code checks its RastPort is guest memory */
/* the window a RastPort draws into: by its layer, or by its BitMap (a program's own RastPort without a layer on the window's
 * BitMap: its coordinates are the canvas's) */
static struct gw *rp_win(u8 *rp)
{
    if (!rp)
        return 0;
    u8 *ly = (u8 *)P32(rp, RP_Layer), *bm = (u8 *)P32(rp, RP_BitMap);
    struct gw *g = gx_gw_of_layer(ly);
    if (g)
        return g;
    for (int i = 0; i < NWIN; i++)
        if (wins[i].w && bm == wins[i].bm)
            return &wins[i];
    return 0;
}
void gx_drew(u8 *rp, int x0, int y0, int x1, int y1)
{
    struct gw *g = rp_win(rp);
    if (!g) {                           /* a custom screen's own RastPort: its fallback window shows it (20.6) */
        u8 *l = rp ? (u8 *)P32(rp, RP_Layer) : 0;
        if (gx_layer_ok(l) == 2)        /* (a layer of the program's own on it, 22.18) */
            x0 += LY_X0(l), x1 += LY_X0(l), y0 += LY_Y0(l), y1 += LY_Y0(l);
        if (gx_zs && rp) {
            if (!gx_watching)
                gx_watch();
            gx_zs->bmdirty((u8 *)P32(rp, RP_BitMap), x0, y0, x1, y1);
        }
        return;
    }
    u8 *ly = (u8 *)P32(rp, RP_Layer);   /* the layer's place in the canvas (a GZZ inside), or none */
    int dx = 0, dy = 0;
    if (ly && g->ilayer == ly && LY_SBM(ly) && P32(rp, RP_BitMap) == P32(ly, 32)) {
        gx_sbm_show(ly, x0, y0, x1, y1);
        return;
    }
    if (gx_layer_ok(ly))                /* (a layer of the program's own there too, 22.18) */
        dx = LY_X0(ly), dy = LY_Y0(ly);
    u8 *bm = (u8 *)P32(rp, RP_BitMap);  /* (29.20) the window's RastPort with another BitMap in it (HelmDemo: its screen's buffers) */
    if (bm && bm != g->bm && P32(bm, ZO_BitMap_Planes) - (u32)g->planes >= g->psize * g->np) {
        if (g->scr) {
            if (!g->thru && gx_wreq(g, ZSR_DIRECT, 3, (u32)bm, 0) == 1)
                g->thru = 1;
            gx_zs->bmdirty(bm, x0 + dx, y0 + dy, x1 + dx, y1 + dy);
        }
        if (!gx_watching)
            gx_watch();
        return;
    }
    (rp == own_rp ? gx_gdirty : gx_dirty)(g, x0 + dx, y0 + dy, x1 + dx, y1 + dy);
}
/* (23.37) one pixel in a window with no clip region and nothing lying over it: programs plot whole pictures so, and the general
 * way (gl_begin, c_WritePixel, gx_drew) asks for the window, the layer and the memory again and again */
int gx_dot(u8 *rp, int x, int y)
{
    u8 *ly = rp ? (u8 *)P32(rp, RP_Layer) : 0, *bm;
    struct gw *g = gx_gw_of_layer(ly);
    if (!g || gx_covered || P32(ly, LY_ClipRegion) || (bm = (u8 *)P32(rp, RP_BitMap)) != g->bm)
        return 1;
    x += LY_X0(ly), y += LY_Y0(ly);
    if (y < g->top)
        return 1;
    if (x < S16(ly, LY_MinX) || y < S16(ly, LY_MinX + 2) || x > S16(ly, LY_MinX + 4) || y > S16(ly, LY_MinX + 6) ||
        x < 0 || y < 0 || x >= P16(bm, ZO_BitMap_BytesPerRow) * 8 || y >= P16(bm, ZO_BitMap_Rows))
        return -1;
    zd_dot(bm, x, y, P8(rp, RP_FgPen), P8(rp, RP_DrawMode), P8(rp, RP_Mask));
    gx_dirty(g, x, y, x + 1, y + 1);
    return 0;
}
void gx_drew_bm(u8 *bm, int x0, int y0, int x1, int y1)
{
    int any = 0;
    for (int i = 0; bm && i < NWIN; i++)
        if (wins[i].w && wins[i].bm == bm)
            dirty(&wins[i], x0, y0, x1, y1), any = 1;
    if (!any && bm && gx_zs)
        gx_zs->bmdirty(bm, x0, y0, x1, y1);
}
struct gw *gx_gw_rp(u8 *rp)
{
    return rp_win(rp);
}
u8 *gx_dri_rp(u8 *rp)
{
    struct gw *g = rp_win(rp);
    return g ? g->dri : dri;
}
/* a RastPort of the runtime's own onto a window's canvas: the gadgets' and requesters' drawing never changes the
 * program's pens, mode or pen position */
u8 *gx_rp(struct gw *g)
{
    if (!own_rp && !(own_rp = (u8 *)gx_alloc(RP_SIZEOF, MEMF_PUBLIC | MEMF_CLEAR)))
        gx_die("drawing", zwhy("out of memory"));
    g_InitRastPort(own_rp);
    P32(own_rp, RP_BitMap) = (u32)g->bm;
    return own_rp;
}

/* ---- intuition's other window calls (13.3) ---- */
void g_ReportMouse(u32 on, u8 *w)       /* ReportMouse(flag d0, window a0) (-234) */
{
    struct gw *g = gx_gw_of(w);
    if (!g)
        return;
    if (on)
        P32(w, WD_Flags) |= WFLG_REPORTMOUSE;
    else
        P32(w, WD_Flags) &= ~WFLG_REPORTMOUSE;
    u32 f = (on ? WF_MOTION : 0) | (P32(w, WD_Flags) & WFLG_RMBTRAP ? WF_RMB : 0);
    gx_wreq(g, DPY_WIN_SET, WS_FLAGS, f, 0);
}
/* MoveWindow(window a0, dx d0, dy d1) (-168): asked of the desktop (WS_PLACE; the window manager decides), the
 * window's place at once (Blitz Basic's WMove looks at it until it is there: 29.26), set right if the desktop had another one in
 * mind, and IDCMP_CHANGEWINDOW, when its answer comes (EV_MOVED); WindowToFront/Back (-312/-306) and
 * MoveWindowInFrontOf (-480, as to the front) by WS_STACK, the focus kept (14.2) */
void g_MoveWindow(u8 *w, s16 dx, s16 dy)
{
    struct gw *g = gx_gw_of(w);
    if (!g || !g->id || !(dx || dy))
        return;
    s16 x = (s16)(S16(w, WD_LeftEdge) + dx), y = (s16)(S16(w, WD_TopEdge) + dy);
    if (gx_wreq(g, DPY_WIN_SET, WS_PLACE, (u32)(u16)x << 16 | (u16)y, 0) >= 0)
        S16(w, WD_LeftEdge) = x, S16(w, WD_TopEdge) = y;
}
static void stack(u8 *w, u32 back)
{
    struct gw *g = gx_gw_of(w);
    if (!g || !g->id)
        return;
    gx_wreq(g, DPY_WIN_SET, WS_STACK, back, 0);
    for (int i = 0; g->scr && i < NWIN; i++)    /* (the desktop keeps its requesters on it: WS_OVER) */
        if (wins[i].w && wins[i].parent == g)
            gx_wreq(&wins[i], DPY_WIN_SET, WS_STACK, 0, 0);
}
void g_WindowToFront(u8 *w) { stack(w, 0); }
void g_WindowToBack(u8 *w) { stack(w, 1); }
void g_MoveWindowInFrontOf(u8 *w, u8 *behind) { (void)behind; stack(w, 0); }
/* SetPointer(window a0, data a1, height d0, width d1, xoffset d2, yoffset d3) (-270), ClearPointer (-60),
 * SetWindowPointerA(window a0, tags a1) (-816; WA_Pointer 0: the default, WA_BusyPointer: ours) (21.3): the window's
 * own picture while it is active, through displayd's WS_POINTER (on a custom screen its library's SS_POINTER) */
void g_SetPointer(u8 *w, u16 *d, s16 h, s16 wd, s16 x, s16 y)
{
    (void)wd;
    struct gw *g = gx_gw_of(w);
    if (g && d)
        pointer(g, d + 2, h, x, y);     /* (past the two control words) */
}
void g_ClearPointer(u8 *w)
{
    struct gw *g = gx_gw_of(w);
    if (g && g->ptr) {
        gx_wreq(g, DPY_WIN_SET, WS_POINTER, 0, 0);
        zx_FreeMem((u32)g->ptr, sizeof(struct dpyptr));
        g->ptr = 0;
    }
}
void g_SetWindowPointerA(u8 *w, const u32 *tags)
{
    struct gw *g = gx_gw_of(w);
    if (!g)
        return;
    int busy = 0;
    for (const u32 *t = tags; t && t[0];) {     /* (TAG_IGNORE, MORE, SKIP as utility's) */
        if (t[0] == 1) { t += 2; continue; }
        if (t[0] == 2) { t = (const u32 *)t[1]; continue; }
        if (t[0] == 3) { t += 2 + 2 * t[1]; continue; }
        if (t[0] == TAG(0x35))
            busy = t[1] != 0;
        t += 2;
    }
    if (busy)
        pointer(g, busy_ptr, 16, 0, 0);
    else
        g_ClearPointer(w);              /* (WA_Pointer: a pointerclass object is not drawn: the default) */
}
/* AllocRemember(rememberKey a0, size d0, flags d1) (-396), FreeRemember(rememberKey a0, reallyForget d0) (-408):
 * Remember {NextRemember 0, RememberSize 4, Memory 8} */
u32 g_AllocRemember(u32 *key, u32 size, u32 flags)
{
    u32 *r = (u32 *)gx_alloc(12, MEMF_PUBLIC | MEMF_CLEAR);
    u32 m = r ? gx_alloc(size, flags) : 0;
    if (!m) {
        if (r)
            zx_FreeMem((u32)r, 12);
        return 0;
    }
    r[1] = size, r[2] = m;
    r[0] = key ? *key : 0;
    if (key)
        *key = (u32)r;
    return m;
}
void g_FreeRemember(u32 *key, u16 forget)
{
    for (u32 n = 0; key && *key && n < 100000; n++) {
        u32 *r = (u32 *)*key;
        *key = r[0];
        if (forget && r[2])
            zx_FreeMem(r[2], r[1]);
        zx_FreeMem((u32)r, 12);
    }
}
/* the public screen's colours are the desktop's: asked, never changed (12.4); a custom screen's are the program's,
 * set through its library (20.5) */
static int owncm(u8 *cm, u32 first, u32 n, u32 *rgb, int set)
{                                       /* a ColorMap GetColorMap made (its tables lie behind it): in memory only */
    if ((u32)cm & 1 || !c_TypeOfMem((u32)cm) || P32(cm, 4) != (u32)cm + 52 || P8(cm, 1) != 2 ||
        P32(cm, 12) != (u32)cm + 52 + 2 * P16(cm, 2))
        return -1;
    u32 have = P16(cm, 2);
    u16 *hi = (u16 *)(cm + 52) + first, *lo = hi + have;
    for (; rgb && n && first < have; n--, first++, hi++, lo++)
        for (int s = 8; s >= 0; s -= 4, rgb++)
            if (set)
                *hi = (u16)((*hi & ~(15 << s)) | (*rgb >> 28) << s), *lo = (u16)((*lo & ~(15 << s)) | (*rgb >> 24 & 15) << s);
            else
                *rgb = ((*hi >> s & 15u) << 4 | (*lo >> s & 15u)) * 0x01010101u;
    return (int)have;
}
static int zcol(u8 *vpcm, u32 first, u32 n, u32 *rgb, int set)
{
    int have = gx_zs && vpcm ? gx_zs->colours(vpcm, first, n, rgb, set) : -1;
    return have < 0 && vpcm ? owncm(vpcm, first, n, rgb, set) : have;
}
static u32 c4(u32 v) { return (v & 15) * 0x11111111u; }
void g_SetRGB4(u8 *vp, u16 n, u8 r, u8 gr, u8 b)
{
    /* (a value over 15, as TopYahtzee gives it: measured on AmigaOS 3.1, 0x84 is shown as 0xC4, 0x64 as 0x64; 23.46) */
#define C8(v) (((v) | (v) << 4) & 0xFF) * 0x01010101u
    u32 t[3] = { C8(r), C8(gr), C8(b) };
    zcol(vp, n, 1, t, 1);
}
void g_LoadRGB4(u8 *vp, u16 *c, u16 n)
{
    for (u32 i = 0; c && i < n && i < 256; i++) {
        u32 t[3] = { c4(c[i] >> 8), c4(c[i] >> 4), c4(c[i]) };
        if (zcol(vp, i, 1, t, 1) < 0)
            return;
    }
}
/* LoadRGB32(vp a0, table a1) (-882): {count << 16 | first, count x (r, g, b), ..., 0} */
void g_LoadRGB32(u8 *vp, u32 *t)
{
    for (int k = 0; t && *t && k < 256; k++) {
        u32 cnt = *t >> 16, first = *t & 0xFFFF;
        if (cnt > 256 || first + cnt > 256)
            return;                     /* (a table no screen has: left alone) */
        if (zcol(vp, first, cnt, t + 1, 1) < 0)
            return;
        t += 1 + 3 * cnt;
    }
}
/* SetRGB4CM(cm a0, n d0, r d1, g d2, b d3) (-630) */
void g_SetRGB4CM(u8 *cm, u16 n, u8 r, u8 gr, u8 b) { g_SetRGB4(cm, n, r, gr, b); }
static u16 pal16[16];
static void pal_get(void)               /* the desktop's colours in the guest's order */
{
    if (pal16[1] || pal16[2])
        return;
    u16 p[16];
    int n = 1 << gx_depth;
    memset(p, 0, sizeof p);
    dpy_palette(p, n);
    for (int i = 0; i < n; i++)
        pal16[i] = p[pmap[0] | pmap[1] ? pmap[i] : i];
}
s32 g_GetRGB4(u8 *cm, u32 i)
{
    u32 t[3];
    int sz = zcol(cm, i, 1, t, 0);
    if (sz >= 0)                        /* a custom screen's: an entry it does not have -1 */
        return i < (u32)sz ? (s32)((t[0] >> 28) << 8 | (t[1] >> 28) << 4 | t[2] >> 28) : -1;
    pal_get();
    return i < 16 ? pal16[i] : -1;
}
/* ObtainBestPenA(cm a0, r d1, g d2, b d3, tags a1) (-840), FindColor(cm a3, r d1, g d2, b d3, max d4) (-1008): the
 * nearest of the desktop's colours (a custom screen's: of its palette) to the 32-bit components */
u32 g_FindColor(u8 *cm, u32 r, u32 gr, u32 b, s32 max)
{
    u32 t[3];
    int sz = zcol(cm, 0, 1, t, 0);
    if (sz > 0) {                       /* a custom screen: its colours one by one, 8 bits a component */
        int n = max >= 0 && max < sz ? max + 1 : sz, best = 0;
        u32 bd = ~0u;
        for (int i = 0; i < n; i++) {
            zcol(cm, (u32)i, 1, t, 0);
            int dr = (int)(t[0] >> 24) - (int)(r >> 24), dg = (int)(t[1] >> 24) - (int)(gr >> 24),
                db = (int)(t[2] >> 24) - (int)(b >> 24);
            u32 d = (u32)(dr * dr * 3 + dg * dg * 4 + db * db * 2);
            if (d < bd)
                bd = d, best = i;
        }
        return (u32)best;
    }
    pal_get();
    int n = 1 << gx_depth;
    if (max >= 0 && max < n)
        n = max + 1;
    return (u32)nearest(pal16, n, (u16)((r >> 28) << 8 | (gr >> 28) << 4 | b >> 28), 0);
}
/* ObtainBestPenA (-840): on a custom screen (21.5) a pen of exactly that colour shared, else a free pen given the
 * colour, else the nearest shared; on the desktop the nearest of its fixed colours */
u32 g_ObtainBestPenA(u8 *cm, u32 r, u32 gr, u32 b, u32 *tags)
{
    (void)tags;
    u32 t[3] = { r, gr, b };
    if (gx_zs && zcol(cm, 0, 1, 0, 0) > 0) {
        u32 n = g_FindColor(cm, r, gr, b, -1), c[3];
        if (zcol(cm, n, 1, c, 0) >= 0 && !((c[0] ^ r) >> 24) && !((c[1] ^ gr) >> 24) && !((c[2] ^ b) >> 24))
            if (gx_zs->pen(cm, (s32)n, 0, 2) >= 0)
                return n;               /* (shared: obtained, its colour as it is; an exclusive one: a free pen) */
        s32 p = gx_zs->pen(cm, -1, t, 0);
        if (p >= 0)
            return (u32)p;
        return n;
    }
    return g_FindColor(cm, r, gr, b, -1);
}
void g_ReleasePen(u8 *cm, u32 n) { if (gx_zs) gx_zs->penfree(cm, (s32)n); }
/* ObtainPen(cm a0, n d0, r d1, g d2, b d3, flags d4) (-954): the desktop's colours are fixed: a shared pen is the
 * nearest one (n -1) or n itself when it is a desktop pen and its colour is asked for anyway; PEN_EXCLUSIVE (1) and a
 * colour change of a given pen are refused (-1), as on a full Workbench screen (16.5) */
s32 g_ObtainPen(u8 *cm, s32 n, u32 r, u32 gr, u32 b, u32 fl)
{
    u32 t[3] = { r, gr, b };
    int sz = zcol(cm, 0, 1, t + 0, 0);
    if (sz > 0) {                       /* a custom screen is the program's: pen n gets its colour (20.5), n -1 a
                                         * free one (21.5) */
        t[0] = r, t[1] = gr, t[2] = b;
        return gx_zs ? gx_zs->pen(cm, n, t, fl) : -1;
    }
    if (fl & 1)
        return -1;
    if (n >= 0)
        return n < (1 << gx_depth) && g_FindColor(cm, r, gr, b, -1) == (u32)n ? n : -1;
    return (s32)g_FindColor(cm, r, gr, b, -1);
}
/* GetRGB32(cm a0, first d0, n d1, table a1) (-900): the desktop's colours, each component in 32 bits */
void g_GetRGB32(u8 *cm, u32 first, u32 n, u32 *t)
{
    if (n > 256)                        /* (a ColorMap has at most 256) */
        n = 256;
    int sz = zcol(cm, 0, 1, 0, 0);     /* (no table: only the palette's size) */
    if (sz > 0 && t) {                  /* a custom screen's palette (20.5) */
        for (u32 i = 0; i < n; i++, t += 3)
            if (first + i >= (u32)sz || zcol(cm, first + i, 1, t, 0) < 0)
                t[0] = t[1] = t[2] = 0;
        return;
    }
    pal_get();
    for (u32 i = 0; t && i < n; i++) {
        u16 c = first + i < 16 ? pal16[first + i] : 0;
        for (int k = 0; k < 3; k++)
            *t++ = ((c >> (8 - 4 * k)) & 15) * 0x11111111u;
    }
}
/* SetRGB32 (-852), SetRGB32CM (-996): the desktop's colours are the looks', never a program's; a custom screen's */
void g_SetRGB32(u8 *vp, u32 n, u32 r, u32 gr, u32 b)
{
    u32 t[3] = { r, gr, b };
    zcol(vp, n, 1, t, 1);
}
/* ScrollWindowRaster(win a1, dx d0, dy d1, xmin d2, ymin d3, xmax d4, ymax d5) (-798): ScrollRaster in the window's
 * RastPort; every guest window keeps its pixels, so the uncovered strip is cleared and nothing is to be refreshed */
void g_ScrollRaster(u8 *rp, s16 dx, s16 dy, s16 x0, s16 y0, s16 x1, s16 y1);
void g_ScrollWindowRaster(u8 *w, s16 dx, s16 dy, s16 x0, s16 y0, s16 x1, s16 y1)
{
    if (w && P32(w, WD_RPort))
        g_ScrollRaster((u8 *)P32(w, WD_RPort), dx, dy, x0, y0, x1, y1);
}
/* DoubleClick(s1 d0, m1 d1, s2 d2, m2 d3) (-102): the two clicks within half a second (Input preferences' default) */
u32 g_DoubleClick(u32 s1, u32 m1, u32 s2, u32 m2)
{
    if (s2 < s1 || s2 - s1 > 1)
        return 0;
    s32 d = (s32)(s2 - s1) * 1000000 + (s32)m2 - (s32)m1;
    return d >= 0 && d <= 500000;
}
/* LockPubScreenList (-522): a list holding the public screen, as a PubScreenNode's list (ln_Name "Workbench",
 * psn_Screen at 14); UnlockPubScreenList (-528) */
u32 g_LockPubScreenList(void)
{
    static u8 l[14], node[5][30];       /* the Workbench, then the guest's public custom screens (20.5), made again at
                                         * each call */
    wb_screen();
    int n = 1;
    P32(node[0], 10) = (u32)"Workbench", P32(node[0], 14) = (u32)pubscr;
    for (int i = 0; gx_zs && n < 5; i++) {
        u8 *c = gx_zs->pub(0, i);
        if (!c)
            break;
        P32(node[n], 10) = (u32)gx_zs->pubname(c), P32(node[n], 14) = (u32)c;
        n++;
    }
    P32(l, 0) = (u32)node[0], P32(l, 4) = 0, P32(l, 8) = (u32)node[n - 1];
    for (int i = 0; i < n; i++) {
        P32(node[i], 0) = i + 1 < n ? (u32)node[i + 1] : (u32)l + 4;
        P32(node[i], 4) = i ? (u32)node[i - 1] : (u32)l;
    }
    return (u32)l;
}
u32 g_LockIBase(u32 x) { (void)x; return 0; }
/* AllocBitMap(w d0, h d1, depth d2, flags d3, friend a0) (-918): a planar BitMap, its planes one after another in any
 * memory (the guest's drawing is the CPU's), cleared with BMF_CLEAR (1), a row of each plane in turn with
 * BMF_INTERLEAVED (4: BytesPerRow counts them all, seen on 3.2); FreeBitMap (-924). The planes' block and
 * the BitMap in one allocation: 40 bytes, then the size, then the planes */
u32 g_AllocBitMap(u32 w, u32 h, u32 depth, u32 fl, u8 *fr)
{
    int f = -1;
    if (gx_cx && (fl & 0x80)) {         /* (D137) BMF_SPECIALFMT, the format in the top byte: PIXFMT_LUT8, RGB16, ARGB32 */
        f = fl >> 24 == 0 ? CX_LUT8 : fl >> 24 == 5 ? CX_RGB16 : fl >> 24 == 11 ? CX_ARGB32 : -1;
        if (f < 0)
            return 0;
    } else if (gx_cx) {                 /* more than 8 planes there are not; else as the friend is, when asked (BMF_MINPLANES) */
        int k = fr ? cx_mark(fr) : 0;
        if (k && ((fl & 0x10) || (depth > 8 && P8(fr, ZO_BitMap_Depth) >= depth)))
            f = k - 1;
        else if (depth > 8 && depth <= 32)
            f = depth <= 16 ? CX_RGB16 : CX_ARGB32;
    }
    if (f >= 0) {
        u32 bpr = ((w << f) + 3) & ~3u, n = 48 + bpr * h, slot = CX_DESK;
        const u8 *l = fr && cx_mark(fr) ? fr : P32(G.intui, IB_FirstScreen) ? (const u8 *)P32(G.intui, IB_FirstScreen) + SC_BitMap : 0;
        if (!w || !h || w > 0xFFFF || h > 0xFFFF || bpr > 0xFFFF || bpr * h > 0x0FFFFFFF)
            return 0;
        if (l && cx_mark(l))            /* (its palette: the friend's, or the front screen's) */
            slot = P16(l, 6) >> 4 & 15;
        u8 *m = (u8 *)gx_alloc(n, (fl & 1) ? MEMF_PUBLIC | MEMF_CLEAR : MEMF_PUBLIC);
        if (!m)
            return 0;
        memset(m, 0, 48);
        P32(m, 0) = n, P32(m, 4) = 0x5A424D50u;
        P16(m, 8) = (u16)bpr, P16(m, 10) = (u16)h, P8(m, 13) = CX_DEPTH(f), P16(m, 14) = CX_PAD(f, slot), P32(m, 16) = (u32)m + 48;
        return (u32)m + 8;
    }
    if (depth > 8 || !w || !h || w > 0xFFFF || h > 0xFFFF)     /* (what the BitMap's own numbers hold: 23.43) */
        return 0;
    u32 bpr = (w + 15) / 16 * 2;
    if (fl & 2)                         /* BMF_DISPLAYABLE: rows of AGA's fetch, as 3.1 has them (d29 16.49) */
        bpr = (bpr + 7) & ~7u;
    u32 ps = bpr * h, n = 48 + ps * depth;
    if (ps > 0x0FFFFFFF)
        return 0;
    u8 *m = (u8 *)gx_alloc(n, (fl & 1) ? MEMF_PUBLIC | MEMF_CLEAR : MEMF_PUBLIC);
    if (!m)
        return 0;
    P32(m, 0) = n;
    u8 *bm = m + 8;
    memset(bm, 0, 40);
    int il = ((fl & 4) || (fr && zbm_il(fr))) && depth > 1 && bpr * depth <= 0xFFFF;
    P16(bm, 0) = (u16)(il ? bpr * depth : bpr), P16(bm, 2) = (u16)h, P8(bm, 5) = (u8)depth;
    for (u32 i = 0; i < depth; i++)
        P32(bm, 8 + 4 * i) = (u32)(m + 48 + i * (il ? bpr : ps));
    P32(m, 4) = 0x5A424D50u;            /* "ZBMP": FreeBitMap's check */
    return (u32)bm;
}
void g_FreeBitMap(u8 *bm)
{
    if (!bm || P32(bm, -4) != 0x5A424D50u)
        return;
    P32(bm, -4) = 0;
    zx_FreeMem((u32)(bm - 8), P32(bm, -8));
}
/* GetBitMapAttr(bm a0, attr d1) (-960): BMA_HEIGHT 0, BMA_DEPTH 4, BMA_WIDTH 8, BMA_FLAGS 12 */
u32 g_GetBitMapAttr(const u8 *bm, u32 a)
{
    if (!bm)
        return 0;
    if (gx_cx && cx_mark(bm))           /* (neither BMF_STANDARD nor a chip's to show; the library's own flag) */
        return a == 0 ? P16(bm, ZO_BitMap_Rows) : a == 4 ? P8(bm, ZO_BitMap_Depth) :
               a == 8 ? (u32)P16(bm, ZO_BitMap_BytesPerRow) >> (cx_mark(bm) - 1) : a == 12 ? 0x82u : 0;
    u32 bpr = P16(bm, ZO_BitMap_BytesPerRow), d = P8(bm, ZO_BitMap_Depth), p = P32(bm, ZO_BitMap_Planes);
    int il = zbm_il(bm);
    return a == 0 ? P16(bm, ZO_BitMap_Rows) : a == 4 ? d : a == 8 ? (il ? bpr / d : bpr) * 8 :
           a == 12 ? 8u | (c_TypeOfMem(p) & MEMF_CHIP ? 2u : 0) | (il ? 4u : 0) : 0;    /* (standard, displayable, interleaved) */
}

/* ---- graphics' calls that need the runtime ---- */
/* OpenFont(textAttr a0) (-72): a font on graphics' list (topaz 8, and the ones diskfont.library loaded: 15.5) of that
 * name, the size asked or else the nearest it has (the autodoc's "best match"); 0 for a name not in memory */
u32 g_OpenFont(const u8 *ta)
{
    const char *n = ta ? (const char *)P32(ta, ZO_TextAttr_ta_Name) : 0;
    u32 want = ta ? P16(ta, ZO_TextAttr_ta_YSize) : 8;
    u8 *best = 0;
    u32 bd = 0xFFFF;
    struct zlist *fl = (struct zlist *)(G.gfx + ZO_GfxBase_TextFonts);
    for (struct znode *f = fl->head; f && f->succ; f = f->succ) {
        const char *fn = f->name;
        if (!n || !fn)
            continue;
        u32 i = 0;
        while (n[i] && fn[i] && (n[i] >= 'A' && n[i] <= 'Z' ? n[i] + 32 : n[i]) ==
                                 (fn[i] >= 'A' && fn[i] <= 'Z' ? fn[i] + 32 : fn[i]))
            i++;
        if (n[i] || fn[i])
            continue;
        u32 ys = P16(f, ZO_TextFont_tf_YSize), d = ys > want ? ys - want : want - ys;
        if (d < bd)
            bd = d, best = (u8 *)f;
    }
    if (!best && (!n || !strcmp(n, "topaz.font")))
        best = (u8 *)P32(G.gfx, ZO_GfxBase_DefaultFont);
    if (best)
        P16(best, ZO_TextFont_tf_Accessors)++;
    return (u32)best;
}
void g_AddFont(u8 *tf) { if (tf) c_AddTail((struct zlist *)(G.gfx + ZO_GfxBase_TextFonts), (struct znode *)tf); }
void g_RemFont(u8 *tf) { if (tf && tf != (u8 *)P32(G.gfx, ZO_GfxBase_DefaultFont)) c_Remove((struct znode *)tf); }
/* WaitTOF (-270), WaitBOVP (-402, 21.1): until the next vertical blank by the kernel's count (CON_VBLANK), the
 * windows' changes shown first; another task of the program runs meanwhile. Without a display: Delay(1) */
void g_WaitTOF(void)
{
    s32 c = sys_vblank(CONV_ASK);
    if (c < 0) {
        c_Delay(1);
        return;
    }
    u8 *t = (u8 *)P32(G.exec, ZO_ExecBase_ThisTask);
    P32(t, ZO_Task_tc_SigRecvd) &= ~SIGF_SINGLE;
    gx_vsleeper(t, ((u32)c + 1) & 0x7FFFFFFFu);
    gx_tof = 1;                         /* (Wait shows what was drawn, or leaves it for the next: 23.48) */
    c_Wait(SIGF_SINGLE);
    gx_tof = 0;
    gx_vsleeper(t, ~0u);                /* (woken by another SIGF_SINGLE: the vertical blank's wake not left behind) */
}

/* ---- the desktop's events into IDCMP (12.6, 13.3) ---- */
#define FG_CLOSE 1
#define FG_DEPTH 2
#define FG_DRAG 3
#define FG_SIZE 4
#define FG_ZOOM 5
#define FG_ICONIFY 6
/* which of the frame's gadgets is at x, y (the window's own coordinates) */
static int fg_at(struct gw *g, int x, int y)
{
    u8 *w = g->w;
    u32 fl = P32(w, WD_Flags);
    int bt = P8(w, WD_BorderTop), W = g->cw, H = g->ch;
    if ((fl & WFLG_SIZEGADGET) && x >= W - BF_SIZE_W && y >= H - BF_SIZE_H && x < W && y < H)
        return FG_SIZE;
    int gh = (fl & WFLG_BORDERLESS) && bt ? bt + 2 : bt;        /* (frame's) */
    if (y < 0 || y >= gh || gh <= 6 || x < 0 || x >= W)
        return 0;
    if ((fl & WFLG_CLOSEGADGET) && x < BF_CLOSE_W)
        return FG_CLOSE;
    int dx = fl & WFLG_DEPTHGADGET ? W - BF_WIDE_W : W;
    if (x >= dx)
        return FG_DEPTH;
    if ((fl & WFLG_HASZOOM) && x >= (dx -= BF_WIDE_W))
        return FG_ZOOM;
    if ((fl & WFLG_HASICONIFY) && x >= dx - BF_WIDE_W)
        return FG_ICONIFY;
    return (fl & WFLG_DRAGBAR) && y < bt ? FG_DRAG : 0;
}

static u8 said_frame;
static int frame_call(struct gw *g, int part)
{
    int r = gx_wreq(g, DPY_WIN_SET, WS_FRAME, (u32)part, 0);
    if (r < 0 && !said_frame++)
        gx_say("the desktop does not move or raise guest windows (an older display service)");
    return r;
}

/* the desktop's characters for the last keys (RawKeyConvert, MapRawKey: 14.5): its keymap, not the USA one */
static struct { u8 code; u16 qual; u8 n, ch[4]; } seen[16];
static u8 seen_at;
static void key_seen(const struct dpyev *e)
{
    if (e->code & 0x80)
        return;
    u8 n = 0, b[4];
    u32 c = e->ch[0];
    if (c >= 0xC2 && c <= 0xC3 && (e->ch[1] & 0xC0) == 0x80)    /* Latin-1 from UTF-8 */
        b[n++] = (u8)((c & 0x1F) << 6 | (e->ch[1] & 0x3F));
    else if (c && c < 0x80)
        b[n++] = (u8)c;
    if (!n)
        return;                         /* (a key without a character: the console's sequence, bkeys.c) */
    seen[seen_at].code = (u8)e->code, seen[seen_at].qual = (u16)(e->qual & 0x3F), seen[seen_at].n = n;
    memcpy(seen[seen_at].ch, b, n);
    seen_at = (u8)((seen_at + 1) % 16);
}
u32 gx_key_seen(u32 code, u32 qual, u8 *b)
{
    for (int k = 1; k <= 16; k++) {     /* the newest first (review: dead keys give one code two characters) */
        int i = (seen_at + 16 - k) % 16;
        if (seen[i].n && seen[i].code == code && seen[i].qual == (qual & 0x3F)) {
            memcpy(b, seen[i].ch, seen[i].n);
            return seen[i].n;
        }
    }
    return 0;
}

/* a window made the active one, or not (EV_FOCUS). One with a requester stays active while that has the focus: a loss
 * is believed when neither has it 0.2 seconds later */
#define FOC_WAIT 20
static u32 foc_at;
static u8 foc_wait;
static void focus(struct gw *g, int on)
{
    u8 *w = g->w;
    if (on) {
        P32(w, WD_Flags) |= WFLG_WINDOWACTIVE;
        P32(G.intui, IB_ActiveWindow) = (u32)w;
    } else {
        P32(w, WD_Flags) &= ~WFLG_WINDOWACTIVE;
        if (P32(G.intui, IB_ActiveWindow) == (u32)w)
            no_active();
    }
    frame(g);
    post(g, on ? IDCMP_ACTIVEWINDOW : IDCMP_INACTIVEWINDOW, 0, 0, 0, 0, 0, 0);
}
static void focus_late(u32 now)
{
    if (!foc_wait || (s32)(now - foc_at) < 0)
        return;
    foc_wait = 0;
    for (int i = 0; i < NWIN; i++) {
        struct gw *g = &wins[i];
        int on = g->foc;
        if (!g->w || g->parent || !(P32(g->w, WD_Flags) & WFLG_WINDOWACTIVE))
            continue;
        for (int k = 0; k < NWIN; k++)
            on |= wins[k].w && wins[k].parent == g && wins[k].foc;
        if (!on)
            focus(g, 0);
    }
}

#define BACKFILL_NO 0x40
void g_BltBitMapRastPort(const u8 *s, s16 sx, s16 sy, u8 *rp, s16 dx, s16 dy, s16 w, s16 h, u8 mt);
/* the Requester r shown over p's window -> its window here, 0 when there is no room for one */
struct gw *gx_req_open(u8 *r, struct gw *p)
{
    int x = S16(r, RQ_LeftEdge), y = S16(r, RQ_TopEdge), W = S16(r, RQ_Width), H = S16(r, RQ_Height);
    if (P16(r, RQ_Flags) & POINTREL)    /* its middle at the pointer, plus RelLeft and RelTop */
        x = S16(p->w, WD_MouseX) + S16(r, RQ_RelLeft) - W / 2, y = S16(p->w, WD_MouseY) + S16(r, RQ_RelTop) - H / 2;
    if (P16(r, RQ_Flags) & POINTREL) {  /* ... and inside the window */
        x = x + W > p->cw ? p->cw - W : x, y = y + H > p->ch ? p->ch - H : y;
        x = x < 0 ? 0 : x, y = y < 0 ? 0 : y;
    }
    gx_req_scr = p->scr, part_of = p, part_req = r;
    u8 *w = (u8 *)gx_open_internal(S16(p->w, WD_LeftEdge) + x, S16(p->w, WD_TopEdge) + y, W, H, 0, 0,
                                   WFLG_BORDERLESS | WFLG_ACTIVATE | WFLG_RMBTRAP | (P32(p->w, WD_Flags) & WFLG_REPORTMOUSE), 0);
    gx_req_scr = 0, part_of = 0, part_req = 0;
    struct gw *c = gx_gw_of(w);
    if (!c)
        return 0;
    c->rx = (s16)x, c->ry = (s16)y;
    for (u32 *l = (u32 *)(P32(w, WD_WScreen) + SC_FirstWindow); *l; l = (u32 *)(*l + WD_NextWindow))
        if (*l == (u32)w) {             /* (not a window the program should meet on the screen's list) */
            *l = P32(w, WD_NextWindow);
            break;
        }
    P32(r, RQ_ReqLayer) = (u32)c->layer;
    if (!c->scr)
        gx_wreq(c, DPY_WIN_SET, WS_OVER, (u32)p->id, 0);
    u8 *rp = gx_rp(c);
    const u8 *im = (const u8 *)P32(r, P16(r, RQ_Flags) & USEREQIMAGE ? RQ_ReqImage : RQ_ImageBMap);
    P32(rp, RP_Layer) = (u32)c->layer;
    if (P16(r, RQ_Flags) & PREDRAWN) {
        if ((im = (const u8 *)P32(r, RQ_ImageBMap)))
            g_BltBitMapRastPort(im, 0, 0, rp, 0, 0, (s16)c->cw, (s16)c->ch, 0xC0);
    } else {
        if (!(P16(r, RQ_Flags) & BACKFILL_NO))
            c_SetAPen(rp, P8(r, RQ_BackFill)), c_RectFill(rp, 0, 0, c->cw - 1, c->ch - 1);
        if (P16(r, RQ_Flags) & USEREQIMAGE && im)
            gx_image(rp, im, 0, 0);
        if (P32(r, RQ_ReqBorder))
            c_DrawBorder(rp, (const u8 *)P32(r, RQ_ReqBorder), 0, 0);
        if (P32(r, RQ_ReqText))
            gx_itext(rp, (const u8 *)P32(r, RQ_ReqText), 0, 0);
    }
    P32(w, WD_FirstGadget) = P32(r, RQ_ReqGadget);
    gx_cg_layout(c, 1);
    if (!(P16(r, RQ_Flags) & PREDRAWN))
        gx_gads_draw(c, (u8 *)P32(w, WD_FirstGadget), -1);
    gx_dirty(c, 0, 0, c->cw, c->ch);
    return c;
}
void gx_req_close(struct gw *c)
{
    u8 *r = c->req;
    gx_gad_end(c);
    P32(c->w, WD_FirstGadget) = 0;      /* (the program's own) */
    if (c->foc)                         /* the desktop gives the focus to its window now, or to another program's */
        foc_wait = 1, foc_at = gx_now() + FOC_WAIT;
    P16(r, RQ_Flags) &= (u16)~REQACTIVE;
    P32(r, RQ_ReqLayer) = 0;
    g_CloseWindow(c->w);
    c->parent = 0;
}

struct gw *gx_modal;                    /* a requester's window: the others get no input meanwhile (greq.c) */
static void event(const struct dpyev *raw)
{
    struct dpyev ev = *raw, *e = &ev;
    if (dbg < 0) {                      /* (ZINE_GDEBUG=quiet: the guest's own lines, not every event and message) */
        const char *d = getenv("ZINE_GDEBUG");
        dbg = d && *d != 'q';
    }
    if (dbg)
        dprintf(2, "zine: event %d win %d code %x qual %x arg %d at %d,%d\n", e->type, e->win, e->code, e->qual, e->arg,
                e->x, e->y);
    if (e->type == EV_KEY || e->type == EV_BUTTON || e->type == EV_MENU || e->type == EV_CLOSE)
        gx_used = 1;
    if (e->type == EV_BUTTON && (e->code & 0x7F) == 1)
        gx_button(e->code & 0x80);
    struct gw *g = 0;
    for (int i = 0; i < NWIN && !g; i++)
        if (wins[i].w && wins[i].id == e->win)
            g = &wins[i];
    if (!g) {                           /* a custom screen's (win 0) or its fallback window's: its library (20.4) */
        if (gx_zs)
            gx_zs->event(e);
        return;
    }
    if (!gx_input(e))                   /* (a handler of the program's kept it, 22.10) */
        return;
    u8 *w = g->w;
    int input = e->type == EV_KEY || e->type == EV_BUTTON || e->type == EV_MOTION || e->type == EV_MENU ||
                e->type == EV_CLOSE;
    if (input && gx_modal && g != gx_modal)
        return;                         /* a requester is open: its window alone answers */
    if (input && P32(w, WD_FirstRequest) && !(e->type == EV_BUTTON && (g->swallow || g->agad))) {   /* (22) */
        int f = e->type == EV_BUTTON && e->code == 1 ? fg_at(g, e->x, e->y) : 0;
        struct gw *c = e->type == EV_KEY ? gx_req_find(g, (u8 *)P32(w, WD_FirstRequest)) : 0;
        if (c)                          /* the keys are the requester's (23.28) */
            g = c, w = c->w;
        else if (f != FG_DRAG && f != FG_SIZE && f != FG_DEPTH)
            return;                     /* the program's own requester: the window hears only its frame */
    }
    if (input && g->parent) {
        if ((u32)g->req != P32(g->parent->w, WD_FirstRequest) && !(e->type == EV_BUTTON && (g->swallow || g->agad)))
            return;                     /* (another requester lies on this one) */
        if (e->type == EV_BUTTON || e->type == EV_MOTION)
            S16(g->parent->w, WD_MouseX) = (s16)(e->x + g->rx), S16(g->parent->w, WD_MouseY) = (s16)(e->y + g->ry);
    }
    switch (e->type) {
    case EV_KEY: {
        u32 code = e->code, ch = e->ch[0];
        key_seen(e);
        if (ch >= 0xC2 && ch <= 0xC3 && (e->ch[1] & 0xC0) == 0x80)   /* a Latin-1 character in UTF-8 */
            ch = (ch & 0x1F) << 6 | (e->ch[1] & 0x3F);
        else if (ch >= 0x80)
            ch = 0;
        if (gx_gad_key(g, code, ch, e->qual))
            break;
        if (!(code & 0x80) && ch && (e->qual & GQ_RAMIGA) && gx_menu_key(g, ch, e->qual))
            break;
        if (!(code & 0x80) && ch && (P32(g->parent ? g->parent->w : w, WD_IDCMPFlags) & IDCMP_VANILLAKEY))
            post(g, IDCMP_VANILLAKEY, ch, e->qual, 0, e->x, e->y, 0);
        else
            post(g, IDCMP_RAWKEY, code, e->qual, (u32)&zero_keys, e->x, e->y, 0);
        break;
    }
    case EV_BUTTON: {
        int up = e->code & 0x80, b = e->code & 0x7F;
        S16(w, WD_MouseX) = e->x, S16(w, WD_MouseY) = e->y;
        S16(w, WD_GZZMouseX) = (s16)(e->x - P8(w, WD_BorderLeft)), S16(w, WD_GZZMouseY) = (s16)(e->y - P8(w, WD_BorderTop));
        if (b == 1 && !up && g->agad && gx_cust_press(g, e->x, e->y, e->qual)) {
            g->swallow = 1;             /* (an active BOOPSI gadget took the press: 17.7) */
            break;
        }
        if (b == 1 && !up && !g->agad) {
            int f = fg_at(g, e->x, e->y);
            if (f == FG_DRAG || f == FG_SIZE) {
                gx_gad_end(g);
                int r = frame_call(g, f == FG_DRAG ? FP_TITLE : FP_SIZE);
                if (r >= 0) {           /* the drag has the button now: its release never comes here, or (1: let go */
                    g->swallow = (u8)r; /* before this was read) is on its way and not the program's */
                    break;
                }
            } else if (f == FG_DEPTH) {     /* at the press (the desktop acts while the button is held) */
                if (frame_call(g, FP_DEPTH) >= 0)
                    post(g, IDCMP_CHANGEWINDOW, 0, e->qual, 0, e->x, e->y, 0);
                g->swallow = 1;         /* its release is not the program's */
                break;
            } else if (f) {
                g->press = (u8)f;
                break;
            }
        }
        if (b == 1 && up && g->press) {
            int f = g->press;
            g->press = 0;
            if (fg_at(g, e->x, e->y) != f)
                break;
            if (f == FG_CLOSE || f == FG_ICONIFY)   /* (code 1: put away, not closed; the program does it) */
                post(g, IDCMP_CLOSEWINDOW, f == FG_ICONIFY, e->qual, 0, e->x, e->y, 0);
            else if (f == FG_ZOOM)
                g_ZipWindow(w);         /* (its CHANGEWINDOW, NEWSIZE follow from the desktop's answer) */
            break;
        }
        if (b == 1 && up && g->swallow) {   /* the release of a press a gadget or the frame took */
            g->swallow = 0;
            gx_gad_button(g, 0, e->x, e->y, e->qual);
            break;
        }
        if (b == 1 && gx_gad_button(g, !up, e->x, e->y, e->qual)) {
            if (!up)
                g->swallow = 1;
            break;
        }
        if (b == 1)
            post(g, IDCMP_MOUSEBUTTONS, up ? 0xE8 : 0x68, e->qual, 0, e->x, e->y, 0);
        else if (b == 2 && (P32(w, WD_Flags) & WFLG_RMBTRAP))   /* the right button is the program's */
            post(g, IDCMP_MOUSEBUTTONS, up ? 0xE9 : 0x69, e->qual, 0, e->x, e->y, 0);
        break;
    }
    case EV_MOTION:
        S16(w, WD_MouseX) = e->x, S16(w, WD_MouseY) = e->y;
        S16(w, WD_GZZMouseX) = (s16)(e->x - P8(w, WD_BorderLeft)), S16(w, WD_GZZMouseY) = (s16)(e->y - P8(w, WD_BorderTop));
        if (g->agad)
            gx_gad_motion(g, e->x, e->y, e->qual);
        else if (P32(w, WD_Flags) & WFLG_REPORTMOUSE)
            post(g, IDCMP_MOUSEMOVE, 0, e->qual, 0, e->x, e->y, 0);
        break;
    case EV_MENU:
        gx_menu_pick(g, e->code, e->arg, e->qual);
        break;
    case EV_RESIZE: {
        resized = g;
        int bigger = e->w > g->cw || e->h > g->ch;
        if (e->w != g->cw || e->h != g->ch) {
            if (canvas(g, e->w, e->h) < 0) {
                gx_say("no memory for the window's new size");
                break;
            }
            gx_cg_layout(g, 0);         /* relative BOOPSI gadgets placed again (16.4) */
            frame(g);
            gx_gads_draw(g, (u8 *)P32(w, WD_FirstGadget), -1);
        }
        if (bigger && P32(w, WD_WLayer) && !(P32(w, WD_Flags) & 0x20000))      /* not NOCAREREFRESH */
            P16(P32(w, WD_WLayer), 30) |= 0x80;
        post(g, IDCMP_NEWSIZE, 0, 0, 0, 0, 0, 0);
        post(g, IDCMP_CHANGEWINDOW, 0, 0, 0, 0, 0, 0);
        if (bigger)
            post(g, IDCMP_REFRESHWINDOW, 0, 0, 0, 0, 0, 0);
        break;
    }
    case EV_MOVED:
        S16(w, WD_LeftEdge) = e->x, S16(w, WD_TopEdge) = e->y;
        if (g->placed || g->scr)              /* (not for the place the desktop first gives it: AmigaOS says nothing then) */
            post(g, IDCMP_CHANGEWINDOW, 0, 0, 0, 0, 0, 0);
        for (int i = 0; i < NWIN; i++)  /* its requesters follow (23.28) */
            if (wins[i].w && wins[i].parent == g)
                gx_wreq(&wins[i], DPY_WIN_SET, WS_PLACE, (u32)(u16)(s16)(e->x + wins[i].rx) << 16 | (u16)(s16)(e->y + wins[i].ry), 0);
        break;
    case EV_EXPOSE:
        g->placed = 1;
        dirty(g, e->x, e->y, e->x + e->w, e->y + e->h);
        break;
    case EV_FOCUS:
        g->foc = e->arg != 0;
        if (!e->arg)
            gx_gad_end(g), g->press = 0;
        if (g->parent || gx_req_find(g, 0)) {
            struct gw *p = g->parent ? g->parent : g;
            if (!e->arg)
                foc_wait = 1, foc_at = gx_now() + FOC_WAIT;
            else if (!(P32(p->w, WD_Flags) & WFLG_WINDOWACTIVE))
                focus(p, 1);
        } else if (!e->arg || !foc_wait || !(P32(w, WD_Flags) & WFLG_WINDOWACTIVE))   /* (never lost it: a requester closed) */
            focus(g, e->arg != 0);
        break;
    case EV_CLOSE:
        post(g, IDCMP_CLOSEWINDOW, 0, 0, 0, 0, 0, 0);
        break;
    default:
        break;
    }
    if (g->w && g->parent && g->reqend)
        g_EndRequest(g->req, g->parent->w);
}

/* the custom screens' library hands the runtime its windows' events (20.4), as displayd would */
void gx_event(const struct dpyev *e) { event(e); }
/* the desktop for the library: its size, its depth and colours (up to 16), or -1 without one */
int gx_desk(u16 *wh, u16 *pal)
{
    if (display() < 0)
        return -1;
    wh[0] = dpy_w, wh[1] = dpy_h;
    memset(pal, 0, 16 * sizeof *pal);
    dpy_palette(pal, 1 << gx_depth);    /* (its own canvas is in the desktop's pens) */
    return gx_depth;
}

/* INTUITICKS (13.3): ten a second to the active window that asks, never two unreplied; held gadgets repeat */
static u32 last_tick;
s32 gx_intui_soon(u32 now)
{
    s32 soon = foc_wait ? (s32)(foc_at - now) < 0 ? 0 : (s32)(foc_at - now) : -1;
    for (int i = 0; i < NWIN; i++) {
        struct gw *g = &wins[i];
        if (!g->w)
            continue;
        if ((P32(g->w, WD_Flags) & WFLG_WINDOWACTIVE) && (P32(g->w, WD_IDCMPFlags) & IDCMP_INTUITICKS) && !g->ticked) {
            s32 t = (s32)(last_tick + 10 - now);
            if (t < 0) t = 0;
            if (soon < 0 || t < soon) soon = t;
        }
        if (g->agad && g->arep) {
            s32 t = (s32)(g->arep - now);
            if (t < 0) t = 0;
            if (soon < 0 || t < soon) soon = t;
        }
    }
    return soon;
}

void gx_pump(void)
{
    static u32 last = ~0u;              /* what comes in is dated in ticks: a program that polls, or tasks that send each */
    u32 now = gx_tick, vc;              /* other messages, look once in a tick (23.38); but a frame's messages at once */
    if (now == ~0u)
        now = gx_now();
    if (now != last || (gx_zs && gx_zs->vnext(&vc)))
        last = now, gx_pump_now();
}
void gx_pump_now(void)
{
    /* pumping: a gadget's method (a BOOPSI class's, a program's) that waits or polls runs
                                         * inside event(): the desktop's next events wait until it returns (16.12) */
    gx_net_look();                      /* (25) */
    gx_timer_soon(gx_now());            /* due timer requests replied (a polling program too: 13.9) */
    u32 vc;
    if (gx_zs && gx_zs->vnext(&vc)) {   /* a screen buffer's messages whose frame came (21.1) */
        s32 now = sys_vblank(CONV_ASK);
        if (now >= 0)
            gx_zs->vdue((u32)now);
    }
    if (P32(G.gfx, ZO_GfxBase_LOFlist)) /* a Copper list of the program's own put there: shown by no window (28) */
        gx_need("its own display: GfxBase's LOFlist", P32(G.gfx, ZO_GfxBase_LOFlist));
    if (!dpy_ok || pumping)
        return;
    pumping = 1;
    struct dpyev e;
    looks++;
    while (dpy_next(&e, 0) == 1)
        event(&e);
    if (dpy_lost())                     /* events dropped: every window shown again */
        mark_all();
    u32 now = gx_now();
    focus_late(now);
    if ((s32)(now - last_tick) >= 10) {
        last_tick = now;
        for (int i = 0; i < NWIN; i++) {
            struct gw *g = &wins[i];
            if (g->w && (P32(g->w, WD_Flags) & WFLG_WINDOWACTIVE) && !g->ticked &&
                (P32(g->w, WD_IDCMPFlags) & IDCMP_INTUITICKS))
                gx_post(g, IDCMP_INTUITICKS, 0, 0, 0);
        }
    }
    for (int i = 0; i < NWIN; i++)
        if (wins[i].w && wins[i].agad && wins[i].arep && (s32)(now - wins[i].arep) >= 0)
            gx_gad_tick(&wins[i]);
    if ((s32)(now - gx_shown) >= (s32)gx_rest)   /* a program that polls is shown at most every 2 ticks (12.5) */
        gx_flush_all();
    pumping = 0;
}

/* a window of the runtime's own (greq.c's requesters): centred where asked, the inside iw x ih, on gx_req_scr (the
 * parent window's custom screen, 20.5) or the public screen */
u8 *gx_req_scr;
u32 gx_open_internal(int x, int y, int iw, int ih, const char *title, u32 idcmp, u32 flags, u8 *gads)
{
    u32 tags[] = { TAG(1), (u32)x, TAG(2), (u32)y, TAG(0x13), (u32)iw, TAG(0x14), (u32)ih, TAG(0xB), (u32)title,
                   TAG(7), idcmp, TAG(8), flags, TAG(9), (u32)gads, TAG(0xD), (u32)gx_req_scr, TAG_DONE };
    if (!gx_req_scr)
        tags[16] = TAG_DONE;            /* (the public screen) */
    return g_OpenWindowTagList(0, tags);
}
