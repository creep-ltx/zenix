// SPDX-License-Identifier: GPL-2.0-only
/* (from the desktop audit of 2026-12-24) libFuzzer harness for display/ttf/ttf.c (the reader PDFs' and web pages' embedded fonts reach) */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "ttf.h"
static unsigned short work[TTF_WORK / 2];
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    if (n < 4 || n > TTF_MAXFILE) return 0;
    unsigned sel = d[0] | d[1] << 8;
    uint8_t *f = malloc(n - 2);          /* exact size: ASan sees a read past the file */
    memcpy(f, d + 2, n - 2);
    struct ttf t;
    if (!ttf_open(&t, f, (unsigned)n - 2)) {
        static struct ttf_pic p; static struct ttf_grey g;
        int em = 64 * (4 + sel % 60), h = 8 + sel % 56;
        for (unsigned cp = 32; cp < 127; cp += 7) {
            unsigned gi = ttf_index(&t, cp);
            int a, b, c, e;
            ttf_hmetrics(&t, gi, &a, &b); ttf_box(&t, gi, &a, &b, &c, &e);
            ttf_glyph(&t, gi, em, em, h, h * 3 / 4, work, &p);
        }
        for (unsigned gi = 0; gi < t.nglyphs && gi < 24; gi++) {
            ttf_slant = gi & 1 ? TTF_ITALIC : 0;
            ttf_glyph(&t, gi, em, em * 2 > 15360 ? 15360 : em * 2, h, h / 2, work, &p);
            ttf_grey(&t, gi, em, em, h, h * 3 / 4, work, &g);
        }
        ttf_index(&t, 0x20AC); ttf_index(&t, 0x1F600); ttf_index(&t, 0xFFFF);
    }
    free(f);
    return 0;
}
