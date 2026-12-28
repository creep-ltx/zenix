/* SPDX-License-Identifier: GPL-2.0-only */
/* cybergraphics.library for the guest runtime, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 23.34): a graphics card's
 * drawing calls (24-bit colour) onto the guest's windows, which have pens. Every BitMap and mode is said to be none of
 * CyberGraphX's, so a program with a way for the Amiga's own chips takes it; for one without, a colour becomes the nearest
 * pen, or a pattern of two when none is near. Written from CyberGraphX's autodoc and its names and numbers; the drawing is
 * done by graphics.library's calls. */
#include "zlib.h"

static u8 *zl_gfx;
static u8 *gfx(void)
{
    if (!zl_gfx) {
        u32 r[14] = { [D(0)] = 39, [A(1)] = (u32)"graphics.library" };
        zl_gfx = (u8 *)zl_call(zl_sys, -552, r);
    }
    return zl_gfx;
}
#define GFX(lvo, ...) ({ u32 r_[14] = { __VA_ARGS__ }; zl_call(gfx(), lvo, r_); })
u32 c_CgZero(void) { return 0; }
u32 c_CgNone(void) { return ~0u; }

/* ---- the screen's colours ---- */
static u8 *cmap;                        /* the ColorMap pal and tab are of */
static u32 npen;
static struct {
    u32 rgb32[256 * 3], now[256 * 3];
    u8 pal[256][3];
    u8 tab[4096], kind[4096];           /* a colour of 12 bits: its nearest pen; 0 not looked for yet, 1 near enough, 2 not */
} *t;                                   /* (had at the first call) */
static int spread;                      /* the pattern's strength */

/* the ColorMap of the screen rp draws on: its window's; a RastPort without a window: the front screen's */
static u8 *cm_of(const u8 *rp)
{
    u8 *ly = (u8 *)P32(rp, 0), *w = ly ? (u8 *)P32(ly, 40) : 0, *s = w ? (u8 *)P32(w, 46) : 0;
    static u8 *intui;
    if (!intui) {
        u32 r[14] = { [D(0)] = 37, [A(1)] = (u32)"intuition.library" };
        intui = (u8 *)zl_call(zl_sys, -552, r);
    }
    if (!s && intui)
        s = (u8 *)P32(intui, 60);       /* FirstScreen */
    return s ? (u8 *)P32(s, 44 + 4) : 0;
}
static int depth_of(const u8 *rp)
{
    u8 *bm = (u8 *)P32(rp, 4);
    int d = bm ? P8(bm, 5) : 0;
    return d < 1 ? 1 : d > 8 ? 8 : d;
}
/* pal and tab for rp; the screen's colours are asked for again each time: a program may have changed them */
static int colours(const u8 *rp)
{
    u8 *cm = cm_of(rp);
    u32 n = 1u << depth_of(rp);
    if (!cm || !gfx() || (!t && !(t = (void *)AllocVec(sizeof *t, MEMF_PUBLIC | MEMF_CLEAR))))
        return 0;
    if (P16(cm, 2) && P16(cm, 2) < n)
        n = P16(cm, 2);                 /* its Count */
    GFX(-900, [A(0)] = (u32)cm, [D(0)] = 0, [D(1)] = n, [A(1)] = (u32)t->now);    /* GetRGB32 */
    int same = cm == cmap && n == npen;
    for (u32 i = 0; i < 3 * n && same; i++)
        same = t->now[i] == t->rgb32[i];
    if (same)
        return 1;
    for (u32 i = 0; i < 3 * n; i++) {
        t->rgb32[i] = t->now[i];
        t->pal[i / 3][i % 3] = (u8)(t->now[i] >> 24);
    }
    for (u32 i = 0; i < sizeof t->kind; i++)
        t->kind[i] = 0;
    cmap = cm, npen = n;
    spread = n >= 128 ? 2 : n >= 32 ? 4 : 6;
    return 1;
}
static u32 look(u32 i)
{
    int r = (int)(i >> 8) * 17, g = (int)(i >> 4 & 15) * 17, b = (int)(i & 15) * 17;
    u32 best = 0, bd = ~0u;
    for (u32 k = 0; k < npen && bd; k++) {
        int dr = t->pal[k][0] - r, dg = t->pal[k][1] - g, db = t->pal[k][2] - b;
        u32 d = (u32)(dr * dr * 3 + dg * dg * 4 + db * db * 2);
        if (d < bd)
            bd = d, best = k;
    }
    t->kind[i] = bd < 9 * 18 * 18 ? 1 : 2; /* (a step of the table's own is no reason for a pattern) */
    return t->tab[i] = (u8)best;
}
static inline u32 near_(u32 i) { return t->kind[i] ? t->tab[i] : look(i); }
static u8 pen_of(u32 r, u32 g, u32 b, u32 x, u32 y)
{
    static const s8 bay[4][4] = { { -8, 0, -6, 2 }, { 4, -4, 6, -2 }, { -5, 3, -7, 1 }, { 7, -1, 5, -3 } };
    u32 i = (r >> 4) << 8 | (g >> 4) << 4 | b >> 4, p = near_(i);
    if (t->kind[i] == 1)
        return (u8)p;
    int d = bay[y & 3][x & 3] * spread, v[3] = { (int)r + d, (int)g + d, (int)b + d };
    for (int k = 0; k < 3; k++)
        v[k] = v[k] < 0 ? 0 : v[k] > 255 ? 255 : v[k];
    return (u8)near_((u32)(v[0] >> 4 << 8 | v[1] >> 4 << 4 | v[2] >> 4));
}

/* ---- arrays of pixels ---- */
enum { RGB, RGBA, ARGB, LUT8, GREY8, TABLE };   /* RECTFMT_*, and WriteLUTPixelArray's */
static u32 fsize(u32 f) { return f == RGB ? 3 : f == RGBA || f == ARGB ? 4 : 1; }
static void to_rp(u8 *rp, s32 x, s32 y, s32 w, s32 h, const u8 *a, u32 bpr)
{
    GFX(-1056, [A(0)] = (u32)rp, [D(0)] = (u32)x, [D(1)] = (u32)y, [D(2)] = (u32)(x + w - 1), [D(3)] = (u32)(y + h - 1),
        [A(2)] = (u32)a, [D(4)] = bpr);                                             /* WriteChunkyPixels */
}
/* sw x sh pixels of format f at src, mod bytes a line, shown as dw x dh at dx, dy */
static u32 put(const u8 *src, u32 mod, u32 f, const u32 *ct, u32 sw, u32 sh, u8 *rp, s32 dx, s32 dy, u32 dw, u32 dh)
{
    if (!src || !rp || !P32(rp, 4) || !sw || !sh || !dw || !dh || dw > 16384 || dh > 16384 || f > TABLE || !colours(rp))
        return 0;
    if (f == LUT8 && sw == dw && sh == dh) {
        to_rp(rp, dx, dy, (s32)dw, (s32)dh, src, mod);
        return dw * dh;
    }
    u32 lines = 16384 / dw ? 16384 / dw : 1, n = fsize(f), k = 0;
    if (lines > dh)
        lines = dh;
    u8 *buf = (u8 *)AllocVec(dw * lines, MEMF_PUBLIC);
    if (!buf)
        return 0;
    for (u32 y = 0; y < dh; y++) {
        const u8 *l = src + (sh == dh ? y : y * sh / dh) * mod;
        u8 *o = buf + k * dw;
        u32 at = 0, py = (u32)dy + y;   /* (at: the source's column, in dw-ths) */
        for (u32 x = 0; x < dw; x++) {
            const u8 *p = l;
            if (f == RGB || f == RGBA)
                o[x] = pen_of(p[0], p[1], p[2], (u32)dx + x, py);
            else if (f == ARGB)
                o[x] = pen_of(p[1], p[2], p[3], (u32)dx + x, py);
            else if (f == LUT8)
                o[x] = *p;
            else if (f == GREY8)
                o[x] = pen_of(*p, *p, *p, (u32)dx + x, py);
            else
                o[x] = pen_of(ct[*p] >> 16 & 255, ct[*p] >> 8 & 255, ct[*p] & 255, (u32)dx + x, py);
            if (sw == dw)
                l += n;
            else
                for (at += sw; at >= dw; at -= dw)
                    l += n;
        }
        if (++k == lines || y == dh - 1) {
            to_rp(rp, dx, dy + (s32)(y + 1 - k), (s32)dw, (s32)k, buf, dw);
            k = 0;
        }
    }
    FreeVec(buf);
    return dw * dh;
}
u32 c_WritePixelArray(const u8 *src, u16 sx, u16 sy, u16 mod, u8 *rp, s16 dx, s16 dy, u16 w, u16 h, u8 f)
{
    return f > GREY8 ? 0 : put(src + (u32)sy * mod + sx * fsize(f), mod, f, 0, w, h, rp, dx, dy, w, h);
}
u32 c_WriteLUTPixelArray(const u8 *src, u16 sx, u16 sy, u16 mod, u8 *rp, const u32 *ct, s16 dx, s16 dy, u16 w, u16 h, u8 cf)
{
    return cf || !ct ? 0 : put(src + (u32)sy * mod + sx, mod, TABLE, ct, w, h, rp, dx, dy, w, h);
}
u32 c_ScalePixelArray(const u8 *src, u16 sw, u16 sh, u16 mod, u8 *rp, s16 dx, s16 dy, u16 dw, u16 dh, u8 f)
{
    return f > GREY8 ? 0 : put(src, mod, f, 0, sw, sh, rp, dx, dy, dw, dh);
}
u32 c_ReadPixelArray(u8 *dst, u16 dx, u16 dy, u16 mod, u8 *rp, s16 sx, s16 sy, u16 w, u16 h, u8 f)
{
    if (!dst || !rp || !P32(rp, 4) || !w || !h || f > LUT8 || !colours(rp))
        return 0;
    u32 n = fsize(f);
    u8 *buf = (u8 *)AllocVec((w + 31u) & ~15u, MEMF_PUBLIC | MEMF_CLEAR);
    if (!buf)
        return 0;
    dst += (u32)dy * mod + dx * n;
    for (u32 y = 0; y < h; y++, dst += mod) {
        GFX(-768, [A(0)] = (u32)rp, [D(0)] = (u32)sx, [D(1)] = (u32)(sy + (s32)y), [D(2)] = w, [A(2)] = (u32)buf);  /* ReadPixelLine8 */
        u8 *o = dst;
        for (u32 x = 0; x < w; x++, o += n) {
            const u8 *c = t->pal[buf[x] < npen ? buf[x] : 0];
            u8 *q = f == ARGB ? o + 1 : o;
            if (f == LUT8) {
                *o = buf[x];
                continue;
            }
            q[0] = c[0], q[1] = c[1], q[2] = c[2];
            if (f == ARGB)
                o[0] = 0;
            else if (f == RGBA)
                o[3] = 0;
        }
    }
    FreeVec(buf);
    return (u32)w * h;
}

/* ---- single pixels and rectangles ---- */
u32 c_ReadRGBPixel(u8 *rp, s16 x, s16 y)
{
    if (!rp || !P32(rp, 4) || !colours(rp))
        return ~0u;
    u32 p = GFX(-318, [A(1)] = (u32)rp, [D(0)] = (u32)x, [D(1)] = (u32)y);
    return p >= npen ? ~0u : (u32)t->pal[p][0] << 16 | (u32)t->pal[p][1] << 8 | t->pal[p][2];
}
s32 c_WriteRGBPixel(u8 *rp, s16 x, s16 y, u32 c)
{
    if (!rp || !P32(rp, 4) || (cm_of(rp) != cmap && !colours(rp)))      /* (the colours not looked at for each pixel) */
        return -1;
    u8 p = pen_of(c >> 16 & 255, c >> 8 & 255, c & 255, (u32)x, (u32)y);
    to_rp(rp, x, y, 1, 1, &p, 1);
    return 0;
}
static void rect(u8 *rp, s16 x, s16 y, u16 w, u16 h, int pen)      /* pen -1: inverted */
{
    u32 a = P8(rp, 25), m = P8(rp, 28);                                /* FgPen, DrawMode */
    if (pen >= 0)
        GFX(-342, [A(1)] = (u32)rp, [D(0)] = (u32)pen);             /* SetAPen */
    GFX(-354, [A(1)] = (u32)rp, [D(0)] = pen >= 0 ? 0 : 2);         /* SetDrMd: JAM1, COMPLEMENT */
    GFX(-306, [A(1)] = (u32)rp, [D(0)] = (u32)x, [D(1)] = (u32)y, [D(2)] = (u32)(x + w - 1), [D(3)] = (u32)(y + h - 1));
    GFX(-342, [A(1)] = (u32)rp, [D(0)] = a);
    GFX(-354, [A(1)] = (u32)rp, [D(0)] = m);
}
u32 c_FillPixelArray(u8 *rp, s16 x, s16 y, u16 w, u16 h, u32 c)
{
    if (!rp || !P32(rp, 4) || !w || !h || !colours(rp))
        return 0;
    rect(rp, x, y, w, h, (int)near_((c >> 20 & 15) << 8 | (c >> 12 & 15) << 4 | (c >> 4 & 15)));
    return (u32)w * h;
}
u32 c_InvertPixelArray(u8 *rp, s16 x, s16 y, u16 w, u16 h)
{
    if (!rp || !P32(rp, 4) || !w || !h || !gfx())
        return 0;
    rect(rp, x, y, w, h, -1);
    return (u32)w * h;
}
u32 c_MovePixelArray(s16 sx, s16 sy, u8 *rp, s16 dx, s16 dy, u16 w, u16 h)
{
    if (!rp || !P32(rp, 4) || !w || !h || !gfx())
        return 0;
    GFX(-552, [A(0)] = (u32)rp, [D(0)] = (u32)sx, [D(1)] = (u32)sy, [A(1)] = (u32)rp, [D(2)] = (u32)dx, [D(3)] = (u32)dy,
        [D(4)] = w, [D(5)] = h, [D(6)] = 0xC0);                         /* ClipBlit */
    return (u32)w * h;
}

/* ---- questions ---- */
#define CYBRMATTR(n) (0x80000000u + (n))
u32 c_GetCyberMapAttr(u8 *bm, u32 attr)
{
    if (!bm || !gfx())
        return 0;
    switch (attr) {
    case CYBRMATTR(1): return P16(bm, 0);                           /* XMOD: a plane's bytes a line */
    case CYBRMATTR(2): return 1;                                    /* BPPIX */
    case CYBRMATTR(5): return GFX(-960, [A(0)] = (u32)bm, [D(1)] = 8);     /* WIDTH, HEIGHT, DEPTH: GetBitMapAttr */
    case CYBRMATTR(6): return GFX(-960, [A(0)] = (u32)bm, [D(1)] = 0);
    case CYBRMATTR(7): return GFX(-960, [A(0)] = (u32)bm, [D(1)] = 4);
    }
    return 0;                           /* PIXFMT_LUT8; ISCYBERGFX and ISLINEARMEM: no */
}
