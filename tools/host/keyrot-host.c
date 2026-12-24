/* SPDX-License-Identifier: GPL-2.0-only */
/* The key list's host test program (DESIGN D21 amendment 1; tools/host/keyrot-test.sh): a "machine" made of the code
 * zenixboot and zpkg run (crypto/zc/zc_keys.c, zc_sig.c), built with the sanitizers.
 *   keyrot-host check index|bundle BUILTIN FILE SIG [LIST]   FILE's signature as a machine with these built-in keys and
 *                                                           this stored key list checks it: exit 0 accepted, 1 refused
 *   keyrot-host take BUILTIN STORED OFFER                    zpkg given the key list OFFER: taken (written over STORED,
 *                                                           exit 0) or refused (STORED untouched, exit 1)
 *   keyrot-host walk BUILTIN LIST                            the list walked: its result, exit 0 or 1
 *   keyrot-host damage BUILTIN LIST N                        N damaged copies walked: every result must be a list the
 *                                                           file's own records made, or a refusal that changes nothing
 * BUILTIN: public keys as 64 hex characters each, joined by commas, the hand-over key first. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../crypto/zc/zc.h"
#include "../../crypto/bearssl/inc/bearssl.h"

typedef unsigned char u8;
static u8 builtin[ZC_KEYS_MAX][32];
static int nbuiltin;

static void hexkeys(const char *s)
{
    while (*s) {
        unsigned v;
        if (nbuiltin == ZC_KEYS_MAX) { fprintf(stderr, "too many built-in keys\n"); exit(2); }
        for (int i = 0; i < 32; i++) {
            if (sscanf(s + 2 * i, "%2x", &v) != 1) { fprintf(stderr, "a bad built-in key\n"); exit(2); }
            builtin[nbuiltin][i] = (u8)v;
        }
        nbuiltin++;
        s += 64;
        if (*s == ',') s++;
    }
}
static u8 *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    u8 *p = malloc(1 << 20);
    *n = f ? fread(p, 1, 1 << 20, f) : 0;
    if (f) fclose(f);
    return p;
}
static void sha(const u8 *a, size_t an, const u8 *b, size_t bn, u8 out[32])
{
    br_sha256_context c;
    br_sha256_init(&c);
    br_sha256_update(&c, a, an);
    if (bn) br_sha256_update(&c, b, bn);
    br_sha256_out(&c, out);
}
static void showkeys(const char *what, u8 (*k)[32], int n)
{
    printf("%s:", what);
    for (int i = 0; i < n; i++) {
        u8 id[8];
        zc_sig_keyid(id, k[i]);
        printf(" ");
        for (int j = 0; j < 8; j++) printf("%02x", id[j]);
    }
    printf("\n");
}
/* the keys a machine trusts: its built-in ones, then the stored list when it verifies (rule 4: else the built-in) */
static int trusted(const char *list, u8 (*keys)[32], int *nkeys)
{
    size_t n = 0;
    u8 *p = list ? slurp(list, &n) : 0;
    int r = 0;
    memcpy(keys, builtin, sizeof builtin);
    *nkeys = nbuiltin;
    if (n) {
        r = zc_keys_walk(p, n, keys, nkeys);
        if (r < 0) printf("the key list is refused (%d): the built-in keys\n", r);
        else printf("the key list: %d record%s applied\n", r, r == 1 ? "" : "s");
    }
    free(p);
    return r;
}

static unsigned long rnd_s;
static unsigned rnd(unsigned n) { rnd_s = rnd_s * 6364136223846793005ul + 1442695040888963407ul; return (unsigned)(rnd_s >> 33) % n; }

int main(int argc, char **argv)
{
    u8 keys[ZC_KEYS_MAX][32];
    int nkeys;
    if (argc < 4) return 2;
    if (!strcmp(argv[1], "check") && argc >= 6) {
        size_t n, sn;
        u8 d[32], *f, *sg;
        const char *label = ZC_SIG_LABEL_INDEX;
        hexkeys(argv[3]);
        f = slurp(argv[4], &n);
        sg = slurp(argv[5], &sn);
        trusted(argc > 6 ? argv[6] : 0, keys, &nkeys);
        if (!strcmp(argv[2], "bundle")) {       /* as zenixboot: header bytes 0-63 and the table (D21 6.1) */
            size_t ntoc = n >= 96 ? ((size_t)f[52] << 24 | (size_t)f[53] << 16 | (size_t)f[54] << 8 | f[55]) : 0;
            if (n < 96 || ntoc < 1 || ntoc > 64 || 96 + ntoc * 80 > n) { printf("refused: not a bundle\n"); return 1; }
            sha(f, 64, f + 96, ntoc * 80, d);
            if (memcmp(d, f + 64, 32)) { printf("refused: the table does not match\n"); return 1; }
            label = ZC_SIG_LABEL_BUNDLE;
        } else sha(f, n, 0, 0, d);
        int which = -1, rc = zc_sig_verify(sg, sn, label, d, keys, nkeys, &which);
        free(f); free(sg);
        if (rc == ZC_SIG_OK) { printf("accepted: key %d of the list\n", which + 1); return 0; }
        printf("refused: %s\n", rc == ZC_SIG_EKEY ? "signed by a key that is not trusted" : rc == ZC_SIG_EBAD ? "the signature does not verify" : "not a signature file");
        return 1;
    }
    hexkeys(argv[2]);
    memcpy(keys, builtin, sizeof builtin);
    nkeys = nbuiltin;
    if (!strcmp(argv[1], "take") && argc == 5) {
        size_t on, nn;
        u8 *o = slurp(argv[3], &on), *nw = slurp(argv[4], &nn);
        int r = nn > ZC_KEYS_FILEMAX ? ZC_KEYS_EFORMAT : zc_keys_take(o, on, nw, nn, keys, &nkeys);
        if (r == 0) {
            char tmp[1024];
            snprintf(tmp, sizeof tmp, "%s.new", argv[3]);
            FILE *f = fopen(tmp, "wb");
            if (!f || fwrite(nw, 1, nn, f) != nn || fclose(f) || rename(tmp, argv[3])) return 2;
            showkeys("taken; trusted now", keys, nkeys);
        } else printf("refused: %s\n", r == ZC_KEYS_EOLD ? "it does not continue the stored list" : r == ZC_KEYS_ESIG ? "not signed by the hand-over key" : "not a key list");
        if (r && (nkeys != nbuiltin || memcmp(keys, builtin, sizeof builtin))) { printf("FAIL: a refusal changed the keys\n"); return 3; }
        free(o); free(nw);
        return r ? 1 : 0;
    }
    if (!strcmp(argv[1], "walk") && argc == 4) {
        int r = trusted(argv[3], keys, &nkeys);
        showkeys("trusted", keys, nkeys);
        return r < 0;
    }
    if (!strcmp(argv[1], "damage") && argc == 5) {
        size_t n;
        u8 *good = slurp(argv[3], &n), *b = malloc(n + 2 * ZC_KEYS_REC + 8);
        long count = atol(argv[4]), ok = 0, refused = 0;
        size_t nrec = n / ZC_KEYS_REC;
        if (!n || n % ZC_KEYS_REC || zc_keys_walk(good, n, keys, &nkeys) < 1) { printf("FAIL: the list to damage is not good\n"); return 3; }
        rnd_s = 20261224;
        for (long it = 0; it < count; it++) {
            size_t m = n;
            memcpy(b, good, n);
            for (unsigned k = 1 + rnd(3); k; k--) {
                unsigned what = rnd(8);
                if (what < 3) b[rnd((unsigned)m)] ^= (u8)(1u << rnd(8));
                else if (what == 3) b[rnd((unsigned)m)] = (u8)rnd(256);
                else if (what == 4) m = rnd((unsigned)n + 1) ? rnd((unsigned)n + 1) : 1;                 /* cut anywhere */
                else if (what == 5) m = (1 + rnd((unsigned)nrec)) * ZC_KEYS_REC;                        /* cut at a record */
                else if (what == 6) { unsigned i = rnd((unsigned)nrec), j = rnd((unsigned)nrec);       /* a record over another */
                    if (i * ZC_KEYS_REC < m && j * ZC_KEYS_REC < m) memmove(b + i * ZC_KEYS_REC, good + j * ZC_KEYS_REC, ZC_KEYS_REC); }
                else if (m + ZC_KEYS_REC <= n + ZC_KEYS_REC) { memcpy(b + m, good + rnd((unsigned)nrec) * ZC_KEYS_REC, ZC_KEYS_REC); m += ZC_KEYS_REC; }  /* one more */
                if (m > n + ZC_KEYS_REC) m = n;
            }
            u8 *x = malloc(m ? m : 1);          /* its own block: a read past the end is the sanitizer's */
            memcpy(x, b, m);
            memcpy(keys, builtin, sizeof builtin);
            nkeys = nbuiltin;
            int r = zc_keys_walk(x, m, keys, &nkeys);
            free(x);
            if (r < 0) {
                if (nkeys != nbuiltin || memcmp(keys, builtin, sizeof builtin)) { printf("FAIL: run %ld: a refusal changed the keys\n", it); return 3; }
                refused++;
                continue;
            }
            /* accepted: the list must be the built-in one or exactly one a record of the good file gives */
            int legit = r == 0 && nkeys == nbuiltin && !memcmp(keys, builtin, (size_t)nkeys * 32);
            for (size_t i = 0; i < nrec && !legit; i++)
                legit = r > 0 && good[i * ZC_KEYS_REC + 5] == nkeys && !memcmp(keys, good + i * ZC_KEYS_REC + 12, (size_t)nkeys * 32);
            if (!legit) { printf("FAIL: run %ld: a damaged list gave keys no record names\n", it); return 3; }
            ok++;
        }
        printf("%ld damaged lists: %ld refused, %ld taken as a list the records name, none wrong\n", count, refused, ok);
        free(good); free(b);
        return 0;
    }
    return 2;
}
