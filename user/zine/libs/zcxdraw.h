/* SPDX-License-Identifier: GPL-2.0-only */
/* Drawing on a graphics card's BitMaps, included by cybergraphics.c (DESIGN D137, docs/d137-zine-rtg.md 3): what
 * graphics.library's calls hand over (struct cx_ops), the formats read and written a row at a time. */
#include "../zcx.h"
#include "../bblit.h"

const struct cx_ops *gx_cx;             /* (this library's own view: the ops, for cx_fmt's users here) */
static const struct cx_rt *rt;
static int locked, touched;
static struct slot {                    /* a palette and, made when a colour is first looked for, the way back to its pens */
    u32 pal[256];
    u8 ok;
    u16 hash[512];                      /* a pen + 1 by its 5-6-5 colour */
    u8 tab[4096], kind[4096];           /* 12 bits of a colour: the nearest pen, when looked for */
} *slots;
static int over;                        /* FillPixelArray: the colour itself, not a pen's */
static u32 over_rgb;

static u32 c16(u32 c) { return (c >> 8 & 0xF800) | (c >> 5 & 0x07E0) | (c >> 3 & 31); }
static u32 c24(u32 v)                   /* 5-6-5 widened: white is white */
{
    u32 r = v >> 11 & 31, g = v >> 5 & 63, b = v & 31;
    return (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
}
static struct slot *slot_of(const u8 *bm) { u32 s = P16(bm, 6) >> 4 & 15; return &slots[s < CX_NPAL ? s : CX_DESK]; }
static u32 hash(u32 v16) { return (v16 ^ v16 >> 7) & 511; }
static void slot_new(struct slot *s)
{
    for (int i = 0; i < 512; i++)
        s->hash[i] = 0;
    for (int i = 0; i < 4096; i++)
        s->kind[i] = 0;
    for (int i = 0; i < 256; i++) {
        u32 h = hash(c16(s->pal[i]));
        while (s->hash[h])
            h = (h + 1) & 511;
        s->hash[h] = (u16)(i + 1);
    }
    s->ok = 1;
}
/* the pen of colour c (exact: its 24 bits, or the 16 a pixel of that format has kept), else the nearest */
static u32 pen_for(struct slot *s, u32 c, int is16)
{
    c &= 0xFFFFFF;
    if (!s->ok)
        slot_new(s);
    u32 v16 = c16(c);
    for (u32 h = hash(v16); s->hash[h]; h = (h + 1) & 511) {
        u32 p = s->hash[h] - 1u;
        if (is16 ? c16(s->pal[p]) == v16 : (s->pal[p] & 0xFFFFFF) == c)
            return p;
    }
    u32 i = (c >> 12 & 0xF00) | (c >> 8 & 0xF0) | (c >> 4 & 15);
    if (!s->kind[i]) {
        int r = (int)(i >> 8) * 17, g = (int)(i >> 4 & 15) * 17, b = (int)(i & 15) * 17;
        u32 bd = ~0u;
        for (u32 k = 0; k < 256 && bd; k++) {
            int dr = (int)(s->pal[k] >> 16 & 255) - r, dg = (int)(s->pal[k] >> 8 & 255) - g, db = (int)(s->pal[k] & 255) - b;
            u32 d = (u32)(dr * dr * 3 + dg * dg * 4 + db * db * 2);
            if (d < bd)
                bd = d, s->tab[i] = (u8)k;
        }
        s->kind[i] = 1;
    }
    return s->tab[i];
}
/* the pixel a pen is on bm (f its format) */
static u32 pixel_of(const u8 *bm, int f, u32 pen)
{
    struct slot *s = slot_of(bm);
    if (f == CX_LUT8)
        return over ? pen_for(s, over_rgb, 0) : pen & 255;
    u32 c = over ? over_rgb & 0xFFFFFF : s->pal[pen & 255] & 0xFFFFFF;
    return f == CX_RGB16 ? c16(c) : c;
}
static u8 *at(const u8 *bm, int f, int x, int y) { return (u8 *)P32(bm, 8) + (u32)y * P16(bm, 0) + ((u32)x << f); }

#pragma GCC push_options
#pragma GCC optimize("O2")
static void run(u8 *p, int f, u32 v, u32 n)     /* n pixels v */
{
    u32 w = f == CX_LUT8 ? v * 0x01010101u : f == CX_RGB16 ? v << 16 | v : v;
    n <<= f;
    for (; n && ((u32)p & 3); n--)
        *p++ = (u8)(w >> 24), w = w << 8 | w >> 24;
    u32 *q = (u32 *)p;
    for (; n >= 16; n -= 16, q += 4)
        q[0] = w, q[1] = w, q[2] = w, q[3] = w;
    for (; n >= 4; n -= 4)
        *q++ = w;
    for (p = (u8 *)q; n; n--)
        *p++ = (u8)(w >> 24), w = w << 8 | w >> 24;
}
static void flip(u8 *p, int f, u32 v, u32 n)    /* n pixels exclusive-or v */
{
    if (f == CX_LUT8)
        while (n--) *p++ ^= (u8)v;
    else if (f == CX_RGB16)
        for (u16 *q = (u16 *)p; n--; ) *q++ ^= (u16)v;
    else
        for (u32 *q = (u32 *)p; n--; ) *q++ ^= v;
}
static void move(u8 *d, const u8 *s, u32 n)     /* the two may overlap */
{
    if (d == s)
        return;
    if (d < s || d >= s + n) {
        for (; n && ((u32)d & 3); n--) *d++ = *s++;
        for (; n >= 16; n -= 16, d += 16, s += 16)
            ((u32 *)d)[0] = ((const u32 *)s)[0], ((u32 *)d)[1] = ((const u32 *)s)[1],
            ((u32 *)d)[2] = ((const u32 *)s)[2], ((u32 *)d)[3] = ((const u32 *)s)[3];
        for (; n >= 4; n -= 4, d += 4, s += 4) *(u32 *)d = *(const u32 *)s;
        while (n--) *d++ = *s++;
        return;
    }
    d += n, s += n;
    for (; n && ((u32)d & 3); n--) *--d = *--s;
    for (; n >= 4; n -= 4) d -= 4, s -= 4, *(u32 *)d = *(const u32 *)s;
    while (n--) *--d = *--s;
}
#pragma GCC pop_options
static u32 ones(int f, u32 mask) { return f == CX_LUT8 ? mask & 255 : f == CX_RGB16 ? 0xFFFF : 0xFFFFFF; }

static void o_fill(u8 *bm, int x0, int y0, int x1, int y1, u32 pen, u32 mode, u32 mask)
{
    int f = cx_fmt(bm) - 1;
    u32 v = pixel_of(bm, f, pen), n = (u32)(x1 - x0 + 1);
    int part = f == CX_LUT8 && (mask & 255) != 255;
    for (int y = y0; y <= y1; y++) {
        u8 *p = at(bm, f, x0, y);
        if (mode & 2)
            flip(p, f, ones(f, mask), n);
        else if (!part)
            run(p, f, v, n);
        else
            for (u32 i = 0; i < n; i++)
                p[i] = (u8)((p[i] & ~mask) | (v & mask));
    }
}
static void put1(u8 *p, int f, u32 v, u32 mask)
{
    if (f == CX_LUT8) *p = (u8)((*p & ~mask) | (v & mask));
    else if (f == CX_RGB16) *(u16 *)p = (u16)v;
    else *(u32 *)p = v;
}
static void o_dot(u8 *bm, int x, int y, u32 pen, u32 mode, u32 mask)
{
    int f = cx_fmt(bm) - 1;
    u8 *p = at(bm, f, x, y);
    if (mode & 2)
        flip(p, f, ones(f, mask), 1);
    else
        put1(p, f, pixel_of(bm, f, pen), mask);
}
/* a row of n pixels under the bits of src from bit on: the 1s in v1, or complemented; the 0s in v0 when both */
#pragma GCC push_options
#pragma GCC optimize("O2")
static void bitrow(u8 *p, int f, const u8 *src, u32 bit, int n, u32 inv, u32 v1, u32 v0, u32 mode, u32 mask)
{
    int comp = mode & 2, both = (mode & 3) == 1, plain = !comp && (f != CX_LUT8 || (mask & 255) == 255);
    u32 xo = ones(f, mask), b = 0;
    const u8 *q = src ? src + (bit >> 3) : 0;
    bit &= 7;
    for (int left = 0; n > 0; n--, p += 1u << f, b <<= 1, left--) {
        if (!left) {
            b = ((q ? *q++ : 0) ^ inv) << bit & 255, left = 8 - (int)bit, bit = 0;
            if (!b && !both) {          /* (nothing in the rest of this byte) */
                int k = left < n ? left : n;
                p += (u32)(k - 1) << f, n -= k - 1, left = 1;
                continue;
            }
        }
        int on = (b & 0x80) != 0;
        if (!on && !both)
            continue;
        if (comp)
            flip(p, f, xo, 1);
        else if (!plain)
            put1(p, f, on ? v1 : v0, mask);
        else if (f == CX_ARGB32)
            *(u32 *)p = on ? v1 : v0;
        else if (f == CX_RGB16)
            *(u16 *)p = (u16)(on ? v1 : v0);
        else
            *p = (u8)(on ? v1 : v0);
    }
}
#pragma GCC pop_options
static void o_bits(u8 *bm, int x, int y, int w, int h, const u8 *src, int mod, int bit, u32 fg, u32 bg, u32 mode, u32 mask,
                   const struct cx_clip *c)
{
    int f = cx_fmt(bm) - 1, W = P16(bm, 0) >> f, H = P16(bm, 2);
    int l = c->x0 > 0 ? c->x0 : 0, t = c->y0 > 0 ? c->y0 : 0, r = c->x1 < W ? c->x1 + 1 : W, b = c->y1 < H ? c->y1 + 1 : H;
    int x1 = x + w < r ? x + w : r, y1 = y + h < b ? y + h : b;
    if (x < l) bit += l - x, x = l;
    if (y < t) src = src ? src + (t - y) * mod : 0, y = t;
    u32 v1 = pixel_of(bm, f, fg), v0 = pixel_of(bm, f, bg);
    for (; x < x1 && y < y1; y++, src = src ? src + mod : 0)
        bitrow(at(bm, f, x, y), f, src, (u32)bit, x1 - x, mode & 4 ? 255 : 0, v1, v0, mode, mask);
}
static u32 o_get(const u8 *bm, int x, int y);
static void o_pat(u8 *bm, int x0, int y0, int x1, int y1, const u8 *rp, u32 pen, u32 mode)
{
    int f = cx_fmt(bm) - 1, sz = (s8)rp[29];
    const u16 *pat = (const u16 *)P32(rp, 8);
    u32 rows = 1u << ((sz < 0 ? -sz : sz) & 15), v1 = pixel_of(bm, f, pen), v0 = pixel_of(bm, f, rp[26]);
    if (sz < 0) {                       /* (29.20) a pattern for each plane: each column's own pen */
        u32 n = P8(bm, 5) > 8 ? 8 : P8(bm, 5), all = (1u << n) - 1;
        for (int y = y0; y <= y1; y++)
            for (int i = 0; i < 16 && x0 + i <= x1; i++) {
                u32 m = 0, b = 15 - ((u32)(x0 + i) & 15);
                for (u32 k = 0; k < n; k++)
                    m |= (u32)(pat[k * rows + ((u32)y & (rows - 1))] >> b & 1) << k;
                u32 v = pixel_of(bm, f, ((pen & m) | (rp[26] & ~m)) & all);
                for (int x = x0 + i; x <= x1; x += 16) {
                    if ((mode & 3) != 1) {
                        u32 o = o_get(bm, x, y);
                        v = pixel_of(bm, f, mode & 2 ? o ^ m : ((pen & m) | (o & ~m)) & 255);
                    }
                    put1(at(bm, f, x, y), f, v, rp[24]);
                }
            }
        return;
    }
    for (int y = y0; y <= y1; y++) {
        u32 pw = pat[(u32)y & (rows - 1)], two = pw << 16 | pw;
        for (int x = x0; x <= x1; ) {   /* (32 pixels of it, from a column that is the pattern's first) */
            int k = 32 - (x & 15) < x1 - x + 1 ? 32 - (x & 15) : x1 - x + 1;
            bitrow(at(bm, f, x, y), f, (const u8 *)&two, (u32)x & 15, k, 0, v1, v0, mode & 3, rp[24]);
            x += k;
        }
    }
}
static u32 o_get(const u8 *bm, int x, int y)
{
    int f = cx_fmt(bm) - 1;
    const u8 *p = at(bm, f, x, y);
    return f == CX_LUT8 ? *p : pen_for(slot_of(bm), f == CX_RGB16 ? c24(*(const u16 *)p) : *(const u32 *)p, f == CX_RGB16);
}

/* ---- a row of any BitMap as the pixels of another ---- */
static const u32 spread4[16] = { 0, 1, 0x100, 0x101, 0x10000, 0x10001, 0x10100, 0x10101, 0x1000000, 0x1000001, 0x1000100,
                                 0x1000101, 0x1010000, 0x1010001, 0x1010100, 0x1010101 };
static void planar_row(const u8 *s, int sx, int sy, int n, u8 *o)      /* n pens; o has room for 7 before and 7 after */
{
    u32 bpr = P16(s, 0), d = P8(s, 5) > 8 ? 8 : P8(s, 5);
    int b0 = sx >> 3, b1 = (sx + n + 7) >> 3;
    u32 *q = (u32 *)o;
    for (int b = b0; b < b1; b++, q += 2) {
        u32 hi = 0, lo = 0;
        for (u32 k = 0; k < d; k++) {
            u32 p = P32(s, 8 + 4 * k), v = p == ~0u ? 255 : p ? ((const u8 *)p)[(u32)sy * bpr + (u32)b] : 0;
            hi |= spread4[v >> 4] << k, lo |= spread4[v & 15] << k;
        }
        q[0] = hi, q[1] = lo;
    }
}
/* n pixels of s from (sx, sy), as d's (df its format, -1 planar: pens) at o; raw: s has one plane and its bits are all or
 * nothing. px room for planar_row */
static void get_row(const u8 *s, int sx, int sy, int n, const u8 *d, int df, int raw, u32 *o, u8 *px)
{
    int sf = cx_fmt(s) - 1;
    if (sf < 0 || sf == CX_LUT8) {
        const u8 *p = px;
        if (sf < 0)
            planar_row(s, sx, sy, n, px), p += sx & 7;
        else
            p = at(s, sf, sx, sy);
        if (raw)
            for (int i = 0; i < n; i++) o[i] = p[i] ? ~0u : 0;
        else if (df <= CX_LUT8)
            for (int i = 0; i < n; i++) o[i] = p[i];
        else {
            const u32 *t = slot_of(sf < 0 ? d : s)->pal;
            if (df == CX_ARGB32)
                for (int i = 0; i < n; i++) o[i] = t[p[i]] & 0xFFFFFF;
            else
                for (int i = 0; i < n; i++) o[i] = c16(t[p[i]]);
        }
        return;
    }
    struct slot *sl = slot_of(df == CX_LUT8 ? d : s);
    const u16 *h = (const u16 *)at(s, sf, sx, sy);
    const u32 *l = (const u32 *)h;
    if (sf == df)
        for (int i = 0; i < n; i++) o[i] = sf == CX_RGB16 ? h[i] : l[i];
    else if (df == CX_RGB16)
        for (int i = 0; i < n; i++) o[i] = c16(l[i]);
    else if (df == CX_ARGB32)
        for (int i = 0; i < n; i++) o[i] = c24(h[i]);
    else {                              /* (a picture's rows have the same colour again and again) */
        u32 was = ~0u, pen = 0;
        for (int i = 0; i < n; i++) {
            u32 c = sf == CX_RGB16 ? h[i] : l[i] & 0xFFFFFF;
            if (c != was)
                was = c, pen = pen_for(sl, sf == CX_RGB16 ? c24(c) : c, sf == CX_RGB16);
            o[i] = pen;
        }
    }
}
/* n pixels v into d at (x, y) by a minterm (its B: v, C: what is there); bits room for a plane's row */
static void put_row(u8 *d, int df, int x, int y, int n, const u32 *v, u32 mt, u32 mask, u8 *bits)
{
    if (df < 0) {
        struct bb_mt m = bb_minterm(mt);
        for (u32 k = 0; k < P8(d, 5) && k < 8; k++) {
            u8 *p = (u8 *)P32(d, 8 + 4 * k);
            if (!p || p == (u8 *)~0u || !(mask >> k & 1))
                continue;
            for (int i = 0; i < n; i += 8) {
                u32 b = 0;
                for (int j = i; j < i + 8; j++)
                    b = b << 1 | (j < n ? v[j] >> k & 1 : 0);
                bits[i >> 3] = (u8)b;
            }
            bb_row(p + (u32)y * P16(d, 0), x, bits, 0, n, 0, &m);
        }
        return;
    }
    u8 *p = at(d, df, x, y);
    u32 all = ones(df, mask);
    if ((mt & 0xF0) == 0xC0 && all == ones(df, 255)) {
        if (df == CX_ARGB32)
            for (int i = 0; i < n; i++) ((u32 *)p)[i] = v[i];
        else if (df == CX_RGB16)
            for (int i = 0; i < n; i++) ((u16 *)p)[i] = (u16)v[i];
        else
            for (int i = 0; i < n; i++) p[i] = (u8)v[i];
        return;
    }
    u32 bc = mt & 0x80 ? ~0u : 0, bn = mt & 0x40 ? ~0u : 0, nc = mt & 0x20 ? ~0u : 0, nn = mt & 0x10 ? ~0u : 0;
    for (int i = 0; i < n; i++, p += 1u << df) {
        u32 b = v[i], c = df == CX_LUT8 ? *p : df == CX_RGB16 ? *(u16 *)p : *(u32 *)p;
        u32 r = (b & c & bc) | (b & ~c & bn) | (~b & c & nc) | (~b & ~c & nn);
        put1(p, df, (r & all) | (c & ~all), ~0u);
    }
}
static u32 *rows;                       /* one row's room, kept; a second user at the same time (an interrupt of the program's) has its own */
static u32 rowsn;
static u8 rowsbusy;
static u32 *rows_get(int n, u8 **px)
{
    u32 k = (u32)n + 16, *r;            /* the values, then 8 pens before and after the row, or its bits */
    if (rowsbusy)
        r = (u32 *)AllocVec(k * 5, MEMF_PUBLIC);
    else {
        if (k > rowsn) {
            u32 *q = (u32 *)AllocVec(k * 5, MEMF_PUBLIC);
            if (!q)
                return 0;
            if (rows)
                FreeVec(rows);
            rows = q, rowsn = k;
        }
        rowsbusy = 1, r = rows;
    }
    *px = r ? (u8 *)(r + k) : 0;
    return r;
}
static void rows_free(u32 *r)
{
    if (r == rows)
        rowsbusy = 0;
    else
        FreeVec(r);
}
static void o_blit(const u8 *s, int sx, int sy, u8 *d, int dx, int dy, int w, int h, u32 mt, u32 mask)
{
    int sf = cx_fmt(s) - 1, df = cx_fmt(d) - 1, copy = (mt & 0xF0) == 0xC0, up = P32(s, 8) == P32(d, 8) && dy > sy;
    if (sf == df && sf >= 0 && copy && (df != CX_LUT8 || (mask & 255) == 255)) {
        for (int i = 0; i < h; i++) {
            int y = up ? h - 1 - i : i;
            move(at(d, df, dx, dy + y), at(s, sf, sx, sy + y), (u32)w << sf);
        }
        return;
    }
    int wx, wy;
    if (df > CX_LUT8 && ((mt & 0xF0) == 0 || (mt & 0xF0) == 0xF0) && rt->win_bm(d, &wx, &wy)) {
        /* cleared or set, whatever the source: a window's pens (28), as a backfill hook fills it: all but the pen's planes
         * cleared, then those set */
        u32 m = mask & 255, on = mt & 0xF0 ? m : 0, was = ~0u, c = 0;
        for (int y = dy; y < dy + h; y++) {
            u8 *p = at(d, df, dx, y);
            if (m == 255)
                run(p, df, pixel_of(d, df, on), w);
            else
                for (int x = dx; x < dx + w; x++, p += 1u << df) {
                    u32 is = df == CX_RGB16 ? *(u16 *)p : *(u32 *)p;
                    if (is != was)
                        was = is, c = pixel_of(d, df, (o_get(d, x, y) & ~m) | on);
                    put1(p, df, c, ~0u);
                }
        }
        return;
    }
    u8 *px;
    u32 *v = rows_get(w, &px);
    if (!v)
        return;
    for (int i = 0; i < h; i++) {
        int y = up ? h - 1 - i : i;
        get_row(s, sx, sy + y, w, d, df, sf < 0 && !copy && P8(s, 5) == 1, v, px);
        put_row(d, df, dx, dy + y, w, v, mt, mask, px);
    }
    rows_free(v);
}
static int width_of(const u8 *bm) { int f = cx_fmt(bm); return f ? P16(bm, 0) >> (f - 1) : P16(bm, 0) * 8; }
static void o_scale(const u8 *s, int sx, int sy, int sw, int sh, u8 *d, int dx, int dy, int dw, int dh)
{
    int df = cx_fmt(d) - 1, SW = width_of(s), n = dw, was = -1;
    if (sx >= SW || dx >= width_of(d))
        return;
    if (dx + n > width_of(d))
        n = width_of(d) - dx;
    int have = sx + sw > SW ? SW - sx : sw;
    u8 *px;
    u32 *v = rows_get(sw + n, &px), *o = v + sw;
    if (!v)
        return;
    for (int y = 0; y < dh && dy + y < P16(d, 2); y++) {
        int fy = sy + (int)((u32)y * (u32)sh / (u32)dh), e = 0, x = 0;
        if (fy >= P16(s, 2))
            break;
        if (fy != was) {
            get_row(s, sx, fy, have, d, df, 0, v, px);
            for (int i = 0; i < n; i++) {
                o[i] = x < have ? v[x] : 0;
                for (e += sw; e >= dw; e -= dw)
                    x++;
            }
            was = fy;
        }
        put_row(d, df, dx, dy + y, n, o, 0xC0, 255, px);
    }
    rows_free(v);
}
static u32 *o_pal(int s) { return slots[s & 7].pal; }
static void o_palnew(int s) { slots[s & 7].ok = 0; }

/* ---- the modes ---- */
static const u16 sizes[][2] = { { 320, 200 }, { 320, 240 }, { 320, 256 }, { 400, 300 }, { 512, 384 }, { 640, 400 }, { 640, 480 },
                                { 640, 512 }, { 800, 600 }, { 1024, 768 }, { 1280, 800 } };
#define NSIZE (sizeof sizes / sizeof sizes[0])
static int o_mode(u32 id, int *w, int *h)
{
    u32 i = id >> 16 & 0xFF, f = id >> 8 & 0xFF;
    if ((id & 0xFF0000FFu) != CX_IDS || i >= NSIZE || f > CX_ARGB32)
        return -1;
    if (w)
        *w = sizes[i][0], *h = sizes[i][1];
    return (int)f;
}
static u32 o_next(u32 id)
{
    u32 i = 0, f = 0;
    if (id) {
        i = (id >> 16 & 0xFF) + 1, f = id >> 8 & 0xFF;
        if (i >= NSIZE)
            i = 0, f++;
    }
    return f > CX_ARGB32 ? 0 : CX_IDS | i << 16 | f << 8;
}
static void o_name(u32 id, char *d)     /* "Card: 800 x 600, 16 bits" */
{
    int v[3], f = o_mode(id, &v[0], &v[1]);
    static const char *const part[4] = { "Card: ", " x ", ", ", " bits" };
    v[2] = f < 0 ? 0 : (int)CX_DEPTH(f);
    for (int k = 0; k < 4; k++) {
        for (const char *p = part[k]; *p; ) *d++ = *p++;
        if (k < 3) {
            char t[6];
            int n = 0;
            do t[n++] = (char)('0' + v[k] % 10); while ((v[k] /= 10) && n < 6);
            while (n) *d++ = t[--n];
        }
    }
    *d = 0;
}
static const struct cx_ops ops = { CX_ABI, o_fill, o_pat, o_bits, o_dot, o_get, o_blit, o_scale, o_pal, o_palnew, o_mode, o_next, o_name,
                                   &locked, &touched };
u32 c_cx_setup(const struct cx_rt *r)
{
    if (!r || r->abi != CX_ABI || (!slots && !(slots = (struct slot *)AllocVec(CX_NPAL * sizeof *slots, MEMF_PUBLIC | MEMF_CLEAR))))
        return 0;
    rt = r, gx_cx = &ops;
    return (u32)&ops;
}
