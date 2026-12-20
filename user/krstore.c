/* SPDX-License-Identifier: GPL-2.0-only */
/* The keyring's store file (DESIGN D75, docs/d75-keyring.md 3; user/krstore.h). */
#include "krstore.h"
#include "../crypto/monocypher/monocypher.h"

#ifndef ZENIX_HOST
#include "libz.h"
#else
#include <string.h>
#endif

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

uint32_t kr_kib(const uint8_t *hdr) { return rd32(hdr + 8); }
int kr_version(const uint8_t *hdr) { return hdr[4]; }

int kr_hdr_ok(const uint8_t *hdr, size_t len)
{
    if (len < KR_HDR || memcmp(hdr, KR_MAGIC, 4) || hdr[4] < 1 || hdr[4] > KR_VERSION || hdr[5] != 1 || hdr[6] || hdr[7])
        return 0;
    uint32_t kib = rd32(hdr + 8), passes = rd32(hdr + 12);
    return kib >= KR_KIB_MIN && kib <= KR_KIB_MAX && passes >= 1 && passes <= KR_PASSES_MAX;
}

int kr_kdf(uint8_t kek[32], const uint8_t *hdr, const char *pw, size_t pwlen, void *work, size_t worksize)
{
    if (!kr_hdr_ok(hdr, KR_HDR) || worksize < (size_t)kr_kib(hdr) * 1024u)
        return -22;
    crypto_argon2_config c = { CRYPTO_ARGON2_I, kr_kib(hdr), rd32(hdr + 12), 1 };
    crypto_argon2_inputs in = { (const uint8_t *)pw, hdr + 16, (uint32_t)pwlen, 16 };
    crypto_argon2(kek, 32, work, c, in, crypto_argon2_no_extras);
    return 0;
}

void kr_hdr_rewrap(uint8_t hdr[KR_HDR], const uint8_t kek[32], const uint8_t key[32], const uint8_t salt[16],
                   const uint8_t nonce[24])
{
    memcpy(hdr + 16, salt, 16);
    memcpy(hdr + 32, nonce, 24);
    crypto_aead_lock(hdr + 56, hdr + 88, kek, hdr + 32, hdr, 32, key, 32);
}

void kr_hdr_new(uint8_t hdr[KR_HDR], const uint8_t kek[32], const uint8_t key[32], const uint8_t salt[16],
                const uint8_t nonce[24], uint32_t kib, uint32_t passes)
{
    memcpy(hdr, KR_MAGIC, 4);
    hdr[4] = KR_VERSION; hdr[5] = 1; hdr[6] = hdr[7] = 0;
    wr32(hdr + 8, kib);
    wr32(hdr + 12, passes);
    kr_hdr_rewrap(hdr, kek, key, salt, nonce);
}

void kr_hdr_upgrade(uint8_t out[KR_HDR], const uint8_t *hdr, const uint8_t kek[32], const uint8_t key[32],
                    const uint8_t nonce[24])
{
    uint8_t salt[16];
    memcpy(salt, hdr + 16, 16);
    kr_hdr_new(out, kek, key, salt, nonce, rd32(hdr + 8), rd32(hdr + 12));
}

int kr_fits(const uint8_t *hdr, const uint8_t *body, size_t n)
{
    int v1 = hdr[4] == 1;
    return n <= (v1 ? KR_BODYMAX1 : KR_BODYMAX) && kr_check_max(body, n, v1 ? KR_MAXENT1 : KR_MAXENT) >= 0;
}

int kr_unwrap(uint8_t key[32], const uint8_t *hdr, const uint8_t kek[32])
{
    if (crypto_aead_unlock(key, hdr + 88, kek, hdr + 32, hdr, 32, hdr + 56, 32)) {
        crypto_wipe(key, 32);
        return -1;
    }
    return 0;
}

int kr_open(uint8_t *body, const uint8_t key[32], const uint8_t *file, size_t len)
{
    if (len < KR_MINFILE || len > KR_FILEMAX || !kr_hdr_ok(file, len))
        return -1;
    uint32_t n = rd32(file + 128);
    if (n > (file[4] == 1 ? KR_BODYMAX1 : KR_BODYMAX) || (size_t)n + KR_MINFILE != len)
        return -1;
    if (crypto_aead_unlock(body, file + KR_BODYOFF + n, key, file + KR_HDR, file, KR_BODYOFF, file + KR_BODYOFF, n)) {
        crypto_wipe(body, n);
        return -1;
    }
    if (kr_check_max(body, n, file[4] == 1 ? KR_MAXENT1 : KR_MAXENT) < 0) {
        crypto_wipe(body, n);
        return -1;
    }
    return (int)n;
}

size_t kr_seal(uint8_t *out, const uint8_t *hdr, const uint8_t key[32], const uint8_t nonce[24], const uint8_t *body,
               size_t n)
{
    if (out != hdr)
        memcpy(out, hdr, KR_HDR);
    memcpy(out + KR_HDR, nonce, 24);
    wr32(out + 128, (uint32_t)n);
    crypto_aead_lock(out + KR_BODYOFF, out + KR_BODYOFF + n, key, out + KR_HDR, out, KR_BODYOFF, body, n);
    return KR_BODYOFF + n + KR_TAG;
}

/* a string at p of at most max bytes before its NUL, inside n; control characters refused unless pw -> its length+1 */
static int str_at(const uint8_t *p, size_t n, size_t max, size_t min, int pw)
{
    size_t i = 0;
    for (; i < n && p[i]; i++)
        if (i >= max || (!pw && (p[i] < 32 || p[i] == 127)))
            return -1;
    if (i >= n || i < min)
        return -1;
    return (int)i + 1;
}

int kr_entry_len(const uint8_t *body, int off)
{
    int l = 0;
    for (int k = 0; k < 4; k++)
        l += (int)strlen((const char *)body + off + l) + 1;
    return l;
}

int kr_check(const uint8_t *b, size_t n) { return kr_check_max(b, n, KR_MAXENT); }

int kr_check_max(const uint8_t *b, size_t n, int maxent)
{
    size_t o = 0;
    int c = 0;
    static const size_t mx[4] = { KR_SVCMAX, KR_USERMAX, KR_HOSTMAX, KR_PWMAX }, mn[4] = { 1, 0, 0, 1 };
    while (o < n) {
        if (++c > maxent)
            return -1;
        for (int k = 0; k < 4; k++) {
            int l = str_at(b + o, n - o, mx[k], mn[k], k == 3);
            if (l < 0)
                return -1;
            o += (size_t)l;
        }
    }
    return c;
}

int kr_find(const uint8_t *b, size_t n, const char *svc, const char *user, const char *host)
{
    size_t o = 0;
    while (o < n) {
        const char *s = (const char *)b + o, *u = s + strlen(s) + 1, *h = u + strlen(u) + 1;
        if (!strcmp(s, svc) && !strcmp(u, user) && !strcmp(h, host))
            return (int)o;
        o += (size_t)kr_entry_len(b, (int)o);
    }
    return -1;
}

void kr_entry(const uint8_t *b, int off, const char **svc, const char **user, const char **host, const char **pw)
{
    const char *s = (const char *)b + off;
    *svc = s; s += strlen(s) + 1;
    *user = s; s += strlen(s) + 1;
    *host = s; s += strlen(s) + 1;
    *pw = s;
}

static int len_ok(const char *s, size_t min, size_t max, int ctl)
{
    size_t i = 0;
    for (; s[i]; i++)
        if (i >= max || (ctl && ((uint8_t)s[i] < 32 || s[i] == 127)))
            return 0;
    return i >= min;
}
int kr_names_ok(const char *svc, const char *user, const char *host)
{
    return len_ok(svc, 1, KR_SVCMAX, 1) && len_ok(user, 0, KR_USERMAX, 1) && len_ok(host, 0, KR_HOSTMAX, 1);
}
int kr_pw_ok(const char *pw) { return len_ok(pw, 1, KR_PWMAX, 0); }

int kr_del(uint8_t *b, size_t n, const char *svc, const char *user, const char *host)
{
    int o = kr_find(b, n, svc, user, host);
    if (o < 0)
        return -2;
    int l = kr_entry_len(b, o);
    crypto_wipe(b + o, (size_t)l);
    memmove(b + o, b + o + l, n - (size_t)o - (size_t)l);
    crypto_wipe(b + n - l, (size_t)l);
    return (int)n - l;
}

int kr_put(uint8_t *b, size_t n, const char *svc, const char *user, const char *host, const char *pw)
{
    if (!kr_names_ok(svc, user, host) || !kr_pw_ok(pw))
        return -22;
    int r = kr_del(b, n, svc, user, host);
    if (r >= 0)
        n = (size_t)r;
    size_t ls = strlen(svc) + 1, lu = strlen(user) + 1, lh = strlen(host) + 1, lp = strlen(pw) + 1;
    if (n + ls + lu + lh + lp > KR_BODYMAX || kr_check(b, n) >= KR_MAXENT)
        return -7;
    memcpy(b + n, svc, ls); n += ls;
    memcpy(b + n, user, lu); n += lu;
    memcpy(b + n, host, lh); n += lh;
    memcpy(b + n, pw, lp); n += lp;
    return (int)n;
}
