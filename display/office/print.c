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
#define LINEH 12000                     /* each line after a row's first */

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
    int u = bk_wide(s, c);
    if (!u) return 0;                   /* (not shown: no room, nothing printed) */
    return (int)((long long)(u * dig / 8 + 2 * PAD) * sc / 1000);
}
/* ---- rows of several lines: RL[r] of them (0: every row has one) ---- */
static u8 *RL;
static int nRL, rowh, lineh;            /* a row's height now, and each further line's */
static int high(const struct sheet *s, int a, int b)    /* the rows shown from a up to b (without it) */
{
    int n = b > a ? (b - a - bk_nhid(s, a, b - 1)) * rowh : 0;
    for (int r = a; RL && r < b && r < nRL; r++) if (RL[r] > 1 && !bk_ishid(s, r)) n += (RL[r] - 1) * lineh;
    return n;
}
static int lines(struct book *b, int sh, int rows, int cols, int dig, int sc)   /* found once: each width is known */
{
    const struct sheet *s = b->sh[sh];
    int any = 0, pad = (int)((long)PAD * size / SIZE), show;
    nRL = rows;
    for (int i = 0; i < b->nstyle; i++) any |= b->style[i].flags & ST_WRAP;
    for (int r = 0; r < rows && r < s->nrowh && !any; r++) any = bk_hand(s, r);
    if (!any) return 0;
    if (!(RL = calloc(1, (size_t)rows + 1))) return -ENOMEM;
    for (int r = 0; r < rows; r++) {
        int n = bk_hand(s, r);
        for (int c = 0; c < cols && !bk_hand(s, r) && n < RH_MAX; c++) {
            const struct cell *k = bk_cell(b, sh, r, c);
            int m = 0;
            if (!k || k->v.t != VT_STR || !(b->style[k->style].flags & ST_WRAP)) continue;
            const int *a = bk_merged(s, r, c);
            if (a && (a[0] != a[2] || a[1] != c)) continue;
            int w = cw(s, c, dig, sc);
            for (int i = c + 1; a && i <= a[3]; i++) w += cw(s, i, dig, sc);
            if (w <= 2 * pad) continue;         /* (its column is not shown) */
            for (int i = 0; i < k->v.len && m < RH_MAX; m++) i += bk_wrap(textw, 0, b->style[k->style].flags, k->v.s + i, k->v.len - i, w - 2 * pad, &show);
            if (m > n) n = m;
        }
        RL[r] = (u8)n;
    }
    return 0;
}
/* one line of a text, its underline */
static void line_at(const struct style *s, int x, int base, int tw, unsigned rgb, const char *p, int n)
{
    pw_text(P, fnt[s->flags & ST_BOLD], s->flags & ST_ITALIC ? -size : size, x, base, rgb, p, n);
    if (s->flags & ST_UNDER) pw_fill(P, x, base + size / 8, tw, size / 16, rgb);
}
/* the text of a cell at x (its own left edge), as far as `right`; clipped when it is longer */
static void put(struct book *b, const struct cell *k, const struct style *s, int x, int y, int w, int right, int rh)
{
    static char t[512];
    unsigned col = 0;
    int pad = (int)((long)PAD * size / SIZE), room = w - 2 * pad, n;
    const char *p = t;
    int base = y + rh - rowh * 32 / 100;        /* (texts stand at the row's foot) */
    if (k->v.t == VT_STR && s->flags & ST_WRAP) {
        int m = 0, most = (rh - rowh) / lineh + 1, show;
        p = k->v.s;
        for (int i = 0; i < k->v.len && m < most; m++) i += bk_wrap(textw, 0, s->flags, p + i, k->v.len - i, room, &show);
        base -= (m - 1) * lineh;
        for (int i = 0; m > 0; m--, base += lineh) {
            int took = bk_wrap(textw, 0, s->flags, p + i, k->v.len - i, room, &show), v = textw(0, s->flags, p + i, show);
            if (show) line_at(s, x + pad + (v < room ? s->align == 3 ? room - v : s->align == 2 ? (room - v) / 2 : 0 : 0), base, v, s->fg & 0xFFFFFF, p + i, show);
            i += took;
        }
        return;
    }
    if (k->v.t == VT_STR && s->fmt < FMT_N) {
        p = k->v.s;
        for (n = 0; n < k->v.len && n < 1000 && p[n] != '\n'; n++) ;
    } else n = bk_fit(b, k, textw, 0, room, t, sizeof t, &col);
    int al = s->align ? s->align : k->v.t == VT_NUM ? 3 : k->v.t == VT_BOOL || k->v.t == VT_ERR ? 2 : 1, tw = textw(0, s->flags, p, n), tx = x + pad;
    if (al == 3 && tw <= room) tx = x + w - pad - tw;
    if (al == 2 && tw <= room) tx = x + (w - tw) / 2;
    int end = al == 1 && k->v.t == VT_STR ? right : x + w, cut = tx + tw > end;
    unsigned rgb = s->fg ? s->fg & 0xFFFFFF : col & 0xFFFFFF;
    if (cut) pw_clip(P, x, y, end - x, rh);
    line_at(s, tx, base, tw, rgb, p, n);
    if (cut) pw_unclip(P);
}
/* the ground and the lines of a cell; far: what the lines at its lower and right edge are taken from */
static void ground(const struct style *st, int far, int x, int y, int w, int h)
{
    if (st->bg) pw_fill(P, x, y, w, h, st->bg & 0xFFFFFF);
    if (st->flags & ST_LINE_T) pw_fill(P, x, y, w, 600, 0);
    if (far & ST_LINE_B) pw_fill(P, x, y + h - 600, w, 600, 0);
    if (st->flags & ST_LINE_L) pw_fill(P, x, y, 600, h, 0);
    if (far & ST_LINE_R) pw_fill(P, x + w - 600, y, 600, h, 0);
}
/* the cells that are one, in the rows r0 .. r1 and columns c0 .. c1 of a page whose corner is x0, y0: a page's edge cuts one, the next has the rest */
static void merged(struct book *b, int sh, int r0, int r1, int c0, int c1, int x0, int y0, int dig, int sc)
{
    const struct sheet *s = b->sh[sh];
    int wide = 0;
    for (int c = c0; c <= c1; c++) wide += cw(s, c, dig, sc);
    for (int i = 0; i < s->nmg; i++) {
        const int *m = s->mg[i];
        if (m[0] > r1 || m[2] < r0 || m[1] > c1 || m[3] < c0) continue;
        int x = x0, w = 0, y = y0 + (m[0] < r0 ? -high(s, m[0], r0) : high(s, r0, m[0])), h = high(s, m[0], m[2] + 1);
        for (int c = m[1]; c < c0; c++) x -= cw(s, c, dig, sc);
        for (int c = c0; c < m[1]; c++) x += cw(s, c, dig, sc);
        for (int c = m[1]; c <= m[3]; c++) w += cw(s, c, dig, sc);
        if (!h || !w) continue;
        const struct cell *k = bk_cell(b, sh, m[0], m[1]), *lo = bk_cell(b, sh, m[2], m[1]), *ri = bk_cell(b, sh, m[0], m[3]);
        struct style as;
        const struct style *st = bk_look(b, sh, m[0], m[1], k, &as);
        int cut = m[0] < r0 || m[2] > r1 || m[1] < c0 || m[3] > c1;
        if (cut) pw_clip(P, x0, y0, wide, high(s, r0, r1 + 1));
        ground(st, (b->style[lo ? lo->style : 0].flags & ST_LINE_B) | (b->style[ri ? ri->style : 0].flags & ST_LINE_R), x, y, w, h);
        if (!empty(k)) put(b, k, st, x, y, w, x + w, h);
        if (cut) pw_unclip(P);
    }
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
/* the rows of a page that begins with row r (up to end): the heading rows before it (*h0 .. *h1), how high they are -> the next page's first row */
static int page_rows(const struct sheet *s, int r, int end, int room, int *h0, int *h1, int *heads)
{
    const struct pageset *p = s->pr;
    int n = 0;
    *h0 = 0;
    *h1 = -1;
    if (p && p->h1 >= 0 && p->h0 < r) {
        *h0 = p->h0;
        *h1 = p->h1 < r ? p->h1 : r - 1;
        while ((n = high(s, *h0, *h1 + 1)) > room / 2) --*h1;    /* (half a page of them at most) */
    }
    *heads = n;
    for (int got = 0, h; r < end; r++, n += h) {        /* (one row at least, however high) */
        h = high(s, r, r + 1);
        if (h && got++ && n + h > room) break;
    }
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
    bk_merge_extent(s, &rows, &cols);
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
        int top = m + 20000, room = H - m - 18000 - top, wide = 0;
        rowh = ROWH * sc / 1000;
        lineh = LINEH * sc / 1000;
        r = lines(b, j->sh, rows, cols, dig, sc);
        for (int c = cb; c < cols; wide++)      /* the pages beside each other */
            for (int x = 0, w; c < cols && ((x += w = cw(s, c, dig, sc)) <= avail || x == w); c++) ;
        if (!wide) wide = 1;
        int down = 0, page = 0, h0, h1, heads;
        for (int k = r0; k < rows || !down; down++) k = page_rows(s, k, rows, room, &h0, &h1, &heads);
        j->pages = wide * down;
        for (int c0 = cb, c1; page < j->pages; c0 = c1) {
            int x = 0, r = r0;
            for (c1 = c0; c1 < cols; c1++) { int w = cw(s, c1, dig, sc); if (x + w > avail && c1 > c0) break; x += w; }
            int edge = m + x;
            for (int d = 0; d < down; d++) {
                char t[40];
                int first = r, next = page_rows(s, r, rows, room, &h0, &h1, &heads), used = 0;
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
                    int y = top + used, rh = high(s, r, r + 1);
                    used += rh;
                    x = m;
                    for (int c = c0; c < c1; c++) {     /* the grounds and lines first: texts go over them */
                        const struct cell *q = bk_cell(b, j->sh, r, c);
                        int w = cw(s, c, dig, sc);
                        if (w && ((q && q->style) || s->rules) && !(s->nmg && bk_merged(s, r, c))) {
                            struct style as;
                            const struct style *st = bk_look(b, j->sh, r, c, q, &as);
                            ground(st, st->flags, x, y, w, rh);
                        }
                        x += w;
                    }
                    x = m;
                    for (int c = c0; c < c1; c++) {
                        const struct cell *q = bk_cell(b, j->sh, r, c);
                        int w = cw(s, c, dig, sc);
                        if (!empty(q) && !(s->nmg && bk_merged(s, r, c))) {
                            int right = x + w;
                            if (!w) continue;
                            for (int e = c + 1; e < (ps && ps->r1 >= 0 ? cols : c1 + 20) && right < W - m && empty(bk_cell(b, j->sh, r, e)) && !(s->nmg && bk_merged(s, r, e)); e++) right += cw(s, e, dig, sc);
                            struct style as;
                            put(b, q, bk_look(b, j->sh, r, c, q, &as), x, y, w, right > W - m ? W - m : right, rh);
                        }
                        x += w;
                    }
                }
                if (heads && c1 > c0) merged(b, j->sh, h0, h1, c0, c1 - 1, m, top, dig, sc);
                if (c1 > c0) merged(b, j->sh, first, next - 1, c0, c1 - 1, m, top + heads, dig, sc);
                int body = top + heads, past = ps && ps->r1 >= 0 ? top + used : top + room, over = ps && ps->r1 >= 0 && edge < W - m ? edge : W - m;
                for (int i = 0; j->chart && i < s->nch; i++) {  /* over the cells; one over the page's edge goes on on the next */
                    struct area a;
                    if (!s->ch[i] || !ch_place(s->ch[i], &a)) continue;
                    int x0 = m, w = 0, y0 = body + (a.r0 < first ? -high(s, a.r0, first) : high(s, first, a.r0)), y1 = y0 + high(s, a.r0, a.r1 + 1);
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
    free(RL);
    RL = 0;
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
