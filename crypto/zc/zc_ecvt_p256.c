/* SPDX-License-Identifier: GPL-2.0-only */
/* P-256 for ECDSA verification (round 14, docs/d94-render.md section 25): BearSSL's ec_p256_m15.c compiled here
 * again for its static arithmetic (the copy of its br_ec_impl renamed and unused, dropped by the linker), with a
 * muladd by Shamir's trick (zc_shamir.h): an emulated stock 68020's verification 18 s -> about half. -O2 as the
 * original (the Makefile's CRYPTO_O2). zc_ec_vt (zc_ecvt.c) uses it. */
#pragma GCC optimize("O2")
#define br_ec_p256_m15 zc__ec_p256_m15_copy
#include "../bearssl/src/ec/ec_p256_m15.c"
#undef br_ec_p256_m15

typedef p256_jacobian J;
#define DBL(P) p256_double(P)
#define ADD(P1, P2) p256_add(P1, P2)
static int p256_isinf(J *P)
{
    uint32_t z = 0;
    reduce_final_f256(P->z);
    for (int i = 0; i < 20; i++)
        z |= P->z[i];
    return z == 0;
}
#define ISINF(P) p256_isinf(P)
#include "zc_shamir.h"

uint32_t zc_ecvt_p256_muladd(unsigned char *A, const unsigned char *B, size_t len, const unsigned char *x, size_t xlen,
                             const unsigned char *y, size_t ylen, int curve);
uint32_t zc_ecvt_p256_muladd(unsigned char *A, const unsigned char *B, size_t len, const unsigned char *x, size_t xlen,
                             const unsigned char *y, size_t ylen, int curve)
{
    static p256_jacobian P, Q, R;
    uint32_t r;
    (void)curve;
    if (len != 65)
        return 0;
    r = p256_decode(&P, A, len);
    if (B == NULL) {
        size_t gl;
        B = api_generator(curve, &gl);
    }
    r &= p256_decode(&Q, B, len);
    if (!r || !vt_muladd(&R, &P, &Q, x, xlen, y, ylen))
        return 0;
    p256_to_affine(&R);
    p256_encode(A, &R);
    return 1;
}

/* the whole curve from this copy (the key exchange's mul and mulgen too), so that a program linking zc_ec_vt holds
 * BearSSL's P-256 code once, not twice */
const br_ec_impl zc_ec_p256_vt = { (uint32_t)0x00800000, api_generator, api_order, api_xoff, api_mul, api_mulgen,
                                   zc_ecvt_p256_muladd };
