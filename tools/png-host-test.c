// SPDX-License-Identifier: GPL-2.0-only
/* Zenith's PNG decoder (display/img/png.c, DESIGN D70, docs/d70-zenith.md 15) on the PC: the cases tools/mkpngs.py
 * writes (every colour type, depth, filter, Adam7, split IDAT, tRNS, PIL's own files) decoded and compared byte for
 * byte; the damaged ones refused with a reason; then mutations of the good ones (bytes changed, the chunk's CRC made
 * right again half the time so the inner checks are reached, the file cut short) decoded under AddressSanitizer and
 * UBSan: never a crash, never a leak. Run by tools/png-host-test.sh. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../display/img/png.h"

static int fails, checks;
static long live;
static void check(int ok, const char *what, const char *name)
{
    checks++;
    if (!ok && fails++ < 20)
        printf("FAIL %s (%s)\n", what, name);
}
static void *al(unsigned n) { void *p = malloc(n ? n : 1); if (p) live++; return p; }
static void rel(void *p) { if (p) { live--; free(p); } }

static unsigned char *slurp(const char *path, long *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END); *n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc((size_t)*n + 1);
    if (fread(b, 1, (size_t)*n, f) != (size_t)*n) { free(b); b = 0; }
    fclose(f);
    return b;
}

static unsigned crc(const unsigned char *p, unsigned n)
{
    unsigned c = 0xFFFFFFFFu;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1; }
    return c ^ 0xFFFFFFFFu;
}
static void fixcrcs(unsigned char *f, unsigned n)   /* every whole chunk's CRC made right again */
{
    unsigned o = 8;
    while (o + 12 <= n) {
        unsigned len = (unsigned)f[o] << 24 | f[o + 1] << 16 | f[o + 2] << 8 | f[o + 3];
        if (len > n - o - 12) break;
        unsigned c = crc(f + o + 4, len + 4);
        f[o + 8 + len] = (unsigned char)(c >> 24); f[o + 9 + len] = (unsigned char)(c >> 16);
        f[o + 10 + len] = (unsigned char)(c >> 8); f[o + 11 + len] = (unsigned char)c;
        o += len + 12;
    }
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: png-host-test DIR MUTATIONS\n"); return 2; }
    const char *dir = argv[1];
    int muts = atoi(argv[2]), ngood = 0;
    static unsigned char *goods[1000];
    static long goodn[1000];
    char path[512], name[16];
    for (int k = 0; k < 1000; k++) {
        long n, wn;
        snprintf(name, sizeof name, "%03d", k);
        snprintf(path, sizeof path, "%s/%s.png", dir, name);
        unsigned char *f = slurp(path, &n);
        if (!f) break;
        struct png p;
        const char *why = png_decode(f, (unsigned)n, &p, al, rel);
        snprintf(path, sizeof path, "%s/%s.want", dir, name);
        unsigned char *w = slurp(path, &wn);
        if (w) {
            int ww, wh, wf, hdr = 0;
            sscanf((char *)w, "%d %d %d", &ww, &wh, &wf);    /* (not "\n" in the format: it eats pixels too) */
            while (hdr < wn && w[hdr] != '\n') hdr++;
            hdr++;
            if (why) { printf("  %s: %s\n", name, why); check(0, "a good picture decoded", name); }
            else {
                check(p.w == ww && p.h == wh, "the size", name);
                check((int)p.flags == wf, "the flags", name);
                check(wn - hdr == (long)ww * wh * 4 && p.w == ww && p.h == wh &&
                      !memcmp(p.rgba, w + hdr, (size_t)ww * wh * 4), "the pixels", name);
                rel(p.rgba);
            }
            if (ngood < 1000) goods[ngood] = f, goodn[ngood++] = n, f = 0;
            free(w);
        } else {
            check(why != 0, "a damaged file refused", name);
            if (!why) rel(p.rgba);
        }
        free(f);
    }
    check(ngood > 100, "the cases were found", dir);
    check(live == 0, "no memory kept", "cases");
    srand(7070);
    for (int i = 0; i < muts && ngood; i++) {
        int g = rand() % ngood;
        long n = goodn[g];
        unsigned char *f = malloc((size_t)n);
        memcpy(f, goods[g], (size_t)n);
        int kind = rand() % 4;
        if (kind == 3) n = 8 + rand() % (n - 7);           /* cut short */
        else for (int j = 1 + rand() % 6; j--;) f[8 + rand() % (n - 8)] ^= (unsigned char)(1 << rand() % 8);
        if (kind == 1 || kind == 2) fixcrcs(f, (unsigned)n);
        struct png p;
        const char *why = png_decode(f, (unsigned)n, &p, al, rel);
        if (!why) {
            check(p.rgba && p.w > 0 && p.h > 0 && p.w <= PNG_MAXW && p.h <= PNG_MAXH, "a mutation's picture", "mut");
            rel(p.rgba);
        }
        free(f);
    }
    check(live == 0, "no memory kept", "mutations");
    for (int k = 0; k < ngood; k++) free(goods[k]);
    printf("%s png-host-test: %d checks, %d failed\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails != 0;
}
