/* SPDX-License-Identifier: GPL-2.0-only */
/* P-384 and P-521 for ECDSA verification (round 14, docs/d94-render.md section 25): BearSSL's ec_prime_i15.c compiled
 * here again for its static arithmetic (the copy of its br_ec_impl renamed and unused), with a muladd by Shamir's
 * trick (zc_shamir.h): BearSSL's does two whole multiplications, 109 s on an emulated stock 68020 for P-384. -O2 for
 * the point arithmetic. zc_ec_vt (zc_ecvt.c) uses it. */
#pragma GCC optimize("O2")
#define br_ec_prime_i15 zc__ec_prime_i15_copy
#include "../bearssl/src/ec/ec_prime_i15.c"
#undef br_ec_prime_i15

static const curve_params *vt_cc;       /* (the curve of the muladd under way: the macros below take it) */
typedef jacobian J;
#define DBL(P) point_double(P, vt_cc)
#define ADD(P1, P2) point_add(P1, P2, vt_cc)
#define ISINF(P) br_i15_iszero((P)->c[2])
#include "zc_shamir.h"

uint32_t zc_ecvt_prime_muladd(unsigned char *A, const unsigned char *B, size_t len, const unsigned char *x,
                              size_t xlen, const unsigned char *y, size_t ylen, int curve);
uint32_t zc_ecvt_prime_muladd(unsigned char *A, const unsigned char *B, size_t len, const unsigned char *x,
                              size_t xlen, const unsigned char *y, size_t ylen, int curve)
{
    static jacobian P, Q, R;
    uint32_t r;
    if (curve != BR_EC_secp256r1 && curve != BR_EC_secp384r1 && curve != BR_EC_secp521r1)
        return 0;
    vt_cc = id_to_curve(curve);
    if (len != vt_cc->point_len)
        return 0;
    r = point_decode(&P, A, len, vt_cc);
    if (B == NULL) {
        size_t gl;
        B = api_generator(curve, &gl);
    }
    r &= point_decode(&Q, B, len, vt_cc);
    if (!r || !vt_muladd(&R, &P, &Q, x, xlen, y, ylen))
        return 0;
    point_encode(A, &R, vt_cc);
    return 1;
}

/* the whole curves from this copy (as zc_ecvt_p256.c): BearSSL's prime_i15 code once in a program */
const br_ec_impl zc_ec_prime_vt = { (uint32_t)0x03800000, api_generator, api_order, api_xoff, api_mul, api_mulgen,
                                    zc_ecvt_prime_muladd };
