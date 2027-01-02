/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith's deep bitmap: drawing in 0x00RRGGBB and the push into a card's format (DESIGN D70, docs/d70-zenith.md 4.3;
 * deep.h). The blend, the smooth text and the push are the hot loops; the rest is plain. */
#include "deep.h"
#include "../proto.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned u32;

void *memmove(void *, const void *, unsigned long);
void *malloc(unsigned long);
void *memcpy(void *, const void *, unsigned long);
int memcmp(const void *, const void *, unsigned long);

static dpx *at(const struct dpmap *b, int x, int y) { return b->p + (u32)y * b->stride + (u32)x; }
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
static void cpy32(u32 *d, const u32 *s, int n);
#endif

/* each gun of the opaque colour v times k / 255, rounded (dp_mul's rule; red and blue in one multiply) */
static inline dpx scale3(dpx v, u32 k)
{
    u32 rb = (v & 0xFF00FFu) * k + 0x800080u, g = (v >> 8 & 0xFFu) * k + 128;
    rb = ((rb + (rb >> 8 & 0xFF00FFu)) >> 8) & 0xFF00FFu;
    g = (g + (g >> 8)) >> 8;
    return rb | g << 8;
}
/* a premultiplied colour (alpha in the top byte) over the opaque d */
static inline dpx over(dpx s, dpx d)
{
    u32 a = s >> 24;
    if (a == 255)
        return s & 0xFFFFFFu;
    if (!a)
        return d;
    return ((s & 0xFFFFFFu) + scale3(d, 255 - a)) & 0xFFFFFFu;
}
static inline dpx premul(dpx rgb, u32 a) { return scale3(rgb, a) | a << 24; }
/* the premultiplied s (all four bytes) times k / 255 */
static inline dpx fade(dpx s, u32 k) { return scale3(s, k) | dp_mul(s >> 24, k) << 24; }

/* n longs of v from p: eight a loop (D70 stage 7: a window's background, a frame's middle, the push's runs) */
static inline void fill32(dpx *p, dpx v, int n)
{
    if (n <= 0)
        return;
#if defined(__m68k__)
    u32 k = (u32)n >> 3;
    if (k)
        __asm__ volatile("1:\tmove.l %2,(%0)+\n\tmove.l %2,(%0)+\n\tmove.l %2,(%0)+\n\tmove.l %2,(%0)+\n"
                         "\tmove.l %2,(%0)+\n\tmove.l %2,(%0)+\n\tmove.l %2,(%0)+\n\tmove.l %2,(%0)+\n"
                         "\tsubq.l #1,%1\n\tbne.s 1b"
                         : "+a"(p), "+d"(k) : "d"(v) : "memory", "cc");
    n &= 7;
#endif
    for (; n > 0; n--)
        *p++ = v;
}

/* m's ink at its 16 coverages, premultiplied (dpy-speed: made once for the colour and the alphas, not two multiplies
 * a pixel: text over a picture blends every pixel) */
static dpx sh_c[16], sh_fg = ~0u;
static u8 sh_a[16];
static const dpx *shades(const struct dpmix *m)
{
    if (sh_fg != m->fg || memcmp(sh_a, m->a, 16)) {
        for (int i = 0; i < 16; i++)
            sh_c[i] = premul(m->fg & 0xFFFFFFu, m->a[i]);
        sh_fg = m->fg;
        memcpy(sh_a, m->a, 16);
    }
    return sh_c;
}
int dp_fast16;                          /* a 68040/68060: MOVE16 writes a line without reading it in first (displayd) */
#if defined(__m68k__)
/* n longs of the colour in ln (four lines, on a line's boundary) from p, in memory: whole lines by MOVE16. ln stays in
 * the data cache, so a line costs its write alone; move.l makes a copyback cache read each line before it is written */
static void fill16(dpx *p, dpx *ln, int n)
{
    int a = (int)(-(u32)p >> 2 & 3);
    fill32(p, *ln, a);
    p += a;
    n -= a;
    u32 k = (u32)n >> 4;
    dpx *q = ln;
    __asm__ volatile("nop\n1:\tmove16 (%1)+,(%0)+\n\tmove16 (%1)+,(%0)+\n\tmove16 (%1)+,(%0)+\n"
                     "\tmove16 (%1)+,(%0)+\n\tlea -64(%1),%1\n\tsubq.l #1,%2\n\tbne.s 1b"
                     : "+a"(p), "+a"(q), "+d"(k) : : "memory", "cc");
    fill32(p, *ln, n & 15);
}
#endif
/* n longs from s to d; with MOVE16, whole lines where both lie alike in theirs (it writes a line without reading it in
 * first, and past the cache, onto a card, one line is less than four longs) */
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
static void copy32(u32 *d, const u32 *s, int n)
{
#if defined(__m68k__)
    if (dp_fast16 && n >= 35 && !(((u32)d ^ (u32)s) & 15) && !((u32)d & 3)) {
        int a = (int)(-(u32)d >> 2 & 3);
        for (n -= a; a > 0; a--)
            *d++ = *s++;
        u32 k = (u32)n >> 5;
        __asm__ volatile("nop\n1:\tmove16 (%1)+,(%0)+\n\tmove16 (%1)+,(%0)+\n\tmove16 (%1)+,(%0)+\n\tmove16 (%1)+,(%0)+\n"
                         "\tmove16 (%1)+,(%0)+\n\tmove16 (%1)+,(%0)+\n\tmove16 (%1)+,(%0)+\n\tmove16 (%1)+,(%0)+\n"
                         "\tsubq.l #1,%2\n\tbne.s 1b"
                         : "+a"(d), "+a"(s), "+d"(k) : : "memory", "cc");
        n &= 31;
    }
#endif
    cpy32(d, s, n);
}
#endif
void dp_fill(const struct dpmap *b, const struct fbr *r, dpx rgb)
{
    rgb &= 0xFFFFFFu;
    int w = r->x1 - r->x0;
#if defined(__m68k__)
    if (dp_fast16 && w >= 32) {         /* (19 longs at least: the way to a line's start and one round) */
        dpx room[16 + 3], *ln = (dpx *)(((u32)room + 15) & ~15u);
        fill32(ln, rgb, 16);
        for (int y = r->y0; y < r->y1; y++)
            fill16(at(b, r->x0, y), ln, w);
        return;
    }
#endif
    for (int y = r->y0; y < r->y1; y++)
        fill32(at(b, r->x0, y), rgb, w);
}

/* dpy-speed: x * k / 255 rounded (dp_mul) for every byte x, a table for one k at a time (two kept: a see-through
 * picture needs its fade and the background's share). Built for a big enough area only: 256 multiplies */
static u8 mtab[2][256];
static int mtab_k[2] = { -1, -1 };
static const u8 *mtable(int i, u32 k)
{
    if (mtab_k[i] != (int)k) {
        for (u32 x = 0; x < 256; x++)
            mtab[i][x] = (u8)dp_mul(x, k);
        mtab_k[i] = (int)k;
    }
    return mtab[i];
}
/* the three guns of d through table t (scale3's rule, without its multiplies) */
static inline dpx tscale3(dpx d, const u8 *t)
{
    return (u32)t[d >> 16 & 255] << 16 | (u32)t[d >> 8 & 255] << 8 | t[d & 255];
}
#define MTAB_MIN 256                    /* (pixels in an area below which the multiplies are cheaper than a table) */
/* n pixels: s (opaque, premultiplied) plus each gun of the pixel through t */
static void blend_row(dpx *p, int n, const u8 *t, dpx s)
{
#if defined(__m68k__)
    if (n <= 0)
        return;
    u32 k = (u32)n - 1, v, i = 0, o;
    s &= 0xFFFFFFu;
    __asm__ volatile("1:\tmove.l (%0),%3\n\tswap %3\n\tmoveq #0,%5\n\tmove.b %3,%4\n\tmove.b (%6,%4.w),%5\n"
                     "\tswap %5\n\tswap %3\n\tmove.w %3,%4\n\tlsr.w #8,%4\n\tmove.b (%6,%4.w),%5\n\tlsl.w #8,%5\n"
                     "\tmove.b %3,%4\n\tmove.b (%6,%4.w),%5\n\tadd.l %7,%5\n\tmove.l %5,(%0)+\n\tdbra %1,1b"
                     : "+a"(p), "+d"(k), "=m"(*p), "=&d"(v), "+d"(i), "=&d"(o)
                     : "a"(t), "d"(s) : "memory", "cc");
#else
    for (; n > 0; n--, p++)
        *p = (s + tscale3(*p, t)) & 0xFFFFFFu;
#endif
}

void dp_blend(const struct dpmap *b, const struct fbr *r, dpx argb)
{
    dpx s = premul(argb, argb >> 24);
    if (!(s >> 24))
        return;
    int w = r->x1 - r->x0;
    const u8 *t = 0;
    if ((s >> 24) != 255 && (u32)w * (u32)(r->y1 - r->y0) >= MTAB_MIN)
        t = mtable(0, 255 - (s >> 24));
    for (int y = r->y0; y < r->y1; y++) {
        dpx *p = at(b, r->x0, y);
        if (t)                          /* (dpy-speed: 157 cycles a pixel with the multiplies on a 68020) */
            blend_row(p, w, t, s);
        else
            for (int n = w; n > 0; n--, p++)
                *p = over(s, *p);
    }
}

void dp_xor(const struct dpmap *b, const struct fbr *r, dpx rgb)
{
    rgb &= 0xFFFFFFu;
    for (int y = r->y0; y < r->y1; y++) {
        dpx *p = at(b, r->x0, y);
        for (int n = r->x1 - r->x0; n > 0; n--)
            *p++ ^= rgb;
    }
}

void dp_copy(const struct dpmap *s, int sx, int sy, const struct dpmap *d, const struct fbr *r)
{
    int h = r->y1 - r->y0, up = s->p == d->p && r->y0 > sy;    /* the same bitmap downwards: the last row first */
    u32 w = (u32)(r->x1 - r->x0) * 4;
    int same_row = s->p == d->p && r->y0 == sy;  /* (rows overlap only a row onto itself: a sideways move) */
    for (int j = 0; j < h; j++) {
        int k = up ? h - 1 - j : j;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        if (!same_row) {                /* D70 stage 12: a scroll's rows, eight longs a loop (libz's memmove is slower) */
            copy32(at(d, r->x0, r->y0 + k), at(s, sx, sy + k), r->x1 - r->x0);
            continue;
        }
#endif
        memmove(at(d, r->x0, r->y0 + k), at(s, sx, sy + k), w);
    }
    (void)same_row;
}

void dp_glyph(const struct dpmap *b, int x, int y, const u8 *g, dpx fg, dpx bg, int attr, const struct fbr *c)
{
    fg &= 0xFFFFFFu;
    bg &= 0xFFFFFFu;
    for (int yy = c->y0; yy < c->y1; yy++) {
        int row = yy - y;
        u8 bits = g[row];
        if (attr & FBA_BOLD)
            bits = (u8)(bits | bits >> 1);
        if ((attr & FBA_UNDER) && row == 7)
            bits = 0xFF;
        dpx *p = at(b, c->x0, yy);
        for (int xx = c->x0; xx < c->x1; xx++)
            *p++ = (bits << (xx - x)) & 0x80 ? fg : bg;
    }
}

/* D70 stage 12: the opaque mask's four pixels of each nibble, for the last colours (a mask byte is two copies of four
 * longs instead of eight tests) */
static dpx nib[16][4], nib_fg = 0xFF000000u, nib_bg;
void dp_mask(const struct dpmap *b, int bx0, int y0, const u8 *mask, int ms, const struct fbr *c, dpx fg, dpx bg)
{
    int nobg = (bg & DP_NOBG) == DP_NOBG;
    fg &= 0xFFFFFFu;
    bg &= 0xFFFFFFu;
    if (!nobg) {
        if (fg != nib_fg || bg != nib_bg) {
            for (int v = 0; v < 16; v++)
                for (int k = 0; k < 4; k++)
                    nib[v][k] = (v << k) & 8 ? fg : bg;
            nib_fg = fg;
            nib_bg = bg;
        }
        for (int y = c->y0; y < c->y1; y++) {
            const u8 *m = mask + (u32)(y - y0) * (u32)ms - bx0;
            dpx *p = at(b, c->x0, y);
            int x = c->x0, x1 = c->x1;
            for (; x < x1 && (x & 7); x++)                  /* up to a whole byte of the mask */
                *p++ = (m[x >> 3] << (x & 7)) & 0x80 ? fg : bg;
            for (; x + 8 <= x1; x += 8, p += 8) {
                u32 v = m[x >> 3];
                const dpx *h = nib[v >> 4], *l = nib[v & 15];
                p[0] = h[0]; p[1] = h[1]; p[2] = h[2]; p[3] = h[3];
                p[4] = l[0]; p[5] = l[1]; p[6] = l[2]; p[7] = l[3];
            }
            for (; x < x1; x++)
                *p++ = (m[x >> 3] << (x & 7)) & 0x80 ? fg : bg;
        }
        return;
    }
    for (int y = c->y0; y < c->y1; y++) {
        const u8 *m = mask + (u32)(y - y0) * (u32)ms - bx0;     /* m[x >> 3]: the byte of the pixel column x */
        dpx *p = at(b, c->x0, y);
        for (int x = c->x0; x < c->x1; x++, p++)
            if ((m[x >> 3] << (x & 7)) & 0x80)
                *p = fg;
            else if (!nobg)
                *p = bg;
    }
}

/* ---- smooth text ---- */
void dp_mixinit(struct dpmix *m, const u8 *gamma)
{
    for (int i = 0; i < 16; i++)
        m->a[i] = gamma ? gamma[i] : (u8)(i * 17);
    m->a[0] = 0;
    m->fg = 0xFF000000u;                /* no colour yet: the next dp_mixset makes the table */
    m->bg = 0;
}

void dp_mixset(struct dpmix *m, dpx fg, dpx bg)
{
    fg &= 0xFFFFFFu;
    bg &= 0xFFFFFFu;
    if (m->fg == fg && m->bg == bg)
        return;
    for (int i = 0; i < 16; i++)
        m->c[i] = over(premul(fg, m->a[i]), bg);
    m->fg = fg;
    m->bg = bg;
}

/* ---- D107: turned glyphs (O_RTEXT's TA_TURN) ---- */
static const short sin14[91] = {
    0, 286, 572, 857, 1143, 1428, 1713, 1997, 2280, 2563, 2845, 3126, 3406, 3686, 3964, 4240, 4516, 4790, 5063, 5334,
    5604, 5872, 6138, 6402, 6664, 6924, 7182, 7438, 7692, 7943, 8192, 8438, 8682, 8923, 9162, 9397, 9630, 9860, 10087,
    10311, 10531, 10749, 10963, 11174, 11381, 11585, 11786, 11982, 12176, 12365, 12551, 12733, 12911, 13085, 13255,
    13421, 13583, 13741, 13894, 14044, 14189, 14330, 14466, 14598, 14726, 14849, 14968, 15082, 15191, 15296, 15396,
    15491, 15582, 15668, 15749, 15826, 15897, 15964, 16026, 16083, 16135, 16182, 16225, 16262, 16294, 16322, 16344,
    16362, 16374, 16382, 16384,
};
int dp_sin14(int d)
{
    d %= 360;
    if (d < 0)
        d += 360;
    return d <= 90 ? sin14[d] : d <= 180 ? sin14[180 - d] : d <= 270 ? -sin14[d - 180] : -sin14[360 - d];
}
static int fdiv14(int v) { return v >= 0 ? v >> 14 : -((-v + 16383) >> 14); }     /* floor(v / 16384) */
void dp_turnbox(int ox, int oy, int gx, int gy, int w, int h, int cs14, int sn14, struct fbr *r)
{
    int x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
    for (int k = 0; k < 4; k++) {
        int u = gx + (k & 1 ? w : 0), v = gy + (k & 2 ? h : 0);
        int X = u * cs14 - v * sn14, Y = u * sn14 + v * cs14;
        int fx = fdiv14(X), fy = fdiv14(Y);
        if (fx < x0) x0 = fx;
        if (fy < y0) y0 = fy;
        if (fx + 1 > x1) x1 = fx + 1;
        if (fy + 1 > y1) y1 = fy + 1;
    }
    r->x0 = (short)(ox + x0); r->y0 = (short)(oy + y0); r->x1 = (short)(ox + x1); r->y1 = (short)(oy + y1);
}
void dp_covturn(const struct dpmap *b, const u8 *cov, int cs, int w, int h, int ox, int oy, int gx, int gy,
                int cs14, int sn14, const struct fbr *c, const struct dpmix *m, dpx fg)
{
    dpx f = fg & 0xFFFFFFu, pf[16];
    for (int v = 1; v < 16; v++)        /* (dpy-speed: the ink's shades once) */
        pf[v] = premul(f, m->a[v]);
    for (int yy = c->y0; yy < c->y1; yy++) {
        /* the pixel's centre mapped back: (u, v) = turn(-angle) of its offset from the origin, in 1/32768 pixel */
        int dx2 = 2 * (c->x0 - ox) + 1, dy2 = 2 * (yy - oy) + 1;
        int u2 = dx2 * cs14 + dy2 * sn14, v2 = dy2 * cs14 - dx2 * sn14;
        dpx *p = at(b, c->x0, yy);
        for (int xx = c->x0; xx < c->x1; xx++, p++, u2 += 2 * cs14, v2 -= 2 * sn14) {
            int i = (u2 >= 0 ? u2 >> 15 : -((-u2 + 32767) >> 15)) - gx;
            int j = (v2 >= 0 ? v2 >> 15 : -((-v2 + 32767) >> 15)) - gy;
            if ((unsigned)i >= (unsigned)w || (unsigned)j >= (unsigned)h)
                continue;
            int v = (cov[(u32)j * (u32)cs + (u32)(i >> 1)] >> (i & 1 ? 0 : 4)) & 15;
            if (v)
                *p = over(pf[v], *p);
        }
    }
}

void dp_cov(const struct dpmap *b, int x, int y, const u8 *cov, int cs, const struct fbr *c, struct dpmix *m, dpx fg,
            dpx bg)
{
    if ((bg & DP_NOBG) == DP_NOBG) {    /* over what is there: a blend where the glyph covers */
        dpx f = fg & 0xFFFFFFu, pf[16];
        for (int v = 1; v < 16; v++)    /* (dpy-speed: the ink's 15 shades once, not two multiplies a pixel) */
            pf[v] = premul(f, m->a[v]);
        for (int yy = c->y0; yy < c->y1; yy++) {
            const u8 *row = cov + (u32)(yy - y) * (u32)cs;
            dpx *p = at(b, c->x0, yy);
            for (int xx = c->x0; xx < c->x1; xx++, p++) {
                int k = xx - x, v = (row[k >> 1] >> (k & 1 ? 0 : 4)) & 15;
                if (v)
                    *p = over(pf[v], *p);
            }
        }
        return;
    }
    dp_mixset(m, fg, bg);               /* on a known background: one look-up a pixel (a pixel another glyph inked
                                         * already, where boxes overlap: blended over it, as without a background) */
    const dpx *t = m->c;
    const dpx bgc = m->bg, *sh = shades(m);
#define COV(q, v) (*(q) = *(q) == bgc ? t[v] : over(sh[v], *(q)))
    for (int yy = c->y0; yy < c->y1; yy++) {
        const u8 *row = cov + (u32)(yy - y) * (u32)cs;
        dpx *p = at(b, c->x0, yy);
        int xx = c->x0, k = xx - x;     /* a pixel of no coverage is left as it is (the caller filled the box: a
                                         * glyph's empty corner never covers its neighbour's ink) */
        if (k & 1) {
            u8 v = row[k >> 1] & 15;
            if (v) COV(p, v);
            p++, xx++, k++;
        }
        for (; xx + 1 < c->x1; xx += 2, k += 2, p += 2) {
            u8 v = row[k >> 1];
            if (!v) continue;
            if (v >> 4) COV(p, v >> 4);
            if (v & 15) COV(p + 1, v & 15);
        }
        if (xx < c->x1 && row[k >> 1] >> 4)
            COV(p, row[k >> 1] >> 4);
#undef COV
    }
}

/* D70 stage 12: a glyph's ready runs (deep.h; docs/d70-zenith.md 28.1), rows rising */
static void spans_row(dpx *p, const u8 *v, int n, const dpx *t)
{
#if defined(__m68k__)
    u32 i = 0, k = (u32)n - 1;
    __asm__ volatile("1:\tmove.b (%0)+,%3\n\tmove.l (%4,%3.w),(%1)+\n\tdbra %2,1b"
                     : "+a"(v), "+a"(p), "+d"(k), "+d"(i) : "a"(t) : "memory", "cc");
#else
    for (int j = 0; j < n; j++)
        p[j] = *(const dpx *)(const void *)((const u8 *)t + v[j]);
#endif
}
/* a pixel the caller could not say is the background: as dp_cov on a background */
static inline dpx spans_px(dpx d, u32 q, const struct dpmix *m, const dpx *sh)
{
    return d == m->bg ? m->c[q] : over(sh[q], d);
}
void dp_spans(const struct dpmap *b, int x, int y, const u8 *s, const struct fbr *c, const struct dpmix *m, int solid,
              int sx0, int sx1)
{
    const dpx *t = m->c;
    for (; *s != 0xFF; s += 3 + s[2]) {
        int yy = y + s[0];
        if (yy < c->y0)
            continue;
        if (yy >= c->y1)
            return;
        int x0 = x + s[1] - 64, k0 = x0 < c->x0 ? c->x0 - x0 : 0, n = x0 + s[2] > c->x1 ? c->x1 - x0 : s[2];
        if ((n -= k0) <= 0)
            continue;
        x0 += k0;
        dpx *p = at(b, x0, yy);
        const u8 *v = s + 3 + k0;
        if (solid) {
            dpx f = t[15];
            do
                *p++ = f;
            while (--n);
            continue;
        }
        if (x0 >= sx0 && x0 + n <= sx1) {       /* (the usual: the whole run where no other ink can be) */
            spans_row(p, v, n, t);
            continue;
        }
        const dpx *sh = shades(m);
        for (int j = 0; j < n; j++, p++)
            *p = x0 + j >= sx0 && x0 + j < sx1 ? t[v[j] >> 2] : spans_px(*p, v[j] >> 2, m, sh);
    }
}
void dp_spanrun(const struct dpmap *b, int y, int h, const struct dpglyph *g, int n, const struct fbr *c,
                const struct dpmix *m)
{
    static u32 roff[256];               /* row r's offset (r * stride): no multiply a run */
    if (h > 256)
        h = 256;
    for (int r = 0; r < h; r++)
        roff[r] = (u32)r * b->stride;
    const dpx *t = m->c, *sh = shades(m);
    int rows_in = y >= c->y0 && y + h <= c->y1;
    dpx *row0 = rows_in ? at(b, 0, y) : b->p;  /* (at() once a row of text, not once a glyph) */
    for (int i = 0; i < n; i++, g++) {
        if (!rows_in || g->x + g->lo < c->x0 || g->x + g->hi > c->x1) {     /* at the clip's edge: the slow way */
            dp_spans(b, g->x, y, g->s, c, m, g->solid, g->s0, g->s1);
            continue;
        }
        dpx *base = row0 + g->x - 64;   /* (the runs' columns are + 64) */
        const u8 *s = g->s;
        if (g->solid) {                 /* a bitmap font's ink: plain fills */
#if defined(__m68k__)
            u32 d0 = 0, d1 = 0;
            dpx *a3;
            __asm__ volatile("1:\tmoveq #0,%1\n\tmove.b (%0)+,%1\n\tcmp.b #-1,%1\n\tbeq.s 3f\n"
                             "\tmove.l (%4,%1.w*4),%1\n\tmoveq #0,%2\n\tmove.b (%0)+,%2\n\tadd.l %2,%1\n"
                             "\tlea (%5,%1.l*4),%3\n\tmove.b (%0)+,%2\n\tadd.l %2,%0\n\tsubq.w #1,%2\n"
                             "2:\tmove.l %6,(%3)+\n\tdbra %2,2b\n\tbra.s 1b\n3:"
                             : "+a"(s), "=&d"(d0), "=&d"(d1), "=&a"(a3)
                             : "a"(roff), "a"(base), "d"(t[15]) : "memory", "cc");
#else
            dpx f = t[15];
            for (u32 r; (r = s[0]) != 0xFF; s += 3 + s[2]) {
                dpx *p = base + roff[r] + s[1];
                u32 k = s[2];
                do
                    *p++ = f;
                while (--k);
            }
#endif
            continue;
        }
        int a0 = g->s0 - g->x + 64, a1 = g->s1 - g->x + 64;    /* (the safe columns, in the runs' own numbers) */
        for (u32 r; (r = s[0]) != 0xFF; s += 3 + s[2]) {
            int x0 = s[1], k = s[2];
            dpx *p = base + roff[r] + x0;
            if (x0 >= a0 && x0 + k <= a1)
                spans_row(p, s + 3, k, t);
            else
                for (int j = 0; j < k; j++, p++)
                    *p = x0 + j >= a0 && x0 + j < a1 ? t[s[3 + j] >> 2] : spans_px(*p, s[3 + j] >> 2, m, sh);
        }
    }
}

/* ---- images ---- */
void dp_from_rgba(const u8 *s, dpx *out, unsigned n)
{
    while (n--) {
        u32 a = s[3];
        *out++ = premul((u32)s[0] << 16 | (u32)s[1] << 8 | s[2], a);
        s += 4;
    }
}

void dp_image(const struct dpmap *s, int sx, int sy, const struct dpmap *d, const struct fbr *r, int alpha)
{
    u32 ga = alpha < 0 ? 0 : alpha > 255 ? 255 : (u32)alpha;
    if (!ga)
        return;
    const u8 *tf = 0, *tk = 0;         /* (an opaque pixel faded: fade's guns are tf's, its alpha ga, so over() keeps
                                         * 255 - ga of the background: tk) */
    if (ga != 255 && (u32)(r->x1 - r->x0) * (u32)(r->y1 - r->y0) >= MTAB_MIN) {
        tf = mtable(0, ga);
        tk = mtable(1, 255 - ga);
    }
    for (int y = r->y0; y < r->y1; y++) {
        const dpx *q = at(s, sx, sy + y - r->y0);
        dpx *p = at(d, r->x0, y);
        if (ga == 255)
            for (int n = r->x1 - r->x0; n > 0; n--, p++) {
                dpx v = *q++;           /* (D70 stage 7: an opaque pixel written without reading what is there: a
                                         * wallpaper's tile is all opaque; a see-through one left alone) */
                if (v >= 0xFF000000u)
                    *p = v & 0xFFFFFFu;
                else if (v >> 24)
                    *p = ((v & 0xFFFFFFu) + scale3(*p, 255 - (v >> 24))) & 0xFFFFFFu;
            }
        else if (tf)                    /* dpy-speed: an opaque pixel faded by ga through two tables, no multiply */
            for (int n = r->x1 - r->x0; n > 0; n--, p++) {
                dpx v = *q++;
                if (v >= 0xFF000000u) {
                    u32 d = *p, cr = (u32)tf[(u8)(v >> 16)] + tk[(u8)(d >> 16)];
                    u32 cg = (u32)tf[(u8)(v >> 8)] + tk[(u8)(d >> 8)], cb = (u32)tf[(u8)v] + tk[(u8)d];
                    *p = cr << 16 | cg << 8 | cb;   /* (each gun at most 255: no carry) */
                }
                else
                    *p = over(fade(v, ga), *p);
            }
        else
            for (int n = r->x1 - r->x0; n > 0; n--, p++)
                *p = over(fade(*q++, ga), *p);
    }
}

#define MEMO 64
static dpx memo_s[MEMO], memo_d[MEMO], memo_r[MEMO];  /* stretch's columns: the last picture, background, result */
#ifdef ZT_PROFILE
unsigned dp_nvisit, dp_nover;           /* (the profile: blended pixels visited, blends computed) */
#define CNT(v, o) (dp_nvisit += (v), dp_nover += (o))
#else
#define CNT(v, o) ((void)0)
#endif
static void cpyrow(dpx *d, const dpx *s, int n);    /* (below: n pixels copied; D111's repeated stretched rows) */

/* n pixels of q onto p: an opaque one (or any, copy) written, the others blended -> 1 when all were written */
static __attribute__((noinline)) int row1(dpx *p, const dpx *q, int n, int copy)
{
    int all = 1;
    while (n > 0) {
        for (; n >= 4; n -= 4, p += 4, q += 4) {
            dpx a = q[0], b = q[1], c = q[2], e = q[3];
            if (!copy && (a & b & c & e) < 0xFF000000u)
                break;
            p[0] = a & 0xFFFFFFu;
            p[1] = b & 0xFFFFFFu;
            p[2] = c & 0xFFFFFFu;
            p[3] = e & 0xFFFFFFu;
        }
        for (int k = n < 4 ? n : 4; k > 0; k--, n--, p++, q++) {    /* (the last few, or four with one to blend) */
            if (!copy && *q < 0xFF000000u)
                all = 0;
            *p = copy ? *q & 0xFFFFFFu : over(*q, *p);
        }
    }
    return all;
}

/* q's pixels each twice onto the n of p, the first once when odd (a picture drawn at twice its width: a lores screen
 * of ZINE's); written and blended as row1 does -> 1 when all were written */
static __attribute__((noinline)) int row2(dpx *p, const dpx *q, int n, int odd, int copy)
{
    int all = 1;
    if (odd && n > 0) {
        if (!copy && *q < 0xFF000000u)
            all = 0;
        *p = copy ? *q & 0xFFFFFFu : over(*q, *p);
        p++, q++, n--;
    }
    while (n > 0) {
        for (; n >= 4; n -= 4, p += 4, q += 2) {
            dpx a = q[0], b = q[1];
            if (!copy && (a & b) < 0xFF000000u)
                break;
            a &= 0xFFFFFFu, b &= 0xFFFFFFu;
            p[0] = a, p[1] = a, p[2] = b, p[3] = b;
        }
        for (int k = n < 4 ? n : 4, i = 0; i < k; i++, n--, p++) {  /* (the last few, or four with one to blend) */
            dpx v = q[i >> 1];
            if (!copy && v < 0xFF000000u)
                all = 0;
            *p = copy ? v & 0xFFFFFFu : over(v, *p);
        }
        q += 2;
    }
    return all;
}

/* the part (sx, sy, sw, sh) of s stretched (nearest pixel) onto (dx, dy, dw, dh) of d, only inside c; copy: each
 * pixel written as it is (its alpha dropped: a frame known to be opaque), else blended at the opacity ga */
static void stretch(const struct dpmap *s, int sx, int sy, int sw, int sh, const struct dpmap *d, int dx, int dy,
                    int dw, int dh, const struct fbr *c, u32 ga, int copy)
{
    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0)
        return;
    int x0 = dx > c->x0 ? dx : c->x0, x1 = dx + dw < c->x1 ? dx + dw : c->x1;
    int y0 = dy > c->y0 ? dy : c->y0, y1 = dy + dh < c->y1 ? dy + dh : c->y1;
    if (x0 >= x1 || y0 >= y1)
        return;
    /* column X shows source column sx + floor((X - dx) * sw / dw): the first by a divide, then stepped */
    u32 ix0 = (u32)(x0 - dx) * (u32)sw / (u32)dw, ax0 = (u32)(x0 - dx) * (u32)sw % (u32)dw;
    u32 op_row = 0;                     /* (D111) the picture row last looked at, and whether it was all opaque */
    int op_ok = 0;
    for (int y = y0; y < y1; y++) {
        const dpx *row = at(s, sx, sy + (int)((u32)(y - dy) * (u32)sh / (u32)dh));
        dpx *p = at(d, x0, y);
        int n = x1 - x0;
        if (sw == 1) {                  /* one source column (a nine-part's edge or middle): one value the whole run */
            dpx v = row[0];
            if (!copy && ga != 255)
                v = fade(v, ga);
            u32 a = v >> 24;
            if (copy || a == 255)
                fill32(p, v & 0xFFFFFFu, n);
            else if (a) {               /* (a shadow over a plain run: one blend for each new colour under it) */
                dpx last = ~*p, done = 0;
                CNT((unsigned)n, 0);
                for (; n > 0; n--, p++) {
                    if (*p != last) {
                        last = *p;
                        done = over(v, last);
                        CNT(0, 1);
                    }
                    *p = done;
                }
            }
            continue;
        }
        u32 ix = ix0, acc = ax0;
        if (!copy && ga == 255 && n <= MEMO && sw == dw) {
            /* a shadow's corner or side (at most 64 columns, not stretched across): a pixel whose picture and
             * background are those of the row above in its column takes that row's result (a plain background
             * below: one blend a column) */
            const dpx *q = row + ix0;
            dpx *ms = memo_s, *md = memo_d, *mr = memo_r;
            if (y == y0) {
                for (int k = 0; k < n; k++) {
                    dpx v = q[k], b = p[k];
                    ms[k] = v, md[k] = b, p[k] = mr[k] = over(v, b);
                }
            } else
                for (int k = 0; k < n; k++) {
                    dpx v = q[k], b = p[k];
                    if (v != ms[k] || b != md[k]) {
                        ms[k] = v, md[k] = b, mr[k] = over(v, b);
                        CNT(0, 1);
                    }
                    p[k] = mr[k];
                }
            CNT((unsigned)n, y == y0 ? (unsigned)n : 0u);
            continue;
        }
        if ((sw == dw || dw == 2 * sw) && ga == 255) {  /* (a program's picture, not stretched across or to twice its
                                         * width: read once, four pixels at a time) */
            const dpx *q = row + ix0;
            u32 sr = (u32)(y - dy) * (u32)sh / (u32)dh;
            if (y > y0 && sr == op_row && op_ok) {
                cpyrow(p, at(d, x0, y - 1), n);
                continue;
            }
            op_row = sr;
            op_ok = sw == dw ? row1(p, q, n, copy) : row2(p, q, n, (x0 - dx) & 1, copy);
            CNT(op_ok ? 0u : (unsigned)n, op_ok ? 0u : (unsigned)n);
            continue;
        }
        int opaque = copy;
        if (!copy && ga == 255) {
            /* D111: a picture's row whose every pixel shown is opaque (a canvas frame, a photo) is written without a
             * blend; a row of the screen that shows the same picture row as the one above, written that way, is that
             * row copied (stretched up, most rows: 256 rows onto 436 are 180 copies) */
            u32 sr = (u32)(y - dy) * (u32)sh / (u32)dh;
            if (y > y0 && sr == op_row && op_ok) {
                cpyrow(p, at(d, x0, y - 1), n);
                continue;
            }
            u32 last = (u32)(x1 - 1 - dx) * (u32)sw / (u32)dw;
            opaque = 1;
            for (u32 k = ix0; k <= last; k++)
                if (row[k] < 0xFF000000u) {
                    opaque = 0;
                    break;
                }
            op_row = sr;
            op_ok = opaque;
        }
        CNT(opaque ? 0u : (unsigned)n, opaque ? 0u : (unsigned)n);
        if (opaque && sw <= dw) {       /* (stretched up: each step at most one column on) */
            for (; n > 0; n--, p++) {
                *p = row[ix] & 0xFFFFFFu;
                acc += (u32)sw;
                if (acc >= (u32)dw) {
                    acc -= (u32)dw;
                    ix++;
                }
            }
            continue;
        }
        for (; n > 0; n--, p++) {
            dpx v = row[ix];
            *p = opaque ? v & 0xFFFFFFu : over(ga == 255 ? v : fade(v, ga), *p);
            for (acc += (u32)sw; acc >= (u32)dw; acc -= (u32)dw)
                ix++;
        }
    }
}

/* the insets of one axis for a size n: kept, or shrunk in proportion when n is under both together */
static void insets(int n, int a, int b, int *oa, int *ob)
{
    if (a + b <= n || a + b <= 0) {
        *oa = a, *ob = b;
        return;
    }
    *oa = (int)((u32)n * (u32)a / (u32)(a + b));
    *ob = n - *oa;
}

void dp_nine2(const struct dpmap *s, int iw, int ih, int l, int t, int rr, int bb, const struct dpmap *d,
              const struct fbr *dst, const struct fbr *c, int alpha, int mode)
{
    u32 ga = alpha < 0 ? 0 : alpha > 255 ? 255 : (u32)alpha;
    if (!ga || l < 0 || t < 0 || rr < 0 || bb < 0 || l + rr > iw || t + bb > ih)
        return;
    int dw = dst->x1 - dst->x0, dh = dst->y1 - dst->y0, L, R, T, B;
    insets(dw, l, rr, &L, &R);
    insets(dh, t, bb, &T, &B);
    int sxs[3] = { 0, l, iw - rr }, sws[3] = { l, iw - l - rr, rr };
    int sys[3] = { 0, t, ih - bb }, shs[3] = { t, ih - t - bb, bb };
    int dxs[3] = { dst->x0, dst->x0 + L, dst->x1 - R }, dws[3] = { L, dw - L - R, R };
    int dys[3] = { dst->y0, dst->y0 + T, dst->y1 - B }, dhs[3] = { T, dh - T - B, B };
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 3; i++)
            if (!(i == 1 && j == 1 && (mode & DPN_HOLLOW)))
                stretch(s, sxs[i], sys[j], sws[i], shs[j], d, dxs[i], dys[j], dws[i], dhs[j], c, ga, mode & DPN_COPY);
}
void dp_nine(const struct dpmap *s, int iw, int ih, int l, int t, int rr, int bb, const struct dpmap *d,
             const struct fbr *dst, const struct fbr *c, int alpha)
{
    dp_nine2(s, iw, ih, l, t, rr, bb, d, dst, c, alpha, 0);
}

void dp_planar(const u8 *img, unsigned stride, unsigned bpr, int depth, const u8 *mask, int sx, int sy,
               const struct dpmap *d, const struct fbr *r, const dpx *pens)
{
    for (int y = r->y0; y < r->y1; y++) {
        int iy = sy + y - r->y0;
        const u8 *l = img + (u32)iy * stride, *ml = mask ? mask + (u32)iy * bpr : 0;
        dpx *p = at(d, r->x0, y);
        for (int x = r->x0; x < r->x1; x++, p++) {
            int ix = sx + x - r->x0, sh = 7 - (ix & 7);
            u32 o = (u32)ix >> 3;
            if (ml && !(ml[o] >> sh & 1))
                continue;
            u32 v = 0;
            for (int k = 0; k < depth && k < 4; k++)
                v |= (u32)(l[(u32)k * bpr + o] >> sh & 1) << k;
            *p = pens[v] & 0xFFFFFFu;
        }
    }
}

/* ---- the card ---- */
/* D70 stage 8: a theme's ramps (DPY_WM_PAL8, docs/d70-zenith.md 24.3); p8n 0: stage 1's palette and rule */
static dpx p8e[DP_P8MAX];               /* the entries, 0x00RRGGBB */
static u8 p8s[DP_P8MAX];                /* 1: the entry begins a ramp */
static int p8n;
static u32 p8lim;                       /* the limit, squared */
static u32 p8gen;                        /* changed with the palette: the push's caches made again */
#define COLD __attribute__((cold))      /* (the palette's set-up and a colour's first look-up: small, not fast) */
static const u8 lv5[5] = { 0, 64, 128, 191, 255 };
COLD void dp_pal8set(const dpx *ent, int n, int limit)
{
    if (n < 0 || n > DP_P8MAX)
        n = 0;
    for (int i = 0; i < n; i++) {
        p8e[i] = ent[i] & 0xFFFFFFu;
        p8s[i] = (u8)(!i || (ent[i] & DP_P8START));
    }
    p8n = n;
    p8lim = (u32)(limit & 255) * (u32)(limit & 255);
    p8gen++;
}
int dp_pal8n(void) { return p8n; }

COLD void dp_pal8(dpx rgb[256], const dpx *pens)
{
    for (int i = 0; i < 16; i++)
        rgb[i] = pens[i] & 0xFFFFFFu;
    if (p8n) {                          /* 16.. the ramps, DP_P8CUBE.. the 5 x 5 x 5 cube, the rest black */
        for (int i = 16; i < 256; i++)
            rgb[i] = 0;
        for (int i = 0; i < p8n; i++)
            rgb[16 + i] = p8e[i];
        for (int i = 0; i < 125; i++)
            rgb[DP_P8CUBE + i] = (u32)lv5[i / 25] << 16 | (u32)lv5[i / 5 % 5] << 8 | lv5[i % 5];
        return;
    }
    for (int i = 0; i < 216; i++)
        rgb[16 + i] = (u32)(i / 36 * 51) << 16 | (u32)(i / 6 % 6 * 51) << 8 | (u32)(i % 6 * 51);
    for (int i = 0; i < 24; i++)
        rgb[232 + i] = (u32)(8 + 10 * i) * 0x010101u;
}

static const u8 bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };

/* one gun's step of the cube (0, 51 .. 255) at the threshold t (0..15): the lower or the upper level's number */
static inline u32 cube1(u32 v, u32 t)
{
    u32 lo = v / 51, f = v - lo * 51;
    return lo + (f * 32 > (2 * t + 1) * 51);
}

#define GREYS 30
static const u8 grey_lv[GREYS] = { 0, 8, 18, 28, 38, 48, 51, 58, 68, 78, 88, 98, 102, 108, 118, 128, 138, 148, 153, 158, 168, 178, 188, 198, 204, 208, 218, 228, 238, 255 };
static const u8 grey_ix[GREYS] = { 16, 232, 233, 234, 235, 236, 59, 237, 238, 239, 240, 241, 102, 242, 243, 244, 245, 246, 145, 247, 248, 249, 250, 251, 188, 252, 253, 254, 255, 231 };

static u32 index8(dpx v, int x, int y)
{
    u32 t = bayer[(y & 3) * 4 + (x & 3)], r = v >> 16 & 255, g = v >> 8 & 255, b = v & 255;
    if (r == g && g == b) {             /* a grey: the finer ramp (the greys and the cube's own six) */
        int k = 0;
        while (k + 2 < GREYS && grey_lv[k + 1] <= r)
            k++;
        u32 lo = grey_lv[k], hi = grey_lv[k + 1];
        if (r >= hi)
            return grey_ix[k + 1];
        return (r - lo) * 32 > (2 * t + 1) * (hi - lo) ? grey_ix[k + 1] : grey_ix[k];
    }
    return 16 + cube1(r, t) * 36 + cube1(g, t) * 6 + cube1(b, t);
}

/* the 5 x 5 x 5 cube's gun (a theme's palette): the lower or the upper level's number at the threshold t */
static inline u32 cube5(u32 v, u32 t)
{
    u32 k = v >= 191 ? 3 : v >= 128 ? 2 : v >= 64 ? 1 : 0, lo = lv5[k], hi = lv5[k + 1];
    return k + ((v - lo) * 32 > (2 * t + 1) * (hi - lo));
}
static inline u32 dist2(dpx a, dpx b)
{
    int r = (int)(a >> 16 & 255) - (int)(b >> 16 & 255), g = (int)(a >> 8 & 255) - (int)(b >> 8 & 255),
        bb = (int)(a & 255) - (int)(b & 255);
    return (u32)(r * r + g * g + bb * bb);
}
/* the ramp rule for v whose nearest entry is e (at the squared distance de): the two indices to dither between
 * (*a, *b; *b == *a: no dither), the segment's dc and L (the upper one when 32 dc > (2t + 1) L) -> 0; -1: the cube */
COLD static int ramp2(dpx v, int e, u32 de, u32 *a, u32 *b, u32 *dc, u32 *L)
{
    *a = *b = 16 + (u32)e;
    *dc = 0;
    *L = 1;
    if (!de)
        return 0;
    int p = e > 0 && !p8s[e] ? e - 1 : -1, q = e + 1 < p8n && !p8s[e + 1] ? e + 1 : -1, nb;
    if (p < 0 && q < 0)
        nb = -1;
    else if (p < 0)
        nb = q;
    else if (q < 0)
        nb = p;
    else
        nb = dist2(v, p8e[p]) <= dist2(v, p8e[q]) ? p : q;
    if (nb < 0)
        return de <= p8lim ? 0 : -1;
    dpx A = p8e[e], B = p8e[nb];
    int D[3], C[3];
    for (int k = 0; k < 3; k++) {
        int sh = 16 - 8 * k;
        D[k] = (int)(B >> sh & 255) - (int)(A >> sh & 255);
        C[k] = (int)(v >> sh & 255) - (int)(A >> sh & 255);
    }
    int l = D[0] * D[0] + D[1] * D[1] + D[2] * D[2], dot = C[0] * D[0] + C[1] * D[1] + C[2] * D[2];
    if (dot <= 0 || !l)
        return de <= p8lim ? 0 : -1;
    if (dot > l)
        dot = l;
    int f = (16 * dot + l / 2) / l;
    u32 r2 = 0;
    for (int k = 0; k < 3; k++) {
        int dq = D[k] * f + 8, qk = dq >= 0 ? dq / 16 : -((-dq + 15) / 16);     /* (a floor) */
        int dd = C[k] - qk;
        r2 += (u32)(dd * dd);
    }
    if (r2 > p8lim)
        return -1;
    *b = 16 + (u32)nb;
    *dc = (u32)dot;
    *L = (u32)l;
    return 0;
}
/* the theme palette's index for v (not a pen's colour) at the threshold t: the plain rule, every entry searched */
COLD static u32 index8t(dpx v, u32 t)
{
    int e = 0;
    u32 de = ~0u;
    for (int i = 0; i < p8n; i++) {
        u32 d = dist2(v, p8e[i]);
        if (d < de)
            de = d, e = i;
    }
    u32 a, b, dc, L;
    if (ramp2(v, e, de, &a, &b, &dc, &L) == 0)
        return 32 * dc > (2 * t + 1) * L ? b : a;
    return DP_P8CUBE + cube5(v >> 16 & 255, t) * 25 + cube5(v >> 8 & 255, t) * 5 + cube5(v & 255, t);
}

unsigned dp_index8(dpx v, int x, int y, const dpx *pens)
{
    v &= 0xFFFFFFu;
    for (int i = 0; i < 16; i++)
        if ((pens[i] & 0xFFFFFFu) == v)
            return (unsigned)i;
    if (p8n)
        return index8t(v, bayer[(y & 3) * 4 + (x & 3)]);
    return index8(v, x, y);
}

/* D70 stage 7: a row of longs copied eight a loop (libz's memcpy compares its end with memory every long; the push
 * of a 32-bit card is this copy) */
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
static void cpy32(u32 *d, const u32 *s, int n)
{
#if defined(__m68k__)
    u32 k = (u32)n >> 3;
    if (k)
        __asm__ volatile("1:\tmove.l (%0)+,(%1)+\n\tmove.l (%0)+,(%1)+\n\tmove.l (%0)+,(%1)+\n\tmove.l (%0)+,(%1)+\n"
                         "\tmove.l (%0)+,(%1)+\n\tmove.l (%0)+,(%1)+\n\tmove.l (%0)+,(%1)+\n\tmove.l (%0)+,(%1)+\n"
                         "\tsubq.l #1,%2\n\tbne.s 1b"
                         : "+a"(s), "+a"(d), "+d"(k) : : "memory", "cc");
    for (n &= 7; n > 0; n--)
        *d++ = *s++;
#else
    memcpy(d, s, (unsigned long)n * 4);
#endif
}
#endif

/* D78: a video's frame. Scale 1 and 2 have their own loops (a pixel a look-up, written once, or four times: the
 * doubled pixel into both of its rows at once); any other row that repeats the one above is a copy of it. With a card
 * (cq) each pixel is written into the card's memory too, in the same loop (a 32-bit card in the deep bitmap's own
 * order: what the push would copy, without reading it back). On the 68k the rows are assembler (docs/d78-media.md
 * 12.5: the C loop's zero-extend and shift a pixel were half of the conversion's time on the 68020) */
#if defined(__m68k__)
/* n pixels into p (and q when not 0) */
static void c8row1(dpx *p, dpx *q, const u8 *s, const dpx *pal, int n)
{
    u32 k = (u32)n >> 2, t = 0, v;
    if (k && q) {
        k--;
        __asm__ volatile("1:\tmove.b (%0)+,%4\n\tmove.l (%3,%4.w*4),%5\n\tmove.l %5,(%1)+\n\tmove.l %5,(%2)+\n"
                         "\tmove.b (%0)+,%4\n\tmove.l (%3,%4.w*4),%5\n\tmove.l %5,(%1)+\n\tmove.l %5,(%2)+\n"
                         "\tmove.b (%0)+,%4\n\tmove.l (%3,%4.w*4),%5\n\tmove.l %5,(%1)+\n\tmove.l %5,(%2)+\n"
                         "\tmove.b (%0)+,%4\n\tmove.l (%3,%4.w*4),%5\n\tmove.l %5,(%1)+\n\tmove.l %5,(%2)+\n"
                         "\tdbra %6,1b"
                         : "+a"(s), "+a"(p), "+a"(q), "+a"(pal), "+d"(t), "=&d"(v), "+d"(k) : : "memory", "cc");
    } else if (k) {
        k--;
        __asm__ volatile("1:\tmove.b (%0)+,%3\n\tmove.l (%2,%3.w*4),(%1)+\n"
                         "\tmove.b (%0)+,%3\n\tmove.l (%2,%3.w*4),(%1)+\n"
                         "\tmove.b (%0)+,%3\n\tmove.l (%2,%3.w*4),(%1)+\n"
                         "\tmove.b (%0)+,%3\n\tmove.l (%2,%3.w*4),(%1)+\n"
                         "\tdbra %4,1b"
                         : "+a"(s), "+a"(p), "+a"(pal), "+d"(t), "+d"(k) : : "memory", "cc");
    }
    for (n &= 3; n > 0; n--) {
        dpx c = pal[*s++];
        *p++ = c;
        if (q)
            *q++ = c;
    }
}
/* n source pixels doubled into p0 and (when not 0) p1, the row below */
static void c8row2(dpx *p0, dpx *p1, const u8 *s, const dpx *pal, int n)
{
    u32 k = (u32)n, t = 0, v;
    if (!k)
        return;
    k--;
    if (p1)
        __asm__ volatile("1:\tmove.b (%0)+,%4\n\tmove.l (%3,%4.w*4),%5\n"
                         "\tmove.l %5,(%1)+\n\tmove.l %5,(%1)+\n\tmove.l %5,(%2)+\n\tmove.l %5,(%2)+\n"
                         "\tdbra %6,1b"
                         : "+a"(s), "+a"(p0), "+a"(p1), "+a"(pal), "+d"(t), "=&d"(v), "+d"(k) : : "memory", "cc");
    else
        __asm__ volatile("1:\tmove.b (%0)+,%3\n\tmove.l (%2,%3.w*4),%4\n"
                         "\tmove.l %4,(%1)+\n\tmove.l %4,(%1)+\n"
                         "\tdbra %5,1b"
                         : "+a"(s), "+a"(p0), "+a"(pal), "+d"(t), "=&d"(v), "+d"(k) : : "memory", "cc");
}
#else
static void c8row1(dpx *p, dpx *q, const u8 *s, const dpx *pal, int n)
{
    for (; n > 0; n--) {
        dpx c = pal[*s++];
        *p++ = c;
        if (q)
            *q++ = c;
    }
}
static void c8row2(dpx *p0, dpx *p1, const u8 *s, const dpx *pal, int n)
{
    for (; n > 0; n--, p0 += 2) {
        dpx v = pal[*s++];
        p0[0] = p0[1] = v;
        if (p1) {
            p1[0] = p1[1] = v;
            p1 += 2;
        }
    }
}
#endif
static void cpyrow(dpx *d, const dpx *s, int n)
{
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    cpy32(d, s, n);
#else
    memcpy(d, s, (u32)n * 4);
#endif
}
/* a doubled row (scale 2) from source row s: into p0, p1 (0: none) and the card's q0, q1 (0: none) */
static void c8dbl(dpx *p0, dpx *p1, dpx *q0, dpx *q1, const u8 *s, int sx0, const dpx *pal, int n)
{
    s += sx0 >> 1;
    if (sx0 & 1) {                      /* (a picture cut at an odd column: its first pixel's right half) */
        dpx c = pal[*s++];
        *p0++ = c;
        if (p1) *p1++ = c;
        if (q0) *q0++ = c;
        if (q1) *q1++ = c;
        n--;
    }
    c8row2(p0, p1, s, pal, n >> 1);
    if (q0)
        c8row2(q0, q1, s, pal, n >> 1);
    if (n & 1) {
        dpx c = pal[s[n >> 1]];
        p0[n - 1] = c;
        if (p1) p1[n - 1] = c;
        if (q0) q0[n - 1] = c;
        if (q1) q1[n - 1] = c;
    }
}
void dp_chunky8c(const u8 *src, unsigned bpr, int ox, int oy, int scale, const dpx *pal, const struct dpmap *d,
                 const struct fbr *r, unsigned char *cb, unsigned cbpr)
{
    int w = r->x1 - r->x0;
    if (w <= 0 || r->y1 <= r->y0 || scale < 1)
        return;
    for (int y = r->y0; y < r->y1; y++) {
        dpx *p = at(d, r->x0, y), *q = cb ? (dpx *)(void *)(cb + (u32)y * cbpr + (u32)r->x0 * 4) : 0;
        int sy = (y - oy) / scale, sx0 = r->x0 - ox;
        if (y > r->y0 && (y - 1 - oy) / scale == sy) {     /* the same source row as the line above */
            cpyrow(p, at(d, r->x0, y - 1), w);
            if (q)
                cpyrow(q, p, w);
            continue;
        }
        const u8 *s = src + (u32)sy * bpr;
        if (scale == 1)
            c8row1(p, q, s + sx0, pal, w);
        else if (scale == 2) {
            int two = y + 1 < r->y1 && (y + 1 - oy) / 2 == sy;
            c8dbl(p, two ? at(d, r->x0, y + 1) : 0, q, q && two ? (dpx *)(void *)((u8 *)q + cbpr) : 0, s, sx0, pal, w);
            if (two)
                y++;                    /* (the row below is drawn) */
        } else {
            for (int x = 0; x < w; x++)
                p[x] = pal[s[(sx0 + x) / scale]];
            if (q)
                cpyrow(q, p, w);
        }
    }
}
void dp_chunky8(const u8 *src, unsigned bpr, int ox, int oy, int scale, const dpx *pal, const struct dpmap *d,
                const struct fbr *r)
{
    dp_chunky8c(src, bpr, ox, oy, scale, pal, d, r, 0, 0);
}

/* D137: a row's pixels of c, from the source's column sx on (sx + err / dw), w / dw of a pixel each */
#define RGBROW(T, CONV) do {                                                        \
        const T *s = (const T *)(const void *)row + sx;                             \
        if (w == dw)                                                                \
            for (int n = cw; n; n--) { u32 v = *s++; *p++ = CONV; }                 \
        else if (w * 2 == dw && !e) {                                               \
            for (int n = cw >> 1; n; n--) { u32 v = *s++; v = CONV; *p++ = v, *p++ = v; }   \
            if (cw & 1) { u32 v = *s; *p = CONV; }                                  \
        } else                                                                      \
            for (int n = cw, k = e; n; n--) {                                       \
                u32 v = *s;                                                         \
                *p++ = CONV;                                                        \
                s += q;                                                             \
                if ((k += r) >= dw)                                                 \
                    k -= dw, s++;                                                   \
            }                                                                       \
    } while (0)
void dp_rgb(const void *src, unsigned bpr, int fmt, const dpx *pal, int w, int h, const struct dpmap *d,
            const struct fbr *dst, const struct fbr *c)
{
    int dw = dst->x1 - dst->x0, dh = dst->y1 - dst->y0, cw = c->x1 - c->x0;
    if (dw <= 0 || dh <= 0 || cw <= 0)
        return;
    int q = w / dw, r = w % dw, at0 = (c->x0 - dst->x0) * w, sx = at0 / dw, e = at0 % dw, was = -1;
    for (int y = c->y0; y < c->y1; y++) {
        dpx *p = at(d, c->x0, y);
        int sy = (y - dst->y0) * h / dh;
        if (sy == was) {                /* (the same source row as the line above) */
            cpyrow(p, at(d, c->x0, y - 1), cw);
            continue;
        }
        was = sy;
        const u8 *row = (const u8 *)src + (u32)sy * bpr;
        if (fmt == PIXF_RGB32)
            RGBROW(u32, v & 0xFFFFFFu);
        else if (fmt == PIXF_RGB16)     /* (a gun's top bits again below: white is 255) */
            RGBROW(u16, (v << 8 & 0xF80000) | (v << 3 & 0x070000) | (v << 5 & 0x00FC00) | (v >> 1 & 0x000300) |
                        (v << 3 & 0x0000F8) | (v >> 2 & 0x000007));
        else
            RGBROW(u8, pal[v]);
    }
}

/* D70 stage 7: the dither for the push, by tables (index8's results, exactly: tools/deep-host-test.c compares them).
 * For a gun value v the threshold t (0..15) takes the upper level when t < m[v] (the rule is monotonic in t), so a
 * level is lo[v] + (t < m[v]): 256 values' lo and m for the cube's guns and for the grey ramp (1.3 KB, made once). */
struct d8v { u8 cr, cg, cb, cm, glo, ghi, gm, pad; };  /* a gun value's: the cube index's red (16 + 36 lo), green
                                         * (6 lo) and blue (lo) parts at the lower level, how many thresholds take the
                                         * upper one; the grey ramp's two indices and its count */
static struct d8v *d8t;                /* (malloc's on the first 8-bit push: a deep card of 15-32 bits pays nothing) */
static u8 d8_made;
COLD static void d8_init(void)
{
    for (u32 v = 0; v < 256; v++) {
        u32 m = 0;
        struct d8v *e = &d8t[v];
        e->cb = (u8)(v / 51);
        while (m < 16 && cube1(v, m) > v / 51)
            m++;
        e->cm = (u8)m;
        e->cr = (u8)(16 + 36 * (v / 51));
        e->cg = (u8)(6 * (v / 51));
        int k = 0;                      /* (index8's grey ramp) */
        while (k + 2 < GREYS && grey_lv[k + 1] <= v)
            k++;
        u32 lo = grey_lv[k], hi = grey_lv[k + 1];
        e->glo = grey_ix[k];
        e->ghi = grey_ix[k + 1];
        m = 0;
        if (v >= hi)
            e->glo = e->ghi;
        else
            while (m < 16 && (v - lo) * 32 > (2 * m + 1) * (hi - lo))
                m++;
        e->gm = (u8)m;
    }
    d8_made = 1;
}
/* the pens' exact colours by a small hash (the lowest pen of a colour; 255 in a slot: two colours, search them all) */
static dpx ph_pens[16];
static u8 ph_slot[64], ph_made;
#define PHASH(v) (((v) ^ (v) >> 9 ^ (v) >> 17) & 63)
static int pen_of(dpx v, const dpx *pens)
{
    u32 k = ph_slot[PHASH(v)];
    if (!k)
        return -1;
    if (k != 255)
        return (pens[k - 1] & 0xFFFFFFu) == v ? (int)k - 1 : -1;
    for (int i = 0; i < 16; i++)
        if ((pens[i] & 0xFFFFFFu) == v)
            return i;
    return -1;
}
/* the colours met lately, each with its 16 indices (4 rows x 4 columns of the matrix) as they are needed: a shadow's
 * or a glyph's edge changes colour every pixel, but the same colours come again row after row */
#define DC 2048                         /* (D70 stage 8: 256 thrashed on a theme's screen of some 5,000 colours) */
static struct dce { dpx tag; u16 ok; signed char pen; u8 pad; u8 q[16]; u8 pad2[8]; } *dc;   /* (32 bytes each) */
#define DCH(v) (((v) ^ (v) >> 7 ^ (v) >> 16) & (DC - 1))

/* D70 stage 8: with a theme's ramps the nearest entry is searched among a cell's candidates: the colour cube cut into
 * 32 x 32 x 32 cells of 8 levels a side, each cell's list the entries that can be nearest to some colour in it (the
 * nearest one's farthest corner bounds them: one to three entries, mostly), in their order (the lowest wins a tie, as
 * in index8t); made when a cell is first met (a theme's screen meets a few hundred), in a pool of 16 KB (full: that
 * cell searches every entry) */
#define P8CELLS 32768
#define P8SIDE 8
#define P8POOL 16384
static u16 *p8off;                      /* a cell's count and list at p8pool + off - 1 (0: not made, 0xFFFF: every entry) */
static u8 *p8pool;
static u32 p8used;
static u32 p8made_gen;
COLD static const u8 *p8cell(u32 c, int *n)
{
    if (p8off[c] == 0xFFFF) {
        *n = -1;
        return 0;
    }
    if (!p8off[c]) {
        u32 lo[3] = { (c >> 10) * P8SIDE, (c >> 5 & 31) * P8SIDE, (c & 31) * P8SIDE }, M = ~0u;
        for (int i = 0; i < p8n; i++) {     /* the least, over the entries, of the farthest corner */
            u32 mx = 0;
            for (int k = 0; k < 3; k++) {
                int v = (int)(p8e[i] >> (16 - 8 * k) & 255), a = v - (int)lo[k], b = (int)lo[k] + P8SIDE - 1 - v;
                int m = a > b ? a : b;
                mx += (u32)(m * m);
            }
            if (mx < M)
                M = mx;
        }
        u32 n0 = p8used;
        if (p8used >= P8POOL) {
            p8off[c] = 0xFFFF;
            *n = -1;
            return 0;
        }
        p8used++;                       /* (its count first) */
        for (int i = 0; i < p8n; i++) {
            u32 mn = 0;
            for (int k = 0; k < 3; k++) {
                int v = (int)(p8e[i] >> (16 - 8 * k) & 255), d = v < (int)lo[k] ? (int)lo[k] - v :
                        v > (int)lo[k] + P8SIDE - 1 ? v - (int)lo[k] - (P8SIDE - 1) : 0;
                mn += (u32)(d * d);
            }
            if (mn <= M) {
                if (p8used >= P8POOL || p8used - n0 > 255) {
                    p8used = n0;
                    p8off[c] = 0xFFFF;
                    *n = -1;
                    return 0;
                }
                p8pool[p8used++] = (u8)i;
            }
        }
        p8pool[n0] = (u8)(p8used - n0 - 1);
        p8off[c] = (u16)(n0 + 1);
    }
    *n = p8pool[p8off[c] - 1];
    return p8pool + p8off[c];
}
/* a colour's 16 indices with a theme's ramps (q[k] for the matrix's k-th threshold, bayer[k]); index8t's results */
COLD static void p8fill(dpx v, u8 *q)
{
    int n, e = 0;
    u32 de = ~0u;
    const u8 *l = p8cell((v >> 19 & 31) << 10 | (v >> 11 & 31) << 5 | (v >> 3 & 31), &n);
    if (n < 0)
        for (int i = 0; i < p8n; i++) {
            u32 d = dist2(v, p8e[i]);
            if (d < de)
                de = d, e = i;
        }
    else
        for (int j = 0; j < n; j++) {
            u32 d = dist2(v, p8e[l[j]]);
            if (d < de)
                de = d, e = l[j];
        }
    u32 a, b, dcv, L;
    if (ramp2(v, e, de, &a, &b, &dcv, &L) == 0) {
        for (int k = 0; k < 16; k++)
            q[k] = (u8)(32 * dcv > (2u * bayer[k] + 1) * L ? b : a);
        return;
    }
    for (int k = 0; k < 16; k++) {
        u32 t = bayer[k];
        q[k] = (u8)(DP_P8CUBE + cube5(v >> 16 & 255, t) * 25 + cube5(v >> 8 & 255, t) * 5 + cube5(v & 255, t));
    }
}
static void pack8(u8 *d, const dpx *src, int n, int X, int Y, const dpx *pens)
{
    if (p8n && (!p8off || p8made_gen != p8gen || !d8_made)) {   /* (a theme's ramps: their cells made again) */
        if (!p8off)
            p8off = malloc(P8CELLS * sizeof *p8off);
        if (!p8pool)
            p8pool = malloc(P8POOL);
        if (!p8off || !p8pool) {
            for (int i = 0; i < n; i++)
                d[i] = (u8)dp_index8(src[i], X + i, Y, pens);
            return;
        }
        for (int i = 0; i < P8CELLS; i++)
            p8off[i] = 0;
        p8used = 0;
    }
    if (!d8_made || p8made_gen != p8gen) {
        if (!d8t)
            d8t = malloc(256 * sizeof *d8t);
        if (!dc)
            dc = malloc(DC * sizeof *dc);
        if (!d8t || !dc) {              /* (no memory: the plain rule, a pixel at a time) */
            for (int i = 0; i < n; i++)
                d[i] = (u8)dp_index8(src[i], X + i, Y, pens);
            return;
        }
        if (!d8_made)
            d8_init();
        for (int i = 0; i < DC; i++)
            dc[i].tag = ~0u;            /* (no colour: theirs have the top byte 0) */
        p8made_gen = p8gen;
    }
    int same = ph_made;
    for (int i = 0; i < 16 && same; i++)
        same = ph_pens[i] == (pens[i] & 0xFFFFFFu);
    if (!same) {                        /* (new pens: the hash made again, from pen 15 down so the lowest wins) */
        for (int i = 0; i < 64; i++)
            ph_slot[i] = 0;
        for (int i = 15; i >= 0; i--) {
            dpx v = ph_pens[i] = pens[i] & 0xFFFFFFu;
            u8 *sl = &ph_slot[PHASH(v)];
            u32 k = *sl;
            if (!k || (k != 255 && ph_pens[k - 1] == v))
                *sl = (u8)(i + 1);      /* (free, or the same colour at a higher pen) */
            else if (k != 255)
                *sl = 255;              /* (two colours here) */
        }
        for (int i = 0; i < DC; i++)
            dc[i].tag = ~0u;            /* (the pens' indices are kept with the colours) */
        ph_made = 1;
    }
    const u8 *bt = bayer + (Y & 3) * 4;
    u32 yb = (u32)(Y & 3) << 2;
    const struct d8v *T = d8t;
    struct dce *C = dc;
#if defined(__m68k__)
    __asm__("" : "+a"(T), "+a"(C));     /* (the tables through a register: no absolute address and index a look-up) */
#endif
    for (int i = 0; i < n;) {
        dpx v = src[i];
        int k = 1;                      /* a run of one colour: its indices made once */
        while (i + k < n && src[i + k] == v)
            k++;
        v &= 0xFFFFFFu;
        struct dce *e = &C[DCH(v)];
        if (e->tag != v) {
            e->tag = v;
            e->ok = 0;
            e->pen = (signed char)pen_of(v, pens);
            if (e->pen < 0 && p8n) {    /* (a theme's ramps: the search once a colour, its 16 indices at once) */
                p8fill(v, e->q);
                e->ok = 0xFFFF;
            }
        }
        u8 *q = e->q + yb;              /* this row's four: q[column & 3] */
        for (int j = 0; j < 4 && j < k; j++) {
            u32 ph = (u32)(X + i + j) & 3;
            if (e->ok >> (yb + ph) & 1)
                continue;
            u32 t = bt[ph], r = v >> 16, g = v >> 8 & 255, b = v & 255;
            const struct d8v *R = &T[r], *G = &T[g], *B = &T[b];
            if (e->pen >= 0)
                q[ph] = (u8)e->pen;
            else if (r == g && g == b)
                q[ph] = t < R->gm ? R->ghi : R->glo;
            else
                q[ph] = (u8)(R->cr + (t < R->cm ? 36 : 0) + G->cg + (t < G->cm ? 6 : 0) + B->cb + (t < B->cm));
            e->ok |= (u16)(1u << (yb + ph));
        }
        u8 *o = d + i;
        int j = 0;
        if (k >= 8) {                   /* (a long run: four pixels a write, from an aligned byte) */
            for (; ((unsigned long)(o + j) & 3) != 0; j++)
                o[j] = q[(u32)(X + i + j) & 3];
            u8 pat[4];
            for (int m = 0; m < 4; m++)
                pat[m] = q[(u32)(X + i + j + m) & 3];
            u32 pw;
            __builtin_memcpy(&pw, pat, 4);
            for (; j + 4 <= k; j += 4)
                *(u32 *)(void *)(o + j) = pw;
        }
        for (; j < k; j++)
            o[j] = q[(u32)(X + i + j) & 3];
        i += k;
    }
}

/* a deep pixel as 5-6-5 (red's top five bits, green's six, blue's five) */
static inline u32 c565(u32 v) { return (v >> 8 & 0xF800u) | (v >> 5 & 0x07E0u) | (v >> 3 & 0x001Fu); }
/* n pixels of src as longs of a 32-bit card whose bytes are not the deep bitmap's own order (the PiStorm's picture is
 * B G R 0): a write a pixel, a run of one colour converted once. A byte at a time it was four writes past the cache and
 * a look at the format for every pixel: about 2 s for 1280 x 1024 on a 68060 of 50 MHz (docs/d70-zenith.md 4.3) */
static inline u32 c8888(int f, u32 v)
{
    u32 w = f == RGBFB_B8G8R8A8 ? __builtin_bswap32(v) : f == RGBFB_R8G8B8A8 ? v << 8
          : f == RGBFB_A8B8G8R8 ? __builtin_bswap32(v << 8) : v;        /* the long as a big-endian CPU writes it */
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return w;
#else
    return __builtin_bswap32(w);
#endif
}
static inline __attribute__((always_inline)) void pack32(int f, u32 *o, const dpx *src, int n)
{
    if (n <= 0)
        return;
    u32 last = ~*src, w = 0;
    for (; n > 0; n--) {
        u32 v = *src++;
        if (v != last) {
            last = v;
            w = c8888(f, v & 0xFFFFFFu);
        } else                          /* (two alike: a run, most likely; a picture's pixels never look ahead) */
            for (; n > 4 && src[0] == v && src[1] == v && src[2] == v && src[3] == v; n -= 4, src += 4) {
                *o++ = w;
                *o++ = w;
                *o++ = w;
                *o++ = w;
            }
        *o++ = w;
    }
}
/* n pixels of src into the card's bytes at d, the first at card column X of card row Y */
static void pack(const struct dpcard *c, u8 *d, const dpx *src, int n, int X, int Y, const dpx *pens)
{
    switch (c->format) {
    case RGBFB_A8R8G8B8:
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        if (((unsigned long)d & 3) == 0)
            copy32((u32 *)(void *)d, src, n);   /* the deep bitmap's own bytes: X R G B */
        else
            memcpy(d, src, (unsigned long)n * 4);
        return;
#endif
        /* fall through */
    case RGBFB_A8B8G8R8: case RGBFB_R8G8B8A8: case RGBFB_B8G8R8A8: case RGBFB_R8G8B8: case RGBFB_B8G8R8: {
        int f = c->format;
        if (((unsigned long)d & 3) == 0 && f != RGBFB_R8G8B8 && f != RGBFB_B8G8R8) {
            u32 *o = (u32 *)(void *)d;
            if (f == RGBFB_B8G8R8A8)            /* (a loop each: the format is not looked at again) */
                pack32(RGBFB_B8G8R8A8, o, src, n);
            else if (f == RGBFB_R8G8B8A8)
                pack32(RGBFB_R8G8B8A8, o, src, n);
            else
                pack32(f == RGBFB_A8B8G8R8 ? RGBFB_A8B8G8R8 : RGBFB_A8R8G8B8, o, src, n);
            return;
        }
        while (n--) {
            u32 v = *src++;
            u8 r = (u8)(v >> 16), g = (u8)(v >> 8), b = (u8)v;
            switch (f) {
            case RGBFB_A8R8G8B8: d[0] = 0; d[1] = r; d[2] = g; d[3] = b; d += 4; break;
            case RGBFB_A8B8G8R8: d[0] = 0; d[1] = b; d[2] = g; d[3] = r; d += 4; break;
            case RGBFB_R8G8B8A8: d[0] = r; d[1] = g; d[2] = b; d[3] = 0; d += 4; break;
            case RGBFB_B8G8R8A8: d[0] = b; d[1] = g; d[2] = r; d[3] = 0; d += 4; break;
            case RGBFB_R8G8B8:   d[0] = r; d[1] = g; d[2] = b; d += 3; break;
            default:             d[0] = b; d[1] = g; d[2] = r; d += 3; break;
            }
        }
        return;
    }
    case RGBFB_R5G6B5PC: case RGBFB_R5G6B5: {   /* D70 stage 7: the Picasso II's (PC) and the big-endian 5-6-5 */
        int pc = c->format == RGBFB_R5G6B5PC;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        int swap = pc;                  /* (a word stored as the card's two bytes: swapped for PC on a big-endian) */
#else
        int swap = !pc;
#endif
        if (((unsigned long)d & 1) == 0) {
            /* dpy-speed: two pixels a long write, each pair converted in registers; a pair of one colour that the
             * last pair had (a fill, a window's background) is written as it was. The old loop's run search and its
             * branches a pixel took about 130 cycles a pixel of a picture on a 68020 */
            u16 *o = (u16 *)(void *)d;
            if (((unsigned long)o & 2) && n > 0) {
                u32 w = c565(*src++);
                *o++ = (u16)(swap ? (w << 8 | w >> 8) : w);
                n--;
            }
            u32 *ol = (u32 *)(void *)o, last = ~0u, lw = 0;
            for (; n >= 2; n -= 2, src += 2) {
                u32 a = src[0], b = src[1];
                if (a == b) {
                    if (a != last) {
                        last = a;
                        lw = c565(a);
                        lw |= lw << 16;
                        if (swap)
                            lw = (lw & 0x00FF00FFu) << 8 | (lw >> 8 & 0x00FF00FFu);
                    }
                    *ol++ = lw;
                    while (n >= 4 && src[2] == a && src[3] == a) {      /* (the run goes on: only stores) */
                        *ol++ = lw;
                        n -= 2, src += 2;
                    }
                    continue;
                }
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
                u32 x = c565(a) << 16 | c565(b);        /* (the first pixel at the lower address) */
#else
                u32 x = c565(b) << 16 | c565(a);
#endif
                if (swap)
                    x = (x & 0x00FF00FFu) << 8 | (x >> 8 & 0x00FF00FFu);
                *ol++ = x;
            }
            if (n > 0) {
                u32 w = c565(*src);
                *(u16 *)(void *)ol = (u16)(swap ? (w << 8 | w >> 8) : w);
            }
            return;
        }
        for (; n > 0; n--, d += 2) {    /* (a card row at an odd address: never seen, kept right) */
            u32 w = c565(*src++);
            d[pc] = (u8)(w >> 8);       /* PC: the low byte first */
            d[!pc] = (u8)w;
        }
        return;
    }
    case RGBFB_R5G5B5: case RGBFB_R5G5B5PC: case RGBFB_B5G6R5PC: case RGBFB_B5G5R5PC: {
        int f = c->format, pc = f != RGBFB_R5G5B5;
        int six = f == RGBFB_B5G6R5PC;
        int swap = f == RGBFB_B5G6R5PC || f == RGBFB_B5G5R5PC;
        while (n--) {
            u32 v = *src++, r = v >> 19 & 31, g = v >> 8 & 255, b = v >> 3 & 31, w;
            if (swap)
                w = r, r = b, b = w;
            w = six ? r << 11 | (g >> 2) << 5 | b : r << 10 | (g >> 3) << 5 | b;
            d[pc ? 1 : 0] = (u8)(w >> 8);   /* PC: the low byte first */
            d[pc ? 0 : 1] = (u8)w;
            d += 2;
        }
        return;
    }
    case RGBFB_CLUT:                    /* the 8-bit fallback: a pen's colour exactly, else dithered */
        pack8(d, src, n, X, Y, pens);
        return;
    }
}

/* the pointer's pixels over a row of the card (row k of its picture), the row's first card column X0, n pixels; the
 * picture's column i at card columns from fb_up(px, q) on, each q/2 wide (q 2: none) */
static int put_ptr(const struct dpptr *p, int q, dpx *row, int X0, int n, int Y)
{
    int PX = fb_up(p->x, q), PY = fb_up(p->y, q), PW = fb_up(p->w, q), PH = fb_up(p->h, q);
    if (Y < PY || Y >= PY + PH || PX >= X0 + n || PX + PW <= X0)
        return 0;
    const dpx *l = p->img + (u32)(2 * (Y - PY) / q) * (u32)p->w;
    for (int X = PX > X0 ? PX : X0; X < PX + PW && X < X0 + n; X++)
        row[X - X0] = over(l[2 * (X - PX) / q], row[X - X0]);
    return 1;
}

void dp_put(const struct dpcard *c, const struct dpmap *s, const struct fbr *rr, const struct dpptr *p,
            const dpx *pens)
{
    struct fbr r = *rr;
    if (r.x0 < 0) r.x0 = 0;
    if (r.y0 < 0) r.y0 = 0;
    if (r.x1 > c->w) r.x1 = (short)c->w;
    if (r.y1 > c->h) r.y1 = (short)c->h;
    if (r.x0 >= r.x1 || r.y0 >= r.y1)
        return;
    int q = c->q > 2 && c->row ? c->q : 2;
    int X0 = fb_up(r.x0, q), X1 = fb_up(r.x1, q), Y0 = fb_up(r.y0, q), Y1 = fb_up(r.y1, q);
    if (q > 2) {
        if (X1 > c->pw) X1 = c->pw;
        if (Y1 > c->ph) Y1 = c->ph;
    }
    int ptr = p && p->img && p->w > 0 && p->h > 0 && p->w <= DP_PTRMAX && p->h <= DP_PTRMAX && c->row;
    for (int Y = Y0; Y < Y1; Y++) {
        int sy = 2 * Y / q;
        const dpx *src = at(s, r.x0, sy);
        u8 *d = c->base + (u32)Y * c->bpr + (u32)X0 * c->bpp;
        if (q == 2 && !(ptr && Y >= p->y && Y < p->y + p->h && p->x < X1 && p->x + p->w > X0)) {
            pack(c, d, src, X1 - X0, X0, Y, pens);      /* the plain case: straight from the bitmap */
            continue;
        }
        dpx *row = c->row;
        if (q == 2)
            memcpy(row, src, (unsigned long)(X1 - X0) * 4);
        else
            for (int X = X0; X < X1; X++)
                row[X - X0] = s->p[(u32)sy * s->stride + (u32)(2 * X / q)];
        if (ptr)
            put_ptr(p, q, row, X0, X1 - X0, Y);
        pack(c, d, row, X1 - X0, X0, Y, pens);
    }
}
