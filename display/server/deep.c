/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith's deep bitmap: drawing in 0x00RRGGBB and the push into a card's format (DESIGN D70, docs/d70-zenith.md 4.3;
 * deep.h). The blend, the smooth text and the push are the hot loops; the rest is plain. */
#include "deep.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned u32;

void *memmove(void *, const void *, unsigned long);
void *memcpy(void *, const void *, unsigned long);

static dpx *at(const struct dpmap *b, int x, int y) { return b->p + (u32)y * b->stride + (u32)x; }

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

void dp_fill(const struct dpmap *b, const struct fbr *r, dpx rgb)
{
    rgb &= 0xFFFFFFu;
    for (int y = r->y0; y < r->y1; y++) {
        dpx *p = at(b, r->x0, y);
        for (int n = r->x1 - r->x0; n > 0; n--)
            *p++ = rgb;
    }
}

void dp_blend(const struct dpmap *b, const struct fbr *r, dpx argb)
{
    dpx s = premul(argb, argb >> 24);
    if (!(s >> 24))
        return;
    for (int y = r->y0; y < r->y1; y++) {
        dpx *p = at(b, r->x0, y);
        for (int n = r->x1 - r->x0; n > 0; n--, p++)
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
    for (int j = 0; j < h; j++) {
        int k = up ? h - 1 - j : j;
        memmove(at(d, r->x0, r->y0 + k), at(s, sx, sy + k), w);
    }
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

void dp_mask(const struct dpmap *b, int bx0, int y0, const u8 *mask, int ms, const struct fbr *c, dpx fg, dpx bg)
{
    int nobg = (bg & DP_NOBG) == DP_NOBG;
    fg &= 0xFFFFFFu;
    bg &= 0xFFFFFFu;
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

void dp_cov(const struct dpmap *b, int x, int y, const u8 *cov, int cs, const struct fbr *c, struct dpmix *m, dpx fg,
            dpx bg)
{
    if ((bg & DP_NOBG) == DP_NOBG) {    /* over what is there: a blend where the glyph covers */
        dpx f = fg & 0xFFFFFFu;
        for (int yy = c->y0; yy < c->y1; yy++) {
            const u8 *row = cov + (u32)(yy - y) * (u32)cs;
            dpx *p = at(b, c->x0, yy);
            for (int xx = c->x0; xx < c->x1; xx++, p++) {
                int k = xx - x, v = (row[k >> 1] >> (k & 1 ? 0 : 4)) & 15;
                if (v)
                    *p = over(premul(f, m->a[v]), *p);
            }
        }
        return;
    }
    dp_mixset(m, fg, bg);               /* on a known background: one look-up a pixel (a pixel another glyph inked
                                         * already, where boxes overlap: blended over it, as without a background) */
    const dpx *t = m->c;
    const dpx bgc = m->bg, f = m->fg;
#define COV(q, v) (*(q) = *(q) == bgc ? t[v] : over(premul(f, m->a[v]), *(q)))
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
    for (int y = r->y0; y < r->y1; y++) {
        const dpx *q = at(s, sx, sy + y - r->y0);
        dpx *p = at(d, r->x0, y);
        if (ga == 255)
            for (int n = r->x1 - r->x0; n > 0; n--, p++)
                *p = over(*q++, *p);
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
                for (v &= 0xFFFFFFu; n > 0; n--)
                    *p++ = v;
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
            if (y == y0)
                for (int k = 0; k < n; k++) {
                    dpx v = q[k], b = p[k];
                    ms[k] = v, md[k] = b, p[k] = mr[k] = over(v, b);
                }
            else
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
        CNT(copy ? 0u : (unsigned)n, copy ? 0u : (unsigned)n);
        for (; n > 0; n--, p++) {
            dpx v = row[ix];
            *p = copy ? v & 0xFFFFFFu : over(ga == 255 ? v : fade(v, ga), *p);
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
void dp_pal8(dpx rgb[256], const dpx *pens)
{
    for (int i = 0; i < 16; i++)
        rgb[i] = pens[i] & 0xFFFFFFu;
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

unsigned dp_index8(dpx v, int x, int y, const dpx *pens)
{
    v &= 0xFFFFFFu;
    for (int i = 0; i < 16; i++)
        if ((pens[i] & 0xFFFFFFu) == v)
            return (unsigned)i;
    return index8(v, x, y);
}

/* n pixels of src into the card's bytes at d, the first at card column X of card row Y */
static void pack(const struct dpcard *c, u8 *d, const dpx *src, int n, int X, int Y, const dpx *pens)
{
    switch (c->format) {
    case RGBFB_A8R8G8B8:
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        memcpy(d, src, (unsigned long)n * 4);   /* the deep bitmap's own bytes: X R G B */
        return;
#endif
        /* fall through */
    case RGBFB_A8B8G8R8: case RGBFB_R8G8B8A8: case RGBFB_B8G8R8A8: case RGBFB_R8G8B8: case RGBFB_B8G8R8: {
        int f = c->format;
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
    case RGBFB_R5G6B5: case RGBFB_R5G6B5PC: case RGBFB_R5G5B5: case RGBFB_R5G5B5PC: case RGBFB_B5G6R5PC:
    case RGBFB_B5G5R5PC: {
        int f = c->format, pc = f != RGBFB_R5G6B5 && f != RGBFB_R5G5B5;
        int six = f == RGBFB_R5G6B5 || f == RGBFB_R5G6B5PC || f == RGBFB_B5G6R5PC;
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
    case RGBFB_CLUT: {                  /* the 8-bit fallback: a pen's colour exactly, else dithered */
        dpx last = 0xFF000000u;
        int pen = -1;
        for (int i = 0; i < n; i++) {
            dpx v = src[i] & 0xFFFFFFu;
            if (v != last) {
                last = v;
                pen = -1;
                for (int k = 0; k < 16; k++)
                    if ((pens[k] & 0xFFFFFFu) == v) {
                        pen = k;
                        break;
                    }
            }
            d[i] = (u8)(pen >= 0 ? (u32)pen : index8(v, X + i, Y));
        }
        return;
    }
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
