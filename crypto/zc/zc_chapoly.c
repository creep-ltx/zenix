/* SPDX-License-Identifier: GPL-2.0-only */
/* ChaCha20 and Poly1305 (RFC 8439) round the two inner loops: zc_chapoly68k.S on the m68k, the C below anywhere else
 * (the tests on the PC). Written from the RFC; the partial reduction and the final step are those Monocypher proves. */
#include <string.h>
#include "zc.h"
#include "zc_chapoly.h"

void zc_chacha20_blocks(uint32_t st[16], unsigned char *out, const unsigned char *in, unsigned n);
void zc_poly1305_blocks(uint32_t h[5], const uint32_t k[9], const unsigned char *in, unsigned n, unsigned end);

static uint32_t le32(const unsigned char *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void put_le32(unsigned char *p, uint32_t v) { for (int i = 0; i < 4; i++, v >>= 8) p[i] = (unsigned char)v; }

#ifndef __mc68020__
#define ROL(x, n) ((x) << (n) | (x) >> (32 - (n)))
#define QR(a, b, c, d) (a += b, d ^= a, d = ROL(d, 16), c += d, b ^= c, b = ROL(b, 12), \
                        a += b, d ^= a, d = ROL(d, 8), c += d, b ^= c, b = ROL(b, 7))
void zc_chacha20_blocks(uint32_t st[16], unsigned char *out, const unsigned char *in, unsigned n)
{
    for (; n; n--, in += 64, out += 64, st[12]++) {
        uint32_t x[16];
        memcpy(x, st, sizeof x);
        for (int i = 0; i < 10; i++) {
            for (int j = 0; j < 4; j++) QR(x[j], x[4 + j], x[8 + j], x[12 + j]);
            for (int j = 0; j < 4; j++) QR(x[j], x[4 + (j + 1) % 4], x[8 + (j + 2) % 4], x[12 + (j + 3) % 4]);
        }
        for (int i = 0; i < 16; i++) put_le32(out + 4 * i, le32(in + 4 * i) ^ (x[i] + st[i]));
    }
}
void zc_poly1305_blocks(uint32_t h[5], const uint32_t k[9], const unsigned char *in, unsigned n, unsigned end)
{
    for (; n; n--, in += 16) {
        uint32_t s[5];
        uint64_t c = 0;
        for (int i = 0; i < 4; i++, c >>= 32) s[i] = (uint32_t)(c += (uint64_t)h[i] + le32(in + 4 * i));
        s[4] = h[4] + end + (uint32_t)c;
        c = 0;
        for (int j = 0; j < 4; j++, c >>= 32) {
            c += (uint64_t)s[4] * k[j];
            for (int i = 0; i < 4; i++) c += (uint64_t)s[i] * k[4 + j - i];
            h[j] = (uint32_t)c;
        }
        uint32_t u = (uint32_t)c + s[4] * k[8];
        c = (uint64_t)(u >> 2) * 5;
        for (int i = 0; i < 4; i++, c >>= 32) h[i] = (uint32_t)(c += h[i]);
        h[4] = (u & 3) + (uint32_t)c;
    }
}
#endif

static uint32_t chacha(unsigned char *out, const unsigned char *in, size_t n, const unsigned char key[32], uint32_t ctr,
                       const unsigned char *nonce, int words)
{
    static const uint32_t sigma[4] = { 0x61707865, 0x3320646e, 0x79622d32, 0x6b206574 };
    uint32_t st[16];
    unsigned char b[64];
    if (!in) {
        memset(out, 0, n);
        in = out;
    }
    memcpy(st, sigma, sizeof sigma);
    for (int i = 0; i < 8; i++) st[4 + i] = le32(key + 4 * i);
    st[12] = ctr;
    st[13] = 0;
    for (int i = 0; i < words; i++) st[16 - words + i] = le32(nonce + 4 * i);
    if (n >= 64) zc_chacha20_blocks(st, out, in, (unsigned)(n / 64));
    in += n & ~(size_t)63;
    out += n & ~(size_t)63;
    n &= 63;
    if (n) {
        memset(b, 0, sizeof b);
        memcpy(b, in, n);
        zc_chacha20_blocks(st, b, b, 1);
        memcpy(out, b, n);
        zc_wipe(b, sizeof b);
    }
    ctr = st[12];
    zc_wipe(st, sizeof st);
    return ctr;
}
uint32_t zc_chacha20_ietf(unsigned char *out, const unsigned char *in, size_t n, const unsigned char key[32],
                          const unsigned char nonce[12], uint32_t ctr)
{
    return chacha(out, in, n, key, ctr, nonce, 3);
}
void zc_chacha20_djb(unsigned char *out, const unsigned char *in, size_t n, const unsigned char key[32],
                     const unsigned char nonce[8], uint32_t ctr)
{
    (void)chacha(out, in, n, key, ctr, nonce, 2);
}

void zc_poly1305_init(struct zc_poly1305 *p, const unsigned char key[32])
{
    memset(p, 0, sizeof *p);
    for (int i = 0; i < 4; i++) {
        uint32_t r = le32(key + 4 * i) & (i ? 0x0FFFFFFCu : 0x0FFFFFFFu);
        p->k[4 + i] = r;
        p->k[i] = (r >> 2) * 5;
        p->pad[i] = le32(key + 16 + 4 * i);
    }
    p->k[8] = p->k[4] & 3;
}
void zc_poly1305_update(struct zc_poly1305 *p, const void *data, size_t n)
{
    const unsigned char *d = data;
    while (n) {
        if (!p->n && n >= 16) {
            zc_poly1305_blocks(p->h, p->k, d, (unsigned)(n / 16), 1);
            d += n & ~(size_t)15;
            n &= 15;
            continue;
        }
        size_t k = 16 - p->n < n ? 16 - p->n : n;
        memcpy(p->b + p->n, d, k);
        d += k;
        n -= k;
        p->n += (unsigned)k;
        if (p->n == 16) {
            zc_poly1305_blocks(p->h, p->k, p->b, 1, 1);
            p->n = 0;
        }
    }
}
void zc_poly1305_pad16(struct zc_poly1305 *p)
{
    static const unsigned char zero[16];
    zc_poly1305_update(p, zero, (16 - p->n) & 15);
}
void zc_poly1305_final(struct zc_poly1305 *p, unsigned char mac[16])
{
    if (p->n) {
        memset(p->b + p->n, 0, 16 - p->n);
        p->b[p->n] = 1;
        zc_poly1305_blocks(p->h, p->k, p->b, 1, 0);
    }
    uint64_t c = 5;                     /* h + 5 reaches 2^130: h is not below the modulus yet */
    for (int i = 0; i < 4; i++) c = (c + p->h[i]) >> 32;
    c = ((c + p->h[4]) >> 2) * 5;
    for (int i = 0; i < 4; i++, c >>= 32) put_le32(mac + 4 * i, (uint32_t)(c += (uint64_t)p->h[i] + p->pad[i]));
    zc_wipe(p, sizeof *p);
}

void zc_chapoly_tag(const unsigned char pk[32], const void *aad, size_t an, const void *c, size_t cn, unsigned char tag[16])
{
    struct zc_poly1305 p;
    unsigned char len[16];
    memset(len, 0, sizeof len);
    put_le32(len, (uint32_t)an);
    put_le32(len + 8, (uint32_t)cn);
    zc_poly1305_init(&p, pk);
    zc_poly1305_update(&p, aad, an);
    zc_poly1305_pad16(&p);
    zc_poly1305_update(&p, c, cn);
    zc_poly1305_pad16(&p);
    zc_poly1305_update(&p, len, 16);
    zc_poly1305_final(&p, tag);
}

uint32_t zc_br_chacha20_run(const void *key, const void *iv, uint32_t cc, void *data, size_t len)
{
    return zc_chacha20_ietf(data, data, len, key, iv, cc);
}
void zc_br_poly1305_run(const void *key, const void *iv, void *data, size_t len, const void *aad, size_t aad_len,
                        void *tag, uint32_t (*ichacha)(const void *, const void *, uint32_t, void *, size_t), int encrypt)
{
    unsigned char pk[32];
    memset(pk, 0, sizeof pk);
    (void)ichacha(key, iv, 0, pk, sizeof pk);
    if (encrypt) (void)ichacha(key, iv, 1, data, len);
    zc_chapoly_tag(pk, aad, aad_len, data, len, tag);
    if (!encrypt) (void)ichacha(key, iv, 1, data, len);
    zc_wipe(pk, sizeof pk);
}
