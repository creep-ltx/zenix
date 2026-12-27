/* SPDX-License-Identifier: GPL-2.0-only */
/* Charts made of an area of cells, and moved about by the keys and the pointer (chart.h). */
#include "libz.h"
#include "../zt/ztsheet.h"
#include "chart.h"

static int ch_put_place(u8 *p, const struct area *a)    /* (an area even when it is one cell) */
{
    struct area t = *a;
    if (t.r1 <= t.r0) t.r1 = t.r0 + 1;
    if (t.c1 <= t.c0) t.c1 = t.c0 + 1;
    return ch_ref(p, t.sh, &t);
}
struct chart *ch_moved(const struct chart *c, const struct area *to)    /* the same chart at another place */
{
    struct chart *n = ch_new(c->kind, c->flags, ch_title(c), c->tlen, ch_code(c), c->len, c->nser);
    if (n) ch_put_place((u8 *)ch_code(n), to);
    return n;
}
/* ================================================================ a chart of an area of cells */
/* 0 empty, 1 a number, 2 a text or a day: what may name a series or its points */
static int sort_of(const struct book *b, int sh, int r, int c)
{
    const struct cell *k = bk_cell(b, sh, r, c);
    if (!k || k->v.t == VT_EMPTY) return 0;
    return k->v.t == VT_NUM && !nf_isdate(b->fmt[b->style[k->style].fmt]) ? 1 : 2;
}
/* points: the column (along: the row) of u that is the others' x, the first with numbers or days; -1 none, or no other */
static int x_of(const struct book *b, const struct area *u, int along, int head, int side)
{
    int i = along ? u->r0 : u->c0, last = along ? u->r1 : u->c1, q0 = along ? u->c0 + side : u->r0 + head, q1 = along ? u->c1 : u->r1, x = -1;
    for (; i <= last; i++)
        for (int q = q0; q <= q1; q++) {
            int r = along ? i : q, c = along ? q : i;
            const struct cell *k = bk_cell(b, u->sh, r, c);
            if (!k || k->v.t != VT_NUM) continue;
            if (x < 0) { x = i; break; }
            if (sort_of(b, u->sh, r, c) == 1) return x;
        }
    return -1;
}
/* the series of the area a: down its columns (dir 0), along its rows (1), or the way that makes them longer (-1). Its first
 * row and column name them when they hold no numbers, or when the corner between them is empty -> the series, 0 none;
 * *dir says the way */
struct chart *ch_make(const struct book *b, const struct area *a, const struct area *place, int kind, int flags, const char *title, int *dir)
{
    u8 *code = malloc(CH_CODE);
    struct area u = *a;
    int rows, cols, n = 0, k;
    if (!code) return 0;
    bk_extent(b, u.sh, &rows, &cols);
    if (u.r1 >= rows) u.r1 = rows - 1;
    if (u.c1 >= cols) u.c1 = cols - 1;
    int head = u.r1 > u.r0, side = u.c1 > u.c0, corner = !sort_of(b, u.sh, u.r0, u.c0);
    if (!(corner && head && side)) {
        for (int c = u.c0 + side; c <= u.c1 && head; c++) head = sort_of(b, u.sh, u.r0, c) != 1;
        for (int r = u.r0 + head, any = 0; side && r <= u.r1 + 1; r++) {
            if (r > u.r1) { side = any != 0; break; }
            k = sort_of(b, u.sh, r, u.c0);
            if (k == 1) side = 0;
            any |= k;
        }
    }
    int h = u.r1 - u.r0 + 1 - head, w = u.c1 - u.c0 + 1 - side, along = *dir < 0 ? w > h : *dir;
    *dir = along;
    int xy = kind == CH_POINTS, x = xy ? x_of(b, &u, along, head, side) : -1;
    k = ch_put_place(code, place);
    for (int i = 0; h > 0 && w > 0 && i < (along ? h : w) && n < CH_SERIES && k < CH_CODE - 40; i++) {
        int r = along ? u.r0 + head + i : u.r0 + head, c = along ? u.c0 + side : u.c0 + side + i, num = 0;
        for (int q = 0; q < (along ? w : h) && !num; q++) num = sort_of(b, u.sh, along ? r : r + q, along ? c + q : c) == 1;
        if (!num || x == (along ? r : c)) continue;     /* (a column of texts or days: no series) */
        struct area t = { u.sh, r, c, along ? r : u.r1, along ? u.c1 : c };
        if (along ? side : head) k += ch_ref(code + k, place->sh, &(struct area){ u.sh, along ? r : u.r0, along ? u.c0 : c, along ? r : u.r0, along ? u.c0 : c });
        else code[k++] = OP_MISS;
        if (xy) {
            if (x < 0) code[k++] = OP_MISS;
            else k += ch_ref(code + k, place->sh, along ? &(struct area){ u.sh, x, c, x, u.c1 } : &(struct area){ u.sh, r, x, u.r1, x });
        } else if (along ? head : side) k += ch_ref(code + k, place->sh, along ? &(struct area){ u.sh, u.r0, c, u.r0, u.c1 } : &(struct area){ u.sh, r, u.c0, u.r1, u.c0 });
        else code[k++] = OP_MISS;
        k += ch_ref(code + k, place->sh, &t);
        n++;
    }
    struct chart *o = n ? ch_new(kind, flags, title, (int)strlen(title), code, k, n) : 0;
    free(code);
    return o;
}

/* ================================================================ on the sheet */
static struct chhost *A;                /* whose question is open */
static void took(int how, struct chart *c)
{
    int i = A->sel, r[4];
    struct zt_sheet *g = A->grid->ext;
    struct area a;
    A->asked = 0;
    if (!how) return;
    A->step(how == 2 ? "Delete the chart" : i < 0 ? "Chart" : "Change the chart", i, c);
    if (i >= 0 || A->sel < 0) return;
    int left = g->left, to;             /* a new one in view */
    ch_place(A->b->sh[A->sh]->ch[A->sel], &a);
    for (; A->at(A->sel, 3, r) && r[2] > A->grid->x + A->grid->w - zt_th.scrollbar && g->left < a.c0; g->left++) ;
    to = g->left;
    g->left = left;
    zt_sheet_scroll(A->grid, g->top, to);
}
int chart_open(struct chhost *h)
{
    struct chartjob j = { h->b, h->sh, h->sel, h->chosen(), { h->sh, 0, 0, 0, 0 }, took };
    A = h;
    if (h->sel < 0) {                   /* a new one: beside the cells, as high as the window or 15 rows */
        const struct zt_sheet *g = h->grid->ext;
        int rows, cols, px = 0, high = zt_sheet_page(h->grid, 0) - 1;
        if (j.data.r0 == j.data.r1 && j.data.c0 == j.data.c1) bk_block(h->b, h->sh, g->cr, g->cc, &j.data);
        bk_extent(h->b, h->sh, &rows, &cols);
        if (j.data.r1 >= rows) j.data.r1 = rows ? rows - 1 : 0;
        if (j.data.c1 >= cols) j.data.c1 = cols ? cols - 1 : 0;
        j.place.r0 = j.data.r0 < FX_ROWS - 40 ? j.data.r0 : FX_ROWS - 40;
        j.place.c0 = (cols > j.data.c1 ? cols : j.data.c1 + 1) + 1;
        if (j.place.c0 > FX_COLS - 20) j.place.c0 = FX_COLS - 20;
        for (j.place.c1 = j.place.c0; px < 90 * zt_th.unit && j.place.c1 < FX_COLS - 1; ) px += h->colw(h->grid, j.place.c1++);
        j.place.c1--;
        j.place.r1 = zt_sheet_row(h->grid, j.place.r0, high > 14 ? 14 : high < 7 ? 7 : high);
    }
    int r = chart_ask(&j);
    if (!r) h->asked = 1;
    return r;
}
static void to(struct chhost *h, const char *what, struct area a)
{
    if (a.r0 < 0 || a.c0 < 0 || a.r1 >= FX_ROWS || a.c1 >= FX_COLS || a.r1 <= a.r0 || a.c1 < a.c0) return;
    struct chart *c = ch_moved(h->b->sh[h->sh]->ch[h->sel], &a);
    if (c) h->step(what, h->sel, c);
}
void chart_key(struct chhost *h, int k)
{
    struct area p;
    int dr = !(k & 3) ? -1 : (k & 3) == 1, dc = (k & 3) == 2 ? -1 : (k & 3) == 3;
    ch_place(h->b->sh[h->sh]->ch[h->sel], &p);
    p.r1 += dr;
    p.c1 += dc;
    if (k < 4) { p.r0 += dr; p.c0 += dc; }
    to(h, k < 4 ? "Move the chart" : "The chart's size", p);
}
/* the pointer: an outline goes along with it, by whole cells; what lies under it is not drawn again */
static struct area now, was;
static int fx, fy, size, pn, seen;
static void outline(struct chhost *h)   /* drawn, or taken away again */
{
    const struct zt_w *g = h->grid;
    const struct zt_sheet *s = g->ext;
    int id = g->win->id, x0, y0, x1, y1, X = g->x + 1 + s->hw, Y = g->y + 1 + s->hh;
    zt_sheet_at(g, pn, now.r0, now.c0, &x0, &y0);
    zt_sheet_at(g, pn, now.r1 + 1, now.c1 + 1, &x1, &y1);
    dpy_clip(id, X, Y, g->x + g->w - zt_th.scrollbar - 1 - X, g->y + g->h - zt_th.scrollbar - 1 - Y);
    dpy_xor(id, x0, y0, x1 - x0, 2);
    dpy_xor(id, x0, y1 - 2, x1 - x0, 2);
    dpy_xor(id, x0, y0 + 2, 2, y1 - y0 - 4);
    dpy_xor(id, x1 - 2, y0 + 2, 2, y1 - y0 - 4);
    dpy_clip(id, 0, 0, 0, 0);
    seen ^= 1;
}
static int cols_on(struct chhost *h, int c, int px)     /* the column px pixels on from c's left edge, or back */
{
    while (px < 0 && c > 0 && -px > h->colw(h->grid, c - 1) / 2) px += h->colw(h->grid, --c);
    while (px > 0 && c < FX_COLS - 1 && px > h->colw(h->grid, c) / 2) px -= h->colw(h->grid, c++);
    return c;
}
void chart_drag(struct chhost *h, int x, int y, int up)
{
    const struct sheet *s = h->b->sh[h->sh];
    if (h->sel < 0 || h->sel >= s->nch || !s->ch[h->sel]) return;
    if (up) {
        if (seen) outline(h);
        if (memcmp(&now, &was, sizeof now)) to(h, size ? "The chart's size" : "Move the chart", now);
        return;
    }
    int dx = x - fx, dy = y - fy;
    struct area a = was;
    if (size) {
        a.r1 = zt_sheet_down(h->grid, a.r1 + 1, dy) - 1;
        a.c1 = cols_on(h, a.c1, dx);
        if (a.r1 < a.r0 + 3) a.r1 = a.r0 + 3;
        if (a.c1 < a.c0) a.c1 = a.c0;
    } else {
        int n = a.r1 - a.r0, m = a.c1 - a.c0;
        a.r0 = zt_sheet_down(h->grid, a.r0, dy);
        a.c0 = cols_on(h, a.c0, dx);
        if (a.r0 > FX_ROWS - 1 - n) a.r0 = FX_ROWS - 1 - n;
        if (a.c0 > FX_COLS - 1 - m) a.c0 = FX_COLS - 1 - m;
        a.r1 = a.r0 + n;
        a.c1 = a.c0 + m;
    }
    if (!memcmp(&a, &now, sizeof a)) return;
    if (seen) outline(h);
    now = a;
    outline(h);
}
int chart_press(struct chhost *h, int x, int y, int pane, int dbl)
{
    const struct sheet *s = h->b->sh[h->sh];
    int r[4];
    for (int i = s->nch - 1; i >= 0; i--) {
        if (!h->at(i, pane, r) || x < r[0] || x >= r[2] || y < r[1] || y >= r[3]) continue;
        h->choose(i);
        seen = 0;
        ch_place(s->ch[i], &now);
        was = now;
        fx = x;
        fy = y;
        pn = pane;
        size = x >= r[2] - CH_GRIP && y >= r[3] - CH_GRIP;
        if (dbl) chart_open(h);
        return 1;
    }
    h->choose(-1);
    return 0;
}
