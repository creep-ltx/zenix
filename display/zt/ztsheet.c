/* SPDX-License-Identifier: GPL-2.0-only */
/* The sheet grid of the kit's programs that show one (DESIGN D127, docs/d127-office.md 5.4): rows and columns with their headers, a cursor, an area
 * chosen, rows and columns that stay in view, widths dragged with the mouse, a cell's text edited in place, scroll
 * bars. The cells' contents are the program's: cell() draws one, inside its clip. Drawn with D70 29's model: a cursor
 * move draws two cells and the headers' marks, a scroll copies what stays and draws the strip that came in. */
#include "libz.h"
#include "ztint.h"
#include "ztsheet.h"
#include "../keys.h"

#define T zt_th
#define G(w) ((struct zt_sheet *)(w)->ext)
enum { DR_NONE, DR_SELECT, DR_COLS, DR_ROWS, DR_WIDTH, DR_VBAR, DR_HBAR, DR_PICK, DR_OWN, DR_HEIGHT };
static void zts_edited(struct zt_w *w);
static int drag, drag_c, drag_d, drag_h;        /* what the pressed button does (one pointer) */

static unsigned mix(unsigned a, unsigned b, int t)
{
    unsigned r = 0;
    for (int s = 0; s < 24; s += 8) {
        int x = (int)(a >> s & 255), y = (int)(b >> s & 255);
        r |= (unsigned)(x + (y - x) * t / 256) << s;
    }
    return r;
}

/* ---- rows that are not shown (s->hid, a bit a row; none: nhid 0, and each of these is an addition) ---- */
static int hid(const struct zt_sheet *s, int r) { return r < s->nhid && s->hid[(unsigned)r >> 5] >> (r & 31) & 1; }
static int bits(unsigned v)
{
    if (!v || !~v) return v ? 32 : 0;
    v -= v >> 1 & 0x55555555;
    v = (v & 0x33333333) + (v >> 2 & 0x33333333);
    v = (v + (v >> 4)) & 0x0F0F0F0F;
    v += v >> 8;
    return (int)((v + (v >> 16)) & 63);
}
static int vnum(const struct zt_sheet *s, int a, int b)         /* the rows shown from a up to b (without it) */
{
    int n = b - a, e = b < s->nhid ? b : s->nhid;
    if (n <= 0) return 0;
    while (a < e) {
        int k = a & 31, m = 32 - k < e - a ? 32 - k : e - a;
        n -= bits(s->hid[(unsigned)a >> 5] >> k & (m == 32 ? ~0u : (1u << m) - 1));
        a += m;
    }
    return n;
}
static int vat(const struct zt_sheet *s, int r, int k)          /* the row shown k rows after the first one at or after r */
{
    while (r < s->nhid) {
        if (!(r & 31)) { int n = 32 - bits(s->hid[(unsigned)r >> 5]); if (k >= n) { k -= n; r += 32; continue; } }
        if (!hid(s, r) && !k--) return r;
        r++;
    }
    return k < s->rows - r ? r + k : s->rows - 1;
}
static int vmove(const struct zt_sheet *s, int r, int n)        /* n shown rows on from r, or back (n < 0) */
{
    int at = r;
    if (n >= 0) return n ? vat(s, r + 1, n - 1) : r;
    if (r > s->nhid) { int k = r - s->nhid < -n ? r - s->nhid : -n; r -= k; n += k; at = r; }
    while (n < 0 && r > 0) {
        if (!(r & 31)) { int k = 32 - bits(s->hid[(unsigned)(r - 1) >> 5]); if (k < -n) { r -= 32; n += k; if (k) at = vat(s, r, 0); continue; } }
        if (!hid(s, --r)) { at = r; n++; }
    }
    return at;
}
int zt_sheet_row(const struct zt_w *w, int r, int n) { return vmove(G(w), r, n); }

/* ---- rows of several lines (s->tall; without it each of these is a multiplication) ---- */
static int rpx(const struct zt_w *w, int r) { const struct zt_sheet *s = G(w); return s->tall ? s->rh + (s->tall((struct zt_w *)w, r) - 1) * s->lh : s->rh; }
static int next(const struct zt_sheet *s, int r, int end) { return r + 1 < s->rows ? vat(s, r + 1, 0) : end; }
static int span(const struct zt_w *w, int a, int b)     /* the pixels of the rows shown from a up to b (without it); far away: 32000 */
{
    const struct zt_sheet *s = G(w);
    int n;
    if (!s->tall) return (n = vnum(s, a, b)) > 4000 ? 32000 : n * s->rh;
    for (n = 0; a < b && n < 32000; a++) if (!hid(s, a)) n += rpx(w, a);
    return n;
}
static int fits(const struct zt_w *w, int r, int dir, int px)   /* how many whole rows go into px, from r down or up: 1 at least */
{
    const struct zt_sheet *s = G(w);
    int n = 0;
    if (!s->tall) n = px / s->rh;
    else while ((px -= rpx(w, r)) >= 0) {
        int k = vmove(s, r, dir);
        n++;
        if (k == r) { if (dir > 0) n += px / s->rh; break; }
        r = k;
    }
    return n < 1 ? 1 : n;
}
int zt_sheet_down(const struct zt_w *w, int r, int px)
{
    const struct zt_sheet *s = G(w);
    if (!s->tall) return vmove(s, r, (px + (px < 0 ? -s->rh / 2 : s->rh / 2)) / s->rh);
    for (int k, h; px; r = k) {
        k = vmove(s, r, px < 0 ? -1 : 1);
        h = rpx(w, px < 0 ? k : r);
        if (k == r || (px < 0 ? -px : px) <= h / 2) break;
        px += px < 0 ? h : -h;
        if (h < 1) break;
    }
    return r;
}

/* ---- where things are ---- */
struct geo { int x0, y0, x1, y1, fx, fy; };     /* the cells' room; where the scrolling part starts */
static int cw(const struct zt_w *w, int c) { const struct zt_sheet *s = G(w); int v = s->colw ? s->colw((struct zt_w *)w, c) : 20 * T.unit; return !v ? 0 : v < 6 ? 6 : v; }
int zt_sheet_col(const struct zt_w *w, int c, int n)
{
    int most = G(w)->cols, at = c;
    if (!n) {
        while (at < most && !cw(w, at)) at++;
        if (at >= most) for (at = c; at > 0 && !cw(w, at); ) at--;
        return at;
    }
    for (int d = n < 0 ? -1 : 1, i = c + d; n && i >= 0 && i < most; i += d) if (cw(w, i)) { at = i; n -= d; }
    return at;
}
static void geom(const struct zt_w *w, struct geo *g)
{
    const struct zt_sheet *s = G(w);
    g->x0 = w->x + 1 + s->hw;
    g->y0 = w->y + 1 + s->hh;
    g->x1 = w->x + w->w - 1 - T.scrollbar;
    g->y1 = w->y + w->h - 1 - T.scrollbar;
    g->fx = g->x0;
    for (int c = 0; c < s->fc; c++) g->fx += cw(w, c);
    g->fy = g->y0 + span(w, 0, s->fr);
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
    if (c >= s->cols) { c = zt_sheet_col(w, s->cols - 1, 0); p -= cw(w, c); }
    *cx = p;
    return c;
}
static int row_of(const struct zt_w *w, const struct geo *g, int y)
{
    const struct zt_sheet *s = G(w);
    int top = y >= g->fy, k = y - (top ? g->fy : g->y0), r = vat(s, top ? s->top : 0, 0), n;
    if (!s->tall) return vat(s, r, k < 0 ? 0 : k / s->rh);
    while ((k -= rpx(w, r)) >= 0 && (n = vat(s, r + 1, 0)) > r) r = n;
    return r;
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
static int row_y(const struct zt_w *w, const struct geo *g, int r)      /* its upper edge (not shown: the next one's) */
{
    const struct zt_sheet *s = G(w);
    if (r < s->fr) return g->y0 + span(w, 0, r);
    if (r < s->top) return g->fy - 1 - rpx(w, r);
    int n = span(w, s->top, r);
    return n >= 32000 ? 32000 : g->fy + n;
}
static int row_end(const struct zt_w *w, const struct geo *g, int r) 
{
    const struct zt_sheet *s = G(w);
    return r >= s->fr && r < s->top ? g->fy - 1 : row_y(w, g, r) + (hid(s, r) ? 0 : rpx(w, r));
}
static int rows_in(const struct zt_w *w, const struct geo *g) { return fits(w, G(w)->top, 1, g->y1 - g->fy); }
/* ---- cells that are one (s->mg; few, so they are looked through) ---- */
static const int *in(const struct zt_sheet *s, int r, int c)
{
    for (int i = 0; i < s->nmg; i++) { const int *m = s->mg[i]; if (r >= m[0] && r <= m[2] && c >= m[1] && c <= m[3]) return m; }
    return 0;
}
static int meets(const int *m, int r0, int c0, int r1, int c1) { return m[0] <= r1 && m[2] >= r0 && m[1] <= c1 && m[3] >= c0; }
static void place(const struct zt_w *w, const struct geo *g, int pane, int r, int c, int *x, int *y)
{
    const struct zt_sheet *s = G(w);
    int i = pane & 1 ? s->left : 0, X = pane & 1 ? g->fx : g->x0;
    for (; i < c && X < 30000; i++) X += cw(w, i);
    for (; i > c; i--) X -= cw(w, i - 1);
    *x = X;
    i = pane & 2 ? s->top : 0;
    *y = (pane & 2 ? g->fy : g->y0) + (r < i ? -span(w, r, i) : span(w, i, r));
}
/* where a cell's room is, as a pane has it: x0 y0 x1 y1 (cut far outside) -> 0: nothing of it is there */
static int room(const struct zt_w *w, const struct geo *g, int pane, int r, int c, int o[4])
{
    const int *m = in(G(w), r, c);
    int one[4] = { r, c, r, c };
    if (!m) m = one;
    place(w, g, pane, m[0], m[1], &o[0], &o[1]);
    place(w, g, pane, m[2] + 1, m[3] + 1, &o[2], &o[3]);
    if (o[0] < g->x0 - 4000) o[0] = g->x0 - 4000;
    if (o[1] < g->y0 - 4000) o[1] = g->y0 - 4000;
    if (o[2] > g->x1 + 4000) o[2] = g->x1 + 4000;
    if (o[3] > g->y1 + 4000) o[3] = g->y1 + 4000;
    return o[2] > o[0] && o[3] > o[1];
}
static void area_of(const struct zt_sheet *s, int *r0, int *c0, int *r1, int *c1)
{
    *r0 = s->cr < s->ar ? s->cr : s->ar;
    *r1 = s->cr < s->ar ? s->ar : s->cr;
    *c0 = s->cc < s->ac ? s->cc : s->ac;
    *c1 = s->cc < s->ac ? s->ac : s->cc;
    if ((*r0 == *r1 && *c0 == *c1) || *r1 - *r0 == s->rows - 1 || *c1 - *c0 == s->cols - 1) return;         /* (whole columns stay the ones chosen) */
    for (int i = 0; i < s->nmg; i++) {
        const int *m = s->mg[i];
        if (!meets(m, *r0, *c0, *r1, *c1) || (m[0] >= *r0 && m[1] >= *c0 && m[2] <= *r1 && m[3] <= *c1)) continue;
        if (m[0] < *r0) *r0 = m[0];
        if (m[1] < *c0) *c0 = m[1];
        if (m[2] > *r1) *r1 = m[2];
        if (m[3] > *c1) *c1 = m[3];
        i = -1;                         /* (it may meet others now) */
    }
}
void zt_sheet_area(const struct zt_w *w, int a[4]) { area_of(G(w), &a[0], &a[1], &a[2], &a[3]); }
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
/* the right bar in shown rows: how many it goes over, *at the first one */
static int vall(const struct zt_w *w, const struct geo *g, int *at)
{
    const struct zt_sheet *s = G(w);
    int fr = vnum(s, 0, s->fr), top = fr + vnum(s, s->fr, s->top);
    *at = top - fr;
    return reach(vnum(s, 0, s->urows), top, rows_in(w, g), vnum(s, 0, s->rows)) - fr;
}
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
/* the first row from r on that is not wholly above the part being drawn; *y goes along: its upper edge */
static int first(const struct zt_w *w, int r, int end, int *y)
{
    const struct zt_sheet *s = G(w);
    int d = zt__clip[2] ? zt__clip[1] - *y : 0, h;
    if (!s->tall) {
        int k = d > 0 ? d / s->rh : 0;
        *y += k * s->rh;
        return k < vnum(s, r, end) ? vat(s, r, k) : end;
    }
    if (!vnum(s, r, end)) return end;
    for (r = vat(s, r, 0); r < end && d >= (h = rpx(w, r)); r = next(s, r, end)) { d -= h; *y += h; }
    return r;
}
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
                int v = cw(w, c), n = 0, k = c + 1, gone = k < s->cols && !cw(w, k);    /* (columns right of it are not shown) */
                if (!v) continue;
                char b[8];
                while (k) { b[n++] = (char)('A' + (k - 1) % 26); k = (k - 1) / 26; }
                for (int i = 0; i < n; i++) t[i] = b[n - 1 - i];
                t[n] = 0;
                const char *name = t;
                int mark = s->head ? s->head(w, c, &name) : 0, on = c >= c0 && c <= c1;
                head(id, cx, y, v - 1, s->hh - 1, name, on);
                if (mark && seen(cx, y, v, s->hh))        /* sorted by it: a small arrow at its right */
                    for (int k = 0, m = (s->hh / 3) | 1; 2 * k < m; k++)
                        zt_fill(id, cx + v - 3 - m + k, y + s->hh / 2 + (mark == 1 ? m / 4 - k : k - m / 4), m - 2 * k, 1, on ? T.col[ZC_SELECT_TEXT] : T.col[ZC_TEXT]);
                cx += v;
                if (seen(cx - 1 - gone, y, 1 + gone, s->hh)) zt_fill(id, cx - 1 - gone, y, 1 + gone, s->hh, gone ? T.col[ZC_ACCENT] : line);
            }
        }
        zt_fill(id, x, g->y0 - 1, g->x1 - x, 1, line);
    }
    if (seen(x, g->y0, s->hw, g->y1 - g->y0)) {
        clip(id, x, g->y0, g->x0, g->y1);
        zt_fill(id, x, g->y0, s->hw, g->y1 - g->y0, T.col[ZC_GROUP]);
        for (int part = 0; part < 2; part++) {
            int end = part ? s->rows : s->fr, ry = part ? g->fy : g->y0, h;
            for (int r = first(w, part ? s->top : 0, end, &ry); r < end && ry < g->y1; r = next(s, r, end), ry += h) {
                h = rpx(w, r);
                if (!seen(x, ry, s->hw, h)) continue;
                snprintf(t, sizeof t, "%d", r + 1);
                head(id, x, ry, s->hw - 1, h - 1, t, r >= r0 && r <= r1);
                if (hid(s, r + 1)) zt_fill(id, x, ry + h - 2, s->hw, 2, T.col[ZC_ACCENT]);  /* (rows below it are not shown) */
                else zt_fill(id, x, ry + h - 1, s->hw, 1, line);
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
    if (many && r1 >= rs && c1 >= cs && r0 < re && c0 < ce) {
        int ax = c0 < cs ? X0 : col_x(w, g, c0), ay = r0 < rs ? Y0 : row_y(w, g, r0);
        int bx = ax, by = Y0 + span(w, rs, r1 + 1);
        for (int c = c0 < cs ? cs : c0; c <= c1 && c < ce && bx < X1; c++) bx += cw(w, c);
        if (bx > X1) bx = X1;
        if (by > Y1) by = Y1;
        if (ax < bx && ay < by) zt_fill(id, ax, ay, bx - ax, by - ay, T.col[ZC_SELECT]);
        if (s->cr >= rs && s->cr < re && s->cc >= cs && s->cc < ce && !hid(s, s->cr)) {
            int kx = col_x(w, g, s->cc), ky = row_y(w, g, s->cr);
            if (kx < X1 && ky < Y1) zt_fill(id, kx, ky, cw(w, s->cc) - 1, rpx(w, s->cr) - 1, bg);
        }
    }
    if (s->lines) {
        int cx = X0;
        for (int c = cs; c < ce && cx < X1; c++) { int v = cw(w, c); cx += v; if (v && seen(cx - 1, Y0, 1, Y1 - Y0)) zt_fill(id, cx - 1, Y0, 1, Y1 - Y0, line); }
        for (int r = first(w, rs, re, &ry); r < re && ry < Y1 && (!zt__clip[2] || ry <= zt__clip[3]); r = next(s, r, re)) {
            ry += rpx(w, r);
            if (seen(X0, ry - 1, X1 - X0, 1)) zt_fill(id, X0, ry - 1, X1 - X0, 1, line);
        }
    }
    ry = Y0;
    for (int r = first(w, rs, re, &ry), rh; r < re && ry < Y1 && (!zt__clip[2] || ry < zt__clip[3]); r = next(s, r, re), ry += rh) {
        int cx = X0, join = 0;
        rh = rpx(w, r);
        int some = 0;
        for (int i = 0; i < s->nmg && !some; i++) some = r >= s->mg[i][0] && r <= s->mg[i][2];
        for (int c = cs; c < ce && cx < X1; c++) {
            int v = cw(w, c);
            if (!v) { if (join && (!s->joined || !s->joined(w, r, c + 1))) join = 0; continue; }        /* (not shown: a text goes on past it) */
            if (some && in(s, r, c)) join = 0;
            else if (seen(cx - 1, ry, v + 1, rh)) {
                int in = r >= r0 && r <= r1 && c >= c0 && c <= c1, sel = in && many && !(r == s->cr && c == s->cc);
                if (join == 0 && c == cs && s->joined && s->joined(w, r, c)) join = 1;
                clip(id, cx - join < X0 ? X0 : cx - join, ry, cx + v - 1 > X1 ? X1 : cx + v - 1, ry + rh - 1 > Y1 ? Y1 : ry + rh - 1);
                join = s->cell ? s->cell(w, r, c, cx, ry, v - 1, rh - 1, sel) : 0;
                if (join && s->lines && cx + v <= X1) {         /* (a text goes on into the next cell: no line between) */
                    clip(id, X0, Y0, X1, Y1);
                    zt_fill(id, cx + v - 1, ry, 1, rh - 1, sel ? T.col[ZC_SELECT] : bg);
                }
            } else join = c + 1 < ce && s->joined ? s->joined(w, r, c + 1) : 0;
            cx += v;
        }
    }
    const int *own = 0;
    for (int i = 0; i < s->nmg; i++) {  /* the cells that are one: over the lines between them */
        const int *m = s->mg[i];
        int o[4], sel = many && m[0] >= r0 && m[0] <= r1 && m[1] >= c0 && m[1] <= c1 && !(m[0] == s->cr && m[1] == s->cc);
        if (m[0] == s->cr && m[1] == s->cc) own = m;
        if (!meets(m, rs, cs, re - 1, ce - 1) || !room(w, g, px | py << 1, m[0], m[1], o) || o[0] >= X1 || o[1] >= Y1 || o[2] <= X0 || o[3] <= Y0 || !seen(o[0], o[1], o[2] - o[0], o[3] - o[1])) continue;
        clip(id, o[0] < X0 ? X0 : o[0], o[1] < Y0 ? Y0 : o[1], o[2] - 1 > X1 ? X1 : o[2] - 1, o[3] - 1 > Y1 ? Y1 : o[3] - 1);
        zt_fill(id, o[0], o[1], o[2] - o[0] - 1, o[3] - o[1] - 1, sel ? T.col[ZC_SELECT] : bg);
        if (s->cell) s->cell(w, m[0], m[1], o[0], o[1], o[2] - o[0] - 1, o[3] - o[1] - 1, sel);
    }
    int k[4];
    if (!s->edit && (own ? meets(own, rs, cs, re - 1, ce - 1) : s->cr >= rs && s->cr < re && s->cc >= cs && s->cc < ce && !hid(s, s->cr)) && room(w, g, px | py << 1, s->cr, s->cc, k)) {        /* the cursor */
        int kx = k[0] - 1, ky = k[1] - 1, kw = k[2] - k[0] + 1, kh = k[3] - k[1] + 1, t = 2;
        unsigned a = T.col[ZC_ACCENT];
        if (kx < X1 && ky < Y1 && k[2] > X0 && k[3] > Y0) {
            clip(id, X0 - 1, Y0 - 1, X1, Y1);
            zt_fill(id, kx, ky, kw, t, a);
            zt_fill(id, kx, ky + kh - t, kw, t, a);
            zt_fill(id, kx, ky, t, kh, a);
            zt_fill(id, kx + kw - t, ky, t, kh, a);
        }
    }
    if (s->over) {                      /* what the program lays over the cells, as far as it is being drawn */
        const short *k = zt__clip;
        if (k[2]) { if (k[0] > X0) X0 = k[0]; if (k[1] > Y0) Y0 = k[1]; if (k[2] < X1) X1 = k[2]; if (k[3] < Y1) Y1 = k[3]; }
        if (X1 <= X0 || Y1 <= Y0) return;
        clip(id, X0, Y0, X1, Y1);
        s->over(w, px | py << 1, X0, Y0, X1, Y1);
    }
}
void zt_sheet_at(const struct zt_w *w, int pane, int r, int c, int *x, int *y)
{
    struct geo g;
    geom(w, &g);
    place(w, &g, pane, r, c, x, y);
}
static void edit_box(struct zt_w *w, const struct geo *g, int *x, int *y, int *ww, int *hh)
{
    struct zt_sheet *s = G(w);
    int o[4], pad = T.unit, need;
    room(w, g, (s->cc >= s->fc) | (s->cr >= s->fr) << 1, s->cr, s->cc, o);
    int v = o[2] - o[0] + 1;
    *x = o[0] - 1;
    *y = o[1] - 1;
    *hh = o[3] - o[1] + 1;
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
    int all = (w->xflags & ZWX_ALL) && w->len, ty = zt__text_y(ZF_UI, y + hh - G(w)->rh - 1, G(w)->rh + 1);     /* (a high row's last line) */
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
        int top, all = vall(w, g, &top);
        n = thumb(len, rows_in(w, g), all, top, &at);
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
static void zts_draw(struct zt_w *w, int foc)
{
    struct zt_sheet *s = G(w);
    struct geo g;
    int id = w->win->id;
    (void)foc;                          /* (the cursor is the focus's mark) */
    geom(w, &g);
    if (s->fr && s->top < s->fr) s->top = s->fr;
    if (s->fc && s->left < s->fc) s->left = s->fc;
    if (s->nhid) s->top = vat(s, s->top, 0);
    if (!cw(w, s->left) && (s->left = zt_sheet_col(w, s->left, 0)) < s->fc) s->left = s->fc;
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
    for (int i = 0; i < s->nmg; i++) {  /* (all of a cell that is one of several) */
        const int *m = s->mg[i];
        if (!meets(m, r0, c0, r1, c1) || (m[0] >= r0 && m[1] >= c0 && m[2] <= r1 && m[3] <= c1)) continue;
        if (m[0] < r0) r0 = m[0];
        if (m[1] < c0) c0 = m[1];
        if (m[2] > r1) r1 = m[2];
        if (m[3] > c1) c1 = m[3];
        i = -1;
    }
    if (r0 >= s->fr && r1 < s->top) return;
    if (c0 >= s->fc && c1 < s->left) return;
    int y0 = r0 >= s->fr && r0 < s->top ? g->fy : row_y(w, g, r0), y1 = row_end(w, g, r1);
    int x0 = c0 >= s->fc && c0 < s->left ? g->fx : col_x(w, g, c0), x1 = col_x(w, g, c1);
    if (r1 >= s->fr && r1 < s->top) y1 = g->fy;
    x1 = c1 >= s->fc && c1 < s->left ? g->fx : x1 + cw(w, c1);
    again(w, g, x0 - 1, y0 - 1, x1 + 1, y1 + 1);
}
static void again_heads(struct zt_w *w, const struct geo *g, int r0, int c0, int r1, int c1, int rows, int cols)
{
    const struct zt_sheet *s = G(w);
    int y0 = r0 < s->top && r0 >= s->fr ? g->fy : row_y(w, g, r0), y1 = row_end(w, g, r1);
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
    top = vat(s, top, 0);
    if (!cw(w, left)) {                 /* (going left: the one shown before it) */
        int k = left < s->left ? zt_sheet_col(w, left, -1) : left;
        left = k >= s->fc && cw(w, k) ? k : zt_sheet_col(w, left, 0);
        if (left < s->fc) left = s->fc;
    }
    int dr = top < s->top ? -span(w, top, s->top) : span(w, s->top, top), dc = left - s->left;
    if (!dr && !dc) return;
    if (!w->win || w->w <= 0) { s->top = top; s->left = left; return; }
    geom(w, &g);
    int id = w->win->id, X = w->x + 1, Y = w->y + 1, h = g.y1 - g.fy, ww = g.x1 - g.fx, d = dr < 0 ? -dr : dr, dx = 0;
    if (dc) {
        int a = dc < 0 ? left : s->left, b = dc < 0 ? s->left : left;
        for (int c = a; c < b && dx < ww; c++) dx += cw(w, c);
    }
    int edge = s->nmg || (dr ? s->cr == s->top || s->cr == top : s->cc == s->left || s->cc == left);  /* (the cursor's frame lies on the line before the pane) */
    s->top = top;
    s->left = left;
    if (w->win->dirty || w->win->gone || s->edit || (dr && dc) || (dr && d >= h) || (dc && dx >= ww)) { zt_draw(w); return; }
    if (dr > 0) {                       /* (the row numbers go along) */
        dpy_copy(id, X, g.fy + d, g.x1 - X, h - d, X, g.fy);
        again(w, &g, X, g.y1 - d, g.x1, g.y1);
        if (edge) again(w, &g, g.x0 - 1, g.fy - 1, g.x1, g.fy + 1);
    } else if (dr < 0) {
        dpy_copy(id, X, g.fy, g.x1 - X, h - d, X, g.fy + d);
        again(w, &g, X, g.fy - 1, g.x1, g.fy + d);
    } else if (dc > 0) {
        dpy_copy(id, g.fx + dx, Y, ww - dx, g.y1 - Y, g.fx, Y);
        again(w, &g, g.x1 - dx, Y, g.x1, g.y1);
        if (edge) again(w, &g, g.fx - 1, g.y0 - 1, g.fx + 1, g.y1);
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
    int top = s->top, left = s->left, k;
    if (r >= s->fr) { if (r < top) top = r; else if (g.fy + span(w, top, r) + rpx(w, r) > g.y1 && (k = vmove(s, r, 1 - fits(w, r, -1, g.y1 - g.fy))) > top) top = k; }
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
    const int *m = extend == 2 ? 0 : in(s, r, c), *own = m && m[0] == cr && m[1] == cc ? m : 0;
    if (own && (r != cr || c != cc) && (!extend || (s->ar == cr && s->ac == cc))) {        /* a step from it: past its far edge */
        if (r > cr) r = own[2] + 1 < s->rows ? vat(s, own[2] + 1, 0) : cr;
        if (c > cc) c = own[3] + 1 < s->cols ? zt_sheet_col(w, own[3] + 1, 0) : cc;
        own = 0;
        m = in(s, r, c);
    }
    if (m && (!extend || own)) { r = m[0]; c = m[1]; }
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
    int o[4];
    room(w, &g, (s->cc >= s->fc) | (s->cr >= s->fr) << 1, s->cr, s->cc, o);
    again(w, &g, o[0] - 1, o[1] - 1, o[0] - 1 + s->ew, o[3]);
}
static void zts_focus(struct zt_w *w) { if (G(w)->edit) zts_edited(w); }      /* the keys came or went: the edited text's cursor */
static void zts_edited(struct zt_w *w)         /* the text or its cursor changed: only its box drawn */
{
    struct geo g;
    int x, y, ww, hh;
    if (!w->win || w->w <= 0) return;
    geom(w, &g);
    edit_box(w, &g, &x, &y, &ww, &hh);
    again(w, &g, x, y, x + ww, y + hh);
    if (G(w)->typed) G(w)->typed(w);
}
static int zts_key(struct zt_w *w, int k, const struct dpyev *e)       /* -> 1 taken */
{
    struct zt_sheet *s = G(w);
    struct geo g;
    int d = keys_wheel(e);
    if (d) { zt_sheet_scroll(w, vmove(s, s->top, d), s->left); return 1; }      /* (D135) */
    if (s->edit) return zt__field_key(w, k, e);
    geom(w, &g);
    int h = g.y1 - g.fy, dr = k == ZK_UP ? -1 : k == ZK_DOWN || k == 13 ? 1 : k == ZK_SUP ? -fits(w, s->cr, -1, h) : k == ZK_SDOWN ? fits(w, s->cr, 1, h) : 0;
    int dc = k == ZK_LEFT ? -1 : k == ZK_RIGHT ? 1 : 0;
    if (!dr && !dc) return 0;
    zt_sheet_goto(w, vmove(s, s->cr, dr), dc ? zt_sheet_col(w, s->cc, dc) : s->cc, 0);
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
static void zts_press(struct zt_win *z, struct zt_w *w, int x, int y, int dbl)
{
    struct zt_sheet *s = G(w);
    struct geo g;
    int cx, sb = T.scrollbar, at, n;
    geom(w, &g);
    drag = DR_NONE;
    if (x >= g.x1 && y < g.y1) {        /* the right bar */
        int len = g.y1 - w->y - 1 - 2 * zt__arw(), ar = zt__arrow_at(y, g.y1);
        int top, all = vall(w, &g, &top);
        n = thumb(len, rows_in(w, &g), all, top, &at);
        if (ar) zt_sheet_scroll(w, vmove(s, s->top, ar), s->left);
        else if (y < w->y + 1 + at) zt_sheet_scroll(w, vmove(s, s->top, -fits(w, vmove(s, s->top, -1), -1, g.y1 - g.fy)), s->left);
        else if (y >= w->y + 1 + at + n) zt_sheet_scroll(w, vmove(s, s->top, rows_in(w, &g)), s->left);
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
        int e = cx + cw(w, c) - x <= slop ? c : x - cx <= slop && c > 0 && (c > s->left || c < s->fc) ? zt_sheet_col(w, c, -1) : -1;
        if (e == c && x - cx <= slop && cx + cw(w, c) - x > slop) e = -1;        /* (none shown left of it) */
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
        int slop = T.unit > 2 ? 3 : 2, e = row_end(w, &g, r) - y <= slop ? r : y - row_y(w, &g, r) < slop ? vmove(s, r, -1) : -1;
        if (e >= 0 && e != r && r >= s->fr && e < s->top && e >= s->fr) e = -1;         /* (the one before is scrolled away) */
        if (e >= 0 && s->high) {        /* a row's lower edge: its height */
            drag_c = e;
            drag_d = row_y(w, &g, e);
            drag_h = 0;
            if (dbl) { s->high(w, e, -1); zt_draw(w); } else drag = DR_HEIGHT;
            return;
        }
        if (s->edit && s->ended && !s->ended(w, 0)) return;
        drag = DR_ROWS;
        zt_sheet_select(w, ext ? s->cr : r, 0, r, s->cols - 1);
        return;
    }
    const int *m = in(s, r, c);
    if (m) { r = m[0]; c = m[1]; }
    if (s->edit) {
        if (s->pick && s->pick(w, r, c, 0)) { drag = DR_PICK; return; }
        if (r == s->cr && c == s->cc) return;
        if (s->ended && !s->ended(w, 0)) return;        /* (a wrong formula stays open) */
    }
    if (s->press && s->press(w, x, y, (x >= g.fx) | (y >= g.fy) << 1, dbl)) { drag = DR_OWN; return; }
    if (dbl && r == s->cr && c == s->cc) { if (w->fn) w->fn(w); return; }
    drag = DR_SELECT;
    zt_sheet_goto(w, r, c, ext);
}
static void zts_motion(struct zt_w *w, const struct dpyev *e)
{
    struct zt_sheet *s = G(w);
    struct geo g;
    int cx, x = e->x, y = e->y;
    geom(w, &g);
    if (drag == DR_VBAR) {
        int at, len = g.y1 - w->y - 1 - 2 * zt__arw(), vis = rows_in(w, &g), top, all = vall(w, &g, &top), n = thumb(len, vis, all, 0, &at);
        if (len > n && all > vis) zt_sheet_scroll(w, vat(s, s->fr, (int)((long)(y - drag_d < 0 ? 0 : y - drag_d) * (all - vis) / (len - n))), s->left);
    } else if (drag == DR_HBAR) {
        int at, len = g.x1 - w->x - 1, vis = cols_in(w, &g), all = hall(w, &g), n = thumb(len, vis, all, 0, &at);
        if (len > n && all > vis) zt_sheet_scroll(w, s->top, s->fc + (int)((long)(x - drag_d < 0 ? 0 : x - drag_d) * (all - vis) / (len - n)));
    } else if (drag == DR_WIDTH) {
        int v = x - drag_d, x0 = col_x(w, &g, drag_c);
        if (v < 8) v = 8;
        if (v == cw(w, drag_c)) return;
        s->resize(w, drag_c, v);
        if (s->tall) zt_draw(w);        /* (rows change their heights with it) */
        else again(w, &g, x0 - 1, w->y, g.x1, g.y1);
    } else if (drag == DR_HEIGHT) {
        int n = (y - drag_d - s->rh + s->lh / 2) / s->lh + 1;
        if (y < drag_d + s->rh || n < 1) n = 1;
        if (n == drag_h || (!drag_h && y - drag_d < rpx(w, drag_c) + s->lh / 2 && y - drag_d > rpx(w, drag_c) - s->lh / 2)) return;
        s->high(w, drag_c, drag_h = n);
        again(w, &g, w->x, drag_d - 1, g.x1, g.y1);
    } else if (drag == DR_OWN) {
        if (s->drag) s->drag(w, x, y, 0);
    } else if (drag >= DR_SELECT) {
        int r = row_of(w, &g, y < g.y0 ? g.y0 : y), c = col_of(w, &g, x < g.x0 ? g.x0 : x, &cx);
        if (y < g.y0) r = s->top > s->fr ? vmove(s, s->top, -1) : 0;      /* past an edge: on by one */
        if (y >= g.y1) r = vat(s, s->top, rows_in(w, &g));
        if (x >= g.x1) c = zt_sheet_col(w, s->left + cols_in(w, &g) < s->cols ? s->left + cols_in(w, &g) : s->cols - 1, 0);
        if (x < g.x0) c = s->left > s->fc ? zt_sheet_col(w, s->left, -1) : 0;
        const int *m = in(s, r, c);
        if (m && m[0] == s->cr && m[1] == s->cc && drag == DR_SELECT) { r = m[0]; c = m[1]; }
        if (drag == DR_PICK) { if (s->pick) s->pick(w, r, c, 1); return; }
        if (drag == DR_COLS) r = s->rows - 1;
        if (drag == DR_ROWS) c = s->cols - 1;
        zt_sheet_goto(w, r, c, drag == DR_SELECT ? 1 : 2);
    }
}
static void zts_release(struct zt_w *w)
{
    int was = drag;
    struct geo g;
    drag = DR_NONE;
    if (was == DR_OWN && G(w)->drag) G(w)->drag(w, 0, 0, 1);
    geom(w, &g);
    if (was == DR_VBAR) zt_draw_part(w, g.x1, w->y + 1, T.scrollbar, g.y1 - w->y - 1);
    if (was == DR_HBAR) zt_draw_part(w, w->x + 1, g.y1, g.x1 - w->x - 1, T.scrollbar);
    if (was == DR_HEIGHT && drag_h && G(w)->high) G(w)->high(w, drag_c, 0);
    if (was == DR_WIDTH && G(w)->resize) G(w)->resize(w, drag_c, 0);     /* (it is done: kept) */
}
static void zts_measure(struct zt_w *w, int *mw, int *mh)
{
    struct zt_sheet *s = G(w);
    s->rh = (short)(s->rowh > 0 ? s->rowh : zt_font[ZF_UI].height + 2 * T.unit - (T.unit > 2) + 1);
    s->lh = zt_font[ZF_UI].height;
    s->hh = (short)(zt_font[ZF_SMALL].height + T.unit + 2);
    s->hw = (short)(zt_textw(ZF_SMALL, "00000", 5) + 2 * T.unit);
    *mw = s->hw + 40 * T.unit;
    *mh = s->hh + 3 * s->rh + T.scrollbar;
}
static void zts_state(const struct zt_w *w, char *v, int cap) { snprintf(v, (unsigned)cap, "%d %d", G(w)->cr + 1, G(w)->cc + 1); }
static const struct zts_ops ops = { zts_measure, zts_draw, zts_press, zts_motion, zts_release, zts_key, zts_edited, zts_focus, zts_state };
struct zt_w *zt_sheet(struct zt_sheet *s, zt_cb open)
{
    struct zt_w *w = zt_new(ZW_SHEET, 0);
    if (w) {
        s->ops = &ops;
        w->ext = s;
        w->fn = open;
        w->flags = ZWF_FILL | ZWF_GROW;
    }
    return w;
}
