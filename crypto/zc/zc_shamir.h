/* SPDX-License-Identifier: GPL-2.0-only */
/* Shamir's trick for an ECDSA verification's x*A + y*B (round 14, docs/d94-render.md section 25), in variable time:
 * the signature, the hash and the key are public. Included by zc_ecvt_p256.c and zc_ecvt_prime.c after BearSSL's own
 * curve code, with J (the Jacobian point type), DBL(P), ADD(P1, P2) (BearSSL's: P1 += P2 for points that are not
 * infinity, 1 when the result being infinity means P1 == -P2) and ISINF(P) (the point is infinity) defined.
 * BearSSL's muladd does two whole constant-time multiplications and adds them (768 doublings and 384 additions on
 * P-384); this does one pass over both multipliers two bits at a time (384 doublings, at most 192 additions) with
 * the 15 sums i*A + j*B (i, j 0..3) made first. */

/* P1 += P2 for any two points that are not infinity: 0 when the sum is infinity */
static int vt_add(J *P1, const J *P2)
{
    uint32_t t = ADD(P1, P2);
    if (!ISINF(P1))
        return 1;
    if (t)                              /* P1 == -P2 */
        return 0;
    *P1 = *P2;                          /* P1 == P2: the sum is the double */
    DBL(P1);
    return 1;
}

static J vt_tab[16];                    /* (static: 16 points are 4 KB, too much for a 16 KB stack) */

/* *R = x*A + y*B (x, y big-endian, xlen and ylen bytes): 1, or 0 when the sum is infinity */
static int vt_muladd(J *R, const J *A, const J *B, const unsigned char *x, size_t xlen, const unsigned char *y,
                     size_t ylen)
{
    unsigned char inf[16];
    memset(inf, 0, sizeof inf);
    inf[0] = 1;
    vt_tab[1] = *B;
    vt_tab[2] = *B;
    DBL(&vt_tab[2]);
    vt_tab[3] = vt_tab[2];
    inf[3] = !vt_add(&vt_tab[3], B);
    vt_tab[4] = *A;
    vt_tab[8] = *A;
    DBL(&vt_tab[8]);
    vt_tab[12] = vt_tab[8];
    inf[12] = !vt_add(&vt_tab[12], A);
    for (int i = 1; i < 4; i++)
        for (int j = 1; j < 4; j++) {
            int k = 4 * i + j;
            if (inf[4 * i]) { vt_tab[k] = vt_tab[j]; inf[k] = inf[j]; }
            else if (inf[j]) { vt_tab[k] = vt_tab[4 * i]; inf[k] = 0; }
            else { vt_tab[k] = vt_tab[4 * i]; inf[k] = !vt_add(&vt_tab[k], &vt_tab[j]); }
        }
    size_t n = xlen > ylen ? xlen : ylen;
    int rinf = 1;
    for (size_t b = 0; b < n; b++) {
        unsigned xb = b + xlen >= n ? x[b + xlen - n] : 0, yb = b + ylen >= n ? y[b + ylen - n] : 0;
        for (int k = 6; k >= 0; k -= 2) {
            if (!rinf) {
                DBL(R);
                DBL(R);
            }
            int d = (int)(((xb >> k) & 3) << 2 | ((yb >> k) & 3));
            if (!d || inf[d])
                continue;
            if (rinf) {
                *R = vt_tab[d];
                rinf = 0;
            } else if (!vt_add(R, &vt_tab[d]))
                rinf = 1;
        }
    }
    return !rinf;
}
