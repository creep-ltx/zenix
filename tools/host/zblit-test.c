/* SPDX-License-Identifier: GPL-2.0-only */
/* user/zine/bblit.h (D57 22.6) against the bit by bit way: random places, widths, minterms; the buffers are exactly as long
 * as the bits, so that the sanitizers see a byte read or written beyond them. Run by tools/host/zine-test.sh */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef uint32_t u32; typedef int32_t s32;
static u32 rl(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static void wl(u8 *p, u32 v) { p[0] = (u8)(v >> 24), p[1] = (u8)(v >> 16), p[2] = (u8)(v >> 8), p[3] = (u8)v; }
#define BB_LONG(p) rl(p)
#define BB_PUT(p, v) wl(p, v)
#include "../../user/zine/bblit.h"
static int bit(const u8 *p, s32 x) { return p[x >> 3] >> (7 - (x & 7)) & 1; }
int main(void)
{
    srand(57);
    for (int i = 0; i < 400000; i++) {
        s32 w = 1 + rand() % (i & 1 ? 40 : 400), dx = rand() % 70, sx = rand() % 70;
        u32 mt = i % 3 ? (u32)rand() & 0xF0 : 0xC0, dn = (u32)(dx + w + 7) / 8, sn = (u32)(sx + w + 7) / 8;
        int kind = rand() % 8;                  /* 0, 1: a constant source */
        u8 *d = malloc(dn), *e = malloc(dn), *s = malloc(sn);
        for (u32 k = 0; k < dn; k++) d[k] = e[k] = (u8)rand();
        for (u32 k = 0; k < sn; k++) s[k] = (u8)rand();
        for (s32 x = 0; x < w; x++) {
            int b = kind < 2 ? kind : bit(s, sx + x), c = bit(e, dx + x), v = mt >> (4 + 2 * b + c) & 1;
            u8 m = (u8)(0x80 >> ((dx + x) & 7)), *q = e + ((dx + x) >> 3);
            *q = (u8)(v ? *q | m : *q & ~m);
        }
        struct bb_mt m = bb_minterm(mt);
        bb_row(d, dx, kind < 2 ? 0 : s, sx, w, kind == 1 ? ~0u : 0, &m);
        if (memcmp(d, e, dn)) {
            printf("FAIL zblit: w %d dx %d sx %d minterm %02x kind %d\n", w, dx, sx, mt, kind);
            return 1;
        }
        free(d), free(e), free(s);
    }
    printf("PASS zblit: 400000 rows as bit by bit\n");
    return 0;
}
