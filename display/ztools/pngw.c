/* SPDX-License-Identifier: GPL-2.0-only */
/* A PNG written row by row (DESIGN D71 3 and 12, docs/d71-zenith-tools.md): 8-bit RGB, each row with the Sub filter,
 * its zlib stream made by zdefl (the 68k's deflate: miniz's tdefl took 30-400 s for an 800 x 600 screen on a 14 MHz
 * 68020) and cut into IDAT chunks of at most 32 KB. The zlib header and Adler-32 are written here. */
#include "libz.h"
#include "zdefl.h"
#include "pngw.h"

int pngw_level = ZDEFL_DEFAULT;
#define crc zdefl_crc

static void be32(unsigned char *p, u32 v) { p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v; }
static int chunk(struct pngw *w, const char *type, const unsigned char *d, u32 n)
{
    unsigned char h[8];
    be32(h, n);
    memcpy(h + 4, type, 4);
    u32 c = crc(crc(0, h + 4, 4), d, n);
    unsigned char t[4];
    be32(t, c);
    if (w->out(w->ctx, h, 8) < 0 || (n && w->out(w->ctx, d, n) < 0) || w->out(w->ctx, t, 4) < 0)
        return w->err = -EIO;
    return 0;
}
static int flush_idat(struct pngw *w)
{
    if (!w->n)
        return 0;
    int r = chunk(w, "IDAT", w->buf, w->n);
    w->n = 0;
    return r;
}
static int put(void *user, const void *p, unsigned len)
{
    struct pngw *w = user;
    const unsigned char *s = p;
    while (len) {
        u32 c = PNGW_IDAT - w->n;
        if (c > len) c = len;
        memcpy(w->buf + w->n, s, c);
        w->n += c;
        s += c;
        len -= c;
        if (w->n == PNGW_IDAT && flush_idat(w) < 0)
            return w->err;
    }
    return 0;
}
static int open_as(struct pngw *w, int width, int height, int (*out)(void *, const void *, u32), void *ctx, int alpha)
{
    memset(w, 0, sizeof *w);
    w->out = out;
    w->ctx = ctx;
    w->w = width;
    w->alpha = alpha;
    w->buf = malloc(PNGW_IDAT);
    w->d = zdefl_new(pngw_level, put, w);
    w->prev = malloc((u32)width * 4 + 4);   /* (none: every row filtered, as before) */
    if (!w->buf || !w->d) {
        pngw_free(w);
        return -ENOMEM;
    }
    static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
    unsigned char ih[13];
    be32(ih, (u32)width);
    be32(ih + 4, (u32)height);
    ih[8] = 8; ih[9] = alpha ? 6 : 2; ih[10] = ih[11] = ih[12] = 0;
    if (out(ctx, sig, 8) < 0 || chunk(w, "IHDR", ih, 13) < 0) {
        pngw_free(w);
        return -EIO;
    }
    w->adler = 1;
    static const unsigned char zh[2] = { 0x78, 0x01 };     /* zlib: deflate, a 32 KB window, no dictionary */
    put(w, zh, 2);
    return 0;
}
int pngw_open(struct pngw *w, int width, int height, int (*out)(void *, const void *, u32), void *ctx) { return open_as(w, width, height, out, ctx, 0); }
int pngw_open_rgba(struct pngw *w, int width, int height, int (*out)(void *, const void *, u32), void *ctx) { return open_as(w, width, height, out, ctx, 1); }
static int row_rgba(struct pngw *w, const unsigned *px)        /* (icons: small, so plain) */
{
    u32 n = (u32)w->w * 4 + 1, pr = 0;
    unsigned char *r = zdefl_room(w->d, n);
    if (!r) return w->err = w->err ? w->err : -ENOMEM;
    r[0] = 1;                           /* Sub */
    for (int i = 0; i < w->w; i++) {
        u32 v = px[i] << 8 | px[i] >> 24;       /* R G B A */
        for (int k = 0; k < 4; k++) r[1 + 4 * i + k] = (unsigned char)((v >> (24 - 8 * k)) - (pr >> (24 - 8 * k)));
        pr = v;
    }
    w->adler = zdefl_adler(w->adler, r, n);
    int e = zdefl_commit(w->d, n);
    if (e) w->err = w->err ? w->err : e;
    return w->err;
}
int pngw_row(struct pngw *w, const unsigned *px)
{
    if (w->err)
        return w->err;
    if (w->alpha)
        return row_rgba(w, px);
    u32 n = (u32)w->w * 3 + 1;
    /* a row like the one before: its filtered bytes are the same, the compressor repeats them without a search and
     * the check is moved on from the row's sums (a = a + S, b = b + n * a + W), not byte by byte */
    if (w->have_prev) {
        const unsigned *q = w->prev, *e = px + w->w, *s = px;
        while (s < e && *s == *q) { s++; q++; }
        if (s == e) {
            u32 a = w->adler & 0xFFFF, b = w->adler >> 16;
            b = (b + (u32)(((unsigned long long)n * a) % 65521u) + w->rb) % 65521u;
            a = (a + w->ra) % 65521u;
            w->adler = b << 16 | a;
            int e2 = zdefl_repeat(w->d, n);
            if (e2) w->err = w->err ? w->err : e2;
            return w->err;
        }
    }
    /* the row filtered straight into the compressor's window, its check sums made on the way (one pass) */
    unsigned char *r = zdefl_room(w->d, n + 4);
    if (!r) return w->err = w->err ? w->err : -ENOMEM;
    r[0] = 1;                           /* Sub: each byte less the one a pixel left of it */
    u32 pr = 0, A = 1, B = 1;           /* the row's sums from zero, the filter byte in them */
    const unsigned *s = px, *e = px + w->w;
    unsigned char *o = r + 1;
    while (s < e) {
        const unsigned *ce = e - s > 1200 ? s + 1200 : e;   /* (pieces whose sums stay below 2^32) */
        u32 ra = 0, rb = 0, m = (u32)(ce - s) * 3;
        while (s < ce) {
            u32 v = *s++;
#if defined(__mc68020__) || defined(__mc68030__) || defined(__mc68040__) || defined(__mc68060__)
            u32 d = ((v | 0x80808080u) - (pr & 0x7F7F7F7Fu)) ^ ((v ^ ~pr) & 0x80808080u);
            *(u32 *)(void *)o = d << 8;     /* (a longword at any address; its 4th byte the next pixel's first) */
            u32 x = (d >> 16) & 255, y = (d >> 8) & 255, z = d & 255;
#else
            u32 x = ((v >> 16) - (pr >> 16)) & 255, y = ((v >> 8) - (pr >> 8)) & 255, z = (v - pr) & 255;
            o[0] = (unsigned char)x; o[1] = (unsigned char)y; o[2] = (unsigned char)z;
#endif
            o += 3;
            pr = v;
            ra += x; rb += ra;
            ra += y; rb += ra;
            ra += z; rb += ra;
        }
        B = (B + (u32)(((unsigned long long)m * A) % 65521u) + rb % 65521u) % 65521u;   /* (the piece after A) */
        A = (A + ra) % 65521u;
    }
    w->ra = A;
    w->rb = B;
    u32 a = w->adler & 0xFFFF, b = w->adler >> 16;
    b = (b + (u32)(((unsigned long long)n * a) % 65521u) + w->rb) % 65521u;
    a = (a + w->ra) % 65521u;
    w->adler = b << 16 | a;
    if (w->prev) { memcpy(w->prev, px, (u32)w->w * 4); w->have_prev = 1; }
    int e2 = zdefl_commit(w->d, n);
    if (e2) w->err = w->err ? w->err : e2;
    return w->err;
}
int pngw_close(struct pngw *w)
{
    int r = w->err;
    if (!r && zdefl_finish(w->d) < 0)
        r = w->err ? w->err : -EIO;
    if (!r) {
        unsigned char t[4];
        be32(t, w->adler);
        if (put(w, t, 4)) r = w->err ? w->err : -EIO;
    }
    if (!r) r = flush_idat(w);
    if (!r) r = chunk(w, "IEND", 0, 0);
    pngw_free(w);
    return r;
}
void pngw_free(struct pngw *w)
{
    free(w->buf);
    zdefl_free(w->d);
    free(w->prev);
    w->prev = 0;
    w->buf = 0;
    w->d = 0;
}
