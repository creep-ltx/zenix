/* SPDX-License-Identifier: GPL-2.0-only */
/* The manifest parser's check that no path is listed twice, and zf_find_ent (user/zpkgfmt.c; audit 2026-12-24
 * userland-11): right answers, and the work counted. The file is built with -Dstrcmp=zt_strcmp, so every compare
 * the parser makes is counted here: a manifest of 2,000 entries took 2 million of them and `zpkg -Q` 91 s on a stock
 * A1200; it may take 80,000 now, and a lookup 16.
 *   tools/host/zpkg-test.sh manifest */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include "../../user/zpkgfmt.h"

static unsigned long ncmp;
int zt_strcmp(const char *a, const char *b)
{
    ncmp++;
    while (*a && *a == *b) a++, b++;
    return (unsigned char)*a - (unsigned char)*b;
}
static char said[200];
void zf_say(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vsnprintf(said, sizeof said, fmt, ap); va_end(ap); }
static int fails;
#define CHECK(c, ...) do { if (c) printf("PASS "); else { printf("FAIL "); fails++; } printf(__VA_ARGS__); printf("\n"); } while (0)
#define SHA "0000000000000000000000000000000000000000000000000000000000000000"

/* a manifest of n files; path number `twice` (if >= 0) is listed again at the end; rev: the paths in falling order */
static char *make(int n, int twice, int rev, unsigned *len)
{
    char *t = malloc((size_t)(n + 2) * 140 + 100), *p = t;
    p += sprintf(p, "zpkg 1\nname big\nversion 2026122401 0.1\n");
    for (int i = 0; i < n; i++)
        p += sprintf(p, "f 644 0 0 " SHA " 1 /usr/share/zenith/themes/file-%05d.png\n", rev ? n - 1 - i : i);
    if (twice >= 0) p += sprintf(p, "l target /usr/share/zenith/themes/file-%05d.png\n", twice);
    *len = (unsigned)(p - t);
    return t;
}

int main(void)
{
    struct zf_pkg k;
    unsigned len;
    char *t = make(2000, -1, 0, &len);
    ncmp = 0;
    int r = zf_manifest_parse(&k, t, len, "big");
    unsigned long parse = ncmp;
    CHECK(r == 0 && k.nent == 2000, "2,000 entries parse (%d, %d entries) %s", r, k.nent, said);
    if (r) return 1;
    CHECK(parse < 80000, "... with %lu compares (2,000,000 before; at most 80,000)", parse);
    CHECK(!strcmp(k.ent[0].path, "/usr/share/zenith/themes/file-00000.png") &&
          !strcmp(k.ent[1999].path, "/usr/share/zenith/themes/file-01999.png"), "the entries keep the file's order");
    int ok = 1;
    ncmp = 0;
    for (int i = 0; i < 2000; i += 7) {
        char p[100];
        snprintf(p, sizeof p, "/usr/share/zenith/themes/file-%05d.png", i);
        struct zf_ent *e = zf_find_ent(&k, p);
        ok &= e == &k.ent[i];
    }
    CHECK(ok, "zf_find_ent finds every entry asked for");
    CHECK(ncmp <= 286 * 16ul, "... in %lu compares for 286 lookups (at most 16 each)", ncmp);
    CHECK(!zf_find_ent(&k, "/usr/share/zenith") && !zf_find_ent(&k, "/zzz") && !zf_find_ent(&k, "") && !zf_find_ent(0, "/x"),
          "a path that is not there, before the first, after the last, no package: none");
    zf_pkg_free(&k);
    t = make(2000, -1, 1, &len);
    r = zf_manifest_parse(&k, t, len, "rev");
    CHECK(r == 0 && zf_find_ent(&k, "/usr/share/zenith/themes/file-00000.png") == &k.ent[1999], "paths in falling order: parsed and found");
    zf_pkg_free(&k);
    static const int at[] = { 0, 1, 999, 1998, 1999 };
    for (unsigned i = 0; i < sizeof at / sizeof *at; i++) {
        t = make(2000, at[i], i & 1, &len);
        said[0] = 0;
        r = zf_manifest_parse(&k, t, len, "dup");
        CHECK(r < 0 && strstr(said, "is listed twice") != 0, "path %d listed twice: refused (%s)", at[i], said);
        zf_pkg_free(&k);
    }
    t = make(1, -1, 0, &len);
    r = zf_manifest_parse(&k, t, len, "one");
    CHECK(r == 0 && zf_find_ent(&k, "/usr/share/zenith/themes/file-00000.png") == &k.ent[0], "one entry");
    zf_pkg_free(&k);
    t = make(0, -1, 0, &len);
    r = zf_manifest_parse(&k, t, len, "none");
    CHECK(r == 0 && !zf_find_ent(&k, "/x"), "no entries");
    zf_pkg_free(&k);
    printf("zpkg-manifest-test: %s\n", fails ? "FAILED" : "all passed");
    return fails != 0;
}
