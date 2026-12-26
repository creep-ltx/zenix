/* SPDX-License-Identifier: GPL-2.0-only */
/* Host test of the console's 7 x 7 drawing (kernel/row7.c, DESIGN D133) against a plain model that sets each pixel from
 * the cells: random rows, attributes, colours, spans, cursors, wide and high cells, 1 to 4 planes, live rows and
 * scrollback lines; the bytes outside the row stay as they were. Build and run: tools/row7-test.sh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../kernel/kernel.h"
#define ROW7_HOST
#define W32(p, v) do { u32 v_ = (v); u8 *p_ = (p); p_[0] = (u8)(v_ >> 24); p_[1] = (u8)(v_ >> 16); p_[2] = (u8)(v_ >> 8); p_[3] = (u8)v_; } while (0)
#define W16(p, v) do { u32 v_ = (v); u8 *p_ = (p); p_[0] = (u8)(v_ >> 8); p_[1] = (u8)v_; } while (0)
int gfx_depth;
static u8 high[3][256][8];              /* part, the value's low byte */
const u8 *gfx_glyph(u32 v, int part) { return high[part][v & 255]; }
#include "../kernel/row7.c"

#define N 91
static u8 font[256][8];
static u8 ch[96] __attribute__((aligned(4))), at[96] __attribute__((aligned(4))), co[96] __attribute__((aligned(4))),
    hi[96] __attribute__((aligned(4)));
static u8 got[7 * 4 * STRIDE], want[7 * 4 * STRIDE];

static void setpix(int x, int y, u32 pen)
{
    for (int k = 0; k < gfx_depth; k++) {
        u8 *b = want + (y * gfx_depth + k) * STRIDE + x / 8, bit = (u8)(0x80 >> (x & 7));
        *b = (u8)((*b & ~bit) | ((pen >> k & 1) ? bit : 0));
    }
}
static u32 value(int back, int x)
{
    if (x < 0 || x >= N) return 0;
    return (back ? hi[x] != 0 : (at[x] & 8) != 0) ? (u32)hi[x] << 8 | ch[x] : ch[x];
}
static void model(int x0, int x1, int back, int eight, int cur)
{
    for (int x = x0 & ~7; x < N && x < ((x1 + 7) & ~7); x++) {
        u32 v = value(back, x), a = at[x], fg = co[x] & 15, bg = co[x] >> 4;
        const u8 *g = v < 256 ? font[v] : eight ? font[v == 0xFFFF ? ' ' : '?'] : v != 0xFFFF ? gfx_glyph(v, value(back, x + 1) == 0xFFFF) :
                      value(back, x - 1) > 255 && value(back, x - 1) != 0xFFFF ? gfx_glyph(value(back, x - 1), 2) : font[' '];
        int inv = (a & 1) ^ (x == cur), bold = (a & 4) != 0;
        if (gfx_depth == 1) fg = 1, bg = 0;
        else if (gfx_depth < 4) {
            if (fg > 7) bold = 1, fg = fg == 8 ? 7 : fg - 8;
            bg &= 7;
            if (gfx_depth == 2) { static const u8 m[8] = { 0, 1, 2, 1, 2, 1, 2, 3 }; fg = m[fg]; bg = m[bg]; }
        }
        u32 fg0 = fg, bg0 = bg;
        if (inv) {
            u32 t = fg; fg = bg; bg = t;
            if (fg == bg) fg = 0, bg = gfx_depth == 2 ? 3 : 7;
        }
        for (int y = 0; y < 7; y++) {
            for (int i = 0; i < 7; i++) {
                int on = g[y] >> (7 - i) & 1;
                if (bold && i > 0) on |= g[y] >> (8 - i) & 1;
                if ((a & 2) && y == 6) on = 1;
                setpix(7 * x + i, y, on ? fg : bg);
            }
            for (int i = 7; i < 10 && x == N - 1; i++)  /* the 3 pixels left over: its background, never the cursor */
                setpix(7 * x + i, y, x != cur ? bg : fg0 == bg0 && (a & 1) ? (gfx_depth == 2 ? 3 : gfx_depth == 1 ? 1 : 7) :
                                     (a & 1) ? fg0 : bg0);
        }
    }
}
int main(void)
{
    srand(1);
    for (int c = 0; c < 256; c++) for (int y = 0; y < 7; y++) {
        font[c][y] = c == ' ' ? 0 : (u8)(rand() & 0xFE);
        for (int p = 0; p < 3; p++) high[p][c][y] = (u8)(rand() & 0xFE);
    }
    long n = 0;
    for (int i = 0; i < 120000; i++) {
        gfx_depth = 1 + i % 4;
        int kind = rand() % 6, back = kind == 5, usehi = kind >= 4, eight = rand() % 8 == 0;
        for (int x = 0, a = 0, c = 7; x < 96; x++) {
            if (kind == 0 ? x == 0 : rand() % (kind == 1 ? 12 : 3) == 0) { a = rand() % 3 ? rand() & 1 : rand() & 7; c = rand() & 255; }
            ch[x] = rand() % 3 ? (u8)rand() : ' ';
            if (kind == 1 && x / 8 % 2) ch[x] = ' ';
            at[x] = back ? 0 : (u8)a; co[x] = (u8)c; hi[x] = back ? 0 : (u8)rand();
            if (usehi && rand() % 3 == 0) {
                hi[x] = (u8)(1 + rand() % 254); if (!back) at[x] |= 8;
                if (rand() % 3 == 0) { hi[x] = ch[x] = 0xFF; }
            }
        }
        int x0 = rand() % N, x1 = x0 + 1 + rand() % (N - x0), cur = back || rand() % 2 ? -1 : rand() % N;
        if (cur >= 0 && (cur < x0 || cur >= x1))        /* (the kernel's span always holds the cursor drawn) */
            cur = x0 + rand() % (x1 - x0);
        if (rand() % 3 == 0) {                          /* a key's echo: one or two cells */
            x1 = x0 + 1 + (x0 < N - 1 && rand() % 2);
            if (cur >= x1) cur = x1 - 1;
        }
        /* the row as the grid has it, bytes of anything around it, and anything in the span's cells: all of it must
         * come out as the model's, whatever part of a group the kernel draws */
        for (unsigned k = 0; k < sizeof want; k++) want[k] = (u8)rand();
        model(0, N, back, eight, -1);
        memcpy(got, want, sizeof got);
        for (int x = 7 * x0; x < 7 * x1 + (x1 == N ? 3 : 0); x++)
            for (int k = 0; k < 7 * gfx_depth; k++)
                got[k * STRIDE + x / 8] ^= (u8)(rand() & (0x80 >> (x & 7)));
        struct row7 r = { ch, at, co, usehi ? hi : 0, (const u8 (*)[8])font, N, (u8)back, (u8)eight };
        row7_draw(got, (u32)(gfx_depth * STRIDE), x0, x1, &r, cur);
        model(0, N, back, eight, cur);
        if (memcmp(got, want, sizeof got)) {
            unsigned k = 0; while (got[k] == want[k]) k++;
            printf("FAIL: round %d depth %d kind %d cells %d..%d cursor %d: byte %u is %02x, not %02x\n", i, gfx_depth, kind, x0, x1, cur, k, got[k], want[k]);
            return 1;
        }
        n += x1 - x0;
    }
    printf("ok:   120000 random rows (%ld cells) at 1 to 4 planes: every pixel the model's, nothing else touched\n", n);
    return 0;
}
