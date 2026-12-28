/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-files' reader of Amiga icons' colour pictures (display/zfiles/amicon.c) on the PC, for tools/img-host-test.sh:
 * amicontest FILE.info: "w h" and the pixels in hex; amicontest fuzz FILE N: N damaged copies (under the sanitizers);
 * amicontest fit: the averaging. */
#include "amicon.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv)
{
    static u8 f[1 << 16];
    u32 w = 0, h = 0;
    if (argc == 2 && !strcmp(argv[1], "fit")) {
        u32 a[4] = { 0xFF000000, 0xFFFFFFFF, 0, 0xFF80FF00 }, o[1];
        amicon_fit(a, 2, 2, o, 1, 1);
        printf("%08x", o[0]);           /* 3 of 4 seen: alpha BF, red (0 + 255 + 128) / 4, ... */
        amicon_fit(a, 2, 2, a, 2, 2);
        printf(" %08x %08x\n", a[2], a[3]);
        return 0;
    }
    FILE *fp = fopen(argv[argc > 3 ? 2 : 1], "rb");
    u32 n = fp ? (u32)fread(f, 1, sizeof f, fp) : 0;
    if (argc > 3) {
        srand(1);
        int seen = 0;
        for (int i = 0; i < atoi(argv[3]); i++) {
            u32 m = i & 1 ? n : (u32)rand() % (n + 1);
            u8 *g = malloc(m ? m : 1);  /* (its exact size: a read past it is seen) */
            memcpy(g, f, m);
            for (int k = rand() % 6; k-- && m;)
                g[(u32)rand() % m] = (u8)rand();
            u32 *p = amicon(g, m, &w, &h, malloc, free);
            seen += p != 0;
            free(p), free(g);
        }
        printf("fuzz %d decoded\n", seen);
        return !seen;
    }
    u32 *p = amicon(f, n, &w, &h, malloc, free);
    if (!p)
        return puts("none"), 1;
    printf("%u %u", w, h);
    for (u32 i = 0; i < w * h; i++)
        printf(" %08x", p[i]);
    puts("");
    return 0;
}
