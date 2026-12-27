/* SPDX-License-Identifier: GPL-2.0-only */
/* A chart drawn (chart.h): columns, bars, lines, points or a pie from the cells as they are now. Whole numbers only; the angles by
 * the exact decimals' sine. On a screen everything is made of fills, with soft edges where the server blends; few pens
 * are told apart by lines in the areas and by the marks on the lines. */
#include "libz.h"
#include "../zt/ztsheet.h"
#include "chart.h"

/* ch_hue on a dark ground */
static const unsigned dark_hue[8] = { 0x3987E5, 0xD95926, 0x199E70, 0xC98500, 0xD55181, 0x008300, 0x9085E9, 0xE66767 };
#define HUE(dark, i) ((dark) ? dark_hue : ch_hue)[i]
#define OPAQUE 0xFF000000u
#define MOSTN 4096                      /* points of a series */
#define SLICES 12

struct series { const u8 *tok[3]; struct dec *v, *x; u8 *has; int n; };    /* x: of points */
static struct chdraw *D;
static const struct book *B;
static int own;

/* ================================================================ the cells */
struct along { struct area a; int r, c, on; };
static void begin(struct along *w, const u8 *tok)
{
    w->on = (tok[0] == OP_REF || tok[0] == OP_AREA) && fx_area(tok, own, &w->a) && w->a.sh < B->nsh;
    w->r = w->a.r0;
    w->c = w->a.c0;
}
/* the area's next cell that is shown (its rows' cells one after another) -> 0 at the end; *k may be 0 */
static int next(struct along *w, const struct cell **k)
{
    while (w->on && w->r <= w->a.r1) {
        int r = w->r, c = w->c;
        if (++w->c > w->a.c1) { w->c = w->a.c0; w->r++; }
        if (bk_ishid(B->sh[w->a.sh], r)) { w->c = w->a.c0; w->r = r + 1; continue; }
        if (bk_chid(B->sh[w->a.sh], c)) continue;
        *k = bk_cell(B, w->a.sh, r, c);
        return 1;
    }
    return 0;
}
static int cell_text(const struct cell *k, char *t, int cap)    /* a line of it */
{
    int n = 0;
    if (!k || k->v.t == VT_EMPTY) { t[0] = 0; return 0; }
    if (k->v.t == VT_STR) {
        while (n < k->v.len && n < cap - 1 && k->v.s[n] != '\n') { t[n] = k->v.s[n]; n++; }
        while (n && n == cap - 1 && ((u8)k->v.s[n] & 0xC0) == 0x80) n--;
        t[n] = 0;
        return n;
    }
    return bk_shown(B, k, t, cap, 0);
}
static int name_of(const u8 *tok, int i, char *t, int cap)
{
    const struct cell *k = 0;
    struct along w;
    int n = 0;
    if (tok[0] == OP_STR) { n = tok[1] < cap - 1 ? tok[1] : cap - 1; memcpy(t, tok + 2, (size_t)n); t[n] = 0; }
    else { begin(&w, tok); if (next(&w, &k)) n = cell_text(k, t, cap); }
    return n ? n : snprintf(t, (size_t)cap, "Series %d", i + 1);
}

#define WIDE (D->wide > 1 ? D->wide : 1)
/* ================================================================ shapes */
static void fill(int x, int y, int w, int h, unsigned c) { if (w > 0 && h > 0) D->fill(D, x, y, w, h, c); }
/* a column, a bar, a name's field. A bar too low for lying lines has standing ones, a column too narrow for standing ones
 * lying ones, twice as broad: never those of another look. The names' fields are low too, and show what the bars show */
static int lies;                        /* it is a bar chart */
static void box(int x, int y, int w, int h, const struct chlook *k)
{
    int p = D->px, q = 2 * p, pat = k->pat;
    if (w <= 0 || h <= 0) return;
    fill(x, y, w, h, k->a);
    if (!pat) return;
    if (pat == 1 && h < 6 * p && lies) { pat = 2; q = 4 * p; }
    else if (pat == 2 && w < 6 * p) { pat = 1; q = 4 * p; }
    if (pat == 1) for (int i = q; i < h; i += 2 * q) fill(x, y + i, w, h - i < q ? h - i : q, k->b);
    else for (int i = q; i < w; i += 2 * q) fill(x + i, y, w - i < q ? w - i : q, h, k->b);
    if (w < 6 * p || h < 4 * p) return;
    fill(x, y, w, p, k->a);             /* (its edge is whole) */
    fill(x, y + h - p, w, p, k->a);
    fill(x, y, p, h, k->a);
    fill(x + w - p, y, p, h, k->a);
}
static unsigned root(unsigned v)
{
    unsigned r = 0, b = 1u << 30;
    while (b > v) b >>= 2;
    for (; b; b >>= 2) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; }
    return r;
}
static unsigned faint(unsigned c, int a) { return (c & 0xFFFFFF) | (unsigned)a << 24; }
/* a line t thick from one point to another */
static void line(int x0, int y0, int x1, int y1, int t, unsigned c)
{
    int dx = x1 - x0, dy = y1 - y0, ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, flat = ax >= ay;
    if (D->poly) {
        int s = 0;
        while (ax >> s > 20000 || ay >> s > 20000) s++;
        int l = (int)root((unsigned)((ax >> s) * (ax >> s) + (ay >> s) * (ay >> s)));
        if (!l) return;
        int nx = -(dy >> s) * t / l / 2, ny = (dx >> s) * t / l / 2;
        int p[8] = { x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny };
        D->poly(D, p, 4, c);
        return;
    }
    if (flat ? dx < 0 : dy < 0) { int q = x0; x0 = x1; x1 = q; q = y0; y0 = y1; y1 = q; dx = -dx; dy = -dy; }
    if (WIDE > 1 && flat && t > 1) t /= 2;      /* (as thick to the eye as one that stands) */
    int n = flat ? dx : dy, m = flat ? dy : dx, a = flat ? x0 : y0, o = flat ? y0 : x0;
    /* the middle in 1/256 pixel at each step; steps with the same edges are one fill */
    int l0 = 0, was0 = 0, was1 = 0;
    for (int i = 0; i <= n + 1; i++) {
        int mid = 256 * o + 128 + (n ? (int)((long)i * m * 256 / n) : 0), e0 = mid - 128 * t, e1 = mid + 128 * t;
        if (!D->alpha) { e0 = (e0 + 128) & ~255; e1 = e0 + 256 * t; } else { e0 = (e0 + 32) & ~63; e1 = (e1 + 32) & ~63; }
        if (i && i <= n && e0 == was0 && e1 == was1) continue;
        if (i) {
            int k = i - l0, f = was0 >> 8, g = (was1 + 255) >> 8, s0 = was0 & 255, s1 = was1 & 255;
            int z0 = f + (s0 != 0), z1 = g - (s1 != 0);
#define PUT(at, len, col) do { if (flat) fill(a + l0, at, k, len, col); else fill(at, a + l0, len, k, col); } while (0)
            if (s0) PUT(f, 1, faint(c, 255 - s0));
            if (z1 > z0) PUT(z0, z1 - z0, c);
            if (s1) PUT(g - 1, 1, faint(c, s1));
        }
        l0 = i;
        was0 = e0;
        was1 = e1;
    }
}
/* a point's mark, by the series: a square, a diamond, a triangle, a disc ... */
static void mark(int k, int x, int y, unsigned c)
{
    static const u8 rows[5][9] = { { 0, 7, 7, 7, 7, 7, 7, 7, 0 }, { 1, 3, 5, 7, 9, 7, 5, 3, 1 }, { 0, 1, 3, 3, 5, 5, 7, 9, 0 }, { 0, 3, 7, 7, 7, 7, 7, 3, 0 }, { 0, 9, 7, 5, 5, 3, 3, 1, 0 } };
    static const signed char pts[5][17] = { { 4, -7, -7, 7, -7, 7, 7, -7, 7 }, { 4, 0, -9, 9, 0, 0, 9, -9, 0 }, { 3, 0, -8, 9, 7, -9, 7 },
        { 8, -3, -7, 3, -7, 7, -3, 7, 3, 3, 7, -3, 7, -7, 3, -7, -3 }, { 3, 0, 8, 9, -7, -9, -7 } };
    k %= 5;
    if (D->poly) {
        int p[16], n = pts[k][0];
        for (int i = 0; i < 2 * n; i++) p[i] = (i & 1 ? y : x) + pts[k][1 + i] * D->px * 3 / 5;
        D->poly(D, p, n, c);
        return;
    }
    int z = D->th > 22 ? 2 : 1;
    if (WIDE > 1) for (int j = 0; j < 7; j++) { int w = rows[k][j * 4 / 3] * 3 / 2; fill(x - w / 2, y + j - 3, w, 1, c); }      /* (7 rows of high pixels) */
    else for (int i = 0; i < 9; i++) fill(x - rows[k][i] * z / 2, y + (i - 4) * z, rows[k][i] * z, z, c);
}
/* the part of a disc between two directions (1/16384), a turn of a half at most */
static int up_div(int a, int b) { if (b < 0) { a = -a; b = -b; } return a > 0 ? (a + b - 1) / b : -(-a / b); }
static void wedge(int cx, int cy, int r, const int a[2], const int b[2], const struct chlook *k)
{
    if (D->poly) return;
    for (int side = 0; side < (k->pat == 2 ? 2 : 1); side++)            /* (standing lines: the disc walked across) */
        for (int v = -r; v < r; v++) {
            if (side && (v & 3) > 1) continue;
            int V = 2 * v + 1, lo = -(int)root((unsigned)(4 * r * r - V * V)) / 2, hi = -lo, ok = 1;
            const int *p = side ? b : a, *q = side ? a : b;             /* (x and y change places: so does the turn) */
            int pu = p[side], pv = p[!side], qu = q[side], qv = q[!side];
            if (pv == 0) ok = (long)pu * V >= 0;
            else { int e = up_div(pu * V - pv, 2 * pv); if (pv > 0) { if (e < hi) hi = e; } else if (e > lo) lo = e; }
            if (qv == 0) ok &= (long)qu * V <= 0;
            else { int e = up_div(qu * V - qv, 2 * qv); if (qv > 0) { if (e > lo) lo = e; } else if (e < hi) hi = e; }
            if (!ok || hi <= lo) continue;
            unsigned c = side || (k->pat == 1 && (v & 3) > 1) ? k->b : k->a;
            if (side) fill(cx + v * WIDE, cy + lo, WIDE, hi - lo, c);
            else fill(cx + lo * WIDE, cy + v, (hi - lo) * WIDE, 1, c);
        }
}
static void rim(int cx, int cy, int r)  /* the disc's edge made soft: the ground over it, by how much of a pixel lies outside */
{
    for (int y = -r - 1; y <= r; y++) {
        int h[4], most = 0, least = 1 << 30;
        for (int i = 0; i < 4; i++) {   /* the half chord in quarters of the row, 1/4 pixel */
            int Y = 8 * y + 2 * i + 1, s = 64 * r * r - Y * Y;
            h[i] = s > 0 ? (int)root((unsigned)s) / 2 : 0;
            if (h[i] > most) most = h[i];
            if (h[i] < least) least = h[i];
        }
        int outer = (int)root((unsigned)((r + 1) * (r + 1) - (y < 0 ? y + 1 : y) * (y < 0 ? y + 1 : y) > 0 ? (r + 1) * (r + 1) - (y < 0 ? y + 1 : y) * (y < 0 ? y + 1 : y) : 0)) + 1;
        for (int x = least / 4; x < outer; x++) {
            int in = 0;
            for (int i = 0; i < 4; i++) { int q = h[i] - 4 * x; in += q < 0 ? 0 : q > 4 ? 4 : q; }
            if (in == 16) continue;
            unsigned c = faint(D->bg, (16 - in) * 255 / 16);
            fill(cx + x, cy + y, 1, 1, c);
            fill(cx - x - 1, cy + y, 1, 1, c);
        }
    }
}

/* ================================================================ texts */
static int tw(int bold, const char *s, int n) { return D->textw(D, bold, s, n); }
static int cut(int bold, char *t, int n, int room)      /* t made to fit: "Househo.." -> its length */
{
    if (tw(bold, t, n) <= room) return n;
    int dots = tw(bold, "..", 2);
    while (n > 0) {
        do n--; while (n > 0 && ((u8)t[n] & 0xC0) == 0x80);
        if (tw(bold, t, n) + dots <= room) break;
    }
    if (dots > room) return 0;
    strcpy(t + n, "..");
    return n + 2;
}

/* ================================================================ the axis */
static struct axis { struct dec lo, span; char code[80]; } axes[2], *ax = axes;    /* (points have two) */
static struct dec pow10_(int e, int m) { struct dec d = dec_of(m); d.e = (short)(d.e + e); return d; }
/* round steps from below lo to above hi, about `want` of them -> how many, *step */
static int steps(struct dec *lo, struct dec *hi, int want, struct dec *step)
{
    struct dec raw = *hi, n = dec_of(want < 1 ? 1 : want);
    static const u8 m[4] = { 1, 2, 5, 10 };
    int k = 0;
    dec_sub(&raw, lo);
    if (!raw.m || raw.neg) { struct dec one = dec_of(1); *hi = *lo; dec_add(hi, &one); raw = one; }
    dec_div(&raw, &n);
    int e = raw.e + dec_ndig(raw.m) - 1;
    for (; k < 3; k++) { *step = pow10_(e, m[k]); if (dec_cmp(step, &raw) >= 0) break; }
    if (k == 3) *step = pow10_(e, 10);
    dec_div(lo, step);
    dec_round(lo, 0, 3);
    dec_div(hi, step);
    dec_round(hi, 0, 4);
    raw = *hi;
    dec_sub(&raw, lo);
    dec_mul(lo, step);
    dec_mul(hi, step);
    if (!dec_toint(&raw, &k) || k < 1 || k > 60) return 0;
    return k;
}
static int pos(const struct dec *v, int len)    /* a value's place along the axis */
{
    struct dec d = *v, l = dec_of(len);
    int p = 0;
    if (dec_sub(&d, &ax->lo) || dec_mul(&d, &l) || dec_div(&d, &ax->span) || dec_round(&d, 0, 0)) return 0;
    dec_toint(&d, &p);
    return p < 0 ? 0 : p > len ? len : p;
}
/* how the axis writes its numbers: as the first value does, with as many decimals as the steps need */
static void ax_format(const char *f, const struct dec *step)
{
    struct dec s = *step;
    int pct = strchr(f, '%') != 0, n;
    if (nf_isdate(f)) { snprintf(ax->code, sizeof ax->code, "%s", f); return; }
    if (pct) s.e = (short)(s.e + 2);
    dec_strip(&s);
    n = s.e < 0 ? -s.e : 0;
    if (n > 15) n = 15;
    if (!pct && !strstr(f, "#,") && !n) { strcpy(ax->code, "0"); return; }
    if (!pct && !strstr(f, "#,") && n > 6) { ax->code[0] = 0; return; }
    snprintf(ax->code, sizeof ax->code, "%s%s%.*s%s", strstr(f, "#,") ? "#,##0" : "0", n ? "." : "", n, "000000000000000", pct ? "%" : "");
}
static int ax_text(const struct dec *d, char *t)
{
    struct val v;
    v.d = *d;
    v.t = VT_NUM;
    if (ax->code[0]) return nf_format(ax->code, &v, B->point, t, 60, 0);
    return dec_text(d, 6, B->point, t);
}
static void ax_set(const struct dec *lo, const struct dec *hi) { ax->lo = *lo; ax->span = *hi; dec_sub(&ax->span, lo); }
static void ax_near(struct dec *lo, struct dec *hi)     /* lines and points far from nothing have an axis of their own, others begin there */
{
    struct dec far = *hi, z = dec_of(0), six = dec_of(6);
    dec_sub(&far, lo);
    dec_mul(&far, &six);
    if (!lo->neg && lo->m && dec_cmp(&far, hi) > 0) *lo = z;
    if (hi->neg) { far = *lo; dec_sub(&far, hi); dec_mul(&far, &six); if (dec_cmp(&far, lo) < 0) *hi = z; }
}
static int ax_wide(const struct dec *lo, const struct dec *step, int nt)        /* its widest number */
{
    struct dec t = *lo;
    char s[128];
    int most = 0;
    for (int i = 0; i <= nt; i++, dec_add(&t, step)) { int q = tw(0, s, ax_text(&t, s)); if (q > most) most = q; }
    return most;
}

/* ================================================================ the chart */
static struct series *S;
static int ns, np, second;              /* series, points; the last series has an axis of its own */
static const u8 *cats;                  /* the labels */
/* a line's colour: the series' own, but the one over columns is the text's where there are hardly any (4 pens) */
static unsigned inkof(int i) { return second && i == ns - 1 && D->look[3].pat ? D->fg : D->look[i % CH_PENS].a; }
static void key_mark(int kind, int i, int x, int y, int w)      /* a series beside its name: a field, or a line and its mark */
{
    const struct chlook *k = &D->look[i % CH_PENS];
    int h = D->th * 2 / 3;
    if (kind == CH_LINE) {
        line(x, y + D->th / 2, x + w, y + D->th / 2, 2 * D->px, inkof(i));
        mark(i, x + w / 2, y + D->th / 2, inkof(i));
    } else if (kind == CH_POINTS) mark(i, x + w / 2, y + D->th / 2, k->a);
    else box(x, y + (D->th - h) / 2, w, h, k);
}
/* names in rows from y down (measure: only counted) -> the rows' height */
static int legend(int kind, const char (*nm)[64], int n, int x, int y, int w, int column, int measure)
{
    int sw = D->th * (kind == CH_LINE || second ? 5 : 3) / 3 * WIDE, gap = D->th / 3 * WIDE, rh = D->th + D->th / 3, at = 0, rows = 0;
    while (at < n) {
        int e = at, sum = 0;
        while (e < n) {                 /* as many beside each other as there is room for */
            int l = sw + gap + tw(0, nm[e], (int)strlen(nm[e])) + 3 * gap;
            if (l > w) l = w;
            if (e > at && (column || sum + l - 3 * gap > w)) break;
            sum += l;
            e++;
        }
        int px = column ? x : x + (w - sum + 3 * gap) / 2;
        for (; at < e; at++) {
            char t[64];
            strcpy(t, nm[at]);
            int m = cut(0, t, (int)strlen(t), w - sw - gap);
            if (!measure) {
                key_mark(second && at == n - 1 ? CH_LINE : kind, at, px, y + rows * rh, sw);
                D->text(D, 0, px + sw + gap, y + rows * rh, D->fg, t, m);
            }
            px += sw + gap + tw(0, t, m) + 3 * gap;
        }
        rows++;
    }
    return rows * rh;
}
static void pie(int x, int y, int w, int h, int with)
{
    struct dec v[SLICES], all = dec_of(0), hundred = dec_of(100), at, pi2 = dec_pi, two = dec_of(2);
    static char nm[SLICES][64];
    int n = 0, first = -1, gap = D->th / 2, i = 0;
    const struct cell *k = 0;
    struct along l;
    begin(&l, cats);
    for (int s = 0; s < ns && first < 0; s++) if (S[s].n) first = s;
    if (first < 0) return;
    for (; i < S[first].n; i++) {
        char t[64];
        int m = next(&l, &k) ? cell_text(k, t, 48) : 0;
        if (!S[first].has[i] || !S[first].v[i].m || S[first].v[i].neg) continue;        /* (nothing, or less: no slice) */
        if (n == SLICES) { dec_add(&v[n - 1], &S[first].v[i]); strcpy(nm[n - 1], "The rest"); }
        else { if (!m) snprintf(t, sizeof t, "%d", i + 1); v[n] = S[first].v[i]; strcpy(nm[n++], t); }
        dec_add(&all, &S[first].v[i]);
    }
    if (!n) return;
    for (i = 0; i < n; i++) {
        struct dec p = v[i];
        char t[24];
        dec_mul(&p, &hundred);
        dec_div(&p, &all);
        dec_round(&p, 0, 0);
        dec_text(&p, 3, B->point, t);
        snprintf(nm[i] + strlen(nm[i]), sizeof nm[i] - strlen(nm[i]), "  %.6s%%", t);
    }
    int lw = 0, lh = 0;
    if (with && 4 * w > 5 * h) {        /* the names at its right, or below it */
        for (i = 0; i < n; i++) { int q = tw(0, nm[i], (int)strlen(nm[i])); if (q > lw) lw = q; }
        lw += D->th * 4 / 3 * WIDE + gap;
        if (lw > w / 2) lw = w / 2;
        lh = legend(CH_PIE, (const char (*)[64])nm, n, 0, 0, lw, 1, 1);
        if (lh > h) lh = 0, lw = 0;
        else legend(CH_PIE, (const char (*)[64])nm, n, x + w - lw, y + (h - lh) / 2, lw, 1, 0);
        w -= lw ? lw + gap : 0;
        lh = 0;
    } else if (with) {
        lh = legend(CH_PIE, (const char (*)[64])nm, n, x, 0, w, 0, 1);
        if (lh > h / 2) lh = 0;
        else legend(CH_PIE, (const char (*)[64])nm, n, x, y + h - lh, w, 0, 0);
    }
    h -= lh ? lh + gap : 0;
    int r = (w / WIDE < h ? w / WIDE : h) / 2 - D->px, cx = x + w / 2, cy = y + h / 2, big = 1;
    if (r < 4 * D->px) return;
    if (!D->poly && r > 1000) r = 1000;
    while (r / big > 100) big++;
    dec_mul(&pi2, &two);
    at = dec_of(0);
    int dir[SLICES + 1][2];
    for (i = 0; i <= n; i++) {
        /* the slice's edge, and for a printed one, or one over a half, points between */
        struct dec f = at, u;
        int turn;
        if (i < n) dec_add(&at, &v[i]);
        dec_div(&f, &all);
        dec_mul(&f, &pi2);
        for (int q = 0; q < 2; q++) { u = f; if (q) dec_cos(&u); else dec_sin(&u); struct dec sc = dec_of(16384); dec_mul(&u, &sc); dec_round(&u, 0, 0); dec_toint(&u, &turn); dir[i][q] = q ? -turn : turn; }
        if (!i) continue;
        const struct chlook *look = &D->look[(i - 1) % CH_PENS];
        struct dec from = f, part = v[i - 1];
        dec_mul(&part, &pi2);
        dec_div(&part, &all);
        dec_sub(&from, &part);
        int deg = 0, m = 2, p[2 * 56], c = 0;
        struct dec half = dec_of(100);
        u = v[i - 1];
        dec_mul(&u, &half);
        dec_div(&u, &all);
        deg = dec_trunc(&u);
        if (!D->poly && deg < 50) { wedge(cx, cy, r, dir[i - 1], dir[i], look); continue; }
        if (D->poly) { m = 2 + deg / 2; p[c++] = cx; p[c++] = cy; }
        int last[2] = { dir[i - 1][0], dir[i - 1][1] };
        for (int j = 0; j <= m; j++) {
            struct dec g = part, jj = dec_of(j), mm = dec_of(m);
            int vec[2];
            dec_mul(&g, &jj);
            dec_div(&g, &mm);
            dec_add(&g, &from);
            for (int q = 0; q < 2; q++) { u = g; if (q) dec_cos(&u); else dec_sin(&u); struct dec sc = dec_of(16384); dec_mul(&u, &sc); dec_round(&u, 0, 0); dec_toint(&u, &turn); vec[q] = q ? -turn : turn; }
            if (D->poly) { p[c++] = cx + (int)((long long)r * vec[0] / 16384); p[c++] = cy + (int)((long long)r * vec[1] / 16384); }
            else if (j) wedge(cx, cy, r, last, vec, look);
            last[0] = vec[0];
            last[1] = vec[1];
        }
        if (D->poly) D->poly(D, p, c / 2, look->a);
    }
    if (n > 1) for (i = 0; i < n; i++)  /* the ground between them */
        line(cx, cy, cx + (int)((long long)(r + D->px) * WIDE * dir[i][0] / 16384), cy + (int)((long long)(r + D->px) * dir[i][1] / 16384), D->alpha || D->poly ? 2 * D->px : D->px, D->bg);
    if (D->alpha) rim(cx, cy, r);
}
/* points: the axis of their y is axes[0], nt steps from its lo, its numbers lab wide */
static void points(int x, int y, int w, int h, int lab, int nt, const struct dec *ystep)
{
    int gap = D->th / 3, side = gap * WIDE, px = D->px, any = 0, x0 = x + lab + side, y0 = y + D->th / 2, y1 = y + h - D->th - gap, xl = 0, xt = 0;
    struct dec lo = dec_of(0), hi = lo, step, t;
    const struct cell *k0 = 0;
    struct along l;
    char s[128];
    for (int i = 0; i < ns; i++)
        for (int k = 0; k < S[i].n; k++) {
            if (!S[i].has[k]) continue;
            const struct dec *v = &S[i].x[k];
            if (!any++) lo = hi = *v;
            else if (dec_cmp(v, &lo) < 0) lo = *v;
            else if (dec_cmp(v, &hi) > 0) hi = *v;
        }
    ax_near(&lo, &hi);
    for (int i = 0; i < ns && !k0; i++) { begin(&l, S[i].tok[1]); while (next(&l, &k0) && !(k0 && k0->v.t == VT_NUM)) k0 = 0; }
    ax = &axes[1];
    for (int want = 10; ; want = want > xt ? xt - 1 : want - 1) {       /* as many numbers as there is room for */
        struct dec a = lo, b = hi;
        if (want < 1 || !(xt = steps(&a, &b, want, &step))) return;
        ax_set(&a, &b);
        ax_format(k0 ? B->fmt[B->style[k0->style].fmt] : "General", &step);
        xl = ax_wide(&a, &step, xt);
        if (xt == 1 || (xl + 2 * side) * xt <= x + w - x0 - xl / 2) break;
    }
    int x1 = x + w - xl / 2, wide = x1 - x0, high = y1 - y0;
    if (wide < 4 * px || high < 4 * px) return;
    t = ax->lo;
    for (int i = 0; i <= xt; i++, dec_add(&t, &step)) {
        int p = x0 + pos(&t, wide), n = ax_text(&t, s), q = tw(0, s, n), at = p - q / 2 < x ? x : p - q / 2;
        fill(p, y0, px, high, t.m ? D->line : D->fg);
        if (at + q <= x + w + px) D->text(D, 0, at, y1 + gap, D->fg, s, n);
    }
    ax = axes;
    t = ax->lo;
    for (int i = 0; i <= nt; i++, dec_add(&t, ystep)) {
        int p = y1 - pos(&t, high), n = ax_text(&t, s), q = tw(0, s, n);
        fill(x0, p, wide, px, t.m ? D->line : D->fg);
        D->text(D, 0, x0 - side - q, p - D->th / 2, D->fg, s, n);
    }
    for (int i = 0; i < ns; i++)
        for (int k = 0, ox = -1, oy = -1; k < S[i].n; k++) {
            if (!S[i].has[k]) continue;
            ax = &axes[1];
            int qx = x0 + pos(&S[i].x[k], wide), qy;
            ax = axes;
            qy = y1 - pos(&S[i].v[k], high);
            if (qx != ox || qy != oy) mark(i, qx, qy, D->look[i % CH_PENS].a);
            ox = qx;
            oy = qy;
        }
}
static void plot(const struct chart *c, int x, int y, int w, int h)     /* columns, bars, lines, points and their axes */
{
    int bar = c->kind == CH_BAR, xy = c->kind == CH_POINTS, free = xy || c->kind == CH_LINE, pile = ch_stacks(c), nb = ns - second, px = D->px, gap = D->th / 3, side = gap * WIDE, any = 0;
    struct dec lo = dec_of(0), hi = lo, step, t;
    char s[128];
    if (!np) return;
    for (int k = 0; pile && k < np; k++) {      /* (piled up: what is above zero and what is below, each by itself) */
        struct dec e[2] = { dec_of(0), dec_of(0) };
        for (int i = 0; i < nb; i++) if (k < S[i].n && S[i].has[k]) { any = 1; dec_add(&e[S[i].v[k].neg], &S[i].v[k]); }
        if (dec_cmp(&e[1], &lo) < 0) lo = e[1];
        if (dec_cmp(&e[0], &hi) > 0) hi = e[0];
    }
    for (int i = 0; i < nb && !pile; i++)
        for (int k = 0; k < S[i].n; k++) {
            if (!S[i].has[k]) continue;
            const struct dec *v = &S[i].v[k];
            if (!any++ && free) { lo = hi = *v; continue; }
            if (dec_cmp(v, &lo) < 0) lo = *v;
            if (dec_cmp(v, &hi) > 0) hi = *v;
        }
    if (!any && second) hi = dec_of(1);
    else if (!any) return;
    if (free) ax_near(&lo, &hi);
    ax = axes;
    int len = bar ? w : h, nt = steps(&lo, &hi, bar ? len / (5 * D->th) : len / (2 * D->th) > 10 ? 10 : len / (2 * D->th), &step), lab = 0, clab = 0;
    if (!nt) return;
    ax_set(&lo, &hi);
    const struct cell *k0 = 0;
    struct along l;
    for (int i = 0; i < nb && !k0; i++) { begin(&l, S[i].tok[2]); while (next(&l, &k0) && !(k0 && k0->v.t == VT_NUM)) k0 = 0; }
    ax_format(k0 ? B->fmt[B->style[k0->style].fmt] : "General", &step);
    for (int again = 0; ; again++) {
        lab = ax_wide(&lo, &step, nt);
        if (!bar || again || (lab + 2 * side) * nt <= len * 2 / 3) break;
        if (!(nt = steps(&lo, &hi, len * 2 / 3 / (lab + 2 * side), &step))) return;       /* (numbers too wide to stand beside each other so close) */
        ax_set(&lo, &hi);
    }
    if (xy) { points(x, y, w, h, lab, nt, &step); return; }
    int nt2 = 0, lab2 = 0;
    struct dec lo2 = dec_of(0), hi2 = lo2, step2;
    if (second) {                       /* the last series' axis, to the right */
        const struct series *q = &S[nb];
        any = 0;
        for (int k = 0; k < q->n; k++) {
            if (!q->has[k]) continue;
            if (!any++) lo2 = hi2 = q->v[k];
            else if (dec_cmp(&q->v[k], &lo2) < 0) lo2 = q->v[k];
            else if (dec_cmp(&q->v[k], &hi2) > 0) hi2 = q->v[k];
        }
        ax_near(&lo2, &hi2);
        if (!(nt2 = steps(&lo2, &hi2, len / (2 * D->th) > 10 ? 10 : len / (2 * D->th), &step2))) return;
        ax = &axes[1];
        ax_set(&lo2, &hi2);
        k0 = 0;
        begin(&l, q->tok[2]);
        while (next(&l, &k0) && !(k0 && k0->v.t == VT_NUM)) k0 = 0;
        ax_format(k0 ? B->fmt[B->style[k0->style].fmt] : "General", &step2);
        lab2 = ax_wide(&lo2, &step2, nt2) + side;
        ax = axes;
    }
    /* the labels of the points: how wide the widest is */
    const struct cell *k = 0;
    int texts = 0;
    begin(&l, cats);
    for (int i = 0; i < np; i++) {
        int n = next(&l, &k) ? cell_text(k, s, sizeof s) : cats[0] == OP_MISS ? snprintf(s, sizeof s, "%d", i + 1) : 0, q = tw(0, s, n);
        if (q > clab) clab = q;
        texts |= k && k->v.t == VT_STR;
    }
    if (bar && clab > w / 3) clab = w / 3;
    int x0 = x + (bar ? clab : lab) + side, x1 = x + w - (bar ? lab / 2 : lab2), y0 = y + (bar ? 0 : D->th / 2), y1 = y + h - D->th - gap;
    if (x1 - x0 < 4 * px || y1 - y0 < 4 * px) return;
    len = bar ? x1 - x0 : y1 - y0;
    /* the lines across and their numbers */
    t = lo;
    for (int i = 0; i <= nt; i++, dec_add(&t, &step)) {
        int p = pos(&t, len), n = ax_text(&t, s), q = tw(0, s, n);
        unsigned col = t.m ? D->line : D->fg;
        if (bar) { fill(x0 + p, y0, px, y1 - y0, col); D->text(D, 0, x0 + p - q / 2, y1 + gap, D->fg, s, n); }
        else { fill(x0, y1 - p, x1 - x0, px, col); D->text(D, 0, x0 - side - q, y1 - p - D->th / 2, D->fg, s, n); }
    }
    if (second) {
        ax = &axes[1];
        t = lo2;
        for (int i = 0; i <= nt2; i++, dec_add(&t, &step2)) {
            int p = y1 - pos(&t, len), n = ax_text(&t, s);
            fill(x1, p, side / 2, px, D->fg);
            D->text(D, 0, x1 + side, p - D->th / 2, D->fg, s, n);
        }
        fill(x1, y0, px, y1 - y0 + px, D->fg);
        ax = axes;
    }
    struct dec z = dec_of(0);
    int zero = pos(&z, len), room = bar ? y1 - y0 : x1 - x0;
#define SLOT(i) ((bar ? y0 : x0) + room / np * (i) + room % np * (i) / np)
    /* the points' labels: all of them, cut when they are few texts, else every second, third ... */
    int slot = room / np, every = 1;
    if (bar) { while (every * slot < D->th && every < np) every++; }
    else if (clab + side > slot && !(texts && np <= 12 && slot > 3 * D->th / 2)) every = slot ? (clab + side + slot - 1) / slot : np;
    if (every < 1) every = 1;
    if (!slot && room) every = np / (room / (bar ? D->th : clab + side + 1) + 1) + 1;
    begin(&l, cats);
    for (int i = 0; i < np; i++) {
        int n = next(&l, &k) ? cell_text(k, s, 80) : cats[0] == OP_MISS ? snprintf(s, sizeof s, "%d", i + 1) : 0, mid = (SLOT(i) + SLOT(i + 1)) / 2;
        if (i % every || !n) continue;
        n = cut(0, s, n, bar ? clab : every > 1 ? clab : slot - gap / 2);
        int q = tw(0, s, n);
        if (bar) D->text(D, 0, x0 - side - q, mid - D->th / 2, D->fg, s, n);
        else if (mid + q / 2 <= x + w + px) D->text(D, 0, mid - q / 2 < x ? x : mid - q / 2, y1 + gap, D->fg, s, n);
    }
    for (int p = 0; p < np && c->kind != CH_LINE; p++) {
        int a = SLOT(p), full = SLOT(p + 1) - a, edge = full / 8, bw = (full - 2 * edge) / (pile ? 1 : nb), sp = bw >= 5 * px ? px : 0;
        struct dec e[2] = { z, z };
        if (bw < px) { bw = px; edge = 0; }
        for (int i = 0; i < nb; i++) {
            if (p >= S[i].n || !S[i].has[p]) continue;
            int neg = S[i].v[p].neg, base = zero;
            if (pile) { base = pos(&e[neg], len); dec_add(&e[neg], &S[i].v[p]); }
            int v = pos(pile ? &e[neg] : &S[i].v[p], len), from = v < base ? v : base, to = v < base ? base : v, at = a + edge + (pile ? 0 : i * bw);
            if (at >= SLOT(p + 1) && full) break;
            if (bar) box(x0 + from, at, to - from, bw - sp, &D->look[i % CH_PENS]);
            else box(at, y1 - to, bw - sp, to - from, &D->look[i % CH_PENS]);
        }
    }
    if (bar) fill(x0 + zero, y0, px, y1 - y0, D->fg);
    else if (c->kind != CH_LINE) fill(x0, y1 - zero, x1 - x0, px, D->fg);
    for (int i = c->kind == CH_LINE ? 0 : nb; i < ns; i++) {
        unsigned ink = inkof(i);
        int over = c->kind != CH_LINE;  /* (a line over columns has the ground at its sides) */
        if (i >= nb) ax = &axes[1];
        int ox = 0, oy = 0, on = 0, apart = slot ? (3 * D->th / 2 + slot - 1) / slot : np / (room / D->th + 1) + 1;
        for (int mk = -over; mk < 2; mk++, on = 0)          /* the line, then its marks over it */
            for (int p = 0; p < S[i].n; p++) {
                if (!S[i].has[p]) { on = 0; continue; }
                int qx = (SLOT(p) + SLOT(p + 1)) / 2, qy = y1 - pos(&S[i].v[p], len);
                if (mk > 0) { if ((p + i * apart / (ns + 1)) % apart == 0 || S[i].n <= 1) mark(i, qx, qy, ink); }
                else if (on && (qx != ox || qy != oy)) line(ox, oy, qx, qy, mk ? 4 * px : 2 * px, mk ? D->bg : ink);
                ox = qx;
                oy = qy;
                on = 1;
            }
    }
    ax = axes;
}
static void draw(const struct book *b, int sh, const struct chart *c, struct chdraw *d, int x, int y, int w, int h)
{
    static char nm[CH_SERIES][64];
    int px = d->px, pad = d->th / 2, n, i;
    lies = c->kind == CH_BAR;
    D = d;
    B = b;
    own = sh;
    fill(x, y, w, h, d->bg);
    fill(x, y, w, px, d->line);
    fill(x, y + h - px, w, px, d->line);
    fill(x, y, px, h, d->line);
    fill(x + w - px, y, px, h, d->line);
    if (w < 6 * d->th || h < 4 * d->th) return;
    x += pad, y += pad, w -= 2 * pad, h -= 2 * pad;
    if (c->tlen) {
        char t[256];
        strcpy(t, ch_title(c));
        n = cut(1, t, c->tlen, w);
        d->text(d, 1, x + (w - tw(1, t, n)) / 2, y, d->fg, t, n);
        y += d->th + pad;
        h -= d->th + pad;
    }
    ns = c->nser;
    np = 0;
    second = ch_second(c);
    S = calloc((size_t)ns, sizeof *S);
    int bad = !S;
    for (i = 0; i < ns && !bad; i++) {
        const struct cell *k;
        struct along l;
        int most;
        ch_ser(c, i, S[i].tok);
        begin(&l, S[i].tok[2]);
        if (!l.on) continue;
        int rows, cols;
        bk_extent(b, l.a.sh, &rows, &cols);     /* (whole columns: as far as they are used) */
        if (l.a.r1 >= rows) l.a.r1 = rows - 1;
        if (l.a.c1 >= cols) l.a.c1 = cols - 1;
        if (l.a.r1 < l.a.r0 || l.a.c1 < l.a.c0) continue;
        most = l.a.r1 - l.a.r0 + 1 > MOSTN / (l.a.c1 - l.a.c0 + 1) ? MOSTN : (l.a.r1 - l.a.r0 + 1) * (l.a.c1 - l.a.c0 + 1);
        S[i].v = malloc((size_t)most * sizeof *S[i].v);
        S[i].has = malloc((size_t)most);
        if (!S[i].v || !S[i].has) { bad = 1; break; }
        for (; S[i].n < most && next(&l, &k); S[i].n++)
            if ((S[i].has[S[i].n] = k && k->v.t == VT_NUM)) S[i].v[S[i].n] = k->v.d;
        if (S[i].n > np) np = S[i].n;
        if (c->kind != CH_POINTS) continue;
        if (!(S[i].x = malloc((size_t)most * sizeof *S[i].x))) { bad = 1; break; }
        for (int any = 0, two = 0; two < 2; two++) {    /* a point without an x is none; no x at all: 1, 2, 3 .. */
            begin(&l, S[i].tok[1]);
            for (int q = 0; q < S[i].n; q++) {
                int is = next(&l, &k) && k && k->v.t == VT_NUM;
                if (!two) any |= is;
                else if (is) S[i].x[q] = k->v.d;
                else if (any) S[i].has[q] = 0;
                else S[i].x[q] = dec_of(q + 1);
            }
        }
    }
    static const u8 none = OP_MISS;
    cats = bad || !ns ? &none : S[0].tok[1];
    if (!bad && c->kind == CH_PIE) pie(x, y, w, h, c->flags & CF_LEGEND);
    else if (!bad) {
        int lh = 0;
        if (c->flags & CF_LEGEND) {
            for (i = 0; i < ns; i++) name_of(S[i].tok[0], i, nm[i], sizeof nm[i]);
            lh = legend(c->kind, (const char (*)[64])nm, ns, x, 0, w, 0, 1);
            if (lh > h / 3) lh = 0;
            else legend(c->kind, (const char (*)[64])nm, ns, x, y + h - lh, w, 0, 0);
        }
        plot(c, x, y, w, h - lh - (lh ? pad / 2 : 0));
    }
    const char *say = bad ? "Not enough memory" : !np ? "No numbers" : 0;
    if (say) { n = (int)strlen(say); d->text(d, 0, x + (w - tw(0, say, n)) / 2, y + h / 2 - d->th, d->fg, say, n); }
    for (i = 0; S && i < ns; i++) { free(S[i].v); free(S[i].x); free(S[i].has); }
    free(S);
    S = 0;
}

/* ================================================================ on a screen */
static void s_fill(struct chdraw *d, int x, int y, int w, int h, unsigned c)
{
    if (zt_rgb) dpy_rfill(d->win, x, y, w, h, c);
    else if (c & CH_PEN && c < CH_PEN + 256) dpy_fill(d->win, x, y, w, h, (int)(c & 255));
    else zt_fill(d->win, x, y, w, h, c & 0xFFFFFF);
}
static void s_text(struct chdraw *d, int bold, int x, int y, unsigned c, const char *s, int n) { zt_text(d->win, bold ? ZF_BOLD : ZF_SMALL, x, y, c & 0xFFFFFF, -1, s, n); }
static int s_textw(struct chdraw *d, int bold, const char *s, int n) { (void)d; return zt_textw(bold ? ZF_BOLD : ZF_SMALL, s, n); }
static struct chdraw scr;
static int ready;
static int light(unsigned c) { return (int)(2 * (c >> 16 & 255) + 5 * (c >> 8 & 255) + (c & 255)) / 8; }
static int apart(unsigned a, unsigned b)        /* how unlike two colours are */
{
    int r = (int)(a >> 16 & 255) - (int)(b >> 16 & 255), g = (int)(a >> 8 & 255) - (int)(b >> 8 & 255), q = (int)(a & 255) - (int)(b & 255);
    return 3 * r * r + 5 * g * g + 2 * q * q;
}
static void theme(void) { ready = 0; }
static void look_up(void)
{
    unsigned bg = zt_th.col[ZC_FIELD], fg = zt_th.col[ZC_FIELD_TEXT];
    int dark = light(bg) < 110;
    scr = (struct chdraw){ s_fill, 0, s_text, s_textw, zt_font[ZF_SMALL].height, 1, 0, fg | OPAQUE, bg | OPAQUE, zt_th.col[ZC_BORDER] | OPAQUE, { { 0, 0, 0 } }, 0, dpy_w > 2 * dpy_h ? 2 : 1 };
    ready = 1;
    if (zt_rgb) {
        scr.alpha = (zt_caps.flags & DPYCAP_ALPHA) != 0;
        for (int i = 0; i < CH_PENS; i++) scr.look[i] = (struct chlook){ HUE(dark, i & 7) | OPAQUE, bg | OPAQUE, (u8)(i >> 3) };
        return;
    }
    /* few pens: each hue's nearest one while it is near enough and nobody has it, then the ones left that stand out; then
     * all of them again with the ground's lines in them */
    int n = dpy_depth && dpy_depth < 4 ? 1 << dpy_depth : 16, near = 0, k = 0;
    unsigned used = 0;
    u8 pen[16];
    for (int i = 1; i < n; i++) if (apart(zt_th.classic[i], bg) < apart(zt_th.classic[near], bg)) near = i;
    for (int i = 0; i < n; i++) if (apart(zt_th.classic[i], zt_th.classic[near]) < 9000) used |= 1u << i;      /* (too like the ground) */
    for (int pass = 0; pass < 2; pass++)
        for (int h = 0; h < (pass ? n : 8); h++) {
            int best = -1;
            for (int i = 0; i < n; i++)
                if (!(used >> i & 1) && (best < 0 || (!pass && apart(zt_th.classic[i], HUE(dark, h)) < apart(zt_th.classic[best], HUE(dark, h))))) best = i;
            if (best < 0 || (!pass && apart(zt_th.classic[best], HUE(dark, h)) > 60000)) continue;
            for (int i = 0; i < n; i++) if (apart(zt_th.classic[i], zt_th.classic[best]) < 6000) used |= 1u << i;      /* (and what looks the same) */
            pen[k++] = (u8)best;
        }
    if (!k) pen[k++] = (u8)!near;
    for (int i = 0; i < CH_PENS; i++) scr.look[i] = (struct chlook){ CH_PEN | pen[i % k], CH_PEN | (unsigned)near, (u8)(i / k % 3) };
}
static void screen(const struct book *b, int sh, const struct chart *c, int win, int x, int y, int w, int h)
{
    if (!ready) look_up();
    scr.win = win;
    draw(b, sh, c, &scr, x, y, w, h);
}
static const struct chartpart part = { draw, screen, theme, chart_open, chart_press, chart_drag, chart_key };
const struct chartpart *office_chart_start(void);
const struct chartpart *office_chart_start(void) { return &part; }
