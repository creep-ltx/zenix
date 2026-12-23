/* SPDX-License-Identifier: GPL-2.0-only */
/* zc_ec_vt: BearSSL's br_ec_all_m15 with a verification's muladd in variable time (round 14, docs/d94-render.md
 * section 25; zc_shamir.h: the inputs of a verification are public): P-256 from zc_ecvt_p256.c, P-384 and P-521 from
 * zc_ecvt_prime.c (BearSSL's own constant-time code for everything else, compiled there), curve25519 BearSSL's
 * c25519_m15. The TLS client (zc_tls.c) and the certificate chain (zc_x509.c) use it. */
#include "../bearssl/inc/bearssl.h"
#include "zc_verify.h"

extern const br_ec_impl zc_ec_p256_vt, zc_ec_prime_vt;

static const br_ec_impl *pick(int curve)
{
    return curve == BR_EC_secp256r1 ? &zc_ec_p256_vt : curve == BR_EC_curve25519 ? &br_ec_c25519_m15 : &zc_ec_prime_vt;
}
static const unsigned char *gen(int curve, size_t *len) { return pick(curve)->generator(curve, len); }
static const unsigned char *ord(int curve, size_t *len) { return pick(curve)->order(curve, len); }
static size_t xoff(int curve, size_t *len) { return pick(curve)->xoff(curve, len); }
static uint32_t mul(unsigned char *G, size_t Glen, const unsigned char *k, size_t klen, int curve)
{
    return pick(curve)->mul(G, Glen, k, klen, curve);
}
static size_t mulgen(unsigned char *R, const unsigned char *k, size_t klen, int curve)
{
    return pick(curve)->mulgen(R, k, klen, curve);
}
static uint32_t muladd(unsigned char *A, const unsigned char *B, size_t len, const unsigned char *x, size_t xlen,
                       const unsigned char *y, size_t ylen, int curve)
{
    return pick(curve)->muladd(A, B, len, x, xlen, y, ylen, curve);
}

/* (the curves of br_ec_all_m15: P-256, P-384, P-521, curve25519) */
const br_ec_impl zc_ec_vt = { (uint32_t)0x23800000, gen, ord, xoff, mul, mulgen, muladd };
