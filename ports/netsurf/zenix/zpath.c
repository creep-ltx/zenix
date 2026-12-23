/* SPDX-License-Identifier: GPL-2.0-only */
/* SVG paths filled and stroked as spans of coverage (round 14, docs/d94-render.md section 25). Round 13's plotter
 * filled each sub-path on its own as a polygon of at most 64 corners (a longer one was cut short: a letter of
 * Wikipedia's wordmark came out as a fragment, its holes filled), curves in 8 straight steps, whole pixels only.
 * Here a whole path is one shape:
 *  - every point through the matrix once (the only floats), then whole numbers in 1/256 pixel;
 *  - curves split in halves until each piece is within 1/5 pixel of straight (an S's tight bend gets more pieces than
 *    a long gentle arc);
 *  - the edges of all its sub-paths in one table, cut to the clip (an edge left or right of it stands in as an upright
 *    edge on the clip's side: the winding inside stays right);
 *  - four samples down each pixel row, each edge's crossing exact across: the nonzero or even-odd rule decides what is
 *    inside (holes in letters), the covered part of each pixel summed in 1/1024;
 *  - each row given out as runs of equal coverage: whole runs as one fill, the edges' pixels in 16 steps (ZPATH_AA,
 *    when the server blends: the plotter's alpha), else a pixel half covered is drawn.
 * Strokes are filled too: each straight piece a band of the width, a round join (an octagon) at each corner and at
 * the open ends with ZPATH_ROUND (stroke-linecap: round; SVG's butt by default; joins are round where SVG's default
 * is mitred: close at a line's widths), all one way round so that nonzero joins them into one shape. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "zpath.h"

enum { P_MOVE, P_CLOSE, P_LINE, P_BEZIER };     /* (NetSurf's enum path_command, plotters.h) */

#define FLAT  51                        /* a curve's piece within 51/256 pixel of straight (3/4 of the second difference) */
#define CMAX  (16000 * 256)             /* points held within 16,000 pixels of the origin (nothing real lies further) */

struct edge {
    int32_t s0, s1;                     /* the sample rows it crosses: s0 .. s1 - 1 (row y's: 4y .. 4y + 3) */
    int32_t x, dx;                      /* where it crosses the current sample (1/65536 pixel) and the step a sample */
    int32_t dir;                        /* +1 down, -1 up */
};
static struct edge *E;
static int ne, ecap;
static int bad;                         /* out of memory or too many edges */
static int32_t *cov;                    /* a row's coverage (1/1024 of a pixel) and the whole-pixel runs' steps */
static int covcap;
static int XL, XR, YT, YB;              /* the clip in pixels */

void zpath_release(void)
{
    free(E);
    E = 0;
    ne = ecap = 0;
    free(cov);
    cov = 0;
    covcap = 0;
}

static void push(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int dir)
{
    /* the samples sit at 1/8, 3/8, 5/8, 7/8 of each row: sample s at (s * 64 + 32) / 256 */
    int32_t s0 = (y0 - 32 + 63) >> 6, s1 = (y1 - 32 + 63) >> 6;
    if (s0 >= s1 || bad)
        return;
    if (ne == ecap) {
        if (ecap >= ZPATH_EDGES) { bad = 1; return; }
        int nc = ecap ? ecap * 2 : 256;
        struct edge *n = realloc(E, (size_t)nc * sizeof *E);
        if (!n) { bad = 1; return; }
        E = n;
        ecap = nc;
    }
    struct edge *e = &E[ne++];
    int64_t dy = y1 - y0, ddx = (int64_t)(x1 - x0);
    e->s0 = s0;
    e->s1 = s1;
    e->x = (int32_t)(((int64_t)x0 << 8) + (((int64_t)(s0 * 64 + 32 - y0) * ddx) << 8) / dy);
    int64_t st = (ddx << 14) / dy;
    e->dx = st > 0x7FFFFFFF ? 0x7FFFFFFF : st < -0x7FFFFFFF ? -0x7FFFFFFF : (int32_t)st;
    e->dir = dir;
}

/* an edge from (ax, ay) to (bx, by), 1/256 pixel: cut to the clip's rows; its parts left or right of the clip upright
 * on that side */
static void edge(int32_t ax, int32_t ay, int32_t bx, int32_t by)
{
    int dir = 1;
    if (ay == by)
        return;
    if (ay > by) {
        int32_t t = ax; ax = bx; bx = t;
        t = ay; ay = by; by = t;
        dir = -1;
    }
    int32_t yt = YT * 256, yb = YB * 256, xl = XL * 256, xr = XR * 256;
    if (by <= yt || ay >= yb)
        return;
    int64_t ex = bx - ax, ey = by - ay;
    int32_t oax = ax, oay = ay;
    if (ay < yt) { ax = (int32_t)(oax + ex * (yt - oay) / ey); ay = yt; }
    if (by > yb) { bx = (int32_t)(oax + ex * (yb - oay) / ey); by = yb; }
    if (ay >= by)
        return;
    /* the points where it crosses the clip's sides, in order down */
    int32_t px[4], py[4];
    int k = 0;
    px[k] = ax; py[k++] = ay;
    int32_t lo = ax < bx ? ax : bx, hi = ax < bx ? bx : ax;
    int32_t c[2];
    int nc = 0;
    if (xl > lo && xl < hi) c[nc++] = xl;
    if (xr > lo && xr < hi) c[nc++] = xr;
    if (nc == 2 && ax > bx) { int32_t t = c[0]; c[0] = c[1]; c[1] = t; }   /* (going left: the right side first) */
    for (int i = 0; i < nc; i++) {
        px[k] = c[i];
        py[k++] = (int32_t)(oay + (int64_t)(c[i] - oax) * ey / ex);
    }
    px[k] = bx; py[k++] = by;
    for (int i = 0; i + 1 < k; i++) {
        int32_t x0 = px[i], x1 = px[i + 1], mid = (int32_t)(((int64_t)x0 + x1) / 2);
        if (mid <= xl) x0 = x1 = xl;
        else if (mid >= xr) x0 = x1 = xr;
        push(x0, py[i], x1, py[i + 1], dir);
    }
}

/* ---- the outline: a polyline's points, kept for strokes, or straight into the edges for fills ---- */
static int stroking;
static int32_t hw;                      /* a stroke's half width (1/256 pixel) */
static int32_t sx, sy, lx, ly;          /* the sub-path's start, the last point */
static int have;                        /* a sub-path has begun */
static int npts;                        /* its points so far */
static int roundends;                   /* ZPATH_ROUND */

static int64_t isqrt64(int64_t v)
{
    if (v <= 0)
        return 0;
    uint64_t r = 0, b = (uint64_t)1 << 62, x = (uint64_t)v;
    while (b > x) b >>= 2;
    while (b) {
        if (x >= r + b) { x -= r + b; r = (r >> 1) + b; }
        else r >>= 1;
        b >>= 2;
    }
    return (int64_t)r;
}

/* a polygon whose winding is turned to +1 (strokes: each piece the same way round, so nonzero joins them) */
static void poly_pos(const int32_t *q, int n)
{
    int64_t a = 0;
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        a += (int64_t)q[2 * i] * q[2 * j + 1] - (int64_t)q[2 * j] * q[2 * i + 1];
    }
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        if (a >= 0)
            edge(q[2 * i], q[2 * i + 1], q[2 * j], q[2 * j + 1]);
        else
            edge(q[2 * j], q[2 * j + 1], q[2 * i], q[2 * i + 1]);
    }
}

/* cos and sin of 0, 45, ... 315 degrees, times 1024 */
static const short oct[16] = { 1024, 0, 724, 724, 0, 1024, -724, 724, -1024, 0, -724, -724, 0, -1024, 724, -724 };
static void cap(int32_t x, int32_t y)
{
    if (hw < 96)                        /* (under 3/4 pixel wide: the bands meet well enough) */
        return;
    int32_t q[16];
    int32_t r = hw + hw / 12;           /* (the octagon's sides outside the circle on average) */
    for (int i = 0; i < 8; i++) {
        q[2 * i] = x + (int32_t)((int64_t)r * oct[2 * i] / 1024);
        q[2 * i + 1] = y + (int32_t)((int64_t)r * oct[2 * i + 1] / 1024);
    }
    poly_pos(q, 8);
}

static void band(int32_t ax, int32_t ay, int32_t bx, int32_t by)
{
    int64_t dx = bx - ax, dy = by - ay, len = isqrt64(dx * dx + dy * dy);
    if (len == 0)
        return;
    int32_t nx = (int32_t)(-dy * hw / len), ny = (int32_t)(dx * hw / len);
    int32_t q[8] = { ax + nx, ay + ny, bx + nx, by + ny, bx - nx, by - ny, ax - nx, ay - ny };
    poly_pos(q, 4);
}

static void seg(int32_t x, int32_t y)
{
    if (stroking) {
        if (npts >= 2)                  /* (a corner: the join) */
            cap(lx, ly);
        band(lx, ly, x, y);
    } else
        edge(lx, ly, x, y);
    lx = x;
    ly = y;
    npts++;
}

static void close_sub(int stroke_close)
{
    if (!have)
        return;
    if (!stroking || stroke_close) {
        if (lx != sx || ly != sy)
            seg(sx, sy);
        if (stroking)                   /* (the join where it closes) */
            cap(sx, sy);
    } else if (roundends)
        cap(lx, ly);
    have = 0;
}

static void move(int32_t x, int32_t y)
{
    close_sub(0);
    sx = lx = x;
    sy = ly = y;
    have = 1;
    npts = 1;
    if (stroking && roundends)
        cap(x, y);
}

static void curve(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, int32_t x3, int32_t y3,
                  int depth)
{
    int32_t d1x = x0 - 2 * x1 + x2, d1y = y0 - 2 * y1 + y2, d2x = x1 - 2 * x2 + x3, d2y = y1 - 2 * y2 + y3;
    int32_t m = d1x < 0 ? -d1x : d1x, t;
    if ((t = d1y < 0 ? -d1y : d1y) > m) m = t;
    if ((t = d2x < 0 ? -d2x : d2x) > m) m = t;
    if ((t = d2y < 0 ? -d2y : d2y) > m) m = t;
    if (depth >= 10 || m * 3 <= FLAT * 4) {
        seg(x3, y3);
        return;
    }
    int32_t ax = (x0 + x1) >> 1, ay = (y0 + y1) >> 1, bx = (x1 + x2) >> 1, by = (y1 + y2) >> 1;
    int32_t cx = (x2 + x3) >> 1, cy = (y2 + y3) >> 1, dx = (ax + bx) >> 1, dy = (ay + by) >> 1;
    int32_t ex = (bx + cx) >> 1, ey = (by + cy) >> 1, fx = (dx + ex) >> 1, fy = (dy + ey) >> 1;
    curve(x0, y0, ax, ay, dx, dy, fx, fy, depth + 1);
    curve(fx, fy, ex, ey, cx, cy, x3, y3, depth + 1);
}

static int32_t fix(float v)
{
    v *= 256.0f;
    return v > (float)CMAX ? CMAX : v < -(float)CMAX ? -CMAX : (int32_t)v;
}

static int cmp_s0(const void *a, const void *b)
{
    int32_t x = ((const struct edge *)a)->s0, y = ((const struct edge *)b)->s0;
    return x < y ? -1 : x > y;
}

/* one pixel row's coverage out as runs (cov: the partial pixels, cov + W + 2: the whole runs' steps) */
static void row_out(int y, int lo, int hi, int flags, zpath_out out, void *u)
{
    int W = XR - XL;
    int32_t *pc = cov, *pd = cov + W + 2, acc = 0;
    int rq = 0, rx = 0;
    if (hi > W) hi = W;
    for (int x = lo; x <= hi; x++) {
        int q = 0;
        if (x < hi) {
            acc += pd[x];
            int32_t c = pc[x] + acc;
            pc[x] = pd[x] = 0;
            if (flags & ZPATH_AA)
                q = c <= 0 ? 0 : c >= 1024 ? 16 : (int)((c + 32) >> 6);
            else
                q = c >= 512 ? 16 : 0;
        } else {
            pc[x] = pd[x] = 0;
            if (x + 1 < W + 2) pd[x + 1] = 0;
        }
        if (q != rq || x == hi) {
            if (rq)
                out(u, XL + rx, y, XL + x, rq == 16 ? 256u : (unsigned)rq * 16u);
            rq = q;
            rx = x;
        }
    }
}

int zpath_draw(const float *p, unsigned n, const float t[6], float width, int flags, const int clip[4],
               zpath_out out, void *u)
{
    XL = clip[0]; YT = clip[1]; XR = clip[2]; YB = clip[3];
    if (XR <= XL || YB <= YT || n < 3)
        return 0;
    ne = 0;
    bad = 0;
    stroking = width > 0;
    roundends = (flags & ZPATH_ROUND) != 0;
    if (stroking)
        flags &= ~ZPATH_EVENODD;        /* (the bands and caps overlap: nonzero joins them) */
    if (stroking) {                     /* (the width in the path's units: scaled as the matrix scales areas) */
        float det = t[0] * t[3] - t[1] * t[2];
        if (det < 0) det = -det;
        int64_t sc = isqrt64((int64_t)(det * 65536.0f));    /* (the scale in 1/256) */
        hw = (int32_t)((int64_t)(width * 128.0f + 0.5f) * sc / 256);
    } else
        hw = 0;
    if (stroking && hw < 32)
        hw = 32;                        /* (at least 1/4 pixel wide: a hairline still shows, faintly) */
    have = 0;
#define PX(i) fix(t[0] * p[i] + t[2] * p[(i) + 1] + t[4])
#define PY(i) fix(t[1] * p[i] + t[3] * p[(i) + 1] + t[5])
    for (unsigned i = 0; i < n;) {
        int op = (int)p[i];
        if (op == P_MOVE && i + 2 < n) {
            move(PX(i + 1), PY(i + 1));
            i += 3;
        } else if (op == P_LINE && i + 2 < n) {
            if (!have) move(lx, ly);
            seg(PX(i + 1), PY(i + 1));
            i += 3;
        } else if (op == P_BEZIER && i + 6 < n) {
            if (!have) move(lx, ly);
            curve(lx, ly, PX(i + 1), PY(i + 1), PX(i + 3), PY(i + 3), PX(i + 5), PY(i + 5), 0);
            i += 7;
        } else if (op == P_CLOSE) {
            close_sub(1);
            lx = sx;
            ly = sy;
            i += 1;
        } else
            break;                      /* (a damaged path: what came before is drawn) */
    }
    close_sub(0);
#undef PX
#undef PY
    if (bad) {
        ne = 0;
        return -1;
    }
    if (!ne)
        return 0;
    int W = XR - XL;
    if (covcap < 2 * (W + 2)) {
        int32_t *c = realloc(cov, (size_t)(2 * (W + 2)) * sizeof *cov);
        if (!c) { ne = 0; return -1; }
        cov = c;
        covcap = 2 * (W + 2);
        memset(cov, 0, (size_t)covcap * sizeof *cov);
    }
    qsort(E, (size_t)ne, sizeof *E, cmp_s0);
    /* the active edges: E[0 .. na - 1] (taken from the sorted rest as their first sample comes) */
    int na = 0, next = 0;
    int32_t smax = 0;
    for (int i = 0; i < ne; i++)
        if (E[i].s1 > smax) smax = E[i].s1;
    struct edge **act = 0;
    int acap = 0;
    int32_t *xw = 0;
    int lo = W, hi = 0, row = E[0].s0 >> 2, ret = 0;
    for (int32_t s = E[0].s0; s < smax; s++) {
        if ((s >> 2) != row) {
            if (hi > lo)
                row_out(row, lo, hi, flags, out, u);
            lo = W;
            hi = 0;
            row = s >> 2;
            if (!na && next < ne && E[next].s0 > s) {   /* (a gap between shapes: on to the next one's row) */
                s = E[next].s0;
                row = s >> 2;
            }
        }
        while (next < ne && E[next].s0 <= s) {
            if (na == acap) {
                int nc = acap ? acap * 2 : 64;
                struct edge **a = realloc(act, (size_t)nc * sizeof *act);
                int32_t *w = realloc(xw, (size_t)nc * 2 * sizeof *xw);
                if (a) act = a;
                if (w) xw = w;
                if (!a || !w) { ret = -1; goto done; }
                acap = nc;
            }
            act[na++] = &E[next++];
        }
        int k = 0;
        for (int i = 0; i < na;) {
            if (act[i]->s1 <= s) { act[i] = act[--na]; continue; }
            /* the crossing (1/256 pixel from the clip's left) and its way, sorted in by insertion */
            int32_t x = (act[i]->x >> 8) - XL * 256, d = act[i]->dir;
            int j = k++;
            while (j > 0 && xw[2 * (j - 1)] > x) {
                xw[2 * j] = xw[2 * (j - 1)];
                xw[2 * j + 1] = xw[2 * (j - 1) + 1];
                j--;
            }
            xw[2 * j] = x;
            xw[2 * j + 1] = d;
            act[i]->x += act[i]->dx;
            i++;
        }
        int32_t w = 0, *pc = cov, *pd = cov + W + 2;
        for (int i = 0; i + 1 < k; i++) {
            w += xw[2 * i + 1];
            if ((flags & ZPATH_EVENODD) ? !(w & 1) : !w)
                continue;
            int32_t a = xw[2 * i], b = xw[2 * (i + 1)];
            if (a < 0) a = 0;
            if (b > W * 256) b = W * 256;
            if (b <= a)
                continue;
            int pa = a >> 8, pb = b >> 8;
            if (pa == pb)
                pc[pa] += b - a;
            else {
                pc[pa] += 256 - (a & 255);
                pd[pa + 1] += 256;
                pd[pb] -= 256;
                pc[pb] += b & 255;
            }
            if (pa < lo) lo = pa;
            if (pb + 1 > hi) hi = pb + 1;
        }
    }
    if (hi > lo)
        row_out(row, lo, hi, flags, out, u);
done:
    if (ret)                            /* (a row left half summed: cleared for the next path) */
        memset(cov, 0, (size_t)covcap * sizeof *cov);
    free(act);
    free(xw);
    if (ecap > 4096 || covcap > 4 * 4096)   /* (a big table not kept: the next small path makes its own) */
        zpath_release();
    ne = 0;
    return ret;
}
