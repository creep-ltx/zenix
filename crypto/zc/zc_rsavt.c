/* SPDX-License-Identifier: GPL-2.0-only */
/* RSA's public operation for verification in variable time (round 14, docs/d94-render.md section 25): the
 * signature, the key and its exponent are public, so the exponent's bits may steer the work. BearSSL's
 * br_rsa_i15_public is constant-time and takes a window of up to 5 bits whatever the exponent: for e = 65537 about
 * 59 Montgomery multiplications (30 of them the window's table); square-and-multiply needs 17. Same checks and
 * buffers as br_rsa_i15_public (the modulus odd, x below it), BearSSL's i15 arithmetic (inner.h). */
#include "../bearssl/src/inner.h"
#include "zc_verify.h"

#define TLEN (2 + ((BR_MAX_RSA_SIZE + 14) / 15))     /* one integer's words, with the header and alignment */

uint32_t zc_rsa_public(unsigned char *x, size_t xlen, const br_rsa_public_key *pk)
{
    static uint16_t buf[4 * TLEN + 1];  /* (static: 2.2 KB, kept off a 16 KB stack) */
    const unsigned char *n = pk->n, *e = pk->e;
    size_t nlen = pk->nlen, elen = pk->elen, fwlen = 1;
    while (nlen > 0 && *n == 0) { n++; nlen--; }
    while (elen > 0 && *e == 0) { e++; elen--; }
    if (nlen == 0 || nlen > (BR_MAX_RSA_SIZE >> 3) || xlen != nlen || elen == 0 || elen > 4)
        return 0;
    for (long z = (long)nlen << 3; z > 0; z -= 15)
        fwlen++;
    fwlen += fwlen & 1;
    uint16_t *m = buf;
    if (((uintptr_t)m & 2) == 0)
        m++;
    uint16_t *a = m + fwlen, *b = a + fwlen, *t = b + fwlen;
    br_i15_decode(m, n, nlen);
    uint16_t m0i = br_i15_ninv15(m[1]);
    uint32_t r = m0i & 1;
    r &= br_i15_decode_mod(a, x, xlen, m);
    if (!r)
        return 0;
    size_t mlen = ((m[0] + 15) >> 4) + 1;      /* (the words copied: the header and the value) */
    br_i15_to_monty(a, m);
    memcpy(b, a, mlen * sizeof *a);
    int top = 7;                        /* the exponent's first bit (it is not 0: leading zero bytes were skipped) */
    while (!((e[0] >> top) & 1))
        top--;
    for (size_t i = 0; i < elen; i++)
        for (int k = i ? 7 : top - 1; k >= 0; k--) {
            br_i15_montymul(t, a, a, m, m0i);
            memcpy(a, t, mlen * sizeof *a);
            if ((e[i] >> k) & 1) {
                br_i15_montymul(t, a, b, m, m0i);
                memcpy(a, t, mlen * sizeof *a);
            }
        }
    br_i15_from_monty(a, m, m0i);
    br_i15_encode(x, xlen, a);
    return 1;
}

uint32_t zc_rsa_pkcs1_vrfy(const unsigned char *x, size_t xlen, const unsigned char *hash_oid, size_t hash_len,
                           const br_rsa_public_key *pk, unsigned char *hash_out)
{
    static unsigned char sig[BR_MAX_RSA_SIZE >> 3];
    if (xlen > sizeof sig)
        return 0;
    memcpy(sig, x, xlen);
    if (!zc_rsa_public(sig, xlen, pk))
        return 0;
    return br_rsa_pkcs1_sig_unpad(sig, xlen, hash_oid, hash_len, hash_out);
}
