/* SPDX-License-Identifier: GPL-2.0-only */
/* A small TLS 1.3 server for wasabid (crypto/zc/zc_tls13s.h has the rules; RFC 8446 for the protocol). Every length
 * from the network is checked before it is used; a fault queues an alert and the state is dead. */
#include <string.h>
#include "zc_tls13s.h"
#include "zc_verify.h"
#include "../monocypher/monocypher.h"
#include "../monocypher/monocypher-ed25519.h"

#define CT_CCS   20
#define CT_ALERT 21
#define CT_HS    22
#define CT_APP   23
#define HS_CH    1
#define HS_SH    2
#define HS_EE    8
#define HS_CERT  11
#define HS_CREQ  13
#define HS_CV    15
#define HS_FIN   20

/* ---- SHA-256, HMAC, HKDF ---- */
static void sha(const void *a, uint32_t n, uint8_t out[32])
{
    br_sha256_context c;
    br_sha256_init(&c);
    br_sha256_update(&c, a, n);
    br_sha256_out(&c, out);
}
static void hmac(const uint8_t *key, uint32_t kn, const uint8_t *m, uint32_t mn, uint8_t out[32])
{
    uint8_t k[64], ip[64], op[64], h[32];
    br_sha256_context c;
    memset(k, 0, 64);
    if (kn > 64) sha(key, kn, k); else memcpy(k, key, kn);
    for (int i = 0; i < 64; i++) { ip[i] = (uint8_t)(k[i] ^ 0x36); op[i] = (uint8_t)(k[i] ^ 0x5C); }
    br_sha256_init(&c); br_sha256_update(&c, ip, 64); br_sha256_update(&c, m, mn); br_sha256_out(&c, h);
    br_sha256_init(&c); br_sha256_update(&c, op, 64); br_sha256_update(&c, h, 32); br_sha256_out(&c, out);
    crypto_wipe(k, sizeof k);
    crypto_wipe(ip, sizeof ip);
    crypto_wipe(op, sizeof op);
}
static void extract(const uint8_t salt[32], const uint8_t ikm[32], uint8_t out[32]) { hmac(salt, 32, ikm, 32, out); }
/* HKDF-Expand-Label(secret, "tls13 " label, ctx, n), n <= 32 */
static void expand(const uint8_t sec[32], const char *label, const uint8_t *ctx, uint32_t cn, uint8_t *out, uint32_t n)
{
    uint8_t info[2 + 1 + 6 + 32 + 1 + 32 + 1], t[32];
    uint32_t l = (uint32_t)strlen(label), k = 0;
    info[k++] = 0; info[k++] = (uint8_t)n;
    info[k++] = (uint8_t)(6 + l);
    memcpy(info + k, "tls13 ", 6); k += 6;
    memcpy(info + k, label, l); k += l;
    info[k++] = (uint8_t)cn;
    if (cn)
        memcpy(info + k, ctx, cn);
    k += cn;
    info[k++] = 1;
    hmac(sec, 32, info, k, t);
    memcpy(out, t, n);
    crypto_wipe(t, sizeof t);
}
static void th_now(struct zt13 *t, uint8_t h[32]) { br_sha256_out(&t->th, h); }
static void derive(const uint8_t sec[32], const char *label, const uint8_t h[32], uint8_t out[32])
{
    expand(sec, label, h, 32, out, 32);
}
static void keys(struct zt13_dir *d, const uint8_t sec[32])
{
    expand(sec, "key", 0, 0, d->key, 32);
    expand(sec, "iv", 0, 0, d->iv, 12);
    d->seq = 0;
}
static void finished(const uint8_t base[32], const uint8_t h[32], uint8_t out[32])
{
    uint8_t fk[32];
    expand(base, "finished", 0, 0, fk, 32);
    hmac(fk, 32, h, 32, out);
    crypto_wipe(fk, sizeof fk);
}

/* ---- ChaCha20-Poly1305 (RFC 8439) on a record ---- */
static void nonce(const struct zt13_dir *d, uint8_t n[12])
{
    memcpy(n, d->iv, 12);
    for (int i = 0; i < 8; i++)
        n[11 - i] ^= (uint8_t)(d->seq >> (8 * i));
}
static void tag(const uint8_t pk[32], const uint8_t *ad, uint32_t an, const uint8_t *c, uint32_t cn, uint8_t out[16])
{
    static const uint8_t zero[16];
    uint8_t len[16];
    crypto_poly1305_ctx p;
    crypto_poly1305_init(&p, pk);
    crypto_poly1305_update(&p, ad, an);
    crypto_poly1305_update(&p, zero, (16 - an % 16) % 16);
    crypto_poly1305_update(&p, c, cn);
    crypto_poly1305_update(&p, zero, (16 - cn % 16) % 16);
    for (int i = 0; i < 8; i++) {
        len[i] = (uint8_t)((uint64_t)an >> (8 * i));
        len[8 + i] = (uint8_t)((uint64_t)cn >> (8 * i));
    }
    crypto_poly1305_update(&p, len, 16);
    crypto_poly1305_final(&p, out);
}
/* ciphertext c (cn bytes, then its 16-byte tag) under d, the header hdr as additional data: decrypted in place -> 0,
 * -1 a bad tag */
static int open_rec(struct zt13_dir *d, const uint8_t hdr[5], uint8_t *c, uint32_t cn)
{
    uint8_t n[12], pk[64], t[16];
    nonce(d, n);
    memset(pk, 0, 64);
    crypto_chacha20_ietf(pk, pk, 64, d->key, n, 0);
    tag(pk, hdr, 5, c, cn, t);
    if (crypto_verify16(t, c + cn))
        return -1;
    crypto_chacha20_ietf(c, c, cn, d->key, n, 1);
    d->seq++;
    return 0;
}
/* a record of type ct (encrypted when the write keys are on) into out[] -> 0, -1 no room */
static int rec(struct zt13 *t, int ct, const uint8_t *p, uint32_t n)
{
    uint32_t need = 5 + n + (t->wrenc ? 1 + 16 : 0);
    if (t->outn - t->outoff == 0)
        t->outn = t->outoff = 0;
    if (t->outn + need > ZT13_OUTCAP) {
        memmove(t->out, t->out + t->outoff, t->outn - t->outoff);
        t->outn -= t->outoff;
        t->outoff = 0;
        if (t->outn + need > ZT13_OUTCAP)
            return -1;
    }
    uint8_t *o = t->out + t->outn;
    uint32_t len = need - 5;
    o[0] = (uint8_t)(t->wrenc ? CT_APP : ct);
    o[1] = 3; o[2] = 3;
    o[3] = (uint8_t)(len >> 8); o[4] = (uint8_t)len;
    memcpy(o + 5, p, n);
    if (t->wrenc) {
        uint8_t nn[12], pk[64];
        o[5 + n] = (uint8_t)ct;
        nonce(&t->wr, nn);
        memset(pk, 0, 64);
        crypto_chacha20_ietf(pk, pk, 64, t->wr.key, nn, 0);
        crypto_chacha20_ietf(o + 5, o + 5, n + 1, t->wr.key, nn, 1);
        tag(pk, o, 5, o + 5, n + 1, o + 5 + n + 1);
        t->wr.seq++;
    }
    t->outn += need;
    return 0;
}
static int fail(struct zt13 *t, int e, int alert)
{
    uint8_t a[2] = { 2, (uint8_t)alert };
    if (t->st != ZT13S_DEAD) {
        rec(t, CT_ALERT, a, 2);
        t->st = ZT13S_DEAD;
        t->err = e;
    }
    return e;
}

/* ---- DER and PEM ---- */
/* the TLV at *p (before e): its tag, its content and its end -> 0, -1 */
static int tlv(const uint8_t **p, const uint8_t *e, int *tagv, const uint8_t **c, uint32_t *n)
{
    const uint8_t *q = *p;
    if (e - q < 2)
        return -1;
    *tagv = *q++;
    uint32_t l = *q++;
    if (l & 0x80) {
        int k = l & 0x7F;
        if (k < 1 || k > 3 || e - q < k)
            return -1;
        for (l = 0; k--; )
            l = l << 8 | *q++;
    }
    if ((uint32_t)(e - q) < l)
        return -1;
    *c = q;
    *n = l;
    *p = q + l;
    return 0;
}
int zt13_cert_pk(const uint8_t *der, uint32_t n, uint8_t pk[32], const uint8_t **tbs, uint32_t *tbsn,
                 const uint8_t **sig)
{
    static const uint8_t ed[5] = { 0x06, 0x03, 0x2B, 0x65, 0x70 };
    const uint8_t *p = der, *e = der + n, *c, *q, *qe, *tb;
    uint32_t cn, tbn;
    int tg;
    if (tlv(&p, e, &tg, &c, &cn) || tg != 0x30)
        return -1;
    p = c; e = c + cn;
    tb = p;
    if (tlv(&p, e, &tg, &c, &cn) || tg != 0x30)
        return -1;
    tbn = (uint32_t)(p - tb);
    *tbs = tb;
    *tbsn = tbn;
    q = c; qe = c + cn;
    int found = 0;
    while (q < qe && !found) {                  /* the SubjectPublicKeyInfo: SEQUENCE { SEQUENCE { Ed25519 }, BIT STRING } */
        const uint8_t *s, *a, *ap, *b;
        uint32_t sn, an, bn;
        if (tlv(&q, qe, &tg, &s, &sn))
            return -1;
        if (tg != 0x30)
            continue;
        ap = s;
        if (tlv(&ap, s + sn, &tg, &a, &an) || tg != 0x30 || an != 5 || memcmp(a, ed, 5))
            continue;
        if (tlv(&ap, s + sn, &tg, &b, &bn) || tg != 0x03 || bn != 33 || b[0])
            return -1;
        memcpy(pk, b + 1, 32);
        found = 1;
    }
    if (!found)
        return -1;
    const uint8_t *al;                          /* the signature: Ed25519, 64 bytes */
    uint32_t aln;
    if (tlv(&p, e, &tg, &al, &aln) || tg != 0x30 || aln != 5 || memcmp(al, ed, 5))
        return -1;
    if (tlv(&p, e, &tg, &c, &cn) || tg != 0x03 || cn != 65 || c[0])
        return -1;
    *sig = c + 1;
    return 0;
}
static int b64(int ch)
{
    return ch >= 'A' && ch <= 'Z' ? ch - 'A' : ch >= 'a' && ch <= 'z' ? ch - 'a' + 26 : ch >= '0' && ch <= '9' ?
           ch - '0' + 52 : ch == '+' ? 62 : ch == '/' ? 63 : -1;
}
long zt13_pem(char *text, uint32_t n, const char *label)
{
    char beg[48];
    uint32_t l = (uint32_t)strlen(label);
    if (l > 30)
        return -1;
    memcpy(beg, "-----BEGIN ", 11);
    memcpy(beg + 11, label, l);
    memcpy(beg + 11 + l, "-----", 6);
    uint32_t bl = 16 + l, i = 0;
    for (; i + bl <= n && memcmp(text + i, beg, bl); i++)
        ;
    if (i + bl > n)
        return -1;
    i += bl;
    uint32_t o = 0, acc = 0;
    int bits = 0;
    for (; i < n && text[i] != '-'; i++) {
        int v = b64((unsigned char)text[i]);
        if (v < 0)
            continue;                           /* line ends, '=' */
        acc = acc << 6 | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            text[o++] = (char)(acc >> bits);    /* (o never passes i: 3 bytes out of 4 characters) */
        }
    }
    return i < n ? (long)o : -1;
}
int zt13_pkcs8_seed(const uint8_t *der, uint32_t n, uint8_t seed[32])
{
    static const uint8_t pre[16] = { 0x30, 0x2E, 0x02, 0x01, 0x00, 0x30, 0x05, 0x06, 0x03, 0x2B, 0x65, 0x70, 0x04, 0x22,
                                     0x04, 0x20 };
    if (n < 48 || memcmp(der, pre, 16))
        return -1;
    memcpy(seed, der + 16, 32);
    return 0;
}

int zt13_init(struct zt13 *t, const uint8_t *cert, uint32_t certn, const uint8_t seed[32], const uint8_t *ca,
              uint32_t can, const uint8_t rnd[64])
{
    const uint8_t *tb, *sg;
    uint32_t tn;
    uint8_t pk[32], s[32];
    memset(t, 0, sizeof *t);
    if (zt13_cert_pk(ca, can, t->capk, &tb, &tn, &sg) || certn > ZT13_OUTCAP - 1024)
        return ZT13_ECERT;
    memcpy(s, seed, 32);
    crypto_ed25519_key_pair(t->sk, pk, s);      /* (wipes s) */
    t->cert = cert;
    t->certn = certn;
    memcpy(t->rnd, rnd, 64);
    br_sha256_init(&t->th);
    return 0;
}

/* ---- the server's flight, after a good ClientHello ---- */
static void hs_add(struct zt13 *t, const uint8_t *m, uint32_t n) { br_sha256_update(&t->th, m, n); }
static void put24(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 16); p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)v; }
static int flight(struct zt13 *t, const uint8_t cshare[32])
{
    uint8_t m[1024], pub[32], sec[32], h[32], zero[32], der[32], e[32];
    uint32_t k = 0;
    crypto_x25519_public_key(pub, t->rnd + 32);
    crypto_x25519(sec, t->rnd + 32, cshare);
    /* ServerHello */
    m[k++] = HS_SH; k += 3;
    m[k++] = 3; m[k++] = 3;
    memcpy(m + k, t->rnd, 32); k += 32;
    m[k++] = (uint8_t)t->sidn; memcpy(m + k, t->sid, (uint32_t)t->sidn); k += (uint32_t)t->sidn;
    m[k++] = 0x13; m[k++] = 0x03; m[k++] = 0;
    static const uint8_t ext[] = { 0, 46, 0, 0x2B, 0, 2, 3, 4, 0, 0x33, 0, 36, 0, 0x1D, 0, 32 };
    memcpy(m + k, ext, sizeof ext); k += sizeof ext;
    memcpy(m + k, pub, 32); k += 32;
    put24(m + 1, k - 4);
    hs_add(t, m, k);
    rec(t, CT_HS, m, k);
    static const uint8_t ccs = 1;               /* (the middlebox compatibility record: the client asked with an id) */
    if (t->sidn)
        rec(t, CT_CCS, &ccs, 1);
    /* the key schedule to the handshake secrets */
    memset(zero, 0, 32);
    extract(zero, zero, e);
    sha("", 0, h);
    derive(e, "derived", h, der);
    extract(der, sec, t->hs);
    crypto_wipe(sec, sizeof sec);
    th_now(t, h);
    derive(t->hs, "c hs traffic", h, t->chs);
    derive(t->hs, "s hs traffic", h, t->shs);
    keys(&t->wr, t->shs);
    keys(&t->rd, t->chs);
    t->wrenc = t->rdenc = 1;
    /* EncryptedExtensions, CertificateRequest (Ed25519), Certificate, CertificateVerify, Finished: one record */
    k = 0;
    static const uint8_t ee[] = { HS_EE, 0, 0, 2, 0, 0,
                                  HS_CREQ, 0, 0, 11, 0, 0, 8, 0, 0x0D, 0, 4, 0, 2, 8, 7 };
    memcpy(m, ee, sizeof ee); k = sizeof ee;
    hs_add(t, m, k);
    if (rec(t, CT_HS, m, k))
        return -1;
    uint8_t *c = t->hsb;                        /* (the reassembly buffer is free while the server writes) */
    uint32_t cn = 0;
    c[cn++] = HS_CERT; cn += 3;
    c[cn++] = 0;
    put24(c + cn, t->certn + 5); cn += 3;
    put24(c + cn, t->certn); cn += 3;
    memcpy(c + cn, t->cert, t->certn); cn += t->certn;
    c[cn++] = 0; c[cn++] = 0;
    put24(c + 1, cn - 4);
    hs_add(t, c, cn);
    if (rec(t, CT_HS, c, cn))
        return -1;
    uint8_t sm[64 + 34 + 32], cv[72 + 36];      /* the CertificateVerify and the Finished go out in one record */
    memset(sm, 0x20, 64);
    memcpy(sm + 64, "TLS 1.3, server CertificateVerify", 34);   /* (its 0 included) */
    th_now(t, sm + 98);
    cv[0] = HS_CV; put24(cv + 1, 68); cv[4] = 8; cv[5] = 7; cv[6] = 0; cv[7] = 64;
    crypto_ed25519_sign(cv + 8, t->sk, sm, sizeof sm);
    hs_add(t, cv, 72);
    th_now(t, h);
    cv[72] = HS_FIN; put24(cv + 73, 32);
    finished(t->shs, h, cv + 76);
    hs_add(t, cv + 72, 36);
    if (rec(t, CT_HS, cv, sizeof cv))
        return -1;
    /* the application secrets (the transcript to the server's Finished) */
    uint8_t sap[32];
    th_now(t, h);
    sha("", 0, der);
    derive(t->hs, "derived", der, e);
    memset(zero, 0, 32);
    extract(e, zero, t->ms);
    derive(t->ms, "s ap traffic", h, sap);
    derive(t->ms, "c ap traffic", h, t->cap);
    keys(&t->wr, sap);
    crypto_wipe(sap, sizeof sap);
    crypto_wipe(t->rnd, sizeof t->rnd);
    return 0;
}

/* ---- the client's messages ---- */
static int client_hello(struct zt13 *t, const uint8_t *m, uint32_t n)
{
    const uint8_t *p = m + 4, *e = m + n, *share = 0;
    int v13 = 0, suite = 0, ed = 0;
    if (e - p < 35)
        return -1;
    p += 2 + 32;
    uint32_t sl = *p++;
    if (sl > 32 || (uint32_t)(e - p) < sl)
        return -1;
    memcpy(t->sid, p, sl);
    t->sidn = (int)sl;
    p += sl;
    if (e - p < 2) return -1;
    uint32_t cl = (uint32_t)p[0] << 8 | p[1];
    p += 2;
    if ((cl & 1) || (uint32_t)(e - p) < cl) return -1;
    for (uint32_t i = 0; i < cl; i += 2)
        suite |= p[i] == 0x13 && p[i + 1] == 0x03;
    p += cl;
    if (e - p < 1) return -1;
    uint32_t ml = *p++;
    if ((uint32_t)(e - p) < ml) return -1;
    p += ml;
    if (e - p < 2) return -1;
    uint32_t xl = (uint32_t)p[0] << 8 | p[1];
    p += 2;
    if ((uint32_t)(e - p) < xl) return -1;
    e = p + xl;
    while (e - p >= 4) {
        uint32_t ty = (uint32_t)p[0] << 8 | p[1], l = (uint32_t)p[2] << 8 | p[3];
        p += 4;
        if ((uint32_t)(e - p) < l) return -1;
        const uint8_t *d = p, *de = p + l;
        if (ty == 0x2B && l >= 1) {             /* supported_versions */
            for (uint32_t i = 1; i + 1 < l && i < 1u + d[0]; i += 2)
                v13 |= d[i] == 3 && d[i + 1] == 4;
        } else if (ty == 0x33 && l >= 2) {      /* key_share: X25519's */
            const uint8_t *q = d + 2;
            while (de - q >= 4) {
                uint32_t g = (uint32_t)q[0] << 8 | q[1], kl = (uint32_t)q[2] << 8 | q[3];
                q += 4;
                if ((uint32_t)(de - q) < kl) return -1;
                if (g == 0x1D && kl == 32) share = q;
                q += kl;
            }
        } else if (ty == 0x0D && l >= 2) {      /* signature_algorithms: Ed25519 */
            for (uint32_t i = 2; i + 1 < l; i += 2)
                ed |= d[i] == 8 && d[i + 1] == 7;
        }
        p += l;
    }
    if (!v13 || !suite || !share || !ed)
        return -2;                              /* (not what this server can do: handshake_failure) */
    return flight(t, share) ? -1 : 0;
}
static int client_cert(struct zt13 *t, const uint8_t *m, uint32_t n)
{
    const uint8_t *p = m + 4, *e = m + n, *tb, *sg;
    uint32_t tn;
    if (e - p < 4 || p[0] != 0)
        return -1;
    p++;
    uint32_t ll = (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
    p += 3;
    if ((uint32_t)(e - p) < ll)
        return -1;
    if (ll < 3)
        return -2;                              /* (no certificate: certificate_required) */
    uint32_t cl = (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
    p += 3;
    if (cl > ll - 3)
        return -1;
    if (zt13_cert_pk(p, cl, t->cpk, &tb, &tn, &sg) || zc_ed25519_check(sg, t->capk, tb, tn))
        return -2;                              /* (not Ed25519, or not signed by the CA) */
    return 0;
}
static int client_cv(struct zt13 *t, const uint8_t *m, uint32_t n)
{
    uint8_t sm[64 + 34 + 32];
    if (n != 4 + 68 || m[4] != 8 || m[5] != 7 || m[6] != 0 || m[7] != 64)
        return -1;
    memset(sm, 0x20, 64);
    memcpy(sm + 64, "TLS 1.3, client CertificateVerify", 34);
    th_now(t, sm + 98);
    return zc_ed25519_check(m + 8, t->cpk, sm, sizeof sm) ? -2 : 0;      /* (with the small-order refusal, as everywhere) */
}
static int client_fin(struct zt13 *t, const uint8_t *m, uint32_t n)
{
    uint8_t h[32], f[32];
    if (n != 4 + 32)
        return -1;
    th_now(t, h);
    finished(t->chs, h, f);
    if (crypto_verify32(f, m + 4))
        return -2;
    keys(&t->rd, t->cap);
    crypto_wipe(t->cap, 32);
    crypto_wipe(t->hs, 32);
    crypto_wipe(t->chs, 32);
    crypto_wipe(t->shs, 32);
    crypto_wipe(t->ms, 32);
    return 0;
}
/* the handshake messages put together in hsb: each in turn */
static int hs_msgs(struct zt13 *t)
{
    uint32_t off = 0;
    while (t->hsn - off >= 4) {
        const uint8_t *m = t->hsb + off;
        uint32_t l = (uint32_t)m[1] << 16 | (uint32_t)m[2] << 8 | m[3], n = l + 4;
        if (n > ZT13_HSCAP)
            return fail(t, ZT13_EPROTO, 50);    /* decode_error */
        if (t->hsn - off < n)
            break;
        int want = t->st == ZT13S_HELLO ? HS_CH : t->st == ZT13S_CCERT ? HS_CERT : t->st == ZT13S_CCV ? HS_CV :
                   t->st == ZT13S_CFIN ? HS_FIN : -1;
        if (m[0] != want)
            return fail(t, ZT13_EPROTO, 10);    /* unexpected_message */
        int r;
        if (m[0] == HS_CH) {                    /* (the flight writes the Certificate through hsb: CH is copied) */
            hs_add(t, m, n);
            static uint8_t ch[ZT13_HSCAP];      /* (one handshake at a time in a process: wasabid's loop) */
            memcpy(ch, m, n);
            t->hsn = 0;                         /* (flight writes the Certificate through hsb) */
            r = client_hello(t, ch, n);
            if (r)
                return fail(t, ZT13_EPROTO, r == -2 ? 40 : 50);   /* handshake_failure, decode_error */
            t->st = ZT13S_CCERT;
            return 0;                           /* (a client sends nothing more before our flight) */
        }
        if (m[0] == HS_CERT) r = client_cert(t, m, n);
        else if (m[0] == HS_CV) r = client_cv(t, m, n);
        else r = client_fin(t, m, n);
        if (r)
            return fail(t, r == -2 ? ZT13_ECERT : ZT13_EPROTO, r == -2 ? (m[0] == HS_CERT ? 116 : 51) : 50);
        if (m[0] != HS_FIN)
            hs_add(t, m, n);
        t->st = m[0] == HS_CERT ? ZT13S_CCV : m[0] == HS_CV ? ZT13S_CFIN : ZT13S_OPEN;
        off += n;
    }
    memmove(t->hsb, t->hsb + off, t->hsn - off);
    t->hsn -= off;
    return 0;
}

/* one whole record at in[0..5+len): handled; plaintext left at in[ptoff..ptoff+ptn) -> 0, or the error */
static int record(struct zt13 *t, uint32_t len)
{
    uint8_t *h = t->in, *c = t->in + 5;
    int ct = h[0];
    if (ct == CT_CCS && t->st != ZT13S_OPEN && len == 1 && c[0] == 1)
        return 0;                               /* (middlebox compatibility: ignored) */
    if (t->rdenc) {
        if (ct != CT_APP || len < 17 || len > ZT13_REC + 256)
            return fail(t, ZT13_EPROTO, 10);
        if (open_rec(&t->rd, h, c, len - 16))
            return fail(t, ZT13_EPROTO, 20);    /* bad_record_mac */
        len -= 16;
        while (len && !c[len - 1])
            len--;                              /* the padding */
        if (!len)
            return fail(t, ZT13_EPROTO, 10);
        ct = c[--len];
    } else if (ct != CT_HS && ct != CT_ALERT)
        return fail(t, ZT13_EPROTO, 10);
    if (len > ZT13_REC)
        return fail(t, ZT13_EPROTO, 22);        /* record_overflow */
    if (ct == CT_ALERT) {
        t->st = ZT13S_DEAD;
        t->err = ZT13_ECLOSED;
        return ZT13_ECLOSED;
    }
    if (ct == CT_HS) {
        if (t->st == ZT13S_OPEN)
            return fail(t, ZT13_EPROTO, 10);    /* (no tickets, no key update, no post-handshake auth) */
        if (t->hsn + len > ZT13_HSCAP)
            return fail(t, ZT13_EPROTO, 50);
        memcpy(t->hsb + t->hsn, c, len);
        t->hsn += len;
        return hs_msgs(t);
    }
    if (ct != CT_APP || t->st != ZT13S_OPEN)
        return fail(t, ZT13_EPROTO, 10);
    t->ptoff = 5;
    t->ptn = len;
    return 0;
}

long zt13_in(struct zt13 *t, const uint8_t *b, uint32_t n)
{
    uint32_t used = 0;
    if (t->st == ZT13S_DEAD)
        return t->err ? t->err : ZT13_EPROTO;
    while (used < n || t->inn >= 5) {
        if (t->ptn)                             /* plaintext not read yet: the buffer holds it */
            return (long)used;
        uint32_t need = 5;
        if (t->inn >= 5) {
            uint32_t len = (uint32_t)t->in[3] << 8 | t->in[4];
            if (len > ZT13_REC + 256)
                return fail(t, ZT13_EPROTO, 22);
            need = 5 + len;
            if (t->inn >= need) {
                int r = record(t, len);
                if (r)
                    return r;
                uint32_t rest = t->inn - need;
                if (t->ptn) {                   /* (plaintext in place: the rest waits behind it, unread) */
                    t->inn = need;
                    used -= rest;
                    return (long)used;
                }
                memmove(t->in, t->in + need, rest);
                t->inn = rest;
                continue;
            }
        }
        if (used == n)
            break;
        uint32_t k = need - t->inn < n - used ? need - t->inn : n - used;
        memcpy(t->in + t->inn, b + used, k);
        t->inn += k;
        used += k;
    }
    return (long)used;
}

uint32_t zt13_read(struct zt13 *t, uint8_t *b, uint32_t n)
{
    if (n > t->ptn)
        n = t->ptn;
    memcpy(b, t->in + t->ptoff, n);
    t->ptoff += n;
    t->ptn -= n;
    if (!t->ptn)
        t->inn = 0;                             /* (the record is used up: zt13_in takes the next) */
    return n;
}

uint32_t zt13_write(struct zt13 *t, const uint8_t *b, uint32_t n)
{
    if (t->st != ZT13S_OPEN)
        return 0;
    if (n > ZT13_WMAX)
        n = ZT13_WMAX;
    return rec(t, CT_APP, b, n) ? 0 : n;
}

void zt13_close(struct zt13 *t)
{
    static const uint8_t a[2] = { 1, 0 };       /* close_notify */
    if (t->st == ZT13S_OPEN)
        rec(t, CT_ALERT, a, 2);
    t->st = ZT13S_DEAD;
}
