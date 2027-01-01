/* SPDX-License-Identifier: GPL-2.0-only */
/* SHA-256 (FIPS 180-4): one source for every user of it - the password hash (sha.c), sha256sum, zup, zenixboot (an
 * AmigaOS program) and the host test builds. Needs only memcpy and memset. user/sha256.h has the interface. */
#include "sha256.h"
#include "bytes.h"
void *memcpy(void *d, const void *s, __SIZE_TYPE__ n);
void *memset(void *d, int c, __SIZE_TYPE__ n);

static const unsigned int K[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,
    0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,
    0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,
    0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

/* One round. The sums turn one register three times (2, 11, 9 and 6, 5, 14 to the right) instead of three copies, maj
 * keeps a ^ b for the next round, and eight rounds in a row name the variables round instead of moving them: on a
 * 68020 at 14 MHz 512 KB take 9.1 s, the plain form took 11.8 */
#define ROUND(a, b, c, d, e, f, g, h, k, x) do { \
    unsigned int t = ROR(e, 14) ^ e; \
    t = ROR(t, 5) ^ e; \
    h += ROR(t, 6) + (g ^ (e & (f ^ g))) + (k) + (x); \
    d += h; \
    t = ROR(a, 9) ^ a; \
    t = ROR(t, 11) ^ a; \
    h += ROR(t, 2); \
    t = a ^ b; \
    bc &= t; \
    h += bc ^ b; \
    bc = t; \
} while (0)

static void block(unsigned int s[8], const unsigned char *p)
{
    unsigned int w[64], a, b, c, d, e, f, g, h, bc;
    for (int i = 0; i < 16; i++) w[i] = be32(p + 4 * i);
    for (unsigned int *q = w + 16; q < w + 64; q++) {
        unsigned int x = q[-15], y = q[-2];
        unsigned int s0 = ROR(ROR(x, 11) ^ x, 7) ^ (x >> 3), s1 = ROR(ROR(y, 2) ^ y, 17) ^ (y >> 10);
        *q = q[-16] + s0 + q[-7] + s1;
    }
    a = s[0]; b = s[1]; c = s[2]; d = s[3]; e = s[4]; f = s[5]; g = s[6]; h = s[7];
    bc = b ^ c;
    const unsigned int *k = K, *q = w;
    do {
        ROUND(a, b, c, d, e, f, g, h, k[0], q[0]);
        ROUND(h, a, b, c, d, e, f, g, k[1], q[1]);
        ROUND(g, h, a, b, c, d, e, f, k[2], q[2]);
        ROUND(f, g, h, a, b, c, d, e, k[3], q[3]);
        ROUND(e, f, g, h, a, b, c, d, k[4], q[4]);
        ROUND(d, e, f, g, h, a, b, c, k[5], q[5]);
        ROUND(c, d, e, f, g, h, a, b, k[6], q[6]);
        ROUND(b, c, d, e, f, g, h, a, k[7], q[7]);
        k += 8;
        q += 8;
    } while (q < w + 64);
    s[0] += a; s[1] += b; s[2] += c; s[3] += d; s[4] += e; s[5] += f; s[6] += g; s[7] += h;
}

/* streaming: init, any number of updates, final (zup hashes files and parts piece by piece) */
void sha256_init(struct sha256 *c)
{
    static const unsigned int h0[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
    memcpy(c->h, h0, sizeof h0);
    c->len = 0;
    c->n = 0;
}

void sha256_update(struct sha256 *c, const void *data, unsigned int len)
{
    const unsigned char *p = data;
    c->len += len;
    if (c->n) {
        while (len && c->n < 64) { c->buf[c->n++] = *p++; len--; }
        if (c->n < 64) return;
        block(c->h, c->buf);
        c->n = 0;
    }
    while (len >= 64) { block(c->h, p); p += 64; len -= 64; }
    memcpy(c->buf, p, len);
    c->n = len;
}

void sha256_final(struct sha256 *c, unsigned char out[32])
{
    unsigned int len = c->len, n = c->n;
    unsigned char tail[128]; memset(tail, 0, sizeof tail);
    memcpy(tail, c->buf, n); tail[n] = 0x80;
    unsigned int tl = n < 56 ? 64 : 128;
    unsigned int bits_hi = len >> 29, bits_lo = len << 3;
    tail[tl-8] = (unsigned char)(bits_hi >> 24); tail[tl-7] = (unsigned char)(bits_hi >> 16); tail[tl-6] = (unsigned char)(bits_hi >> 8); tail[tl-5] = (unsigned char)bits_hi;
    tail[tl-4] = (unsigned char)(bits_lo >> 24); tail[tl-3] = (unsigned char)(bits_lo >> 16); tail[tl-2] = (unsigned char)(bits_lo >> 8); tail[tl-1] = (unsigned char)bits_lo;
    block(c->h, tail); if (tl == 128) block(c->h, tail + 64);
    for (int i = 0; i < 8; i++) { out[4*i] = (unsigned char)(c->h[i] >> 24); out[4*i+1] = (unsigned char)(c->h[i] >> 16); out[4*i+2] = (unsigned char)(c->h[i] >> 8); out[4*i+3] = (unsigned char)c->h[i]; }
}

void sha256(const void *data, unsigned int len, unsigned char out[32])
{
    struct sha256 c;
    sha256_init(&c);
    sha256_update(&c, data, len);
    sha256_final(&c, out);
}

