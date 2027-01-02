/* SPDX-License-Identifier: GPL-2.0-only */
/* displayd's windows (DESIGN D38 3.2-3.3, 6): stacking, the visible region of each, frames drawn from the manager's
 * style, and the kept copies.
 *
 * Smart refresh, as this server keeps it: a window that is not wholly on the screen keeps a copy of its inside in chip
 * RAM, so raising, uncovering or moving it is a copy and never asks its program to draw again. Its drawing goes to
 * the screen where it is visible and to the copy (a window wholly on the screen keeps none, and its drawing goes only
 * to the screen). The copy is taken from the screen at the moment the window starts to be covered, while it was still
 * whole, and freed when it is whole on the screen again. When the copies would pass the budget (256 KB, D38 6.2) a
 * window becomes simple refresh: what is uncovered is cleared and its program gets EV_EXPOSE for it. A window hidden
 * for a workspace gives its copy up (D38 revision 2).
 *
 * Every change (a new window, close, move, resize, raise, hide, show) goes through change(): the visible regions are
 * worked out again, copies taken where windows start to be covered, then what changed is painted back to front (the
 * background, each window's shadow, frame and inside), each pixel once. */
#include "dpyd.h"

struct win *wins;
u16 *order;
int norder;
struct dpystyle style;
int focus = -1;
int dragging;
static int dkeep = -1;                  /* a window moved whole: its kept copy stays for the drag (its inside's source) */
u32 nmoves, tmoves;
static u16 next_id = 1;
static void lift_end(void);
#ifdef ZENITH
struct dpystyle2 st2;                   /* D70 stage 4: frames from pictures (DPY_WM_STYLE2) while st2on */
int st2on;
struct ovl *ovls;
int novl;
static int gad_slot = -1, gad_g, gad_st;        /* the gadget shown under the pointer or pressed */
#define DPN_COPY 1                      /* (deep.h's: win.c has a dpx of its own) */
#endif

/* ---- geometry ---- */
/* managed: placed and kept on the screen as a normal window; framed: also drawn with the manager's frame (D57: a
 * WK_GUEST window is managed but draws its own Amiga frame) */
static int managed(const struct win *w) { return w->kind != WK_BAR && w->kind != WK_DESKTOP && w->kind != WK_OVERLAY; }
static int framed(const struct win *w) { return managed(w) && (w->kind != WK_GUEST || (w->flags & WF_FRAME)); }
#ifdef ZENITH
static int bl(const struct win *w) { return framed(w) ? st2on ? st2.left : style.left : 0; }
static int br(const struct win *w) { return framed(w) ? st2on ? st2.right : style.right : 0; }
/* the row of menu titles in w's frame, under the title bar (docs/d122-workbench-themes.md 3.9): its height, 0 none */
static int mrow(const struct win *w) { return st2on && st2.mrow && w->nmenu && framed(w) ? st2.mrow : 0; }
static int bt(const struct win *w) { return framed(w) ? st2on ? st2.top + mrow(w) : style.top : 0; }
static int bb(const struct win *w) { return framed(w) ? st2on ? st2.bottom : style.bottom : 0; }
static int sw(const struct win *w) { return framed(w) && !st2on ? style.shadow : 0; }
#else
static int bl(const struct win *w) { return framed(w) ? style.left : 0; }
static int br(const struct win *w) { return framed(w) ? style.right : 0; }
static int bt(const struct win *w) { return framed(w) ? style.top : 0; }
static int bb(const struct win *w) { return framed(w) ? style.bottom : 0; }
static int sw(const struct win *w) { return framed(w) ? style.shadow : 0; }
#endif
void win_frame_rect(const struct win *w, struct rect *r)
{
    r->x0 = w->fx;
    r->y0 = w->fy;
    r->x1 = (s16)(w->fx + bl(w) + w->iw + br(w));
    r->y1 = (s16)(w->fy + bt(w) + w->ih + bb(w));
}
void win_inside(const struct win *w, struct rect *r)
{
    r->x0 = (s16)(w->fx + bl(w));
    r->y0 = (s16)(w->fy + bt(w));
    r->x1 = (s16)(r->x0 + w->iw);
    r->y1 = (s16)(r->y0 + w->ih);
}
#ifdef ZENITH
/* DS2_TAB (docs/d122-workbench-themes.md 3.10): the title bar is a tab on the frame's top left, as wide as its title and
 * its gadgets need; what is beside it is not the window's. w->tabw: the width its title asks for (tab_new) */
static int tabbed(const struct win *w) { return st2on && (st2.flags & DS2_TAB) && st2.title && framed(w); }
/* the title bar's rectangle: the frame's top lines, a tab's only its width; its gadgets' places are from its edges */
static void title_rect(const struct win *w, struct rect *t)
{
    win_frame_rect(w, t);
    t->y1 = (s16)(t->y0 + st2.title);
    if (tabbed(w) && t->x0 + w->tabw < t->x1)
        t->x1 = (s16)(t->x0 + w->tabw);
}
/* D70: the see-through corners' sizes of w's frame (at most half its width and height) */
static void corners(const struct win *w, int *rt, int *rb)
{
    struct rect f;
    win_frame_rect(w, &f);
    int fw = f.x1 - f.x0, fh = f.y1 - f.y0, m = (fw < fh ? fw : fh) / 2;
    *rt = tabbed(w) ? 0 : st2.rtop < m ? st2.rtop : m;
    *rb = st2.rbot < m ? st2.rbot : m;
}
#endif
/* the rectangles a window covers: the frame and the shadow's two strips (D70's frames: the frame but its corners,
 * which are the overlay band's with the shadow) */
static int outer(const struct win *w, struct rect *o)
{
    win_frame_rect(w, &o[0]);
#ifdef ZENITH
    if (st2on && framed(w)) {
        struct rect f = o[0];
        int rt, rb, n = 0;
        corners(w, &rt, &rb);
        if (tabbed(w)) {                /* (the tab, then the frame under it) */
            title_rect(w, &o[n++]);
            f.y0 = (s16)(f.y0 + st2.title);
        }
        if (rt)
            o[n++] = (struct rect){ (s16)(f.x0 + rt), f.y0, (s16)(f.x1 - rt), (s16)(f.y0 + rt) };
        o[n++] = (struct rect){ f.x0, (s16)(f.y0 + rt), f.x1, (s16)(f.y1 - rb) };
        if (rb)
            o[n++] = (struct rect){ (s16)(f.x0 + rb), (s16)(f.y1 - rb), (s16)(f.x1 - rb), f.y1 };
        return n;
    }
#endif
    int s = sw(w), n = 1;
    if (s) {
        o[1] = (struct rect){ o[0].x1, (s16)(o[0].y0 + s), (s16)(o[0].x1 + s), (s16)(o[0].y1 + s) };
        o[2] = (struct rect){ (s16)(o[0].x0 + s), o[0].y1, o[0].x1, (s16)(o[0].y1 + s) };
        n = 3;
    }
    return n;
}
/* a region copied by its pieces in use, not all RMAX (D125: whole-struct copies of every window's regions took
 * 3 ms of each window change on a 14 MHz 68020) */
static void rg_copy(struct region *d, const struct region *g)
{
    d->n = g->n;
    d->over = g->over;
    memcpy(d->r, g->r, (u32)g->n * sizeof g->r[0]);
}
static void bounds(const struct win *w, struct rect *b)
{
    win_frame_rect(w, b);
#ifdef ZENITH
    if (st2on && framed(w) && (st2.shadow[0] || st2.shadow[1])) {
        b->x0 = (s16)(b->x0 - st2.sext[0]);
        b->y0 = (s16)(b->y0 - st2.sext[1]);
        b->x1 = (s16)(b->x1 + st2.sext[2]);
        b->y1 = (s16)(b->y1 + st2.sext[3]);
        return;
    }
#endif
    b->x1 = (s16)(b->x1 + sw(w));
    b->y1 = (s16)(b->y1 + sw(w));
}
static int shown(const struct win *w) { return w->id && (w->state & WST_SHOWN) && !w->lifted; }
struct win *win_get(int id)
{
    for (int i = 0; i < NWIN; i++)
        if (wins[i].id && wins[i].id == id)
            return &wins[i];
    return 0;
}

static void pxp_forget(int s);          /* D113: the chip screen's frame bitmap (below) */

/* ---- the visible regions ---- */
#ifdef ZENITH
static void pix_forget(int s);          /* D78 12.5: the kept picture (below) */
static int pix_slot(void);
#endif
static void calc_vis(void)
{
#ifdef ZENITH
    pix_forget(-1);                     /* (a window's change: its place, what covers it, its kept copy) */
#endif
    for (int k = 0; k < norder; k++) {
        struct win *w = &wins[order[k]];
        w->vis.n = 0;
        if (!shown(w))
            continue;
        struct rect o[3];
        int n = outer(w, o);
        for (int i = 0; i < n; i++)
            rg_add(&w->vis, &o[i]);
        for (int j = k + 1; j < norder; j++) {
            struct win *a = &wins[order[j]];
            if (!shown(a))
                continue;
            struct rect ao[3];
            int an = outer(a, ao);
            for (int i = 0; i < an; i++)
                rg_sub(&w->vis, &ao[i]);
        }
        struct rect all = { 0, 0, (s16)scr.w, (s16)scr.h };
        rg_and(&w->vis, &all);
    }
#ifdef ZENITH
    novl = 0;                           /* D70: each window's overlay band where it shows, back to front */
    for (int k = 0; st2on && k < norder; k++) {
        struct win *w = &wins[order[k]];
        if (!shown(w) || !framed(w))
            continue;
        struct ovl *v = &ovls[novl];
        struct rect o[3], all = { 0, 0, (s16)scr.w, (s16)scr.h };
        win_frame_rect(w, &v->fr);
        bounds(w, &v->sh);
        rg_set(&v->rg, &v->sh);
        if (tabbed(w)) {                /* (beside a tab: nothing of the frame's to blend) */
            struct rect t, no = v->fr;
            title_rect(w, &t);
            no.x0 = t.x1;
            no.y1 = t.y1;
            rg_sub(&v->rg, &no);
        }
        for (int i = 0, n = outer(w, o); i < n; i++)
            rg_sub(&v->rg, &o[i]);
        for (int j = k + 1; j < norder && v->rg.n; j++) {
            struct win *a = &wins[order[j]];
            if (!shown(a))
                continue;
            for (int i = 0, n = outer(a, o); i < n; i++)
                rg_sub(&v->rg, &o[i]);
        }
        rg_and(&v->rg, &all);
        if (v->rg.n) {
            v->slot = order[k];
            novl++;
        }
    }
#endif
}
/* the inside wholly visible on the screen */
static int whole(const struct win *w, const struct region *vis)
{
    struct rect in;
    win_inside(w, &in);
    if (in.x0 < 0 || in.y0 < 0 || in.x1 > scr.w || in.y1 > scr.h)
        return 0;
    struct region g;
    rg_set(&g, &in);
    for (int i = 0; i < vis->n; i++)
        rg_sub(&g, &vis->r[i]);
    return g.n == 0 && !g.over;         /* pieces dropped: not known to be whole */
}

/* ---- painting ---- */
static int gad_x(int i, const struct rect *f)
{
    int g = style.gadx[i];
    return g >= 128 ? f->x1 - (g - 128) : f->x0 + g;
}
#ifdef ZENITH
/* ---- D70 stage 4: frames from pictures (DPY_WM_STYLE2): the frame's opaque part, its title and gadgets; the
 * shadow and the corners are the push's (draw.c ovl_draw) ---- */
static struct bm *s2img(int id)
{
    struct bm *b = 0;
    if (id)
        dpy_image(id, -1, &b);
    return b && b->p && DEEP_BM(b) ? b : 0;
}
/* the gadgets: 0 close, 1 minimise, 2 zoom (gad, gadx), D122: 3 iconify, 4 depth, 5 front, 6 back (gad2, gadx2), 7 the
 * size gadget (gad2, the frame's bottom right corner) */
#define NGAD2 8
#define GSIZE 7
static int gad2_place(int i) { return i < 3 ? st2.gadx[i] : i < GSIZE ? st2.gadx2[i - 3] : 1; }
static int gad2_x(int i, const struct rect *f)
{
    int g = gad2_place(i);
    return g >= 128 ? f->x1 - (g - 128) : f->x0 + g;
}
static u16 gad2_id(int i, int st) { return i < 3 ? st2.gad[3 * i + st] : st2.gad2[3 * (i - 3) + st]; }
/* gadget i's picture in state st (one it lacks: the normal one), 0 none */
static struct bm *gad2(int i, int st)
{
    struct bm *b = st ? s2img(gad2_id(i, st)) : 0;
    return b ? b : s2img(gad2_id(i, 0));
}
static int gad2_rect(int i, const struct win *w, struct rect *d)
{
    struct rect fr, *f = &fr;
    if (i == GSIZE)
        win_frame_rect(w, f);
    else
        title_rect(w, f);
    struct bm *b = gad2_place(i) ? gad2(i, 0) : 0;
    if (!b)
        return 0;
    if (i == GSIZE) {                   /* (the size gadget: right and bottom aligned in the frame) */
        d->x0 = (s16)(f->x1 - b->w);
        d->y0 = (s16)(f->y1 - b->h);
    } else {
        d->x0 = (s16)gad2_x(i, f);
        d->y0 = (s16)(f->y0 + st2.gady);
    }
    d->x1 = (s16)(d->x0 + b->w);
    d->y1 = (s16)(d->y0 + b->h);
    return 1;
}
/* the title's room in t, the title bar: between the gadgets, st2.tpad from them and from the edges */
static void title_room(const struct win *w, const struct rect *t, int *lx, int *rx)
{
    struct rect d;
    int pad = st2.tpad;
    *lx = t->x0 + pad;
    *rx = t->x1 - pad;
    for (int i = 0; i < NGAD2 - 1; i++)
        if (gad2_rect(i, w, &d)) {
            if (gad2_place(i) < 128 && d.x1 + pad > *lx) *lx = d.x1 + pad;
            if (gad2_place(i) >= 128 && d.x0 - pad < *rx) *rx = d.x0 - pad;
        }
}
/* the width s's title asks of its tab, noted (a new title, a new style) -> 1 if it is another one */
static int tab_new(int s)
{
    struct win *w = &wins[s];
    struct rect f;
    int lx, rx, was = w->tabw;
    if (!tabbed(w))
        return 0;
    w->tabw = 0x7FFF;                 /* (the room beside the title, measured on the whole width) */
    title_rect(w, &f);
    title_room(w, &f, &lx, &rx);
    int n = (lx - f.x0) + font_rw(font_rok(st2.font ? st2.font : DPYF_UI), (const u8 *)w->title, strlen(w->title)) +
            (f.x1 - rx);
    w->tabw = (s16)(n < 0x7000 ? n : 0x7000);
    return w->tabw != was;
}
static int mr_slot = -1, mr_id, mr_open;        /* the row whose title mr_open is drawn as open (its menu is) */
static int mr_openof(const struct win *w) { return mr_slot >= 0 && w == &wins[mr_slot] && w->id == mr_id ? mr_open : -1; }
static int mrow_rect(const struct win *w, struct rect *r)
{
    int h = mrow(w);
    win_inside(w, r);
    r->y1 = r->y0;
    r->y0 = (s16)(r->y0 - h);
    return h != 0;
}
/* the next title of the row from *at in the menus' text: its words, its cell's right (its left x0) -> 1, 0 no more */
static int mrow_next(const struct win *w, u32 *at, int f, int x0, const u8 **t, u32 *n, int *off, int *x1)
{
    u32 i = *at;
    if (i >= w->nmenu || !w->menu[i])
        return 0;
    *off = w->menu[i] == MNU_OFF;
    *t = (const u8 *)w->menu + i + *off;
    u32 b = i += (u32)*off;
    while (i < w->nmenu && w->menu[i] && w->menu[i] != '\t' && w->menu[i] != '\n')
        i++;
    *n = i - b;
    while (i < w->nmenu && w->menu[i] && w->menu[i] != '\n')
        i++;
    *at = i < w->nmenu && w->menu[i] ? i + 1 : i;
    *x1 = x0 + font_rw(f, *t, *n) + 2 * st2.mpad;
    return 1;
}
static int mrow_font(void) { return font_rok(st2.mfont ? st2.mfont : DPYF_UI); }
static void mrow_paint(const struct win *w, const struct rect *c)
{
    struct rect r, k;
    if (!mrow_rect(w, &r) || !r_and(&k, &r, c))
        return;
    bm_rfill(&scr, &k, st2.mrgb[0] | 0xFF000000u);
    int f = mrow_font(), y = r.y0 + (r.y1 - r.y0 - font_rh(f)) / 2, x = r.x0, x1, off, open = mr_openof(w);
    const u8 *t;
    u32 at = 0, n;
    for (int i = 0; i < DPY_MENUROW_N && x < k.x1 && mrow_next(w, &at, f, x, &t, &n, &off, &x1); i++, x = x1) {
        struct rect cell = { (s16)x, r.y0, (s16)(x1 < r.x1 ? x1 : r.x1), r.y1 }, kc;
        if (!n || !r_and(&kc, &cell, &k))
            continue;
        if (i == open)
            bm_rfill(&scr, &kc, st2.mrgb[3] | 0xFF000000u);
        font_rrun(&scr, x + st2.mpad, y, f, t, n, x1 - x - 2 * st2.mpad,
                  st2.mrgb[off ? 2 : i == open ? 4 : 1] | 0xFF000000u, 0, 0, &kc);
    }
}
#ifdef ZT_PROFILE
static void frame_paint2b(struct win *w, const struct rect *c);
static void frame_paint2(struct win *w, const struct rect *c)
{
    u32 t0 = sys_hrtime();
    frame_paint2b(w, c);
    prof[3] += sys_hrtime() - t0;
}
static void frame_paint2b(struct win *w, const struct rect *c)
#else
static void frame_paint2(struct win *w, const struct rect *c)
#endif
{
    int s = (int)(w - wins), act = s == focus;
    struct rect f, in, k, kb, d;
    win_frame_rect(w, &f);
    win_inside(w, &in);
    struct bm *fi = s2img(st2.frame[act]);
    struct region b;                    /* the border: the frame minus the inside, opaque */
    rg_set(&b, &f);
    rg_sub(&b, &in);
    struct rect bar, rest = f;
    title_rect(w, &bar);
    if (tabbed(w)) {                    /* the tab: the picture's top lines at the tab's width; the rest at the frame's */
        struct rect t = { bar.x0, bar.y0, bar.x1, f.y1 };
        if (r_and(&k, &bar, c)) {
            if (fi)
                bm_nine(&scr, fi, st2.fins[0], st2.fins[1], st2.fins[2], st2.fins[3], &t, &k, 255, DPN_COPY);
            else
                bm_rfill(&scr, &k, st2.frame_rgb[act] | 0xFF000000u);
        }
        rest.y1 = bar.y1;
        rg_sub(&b, &rest);
    }
    if (mrow_rect(w, &k)) {
        rg_sub(&b, &k);
        mrow_paint(w, c);
    }
    for (int i = 0; i < b.n; i++)
        if (r_and(&k, &b.r[i], c)) {
            if (fi)
                bm_nine(&scr, fi, st2.fins[0], st2.fins[1], st2.fins[2], st2.fins[3], &f, &k, 255, DPN_COPY);
            else
                bm_rfill(&scr, &k, st2.frame_rgb[act] | 0xFF000000u);
        }
    if (!st2.title || !r_and(&kb, &bar, c))
        return;
    int lx, rx;
    title_room(w, &bar, &lx, &rx);
    int tf = font_rok(st2.font ? st2.font : DPYF_UI), fh = font_rh(tf), tw;
    u32 tn = font_rfit(tf, (const u8 *)w->title, strlen(w->title), rx > lx ? rx - lx : 0, &tw);
    int x = st2.flags & DS2_CENTRE ? (bar.x0 + bar.x1 - tw) / 2 : lx;
    if (x + tw > rx) x = rx - tw;
    if (x < lx) x = lx;
    int y = st2.ty ? f.y0 + st2.ty : f.y0 + (st2.title - fh) / 2;
    struct rect tc = { (s16)lx, bar.y0, (s16)rx, bar.y1 }, kt;
    if (tn && r_and(&kt, &tc, &kb)) {
        if (st2.flags & DS2_TEXTBG) {   /* (D122: the title on its own fill over a striped bar) */
            struct rect tb = { (s16)(x - 2), (s16)(y - 1), (s16)(x + tw + 2), (s16)(y + fh + 1) }, kf;
            if (r_and(&kf, &tb, &kt))
                bm_rfill(&scr, &kf, st2.frame_rgb[act] | 0xFF000000u);
        }
        font_rrun(&scr, x, y, tf, (const u8 *)w->title, tn, tw, st2.title_rgb[act] | 0xFF000000u, 0, 0, &kt);
    }
    for (int i = 0; i < NGAD2 - 1; i++) {
        struct bm *g = gad2(i, s == gad_slot && i == gad_g ? gad_st : 0);
        if (g && gad2_rect(i, w, &d) && r_and(&k, &d, &kb))
            bm_rimage(g, 0, k.x0 - d.x0, k.y0 - d.y0, &scr, &k, 255);
    }
}
/* D122: the size gadget in the frame's bottom right corner (outside the title bar), clipped to c */
static void size_paint2(struct win *w, const struct rect *c)
{
    struct rect d, k;
    int s = (int)(w - wins);
    if (!st2.gad2[3 * (GSIZE - 3)])
        return;
    struct bm *g = gad2(GSIZE, s == gad_slot && gad_g == GSIZE ? gad_st : 0);
    if (!g || !gad2_rect(GSIZE, w, &d) || !r_and(&d, &d, c))
        return;
    struct rect in, k0;
    struct region b;                    /* (only on the border: never over the inside, the program's) */
    win_inside(w, &in);
    gad2_rect(GSIZE, w, &k0);
    rg_set(&b, &d);
    rg_sub(&b, &in);
    for (int i = 0; i < b.n; i++)
        if (r_and(&k, &b.r[i], &d))
            bm_rimage(g, 0, k.x0 - k0.x0, k.y0 - k0.y0, &scr, &k, 255);
}
#endif
/* the frame of w clipped to c (the shadow too) */
static void frame_paint(struct win *w, const struct rect *c)
{
#ifdef ZENITH
    if (st2on) {
        if (framed(w)) {                /* (a guest's window brings its own frame: nothing of ours over it, D57 22.6) */
            frame_paint2(w, c);
            size_paint2(w, c);
        }
        return;
    }
#endif
    struct rect f, in, k, t;
    int act = (int)(w - wins) == focus;
    win_frame_rect(w, &f);
    win_inside(w, &in);
    struct rect o[3];
    int n = outer(w, o);
    for (int i = 1; i < n; i++)
        if (r_and(&k, &o[i], c))
            bm_fill(&scr, &k, style.shadowc);
    /* the border: the frame minus the inside */
    struct region b;
    rg_set(&b, &f);
    rg_sub(&b, &in);
    for (int i = 0; i < b.n; i++)
        if (r_and(&k, &b.r[i], c))
            bm_fill(&scr, &k, style.border[act]);
    if (style.bevel) {
        struct rect l1 = { (s16)(f.x0 + 1), (s16)(f.y0 + 1), (s16)(f.x1 - 1), (s16)(f.y0 + 2) };
        struct rect l2 = { (s16)(f.x0 + 1), (s16)(f.y0 + 1), (s16)(f.x0 + 2), (s16)(f.y1 - 1) };
        struct rect d1 = { (s16)(f.x0 + 1), (s16)(f.y1 - 2), (s16)(f.x1 - 1), (s16)(f.y1 - 1) };
        struct rect d2 = { (s16)(f.x1 - 2), (s16)(f.y0 + 1), (s16)(f.x1 - 1), (s16)(f.y1 - 1) };
        if (r_and(&k, &l1, c)) bm_fill(&scr, &k, style.light);
        if (r_and(&k, &l2, c)) bm_fill(&scr, &k, style.light);
        if (r_and(&k, &d1, c)) bm_fill(&scr, &k, style.dark);
        if (r_and(&k, &d2, c)) bm_fill(&scr, &k, style.dark);
    }
    if (style.title && framed(w)) {
        int tx0 = f.x0 + 1, tx1 = f.x1 - 1, ty0 = f.y0 + 1, ty1 = f.y0 + 1 + style.title - 1;
        t = (struct rect){ (s16)tx0, (s16)ty0, (s16)tx1, (s16)ty1 };
        if (r_and(&k, &t, c)) {
            /* the title between the gadgets: after the left ones and a gap, before the right ones (a long one cut) */
            int lx = tx0 + 5, rx = tx1 - 4;
            for (int i = 0; i < 3; i++) {
                if (!style.gadx[i])
                    continue;
                struct bm *gi = 0;
                if (style.gad[i])
                    dpy_image(style.gad[i], -1, &gi);
                int gx = gad_x(i, &f), gw = gi ? gi->w : 8;
                if (style.gadx[i] < 128 && gx + gw + 6 > lx) lx = gx + gw + 6;
                if (style.gadx[i] >= 128 && gx - 4 < rx) rx = gx - 4;
            }
            /* the desktop's font (the 8 x 8 without one): a long title cut after its last whole character */
            int tf = font_id(DPYF_UI), fh = font_h(tf), tw;
            u32 tn = font_fit(tf, (const u8 *)w->title, strlen(w->title), rx - lx > 0 ? rx - lx : 0, &tw);
            int x = style.centre ? (tx0 + tx1 - tw) / 2 : lx;
            if (x < lx) x = lx;
            if (x + tw > rx) x = rx - tw;
            int y = ty0 + (style.title - 1 - fh) / 2, gy = ty0 + (style.title - 1 - 8) / 2;
            if (y < ty0) y = ty0;
            if (gy < ty0) gy = ty0;
            int patch = style.centre || (act && style.stripes);    /* the title on a plain patch over the stripes */
            int ppen = style.bar[0] == style.bar[1] || !style.stripes ? style.bar[act] : style.bar[0];
            /* every pixel once: the bar (and its stripes) beside the title, the patch around it, then the text */
            int px0 = patch ? x - 4 : x, px1 = patch ? x + tw + 4 : x + tw;
            for (int side = 0; side < 2; side++) {
                int a0 = side ? px1 : tx0, a1 = side ? tx1 : px0;
                if (a0 >= a1)
                    continue;
                struct rect s = { (s16)a0, (s16)ty0, (s16)a1, (s16)ty1 }, ks;
                if (!(act && style.stripes)) {
                    if (r_and(&ks, &s, &k)) bm_fill(&scr, &ks, style.bar[act]);
                    continue;
                }
                for (int yy = ty0; yy < ty1; yy++) {
                    struct rect l = { (s16)a0, (s16)yy, (s16)a1, (s16)(yy + 1) };
                    if (r_and(&ks, &l, &k))
                        bm_fill(&scr, &ks, (yy - ty0) & 1 ? style.stripes : style.bar[act]);
                }
            }
            struct rect pl = { (s16)px0, (s16)ty0, (s16)x, (s16)ty1 }, pr = { (s16)(x + tw), (s16)ty0, (s16)px1, (s16)ty1 },
                        tt = { (s16)x, (s16)ty0, (s16)(x + tw), (s16)y }, tb = { (s16)x, (s16)(y + fh), (s16)(x + tw), (s16)ty1 },
                        kp;
            if (r_and(&kp, &pl, &k)) bm_fill(&scr, &kp, ppen);
            if (r_and(&kp, &pr, &k)) bm_fill(&scr, &kp, ppen);
            if (r_and(&kp, &tt, &k)) bm_fill(&scr, &kp, patch ? ppen : style.bar[act]);
            if (r_and(&kp, &tb, &k)) bm_fill(&scr, &kp, patch ? ppen : style.bar[act]);
            struct rect tc = { (s16)x, (s16)ty0, (s16)(x + tw), (s16)ty1 };
            if (r_and(&kp, &tc, &k))
                font_run(&scr, x, y, tf, (const u8 *)w->title, tn, style.text[act], patch ? ppen : style.bar[act],
                         act ? TA_BOLD : 0, &kp);
            for (int i = 0; i < 3; i++) {
                if (!style.gadx[i])
                    continue;                   /* no such gadget in this style */
                int gx = gad_x(i, &f);
                struct bm *img;
                const u8 *m = style.gad[i] ? dpy_image(style.gad[i], -1, &img) : 0;
                if (style.gad[i] && img) {
                    struct rect d = { (s16)gx, (s16)(ty0 + (style.title - 1 - img->h) / 2), 0, 0 };
                    d.x1 = (s16)(d.x0 + img->w);
                    d.y1 = (s16)(d.y0 + img->h);
                    if (r_and(&k, &d, c) && r_and(&k, &k, &t))
                        bm_image(img, m, k.x0 - d.x0, k.y0 - d.y0, &scr, &k);
                } else if (!style.gad[i]) {
                    struct rect g = t;
                    if (r_and(&k, &g, c))
                        bm_text(&scr, gx, gy, font_glyph("x_o"[i]), style.text[act], style.bar[act], 0, &k);
                }
            }
        }
        struct rect sep = { (s16)tx0, (s16)ty1, (s16)tx1, (s16)(ty1 + 1) };   /* the line under the title */
        if (r_and(&k, &sep, c))
            bm_fill(&scr, &k, style.border[act]);
    }
}

static void expose(struct win *w, const struct rect *r)        /* r: on the screen */
{
    struct rect in;
    win_inside(w, &in);
    ev_win((int)(w - wins), EV_EXPOSE, 0, 0, r->x0 - in.x0, r->y0 - in.y0, r->x1 - r->x0, r->y1 - r->y0);
}

/* paint the damage d back to front; fresh[slot]: the parts of a window's inside that are newly visible (painted from
 * the copy, or cleared and exposed) - a part not fresh is on the screen already */
static struct region *fresh;
u32 npaints;
#ifdef ZENITH
static struct ovl *oovls;              /* the overlay band before the change (before()): where a shadow was */
static int onovl;
static void ovl_damage(const struct ovl *v, const struct rect *clip)   /* v's pieces within clip shown again */
{
    struct rect c;
    for (int j = 0; j < v->rg.n; j++)
        if (r_and(&c, &v->rg.r[j], clip))
            fb_damage(&c);
}
#endif
static struct region *ovis;
static u8 *omoved;
static int part;                        /* D69 17: only what changed is painted (after(): before() took the old state) */
/* r's pieces that some window covered before the change (the old visible regions together cover exactly what the
 * windows covered, each pixel in one): the background is painted there only, the rest of it is the background
 * already */
static void bg_fill(const struct rect *r)
{
    if (!part) {
        bm_fill(&scr, r, 0);
        return;
    }
    for (int i = 0; i < NWIN; i++)
        for (int j = 0; j < ovis[i].n; j++) {
            struct rect c;
            if (r_and(&c, r, &ovis[i].r[j]))
                bm_fill(&scr, &c, 0);
        }
}
#ifdef ZT_PROFILE
static void paint1(const struct rect *d);
static void paint(const struct rect *d)
{
    u32 t0 = sys_hrtime();
    paint1(d);
    prof[2] += sys_hrtime() - t0;
}
static void paint1(const struct rect *d)
#else
static void paint(const struct rect *d)
#endif
{
    npaints++;
#ifdef ZENITH
    static struct region bg, f;         /* (D70 stage 8: 516 bytes each with RMAX 64; paint is never re-entered) */
#else
    struct region bg;
#endif
    rg_set(&bg, d);
    for (int k = 0; k < norder; k++) {
        struct win *w = &wins[order[k]];
        if (!shown(w))
            continue;
        struct rect o[3];
        int n = outer(w, o);
        for (int i = 0; i < n; i++)
            rg_sub(&bg, &o[i]);
    }
    int full = bg.over;                 /* too many pieces: the whole damage cleared, every window drawn in it again */
    if (full)
        bm_fill(&scr, d, 0);
    else
        for (int i = 0; i < bg.n; i++)
            bg_fill(&bg.r[i]);
    for (int k = 0; k < norder; k++) {
        int s = order[k];
        struct win *w = &wins[s];
        if (!shown(w))
            continue;
        struct rect in;
        win_inside(w, &in);
        /* D69 17: a window that stayed where it was, shown before and now, shows every pixel it showed before (its
         * frame changes only through win_focus and win_title, painted at once; nothing here painted over it): only
         * what is newly visible (fresh) is painted. Otherwise, or when anything was dropped, all it shows in d */
        int only = part && !full && !omoved[s] && !fresh[s].over;
        const struct region *pv = only ? &fresh[s] : &w->vis;
        for (int i = 0; i < pv->n; i++) {
            struct rect c;
            if (r_and(&c, &pv->r[i], d))
                frame_paint(w, &c);
        }
        /* the inside from its kept copy, by the visible pieces (as they are cut, the copies keep their shift: a
         * piece cut at a fresh one's edge could need the CPU's copy); with `only` the pieces that meet a fresh one,
         * whose other pixels the copy writes with the values they show (the kept copy is drawn as the screen is) */
        for (int i = 0; w->back.p && i < w->vis.n; i++) {
            struct rect c, ci, k;
            if (!r_and(&c, &w->vis.r[i], d) || !r_and(&ci, &c, &in))
                continue;
            int meet = !only;
            for (int j = 0; !meet && j < fresh[s].n; j++)
                meet = r_and(&k, &ci, &fresh[s].r[j]);
            if (meet)
                bm_copy(&w->back, ci.x0 - in.x0, ci.y0 - in.y0, &scr, &ci);
        }
        if (w->back.p)
            continue;
#ifdef ZENITH
        rg_copy(&f, full || fresh[s].over ? &w->vis : &fresh[s]);
        rg_and(&f, d);
#else
        struct region f;
        rg_copy(&f, full || fresh[s].over ? &w->vis : &fresh[s]);
        rg_and(&f, d);
#endif
        const struct region *v = &w->vis;      /* fresh and visible: cleared, then the program draws it */
        for (int i = 0; i < f.n; i++)
            for (int j = 0; j < v->n; j++) {
                struct rect c;
                if (r_and(&c, &f.r[i], &v->r[j]) && r_and(&c, &c, &in)) {
                    bm_fill(&scr, &c, 0);
                    expose(w, &c);
                }
            }
    }
#ifdef ZENITH
    /* the overlay band blended again where it is and where it was within d (what was painted is pushed anyway): not
     * the whole of d, whose unchanged insides cost a 68020 as much again (docs/d70-zenith.md 22) */
    for (int i = 0; i < onovl; i++)
        ovl_damage(&oovls[i], d);
    for (int i = 0; i < novl; i++)
        ovl_damage(&ovls[i], d);
    onovl = 0;
#endif
}

/* ---- D125: a menu's save-under (Workbench's way: what a menu covers is copied out when it opens and back when it
 * closes, one copy, instead of the windows under it painted again and its desktop drawn by its program). One menu
 * of the manager's (a WK_BAR narrower than the screen) on the chipset's planes at a time. The copy stays right while
 * nothing under the menu changes: a window below it in the stacking order that draws, changes its frame, moves,
 * opens, closes or is shown or hidden over the copy's place drops it (su_touch), and the close then paints as
 * before ---- */
static struct bm su;                    /* what the menu covers (its bounds), su_slot's */
static int su_slot = -1, su_go;
static struct rect su_r;
static u8 *su_scr;                      /* the screen's planes it was taken from (a new mode: not those) */
static void su_off(void)
{
    if (su_slot >= 0)
        bm_free(&su);
    su_slot = -1;
}
static int below_su(int s)              /* s is under the menu in the stacking order */
{
    for (int k = 0; k < norder; k++) {
        if (order[k] == su_slot)
            return 0;
        if (order[k] == s)
            return 1;
    }
    return 0;
}
static void su_touch(int s, const struct rect *r)
{
    struct rect c;
    if (su_slot >= 0 && s != su_slot && r_and(&c, r, &su_r) && (s < 0 || below_su(s)))
        su_off();
}
static void su_save(int s)              /* s is about to be shown */
{
    struct win *w = &wins[s];
    if (su_slot >= 0 || w->kind != WK_BAR || w->iw >= scr.w || DEEP_BM(&scr) || CHUNKY_BM(&scr) || !scr.p)
        return;
    struct rect b, all = { 0, 0, (s16)scr.w, (s16)scr.h };
    bounds(w, &b);
    if (!r_and(&b, &b, &all))
        return;
    u32 need = (u32)(b.x1 - b.x0 + 15) / 16 * 2 * scr.depth * (u32)(b.y1 - b.y0);
    if (chip_used + need > chip_budget || bm_alloc_nz(&su, b.x1 - b.x0, b.y1 - b.y0, scr.depth) < 0) {
        su.p = 0;
        return;
    }
    struct rect d = { 0, 0, (s16)(b.x1 - b.x0), (s16)(b.y1 - b.y0) };
    bm_copy(&scr, b.x0, b.y0, &su, &d);
    su_slot = s;
    su_r = b;
    su_scr = scr.p;
}
/* the menu's place given back from the copy, when nothing above it is in d; 1 done (d painted) */
static int su_restore(const struct rect *dd)
{
    struct rect dv, all = { 0, 0, (s16)scr.w, (s16)scr.h }, *d = &dv;
    if (!r_and(&dv, dd, &all))
        return 0;
    if (!su_go || su_slot < 0 || su_scr != scr.p || d->x0 < su_r.x0 || d->y0 < su_r.y0 || d->x1 > su_r.x1 ||
        d->y1 > su_r.y1)
        return 0;
    int k = 0;
    while (k < norder && order[k] != su_slot)
        k++;
    int gone = k == norder;             /* (closed: out of the order; then every bar and overlay counts as in front) */
    for (k = gone ? 0 : k + 1; k < norder; k++) {  /* (a window in front of it: painted as before) */
        struct rect o[3], c;
        const struct win *w = &wins[order[k]];
        if (!shown(w) || (gone && w->kind != WK_BAR && w->kind != WK_OVERLAY))
            continue;
        int n = outer(w, o);
        for (int i = 0; i < n; i++)
            if (r_and(&c, &o[i], d))
                return 0;
    }
    bm_copy(&su, d->x0 - su_r.x0, d->y0 - su_r.y0, &scr, d);
    npaints++;
    return 1;
}

/* ---- the change ---- */
static struct rect *oin;
static u8 *owhole, *oshown;
static void before(void)
{
    drag_hide();                        /* no outline in what is copied or painted over */
#ifdef ZENITH
    onovl = novl;
    memcpy(oovls, ovls, (u32)novl * sizeof ovls[0]);
#endif
    for (int i = 0; i < NWIN; i++) {
        struct win *w = &wins[i];
        fresh[i].n = 0;
        if (w->id)
            rg_copy(&ovis[i], &w->vis);
        else
            ovis[i].n = ovis[i].over = 0;   /* (a closed slot's region is stale: never a window's place) */
        oshown[i] = (u8)shown(w);
        if (w->id)
            win_inside(w, &oin[i]);
        owhole[i] = (u8)(oshown[i] && whole(w, &w->vis));
    }
}
/* copy the inside from where it was on the screen (whole) into a new kept copy; 0 if none could be had */
static int keep(int s)
{
    struct win *w = &wins[s];
    if (w->back.p)
        return 1;
    if (w->simple || !w->iw || !w->ih || w->kind == WK_DESKTOP)
        return 0;                       /* the desktop is redrawn by its program: a whole screen's copy costs too much */
    u32 need = CHUNKY_BM(&scr) ? (u32)w->iw * w->ih : (u32)(w->iw + 15) / 16 * 2 * scr.depth * w->ih;
#ifdef ZENITH
    if (DEEP_BM(&scr))
        need = (u32)w->iw * w->ih * 4;
#endif
    if (chip_used + need > chip_budget || bm_alloc(&w->back, w->iw, w->ih, scr.depth) < 0) {
        w->back.p = 0;
        w->simple = 1;                  /* simple refresh from now on: its program draws what is uncovered */
        return 0;
    }
    struct rect d = { 0, 0, (s16)w->iw, (s16)w->ih };
    bm_copy(&scr, oin[s].x0, oin[s].y0, &w->back, &d);
    return 1;
}
/* after the change of state: vis again; copies where needed; paint d */
static void after(const struct rect *d)
{
    calc_vis();
    for (int i = 0; i < NWIN; i++) {
        struct win *w = &wins[i];
        if (!w->id)
            continue;
        struct rect in;
        win_inside(w, &in);
        int moved = oshown[i] && (in.x0 != oin[i].x0 || in.y0 != oin[i].y0);
        omoved[i] = (u8)(moved || !oshown[i]);
        int now = shown(w) && whole(w, &w->vis);
        if (owhole[i] && (!now || moved))
            keep(i);                    /* the screen still shows it whole where it was */
        /* fresh: what is visible now and was not (all of it if it moved or was not shown) */
        if (shown(w)) {
            rg_copy(&fresh[i], &w->vis);
            if (oshown[i] && !moved)
                for (int j = 0; j < ovis[i].n; j++)
                    rg_sub(&fresh[i], &ovis[i].r[j]);
        }
    }
    part = 1;                           /* (D69 17; not when an old region dropped pieces: those are on the
                                         * screen as they were, and only a full clear of d covers them) */
    for (int i = 0; i < NWIN; i++)
        if (ovis[i].over)
            part = 0;
    if (!su_restore(d))
        paint(d);
    if (su_go)                          /* (the menu closed or hidden: its copy goes, used or not) */
        su_off();
    su_go = 0;
    part = 0;
    drag_show();
    for (int i = 0; i < NWIN; i++) {    /* whole on the screen again: the copy goes */
        struct win *w = &wins[i];
        if (w->id && w->back.p && shown(w) && whole(w, &w->vis) && i != dkeep)
            bm_free(&w->back);
        if (w->id && shown(w) && whole(w, &w->vis))
            w->simple = 0;              /* a new try at keeping a copy next time */
    }
#ifdef ZENITH
    hover_again();                      /* D70: the window under a still pointer may have changed (EV_ENTER) */
#endif
}
static void damage_of(int s, struct rect *d, int first)
{
    struct rect b;
    bounds(&wins[s], &b);
    su_touch(s, &b);                    /* (D125: a window under a menu changes: its save-under is stale) */
    if (first) { *d = b; return; }
    if (b.x0 < d->x0) d->x0 = b.x0;
    if (b.y0 < d->y0) d->y0 = b.y0;
    if (b.x1 > d->x1) d->x1 = b.x1;
    if (b.y1 > d->y1) d->y1 = b.y1;
}

/* ---- the operations ---- */
static void order_rm(int s)
{
    int k = 0;
    for (int i = 0; i < norder; i++)
        if (order[i] != s)
            order[k++] = order[i];
    norder = k;
}
/* the stacking rule: desktops at the back, bars in front, the rest between; D72: overlays in front of all */
static int layer(const struct win *w)
{
    return w->kind == WK_DESKTOP ? 0 : w->kind == WK_BAR ? 2 : w->kind == WK_OVERLAY ? 3 : 1;
}
/* (D57 23.28) the windows that lie on window s (WS_OVER), k 0 on; -1 no more */
static int over_next(int s, int k)
{
    for (; k < NWIN; k++)
        if (k != s && wins[k].id && wins[k].over && wins[k].over == wins[s].id && wins[k].over != wins[k].id)
            return k;
    return -1;
}
static void order_put(int s, int back)
{
    order_rm(s);
    int L = layer(&wins[s]), i;
    if (back) {
        for (i = 0; i < norder && layer(&wins[order[i]]) < L; i++)
            ;
    } else {
        for (i = norder; i > 0 && layer(&wins[order[i - 1]]) > L; i--)
            ;
    }
    for (int j = norder; j > i; j--)
        order[j] = order[j - 1];
    order[i] = (u16)s;
    norder++;
}
static int clampsz(int v, int mn, int mx, int step, int base)
{
    if (mn && v < mn) v = mn;
    if (mx && v > mx) v = mx;
    if (step > 1) v = base + (v - base) / step * step;
    if (v < 1) v = 1;
    return v;
}

/* D38 "Windows stay on the screen": a framed window's frame top left (x, y) for an inside iw x ih, moved the least
 * so that the whole frame is on the screen, below a full-width bar along the top and above one along the bottom (one
 * taller than the room: its top at the top edge, the rest past the bottom) and across (one wider than the screen: its
 * left edge at the first column). x stays on the 8-pixel step. The pointer may go further; the window stops at the
 * edge. */
static void edges(int *top, int *bot)
{
    *top = 0;
    *bot = scr.h;
    for (int i = 0; i < NWIN; i++) {
        const struct win *b = &wins[i];
        if (!b->id || b->kind != WK_BAR || !(b->state & WST_SHOWN) || b->iw < scr.w)
            continue;                   /* a menu (narrower than the screen) is no edge */
        if (b->fy <= 0 && b->fy + b->ih > *top)
            *top = b->fy + b->ih;
        else if (b->fy > 0 && b->fy + b->ih >= scr.h && b->fy < *bot)
            *bot = b->fy;
    }
}
/* a frame's place with its inside on a whole byte of the planes (the chips' copies and drag); a deep screen has no
 * planes: any place (D70: a maximised window on the PiStorm's 1600 x 1200 sat 7 pixels in from both edges) */
static int xalign(const struct win *w, int x) { return DEEP_BM(&scr) ? x : ((x + bl(w)) & ~7) - bl(w); }
static void onscreen(const struct win *w, int iw, int ih, int *x, int *y)
{
    if (!managed(w))
        return;
    int top, bot;
    edges(&top, &bot);
    int xmin = DEEP_BM(&scr) ? 0 : ((bl(w) + 7) & ~7) - bl(w), xmax = xalign(w, scr.w - iw - br(w) - bl(w));
    int ymax = bot - bt(w) - ih - bb(w);        /* the whole frame above the bottom edge */
    if (iw + bl(w) + br(w) > scr.w)
        xmin = -bl(w);                  /* (no room for the side borders, maximised: the inside from the left edge, the borders outside) */
    if (*x > xmax) *x = xmax;
    if (*x < xmin) *x = xmin;
    if (*y > ymax) *y = ymax;
    if (*y < top) *y = top;             /* taller than the room: at the top, its bottom past the edge */
}
/* a bar or the frames changed: every other window back inside the edges (not one being dragged) */
static void reclamp(void)
{
    for (int i = 0; i < NWIN; i++) {
        struct win *w = &wins[i];
        if (!w->id || !w->placed || !managed(w) || w->lifted || dragging == i + 1)
            continue;
        int x = w->fx, y = w->fy;
        onscreen(w, w->iw, w->ih, &x, &y);
        if (x != w->fx || y != w->fy) {
            if (w->state & WST_SHOWN)
                win_place(i, x, y, w->iw, w->ih);
            else {
                if (w->kind == WK_GUEST)
                    ev_win(i, EV_MOVED, 0, 0, x, y, 0, 0);  /* D57 */
                w->fx = (s16)x;
                w->fy = (s16)y;
            }
        }
    }
}

int win_new(int cl, const struct dpywin *d)
{
    int s = -1;
    for (int i = 0; i < NWIN; i++)
        if (!wins[i].id) { s = i; break; }
    if (s < 0)
        return -ENOSPC;
    if (d->kind > WK_OVERLAY)
        return -EINVAL;
    if (d->kind == WK_OVERLAY)          /* (D72: one a client) */
        for (int i = 0; i < NWIN; i++)
            if (wins[i].id && wins[i].cl == cl && wins[i].kind == WK_OVERLAY)
                return -EBUSY;
    struct win *w = &wins[s];
    memset(w, 0, sizeof *w);
    do {                                /* a number no window has now (the 16 bits wrap) */
        w->id = next_id++;
        if (!next_id) next_id = 1;
    } while (win_get(w->id) != w);
    w->cl = (u8)cl;
    w->kind = (u8)d->kind;
    w->flags = d->flags;
    w->minw = d->minw; w->minh = d->minh; w->maxw = d->maxw; w->maxh = d->maxh;
    w->stepw = d->stepw; w->steph = d->steph;
    memcpy(w->title, d->title, DPY_TITLE);
    w->title[DPY_TITLE - 1] = 0;
#ifdef ZENITH
    tab_new(s);
#endif
    int iw = d->w ? d->w : 160, ih = d->h ? d->h : 80;
    if (w->kind == WK_DESKTOP) { iw = scr.w; ih = scr.h; }
    if (w->kind == WK_BAR && !d->w) iw = scr.w;    /* a bar: the screen's width unless asked (a menu: its own) */
    w->iw = (u16)clampsz(iw > scr.w ? scr.w : iw, w->minw, w->maxw, 0, 0);
    w->ih = (u16)clampsz(ih > scr.h ? scr.h : ih, w->minh, w->maxh, 0, 0);
    w->fx = d->x;
    w->fy = d->y;
    order_put(s, w->kind == WK_DESKTOP);
    return s;
}

void win_close(int s)
{
    struct win *w = &wins[s];
    for (int k = -1; (k = over_next(s, k + 1)) >= 0;)
        wins[k].over = 0;
    struct rect d;
    su_go = s == su_slot;               /* (D125: a menu's place from its save-under) */
    before();
    damage_of(s, &d, 1);
    int was = shown(w);
    if (focus == s)
        focus = -1;
#ifdef ZENITH
    if (gad_slot == s)
        gad_slot = -1;
#endif
    if (dragging == s + 1)
        dragging = 0;
    if (dkeep == s)
        dkeep = -1;
    if (w->lifted)
        lift_end();                     /* its place was painted when it was lifted: nothing to paint */
    bm_free(&w->back);
#ifdef ZENITH
    pix_forget(s);
#endif
    pxp_forget(s);                      /* (D113: the chip screen's frame bitmap, its chip RAM back) */
    free(w->menu);
    w->menu = 0;
    free(w->ui);                        /* (D24 parity) */
    w->ui = 0;
    w->nui = 0;
    w->id = 0;
    w->state = 0;
    if (w->ptr) {                       /* (D57 21.3: off the sprite before it is freed) */
        void *p = w->ptr;
        w->ptr = 0;
        ptr_update();
        free(p);
    }
    order_rm(s);
    if (was)
        after(&d);
    else {
        calc_vis();
        drag_show();
    }
}

/* a guest's own wish for a size is within its limits from now on: a fixed size becomes the new one (23.61: a window
 * without a size gadget may be any size its program says; the runtime holds the others to theirs) */
static void allow1(u16 *lo, u16 *hi, int v)
{
    if (*lo && *lo == *hi) *lo = *hi = (u16)v;
    else if (*lo > v) *lo = (u16)v;
    else if (*hi && *hi < v) *hi = (u16)v;
}
void win_allow(struct win *w, int iw, int ih)
{
    if (iw < 1 || ih < 1)
        return;
    allow1(&w->minw, &w->maxw, iw);
    allow1(&w->minh, &w->maxh, ih);
}
/* the frame's top left at x, y and the inside w x h; the inside's left edge on an 8-pixel column (D38 3.2) */
void win_place(int s, int x, int y, int iw, int ih)
{
    struct win *w = &wins[s];
    struct rect d;
    if (w->kind == WK_DESKTOP) { x = 0; y = 0; iw = scr.w; ih = scr.h; }
    iw = clampsz(iw, w->minw, w->maxw, w->stepw, w->stepw ? w->iw % w->stepw : 0);    /* steps from the size it has */
    ih = clampsz(ih, w->minh, w->maxh, w->steph, w->steph ? w->ih % w->steph : 0);
    if (iw > scr.w) iw = scr.w;
    if (ih > scr.h) ih = scr.h;
    if (x != w->fx || !w->placed)       /* (a new size alone keeps the place: re-aligned at every resize, a window
                                         * whose frame changed with the theme crept left a few pixels a change) */
        x = xalign(w, x);
    onscreen(w, iw, ih, &x, &y);
    int resized = iw != w->iw || ih != w->ih, moved = x != w->fx || y != w->fy;
    before();
    damage_of(s, &d, 1);
    if (resized)
        bm_free(&w->back);              /* a new size: the program draws it all again */
    w->fx = (s16)x;
    w->fy = (s16)y;
    w->iw = (u16)iw;
    w->ih = (u16)ih;
    w->placed = 1;
    damage_of(s, &d, 0);
    if (resized) {
        owhole[s] = 0;                  /* nothing of the old inside is kept */
        oshown[s] = 0;
        ev_win(s, EV_RESIZE, 0, 0, 0, 0, iw, ih);
    }
    if (moved && w->kind == WK_GUEST)   /* D57: a guest keeps its Window's LeftEdge/TopEdge */
        ev_win(s, EV_MOVED, 0, 0, x, y, 0, 0);
    if (shown(w) || oshown[s])
        after(&d);
    else {
        calc_vis();
        drag_show();
    }
    if (w->kind == WK_BAR)
        reclamp();
}

/* D57 FP_DEPTH: s is the front shown window of its layer */
int win_front(int s)
{
    int k = 0;
    while (k < norder && order[k] != s)
        k++;
    for (k++; k < norder; k++)
        if (shown(&wins[order[k]]) && layer(&wins[order[k]]) == layer(&wins[s]) && wins[order[k]].over != wins[s].id)
            return 0;
    return 1;
}
static void stack1(int s, int back)
{
    struct rect d;
    before();
    damage_of(s, &d, 1);
    order_put(s, back);
    if (shown(&wins[s]))
        after(&d);
    else {
        calc_vis();
        drag_show();
    }
}
/* to the front or the back of its layer, the windows that lie on it with it, on top of it */
void win_stack(int s, int back)
{
    if (!back)
        stack1(s, 0);
    for (int k = -1; (k = over_next(s, k + 1)) >= 0;)
        stack1(k, back);
    if (back)
        stack1(s, 1);
}

static void show1(int s, int show, int why);
void win_show(int s, int show, int why)
{
    show1(s, show, why);
    for (int k = -1; (k = over_next(s, k + 1)) >= 0;)       /* (hidden and shown with it, once it has been shown) */
        if (wins[k].placed)
            show1(k, show, why);
}
static void show1(int s, int show, int why)
{
    struct win *w = &wins[s];
    struct rect d;
    if (!w->placed && show) {           /* nobody placed it: below the last one (the fallback without a manager) */
        static int casc;
        int x = w->fx >= 0 ? w->fx : w->kind == WK_BAR ? 0 : 24 + 16 * (casc % 8);
        int y = w->fy >= 0 ? w->fy : w->kind == WK_BAR ? 0 : 16 + 12 * (casc % 8);
        casc++;
        win_place(s, x, y, w->iw, w->ih);
    }
    if (show && !(w->state & WST_SHOWN)) {    /* placed by the manager without DPY_WM_PLACE: on the screen too */
        int x = w->fx, y = w->fy;
        onscreen(w, w->iw, w->ih, &x, &y);
        w->fx = (s16)x;
        w->fy = (s16)y;
    }
    if (show && !shown(w))
        su_save(s);                     /* (D125: what a menu covers, kept until it goes) */
    su_go = !show && s == su_slot;
    before();
    damage_of(s, &d, 1);
    if (show)
        w->state = (u16)((w->state | WST_SHOWN) & ~(WST_MINIMISED | WST_WORKSPACE));
    else {
        w->state = (u16)((w->state & ~WST_SHOWN) | (why == HIDE_WORKSPACE ? WST_WORKSPACE : WST_MINIMISED));
        if (focus == s)
            focus = -1, ptr_update();
    }
    after(&d);
    if (!show && why == HIDE_WORKSPACE)
        bm_free(&w->back);              /* a workspace's window gives its copy up (D38 revision 2) */
    ev_win(s, EV_MINIMISED, 0, !show, 0, 0, 0, 0);
    if (show && w->kind == WK_BAR)
        reclamp();
}

void win_focus(int s)
{
    int old = focus;
    if (s == old)
        return;
    focus = s;
    drag_hide();
    /* D125: with the same border for active and inactive (all three themes), a new focus repaints the frames' top
     * (the title bar) only, not the sides and the bottom (the whole frames were drawn again) */
    int toponly = style.border[0] == style.border[1];
#ifdef ZENITH
    if (st2on)
        toponly = 0;                    /* (frames from pictures: an active and an inactive picture) */
#endif
    for (int k = 0; k < 2; k++) {
        int t = k ? s : old;
        if (t < 0 || !wins[t].id)
            continue;
        if (!shown(&wins[t])) {         /* (the managers focus a new window, then show it: nothing to paint, but its
                                         * program is told) */
            ev_win(t, EV_FOCUS, 0, k, 0, 0, 0, 0);
            continue;
        }
        struct win *w = &wins[t];
        struct rect f;
        win_frame_rect(w, &f);
        if (toponly && framed(w) && f.y1 > f.y0 + style.top)
            f.y1 = (s16)(f.y0 + style.top);
        su_touch(t, &f);
        for (int i = 0; i < w->vis.n; i++) {
            struct rect c;
            if (r_and(&c, &w->vis.r[i], &f))
                frame_paint(w, &c);
        }
        ev_win(t, EV_FOCUS, 0, k, 0, 0, 0, 0);
#ifdef ZENITH
        if (st2on) {                    /* the active shadow and corners: the band's pieces (the frame is painted) */
            struct rect b;
            bounds(w, &b);
            for (int i = 0; i < novl; i++)
                if (ovls[i].slot == t)
                    ovl_damage(&ovls[i], &b);
        }
#endif
    }
    drag_show();
    ptr_update();                       /* (D57 21.3: a guest window's own pointer while it has the focus) */
}

void win_title(int s)
{
    struct win *w = &wins[s];
    if (!shown(w) || !framed(w))        /* (a guest's window draws its title itself) */
        return;
    struct rect fb;
    bounds(w, &fb);
#ifdef ZENITH
    int was = w->tabw;
    if (tab_new(s)) {                   /* the tab's width: what is under it shows more or less */
        int now = w->tabw;
        w->tabw = (s16)was;
        before();
        w->tabw = (s16)now;
        after(&fb);
        if (!shown(w))
            return;
    }
#endif
    su_touch(s, &fb);
    drag_hide();
    for (int i = 0; i < w->vis.n; i++)
        frame_paint(w, &w->vis.r[i]);
    drag_show();
}

void win_style(const struct dpystyle *st)
{
    style = *st;
    for (int i = 0; i < NWIN; i++) {
        bm_free(&wins[i].back);
        if (wins[i].id && managed(&wins[i]) && !wins[i].lifted && dragging != i + 1) {
            int x = wins[i].fx, y = wins[i].fy;    /* new borders: still on the screen (all is painted again) */
            onscreen(&wins[i], wins[i].iw, wins[i].ih, &x, &y);
            if ((x != wins[i].fx || y != wins[i].fy) && wins[i].kind == WK_GUEST)
                ev_win(i, EV_MOVED, 0, 0, x, y, 0, 0);      /* D57 */
            wins[i].fx = (s16)x;
            wins[i].fy = (s16)y;
        }
    }
    win_redraw_all();
}

#ifdef ZENITH
/* D70 stage 4: frames from pictures (0: DPY_WM_STYLE's again); every copy dropped, all drawn again */
void win_style2(const struct dpystyle2 *st)
{
    drag_hide();                        /* (an outline drag's XOR off while all is painted: the manager's end) */
    if (st)
        st2 = *st;
    st2on = st != 0;
    gad_slot = -1;
    for (int i = 0; i < NWIN; i++)
        if (wins[i].id)
            tab_new(i);
    for (int i = 0; i < NWIN; i++) {
        if (i != dkeep)                 /* (a moving window's copy is its drag's source) */
            bm_free(&wins[i].back);
        if (wins[i].id && managed(&wins[i]) && !wins[i].lifted && dragging != i + 1) {
            int x = wins[i].fx, y = wins[i].fy;
            onscreen(&wins[i], wins[i].iw, wins[i].ih, &x, &y);
            if ((x != wins[i].fx || y != wins[i].fy) && wins[i].kind == WK_GUEST)
                ev_win(i, EV_MOVED, 0, 0, x, y, 0, 0);
            wins[i].fx = (s16)x;
            wins[i].fy = (s16)y;
        }
    }
    win_redraw_all();
    drag_show();
}
int win_gadget_at(int s, int x, int y)
{
    struct rect d;
    if (!st2on || s < 0 || !framed(&wins[s]))
        return -1;
    for (int i = 0; i < NGAD2; i++)
        if (gad2_rect(i, &wins[s], &d) && x >= d.x0 && x < d.x1 && y >= d.y0 && y < d.y1)
            return i;
    return -1;
}
/* D70 29: the frame's gadgets as WS_UI lines for wasabid (RM_GADGETS), the kinds an AmigaOS window's system gadgets
 * have in Wasabi ("close", "zoom", "drag", "size"; minimise is a "button"): "KIND X Y W H - ID NAME", X and Y from the
 * frame's top left, ID 1 close, 2 minimise, 3 maximise, 4 the title bar, 5 the size corner (D122: or the size
 * gadget), 6 depth, 7 iconify, 8 front, 9 back -> the bytes written (0: a window without them) */
int win_gadgets_ui(int s, char *t, int cap)
{
    static const char *const kd[9] = { "close", "button", "zoom", "drag", "size", "depth", "button", "depth", "depth" },
                      *const nm[9] = { "close", "minimize", "maximize", "title", "size", "depth", "iconify", "front",
                                       "back" };
    static const signed char gi[9] = { 0, 1, 2, -1, GSIZE, 4, 3, 5, 6 };  /* (D122: 6-9 after the older five) */
    struct rect f, d;
    int n = 0;
    if (!st2on || s < 0 || !wins[s].id || !framed(&wins[s]))
        return 0;
    win_frame_rect(&wins[s], &f);
    for (int i = 0; i < 9; i++) {
        if (i != 3 && i != 4 && !gad2_rect(gi[i], &wins[s], &d))
            continue;
        if (i == 3) {                   /* (the title bar: dragged by it) */
            if (!st2.title)
                continue;
            title_rect(&wins[s], &d);
        } else if (i == 4 && !gad2_rect(GSIZE, &wins[s], &d))     /* (win_at's corner, or the size gadget: a resize) */
            d = (struct rect){ (s16)(f.x1 - 12), (s16)(f.y1 - 12), f.x1, f.y1 };
        char l[64];
        int k = snprintf(l, sizeof l, "%s\t%d\t%d\t%d\t%d\t-\t%d\t%s\t\n", kd[i], d.x0 - f.x0, d.y0 - f.y0,
                         d.x1 - d.x0, d.y1 - d.y0, i + 1, nm[i]);
        if (k <= 0 || n + k > cap)
            break;
        memcpy(t + n, l, (u32)k);
        n += k;
    }
    return n;
}
static void gad_paint(int s, int g)
{
    struct win *w = &wins[s];
    struct rect d, c;
    if (!w->id || !shown(w) || !framed(w))
        return;
    if (!gad2_rect(g, w, &d))
        return;
    su_touch(s, &d);
    drag_hide();
    for (int i = 0; i < w->vis.n; i++)
        if (r_and(&c, &w->vis.r[i], &d))
            frame_paint(w, &c);
    drag_show();
}
/* the row alone again */
static void mrow_again(int s)
{
    struct win *w = &wins[s];
    struct rect r, c;
    if (!shown(w) || !mrow_rect(w, &r))
        return;
    su_touch(s, &r);
    drag_hide();
    for (int i = 0; i < w->vis.n; i++)
        if (r_and(&c, &w->vis.r[i], &r))
            mrow_paint(w, &c);
    drag_show();
}
/* s's menus: the first ones give its frame the row, the last ones gone take it away: the inside moves, its size stays
 * (less when the frame would be taller than the room) */
void win_menu(int s, char *t, u32 n)
{
    struct win *w = &wins[s];
    char *ot = w->menu;
    u16 on = w->nmenu;
    int was = bt(w);
    w->menu = t;
    w->nmenu = (u16)n;
    if (bt(w) == was) {
        free(ot);
        mrow_again(s);
        return;
    }
    int top, bot, x = w->fx, y = w->fy, ih = w->ih;
    edges(&top, &bot);
    if (bt(w) > was && bt(w) + ih + bb(w) > bot - top)
        ih = clampsz(bot - top - bt(w) - bb(w), w->minh, 0, w->steph, w->steph ? w->ih % w->steph : 0);
    if (w->placed)
        onscreen(w, w->iw, ih, &x, &y);
    struct rect d;
    w->menu = ot;                       /* (the old state as it is on the screen) */
    w->nmenu = on;
    before();
    damage_of(s, &d, 1);
    w->menu = t;
    w->nmenu = (u16)n;
    free(ot);
    w->fx = (s16)x;
    w->fy = (s16)y;
    if (ih != w->ih) {
        bm_free(&w->back);
        w->ih = (u16)ih;
        owhole[s] = oshown[s] = 0;
        ev_win(s, EV_RESIZE, 0, 0, 0, 0, w->iw, ih);
    }
    damage_of(s, &d, 0);
    if (shown(w))
        after(&d);
    else {
        calc_vis();
        drag_show();
    }
}
int win_menurow(int s, struct dpymenurow *o, int open)
{
    struct win *w = &wins[s];
    struct rect r;
    int old = mr_slot, oid = mr_id, oo = mr_open;
    if (!mrow_rect(w, &r))
        return -ENOENT;
    if (open || mr_openof(w) >= 0) {
        mr_slot = open ? s : -1;
        mr_id = w->id;
        mr_open = open - 1;
        if (old >= 0 && old != s && wins[old].id == oid)
            mrow_again(old);
        if (mr_slot != old || mr_id != oid || mr_open != oo)
            mrow_again(s);
    }
    if (o) {
        const u8 *t;
        u32 at = 0, n;
        int f = mrow_font(), x = r.x0, x1, off;
        memset(o, 0, sizeof *o);
        o->x = r.x0;
        o->y = r.y0;
        o->w = (s16)(r.x1 - r.x0);
        o->h = (s16)(r.y1 - r.y0);
        for (; o->n < DPY_MENUROW_N && mrow_next(w, &at, f, x, &t, &n, &off, &x1); o->n++, x = x1) {
            o->t[o->n][0] = (s16)x;
            o->t[o->n][1] = (s16)x1;
        }
    }
    return 0;
}
int win_menurow_other(int s, int px)
{
    const struct win *w = &wins[s];
    int open = mr_openof(w), f = mrow_font(), x1, off;
    struct rect r;
    const u8 *t;
    u32 at = 0, n;
    if (open < 0 || !mrow_rect(w, &r))
        return 0;
    int x = r.x0;
    for (int i = 0; i < DPY_MENUROW_N && mrow_next(w, &at, f, x, &t, &n, &off, &x1); i++, x = x1)
        if (px >= x && px < x1)
            return i != open;
    return 0;
}
void win_gadget(int s, int g, int st)
{
    if (!st2on || !st || s < 0)
        s = -1, g = 0, st = 0;
    if (s == gad_slot && (s < 0 || (g == gad_g && st == gad_st)))
        return;
    int os = gad_slot, og = gad_g;
    gad_slot = s;
    gad_g = g;
    gad_st = st;
    if (os >= 0)
        gad_paint(os, og);
    if (s >= 0)
        gad_paint(s, g);
}
#endif
/* a new screen (DPY_MODE, D38 "Screen modes"): the desktop's window its size; a window taller than the room below
 * the bar the room's (in its steps; told EV_RESIZE); every framed window kept on it; the kept copies given up (they
 * are of the old screen's look: the programs draw again) and all painted again */
void win_screen(void)
{
    int top, bot;
    edges(&top, &bot);
    for (int i = 0; i < NWIN; i++) {
        struct win *w = &wins[i];
        if (!w->id)
            continue;
        bm_free(&w->back);
        int iw = w->iw, ih = w->ih;
        if (w->kind == WK_DESKTOP) {
            iw = scr.w;
            ih = scr.h;
        } else if (managed(w) && bt(w) + ih + bb(w) > bot - top) {
            ih = clampsz(bot - top - bt(w) - bb(w), w->minh, 0, w->steph, w->steph ? w->ih % w->steph : 0);
        } else if (ih > scr.h)
            ih = scr.h;
        if (iw != w->iw || ih != w->ih) {
            w->iw = (u16)iw;
            w->ih = (u16)ih;
            ev_win(i, EV_RESIZE, 0, 0, 0, 0, iw, ih);
        }
        if (managed(w) && !w->lifted) {
            int x = w->fx, y = w->fy;
            onscreen(w, w->iw, w->ih, &x, &y);
            if ((x != w->fx || y != w->fy) && w->kind == WK_GUEST)
                ev_win(i, EV_MOVED, 0, 0, x, y, 0, 0);      /* D57 */
            w->fx = (s16)x;
            w->fy = (s16)y;
        }
    }
    win_redraw_all();
}

/* everything again: the background, the frames, the insides from their copies, the rest exposed */
void win_redraw_all(void)
{
    su_off();
    for (int i = 0; i < NWIN; i++) {
        oshown[i] = 0;
        owhole[i] = 0;
    }
    calc_vis();
    for (int i = 0; i < NWIN; i++)
        rg_copy(&fresh[i], &wins[i].vis);
    struct rect all = { 0, 0, (s16)scr.w, (s16)scr.h };
    paint(&all);
}

int win_at(int x, int y, int *part)
{
    for (int k = norder - 1; k >= 0; k--) {
        int s = order[k];
        struct win *w = &wins[s];
        if (!shown(w))
            continue;
        struct rect f, in;
        win_frame_rect(w, &f);
        win_inside(w, &in);
        if (x < f.x0 || x >= f.x1 || y < f.y0 || y >= f.y1)
            continue;
#ifdef ZENITH
        if (tabbed(w)) {                /* (beside the tab: the window under it) */
            struct rect t;
            title_rect(w, &t);
            if (y < t.y1 && x >= t.x1)
                continue;
        }
#endif
        if (x >= in.x0 && x < in.x1 && y >= in.y0 && y < in.y1) {
            *part = 0;
            return s;
        }
        *part = FP_BORDER;
#ifdef ZENITH
        if (st2on) {                    /* D70: the frame from pictures: its title bar's height, its gadgets */
            int g = win_gadget_at(s, x, y);
            static const u8 fp[NGAD2] = { FP_CLOSE, FP_MIN, FP_ZOOM, FP_ICONIFY, FP_DEPTH, FP_FRONT, FP_BACK, FP_SIZE };
            if (g >= 0)
                *part = fp[g];
            else if (!st2.gad2[3 * (GSIZE - 3)] && x >= f.x1 - 12 && y >= f.y1 - 12)
                *part = FP_SIZE;
            else if (st2.title && y < f.y0 + st2.title)
                *part = FP_TITLE;
            else if (y >= in.y0 - mrow(w) && y < in.y0 && x >= in.x0 && x < in.x1)
                *part = FP_MENU;
            return s;
        }
#endif
        if (x >= f.x1 - 8 && y >= f.y1 - 8)
            *part = FP_SIZE;
        else if (style.title && y < f.y0 + 1 + style.title) {
            *part = FP_TITLE;
            for (int i = 0; i < 3; i++) {
                if (!style.gadx[i])
                    continue;
                int gx = gad_x(i, &f), gw = 8;
                struct bm *img;
                if (style.gad[i] && (dpy_image(style.gad[i], -1, &img), img))
                    gw = img->w;
                if (x >= gx && x < gx + gw)
                    *part = i == 0 ? FP_CLOSE : i == 1 ? FP_MIN : FP_ZOOM;
            }
        }
        return s;
    }
    return -1;
}

/* ---- a DRAW batch (D38 4.2): every order checked, clipped to the window, its clip and what is visible; drawn on the
 * screen where visible and into the kept copy ---- */
static int dr_slot;
static struct rect dr_in;
static void each(const struct rect *wr, void (*f)(struct bm *, const struct rect *, int, int, const void *), int a,
                 const void *p)
{
    struct win *w = &wins[dr_slot];
    struct rect r = { (s16)(wr->x0 + dr_in.x0), (s16)(wr->y0 + dr_in.y0), (s16)(wr->x1 + dr_in.x0),
                      (s16)(wr->y1 + dr_in.y0) }, c;
    if (!r_and(&r, &r, &dr_in))
        return;
    if (w->clip.x1) {
        struct rect cl = { (s16)(w->clip.x0 + dr_in.x0), (s16)(w->clip.y0 + dr_in.y0), (s16)(w->clip.x1 + dr_in.x0),
                           (s16)(w->clip.y1 + dr_in.y0) };
        if (!r_and(&r, &r, &cl))
            return;
    }
#ifdef ZENITH
    if (dr_slot == pix_slot())
        pix_damage(&r);                 /* (D78 12.5: drawn over the kept picture, the kept copy too) */
#endif
    su_touch(dr_slot, &r);              /* (D125: drawn under a menu: its save-under is stale) */
    if (shown(w))
        for (int i = 0; i < w->vis.n; i++)
            if (r_and(&c, &r, &w->vis.r[i]))
                f(&scr, &c, a, 0, p);
    if (w->back.p) {
        c = (struct rect){ (s16)(r.x0 - dr_in.x0), (s16)(r.y0 - dr_in.y0), (s16)(r.x1 - dr_in.x0), (s16)(r.y1 - dr_in.y0) };
        f(&w->back, &c, a, 1, p);
    }
}
static void d_fill(struct bm *b, const struct rect *c, int pen, int inback, const void *p)
{
    (void)inback; (void)p;
    bm_fill(b, c, pen);
}
static void d_xor(struct bm *b, const struct rect *c, int pen, int inback, const void *p)
{
    (void)inback; (void)p;
    bm_xor(b, c, pen);
}
struct textarg { int x, y, fg, bg, attr, font; const u8 *s; u32 n; };
static void d_text(struct bm *b, const struct rect *c, int unused, int inback, const void *p)
{
    (void)unused;
    const struct textarg *t = p;
    int ox = inback ? 0 : dr_in.x0, oy = inback ? 0 : dr_in.y0;
    font_run(b, t->x + ox, t->y + oy, t->font, t->s, t->n, t->fg, t->bg, t->attr, c);
}
struct imgarg { struct bm *img; const u8 *mask; int sx, sy, dx, dy; };
static void d_image(struct bm *b, const struct rect *c, int unused, int inback, const void *p)
{
    (void)unused;
    const struct imgarg *a = p;
    int ox = inback ? 0 : dr_in.x0, oy = inback ? 0 : dr_in.y0;
    bm_image(a->img, a->mask, a->sx + c->x0 - (a->dx + ox), a->sy + c->y0 - (a->dy + oy), b, c);
}

static int s16ok(int v) { return v >= -2048 && v <= 4095; }
#ifdef ZENITH
/* D70: the RGB orders (proto.h O_RFILL, O_RTEXT, O_RIMAGE) */
static void d_rfill(struct bm *b, const struct rect *c, int unused, int inback, const void *p)
{
    (void)unused; (void)inback;
    bm_rfill(b, c, *(const u32 *)p);
}
struct rtextarg { int x, y, font, attr; u32 fg, bg; const u8 *s; u32 n; int tw; };
static void d_rtext(struct bm *b, const struct rect *c, int unused, int inback, const void *p)
{
    (void)unused;
    const struct rtextarg *t = p;
    int ox = inback ? 0 : dr_in.x0, oy = inback ? 0 : dr_in.y0;
#ifdef ZT_PROFILE
    extern u32 tprofx[6];
    u32 t0 = sys_hrtime();
    font_rrun(b, t->x + ox, t->y + oy, t->font, t->s, t->n, t->tw, t->fg, t->bg, t->attr, c);
    tprofx[4] += sys_hrtime() - t0;
    tprofx[5]++;
#else
    font_rrun(b, t->x + ox, t->y + oy, t->font, t->s, t->n, t->tw, t->fg, t->bg, t->attr, c);
#endif
}
static void d_rimage(struct bm *b, const struct rect *c, int alpha, int inback, const void *p)
{
    const struct imgarg *a = p;
    int ox = inback ? 0 : dr_in.x0, oy = inback ? 0 : dr_in.y0;
    bm_rimage(a->img, a->mask, a->sx + c->x0 - (a->dx + ox), a->sy + c->y0 - (a->dy + oy), b, c, alpha);
}
static u32 argb(const s16 *a) { return (u32)(u16)a[0] << 16 | (u16)a[1]; }
struct ninearg { struct bm *img; int l, t, r, b, dx, dy, dw, dh; u16 al; };
static void d_nine(struct bm *b, const struct rect *c, int unused, int inback, const void *p)
{
    (void)unused;
    const struct ninearg *n = p;
    int ox = inback ? 0 : dr_in.x0, oy = inback ? 0 : dr_in.y0;
    struct rect dst = { (s16)(n->dx + ox), (s16)(n->dy + oy), (s16)(n->dx + ox + n->dw), (s16)(n->dy + oy + n->dh) };
    bm_nine(b, n->img, n->l, n->t, n->r, n->b, &dst, c, n->al & 255, n->al & NINE_HOLLOW ? 2 : 0);
}
#endif

/* D57 (docs/d57-zine-guest.md 12.5): a band of an AmigaOS window's canvas, copied into img by DPY_CANVAS, drawn at
 * dx, dy of the inside as O_IMAGE draws an image (the visible parts and the kept copy); the program's clip not used */
void win_canvas(int s, struct bm *img, int sx, int dx, int dy, int w, int h)
{
    struct win *wn = &wins[s];
    dr_slot = s;
    win_inside(wn, &dr_in);
    struct rect keep = wn->clip;
    wn->clip.x1 = 0;
    struct imgarg ia = { img, 0, sx, 0, dx, dy };
    struct rect r = { (s16)dx, (s16)dy, (s16)(dx + w), (s16)(dy + h) };
    each(&r, d_image, 0, &ia);
    wn->clip = keep;
}

#ifdef ZENITH
/* D78 (docs/d78-media.md 5): DPY_PIXELS' picture, drawn as win_canvas draws (the visible parts and the kept copy, the
 * program's clip not used) */
struct pixarg { const u8 *src; u32 bpr; int dx, dy, scale; const u32 *pal; };
/* D78 12.5: the picture drawn last, its source bytes kept, so the next one of the same window, place, size and palette
 * draws only what changed: each band of 4 source rows (a video's 4 x 4 blocks) from its first to its last changed
 * long (a test film: 40-45 % of the picture drawn; runs within a band told apart drew 30 % but cost more in parts
 * than they saved on the emulated 68020). Anything else drawn over the picture's place on
 * the screen (dirty_add: everything that changes the screen goes through it, the push depends on that), into the
 * window there (each(), O_COPY) or any window change (calc_vis) forgets it: the next picture is drawn whole */
#define PK_MAX (128u << 10)             /* the source's bytes kept at most (320 x 180 is 57.6 KB) */
static struct {
    u8 *b;                              /* the source's bytes as drawn, rows of w */
    u32 cap, id, pal[256];
    void *scrp;
    int slot, w, h, dx, dy, scale, ix, iy;
    struct rect sr;                     /* the picture's place on the screen */
    u8 ok, self;
} pk = { .slot = -1 };
static int pix_slot(void) { return pk.ok ? pk.slot : -1; }
void pix_damage(const struct rect *r)
{
    struct rect k;
    if (pk.ok && !pk.self && r_and(&k, r, &pk.sr))
        pk.ok = 0;
}
static void pix_forget(int s)            /* s -1: any window's change; a slot: that window closes (its bytes freed) */
{
    pk.ok = 0;
    if (s >= 0 && s == pk.slot) {
        free(pk.b);
        pk.b = 0;
        pk.cap = 0;
        pk.slot = -1;
    }
}
/* n bytes of a against b: the first and the last differing long's bytes [lo, hi) -> 0 when the same */
static int pix_diff(const u8 *a, const u8 *b, u32 n, u32 *lo, u32 *hi)
{
    u32 nl = n >> 2, i = 0, j;
#if defined(__m68k__)
    if (nl) {                           /* (cmpm.l and dbne: two instructions a long) */
        const u8 *pa = a, *pb = b;
        u32 k = nl - 1;
        int same;
        __asm__ volatile("1:\tcmpm.l (%0)+,(%1)+\n\tdbne %2,1b\n\tseq %3\n\textb.l %3"
                         : "+a"(pa), "+a"(pb), "+d"(k), "=d"(same) : : "cc", "memory");
        i = same ? nl : (u32)(pa - a) / 4 - 1;
    }
#else
    for (; i < nl; i++) {
        u32 x, y;
        memcpy(&x, a + i * 4, 4);
        memcpy(&y, b + i * 4, 4);
        if (x != y)
            break;
    }
#endif
    u32 t = nl * 4;
    if (i == nl) {                      /* (the longs the same: the bytes after them) */
        while (t < n && a[t] == b[t])
            t++;
        if (t == n)
            return 0;
        *lo = t & ~3u;
        *hi = n;
        return 1;
    }
    *lo = i * 4;
    if (t < n && memcmp(a + t, b + t, n - t)) {
        *hi = n;
        return 1;
    }
    j = nl;                             /* the last differing long: from the end (one differs, at i or after) */
#if defined(__m68k__)
    {
        const u8 *pa = a + nl * 4, *pb = b + nl * 4;
        u32 k = nl - i - 1;
        __asm__ volatile("1:\tmove.l -(%0),%%d0\n\tcmp.l -(%1),%%d0\n\tdbne %2,1b"
                         : "+a"(pa), "+a"(pb), "+d"(k) : : "d0", "cc", "memory");
        j = (u32)(pa - a) / 4 + 1;
    }
#else
    while (j > i + 1) {
        u32 x, y;
        memcpy(&x, a + (j - 1) * 4, 4);
        memcpy(&y, b + (j - 1) * 4, 4);
        if (x != y)
            break;
        j--;
    }
#endif
    *hi = j * 4;
    return 1;
}
static void d_pixels(struct bm *b, const struct rect *c, int unused, int inback, const void *p)
{
    (void)unused;
    const struct pixarg *a = p;
    int ox = inback ? 0 : dr_in.x0, oy = inback ? 0 : dr_in.y0;
    bm_chunky8(b, c, a->src, a->bpr, a->dx + ox, a->dy + oy, a->scale, a->pal);
}
static void pix_part(const u8 *src, u32 bpr, int x, int y, int w, int h, int dx, int dy, int scale, const u32 *pal)
{
    struct pixarg pa = { src + (u32)y * bpr + (u32)x, bpr, dx + x * scale, dy + y * scale, scale, pal };
    struct rect r = { (s16)pa.dx, (s16)pa.dy, (s16)(pa.dx + w * scale), (s16)(pa.dy + h * scale) };
    each(&r, d_pixels, 0, &pa);
}
void win_pixels(int s, const u8 *src, u32 bpr, int w, int h, int dx, int dy, int scale, const u32 *pal)
{
    struct win *wn = &wins[s];
    dr_slot = s;
    win_inside(wn, &dr_in);
    struct rect keep = wn->clip;
    wn->clip.x1 = 0;
    pk.self = 1;
    u32 n = (u32)w * (u32)h;
    int same = pk.ok && pk.slot == s && pk.id == wn->id && pk.w == w && pk.h == h && pk.dx == dx && pk.dy == dy &&
               pk.scale == scale && pk.ix == dr_in.x0 && pk.iy == dr_in.y0 && pk.scrp == scr.p;
    for (int i = 0; same && i < 256; i++)  /* (a long at a time: libz's memcmp goes by the byte) */
        same = pk.pal[i] == pal[i];
    if (same) {
        for (int y = 0; y < h; y += 4) {    /* only what changed, a band of 4 rows at a time */
            int k = h - y < 4 ? h - y : 4;
            u32 lo = (u32)w, hi = 0, a, b;
            for (int i = 0; i < k; i++)
                if (pix_diff(src + (u32)(y + i) * bpr, pk.b + (u32)(y + i) * (u32)w, (u32)w, &a, &b)) {
                    if (a < lo) lo = a;
                    if (b > hi) hi = b;
                }
            if (lo >= hi)
                continue;
            pix_part(src, bpr, (int)lo, y, (int)(hi - lo), k, dx, dy, scale, pal);
            for (int i = 0; i < k; i++)
                memcpy(pk.b + (u32)(y + i) * (u32)w + lo, src + (u32)(y + i) * bpr + lo, hi - lo);
        }
    } else {
        pk.ok = 0;
        pix_part(src, bpr, 0, 0, w, h, dx, dy, scale, pal);
        if (n <= PK_MAX && n > pk.cap) {
            free(pk.b);
            pk.b = malloc(n);
            pk.cap = pk.b ? n : 0;
        }
        if (n <= pk.cap) {              /* (no room: every picture drawn whole) */
            for (int y = 0; y < h; y++)
                memcpy(pk.b + (u32)y * (u32)w, src + (u32)y * bpr, (u32)w);
            memcpy(pk.pal, pal, sizeof pk.pal);
            pk.slot = s;
            pk.id = wn->id;
            pk.w = w;
            pk.h = h;
            pk.dx = dx;
            pk.dy = dy;
            pk.scale = scale;
            pk.ix = dr_in.x0;
            pk.iy = dr_in.y0;
            pk.scrp = scr.p;
            pk.sr = (struct rect){ (s16)(dr_in.x0 + dx), (s16)(dr_in.y0 + dy), (s16)(dr_in.x0 + dx + w * scale),
                                   (s16)(dr_in.y0 + dy + h * scale) };
            pk.ok = 1;
        }
    }
    pk.self = 0;
    wn->clip = keep;
}

/* D113 (docs/d111-canvas-frames.md 2): DPY_PIXELS' PIXF_ARGB32, a canvas frame stretched from the client's memory as
 * an O_NINE without corners draws an image: the visible parts and the kept copy, inside the clip the client gives (its
 * plotter's clip; none: the whole inside). The kept 8-bit picture (pk) is forgotten where this draws over it */
static int pix_clip(struct win *wn, int cx, int cy, int cw, int ch);    /* (below) */
struct pix32arg { const void *src; u32 bpr; const u32 *pal; int fmt, w, h, dx, dy, dw, dh; };
static void d_pixels32(struct bm *b, const struct rect *c, int unused, int inback, const void *p)
{
    (void)unused;
    const struct pix32arg *a = p;
    int ox = inback ? 0 : dr_in.x0, oy = inback ? 0 : dr_in.y0;
    struct rect dst = { (s16)(a->dx + ox), (s16)(a->dy + oy), (s16)(a->dx + ox + a->dw), (s16)(a->dy + oy + a->dh) };
    if (a->fmt == PIXF_ARGB32)
        bm_argb(b, c, a->src, a->bpr / 4, a->w, a->h, &dst);
    else
        bm_rgb(b, c, a->src, a->bpr, a->fmt, a->pal, a->w, a->h, &dst);     /* (D137) */
}
void win_pixels32(int s, const void *src, u32 bpr, int fmt, const u32 *pal, int w, int h, int dx, int dy, int dw, int dh,
                  int cx, int cy, int cw, int ch)
{
    struct win *wn = &wins[s];
    dr_slot = s;
    win_inside(wn, &dr_in);
    struct rect keep = wn->clip;
    if (cw && !pix_clip(wn, cx, cy, cw, ch))
        return;
    struct pix32arg pa = { src, bpr, pal, fmt, w, h, dx, dy, dw, dh };
    struct rect r = { (s16)dx, (s16)dy, (s16)(dx + dw), (s16)(dy + dh) };
    each(&r, d_pixels32, 0, &pa);
    wn->clip = keep;
}
#endif

/* D113 (docs/d111-canvas-frames.md 3, docs/d94-render.md section 21): DPY_PIXELS on a planar screen in chip RAM (the
 * base displayd, Zenith on the chipset). Each pixel takes its nearest pen of the screen's (an 8-bit picture: its 256
 * colours looked up once a call; a 32-bit one: a table by 12-bit colour, made again when the pens change; alpha is not
 * blended on a chip screen). The CPU writes the planes of the drawn size (nearest pixel; a row from the same source row
 * as the one above copied) into a chip bitmap of the server's own, and the blitter copies it into the window's visible
 * parts and its kept copy (bm_copy's planar path: with full memory protection each blit a record the kernel checks,
 * CON_BLIT, D69). The program's pixels are only read; the chips are the server's. */
/* the client's clip of the request inside the window's own (O_CLIP's, the kit's: a bar over the page stays) ->
 * 0 when nothing is left to draw */
static int pix_clip(struct win *wn, int cx, int cy, int cw, int ch)
{
    struct rect c = { (s16)cx, (s16)cy, (s16)(cx + cw), (s16)(cy + ch) };
    if (wn->clip.x1 && !r_and(&c, &c, &wn->clip))
        return 0;
    wn->clip = c;
    return 1;
}
#define PXP_MAX (160u << 10)            /* the chip bitmap at most (545 x 436 x 4 planes is 119 KB) */
static struct bm pxp;                   /* (kept between frames of the same size and depth) */
static struct bm pxy;                   /* D114: the blitter's c2p's middle step, pxp's size (4 planes only) */
static int pxp_slot = -1;               /* (the window it was last drawn into: freed when that one closes) */
static void pxp_forget(int s)
{
    if (s == pxp_slot && pxy.p)
        bm_free(&pxy);
    if (s == pxp_slot && pxp.p)
        bm_free(&pxp);                  /* (bm_free waits for the blitter first) */
    if (s == pxp_slot)
        pxp_slot = -1;
}
static u8 *pxp_map;                     /* 12-bit colour -> pen (32-bit pictures; 4 KB, made at the first) */
static u16 pxp_pal[16];                 /* the pens it was made for */
static u8 pxp_ok;
static int pen_near(u32 rgb, int npen)
{
    int best = 0;
    u32 bd = ~0u;
    for (int i = 0; i < npen; i++) {
        u16 v = style.palette[i];
        int dr = (int)(rgb >> 16 & 255) - (int)((v >> 8 & 15) * 17), dg = (int)(rgb >> 8 & 255) - (int)((v >> 4 & 15) * 17),
            db = (int)(rgb & 255) - (int)((v & 15) * 17);
        u32 d = (u32)(dr * dr * 3 + dg * dg * 4 + db * db * 2);
        if (d < bd)
            bd = d, best = i;
    }
    return best;
}
int win_pixels_planar(int s, const u8 *src, u32 bpr, int argb, int w, int h, const u32 *pal, int dx, int dy, int dw,
                      int dh, int cx, int cy, int cw, int ch)
{
    int depth = scr.depth, npen = 1 << depth;
    u32 pbpr = (u32)(dw + 15) / 16 * 2;
    if (pbpr * (u32)depth * (u32)dh > PXP_MAX)
        return -E2BIG;
    u8 map8[256];
    if (argb) {
        if (!pxp_map && !(pxp_map = malloc(4096)))
            return -ENOMEM;
        if (!pxp_ok || memcmp(pxp_pal, style.palette, sizeof pxp_pal)) {
            for (u32 c = 0; c < 4096; c++)
                pxp_map[c] = (u8)pen_near((c >> 8) * 17 << 16 | (c >> 4 & 15) * 17 << 8 | (c & 15) * 17, npen);
            memcpy(pxp_pal, style.palette, sizeof pxp_pal);
            pxp_ok = 1;
        }
    } else
        for (int i = 0; i < 256; i++)
            map8[i] = (u8)pen_near(pal[i], npen);
    blit_idle();                        /* (the last frame's blits read the bitmap: done before it is written) */
    if (pxp.p && (pxp.w != dw || pxp.h != dh || pxp.depth != depth))
        bm_free(&pxp);
    if (!pxp.p && bm_alloc(&pxp, dw, dh, depth) < 0) {
        pxp.p = 0;
        return -ENOMEM;
    }
    /* D114: on 4 planes the CPU packs each 4 pens' bits by a table (16 pens a plane's word in four words) and the
     * blitter's merge passes make the planes (blit_c2p4); the CPU's own bit loop for other depths, a line wider
     * than the blitter's 64 words, or no chip RAM for the middle step. C2P_CPU builds the loop only (measurements) */
    static u16 c2t[4][16];
#ifndef C2P_CPU
    int c2b = depth == 4 && pbpr / 2 <= 64;
#else
    int c2b = 0;
#endif
    if (pxy.p && (!c2b || pxy.w != dw || pxy.h != dh))
        bm_free(&pxy);
    if (c2b && !pxy.p && bm_alloc(&pxy, dw, dh, 4) < 0)
        pxy.p = 0, c2b = 0;
    if (c2b && !c2t[0][1])
        for (int i = 0; i < 4; i++)
            for (int p = 0; p < 16; p++)
                for (int k = 0; k < 4; k++)
                    if (p >> k & 1)
                        c2t[i][p] |= (u16)(1u << (15 - 4 * k - i));
    u8 *row = malloc((u32)dw + 16);     /* (a row of pens, padded to 16) */
    u16 *xs = malloc((u32)dw * 2);
    if (!row || !xs) {
        free(row);
        free(xs);
        return -ENOMEM;
    }
    for (int x = 0, sx = 0, e = 0; x < dw; x++) {  /* (the source column of each, stepped as a line is drawn) */
        xs[x] = (u16)sx;
        for (e += w; e >= dw; e -= dw)
            sx++;
    }
    memset(row + dw, 0, 16);
    int last = -1;
    for (int y = 0, sy = 0, e = 0; y < dh; y++) {
        u8 *d = pxp.p + (u32)y * pxp.stride;
        if (sy == last)
            memcpy(d, d - pxp.stride, pxp.stride);
        else {
            const u8 *r = src + (u32)sy * bpr;
            if (argb)
                for (int x = 0; x < dw; x++) {
                    u32 v = ((const u32 *)(const void *)r)[xs[x]];
                    row[x] = pxp_map[(v >> 12 & 0xF00) | (v >> 8 & 0xF0) | (v >> 4 & 0xF)];
                }
            else
                for (int x = 0; x < dw; x++)
                    row[x] = map8[r[xs[x]]];
            if (c2b) {                  /* (line s, word g: pens 16g + 4s .. + 3, a nibble a plane) */
                const u8 *q = row;
                for (u32 wd = 0; wd < pbpr / 2; wd++, q += 16)
                    for (u32 s4 = 0; s4 < 4; s4++)
                        ((u16 *)(void *)(d + s4 * pbpr))[wd] = (u16)(c2t[0][q[4 * s4] & 15] |
                            c2t[1][q[4 * s4 + 1] & 15] | c2t[2][q[4 * s4 + 2] & 15] | c2t[3][q[4 * s4 + 3] & 15]);
            } else
            for (u32 k = 0; k < (u32)depth; k++) {      /* the planes: 16 pens a word */
                u16 *pl = (u16 *)(void *)(d + k * pbpr);
                const u8 *q = row;
                for (u32 wd = 0; wd < pbpr / 2; wd++, q += 16) {
                    u16 v = 0;
                    for (int b = 0; b < 16; b++)
                        v = (u16)(v << 1 | (q[b] >> k & 1));
                    pl[wd] = v;
                }
            }
        }
        last = sy;
        for (e += h; e >= dh; e -= dh)
            sy++;
    }
    free(row);
    free(xs);
    if (c2b)
        blit_c2p4(&pxp, &pxy);          /* (queued: the copies below run after it) */
    struct win *wn = &wins[s];
    dr_slot = s;
    win_inside(wn, &dr_in);
    struct rect keep = wn->clip;
    if (cw && !pix_clip(wn, cx, cy, cw, ch))
        return 0;
    pxp_slot = s;
    struct imgarg ia = { &pxp, 0, 0, 0, dx, dy };
    struct rect r = { (s16)dx, (s16)dy, (s16)(dx + dw), (s16)(dy + dh) };
    each(&r, d_image, 0, &ia);
    wn->clip = keep;
    return 0;
}

void win_draw(int s, const u16 *o, u32 nw, u32 *bad)
{
    struct win *w = &wins[s];
    dr_slot = s;
    win_inside(w, &dr_in);
    for (u32 i = 0; i < nw;) {
        u32 len = o[i] & 0xFF, op = o[i] >> 8;
        if (!len || i + len > nw) {
            *bad = i * 2;
            return;
        }
        const s16 *a = (const s16 *)&o[i + 1];
        u32 na = len - 1;
#ifdef ZT_PROFILE
        u32 tq = sys_hrtime();
#endif
        switch (op) {
        case O_CLIP:
            if (na < 4) goto bad;
            if (a[2] <= 0 || a[3] <= 0)
                w->clip.x1 = 0;
            else
                w->clip = (struct rect){ a[0], a[1], (s16)(a[0] + a[2]), (s16)(a[1] + a[3]) };
            break;
        case O_FILL:
        case O_XLINE: {
            if (na < 4 || (op == O_FILL && na < 5)) goto bad;
            if (!s16ok(a[0]) || !s16ok(a[1]) || a[2] < 0 || a[3] < 0 || a[2] > 4096 || a[3] > 4096) goto bad;
            struct rect r = { a[0], a[1], (s16)(a[0] + a[2]), (s16)(a[1] + a[3]) };
            if (op == O_FILL)
                each(&r, d_fill, a[4] & 15, 0);
            else
                each(&r, d_xor, na >= 5 ? a[4] & 15 : 15, 0);   /* the pen's planes (all, in the first form) */
            break;
        }
        case O_TEXT: {
            if (na < 6) goto bad;
            u32 nb = (u16)a[5];
            if (nb > (na - 6) * 2 || !s16ok(a[0]) || !s16ok(a[1])) goto bad;
            int f = font_id((u16)a[2]);         /* 0 the 8 x 8, 1 the desktop's font */
            struct textarg t = { a[0], a[1], a[3] & 15, (a[3] >> 8) & 15, a[4] & 7, f, (const u8 *)&a[6], nb };
            int tw = f ? font_w(f, t.s, nb) : 8 * (int)nb;
            struct rect r = { a[0], a[1], (s16)(a[0] + (tw < 8192 ? tw : 8192)), (s16)(a[1] + font_h(f)) };
            each(&r, d_text, 0, &t);
            break;
        }
        case O_COPY: {
            if (na < 6) goto bad;
            int sx = a[0], sy = a[1], cw = a[2], ch = a[3], dx = a[4], dy = a[5];
            if (cw <= 0 || ch <= 0) break;
            /* both rectangles clipped to the inside, the same amount from each */
            if (sx < 0) { dx -= sx; cw += sx; sx = 0; }
            if (sy < 0) { dy -= sy; ch += sy; sy = 0; }
            if (dx < 0) { sx -= dx; cw += dx; dx = 0; }
            if (dy < 0) { sy -= dy; ch += dy; dy = 0; }
            if (sx + cw > w->iw) cw = w->iw - sx;
            if (dx + cw > w->iw) cw = w->iw - dx;
            if (sy + ch > w->ih) ch = w->ih - sy;
            if (dy + ch > w->ih) ch = w->ih - dy;
            if (cw <= 0 || ch <= 0) break;
            struct rect dst = { (s16)dx, (s16)dy, (s16)(dx + cw), (s16)(dy + ch) };
#ifdef ZENITH
            if (s == pix_slot()) {      /* (D78 12.5: the kept copy changes too) */
                struct rect ds = { (s16)(dx + dr_in.x0), (s16)(dy + dr_in.y0), (s16)(dx + cw + dr_in.x0),
                                   (s16)(dy + ch + dr_in.y0) };
                pix_damage(&ds);
            }
#endif
            if (w->back.p) {            /* the copy holds it all: copied there, then shown where visible */
                bm_copy(&w->back, sx, sy, &w->back, &dst);
                struct rect sd = { (s16)(dst.x0 + dr_in.x0), (s16)(dst.y0 + dr_in.y0), (s16)(dst.x1 + dr_in.x0),
                                   (s16)(dst.y1 + dr_in.y0) }, c;
                if (shown(w))
                    for (int k = 0; k < w->vis.n; k++)
                        if (r_and(&c, &sd, &w->vis.r[k]))
                            bm_copy(&w->back, c.x0 - dr_in.x0, c.y0 - dr_in.y0, &scr, &c);
            } else if (shown(w)) {
                struct rect sd = { (s16)(dst.x0 + dr_in.x0), (s16)(dst.y0 + dr_in.y0), (s16)(dst.x1 + dr_in.x0),
                                   (s16)(dst.y1 + dr_in.y0) };
                if (whole(w, &w->vis))
                    bm_copy(&scr, sx + dr_in.x0, sy + dr_in.y0, &scr, &sd);
                else                    /* simple refresh, partly covered: the program draws it again */
                    expose(w, &sd);
            }
            break;
        }
        case O_IMAGE: {
            if (na < 7) goto bad;
            struct bm *img;
#ifdef ZENITH
            int stale;                  /* D70: its own images or named ones; a named one gone draws nothing */
            const u8 *m = dpy_image_draw((u16)a[0], w->cl, &img, &stale);
            if (!img && stale) break;
#else
            const u8 *m = dpy_image((u16)a[0], w->cl, &img);   /* the program's own images */
#endif
            if (!img) goto bad;
            int sx = a[1], sy = a[2], iw = a[3], ih = a[4];
            if (sx < 0 || sy < 0 || iw <= 0 || ih <= 0 || sx + iw > img->w || sy + ih > img->h) goto bad;
            if (!s16ok(a[5]) || !s16ok(a[6])) goto bad;
            struct imgarg ia = { img, m, sx, sy, a[5], a[6] };
            struct rect r = { a[5], a[6], (s16)(a[5] + iw), (s16)(a[6] + ih) };
            each(&r, d_image, 0, &ia);
            break;
        }
#ifdef ZENITH
        case O_RFILL: {                 /* D70: skipped on a screen that is not deep (as by the base server) */
            if (na < 6) goto bad;
            if (!s16ok(a[0]) || !s16ok(a[1]) || a[2] < 0 || a[3] < 0 || a[2] > 4096 || a[3] > 4096) goto bad;
            if (!DEEP_BM(&scr)) break;
            u32 v = argb(&a[4]);
            struct rect r = { a[0], a[1], (s16)(a[0] + a[2]), (s16)(a[1] + a[3]) };
            each(&r, d_rfill, 0, &v);
            break;
        }
        case O_RTEXT: {
            if (na < 9) goto bad;
            u32 nb = (u16)a[8];
            if (nb > (na - 9) * 2 || !s16ok(a[0]) || !s16ok(a[1])) goto bad;
            if (!DEEP_BM(&scr)) break;
            /* (D107: attr's TA_TURN, TA_FRAC and bits 7-15 too; bits 5-6 reserved) */
            struct rtextarg t = { a[0], a[1], font_rok((u16)a[2]), (u16)a[7] & 0xFF9F, argb(&a[3]), argb(&a[5]),
                                  (const u8 *)&a[9], nb, 0 };
            struct rect r;
            t.tw = font_rwa(t.font, t.s, nb, t.attr);
            font_rbox(t.font, a[0], a[1], t.tw, t.attr, &r);   /* (with a smooth glyph's overhang; turned) */
            each(&r, d_rtext, 0, &t);
            break;
        }
        case O_RIMAGE: {
            if (na < 8) goto bad;
            struct bm *img;
            int stale;
            const u8 *m = dpy_image_draw((u16)a[0], w->cl, &img, &stale);
            if (!img && stale) break;
            if (!img) goto bad;
            int sx = a[1], sy = a[2], iw = a[3], ih = a[4];
            if (sx < 0 || sy < 0 || iw <= 0 || ih <= 0 || sx + iw > img->w || sy + ih > img->h) goto bad;
            if (!s16ok(a[5]) || !s16ok(a[6])) goto bad;
            if (!DEEP_BM(&scr)) break;
            int al = a[7] < 0 ? 0 : a[7] > 255 ? 255 : a[7];
            struct imgarg ia = { img, m, sx, sy, a[5], a[6] };
            struct rect r = { a[5], a[6], (s16)(a[5] + iw), (s16)(a[6] + ih) };
            each(&r, d_rimage, al, &ia);
            break;
        }
        case O_NINE: {                  /* D70 stage 4: a nine-part picture */
            if (na < 10) goto bad;
            struct bm *img;
            int stale;
            dpy_image_draw((u16)a[0], w->cl, &img, &stale);
            if (!img && stale) break;
            if (!img) goto bad;
            if (a[1] < 0 || a[2] < 0 || a[3] < 0 || a[4] < 0 || a[1] + a[3] > img->w || a[2] + a[4] > img->h) goto bad;
            if (!s16ok(a[5]) || !s16ok(a[6]) || a[7] < 0 || a[8] < 0 || a[7] > 4096 || a[8] > 4096) goto bad;
            if (!DEEP_BM(&scr) || !DEEP_BM(img)) break;
            struct ninearg n9 = { img, a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], (u16)a[9] };
            struct rect r = { a[5], a[6], (s16)(a[5] + a[7]), (s16)(a[6] + a[8]) };
            each(&r, d_nine, 0, &n9);
            break;
        }
#endif
        default:
            break;                      /* an order of a later version: skipped by its length */
        }
#ifdef ZT_PROFILE
        oprof[op & 15] += sys_hrtime() - tq;
#endif
        i += len;
        continue;
bad:
        *bad = i * 2;
        return;
    }
}

/* ---- the chips' drag (D38 "Dragging with the chips"): the window lifted into AGA's playfield 2, its bitmap placed
 * by the Copper each move, no blit; painted back into the screen's planes on the drop ---- */
static struct bm lb;                    /* the lifted window: plane 0 of line 0; a plane's line: its bytes, 88 zero bytes */
static u8 *lmem;                        /* lb's chip RAM: 88 zero bytes (the zero line), then the lines */
static int loff, lwb, lpen = -1;             /* the frame's left edge in its bitmap (0..7); pen 0's stand-in, -1 none */
static int hw;                          /* the drag is the chips' */
static u32 lrow(int y, int k) { return (u32)y * lb.stride + (u32)k * lb.bpr; }
/* the pens of the pixels in r (lb's coordinates): bit v for pen v; only bit 0 when pen0only */
static u16 lpens(const struct rect *r, int pen0only)
{
    u16 used = 0;
    int l0 = r->x0 >> 5, l1 = (r->x1 - 1) >> 5;
    u32 m0 = 0xFFFFFFFFu >> (r->x0 & 31), m1 = 0xFFFFFFFFu << (31 - ((r->x1 - 1) & 31));
    for (int y = r->y0; y < r->y1; y++) {
        const u32 *p = (const u32 *)(lb.p + lrow(y, 0)), *q = (const u32 *)(lb.p + lrow(y, 1)),
                  *t = (const u32 *)(lb.p + lrow(y, 2)), *u = (const u32 *)(lb.p + lrow(y, 3));
        for (int i = l0; i <= l1; i++) {
            u32 m = (i == l0 ? m0 : ~0u) & (i == l1 ? m1 : ~0u), a = p[i], b = q[i], c = t[i], d = u[i];
            if (pen0only) {
                if (~(a | b | c | d) & m)
                    return 1;
                continue;
            }
            u32 ab[4] = { ~a & ~b, a & ~b, ~a & b, a & b }, cd[4] = { ~c & ~d & m, c & ~d & m, ~c & d & m, c & d & m };
            for (int v = 0; v < 16; v++)
                if (!(used >> v & 1) && (ab[v & 3] & cd[v >> 2]))
                    used |= (u16)(1 << v);
            if (used == 0xFFFF)
                return used;
        }
    }
    return used;
}
/* pen 0's pixels in r become pen x (playfield 2's pen 0 is transparent; x's playfield-2 colour is pen 0's) */
static void lremap(const struct rect *r, int x)
{
    int l0 = r->x0 >> 5, l1 = (r->x1 - 1) >> 5;
    u32 m0 = 0xFFFFFFFFu >> (r->x0 & 31), m1 = 0xFFFFFFFFu << (31 - ((r->x1 - 1) & 31));
    for (int y = r->y0; y < r->y1; y++) {
        u32 *pl[4];
        for (int k = 0; k < 4; k++)
            pl[k] = (u32 *)(lb.p + lrow(y, k));
        for (int i = l0; i <= l1; i++) {
            u32 z = ~(pl[0][i] | pl[1][i] | pl[2][i] | pl[3][i]) & (i == l0 ? m0 : ~0u) & (i == l1 ? m1 : ~0u);
            for (int k = 0; k < 4; k++)
                if (x >> k & 1)
                    pl[k][i] |= z;
        }
    }
}
static void lift_end(void)
{
    if (!lmem)
        return;
    hw_off();
    blit_idle();
    sys_memfree(lmem);
    lmem = 0;
    hw = 0;
}
/* 1: the window is in playfield 2, its place painted under it; 0: not possible (the caller drags the old way) */
static int lift_start(int s)
{
    struct win *w = &wins[s];
    if (!hw_ok() || shadowing || !shown(w) || w->kind == WK_DESKTOP || lmem)
        return 0;
    if (!w->back.p) {                   /* its inside's source while lifted and at the drop */
        if (!whole(w, &w->vis))
            return 0;
        win_inside(w, &oin[s]);
        if (!keep(s))
            return 0;
    }
    struct rect b;
    bounds(w, &b);
    loff = b.x0 & 7;
    int wb = (loff + b.x1 - b.x0 + 63) >> 6 << 3, h = b.y1 - b.y0;
    u32 S = (u32)wb + 88, n = 88 + S * 4 * (u32)h;
    u8 *m = sys_memalloc_chip(n + 8);
    if (!m)
        return 0;
    u8 *base = (u8 *)(((u32)m + 7) & ~7u);
    memset(base, 0, 88);
    lb = (struct bm){ base + 88, (u16)(S * 8), (u16)h, (u16)S, 4, S * 4, 0, 0 };
    struct rect all = { 0, 0, (s16)lb.w, (s16)h };
    struct bm save = scr;
    scr = lb;
    bm_fill(&scr, &all, 0);             /* the zero bytes around the window: transparent */
    scr.w = (u16)(wb * 8);
    s16 fx = w->fx, fy = w->fy;
    w->fx = (s16)loff;
    w->fy = 0;
    all.x1 = (s16)scr.w;
    frame_paint(w, &all);
    struct rect in, o[3];
    win_inside(w, &in);
    bm_copy(&w->back, 0, 0, &scr, &in);
    int no = outer(w, o);
    w->fx = fx;
    w->fy = fy;
    lb = scr;
    scr = save;
    blit_idle();
    lpen = -1;
    int p0 = 0;
    for (int i = 0; i < no && !p0; i++)
        p0 = lpens(&o[i], 1);
    if (p0) {                           /* pen 0 in it: a pen it does not use stands in */
        u16 used = 0;
        for (int i = 0; i < no; i++)
            used |= lpens(&o[i], 0);
        for (int v = 1; v < 16 && lpen < 0; v++)
            if (!(used >> v & 1))
                lpen = v;
        if (lpen < 0) {
            sys_memfree(m);
            return 0;
        }
        for (int i = 0; i < no; i++)
            lremap(&o[i], lpen);
    }
    lmem = m;
    lwb = wb;
    hw_show(&lb, base, b.x0 - loff, b.y0, lpen);
    hw_wait();                          /* shown in playfield 2 (the same picture where it is): now its place is painted */
    before();
    w->lifted = 1;
    after(&b);
    dkeep = s;
    hw = 1;
    return 1;
}
/* the drop: the window painted at (x, y) under playfield 2, which shows it there; then playfield 2 off */
static void lift_drop(int s, int x, int y)
{
    struct win *w = &wins[s];
    hw_show(&lb, lmem ? (const u8 *)(((u32)lmem + 7) & ~7u) : 0, x - loff, y, lpen);
    int moved = x != w->fx || y != w->fy;
    w->fx = (s16)x;
    w->fy = (s16)y;
    if (moved && w->kind == WK_GUEST)   /* D57: a guest keeps its Window's LeftEdge/TopEdge */
        ev_win(s, EV_MOVED, 0, 0, x, y, 0, 0);
    w->placed = 1;
    struct rect d;
    bounds(w, &d);
    hw_wait();
    before();
    w->lifted = 0;
    after(&d);
    blit_idle();
    lift_end();
}

/* ---- drags run in the server (D38 3.3): an outline (XOR) or the whole window, until the button is let go ---- */
static int dmode, dpx, dpy, dx0, dy0, dw0, dh0, ox, oy, ow, oh, odrawn;
static void outline(void)
{
    struct win *w = &wins[dragging - 1];
    int x0 = ox, y0 = oy, x1 = ox + bl(w) + ow + br(w), y1 = oy + bt(w) + oh + bb(w);
    struct rect e[4] = { { (s16)x0, (s16)y0, (s16)x1, (s16)(y0 + 1) }, { (s16)x0, (s16)(y1 - 1), (s16)x1, (s16)y1 },
                         { (s16)x0, (s16)(y0 + 1), (s16)(x0 + 1), (s16)(y1 - 1) },
                         { (s16)(x1 - 1), (s16)(y0 + 1), (s16)x1, (s16)(y1 - 1) } };
    for (int i = 0; i < 4; i++)
        bm_xor(&scr, &e[i], 15);
    odrawn = !odrawn;
}
void win_drag(int s, int mode, int px, int py)
{
    struct win *w = &wins[s];
    if (dragging || !shown(w))
        return;
    if ((mode & 15) == DRAG_MOVE && lift_start(s))
        mode = DRAG_MOVE;               /* the chips' drag: the frame style's choice is the fallback's */
    else if (!(mode & DRAG_OUTLINE)) {
        /* the whole window: drawn off the screen and shown once a pass (draw.c, shadow_*); a move takes its inside
         * from its kept copy, kept for the whole drag. No chip RAM for either: an outline */
        if (!shadow_begin())
            mode |= DRAG_OUTLINE;
        else if ((mode & 15) == DRAG_MOVE) {
            if (!w->back.p && whole(w, &w->vis)) {
                win_inside(w, &oin[s]);
                keep(s);
            }
            if (w->back.p)
                dkeep = s;
            else {
                shadow_end();           /* no copy (the budget, or simple refresh): its program would draw every step */
                mode |= DRAG_OUTLINE;
            }
        }
    }
    dragging = s + 1;
    dmode = mode;
    dpx = px; dpy = py;
    dx0 = ox = w->fx; dy0 = oy = w->fy; dw0 = ow = w->iw; dh0 = oh = w->ih;
    odrawn = 0;
    if (mode & DRAG_OUTLINE)
        outline();
}
/* the outline is off while anything else is drawn (an XOR over new pixels would leave marks) */
void drag_hide(void) { if (dragging && odrawn) outline(); }
void drag_show(void) { if (dragging && !odrawn && (dmode & DRAG_OUTLINE)) outline(); }
void win_drag_event(int x, int y, int up)
{
    if (!dragging)
        return;
    int s = dragging - 1;
    struct win *w = &wins[s];
    int nx = dx0, ny = dy0, nw = dw0, nh = dh0;
    if ((dmode & 15) == DRAG_MOVE) {
        nx = dx0 + x - dpx;
        ny = dy0 + y - dpy;
        nx = xalign(w, nx);
    } else {
        int top, bot, mw = scr.w - dx0 - bl(w) - br(w), mh;      /* the frame's right and bottom stay on it */
        edges(&top, &bot);
        mh = bot - dy0 - bt(w) - bb(w);
        if (w->maxw && w->maxw < mw) mw = w->maxw;
        if (w->maxh && w->maxh < mh) mh = w->maxh;
        int mnw = w->minw ? w->minw : 16, mnh = w->minh ? w->minh : 8;   /* (no room for the least: it moves) */
        nw = clampsz(dw0 + x - dpx, mnw, mw >= mnw ? mw : w->maxw, w->stepw, w->stepw ? dw0 % w->stepw : 0);
        nh = clampsz(dh0 + y - dpy, mnh, mh >= mnh ? mh : w->maxh, w->steph, w->steph ? dh0 % w->steph : 0);
    }
    onscreen(w, nw, nh, &nx, &ny);      /* D38 "Windows stay on the screen", every drag's way */
    if (hw) {                           /* playfield 2's pointer stays inside its bitmap's zero bytes */
        if (nx - loff < 64 - lwb * 8)
            nx = 64 - lwb * 8 + loff;
        if (nx > scr.w - 8)
            nx = ((scr.w - 8 + bl(w)) & ~7) - bl(w);
        if (up) {
            dragging = 0;
            lift_drop(s, nx, ny);
            if (dkeep == s) {
                dkeep = -1;
                if (w->back.p && shown(w) && whole(w, &w->vis))
                    bm_free(&w->back);
            }
            ev_wm(EV_WM_DRAGEND, w->id, 0, 0, w->fx, w->fy, w->iw, w->ih);
            return;
        }
        if (nx != ox || ny != oy) {
            u32 t0 = sys_hrtime();
            hw_show(&lb, (const u8 *)(((u32)lmem + 7) & ~7u), nx - loff, ny, lpen);
            tmoves += sys_hrtime() - t0;
            nmoves++;
            ox = nx;
            oy = ny;
        }
        return;
    }
    if (dmode & DRAG_OUTLINE) {
        if (nx != ox || ny != oy || nw != ow || nh != oh || up) {
            if (odrawn)
                outline();
            ox = nx; oy = ny; ow = nw; oh = nh;
            if (!up)
                outline();
        }
    } else if (nx != w->fx || ny != w->fy || nw != w->iw || nh != w->ih) {
        u32 t0 = sys_hrtime();
        win_place(s, nx, ny, nw, nh);
        blit_idle();                    /* (its time: until the last blit ended) */
        tmoves += sys_hrtime() - t0;
        nmoves++;
    }
    if (up) {
        dragging = 0;
        if (dmode & DRAG_OUTLINE)
            win_place(s, nx, ny, nw, nh);
        if (dkeep == s) {               /* whole where it ended: the copy goes */
            dkeep = -1;
            if (w->back.p && shown(w) && whole(w, &w->vis))
                bm_free(&w->back);
        }
        ev_wm(EV_WM_DRAGEND, w->id, 0, 0, w->fx, w->fy, w->iw, w->ih);
    }
}

/* the tables above for n windows (dpyd.h NWIN), made once when the server starts */
int nwin;
int win_tables(int n)
{
    wins = calloc((u32)n, sizeof *wins);
    order = calloc((u32)n, sizeof *order);
    fresh = calloc((u32)n, sizeof *fresh);
    ovis = calloc((u32)n, sizeof *ovis);
    omoved = calloc((u32)n, 3);
    oin = calloc((u32)n, sizeof *oin);
    if (!wins || !order || !fresh || !ovis || !omoved || !oin)
        return -ENOMEM;
#ifdef ZENITH
    ovls = calloc((u32)n, sizeof *ovls);
    oovls = calloc((u32)n, sizeof *oovls);
    if (!ovls || !oovls)
        return -ENOMEM;
#endif
    owhole = omoved + n;
    oshown = owhole + n;
    nwin = n;
    return 0;
}
