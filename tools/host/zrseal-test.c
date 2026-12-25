/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-remote's seal and ADPCM decoder on the PC (DESIGN D124, docs/d124-remote-full.md 8 and 12): the render
 * server's own sealing (remote/seal_test.go TestSealVectors: seal.bin, adpcm.bin) against ports/netsurf/zenix/zrseal.c
 * (Monocypher's ChaCha20 and Poly1305) and zrdec.c's zr_adpcm: every message the server sealed opens to its plain
 * bytes, every message the client seals is byte for byte the server's own sealing, a changed byte or a message out of
 * step does not open, and the ADPCM decodes to the server's decoder's samples. usage: zrseal-test DIR */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../../ports/netsurf/zenix/zrint.h"
#include "../../ports/netsurf/zenix/zrdec.h"

unsigned long long zr_now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long long)t.tv_sec * 1000000u + (unsigned long long)t.tv_nsec / 1000u;
}

static int passes, fails;
static void check(int ok, const char *what) { if (ok) passes++; else { fails++; printf("FAIL %s\n", what); } }

static unsigned char *slurp(const char *p, long *n)
{
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    *n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc((size_t)*n + 1);
    if (b && fread(b, 1, (size_t)*n, f) != (size_t)*n) { free(b); b = 0; }
    fclose(f);
    return b;
}

int main(int argc, char **argv)
{
    if (argc != 2) { fprintf(stderr, "usage: zrseal-test DIR\n"); return 2; }
    char p[512];
    long n;
    snprintf(p, sizeof p, "%s/seal.bin", argv[1]);
    unsigned char *b = slurp(p, &n);
    check(b != 0, "seal.bin read");
    if (!b) return 1;
    int k = 0, tl = (int)get16(b);
    char tok[256];
    memcpy(tok, b + 2, (size_t)tl);
    tok[tl] = 0;
    k = 2 + tl;
    zrs_keys(tok, b + k, b + k + 16);       /* (S_HELLO's nonce, then the viewer's: protocol 2) */
    k += 32;
    int opened = 0, sealed = 0;
    while (k < n) {
        int dir = b[k++];
        int pl = (int)get32(b + k); k += 4;
        unsigned char *plain = b + k; k += pl;
        int sl = (int)get32(b + k); k += 4;
        unsigned char *sm = b + k; k += sl;
        if (dir == 'S') {               /* what the server sealed opens here, in place */
            unsigned char *c = malloc((size_t)sl);
            memcpy(c, sm, (size_t)sl);
            if (opened == 3) {          /* (once: a changed byte does not open; the count stays in step) */
                c[5] ^= 1;
                check(zrs_open(c[4], c + 5, sl - 5) < 0, "a changed byte does not open");
                memcpy(c, sm, (size_t)sl);
            }
            int r = zrs_open(c[4], c + 5, sl - 5);
            check(c[4] == (plain[4] | SEALED) && r == pl - 5 && !memcmp(c + 5, plain + 5, (size_t)(pl - 5)),
                  "a server's sealed message opened");
            free(c);
            opened++;
        } else {                        /* the client's sealing is the server's byte for byte */
            const unsigned char *o;
            int r = zrs_seal(plain[4], plain + 5, pl - 5, &o);
            check(r == sl && !memcmp(o, sm, (size_t)sl), "a client's message sealed as the server seals it");
            sealed++;
        }
    }
    check(opened >= 20 && sealed >= 10, "the seal's vectors were there");
    /* out of step: the next server message (none left) - a copy of the first message again must not open */
    {
        int k2 = 2 + tl + 32 + 1;
        int pl = (int)get32(b + k2);
        k2 += 4 + pl;
        int sl = (int)get32(b + k2);
        unsigned char *c = malloc((size_t)sl);
        memcpy(c, b + k2 + 4, (size_t)sl);
        check(zrs_open(c[4], c + 5, sl - 5) < 0, "an old message (out of step) does not open");
        free(c);
    }
    {   /* a replayed S_HELLO (audit 2026-12-24 userland-05): the same token and server nonce with another nonce of
         * ours give other keys: the first message of the new connection is not sealed as the recorded one's was,
         * and the recorded server's first message does not open */
        int k2 = 2 + tl + 32;
        unsigned char other[16], first[64], *c;
        const unsigned char *o;
        memcpy(other, b + 2 + tl + 16, 16);
        zrs_keys(tok, b + 2 + tl, other);
        int r1 = zrs_seal(20, (const unsigned char *)"typed text", 10, &o);
        check(r1 > 0 && r1 <= (int)sizeof first, "a message sealed");
        memcpy(first, o, (size_t)r1);
        other[0] ^= 1;
        zrs_keys(tok, b + 2 + tl, other);
        int r2 = zrs_seal(20, (const unsigned char *)"typed text", 10, &o);
        check(r2 == r1 && memcmp(first, o, (size_t)r1) != 0, "the same S_HELLO again, another nonce of ours: the same text sealed differently");
        while (k2 < n && b[k2] != 'S') { k2++; int pl = (int)get32(b + k2); k2 += 4 + pl; int sl = (int)get32(b + k2); k2 += 4 + sl; }
        k2++;
        int pl = (int)get32(b + k2);
        k2 += 4 + pl;
        int sl = (int)get32(b + k2);
        c = malloc((size_t)sl);
        memcpy(c, b + k2 + 4, (size_t)sl);
        check(zrs_open(c[4], c + 5, sl - 5) < 0, "... and the recorded server's first message does not open");
        free(c);
    }
    free(b);
    snprintf(p, sizeof p, "%s/adpcm.bin", argv[1]);
    b = slurp(p, &n);
    check(b != 0, "adpcm.bin read");
    if (b) {
        int ns = (int)get32(b), pred[2] = { 0, 0 }, ix[2] = { 0, 0 };
        signed char *out = malloc((size_t)ns);
        zr_adpcm(b + 4, ns, 2, pred, ix, out);
        check(!memcmp(out, b + 4 + (ns + 1) / 2, (size_t)ns), "ADPCM decoded as the server decodes it");
        free(out);
        free(b);
    }
    unsigned kbs = zrs_speed();
    printf("the seal on this PC: %u KB/s\n", kbs);
    check(kbs > 0, "the seal's speed measured");
    printf("zrseal-test: %d checks passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
