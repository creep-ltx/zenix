/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D133 (docs/d133-console-7x7.md 3): the console's text in 7 x 7 cells. Eight cells are 56 pixels, 7 bytes:
 * the unit drawn. A changed cell redraws its group from the console's grid, so the CPU never reads chip RAM. A file of
 * its own so that its host test (tools/row7-test.c) runs the kernel's code against a plain pixel model. */
#include "kernel.h"
#include "gfxpen.h"

#ifndef ROW7_HOST                       /* (the host test stores big-endian) */
#define W32(p, v) (*(u32 *)(p) = (v))
#define W16(p, v) (*(u16 *)(p) = (u16)(v))
#endif

#define A_UNDER 2
#define A_BOLD7 4
#define A_HIGH 8                        /* term.c's A_HI */
#define TAIL 0xFFFFu                    /* term.c's V_TAIL: the right half of a wide character */

static u32 val7(const struct row7 *r, int x)    /* cell x's value; outside the row 0 */
{
    if ((u32)x >= (u32)r->n)
        return 0;
    return r->hi && (r->back ? r->hi[x] : r->at[x] & A_HIGH) ? (u32)r->hi[x] << 8 | r->ch[x] : r->ch[x];
}

/* the glyph of a cell above 0xFF, term.c's udraw rules: in 8-bit mode '?' (a tail blank); a tail is its lead's right
 * half, or blank without one; a lead before a tail is the left half */
static __attribute__((noinline)) const u8 *high7(const struct row7 *r, int x, u32 v)
{
    if (v == TAIL) {
        u32 lead = val7(r, x - 1);
        return r->eight || lead < 256 || lead == TAIL ? r->font[' '] : gfx_glyph(lead, 2);
    }
    return r->eight ? r->font['?'] : gfx_glyph(v, val7(r, x + 1) == TAIL);
}

/* cells x0..x1-1 drawn at p (the row's first byte), ls bytes a display line, by their groups of 8 cells (the row's
 * other cells are on the screen as the grid has them, so one or two cells draw only their half of a group); cur: the
 * column drawn inverse (the cursor), or -1. A group in one colour without bold or underline takes its masks once; in
 * others each cell has its own. A line of the group is two halves of 28 bits, stored as a long, a word and a byte a
 * plane: (glyphs & m) ^ n, m set where the foreground and background bits differ, n where the background's is. The
 * last group is what is left of the row: 3 cells and the 3 pixels after them, in the last cell's background. */
/* (O2 without threaded jumps: gcc made copies of the loop, 300 bytes; without ivopts: it made a multiply) */
__attribute__((optimize("O2", "no-thread-jumps", "no-ivopts"))) void row7_draw(u8 *p, u32 ls, int x0, int x1, const struct row7 *r, int cur)
{
    int depth = gfx_depth, j0 = 0, j1 = 8;
    if (x1 > r->n)
        x1 = r->n;
    if (x0 >> 3 == (x1 - 1) >> 3 && (x0 | 7) < r->n) {  /* a key's echo: the half of a group that changes (the long */
        if (((x1 - 1) & 7) < 4)                         /* holds cells 0-3 and some of 4, the rest 5-7 and some of 4) */
            j1 = 5;
        else if ((x0 & 7) > 4)
            j0 = 4;
    }
    x0 &= ~7;
    p += x0 - (x0 >> 3);
    for (int x = x0; x < x1; x += 8, p += 7) {
        const u8 *g[8];
        u8 fat[8][8];
        u32 m[4][2], n[4][2];                   /* a plane's masks: the group's first 32 pixels, its last 24 */
        const u32 *a4 = (const u32 *)(r->at + x), *c4 = (const u32 *)(r->co + x);
        int left = r->n - x, last = left < 8 ? left - 1 : 7;
        u32 fg = 7, bg = 0, a = r->at[x], c = r->co[x], blank = 0;
        int same = last == 7 && (u32)(cur - x) >= 8 && a4[0] == a4[1] && c4[0] == c4[1] &&
                   !((a4[0] ^ (a4[0] >> 8)) & 0xFFFFFF) && !((c4[0] ^ (c4[0] >> 8)) & 0xFFFFFF) &&
                   !(a & A_HIGH) && !(r->back && r->hi);
        if (same) {
            if (depth > 1)
                a = pens(a, c, &fg, &bg);
            else if (a & 1)
                fg = 0, bg = 7;
            same = !(a & (A_UNDER | A_BOLD7));
        }
        if (same) {
            j0 = 0, j1 = 8;
            const u32 *s = (const u32 *)(r->ch + x);
            blank = s[0] == 0x20202020u && s[1] == 0x20202020u;
            const u8 *t = r->ch + x;
            const u8 (*f)[8] = r->font;
            for (int j = 0; j < 8; j++)
                g[j] = f[t[j]];
            for (int k = 0; k < depth; k++) {
                m[k][0] = m[k][1] = ((fg ^ bg) >> k & 1) ? ~0u : 0;
                n[k][0] = n[k][1] = (bg >> k & 1) ? ~0u : 0;
            }
        } else {
            memset(m, 0, sizeof m);
            memset(n, 0, sizeof n);
            for (int j = j0; j < j1; j++) {
                int i = x + (j < last ? j : last);
                a = r->at[i];
                c = r->co[i];
                if (i == cur && j <= last)
                    a ^= 1;
                fg = 7, bg = 0;
                if (depth > 1)
                    a = pens(a, c, &fg, &bg);
                else if (a & 1)
                    fg = 0, bg = 7;
                u32 v = val7(r, i);
                const u8 *q = j > last ? r->font[' '] : v < 256 ? r->font[v] : high7(r, i, v);
                if (j <= last && (a & (A_UNDER | A_BOLD7))) {
                    for (int y = 0; y < 7; y++) {
                        u32 b = q[y];
                        if (a & A_BOLD7)
                            b |= b >> 1;
                        fat[j][y] = (u8)(b & 0xFE);
                    }
                    if (a & A_UNDER)
                        fat[j][6] = 0xFE;
                    q = fat[j];
                }
                g[j] = q;
                int sh = 25 - 7 * j;                    /* the cell's 7 bits in the first long, and in the last 24 */
                u32 w0 = sh >= 0 ? 0x7Fu << sh : 0x7Fu >> -sh, w1 = j > 3 ? 0x7Fu << (49 - 7 * j) : 0;
                for (int k = 0; k < depth; k++) {
                    if ((fg ^ bg) >> k & 1)
                        m[k][0] |= w0, m[k][1] |= w1;
                    if (bg >> k & 1)
                        n[k][0] |= w0, n[k][1] |= w1;
                }
            }
        }
        u8 *q = p;
        for (int y = 0; y < 7; y++, q += ls) {
            u32 v = 0, w = 0;
            if (!blank) {                               /* (a glyph's pixels are bits 7-1) */
                if (!j0)
                    v = (((u32)g[0][y] << 7 | g[1][y]) << 7 | g[2][y]) << 7 | g[3][y];
                w = (u32)g[4][y] << 21;
                if (j1 == 8)
                    w |= ((u32)g[5][y] << 7 | g[6][y]) << 7 | g[7][y];
                v = v << 3 | w >> 25;
                w >>= 1;
            }
            u8 *d = q;
            if (last == 7) {
                if (!j0)
                    for (int k = 0; k < depth; k++, d += STRIDE)
                        W32(d, (v & m[k][0]) ^ n[k][0]);
                if (j1 == 8) {
                    d = q + 4;
                    for (int k = 0; k < depth; k++, d += STRIDE) {
                        u32 e = (w & m[k][1]) ^ n[k][1];
                        W16(d, e >> 8);
                        d[2] = (u8)e;
                    }
                }
            } else                                      /* (3 cells: 24 bits) */
                for (int k = 0; k < depth; k++, d += STRIDE) {
                    u32 e = (v & m[k][0]) ^ n[k][0];
                    W16(d, e >> 16);
                    d[2] = (u8)(e >> 8);
                }
        }
    }
}
