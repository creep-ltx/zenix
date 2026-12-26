/* SPDX-License-Identifier: GPL-2.0-only */
/* A sheet laid out on pages (print.h), drawn by pdfw.c. */
#include "print.h"
#include "pdfw.h"
#include "iff.h"

#ifndef FONTS
#define FONTS "/usr/share/fonts/truetype/"
#endif
#define SIZE 10000                      /* the text's size at 100%, 1/1000 point */
#define PAD 2500
#define ROWH 14500

static struct pdfw *P;
static int fnt[2];                      /* the fonts' numbers: plain, bold */
static int size;                        /* the text's size now */
static struct { int fd; unsigned n; int err; u8 b[4096]; } *O;
static int flush(void)
{
    for (unsigned k = 0; k < O->n && !O->err; ) {
        int r = sys_write(O->fd, O->b + k, O->n - k);
        if (r <= 0) O->err = r ? r : -ENOSPC;
        else k += (unsigned)r;
    }
    O->n = 0;
    return O->err;
}
static int out(void *ctx, const void *p, unsigned n)
{
    const u8 *q = p;
    (void)ctx;
    while (n) {
        unsigned k = sizeof O->b - O->n;
        if (k > n) k = n;
        memcpy(O->b + O->n, q, k);
        O->n += k;
        q += k;
        n -= k;
        if (O->n == sizeof O->b && flush()) return O->err;
    }
    return 0;
}
static int textw(void *ctx, int flags, const char *s, int n) { (void)ctx; return pw_textw(P, fnt[flags & ST_BOLD], size, s, n); }
static int empty(const struct cell *k) { return !k || (k->v.t == VT_EMPTY && !k->f); }
static int cw(const struct sheet *s, int c, int dig, int sc)
{
    int u = c < s->ncolw && s->colw[c] ? s->colw[c] : BK_COLW;
    return (int)((long long)(u * dig / 8 + 2 * PAD) * sc / 1000);
}
/* the text of a cell at x (its own left edge), as far as `right`; clipped when it is longer */
static void put(struct book *b, const struct cell *k, const struct style *s, int x, int y, int w, int right, int rh)
{
    static char t[512];
    unsigned col = 0;
    int pad = (int)((long)PAD * size / SIZE), room = w - 2 * pad, n;
    const char *p = t;
    if (k->v.t == VT_STR && s->fmt < FMT_N) {
        p = k->v.s;
        for (n = 0; n < k->v.len && n < 1000 && p[n] != '\n'; n++) ;
    } else n = bk_fit(b, k, textw, 0, room, t, sizeof t, &col);
    int al = s->align ? s->align : k->v.t == VT_NUM ? 3 : k->v.t == VT_BOOL || k->v.t == VT_ERR ? 2 : 1, tw = textw(0, s->flags, p, n), tx = x + pad;
    if (al == 3 && tw <= room) tx = x + w - pad - tw;
    if (al == 2 && tw <= room) tx = x + (w - tw) / 2;
    int end = al == 1 && k->v.t == VT_STR ? right : x + w, cut = tx + tw > end, base = y + rh - rh * 32 / 100;
    unsigned rgb = s->fg ? s->fg & 0xFFFFFF : col & 0xFFFFFF;
    if (cut) pw_clip(P, x, y, end - x, rh);
    pw_text(P, fnt[s->flags & ST_BOLD], s->flags & ST_ITALIC ? -size : size, tx, base, rgb, p, n);
    if (s->flags & ST_UNDER) pw_fill(P, tx, base + size / 8, tw, size / 16, rgb);
    if (cut) pw_unclip(P);
}
/* ---- charts: drawn as on the screen, by the same part ---- */
static void c_fill(struct chdraw *d, int x, int y, int w, int h, unsigned c) { (void)d; pw_fill(P, x, y, w, h, c & 0xFFFFFF); }
static void c_poly(struct chdraw *d, const int *xy, int n, unsigned c) { (void)d; pw_poly(P, xy, n, c & 0xFFFFFF); }
static int c_textw(struct chdraw *d, int bold, const char *s, int n) { return pw_textw(P, fnt[bold], d->th * 4 / 5, s, n); }
static void c_text(struct chdraw *d, int bold, int x, int y, unsigned c, const char *s, int n) { pw_text(P, fnt[bold], d->th * 4 / 5, x, y + d->th * 4 / 5, c & 0xFFFFFF, s, n); }
static void chart_on(struct book *b, struct pdfjob *j, const struct chart *c, int x, int y, int w, int h, int sc)
{
    struct chdraw d = { c_fill, c_poly, c_text, c_textw, 11000 * sc / 1000, 600 * sc / 1000, 0, 0, 0xFFFFFF, 0xC0C4CC, { { 0, 0, 0 } }, 0, 1 };
    for (int i = 0; i < CH_PENS; i++) d.look[i] = (struct chlook){ ch_hue[i & 7], 0xFFFFFF, (u8)(i >> 3) };
    j->chart(b, j->sh, c, &d, x, y, w, h);
}
/* the rows of a page that begins with row r (up to end): the heading rows before it (*h0 .. *h1), how many lines they are -> the next page's first row */
static int page_rows(const struct sheet *s, int r, int end, int per, int *h0, int *h1, int *heads)
{
    const struct pageset *p = s->pr;
    int n = 0;
    *h0 = 0;
    *h1 = -1;
    if (p && p->h1 >= 0 && p->h0 < r) {
        *h0 = p->h0;
        *h1 = p->h1 < r ? p->h1 : r - 1;
        while (*h1 - *h0 + 1 - bk_nhid(s, *h0, *h1) > per / 2) --*h1;    /* (half a page of them at most) */
        if (*h1 >= *h0) n = *h1 - *h0 + 1 - bk_nhid(s, *h0, *h1);
    }
    *heads = n;
    for (; n < per && r < end; r++) n += !bk_ishid(s, r);
    while (r < end && bk_ishid(s, r)) r++;
    return r;
}
static int make(struct book *b, struct pdfjob *j)
{
    static u8 *ttf[2];
    const struct sheet *s = b->sh[j->sh];
    int rows, cols, bold = 0, r = 0, m = j->margin, r0 = 0, cb = 0, fit = j->fit, W = PW_A4_W, H = PW_A4_H;
    const struct pageset *ps = s->pr;
    unsigned n;
    bk_extent(b, j->sh, &rows, &cols);
    if (j->chart) bk_charts_extent(s, &rows, &cols);
    if (ps) {
        m = ps->mm * 720000 / 254;
        fit = !(ps->flags & PS_FULL);
        if (ps->flags & PS_LETTER) { W = PW_LETTER_W; H = PW_LETTER_H; }
        if (ps->r1 >= 0) {              /* (as far as there is something) */
            r0 = ps->r0;
            cb = ps->c0;
            if (rows > ps->r1 + 1) rows = ps->r1 + 1;
            if (cols > ps->c1 + 1) cols = ps->c1 + 1;
        }
    }
    if (j->landscape || (ps && ps->flags & PS_SIDE)) { int t = W; W = H; H = t; }
    while (r0 < rows && bk_ishid(s, r0)) r0++;
    for (int i = 0; i < b->nstyle; i++) bold |= b->style[i].flags & ST_BOLD;
    for (int i = 0; i <= bold; i++) {
        ttf[i] = (u8 *)zslurp(i ? FONTS "go-medium.ttf" : FONTS "go.ttf", TTF_MAXFILE, &n);
        fnt[i] = ttf[i] ? pw_font(P, ttf[i], n, i ? "Go Medium" : "Go") : i ? fnt[0] : -ENOENT;
        if (fnt[i] < 0) { r = fnt[i]; break; }
        if (!i) fnt[1] = fnt[0];
    }
    if (!r) {
        int dig = pw_textw(P, fnt[0], SIZE, "0", 1), avail = W - 2 * m, sc = 1000;
        long long all = 0;
        for (int c = cb; c < cols; c++) all += cw(s, c, dig, 1000);
        if (fit && all > avail) { sc = (int)((long long)avail * 1000 / all); if (sc < 450) sc = 450; }
        size = SIZE * sc / 1000;
        int rh = ROWH * sc / 1000, top = m + 20000, per = (H - m - 18000 - top) / rh, wide = 0;
        if (per < 1) per = 1;
        for (int c = cb; c < cols; wide++)      /* the pages beside each other */
            for (int x = 0, w; c < cols && ((x += w = cw(s, c, dig, sc)) <= avail || x == w); c++) ;
        if (!wide) wide = 1;
        int down = 0, page = 0, h0, h1, heads;
        for (int k = r0; k < rows || !down; down++) k = page_rows(s, k, rows, per, &h0, &h1, &heads);
        j->pages = wide * down;
        for (int c0 = cb, c1; page < j->pages; c0 = c1) {
            int x = 0, r = r0;
            for (c1 = c0; c1 < cols; c1++) { int w = cw(s, c1, dig, sc); if (x + w > avail && c1 > c0) break; x += w; }
            int edge = m + x;
            for (int d = 0; d < down; d++) {
                char t[40];
                int first = r, next = page_rows(s, r, rows, per, &h0, &h1, &heads), used = 0;
                if (j->page) j->page(page + 1, j->pages);
                pw_page(P, W, H);
                page++;
                size = 9000;
                pw_text(P, fnt[0], size, m, m + 8000, 0x505050, j->title, (int)strlen(j->title));
                int k = snprintf(t, sizeof t, "%d / %d", page, j->pages);
                pw_text(P, fnt[0], size, W - m - textw(0, 0, t, k), H - m, 0x505050, t, k);
                size = SIZE * sc / 1000;
                if (heads) r = h0;
                for (; r < next; r++) {
                    if (r == h1 + 1 && r < first) r = first;
                    if (bk_ishid(s, r)) continue;       /* (what is not shown is not printed) */
                    int y = top + used++ * rh;
                    x = m;
                    for (int c = c0; c < c1; c++) {     /* the grounds and lines first: texts go over them */
                        const struct cell *q = bk_cell(b, j->sh, r, c);
                        int w = cw(s, c, dig, sc);
                        if ((q && q->style) || s->rules) {
                            struct style as;
                            const struct style *st = bk_look(b, j->sh, r, c, q, &as);
                            if (st->bg) pw_fill(P, x, y, w, rh, st->bg & 0xFFFFFF);
                            if (st->flags & ST_LINE_T) pw_fill(P, x, y, w, 600, 0);
                            if (st->flags & ST_LINE_B) pw_fill(P, x, y + rh - 600, w, 600, 0);
                            if (st->flags & ST_LINE_L) pw_fill(P, x, y, 600, rh, 0);
                            if (st->flags & ST_LINE_R) pw_fill(P, x + w - 600, y, 600, rh, 0);
                        }
                        x += w;
                    }
                    x = m;
                    for (int c = c0; c < c1; c++) {
                        const struct cell *q = bk_cell(b, j->sh, r, c);
                        int w = cw(s, c, dig, sc);
                        if (!empty(q)) {
                            int right = x + w;
                            for (int e = c + 1; e < (ps && ps->r1 >= 0 ? cols : c1 + 20) && right < W - m && empty(bk_cell(b, j->sh, r, e)); e++) right += cw(s, e, dig, sc);
                            struct style as;
                            put(b, q, bk_look(b, j->sh, r, c, q, &as), x, y, w, right > W - m ? W - m : right, rh);
                        }
                        x += w;
                    }
                }
                int body = top + heads * rh, past = ps && ps->r1 >= 0 ? top + used * rh : top + per * rh, over = ps && ps->r1 >= 0 && edge < W - m ? edge : W - m;
                for (int i = 0; j->chart && i < s->nch; i++) {  /* over the cells; one over the page's edge goes on on the next */
                    struct area a;
                    if (!s->ch[i] || !ch_place(s->ch[i], &a)) continue;
                    int x0 = m, w = 0, gone = first - bk_nhid(s, 0, first - 1), y0 = body + (a.r0 - bk_nhid(s, 0, a.r0 - 1) - gone) * rh, y1 = body + (a.r1 + 1 - bk_nhid(s, 0, a.r1) - gone) * rh;
                    for (int c = a.c0; c < c0; c++) x0 -= cw(s, c, dig, sc);
                    for (int c = c0; c < a.c0; c++) x0 += cw(s, c, dig, sc);
                    for (int c = a.c0; c <= a.c1; c++) w += cw(s, c, dig, sc);
                    if (x0 >= over || x0 + w <= m || y0 >= past || y1 <= body) continue;
                    pw_clip(P, m, body, over - m, past - body);
                    chart_on(b, j, s->ch[i], x0, y0, w - 600, y1 - y0 - 600, sc);
                    pw_unclip(P);
                }
            }
            if (c1 == c0) break;
        }
    }
    int e = pw_end(P);
    free(ttf[0]);
    free(ttf[1]);
    ttf[0] = ttf[1] = 0;
    return r ? r : e;
}
static int pdf(struct book *b, struct pdfjob *j)
{
    char real[ZPATH_MAX], t[ZPATH_MAX];
    int r;
    if (!(O = calloc(1, sizeof *O))) return -ENOMEM;
    O->fd = iff_open(j->path, real, t);
    if (O->fd < 0) { r = O->fd; free(O); return r; }
    P = pw_new(out, 0, j->title);
    r = P ? make(b, j) : -ENOMEM;
    if (!r) r = flush();
    int c = sys_close(O->fd);
    if (!r && c < 0) r = c;
    if (!r) r = sys_rename(t, real);
    if (r < 0) sys_unlink(t);
    free(O);
    return r < 0 ? r : 0;
}
pdf_fn office_pdf_start(void);
pdf_fn office_pdf_start(void) { return pdf; }
