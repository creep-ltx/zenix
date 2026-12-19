/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-pdf: a PDF viewer (DESIGN D71 12.5, docs/d71-zenith-tools.md; docs/man/zenith-pdf.txt). The renderer is
 * Zenix's own (pdfobj.c, pdfdraw.c, pdfrast.c); this is the window: a page at a time, fitted to the width or whole or
 * zoomed, the pages small in a sidebar, find, a page field. A page becomes a display list once (kept for it and the
 * pages beside it); the rows in view are drawn from it in strips and sent to the display server. */
#include "zx.h"
#include "pdfint.h"
#include "../imgload.h"

static const char USAGE[] = "usage: zenith-pdf [-v] [-at X Y] [-size W H] [-p PAGE] [FILE]\n"
                            "       zenith-pdf -K\n";
#define ME "zenith-pdf"

static struct pdf P;
static int have;
static char path[ZPATH_MAX], why[160];
static u32 page;                        /* the page shown (0-based) */
enum { FIT_WIDTH, FIT_PAGE, FIT_ZOOM };
static int fit, zoom = 100;             /* zoom in percent when FIT_ZOOM */
static s32 scale;                       /* pixels a point, 16.16, of the page shown */
static int pw, ph, top;                 /* the page in pixels, the first row in view */
static int sidebar = 1;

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
    zx_say_verbose("page %u read in %u ms: %u items, %u characters%s%s", pg + 1, (sys_hrtime() - t0) / 709u,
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

/* ---- the window ---- */
enum { D_HEAD = 1, D_BAR = 2, D_SIDE = 4, D_PAGE = 8, D_STATUS = 16 };
static int hh, sh, sidew, vx, vy, vw, vh, hot = -1;
static struct zx_bar bar;
static struct zx_field pagef, findf;
static int page_focus, find_focus;
static struct zx_scroll sb;
static int bx[7], bw[7];
static const char *const blab[7] = { "<", ">", "-", "+", "Width", "Page", "Pages" };
/* the matches of find on the page shown: their characters' indexes */
static int nmatch, curmatch, mfirst[512], mlen;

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
    int room = vw - 4 * U - sb.w, roomh = vh - 4 * U;
    if (room < 16) room = 16;
    if (roomh < 16) roomh = 16;
    if (fit == FIT_WIDTH) scale = (s32)(((s64)room << 32) / bwp);
    else if (fit == FIT_PAGE) {
        s32 a = (s32)(((s64)room << 32) / bwp), c = (s32)(((s64)roomh << 32) / bhp);
        scale = a < c ? a : c;
    } else scale = (s32)((s64)zoom * 65536 / 100);    /* 100 %: a point a pixel */
    if (scale < 0x1000) scale = 0x1000;
    if (scale > FX(8)) scale = FX(8);
    zoom = (int)((s64)scale * 100 / 65536);
}
static void layout(void)
{
    int ch = zt_th.control;
    hh = zx_head_h();
    sh = zx_fh(ZF_SMALL) + 2 * U;
    int x = zx_W - 3 * U;
    findf.w = zx_W >= 150 * U ? 40 * U : 0;
    if (findf.w) { x -= findf.w; findf.x = x; findf.y = (hh - ch) / 2; findf.h = ch; x -= 3 * U; }
    for (int i = 6; i >= 0; i--) {
        bw[i] = zx_buttonw(blab[i]);
        if (i == 6 && zx_W < 120 * U) { bw[i] = 0; continue; }
        x -= bw[i];
        bx[i] = x;
        x -= i == 4 || i == 2 ? 3 * U : U;
    }
    pagef.w = zx_tw(ZF_UI, "0000 / 0000") + 2 * U;
    pagef.x = bx[0] - 2 * U - pagef.w;
    pagef.y = (hh - ch) / 2;
    pagef.h = ch;
    bar.x = 0; bar.y = hh; bar.w = zx_W; bar.h = bar.kind ? zx_bar_h() : 0;
    sidew = sidebar && zx_W >= 120 * U ? 28 * U : 0;     /* (D108) */
    vx = sidew; vy = hh + bar.h; vw = zx_W - sidew; vh = zx_H - vy - sh;
    sb.x = zx_W - 3 * U; sb.y = vy; sb.w = 3 * U; sb.h = vh;
    compute_scale();
    int tw, th;
    if (have && list_of(page, scale, &tw, &th, 0)) { pw = tw; ph = th; }
    else pw = ph = 0;
    sb.total = ph + 4 * U;
    sb.view = vh;
    if (top > sb.total - vh) top = sb.total - vh;
    if (top < 0) top = 0;
    sb.pos = top;
}
static void draw_head(void)
{
    unsigned bg = C(ZC_WINDOW);
    int ch = zt_th.control, y = (hh - ch) / 2;
    zt_fill(zx_win, 0, 0, zx_W, hh, bg);
    zt_fill(zx_win, 0, hh - 1, zx_W, 1, C(ZC_BORDER));
    const char *b = strrchr(path, '/');
    zx_text(ZF_BOLD, 3 * U, zx_ty(ZF_BOLD, 0, hh), pagef.x - 6 * U, C(ZC_TEXT), (int)bg, have ? (b ? b + 1 : path) : "No document");
    char pg[24];
    snprintf(pg, sizeof pg, "%u / %u", have ? page + 1 : 0, have ? P.npages : 0);
    if (!page_focus) zx_field_set(&pagef, pg);
    pagef.focus = page_focus;
    zx_field_draw(&pagef, bg);
    for (int i = 0; i < 7; i++) {
        if (!bw[i]) continue;
        int st = (hot == i ? ZXB_HOT : 0) | (!have ? ZXB_OFF : 0) | ((i == 4 && fit == FIT_WIDTH) || (i == 5 && fit == FIT_PAGE) || (i == 6 && sidebar) ? ZXB_ON : 0);
        if (have && ((i == 0 && page == 0) || (i == 1 && page + 1 >= P.npages))) st |= ZXB_OFF;
        zx_button(bx[i], y, bw[i], ch, blab[i], st, bg);
    }
    if (findf.w) { findf.focus = find_focus; zx_field_draw(&findf, bg); }
}
/* the page's rows in view, strip by strip */
static void draw_page(void)
{
    unsigned bg = zx_mix(C(ZC_WINDOW), C(ZC_TEXT), 40);
    int right = vx + vw - sb.w;
    zt_fill(zx_win, vx, vy, vw - sb.w, vh, bg);
    if (!have) {
        zx_text(ZF_UI, vx + 4 * U, vy + 6 * U, vw - 8 * U, C(ZC_DIM), (int)bg, why[0] ? why : "Open a PDF: Ctrl+O, or drop it here.");
        zx_scroll_draw(&sb, bg);
        return;
    }
    int w, h;
    struct ptext *t;
    struct pdl *d = list_of(page, scale, &w, &h, &t);
    if (!d) {
        zx_text(ZF_UI, vx + 4 * U, vy + 6 * U, vw - 8 * U, C(ZC_DANGER), (int)bg, P.why[0] ? P.why : "This page could not be read.");
        zx_scroll_draw(&sb, bg);
        return;
    }
    int px = vx + (vw - sb.w - w) / 2;
    if (px < vx + 2 * U && w > vw - sb.w - 4 * U) px = vx + 2 * U;
    int py = vy + 2 * U - top;
    int cw = w;
    if (px + cw > right) cw = right - px;
    if (cw <= 0) { zx_scroll_draw(&sb, bg); return; }
    zt_fill(zx_win, px + 2, py + 2, cw, h, zx_mix(bg, 0, 60));     /* (a shadow) */
    int y0 = vy - py > 0 ? vy - py : 0, y1 = vy + vh - py < h ? vy + vh - py : h;
    unsigned *buf = malloc((u32)w * 32 * 4);
    u32 t0 = sys_hrtime();
    for (int y = y0; buf && y < y1; y += 32) {
        int n = y1 - y < 32 ? y1 - y : 32;
        pdl_draw(d, buf, w, y, n);
        /* the matches of find: a mark of the accent over their boxes */
        for (int m = 0; m < nmatch; m++)
            for (int k = mfirst[m]; k < mfirst[m] + mlen && (u32)k < t->n; k++) {
                int bxk = t->x[k], byk = t->y[k], bwk = t->w[k], bhk = t->h[k];
                unsigned c = m == curmatch ? C(ZC_ACCENT) : C(ZC_SELECT);
                for (int yy = byk > y ? byk : y; yy < byk + bhk && yy < y + n; yy++)
                    for (int xx = bxk < 0 ? 0 : bxk; xx < bxk + bwk && xx < w; xx++) {
                        unsigned *q = &buf[(u32)(yy - y) * (u32)w + (u32)xx];
                        unsigned o = *q;
                        *q = 0xFF000000u | ((((o >> 16) & 255) + ((c >> 16) & 255)) / 2) << 16 |
                             ((((o >> 8) & 255) + ((c >> 8) & 255)) / 2) << 8 | (((o & 255) + (c & 255)) / 2);
                    }
            }
        int id = dpy_image_argb(w, n, buf);
        if (id > 0) {
            dpy_rimage(zx_win, id, 0, 0, cw, n, px, py + y, 255);
            dpy_flush();
            dpy_image_free(id);
        }
    }
    free(buf);
    zx_say_verbose("drawn rows %d-%d of page %u in %u ms", y0, y1, page + 1, (sys_hrtime() - t0) / 709u);
    zx_scroll_draw(&sb, bg);
}
/* the sidebar: the pages small, drawn when they come into view */
#define NTHUMB 64
static int thumb_id[NTHUMB], thumb_page[NTHUMB], thumb_w[NTHUMB], thumb_h[NTHUMB], side_top;
static int thumb_of(u32 pg)
{
    for (int i = 0; i < NTHUMB; i++) if (thumb_id[i] > 0 && thumb_page[i] == (int)pg) return i;
    return -1;
}
static int th_h(void) { return sidew * 13 / 10 + zx_fh(ZF_SMALL) + 2 * U; }
static void draw_side(void)
{
    if (!sidew) return;
    unsigned bg = C(ZC_GROUP);
    zt_fill(zx_win, 0, vy, sidew, vh, bg);
    zt_fill(zx_win, sidew - 1, vy, 1, vh, C(ZC_BORDER));
    if (!have) return;
    int rh = th_h();
    for (u32 pg = (u32)(side_top / rh); pg < P.npages; pg++) {
        int y = vy + (int)pg * rh - side_top + U;
        if (y >= vy + vh) break;
        int k = thumb_of(pg), tw = sidew - 6 * U, x = 3 * U;
        if (pg == page) zt_fill(zx_win, U, y - U / 2, sidew - 2 * U, rh - U, C(ZC_SELECT));
        if (k >= 0) dpy_rimage(zx_win, thumb_id[k], 0, 0, thumb_w[k], thumb_h[k], x + (tw - thumb_w[k]) / 2, y, 255);
        else zx_frame(x, y, tw, sidew * 13 / 10 - 2 * U, C(ZC_BORDER));
        char n[12];
        snprintf(n, sizeof n, "%u", pg + 1);
        zx_textr(ZF_SMALL, sidew / 2 + zx_tw(ZF_SMALL, n) / 2, y + sidew * 13 / 10 - U, pg == page ? C(ZC_SELECT_TEXT) : C(ZC_DIM), -1, n);
    }
}
static int make_thumb(void)             /* one missing thumbnail of a page in view -> 1 made */
{
    if (!sidew || !have) return 0;
    int rh = th_h();
    for (u32 pg = (u32)(side_top / rh); pg < P.npages && (int)pg * rh - side_top < vh; pg++) {
        if (thumb_of(pg) >= 0) continue;
        s32 *b = P.box[pg];
        s32 bwp = b[2] - b[0];
        if (bwp < 0) bwp = -bwp;
        if (P.rot[pg] == 90 || P.rot[pg] == 270) { bwp = b[3] - b[1]; if (bwp < 0) bwp = -bwp; }
        s32 sc = (s32)(((s64)(sidew - 6 * U) << 32) / (bwp > FX(16) ? bwp : FX(16)));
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
            if (h > sidew * 13 / 10 - 2 * U) h = sidew * 13 / 10 - 2 * U;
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
static void draw_status(void)
{
    unsigned bg = C(ZC_WINDOW);
    int y = zx_H - sh;
    zt_fill(zx_win, 0, y, zx_W, sh, bg);
    zt_fill(zx_win, 0, y, zx_W, 1, C(ZC_BORDER));
    char s[240];
    int w, h, o = 0;
    struct pdl *d = have ? list_of(page, scale, &w, &h, 0) : 0;
    if (!have) o = snprintf(s, sizeof s, "No document");
    else o = snprintf(s, sizeof s, "Page %u of %u, %d %%", page + 1, P.npages, zoom);
    if (nmatch) o += snprintf(s + o, sizeof s - (u32)o, ", %d match%s here", nmatch, nmatch == 1 ? "" : "es");
    if (d && pdl_notes(d)[0] && o < 200) snprintf(s + o, sizeof s - (u32)o, "; left out: %s", pdl_notes(d));
    zx_text(ZF_SMALL, 3 * U, zx_ty(ZF_SMALL, y, sh), zx_W - 6 * U, C(ZC_DIM), (int)bg, s);
}
static void draw(unsigned d)
{
    if (d & D_HEAD) draw_head();
    if (d & D_BAR) zx_bar_draw(&bar);
    if (d & D_SIDE) draw_side();
    if (d & D_PAGE) draw_page();
    if (d & D_STATUS) draw_status();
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
    layout();
    find_here();
    int rh = th_h();                    /* the sidebar follows */
    if ((int)page * rh < side_top) side_top = (int)page * rh;
    if ((int)page * rh + rh > side_top + vh) side_top = (int)page * rh + rh - vh;
    zx_dirty = ZX_ALL;
    zx_say_verbose("page %u of %u at %d %%", page + 1, P.npages, zoom);
}
static void scroll_by(int dy)
{
    int nt = top + dy;
    if (nt < 0) { if (page > 0 && dy < -U * 2 && top == 0) { go_page((long)page - 1, 1); return; } nt = 0; }
    if (nt > sb.total - vh) {
        if (page + 1 < P.npages && top >= sb.total - vh && dy > U * 2) { go_page((long)page + 1, 0); return; }
        nt = sb.total - vh;
    }
    if (nt < 0) nt = 0;
    if (nt != top) { top = nt; sb.pos = top; zx_dirty |= D_PAGE; }
}
static void set_fit(int f, int z)
{
    fit = f;
    if (f == FIT_ZOOM) zoom = z < 25 ? 25 : z > 800 ? 800 : z;
    int frac = sb.total > 0 ? (int)((s64)top * 1000 / sb.total) : 0;
    layout();
    top = (int)((s64)frac * sb.total / 1000);
    layout();
    zx_dirty = ZX_ALL;
    zx_say_verbose("zoom %d %% (%s)", zoom, f == FIT_WIDTH ? "width" : f == FIT_PAGE ? "page" : "set");
}
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static void find_here(void)
{
    nmatch = 0;
    curmatch = 0;
    mlen = (int)strlen(findf.e.b);
    if (!have || !mlen) return;
    int w, h;
    struct ptext *t = 0;
    if (!list_of(page, scale, &w, &h, &t) || !t) return;
    for (u32 i = 0; i + (u32)mlen <= t->n && nmatch < 512; i++) {
        int k = 0;
        while (k < mlen && lower(t->ch[i + (u32)k]) == lower((u8)findf.e.b[k])) k++;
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
    if (y < top || y > top + vh - 6 * U) { top = y - vh / 3; if (top < 0) top = 0; layout(); }
    zx_dirty |= D_PAGE | D_STATUS;
}
static void find_next(int dir)
{
    if (!have || !findf.e.n) return;
    if (nmatch && curmatch + dir >= 0 && curmatch + dir < nmatch) { curmatch += dir; show_match(); return; }
    /* the next page with a match (its text read as its display list is made) */
    for (u32 k = 1; k < P.npages; k++) {
        long pg = ((long)page + (long)(dir > 0 ? k : P.npages - k)) % (long)P.npages;
        page = (u32)pg;
        top = 0;
        layout();
        find_here();
        if (nmatch) {
            curmatch = dir > 0 ? 0 : nmatch - 1;
            zx_say_verbose("find \"%s\": page %u, %d matches", findf.e.b, page + 1, nmatch);
            show_match();
            zx_dirty = ZX_ALL;
            return;
        }
    }
    zx_bar_set(&bar, ZXI_INFO, "\"%s\" is not in the document", findf.e.b);
    bar.until = sys_ticks() + 400;
    zx_say_verbose("find \"%s\": none", findf.e.b);
    layout();
    zx_dirty = ZX_ALL;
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
    if (r) {
        const char *b = strrchr(p, '/');
        snprintf(why, sizeof why, "%s: %s", b ? b + 1 : p, P.why);
        zx_bar_set(&bar, ZXI_ERR, "%s", why);
        zx_say_verbose("open %s: %s", p, P.why);
        return r;
    }
    have = 1;
    page = 0;
    top = side_top = 0;
    zx_say_verbose("opened %s: %u pages, %u objects, in %u ms", p, P.npages, P.nobj, (sys_hrtime() - t0) / 709u);
    return 0;
}

/* ---- keys and the mouse ---- */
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
    layout();
    zx_dirty = ZX_ALL;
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
    case A_DOWN: scroll_by(10 * U); break;
    case A_UP: scroll_by(-10 * U); break;
    case A_PGDN: if (top >= sb.total - vh) go_page((long)page + 1, 0); else scroll_by(vh - 8 * U); break;
    case A_PGUP: if (top <= 0) go_page((long)page - 1, 1); else scroll_by(-(vh - 8 * U)); break;
    case A_FIRST: go_page(0, 0); break;
    case A_LAST: go_page((long)P.npages - 1, 0); break;
    case A_ZIN: set_fit(FIT_ZOOM, zoom * 5 / 4 + 1); break;
    case A_ZOUT: set_fit(FIT_ZOOM, zoom * 4 / 5); break;
    case A_WIDTH: set_fit(FIT_WIDTH, 0); break;
    case A_FULL: set_fit(FIT_PAGE, 0); break;
    case A_SIDE: sidebar = !sidebar; layout(); zx_dirty = ZX_ALL; break;
    case A_FIND: if (findf.w) { find_focus = 1; zx_dirty |= D_HEAD; } break;
    case A_FNEXT: find_next(1); break;
    case A_FPREV: find_next(-1); break;
    case A_GOTO: page_focus = 1; zx_field_set(&pagef, ""); zx_dirty |= D_HEAD; break;
    case A_HELP:
        zx_bar_set(&bar, ZXI_INFO, "Space next screen, arrows move, +/- zoom, w width, p page, Ctrl+F find, F3 next, Ctrl+G go to a page");
        bar.until = sys_ticks() + 1200;
        layout();
        zx_dirty = ZX_ALL;
        break;
    case A_QUIT: zx_quit = 1; break;
    case A_CANCEL:
        if (bar.kind) { bar.kind = 0; layout(); zx_dirty = ZX_ALL; }
        else if (nmatch) { nmatch = 0; zx_field_set(&findf, ""); zx_dirty = ZX_ALL; }
        break;
    }
}
static void key(const struct dpyev *e, int code)
{
    (void)e;
    if (page_focus) {
        if (code == 13 || code == 27) {
            page_focus = 0;
            if (code == 13) { long n = atoi(pagef.e.b); if (n >= 1) go_page(n - 1, 0); }
            zx_dirty |= D_HEAD;
            return;
        }
        if (code >= '0' && code <= '9') zx_field_key(&pagef, code);
        else if (code == 8 || code == 127) zx_field_key(&pagef, code);
        zx_dirty |= D_HEAD;
        return;
    }
    if (find_focus) {
        if (code == 13) { find_next(1); return; }
        if (code == 27 || code == KM_DOWN) { find_focus = 0; zx_dirty |= D_HEAD; return; }
        int r = zx_field_key(&findf, code);
        if (r == ZLED_MORE) {           /* (the page drawn again only when its marks change: a page takes seconds) */
            int was = nmatch;
            find_here();
            if (nmatch) show_match();
            zx_dirty |= D_HEAD | D_STATUS | (nmatch || was ? D_PAGE : 0);
        }
        if (r != ZLED_OTHER) return;
    }
    int a = zx_action(&K, code);
    if (a) act(a);
}
static int hit(int x, int y)
{
    int ch = zt_th.control;
    if (y < (hh - ch) / 2 || y >= (hh + ch) / 2) return -1;
    for (int i = 0; i < 7; i++) if (bw[i] && x >= bx[i] && x < bx[i] + bw[i]) return i;
    if (x >= pagef.x && x < pagef.x + pagef.w) return 10;
    if (findf.w && x >= findf.x && x < findf.x + findf.w) return 11;
    return -1;
}
static int downh = -1;
static void button(const struct dpyev *e)
{
    if ((e->code & 0x7F) != 1) return;
    int x = e->x, y = e->y, h = hit(x, y);
    if (e->code & 0x80) {
        if (sb.drag) { sb.drag = 0; zx_dirty |= D_PAGE; }
        int was = downh;
        downh = -1;
        if (h != was || h < 0) return;
        static const u8 map[7] = { A_PREV, A_NEXT, A_ZOUT, A_ZIN, A_WIDTH, A_FULL, A_SIDE };
        if (h < 7) act(map[h]);
        return;
    }
    downh = h;
    page_focus = h == 10;
    find_focus = h == 11;
    if (h == 10) zx_field_set(&pagef, "");
    if (h == 11) zx_field_click(&findf, x);
    zx_dirty |= D_HEAD;
    if (h >= 0) return;
    if (zx_scroll_press(&sb, x, y)) { top = sb.pos; zx_dirty |= D_PAGE; return; }
    if (sidew && x < sidew && y >= vy && y < vy + vh && have) {
        u32 pg = (u32)((y - vy + side_top) / th_h());
        if (pg < P.npages) go_page((long)pg, 0);
    }
}
static void motion(const struct dpyev *e)
{
    if (sb.drag) { if (zx_scroll_motion(&sb, e->y)) { top = sb.pos; zx_dirty |= D_PAGE; } return; }
    int h = hit(e->x, e->y);
    if (h != hot) { hot = h; zx_dirty |= D_HEAD; }
}
static void drop(const char *paths)
{
    const char *nl = strchr(paths, '\n');
    if (!nl || paths[0] != '/') return;
    char p[ZPATH_MAX];
    snprintf(p, sizeof p, "%.*s", (int)(nl - paths), paths);
    open_doc(p);
    layout();
    zx_dirty = ZX_ALL;
}
static void menu(int m, int item)
{
    static const u8 map[3][6] = { { A_OPEN, A_GOTO, A_FIND, A_FNEXT, A_QUIT }, { A_ZIN, A_ZOUT, A_WIDTH, A_FULL, A_SIDE },
                                  { A_FIRST, A_PREV, A_NEXT, A_LAST } };
    if (m >= 0 && m < 3 && item >= 0 && item < 6 && map[m][item]) act(map[m][item]);
}
static int lastbar, idle_n;
static void idle(void)
{
    if (zx_bar_tick(&bar) || (bar.kind != 0) != lastbar) { lastbar = bar.kind != 0; layout(); zx_dirty = ZX_ALL; }
    if (zx_dirty) return;
    if (++idle_n < 3) return;           /* (the user first: the sidebar and the next page after a pause) */
    if (make_thumb()) { zx_dirty |= D_SIDE; return; }
    int w, h;
    if (have && page + 1 < P.npages) list_of(page + 1, scale, &w, &h, 0);   /* the next page read ahead */
}
static void setting(const char *k, const char *v)
{
    if (!strcmp(k, "fit")) fit = !strcmp(v, "page") ? FIT_PAGE : !strcmp(v, "zoom") ? FIT_ZOOM : FIT_WIDTH;
    if (!strcmp(k, "zoom")) { zoom = atoi(v); if (zoom < 25 || zoom > 800) zoom = 100; }
    if (!strcmp(k, "sidebar")) sidebar = atoi(v) != 0;
}
static struct zx_app app = { ME, "PDF", 0, 0, 0, 0, layout, draw, key, button, motion, menu, drop, idle, setting };

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", defaults); return 0; }
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0, startpage = 1;
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) zx_verbose++;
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
    zx_field_init(&pagef, "", "page");
    zx_field_init(&findf, "", "Find");
    app.w = 150 * 4;
    app.h = 130 * 4;
    app.minw = 80 * 4;
    app.minh = 50 * 4;
    if (zx_open(&app, ax, ay, ww, wh) < 0) return 1;
    if (a < argc) {
        char p[ZPATH_MAX];
        if (argv[a][0] != '/' && sys_getcwd(p, sizeof p) >= 0) { u32 l = strlen(p); snprintf(p + l, sizeof p - l, "/%s", argv[a]); }
        else snprintf(p, sizeof p, "%s", argv[a]);
        open_doc(p);
        if (have && startpage > 1) page = (u32)(startpage - 1 < (int)P.npages ? startpage - 1 : (int)P.npages - 1);
    }
    zx_keys(&K, defaults, sizeof defaults - 1);
    static const char m[] = "Document\tOpen...\tGo to page\tFind\tFind next\tQuit\n"
                            "View\tZoom in\tZoom out\tFit width\tFit page\tPages sidebar\n"
                            "Go\tFirst page\tPrevious page\tNext page\tLast page\n";
    dpy_menu(zx_win, m, (int)sizeof m - 1);
    layout();
    zx_dirty = ZX_ALL;
    zx_step(0, 0, 0);
    zx_say_verbose("shown in %u ms", (sys_hrtime() - t0) / 709u);
    zx_run(0, 0, 20);
    zx_setting_set("fit", fit == FIT_PAGE ? "page" : fit == FIT_ZOOM ? "zoom" : "width");
    char z[12];
    snprintf(z, sizeof z, "%d", zoom);
    zx_setting_set("zoom", z);
    zx_setting_set("sidebar", sidebar ? "1" : "0");
    if (have) { drop_cache(); pdf_close(&P); }
    zx_end();
    return 0;
}
