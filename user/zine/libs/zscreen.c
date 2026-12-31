/* SPDX-License-Identifier: GPL-2.0-only */
/* zscreen.library, the guest runtime's custom screens, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 20): an
 * AmigaOS program's own screen becomes a D55 screen of its own (DPY_SCREEN: its mode, palette and planes in the guest's
 * chip RAM, the desktop's pointer with DPYSF_POINTER), or, where displayd cannot show one (a graphics card, a mode the
 * chips lack, ZINE_SCREEN=window), a desktop window showing it in the desktop's colours. The library is a small window
 * server for those screens: the runtime sends it the requests it sends displayd for a desktop window, and gets the
 * same events back (zscreen.h); every window keeps its canvas and is copied into the screen's planes, clipped by the
 * windows in front of it; the screen's title bar, its depth gadget, the windows' drags, sizes and depth, and the
 * menus on the bar are drawn here. Written from the RKRM (Libraries: "Intuition Screens", "Intuition Windows",
 * "Intuition Menus", "Graphics Library and the display database") and the autodocs, with the NDK 3.2's names and
 * numbers; never from AmigaOS code. */
#include "zlib.h"
#include "../../usys.h"
#include "../../../display/proto.h"
#include "../../../display/penmap.h"
#include "../zscreen.h"
#include "../zcx.h"
#include "../zgels.h"
#include "../defcol.h"

int zerrno;                             /* (usys.h's system calls set it) */

static const struct zs_rt *rt;

/* ---- the Amiga structures' offsets (the NDK's intuition/screens.h, graphics/view.h, rastport.h) ---- */
#define SC_NextScreen 0
#define SC_FirstWindow 4
#define SC_MouseY 16
#define SC_MouseX 18
#define SC_Width 12
#define SC_Height 14
#define SC_Flags 20
#define SC_Title 22
#define SC_DefaultTitle 26
#define SC_BarHeight 30
#define SC_Font 40
#define SC_ViewPort 44
#define SC_RastPort 84
#define SC_BitMap 184
#define SC_DetailPen 330
#define SC_BlockPen 331
#define SC_SIZEOF 346
#define VP_ColorMap 4
#define VP_DWidth 24
#define VP_DHeight 26
#define VP_Modes 32
#define VP_RasInfo 36
#define CM_SIZEOF 52
#define RP_BitMap 4
#define RP_Font 52
#define RP_SIZEOF 100
#define BM_BytesPerRow 0
#define BM_Rows 2
#define BM_Depth 5
#define BM_Planes 8
#define BM_SIZEOF 40
#define DRI_SIZEOF 50
#define WD_Flags 24
#define WD_ScreenTitle 104
#define GB_DefaultFont 154              /* GfxBase->DefaultFont */
#define GB_default_monitor 398          /* GfxBase->default_monitor */
#define IB_ActiveScreen 56
#define IB_FirstScreen 60
#define TAG_USER 0x80000000u
#define SA(n) (TAG_USER + 32 + (n))
#define SHOWTITLE 0x0010
#define SCREENBEHIND 0x0080
#define SCREENQUIET 0x0100
#define CUSTOMBITMAP 0x0040
#define PUBLICSCREEN 0x0002
#define CUSTOMSCREEN 0x000F
#define INVALID_ID 0xFFFFFFFFu
#define HIRES_KEY 0x8000u
#define SUPER_KEY 0x8020u
#define LACE_BIT 0x0004u
#define HAM_KEY 0x0800u
#define EHB_KEY 0x0080u
#define PAL_MONITOR 0x00021000u
#define NTSC_MONITOR 0x00011000u
#define MONITOR_MASK 0xFFFF1000u
#define WFLG_ACTIVATE 0x1000u
#define WFLG_CLOSEGADGET 0x0008u

/* graphics' calls, through the guest's GfxBase (the runtime's drawing code) */
static u32 G(s32 lvo, u32 *r) { return zl_call(rt->gfx, lvo, r); }
static void InitRastPort(u8 *rp) { u32 r[14] = { [A(1)] = (u32)rp }; G(-198, r); }
static void SetAPen(u8 *rp, u32 p) { u32 r[14] = { [A(1)] = (u32)rp, [D(0)] = p }; G(-342, r); }
static void SetFont(u8 *rp, u8 *f) { u32 r[14] = { [A(1)] = (u32)rp, [A(0)] = (u32)f }; G(-66, r); }
static void SetDrMd(u8 *rp, u32 m) { u32 r[14] = { [A(1)] = (u32)rp, [D(0)] = m }; G(-354, r); }
static void RectFill(u8 *rp, int x0, int y0, int x1, int y1)
{
    if (x1 < x0 || y1 < y0)
        return;
    u32 r[14] = { [A(1)] = (u32)rp, [D(0)] = (u32)x0, [D(1)] = (u32)y0, [D(2)] = (u32)x1, [D(3)] = (u32)y1 };
    G(-306, r);
}
static void Move(u8 *rp, int x, int y) { u32 r[14] = { [A(1)] = (u32)rp, [D(0)] = (u32)x, [D(1)] = (u32)y }; G(-240, r); }
static void Draw(u8 *rp, int x, int y) { u32 r[14] = { [A(1)] = (u32)rp, [D(0)] = (u32)x, [D(1)] = (u32)y }; G(-246, r); }
static void Text(u8 *rp, const u8 *s, int n)
{
    u32 r[14] = { [A(1)] = (u32)rp, [A(0)] = (u32)s, [D(0)] = (u32)n };
    if (n > 0)
        G(-60, r);
}
static void say(const char *s) { rt->say(s); }
static char *num(char *d, u32 v)        /* v in decimal at d; the end */
{
    char t[12];
    int n = 0;
    do t[n++] = (char)('0' + v % 10); while ((v /= 10) && n < 11);
    while (n)
        *d++ = t[--n];
    *d = 0;
    return d;
}
static char *str(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static int streq(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static void zero(void *p, u32 n) { u8 *q = p; while (n--) *q++ = 0; }

/* ---- the records ---- */
#define NSCR 4                          /* custom screens a guest */
#define NZW 16                          /* windows on them, all screens */
#define BAR 10                          /* BarHeight with topaz 8: the bar is barh + 1 lines (the font's height + 2, 21.5) */
#define MAXPUB 139                      /* MAXPUBSCREENNAME */
struct zw {                             /* a window on a custom screen, or a screen's bar (its own) */
    struct zs *s;
    int id;
    s16 x, y;
    u16 w, h;
    u8 used, backdrop, rmb, isbar;
    struct zs_canvas c;
    u8 *menu;                           /* the menus' text (DPY_MENU's bytes, a copy), mlen bytes */
    u32 mlen;
    u16 minw, minh, maxw, maxh;
    s16 hx0, hy0, hx1, hy1;             /* its changes held while a drag or a menu is on the screen (window's own) */
    u8 held;
    u8 known;                           /* (22.13) the runtime has its id: ZSR_DIRECT */
    u8 thru;                            /* (29.20) the program draws on the screen's buffers through its RastPort */
    u8 pend;                            /* activated at its first request, or (ZSR_DIRECT 2) when it is open */
    struct dpyptr *ptr;                 /* (21.3) its own pointer (WS_POINTER from the runtime, a copy), 0 none */
    u32 turn;                           /* (25.1) the count when it became the active one last, 0 never */
};
struct zcop { u16 y, x, reg, pad; u32 rgb; };    /* from line y, pixel x: colour reg */
struct zs {
    u8 used, mode;                      /* mode 1: a D55 screen; 2: the fallback window */
    u8 *sc, *dri, *mem;                 /* the Screen, its DrawInfo; mem the one block holding them (memsize) */
    u32 memsize;
    u16 *pens;                          /* the DrawInfo's pens (13 and ~0) */
    u8 *barrp, *scrrp;                  /* RastPorts of the library's own: the bar's canvas, the screen's planes */
    u32 pal[256];                       /* 0x00RRGGBB */
    u16 *ctab;                          /* the ColorMap's 12-bit table (programs may read it) */
    int ncol;
    u16 cx, bits, px;                   /* (D137) a graphics card's screen: its BitMap's mark, else 0; the BitMap's Depth; bits a
                                         * pixel in a plane's row (1, or 8 to 32) */
    u16 w, h, depth, bpr, showw, showh; /* the BitMap (depth: its planes, one when cx); what displayd shows (320/640 x up to the display's lines) */
    u32 pstride, planes, base, rsize, psize;     /* the planes; their chip region (D55) */
    u32 modeid;
    u8 hires, lace, ham, ehb, quiet, showtitle, ispub, priv;
    int locks;                          /* LockPubScreen's visitors not yet unlocked */
    char pubname[MAXPUB + 1];
    struct zw *L[NZW];                  /* its windows from the back, backdrop windows first */
    struct zw *direct;                  /* (22.13) the one that draws on the screen's planes themselves, or 0 */
    u8 over, bare;                      /* (23.19) others lie over it; the planes hold it whole now, without those */
    int nl;
    struct zw bar;
    struct zw *active;
    struct zw *pressw;                  /* the window the left button went down in */
    s16 mx, my;                         /* the pointer (the screen's pixels) */
    int fwin;                           /* the fallback's desktop window */
    s16 dx0, dy0, dx1, dy1;             /* the fallback: the screen's changed rectangle, isdirty */
    u8 isdirty, recol;                  /* recol: colours changed since the last picture */
    u8 map[256];                        /* the fallback: each colour's nearest desktop colour */
    u8 *band;                           /* the fallback: the window's canvas in the desktop's pens */
    u32 *argb;                          /* (22.8) deep: 256 colours, then the shown part as 32-bit pixels, vw x vh */
    u8 wantfull;                        /* (22.8) the whole display as soon as its window has the keys */
    u8 deep, super, foc;                /* ... on a deep screen; super-hires; the program told it is in front */
    u8 il;                              /* SA_Interleaved: a line is a row of every plane, bpr all of them (as AmigaOS) */
    u8 multi, twice;                    /* a multiscan monitor's mode (VGA, EURO72, SUPER72: super-hires is its width in
                                         * square pixels); its laced form (twice the lines, bit 0 of the key) */
    u16 vw, vh, nw, nh;                 /* the part of the BitMap shown; its size on an Amiga monitor */
    s16 gx, gy;
    u16 gw, gh;                         /* where the picture is in the window (or the overlay), its size there */
    int ovl;
    u16 fw, fh;                         /* the overlay while over the whole display, its size */
    u32 pp[8];                          /* the planes where they are (a program's own BitMap's anywhere) */
    u16 dw, dh, ddepth;                 /* the fallback window's size, the desktop's depth */
    s16 ry, rx;                         /* the RasInfo's RyOffset and RxOffset shown */
    u16 xoff;                           /* (21.5) bytes from a slot's line start to the BitMap's: a narrower screen's
                                         * margin, or a wider one's fetch unit (hscroll) */
    u8 hscroll;                         /* (21.5) wider than shown: DPYSF_SCROLL, RxOffset by the planes' offset and
                                         * BPLCON1 */
    u8 barh;                            /* (21.5) BarHeight: the screen font's height + 2 (10 with topaz 8) */
    u8 *font;                           /* (21.5) SA_Font's TextFont (OpenFont), 0 topaz 8 */
    u32 p0, slotsz;                     /* (21.1) the buffers' slots: slot k's planes at p0 + k * slotsz (slot 0 the
                                         * screen's own BitMap); a D55 screen's slots are its one chip region */
    u8 nslot, cur, slotref[4];          /* the slots allocated, the one installed, each slot's buffers (slot 0 the
                                         * screen's own: never given out) */
    u32 rasbm, rasof[2], blank;         /* the RasInfo's BitMap shown (23.27); a program's own: whose copies ras[] are, an empty plane */
    u8 ras[2][BM_SIZEOF], apart;        /* ... it is shown: the screen's windows are in the other one, not seen */
    u8 *curbm, *scrbm;                  /* the BitMap installed (Screen->RastPort's), the library's RastPort's own */
    u32 zmem;                           /* the fallback: a freed buffer's planes still shown (freed at the next change) */
    u32 *rows;                          /* (23.19) the fallback: each shown line's sum at the last look, or 0 */
    u32 looked, drew;                   /* ... when that was; when the program last drew through the system */
    u16 every;                          /* ... ticks between two looks */
    u8 own;                             /* ... 255: the program writes the planes itself; else looks that found nothing, to 8 */
    struct zcop *cop;                   /* (23.23) the ViewPort's user Copper list: its colours down the screen, or 0 */
    u32 ncop, ucsum;                    /* ... how many, the list's sum when it was read */
    u16 copmax;                         /* ... what the D55 screen was opened with */
    u8 penref[256];                     /* (21.5) ObtainPen's pens: how many hold each (255: exclusive) */
};
static struct zs *scrs[NSCR];          /* each allocated while it is open (none in the library's file) */
static struct zw wins[NZW];
static struct zs *d55;                  /* the screen open with displayd (one a client, D55) */
static int infront;                     /* ... and in front */
static int nopointer;                   /* displayd refused DPYSF_POINTER (an older one): said once */
static u32 conminfo;                    /* CON_MODE's CONM_INFO: AGA, PAL */

typedef struct { s16 x0, y0, x1, y1; } R;   /* a rectangle, its ends exclusive */
static R rect(int x0, int y0, int x1, int y1) { R r = { (s16)x0, (s16)y0, (s16)x1, (s16)y1 }; return r; }
static int empty(R r) { return r.x1 <= r.x0 || r.y1 <= r.y0; }
static R isect(R a, R b)
{
    R r = { a.x0 > b.x0 ? a.x0 : b.x0, a.y0 > b.y0 ? a.y0 : b.y0, a.x1 < b.x1 ? a.x1 : b.x1, a.y1 < b.y1 ? a.y1 : b.y1 };
    return r;
}
static R unite(R a, R b)
{
    if (empty(a)) return b;
    if (empty(b)) return a;
    R r = { a.x0 < b.x0 ? a.x0 : b.x0, a.y0 < b.y0 ? a.y0 : b.y0, a.x1 > b.x1 ? a.x1 : b.x1, a.y1 > b.y1 ? a.y1 : b.y1 };
    return r;
}
static R wrect(const struct zw *w) { return rect(w->x, w->y, w->x + w->w, w->y + w->h); }
static R srect(const struct zs *s) { return rect(0, 0, s->w, s->h); }
static int inside(R r, int x, int y) { return x >= r.x0 && x < r.x1 && y >= r.y0 && y < r.y1; }

static struct zs *of_screen(const u8 *sc)
{
    for (int i = 0; i < NSCR; i++)
        if (sc && scrs[i] && scrs[i]->sc == sc)
            return scrs[i];
    return 0;
}
static struct zs *of_vpcm(const u8 *p)  /* a screen by its ViewPort or ColorMap */
{
    for (int i = 0; i < NSCR; i++)
        if (p && scrs[i] && (p == scrs[i]->sc + SC_ViewPort || p == (u8 *)P32(scrs[i]->sc, SC_ViewPort + VP_ColorMap)))
            return scrs[i];
    return 0;
}
static struct zw *of_win(int id)
{
    int i = id - ZS_WIN;
    return i >= 0 && i < NZW && wins[i].used ? &wins[i] : 0;
}

/* ---- planes: the shifted copy, the fill, the complement (plane after plane, rows of whole words) ---- */
static u16 get16(const u16 *p, int n, int sb)  /* 16 bits from bit sb of a row of n words (outside: 0) */
{
    if (sb < 0)
        return sb <= -16 ? 0 : (u16)(get16(p, n, 0) >> -sb);
    int i = sb >> 4, sh = sb & 15;
    u32 hi = i < n ? p[i] : 0;
    if (!sh)
        return (u16)hi;
    u32 lo = i + 1 < n ? p[i + 1] : 0;
    return (u16)((hi << 16 | lo) >> (16 - sh));
}
static void rowcopy(u16 *d, int dx, const u16 *sp, int sw, int sx, int n)  /* n bits from sp's bit sx to d's bit dx */
{
    int j0 = dx >> 4, j1 = (dx + n - 1) >> 4;
    int aligned = !((sx - dx) & 15);
    for (int j = j0; j <= j1; j++) {
        int b0 = j * 16, sb = sx + b0 - dx;
        u16 m = 0xFFFF;
        if (b0 < dx)
            m &= (u16)(0xFFFF >> (dx - b0));
        if (b0 + 16 > dx + n)
            m &= (u16)(0xFFFF << (b0 + 16 - dx - n));
        if (aligned && m == 0xFFFF && sb >= 0 && (sb >> 4) < sw) {
            d[j] = sp[sb >> 4];
            continue;
        }
        u16 v = get16(sp, sw, sb);
        d[j] = (u16)((d[j] & ~m) | (v & m));
    }
}
static void rowset(u16 *d, int dx, int n, int on, int xor)  /* n bits at dx set, cleared or complemented */
{
    int j0 = dx >> 4, j1 = (dx + n - 1) >> 4;
    for (int j = j0; j <= j1; j++) {
        int b0 = j * 16;
        u16 m = 0xFFFF;
        if (b0 < dx)
            m &= (u16)(0xFFFF >> (dx - b0));
        if (b0 + 16 > dx + n)
            m &= (u16)(0xFFFF << (b0 + 16 - dx - n));
        d[j] = xor ? (u16)(d[j] ^ m) : on ? (u16)(d[j] | m) : (u16)(d[j] & ~m);
    }
}
static const struct cx_ops *cx(void) { return *rt->cx; }
static int slot(const struct zs *s) { return s->cx >> 4 & 15; }
static u32 lineb_(const struct zs *s) { return ((u32)s->w * s->px + 15) / 16 * 2; }   /* a line's bytes in a plane */
static u8 *plane(const struct zs *s, int k) { return (u8 *)s->pp[k]; }
static void lcopy(void *d, const void *src, u32 n)     /* n bytes, longs where both are aligned */
{
    u8 *a = d;
    const u8 *b = src;
    if (!(((u32)a | (u32)b) & 3))
        for (; n >= 4; n -= 4, a += 4, b += 4)
            *(u32 *)a = *(const u32 *)b;
    while (n--)
        *a++ = *b++;
}
static void mark(struct zs *s, R r)     /* the fallback window shows r at the next flush */
{
    if (s->mode != 2 || empty(r = isect(r, srect(s))))
        return;
    if (!s->isdirty)
        s->dx0 = r.x0, s->dy0 = r.y0, s->dx1 = r.x1, s->dy1 = r.y1, s->isdirty = 1;
    else {
        R u = unite(rect(s->dx0, s->dy0, s->dx1, s->dy1), r);
        s->dx0 = u.x0, s->dy0 = u.y0, s->dx1 = u.x1, s->dy1 = u.y1;
    }
}
static void fill(struct zs *s, R r, u32 pen)
{
    r = isect(r, srect(s));
    if (empty(r) || s->apart)
        return;
    if (s->cx) {
        cx()->fill(s->scrbm, r.x0, r.y0, r.x1 - 1, r.y1 - 1, pen, 0, 255);
        mark(s, r);
        return;
    }
    for (int k = 0; k < s->depth; k++)
        for (int y = r.y0; y < r.y1; y++)
            rowset((u16 *)(plane(s, k) + (u32)y * s->bpr), r.x0, r.x1 - r.x0, (int)(pen >> k & 1), 0);
    mark(s, r);
}
static void complement(struct zs *s, R r)
{
    r = isect(r, srect(s));
    if (empty(r))
        return;
    for (int k = 0; k < s->depth; k++)
        for (int y = r.y0; y < r.y1; y++)
            rowset((u16 *)(plane(s, k) + (u32)y * s->bpr), r.x0 * s->px, (r.x1 - r.x0) * s->px, 0, 1);
    mark(s, r);
}
/* a layer's canvas into the screen at r (the screen's coordinates, inside the layer); the window drawing on the screen
 * itself is there already, and while the planes are bare the others wait for cover (bmove 0). bmove 1: always copied, not
 * shown; 2: the other way, the screen into the canvas */
static int bmove;
static void put(struct zs *s, struct zw *w, R r)
{
    r = isect(isect(isect(r, wrect(w)), srect(s)), rect(w->x, w->y, w->x + w->c.w, w->y + w->c.h));
    if (empty(r) || !w->c.planes || s->apart)   /* (the canvas: a resize that failed for memory keeps the old one) */
        return;
    int sx = r.x0 - w->x, sy = r.y0 - w->y, n = r.x1 - r.x0, sw = w->c.bpr / 2, px = s->px;
    if (bmove == 2) {
        for (int k = 0; k < w->c.depth && k < s->depth; k++)
            for (int y = 0; y < r.y1 - r.y0; y++)
                rowcopy((u16 *)(w->c.planes + (u32)k * w->c.pstride + (u32)(sy + y) * w->c.bpr), sx * px,
                        (const u16 *)(plane(s, k) + (u32)(r.y0 + y) * s->bpr), s->bpr / 2, r.x0 * px, n * px);
        return;
    }
    for (int k = 0; k < s->depth && (bmove || (w != s->direct && (!s->bare || w->isbar))); k++)
        for (int y = r.y0; y < r.y1; y++) {
            u16 *d = (u16 *)(plane(s, k) + (u32)y * s->bpr);
            if (k < w->c.depth)
                rowcopy(d, r.x0 * px, (const u16 *)(w->c.planes + (u32)k * w->c.pstride + (u32)(sy + y - r.y0) * w->c.bpr),
                        sw, sx * px, n * px);
            else
                rowset(d, r.x0, n, 0, 0);
        }
    if (!bmove)
        mark(s, r);
}

/* ---- the layers' order from the back: the bar behind everything after ShowTitle(FALSE), else in front of the
 * backdrop windows; the other windows in front ---- */
static int order(struct zs *s, struct zw **P)
{
    int n = 0, i = 0;
    int bar = !s->quiet && s->bar.c.planes;
    if (bar && !s->showtitle)
        P[n++] = &s->bar;
    for (; i < s->nl && s->L[i]->backdrop; i++)
        P[n++] = s->L[i];
    if (bar && s->showtitle)
        P[n++] = &s->bar;
    for (; i < s->nl; i++)
        P[n++] = s->L[i];
    return n;
}
/* r painted again: each part from the frontmost layer there, the rest pen 0 (AmigaOS's backfill) */
static void refresh_rec(struct zs *s, struct zw **P, int top, R r)
{
    for (int i = top - 1; i >= 0; i--) {
        R lr = wrect(P[i]), in = isect(r, lr);
        if (empty(in))
            continue;
        put(s, P[i], in);
        R part[4] = { rect(r.x0, r.y0, r.x1, lr.y0), rect(r.x0, lr.y1, r.x1, r.y1),
                      rect(r.x0, in.y0, lr.x0, in.y1), rect(lr.x1, in.y0, r.x1, in.y1) };
        for (int k = 0; k < 4; k++)
            if (!empty(part[k] = isect(part[k], r)))
                refresh_rec(s, P, i, part[k]);
        return;
    }
    fill(s, r, 0);
}
static int busy(const struct zs *s);
static void hold_all(struct zs *s, R r);
static void refresh(struct zs *s, R r)
{
    struct zw *P[NZW + 1];
    r = isect(r, srect(s));
    if (empty(r))
        return;
    if (busy(s)) {                      /* a drag's outline or a menu on the screen: painted when it is gone */
        hold_all(s, r);
        return;
    }
    refresh_rec(s, P, order(s, P), r);
}
/* layer P[idx] shown in r where none of P[j..] covers it */
static void show_rec(struct zs *s, struct zw **P, int np, int idx, int j, R r)
{
    for (; j < np; j++) {
        R lr = wrect(P[j]), in = isect(r, lr);
        if (empty(in))
            continue;
        R part[4] = { rect(r.x0, r.y0, r.x1, lr.y0), rect(r.x0, lr.y1, r.x1, r.y1),
                      rect(r.x0, in.y0, lr.x0, in.y1), rect(lr.x1, in.y0, r.x1, in.y1) };
        for (int k = 0; k < 4; k++)
            if (!empty(part[k] = isect(part[k], r)))
                show_rec(s, P, np, idx, j + 1, part[k]);
        return;
    }
    put(s, P[idx], r);
}
static void hold(struct zw *w, R r)     /* (the window's own coordinates) */
{
    if (!w->held)
        w->hx0 = r.x0, w->hy0 = r.y0, w->hx1 = r.x1, w->hy1 = r.y1, w->held = 1;
    else {
        R u = unite(rect(w->hx0, w->hy0, w->hx1, w->hy1), r);
        w->hx0 = u.x0, w->hy0 = u.y0, w->hx1 = u.x1, w->hy1 = u.y1;
    }
}
static void show(struct zw *w, R r)     /* r in the window's coordinates */
{
    struct zs *s = w->s;
    struct zw *P[NZW + 1];
    if (busy(s)) {
        hold(w, r);
        return;
    }
    int np = order(s, P), idx = -1;
    for (int i = 0; i < np; i++)
        if (P[i] == w)
            idx = i;
    r = rect(r.x0 + w->x, r.y0 + w->y, r.x1 + w->x, r.y1 + w->y);
    r = isect(isect(r, wrect(w)), srect(s));
    if (idx >= 0 && !empty(r))
        show_rec(s, P, np, idx, idx + 1, r);
}
/* ---- a window that draws on the screen itself (22.13, 23.19) ----
 * On an Amiga a window has no picture of its own: a program with one window over most of its screen draws through the
 * window's RastPort and the screen's, or into the planes, and it is one picture. So the backmost window, when it is half
 * the screen or more or the only one, gets the screen's planes for its canvas (and is never copied). Its own canvas takes the picture
 * back before the windows change, a menu, a drag or a screen buffer comes.
 * Other windows may lie over it on a screen shown in a desktop window. The planes then have two states: covered (what is
 * shown), and bare, the backmost window whole. The runtime asks for bare (c_uncover) before that window is drawn on or
 * read; cover puts the others back before the picture is shown. The part under them is kept in its own canvas. */
static void covers(struct zs *s, struct zw *w, int how)       /* where others lie over the direct window: w moved, or (0) they */
{
    struct zw *d = s->direct, *P[NZW + 1];
    int np = order(s, P);
    bmove = how;
    for (int i = 0; i < s->nl; i++)
        if (s->L[i] != d) {
            if (w)
                put(s, w, isect(wrect(s->L[i]), wrect(d)));
            else
                refresh_rec(s, P, np, isect(wrect(s->L[i]), srect(s)));
        }
    bmove = 0;
}
static void cover(struct zs *s)
{
    if (!s->bare)
        return;
    s->bare = 0;
    covers(s, s->direct, 2);
    covers(s, 0, 1);
    rt->covered(1);
}
static void c_uncover(int id)
{
    struct zw *w = of_win(id);
    if (!w || w->s->direct != w || !w->s->over || w->s->bare)
        return;
    covers(w->s, w, 1);
    w->s->bare = 1;
    rt->covered(-1);
}
static void direct_off(struct zs *s, int keep)
{
    struct zw *w = s->direct;
    if (!w) {                           /* (29.20: what is seen of a window drawn on around its canvas, into it) */
        for (int i = 0; keep && i < s->nl; i++)
            if (s->L[i]->thru) {
                bmove = 2;
                show(s->L[i], rect(0, 0, s->L[i]->w, s->L[i]->h));
                bmove = 0;
            }
        return;
    }
    cover(s);
    if (keep) {
        bmove = 2;
        show(w, rect(0, 0, w->w, w->h));
        bmove = 0;
    }
    if (s->over)
        rt->covered(-1);
    s->direct = 0, s->over = 0;
    rt->canvas(w->id, 0, 0, 0, 0);
}
static int has_buffers(const struct zs *s), is_buffer(const struct zs *s, u32 bm);
static int barred(const struct zs *s, const struct zw *w)     /* the title bar in front of w: over how many of its lines */
{
    return w->backdrop && s->showtitle && !s->quiet && w->y <= s->barh ? s->barh + 1 - w->y : 0;
}
static void direct_on(struct zs *s)
{
    struct zw *w = s->nl ? s->L[0] : 0;
    if (s->direct || !w || !w->known || (w->x & 15) || w->x < 0 || w->y < 0 || w->x + w->w > s->w || w->y + w->h > s->h ||
        (s->nl > 1 && (u32)w->w * w->h * 2 < (u32)s->w * s->h) || w->c.w != w->w || w->c.h != w->h || w->c.depth != s->bits ||
        !w->c.planes || (s->nl > 1 && s->mode != 2) ||
        busy(s) || s->curbm != s->sc + SC_BitMap || has_buffers(s))
        return;
    for (int k = 1; k < s->depth; k++)
        if (s->pp[k] != s->pp[0] + (u32)k * s->pstride)
            return;                     /* (a BitMap of the program's with its planes anywhere) */
    show(w, rect(0, 0, w->w, w->h));
    s->direct = w;
    for (int i = 1; i < s->nl; i++)
        if (!empty(isect(wrect(s->L[i]), wrect(w))))
            s->over = 1;
    if (s->over)
        rt->covered(1);
    rt->canvas(w->id, s->pp[0] + (u32)w->y * s->bpr + (u32)w->x * s->px / 8, s->pstride, s->bpr, barred(s, w));
}
/* everything in r painted again after the drag or the menu (a background part too): kept as the bar's held
 * rectangle, whose coordinates are the screen's (the bar is at 0, 0), and painted whole by unhold */
static void hold_all(struct zs *s, R r) { hold(&s->bar, r); }
static void unhold(struct zs *s)
{
    struct zw *P[NZW + 1];
    int np = order(s, P);
    if (s->bar.held) {                  /* the screen's held rectangle (the bar's y is 0: the same coordinates) */
        s->bar.held = 0;
        refresh_rec(s, P, np, isect(rect(s->bar.hx0, s->bar.hy0, s->bar.hx1, s->bar.hy1), srect(s)));
    }
    for (int i = 0; i < s->nl; i++) {
        struct zw *w = s->L[i];
        if (w->held) {
            w->held = 0;
            show(w, rect(w->hx0, w->hy0, w->hx1, w->hy1));
        }
    }
}

/* ---- the title bar (20.4): BARBLOCKPEN, the title in BARDETAILPEN, BARTRIMPEN under it, the depth gadget ---- */
#define P_DETAIL 0
#define P_BLOCK 1
#define P_TEXT 2
#define P_SHINE 3
#define P_BACK 7
#define P_SHADOW 4
#define P_FILL 5
#define P_FILLTEXT 6
#define P_BG 7
#define P_HITEXT 8
#define P_BARDETAIL 9
#define P_BARBLOCK 10
#define P_BARTRIM 11
static void bf_fill(u8 *rp, u32 pen, int x0, int y0, int x1, int y1)
{
    if (x0 <= x1 && y0 <= y1)
        SetAPen(rp, pen), RectFill(rp, x0, y0, x1, y1);
}
#define BF_FILL bf_fill
#include "../bframe.h"
static int gadw(const struct zs *s) { return s->hires ? 23 : 13; }     /* the bar's depth gadget's width */
static void latin(u8 *d, int max, const char *t, int *n)  /* a title as the font's Latin-1 (it is Latin-1 already) */
{
    int k = 0;
    while (t && t[k] && k < max)
        d[k] = (u8)t[k], k++;
    *n = k;
}
static void bar_draw(struct zs *s)
{
    if (s->quiet || !s->barrp)
        return;
    u8 *rp = s->barrp;
    int W = s->w, gw = gadw(s);
    const u16 *pn = s->pens;
    SetDrMd(rp, 1);
    SetAPen(rp, pn[P_BARBLOCK]);
    RectFill(rp, 0, 0, W - 1, s->barh - 1);
    SetAPen(rp, pn[P_BARTRIM]);
    Move(rp, 0, s->barh), Draw(rp, W - 1, s->barh);
    const char *t = 0;                  /* the active window's screen title, else the screen's */
    if (s->active && s->active->c.window)
        t = (const char *)P32(s->active->c.window, WD_ScreenTitle);
    if (!t)
        t = (const char *)P32(s->sc, SC_Title);
    u8 buf[128];
    int n;
    int cw = s->font ? P16(s->font, 24) : 8, bl = s->font ? P16(s->font, 26) : 6;
    if (cw < 1) cw = 8;
    latin(buf, (W - gw - 8) / cw > 127 ? 127 : (W - gw - 8) / cw, t, &n);
    SetAPen(rp, pn[P_BARDETAIL]);
    SetDrMd(rp, 0);
    Move(rp, 4, bl + 1);
    Text(rp, buf, n);
    SetDrMd(rp, 1);
    int x = W - gw;                     /* the depth gadget: a raised box, two overlapping boxes in it */
    if (pn[P_SHADOW] == pn[P_BARBLOCK] || pn[P_SHINE] == pn[P_SHADOW]) {        /* the old look: pen 0, light boxes in it (3.1) */
        u32 lt = pn[P_BARBLOCK], dk = pn[P_BACK];
        int bh = s->barh;
        bf_fill(rp, dk, x + !!s->hires, 1, W - 2, bh - 1);
        if (s->hires)
            bf_glyph(rp, BF_DEPTH, x, 0, bh + 1, lt, lt, 0, dk);
        else {
            bf_fill(rp, lt, x + 2, 2, x + 7, bh - 4);
            bf_fill(rp, dk, x + 3, 3, x + 6, bh - 5);
            bf_fill(rp, lt, x + 4, 4, x + 9, bh - 2);
        }
        show(&s->bar, rect(0, 0, W, s->barh + 1));
        return;
    }
    SetAPen(rp, pn[P_SHINE]);
    Move(rp, x, s->barh - 1), Draw(rp, x, 0);
    SetAPen(rp, pn[P_SHADOW]);
    Move(rp, x + 1, s->barh - 1), Draw(rp, W - 1, s->barh - 1), Draw(rp, W - 1, 0);
    if (s->hires)
        bf_glyph(rp, BF_DEPTH, x, 0, s->barh, pn[P_SHADOW], pn[P_SHINE], 0, pn[P_BACK]);
    else {
        int bw = (gw - 6) * 2 / 3;
        Move(rp, x + 3, 2), Draw(rp, x + 3 + bw, 2), Draw(rp, x + 3 + bw, 6), Draw(rp, x + 3, 6), Draw(rp, x + 3, 2);
        SetAPen(rp, pn[P_SHINE]);
        RectFill(rp, x + gw - 3 - bw, 4, x + gw - 3, 8);
    }
    show(&s->bar, rect(0, 0, W, s->barh + 1));
}

/* ---- showing a screen: displayd's own screen (D55) or the fallback window ---- */
static void col4(const struct zs *s, int i, u16 *d)    /* (the ColorMap's 12-bit table) */
{
    u32 c = s->pal[i];
    *d = (u16)((c >> 12 & 0xF00) | (c >> 8 & 0xF0) | (c >> 4 & 0xF));
}
static void remap(struct zs *s, int all);
static void show_ptr(struct zs *s);
/* (21.5) the offset SS_PLANES shows the installed planes from (RyOffset's lines, RxOffset's whole fetch units), and
 * BPLCON1's delay for the rest of RxOffset (lores or hires pixels of the screen) */
static u32 unitb(void) { return conminfo & CONMI_AGA ? 8 : 2; }
static u32 shown_off(const struct zs *s)
{
    u32 o = s->planes - s->xoff - s->base + (u32)s->ry * s->bpr;
    if (s->hscroll)
        o += ((u32)s->rx + unitb() * 8 - 1) / (unitb() * 8) * unitb();
    return o;
}
static u16 bplcon1(const struct zs *s)
{
    u32 u8b = unitb() * 8, d = ((u32)s->rx + u8b - 1) / u8b * u8b - (u32)s->rx;
    if (!(conminfo & CONMI_AGA))       /* OCS/ECS: lores pixels (a hires screen's odd pixel not reached) */
        return (u16)((s->hires ? d / 2 : d) * 0x11);
    u32 q = s->hires ? d * 2 : d * 4;   /* AGA (its BPLCON1 table): 35 ns steps, PF1H2-5 bits 0-3, PF1H0-1 bits 8-9,
                                         * PF1H6-7 bits 10-11; PF2 the same 4 bits up (4-7, 12-13, 14-15) */
    u32 v = (q >> 2 & 15) | (q & 3) << 8 | (q >> 6 & 3) << 10;
    return (u16)((v | v << 4) & 0xFFFF);
}
/* the screen's Copper list: BPLCON1 of a wide one, then the user list's colours (23.23: a wait where the place is another) */
static int copper_set(const struct zs *s)
{
    struct dpycop one = { CO_SCROLL, bplcon1(s), 0, 0 }, *l = &one;
    u32 n = s->hscroll ? 1 : 0;
    if (!s->ncop)
        return rt->dpy(DPY_SCR_SET, SS_COPPER, (u32)l, n, 0);
    if (!(l = (struct dpycop *)AllocVec((s->ncop * 2 + 1) * sizeof *l, MEMF_PUBLIC)))
        return -ENOMEM;
    if (n)
        l[0] = one;
    int y = -1, x = -1, ncol = conminfo & CONMI_AGA ? 256 : 32;
    for (const struct zcop *c = s->cop, *e = c + s->ncop; c < e; c++) {
        if (c->y >= s->showh)
            break;
        if (c->reg >= ncol)
            continue;
        if (c->y != y || c->x != x)
            y = c->y, x = c->x, l[n++] = (struct dpycop){ CO_WAIT, c->y, c->x, 0 };
        l[n++] = (struct dpycop){ CO_COLOUR, c->reg, (u16)(c->rgb >> 16), (u16)c->rgb };
    }
    int e = n <= s->copmax ? rt->dpy(DPY_SCR_SET, SS_COPPER, (u32)l, n, 0) : -EINVAL;
    FreeVec(l);
    return e;
}
static int d55_open(struct zs *s, int front)
{
    struct dpyscr q;
    zero(&q, sizeof q);
    q.size = sizeof q;
    q.w = (unsigned short)s->showw, q.h = (unsigned short)s->showh, q.depth = s->depth;
    q.flags = (unsigned short)((s->lace ? DPYSF_LACE : 0) | (s->ham ? DPYSF_HAM | (s->depth == 8 ? DPYSF_HAMTOP : 0) : 0) | (s->ehb ? DPYSF_EHB : 0) |
                               DPYSF_MOTION | DPYSF_BACK | (nopointer ? 0 : DPYSF_POINTER) |
                               (s->hscroll ? DPYSF_SCROLL : 0));
    q.ncop = s->copmax = (u16)(s->ncop * 2 + 1 > DPYSCR_COPMAX ? DPYSCR_COPMAX : s->ncop ? s->ncop * 2 + 1 : s->hscroll ? 1 : 0);
    q.planes = s->base, q.bytes = s->rsize, q.pstride = s->pstride, q.bpr = s->bpr;
    q.ncol = (unsigned short)(s->ncol > 256 ? 256 : s->ncol), q.palette = (unsigned)s->pal;
    int r = rt->dpy(DPY_SCREEN, (u32)&q, 0, 0, 0);
    if (r == -EINVAL && !nopointer) {   /* an older displayd: no DPYSF_POINTER (20.3) */
        q.flags &= (unsigned short)~DPYSF_POINTER;
        if ((r = rt->dpy(DPY_SCREEN, (u32)&q, 0, 0, 0)) >= 0) {
            nopointer = 1;
            say("this display service shows no pointer on a screen of its own (an older one)");
        }
    }
    if (r < 0)
        return r;
    d55 = s;
    infront = 0;
    if (s->copmax)
        copper_set(s);
    if ((r = rt->dpy(DPY_SCR_SET, SS_PLANES, shown_off(s), 0, 0)) < 0) {
        rt->dpy(DPY_SCR_CLOSE, 0, 0, 0, 0);     /* (never shown from the region's base, its header) */
        d55 = 0;
        return r;
    }
    if (s->active && s->active->ptr)
        show_ptr(s);                    /* (21.3: its active window's pointer, before it is in front) */
    if (front && rt->dpy(DPY_SCR_SET, SS_FRONT, 1, 0, 0) >= 0)
        infront = 1;
    return 0;
}
static void d55_close(void)
{
    if (d55)
        rt->dpy(DPY_SCR_CLOSE, 0, 0, 0, 0);
    d55 = 0;
    infront = 0;
}
/* ---- a screen in a window, or over the whole display (20.6, 22.8). On Zenith's deep screen the planes become a
 * 32-bit picture with the program's own colours, drawn at an Amiga monitor's shape: a hires line twice, a lores pixel
 * twice both ways, interlaced hires as it is. Elsewhere (the chipset, 8 bits) a pixel is a pixel and each colour the
 * desktop's nearest. The window is the server's framed kind; full screen a WK_OVERLAY over it, black around ---- */
static int way;                         /* ZSW_*: rt->way, then what the user switched to */
static struct zs *fulls;                /* the screen over the whole display (an overlay: one a client) */
static int wfull(const struct zs *s) { return fulls == s; }
static int deep_server(void)            /* the server draws 32-bit pictures on this screen */
{
    struct dpycaps c;
    zero(&c, sizeof c);
    c.size = sizeof c;
    return rt->dpy(DPY_CAPS, (u32)&c, 0, 0, 0) >= 0 && (c.flags & DPYCAP_PIXELS32) && c.bits >= 15;
}
/* what of the BitMap is shown (an overscan screen whole, a wider one its RasInfo's part) and its size on an Amiga
 * monitor in the desktop's square pixels */
static void view_of(struct zs *s)
{
    if (s->cx) {                        /* (D137: a card's picture has square pixels; a small one twice as large) */
        s->vw = s->nw = s->w, s->vh = s->nh = s->h;
        if (s->w < 480)
            s->nw *= 2, s->nh *= 2;
        return;
    }
    int wide = s->super ? 1536 : s->hires ? 768 : 384, tall = 288 << s->lace << s->twice;
    s->vw = (u16)(s->w <= wide ? s->w : s->super ? 1280 : s->showw);
    s->vh = s->h <= tall ? s->h : s->showh;
    s->nw = (u16)((s->super ? s->vw / 2 : s->hires ? s->vw : s->vw * 2) << s->multi);
    s->nh = (u16)(s->twice ? s->vh / 2 : s->lace ? s->vh : s->vh * 2);
    u16 wh[2], dpal[16];                /* as large as the desktop, which the program measured (TurboBase): the whole of it,
                                         * in the desktop's pixels, not the part an Amiga monitor has room for */
    if ((s->w > wide || s->h > tall) && s->w <= 1536 && rt->desk(wh, dpal) > 0 && s->w == wh[0] && s->h == wh[1])
        s->vw = s->nw = s->w, s->vh = s->nh = s->h;
    if (!s->nh) s->nh = 1;
    if (!s->nw) s->nw = 1;
}
/* the picture in an inside of W x H: as large as it goes in whole steps when that fills most of it, else stretched
 * to the edge; its shape kept, centred */
static void fit(struct zs *s, int W, int H)
{
    int k = W / s->nw < H / s->nh ? W / s->nw : H / s->nh, w = s->nw * k, h = s->nh * k;
    if (!k || (w * 4 < W * 3 && h * 4 < H * 3)) {
        w = W, h = s->nh * W / s->nw;
        if (h > H)
            h = H, w = s->nw * H / s->nh;
    }
    s->gw = (u16)(w ? w : 1), s->gh = (u16)(h ? h : 1);
    s->gx = (s16)((W - w) / 2), s->gy = (s16)((H - h) / 2);
}
static void to_view(const struct zs *s, const struct dpyev *e, struct dpyev *o)   /* the window's pixels into the BitMap's */
{
    int x = e->x - s->gx, y = e->y - s->gy;
    x = x < 0 ? 0 : x >= s->gw ? s->gw - 1 : x;
    y = y < 0 ? 0 : y >= s->gh ? s->gh - 1 : y;
    o->x = (s16)((u32)x * s->vw / s->gw + (u32)s->rx);
    o->y = (s16)((u32)y * s->vh / s->gh + (u32)s->ry);
}
static void full_paint(struct zs *s)    /* the black around the picture, then the picture */
{
    u32 b[2], *black = (u32 *)(((u32)b + 3) & ~3u);     /* (the server takes a picture at a long's address only) */
    struct dpypixels q;
    *black = 0xFF000000u;
    zero(&q, sizeof q);
    q.size = sizeof q, q.format = PIXF_ARGB32, q.scale = 1, q.data = (u32)black, q.bpr = 4, q.w = q.h = 1;
    q.dw = s->fw, q.dh = s->fh;
    rt->dpy(DPY_PIXELS, (u32)s->ovl, (u32)&q, 0, 0);
    mark(s, srect(s));
}
static void full_off(void)              /* the window again */
{
    struct zs *s = fulls;
    if (!s)
        return;
    fulls = 0;
    rt->dpy(DPY_WIN_CLOSE, (u32)s->ovl, 0, 0, 0);
    s->ovl = 0;
    s->gx = s->gy = 0, s->gw = s->dw, s->gh = s->dh;
    show_ptr(s);
    mark(s, srect(s));
}
static int full_on(struct zs *s)
{
    struct dpywin d;
    u16 wh[2], dpal[16];
    if (wfull(s))
        return 0;
    if (!s->deep || rt->desk(wh, dpal) < 1)
        return -ENODEV;
    full_off();
    zero(&d, sizeof d);
    d.size = sizeof d;
    d.kind = WK_OVERLAY, d.flags = WF_MOTION | WF_RMB;
    d.w = wh[0], d.h = wh[1];
    fulls = s;                          /* (the window's loss of the keys is not the program's) */
    int id = rt->dpy(DPY_WIN_NEW, (u32)&d, 0, 0, 0);
    if (id < 0) {
        fulls = 0;
        return id;
    }
    s->ovl = id, s->fw = d.w, s->fh = d.h;
    fit(s, d.w, d.h);
    show_ptr(s);
    full_paint(s);
    if (rt->debug)
        say("screen over the whole display");
    return 0;
}
static void win_title(const struct zs *s, char *d)     /* the screen's title in UTF-8, or the program's name */
{
    const u8 *t = (const u8 *)P32(s->sc, SC_Title);
    int k = 0;
    if (!t || !*t)
        t = (const u8 *)rt->name;
    for (; *t && k < DPY_TITLE - 2; t++)
        if (*t >= 0xA0)
            d[k++] = (char)(0xC0 | *t >> 6), d[k++] = (char)(0x80 | (*t & 0x3F));
        else if (*t >= ' ' && *t < 0x7F)
            d[k++] = (char)*t;
    d[k] = 0;
}
static void win_shut(struct zs *s)      /* the window (and the overlay) and its memory go */
{
    if (wfull(s))
        full_off();
    if (s->fwin)
        rt->dpy(DPY_WIN_CLOSE, (u32)s->fwin, 0, 0, 0);
    s->fwin = 0;
    if (s->band)
        FreeVec(s->band);
    if (s->argb)
        FreeVec(s->argb);
    if (s->rows)
        FreeVec(s->rows);
    s->band = 0, s->argb = 0, s->rows = 0, s->deep = 0;
}
static int win_open(struct zs *s, int front)
{
    u16 wh[2], dpal[16];
    int dd = rt->desk(wh, dpal);
    if (dd < 1)
        return -ENODEV;
    s->ddepth = (u16)(dd > 4 ? 4 : dd);
    struct dpywin d;
    zero(&d, sizeof d);
    d.size = sizeof d;
    d.kind = WK_GUEST;
    d.flags = WF_MOTION | WF_RMB | WF_FRAME | (front ? 0 : WF_BACK);        /* (SA_Behind: the desktop's manager puts it
                                         * behind when it places it; WS_STACK alone came before that, 23.21) */
    d.x = d.y = 16;                     /* (a place of its own near the top left, as a program's first window) */
    view_of(s);
    if (s->cx)                          /* (c_open has seen that the server takes it as it is in memory) */
        s->deep = 1;
    else if (deep_server() && (s->argb = (u32 *)AllocVec(((u32)s->vw * s->vh + 256) * 4, MEMF_PUBLIC)))
        s->deep = 1;                    /* (the colours' table, then the picture) */
    int W = s->deep ? s->nw : s->w, H = s->deep ? s->nh : s->h, mw = wh[0], mh = wh[1];
    if (s->deep) {                      /* its shape kept on a small desktop (the bar and the frame left room) */
        mw -= 16, mh -= 72;
        if (H > mh) W = W * mh / H, H = mh;
        if (W > mw) H = H * mw / W, W = mw;
    }
    d.w = (unsigned short)(W < mw ? W : mw), d.h = (unsigned short)(H < mh ? H : mh);
    d.minw = d.maxw = d.w, d.minh = d.maxh = d.h;
    win_title(s, d.title);
    u16 rw = d.w, rh = d.h;             /* (the canvas: the size asked; displayd may give less, never more) */
    if (!s->deep && !(s->band = (u8 *)AllocVec((u32)(rw + 15) / 16 * 2 * rh * s->ddepth, MEMF_PUBLIC | MEMF_CLEAR)))
        return -ENOMEM;
    int id = rt->dpy(DPY_WIN_NEW, (u32)&d, 0, 0, 0);
    if (id < 0) {
        win_shut(s);
        return id;
    }
    s->fwin = id, s->dw = d.w < rw ? d.w : rw, s->dh = d.h < rh ? d.h : rh;
    s->gx = s->gy = 0, s->gw = s->dw, s->gh = s->dh;
    if (rt->debug) {
        char m[100], *p = str(m, "screen in desktop window ");
        p = num(p, (u32)id), p = str(p, " at "), p = num(p, (u32)d.x), p = str(p, ","), p = num(p, (u32)d.y);
        p = str(p, " size "), p = num(p, s->dw), p = str(p, " x "), num(p, s->dh);
        say(m);
    }
    remap(s, 1);
    if (!front)
        rt->dpy(DPY_WIN_SET, (u32)id, WS_STACK, 1, 0);
    else                                /* (the manager gives a new window the keys when it has placed it: an overlay
                                         * opened before that would lose them and close) */
        s->wantfull = way == ZSW_FULL && s->deep;
    return 0;
}
/* the shown part that uses one of the n pens, marked: a colour that changes all the time (a word that blinks, AS-Quadrille)
 * costs its own part of the picture, not the whole of it. HAM, or many pens: everything */
static void mark_pens(struct zs *s, const u8 *pen, int n)
{
    if (s->ham || n > 8) {
        mark(s, srect(s));
        return;
    }
    int top = s->deep ? s->ry : 0, end = top + (s->deep ? s->vh : s->dh), words = (s->w + 15) >> 4, x0 = words, x1 = -1, y0 = -1, y1 = -1;
    if (end > s->h)
        end = s->h;
    for (int y = top; y < end; y++)
        for (int i = 0; i < n; i++) {
            const u16 *p[8];
            for (int k = 0; k < s->depth; k++)
                p[k] = (const u16 *)(plane(s, k) + (u32)y * s->bpr);
#define USED(w) ({ u32 v = 0xFFFF; for (int k = 0; k < s->depth && v; k++) v &= pen[i] >> k & 1 ? p[k][w] : ~p[k][w]; v; })
            int a = 0, b = words - 1;
            while (a <= b && !USED(a))
                a++;
            if (a > b)
                continue;
            while (b > a && b > x1 && !USED(b))
                b--;
#undef USED
            x0 = a < x0 ? a : x0, x1 = b > x1 ? b : x1, y1 = y;
            if (y0 < 0)
                y0 = y;
        }
    if (y0 >= 0)
        mark(s, rect(x0 * 16, y0, (x1 + 1) * 16, y1 + 1));
}
/* each screen colour's nearest desktop colour (12 bits a colour there); the deep picture's table exactly. What changes on
 * the screen is marked, all: everything */
static void remap(struct zs *s, int all)
{
    u8 pen[256];
    int np = 0;
    if (s->cx) {                        /* (the pixels are pens in the 8-bit format only) */
        lcopy(cx()->pal(slot(s)), s->pal, sizeof s->pal);
        cx()->palnew(slot(s));
        if (all || (s->cx & 3) == CX_LUT8)
            mark(s, srect(s));
        return;
    }
    if (s->deep) {
        for (int i = 0; i < 256; i++) {
            u32 v = 0xFF000000u | (s->ehb && i >= 32 ? s->pal[i & 31] >> 1 & 0x7F7F7Fu : s->pal[i]);
            if (v != s->argb[i] && i < 1 << s->depth)
                pen[np++] = (u8)i;
            s->argb[i] = v;
        }
        goto out;
    }
    u16 wh[2], dpal[16];
    int dd = rt->desk(wh, dpal), n = 1 << (dd > 4 ? 4 : dd < 1 ? 1 : dd);
    for (int i = 0; i < s->ncol && i < 256; i++) {
        int r = (int)(s->pal[i] >> 20 & 15), g = (int)(s->pal[i] >> 12 & 15), b = (int)(s->pal[i] >> 4 & 15), best = 0;
        u32 bd = ~0u;
        for (int k = 0; k < n; k++) {
            int dr = (dpal[k] >> 8 & 15) - r, dg = (dpal[k] >> 4 & 15) - g, db = (dpal[k] & 15) - b;
            u32 d = (u32)(dr * dr * 3 + dg * dg * 4 + db * db * 2);
            if (d < bd)
                bd = d, best = k;
        }
        if (s->map[i] != best)
            pen[np++] = (u8)i;
        s->map[i] = (u8)best;
    }
out:
    if (all)
        mark(s, srect(s));
    else if (np)
        mark_pens(s, pen, np);
}
/* 32 pixels at a time: a long of each plane (one chip RAM access where the byte loop has four), the bits turned over in
 * three passes of swaps (rows of 8 planes to columns of 8 pixels), then a look-up a pixel */
static void line32l(const u8 *const *p, int n, int b, int b1, const u32 *t, u32 *o)
{
    for (; b < b1; b += 4, o += 8) {
        u32 r[8], one = 0;
        for (int k = 0; k < 8; k++)
            r[7 - k] = k < n ? *(const u32 *)(p[k] + b) : 0;
        int k = 0;
        for (; k < n && r[7 - k] + 1 <= 1; k++)
            one |= (r[7 - k] & 1) << k;
        if (k == n) {                   /* (32 pixels of one pen, the most of most screens: its colour, written) */
            u32 c = t[one];
            for (u32 *e = o + 32; o < e; o += 8)
                o[0] = c, o[1] = c, o[2] = c, o[3] = c, o[4] = c, o[5] = c, o[6] = c, o[7] = c;
            o -= 8;
            continue;
        }
#define SWAP(x, y, sh, m) ({ u32 v = (r[x] ^ r[y] >> sh) & m; r[x] ^= v; r[y] ^= v << sh; })
        SWAP(0, 4, 4, 0x0F0F0F0Fu); SWAP(1, 5, 4, 0x0F0F0F0Fu); SWAP(2, 6, 4, 0x0F0F0F0Fu); SWAP(3, 7, 4, 0x0F0F0F0Fu);
        SWAP(0, 2, 2, 0x33333333u); SWAP(1, 3, 2, 0x33333333u); SWAP(4, 6, 2, 0x33333333u); SWAP(5, 7, 2, 0x33333333u);
        SWAP(0, 1, 1, 0x55555555u); SWAP(2, 3, 1, 0x55555555u); SWAP(4, 5, 1, 0x55555555u); SWAP(6, 7, 1, 0x55555555u);
#undef SWAP
        for (int i = 0; i < 8; i++, o++) {
            u32 v = r[i];
            o[24] = t[v & 255], v >>= 8;
            o[16] = t[v & 255], v >>= 8;
            o[8] = t[v & 255], o[0] = t[v >> 8];
        }
        o += 16;
    }
}
/* one line of the planes, bytes b0..b1 of it, as colours at o (8 pixels a byte): four pixels a plane at a time, a
 * nibble's bits spread over a long's bytes. HAM (6 or 8 planes): the top two bits say what the rest change, held from
 * the pixel before, so a line starts at its first byte */
static const u32 spread[16] = { 0, 1, 0x100, 0x101, 0x10000, 0x10001, 0x10100, 0x10101, 0x1000000, 0x1000001, 0x1000100,
                                0x1000101, 0x1010000, 0x1010001, 0x1010100, 0x1010101 };
static void line32(const struct zs *s, const u32 *t, int y, int b0, int b1, u32 *o)
{
    const u8 *p[8];
    int n = s->depth;
    for (int k = 0; k < n; k++)
        p[k] = plane(s, k) + (u32)y * s->bpr;
    u32 held = t[0];
    if (!s->ham) {
        int e = b0 + ((b1 - b0) & ~3);
        line32l(p, n, b0, e, t, o);
        o += (e - b0) * 8, b0 = e;
    }
    for (int b = b0; b < b1; b++) {
        u32 px[2] = { 0, 0 };
        for (int k = 0; k < n; k++) {
            u32 v = p[k][b];
            px[0] |= spread[v >> 4] << k, px[1] |= spread[v & 15] << k;
        }
        if (!s->ham) {
            for (int h = 0; h < 2; h++, o += 4) {
                u32 v = px[h];
                o[0] = t[v >> 24], o[1] = t[v >> 16 & 255], o[2] = t[v >> 8 & 255], o[3] = t[v & 255];
            }
            continue;
        }
        const u8 *q = (const u8 *)px;
        for (int i = 0; i < 8; i++) {
            u32 v = q[i], c, d;
            if (n == 6)
                c = v >> 4 & 3, d = (v & 15) * 17;
            else
                c = v >> 6, d = (v & 63) << 2;  /* (HAM8: the held colour's low two bits stay) */
            u32 lo = n == 6 ? 0 : 3;
            if (!c)
                held = t[v];
            else {
                int sh = c == 1 ? 0 : c == 2 ? 16 : 8;
                held = (held & ~((255u ^ lo) << sh)) | d << sh;
            }
            *o++ = held;
        }
    }
}
/* (23.23) the colours of line y, from the screen's and what its user Copper list has set down to there: k how far the
 * list is taken, t the table (the screen's own without a list) */
static const u32 *line_colours(const struct zs *s, int y, u32 *k, u32 *t)
{
    if (!s->ncop)
        return s->argb;
    if (!*k)
        zl_copy(t, s->argb, 256 * 4);
    for (; *k < s->ncop && s->cop[*k].y <= y - s->ry; (*k)++) {
        const struct zcop *c = &s->cop[*k];
        t[c->reg] = 0xFF000000u | c->rgb;
        if (s->ehb && c->reg < 32)
            t[c->reg + 32] = 0xFF000000u | (c->rgb >> 1 & 0x7F7F7Fu);
    }
    return t;
}
#define LINEB (1536 + 16)               /* a line converted whole (HAM, a scroll off a byte): view_of's widest */
static void spr_draw(const struct zs *s, R r, u32 *pic);
static u32 *lineb;                      /* ... its pixels, then a line's colours, allocated at the first */
static void flush32(struct zs *s)       /* the changed part converted, then drawn at its size */
{
    static const u8 fmt[3] = { PIXF_LUT8, PIXF_RGB16, PIXF_RGB32 };
    R v = rect(s->rx, s->ry, s->rx + s->vw, s->ry + s->vh);
    R r = isect(isect(rect(s->dx0, s->dy0, s->dx1, s->dy1), v), srect(s));
    if (empty(r))
        return;
    u32 *pic = s->argb + 256;
    if (s->cx)
        goto send;
    u32 k = 0, *ct = lineb ? lineb + LINEB : 0;
    int off = s->rx & 7;                /* (scrolled off a byte: a line converted whole and moved) */
    if ((off || s->ham || s->ncop) && !lineb && (lineb = (u32 *)AllocVec((LINEB + 256) * 4, MEMF_PUBLIC)))
        ct = lineb + LINEB;
    if (!off && !s->ham && (ct || !s->ncop)) {
        int b0 = r.x0 >> 3, b1 = (r.x1 + 7) >> 3, last = (s->rx + s->vw) >> 3;
        int tail = b1 > last;           /* (a width that is no whole byte: its last pixels by themselves) */
        for (int y = r.y0; y < r.y1; y++) {
            u32 *o = pic + (u32)(y - s->ry) * s->vw, end[8];
            const u32 *t = line_colours(s, y, &k, ct);
            line32(s, t, y, b0, tail ? last : b1, o + (b0 * 8 - s->rx));
            if (tail) {
                line32(s, t, y, last, last + 1, end);
                for (int i = 0, x = last * 8 - s->rx; x < s->vw; x++, i++)
                    o[x] = end[i];
            }
        }
    } else if (lineb)
        for (int y = r.y0; y < r.y1; y++) {     /* a byte at a time through a line of its own: HAM's from the part's left edge, as the chips do */
            u32 *o = pic + (u32)(y - s->ry) * s->vw, *t = lineb;
            line32(s, line_colours(s, y, &k, ct), y, s->rx >> 3, (s->rx + s->vw + 7) >> 3, t);
            for (int x = 0; x < s->vw; x++)
                o[x] = t[off + x];
        }
    spr_draw(s, r, pic);
send:;
    struct dpypixels q;
    zero(&q, sizeof q);
    q.size = sizeof q, q.format = PIXF_ARGB32, q.scale = 1;
    q.data = (u32)pic, q.bpr = (unsigned short)(s->vw * 4), q.w = s->vw, q.h = s->vh;
    if (s->cx)
        q.format = fmt[s->cx & 3], q.data = s->pp[0] + (u32)s->ry * s->bpr + (u32)s->rx * s->px / 8, q.bpr = s->bpr,
        q.pal = (s->cx & 3) == CX_LUT8 ? (u32)cx()->pal(slot(s)) : 0;
    q.dx = s->gx, q.dy = s->gy, q.dw = s->gw, q.dh = s->gh;
    int x0 = (int)((u32)(r.x0 - s->rx) * s->gw / s->vw), y0 = (int)((u32)(r.y0 - s->ry) * s->gh / s->vh);
    int x1 = (int)(((u32)(r.x1 - s->rx) * s->gw + s->vw - 1) / s->vw), y1 = (int)(((u32)(r.y1 - s->ry) * s->gh + s->vh - 1) / s->vh);
    q.cx = (short)(s->gx + x0), q.cy = (short)(s->gy + y0);
    q.cw = (unsigned short)(x1 - x0), q.ch = (unsigned short)(y1 - y0);
    int e = rt->dpy(DPY_PIXELS, (u32)(wfull(s) ? s->ovl : s->fwin), (u32)&q, 0, 0);
    static u8 said;
    if (e < 0 && !said++)
        say("the desktop refused the screen's picture");
}
/* the fallback's changed rectangle into the desktop's pens (its own canvas of the window's size, as displayd's
 * DPY_CANVAS wants a whole canvas), then sent band by band */
static void win_flush(struct zs *s)
{
    if (s->mode != 2 || !s->fwin)
        return;
    if (s->recol) {
        s->recol = 0;
        remap(s, 0);
    }
    if (!s->isdirty)
        return;
    s->isdirty = 0;
    if (s->deep) {
        flush32(s);
        return;
    }
    R r = isect(rect(s->dx0, s->dy0, s->dx1, s->dy1), rect(0, 0, s->dw, s->dh));
    if (empty(r))
        return;
    int w0 = r.x0 >> 4, w1 = (r.x1 + 15) >> 4, dd = s->ddepth;
    u32 row = (u32)(s->dw + 15) / 16 * 2, ps = row * s->dh;
    struct penmap pm;
    const u8 *ln[8];
    pens_set(&pm, s->depth, dd, s->map);
    for (int y = r.y0; y < r.y1; y++) {
        for (int k = 0; k < s->depth; k++)
            ln[k] = plane(s, k) + (u32)y * s->bpr + (u32)w0 * 2;
        pens_line(&pm, s->band + (u32)y * row + (u32)w0 * 2, ps, ln, (u32)(w1 - w0) * 2);
    }
    u32 wb = (u32)(w1 - w0) * 2, band = DPYCANVAS_BAND / (wb * (u32)dd);
    if (!band)
        band = 1;
    for (int y0 = r.y0; y0 < r.y1; y0 += (int)band) {
        int h = r.y1 - y0 < (int)band ? r.y1 - y0 : (int)band;
        struct dpycanvas c = { sizeof c, (unsigned)s->band, ps, (unsigned short)row, (unsigned short)dd, r.x0, (short)y0,
                               (unsigned short)(r.x1 - r.x0), (unsigned short)h };
        int e = rt->dpy(DPY_CANVAS, (u32)s->fwin, (u32)&c, 0, 0);
        if (e < 0) {
            static u8 said;
            if (!said++)
                say("the desktop refused the screen's picture");
            return;
        }
    }
}

/* ---- screens in IntuitionBase's list (the front one first; the Workbench's, the public screen, last) ---- */
static struct zs *front_scr;            /* the guest's custom screen in front (or last in front), or 0 */
static void relink(void)
{
    u8 *wb = rt->wb(), *first = 0, **link = &first;
    struct zs *o[NSCR];
    int n = 0;
    if (front_scr && front_scr->used)
        o[n++] = front_scr;
    for (int i = 0; i < NSCR; i++)
        if (scrs[i] && scrs[i] != front_scr)
            o[n++] = scrs[i];
    for (int i = 0; i < n; i++) {
        *link = o[i]->sc;
        link = (u8 **)(o[i]->sc + SC_NextScreen);
    }
    *link = wb;
    if (wb)
        P32(wb, SC_NextScreen) = 0;
    P32(rt->intui, IB_FirstScreen) = (u32)first;
    P32(rt->intui, IB_ActiveScreen) = (u32)(infront && d55 ? d55->sc : front_scr && front_scr->mode == 2 ? front_scr->sc : wb);
}

static u32 c12(u16 v);
/* ---- hardware sprites (23.23): SimpleSprites (posctldata 0, height 4, x 6, y 8, num 10; the NDK's graphics/sprite.h),
 * 16 lores pixels wide in the colours 16 on (each pair three of its own), drawn over a deep desktop window's picture. A
 * screen of the display's own does not show them: said once ---- */
#define NSPR (8 + ZGELS_VS)              /* the hardware's, then zgels.library's VSprites (23.24: their words and colours) */
static struct zspr { u8 *ss; struct zs *s; s16 x, y; u16 h; const u16 *img, *col; } sprs[NSPR];
static u8 sprs_taken = 1, spr_sys = 1;  /* (0 is the mouse pointer's until FreeSprite(0), as on 3.1 and 3.2) */
static R spr_rect(const struct zspr *p) /* where it is on the BitMap */
{
    int w = 16 << (p->s->super ? 2 : p->s->hires ? 1 : 0), x = p->x + p->s->rx, y = p->y + p->s->ry;
    return rect(x, y, x + w, y + (p->h << (p->s->lace ? 1 : 0)));
}
static void spr_mark(struct zs *s)
{
    for (int i = 0; i < NSPR; i++)
        if (sprs[i].s == s)
            mark(s, isect(spr_rect(&sprs[i]), srect(s)));
}
static void spr_draw(const struct zs *s, R r, u32 *pic)        /* those over the lines of r, the lower numbers in front */
{
    int sx = s->super ? 2 : s->hires ? 1 : 0, sy = s->lace ? 1 : 0;
    for (int i = NSPR - 1; i >= 0; i--) {
        const struct zspr *p = &sprs[i];
        if (p->s != s)
            continue;
        const u16 *d = p->img ? p->img - 2 : p->ss ? (const u16 *)P32(p->ss, 0) : 0;
        if (!d || ((u32)d & 1))
            continue;
        for (int y = p->y < r.y0 - s->ry ? r.y0 - s->ry : p->y; y < p->y + (p->h << sy) && y < r.y1 - s->ry; y++) {
            const u16 *q = d + 2 + 2 * ((y - p->y) >> sy);
            for (int k = 0; k < 16 << sx; k++) {
                int b = 15 - (k >> sx), c = (q[0] >> b & 1) | (q[1] >> b & 1) << 1, x = p->x + k;
                if (c && x >= 0 && x < s->vw)
                    pic[y * s->vw + x] = 0xFF000000u | (p->col ? c12(p->col[c - 1]) : s->pal[16 + (i >> 1) * 4 + c]);
            }
        }
    }
}
/* GetSprite(ss a0, num d0) (-408), FreeSprite(num d0) (-414), ChangeSprite(vp a0, ss a1, data a2) (-420), MoveSprite(vp
 * a0, ss a1, x d0, y d1) (-426): the place in the ViewPort's own pixels; vp 0, the View: the screen in front */
s32 c_GetSprite(u8 *ss, s16 num)
{
    s32 n = num;
    if (n < 0)
        for (n = 0; n < 8 && (sprs_taken >> n & 1); n++) ;
    if (n > 7 || (sprs_taken >> n & 1))
        n = -1;
    if (ss)
        P16(ss, 10) = (u16)n;
    if (n >= 0)
        sprs_taken |= (u8)(1u << n), sprs[n].s = 0, sprs[n].ss = 0;
    return n;
}
static void spr_off(struct zspr *p)
{
    struct zs *s = p->s;
    R r;
    if (!s)
        return;
    r = spr_rect(p), p->s = 0;
    mark(s, isect(r, srect(s)));
}
void c_FreeSprite(s16 n)
{
    if (!n)
        spr_sys = 0;
    if (n >= 0 && n < 8)
        spr_off(&sprs[n]), sprs_taken &= (u8)~(1u << n);
}
static void spr_said(const struct zs *s)
{
    static u8 said;
    if ((!s->deep || s->cx) && !said++)
        say("its hardware sprites are not shown on this screen (they are in a window of Zenith's)");
}
/* zgels.library's VSprites (gels.h: y 22, x 24, height 26, ImageData 36, SprColors 48): lores pixels of the screen */
static void c_vsprites(u8 *vp, u8 **v, u32 n)
{
    struct zs *s = vp ? of_vpcm(vp) : front_scr;
    if (!s)
        return;
    for (u32 i = 0; i < ZGELS_VS; i++)
        if (sprs[8 + i].s == s)
            spr_off(&sprs[8 + i]);
    for (u32 i = 0, k = 8; i < n && k < NSPR; k++)
        if (!sprs[k].s) {
            const u8 *q = v[i++];
            if (!P32(q, 36) || !P32(q, 48))
                continue;
            spr_said(s);
            sprs[k] = (struct zspr){ 0, s, (s16)((s16)P16(q, 24) << (s->super ? 2 : s->hires ? 1 : 0)),
                                     (s16)((s16)P16(q, 22) << (s->lace ? 1 : 0)), P16(q, 26), (const u16 *)P32(q, 36), (const u16 *)P32(q, 48) };
            mark(s, isect(spr_rect(&sprs[k]), srect(s)));
        }
}
void c_MoveSprite(u8 *vp, u8 *ss, s16 x, s16 y)
{
    if (!ss)
        return;
    P16(ss, 6) = (u16)x, P16(ss, 8) = (u16)y;
    u32 n = P16(ss, 10);
    struct zs *s = vp ? of_vpcm(vp) : front_scr;
    if ((!n && spr_sys) || n > 7 || !(sprs_taken >> n & 1))
        return;
    struct zspr *p = &sprs[n];
    spr_off(p);
    if (!s || !P32(ss, 0))
        return;
    spr_said(s);
    *p = (struct zspr){ ss, s, x, y, P16(ss, 4), 0, 0 };
    mark(s, isect(spr_rect(p), srect(s)));
}
void c_ChangeSprite(u8 *vp, u8 *ss, u32 data)
{
    if (!ss)
        return;
    P32(ss, 0) = data;
    c_MoveSprite(vp, ss, (s16)P16(ss, 6), (s16)P16(ss, 8));
}

/* ---- the colours ---- */
static u32 rgb24(u32 r, u32 g, u32 b) { return (r >> 24) << 16 | (g >> 24) << 8 | b >> 24; }
static void pal_set(struct zs *s, int first, int n)    /* s->pal[first..] changed: shown */
{
    if (n <= 0)
        return;
    for (int i = first; i < first + n; i++)
        col4(s, i, &s->ctab[i]);
    if (s->cx && s->mode == 2 && (s->cx & 3) != CX_LUT8) {      /* (what is drawn next has the new colours; what is there keeps its own) */
        remap(s, 0);
        return;
    }
    if (s->mode == 1 && d55 == s) {     /* (the server has the screen's own colours, no more) */
        int m = first + n > s->ncol ? s->ncol - first : n;
        if (m > 0)
            rt->dpy(DPY_SCR_SET, SS_PALETTE, (u32)first | (u32)m << 16, (u32)&s->pal[first], 0);
    } else if (s->mode == 2)
        s->recol = 1;                   /* (what it changes is looked for once, before the next picture: a program that
                                         * sets 256 colours one at a time had the whole screen searched 256 times) */
    if (first + n > 16)
        spr_mark(s);
    if (first <= 19 && first + n > 17 && s->active && s->active->ptr)
        show_ptr(s);                    /* (21.3: the pointer's colours) */
}
/* a screen's colours read or set: first, n of them, 3 longs each (32-bit components) */
static int c_colours(u8 *vpcm, u32 first, u32 n, u32 *rgb, int set)
{
    struct zs *s = of_vpcm(vpcm);
    if (!s)
        return -1;
    u32 have = s->ncol < 32 ? 32 : (u32)s->ncol;        /* (a ColorMap has 32 at least: the sprites', 23.23) */
    if (first >= have || !rgb)
        return (int)have;
    if (n > have - first)
        n = have - first;
    int same = 1;                       /* (the colours it has already, loaded again: nothing to show) */
    for (u32 i = 0; i < n; i++, rgb += 3) {
        u32 c = s->pal[first + i];
        if (set)
            same &= c == (s->pal[first + i] = rgb24(rgb[0], rgb[1], rgb[2]));
        else
            rgb[0] = (c >> 16 & 255) * 0x01010101u, rgb[1] = (c >> 8 & 255) * 0x01010101u, rgb[2] = (c & 255) * 0x01010101u;
    }
    if (set && !same)
        pal_set(s, (int)first, (int)n);
    return (int)have;
}
static u32 c12(u16 v) { return (u32)(v >> 8 & 15) * 0x110000u | (u32)(v >> 4 & 15) * 0x1100u | (u32)(v & 15) * 0x11u; }

/* ---- OpenScreenTagList (20.5) ---- */
#define OSERR_NOMONITOR 1
#define OSERR_NOCHIPS 2
#define OSERR_NOMEM 3
#define OSERR_NOCHIPMEM 4
#define OSERR_PUBNOTUNIQUE 5
#define OSERR_UNKNOWNMODE 6
/* utility's NextTagItem for the tags we read: TAG_IGNORE/MORE/SKIP. A value without the top bit (TAG_USER) is no tag of
 * anyone's: the list has no end and this is what lies behind it (AS-Quadrille: the free memory's own words, then its
 * last screen's list), so it ends there */
static const u32 *nexttag(const u32 **tp)
{
    const u32 *t = *tp;
    for (int guard = 0; t && guard < 1000; guard++) {
        if (t[0] == 0 || (t[0] > 3 && !(t[0] >> 31)))
            return *tp = 0, (const u32 *)0;
        if (t[0] == 1) { t += 2; continue; }
        if (t[0] == 2) { t = (const u32 *)t[1]; continue; }
        if (t[0] == 3) { t += 2 + 2 * t[1]; continue; }
        *tp = t + 2;
        return t;
    }
    return *tp = 0, (const u32 *)0;
}
static void fontclose(struct zs *s)
{
    if (s->font) {
        u32 r[14] = { [A(1)] = (u32)s->font };
        G(-78, r);                      /* CloseFont */
        s->font = 0;
    }
}
static void debug_open(const struct zs *s, int n)
{
    if (!rt->debug)
        return;
    char m[120], *p = str(m, "screen ");
    p = num(p, (u32)n), p = str(p, " ");
    p = num(p, s->w), p = str(p, " x "), p = num(p, s->h), p = str(p, " depth "), p = num(p, s->bits);
    p = str(p, s->mode == 1 ? " (its own screen" : " (a desktop window");
    p = str(p, s->hires ? ", hires" : ", lores"), p = str(p, s->lace ? ", interlaced)" : ")");
    say(m);
}
static void lose_focus(struct zs *s, int out);
static int cx_slot(void)                /* a palette no other screen has (one each: NSCR); -1: the display takes no such picture */
{
    struct dpycaps c;
    int k = 0;
    zero(&c, sizeof c);
    c.size = sizeof c;
    if (rt->dpy(DPY_CAPS, (u32)&c, 0, 0, 0) < 0 || !(c.flags & DPYCAP_PIXFMT))
        return -1;
    for (int i = 0; i < NSCR; i++)
        if (scrs[i] && scrs[i]->cx && slot(scrs[i]) == k)
            k++, i = -1;
    return k < CX_DESK ? k : -1;
}
static u8 *c_open(const u8 *ns, const u32 *tags)
{
    int W = 0, H = 0, depth = 1, behind = 0, quiet = 0, showtitle = 1, like = 0, wantpub = 0, il = 0, i;
    u32 id = INVALID_ID, *err = 0, type = CUSTOMSCREEN, vmodes = 0;
    const char *title = 0, *pubname = 0;
    const u16 *pens = 0;
    const u8 *colors = 0, *bitmap = 0, *fta = 0;
    const u32 *colors32 = 0;
    u8 dpen = 0, bpen = 1;
    if (ns) {
        W = *(const s16 *)(ns + 4), H = *(const s16 *)(ns + 6), depth = *(const s16 *)(ns + 8);
        dpen = ns[10], bpen = ns[11];
        vmodes = *(const u16 *)(ns + 12);
        type = *(const u16 *)(ns + 14);
        title = (const char *)P32(ns, 20);
        fta = (const u8 *)P32(ns, 16);  /* NewScreen's Font */
        if (type & CUSTOMBITMAP)
            bitmap = (const u8 *)P32(ns, 28);
        if (type & 0x1000)              /* NS_EXTENDED: ExtNewScreen's tags at 32 */
            tags = tags ? tags : (const u32 *)P32(ns, 32);
        behind = (type & SCREENBEHIND) != 0, quiet = (type & SCREENQUIET) != 0;
    }
    for (const u32 *l = tags, *t; (t = nexttag(&l));)  /* SA_LikeWorkbench first: the others override it */
        if (t[0] == SA(0x27) && t[1])
            like = 1;
    if (like) {
        u16 wh[2], dp[16];
        int dd = rt->desk(wh, dp);
        W = wh[0], H = wh[1], depth = dd > 0 ? dd : 3, id = HIRES_KEY | (wh[1] > 300 ? LACE_BIT : 0);
    }
    for (const u32 *l = tags, *t; (t = nexttag(&l));) {
        u32 d = t[1];
        switch (t[0]) {
        case SA(0x03): W = (s32)d; break;
        case SA(0x04): H = (s32)d; break;
        case SA(0x05): depth = (s32)d; break;
        case SA(0x06): dpen = (u8)d; break;
        case SA(0x07): bpen = (u8)d; break;
        case SA(0x08): title = (const char *)d; break;
        case SA(0x0B): fta = (const u8 *)d; break;                 /* SA_Font (21.5) */
        case SA(0x09): colors = (const u8 *)d; break;
        case SA(0x0A): err = (u32 *)d; break;
        case SA(0x0D): type = (type & ~0xFu) | (d & 0xF); break;
        case SA(0x0E): bitmap = (const u8 *)d; break;
        case SA(0x0F): pubname = (const char *)d, wantpub = d != 0; break;
        case SA(0x12): id = d; break;
        case SA(0x16): showtitle = d != 0; break;
        case SA(0x17): behind = d != 0; break;
        case SA(0x18): quiet = d != 0; break;
        case SA(0x1A): pens = (const u16 *)d; break;
        case SA(0x22): il = d != 0; break;                          /* SA_Interleaved */
        case SA(0x23): colors32 = (const u32 *)d; break;
        default: break;
        }
    }
    if (err)
        *err = 0;
    /* the mode: SA_DisplayID, else NewScreen's ViewModes (lores by default, as AmigaOS without a DisplayID) */
    if (id == INVALID_ID)
        id = (vmodes & 0x8000 ? HIRES_KEY : 0) | (vmodes & 4 ? LACE_BIT : 0) | (vmodes & 0x800 ? HAM_KEY : 0) |
             (vmodes & 0x80 ? EHB_KEY : 0);
    int cw = 0, ch = 0, cf = cx() ? cx()->mode(id, &cw, &ch) : -1;       /* (D137: a graphics card's mode) */
    if (bitmap && cx() && cx_fmt(bitmap))      /* (on a BitMap of that kind: its format, whatever the mode) */
        cf = cx_fmt(bitmap) - 1;
    else if (bitmap)
        cf = -1;
    if (cf >= 0 && cx_slot() < 0)
        cf = -1;
    if (cf >= 0) {
        if (W <= 0 || W > 4096) W = cw ? cw : 640;
        if (H <= 0 || H > 4096) H = ch ? ch : 480;
        depth = 8, il = 0;
    }
    u32 mon = id & MONITOR_MASK, key = cf >= 0 ? HIRES_KEY : id & ~MONITOR_MASK;
    int pal = (conminfo & CONM_PAL) || !(conminfo & CONM_NTSC);
    if (mon == NTSC_MONITOR) pal = 0;
    if (mon == PAL_MONITOR) pal = 1;
    int known = mon == 0 || mon == NTSC_MONITOR || mon == PAL_MONITOR;
    int super = (key & SUPER_KEY) == SUPER_KEY, hires = (key & HIRES_KEY) != 0, lace = (key & LACE_BIT) != 0;
    int ham = (key & HAM_KEY) != 0, ehb = (key & EHB_KEY) != 0 && !ham;
    int multi = mon == 0x00031000 || mon == 0x00061000 || mon == 0x00081000, twice = !known && (key & 1) && lace;
    int lines = multi ? 240 : pal ? 256 : 200;
    if (W <= 0 || W > 4096)              /* STDSCREENWIDTH (-1), or nothing asked: the mode's own */
        W = (super ? 1280 : hires ? 640 : 320) >> multi;
    if (H <= 0 || H > 4096)
        H = lines << lace << twice;
    if (depth < 1) depth = 1;
    if (depth > 8) depth = 8;
    if (ham && depth != 6 && depth != 8) depth = 6;
    if (ehb) depth = 6;
    if (wantpub) {
        int len = 0;
        while (pubname[len] && len <= MAXPUB) len++;
        for (i = 0; i < NSCR; i++)
            if (scrs[i] && scrs[i]->ispub && streq(scrs[i]->pubname, pubname))
                len = MAXPUB + 1;
        if (len > MAXPUB || !len) {
            if (err) *err = OSERR_PUBNOTUNIQUE;
            return 0;
        }
    }
    struct zs *s = 0;
    int n;
    for (n = 0; n < NSCR && scrs[n]; n++)
        ;
    if (n == NSCR || !(s = (struct zs *)AllocVec(sizeof *s, MEMF_PUBLIC | MEMF_CLEAR))) {
        say("more than 4 screens of its own: refused");
        if (err) *err = OSERR_NOMEM;
        return 0;
    }
    zero(s, sizeof *s);
    s->w = (u16)W, s->h = (u16)H, s->depth = (u16)depth;
    s->super = (u8)super, s->multi = (u8)multi, s->twice = (u8)twice;
    s->hires = (u8)(hires || super), s->lace = (u8)lace, s->ham = (u8)ham, s->ehb = (u8)ehb;
    s->quiet = (u8)quiet, s->showtitle = (u8)showtitle;
    s->modeid = (known ? (mon ? mon : (pal ? PAL_MONITOR : NTSC_MONITOR)) : mon) | key;
    if (cf >= 0) {
        s->cx = CX_PAD(cf, cx_slot()), s->bits = CX_DEPTH(cf), s->px = (u16)(8 << cf);
        s->depth = 1, s->lace = 1, s->modeid = id;
    } else
        s->bits = s->depth, s->px = 1;
    s->ncol = ham ? (depth == 8 ? 64 : 16) : ehb ? 32 : 1 << depth;
    /* how it is shown: displayd's own screen where it can (20.2), else the desktop window */
    u16 dwh[2], dcol[16];
    int full = known && !super && !bitmap && cf < 0 && !(rt->desk(dwh, dcol) > 0 && deep_server());    /* (22.8: a graphics
                                         * card's screen is never asked for one of the chips', nor chip RAM taken) */
    s->showw = (u16)(hires ? 640 : 320);
    s->showh = (u16)(H < (lines << lace << twice) ? H : lines << lace << twice);
    if (lace)
        s->showh &= (u16)~1u;
    u32 bpw = (u32)(W > s->showw ? W : s->showw);
    s->bpr = (u16)((bpw + 63) / 64 * 8);  /* (AGA's 64-bit fetch: a multiple of 8 bytes) */
    if (full && W < s->showw)           /* (21.5) narrower: centred on a 16-pixel step, pen 0 at the sides */
        s->xoff = (u16)((s->showw - W) / 2 / 16 * 2);
    else if (full && W > s->showw) {    /* wider: its left part shown, RxOffset scrolls it (D55's DPYSF_SCROLL: a
                                         * fetch unit more on the left of every line, BPLCON1 for the rest) */
        u32 unit = conminfo & CONMI_AGA ? 8 : 2;
        s->xoff = (u16)unit, s->hscroll = 1;
        s->bpr = (u16)((unit + ((u32)W + 15) / 16 * 2 + unit + 7) / 8 * 8);
    }
    if (cf >= 0)
        s->bpr = (u16)((((u32)W << cf) + 7) & ~7u), depth = 1;
    s->psize = s->pstride = (u32)s->bpr * (u32)H;
    if (il && !bitmap && depth > 1)
        s->il = 1, s->pstride = s->bpr, s->bpr = (u16)(s->bpr * depth);
    /* (21.5) the screen's font: SA_Font's when it is in memory (OpenFont), else topaz 8; the bar its height + 2 */
    if (fta) {
        u32 fr[14] = { [A(0)] = (u32)fta };
        s->font = (u8 *)G(-72, fr);
    }
    s->barh = (u8)(s->font ? P16(s->font, 20) + 2 : BAR);
    if (s->barh < 6 || s->barh > 40)
        s->barh = BAR;
    /* one block: the Screen, its TextAttr, DrawInfo and pens, ColorMap and its table, RasInfo, the two RastPorts and
     * the bar's BitMap */
    u32 msize = SC_SIZEOF + 2 + 8 + DRI_SIZEOF + 2 + 28 + CM_SIZEOF + 512 + 12 + 2 * RP_SIZEOF + 2 * BM_SIZEOF + 16;
    u8 *m = (u8 *)AllocVec(msize, MEMF_PUBLIC | MEMF_CLEAR);
    if (!m) {
        fontclose(s);
        FreeVec(s);
        if (err) *err = OSERR_NOMEM;
        return 0;
    }
    u8 *sc = m, *ta = sc + SC_SIZEOF + 2, *dri = ta + 8, *pn = dri + DRI_SIZEOF + 2, *cm = pn + 28,
       *ctab = cm + CM_SIZEOF, *ri = ctab + 512, *barrp = ri + 12, *scrrp = barrp + RP_SIZEOF,
       *barbm = scrrp + RP_SIZEOF, *scrbm = barbm + BM_SIZEOF;
    s->mem = m, s->memsize = msize, s->sc = sc, s->dri = dri, s->pens = (u16 *)pn, s->ctab = (u16 *)ctab;
    s->barrp = quiet ? 0 : barrp, s->scrrp = scrrp;
    /* the planes: a chip region of their own for displayd (its CON_HOLD), or any memory for the fallback */
    u32 bytes = s->psize * (u32)depth;
    if (bitmap) {                       /* the program's own BitMap (SA_BitMap, CUSTOMBITMAP): the fallback shows it */
        s->planes = P32(bitmap, BM_Planes);
        s->bpr = P16(bitmap, BM_BytesPerRow);
        s->pstride = s->psize = (u32)s->bpr * (u32)H;   /* (of a buffer the library makes) */
        for (i = 0; i < depth; i++)     /* (22.8: anywhere, one plane apart from another) */
            if (!P32(bitmap, BM_Planes + 4 * i))
                break;
        if (i < depth || !s->planes || (s->bpr & 1) || P8(bitmap, BM_Depth) < depth || P16(bitmap, BM_Rows) < H ||
            (u32)s->bpr * 8 < (u32)W * s->px) {
            say("a screen on a BitMap of its own smaller than the screen, or without all its planes: refused");
            fontclose(s), FreeVec(m), FreeVec(s);
            if (err) *err = OSERR_NOMEM;
            return 0;
        }
        if (s->cx)
            P16(bitmap, 6) = s->cx;     /* (its pens are the screen's) */
    } else if (full && (s->planes = rt->chip(bytes + s->xoff, &s->base, &s->rsize)) && !(s->base & 7))
        s->planes += s->xoff;           /* (the BitMap's origin: past the left margin, 21.5; the region a margin longer,
                                         * as a row drawn to BytesPerRow ends xoff bytes on) */
    else {
        if (s->planes)
            rt->chipfree(s->planes, bytes + s->xoff), s->planes = 0;
        full = 0;
        s->xoff = 0, s->hscroll = 0;
        if (!(s->planes = AllocVec(bytes, MEMF_PUBLIC | MEMF_CLEAR))) {
            fontclose(s), FreeVec(m), FreeVec(s);
            if (err) *err = OSERR_NOMEM;
            return 0;
        }
    }
    /* the palette: the defaults, the pointer's colours (17-19), then SA_Colors and SA_Colors32 */
    for (i = 0; i < 256; i++)
        s->pal[i] = c12((u16)def_scr((unsigned)i));
    for (int k = 0; colors && k < 256; k++, colors += 8) {     /* ColorSpec: index, r, g, b (4 bits), -1 ends */
        s16 ix = *(const s16 *)colors;
        if (ix < 0)
            break;
        if (ix < 256)
            s->pal[ix] = c12((u16)((P16(colors, 2) & 15) << 8 | (P16(colors, 4) & 15) << 4 | (P16(colors, 6) & 15)));
    }
    for (int k = 0; colors32 && *colors32 && k < 256; k++) {   /* LoadRGB32's table */
        u32 cnt = *colors32 >> 16, first = *colors32 & 0xFFFF;
        if (cnt > 256 || first + cnt > 256)
            break;
        for (u32 c = 0; c < cnt; c++)
            s->pal[first + c] = rgb24(colors32[1 + 3 * c], colors32[2 + 3 * c], colors32[3 + 3 * c]);
        colors32 += 1 + 3 * cnt;
    }
    /* the pens: SA_Pens (~0 ends; missing ones the new look's), else the old look's (DRIF_NEWLOOK off) */
    static const u16 newlook[13] = { 0, 1, 1, 2, 1, 3, 1, 0, 2, 1, 2, 1, 1 };
    u16 *pp = s->pens;
    for (i = 0; i < 13; i++)
        pp[i] = newlook[i];
    if (pens || like)
        for (i = 0; pens && i < 13 && pens[i] != 0xFFFF; i++)
            pp[i] = (u16)(pens[i] & 255);
    else {      /* the old look (measured on 3.1, 15 pairs): lines, fills and texts in BlockPen, the texts on a fill in
                 * DetailPen; a BlockPen of 0 changes places with DetailPen, and two equal pens count as 0 and 1 */
        static const u8 old[13] = { 0, 1, 1, 1, 1, 1, 0, 0, 1, 0, 1, 1, 1 };
        u16 line = dpen == bpen ? 1 : bpen ? bpen : dpen, on = dpen == bpen || !bpen ? 0 : dpen;
        for (i = 0; i < 13; i++)
            pp[i] = i == P_BACK ? 0 : old[i] ? line : on;
        pp[P_DETAIL] = dpen, pp[P_BLOCK] = bpen;
    }
    pp[13] = 0xFFFF;
    P16(dri, 0) = 3, P16(dri, 2) = 13, P32(dri, 4) = (u32)pp, P32(dri, 8) = P32(rt->gfx, GB_DefaultFont);
    P16(dri, 12) = s->bits, P16(dri, 14) = (u16)(s->hires ? 22 : 44), P16(dri, 16) = (u16)(s->lace ? 22 : 44);
    P32(dri, 18) = pens || like ? 1 : 0;        /* DRIF_NEWLOOK */
    P32(dri, 30) = (u32)sc;             /* dri_Screen (version 3, AmigaOS 3.2) */
    /* the Screen */
    P32(ta, 0) = (u32)"topaz.font", P16(ta, 4) = 8;
    if (s->font)                        /* (its name is the font's own: it stays open with the screen) */
        P32(ta, 0) = P32(s->font, 10), P16(ta, 4) = P16(s->font, 20), P8(ta, 6) = P8(s->font, 22), P8(ta, 7) = P8(s->font, 23);
    P16(sc, SC_Width) = (u16)W, P16(sc, SC_Height) = (u16)H;
    P16(sc, SC_Flags) = (u16)((type & 0xF ? type & 0xF : CUSTOMSCREEN) | (showtitle ? SHOWTITLE : 0) |
                              (behind ? SCREENBEHIND : 0) | (quiet ? SCREENQUIET : 0) | (bitmap ? CUSTOMBITMAP : 0));
    P32(sc, SC_Title) = P32(sc, SC_DefaultTitle) = (u32)title;
    P8(sc, SC_BarHeight) = s->barh, P8(sc, 31) = 1, P8(sc, 32) = 5, P8(sc, 33) = 2, P8(sc, 34) = 4;   /* Bar/Menu V/HBorder */
    P8(sc, 35) = 2, P8(sc, 36) = 4, P8(sc, 37) = 4, P8(sc, 38) = 2;        /* WBorTop, Left, Right, Bottom */
    P32(sc, SC_Font) = (u32)ta;
    u8 *vp = sc + SC_ViewPort;
    P32(vp, VP_ColorMap) = (u32)cm, P16(vp, VP_DWidth) = (u16)W, P16(vp, VP_DHeight) = (u16)H;
    P16(vp, VP_Modes) = (u16)((s->hires ? 0x8000 : 0) | (lace ? 4 : 0) | (ham ? 0x800 : 0) | (ehb ? 0x80 : 0));
    P32(vp, VP_RasInfo) = (u32)ri;
    P8(cm, 1) = 2, P16(cm, 2) = (u16)s->ncol, P32(cm, 4) = (u32)ctab, P32(cm, 20) = (u32)vp, P32(cm, 36) = s->modeid;
    for (i = 0; i < s->ncol; i++)
        col4(s, i, &s->ctab[i]);
    u8 *bm = sc + SC_BitMap;
    P16(bm, BM_BytesPerRow) = s->bpr, P16(bm, BM_Rows) = (u16)H, P8(bm, BM_Depth) = (u8)s->bits, P16(bm, 6) = s->cx;
    for (i = 0; i < depth; i++)
        P32(bm, BM_Planes + 4 * i) = s->pp[i] = bitmap ? P32(bitmap, BM_Planes + 4 * i) : s->planes + (u32)i * s->pstride;
    P32(ri, 4) = (u32)bm;
    InitRastPort(sc + SC_RastPort);
    P32(sc + SC_RastPort, RP_BitMap) = (u32)bm;
    if (s->font) {                      /* (the screen's RastPort and DrawInfo carry its font: windows' titles, 21.5) */
        SetFont(sc + SC_RastPort, s->font);
        P32(dri, 8) = (u32)s->font;
    }
    P8(sc, SC_DetailPen) = dpen, P8(sc, SC_BlockPen) = bpen;
    InitRastPort(scrrp);                /* (its own BitMap: the installed buffer's planes, 21.1) */
    zl_copy(scrbm, bm, BM_SIZEOF);
    P32(scrrp, RP_BitMap) = (u32)scrbm;
    s->scrbm = scrbm, s->curbm = bm, s->rasbm = (u32)bm;
    s->p0 = s->planes - s->xoff, s->slotsz = (bytes + s->xoff + 7) & ~7u, s->nslot = 1;
    if (wantpub) {                      /* private until PubScreenStatus */
        for (i = 0; pubname[i] && i < MAXPUB; i++)
            s->pubname[i] = pubname[i];
        s->ispub = 1, s->priv = 1;
        P16(sc, SC_Flags) = (u16)((P16(sc, SC_Flags) & ~0xFu) | PUBLICSCREEN);
    }
    s->used = 1;
    /* the bar's canvas, a layer at the top (20.4) */
    if (!quiet) {
        u32 bbpr = s->cx ? ((u32)W * s->px / 8 + 3) & ~3u : (u32)(W + 15) / 16 * 2, bps = bbpr * (s->barh + 1);
        u8 *bp = (u8 *)AllocVec(bps * (u32)depth, MEMF_PUBLIC | MEMF_CLEAR);
        if (bp) {
            s->bar.s = s, s->bar.isbar = 1, s->bar.w = (u16)W, s->bar.h = s->barh + 1;
            s->bar.c.planes = (u32)bp, s->bar.c.pstride = bps, s->bar.c.bpr = (u16)bbpr, s->bar.c.depth = s->bits;
            s->bar.c.w = (u16)W, s->bar.c.h = s->barh + 1;
            P16(barbm, BM_BytesPerRow) = (u16)bbpr, P16(barbm, BM_Rows) = s->barh + 1, P8(barbm, BM_Depth) = (u8)s->bits, P16(barbm, 6) = s->cx;
            for (i = 0; i < depth; i++)
                P32(barbm, BM_Planes + 4 * i) = (u32)bp + (u32)i * bps;
            InitRastPort(barrp);
            P32(barrp, RP_BitMap) = (u32)barbm;
            if (s->font)
                SetFont(barrp, s->font);
        } else
            s->barrp = 0, s->quiet = 1;
    }
    /* shown */
    int r = -1;
    if (full && way != ZSW_WINDOW) {
        struct zs *old = 0;
        int oldfront = infront;
        if (d55 && !behind)             /* one screen a client: the one in front now goes (its planes kept) */
            old = d55, d55_close();
        if (!d55)
            r = d55_open(s, !behind);
        else
            r = 0;                      /* (opened behind another: shown at its ScreenToFront) */
        if (old && r < 0 && d55_open(old, oldfront) < 0)
            old = 0;                    /* (refused: the old one shown again; its active window keeps the keys) */
        else if (old && r >= 0)
            lose_focus(old, 1);
        if (r < 0) {                    /* refused (a graphics card, a mode the chips lack, four open): the window */
            char msg[100], *p = str(msg, "displayd refused a screen of its own (");
            p = str(p, r == -ENODEV ? "a graphics card, or a mode the chips lack" : r == -ENOMEM ? "no chip RAM for it" :
                       r == -ENOSPC ? "four screens open" : "an error");
            str(p, "): it is shown in a desktop window");
            say(msg);
        } else
            s->mode = 1;
    }
    if (s->mode != 1) {
        if ((r = win_open(s, !behind)) < 0) {
            say("the screen cannot be shown: no desktop");
            if (s->base)
                rt->chipfree(s->p0, s->slotsz);
            else if (!bitmap)
                FreeVec((void *)s->planes);
            if (s->bar.c.planes)
                FreeVec((void *)s->bar.c.planes);
            fontclose(s), FreeVec(m), FreeVec(s);
            if (err) *err = OSERR_NOMONITOR;
            return 0;
        }
        s->mode = 2;
    }
    scrs[n] = s;
    if (!behind)
        front_scr = s;
    relink();
    debug_open(s, (u32)n);
    bar_draw(s);
    mark(s, srect(s));
    return sc;
}

/* ---- in front and behind (20.4): the guest's front custom screen is displayd's; the Workbench is the desktop ---- */
static void tell(struct zw *w, int type, int code, int arg, int x, int y, u16 qual);
static void lose_focus(struct zs *s, int out)  /* the screen behind (out 1) or in front again: its active window told */
{
    if (s && s->active)
        tell(s->active, EV_FOCUS, 0, !out, 0, 0, 0);
}
static void c_front(u8 *sc, int back)
{
    struct zs *s = of_screen(sc);
    if (!sc) {                          /* the Workbench: to the front, the desktop in front; to the back, the guest's */
        s = d55 ? d55 : front_scr;
        if (!s)
            return;
        back = !back;
    }
    if (!s)
        return;
    if (s->mode == 2) {
        if (fulls && (back || fulls != s))
            full_off();
        rt->dpy(DPY_WIN_SET, (u32)s->fwin, WS_STACK, (u32)back, 0);
        if (!back) {
            front_scr = s;
            if (way == ZSW_FULL)
                full_on(s);
        }
    } else if (back) {
        if (d55 == s && infront && rt->dpy(DPY_SCR_SET, SS_FRONT, 0, 0, 0) >= 0)
            infront = 0, lose_focus(s, 1);
    } else {
        if (d55 != s) {                 /* another screen of the guest's was displayd's: it goes, this one comes */
            lose_focus(d55, 1);
            d55_close();
            if (d55_open(s, 1) < 0) {
                say("displayd refused the screen at its ScreenToFront");
                return;
            }
            infront = 1;
        } else if (!infront && rt->dpy(DPY_SCR_SET, SS_FRONT, 1, 0, 0) >= 0)
            infront = 1;
        front_scr = s;
    }
    relink();
}

/* ---- the windows on a screen (the runtime's requests, 20.4) ---- */
static void tell(struct zw *w, int type, int code, int arg, int x, int y, u16 qual)
{
    struct dpyev e;
    zero(&e, sizeof e);
    e.type = (u8)type, e.code = (u8)code, e.arg = (u16)arg, e.qual = qual, e.win = (u16)w->id;
    e.x = (s16)x, e.y = (s16)y;
    rt->event(&e);
}
static void tell_size(struct zw *w)
{
    struct dpyev e;
    zero(&e, sizeof e);
    e.type = EV_RESIZE, e.win = (u16)w->id, e.w = w->w, e.h = w->h;
    rt->event(&e);
}
/* (21.3) the screen's pointer: its active window's own, in the screen's colours 17-19, or the desktop's */
static void show_ptr(struct zs *s)
{
    const struct dpyptr *p = s->active && s->active->ptr ? s->active->ptr : 0;
    if (p)
        for (int i = 0; i < 3; i++) {
            u16 c;
            col4(s, 17 + i, &c);
            ((struct dpyptr *)p)->colour[i] = c;
        }
    if (s->mode == 1 && d55 == s && !nopointer)
        rt->dpy(DPY_SCR_SET, SS_POINTER, (u32)p, 0, 0);
    else if (s->mode == 2 && s->fwin)
        rt->dpy(DPY_WIN_SET, (u32)(wfull(s) ? s->ovl : s->fwin), WS_POINTER, (u32)p, 0);
}
static void activate(struct zs *s, struct zw *w)
{
    if (s->active == w)
        return;
    static u32 turns;
    struct zw *old = s->active;
    s->active = w;
    if (w)
        w->turn = ++turns;
    if (old)
        tell(old, EV_FOCUS, 0, 0, 0, 0, 0);
    if (w)
        tell(w, EV_FOCUS, 0, 1, 0, 0, 0);
    bar_draw(s);                        /* (its screen title) */
    if ((old && old->ptr) || (w && w->ptr))
        show_ptr(s);
}
static int idx_of(struct zs *s, struct zw *w)
{
    for (int i = 0; i < s->nl; i++)
        if (s->L[i] == w)
            return i;
    return -1;
}
static void unstack(struct zs *s, struct zw *w)
{
    int i = idx_of(s, w);
    if (i < 0)
        return;
    for (; i + 1 < s->nl; i++)
        s->L[i] = s->L[i + 1];
    s->nl--;
}
static void stack_in(struct zs *s, struct zw *w, int back)  /* in front of its kind (backdrop or not), or behind */
{
    int nb = 0;
    while (nb < s->nl && s->L[nb]->backdrop)
        nb++;
    int at = w->backdrop ? (back ? 0 : nb) : (back ? nb : s->nl);
    for (int i = s->nl; i > at; i--)
        s->L[i] = s->L[i - 1];
    s->L[at] = w;
    s->nl++;
}
static void clamp_place(struct zw *w)   /* on the screen, as Intuition keeps windows */
{
    struct zs *s = w->s;
    if (w->w > s->w) w->w = s->w;
    if (w->h > s->h) w->h = s->h;
    if (w->x + w->w > s->w) w->x = (s16)(s->w - w->w);
    if (w->y + w->h > s->h) w->y = (s16)(s->h - w->h);
    if (w->x < 0) w->x = 0;
    if (w->y < 0) w->y = 0;
}
static int win_new(struct zs *s, struct dpywin *d, const struct zs_canvas *c)
{
    struct zw *w = 0;
    for (int i = 0; i < NZW && !w; i++)
        if (!wins[i].used)
            w = &wins[i];
    if (!w || s->nl >= NZW)
        return -ENOSPC;
    zero(w, sizeof *w);
    w->used = 1, w->s = s, w->id = ZS_WIN + (int)(w - wins);
    w->backdrop = d->kind == WK_DESKTOP;
    w->x = d->x < 0 ? 0 : d->x, w->y = d->y < 0 ? 0 : d->y, w->w = d->w, w->h = d->h;
    w->minw = d->minw, w->minh = d->minh, w->maxw = d->maxw, w->maxh = d->maxh;
    w->rmb = (d->flags & WF_RMB) != 0;
    w->c = *c;
    clamp_place(w);
    direct_off(s, 1);
    d->x = w->x, d->y = w->y, d->w = w->w, d->h = w->h;
    stack_in(s, w, 0);
    w->pend = 1;
    if (rt->debug) {
        char m[80], *p = str(m, "screen window ");
        p = num(p, (u32)w->id), p = str(p, " at "), p = num(p, (u32)w->x), p = str(p, ","), num(p, (u32)w->y);
        say(m);
    }
    return w->id;
}
static void win_activate_new(struct zw *w)     /* after the runtime knows its id: WFLG_ACTIVATE, or the first */
{
    struct zs *s = w->s;
    if (!s->active || (w->c.window && (P32(w->c.window, WD_Flags) & WFLG_ACTIVATE)))
        activate(s, w);
}
static void menu_abort(void);
static void drag_abort(void);
static struct zw *menu_win(void);
static struct zw *drag_win(void);
static void win_gone(struct zw *w)
{
    struct zs *s = w->s;
    if (menu_win() == w)
        menu_abort();
    if (drag_win() == w)
        drag_abort();
    if (s->pressw == w)
        s->pressw = 0;
    direct_off(s, w != s->direct);
    R r = wrect(w);
    unstack(s, w);
    int hadptr = w->ptr != 0;
    if (w->ptr)
        FreeVec(w->ptr), w->ptr = 0;
    if (s->active == w) {
        struct zw *b = 0;               /* the keys go back to the one that had them before it (25.1) */
        s->active = 0;
        for (int i = 0; i < s->nl; i++)
            if (s->L[i]->turn && (!b || s->L[i]->turn > b->turn))
                b = s->L[i];
        if (b)
            activate(s, b);
        else
            bar_draw(s);
        if (hadptr)
            show_ptr(s);
    }
    if (w->menu)
        FreeVec(w->menu);
    w->used = 0;
    refresh(s, r);
    direct_on(s);
}
static void allow(u16 *lo, u16 *hi, int v)
{
    if (*lo && *lo == *hi) *lo = *hi = (u16)v;
    else if (*lo > v) *lo = (u16)v;
    else if (*hi && *hi < v) *hi = (u16)v;
}
static void move_to(struct zw *w, int x, int y, int W, int H)  /* a new place and size; the area it left painted */
{
    struct zs *s = w->s;
    direct_off(s, 1);
    R old = wrect(w);
    int sized = W && H && (W != w->w || H != w->h);
    w->x = (s16)x, w->y = (s16)y;
    if (sized) {
        if (W > s->w) W = s->w;         /* (23.61: the program's own wish; the runtime has held it to the limits a */
        if (H > s->h) H = s->h;         /*  window with a size gadget has. A fixed size becomes the new one) */
        allow(&w->minw, &w->maxw, W), allow(&w->minh, &w->maxh, H);
        w->w = (u16)W, w->h = (u16)H;
    }
    clamp_place(w);
    if (sized)
        tell_size(w);                   /* the runtime's canvas at the new size (ZSR_CANVAS), NEWSIZE */
    refresh(s, unite(old, wrect(w)));
    direct_on(s);
    if (old.x0 != w->x || old.y0 != w->y)
        tell(w, EV_MOVED, 0, 0, w->x, w->y, 0);
}
static int frame_press(struct zw *w, int part);
static int c_req(int id, int type, u32 a1, u32 a2, u32 a3)
{
    if (type == DPY_WIN_NEW) {
        struct zs *s = of_screen((u8 *)a1);
        if (!s)
            return -ENOENT;
        return win_new(s, (struct dpywin *)a2, (const struct zs_canvas *)a3);
    }
    struct zw *w = of_win(id);
    if (!w)
        return -ENOENT;
    if (w->pend && type != DPY_WIN_CLOSE && (type != ZSR_DIRECT || a1 == 2))
        w->pend = 0, win_activate_new(w);
    switch (type) {
    case DPY_CANVAS: {
        const struct dpycanvas *c = (const struct dpycanvas *)a1;
        show(w, rect(c->x, c->y, c->x + c->w, c->y + c->h));
        return 0;
    }
    case ZSR_CANVAS:
        w->c = *(const struct zs_canvas *)a1;
        return 0;
    case ZSR_DIRECT:
        w->known = 1;
        if (a1 == 2)
            return 0;
        if (a1 == 3)
            return w->thru = (u8)is_buffer(w->s, a2);
        if (a1)
            direct_on(w->s);
        else
            direct_off(w->s, 1);
        return 0;
    case ZSR_ACTIVE:
        activate(w->s, w);
        return 0;
    case DPY_WIN_CLOSE:
        win_gone(w);
        return 0;
    case DPY_MENU: {
        if (menu_win() == w)            /* (its menus on the screen point into the old text: closed first) */
            menu_abort();
        if (w->menu)
            FreeVec(w->menu), w->menu = 0, w->mlen = 0;
        if (a2 && a2 <= DPY_MENUBIG && (w->menu = (u8 *)AllocVec(a2, MEMF_PUBLIC))) {
            zl_copy(w->menu, (const void *)a1, a2);
            w->mlen = a2;
        }
        return 0;
    }
    case DPY_WIN_SET:
        switch (a1) {
        case WS_TITLE:                  /* the window draws its own title; the screen's bar may show its ScreenTitle */
            if (w->s->active == w)
                bar_draw(w->s);
            return 0;
        case WS_SIZE:
            move_to(w, w->x, w->y, (int)(a2 >> 16), (int)(a2 & 0xFFFF));
            return 0;
        case WS_PLACE:
            move_to(w, (s16)(a2 >> 16), (s16)(a2 & 0xFFFF), a3 ? (int)(a3 >> 16) : 0, a3 ? (int)(a3 & 0xFFFF) : 0);
            return 0;
        case WS_STACK:
            direct_off(w->s, 1);
            unstack(w->s, w);
            stack_in(w->s, w, a2 != 0);
            refresh(w->s, wrect(w));
            direct_on(w->s);
            return 0;
        case WS_FLAGS:
            w->rmb = (a2 & WF_RMB) != 0;
            return 0;
        case WS_POINTER:                /* (21.3) its own pointer, shown while it is the screen's active window */
            if (a2 && !w->ptr && !(w->ptr = (struct dpyptr *)AllocVec(sizeof *w->ptr, MEMF_PUBLIC)))
                return -ENOMEM;
            if (a2)
                zl_copy(w->ptr, (const void *)a2, sizeof *w->ptr);
            else if (w->ptr)
                FreeVec(w->ptr), w->ptr = 0;
            if (w->s->active == w)
                show_ptr(w->s);
            return 0;
        case WS_FRAME:
            return frame_press(w, (int)a2);
        }
        return -EINVAL;
    }
    return -EINVAL;
}

/* ---- the frame's gadgets (WS_FRAME from the runtime): a drag or a size with an outline, the depth gadget ---- */
static struct { struct zw *w; int kind; s16 ox, oy; R cur; } dr;       /* kind 1 a drag, 2 a size */
static struct zw *drag_win(void) { return dr.w; }
static void outline(struct zs *s, R r)  /* a one-pixel frame complemented (twice: gone) */
{
    if (empty(r))
        return;
    complement(s, rect(r.x0, r.y0, r.x1, r.y0 + 1));
    if (r.y1 - 1 > r.y0)
        complement(s, rect(r.x0, r.y1 - 1, r.x1, r.y1));
    if (r.y1 - 1 > r.y0 + 1) {
        complement(s, rect(r.x0, r.y0 + 1, r.x0 + 1, r.y1 - 1));
        if (r.x1 - 1 > r.x0)
            complement(s, rect(r.x1 - 1, r.y0 + 1, r.x1, r.y1 - 1));
    }
}
static R drag_rect(int mx, int my)
{
    struct zw *w = dr.w;
    struct zs *s = w->s;
    int dx = mx - dr.ox, dy = my - dr.oy;
    if (dr.kind == 1) {
        int x = w->x + dx, y = w->y + dy;
        if (x + w->w > s->w) x = s->w - w->w;
        if (y + w->h > s->h) y = s->h - w->h;
        if (x < 0) x = 0;
        if (y < 0) y = 0;
        return rect(x, y, x + w->w, y + w->h);
    }
    int W = w->w + dx, H = w->h + dy;
    if (W < (w->minw ? w->minw : 24)) W = w->minw ? w->minw : 24;
    if (H < (w->minh ? w->minh : 16)) H = w->minh ? w->minh : 16;
    if (w->maxw && W > w->maxw) W = w->maxw;
    if (w->maxh && H > w->maxh) H = w->maxh;
    if (w->x + W > s->w) W = s->w - w->x;
    if (w->y + H > s->h) H = s->h - w->y;
    return rect(w->x, w->y, w->x + W, w->y + H);
}
static int frame_press(struct zw *w, int part)
{
    struct zs *s = w->s;
    if (part == FP_DEPTH) {             /* to the back when nothing of its kind in front covers it, else to the front */
        int i = idx_of(s, w), covered = 0;
        for (int j = i + 1; j < s->nl; j++)
            if (s->L[j]->backdrop == w->backdrop && !empty(isect(wrect(s->L[j]), wrect(w))))
                covered = 1;
        direct_off(s, 1);
        unstack(s, w);
        stack_in(s, w, !covered);
        refresh(s, wrect(w));
        direct_on(s);
        return 0;
    }
    if ((part != FP_TITLE && part != FP_SIZE) || dr.w)
        return -EINVAL;
    direct_off(s, 1);
    dr.w = w, dr.kind = part == FP_TITLE ? 1 : 2, dr.ox = s->mx, dr.oy = s->my;
    dr.cur = wrect(w);
    outline(s, dr.cur);
    return 0;
}
static void drag_motion(int mx, int my)
{
    struct zs *s = dr.w->s;
    R n = drag_rect(mx, my);
    if (n.x0 == dr.cur.x0 && n.y0 == dr.cur.y0 && n.x1 == dr.cur.x1 && n.y1 == dr.cur.y1)
        return;
    outline(s, dr.cur);
    outline(s, n);
    dr.cur = n;
}
static void drag_end(int mx, int my)
{
    struct zw *w = dr.w;
    struct zs *s = w->s;
    R n = drag_rect(mx, my);
    outline(s, dr.cur);
    dr.w = 0;
    if (dr.kind == 1)
        move_to(w, n.x0, n.y0, 0, 0);
    else
        move_to(w, w->x, w->y, n.x1 - n.x0, n.y1 - n.y0);
    unhold(s);
}
static void drag_abort(void)
{
    if (!dr.w)
        return;
    struct zs *s = dr.w->s;
    outline(s, dr.cur);
    dr.w = 0;
    unhold(s);
    direct_on(s);
}

/* ---- menus on the screen's bar (20.4): the runtime's menu text (DPY_MENU's bytes) drawn here ---- */
#define IH 10                           /* an item's height (topaz 8 and a line above and below) */
#define SEPH 6                          /* a separator's */
struct mitem { const u8 *lab, *key, *subs; int ln, kn, sn; u8 off, chk, checked, bar; s16 y, h; };
struct save { R r; u8 *buf; int wpr; };
static struct mstate {
    int on;
    struct zs *s;
    struct zw *w;
    int nm, menu, item, sub, subof;
    struct { const u8 *t, *body; int tn, bn; u8 off; s16 x, w; } m[31];
    struct mitem it[64], st[32];
    int ni, ns;
    R box, sbox;
    struct save bar, bs, ss;
} *mp;                                  /* allocated at the first menu (none in the library's file) */
#define M (*mp)
static int busy(const struct zs *s) { return (dr.w && dr.w->s == s) || (mp && M.on && M.s == s); }
static struct zw *menu_win(void) { return (mp && M.on) ? M.w : 0; }
static int is_flag(u8 c) { return c >= MNU_OFF && c <= MNU_BAR; }
static void parse_item(const u8 *p, int n, struct mitem *it)
{
    zero(it, sizeof *it);
    int i = 0;
    for (; i < n && is_flag(p[i]); i++)
        if (p[i] == MNU_OFF) it->off = 1;
        else if (p[i] == MNU_CHECKIT) it->chk = 1;
        else if (p[i] == MNU_CHECKED) it->chk = it->checked = 1;
        else it->bar = 1;
    it->lab = p + i;
    while (i < n && p[i] != MNU_KEY && p[i] != MNU_SUB)
        i++;
    it->ln = (int)(p + i - it->lab);
    if (i < n && p[i] == MNU_KEY) {
        it->key = p + ++i;
        while (i < n && p[i] != MNU_SUB)
            i++;
        it->kn = (int)(p + i - it->key);
    }
    if (i < n && p[i] == MNU_SUB)
        it->subs = p + i, it->sn = n - i;
}
static int to_latin(const u8 *s, int n, u8 *d, int max) /* the text's UTF-8 back into the font's Latin-1 */
{
    int k = 0;
    for (int i = 0; i < n && k < max; i++) {
        u8 c = s[i];
        if ((c == 0xC2 || c == 0xC3) && i + 1 < n && (s[i + 1] & 0xC0) == 0x80)
            d[k++] = (u8)((c & 0x1F) << 6 | (s[++i] & 0x3F));
        else if (c < 0x80)
            d[k++] = c;
    }
    return k;
}
static int textw(const u8 *s, int n) { u8 b[80]; return to_latin(s, n, b, 80) * 8; }
static void text_at(struct zs *s, int x, int y, const u8 *t, int n, u32 pen)
{
    u8 b[80];
    int k = to_latin(t, n, b, 80);
    SetAPen(s->scrrp, pen);
    SetDrMd(s->scrrp, 0);
    Move(s->scrrp, x, y + 6);
    Text(s->scrrp, b, k);
}
static int save_area(struct zs *s, R r, struct save *sv)
{
    sv->buf = 0;
    sv->r = r = isect(r, srect(s));
    if (empty(r))
        return 0;
    sv->wpr = ((r.x1 - r.x0) * s->px + 15) / 16;
    u32 n = (u32)sv->wpr * 2 * (u32)(r.y1 - r.y0) * s->depth;
    if (!(sv->buf = (u8 *)AllocVec(n, MEMF_PUBLIC)))
        return -1;
    for (int k = 0; k < s->depth; k++)
        for (int y = r.y0; y < r.y1; y++)
            rowcopy((u16 *)(sv->buf + (((u32)k * (u32)(r.y1 - r.y0) + (u32)(y - r.y0)) * (u32)sv->wpr * 2)), 0,
                    (const u16 *)(plane(s, k) + (u32)y * s->bpr), s->bpr / 2, r.x0 * s->px, (r.x1 - r.x0) * s->px);
    return 0;
}
static void restore_area(struct zs *s, struct save *sv)
{
    R r = sv->r;
    if (!sv->buf)
        return;
    for (int k = 0; k < s->depth; k++)
        for (int y = r.y0; y < r.y1; y++)
            rowcopy((u16 *)(plane(s, k) + (u32)y * s->bpr), r.x0 * s->px,
                    (const u16 *)(sv->buf + (((u32)k * (u32)(r.y1 - r.y0) + (u32)(y - r.y0)) * (u32)sv->wpr * 2)),
                    sv->wpr, 0, (r.x1 - r.x0) * s->px);
    mark(s, r);
    FreeVec(sv->buf);
    sv->buf = 0;
}
static void ghost(struct zs *s, R r, u32 pen)  /* a disabled item's dots */
{
    r = isect(r, srect(s));
    for (int y = r.y0; y < r.y1; y += 2)
        for (int k = 0; k < s->depth; k++) {
            u16 *row = (u16 *)(plane(s, k) + (u32)y * s->bpr);
            for (int x = r.x0 + (y & 2); x < r.x1; x += 4)
                if (s->cx)
                    cx()->dot(s->scrbm, x, y, pen, 0, 255);
                else
                    rowset(row, x, 1, (int)(pen >> k & 1), 0);
        }
}
static void box_draw(struct zs *s, R b, struct mitem *it, int n)
{
    const u16 *pn = s->pens;
    int chk = 0, kw = 0;
    for (int i = 0; i < n; i++) {
        chk |= it[i].chk;
        if (it[i].kn && textw(it[i].key, it[i].kn) > kw)
            kw = textw(it[i].key, it[i].kn);
    }
    fill(s, b, pn[P_BARBLOCK]);
    SetAPen(s->scrrp, pn[P_BARDETAIL]);
    SetDrMd(s->scrrp, 1);
    Move(s->scrrp, b.x0, b.y0), Draw(s->scrrp, b.x1 - 1, b.y0), Draw(s->scrrp, b.x1 - 1, b.y1 - 1);
    Draw(s->scrrp, b.x0, b.y1 - 1), Draw(s->scrrp, b.x0, b.y0);
    for (int i = 0; i < n; i++) {
        struct mitem *m = &it[i];
        int y = m->y;
        if (m->bar) {
            SetAPen(s->scrrp, pn[P_BARDETAIL]);
            Move(s->scrrp, b.x0 + 3, y + SEPH / 2), Draw(s->scrrp, b.x1 - 4, y + SEPH / 2);
            continue;
        }
        int x = b.x0 + 4 + (chk ? 14 : 0);
        text_at(s, x, y + 1, m->lab, m->ln, pn[P_BARDETAIL]);
        if (m->checked) {               /* a check mark: a tick */
            SetAPen(s->scrrp, pn[P_BARDETAIL]);
            SetDrMd(s->scrrp, 1);
            Move(s->scrrp, b.x0 + 4, y + 5), Draw(s->scrrp, b.x0 + 6, y + 7), Draw(s->scrrp, b.x0 + 11, y + 2);
        }
        if (m->kn)
            text_at(s, b.x1 - 4 - textw(m->key, m->kn), y + 1, m->key, m->kn, pn[P_BARDETAIL]);
        if (m->sn)                      /* a sub-menu's sign */
            text_at(s, b.x1 - 12, y + 1, (const u8 *)"\xBB", 1, pn[P_BARDETAIL]);
        if (m->off)
            ghost(s, rect(b.x0 + 2, y, b.x1 - 2, y + IH), pn[P_BARBLOCK]);
    }
    (void)kw;
}
/* items laid out under x, y: their places and the box */
static R layout(struct zs *s, struct mitem *it, int n, int x, int y)
{
    int chk = 0, lw = 0, kw = 0, h = 2;
    for (int i = 0; i < n; i++) {
        chk |= it[i].chk;
        int a = textw(it[i].lab, it[i].ln) + (it[i].sn ? 16 : 0), k = it[i].kn ? textw(it[i].key, it[i].kn) + 16 : 0;
        if (a > lw) lw = a;
        if (k > kw) kw = k;
        it[i].y = (s16)(y + h);
        it[i].h = (s16)(it[i].bar ? SEPH : IH);
        h += it[i].h;
    }
    int W = lw + kw + 8 + (chk ? 14 : 0), H = h + 2;
    if (W > s->w) W = s->w;             /* (a box wider or taller than the screen: cut to it, the items under the
                                         * screen's edge not shown) */
    if (H > s->h - y) H = s->h - y > 0 ? s->h - y : 0;
    if (x + W > s->w) x = s->w - W;
    if (x < 0) x = 0;
    if (y + H > s->h) {                 /* (too low: moved up, the items with it) */
        int dy = y + H - s->h;
        for (int i = 0; i < n; i++)
            it[i].y = (s16)(it[i].y - dy);
        y -= dy;
    }
    return rect(x, y, x + W, y + H);
}
static int split(const u8 *p, int n, u8 sep, const u8 **part, int *len, int max)
{
    int k = 0, i = 0;
    while (i < n && k < max) {
        int j = i;
        while (j < n && p[j] != sep)
            j++;
        part[k] = p + i, len[k] = j - i, k++;
        i = j + 1;
    }
    return k;
}
static void sub_close(void)
{
    if (M.ss.buf)
        restore_area(M.s, &M.ss);
    M.ns = 0, M.sub = -1, M.subof = -1;
}
static void box_close(void)
{
    sub_close();
    if (M.bs.buf)
        restore_area(M.s, &M.bs);
    M.ni = 0, M.item = -1;
}
static void hilite(R b, struct mitem *m)
{
    if (m && !m->bar && !m->off)
        complement(M.s, rect(b.x0 + 2, m->y, b.x1 - 2, m->y + m->h));
}
static void box_open(int mi)
{
    struct zs *s = M.s;
    box_close();
    M.menu = mi;
    if (mi < 0)
        return;
    const u8 *part[64];
    int len[64], n = 0;
    const u8 *b = M.m[mi].body;
    if (M.m[mi].bn > 0 && b[0] == '\t')
        n = split(b + 1, M.m[mi].bn - 1, '\t', part, len, 64);
    for (int i = 0; i < n; i++) {
        parse_item(part[i], len[i], &M.it[i]);
        if (M.m[mi].off)
            M.it[i].off = 1;
    }
    M.ni = n;
    if (!n)
        return;
    M.box = layout(s, M.it, n, M.m[mi].x, s->barh + 1);
    if (save_area(s, M.box, &M.bs) < 0)
        return;
    box_draw(s, M.box, M.it, n);
}
static void sub_open(int ii)
{
    struct zs *s = M.s;
    sub_close();
    struct mitem *it = &M.it[ii];
    if (!it->sn || it->off)
        return;
    const u8 *part[32];
    int len[32];
    int n = split(it->subs + 1, it->sn - 1, MNU_SUB, part, len, 32);
    for (int i = 0; i < n; i++)
        parse_item(part[i], len[i], &M.st[i]);
    M.ns = n, M.subof = ii;
    M.sbox = layout(s, M.st, n, M.box.x1 - 6, it->y);
    if (save_area(s, M.sbox, &M.ss) < 0)
        return;
    box_draw(s, M.sbox, M.st, n);
}
static int item_at(struct mitem *it, int n, R b, int x, int y)
{
    if (!inside(b, x, y))
        return -1;
    for (int i = 0; i < n; i++)
        if (y >= it[i].y && y < it[i].y + it[i].h)
            return i;
    return -1;
}
static void menu_track(int x, int y)
{
    if (y <= M.s->barh) {                  /* the bar: the title under the pointer opens its menu */
        int mi = -1;
        for (int i = 0; i < M.nm; i++)
            if (x >= M.m[i].x && x < M.m[i].x + M.m[i].w)
                mi = i;
        if (mi >= 0 && mi != M.menu)
            box_open(mi);
        return;
    }
    if (M.ns && inside(M.sbox, x, y)) { /* the sub-items */
        int si = item_at(M.st, M.ns, M.sbox, x, y);
        if (si != M.sub) {
            if (M.sub >= 0) hilite(M.sbox, &M.st[M.sub]);
            M.sub = si;
            if (si >= 0) hilite(M.sbox, &M.st[si]);
        }
        return;
    }
    if (M.sub >= 0)
        hilite(M.sbox, &M.st[M.sub]), M.sub = -1;
    int ii = item_at(M.it, M.ni, M.box, x, y);
    if (ii == M.item)
        return;
    if (ii < 0 && M.ns)                 /* (between the item and its sub-menu: kept) */
        return;
    if (M.item >= 0)
        hilite(M.box, &M.it[M.item]);
    if (M.subof >= 0 && M.subof != ii)
        sub_close();
    M.item = ii;
    if (ii >= 0) {
        if (M.it[ii].sn)
            sub_open(ii);
        hilite(M.box, &M.it[ii]);
    }
}
static void menu_start(struct zs *s, struct zw *w)
{
    const u8 *part[31];
    int len[31];
    tell(w, EV_MENU, 255, 0xFFFE, 0, 0, 0);     /* MENUPICK_VERIFY: the menus about to show (the program may change
                                                 * them: the text is read after it) */
    if (!w->used || !w->menu || s->active != w)
        return;
    int n = split(w->menu, (int)w->mlen, '\n', part, len, 31);
    if (!n || (!mp && !(mp = (struct mstate *)AllocVec(sizeof *mp, MEMF_PUBLIC))))
        return;
    zero(&M, sizeof M);
    M.s = s, M.w = w, M.menu = M.item = M.sub = M.subof = -1;
    int x = 5;
    for (int i = 0; i < n; i++) {
        const u8 *p = part[i];
        int k = 0, off = 0;
        if (len[i] && p[0] == MNU_OFF)
            off = 1, k = 1;
        int t = k;
        while (t < len[i] && p[t] != '\t')
            t++;
        M.m[i].t = p + k, M.m[i].tn = t - k, M.m[i].off = (u8)off, M.m[i].body = p + t, M.m[i].bn = len[i] - t;
        M.m[i].x = (s16)x, M.m[i].w = (s16)(textw(p + k, t - k) + 16);
        if (x + M.m[i].w > s->w) {      /* (titles past the screen's right edge: not shown) */
            n = i;
            break;
        }
        x += M.m[i].w;
    }
    M.nm = n;
    direct_off(s, 1);                   /* (what the program draws meanwhile: into its canvas, held) */
    if (save_area(s, rect(0, 0, s->w, s->barh + 1), &M.bar) < 0)
        return;
    M.on = 1;
    const u16 *pn = s->pens;
    fill(s, rect(0, 0, s->w, s->barh), pn[P_BARBLOCK]);
    fill(s, rect(0, s->barh, s->w, s->barh + 1), pn[P_BARTRIM]);
    for (int i = 0; i < n; i++) {
        text_at(s, M.m[i].x + 4, 1, M.m[i].t, M.m[i].tn, pn[P_BARDETAIL]);
        if (M.m[i].off)
            ghost(s, rect(M.m[i].x, 0, M.m[i].x + M.m[i].w, s->barh), pn[P_BARBLOCK]);
    }
    if (rt->debug)
        say("menus shown on the screen's bar");
    menu_track(s->mx, s->my);
}
static void menu_close(void)
{
    struct zs *s = M.s;
    box_close();
    restore_area(s, &M.bar);
    M.on = 0;
    unhold(s);
    direct_on(s);
}
static void menu_abort(void) { if ((mp && M.on)) menu_close(); }
static void menu_end(void)
{
    struct zw *w = M.w;
    int mi = M.menu, ii = M.item, si = M.sub, pick = 0, arg = 0;
    if (mi >= 0 && ii >= 0 && !M.it[ii].off && !M.it[ii].bar) {
        if (M.it[ii].sn) {
            if (si >= 0 && !M.st[si].off && !M.st[si].bar)
                pick = 1, arg = ii | (si + 1) << 8;
        } else
            pick = 1, arg = ii;
    }
    menu_close();
    if (pick)
        tell(w, EV_MENU, mi, arg, 0, 0, 0);
    else
        tell(w, EV_MENU, 255, 0xFFFF, 0, 0, 0);     /* MENUPICK_NULL */
}

/* ---- the screens' events (win 0 from displayd, or the fallback window's) into their windows' (20.4) ---- */
static void fwd(struct zw *w, const struct dpyev *e)    /* an event to w, in its coordinates */
{
    struct dpyev f = *e;
    f.win = (u16)w->id;
    f.x = (s16)(e->x - w->x), f.y = (s16)(e->y - w->y);
    rt->event(&f);
}
static struct zw *hit(struct zs *s, int x, int y)
{
    struct zw *P[NZW + 1];
    for (int i = order(s, P) - 1; i >= 0; i--)
        if (inside(wrect(P[i]), x, y))
            return P[i];
    return 0;
}
static void close_ask(struct zs *s)     /* the active window's close gadget pressed for the user, else the front one's */
{
    struct zw *w = s->active;
    if (!w || !w->c.window || !(P32(w->c.window, WD_Flags) & WFLG_CLOSEGADGET)) {
        w = 0;
        for (int i = 0; i < s->nl; i++)
            if (s->L[i]->c.window && (P32(s->L[i]->c.window, WD_Flags) & WFLG_CLOSEGADGET))
                w = s->L[i];
    }
    if (w)
        tell(w, EV_CLOSE, 0, 0, 0, 0, 0);
    else
        say("no window of its screen has a close gadget: quit it from its own menus or keys");
}
/* (22.8) the user's key: window <-> the whole display on a deep screen; on the chips a screen of the display's own <->
 * a desktop window, when its planes are the chips' and no buffer of the program's is installed */
static void switch_way1(struct zs *s)
{
    int to, r;
    if (s->mode == 2 && s->deep) {
        to = wfull(s) ? ZSW_WINDOW : ZSW_FULL;
        r = 0;
        if (to == ZSW_FULL)
            r = full_on(s);
        else
            full_off();
    } else if (s->nslot != 1 || s->curbm != s->sc + SC_BitMap || !s->base || (s->mode == 2 && d55)) {
        say("its screen cannot be switched while it runs (its picture is not one the chips can show, or it is double "
            "buffered)");
        return;
    } else if (s->mode == 1) {
        to = ZSW_WINDOW;
        d55_close();
        s->mode = 2;
        if ((r = win_open(s, 1)) < 0) {
            s->mode = 1;
            d55_open(s, 1);
        } else
            front_scr = s;
    } else {
        to = ZSW_FULL;
        win_shut(s);
        s->mode = 1;
        if ((r = d55_open(s, 1)) < 0) {
            s->mode = 2;
            if (win_open(s, 1) < 0)
                say("its window could not be opened again");
        }
    }
    if (r < 0) {
        say("the display refused the switch");
        return;
    }
    way = to;
    relink();
    rt->keep(to);
}
static void switch_way(struct zs *s)
{
    menu_abort(), drag_abort();
    direct_off(s, 1);
    switch_way1(s);
    direct_on(s);
}
static int switch_key(struct zs *s, const struct dpyev *e)
{
    static u8 held;                     /* (its release is ours too) */
    if ((e->code & 0x7F) != rt->key)
        return 0;
    if (e->code & 0x80) {
        int h = held;
        held = 0;
        return h;
    }
    if ((e->qual & rt->kmask) != rt->kqual || !(e->qual & (GQ_LSHIFT | GQ_RSHIFT)) != !(rt->kboth & 1) ||
        !(e->qual & (GQ_LALT | GQ_RALT)) != !(rt->kboth & 2))
        return 0;
    if (!(e->qual & GQ_REPEAT) && !held)
        held = 1, switch_way(s);
    return 1;
}
static int c_event(const struct dpyev *e)
{
    struct zs *s = 0;
    if (e->win == 0)
        s = d55;
    else
        for (int i = 0; i < NSCR && !s; i++)
            if (scrs[i] && scrs[i]->mode == 2 && (scrs[i]->fwin == e->win || (wfull(scrs[i]) && scrs[i]->ovl == e->win)))
                s = scrs[i];
    if (!s)
        return e->win == 0;             /* (a screen's event after it closed: nobody's) */
    struct dpyev sh;
    if (e->type == EV_KEY && switch_key(s, e))      /* (first: the key's release may still come to the window) */
        return 1;
    if (e->win && wfull(s) && e->win != s->ovl)
        return 1;                       /* (22.8: the window under the overlay) */
    if (e->win && s->deep && (e->type == EV_KEY || e->type == EV_BUTTON || e->type == EV_MOTION)) {
        sh = *e;
        to_view(s, e, &sh);
        e = &sh;
    }
    if (e->win == 0 && (s->xoff || s->rx || s->ry) &&
        (e->type == EV_KEY || e->type == EV_BUTTON || e->type == EV_MOTION)) {
        sh = *e;                        /* (21.5) the glass's pixels into the BitMap's: the margin, the scroll */
        sh.x = (s16)(e->x + (s->hscroll ? s->rx : -(s->xoff * 8)));
        sh.y = (s16)(e->y + s->ry);
        e = &sh;
    }
    if (e->type == EV_KEY || e->type == EV_BUTTON || e->type == EV_MOTION) {
        s->mx = e->x, s->my = e->y;
        P16(s->sc, SC_MouseX) = (u16)e->x, P16(s->sc, SC_MouseY) = (u16)e->y;
    }
    switch (e->type) {
    case EV_FOCUS:                      /* the screen in front (1) or behind (0): Left Amiga+N, another screen */
        if (e->win == 0)
            infront = e->arg != 0;
        else {
            if (e->arg && s->wantfull && e->win == s->fwin) {
                s->wantfull = 0;
                full_on(s);
            }
            if (wfull(s) && !e->arg)    /* another window has the keys: the display is given back */
                full_off();
            if (s->foc == (e->arg != 0))
                return 1;
            s->foc = e->arg != 0;
        }
        if (e->arg)
            front_scr = s;
        if (!e->arg && (mp && M.on) && M.s == s)
            menu_abort();
        if (!e->arg && dr.w && dr.w->s == s)
            drag_abort();
        lose_focus(s, !e->arg);
        relink();
        return 1;
    case EV_EXPOSE:
        if (wfull(s))
            full_paint(s);
        else if (s->deep)
            mark(s, srect(s));
        else
            mark(s, rect(e->x, e->y, e->x + e->w, e->y + e->h));
        return 1;
    case EV_CLOSE:                      /* the frame's close gadget: that of a window on the screen */
        close_ask(s);
        return 1;
    case EV_KEY:
        if (!busy(s) && s->active)
            fwd(s->active, e);
        return 1;
    case EV_MOTION:
        if (dr.w)
            drag_motion(e->x, e->y);
        else if ((mp && M.on))
            menu_track(e->x, e->y);
        else if (s->active)
            fwd(s->active, e);
        return 1;
    case EV_BUTTON: {
        int b = e->code & 0x7F, up = (e->code & 0x80) != 0;
        if (dr.w) {
            if (b == 1 && up)
                drag_end(e->x, e->y);
            return 1;
        }
        if ((mp && M.on)) {
            if (b == 2 && up)
                menu_end();
            return 1;
        }
        if (b == 1 && !up) {
            struct zw *w = hit(s, e->x, e->y);
            if (w && w->isbar) {        /* the bar: its depth gadget sends the screen behind */
                if (e->x >= s->w - gadw(s))
                    c_front(s->sc, 1);
                return 1;
            }
            s->pressw = w;
            if (w) {
                activate(s, w);
                if (w->used)
                    fwd(w, e);
            }
            return 1;
        }
        if (b == 1) {                   /* the release to the window the press went to */
            struct zw *w = s->pressw ? s->pressw : s->active;
            s->pressw = 0;
            if (w)
                fwd(w, e);
            return 1;
        }
        if (b == 2 && s->active && s->active->rmb) {    /* WFLG_RMBTRAP: the right button is the program's */
            fwd(s->active, e);
            return 1;
        }
        if (b == 2 && !up && s->active && s->active->menu)
            menu_start(s, s->active);
        else if (b == 3 && s->active)
            fwd(s->active, e);
        return 1;
    }
    default:
        return 1;
    }
}

/* ---- double buffering (21.1): ScreenBuffers, their slots, ChangeScreenBuffer and the messages at the count ---- */
#define NSB 4                           /* slots a screen (buffers with planes of their own: 3 besides the screen's) */
#define DBI_SIZE 84                     /* graphics/view.h's DBufInfo: dbi_SafeMessage at 8, dbi_DispMessage at 40 */
struct zsb {                            /* a ScreenBuffer: the NDK's two longs, then ours */
    u32 bm, dbi;
    struct zs *s;
    u8 slot, own, foreign, pad;         /* own: its slot is its own; foreign: the program's BitMap, copied in */
    u32 mem;                            /* the fallback's planes of its own (AllocVec), else 0 */
    u8 rec[BM_SIZEOF];                  /* its BitMap, when the library made it */
};
static struct zsb *sbs[NSCR * NSB];
static struct { u8 *dbi; u32 at; } pend[NSCR * NSB];   /* a change's DBufInfo, replied when the count reaches at */
static int npend;
static int sb_of(const struct zsb *b)
{
    for (int i = 0; b && i < NSCR * NSB; i++)
        if (sbs[i] == b)
            return i;
    return -1;
}
static void unpend(const u8 *dbi)
{
    for (int i = 0; i < npend; i++)
        if (pend[i].dbi == dbi)
            pend[i] = pend[--npend], i--;
}
static int queued(u8 *port, const u8 *msg)    /* the message is in its reply port still (not collected) */
{
    const u8 *l = port + 20;            /* mp_MsgList */
    int guard = 0;
    for (const u8 *n = (const u8 *)P32(l, 0); n && P32(n, 0) && guard < 1000; n = (const u8 *)P32(n, 0), guard++)
        if (n == msg)
            return 1;
    return 0;
}
static int has_buffers(const struct zs *s)
{
    for (int k = 0; k < NSCR * NSB; k++)
        if (sbs[k] && sbs[k]->s == s)
            return 1;
    return s->nslot > 1;
}
static int is_buffer(const struct zs *s, u32 bm)
{
    for (int k = 0; k < NSCR * NSB; k++)
        if (sbs[k] && sbs[k]->s == s && sbs[k]->bm == bm)
            return 1;
    return bm == (u32)s->sc + SC_BitMap || bm == (u32)s->curbm;
}
static void reply(u8 *dbi)              /* its SafeMessage, then its DispMessage, each to its port if it has one */
{
    for (u32 o = 8; o <= 40; o += 32) {
        u8 *m = dbi + o, *port = (u8 *)P32(m, 14);
        if (!port || queued(port, m))   /* (no port: nothing; still queued from the last change: not twice) */
            continue;
        u32 r[14] = { [A(1)] = (u32)m };
        zl_call(zl_sys, -378, r);       /* exec's ReplyMsg */
    }
}
static int c_vnext(u32 *vc)
{
    if (!npend)
        return 0;
    u32 b = pend[0].at;
    for (int i = 1; i < npend; i++)
        if ((s32)((pend[i].at - b) << 1) < 0)
            b = pend[i].at;
    *vc = b;
    return 1;
}
static void c_vdue(u32 now)
{
    for (int i = 0; i < npend; i++)
        if (now == ~0u || (s32)((now - pend[i].at) << 1) >= 0) {     /* (~0: all, the display gone) */
            u8 *d = pend[i].dbi;
            pend[i] = pend[--npend], i--;
            reply(d);
        }
}
static void target(struct zs *s, u32 planes)   /* the planes composited into and drawn on by the library */
{
    s->planes = planes;
    for (int i = 0; i < s->depth; i++)
        s->pp[i] = P32(s->scrbm, BM_Planes + 4 * i) = planes + (u32)i * s->pstride;
}
static void reloc(u8 *bm, u32 lo, u32 hi, s32 d)     /* a BitMap's planes inside [lo, hi) moved by d */
{
    for (int i = 0; i < 8; i++) {
        u32 p = P32(bm, BM_Planes + 4 * i);
        if (p >= lo && p < hi)
            P32(bm, BM_Planes + 4 * i) = p + (u32)d;
    }
}
static void move_slots(struct zs *s, u32 lo, u32 len, s32 d)    /* every BitMap of the screen in [lo, lo+len) by d */
{
    reloc(s->sc + SC_BitMap, lo, lo + len, d);
    for (int i = 0; i < NSCR * NSB; i++)
        if (sbs[i] && sbs[i]->s == s && !sbs[i]->foreign)
            reloc((u8 *)sbs[i]->bm, lo, lo + len, d);
    target(s, s->planes + (u32)d);
}
/* a D55 screen's region grown to n slots: the slots copied, every BitMap of the screen moved, displayd shown the new
 * region (the old one held until then), the old one freed; -1 with nothing changed when it cannot */
static int grow(struct zs *s, int n)
{
    u32 nb = 0, nrs = 0, np = rt->chip(s->slotsz * (u32)n, &nb, &nrs);
    if (!np || (nb & 7)) {
        if (np)
            rt->chipfree(np, s->slotsz * (u32)n);
        return -1;
    }
    lcopy((void *)np, (const void *)s->p0, s->slotsz * s->nslot);
    u32 o0 = s->p0, osz = s->slotsz * s->nslot, ob = s->base, ors = s->rsize, on = s->nslot;
    int shown = d55 == s, fr = infront;
    move_slots(s, o0, osz, (s32)(np - o0));
    s->p0 = np, s->base = nb, s->rsize = nrs, s->nslot = (u8)n;
    if (shown) {
        d55_close();
        if (d55_open(s, fr) < 0) {      /* refused: everything back on the old region, shown again */
            move_slots(s, np, osz, (s32)(o0 - np));
            s->p0 = o0, s->base = ob, s->rsize = ors, s->nslot = on;
            if (d55_open(s, fr) < 0)
                say("displayd refused the screen again after its buffers' memory could not grow");
            rt->chipfree(np, s->slotsz * (u32)n);
            return -1;
        }
    }
    rt->chipfree(o0, osz);
    return 0;
}

/* AllocScreenBuffer(screen a0, bitmap a1, flags d0) (-768): SB_SCREEN_BITMAP 1 the screen's installed BitMap;
 * SB_COPY_BITMAP 2 the shown picture copied into the new one; a BitMap given (CUSTOMBITMAP screens) used as it is */
static int same_kind(const struct zs *s, const u8 *bm) { return !cx() ? !s->cx : cx_mark(bm) ? s->cx && (P16(bm, 6) & 3) == (s->cx & 3) : !s->cx; }
u32 c_AllocScreenBuffer(u8 *sc, u8 *bm, u32 flags)
{
    struct zs *s = of_screen(sc);
    int k = 0;
    while (k < NSCR * NSB && sbs[k])
        k++;
    if (!s || k == NSCR * NSB)
        return 0;
    direct_off(s, 1);
    struct zsb *b = (struct zsb *)AllocVec(sizeof *b, MEMF_PUBLIC | MEMF_CLEAR);
    u8 *dbi = (u8 *)AllocVec(DBI_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    if (!b || !dbi)
        goto fail;
    b->s = s, b->dbi = (u32)dbi;
    if (flags & 1) {                    /* the BitMap installed now, its slot (a share of it: not given out while
                                         * this buffer lives) */
        b->bm = (u32)s->curbm, b->slot = s->cur;
        if (s->mode == 1 && s->cur)
            s->slotref[s->cur]++, b->own = 1;
    } else if (bm && s->mode == 2) {    /* a program's own BitMap: shown from where it is */
        for (int i = 0; i < s->depth; i++)
            if (!P32(bm, BM_Planes + 4 * i))
                goto fail;
        if (P16(bm, BM_BytesPerRow) != s->bpr || !same_kind(s, bm) || P8(bm, BM_Depth) < s->bits || P16(bm, BM_Rows) < s->h)
            goto fail;
        if (s->cx)
            P16(bm, 6) = s->cx;         /* (its pens are this screen's now) */
        b->bm = (u32)bm, b->foreign = 1;
    } else if (s->mode == 2) {          /* the fallback: planes of its own anywhere */
        if (!(b->mem = (u32)AllocVec(s->psize * s->depth, MEMF_PUBLIC | MEMF_CLEAR)))
            goto fail;
        zl_copy(b->rec, s->sc + SC_BitMap, BM_SIZEOF);
        for (int i = 0; i < s->depth; i++)
            P32(b->rec, BM_Planes + 4 * i) = b->mem + (u32)i * s->pstride;
        b->bm = (u32)b->rec;
        for (int i = 0; (flags & 2) && i < s->depth; i++)
            for (int y = 0; y < s->h; y++)
                lcopy((void *)(b->mem + (u32)i * s->pstride + (u32)y * s->bpr), plane(s, i) + (u32)y * s->bpr,
                      lineb_(s));
    } else {                            /* a slot of the screen's region (the program's BitMap copied in at changes) */
        int sl = 1;
        while (sl < NSB && (s->slotref[sl] || sl == s->cur))
            sl++;
        if (sl == NSB || (sl >= s->nslot && grow(s, sl + 1) < 0)) {
            say("AllocScreenBuffer: no chip RAM for another buffer of the screen");
            goto fail;
        }
        s->slotref[sl] = 1;
        b->slot = (u8)sl, b->own = 1;
        u32 pl = s->p0 + (u32)sl * s->slotsz + s->xoff;
        zl_copy(b->rec, s->sc + SC_BitMap, BM_SIZEOF);
        for (int i = 0; i < s->depth; i++)
            P32(b->rec, BM_Planes + 4 * i) = pl + (u32)i * s->pstride;
        if (flags & 2)
            lcopy((void *)(pl - s->xoff), (const void *)(s->planes - s->xoff), s->slotsz);
        else
            for (u32 *q = (u32 *)(pl - s->xoff), *e = (u32 *)(pl - s->xoff + s->slotsz); q < e; q++)
                *q = 0;
        if (bm && (P8(bm, BM_Depth) < s->depth || P16(bm, BM_Rows) < s->h || !P16(bm, BM_BytesPerRow))) {
            s->slotref[sl] = 0;         /* (a program's BitMap smaller than the screen: refused) */
            goto fail;
        }
        b->bm = bm ? (u32)bm : (u32)b->rec;
        b->foreign = bm != 0;
    }
    sbs[k] = b;
    return (u32)b;
fail:
    if (b)
        FreeVec(b);
    if (dbi)
        FreeVec(dbi);
    return 0;
}
static void sb_free(int k)
{
    struct zsb *b = sbs[k];
    sbs[k] = 0;
    unpend((u8 *)b->dbi);
    if (b->own)                         /* (installed still: the slot is not given to another until a change) */
        b->s->slotref[b->slot]--;
    if (b->mem && b->s->planes != b->mem)
        FreeVec((void *)b->mem);
    else if (b->mem)
        b->s->zmem = b->mem;            /* (the fallback shows it still: freed at the next change or the close) */
    FreeVec((void *)b->dbi);
    FreeVec(b);
}
/* FreeScreenBuffer(screen a0, sb a1) (-774) */
void c_FreeScreenBuffer(u8 *sc, struct zsb *b)
{
    (void)sc;
    int k = sb_of(b);
    if (k >= 0)
        sb_free(k);
}
static void sb_drop(struct zs *s)       /* the screen closes: its buffers' records go */
{
    for (int k = 0; k < NSCR * NSB; k++)
        if (sbs[k] && sbs[k]->s == s) {
            sbs[k]->own = 0;            /* (the slots go with the screen; the fallback's own planes here) */
            sb_free(k);
        }
}
/* the buffer shown: from the count displayd answers (now when the screen is not shown), its messages then */
static int change(struct zs *s, struct zsb *b, u8 *dbi)
{
    if (busy(s))                        /* a drag or a menu on the screen (the autodoc: "cannot be performed") */
        return 0;
    u32 pl = s->mode == 1 ? s->p0 + (u32)b->slot * s->slotsz + s->xoff : P32(b->bm, BM_Planes);
    if (b->foreign && s->mode == 1)     /* the program's own BitMap into its slot */
        for (int i = 0; i < s->depth; i++) {
            const u8 *src = (const u8 *)P32(b->bm, BM_Planes + 4 * i);
            u32 sb = P16(b->bm, BM_BytesPerRow), row = (s->il ? s->pstride : s->bpr) - s->xoff, n = sb < row ? sb : row;
            for (int y = 0; src && y < s->h; y++)
                lcopy((void *)(pl + (u32)i * s->pstride + (u32)y * s->bpr), src + (u32)y * sb, n);
        }
    if (s->mode == 1)
        s->cur = b->slot;
    target(s, pl);
    for (int i = 0; s->mode == 2 && i < s->depth; i++)
        s->pp[i] = P32(s->scrbm, BM_Planes + 4 * i) = P32(b->bm, BM_Planes + 4 * i);
    if (s->zmem && s->zmem != pl)
        FreeVec((void *)s->zmem), s->zmem = 0;
    s->curbm = (u8 *)b->bm, s->rasbm = b->bm;
    P32(s->sc + SC_RastPort, RP_BitMap) = b->bm;
    u8 *ri = (u8 *)P32(s->sc, SC_ViewPort + VP_RasInfo);
    if (ri)
        P32(ri, 4) = b->bm;
    s32 at = -1;
    if (s->mode == 1 && d55 == s)
        at = rt->dpy(DPY_SCR_SET, SS_PLANES, shown_off(s), 0, 0);
    else
        mark(s, srect(s));
    if (at < 0)
        at = sys_vblank(CONV_ASK);
    if (dbi) {
        unpend(dbi);
        if (at < 0)
            reply(dbi);
        else if (npend < NSCR * NSB) {
            pend[npend].dbi = dbi, pend[npend].at = (u32)at;
            npend++;
        }
    }
    return 1;
}
/* ChangeScreenBuffer(screen a0, sb a1) (-780): TRUE, or FALSE during a drag or a menu */
u32 c_ChangeScreenBuffer(u8 *sc, struct zsb *b)
{
    struct zs *s = of_screen(sc);
    if (!s || sb_of(b) < 0 || b->s != s)
        return 0;
    return (u32)change(s, b, (u8 *)b->dbi);
}
/* AllocDBufInfo(vp a0) (-966), FreeDBufInfo(dbi a1) (-972), ChangeVPBitMap(vp a0, bm a1, dbi a2) (-942): a custom
 * screen's ViewPort shows one of its buffers' BitMaps (or the screen's own), the DBufInfo's messages as above */
u32 c_AllocDBufInfo(u8 *vp) { return of_vpcm(vp) ? (u32)AllocVec(DBI_SIZE, MEMF_PUBLIC | MEMF_CLEAR) : 0; }
void c_FreeDBufInfo(u8 *dbi) { if (dbi) unpend(dbi), FreeVec(dbi); }
void c_ChangeVPBitMap(u8 *vp, u8 *bm, u8 *dbi)
{
    struct zs *s = of_vpcm(vp);
    if (!s || !bm)
        return;
    struct zsb one = { (u32)bm, 0, s, 0, 0, 0, 0, 0, { 0 } }, *b = 0;
    for (int k = 0; k < NSCR * NSB && !b; k++)
        if (sbs[k] && sbs[k]->s == s && sbs[k]->bm == (u32)bm)
            b = sbs[k];
    if (!b) {
        if (bm != s->sc + SC_BitMap && s->mode == 1)
            return;                     /* (a BitMap no buffer of the screen has: not shown) */
        b = &one;                       /* the screen's own (slot 0) */
    }
    change(s, b, dbi);
}

/* (21.5) ObtainPen(cm, n, r, g, b, flags) on a custom screen: n -1 a free pen (from the top down, not 0-3 nor the
 * pointer's 17-19, not one obtained already); PEN_EXCLUSIVE 1 (nobody else may obtain it), PENF_NO_SETCOLOR 2 */
static int c_pen(u8 *vpcm, int n, u32 *rgb, u32 fl)
{
    struct zs *s = of_vpcm(vpcm);
    if (!s)
        return -2;
    if (n < 0) {
        for (n = s->ncol - 1; n >= 4; n--)
            if (!s->penref[n] && (n < 17 || n > 19))
                break;
        if (n < 4)
            return -1;
    } else if (n >= s->ncol || s->penref[n] == 255 || ((fl & 1) && s->penref[n]) || s->penref[n] == 254)
        return -1;
    s->penref[n] = fl & 1 ? 255 : (u8)(s->penref[n] + 1);
    if (!(fl & 2) && rgb) {
        s->pal[n] = rgb24(rgb[0], rgb[1], rgb[2]);
        pal_set(s, n, 1);
    }
    return n;
}
static void c_penfree(u8 *vpcm, int n)  /* ReleasePen: one holder less (an exclusive pen free at once) */
{
    struct zs *s = of_vpcm(vpcm);
    if (s && n >= 0 && n < 256 && s->penref[n])
        s->penref[n] = s->penref[n] == 255 ? 0 : (u8)(s->penref[n] - 1);
}
/* ---- the runtime's other questions (zscreen.h) ---- */
static u8 *c_dri(u8 *sc) { struct zs *s = of_screen(sc); return s ? s->dri : 0; }
static u8 *c_pub(const char *name, int n)
{
    for (int i = 0; i < NSCR; i++)
        if (scrs[i] && scrs[i]->ispub && !scrs[i]->priv && (name ? streq(scrs[i]->pubname, name) : !n--))
            return scrs[i]->sc;
    return 0;
}
static const char *c_pubname(u8 *sc) { struct zs *s = of_screen(sc); return s && s->ispub ? s->pubname : 0; }
static void c_bmdirty(u8 *bm, int x0, int y0, int x1, int y1)
{
    for (int i = 0; i < NSCR; i++)
        if (scrs[i] && scrs[i]->mode == 2) {
            if (!bm)
                mark(scrs[i], srect(scrs[i]));
            else if (bm == scrs[i]->sc + SC_BitMap || bm == scrs[i]->curbm)
                mark(scrs[i], rect(x0, y0, x1, y1));
        }
}
/* (23.19) A program that writes its screen's planes itself (FileMaster's lists) says so to nobody. So each shown line has
 * a sum, looked at again when the program has been quiet for a while: the lines that changed are shown. What the program
 * drew through the system changed its lines too and is shown a second time, unless eight looks found that nothing else
 * had changed: then those lines' sums are taken when they are shown. A look costs at most some 3% of the time. */
static u32 sum(const u8 *p, u32 n, u32 h);
static void c_wrote(u32 a, u32 b)
{
    for (int i = 0; i < NSCR; i++) {
        struct zs *s = scrs[i];
        for (int k = 0; s && s->mode == 2 && k < s->depth; k++) {
            u32 p = (u32)plane(s, k), n = (u32)s->bpr * s->h;
            if (a < p + n && b > p)
                mark(s, rect(0, a > p ? (int)((a - p) / s->bpr) : 0, s->w, b < p + n ? (int)((b - p - 1) / s->bpr) + 1 : s->h));
        }
    }
}
static u32 sum(const u8 *p, u32 n, u32 h)
{
    const u32 *q = (const u32 *)p;
    for (; n >= 4; n -= 4)
        h = (h << 1 | h >> 31) + *q++;
    return n ? (h << 1 | h >> 31) + *(const u16 *)q : h;
}
static R look(struct zs *s, int y0, int y1)     /* the lines y0 to y1 of the shown part: those whose sum is another now */
{
    int top = s->deep ? s->ry : 0, a = -1, b = 0;
    u32 n = lineb_(s);
    for (int y = y0; y < y1; y++) {
        u32 h = 0;
        for (int k = 0; k < s->depth; k++)
            h = sum(plane(s, k) + (u32)y * s->bpr, n, h);
        if (s->rows[y - top] != h) {
            s->rows[y - top] = h;
            a = a < 0 ? y : a;
            b = y + 1;
        }
    }
    return rect(0, a < 0 ? 0 : a, s->w, b);
}
static u32 shown(struct zs *s, R r)     /* the sum of what the window has of the lines r */
{
    u32 h = 0;
    if (s->deep)
        return sum((u8 *)(s->argb + 256 + (u32)(r.y0 - s->ry) * s->vw), (u32)(r.y1 - r.y0) * s->vw * 4, 0);
    u32 row = (u32)(s->dw + 15) / 16 * 2;
    for (int k = 0; k < s->ddepth; k++)
        h = sum(s->band + ((u32)k * s->dh + (u32)r.y0) * row, (u32)(r.y1 - r.y0) * row, h);
    return h;
}
static void looks(struct zs *s)
{
    int top = s->deep ? s->ry : 0, n = s->deep ? s->vh : s->dh;
    if (s->cx && !*cx()->touched)       /* (nobody has its address: LockBitMapTagList gives it) */
        return;
    if (top + n > s->h)
        n = s->h - top;
    if (n <= 0 || !s->fwin || (!s->rows && !(s->rows = (u32 *)AllocVec((u32)(s->deep ? s->vh : s->dh) * 4, MEMF_PUBLIC | MEMF_CLEAR))))
        return;
    u32 now = rt->now();
    if (s->isdirty) {
        if (s->own == 8) {
            R r = isect(rect(0, s->dy0, s->w, s->dy1), rect(0, top, s->w, top + n));
            if (!empty(r))
                look(s, r.y0, r.y1);
        }
        s->every = 10;
        s->drew = now;
        if (s->own == 8 || now - s->looked < 300)
            return;
    } else if (now - s->looked < s->every || now - s->drew < 10)
        return;
    win_flush(s);
    R r = look(s, top, top + n);
    s->looked = rt->now();
    u32 cost = (s->looked - now) * 30;
    if (empty(r)) {
        s->every = (u16)(s->every < 50 ? s->every * 2 + 1 : 100);
    } else if (s->cx) {
        mark(s, r);
        win_flush(s);
        s->own = 255, s->every = 5;
    } else {
        u32 h = shown(s, r);
        mark(s, r);
        win_flush(s);
        if (h != shown(s, r))
            s->own = 255, s->every = 5;
        else if (s->own < 8)
            s->own++;
    }
    if (s->every < cost)
        s->every = (u16)(cost < 1000 ? cost : 1000);
}
static void c_flush(void)
{
    for (int i = 0; i < NSCR; i++)
        if (scrs[i] && scrs[i]->mode == 2) {
            if (scrs[i]->bare && cx() && *cx()->locked)        /* (being written: shown at the next flush) */
                continue;
            cover(scrs[i]);
            looks(scrs[i]);
            win_flush(scrs[i]);
        }
}
static int c_publock(u8 *sc, int d)
{
    struct zs *s = of_screen(sc);
    if (!s)
        return -1;
    if (d > 0 || s->locks > 0)
        s->locks += d > 0 ? 1 : -1;
    return s->locks;
}
static const struct zs_ops ops = { ZS_ABI, c_req, c_event, c_dri, c_pub, c_pubname, c_front, c_colours, c_bmdirty, c_flush,
                                   c_publock, c_vnext, c_vdue, c_pen, c_penfree, c_uncover, c_wrote, c_vsprites };

/* zs_setup (-30, private): the runtime's half; the answer the library's */
u32 c_zs_setup(const struct zs_rt *r)
{
    if (!r || r->abi != ZS_ABI)
        return 0;
    rt = r;
    way = r->way;
    long i = sys_console(CON_MODE, CONM_INFO);
    conminfo = i > 0 ? (u32)i : 0;
    return (u32)&ops;
}

/* ---- intuition's calls (vectors -36 on, copied into intuition's slots) ---- */
u32 c_OpenScreenTagList(const u8 *ns, const u32 *tags) { return (u32)c_open(ns, tags); }
u32 c_OpenScreen(const u8 *ns) { return (u32)c_open(ns, 0); }
/* CloseScreen(screen a0) (-66): FALSE while windows are open on it (V36), else the screen goes */
u32 c_CloseScreen(u8 *sc)
{
    struct zs *s = of_screen(sc);
    if (!s)
        return 0;
    if (s->nl || P32(sc, SC_FirstWindow) || s->locks) {
        say(s->locks ? "CloseScreen of a public screen still locked (LockPubScreen): refused (as AmigaOS)" :
                       "CloseScreen with windows open on it: refused (as AmigaOS)");
        return 0;
    }
    if ((mp && M.on) && M.s == s)
        menu_abort();
    if (d55 == s)
        d55_close();
    win_shut(s);
    sb_drop(s);                         /* (21.1: its buffers' records; their planes are the slots freed here) */
    if (s->zmem)
        FreeVec((void *)s->zmem);
    if (s->blank)
        FreeVec((void *)s->blank);
    if (s->base)
        rt->chipfree(s->p0, s->slotsz * s->nslot);
    else if (!(P16(sc, SC_Flags) & CUSTOMBITMAP))
        FreeVec((void *)s->p0);
    if (s->bar.c.planes)
        FreeVec((void *)s->bar.c.planes);
    for (int i = 0; i < NSCR; i++)
        if (scrs[i] == s)
            scrs[i] = 0;
    if (front_scr == s) {               /* the next of the guest's screens in front, or the desktop */
        front_scr = 0;
        for (int i = 0; i < NSCR && !front_scr; i++)
            if (scrs[i])
                front_scr = scrs[i];
        if (front_scr && front_scr->mode == 1 && !d55)
            d55_open(front_scr, 1);
    }
    relink();
    for (int i = 0; i < NSPR; i++)
        if (sprs[i].s == s)
            sprs[i].s = 0;
    if (s->cop)
        FreeVec(s->cop);
    fontclose(s);
    FreeVec(s->mem);
    FreeVec(s);
    return 1;
}
/* ShowTitle(screen a0, showIt d0) (-282): the bar in front of the backdrop windows, or behind them */
void c_ShowTitle(u8 *sc, u16 on)
{
    struct zs *s = of_screen(sc);
    if (!s || !on == !s->showtitle)
        return;
    direct_off(s, 1);
    s->showtitle = on != 0;
    P16(sc, SC_Flags) = (u16)(on ? P16(sc, SC_Flags) | SHOWTITLE : P16(sc, SC_Flags) & ~SHOWTITLE);
    refresh(s, rect(0, 0, s->w, s->barh + 1));
    direct_on(s);
}
/* PubScreenStatus(screen a0, flags d0) (-552): PSNF_PRIVATE 1 set or cleared; the answer the old flags in bit 0 of
 * a result whose bit 0 is 1 on success (the autodoc: 0 when the screen cannot be made private) */
u32 c_PubScreenStatus(u8 *sc, u16 fl)
{
    struct zs *s = of_screen(sc);
    if (!s || !s->ispub)
        return 0;
    u32 old = s->priv;
    s->priv = (u8)(fl & 1);
    return old ? 1 : 1;
}
/* MakeScreen (-378), RethinkDisplay (-390), RemakeDisplay (-384), ScrollVPort (graphics -588): the RasInfo's
 * BitMap and RyOffset shown (SS_PLANES: the BitMap's lines from there) */
static void scroll(struct zs *s)
{
    u8 *ri = (u8 *)P32(s->sc, SC_ViewPort + VP_RasInfo);
    int deep = s->mode == 2 && s->deep, mw = deep ? s->vw : s->showw, mh = deep ? s->vh : s->showh;
    s16 ry = ri ? *(s16 *)(ri + 10) : 0, rx = ri && (s->hscroll || deep) ? *(s16 *)(ri + 8) : 0;
    if (ry < 0) ry = 0;
    if (ry > s->h - mh) ry = (s16)(s->h - mh);
    if (rx < 0) rx = 0;
    if (rx > s->w - mw) rx = (s16)(s->w - mw);
    if (s->hires && !(conminfo & CONMI_AGA))
        rx &= ~1;                       /* (OCS/ECS hires: BPLCON1 counts lores pixels, two of these) */
    if (ry == s->ry && rx == s->rx)
        return;
    int dx = rx != s->rx;
    s->ry = ry, s->rx = rx;
    mark(s, srect(s));                  /* (its window; nothing for a screen of the display's own) */
    if (d55 == s) {
        int r1 = dx ? copper_set(s) : 0, r2 = rt->dpy(DPY_SCR_SET, SS_PLANES, shown_off(s), 0, 0);
        if (rt->debug || r1 < 0 || r2 < 0) {
            char m[100], *p = str(m, "screen scrolled to ");
            p = num(p, (u32)rx), p = str(p, ","), p = num(p, (u32)ry);
            if (r1 < 0 || r2 < 0)
                p = str(p, r1 < 0 ? ": its BPLCON1 refused" : ": its planes' offset refused");
            say(m);
        }
    }
}
/* ---- user Copper lists (23.23): UCopperListInit, CMove, CWait, CBump, FreeCopList, FreeVPortCopLists (graphics) are
 * ucop.h's. MakeScreen and RethinkDisplay read the ViewPort's list (UCopIns, 20): what it does to the colours is shown,
 * by the display's own Copper list on a screen of its own, line by line in a deep desktop's window; its other registers are
 * said once with ZINE_GDEBUG ---- */
static u32 zx_AllocMem(u32 n, u32 f) { return AllocVec(n, f); }
static void zx_FreeMem(u32 p, u32 n) { (void)n; FreeVec((void *)p); }
static u32 c_TypeOfMem(u32 a) { u32 r[14] = { [A(1)] = a }; return zl_call(zl_sys, -534, r); }
#include "../ucop.h"
/* the list's instructions in turn; into the colours at o when it is there; the colours it sets, *sum of all it holds */
static u32 ucop_read(const struct zs *s, struct zcop *o, u32 *sum)
{
    const u8 *ucl = (const u8 *)P32(s->sc, SC_ViewPort + 20);
    u32 n = 0, h = 0, con3 = 0;
    int y = 0, x = 0;
    u16 hi[32] = { 0 };                 /* (LOCT writes the low four bits: the high ones are the last MOVE's) */
    for (u32 g = 0; ucl && c_TypeOfMem((u32)ucl) && g < 64; ucl = (const u8 *)P32(ucl, 0), g++)
        for (const u8 *cl = (const u8 *)P32(ucl, 4); cl_mine(cl) && n < 4096; cl = (const u8 *)P32(cl, 0)) {
            const u16 *i = (const u16 *)P32(cl, 12);
            for (u32 c = P16(cl, 28); c-- && n < 4096; i += 3) {
                h = (h << 5 | h >> 27) ^ ((u32)i[0] << 30) ^ ((u32)i[1] << 16 | i[2]);
                if ((i[0] & 3) == 1) {          /* a wait: beam lines of the ViewPort, the copper's horizontal position */
                    int v = (s16)i[1] * (s->lace ? 2 : 1), p = (i[2] & 0xFE) * 2 - 0x81;
                    if (s->hires)
                        p *= 2;
                    if (p < 0)
                        p = 0;
                    if (p >= s->showw)
                        p = 0, v += s->lace ? 2 : 1;
                    if (v > y || (v == y && p > x))     /* (never back: the beam is past it) */
                        y = v, x = p;
                } else if (!(i[0] & 3) && (i[1] & 0x1FE) == 0x106)
                    con3 = i[2];
                else if (!(i[0] & 3) && (i[1] & 0x1FE) >= 0x180 && (i[1] & 0x1FE) < 0x1C0) {
                    u32 r = ((i[1] & 0x1FEu) - 0x180) / 2, v = i[2] & 0xFFF;
                    u32 rgb = c12((u16)v);
                    if (con3 & 0x200)
                        rgb = (c12(hi[r]) & 0xF0F0F0u) | (rgb & 0x0F0F0Fu);
                    else
                        hi[r] = (u16)v;
                    if (o)
                        o[n] = (struct zcop){ (u16)y, (u16)(o && s->mode == 1 ? x : 0), (u16)(r + (con3 >> 13) * 32), 0, rgb };
                    if (o && s->mode != 1 && x > s->showw / 2)
                        o[n].y = (u16)(y + 1);  /* (a window's picture changes colours at a line's start) */
                    n++;
                }
            }
        }
    *sum = h ^ n;
    return n;
}
static void ucop(struct zs *s)
{
    u32 sum, n = 0;
    if (P32(s->sc, SC_ViewPort + 20) || s->ncop)
        n = ucop_read(s, 0, &sum);
    else
        return;
    if (n == s->ncop && sum == s->ucsum)
        return;
    struct zcop *c = n ? (struct zcop *)AllocVec(n * sizeof *c, MEMF_PUBLIC) : 0;
    if (!c)
        n = 0;
    else
        ucop_read(s, c, &sum);
    if (s->cop)
        FreeVec(s->cop);
    s->cop = c, s->ncop = n, s->ucsum = sum;
    mark(s, srect(s));
    if (d55 != s)
        return;
    int r = 0;
    if (n * 2 + 1 > s->copmax && s->copmax < DPYSCR_COPMAX) {   /* (opened without room for them: opened again) */
        int f = infront;
        d55_close();
        r = d55_open(s, f);
    } else
        r = copper_set(s);
    static u8 said;
    if (r < 0 && !said++)
        say("the display refused the colours of its Copper list");
}
/* (23.27) a BitMap of the program's own in the ViewPort's RasInfo: shown, as the Copper list made from it would. One with
 * fewer planes than the screen: the others empty. The Screen's RastPort keeps its BitMap */
static void raster(struct zs *s)
{
    u8 *vp = s->sc + SC_ViewPort, *ri = (u8 *)P32(vp, VP_RasInfo), *rp = s->sc + SC_RastPort;
    if (!ri || !c_TypeOfMem((u32)ri) || busy(s))
        return;
    u32 bm = P32(ri, 4), was = P32(rp, RP_BitMap), mine = bm == (u32)s->sc + SC_BitMap;
    for (int k = 0; k < NSCR * NSB; k++)
        mine |= sbs[k] && sbs[k]->s == s && sbs[k]->bm == bm;
    if (!bm || !c_TypeOfMem(bm) || (mine && bm == s->rasbm))
        return;
    u8 *b = (u8 *)bm;
    if (!mine) {
        static u8 said;
        u32 dep = P8(bm, BM_Depth);
        int k = s->rasof[1] == bm || (s->rasof[0] != bm && s->rasof[0] == s->rasbm);
        if (!dep || !same_kind(s, (u8 *)bm) || P16(bm, BM_Rows) < s->h || (s->mode == 2 && P16(bm, BM_BytesPerRow) != s->bpr)) {
            if (!said++)
                say("the ViewPort's own BitMap has another size than the screen: not shown");
            return;
        }
        if (dep < s->depth && !s->blank && !(s->blank = AllocVec((u32)P16(bm, BM_BytesPerRow) * P16(bm, BM_Rows),
                                                                 MEMF_PUBLIC | MEMF_CLEAR)))
            return;
        b = s->ras[k];
        zl_copy(b, (const void *)bm, BM_SIZEOF);
        P8(b, BM_Depth) = (u8)s->bits;
        for (u32 i = dep; i < s->depth; i++)
            P32(b, BM_Planes + 4 * i) = s->blank;
        int have = s->mode == 2;
        for (int i = 0; i < NSCR * NSB && !have; i++)
            have = sbs[i] && sbs[i]->s == s && sbs[i]->bm == (u32)b;
        if (!have && !c_AllocScreenBuffer(s->sc, b, 0))
            return;
        s->rasof[k] = bm;
    }
    direct_off(s, 1);
    c_ChangeVPBitMap(vp, b, 0);
    P32(ri, 4) = s->rasbm = bm;
    P32(rp, RP_BitMap) = was;
    if (!(s->apart = !mine))            /* (what the windows drew meanwhile) */
        for (int i = 0; i <= s->nl; i++) {
            struct zw *w = i < s->nl ? s->L[i] : &s->bar;
            show(w, rect(0, 0, w->w, w->h));
        }
}
static void remake(struct zs *s) { ucop(s), raster(s), scroll(s); }
u32 c_MakeScreen(u8 *sc) { struct zs *s = of_screen(sc); if (s) remake(s); return 0; }
u32 c_RethinkDisplay(void)
{
    for (int i = 0; i < NSCR; i++)
        if (scrs[i])
            remake(scrs[i]);
    return 0;
}
void c_ScrollVPort(u8 *vp) { struct zs *s = of_vpcm(vp); if (s) scroll(s); }
/* QueryOverscan(displayID a0, rect a1, type d0) (-474): the mode's nominal size (no overscan here) */
static int mode_dims(u32 id, int *w, int *h, int *depth);
u32 c_QueryOverscan(u32 id, s16 *r, u16 type)
{
    (void)type;
    int w, h, d;
    if (!r || mode_dims(id, &w, &h, &d) < 0)
        return 0;
    r[0] = r[1] = 0, r[2] = (s16)(w - 1), r[3] = (s16)(h - 1);
    return 1;
}
void c_MoveScreen(u8 *sc, s16 dx, s16 dy) { (void)sc, (void)dx, (void)dy; }     /* (displayd's screens do not move) */
void c_ScreenPosition(u8 *sc, u32 fl, s32 a, s32 b, s32 c, s32 d) { (void)sc, (void)fl, (void)a, (void)b, (void)c, (void)d; }

/* ---- the display database (graphics -792 on): the modes displayd shows, PAL or NTSC as the machine ---- */
static const u16 keys[] = { 0x0000, 0x0004, 0x8000, 0x8004, 0x0800, 0x0804, 0x8800, 0x8804, 0x0080, 0x0084 };
#define NKEYS (sizeof keys / 2)
static u32 monitor(void) { return (conminfo & CONM_NTSC) && !(conminfo & CONM_PAL) ? NTSC_MONITOR : PAL_MONITOR; }
static int mode_ok(u32 id)              /* 0, or DI_AVAIL_* */
{
    u32 mon = id & MONITOR_MASK, key = id & ~MONITOR_MASK;
    int aga = (conminfo & CONMI_AGA) != 0;
    if (cx() && cx()->mode(id, 0, 0) >= 0)
        return 0;
    if (mon != 0 && mon != PAL_MONITOR && mon != NTSC_MONITOR)
        return 2;                       /* DI_AVAIL_NOMONITOR */
    for (u32 i = 0; i < NKEYS; i++)
        if (key == keys[i])
            return (key & HIRES_KEY) && (key & HAM_KEY) && !aga ? 1 : 0;   /* (hires HAM: AGA's) */
    return 1;                           /* DI_AVAIL_NOCHIPS */
}
static int mode_dims(u32 id, int *w, int *h, int *depth)
{
    if (id == INVALID_ID || mode_ok(id))
        return -1;
    int f = cx() ? cx()->mode(id, w, h) : -1;
    if (f >= 0)
        return *depth = CX_DEPTH(f), 0;
    u32 mon = id & MONITOR_MASK, key = id & ~MONITOR_MASK;
    int pal = mon ? mon == PAL_MONITOR : monitor() == PAL_MONITOR, aga = (conminfo & CONMI_AGA) != 0;
    *w = key & HIRES_KEY ? 640 : 320;
    *h = (pal ? 256 : 200) << ((key & LACE_BIT) ? 1 : 0);
    *depth = key & HAM_KEY ? (aga ? 8 : 6) : key & EHB_KEY ? 6 : aga ? 8 : key & HIRES_KEY ? 4 : 5;
    return 0;
}
u32 c_GetVPModeID(u8 *vp)
{
    struct zs *s = of_vpcm(vp);
    if (s)
        return s->modeid;
    u8 *wb = rt->wb();
    if (!wb || vp != wb + SC_ViewPort)
        return INVALID_ID;
    int f = cx() ? cx_mark(wb + SC_BitMap) - 1 : -1, w, h, bw = 0;
    u32 best = 0;
    for (u32 c = f >= 0 ? cx()->next(0) : 0; c; c = cx()->next(c))     /* (D137: the desktop as a card's: the largest mode in it) */
        if (cx()->mode(c, &w, &h) == f && w <= P16(wb, SC_Width) && h <= P16(wb, SC_Height) && w >= bw)
            best = c, bw = w;
    return best ? best : (monitor() | HIRES_KEY);
}
u32 c_ModeNotAvailable(u32 id) { return id == INVALID_ID ? 1 : (u32)mode_ok(id); }
u32 c_FindDisplayInfo(u32 id)           /* a handle: the ID itself with a mark (GetDisplayInfoData takes the ID too) */
{
    return id != INVALID_ID && !mode_ok(id) ? (id | 0x80000000u) ^ 0x5A000000u : 0;
}
u32 c_NextDisplayInfo(u32 id)
{
    u32 mon = monitor();
    if (id == INVALID_ID)
        return mon | keys[0];
    if (cx() && cx()->mode(id, 0, 0) >= 0)     /* (D137: the card's after the chips') */
        return (mon = cx()->next(id)) ? mon : INVALID_ID;
    for (u32 i = 0; i + 1 < NKEYS; i++)
        if ((id & ~MONITOR_MASK) == keys[i])
            for (u32 j = i + 1; j < NKEYS; j++)
                if (!mode_ok(mon | keys[j]))
                    return mon | keys[j];
    return cx() ? cx()->next(0) : INVALID_ID;
}
u32 c_GetDisplayInfoData(u32 handle, u8 *buf, u32 size, u32 tag, u32 id)
{
    if (handle)                         /* (the ID counts only without a handle: the autodoc) */
        id = (handle ^ 0x5A000000u) & 0x7FFFFFFFu;
    int w, h, d;
    if (!buf || mode_dims(id, &w, &h, &d) < 0)
        return 0;
    u8 t[96];
    zero(t, sizeof t);
    int card = cx() && cx()->mode(id, 0, 0) >= 0;       /* (D137: one of a graphics card's) */
    u32 n = 0, key = card ? HIRES_KEY | LACE_BIT : id & ~MONITOR_MASK;
    int ntsc = !card && (id & MONITOR_MASK ? id & MONITOR_MASK : monitor()) == NTSC_MONITOR, aga = (conminfo & CONMI_AGA) != 0;
    P32(t, 0) = tag, P32(t, 4) = id;
    if (tag == 0x80000000u) {           /* DTAG_DISP: DisplayInfo, 56 bytes */
        n = 56;
        /* the flags AmigaOS 3.2.1 gives on an A1200 (measured, d57 23.15): sprites, genlock, draggable and so on for
         * every mode; DIPF_IS_WB (0x100) for the plain ones: ScreenMode and Overscan list only those */
        P32(t, 18) = (key & LACE_BIT ? 1 : 0) | (key & HAM_KEY ? 8 : 0) | (key & EHB_KEY ? 0x1000 : 0) | 0x102AC0 |
                     (key & (HAM_KEY | EHB_KEY) ? 0 : 0x100) | (ntsc ? 0 : 0x20) | (aga ? 0xCC000 : 0) |
                     (aga && (key & HIRES_KEY) && (key & (HAM_KEY | EHB_KEY)) ? 0x10000 : 0);
        if (card)                       /* (neither laced nor the chips': DIPF_IS_WB, _DRAGGABLE, _DBUFFER, _FOREIGN) */
            P32(t, 18) = 0x80100300u;
        P16(t, 22) = (u16)(key & HIRES_KEY ? 22 : 44), P16(t, 24) = (u16)((ntsc ? 52 : 44) >> (key & LACE_BIT ? 1 : 0));
        P16(t, 26) = (u16)(key & HIRES_KEY ? 70 : 140), P16(t, 28) = 8, P16(t, 30) = aga ? 65535 : 4096;
        P16(t, 32) = P16(t, 34) = ntsc ? 52 : 44;   /* SpriteResolution */
        P8(t, 40) = P8(t, 41) = P8(t, 42) = aga ? 8 : 4;
    } else if (tag == 0x80001000u) {    /* DTAG_DIMS: DimensionInfo, 88 bytes */
        n = 88;
        P16(t, 16) = (u16)d, P16(t, 18) = key & HIRES_KEY ? 32 : 16, P16(t, 20) = 1, P16(t, 22) = 16368, P16(t, 24) = 16384;
        for (int r = 0; r < 5; r++)
            P16(t, 26 + 8 * r) = 0, P16(t, 28 + 8 * r) = 0, P16(t, 30 + 8 * r) = (u16)(w - 1), P16(t, 32 + 8 * r) = (u16)(h - 1);
        /* MaxOScan and VideoOScan as AmigaOS has them (Overscan lists no monitor without them); QueryOverscan and
         * SA_Overscan keep to the nominal size, which is what is shown */
        int m = key & HIRES_KEY ? 2 : 1, l = key & LACE_BIT ? 2 : 1;
        for (int r = 1; r < 3 && !card; r++)
            P16(t, 26 + 8 * r) = (u16)(-36 * m), P16(t, 28 + 8 * r) = (u16)((ntsc ? -23 : -15) * l),
            P16(t, 30 + 8 * r) = (u16)((r == 1 ? 326 : 332) * m - 1), P16(t, 32 + 8 * r) = (u16)((ntsc ? 218 : 268) * l - 1);
    } else if (tag == 0x80002000u) {    /* DTAG_MNTR: MonitorInfo, 96 bytes (22: HippoPlayer divides by its rows) */
        n = 96;
        if (ntsc == (monitor() == NTSC_MONITOR))
            P32(t, 16) = P32(rt->gfx, GB_default_monitor);              /* (as AmigaOS: none for the other one) */
        P16(t, 20) = P16(t, 80) = 129, P16(t, 22) = P16(t, 82) = 44;    /* the view's position, the default one */
        P16(t, 24) = 44, P16(t, 26) = ntsc ? 52 : 44;                   /* ViewResolution */
        P16(t, 28) = 93, P16(t, 30) = ntsc ? 21 : 29, P16(t, 32) = 136, P16(t, 34) = ntsc ? 63 : 57;    /* its range */
        P16(t, 76) = 22, P16(t, 78) = ntsc ? 26 : 22;                   /* MouseTicks */
        P16(t, 36) = ntsc ? 262 : 312, P16(t, 38) = 226;                /* a frame's rows, a row's colour clocks */
        P16(t, 40) = ntsc ? 21 : 29;
        if (card)
            P16(t, 36) = (u16)(h + h / 16), P32(t, 16) = 0;
        P32(t, 84) = card ? id : (ntsc ? NTSC_MONITOR : PAL_MONITOR) | HIRES_KEY;   /* PreferredModeID */
    } else if (tag == 0x80003000u) {    /* DTAG_NAME: NameInfo, 56 bytes */
        n = 56;
        if (card) {
            cx()->name(id, (char *)t + 16);
            goto have;
        }
        char *p = str((char *)t + 16, ntsc ? "NTSC:" : "PAL:");
        p = str(p, key & HIRES_KEY ? "High Res" : "Low Res");
        if (key & LACE_BIT) p = str(p, " Laced");
        if (key & HAM_KEY) p = str(p, " HAM");
        if (key & EHB_KEY) str(p, " EHB");
    } else
        return 0;
have:
    P32(t, 12) = (n - 16) / 8;          /* (the local data's length in double longwords) */
    if (n != 56 || tag == 0x80000000u)  /* (AmigaOS leaves the reserved longs at the end out: 48, 66, 88) */
        n = n == 96 ? 88 : n == 88 ? 66 : 48;
    if (n > size)
        n = size;
    zl_copy(buf, t, n);
    return n;
}
/* BestModeIDA(tags a0) (-1050): BIDTAG_NominalWidth/Height, DesiredWidth/Height, Depth, DIPFMustHave (HAM, EHB,
 * LACE), MonitorID, SourceID and ViewPort (their mode's size and kind, where no tag says otherwise); the smallest mode
 * that holds them. Without a size 640 x 200, as the autodoc and AmigaOS 3.2.1 have it */
u32 c_BestModeIDA(const u32 *tags)
{
    int W = 0, H = 0, D = 0, w, h, d;
    u32 must = 0, mon = 0, src = INVALID_ID;
    u8 *vp = 0;
    for (const u32 *l = tags, *t; (t = nexttag(&l));) {
        u32 tag = t[0] - TAG_USER;
        if (tag == 4 || tag == 6) W = (int)t[1];        /* BIDTAG_NominalWidth, DesiredWidth */
        if (tag == 5 || tag == 7) H = (int)t[1];        /* ... Height */
        if (tag == 8) D = (int)t[1];                    /* BIDTAG_Depth */
        if (tag == 1) must = t[1];                      /* BIDTAG_DIPFMustHave */
        if (tag == 3) vp = (u8 *)t[1];                  /* BIDTAG_ViewPort */
        if (tag == 9) mon = t[1] & MONITOR_MASK;        /* BIDTAG_MonitorID */
        if (tag == 10) src = t[1];                      /* BIDTAG_SourceID */
    }
    if (vp) {
        u8 *ri = (u8 *)P32(vp, 36), *bm = ri ? (u8 *)P32(ri, 4) : 0;    /* RasInfo, its BitMap */
        if (src == INVALID_ID) src = c_GetVPModeID(vp);
        if (!D && bm) D = P8(bm, 5);
    }
    if (mode_dims(src, &w, &h, &d) == 0) {
        if (!W) W = w;
        if (!H) H = h;
        must |= (src & HAM_KEY ? 8 : 0) | (src & EHB_KEY ? 0x1000 : 0);
    }
    if (D > 8 || (src != INVALID_ID && cx() && cx()->mode(src, 0, 0) >= 0)) {   /* (D137: only a card has those) */
        u32 best = INVALID_ID;
        int bw = 0, bh = 0;
        if (D <= 0) D = 8;
        for (u32 c = cx() ? cx()->next(0) : 0; c; c = cx()->next(c))
            if (!mode_dims(c, &w, &h, &d) && (D > 16 ? d == 32 : D > 8 ? d == 16 : d == 8) && w >= W && h >= H &&
                (best == INVALID_ID || (u32)w * h < (u32)bw * bh))
                best = c, bw = w, bh = h;
        return must & 0x1008 ? INVALID_ID : best;
    }
    if (mon != PAL_MONITOR && mon != NTSC_MONITOR) mon = monitor();
    if (!W) W = mode_dims(mon | HIRES_KEY, &w, &h, &d) == 0 && D > d ? 320 : 640;    /* (OCS: 32 colours in low res) */
    if (!H) H = 200;
    u32 key = (W > 320 ? HIRES_KEY : 0) | (H > (mon == PAL_MONITOR ? 256 : 200) || (must & 1) ? LACE_BIT : 0) |
              (must & 8 ? HAM_KEY : 0) | (must & 0x1000 ? EHB_KEY : 0);
    u32 id = mon | key;
    if (mode_dims(id, &w, &h, &d) < 0 || D > d)
        return INVALID_ID;
    return id;
}
