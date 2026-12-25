/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-remote's seal of the link (DESIGN D124, docs/d124-remote-full.md section 8): ChaCha20-Poly1305 as RFC 8439
 * defines it (Monocypher's ChaCha20 and Poly1305), one key a direction: HMAC-SHA256(token, "zenith-render seal C" ||
 * nonce) for what this side sends, "... S" for what the server sends, the nonce S_HELLO's 16 fresh random bytes. The
 * 12-byte nonce of a message is 4 zero bytes and the count of sealed messages already sent that way (64 bits, from 0):
 * new keys with every connection and a count that only grows, so no nonce is ever used twice with a key. A sealed
 * message: its type with the top bit set, the cipher text, the 16-byte tag; the associated data its 5-byte header. */
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "monocypher.h"
#include "sha256.h"
#include "zrint.h"

static struct dir { unsigned char key[32]; uint64_t count; } C, S;   /* what we send, what the server sends */
static int on;
static unsigned char *buf;              /* a sealed message (made at the first) */
static int room;

static void hmac(const char *token, const char *label, const unsigned char *nonce, unsigned char out[32])
{
    unsigned char k[64], h[32];
    struct sha256 c;
    unsigned tl = (unsigned)strlen(token);
    memset(k, 0, sizeof k);
    if (tl > 64) sha256(token, tl, k);
    else memcpy(k, token, tl);
    for (int i = 0; i < 64; i++) k[i] ^= 0x36;
    sha256_init(&c);
    sha256_update(&c, k, 64);
    sha256_update(&c, label, (unsigned)strlen(label));
    sha256_update(&c, nonce, 32);
    sha256_final(&c, h);
    for (int i = 0; i < 64; i++) k[i] ^= 0x36 ^ 0x5C;
    sha256_init(&c);
    sha256_update(&c, k, 64);
    sha256_update(&c, h, 32);
    sha256_final(&c, out);
    memset(k, 0, sizeof k);
    memset(h, 0, sizeof h);
}

/* Both sides' nonces (protocol 2; audit 2026-12-24 userland-05): with S_HELLO's alone, a recorded S_HELLO sent again
 * made this side seal with the recorded session's keys and counts: one key stream for two texts */
void zrs_keys(const char *token, const unsigned char nonce[16], const unsigned char cnonce[16])
{
    unsigned char both[32];
    memcpy(both, nonce, 16);
    memcpy(both + 16, cnonce, 16);
    hmac(token, "zenith-render seal C", both, C.key);
    hmac(token, "zenith-render seal S", both, S.key);
    C.count = S.count = 0;
    on = 1;
}

void zrs_off(void)
{
    memset(&C, 0, sizeof C);
    memset(&S, 0, sizeof S);
    on = 0;
}

int zrs_on(void) { return on; }

static void nonce_of(const struct dir *d, unsigned char n[12])
{
    memset(n, 0, 4);
    for (int i = 0; i < 8; i++)
        n[4 + i] = (unsigned char)(d->count >> (56 - 8 * i));
}

static void le64(unsigned char *p, uint64_t v)
{
    for (int i = 0; i < 8; i++) p[i] = (unsigned char)(v >> (8 * i));
}

/* RFC 8439 2.8's tag over the header (5 bytes) and the cipher text */
static void tag(const unsigned char key[32], const unsigned char n[12], const unsigned char *h5,
                const unsigned char *ct, int len, unsigned char out[16])
{
    static const unsigned char zero[16];
    unsigned char pk[32], l[16];
    crypto_poly1305_ctx p;
    crypto_chacha20_ietf(pk, 0, 32, key, n, 0);
    crypto_poly1305_init(&p, pk);
    crypto_poly1305_update(&p, h5, 5);
    crypto_poly1305_update(&p, zero, 11);
    crypto_poly1305_update(&p, ct, (size_t)len);
    if (len % 16) crypto_poly1305_update(&p, zero, (size_t)(16 - len % 16));
    le64(l, 5);
    le64(l + 8, (uint64_t)len);
    crypto_poly1305_update(&p, l, 16);
    crypto_poly1305_final(&p, out);
    memset(pk, 0, sizeof pk);
}

int zrs_seal(int type, const unsigned char *p, int n, const unsigned char **out)
{
    int need = 5 + n + 16;
    if (need > room) {
        free(buf);
        room = need < 4096 ? 4096 : need;
        buf = malloc((size_t)room);
        if (!buf) { room = 0; return -ENOMEM; }
    }
    unsigned char nc[12];
    nonce_of(&C, nc);
    C.count++;
    put32(buf, (unsigned long)(1 + n + 16));
    buf[4] = (unsigned char)(type | SEALED);
    crypto_chacha20_ietf(buf + 5, p, (size_t)n, C.key, nc, 1);
    tag(C.key, nc, buf, buf + 5, n, buf + 5 + n);
    *out = buf;
    return need;
}

int zrs_open(int type, unsigned char *p, int n)
{
    if (n < 16) return -1;
    unsigned char h[5], nc[12], t[16];
    int len = n - 16;
    put32(h, (unsigned long)(1 + n));
    h[4] = (unsigned char)type;
    nonce_of(&S, nc);
    tag(S.key, nc, h, p, len, t);
    if (crypto_verify16(t, p + len) != 0) return -1;
    crypto_chacha20_ietf(p, p, (size_t)len, S.key, nc, 1);
    S.count++;
    return len;
}

unsigned zrs_speed(void)
{
    static unsigned kbs;
    if (kbs) return kbs;
    unsigned char *b = malloc(1024 + 16);
    if (!b) return 1;
    unsigned char key[32], n[12];
    memset(key, 0x5A, sizeof key);
    memset(n, 0, sizeof n);
    memset(b, 0, 1024);
    unsigned long long t0 = zr_now_us(), dt;
    unsigned long bytes = 0;
    do {                                /* (at least 50 ms or 256 KB: a 68020 measures one or two KB) */
        crypto_chacha20_ietf(b, b, 1024, key, n, 1);
        tag(key, n, b, b, 1024, b + 1024);
        bytes += 1024;
        dt = zr_now_us() - t0;
    } while (dt < 50000 && bytes < 262144);
    free(b);
    kbs = (unsigned)(bytes * 1000000ull / 1024 / (dt ? dt : 1));
    return kbs ? kbs : 1;
}
