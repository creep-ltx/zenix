// SPDX-License-Identifier: GPL-2.0-only
/* Zenith's deep bitmap (display/server/deep.c, DESIGN D70, docs/d70-zenith.md 4.3 and 15) on the PC: the rounding
 * rule against exact arithmetic for every pair; random fills, blends, inverts, copies (overlapping every way), 8 x 8
 * glyphs, 1-bit masks with and without a background, smooth coverage on a known background and over pictures,
 * premultiplied images with a global opacity, nine-part pictures (also shrunk), planar images through the pens, each
 * against a plain model pixel for pixel; the 8-bit palette and dither (pens exact, cube colours exact, the dither's
 * mean); the push into every card format with the pointer, clipped, at every scale of D66, with nothing written
 * outside what it must; D78's 8-bit pictures through a palette at every scale. Run by tools/deep-host-test.sh. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../display/server/deep.h"

typedef unsigned char u8;
typedef unsigned u32;
static int fails, checks;
static void check(int ok, const char *what, int i)
{
    checks++;
    if (!ok && fails++ < 15)
        printf("FAIL %s (case %d)\n", what, i);
}

#define W 157                           /* not a multiple of 2, 4, 8 or 16 */
#define H 61
static dpx a[H][W], m[H][W];
static const struct dpmap A = { &a[0][0], W };
static int rnd(int n) { return rand() % n; }
static u32 rcol(void) { return (u32)rand() << 16 ^ (u32)rand(); }
static void rrect(struct fbr *r)
{
    int x0 = rnd(W), y0 = rnd(H);
    r->x0 = (short)x0; r->y0 = (short)y0;
    r->x1 = (short)(x0 + 1 + rnd(W - x0)); r->y1 = (short)(y0 + 1 + rnd(H - y0));
}
static int same(void) { return !memcmp(a, m, sizeof a); }

/* the model's arithmetic: exact, written plainly */
static u32 mmul(u32 x, u32 k) { return (2 * x * k + 255) / 510; }       /* round(x k / 255) */
static u32 gun(u32 v, int s) { return v >> s & 255; }
static u32 mpremul(u32 rgb, u32 al)
{
    return al << 24 | mmul(gun(rgb, 16), al) << 16 | mmul(gun(rgb, 8), al) << 8 | mmul(gun(rgb, 0), al);
}
static u32 mover(u32 s, u32 d)          /* premultiplied s over the opaque d */
{
    u32 k = 255 - (s >> 24), o = 0;
    for (int sh = 0; sh <= 16; sh += 8)
        o |= (gun(s, sh) + mmul(gun(d, sh), k)) << sh;
    return o;
}
static u32 mfade(u32 s, u32 k)
{
    return mmul(s >> 24, k) << 24 | mmul(gun(s, 16), k) << 16 | mmul(gun(s, 8), k) << 8 | mmul(gun(s, 0), k);
}
static u32 rpremul(void)                /* a random valid premultiplied pixel, often fully clear or solid */
{
    int k = rnd(4);
    u32 al = k == 0 ? 0 : k == 1 ? 255 : (u32)rnd(256);
    return mpremul(rcol() & 0xFFFFFF, al);
}

static void rounding(void)
{
    int bad = 0;
    for (u32 x = 0; x < 256; x++)
        for (u32 k = 0; k < 256; k++)
            bad += dp_mul(x, k) != mmul(x, k);
    check(!bad, "dp_mul against round(x k / 255)", 0);
}

static void ops(void)
{
    struct dpmix mix;
    u8 gamma[16];
    for (int i = 0; i < 16; i++)
        gamma[i] = (u8)(i ? 255 * i / 15 - (i < 15 ? rnd(9) : 0) : 0);
    dp_mixinit(&mix, gamma);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            a[y][x] = m[y][x] = rcol() & 0xFFFFFF;
    for (int i = 0; i < 6000; i++) {
        struct fbr r;
        rrect(&r);
        int k = rnd(13);
        u32 c = rcol();
        if (k == 0) {
            dp_fill(&A, &r, c);
            for (int y = r.y0; y < r.y1; y++) for (int x = r.x0; x < r.x1; x++) m[y][x] = c & 0xFFFFFF;
            check(same(), "fill", i);
        } else if (k == 1) {
            if (rnd(3) == 0) c = (c & 0xFFFFFF) | (rnd(2) ? 0xFF000000u : 0);
            dp_blend(&A, &r, c);
            u32 s = mpremul(c & 0xFFFFFF, c >> 24);
            for (int y = r.y0; y < r.y1; y++) for (int x = r.x0; x < r.x1; x++) m[y][x] = mover(s, m[y][x]);
            check(same(), "blended fill", i);
        } else if (k == 2) {
            dp_xor(&A, &r, c);
            for (int y = r.y0; y < r.y1; y++) for (int x = r.x0; x < r.x1; x++) m[y][x] ^= c & 0xFFFFFF;
            check(same(), "invert", i);
        } else if (k == 3) {
            int w = r.x1 - r.x0, h = r.y1 - r.y0, sx = rnd(W - w + 1), sy = rnd(H - h + 1);
            static dpx t[H][W];
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) t[y][x] = m[sy + y][sx + x];
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) m[r.y0 + y][r.x0 + x] = t[y][x];
            dp_copy(&A, sx, sy, &A, &r);
            check(same(), "copy (overlapping)", i);
        } else if (k == 4) {
            u8 g[8];
            for (int j = 0; j < 8; j++) g[j] = (u8)rnd(256);
            int x = rnd(W + 8) - 8, y = rnd(H + 8) - 8, at = rnd(4);
            u32 fg = rcol(), bg = rcol();
            struct fbr cl = r;
            if (cl.x0 < x) cl.x0 = (short)x;
            if (cl.y0 < y) cl.y0 = (short)y;
            if (cl.x1 > x + 8) cl.x1 = (short)(x + 8);
            if (cl.y1 > y + 8) cl.y1 = (short)(y + 8);
            if (cl.x0 >= cl.x1 || cl.y0 >= cl.y1) continue;
            dp_glyph(&A, x, y, g, fg, bg, at, &cl);
            for (int yy = cl.y0; yy < cl.y1; yy++) {
                int row = yy - y, bits = g[row];
                if (at & FBA_BOLD) bits |= bits >> 1;
                if ((at & FBA_UNDER) && row == 7) bits = 0xFF;
                for (int xx = cl.x0; xx < cl.x1; xx++)
                    m[yy][xx] = (bits >> (7 - (xx - x)) & 1 ? fg : bg) & 0xFFFFFF;
            }
            check(same(), "glyph", i);
        } else if (k == 5) {                    /* a 1-bit mask run: byte column bx0, ms bytes a row */
            int bx0 = r.x0 >> 3, ms = ((r.x1 - 1) >> 3) - bx0 + 1 + rnd(3), y0 = r.y0 - rnd(r.y0 + 1);
            int rows = r.y1 - y0;
            u8 *mk = malloc((size_t)(ms * rows));
            for (int j = 0; j < ms * rows; j++) mk[j] = (u8)rnd(256);
            u32 fg = rcol(), bg = rnd(2) ? DP_NOBG : rcol() & 0xFFFFFF;
            dp_mask(&A, bx0, y0, mk, ms, &r, fg, bg);
            for (int y = r.y0; y < r.y1; y++)
                for (int x = r.x0; x < r.x1; x++) {
                    int bit = mk[(y - y0) * ms + (x >> 3) - bx0] >> (7 - (x & 7)) & 1;
                    if (bit) m[y][x] = fg & 0xFFFFFF;
                    else if (bg != DP_NOBG) m[y][x] = bg;
                }
            free(mk);
            check(same(), "mask", i);
        } else if (k == 6) {                    /* smooth coverage, its box anywhere (also partly off), clipped */
            int gw = 1 + rnd(24), gh = 1 + rnd(24), cs = (gw + 1) / 2 + rnd(2);
            int x = rnd(W + gw) - gw, y = rnd(H + gh) - gh;
            u8 *cv = malloc((size_t)(cs * gh));
            for (int j = 0; j < cs * gh; j++) cv[j] = (u8)(rnd(3) ? rnd(256) : rnd(2) ? 0 : 0xFF);
            struct fbr cl = r;
            if (cl.x0 < x) cl.x0 = (short)x;
            if (cl.y0 < y) cl.y0 = (short)y;
            if (cl.x1 > x + gw) cl.x1 = (short)(x + gw);
            if (cl.y1 > y + gh) cl.y1 = (short)(y + gh);
            if (cl.x0 >= cl.x1 || cl.y0 >= cl.y1) { free(cv); continue; }
            u32 fg = rcol() & 0xFFFFFF, bg = rnd(2) ? DP_NOBG : rcol() & 0xFFFFFF;
            dp_cov(&A, x, y, cv, cs, &cl, &mix, fg, bg);
            for (int yy = cl.y0; yy < cl.y1; yy++)
                for (int xx = cl.x0; xx < cl.x1; xx++) {
                    int kx = xx - x, v = cv[(yy - y) * cs + kx / 2] >> (kx & 1 ? 0 : 4) & 15;
                    u32 s = mpremul(fg, gamma[v]);
                    if (bg == DP_NOBG) { if (v) m[yy][xx] = mover(s, m[yy][xx]); }
                    else if (v) m[yy][xx] = mover(s, m[yy][xx]);   /* (the table when the pixel is bg) */
                }
            free(cv);
            check(same(), bg == DP_NOBG ? "coverage over the picture" : "coverage on a background", i);
        } else if (k == 7) {                    /* an image (premultiplied) with a global opacity */
            int w = r.x1 - r.x0, h = r.y1 - r.y0, iw = w + rnd(5), ih = h + rnd(5), sx = rnd(iw - w + 1),
                sy = rnd(ih - h + 1), al = rnd(3) ? 255 : rnd(256);
            dpx *im = malloc((size_t)(iw * ih) * 4);
            for (int j = 0; j < iw * ih; j++) im[j] = rpremul();
            struct dpmap I = { im, (unsigned)iw };
            dp_image(&I, sx, sy, &A, &r, al);
            for (int y = r.y0; y < r.y1; y++)
                for (int x = r.x0; x < r.x1; x++) {
                    u32 s = im[(sy + y - r.y0) * iw + sx + x - r.x0];
                    if (al) m[y][x] = mover(al == 255 ? s : mfade(s, (u32)al), m[y][x]);
                }
            free(im);
            check(same(), "image", i);
        } else if (k == 8) {                    /* a nine-part picture onto a rectangle, clipped by r */
            int iw = 1 + rnd(20), ih = 1 + rnd(20), l = rnd(iw + 1), rr = rnd(iw - l + 1), t = rnd(ih + 1),
                bb = rnd(ih - t + 1), al = rnd(3) ? 255 : rnd(256);
            int one = !rnd(3);          /* (D113: a program's picture, wide and not stretched across, or to twice its width) */
            int two = one && rnd(2);
            if (one) iw = 65 + rnd(120), l = rr = t = bb = 0;
            dpx *im = malloc((size_t)(iw * ih) * 4);
            int opq = rnd(2);           /* (D111: an opaque picture: its rows written without a blend, repeated rows copied) */
            for (int j = 0; j < iw * ih; j++) im[j] = rpremul() | (opq && rnd(16) ? 0xFF000000u : 0);
            struct dpmap I = { im, (unsigned)iw };
            struct fbr dst;
            dst.x0 = (short)(rnd(W + 20) - 20); dst.y0 = (short)(rnd(H + 20) - 20);
            dst.x1 = (short)(dst.x0 + rnd(90)); dst.y1 = (short)(dst.y0 + rnd(opq ? 120 : 50));
            if (one) dst.x1 = (short)(dst.x0 + (two ? 2 * iw : iw));
            int mode = rnd(4);          /* (dp_nine2's DPN_COPY and DPN_HOLLOW; 0 dp_nine's own) */
            if (mode) dp_nine2(&I, iw, ih, l, t, rr, bb, &A, &dst, &r, al, mode);
            else dp_nine(&I, iw, ih, l, t, rr, bb, &A, &dst, &r, al);
            int dw = dst.x1 - dst.x0, dh = dst.y1 - dst.y0, L = l, R = rr, T = t, B = bb;
            if (l + rr > dw) { L = dw * l / (l + rr); R = dw - L; }
            if (t + bb > dh) { T = dh * t / (t + bb); B = dh - T; }
            int sxs[3] = { 0, l, iw - rr }, sws[3] = { l, iw - l - rr, rr }, sys[3] = { 0, t, ih - bb },
                shs[3] = { t, ih - t - bb, bb }, dxs[3] = { dst.x0, dst.x0 + L, dst.x1 - R },
                dws[3] = { L, dw - L - R, R }, dys[3] = { dst.y0, dst.y0 + T, dst.y1 - B }, dhs[3] = { T, dh - T - B, B };
            for (int y = r.y0; y < r.y1; y++)
                for (int x = r.x0; x < r.x1; x++) {
                    if (!al || x < dst.x0 || x >= dst.x1 || y < dst.y0 || y >= dst.y1) continue;
                    int pi = -1, pj = -1;       /* the part: the first of the three whose range holds x (y) */
                    for (int q = 0; q < 3 && pi < 0; q++) if (dws[q] > 0 && x >= dxs[q] && x < dxs[q] + dws[q]) pi = q;
                    for (int q = 0; q < 3 && pj < 0; q++) if (dhs[q] > 0 && y >= dys[q] && y < dys[q] + dhs[q]) pj = q;
                    if (pi < 0 || pj < 0 || sws[pi] <= 0 || shs[pj] <= 0) continue;
                    if ((mode & DPN_HOLLOW) && pi == 1 && pj == 1) continue;
                    int ix = sxs[pi] + (x - dxs[pi]) * sws[pi] / dws[pi], iy = sys[pj] + (y - dys[pj]) * shs[pj] / dhs[pj];
                    u32 s = im[iy * iw + ix];
                    m[y][x] = (mode & DPN_COPY) ? s & 0xFFFFFF : mover(al == 255 ? s : mfade(s, (u32)al), m[y][x]);
                }
            free(im);
            check(same(), "nine-part picture", i);
        } else if (k == 9) {                    /* a planar image through the pens, with and without a mask */
            int w = r.x1 - r.x0, h = r.y1 - r.y0, depth = 1 + rnd(4), sx = rnd(9), sy = rnd(3);
            int bpr = (sx + w + 15) / 16 * 2, stride = bpr * depth, ih = sy + h;
            u8 *img = malloc((size_t)(stride * ih)), *mk = rnd(2) ? malloc((size_t)(bpr * ih)) : 0;
            for (int j = 0; j < stride * ih; j++) img[j] = (u8)rnd(256);
            if (mk) for (int j = 0; j < bpr * ih; j++) mk[j] = (u8)rnd(256);
            dpx pens[16];
            for (int j = 0; j < 16; j++) pens[j] = rcol();
            dp_planar(img, (unsigned)stride, (unsigned)bpr, depth, mk, sx, sy, &A, &r, pens);
            for (int y = r.y0; y < r.y1; y++)
                for (int x = r.x0; x < r.x1; x++) {
                    int ix = sx + x - r.x0, iy = sy + y - r.y0, v = 0;
                    if (mk && !(mk[iy * bpr + ix / 8] >> (7 - ix % 8) & 1)) continue;
                    for (int p = 0; p < depth; p++) v |= (img[iy * stride + p * bpr + ix / 8] >> (7 - ix % 8) & 1) << p;
                    m[y][x] = pens[v] & 0xFFFFFF;
                }
            free(img);
            free(mk);
            check(same(), "planar image", i);
        } else if (k == 11) {                   /* D70 stage 12: a glyph's ready runs, clipped by r */
            int w = 1 + rnd(30), h = 1 + rnd(20), x = rnd(W + w) - w, y = rnd(H + h) - h, solid = rnd(3) == 0, q = 0;
            int sx0 = x + rnd(w + 1) - 3, sx1 = sx0 + rnd(w + 4), all = rnd(4) == 0;
            u8 px[30 * 20], sp[4 * 30 * 20 + 1];
            u32 fg = rcol() & 0xFFFFFF, bg = rnd(2) ? m[rnd(H)][rnd(W)] : rcol() & 0xFFFFFF;
            dp_mixset(&mix, fg, bg);
            for (int j = 0; j < w * h; j++) px[j] = (u8)(rnd(3) ? 0 : solid ? 60 : (1 + rnd(15)) * 4);
            for (int yy = 0; yy < h; yy++)      /* (the runs as font.c makes them: row, x + 64, length, the bytes) */
                for (int xx = 0; xx < w;) {
                    if (!px[yy * w + xx]) { xx++; continue; }
                    int e = xx;
                    while (e < w && px[yy * w + e]) e++;
                    sp[q++] = (u8)yy; sp[q++] = (u8)(xx + 64); sp[q++] = (u8)(e - xx);
                    for (int j = xx; j < e; j++) sp[q++] = px[yy * w + j];
                    xx = e;
                }
            sp[q] = 0xFF;
            if (all) { sx0 = -32768; sx1 = 32767; }
            if (!solid)                         /* (straight where the caller knows the pixel is the background) */
                for (int yy = 0; yy < h; yy++)
                    for (int xx = 0; xx < w; xx++)
                        if (px[yy * w + xx] && x + xx >= sx0 && x + xx < sx1 && y + yy >= r.y0 && y + yy < r.y1 &&
                            x + xx >= r.x0 && x + xx < r.x1)
                            a[y + yy][x + xx] = m[y + yy][x + xx] = bg;
            dp_spans(&A, x, y, sp, &r, &mix, solid, sx0, sx1);
            for (int yy = 0; yy < h; yy++)
                for (int xx = 0; xx < w; xx++) {
                    int v = px[yy * w + xx] / 4, X = x + xx, Y = y + yy;
                    if (!v || X < r.x0 || X >= r.x1 || Y < r.y0 || Y >= r.y1) continue;
                    if (solid) m[Y][X] = fg;
                    else if (m[Y][X] == bg) m[Y][X] = mover(mpremul(fg, gamma[v]), bg);
                    else m[Y][X] = mover(mpremul(fg, gamma[v]), m[Y][X]);
                }
            check(same(), "a glyph's ready runs", i);
        } else if (k == 12) {                   /* a row of glyphs from their ready runs (dp_spanrun) */
            int ng = 1 + rnd(6), h = 1 + rnd(20), y = rnd(H + h) - h, x = rnd(W) - 20, solid = rnd(3) == 0;
            static u8 sp[6][4 * 30 * 20 + 1], gp[6][30 * 20];
            struct dpglyph g[6];
            u32 fg = rcol() & 0xFFFFFF, bg = rcol() & 0xFFFFFF;
            dp_mixset(&mix, fg, bg);
            for (int j = 0; j < ng; j++) {
                int w = 1 + rnd(20), ox = rnd(9) - 4, q = 0, lo = 64, hi = -64;
                for (int t = 0; t < w * h; t++) gp[j][t] = (u8)(rnd(3) ? 0 : solid ? 60 : (1 + rnd(15)) * 4);
                for (int yy = 0; yy < h; yy++)
                    for (int xx = 0; xx < w;) {
                        if (!gp[j][yy * w + xx]) { xx++; continue; }
                        int e = xx;
                        while (e < w && gp[j][yy * w + e]) e++;
                        sp[j][q++] = (u8)yy; sp[j][q++] = (u8)(ox + xx + 64); sp[j][q++] = (u8)(e - xx);
                        for (int t = xx; t < e; t++) sp[j][q++] = gp[j][yy * w + t];
                        if (ox + xx < lo) lo = ox + xx;
                        if (ox + e > hi) hi = ox + e;
                        xx = e;
                    }
                sp[j][q] = 0xFF;
                if (hi < lo) lo = hi = 0;
                int s0 = x + rnd(10) - 5;
                g[j] = (struct dpglyph){ sp[j], (short)x, (short)s0, (short)(s0 + rnd(w + 3)), (signed char)lo,
                                         (signed char)hi, (unsigned char)solid, 0 };
                /* (the model, glyph by glyph in order; straight columns given only where the pixel is bg) */
                for (int yy = 0; yy < h; yy++)
                    for (int xx = 0; xx < w; xx++) {
                        int v = gp[j][yy * w + xx] / 4, X = x + ox + xx, Y = y + yy;
                        if (!v || X < r.x0 || X >= r.x1 || Y < r.y0 || Y >= r.y1) continue;
                        int straight = X >= g[j].s0 && X < g[j].s1;
                        if (straight && !solid) a[Y][X] = m[Y][X] = bg;
                    }
                x += w / 2 + rnd(6);
            }
            for (int j = 0; j < ng; j++)        /* (the model's own pass, after the straight pixels were made bg) */
                for (const u8 *t = g[j].s; *t != 0xFF; t += 3 + t[2])
                    for (int u = 0; u < t[2]; u++) {
                        int X = g[j].x + t[1] - 64 + u, Y = y + t[0], v = t[3 + u] / 4;
                        if (X < r.x0 || X >= r.x1 || Y < r.y0 || Y >= r.y1) continue;
                        if (solid) m[Y][X] = fg;
                        else if (X >= g[j].s0 && X < g[j].s1) m[Y][X] = mover(mpremul(fg, gamma[v]), bg);
                        else m[Y][X] = m[Y][X] == bg ? mover(mpremul(fg, gamma[v]), bg)
                                                       : mover(mpremul(fg, gamma[v]), m[Y][X]);
                    }
            dp_spanrun(&A, y, h, g, ng, &r, &mix);
            check(same(), "a row of glyphs' ready runs", i);
        } else {                                /* straight RGBA rows to premultiplied ARGB */
            u8 px[4 * 37];
            dpx out[37];
            for (int j = 0; j < 4 * 37; j++) px[j] = (u8)rnd(256);
            dp_from_rgba(px, out, 37);
            int ok = 1;
            for (int j = 0; j < 37; j++)
                ok &= out[j] == mpremul((u32)px[4 * j] << 16 | (u32)px[4 * j + 1] << 8 | px[4 * j + 2], px[4 * j + 3]);
            check(ok, "RGBA to premultiplied ARGB", i);
        }
    }
}

static void pal8(void)
{
    dpx pens[16], pal[256];
    for (int j = 0; j < 16; j++) pens[j] = rcol() & 0xFFFFFF;
    dp_pal8(pal, pens);
    int ok = 1;
    for (int j = 0; j < 16; j++)
        ok &= dp_index8(pens[j], rnd(64), rnd(64), pens) == (unsigned)j;
    check(ok, "8 bits: a pen's colour is its pen", 0);
    ok = 1;
    for (int j = 16; j < 256; j++) {
        unsigned ix = dp_index8(pal[j], rnd(64), rnd(64), pens);
        ok &= ix < 16 ? (pens[ix] == pal[j]) : (pal[ix] == pal[j]);
    }
    check(ok, "8 bits: the palette's colours exact at every place", 0);
    /* the dither's average over a 4 x 4 tile is near the colour (within a level's tenth) */
    ok = 1;
    for (int t = 0; t < 2000; t++) {
        dpx v = rcol() & 0xFFFFFF;
        if (t & 1) v = (v & 255) * 0x010101u;   /* greys too */
        int dev = 0;
        for (int sh = 0; sh <= 16; sh += 8) {
            long sum = 0;
            for (int y = 0; y < 4; y++)
                for (int x = 0; x < 4; x++) {
                    unsigned ix = dp_index8(v, x, y, pens);
                    sum += (long)gun(ix < 16 ? pens[ix] : pal[ix], sh);
                }
            long d = sum / 16 - (long)gun(v, sh);
            if (d < 0) d = -d;
            if (d > dev) dev = (int)d;
        }
        int isp = 0;
        for (int j = 0; j < 16; j++) isp |= pens[j] == v;
        if (!isp && dev > 9) { ok = 0; if (fails < 15) printf("  dither %06X off by %d\n", v, dev); }
    }
    check(ok, "8 bits: the dither's mean", 0);
}

/* ---- the push: a card of every format, the model's bytes ---- */
static void enc(int f, u32 v, u8 *o)
{
    u32 r = v >> 16 & 255, g = v >> 8 & 255, b = v & 255, w;
    switch (f) {
    case RGBFB_A8R8G8B8: o[0] = 0; o[1] = (u8)r; o[2] = (u8)g; o[3] = (u8)b; return;
    case RGBFB_A8B8G8R8: o[0] = 0; o[1] = (u8)b; o[2] = (u8)g; o[3] = (u8)r; return;
    case RGBFB_R8G8B8A8: o[0] = (u8)r; o[1] = (u8)g; o[2] = (u8)b; o[3] = 0; return;
    case RGBFB_B8G8R8A8: o[0] = (u8)b; o[1] = (u8)g; o[2] = (u8)r; o[3] = 0; return;
    case RGBFB_R8G8B8: o[0] = (u8)r; o[1] = (u8)g; o[2] = (u8)b; return;
    case RGBFB_B8G8R8: o[0] = (u8)b; o[1] = (u8)g; o[2] = (u8)r; return;
    case RGBFB_R5G6B5: w = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3; o[0] = (u8)(w >> 8); o[1] = (u8)w; return;
    case RGBFB_R5G6B5PC: w = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3; o[1] = (u8)(w >> 8); o[0] = (u8)w; return;
    case RGBFB_R5G5B5: w = (r >> 3) << 10 | (g >> 3) << 5 | b >> 3; o[0] = (u8)(w >> 8); o[1] = (u8)w; return;
    case RGBFB_R5G5B5PC: w = (r >> 3) << 10 | (g >> 3) << 5 | b >> 3; o[1] = (u8)(w >> 8); o[0] = (u8)w; return;
    case RGBFB_B5G6R5PC: w = (b >> 3) << 11 | (g >> 2) << 5 | r >> 3; o[1] = (u8)(w >> 8); o[0] = (u8)w; return;
    case RGBFB_B5G5R5PC: w = (b >> 3) << 10 | (g >> 3) << 5 | r >> 3; o[1] = (u8)(w >> 8); o[0] = (u8)w; return;
    }
}

/* D70 stage 7: the 8-bit push's tables and pen hash against dp_index8 (the plain rule): every grey, every gun value
 * against every threshold, runs of one colour (the memo), pens that repeat a colour or share a hash slot, pens
 * changed between pushes */
static void push8(void)
{
    enum { PW = 256, PH = 96 };
    static dpx px[PH][PW];
    static u8 card[PH * PW];
    struct dpmap m = { &px[0][0], PW };
    dpx pens[16];
    int ok = 1, nck = 0;
    for (int round = 0; round < 6; round++) {
        for (int j = 0; j < 16; j++)
            pens[j] = round & 1 ? (rcol() & 0xFFFFFF) : (dpx)(j * 0x111111u);
        if (round >= 2) pens[5] = pens[3];      /* a colour twice: the lower pen */
        if (round >= 4) pens[9] = pens[1] ^ 0x020000u ^ 0x000100u;   /* (likely a slot of its own or a shared one) */
        for (int y = 0; y < PH; y++)
            for (int x = 0; x < PW; x++) {
                dpx v;
                int run = 1 + (y % 7) * (y % 3 ? 1 : 9);   /* (runs up to 55: the word writes) */
                int xx = x / run * run;
                switch (y / 16) {
                case 0: v = (dpx)xx * 0x010101u; break;                         /* the greys */
                case 1: v = (dpx)xx << 16 | (dpx)(255 - xx) << 8 | (dpx)(xx / 3); break;
                case 2: v = (dpx)(xx / 2) << 16 | (dpx)xx << 8 | (dpx)(xx ^ 0x55); break;
                case 3: v = pens[(xx + y) & 15]; break;                          /* the pens */
                case 4: v = rnd(3) ? (dpx)(rnd(256) * 0x010101u) : pens[rnd(16)]; break;
                default: v = rcol() & 0xFFFFFF; break;
                }
                px[y][x] = v | (dpx)rnd(256) << 24;     /* (the top byte is ignored) */
            }
        struct dpcard c;
        memset(&c, 0, sizeof c);
        c.base = card; c.bpr = PW; c.w = PW; c.h = PH; c.pw = PW; c.ph = PH; c.format = RGBFB_CLUT; c.bpp = 1;
        int ox = rnd(4);
        struct fbr r = { (short)ox, 0, PW, PH };
        memset(card, 0xEE, sizeof card);
        dp_put(&c, &m, &r, 0, pens);
        for (int y = 0; y < PH; y++)
            for (int x = 0; x < PW; x++, nck++) {
                unsigned want = x < ox ? 0xEE : dp_index8(px[y][x], x, y, pens);
                ok &= card[y * PW + x] == want;
            }
    }
    /* a row of the pens' colours, pushed with these pens and then with others: nothing of the first kept */
    for (int round = 0; round < 2; round++) {
        dpx old[16];
        for (int j = 0; j < 16; j++)
            old[j] = pens[j];
        for (int x = 0; x < PW; x++)
            px[0][x] = old[x % 16];
        for (int pass = 0; pass < 2; pass++) {
            if (pass)
                for (int j = 0; j < 16; j++)
                    pens[j] = rcol() & 0xFFFFFF;
            struct dpcard c;
            memset(&c, 0, sizeof c);
            c.base = card; c.bpr = PW; c.w = PW; c.h = 1; c.pw = PW; c.ph = 1; c.format = RGBFB_CLUT; c.bpp = 1;
            struct fbr r = { 0, 0, PW, 1 };
            dp_put(&c, &m, &r, 0, pens);
            for (int x = 0; x < PW; x++)
                ok &= card[x] == dp_index8(px[0][x], x, 0, pens);
        }
    }
    check(ok, "8 bits: the push's tables and pen hash give dp_index8's index for every pixel", 0);
    (void)nck;
}

/* D70 stage 8: a theme's ramps (dp_pal8set): random ramps near random colours; pens exact, entries exact, the push's
 * cells, colour cache and pens against dp_index8 (the plain rule, every entry searched) for every pixel, the ramps
 * changed between pushes and taken away again; and a file of colours and their 16 indices for tools/pal8.py (the
 * model written from the rule's words) to check (deep-host-test.sh) */
static int mkramps(dpx *ent)
{
    int n = 0, nr = 1 + rnd(9);
    for (int r = 0; r < nr && n < DP_P8MAX; r++) {
        dpx a = rcol() & 0xFFFFFF, b = rcol() & 0xFFFFFF;
        int k = 2 + rnd(14);
        for (int i = 0; i < k && n < DP_P8MAX; i++) {
            dpx v = 0;
            for (int sh = 0; sh <= 16; sh += 8) {
                int ga = (int)(a >> sh & 255), gb = (int)(b >> sh & 255);
                v |= (dpx)((ga * (k - 1 - i) + gb * i) / (k - 1)) << sh;
            }
            if (rnd(9) == 0) v ^= 0x030103;                         /* (not quite on the line) */
            ent[n++] = v | (i == 0 ? DP_P8START : 0);
        }
    }
    return n;
}
static void push8t(void)
{
    enum { PW = 256, PH = 96 };
    static dpx px[PH][PW];
    static u8 card[PH * PW];
    struct dpmap m = { &px[0][0], PW };
    dpx pens[16], ent[DP_P8MAX], pal[256];
    int ok = 1, okx = 1, okp = 1;
    FILE *f = fopen(getenv("PAL8OUT") ? getenv("PAL8OUT") : "/dev/null", "w");
    for (int round = 0; round < 10; round++) {
        for (int j = 0; j < 16; j++)
            pens[j] = round & 1 ? (rcol() & 0xFFFFFF) : (dpx)(j * 0x111111u);
        int n = round == 9 ? 0 : mkramps(ent);
        if (round == 3 && n > 2)
            ent[1] = (ent[1] & DP_P8START) | pens[4];               /* (an entry that is also a pen: the pen) */
        int lim = round == 5 ? 0 : round == 6 ? 255 : 6 + rnd(40);
        dp_pal8set(ent, n, lim);
        dp_pal8(pal, pens);
        for (int j = 0; j < 16; j++)
            okp &= dp_index8(pens[j], rnd(64), rnd(64), pens) < 16 && pens[dp_index8(pens[j], 0, 0, pens)] == pens[j];
        for (int j = 0; j < n; j++) {
            unsigned ix = dp_index8(ent[j] & 0xFFFFFF, rnd(64), rnd(64), pens);
            okx &= ix < 16 ? pens[ix] == (ent[j] & 0xFFFFFF) : pal[ix] == (ent[j] & 0xFFFFFF);
        }
        for (int y = 0; y < PH; y++)
            for (int x = 0; x < PW; x++) {
                dpx v;
                int run = 1 + (y % 7) * (y % 3 ? 1 : 9);
                int xx = x / run * run;
                switch (y / 16) {
                case 0: v = (dpx)xx * 0x010101u; break;
                case 1: v = n ? (ent[(xx + y) % n] & 0xFFFFFF) ^ (dpx)rnd(4) : rcol(); break;   /* near the ramps */
                case 2: { dpx a = n ? ent[(xx / 8) % n] : 0, b = n ? ent[(xx / 8 + 1) % n] : 0;   /* between two */
                          v = 0;
                          for (int sh = 0; sh <= 16; sh += 8)
                              v |= (dpx)(((int)(a >> sh & 255) * (8 - xx % 8) + (int)(b >> sh & 255) * (xx % 8)) / 8) << sh;
                          break; }
                case 3: v = pens[(xx + y) & 15]; break;
                case 4: v = rnd(3) ? (dpx)(rnd(256) * 0x010101u) : pens[rnd(16)]; break;
                default: v = rcol() & 0xFFFFFF; break;
                }
                px[y][x] = v | (dpx)rnd(256) << 24;
            }
        struct dpcard c;
        memset(&c, 0, sizeof c);
        c.base = card; c.bpr = PW; c.w = PW; c.h = PH; c.pw = PW; c.ph = PH; c.format = RGBFB_CLUT; c.bpp = 1;
        int ox = rnd(4);
        struct fbr r = { (short)ox, 0, PW, PH };
        memset(card, 0xEE, sizeof card);
        dp_put(&c, &m, &r, 0, pens);
        for (int y = 0; y < PH; y++)
            for (int x = 0; x < PW; x++) {
                unsigned want = x < ox ? 0xEE : dp_index8(px[y][x], x, y, pens);
                ok &= card[y * PW + x] == want;
            }
        if (f && n) {                   /* the model's check: the palette, then colours and their 16 indices */
            fprintf(f, "pal %d %d", n, lim);
            for (int j = 0; j < 16; j++) fprintf(f, " %06X", pens[j]);
            for (int j = 0; j < n; j++) fprintf(f, " %07X", ent[j]);
            fprintf(f, "\n");
            for (int k = 0; k < 400; k++) {
                dpx v = px[rnd(PH)][rnd(PW)] & 0xFFFFFF;
                fprintf(f, "c %06X", v);
                for (int t = 0; t < 16; t++) fprintf(f, " %u", dp_index8(v, t & 3, t >> 2, pens));
                fprintf(f, "\n");
            }
        }
    }
    if (f) fclose(f);
    dp_pal8set(0, 0, 0);
    check(okp, "8 bits, a theme's ramps: a pen's colour is its pen", 0);
    check(okx, "8 bits, a theme's ramps: every entry's colour exact", 0);
    check(ok, "8 bits, a theme's ramps: the push's cells and cache give dp_index8's index for every pixel", 0);
}

static void push(void)
{
    static const int fmts[] = { RGBFB_A8R8G8B8, RGBFB_A8B8G8R8, RGBFB_R8G8B8A8, RGBFB_B8G8R8A8, RGBFB_R8G8B8,
                                RGBFB_B8G8R8, RGBFB_R5G6B5, RGBFB_R5G6B5PC, RGBFB_R5G5B5, RGBFB_R5G5B5PC,
                                RGBFB_B5G6R5PC, RGBFB_B5G5R5PC, RGBFB_CLUT };
    static const int scales[] = { 0, 2, 3, 4, 6, 8 };
    dpx pens[16], pal[256];
    for (int j = 0; j < 16; j++) pens[j] = rcol() & 0xFFFFFF;
    dp_pal8(pal, pens);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            a[y][x] = rnd(4) ? rcol() & 0xFFFFFF : pens[rnd(16)];
    for (int y = 0; y < H; y += 3)              /* D70 stage 7: runs of one colour (the pushes write them by words) */
        for (int x = 0; x < W; x++)
            a[y][x] = a[y][x / (1 + y % 17) * (1 + y % 17)];
    for (int i = 0; i < 1200; i++) {
        int f = fmts[rnd(13)], bpp = f == RGBFB_CLUT ? 1 : f == RGBFB_R8G8B8 || f == RGBFB_B8G8R8 ? 3
                                   : f >= RGBFB_A8R8G8B8 && f <= RGBFB_B8G8R8A8 ? 4 : 2;
        int q = scales[rnd(6)], qq = q > 2 ? q : 2;
        struct dpcard c;
        memset(&c, 0, sizeof c);
        c.format = (u8)f; c.bpp = (u8)bpp; c.q = (u8)q;
        c.w = W; c.h = H;
        c.pw = (unsigned short)(fb_up(W, qq) - rnd(2)); c.ph = (unsigned short)(fb_up(H, qq) - rnd(2));
        if (qq == 2) c.pw = W, c.ph = H;
        c.bpr = (unsigned)c.pw * bpp + (unsigned)rnd(9);
        size_t sz = (size_t)c.bpr * c.ph;
        u8 *card = malloc(sz + 64), *want = malloc(sz + 64);
        for (size_t j = 0; j < sz + 64; j++) card[j] = want[j] = (u8)(j * 7 + 3);
        c.base = card + 32;
        dpx *row = malloc((size_t)(c.pw > W ? c.pw : W) * 4);
        c.row = rnd(8) ? row : 0;               /* no row buffer: no pointer and no scale */
        dpx ptr[DP_PTRMAX * DP_PTRMAX];
        struct dpptr p = { ptr, 1 + rnd(DP_PTRMAX), 1 + rnd(DP_PTRMAX), rnd(W + 40) - 30, rnd(H + 40) - 30 };
        for (int j = 0; j < p.w * p.h; j++) ptr[j] = rpremul();
        int hasp = rnd(4) != 0;
        struct fbr r;
        r.x0 = (short)(rnd(W + 20) - 10); r.y0 = (short)(rnd(H + 20) - 10);
        r.x1 = (short)(r.x0 + rnd(W)); r.y1 = (short)(r.y0 + rnd(H));
        dp_put(&c, &A, &r, hasp ? &p : 0, pens);
        /* the model */
        int eq = c.row ? qq : 2, x0 = r.x0 < 0 ? 0 : r.x0, y0 = r.y0 < 0 ? 0 : r.y0, x1 = r.x1 > W ? W : r.x1,
            y1 = r.y1 > H ? H : r.y1;
        int ptrok = hasp && c.row;
        if (x0 < x1 && y0 < y1) {
            int X0 = fb_up(x0, eq), X1 = fb_up(x1, eq), Y0 = fb_up(y0, eq), Y1 = fb_up(y1, eq);
            if (eq > 2) { if (X1 > c.pw) X1 = c.pw; if (Y1 > c.ph) Y1 = c.ph; }
            int PX = fb_up(p.x, eq), PY = fb_up(p.y, eq), PW = fb_up(p.w, eq), PH = fb_up(p.h, eq);
            for (int Y = Y0; Y < Y1; Y++)
                for (int X = X0; X < X1; X++) {
                    u32 v = a[2 * Y / eq][2 * X / eq];
                    if (ptrok && X >= PX && X < PX + PW && Y >= PY && Y < PY + PH)
                        v = mover(ptr[(2 * (Y - PY) / eq) * p.w + 2 * (X - PX) / eq], v);
                    u8 *o = want + 32 + (size_t)Y * c.bpr + (size_t)X * bpp;
                    if (f == RGBFB_CLUT) o[0] = (u8)dp_index8(v, X, Y, pens);
                    else enc(f, v, o);
                }
        }
        check(!memcmp(card, want, sz + 64), "push into the card", i);
        free(card); free(want); free(row);
    }
}

/* D78 (docs/d78-media.md 5): an 8-bit picture through a palette at scales 1-4, clipped anywhere inside it, against
 * the plain rule; nothing written outside the part asked for */
static void chunky8(void)
{
    static u8 src[40 * 30];
    dpx pal[256];
    for (int i = 0; i < 256; i++)
        pal[i] = rcol() & 0xFFFFFFu;
    for (int i = 0; i < 2000; i++) {
        int sw = 1 + rnd(38), sh = 1 + rnd(14), sc = 1 + rnd(4), bpr = sw + rnd(3);
        if (sw * sc > W) sw = W / sc;
        if (sh * sc > H) sh = H / sc;
        for (int k = 0; k < (int)sizeof src; k++)
            src[k] = (u8)rnd(256);
        int ox = rnd(W - sw * sc + 1), oy = rnd(H - sh * sc + 1);
        struct fbr r;
        r.x0 = (short)(ox + rnd(sw * sc)); r.y0 = (short)(oy + rnd(sh * sc));
        r.x1 = (short)(r.x0 + 1 + rnd(ox + sw * sc - r.x0)); r.y1 = (short)(r.y0 + 1 + rnd(oy + sh * sc - r.y0));
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                a[y][x] = m[y][x] = rcol();
        static dpx card[H][W + 3], cwant[H][W + 3];     /* (D78 12.5: the card's memory written in the same pass) */
        int withcard = i & 1;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W + 3; x++)
                card[y][x] = cwant[y][x] = rcol();
        if (withcard)
            dp_chunky8c(src, (unsigned)bpr, ox, oy, sc, pal, &A, &r, (unsigned char *)card, (W + 3) * 4);
        else
            dp_chunky8(src, (unsigned)bpr, ox, oy, sc, pal, &A, &r);
        for (int y = r.y0; y < r.y1; y++)
            for (int x = r.x0; x < r.x1; x++) {
                m[y][x] = pal[src[(y - oy) / sc * bpr + (x - ox) / sc]];
                if (withcard)
                    cwant[y][x] = m[y][x];
            }
        check(same(), "an 8-bit picture through its palette", i);
        check(!memcmp(card, cwant, sizeof card), "an 8-bit picture into the card's memory too", i);
    }
}

/* D107: turned glyphs (dp_covturn, dp_turnbox, dp_sin14): at 0 degrees as dp_cov over a picture, at 90 the
 * model's exact mapping, at any angle nothing drawn outside the turned box */
static void turned(void)
{
    struct dpmix mix;
    u8 gamma[16];
    for (int i = 0; i < 16; i++)
        gamma[i] = (u8)(i * 17);
    dp_mixinit(&mix, gamma);
    check(dp_sin14(30) == 8192 && dp_sin14(150) == 8192 && dp_sin14(210) == -8192 && dp_sin14(-30) == -8192 &&
          dp_sin14(90) == 16384 && dp_sin14(270) == -16384 && dp_sin14(360 + 45) == 11585 && dp_sin14(180) == 0,
          "turned: the sine table", 0);
    for (int i = 0; i < 3000; i++) {
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                a[y][x] = m[y][x] = rcol() & 0xFFFFFF;
        int gw = 1 + rnd(20), gh = 1 + rnd(20), cs = (gw + 1) / 2;
        u8 *cv = malloc((size_t)(cs * gh));
        for (int j = 0; j < cs * gh; j++) cv[j] = (u8)rnd(256);
        int ox = rnd(W), oy = rnd(H), gx = rnd(40) - 20, gy = rnd(30) - 25, d = i % 3 == 2 ? rnd(720) - 360 : i % 3 * 90;
        int c14 = dp_sin14(d + 90), s14 = dp_sin14(d);
        u32 fg = rcol() & 0xFFFFFF;
        struct fbr b, cl;
        dp_turnbox(ox, oy, gx, gy, gw, gh, c14, s14, &b);
        cl = (struct fbr){ 0, 0, W, H };      /* (the whole picture: the box must hold all that is drawn) */
        dp_covturn(&A, cv, cs, gw, gh, ox, oy, gx, gy, c14, s14, &cl, &mix, fg);
        if (d == 0 || d == 90) {
            for (int yy = cl.y0; yy < cl.y1; yy++)
                for (int xx = cl.x0; xx < cl.x1; xx++) {
                    int u = d == 0 ? xx - ox : yy - oy, v = d == 0 ? yy - oy : -(xx - ox) - 1;
                    int ki = u - gx, kj = v - gy;
                    if (ki < 0 || kj < 0 || ki >= gw || kj >= gh) continue;
                    int cvv = cv[kj * cs + ki / 2] >> (ki & 1 ? 0 : 4) & 15;
                    if (cvv) m[yy][xx] = mover(mpremul(fg, gamma[cvv]), m[yy][xx]);
                }
            check(same(), d == 0 ? "turned 0 degrees as the upright model" : "turned 90 degrees as the model", i);
        } else {
            int out = 0;
            for (int y = 0; y < H; y++)
                for (int x = 0; x < W; x++)
                    if (a[y][x] != m[y][x] && (x < b.x0 || x >= b.x1 || y < b.y0 || y >= b.y1)) out++;
            check(!out, "turned: nothing outside the turned box", i);
        }
        free(cv);
    }
}

int main(void)
{
    srand(70);
    rounding();
    ops();
    pal8();
    push8();
    push8t();
    push();
    chunky8();
    turned();
    printf("%s deep-host-test: %d checks, %d failed\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails != 0;
}
