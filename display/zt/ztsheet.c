/* SPDX-License-Identifier: GPL-2.0-only */
/* libzt's sheet grid (DESIGN D127, docs/d127-office.md 5.4): rows and columns with their headers, a cursor, an area
 * chosen, rows and columns that stay in view, widths dragged with the mouse, a cell's text edited in place, scroll
 * bars. The cells' contents are the program's: cell() draws one, inside its clip. Drawn with D70 29's model: a cursor
 * move draws two cells and the headers' marks, a scroll copies what stays and draws the strip that came in. */
#include "libz.h"
#include "ztint.h"
#include "../keys.h"

#define T zt_th
#define G(w) ((struct zt_sheet *)(w)->ext)
enum { DR_NONE, DR_SELECT, DR_COLS, DR_ROWS, DR_WIDTH, DR_VBAR, DR_HBAR, DR_PICK };
static int drag, drag_c, drag_d;        /* what the pressed button does (one pointer) */

static unsigned mix(unsigned a, unsigned b, int t)
{
    unsigned r = 0;
    for (int s = 0; s < 24; s += 8) {
        int x = (int)(a >> s & 255), y = (int)(b >> s & 255);
        r |= (unsigned)(x + (y - x) * t / 256) << s;
    }
    return r;
}

/* ---- where things are ---- */
struct geo { int x0, y0, x1, y1, fx, fy; };     /* the cells' room; where the scrolling part starts */
static int cw(const struct zt_w *w, int c) { const struct zt_sheet *s = G(w); int v = s->colw ? s->colw((struct zt_w *)w, c) : 20 * T.unit; return v < 6 ? 6 : v; }
static void geom(const struct zt_w *w, struct geo *g)
{
    const struct zt_sheet *s = G(w);
    g->x0 = w->x + 1 + s->hw;
    g->y0 = w->y + 1 + s->hh;
    g->x1 = w->x + w->w - 1 - T.scrollbar;
    g->y1 = w->y + w->h - 1 - T.scrollbar;
    g->fx = g->x0;
    for (int c = 0; c < s->fc; c++) g->fx += cw(w, c);
    g->fy = g->y0 + s->fr * s->rh;
}
static int col_of(const struct zt_w *w, const struct geo *g, int x, int *cx)    /* the column at x, its left edge */
{
    const struct zt_sheet *s = G(w);
    int c = 0, p = g->x0;
    if (x >= g->fx) { c = s->left; p = g->fx; }
    for (; c < s->cols; c++) {
        int v = cw(w, c);
        if (x < p + v) break;
        p += v;
    }
    if (c >= s->cols) { c = s->cols - 1; p -= cw(w, c); }
    *cx = p;
    return c;
}
static int row_of(const struct zt_w *w, const struct geo *g, int y)
{
    const struct zt_sheet *s = G(w);
    int r = y < g->fy ? (y - g->y0) / s->rh : s->top + (y - g->fy) / s->rh;
    return r < 0 ? 0 : r >= s->rows ? s->rows - 1 : r;
}
static int col_x(const struct zt_w *w, const struct geo *g, int c)      /* its left edge (may lie outside) */
{
    const struct zt_sheet *s = G(w);
    int x = g->x0, i = 0;
    if (c >= s->fc) { x = g->fx; i = s->left; }
    if (c < i) return g->fx - 1 - cw(w, c);     /* (scrolled out at the left) */
    for (; i < c && x < g->x1; i++) x += cw(w, i);
    return x;
}
static int row_y(const struct zt_w *w, const struct geo *g, int r)
{
    const struct zt_sheet *s = G(w);
    if (r < s->fr) return g->y0 + r * s->rh;
    if (r < s->top) return g->fy - 1 - s->rh;
    return r - s->top > 4000 ? 32000 : g->fy + (r - s->top) * s->rh;
}
static int rows_in(const struct zt_w *w, const struct geo *g) { int n = (g->y1 - g->fy) / G(w)->rh; return n < 1 ? 1 : n; }
static void area_of(const struct zt_sheet *s, int *r0, int *c0, int *r1, int *c1)
{
    *r0 = s->cr < s->ar ? s->cr : s->ar;
    *r1 = s->cr < s->ar ? s->ar : s->cr;
    *c0 = s->cc < s->ac ? s->cc : s->ac;
    *c1 = s->cc < s->ac ? s->ac : s->cc;
}
static int reach(int used, int at, int vis, int max)    /* how far the bar goes: what is used, the cursor, some more */
{
    int n = used > at + vis ? used : at + vis;
    n += vis;
    return n > max ? max : n;
}
/* a bar's thumb: the track len long, vis of all shown from top -> its place, its length */
static int thumb(int len, int vis, int all, int top, int *at)
{
    int n = all > 0 ? (int)((long)len * vis / all) : len, low = 4 * T.unit;
    if (n < low) n = low;
    if (n > len) n = len;
    *at = all > vis ? (int)((long)(len - n) * top / (all - vis)) : 0;
    if (*at > len - n) *at = len - n;
    return n;
}
static int cols_in(const struct zt_w *w, const struct geo *g)
{
    int n = 0, x = g->fx, c = G(w)->left;
    while (c < G(w)->cols && (x += cw(w, c)) <= g->x1) { n++; c++; }
    return n < 1 ? 1 : n;
}
static int vall(const struct zt_w *w, const struct geo *g) { const struct zt_sheet *s = G(w); return reach(s->urows, s->top, rows_in(w, g), s->rows) - s->fr; }
static int hall(const struct zt_w *w, const struct geo *g) { const struct zt_sheet *s = G(w); return reach(s->ucols, s->left, cols_in(w, g), s->cols) - s->fc; }

/* ---- drawing ---- */
static int seen(int x, int y, int ww, int hh)
{
    return !zt__clip[2] || (x < zt__clip[2] && x + ww > zt__clip[0] && y < zt__clip[3] && y + hh > zt__clip[1]);
}
static void clip(int id, int x, int y, int x1, int y1) { if (x1 > x && y1 > y) dpy_clip(id, x, y, x1 - x, y1 - y); else dpy_clip(id, x, y, 1, 0); }
static void head(int id, int x, int y, int ww, int hh, const char *t, int on)
{
    if (!seen(x, y, ww, hh)) return;
    int n = (int)strlen(t), tw = zt_textw(ZF_SMALL, t, n);
    if (on) zt_fill(id, x, y, ww, hh, T.col[ZC_SELECT]);
    zt_text(id, ZF_SMALL, x + (ww - 1 - tw) / 2, zt__text_y(ZF_SMALL, y, hh), on ? T.col[ZC_SELECT_TEXT] : T.col[ZC_DIM], -1, t, n);
}
/* whole rows above the part being drawn, from y down */
static int skip(int y, int rh) { return zt__clip[2] && zt__clip[1] > y ? (zt__clip[1] - y) / rh : 0; }
static void heads(struct zt_w *w, const struct geo *g)
{
    struct zt_sheet *s = G(w);
    int id = w->win->id, r0, c0, r1, c1, y = w->y + 1, x = w->x + 1;
    char t[12];
    unsigned line = T.col[ZC_BORDER];
    area_of(s, &r0, &c0, &r1, &c1);
    if (seen(x, y, g->x1 - x, s->hh)) {
        clip(id, x, y, g->x1, g->y0);
        zt_fill(id, x, y, g->x1 - x, s->hh, T.col[ZC_GROUP]);
        for (int part = 0; part < 2; part++) {
            int c = part ? s->left : 0, end = part ? s->cols : s->fc, cx = part ? g->fx : g->x0;
            for (; c < end && cx < g->x1; c++) {
                int v = cw(w, c), n = 0, k = c + 1;
                char b[8];
                while (k) { b[n++] = (char)('A' + (k - 1) % 26); k = (k - 1) / 26; }
                for (int i = 0; i < n; i++) t[i] = b[n - 1 - i];
                t[n] = 0;
                head(id, cx, y, v - 1, s->hh - 1, t, c >= c0 && c <= c1);
                cx += v;
                if (seen(cx - 1, y, 1, s->hh)) zt_fill(id, cx - 1, y, 1, s->hh, line);
            }
        }
        zt_fill(id, x, g->y0 - 1, g->x1 - x, 1, line);
    }
    if (seen(x, g->y0, s->hw, g->y1 - g->y0)) {
        clip(id, x, g->y0, g->x0, g->y1);
        zt_fill(id, x, g->y0, s->hw, g->y1 - g->y0, T.col[ZC_GROUP]);
        for (int part = 0; part < 2; part++) {
            int r = part ? s->top : 0, end = part ? s->rows : s->fr, ry = part ? g->fy : g->y0, k = skip(ry, s->rh);
            for (r += k, ry += k * s->rh; r < end && ry < g->y1; r++, ry += s->rh) {
                if (!seen(x, ry, s->hw, s->rh)) continue;
                snprintf(t, sizeof t, "%d", r + 1);
                head(id, x, ry, s->hw - 1, s->rh - 1, t, r >= r0 && r <= r1);
                zt_fill(id, x, ry + s->rh - 1, s->hw, 1, line);
            }
        }
        zt_fill(id, g->x0 - 1, g->y0, 1, g->y1 - g->y0, line);
    }
}
static void pane(struct zt_w *w, const struct geo *g, int px, int py)   /* the cells right of (1) or in (0) the staying ones */
{
    struct zt_sheet *s = G(w);
    int X0 = px ? g->fx : g->x0, X1 = px ? g->x1 : g->fx, Y0 = py ? g->fy : g->y0, Y1 = py ? g->y1 : g->fy;
    if (X1 > g->x1) X1 = g->x1;
    if (Y1 > g->y1) Y1 = g->y1;
    if (X1 <= X0 || Y1 <= Y0 || !seen(X0, Y0, X1 - X0, Y1 - Y0)) return;
    int id = w->win->id, r0, c0, r1, c1, cs = px ? s->left : 0, ce = px ? s->cols : s->fc, rs = py ? s->top : 0, re = py ? s->rows : s->fr;
    unsigned bg = T.col[ZC_FIELD], line = mix(bg, T.col[ZC_BORDER], zt_rgb ? 150 : 256);
    area_of(s, &r0, &c0, &r1, &c1);
    clip(id, X0, Y0, X1, Y1);
    zt_fill(id, X0, Y0, X1 - X0, Y1 - Y0, bg);
    int many = r0 != r1 || c0 != c1, ry = Y0;
    /* the area chosen, as few fills */
    if (many && r1 >= rs && c1 >= cs) {
        int ax = c0 < cs ? X0 : col_x(w, g, c0), ay = r0 < rs ? Y0 : row_y(w, g, r0);
        int bx = ax, by = r1 - rs > 4000 ? Y1 : Y0 + (r1 - rs + 1) * s->rh;
        for (int c = c0 < cs ? cs : c0; c <= c1 && c < ce && bx < X1; c++) bx += cw(w, c);
        if (bx > X1) bx = X1;
        if (by > Y1) by = Y1;
        if (ax < bx && ay < by) zt_fill(id, ax, ay, bx - ax, by - ay, T.col[ZC_SELECT]);
        if (s->cr >= rs && s->cr < re && s->cc >= cs && s->cc < ce) {
            int kx = col_x(w, g, s->cc), ky = row_y(w, g, s->cr);
            if (kx < X1 && ky < Y1) zt_fill(id, kx, ky, cw(w, s->cc) - 1, s->rh - 1, bg);
        }
    }
    if (s->lines) {
        int cx = X0;
        for (int c = cs; c < ce && cx < X1; c++) { cx += cw(w, c); if (seen(cx - 1, Y0, 1, Y1 - Y0)) zt_fill(id, cx - 1, Y0, 1, Y1 - Y0, line); }
        int k = skip(Y0, s->rh);
        ry += k * s->rh;
        for (int r = rs + k; r < re && ry < Y1 && (!zt__clip[2] || ry <= zt__clip[3]); r++) { ry += s->rh; if (seen(X0, ry - 1, X1 - X0, 1)) zt_fill(id, X0, ry - 1, X1 - X0, 1, line); }
    }
    int k0 = skip(Y0, s->rh);
    ry = Y0 + k0 * s->rh;
    for (int r = rs + k0; r < re && ry < Y1 && (!zt__clip[2] || ry < zt__clip[3]); r++, ry += s->rh) {
        int cx = X0, join = 0;
        for (int c = cs; c < ce && cx < X1; c++) {
            int v = cw(w, c);
            if (seen(cx - 1, ry, v + 1, s->rh)) {
                int in = r >= r0 && r <= r1 && c >= c0 && c <= c1, sel = in && many && !(r == s->cr && c == s->cc);
                if (join == 0 && c == cs && s->joined && s->joined(w, r, c)) join = 1;
                clip(id, cx - join < X0 ? X0 : cx - join, ry, cx + v - 1 > X1 ? X1 : cx + v - 1, ry + s->rh - 1 > Y1 ? Y1 : ry + s->rh - 1);
                join = s->cell ? s->cell(w, r, c, cx, ry, v - 1, s->rh - 1, sel) : 0;
                if (join && s->lines && cx + v <= X1) {         /* (a text goes on into the next cell: no line between) */
                    clip(id, X0, Y0, X1, Y1);
                    zt_fill(id, cx + v - 1, ry, 1, s->rh - 1, sel ? T.col[ZC_SELECT] : bg);
                }
            } else join = c + 1 < ce && s->joined ? s->joined(w, r, c + 1) : 0;
            cx += v;
        }
    }
    if (!s->edit && s->cr >= rs && s->cr < re && s->cc >= cs && s->cc < ce) {      /* the cursor */
        int kx = col_x(w, g, s->cc) - 1, ky = row_y(w, g, s->cr) - 1, kw = cw(w, s->cc) + 1, kh = s->rh + 1, t = 2;
        unsigned a = T.col[ZC_ACCENT];
        if (kx < X1 && ky < Y1) {
            clip(id, X0 - 1, Y0 - 1, X1, Y1);
            zt_fill(id, kx, ky, kw, t, a);
            zt_fill(id, kx, ky + kh - t, kw, t, a);
            zt_fill(id, kx, ky, t, kh, a);
            zt_fill(id, kx + kw - t, ky, t, kh, a);
        }
    }
}
static void edit_box(struct zt_w *w, const struct geo *g, int *x, int *y, int *ww, int *hh)
{
    struct zt_sheet *s = G(w);
    int v = cw(w, s->cc) + 1, pad = T.unit, need;
    *x = col_x(w, g, s->cc) - 1;
    *y = row_y(w, g, s->cr) - 1;
    *hh = s->rh + 1;
    need = zt_textw(ZF_UI, w->buf + w->top, w->len - w->top) + 2 * pad + 4 + zt_textw(ZF_UI, "M", 1);
    if (need > s->ew) s->ew = (short)(need > 30000 ? 30000 : need);     /* (it only grows: nothing under it to repair) */
    if (s->ew < v) s->ew = (short)v;
    *ww = s->ew;
    if (*x + *ww > g->x1) *ww = g->x1 - *x;
}
static void edit_draw(struct zt_w *w, const struct geo *g)
{
    int id = w->win->id, x, y, ww, hh, pad = T.unit + 1, cx, fh = zt_font[ZF_UI].height;
    if (w->top > w->cur) w->top = w->cur;
    edit_box(w, g, &x, &y, &ww, &hh);
    if (ww < 8 || !seen(x, y, ww, hh)) return;
    clip(id, g->x0 - 1, g->y0 - 1, g->x1, g->y1);
    zt_fill(id, x, y, ww, hh, T.col[ZC_ACCENT]);
    zt_fill(id, x + 2, y + 2, ww - 4, hh - 4, T.col[ZC_FIELD]);
    int room = ww - 2 * pad - 2;
    while ((cx = zt_textw(ZF_UI, w->buf + w->top, w->cur - w->top)) > room && w->top < w->cur)
        do w->top++; while (w->top < w->cur && ((unsigned char)w->buf[w->top] & 0xC0) == 0x80);
    clip(id, x + 2, y + 2, x + ww - 2 < g->x1 ? x + ww - 2 : g->x1, y + hh - 2 < g->y1 ? y + hh - 2 : g->y1);
    int all = (w->xflags & ZWX_ALL) && w->len, ty = zt__text_y(ZF_UI, y, hh);
    if (all) zt_fill(id, x + pad, ty, cx, fh, T.col[ZC_SELECT]);
    zt_text(id, ZF_UI, x + pad, ty, all ? T.col[ZC_SELECT_TEXT] : T.col[ZC_FIELD_TEXT], -1, w->buf + w->top, w->len - w->top);
    if (w->win->focus == w) zt_fill(id, x + pad + cx, ty, (T.q + 1) / 2, fh, T.col[ZC_ACCENT]);
}
static void bars(struct zt_w *w, const struct geo *g)
{
    struct zt_sheet *s = G(w);
    int id = w->win->id, sb = T.scrollbar, at, n, x = w->x + 1, aw = zt__arw();
    unsigned bg = T.col[ZC_GROUP];
    if (seen(g->x1, w->y + 1, sb, g->y1 - w->y - 1)) {
        int len = g->y1 - w->y - 1 - 2 * aw;
        clip(id, g->x1, w->y + 1, g->x1 + sb, g->y1);
        zt_fill(id, g->x1, w->y + 1, sb, g->y1 - w->y - 1, bg);         /* (a theme's track may be see-through) */
        zt_part(id, ZP_TRACK, g->x1, w->y + 1, sb, len);
        n = thumb(len, rows_in(w, g), vall(w, g), s->top - s->fr, &at);
        zt_part(id, drag == DR_VBAR ? ZP_THUMB_H : ZP_THUMB, g->x1, w->y + 1 + at, sb, n);
        zt__arrows(id, g->x1, g->y1);
    }
    if (seen(x, g->y1, g->x1 - x, sb)) {
        clip(id, x, g->y1, g->x1, g->y1 + sb);
        zt_fill(id, x, g->y1, g->x1 - x, sb, T.col[ZC_WINDOW]);
        n = thumb(g->x1 - x, cols_in(w, g), hall(w, g), s->left - s->fc, &at);
        unsigned c = !zt_rgb && drag != DR_HBAR ? T.col[ZC_BORDER] : mix(T.col[ZC_BORDER], T.col[ZC_DIM], drag == DR_HBAR ? 160 : 50);  /* (the themes' thumbs stand upright: drawn) */
        int in = sb > 8;
        zt_fill(id, x + at + 1, g->y1 + in, n - 2, sb - 2 * in, c);
        zt_fill(id, x + at, g->y1 + in + 1, n, sb - 2 * in - 2, c);
    }
    if (seen(g->x1, g->y1, sb, sb)) {
        clip(id, g->x1, g->y1, g->x1 + sb, g->y1 + sb);
        zt_fill(id, g->x1, g->y1, sb, sb, bg);
    }
}
void zts_draw(struct zt_w *w, int foc)
{
    struct zt_sheet *s = G(w);
    struct geo g;
    int id = w->win->id;
    (void)foc;                          /* (the cursor is the focus's mark) */
    geom(w, &g);
    if (s->fr && s->top < s->fr) s->top = s->fr;
    if (s->fc && s->left < s->fc) s->left = s->fc;
    dpy_clip(id, 0, 0, 0, 0);
    unsigned b = T.col[ZC_BORDER];
    zt_fill(id, w->x, w->y, w->w, 1, b);
    zt_fill(id, w->x, w->y + w->h - 1, w->w, 1, b);
    zt_fill(id, w->x, w->y, 1, w->h, b);
    zt_fill(id, w->x + w->w - 1, w->y, 1, w->h, b);
    heads(w, &g);
    pane(w, &g, 1, 1);
    if (s->fr) pane(w, &g, 1, 0);
    if (s->fc) pane(w, &g, 0, 1);
    if (s->fr && s->fc) pane(w, &g, 0, 0);
    clip(id, g.x0, g.y0, g.x1, g.y1);
    if (s->fr && g.fy < g.y1) zt_fill(id, g.x0, g.fy - 1, g.x1 - g.x0, 1, T.col[ZC_DIM]);
    if (s->fc && g.fx < g.x1) zt_fill(id, g.fx - 1, g.y0, 1, g.y1 - g.y0, T.col[ZC_DIM]);
    if (s->edit) edit_draw(w, &g);
    bars(w, &g);
    dpy_clip(id, 0, 0, 0, 0);
}
/* a part of the grid drawn again, cut to the cells' room and the headers */
static void again(struct zt_w *w, const struct geo *g, int x0, int y0, int x1, int y1)
{
    if (x0 < w->x) x0 = w->x;
    if (y0 < w->y) y0 = w->y;
    if (x1 > g->x1) x1 = g->x1;
    if (y1 > g->y1) y1 = g->y1;
    if (x1 > x0 && y1 > y0) zt_draw_part(w, x0, y0, x1 - x0, y1 - y0);
}
/* the cells r0..r1, c0..c1 with the lines around them (the cursor's frame lies on them) */
static void again_cells(struct zt_w *w, const struct geo *g, int r0, int c0, int r1, int c1)
{
    const struct zt_sheet *s = G(w);
    if (r1 < r0 || c1 < c0) return;
    if (r0 >= s->fr && r1 < s->top) return;
    if (c0 >= s->fc && c1 < s->left) return;
    int y0 = r0 >= s->fr && r0 < s->top ? g->fy : row_y(w, g, r0), y1 = row_y(w, g, r1) + s->rh;
    int x0 = c0 >= s->fc && c0 < s->left ? g->fx : col_x(w, g, c0), x1 = col_x(w, g, c1);
    if (r1 >= s->fr && r1 < s->top) y1 = g->fy;
    x1 = c1 >= s->fc && c1 < s->left ? g->fx : x1 + cw(w, c1);
    again(w, g, x0 - 1, y0 - 1, x1 + 1, y1 + 1);
}
static void again_heads(struct zt_w *w, const struct geo *g, int r0, int c0, int r1, int c1, int rows, int cols)
{
    const struct zt_sheet *s = G(w);
    int y0 = r0 < s->top && r0 >= s->fr ? g->fy : row_y(w, g, r0), y1 = row_y(w, g, r1) + s->rh;
    int x0 = c0 < s->left && c0 >= s->fc ? g->fx : col_x(w, g, c0), x1 = col_x(w, g, c1) + cw(w, c1);
    if (cols) again(w, g, x0, w->y, x1, g->y0 - 1);
    if (rows && y1 > g->y0) again(w, g, w->x, y0, g->x0 - 1, y1);
}
void zt_sheet_cells(struct zt_w *w, int r0, int c0, int r1, int c1)
{
    struct geo g;
    if (!w || !w->win || w->w <= 0) return;
    geom(w, &g);
    again_cells(w, &g, r0, c0, r1, c1);
}

/* ---- scrolling: what stays is copied ---- */
void zt_sheet_scroll(struct zt_w *w, int top, int left)
{
    struct zt_sheet *s = G(w);
    struct geo g;
    if (top > s->rows - 1) top = s->rows - 1;
    if (left > s->cols - 1) left = s->cols - 1;
    if (top < s->fr) top = s->fr;
    if (left < s->fc) left = s->fc;
    int dr = top - s->top, dc = left - s->left;
    if (!dr && !dc) return;
    if (!w->win || w->w <= 0) { s->top = top; s->left = left; return; }
    geom(w, &g);
    int id = w->win->id, X = w->x + 1, Y = w->y + 1, h = g.y1 - g.fy, ww = g.x1 - g.fx, d = (dr < 0 ? -dr : dr) * s->rh, dx = 0;
    if (dc) {
        int a = dc < 0 ? left : s->left, b = dc < 0 ? s->left : left;
        for (int c = a; c < b && dx < ww; c++) dx += cw(w, c);
    }
    s->top = top;
    s->left = left;
    if (w->win->dirty || w->win->gone || s->edit || (dr && dc) || (dr && (dr > 1000 || dr < -1000 || d >= h)) || (dc && dx >= ww)) { zt_draw(w); return; }
    if (dr > 0) {                       /* (the row numbers go along) */
        dpy_copy(id, X, g.fy + d, g.x1 - X, h - d, X, g.fy);
        again(w, &g, X, g.y1 - d, g.x1, g.y1);
    } else if (dr < 0) {
        dpy_copy(id, X, g.fy, g.x1 - X, h - d, X, g.fy + d);
        again(w, &g, X, g.fy - 1, g.x1, g.fy + d);
    } else if (dc > 0) {
        dpy_copy(id, g.fx + dx, Y, ww - dx, g.y1 - Y, g.fx, Y);
        again(w, &g, g.x1 - dx, Y, g.x1, g.y1);
    } else {
        dpy_copy(id, g.fx, Y, ww - dx, g.y1 - Y, g.fx + dx, Y);
        again(w, &g, g.fx - 1, Y, g.fx + dx, g.y1);
    }
    if (dr) zt_draw_part(w, g.x1, w->y + 1, T.scrollbar, g.y1 - w->y - 1);
    if (dc) zt_draw_part(w, X, g.y1, g.x1 - X, T.scrollbar);
    if (s->scrolled) s->scrolled(w);
}
static void show(struct zt_w *w, int r, int cc)        /* a cell in view */
{
    struct zt_sheet *s = G(w);
    struct geo g;
    if (!w->win || w->w <= 0) return;
    geom(w, &g);
    int top = s->top, left = s->left, n = rows_in(w, &g);
    if (r >= s->fr) { if (r < top) top = r; else if (r >= top + n) top = r - n + 1; }
    if (cc >= s->fc) {
        if (cc < left) left = cc;
        else {
            int x = g.fx, c = cc;       /* from the right: how many fit with it */
            for (x += cw(w, c); c > left && x + cw(w, c - 1) <= g.x1; c--) x += cw(w, c - 1);
            if (c > left) left = c;
        }
    }
    zt_sheet_scroll(w, top, left);
}
void zt_sheet_goto(struct zt_w *w, int r, int c, int extend)
{
    struct zt_sheet *s = G(w);
    int o[4], n[4], cr = s->cr, cc = s->cc;
    struct geo g;
    r = r < 0 ? 0 : r >= s->rows ? s->rows - 1 : r;
    c = c < 0 ? 0 : c >= s->cols ? s->cols - 1 : c;
    area_of(s, &o[0], &o[1], &o[2], &o[3]);
    if (extend) {                       /* the far corner moves, the cursor's cell stays */
        if (r == s->ar && c == s->ac) return;
        s->ar = r;
        s->ac = c;
    } else {
        if (r == cr && c == cc && s->ar == r && s->ac == c) return;
        s->cr = s->ar = r;
        s->cc = s->ac = c;
    }
    area_of(s, &n[0], &n[1], &n[2], &n[3]);
    if (w->win && w->w > 0 && !w->win->dirty) {
        geom(w, &g);
        if (o[0] == o[2] && o[1] == o[3] && n[0] == n[2] && n[1] == n[3]) {
            if ((cr == r && c - cc < 2 && cc - c < 2) || (cc == c && r - cr < 2 && cr - r < 2))         /* (side by side: once) */
                again_cells(w, &g, cr < r ? cr : r, cc < c ? cc : c, cr > r ? cr : r, cc > c ? cc : c);
            else { again_cells(w, &g, cr, cc, cr, cc); again_cells(w, &g, r, c, r, c); }
        } else {                        /* the cells in one of the two areas only: rows above, below, columns beside */
            int *a = o, *b = n;
            for (int k = 0; k < 2; k++, a = n, b = o) {
                if (a[2] < b[0] || a[0] > b[2] || a[3] < b[1] || a[1] > b[3]) { again_cells(w, &g, a[0], a[1], a[2], a[3]); continue; }
                if (a[0] < b[0]) again_cells(w, &g, a[0], a[1], b[0] - 1, a[3]);
                if (a[2] > b[2]) again_cells(w, &g, b[2] + 1, a[1], a[2], a[3]);
                if (a[1] < b[1]) again_cells(w, &g, a[0], a[1], a[2], b[1] - 1);
                if (a[3] > b[3]) again_cells(w, &g, a[0], b[3] + 1, a[2], a[3]);
            }
            again_cells(w, &g, cr, cc, cr, cc);
            if (s->cr != cr || s->cc != cc) again_cells(w, &g, s->cr, s->cc, s->cr, s->cc);
        }
        int rows = o[0] != n[0] || o[2] != n[2], cols = o[1] != n[1] || o[3] != n[3];
        int nr = rows && o[0] <= n[2] + 1 && n[0] <= o[2] + 1, nc = cols && o[1] <= n[3] + 1 && n[1] <= o[3] + 1;
        if ((!rows || nr) && (!cols || nc))     /* (touching: once) */
            again_heads(w, &g, o[0] < n[0] ? o[0] : n[0], o[1] < n[1] ? o[1] : n[1], o[2] > n[2] ? o[2] : n[2], o[3] > n[3] ? o[3] : n[3], rows, cols);
        else {
            again_heads(w, &g, o[0], o[1], o[2], o[3], rows, cols);
            again_heads(w, &g, n[0], n[1], n[2], n[3], rows, cols);
        }
    }
    if (extend != 2) show(w, r, c);     /* (2: a whole column or row chosen, its end is far away) */
    if (s->moved) s->moved(w);
}
/* whole columns, whole rows, everything */
void zt_sheet_select(struct zt_w *w, int r0, int c0, int r1, int c1)
{
    struct zt_sheet *s = G(w);
    s->cr = r0, s->cc = c0, s->ar = r1, s->ac = c1;
    zt_draw(w);
    if (s->moved) s->moved(w);
}

/* ---- the cell's text edited in place ---- */
void zt_sheet_edit(struct zt_w *w, char *buf, int cap, int all)
{
    struct zt_sheet *s = G(w);
    struct geo g;
    if (!buf && cap < 0) { if (s->edit) zts_edited(w); return; }        /* (the program changed the text) */
    if (buf) {
        if (!s->edit) { show(w, s->cr, s->cc); s->ew = 0; }
        w->buf = buf;
        w->cap = (unsigned short)(cap > 65535 ? 65535 : cap);
        w->len = w->cur = (unsigned short)strlen(buf);
        w->top = 0;
        w->xflags = (unsigned char)(all ? w->xflags | ZWX_ALL : w->xflags & ~ZWX_ALL);
        s->edit = 1;
        zts_edited(w);
        return;
    }
    if (!s->edit) return;
    s->edit = 0;
    if (!w->win || w->w <= 0) return;
    geom(w, &g);
    int x = col_x(w, &g, s->cc) - 1, y = row_y(w, &g, s->cr) - 1;
    again(w, &g, x, y, x + s->ew, y + s->rh + 1);
}
void zts_focus(struct zt_w *w) { if (G(w)->edit) zts_edited(w); }      /* the keys came or went: the edited text's cursor */
void zts_edited(struct zt_w *w)         /* the text or its cursor changed: only its box drawn */
{
    struct geo g;
    int x, y, ww, hh;
    if (!w->win || w->w <= 0) return;
    geom(w, &g);
    edit_box(w, &g, &x, &y, &ww, &hh);
    again(w, &g, x, y, x + ww, y + hh);
    if (G(w)->typed) G(w)->typed(w);
}
int zts_key(struct zt_w *w, int k, const struct dpyev *e)       /* -> 1 taken */
{
    struct zt_sheet *s = G(w);
    struct geo g;
    if (s->edit) return zt__field_key(w, k, e);
    geom(w, &g);
    int n = rows_in(w, &g), dr = k == ZK_UP ? -1 : k == ZK_DOWN || k == 13 ? 1 : k == ZK_SUP ? -n : k == ZK_SDOWN ? n : 0;
    int dc = k == ZK_LEFT ? -1 : k == ZK_RIGHT ? 1 : 0;
    if (!dr && !dc) return 0;
    zt_sheet_goto(w, s->cr + dr, s->cc + dc, 0);
    return 1;
}
int zt_sheet_page(const struct zt_w *w, int *cols)
{
    struct geo g;
    geom(w, &g);
    if (cols) *cols = cols_in(w, &g);
    return rows_in(w, &g);
}

/* ---- the pointer ---- */
void zts_press(struct zt_win *z, struct zt_w *w, int x, int y, int dbl)
{
    struct zt_sheet *s = G(w);
    struct geo g;
    int cx, sb = T.scrollbar, at, n;
    geom(w, &g);
    drag = DR_NONE;
    if (x >= g.x1 && y < g.y1) {        /* the right bar */
        int len = g.y1 - w->y - 1 - 2 * zt__arw(), ar = zt__arrow_at(y, g.y1);
        n = thumb(len, rows_in(w, &g), vall(w, &g), s->top - s->fr, &at);
        if (ar) zt_sheet_scroll(w, s->top + ar, s->left);
        else if (y < w->y + 1 + at) zt_sheet_scroll(w, s->top - rows_in(w, &g), s->left);
        else if (y >= w->y + 1 + at + n) zt_sheet_scroll(w, s->top + rows_in(w, &g), s->left);
        else { drag = DR_VBAR; drag_d = y - at; zt_draw_part(w, g.x1, w->y + 1, sb, g.y1 - w->y - 1); return; }
        z->press = 0;
        return;
    }
    if (y >= g.y1) {                    /* the bottom bar */
        int len = g.x1 - w->x - 1;
        n = thumb(len, cols_in(w, &g), hall(w, &g), s->left - s->fc, &at);
        if (x >= g.x1) ;
        else if (x < w->x + 1 + at) zt_sheet_scroll(w, s->top, s->left - cols_in(w, &g));
        else if (x >= w->x + 1 + at + n) zt_sheet_scroll(w, s->top, s->left + cols_in(w, &g));
        else { drag = DR_HBAR; drag_d = x - at; zt_draw_part(w, w->x + 1, g.y1, len, sb); return; }
        z->press = 0;
        return;
    }
    int c = col_of(w, &g, x < g.x0 ? g.x0 : x, &cx), r = row_of(w, &g, y < g.y0 ? g.y0 : y), ext = (zt__qual & (GQ_LSHIFT | GQ_RSHIFT)) != 0;
    if (y < g.y0) {                     /* the column headers: an edge drags a width, else the whole column */
        int slop = T.unit + 1;
        if (x < g.x0) { if (!s->edit || !s->ended || s->ended(w, 0)) zt_sheet_select(w, 0, 0, s->rows - 1, s->cols - 1); return; }
        int e = cx + cw(w, c) - x <= slop ? c : x - cx <= slop && c > 0 && (c > s->left || c < s->fc) ? c - 1 : -1;
        if (e >= 0 && s->resize) {
            drag_c = e;
            drag_d = x - cw(w, e);
            if (dbl) { s->resize(w, e, -1); zt_draw(w); return; }        /* (the program finds what fits) */
            drag = DR_WIDTH;
            return;
        }
        if (s->edit && s->ended && !s->ended(w, 0)) return;
        drag = DR_COLS;
        zt_sheet_select(w, 0, ext ? s->cc : c, s->rows - 1, c);
        return;
    }
    if (x < g.x0) {
        if (s->edit && s->ended && !s->ended(w, 0)) return;
        drag = DR_ROWS;
        zt_sheet_select(w, ext ? s->cr : r, 0, r, s->cols - 1);
        return;
    }
    if (s->edit) {
        if (s->pick && s->pick(w, r, c, 0)) { drag = DR_PICK; return; }
        if (r == s->cr && c == s->cc) return;
        if (s->ended && !s->ended(w, 0)) return;        /* (a wrong formula stays open) */
    }
    if (dbl && r == s->cr && c == s->cc) { if (w->fn) w->fn(w); return; }
    drag = DR_SELECT;
    zt_sheet_goto(w, r, c, ext);
}
void zts_motion(struct zt_w *w, const struct dpyev *e)
{
    struct zt_sheet *s = G(w);
    struct geo g;
    int cx, x = e->x, y = e->y;
    geom(w, &g);
    if (drag == DR_VBAR) {
        int at, len = g.y1 - w->y - 1 - 2 * zt__arw(), vis = rows_in(w, &g), all = vall(w, &g), n = thumb(len, vis, all, 0, &at);
        if (len > n && all > vis) zt_sheet_scroll(w, s->fr + (int)((long)(y - drag_d < 0 ? 0 : y - drag_d) * (all - vis) / (len - n)), s->left);
    } else if (drag == DR_HBAR) {
        int at, len = g.x1 - w->x - 1, vis = cols_in(w, &g), all = hall(w, &g), n = thumb(len, vis, all, 0, &at);
        if (len > n && all > vis) zt_sheet_scroll(w, s->top, s->fc + (int)((long)(x - drag_d < 0 ? 0 : x - drag_d) * (all - vis) / (len - n)));
    } else if (drag == DR_WIDTH) {
        int v = x - drag_d, x0 = col_x(w, &g, drag_c);
        if (v < 8) v = 8;
        if (v == cw(w, drag_c)) return;
        s->resize(w, drag_c, v);
        again(w, &g, x0 - 1, w->y, g.x1, g.y1);
    } else if (drag >= DR_SELECT && drag != DR_WIDTH) {
        int r = row_of(w, &g, y < g.y0 ? g.y0 : y), c = col_of(w, &g, x < g.x0 ? g.x0 : x, &cx);
        if (y < g.y0) r = s->top > s->fr ? s->top - 1 : 0;      /* past an edge: on by one */
        if (y >= g.y1) r = s->top + rows_in(w, &g);
        if (x >= g.x1) c = s->left + cols_in(w, &g);
        if (x < g.x0) c = s->left > s->fc ? s->left - 1 : 0;
        if (drag == DR_PICK) { if (s->pick) s->pick(w, r, c, 1); return; }
        if (drag == DR_COLS) r = s->rows - 1;
        if (drag == DR_ROWS) c = s->cols - 1;
        zt_sheet_goto(w, r, c, drag == DR_SELECT ? 1 : 2);
    }
}
void zts_release(struct zt_w *w)
{
    int was = drag;
    struct geo g;
    drag = DR_NONE;
    geom(w, &g);
    if (was == DR_VBAR) zt_draw_part(w, g.x1, w->y + 1, T.scrollbar, g.y1 - w->y - 1);
    if (was == DR_HBAR) zt_draw_part(w, w->x + 1, g.y1, g.x1 - w->x - 1, T.scrollbar);
    if (was == DR_WIDTH && G(w)->resize) G(w)->resize(w, drag_c, 0);     /* (it is done: kept) */
}
void zts_measure(struct zt_w *w, int *mw, int *mh)
{
    struct zt_sheet *s = G(w);
    s->rh = (short)(s->rowh > 0 ? s->rowh : zt_font[ZF_UI].height + 2 * T.unit - (T.unit > 2) + 1);
    s->hh = (short)(zt_font[ZF_SMALL].height + T.unit + 2);
    s->hw = (short)(zt_textw(ZF_SMALL, "00000", 5) + 2 * T.unit);
    *mw = s->hw + 40 * T.unit;
    *mh = s->hh + 3 * s->rh + T.scrollbar;
}
struct zt_w *zt_sheet(struct zt_sheet *s, zt_cb open)
{
    struct zt_w *w = zt_new(ZW_SHEET, 0);
    if (w) {
        w->ext = s;
        w->fn = open;
        w->flags = ZWF_FILL | ZWF_GROW;
    }
    return w;
}
