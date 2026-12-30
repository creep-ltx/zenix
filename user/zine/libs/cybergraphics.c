/* SPDX-License-Identifier: GPL-2.0-only */
/* cybergraphics.library for the guest runtime, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 23.34): a graphics card's
 * drawing calls (24-bit colour). Onto a BitMap of pens a colour becomes the nearest pen, or a pattern of two when none is
 * near. On a desktop that can show them there are a graphics card's modes and BitMaps too (D137, docs/d137-zine-rtg.md:
 * zcxdraw.h, and the end of this file); elsewhere every mode and BitMap is said to be none of CyberGraphX's, so a
 * program with a way for the Amiga's own chips takes it. Written from CyberGraphX's autodoc and its names and numbers; the drawing is
 * done by graphics.library's calls. */
#include "zlib.h"
#include "zcxdraw.h"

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
static u8 *card(const u8 *rp) { u8 *bm = rp ? (u8 *)P32(rp, 4) : 0; return bm && gx_cx && cx_fmt(bm) ? bm : 0; }
static void wrap(u8 *t, int f, const void *px, u32 bpr, u32 h, u32 slot)       /* pixels in memory as a BitMap */
{
    for (int i = 0; i < 40; i++)
        t[i] = 0;
    P16(t, 0) = (u16)bpr, P16(t, 2) = (u16)h, P8(t, 5) = CX_DEPTH(f), P16(t, 6) = CX_PAD(f, slot), P32(t, 8) = (u32)px;
}
static void blt(const u8 *t, u8 *rp, s32 x, s32 y, u32 w, u32 h)
{
    GFX(-606, [A(0)] = (u32)t, [A(1)] = (u32)rp, [D(2)] = (u32)x, [D(3)] = (u32)y, [D(4)] = w, [D(5)] = h, [D(6)] = 0xC0);    /* BltBitMapRastPort */
}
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
    u8 *cb = card(rp), bm[40];
    if (!src || !rp || !P32(rp, 4) || !sw || !sh || !dw || !dh || dw > 16383 || dh > 16384 || f > TABLE || !gfx() || (!cb && !colours(rp)))
        return 0;
    if (cb && sw == dw && sh == dh && (f == LUT8 || f == ARGB) && !((u32)src & 1) && mod >= sw * fsize(f)) {
        wrap(bm, f == LUT8 ? CX_LUT8 : CX_ARGB32, src, mod, sh, P16(cb, 6) >> 4 & 15);  /* (as they are in memory) */
        blt(bm, rp, dx, dy, dw, dh);
        return dw * dh;
    }
    if (f == LUT8 && sw == dw && sh == dh) {
        to_rp(rp, dx, dy, (s32)dw, (s32)dh, src, mod);
        return dw * dh;
    }
    u32 lines = 16384 / dw ? 16384 / dw : 1, n = fsize(f), k = 0;
    if (lines > dh)
        lines = dh;
    u8 *buf = (u8 *)AllocVec(dw * lines * (cb ? 4 : 1), MEMF_PUBLIC);
    if (!buf)
        return 0;
    const u32 *pens = cb ? o_pal(P16(cb, 6) >> 4 & 15) : 0;
    for (u32 y = 0; y < dh; y++) {
        const u8 *l = src + (sh == dh ? y : y * sh / dh) * mod;
        u8 *o = buf + k * dw;
        u32 at = 0, py = (u32)dy + y;   /* (at: the source's column, in dw-ths) */
        for (u32 x = 0; x < dw; x++) {
            const u8 *p = l;
            if (cb)                     /* (its own colours; LUT8's are the BitMap's palette) */
                ((u32 *)buf)[k * dw + x] = f == RGB || f == RGBA ? (u32)p[0] << 16 | (u32)p[1] << 8 | p[2] :
                                           f == ARGB ? (u32)p[1] << 16 | (u32)p[2] << 8 | p[3] :
                                           f == GREY8 ? *p * 0x010101u : (f == LUT8 ? pens : ct)[*p] & 0xFFFFFF;
            else if (f == RGB || f == RGBA)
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
            if (cb)
                wrap(bm, CX_ARGB32, buf, dw * 4, k, 0), blt(bm, rp, dx, dy + (s32)(y + 1 - k), dw, k);
            else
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
static void clip_blit(u8 *rp, s32 sx, s32 sy, const u8 *bm, u32 w, u32 h)
{
    u8 r[100];
    for (int i = 0; i < 100; i++)
        r[i] = 0;
    P32(r, 4) = (u32)bm, P8(r, 24) = 255;
    GFX(-552, [A(0)] = (u32)rp, [D(0)] = (u32)sx, [D(1)] = (u32)sy, [A(1)] = (u32)r, [D(4)] = w, [D(5)] = h, [D(6)] = 0xC0);
}
/* a graphics card's pixels into an array: a few lines at a time as ARGB32, then the array's format */
static u32 read_card(u8 *dst, u32 mod, u8 *rp, u32 slot, s32 sx, s32 sy, u32 w, u32 h, u32 f)
{
    u8 bm[40];
    u32 lines = f == LUT8 ? 1 : 16384 / w ? 16384 / w : 1;
    u32 *buf = f == LUT8 ? 0 : (u32 *)AllocVec(w * 4 * (lines > h ? h : lines), MEMF_PUBLIC | MEMF_CLEAR);
    if (f != LUT8 && !buf)
        return 0;
    for (u32 y = 0; y < h; y += lines) {
        u32 k = h - y < lines ? h - y : lines;
        if (f == LUT8) {
            wrap(bm, CX_LUT8, dst, w, 1, slot), clip_blit(rp, sx, sy + (s32)y, bm, w, 1), dst += mod;
            continue;
        }
        wrap(bm, CX_ARGB32, buf, w * 4, k, slot), clip_blit(rp, sx, sy + (s32)y, bm, w, k);
        for (const u32 *p = buf; k--; dst += mod) {
            u8 *o = dst;
            for (u32 x = 0; x < w; x++, p++) {
                if (f == ARGB)
                    *o++ = 0;
                *o++ = (u8)(*p >> 16), *o++ = (u8)(*p >> 8), *o++ = (u8)*p;
                if (f == RGBA)
                    *o++ = 0;
            }
        }
    }
    if (buf)
        FreeVec(buf);
    return w * h;
}
u32 c_ReadPixelArray(u8 *dst, u16 dx, u16 dy, u16 mod, u8 *rp, s16 sx, s16 sy, u16 w, u16 h, u8 f)
{
    u8 *cb = card(rp);
    if (!dst || !rp || !P32(rp, 4) || !w || !h || w > 16383 || f > LUT8 || !gfx() || (!cb && !colours(rp)))
        return 0;
    u32 n = fsize(f);
    if (cb)
        return read_card(dst + (u32)dy * mod + dx * n, mod, rp, P16(cb, 6) >> 4 & 15, sx, sy, w, h, f);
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
    u32 c;
    if (card(rp) && gfx())
        return c_ReadPixelArray((u8 *)&c, 0, 0, 4, rp, x, y, 1, 1, ARGB) ? c : ~0u;
    if (!rp || !P32(rp, 4) || !colours(rp))
        return ~0u;
    u32 p = GFX(-318, [A(1)] = (u32)rp, [D(0)] = (u32)x, [D(1)] = (u32)y);
    return p >= npen ? ~0u : (u32)t->pal[p][0] << 16 | (u32)t->pal[p][1] << 8 | t->pal[p][2];
}
s32 c_WriteRGBPixel(u8 *rp, s16 x, s16 y, u32 c)
{
    u8 bm[40];
    if (card(rp) && gfx()) {
        wrap(bm, CX_ARGB32, &c, 4, 1, 0), blt(bm, rp, x, y, 1, 1);
        return 0;
    }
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
    if (card(rp) && w && h && gfx()) {
        over = 1, over_rgb = c;         /* (the drawing takes this colour for the pen's) */
        rect(rp, x, y, w, h, 0);
        over = 0;
        return (u32)w * h;
    }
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
static u32 pixfmt(int f) { return f == CX_LUT8 ? 0 : f == CX_RGB16 ? 5 : 11; } /* PIXFMT_LUT8, RGB16, ARGB32 */
u32 c_GetCyberMapAttr(u8 *bm, u32 attr)
{
    if (!bm || !gfx())
        return 0;
    if (gx_cx && cx_mark(bm)) {         /* (the desktop's own BitMap too: no pixels to give, but its kind) */
        int f = cx_mark(bm) - 1;
        switch (attr) {
        case CYBRMATTR(1): return P16(bm, 0);
        case CYBRMATTR(2): return CX_BYTES(f);
        case CYBRMATTR(3): return P32(bm, 8);
        case CYBRMATTR(4): return pixfmt(f);
        case CYBRMATTR(5): return (u32)P16(bm, 0) >> f;
        case CYBRMATTR(6): return P16(bm, 2);
        case CYBRMATTR(7): return CX_DEPTH(f);
        case CYBRMATTR(8): case CYBRMATTR(9): return ~0u;   /* ISCYBERGFX, ISLINEARMEM */
        }
        return ~0u;
    }
    switch (attr) {
    case CYBRMATTR(1): return P16(bm, 0);                           /* XMOD: a plane's bytes a line */
    case CYBRMATTR(2): return 1;                                    /* BPPIX */
    case CYBRMATTR(5): return GFX(-960, [A(0)] = (u32)bm, [D(1)] = 8);     /* WIDTH, HEIGHT, DEPTH: GetBitMapAttr */
    case CYBRMATTR(6): return GFX(-960, [A(0)] = (u32)bm, [D(1)] = 0);
    case CYBRMATTR(7): return GFX(-960, [A(0)] = (u32)bm, [D(1)] = 4);
    }
    return 0;                           /* PIXFMT_LUT8; ISCYBERGFX and ISLINEARMEM: no */
}

/* ---- the modes (D137): on a desktop that can show them ---- */
static const u32 *nexttag(const u32 **tp)       /* TAG_IGNORE, MORE and SKIP followed; 0 the end */
{
    const u32 *t = *tp;
    for (int guard = 0; t && guard < 1000; guard++) {
        if (t[0] == 0)
            break;
        if (t[0] == 2) { t = (const u32 *)t[1]; continue; }
        if (t[0] == 1 || t[0] == 3) { t += 2 + (t[0] == 3 ? 2 * t[1] : 0); continue; }
        *tp = t + 2;
        return t;
    }
    return *tp = 0, (const u32 *)0;
}
u32 c_IsCyberModeID(u32 id) { return gx_cx && o_mode(id, 0, 0) >= 0 ? ~0u : 0; }
u32 c_BestCModeID(const u32 *tags)
{
    u32 d = 8, w = 0, h = 0, best = ~0u, ba = ~0u, last = ~0u;
    for (const u32 *l = tags, *g; (g = nexttag(&l));) {
        u32 n = g[0] - 0x80050000u;     /* CYBRBIDTG_ */
        if (n == 0) d = g[1];
        if (n == 1) w = g[1] & 0xFFFF;
        if (n == 2) h = g[1] & 0xFFFF;
    }
    int f = d <= 8 ? CX_LUT8 : d <= 16 ? CX_RGB16 : d <= 32 ? CX_ARGB32 : -1;
    if (!w) w = 640;
    if (!h) h = 480;
    for (u32 id = 0; gx_cx && f >= 0 && (id = o_next(id));) {
        int mw, mh;
        if (o_mode(id, &mw, &mh) != f)
            continue;
        last = id;                      /* (the largest: for one larger than all) */
        if ((u32)mw >= w && (u32)mh >= h && (u32)(mw * mh) < ba)
            ba = (u32)(mw * mh), best = id;
    }
    return best != ~0u ? best : last;
}
u32 c_GetCyberIDAttr(u32 attr, u32 id)
{
    int w, h, f = gx_cx ? o_mode(id, &w, &h) : -1;
    if (f < 0)
        return ~0u;
    switch (attr) {
    case CYBRMATTR(1): return pixfmt(f);
    case CYBRMATTR(2): return (u32)w;
    case CYBRMATTR(3): return (u32)h;
    case CYBRMATTR(4): return CX_DEPTH(f);
    case CYBRMATTR(5): return CX_BYTES(f);
    }
    return ~0u;
}
/* the modes a tag list lets through, in an exec list of CyberModeNodes (60 bytes: a Node, ModeText 14, DisplayID 46, Width 50,
 * Height 52, Depth 54, DisplayTagList 56); one block with the list's head first */
u32 c_AllocCModeList(const u32 *tags)
{
    u32 lim[6] = { 8, 32, 320, 1600, 240, 1200 };       /* MinDepth, MaxDepth, MinWidth, MaxWidth, MinHeight, MaxHeight */
    const u16 *cm = 0;
    for (const u32 *l = tags, *g; (g = nexttag(&l));) {
        u32 n = g[0] - 0x80040000u;     /* CYBRMREQ_ */
        if (n < 6) lim[n] = n < 2 ? g[1] & 0xFFFF : g[1];
        if (n == 6) cm = (const u16 *)g[1];
    }
    if (!gx_cx)
        return 0;
    u8 *b = (u8 *)AllocVec(16 + 3 * NSIZE * 60, MEMF_PUBLIC | MEMF_CLEAR), *n = b + 16, *was = b;
    if (!b)
        return 0;
    for (u32 id = 0; (id = o_next(id));) {
        int w, h, f = o_mode(id, &w, &h), ok = !cm;
        for (int i = 0; cm && i < 32 && cm[i] != 0xFFFF && !ok; i++)
            ok = cm[i] == pixfmt(f);
        if (!ok || CX_DEPTH(f) < lim[0] || CX_DEPTH(f) > lim[1] || (u32)w < lim[2] || (u32)w > lim[3] || (u32)h < lim[4] || (u32)h > lim[5])
            continue;
        o_name(id, (char *)n + 14);
        P32(n, 10) = (u32)n + 14, P32(n, 46) = id, P16(n, 50) = (u16)w, P16(n, 52) = (u16)h, P16(n, 54) = CX_DEPTH(f);
        P32(n, 4) = (u32)was, P32(was, 0) = (u32)n;
        was = n, n += 60;
    }
    if (was == b) {
        FreeVec(b);
        return 0;
    }
    P32(was, 0) = (u32)b + 4, P32(b, 8) = (u32)was;     /* (the list's tail; its middle long is 0) */
    return (u32)b;
}
u32 c_FreeCModeList(u8 *l) { if (l) FreeVec(l); return 0; }
/* CModeRequestTagList(0 a0, tags a1): asl.library's screen mode window with the same limits */
u32 c_CModeRequest(u8 *req, const u32 *tags)
{
    u32 r[14] = { [D(0)] = 37, [A(1)] = (u32)"asl.library" }, tl[24], n = 0, id = 0;
    (void)req;
    u8 *asl = gx_cx ? (u8 *)zl_call(zl_sys, -552, r) : 0;
    if (!asl)
        return 0;
    for (const u32 *l = tags, *g; (g = nexttag(&l)) && n < 20;) {
        u32 k = g[0] - 0x80040000u, t = 0;
        if (k < 2) t = 120 + k;         /* ASLSM_MinDepth, MaxDepth */
        if (k >= 2 && k < 6) t = 116 + k - 2;  /* ASLSM_MinWidth, MaxWidth, MinHeight, MaxHeight */
        if (k == 20) t = 1;             /* ASLSM_TitleText, PositiveText, NegativeText, Screen */
        if (k == 21) t = 18;
        if (k == 22) t = 19;
        if (k == 30) t = 40;
        if (t)
            tl[n++] = 0x80080000u + t, tl[n++] = g[1];
    }
    tl[n] = tl[n + 1] = 0;
    u32 a[14] = { [D(0)] = 2, [A(0)] = (u32)tl };
    u32 q = zl_call(asl, -48, a);       /* AllocAslRequest(ASL_ScreenModeRequest) */
    if (!q)
        return 0;
    u32 b[14] = { [A(0)] = q };
    if (zl_call(asl, -60, b))           /* AslRequest */
        id = P32(q, 0);                 /* sm_DisplayID */
    u32 c[14] = { [A(0)] = q };
    zl_call(asl, -54, c);               /* FreeAslRequest */
    return id != ~0u ? id : 0;
}

/* ---- the pixels themselves ---- */
/* the memory a window's BitMap starts at: a program that locks its window's BitMap adds the window's place on the screen, as
 * on a card, where every window is on the screen's own picture */
static u32 base_of(u8 *bm)
{
    int x, y;
    u8 *w = rt->win_bm(bm, &x, &y);
    return P32(bm, 8) - (w ? (u32)y * P16(bm, 0) + ((u32)x << (cx_fmt(bm) - 1)) : 0);
}
u32 c_LockBitMap(u8 *bm, const u32 *tags)
{
    if (!bm || !gx_cx || !cx_fmt(bm))
        return 0;
    int f = cx_fmt(bm) - 1;
    rt->whole();
    locked++, touched = 1;
    for (const u32 *l = tags, *g; (g = nexttag(&l));) {
        u32 *d = (u32 *)g[1], n = g[0] - 0x84001000u;
        u32 v = n == 1 ? (u32)P16(bm, 0) >> f : n == 2 ? P16(bm, 2) : n == 3 ? CX_DEPTH(f) : n == 4 ? pixfmt(f) : n == 5 ? CX_BYTES(f) :
                n == 6 ? P16(bm, 0) : n == 7 ? base_of(bm) : 0;
        if (d && n >= 1 && n <= 7)
            *d = v;
    }
    return (u32)bm;
}
u32 c_UnLockBitMap(u8 *bm)
{
    if (bm && gx_cx && cx_fmt(bm)) {
        if (locked)
            locked--;
        rt->drew(bm, 0, 0, P16(bm, 0) >> (cx_fmt(bm) - 1), P16(bm, 2));
    }
    return 0;
}
u32 c_UnLockBitMapTags(u8 *bm, const u32 *tags)
{
    u32 really = 1;
    for (const u32 *l = tags, *g; (g = nexttag(&l));)
        if (g[0] == 0x85001002u)        /* UBMI_REALLYUNLOCK (UBMI_UPDATERECTS: everything is shown again) */
            really = g[1];
    if (!really && locked)
        locked++;
    return c_UnLockBitMap(bm);
}
/* DoCDrawMethodTagList(hook a0, rp a1, tags a2): the hook called for the RastPort's part of the pixels */
u32 c_DoCDrawMethod(u8 *hook, u8 *rp, const u32 *tags)
{
    u8 *bm = card(rp), *ly, m[26];
    (void)tags;
    if (!hook || !bm)
        return 0;
    int f = cx_fmt(bm) - 1, W = P16(bm, 0) >> f, H = P16(bm, 2), x0 = 0, y0 = 0, x1 = W, y1 = H;
    if ((ly = (u8 *)P32(rp, 0))) {      /* (its bounds: 16, inclusive) */
        x0 = (s16)P16(ly, 16), y0 = (s16)P16(ly, 18), x1 = (s16)P16(ly, 20) + 1, y1 = (s16)P16(ly, 22) + 1;
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 > W) x1 = W;
        if (y1 > H) y1 = H;
    }
    if (x0 >= x1 || y0 >= y1)
        return 0;
    rt->whole();
    locked++, touched = 1;
    P32(m, 0) = P32(bm, 8), P32(m, 4) = (u32)x0, P32(m, 8) = (u32)y0, P32(m, 12) = (u32)(x1 - x0), P32(m, 16) = (u32)(y1 - y0);
    P16(m, 20) = P16(bm, 0), P16(m, 22) = CX_BYTES(f), P16(m, 24) = pixfmt(f);
    u32 r[14] = { [A(0)] = (u32)hook, [A(2)] = (u32)rp, [A(1)] = (u32)m };
    zl_call((void *)P32(hook, 8), 0, r);  /* h_Entry */
    locked--;
    rt->drew(bm, x0, y0, x1, y1);
    return 0;
}
/* ExtractColor(rp a0, one-plane BitMap a1, colour d0, x d1, y d2, w d3, h d4): its bits where the pixels have the colour */
u32 c_ExtractColor(u8 *rp, u8 *sm, u32 col, u32 sx, u32 sy, u32 w, u32 h)
{
    u8 *bm = card(rp);
    if (!bm || !sm || !P32(sm, 8) || !w || !h || w > 16383 || w > P16(sm, 0) * 8u || h > P16(sm, 2) || !gfx())
        return 0;
    int lut = cx_fmt(bm) - 1 == CX_LUT8, f16 = cx_fmt(bm) - 1 == CX_RGB16;
    u8 *buf = (u8 *)AllocVec(w * 4, MEMF_PUBLIC | MEMF_CLEAR);
    if (!buf)
        return 0;
    if (f16)
        col = c24(c16(col));
    for (u32 y = 0; y < h; y++) {
        u8 *o = (u8 *)P32(sm, 8) + y * P16(sm, 0);
        read_card(buf, 0, rp, P16(bm, 6) >> 4 & 15, (s32)sx, (s32)(sy + y), w, 1, lut ? LUT8 : ARGB);
        for (u32 x = 0; x < w; x++) {
            int on = lut ? buf[x] == (col & 255) : (((u32 *)buf)[x] & 0xFFFFFF) == (col & 0xFFFFFF);
            o[x >> 3] = on ? o[x >> 3] | (u8)(0x80 >> (x & 7)) : o[x >> 3] & (u8)~(0x80 >> (x & 7));
        }
    }
    FreeVec(buf);
    return 1;
}
