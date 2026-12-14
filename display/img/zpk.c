/* SPDX-License-Identifier: GPL-2.0-only */
/* A theme's pack of decoded pictures (zpk.h; DESIGN D70, docs/d70-zenith.md 25.1). No system calls and no libz: the
 * session and the PC's test (tools/zpk-host-test.c) build the same file. Everything read is checked: a damaged pack
 * fails, never writes past its picture. */
#include "zpk.h"

typedef unsigned char u8;
typedef unsigned u32;

static u32 be16(const u8 *p) { return (u32)p[0] << 8 | p[1]; }
static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }

unsigned zpk_hash(const unsigned char *p, unsigned n)
{
    u32 h = 2166136261u;
    while (n--)
        h = (h ^ *p++) * 16777619u;
    return h;
}

int zpk_index(const unsigned char *f, unsigned n, struct zpk_ent *e, int max, unsigned *hash)
{
    if (n < 12 || be32(f) != ZPK_MAGIC)
        return -1;
    *hash = be32(f + 4);
    u32 cnt = be16(f + 8), o = 12;
    if ((int)cnt > max)
        return -1;
    for (u32 i = 0; i < cnt; i++) {
        if (o >= n)
            return -1;
        u32 l = f[o], pad = 1 + (l & 1);      /* (the name's 0, and one more when the entry would be odd) */
        u32 len = 1 + l + pad + 12;
        if (!l || l >= ZPK_NAME || n - o < len || f[o + 1 + l] || f[o + l + pad])
            return -1;
        const u8 *q = f + o + 1 + l + pad;
        for (u32 k = 0; k < l; k++)
            if (f[o + 1 + k] < 0x21 || f[o + 1 + k] > 0x7E)
                return -1;
        e[i].name = (const char *)f + o + 1;
        e[i].w = be16(q);
        e[i].h = be16(q + 2);
        e[i].off = be32(q + 4);
        e[i].bytes = be32(q + 8);
        if (!e[i].w || !e[i].h || e[i].w > 2048 || e[i].h > 2048 || e[i].off > n || e[i].bytes > n - e[i].off)
            return -1;
        o += len;
    }
    return (int)cnt;
}

int zpk_decode(const unsigned char *f, const struct zpk_ent *e, unsigned *out)
{
    u32 idx[64];
    for (int i = 0; i < 64; i++)
        idx[i] = 0;
    const u8 *s = f + e->off, *end = s + e->bytes;
    u32 *o = out, *oend = out + e->w * e->h, p = 0;
    while (o < oend) {
        if (s >= end)
            return -1;
        u32 c = *s++;
        if (c < 0x40) {
            *o++ = p = idx[c];
            continue;                   /* (an index's pixel is in the index already) */
        }
        if (c >= 0xC0 && c < 0xFE) {
            u32 k = (c & 0x3F) + 1;
            if (k > (u32)(oend - o))
                return -1;
            while (k--)
                *o++ = p;
            continue;
        }
        u32 a = p >> 24, r = p >> 16 & 255, g = p >> 8 & 255, b = p & 255;
        if (c < 0x80) {
            r = (r + (c >> 4 & 3) - 2) & 255;
            g = (g + (c >> 2 & 3) - 2) & 255;
            b = (b + (c & 3) - 2) & 255;
        } else if (c < 0xC0) {
            if (s >= end)
                return -1;
            u32 dg = (c & 0x3F) - 32, d = *s++;
            r = (r + dg + (d >> 4) - 8) & 255;
            g = (g + dg) & 255;
            b = (b + dg + (d & 15) - 8) & 255;
        } else if (c == 0xFE) {
            if (end - s < 3)
                return -1;
            r = s[0], g = s[1], b = s[2];
            s += 3;
        } else {
            if (end - s < 4)
                return -1;
            a = s[0], r = s[1], g = s[2], b = s[3];
            s += 4;
        }
        p = a << 24 | r << 16 | g << 8 | b;
        idx[(r * 3 + g * 5 + b * 7 + a * 11) & 63] = p;
        *o++ = p;
    }
    return s == end ? 0 : -1;
}
