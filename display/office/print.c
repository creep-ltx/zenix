/* SPDX-License-Identifier: GPL-2.0-only */
/* A sheet laid out on pages (print.h), drawn by pdfw.c. */
#include "print.h"
#include "pdfw.h"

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
static void put(struct book *b, const struct cell *k, int x, int y, int w, int right, int rh)
{
    static char t[512];
    const struct style *s = &b->style[k->style];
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
static int make(struct book *b, struct pdfjob *j)
{
    static u8 *ttf[2];
    const struct sheet *s = b->sh[j->sh];
    int rows, cols, bold = 0, r = 0, W = j->landscape ? PW_A4_H : PW_A4_W, H = j->landscape ? PW_A4_W : PW_A4_H, m = j->margin;
    unsigned n;
    bk_extent(b, j->sh, &rows, &cols);
    if (j->chart) bk_charts_extent(s, &rows, &cols);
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
        for (int c = 0; c < cols; c++) all += cw(s, c, dig, 1000);
        if (j->fit && all > avail) { sc = (int)((long long)avail * 1000 / all); if (sc < 450) sc = 450; }
        size = SIZE * sc / 1000;
        int rh = ROWH * sc / 1000, top = m + 20000, per = (H - m - 18000 - top) / rh, wide = 0;
        if (per < 1) per = 1;
        for (int c = 0; c < cols; wide++)       /* the pages beside each other */
            for (int x = 0, w; c < cols && ((x += w = cw(s, c, dig, sc)) <= avail || x == w); c++) ;
        if (!wide) wide = 1;
        int nrow = rows - bk_nhid(s, 0, rows - 1), down = nrow > 0 ? (nrow + per - 1) / per : 1, page = 0;
        j->pages = wide * down;
        for (int c0 = 0, c1; page < j->pages; c0 = c1) {
            int x = 0, r = 0;
            for (c1 = c0; c1 < cols; c1++) { int w = cw(s, c1, dig, sc); if (x + w > avail && c1 > c0) break; x += w; }
            for (int d = 0; d < down; d++) {
                char t[40];
                if (j->page) j->page(page + 1, j->pages);
                pw_page(P, W, H);
                page++;
                size = 9000;
                pw_text(P, fnt[0], size, m, m + 8000, 0x505050, j->title, (int)strlen(j->title));
                int k = snprintf(t, sizeof t, "%d / %d", page, j->pages);
                pw_text(P, fnt[0], size, W - m - textw(0, 0, t, k), H - m, 0x505050, t, k);
                size = SIZE * sc / 1000;
                for (int line = 0; line < per && r < rows; r++) {
                    if (bk_ishid(s, r)) continue;       /* (what is not shown is not printed) */
                    int y = top + line++ * rh;
                    x = m;
                    for (int c = c0; c < c1; c++) {     /* the grounds and lines first: texts go over them */
                        const struct cell *q = bk_cell(b, j->sh, r, c);
                        int w = cw(s, c, dig, sc);
                        if (q && q->style) {
                            const struct style *st = &b->style[q->style];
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
                            for (int e = c + 1; e < c1 + 20 && right < W - m && empty(bk_cell(b, j->sh, r, e)); e++) right += cw(s, e, dig, sc);
                            put(b, q, x, y, w, right > W - m ? W - m : right, rh);
                        }
                        x += w;
                    }
                }
                for (int i = 0; j->chart && i < s->nch; i++) {  /* over the cells; one over the page's edge goes on on the next */
                    struct area a;
                    if (!s->ch[i] || !ch_place(s->ch[i], &a)) continue;
                    int x0 = m, w = 0, y0 = top + (a.r0 - bk_nhid(s, 0, a.r0 - 1) - d * per) * rh, y1 = top + (a.r1 + 1 - bk_nhid(s, 0, a.r1) - d * per) * rh;
                    for (int c = a.c0; c < c0; c++) x0 -= cw(s, c, dig, sc);
                    for (int c = c0; c < a.c0; c++) x0 += cw(s, c, dig, sc);
                    for (int c = a.c0; c <= a.c1; c++) w += cw(s, c, dig, sc);
                    if (x0 >= W - m || x0 + w <= m || y0 >= top + per * rh || y1 <= top) continue;
                    pw_clip(P, m, top, W - 2 * m, per * rh);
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
    char t[260];
    int r;
    if (!(O = calloc(1, sizeof *O))) return -ENOMEM;
    if (snprintf(t, sizeof t, "%s.new", j->path) >= (int)sizeof t) { free(O); return -ENAMETOOLONG; }
    O->fd = sys_open(t, O_WRONLY | O_CREAT | O_TRUNC);
    if (O->fd < 0) { r = O->fd; free(O); return r; }
    P = pw_new(out, 0, j->title);
    r = P ? make(b, j) : -ENOMEM;
    if (!r) r = flush();
    int c = sys_close(O->fd);
    if (!r && c < 0) r = c;
    if (!r) r = sys_rename(t, j->path);
    if (r < 0) sys_unlink(t);
    free(O);
    return r < 0 ? r : 0;
}
pdf_fn office_pdf_start(void);
pdf_fn office_pdf_start(void) { return pdf; }
