/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's part loader on the PC (DESIGN D120, docs/d120-js-module.md 3.1): display/lib/zpart.c built
 * natively against ZPT1 files written here: a good part (its own and the program's relocations, a BSS, relocations
 * past one 4 KB read), the wrong hash, a damaged header, a bad relocation, a truncated file, a file over the limit,
 * and zpart_mem's figure. usage: zpart-test DIR */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zpart.h"

static int told;
static void tell(const char *path, void *at, unsigned long mem, unsigned long entry) { told += path && at && mem > entry; }

static int fails, checks;
static void check(int ok, const char *what)
{
    checks++;
    if (!ok) { fails++; printf("FAIL %s\n", what); }
}
static void be(unsigned char *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

static char tab0, tab1, tab2;
static char *const tab[3] = { &tab0, &tab1, &tab2 };
static const unsigned long tn = 3, th = 0x12345678;

/* a part: image of nw words (word i = i * 16), own relocs at words 1.., nown of them; program relocs at the words after,
 * index i % 3 */
static unsigned long write_part(const char *path, unsigned nw, unsigned nown, unsigned nimp, uint32_t hash,
                                uint32_t bss, int damage, long cut)
{
    unsigned long len = 32 + 4ul * nw + 4ul * nown + 8ul * nimp;
    unsigned char *f = calloc(1, len);
    memcpy(f, "ZPT1", 4);
    be(f + 4, 4 * nw); be(f + 8, 4 * nw + bss); be(f + 12, 4); be(f + 16, nown); be(f + 20, nimp);
    be(f + 24, (uint32_t)tn); be(f + 28, hash);
    for (unsigned i = 0; i < nw; i++) {     /* (the image in the CPU's order, as the loader adds to it: big-endian on the 68k) */
        uint32_t v = i * 16;
        memcpy(f + 32 + 4 * i, &v, 4);
    }
    unsigned char *r = f + 32 + 4 * nw;
    for (unsigned i = 0; i < nown; i++, r += 4) be(r, 4 * (1 + i));
    for (unsigned i = 0; i < nimp; i++, r += 8) { be(r, 4 * (1 + nown + i)); be(r + 4, i % 3); }
    if (damage == 1) be(f + 8, 2);                          /* mem below the image */
    if (damage == 2) be(f + 32 + 4 * nw, 4 * nw);           /* an own relocation past the image */
    if (damage == 3 && nimp) be(f + len - 4, 7);            /* an index past the table */
    FILE *o = fopen(path, "wb");
    fwrite(f, 1, cut ? (size_t)cut : len, o);
    fclose(o);
    free(f);
    return len;
}

int main(int argc, char **argv)
{
    if (argc != 2) { fprintf(stderr, "usage: zpart-test DIR\n"); return 2; }
    char p[400];
    snprintf(p, sizeof p, "%s/part", argv[1]);
    struct zpart_imports imp = { &tn, &th, tab, 0 };
    const char *why;
    /* good: 3000 words, 1200 own relocations (4.8 KB: two reads), 1500 of the program's (12 KB: three reads) */
    write_part(p, 3000, 1200, 1500, th, 400, 0, 0);
    check(zpart_mem(p, &imp, &why) == 12400 && !why, "zpart_mem gives image + BSS");
    unsigned char *e = zpart_load(p, &imp, &why);
    check(e && !why, "a good part loads");
    if (e) {
        uint32_t *w = (uint32_t *)(void *)(e - 4), base = (uint32_t)(uintptr_t)(e - 4);
        int ok = w[0] == 0;
        for (unsigned i = 0; i < 1200; i++) ok &= w[1 + i] == (1 + i) * 16 + base;
        for (unsigned i = 0; i < 1500; i++)
            ok &= w[1201 + i] == (1201 + i) * 16 + (uint32_t)(uintptr_t)tab[i % 3];
        for (unsigned i = 2701; i < 3000; i++) ok &= w[i] == i * 16;
        check(ok, "every relocation applied once, the rest untouched");
        unsigned char *z = (unsigned char *)w + 12000, all0 = 1;
        for (int i = 0; i < 400; i++) all0 &= z[i] == 0;
        check(all0, "the BSS is cleared");
        free(e - 4);                    /* (the program never gives a part back; the test does) */
    }
    write_part(p, 16, 2, 2, th ^ 1, 0, 0, 0);
    check(!zpart_load(p, &imp, &why) && why && strstr(why, "another build"), "another hash refused");
    check(!zpart_mem(p, &imp, &why) && why && strstr(why, "another build"), "zpart_mem refuses it too");
    write_part(p, 16, 2, 2, th, 0, 1, 0);
    check(!zpart_load(p, &imp, &why) && why && strstr(why, "header"), "a damaged header refused");
    write_part(p, 16, 2, 2, th, 0, 2, 0);
    check(!zpart_load(p, &imp, &why) && why && strstr(why, "relocation"), "an own relocation outside refused");
    write_part(p, 16, 2, 2, th, 0, 3, 0);
    check(!zpart_load(p, &imp, &why) && why && strstr(why, "relocation"), "an index past the table refused");
    unsigned long len = write_part(p, 16, 2, 2, th, 0, 0, 0);
    write_part(p, 16, 2, 2, th, 0, 0, (long)len - 5);
    check(!zpart_load(p, &imp, &why) && why, "a truncated file refused");
    write_part(p, 1000, 0, 0, th, 0, 0, 0);
    imp.max = 2000;
    check(!zpart_load(p, &imp, &why) && why && strstr(why, "size"), "a file over the limit refused");
    imp.max = 0;
    e = zpart_load(p, &imp, &why);
    check(e != 0, "the same file under the default limit loads");
    if (e) free(e - 4);
    snprintf(p, sizeof p, "%s/none", argv[1]);
    check(!zpart_load(p, &imp, &why) && why && strstr(why, "cannot be read"), "a missing file said");
    zpart_log = tell;
    for (int i = 0; i < 20; i++) {      /* (D127) loaded and unloaded: ASan sees a leak or a use after */
        write_part(p, 1000, 10, 9, (uint32_t)th, 40, 0, 0);
        e = zpart_load(p, &imp, &why);
        if (!e || e[0] != e[0]) break;
        zpart_unload(e);
        zpart_unload(e);                /* (a second time: nothing) */
    }
    zpart_unload(&told);
    check(told == 20, "20 loads told and given back");
    printf("zpart-test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
