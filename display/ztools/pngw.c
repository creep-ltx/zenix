/* SPDX-License-Identifier: GPL-2.0-only */
/* A PNG written row by row (DESIGN D71 3, docs/d71-zenith-tools.md): 8-bit RGB, each row with the Sub filter, its
 * zlib stream made by miniz's tdefl (gzip's compressor: no second deflate) and cut into IDAT chunks of at most 32 KB.
 * The compressor's state (about 300 KB) is allocated for the picture and freed at the end. The zlib stream's header and
 * Adler-32 are written here: Zenix's miniz build has no adler32 (user/miniz/miniz.h), so tdefl makes raw deflate. */
#include "libz.h"
#include "miniz.h"
#include "pngw.h"

static u32 crct[256];
static u32 crc(u32 c, const unsigned char *p, u32 n)
{
    if (!crct[1])
        for (u32 k = 0; k < 256; k++) { u32 v = k; for (int j = 0; j < 8; j++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1; crct[k] = v; }
    c = ~c;
    while (n--) c = crct[(c ^ *p++) & 0xFF] ^ (c >> 8);
    return ~c;
}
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
static mz_bool put(const void *p, int len, void *user)
{
    struct pngw *w = user;
    const unsigned char *s = p;
    while (len > 0) {
        u32 c = PNGW_IDAT - w->n;
        if (c > (u32)len) c = (u32)len;
        memcpy(w->buf + w->n, s, c);
        w->n += c;
        s += c;
        len -= (int)c;
        if (w->n == PNGW_IDAT && flush_idat(w) < 0)
            return 0;
    }
    return 1;
}
int pngw_open(struct pngw *w, int width, int height, int (*out)(void *, const void *, u32), void *ctx)
{
    memset(w, 0, sizeof *w);
    w->out = out;
    w->ctx = ctx;
    w->w = width;
    w->buf = malloc(PNGW_IDAT);
    w->row = malloc((u32)width * 3 + 1);
    w->d = malloc(sizeof(tdefl_compressor));
    if (!w->buf || !w->row || !w->d) {
        pngw_free(w);
        return -ENOMEM;
    }
    static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
    unsigned char ih[13];
    be32(ih, (u32)width);
    be32(ih + 4, (u32)height);
    ih[8] = 8; ih[9] = 2; ih[10] = ih[11] = ih[12] = 0;
    if (out(ctx, sig, 8) < 0 || chunk(w, "IHDR", ih, 13) < 0) {
        pngw_free(w);
        return -EIO;
    }
    /* runs only: on the PC as small as 4 probes for a screen and 1.7 times as fast on a noisy one (4 probes took 387 s
     * for Undercity's 800 x 600 on an emulated 68020) */
    tdefl_init(w->d, put, w, TDEFL_RLE_MATCHES | 1);
    w->adler = 1;
    static const unsigned char zh[2] = { 0x78, 0x01 };     /* zlib: deflate, a 32 KB window, no dictionary */
    put(zh, 2, w);
    return 0;
}
int pngw_row(struct pngw *w, const unsigned *px)
{
    if (w->err)
        return w->err;
    unsigned char *r = w->row;
    r[0] = 1;                           /* Sub: each byte less the one a pixel left of it */
    unsigned pr = 0;
    for (int x = 0; x < w->w; x++) {
        unsigned v = px[x];
        r[1 + 3 * x] = (unsigned char)((v >> 16) - (pr >> 16));
        r[2 + 3 * x] = (unsigned char)((v >> 8) - (pr >> 8));
        r[3 + 3 * x] = (unsigned char)(v - pr);
        pr = v;
    }
    u32 a = w->adler & 0xFFFF, b = w->adler >> 16, n = (u32)w->w * 3 + 1;
    for (u32 i = 0; i < n;) {           /* Adler-32, in runs short enough for 32-bit sums */
        u32 k = n - i > 3800 ? 3800 : n - i;
        for (u32 j = 0; j < k; j++) { a += r[i + j]; b += a; }
        a %= 65521;
        b %= 65521;
        i += k;
    }
    w->adler = b << 16 | a;
    if (tdefl_compress_buffer(w->d, r, (size_t)w->w * 3 + 1, TDEFL_NO_FLUSH) == TDEFL_STATUS_PUT_BUF_FAILED)
        return w->err ? w->err : (w->err = -EIO);
    return 0;
}
int pngw_close(struct pngw *w)
{
    int r = w->err;
    if (!r && tdefl_compress_buffer(w->d, 0, 0, TDEFL_FINISH) == TDEFL_STATUS_PUT_BUF_FAILED)
        r = w->err ? w->err : -EIO;
    if (!r) {
        unsigned char t[4];
        be32(t, w->adler);
        if (!put(t, 4, w)) r = w->err ? w->err : -EIO;
    }
    if (!r) r = flush_idat(w);
    if (!r) r = chunk(w, "IEND", 0, 0);
    pngw_free(w);
    return r;
}
void pngw_free(struct pngw *w)
{
    free(w->buf);
    free(w->row);
    free(w->d);
    w->buf = 0;
    w->row = 0;
    w->d = 0;
}
