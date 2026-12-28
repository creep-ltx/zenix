/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-files: the colour picture at the end of an Amiga NAME.info (AmigaOS 3.5 and later): an IFF FORM ICON whose FACE
 * says the size (width - 1, height - 1), then the first of
 *   IMAG  a palette picture: see-through colour, colours - 1, flags (1 it has one, 2 a palette follows), the two formats
 *         (1: packed), bits a pixel, picture bytes - 1, palette bytes - 1; packed: a stream of bits, a count of 8 (0-127:
 *         that many + 1 values follow, 129-255: the next value 257 - count times), values of the picture's bits (8 for the palette)
 *   ARGB  true colour (AmigaOS 4 and the 3.2 icons): 10 bytes, then a zlib stream of alpha, red, green, blue a pixel
 * Written from the formats' public descriptions and checked against icons (docs/d57-zine-guest.md 23.10). No system calls:
 * tools/tests/amicontest.c runs it on the PC. Everything in the file is untrusted. */
#include "amicon.h"
#include "miniz_tinfl.h"
#include <string.h>

static u32 b16(const u8 *p) { return (u32)p[0] << 8 | p[1]; }
static u32 b32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }

/* n values of bits bits from the packed s (len bytes) into out; short data leaves the rest 0 */
static void unpack(const u8 *s, u32 len, u32 bits, u8 *out, u32 n)
{
    u32 at = 0, end = len * 8, o = 0;
    while (o < n && at + 8 + bits <= end) {
        u32 c = (b16(s + at / 8) << (at & 7) >> 8) & 0xFF;      /* (the byte after it is there: bits more follow) */
        at += 8;
        if (c == 128)
            continue;
        u32 k = c < 128 ? c + 1 : 257 - c, v = 0;
        for (u32 i = 0; i < k && o < n; i++) {
            if (!i || c < 128) {
                if (at + bits > end)
                    return;
                v = 0;
                for (u32 b = 0; b < bits; b++, at++)
                    v = v << 1 | (s[at / 8] >> (7 - (at & 7)) & 1);
            }
            out[o++] = (u8)v;
        }
    }
}

static int imag(const u8 *b, u32 l, u32 *px, u32 n, void *(*get)(unsigned long), void (*put)(void *))
{
    if (l < 10)
        return -1;
    u32 nc = b[1] + 1u, bits = b[5], ni = b16(b + 6) + 1, np = b16(b + 8) + 1;
    if (!(b[2] & 2) || !bits || bits > 8 || ni > l - 10 || np > l - 10 - ni)
        return -1;
    u8 *t = get(n + 768);
    if (!t)
        return -1;
    memset(t, 0, n + 768);
    if (b[3])
        unpack(b + 10, ni, bits, t, n);
    else
        memcpy(t, b + 10, ni < n ? ni : n);
    if (b[4])
        unpack(b + 10 + ni, np, 8, t + n, nc * 3);
    else
        memcpy(t + n, b + 10 + ni, np < nc * 3 ? np : nc * 3);
    for (u32 i = 0; i < n; i++) {
        const u8 *c = t + n + 3 * (u32)t[i];
        px[i] = (b[2] & 1) && t[i] == b[0] ? 0 : 0xFF000000u | (u32)c[0] << 16 | (u32)c[1] << 8 | c[2];
    }
    put(t);
    return 0;
}

static int argb(const u8 *b, u32 l, u32 *px, u32 n, void *(*get)(unsigned long), void (*put)(void *))
{
    if (l < 12)
        return -1;
    tinfl_decompressor *d = get(sizeof *d);
    if (!d)
        return -1;
    tinfl_init(d);
    size_t in = l - 10, out = n * 4;
    u8 *o = (u8 *)px;
    tinfl_status st = tinfl_decompress(d, b + 10, &in, o, o, &out, TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    put(d);
    if (st != TINFL_STATUS_DONE || out != n * 4)
        return -1;
    for (u32 i = 0; i < n; i++)
        px[i] = b32(o + 4 * i);
    return 0;
}

/* the same from the FORM ICON itself, of n bytes (icon.library keeps only that) */
u32 *amicon_form(const u8 *f, u32 n, u32 *w, u32 *h, void *(*get)(unsigned long), void (*put)(void *))
{
    if (n < 12 || memcmp(f, "FORM", 4) || memcmp(f + 8, "ICON", 4))
        return 0;
    u32 end = b32(f + 4) < n - 8 ? 8 + b32(f + 4) : n, p = 12;
    *w = 0;
    while (p + 8 <= end) {
        const u8 *b = f + p + 8;
        u32 l = b32(f + p + 4);
        if (l > end - p - 8)
            return 0;
        int im = !memcmp(f + p, "IMAG", 4), ar = !memcmp(f + p, "ARGB", 4);
        if (!memcmp(f + p, "FACE", 4) && l >= 2)
            *w = b[0] + 1u, *h = b[1] + 1u;
        else if (*w && (im || ar)) {
            u32 *px = get(*w * *h * 4);
            if (px && (im ? imag : argb)(b, l, px, *w * *h, get, put) == 0)
                return px;
            if (px)
                put(px);
        }
        p += 8 + l + (l & 1);
    }
    return 0;
}
u32 *amicon(const u8 *f, u32 n, u32 *w, u32 *h, void *(*get)(unsigned long), void (*put)(void *))
{
    for (u32 i = 78; i + 12 <= n; i++)
        if (f[i] == 'F' && !memcmp(f + i, "FORM", 4) && !memcmp(f + i + 8, "ICON", 4))
            return amicon_form(f + i, n - i, w, h, get, put);
    return 0;
}

/* px of w x h made tw x th (not larger), each pixel the average of what it covers, premultiplied (dpy_image_argb) */
void amicon_fit(const u32 *px, u32 w, u32 h, u32 *to, u32 tw, u32 th)
{
    for (u32 y = 0; y < th; y++)
        for (u32 x = 0; x < tw; x++) {
            u32 y0 = y * h / th, y1 = (y + 1) * h / th, x0 = x * w / tw, x1 = (x + 1) * w / tw, a = 0, r = 0, g = 0, b = 0, c = 0;
            if (y1 == y0) y1++;
            if (x1 == x0) x1++;
            for (u32 v = y0; v < y1; v++)
                for (u32 u = x0; u < x1; u++) {
                    u32 q = px[v * w + u], t = q >> 24;
                    a += t, c++;
                    r += (q >> 16 & 255) * t, g += (q >> 8 & 255) * t, b += (q & 255) * t;
                }
            to[y * tw + x] = (a / c) << 24 | (r / 255 / c) << 16 | (g / 255 / c) << 8 | b / 255 / c;
        }
}
