/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith's picture library: the box reducer (display/img/img.h). A picture made smaller is the average of the area
 * each new pixel covers (no pixel dropped, so fine lines and a photo's grain survive), made larger by a whole step by
 * repeating pixels (an Amiga picture's tall hires pixels made square), by a step that is not whole linearly between
 * the pixels' centres (D73); premultiplied on the way (no colour bleeds out of clear pixels). Weights are 8-bit
 * fractions that add up to exactly 256 for every pixel made (a white picture stays white), so the sums fit 16 bits
 * across and the work is 16 x 16 multiplies (a 68020's fast ones). Only the part asked for is computed
 * (a tile of a large picture). No system calls. */
#include "img.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
#define HOT __attribute__((optimize("O2")))
#define M16(a, b) ((int)(short)(a) * (int)(short)(b))      /* (a 16 x 16 multiply: a 68020's fast one) */

static void zero(void *d, u32 n) { u8 *q = d; while (n--) *q++ = 0; }
static void zero32(void *d, u32 n) { u32 *q = d; for (n /= 4; n; n--) *q++ = 0; }   /* (aligned, n a multiple of 4) */

/* one axis made smaller: source pixel x (of s) gives wa[x] / 256 of output first[x] and wb[x] / 256 of the next;
 * C(t) = t * 256 / s over each output's span, so every output's weights add up to exactly 256 */
static void axis(int s, int d, u16 *first, u16 *wa, u16 *wb)
{
    for (int x = 0; x < s; x++) {
        u32 a = (u32)x * (u32)d, b = a + (u32)d, o = a / (u32)s;
        a -= o * (u32)s;
        b -= o * (u32)s;
        first[x] = (u16)o;
        if (b <= (u32)s) {
            wa[x] = (u16)(b * 256 / (u32)s - a * 256 / (u32)s);
            wb[x] = 0;
        } else {
            wa[x] = (u16)(256 - a * 256 / (u32)s);
            wb[x] = (u16)((b - (u32)s) * 256 / (u32)s);
        }
    }
}

int img_scale_init(struct imgscale *s, int sw, int sh, int dw, int dh, int x0, int y0, int cw, int ch, img_alloc al)
{
    zero(s, sizeof *s);
    if (sw < 1 || sh < 1 || dw < 1 || dh < 1 || x0 < 0 || y0 < 0 || cw < 1 || ch < 1 || x0 + cw > dw ||
        y0 + ch > dh || sw > IMG_MAXW || sh > IMG_MAXH || dw > IMG_MAXOUT || dh > IMG_MAXOUT)
        return -1;
    s->sw = sw; s->sh = sh; s->dw = dw; s->dh = dh;
    s->x0 = x0; s->y0 = y0; s->cw = cw; s->ch = ch;
    s->upx = dw >= sw;
    if (dw > sw && dh > sh && (dw % sw || dh % sh)) {
        /* made larger by a step that is not whole: linear (smooth; D73: a whole step repeats pixels, crisp). Made
         * smaller is always the area's average below, at any step (D73: linear by less than half dropped thin
         * lines of text unevenly) */
        u32 sz = (u32)cw * 4 + (u32)cw * 4 * 2 + (u32)cw * 4 + 16;
        u8 *m = al(sz);
        if (!m)
            return -1;
        zero(m, sz);
        s->lin = 1;
        s->li = (u16 *)m;
        s->lrow[0] = m + (u32)cw * 4;
        s->lrow[1] = s->lrow[0] + (u32)cw * 4;
        s->out = s->lrow[1] + (u32)cw * 4;
        s->acc = (u32 *)m;              /* (the block to give back) */
        for (int o = 0; o < cw; o++) {
            u32 q = (u32)(2 * (x0 + o) + 1) * (u32)sw;   /* (at most 8191 x 8192: then times 128 in two steps) */
            int pos = (int)(q / (u32)dw * 128u + q % (u32)dw * 128u / (u32)dw) - 128, i = pos >> 8, f = pos & 255;
            if (pos < 0) i = 0, f = 0;
            if (i >= sw - 1) i = sw - 1, f = 0;
            s->li[2 * o] = (u16)i;
            s->li[2 * o + 1] = (u16)f;
        }
        s->oy = y0;
        return 0;
    }
    /* one block: the columns' tables (3 u16 a source column, or one a column made), two sum rows, the across row,
     * the output row, the rows' tables (3 u16 a source row) */
    u32 nx = s->upx ? (u32)cw : (u32)sw;
    u32 sz = nx * 6 + 8 + (u32)cw * 4 * 4 * 2 + (u32)cw * 2 * 4 + (u32)cw * 4 + (u32)sh * 6 + 16;
    u8 *m = al(sz);
    if (!m)
        return -1;
    zero(m, sz);
    s->acc = (u32 *)m;                                  /* two rows of cw * 4 sums */
    s->hrow = (u8 *)(s->acc + (u32)cw * 8);             /* cw * 4 u16 */
    s->out = s->hrow + (u32)cw * 8;
    s->hi = (u16 *)(s->out + (u32)cw * 4 + 4);
    s->hx = s->hi + nx;                                 /* wa, then wb */
    u16 *vy = s->hx + 2 * nx;                           /* the rows': first, wa, wb (sh each) */
    if (s->upx)
        for (int o = 0; o < cw; o++)
            s->hi[o] = (u16)((u32)(x0 + o) * (u32)sw / (u32)dw);
    else
        axis(sw, dw, s->hi, s->hx, s->hx + nx);
    if (dh < sh)
        axis(sh, dh, vy, vy + sh, vy + 2 * sh);
    s->oy = dh < sh ? 0 : y0;                           /* (made smaller: the output row being summed) */
    return 0;
}

static u16 *vtab(const struct imgscale *s)
{
    u32 nx = s->upx ? (u32)s->cw : (u32)s->sw;
    return (u16 *)s->hx + 2 * nx;
}

/* a source row across: premultiplied, reduced or repeated into hrow (cw pixels of 4 u16, 8.8 fixed) */
HOT static void across(struct imgscale *s, const u8 *px)
{
    u16 *h = (u16 *)s->hrow;
    int cw = s->cw, x0 = s->x0;
    if (s->upx) {
        for (int o = 0; o < cw; o++) {
            const u8 *p = px + (u32)s->hi[o] * 4;
            u32 a = p[3];
            u16 *q = h + o * 4;
            if (a == 255) {
                q[0] = (u16)(255 << 8); q[1] = (u16)(p[0] << 8); q[2] = (u16)(p[1] << 8); q[3] = (u16)(p[2] << 8);
            } else {
                u32 t;
                q[0] = (u16)(a << 8);
                t = p[0] * a + 128; q[1] = (u16)(((t + (t >> 8)) >> 8) << 8);
                t = p[1] * a + 128; q[2] = (u16)(((t + (t >> 8)) >> 8) << 8);
                t = p[2] * a + 128; q[3] = (u16)(((t + (t >> 8)) >> 8) << 8);
            }
        }
        return;
    }
    zero32(h, (u32)cw * 8);
    u32 nx = (u32)s->sw;
    const u16 *first = s->hi, *wa = s->hx, *wb = s->hx + nx;
    /* only the source columns that reach the part asked for */
    int xs0 = (int)((u32)x0 * (u32)s->sw / (u32)s->dw), xs1 = (int)(((u32)(x0 + cw) * (u32)s->sw + (u32)s->dw - 1) /
                                                                     (u32)s->dw);
    if (xs1 > s->sw) xs1 = s->sw;
    for (int x = xs0; x < xs1; x++) {
        const u8 *p = px + (u32)x * 4;
        u32 a = p[3], r = p[0], g = p[1], b = p[2];
        if (a != 255) {
            u32 t = r * a + 128; r = (t + (t >> 8)) >> 8;
            t = g * a + 128; g = (t + (t >> 8)) >> 8;
            t = b * a + 128; b = (t + (t >> 8)) >> 8;
        }
        int o = (int)first[x] - x0;
        u32 w = wa[x];
        if (o >= 0 && o < cw && w) {
            u16 *q = h + o * 4;
            q[0] = (u16)(q[0] + (u16)a * (u16)w); q[1] = (u16)(q[1] + (u16)r * (u16)w);
            q[2] = (u16)(q[2] + (u16)g * (u16)w); q[3] = (u16)(q[3] + (u16)b * (u16)w);
        }
        w = wb[x];
        o++;
        if (w && o >= 0 && o < cw) {
            u16 *q = h + o * 4;
            q[0] = (u16)(q[0] + (u16)a * (u16)w); q[1] = (u16)(q[1] + (u16)r * (u16)w);
            q[2] = (u16)(q[2] + (u16)g * (u16)w); q[3] = (u16)(q[3] + (u16)b * (u16)w);
        }
    }
}

/* the summed output row (sums of 8.8 values times 8-bit weights) out */
HOT static void emit_acc(struct imgscale *s, const u32 *acc, int oy)
{
    u8 *o = s->out;
    for (int i = 0; i < s->cw * 4; i++)
        o[i] = (u8)((acc[i] + 32768) >> 16);
    s->emit(s->ctx, oy - s->y0, o, s->cw);
}
static void emit_h(struct imgscale *s, int oy)
{
    const u16 *h = (const u16 *)s->hrow;
    u8 *o = s->out;
    for (int i = 0; i < s->cw * 4; i++)
        o[i] = (u8)((h[i] + 128) >> 8);
    s->emit(s->ctx, oy - s->y0, o, s->cw);
}

/* (linear) a source row made across into A R G B premultiplied */
HOT static void lin_across(struct imgscale *s, const u8 *px, u8 *o)
{
    const u16 *li = s->li;
    for (int x = 0; x < s->cw; x++, li += 2, o += 4) {
        const u8 *a = px + (u32)li[0] * 4, *b = a + 4;
        int f = li[1];
        u32 pa = a[3], pb = f ? b[3] : pa;
        if ((pa & pb) == 255) {         /* opaque: three guns */
            o[0] = 255;
            if (!f) {
                o[1] = a[0]; o[2] = a[1]; o[3] = a[2];
            } else {
                o[1] = (u8)(a[0] + ((M16((int)b[0] - (int)a[0], f) + 128) >> 8));
                o[2] = (u8)(a[1] + ((M16((int)b[1] - (int)a[1], f) + 128) >> 8));
                o[3] = (u8)(a[2] + ((M16((int)b[2] - (int)a[2], f) + 128) >> 8));
            }
            continue;
        }
        int ca[4], cb[4];               /* premultiplied first, then weighed */
        ca[0] = (int)pa; cb[0] = (int)pb;
        for (int k = 0; k < 3; k++) {
            u32 t = a[k] * pa + 128;
            ca[k + 1] = (int)((t + (t >> 8)) >> 8);
            t = (f ? b[k] : a[k]) * pb + 128;
            cb[k + 1] = (int)((t + (t >> 8)) >> 8);
        }
        for (int k = 0; k < 4; k++)
            o[k] = (u8)(ca[k] + ((M16(cb[k] - ca[k], f) + 128) >> 8));
    }
}
/* (linear) the rows made down from source rows i (and i + 1, weight f), A R G B */
HOT static void lin_emit(struct imgscale *s, int oy, const u8 *ra, const u8 *rb, int f)
{
    if (!f || ra == rb) {
        s->emit(s->ctx, oy - s->y0, ra, s->cw);
        return;
    }
    u8 *o = s->out;
    for (int i = 0; i < s->cw * 4; i++)
        o[i] = (u8)(ra[i] + ((M16((int)rb[i] - (int)ra[i], f) + 128) >> 8));
    s->emit(s->ctx, oy - s->y0, o, s->cw);
}
static void lin_pos(const struct imgscale *s, int oy, int *i, int *f)
{
    u32 q = (u32)(2 * oy + 1) * (u32)s->sh;
    int pos = (int)(q / (u32)s->dh * 128u + q % (u32)s->dh * 128u / (u32)s->dh) - 128;
    *i = pos >> 8, *f = pos & 255;
    if (pos < 0) *i = 0, *f = 0;
    if (*i >= s->sh - 1) *i = s->sh - 1, *f = 0;
}

HOT void img_scale_row(struct imgscale *s, const unsigned char *rgba)
{
    int y = s->sy++;
    if (y >= s->sh)
        return;
    if (s->lin) {                       /* this row made across, then the rows made down it completes */
        int i, f;
        lin_pos(s, s->y0, &i, &f);
        if (y < i)
            return;                     /* (above the part asked for) */
        if (s->oy >= s->y0 + s->ch)
            return;                     /* (below it) */
        lin_across(s, rgba, s->lrow[y & 1]);
        while (s->oy < s->y0 + s->ch) {
            lin_pos(s, s->oy, &i, &f);
            if (i + (f ? 1 : 0) > y)
                break;
            lin_emit(s, s->oy, s->lrow[i & 1], s->lrow[(i + (f ? 1 : 0)) & 1], f);
            s->oy++;
        }
        return;
    }
    if (s->sw == s->dw && s->sh == s->dh) {     /* the same size (most pictures): premultiplied and reordered only */
        if (y < s->y0 || y >= s->y0 + s->ch)
            return;
        const u8 *p = rgba + (u32)s->x0 * 4;
        u8 *o = s->out;
        for (int x = 0; x < s->cw; x++, p += 4, o += 4) {
            u32 a = p[3];
            if (a == 255) {
                o[0] = 255; o[1] = p[0]; o[2] = p[1]; o[3] = p[2];
            } else {
                u32 t;
                o[0] = (u8)a;
                t = p[0] * a + 128; o[1] = (u8)((t + (t >> 8)) >> 8);
                t = p[1] * a + 128; o[2] = (u8)((t + (t >> 8)) >> 8);
                t = p[2] * a + 128; o[3] = (u8)((t + (t >> 8)) >> 8);
            }
        }
        s->emit(s->ctx, y - s->y0, s->out, s->cw);
        s->oy = y + 1;
        return;
    }
    if (s->dh >= s->sh) {               /* rows repeated: the output rows of source row y */
        int o0 = (int)(((u32)y * (u32)s->dh + (u32)s->sh - 1) / (u32)s->sh);
        int o1 = (int)(((u32)(y + 1) * (u32)s->dh + (u32)s->sh - 1) / (u32)s->sh);
        if (o0 < s->y0) o0 = s->y0;
        if (o1 > s->y0 + s->ch) o1 = s->y0 + s->ch;
        if (o0 >= o1)
            return;
        across(s, rgba);
        for (int o = o0; o < o1; o++)
            emit_h(s, o);
        s->oy = o1;
        return;
    }
    const u16 *vy = vtab(s);
    int o = vy[y], wa = vy[s->sh + y], wb = vy[2 * s->sh + y];
    u32 *a0 = s->acc, *a1 = s->acc + (u32)s->cw * 4;
    int n = s->cw * 4;
    while (s->oy < o) {                 /* the rows before o are complete */
        if (s->oy >= s->y0 && s->oy < s->y0 + s->ch)
            emit_acc(s, a0, s->oy);
        for (int i = 0; i < n; i++) {
            a0[i] = a1[i];
            a1[i] = 0;
        }
        s->oy++;
    }
    int in0 = o >= s->y0 && o < s->y0 + s->ch, in1 = wb && o + 1 >= s->y0 && o + 1 < s->y0 + s->ch;
    if (!in0 && !in1)
        return;                         /* (a row outside the part asked for: nothing computed) */
    across(s, rgba);
    const u16 *h = (const u16 *)s->hrow;
    if (in0 && wa)
        for (int i = 0; i < n; i++) a0[i] += (u32)h[i] * (u16)wa;
    if (in1)
        for (int i = 0; i < n; i++) a1[i] += (u32)h[i] * (u16)wb;
}

void img_scale_end(struct imgscale *s, img_release rl)
{
    if (s->lin && s->acc && s->emit) {
        zero(s->out, (u32)s->cw * 4);   /* (rows never given: clear) */
        while (s->oy < s->y0 + s->ch)
            s->emit(s->ctx, s->oy++ - s->y0, s->out, s->cw);
    } else if (s->acc && s->emit) {
        if (s->dh < s->sh) {
            while (s->sy < s->sh) {     /* rows never given: clear */
                zero(s->hrow, (u32)s->cw * 8);
                s->sy++;
            }
            u32 *a0 = s->acc, *a1 = s->acc + (u32)s->cw * 4;
            while (s->oy < s->y0 + s->ch) {
                if (s->oy >= s->y0)
                    emit_acc(s, a0, s->oy);
                for (int i = 0; i < s->cw * 4; i++) {
                    a0[i] = a1[i];
                    a1[i] = 0;
                }
                s->oy++;
            }
        } else {
            zero(s->hrow, (u32)s->cw * 8);
            while (s->oy < s->y0 + s->ch)
                emit_h(s, s->oy++);
        }
    }
    if (s->acc)
        rl(s->acc);
    s->acc = 0;
}
