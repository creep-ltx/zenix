/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * The key list (DESIGN D21 amendment 1, frozen once shipped): the signed hand-over from one release key to the next,
 * one function for zenixboot, zpkg and the PC's tests. A file of 1 to 16 records of 220 bytes: "ZKL1", format 1, the
 * number of keys (1-4), two zero bytes, the record's number (its place in the file, from 1), four 32-byte public keys
 * (the unused ones zero), then a .sig of D21 6.2 over SHA-256 of those 140 bytes, made by the FIRST key of the list
 * as it stood. tools/zsign.py handover makes them.
 */
#include <string.h>
#include "zc.h"
#include "../bearssl/inc/bearssl.h"

int zc_keys_walk(const unsigned char *p, size_t n, unsigned char (*keys)[32], int *nkeys)
{
    unsigned char cur[ZC_KEYS_MAX][32], d[32];
    br_sha256_context c;
    size_t i, nrec = n / ZC_KEYS_REC;
    int nc = *nkeys, applied = 0, rc;

    if (n == 0 || n % ZC_KEYS_REC || nrec > ZC_KEYS_MAXREC || nc < 1 || nc > ZC_KEYS_MAX)
        return ZC_KEYS_EFORMAT;
    memcpy(cur, keys, (size_t)nc * 32);
    for (i = 0; i < nrec; i++, p += ZC_KEYS_REC) {
        unsigned k = p[5], j;

        if (memcmp(p, "ZKL1\1", 5) != 0 || k < 1 || k > ZC_KEYS_MAX || p[6] || p[7] || p[8] || p[9] || p[10] ||
            p[11] != i + 1)
            return ZC_KEYS_EFORMAT;
        for (j = 12 + k * 32; j < ZC_KEYS_BODY; j++)
            if (p[j])
                return ZC_KEYS_EFORMAT;
        br_sha256_init(&c);
        br_sha256_update(&c, p, ZC_KEYS_BODY);
        br_sha256_out(&c, d);
        rc = zc_sig_verify(p + ZC_KEYS_BODY, ZC_SIG_SIZE, ZC_SIG_LABEL_KEYS, d, cur, 1, 0);
        if (rc == ZC_SIG_EKEY && !applied)
            continue;                   /* before this program's built-in keys: a newer zpkg (rule 3) */
        if (rc != ZC_SIG_OK)
            return ZC_KEYS_ESIG;
        memcpy(cur, p + 12, k * 32);
        nc = (int)k;
        applied++;
    }
    memcpy(keys, cur, (size_t)nc * 32);
    *nkeys = nc;
    return applied;
}

int zc_keys_take(const unsigned char *old, size_t on, const unsigned char *nw, size_t nn, unsigned char (*keys)[32],
                 int *nkeys)
{
    unsigned char k[ZC_KEYS_MAX][32];
    int nk = *nkeys, r;

    if (nk < 1 || nk > ZC_KEYS_MAX)
        return ZC_KEYS_EFORMAT;
    memcpy(k, keys, (size_t)nk * 32);
    if (on && zc_keys_walk(old, on, k, &nk) < 0)
        on = 0;                         /* a stored file that does not verify counts as none */
    if (nn <= on || (on && memcmp(old, nw, on) != 0))
        return ZC_KEYS_EOLD;
    r = zc_keys_walk(nw, nn, keys, nkeys);
    return r > 0 ? 0 : r < 0 ? r : ZC_KEYS_ESIG;
}
