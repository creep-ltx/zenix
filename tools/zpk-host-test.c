// SPDX-License-Identifier: GPL-2.0-only
/* A theme's pack (display/img/zpk.c, docs/d70-zenith.md 25.1) on the PC, under AddressSanitizer and UBSan: every
 * entry of THEMEDIR/pack.1x decodes to exactly the pixels theme.c's loader makes of the same PNG (png.c, then each gun
 * times alpha / 255 rounded), every PNG of the 1x set is in the pack, the hash is the theme file's; then mutations of
 * the pack are refused or decoded without a write outside the picture.
 * usage: zpk-host-test THEMEDIR [MUTATIONS] */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zpk.h"
#include "png.h"

static unsigned char *slurp(const char *p, unsigned *n)
{
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long l = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc((size_t)l + 1);
    if (fread(b, 1, (size_t)l, f) != (size_t)l) { fclose(f); free(b); return 0; }
    fclose(f);
    *n = (unsigned)l;
    return b;
}
static void *al(unsigned n) { return malloc(n); }
static unsigned mul8(unsigned a, unsigned b) { unsigned v = a * b + 128; return (v + (v >> 8)) >> 8; }
static int fails, checks;
static void check(int ok, const char *what, const char *name)
{
    checks++;
    if (!ok) { fails++; printf("FAIL %s: %s\n", name, what); }
}
int main(int argc, char **argv)
{
    char path[512];
    unsigned n, tn;
    snprintf(path, sizeof path, "%s/pack.1x", argv[1]);
    unsigned char *f = slurp(path, &n);
    snprintf(path, sizeof path, "%s/theme", argv[1]);
    unsigned char *th = slurp(path, &tn);
    if (!f || !th) { printf("FAIL %s: no pack or theme file\n", argv[1]); return 1; }
    static struct zpk_ent e[512];
    unsigned hash;
    int cnt = zpk_index(f, n, e, 512, &hash);
    check(cnt > 0, "the index is read", argv[1]);
    check(hash == zpk_hash(th, tn), "the pack's hash is its theme file's", argv[1]);
    long px = 0;
    for (int i = 0; i < cnt; i++) {
        snprintf(path, sizeof path, "%s/%s.png", argv[1], e[i].name);
        unsigned pn;
        unsigned char *pf = slurp(path, &pn);
        struct png pg;
        if (!pf || png_decode(pf, pn, &pg, al, free)) { check(0, "its PNG decodes", e[i].name); free(pf); continue; }
        unsigned *out = malloc(e[i].w * e[i].h * 4);
        int ok = (unsigned)pg.w == e[i].w && (unsigned)pg.h == e[i].h && zpk_decode(f, &e[i], out) == 0;
        for (unsigned k = 0; ok && k < e[i].w * e[i].h; k++) {
            const unsigned char *s = pg.rgba + 4 * k;
            unsigned a = s[3], v = a << 24 | mul8(s[0], a) << 16 | mul8(s[1], a) << 8 | mul8(s[2], a);
            ok = out[k] == v;
        }
        check(ok, "its pixels are the PNG's, premultiplied", e[i].name);
        px += e[i].w * e[i].h;
        free(out);
        free(pg.rgba);
        free(pf);
    }
    /* every 1x picture is in the pack */
    const char *sub[3] = { "", "icons/16/", "icons/32/" };
    for (int s = 0; s < 3; s++) {
        snprintf(path, sizeof path, "%s/%s", argv[1], sub[s]);
        DIR *d = opendir(path);
        struct dirent *de;
        while (d && (de = readdir(d))) {
            size_t l = strlen(de->d_name);
            if (l < 5 || strcmp(de->d_name + l - 4, ".png"))
                continue;
            char nm[128];
            snprintf(nm, sizeof nm, "%s%.*s", sub[s], (int)(l - 4), de->d_name);
            int found = 0;
            for (int i = 0; i < cnt; i++)
                found |= !strcmp(e[i].name, nm);
            check(found, "in the pack", nm);
        }
        if (d) closedir(d);
    }
    /* mutations: refused, or decoded inside the picture (ASan watches every write) */
    int muts = argc > 2 ? atoi(argv[2]) : 3000, refused = 0;
    srand(7);
    unsigned char *m = malloc(n);
    for (int t = 0; t < muts; t++) {
        memcpy(m, f, n);
        for (int k = 1 + rand() % 4; k; k--)
            m[rand() % n] ^= (unsigned char)(1 + rand() % 255);
        unsigned mn = rand() % 8 ? n : (unsigned)(rand() % n);
        unsigned char *mc = malloc(mn ? mn : 1);
        memcpy(mc, m, mn);
        static struct zpk_ent me[512];
        unsigned h2;
        int c2 = zpk_index(mc, mn, me, 512, &h2);
        if (c2 < 0) { refused++; free(mc); continue; }
        for (int i = 0; i < c2; i++) {
            unsigned *out = malloc(me[i].w * me[i].h * 4);
            refused += zpk_decode(mc, &me[i], out) < 0;
            free(out);
        }
        free(mc);
    }
    free(m);
    free(f);
    free(th);
    printf("%s %s: %d pictures (%ld pixels) equal their PNGs, %d of %d checks; %d mutations (%d refusals)\n",
           fails ? "FAIL" : "PASS", argv[1], cnt, px, checks - fails, checks, muts, refused);
    return fails != 0;
}
