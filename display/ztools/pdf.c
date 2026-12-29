/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-pdf: a PDF viewer (DESIGN D71 12.5, docs/d71-zenith-tools.md; docs/man/zenith-pdf.txt). The renderer is
 * Zenix's own (pdfobj.c, pdfdraw.c, pdfrast.c); this is the window: a page at a time, fitted to the width or whole or
 * zoomed, the pages small in a sidebar, find, a page field. A page becomes a display list once (kept for it and the
 * pages beside it); the rows in view are drawn from it in strips and sent to the display server.
 * D112 (docs/d112-zenith-prefs.md 10.4 A): made of the kit's classes (a toolbar row with the page field, the buttons
 * and find; the inline bar; the pages' sidebar and the page in a document view; a status label); only the page and
 * the small pages are drawn here, inside their content classes. */
#include "zx.h"
#include "pdfint.h"
#include "../imgload.h"
#include <stdarg.h>

static const char USAGE[] = "usage: zenith-pdf [-v] [-at X Y] [-size W H] [-p PAGE] [FILE]\n"
                            "       zenith-pdf -K\n";
#define ME "zenith-pdf"

static int verbose, quit;
static void say(const char *fmt, ...)
{
    if (!verbose)
        return;
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    dprintf(1, "%s: %s\n", ME, b);
}
static struct pdf P;
static int have;
static char path[ZPATH_MAX], why[160];
static u32 page;                        /* the page shown (0-based) */
enum { FIT_WIDTH, FIT_PAGE, FIT_ZOOM };
static int fit, zoom = 100;             /* zoom in percent when FIT_ZOOM */
static s32 scale;                       /* pixels a point, 16.16, of the page shown */
static int pw, ph, top;                 /* the page in pixels, the first row in view */

/* ---- the display lists of the page and the ones beside it ---- */
#define NCACHE 3
static struct { struct pdl *d; u32 page; s32 scale; int w, h; struct ptext t; } cache[NCACHE];
static int clock_;
static struct pdl *list_of(u32 pg, s32 sc, int *w, int *h, struct ptext **t)
{
    for (int i = 0; i < NCACHE; i++)
        if (cache[i].d && cache[i].page == pg && cache[i].scale == sc) { *w = cache[i].w; *h = cache[i].h; if (t) *t = &cache[i].t; return cache[i].d; }
    int k = clock_++ % NCACHE;
    for (int i = 0; i < NCACHE; i++) if (!cache[i].d) k = i;
    if (cache[k].d) { pdl_free(cache[k].d); ptext_free(&cache[k].t); cache[k].d = 0; }
    u32 t0 = sys_hrtime();
    cache[k].d = pdf_page(&P, pg, sc, &cache[k].w, &cache[k].h, &cache[k].t);
    if (!cache[k].d) return 0;
    cache[k].page = pg;
    cache[k].scale = sc;
    *w = cache[k].w; *h = cache[k].h;
    if (t) *t = &cache[k].t;
    say("page %u read in %u ms: %u items, %u characters%s%s", pg + 1, (sys_hrtime() - t0) / 709u,
                   cache[k].d->nit, cache[k].t.n, pdl_notes(cache[k].d)[0] ? "; " : "", pdl_notes(cache[k].d));
    return cache[k].d;
}
static void drop_cache(void)
{
    for (int i = 0; i < NCACHE; i++) { if (cache[i].d) pdl_free(cache[i].d); ptext_free(&cache[i].t); cache[i].d = 0; }
}

/* ---- pictures (DCT) through the decoder programs ---- */
static unsigned *jbuf;
static int jw, jh;
static void j_row(struct imgload *l, int y, const unsigned char *argb)
{
    (void)l;
    if (jbuf && y >= 0 && y < jh) memcpy(jbuf + (u32)y * (u32)jw, argb, (u32)jw * 4);
}
static unsigned *jpeg(const u8 *d, u32 n, int w, int h)
{
    char tmp[ZPATH_MAX];
    const char *home = getenv("HOME");
    snprintf(tmp, sizeof tmp, "%s/.cache", home && *home ? home : "/tmp");
    sys_mkdir(tmp);
    u32 l = strlen(tmp);
    snprintf(tmp + l, sizeof tmp - l, "/zenith-pdf.jpg");
    sys_unlink(tmp);
    int fd = sys_open(tmp, O_WRONLY | O_CREAT | O_EXCL);
    if (fd < 0) return 0;
    int ok = sys_write(fd, d, n) == (int)n;
    sys_close(fd);
    if (!ok) { sys_unlink(tmp); return 0; }
    struct imgload L;
    memset(&L, 0, sizeof L);
    L.row = j_row;
    jw = w; jh = h;
    jbuf = calloc((u32)w * (u32)h, 4);
    unsigned *r = 0;
    if (jbuf && imgl_start(&L, tmp, IMGL_EXACT, w, h, 0, 0, 0, 0) == 0) {
        int e = imgl_wait(&L);
        imgl_stop(&L);
        if (e >= 0 && L.w == w && L.h == h) { r = jbuf; jbuf = 0; }
    }
    free(jbuf);
    jbuf = 0;
    sys_unlink(tmp);
    return r;
}


/* ---- the window: the kit's classes ---- */
static struct zt_win *win;
static struct zt_w *title_l, *page_f, *find_f, *bar, *side, *view, *stat_l, *btn[7];
static char pagebuf[16], findbuf[64], found[64] = "\x01", title[96], statbuf[240];
static const char *const blab[7] = { "<", ">", "-", "+", "Width", "Page", "Pages" };
static int sidebar = 1, U4;
/* the matches of find on the page shown: their characters' indexes */
static int nmatch, curmatch, mfirst[512], mlen;
static int vw(void) { return view->w; }
static int vh(void) { return view->h; }
static void info(int kind, int secs, const char *fmt, ...)
{
    static char msg[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    zt_info(bar, kind, msg, 0, 0, 0);
    if (secs) zt_info_timeout(bar, secs);
    say("bar %s", msg);
}
static void compute_scale(void)
{
    if (!have) return;
    s32 *b = P.box[page];
    s32 bwp = b[2] - b[0], bhp = b[3] - b[1];
    if (bwp < 0) bwp = -bwp;
    if (bhp < 0) bhp = -bhp;
    if (P.rot[page] == 90 || P.rot[page] == 270) { s32 t = bwp; bwp = bhp; bhp = t; }
    if (bwp < FX(16)) bwp = FX(16);
    if (bhp < FX(16)) bhp = FX(16);
    int room = vw() - 4 * U4 - zt_th.scrollbar, roomh = vh() - 4 * U4;
    if (room < 16) room = 16;
    if (roomh < 16) roomh = 16;
    if (fit == FIT_WIDTH) scale = (s32)(((s64)room << 32) / bwp);
    else if (fit == FIT_PAGE) {
        s32 a = (s32)(((s64)room << 32) / bwp), c = (s32)(((s64)roomh << 32) / bhp);
        scale = a < c ? a : c;
    } else scale = (s32)((s64)zoom * 65536 / 100);    /* 100 %: a point a pixel */
    if (scale < 0x1000) scale = 0x1000;
    if (scale > FX(8)) scale = FX(8);
    zoom = (int)(((s64)scale * 100 + 32768) / 65536);  /* (rounded: 90 % stays 90 % at the next page) */
}
static int laid_w = -1, laid_h = -1;
static int view_dirty;                  /* (the page to be drawn again at the pass's end: once, however often asked) */
static void relay(int keep_top)         /* the page's scale and size for the view now; the view's height of it */
{
    laid_w = vw(), laid_h = vh();
    compute_scale();
    int tw, th;
    if (have && list_of(page, scale, &tw, &th, 0)) { pw = tw; ph = th; }
    else pw = ph = 0;
    int total = have ? ph + 4 * U4 : 0, t = keep_top ? top : 0, most = total - view->h;
    view->count = total;                /* (the content's height and the line shown: drawn once a pass, view_dirty) */
    view->top = t > most ? most : t;
    if (view->top < 0) view->top = 0;
    top = view->top;
    view_dirty = 1;
}
static void set_status(void)
{
    int w, h, o;
    struct pdl *d = have ? list_of(page, scale, &w, &h, 0) : 0;
    char s[240];
    if (!have) o = snprintf(s, sizeof s, "No document");
    else o = snprintf(s, sizeof s, "Page %u of %u, %d %%", page + 1, P.npages, zoom);
    if (nmatch) o += snprintf(s + o, sizeof s - (u32)o, ", %d match%s here", nmatch, nmatch == 1 ? "" : "es");
    if (d && pdl_notes(d)[0] && o < 200) snprintf(s + o, sizeof s - (u32)o, "; left out: %s", pdl_notes(d));
    if (strcmp(s, statbuf)) { snprintf(statbuf, sizeof statbuf, "%s", s); zt_settext(stat_l, statbuf); }
    if (win && win->focus != page_f) {
        char pg[16];
        snprintf(pg, sizeof pg, "%u / %u", have ? page + 1 : 0, have ? P.npages : 0);
        if (strcmp(pg, pagebuf)) {
            snprintf(pagebuf, sizeof pagebuf, "%s", pg);
            page_f->len = page_f->cur = (unsigned short)strlen(pagebuf);
            page_f->top = 0;
            zt_draw(page_f);
        }
    }
    for (int i = 0; i < 7; i++) zt_enable(btn[i], have && !((i == 0 && page == 0) || (i == 1 && page + 1 >= P.npages)));
}

/* ---- the page's rows in view, strip by strip: inside the document view (content) ---- */
static void paint_page(struct zt_w *w, int x0, int y0, int ww, int hh)
{
    unsigned bg = zx_mix(zt_th.col[ZC_WINDOW], zt_th.col[ZC_TEXT], 40);
    int id = w->win->id, vx = w->x, vy = w->y, right = vx + w->w - zt_th.scrollbar;
    zt_fill(id, x0, y0, ww, hh, bg);
    if (!have) {
        const char *m = why[0] ? why : "Open a PDF: Ctrl+O, or drop it here.";
        zt_text(id, ZF_UI, vx + 4 * U4, vy + 6 * U4, zt_th.col[ZC_DIM], (int)bg, m, (int)strlen(m));
        return;
    }
    int pw_, ph_;
    struct ptext *t;
    if (!(zt_caps.flags & (DPYCAP_ALPHA | DPYCAP_PIXELS32))) {      /* (a server that takes neither: said, not grey) */
        const char *m = "This display cannot show a PDF's pages (the display server is too old).";
        zt_text(id, ZF_UI, vx + 4 * U4, vy + 6 * U4, zt_th.col[ZC_DANGER], (int)bg, m, (int)strlen(m));
        return;
    }
    struct pdl *d = list_of(page, scale, &pw_, &ph_, &t);
    if (!d) {
        const char *m = P.why[0] ? P.why : "This page could not be read.";
        zt_text(id, ZF_UI, vx + 4 * U4, vy + 6 * U4, zt_th.col[ZC_DANGER], (int)bg, m, (int)strlen(m));
        return;
    }
    int px = vx + (w->w - zt_th.scrollbar - pw_) / 2;
    if (px < vx + 2 * U4 && pw_ > w->w - zt_th.scrollbar - 4 * U4) px = vx + 2 * U4;
    int py = vy + 2 * U4 - w->top, cw = pw_;
    if (px + cw > right) cw = right - px;
    if (cw <= 0) return;
    zt_fill(id, px + 2, py + 2, cw, ph_, zx_mix(bg, 0, 60));     /* (a shadow) */
    int ya = y0 - py > 0 ? y0 - py : 0, yb = y0 + hh - py < ph_ ? y0 + hh - py : ph_;
    unsigned *buf = malloc((u32)pw_ * 32 * 4);
    u32 t0 = sys_hrtime();
    for (int y = ya; buf && y < yb; y += 32) {
        int n = yb - y < 32 ? yb - y : 32;
        pdl_draw(d, buf, pw_, y, n);
        for (int m = 0; m < nmatch; m++)       /* the matches of find: a mark of the accent over their boxes */
            for (int k = mfirst[m]; k < mfirst[m] + mlen && (u32)k < t->n; k++) {
                int bxk = t->x[k], byk = t->y[k], bwk = t->w[k], bhk = t->h[k];
                unsigned c = m == curmatch ? zt_th.col[ZC_ACCENT] : zt_th.col[ZC_SELECT];
                for (int yy = byk > y ? byk : y; yy < byk + bhk && yy < y + n; yy++)
                    for (int xx = bxk < 0 ? 0 : bxk; xx < bxk + bwk && xx < pw_; xx++) {
                        unsigned *q = &buf[(u32)(yy - y) * (u32)pw_ + (u32)xx];
                        unsigned o = *q;
                        *q = 0xFF000000u | ((((o >> 16) & 255) + ((c >> 16) & 255)) / 2) << 16 |
                             ((((o >> 8) & 255) + ((c >> 8) & 255)) / 2) << 8 | (((o & 255) + (c & 255)) / 2);
                    }
            }
        if (!(zt_caps.flags & DPYCAP_ALPHA)) {  /* the classic desktop (audit 2026-12-24, desktop-19: the page stayed
                                                 * an empty grey there): the rows straight from this memory, the
                                                 * server makes the screen's pens of them (DPY_PIXELS, D113) */
            struct dpypixels q;
            memset(&q, 0, sizeof q);
            q.size = DPYPIXELS_D111;
            q.format = PIXF_ARGB32;
            q.scale = 1;
            q.data = (unsigned)buf;
            q.bpr = (unsigned short)(pw_ * 4);
            q.w = (unsigned short)cw, q.h = (unsigned short)n;
            q.dx = (short)px, q.dy = (short)(py + y);
            int cx0 = x0 > vx ? x0 : vx, cx1 = x0 + ww < right ? x0 + ww : right;
            int cy0 = y0 > vy ? y0 : vy, cy1 = y0 + hh < vy + w->h ? y0 + hh : vy + w->h;
            if (cx1 > cx0 && cy1 > cy0) {
                q.cx = (short)cx0, q.cy = (short)cy0, q.cw = (unsigned short)(cx1 - cx0), q.ch = (unsigned short)(cy1 - cy0);
                dpy_flush();
                dpy_call(DPY_PIXELS, (unsigned)id, (unsigned)&q, 0, 0);
            }
            continue;
        }
        int iid = dpy_image_argb(pw_, n, buf);
        if (iid > 0) {
            dpy_rimage(id, iid, 0, 0, cw, n, px, py + y, 255);
            dpy_flush();
            dpy_image_free(iid);
        }
    }
    free(buf);
    if (yb > ya) say("drawn rows %d-%d of page %u in %u ms", ya, yb, page + 1, (sys_hrtime() - t0) / 709u);
}
static void scrolled(struct zt_w *w) { top = w->top; }

/* ---- the sidebar: the pages small (content: pictures of the pages), drawn when they come into view ---- */
#define NTHUMB 64
static int thumb_id[NTHUMB], thumb_page[NTHUMB], thumb_w[NTHUMB], thumb_h[NTHUMB], side_top;
static int sidew(void) { return side->w; }
static int thumb_of(u32 pg)
{
    for (int i = 0; i < NTHUMB; i++) if (thumb_id[i] > 0 && thumb_page[i] == (int)pg) return i;
    return -1;
}
static int th_h(void) { return sidew() * 13 / 10 + zt_font[ZF_SMALL].height + 2 * U4; }
static void paint_side(struct zt_w *w, int x0, int y0, int ww, int hh)
{
    unsigned bg = zt_th.col[ZC_GROUP];
    int id = w->win->id, sw = w->w, vy = w->y, u = U4;
    zt_fill(id, x0, y0, ww, hh, bg);
    if (!have) return;
    int rh = th_h();
    for (u32 pg = (u32)(side_top / rh); pg < P.npages; pg++) {
        int y = vy + (int)pg * rh - side_top + u;
        if (y >= vy + w->h) break;
        int k = thumb_of(pg), tw = sw - 6 * u, x = w->x + 3 * u;
        if (pg == page) zt_fill(id, w->x + u, y - u / 2, sw - 2 * u, rh - u, zt_th.col[ZC_SELECT]);
        if (k >= 0) dpy_rimage(id, thumb_id[k], 0, 0, thumb_w[k], thumb_h[k], x + (tw - thumb_w[k]) / 2, y, 255);
        else {                          /* (its outline until it is made) */
            int fh = sw * 13 / 10 - 2 * u;
            unsigned c = zt_th.col[ZC_BORDER];
            zt_fill(id, x, y, tw, 1, c); zt_fill(id, x, y + fh - 1, tw, 1, c);
            zt_fill(id, x, y, 1, fh, c); zt_fill(id, x + tw - 1, y, 1, fh, c);
        }
        char n[12];
        int nl = snprintf(n, sizeof n, "%u", pg + 1);
        zt_text(id, ZF_SMALL, w->x + sw / 2 - zt_textw(ZF_SMALL, n, nl) / 2,
                y + sw * 13 / 10 - u - zt_font[ZF_SMALL].height, pg == page ? zt_th.col[ZC_SELECT_TEXT] : zt_th.col[ZC_DIM],
                -1, n, nl);
    }
}
static void go_page(long pg, int at_end);
static int side_input(struct zt_w *w, const struct dpyev *e)
{
    if (!have) return 0;
    int d = keys_wheel(e);
    if (d) {                            /* (D135) the wheel: a page's picture a step */
        int rh = th_h(), most = (int)P.npages * rh - w->h, was = side_top;
        side_top += d / 3 * rh;
        if (side_top > most) side_top = most;
        if (side_top < 0) side_top = 0;
        if (side_top != was) { zt_draw(w); say("sidebar at page %d", side_top / rh + 1); }
        return 1;
    }
    if (e->type != EV_BUTTON || (e->code & 0x80) || (e->code & 0x7F) != 1) return 0;
    u32 pg = (u32)((e->y - w->y + side_top) / th_h());
    if (pg < P.npages) go_page((long)pg, 0);
    return 1;
}
static int make_thumb(void)             /* one missing thumbnail of a page in view -> 1 made */
{
    if ((side->flags & ZWF_HIDE) || !have || sidew() <= 6 * U4) return 0;
    if (!(zt_caps.flags & DPYCAP_ALPHA)) return 0;      /* (the classic desktop keeps no pictures: the pages' numbers) */
    int rh = th_h(), sw = sidew();
    for (u32 pg = (u32)(side_top / rh); pg < P.npages && (int)pg * rh - side_top < side->h; pg++) {
        if (thumb_of(pg) >= 0) continue;
        s32 *b = P.box[pg];
        s32 bwp = b[2] - b[0];
        if (bwp < 0) bwp = -bwp;
        if (P.rot[pg] == 90 || P.rot[pg] == 270) { bwp = b[3] - b[1]; if (bwp < 0) bwp = -bwp; }
        s32 sc = (s32)(((s64)(sw - 6 * U4) << 32) / (bwp > FX(16) ? bwp : FX(16)));
        int w, h;
        struct pdl *d = pdf_page(&P, pg, sc, &w, &h, 0);
        int slot = -1;
        for (int i = 0; i < NTHUMB; i++) if (thumb_id[i] <= 0) { slot = i; break; }
        if (slot < 0) {                 /* the one furthest from the page shown goes */
            int far = 0;
            for (int i = 1; i < NTHUMB; i++) {
                int di = thumb_page[i] - (int)page, df = thumb_page[far] - (int)page;
                if ((di < 0 ? -di : di) > (df < 0 ? -df : df)) far = i;
            }
            dpy_image_free(thumb_id[far]);
            slot = far;
        }
        thumb_id[slot] = -1;
        thumb_page[slot] = (int)pg;
        if (d) {
            if (h > sw * 13 / 10 - 2 * U4) h = sw * 13 / 10 - 2 * U4;
            unsigned *buf = malloc((u32)w * (u32)h * 4);
            if (buf) {
                pdl_draw(d, buf, w, 0, h);
                thumb_id[slot] = dpy_image_argb(w, h, buf);
                thumb_w[slot] = w;
                thumb_h[slot] = h;
                free(buf);
            }
            pdl_free(d);
        }
        if (thumb_id[slot] <= 0) thumb_id[slot] = 0;
        return 1;
    }
    return 0;
}

/* ---- moving ---- */
static void find_here(void);
static void go_page(long pg, int at_end)
{
    if (!have) return;
    if (pg < 0) pg = 0;
    if (pg >= (long)P.npages) pg = (long)P.npages - 1;
    page = (u32)pg;
    top = at_end ? 1 << 30 : 0;
    relay(1);
    find_here();
    int rh = th_h();                    /* the sidebar follows */
    if ((int)page * rh < side_top) side_top = (int)page * rh;
    if ((int)page * rh + rh > side_top + side->h) side_top = (int)page * rh + rh - side->h;
    view_dirty = 1;
    zt_draw(side);
    set_status();
    say("page %u of %u at %d %%", page + 1, P.npages, zoom);
}
static void scroll_by(int dy)
{
    int total = view->count, nt = top + dy;
    if (nt < 0) { if (page > 0 && dy < -U4 * 2 && top == 0) { go_page((long)page - 1, 1); return; } nt = 0; }
    if (nt > total - vh()) {
        if (page + 1 < P.npages && top >= total - vh() && dy > U4 * 2) { go_page((long)page + 1, 0); return; }
        nt = total - vh();
    }
    if (nt < 0) nt = 0;
    if (nt == top) return;
    /* (audit 2026-12-24, desktop-17) a step smaller than the view: the rows that stay are copied on the screen (one
     * order) and only the rows that came in are rasterised, not the whole view again (9 s a view on a 14 MHz
     * machine); the scroll bar's thumb follows */
    int d = nt - top, n = d < 0 ? -d : d, h = vh(), cw = vw() - zt_th.scrollbar;
    top = nt;
    if (n >= h || cw <= 0 || view_dirty) { zt_docview_set(view, total, top); return; }
    view->top = top;
    if (d > 0) {
        dpy_copy(win->id, view->x, view->y + n, cw, h - n, view->x, view->y);
        zt_draw_part(view, view->x, view->y + h - n, cw, n);
    } else {
        dpy_copy(win->id, view->x, view->y, cw, h - n, view->x, view->y + n);
        zt_draw_part(view, view->x, view->y, cw, n);
    }
    zt_draw_part(view, view->x + cw, view->y, zt_th.scrollbar, h);
}
static void set_fit(int f, int z)
{
    fit = f;
    if (f == FIT_ZOOM) zoom = z < 25 ? 25 : z > 800 ? 800 : z;
    int frac = view->count > 0 ? (int)((s64)top * 1000 / view->count) : 0;
    relay(0);
    top = (int)((s64)frac * view->count / 1000);
    zt_docview_set(view, view->count, top);     /* (drawn here: not again at the pass's end) */
    view_dirty = 0;
    top = view->top;
    set_status();
    say("zoom %d %% (%s)", zoom, f == FIT_WIDTH ? "width" : f == FIT_PAGE ? "page" : "set");
}
static int lower(int c) { return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) ? c + 32 : c; }
static void find_here(void)
{
    nmatch = 0;
    curmatch = 0;
    u16 f[sizeof findbuf];              /* what is looked for, as the page's characters are: Unicode */
    mlen = 0;
    for (const u8 *p = (const u8 *)findbuf; *p;) {
        int c = *p++, more = c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (more) for (c &= more == 2 ? 0x0F : 0x1F; more && (*p & 0xC0) == 0x80; more--) c = c << 6 | (*p++ & 0x3F);
        f[mlen++] = (u16)c;
    }
    if (!have || !mlen) return;
    int w, h;
    struct ptext *t = 0;
    if (!list_of(page, scale, &w, &h, &t) || !t) return;
    for (u32 i = 0; i + (u32)mlen <= t->n && nmatch < 512; i++) {
        int k = 0;
        while (k < mlen && lower(t->ch[i + (u32)k]) == lower(f[k])) k++;
        if (k == mlen) mfirst[nmatch++] = (int)i;
    }
}
static void show_match(void)
{
    if (!nmatch) return;
    int w, h;
    struct ptext *t = 0;
    list_of(page, scale, &w, &h, &t);
    if (!t) return;
    int y = t->y[mfirst[curmatch]];
    if (y < top || y > top + vh() - 6 * U4) { top = y - vh() / 3; if (top > view->count - view->h) top = view->count - view->h; if (top < 0) top = 0; view->top = top; }
    view_dirty = 1;                     /* (moved and drawn once at the pass's end) */
    set_status();
}
static void find_next(int dir)
{
    if (!have || !findbuf[0]) return;
    if (nmatch && curmatch + dir >= 0 && curmatch + dir < nmatch) { curmatch += dir; show_match(); return; }
    long from = (long)page;
    for (u32 k = 1; k <= P.npages; k++) {       /* the next page with a match (its text read as its list is made), this
                                                 * one's first again when no other has any */
        long pg = (from + (long)(dir > 0 ? k : P.npages - k)) % (long)P.npages;
        page = (u32)pg;
        top = 0;
        relay(0);
        find_here();
        if (nmatch) {
            curmatch = dir > 0 ? 0 : nmatch - 1;
            say("find \"%s\": page %u, %d matches", findbuf, page + 1, nmatch);
            show_match();
            zt_draw(side);
            return;
        }
    }
    info(ZTI_INFO, 400, "\"%s\" is not in the document", findbuf);
    say("find \"%s\": none", findbuf);
    view_dirty = 1;
    set_status();
}

/* ---- opening ---- */
static int open_doc(const char *p)
{
    if (have) { drop_cache(); pdf_close(&P); have = 0; }
    for (int i = 0; i < NTHUMB; i++) { if (thumb_id[i] > 0) dpy_image_free(thumb_id[i]); thumb_id[i] = 0; }
    snprintf(path, sizeof path, "%s", p);
    why[0] = 0;
    u32 t0 = sys_hrtime();
    int r = pdf_open(&P, p);
    const char *b = strrchr(p, '/');
    if (r) {
        snprintf(why, sizeof why, "%s: %s", b ? b + 1 : p, P.why);
        info(ZTI_ERROR, 0, "%s", why);
        say("open %s: %s", p, P.why);
        return r;
    }
    have = 1;
    page = 0;
    top = side_top = 0;
    snprintf(title, sizeof title, "%s", b ? b + 1 : p);
    zt_settext(title_l, title);
    say("opened %s: %u pages, %u objects, in %u ms", p, P.npages, P.nobj, (sys_hrtime() - t0) / 709u);
    return 0;
}

/* ---- keys, buttons, the menu ---- */
enum { A_NONE, A_OPEN, A_NEXT, A_PREV, A_DOWN, A_UP, A_PGDN, A_PGUP, A_FIRST, A_LAST, A_ZIN, A_ZOUT, A_WIDTH, A_FULL, A_SIDE,
       A_FIND, A_FNEXT, A_FPREV, A_GOTO, A_HELP, A_QUIT, A_CANCEL, A_N };
static const char *const actname[A_N] = { "none", "open", "next-page", "previous-page", "down", "up", "page-down", "page-up",
                                          "first", "last", "zoom-in", "zoom-out", "fit-width", "fit-page", "sidebar",
                                          "find", "find-next", "find-previous", "go-to", "help", "quit", "cancel" };
static const char defaults[] =
    "# zenith-pdf's keys (docs/man/zenith-pdf.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "[main]\n<C-o> open\n<Right> next-page\n<Left> previous-page\n<Down> down\n<Up> up\n<S-Down> page-down\n<Space> page-down\n"
    "<S-Up> page-up\n<BS> page-up\n<C-Up> first\n<C-Down> last\n+ zoom-in\n= zoom-in\n- zoom-out\nw fit-width\n"
    "p fit-page\n<F9> sidebar\n<C-f> find\n/ find\n<F3> find-next\nn find-next\nN find-previous\n<C-g> go-to\n<F1> help\n"
    "<Help> help\nq quit\n<C-q> quit\n<C-w> quit\n<Esc> cancel\n";
static struct kbind binds[48];
static struct keyset K = { actname, A_N, binds, 0, 48, "" };
static void chose(const char *p)
{
    if (!p) return;
    open_doc(p);
    relay(0);
    view_dirty = 1;
    zt_draw(side);
    set_status();
}
static void show_side(int on)
{
    sidebar = on;
    side->flags = (u8)(on ? side->flags & ~ZWF_HIDE : side->flags | ZWF_HIDE);
    zt_relayout(win);
}
static void act(int a)
{
    switch (a) {
    case A_OPEN: {                      /* the kit's file chooser (D70 stage 13) */
        char d[ZPATH_MAX];
        const char *h = getenv("HOME");
        snprintf(d, sizeof d, "%s", have ? path : h && *h ? h : "/");
        char *s = have ? strrchr(d, '/') : 0;
        if (s && s != d) *s = 0;
        zt_choose("Open a PDF", d, 0, 0, chose);
        break;
    }
    case A_NEXT: go_page((long)page + 1, 0); break;
    case A_PREV: go_page((long)page - 1, 0); break;
    case A_DOWN: scroll_by(10 * U4); break;
    case A_UP: scroll_by(-10 * U4); break;
    case A_PGDN: if (top >= view->count - vh()) go_page((long)page + 1, 0); else scroll_by(vh() - 8 * U4); break;
    case A_PGUP: if (top <= 0) go_page((long)page - 1, 1); else scroll_by(-(vh() - 8 * U4)); break;
    case A_FIRST: go_page(0, 0); break;
    case A_LAST: go_page((long)P.npages - 1, 0); break;
    case A_ZIN: set_fit(FIT_ZOOM, zoom * 5 / 4 + 1); break;
    case A_ZOUT: set_fit(FIT_ZOOM, zoom * 4 / 5); break;
    case A_WIDTH: set_fit(FIT_WIDTH, 0); break;
    case A_FULL: set_fit(FIT_PAGE, 0); break;
    case A_SIDE: show_side(!sidebar); break;
    case A_FIND: win->focus = find_f; zt_draw(find_f); break;
    case A_FNEXT: find_next(1); break;
    case A_FPREV: find_next(-1); break;
    case A_GOTO:
        pagebuf[0] = 0;
        page_f->len = page_f->cur = 0;
        win->focus = page_f;
        zt_draw(page_f);
        break;
    case A_HELP:
        info(ZTI_INFO, 1200, "Space next screen, arrows move, +/- zoom, w width, p page, Ctrl+F find, F3 next, Ctrl+G go to a page");
        break;
    case A_QUIT: quit = 1; break;
    case A_CANCEL:
        if (bar->text) zt_info(bar, 0, 0, 0, 0, 0);
        else if (nmatch || findbuf[0]) { nmatch = 0; findbuf[0] = 0; find_f->len = find_f->cur = 0; zt_draw(find_f); view_dirty = 1; }
        win->focus = view;
        break;
    }
    set_status();
}
static void b_act(struct zt_w *w)
{
    static const u8 map[7] = { A_PREV, A_NEXT, A_ZOUT, A_ZIN, A_WIDTH, A_FULL, A_SIDE };
    for (int i = 0; i < 7; i++) if (btn[i] == w) act(map[i]);
}
static int prefix;
static int keyhook(struct dpyev *e)
{
    if (e->type != EV_KEY || !win || e->win != (unsigned)win->id)
        return 0;
    int k = keys_code(e), d = keys_wheel(e);
    if (d && e->x >= view->x && e->x < view->x + view->w && e->y >= view->y && e->y < view->y + view->h) {
        scroll_by(d * zt_font[ZF_UI].height);   /* (D135) the wheel: at a page's end the next one */
        return 1;
    }
    if (!k) return 0;
    if (win->focus == page_f) {         /* the page field: digits, Return goes there, Esc leaves */
        if (k == 13 || k == 27) {
            win->focus = view;
            if (k == 13) { long n = atoi(pagebuf); if (n >= 1) go_page(n - 1, 0); }
            pagebuf[0] = 0;
            set_status();
            return 1;
        }
        return !((k >= '0' && k <= '9') || k == 8 || k == 127 || k == ZK_LEFT || k == ZK_RIGHT);
    }
    if (win->focus == find_f) {         /* find: each change marks, Return the next, Esc or Down leaves */
        if (k == 13) { find_next(1); return 1; }
        if (k == 27 || k == ZK_DOWN) { win->focus = view; zt_draw(find_f); if (k == 27) act(A_CANCEL); return 1; }
        return 0;
    }
    const struct kbind *b;
    if (prefix) { b = keys_find(&K, prefix, k); prefix = 0; }
    else if (keys_prefix(&K, k)) { prefix = k; return 1; }
    else b = keys_find(&K, k, 0);
    if (!b || !b->act) return 0;
    act(b->act);
    return 1;
}
static void on_menu(struct zt_win *w, int m, int item)
{
    (void)w;
    static const u8 map[3][6] = { { A_OPEN, A_GOTO, A_FIND, A_FNEXT, A_QUIT }, { A_ZIN, A_ZOUT, A_WIDTH, A_FULL, A_SIDE },
                                  { A_FIRST, A_PREV, A_NEXT, A_LAST } };
    if (m >= 0 && m < 3 && item >= 0 && item < 6 && map[m][item]) act(map[m][item]);
}
static void on_close(struct zt_win *w) { (void)w; quit = 1; }
static void on_drop(struct zt_win *w, const char *paths)
{
    (void)w;
    const char *nl = strchr(paths, '\n');
    if (paths[0] != '/') return;
    char p[ZPATH_MAX];
    snprintf(p, sizeof p, "%.*s", nl ? (int)(nl - paths) : (int)strlen(paths), paths);
    chose(p);
}
static int idle_n;
/* after each pass -> 1: there is more to do without an event (the loop wakes in a fifth of a second), 0: nothing
 * (it sleeps until one). It woke five times a second for ever (audit 2026-12-24, desktop-16). */
static int idle(void)
{
    if (vw() != laid_w || vh() != laid_h) { relay(1); view_dirty = 1; zt_draw(side); set_status(); }
    if (strcmp(findbuf, found)) {       /* the find field changed: the marks (the page drawn again only when they do) */
        snprintf(found, sizeof found, "%s", findbuf);
        int was = nmatch;
        find_here();
        if (nmatch) show_match();
        else if (was) view_dirty = 1;
        set_status();
    }
    if (++idle_n < 3) return 1;         /* (the user first: the sidebar and the next page after a pause) */
    idle_n = 0;
    if (make_thumb()) { zt_draw(side); idle_n = 2; return 1; }  /* (the next one at the next wake) */
    int w, h;
    if (have && page + 1 < P.npages) list_of(page + 1, scale, &w, &h, 0);   /* the next page read ahead */
    return 0;
}
static void setting(const char *k, const char *v)
{
    if (!strcmp(k, "fit")) fit = !strcmp(v, "page") ? FIT_PAGE : !strcmp(v, "zoom") ? FIT_ZOOM : FIT_WIDTH;
    if (!strcmp(k, "zoom")) { zoom = atoi(v); if (zoom < 25 || zoom > 800) zoom = 100; }
    if (!strcmp(k, "sidebar")) sidebar = atoi(v) != 0;
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", defaults); return 0; }
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0, startpage = 1;
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) verbose++;
        else if (!strcmp(argv[a], "-p") && a + 1 < argc) startpage = atoi(argv[++a]);
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (argc - a > 1) zusage(USAGE);
    u32 t0 = sys_hrtime();
    pdf_font_sans = "/usr/share/fonts/truetype/go.ttf";
    pdf_font_mono = "/usr/share/fonts/truetype/go-mono.ttf";
    pdf_font_serif = 0;
    pdf_jpeg = jpeg;
    if (zt_open(ME) < 0) { dprintf(2, "%s: %s\n", ME, zwhy("no desktop")); return 1; }
    U4 = zt_th.unit;
    int sw = 150 * U4, sh = 130 * U4;
    zx_kit_app(ME, setting, &sw, &sh);
    if (ww <= 0) ww = sw;
    if (wh <= 0) wh = sh;
    if (keys_load(&K, defaults, sizeof defaults - 1, ME) && verbose) dprintf(1, "%s: wrote ~/.config/%s/keys\n", ME, ME);
    if (K.bad[0]) dprintf(2, "%s: %s\n", ME, K.bad);

    struct zt_w *root = zt_vbox(), *head = zt_add(root, zt_hbox());
    title_l = zt_add(head, zt_label("No document"));
    title_l->flags |= ZWF_GROW;
    page_f = zt_add(head, zt_field(pagebuf, sizeof pagebuf, 0));
    page_f->sw = (short)(zt_textw(ZF_UI, "0000 / 0000", 11) + 4 * U4);
    for (int i = 0; i < 7; i++) btn[i] = zt_add(head, zt_button(blab[i], b_act));
    find_f = zt_add(head, zt_field(findbuf, sizeof findbuf, 0));
    find_f->sw = (short)(40 * U4);
    if (ww < 150 * U4) find_f->flags |= ZWF_HIDE;
    if (ww < 120 * U4) btn[6]->flags |= ZWF_HIDE;
    bar = zt_add(root, zt_infobar());
    struct zt_w *body = zt_add(root, zt_hbox());
    body->flags |= ZWF_GROW | ZWF_FILL;
    side = zt_add(body, zt_canvas(28 * U4, 0, paint_side, side_input));
    side->flags = ZWF_FILL;             /* (its own width, the body's height) */
    if (!sidebar || ww < 120 * U4) side->flags |= ZWF_HIDE;
    view = zt_add(body, zt_docview(paint_page, 0, scrolled));
    stat_l = zt_add(root, zt_label(""));
    stat_l->flags |= ZWF_SMALL | ZWF_DIM;

    if (a < argc) {
        char p[ZPATH_MAX];
        if (argv[a][0] != '/' && sys_getcwd(p, sizeof p) >= 0) { u32 l = strlen(p); snprintf(p + l, sizeof p - l, "/%s", argv[a]); }
        else snprintf(p, sizeof p, "%s", argv[a]);
        open_doc(p);
        if (have && startpage > 1) page = (u32)(startpage - 1 < (int)P.npages ? startpage - 1 : (int)P.npages - 1);
    }
    win = zt_window_at("PDF", root, ax, ay, ww, wh);
    if (!win) { dprintf(2, "%s: %s\n", ME, zwhy("no window")); zt_end(); return 1; }
    win->menu = on_menu;
    win->close = on_close;
    win->focus = view;
    zt_event_hook = keyhook;
    zt_accept_drops(win, on_drop);
    zt_menu(win, "Document\tOpen...\tGo to page\tFind\tFind next\tQuit\n"
                 "View\tZoom in\tZoom out\tFit width\tFit page\tPages sidebar\n"
                 "Go\tFirst page\tPrevious page\tNext page\tLast page\n");
    relay(0);                           /* (laid out by zt_window_at: the page's scale now; one pass draws all) */
    set_status();
    zt_step(0);
    view_dirty = 0;                     /* (that pass drew the page: it was drawn a second time right after, 9 s on a
                                         * 14 MHz machine, audit 2026-12-24, desktop-17) */
    say("shown in %u ms", (sys_hrtime() - t0) / 709u);
    for (int more = 1; !quit && zt_step(more ? 20 : -1) > 0;) {
        more = idle();
        if (view_dirty) { view_dirty = 0; zt_draw(view); }
    }
    zx_setting_set("fit", fit == FIT_PAGE ? "page" : fit == FIT_ZOOM ? "zoom" : "width");
    char z[12];
    snprintf(z, sizeof z, "%d", zoom);
    zx_setting_set("zoom", z);
    zx_setting_set("sidebar", sidebar ? "1" : "0");
    if (have) { drop_cache(); pdf_close(&P); }
    zx_size_save(ME, win->w, win->h);
    zt_end();
    return 0;
}
