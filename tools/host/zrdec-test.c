/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-remote's decoders on the PC (DESIGN D119, ports/netsurf/zenix/zrdec.c): every vector the server's coder
 * made (remote/frame_test.go TestVectors: N.raw, N.runs, N.lz4) decoded back exactly; a stream cut short, a wrong
 * length, and random garbage fail without writing past the buffer (ASan). usage: zrdec-test DIR */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../ports/netsurf/zenix/zrdec.h"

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
    if (argc != 2) { fprintf(stderr, "usage: zrdec-test DIR\n"); return 2; }
    int vectors = 0;
    for (int i = 0; ; i++) {
        char p[512];
        long nr, nu, nl;
        snprintf(p, sizeof p, "%s/%d.raw", argv[1], i);
        unsigned char *raw = slurp(p, &nr);
        if (!raw) break;
        snprintf(p, sizeof p, "%s/%d.runs", argv[1], i);
        unsigned char *runs = slurp(p, &nu);
        snprintf(p, sizeof p, "%s/%d.lz4", argv[1], i);
        unsigned char *lz = slurp(p, &nl);
        unsigned char *out = malloc((size_t)nr);
        vectors++;
        check(runs && zr_unruns(runs, (unsigned)nu, out, (unsigned)nr) == 0 && !memcmp(out, raw, (size_t)nr), "runs decoded exactly");
        check(lz && zr_unlz4(lz, (unsigned)nl, out, (unsigned)nr) == 0 && !memcmp(out, raw, (size_t)nr), "LZ4 decoded exactly");
        if (nr > 1) {
            unsigned char *small = malloc((size_t)nr - 1);     /* (ASan: one byte too little room is never overrun) */
            check(zr_unruns(runs, (unsigned)nu, small, (unsigned)nr - 1) < 0, "runs into too little room refused");
            check(zr_unlz4(lz, (unsigned)nl, small, (unsigned)nr - 1) < 0, "LZ4 into too little room refused");
            free(small);
        }
        if (nu > 1) check(zr_unruns(runs, (unsigned)nu - 1, out, (unsigned)nr) < 0, "runs cut short refused");
        if (nl > 1) check(zr_unlz4(lz, (unsigned)nl - 1, out, (unsigned)nr) < 0, "LZ4 cut short refused");
        free(raw); free(runs); free(lz); free(out);
    }
    check(vectors >= 100, "the vectors were there");
    srand(7);
    for (int i = 0; i < 200000; i++) {          /* garbage: fails or decodes, never writes outside (ASan) */
        unsigned n = 1 + (unsigned)(rand() % 200), m = (unsigned)(rand() % 64);
        unsigned char g[64], *o = malloc(n);
        for (unsigned k = 0; k < m; k++) g[k] = (unsigned char)rand();
        (void)zr_unruns(g, m, o, n);
        (void)zr_unlz4(g, m, o, n);
        free(o);
    }
    printf("zrdec-test: %d vectors, %d checks passed, %d failed\n", vectors, passes, fails);
    return fails != 0;
}
