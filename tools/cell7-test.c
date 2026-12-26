/* SPDX-License-Identifier: GPL-2.0-only */
/* Host test of the terminal windows' 7 x 7 text (display/server/cell7.c, DESIGN D133): random runs, places, clips and
 * attributes against a model that sets each pixel from the font file; damaged files refused. usage: cell7-test FONT */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef short s16;
#define CELL7_HOST
#define W32(p, v) do { u32 v_ = (v); u8 *p_ = (p); p_[0] = (u8)(v_ >> 24); p_[1] = (u8)(v_ >> 16); p_[2] = (u8)(v_ >> 8); p_[3] = (u8)v_; } while (0)
struct rect { s16 x0, y0, x1, y1; };
struct bm { u8 px[64][700]; };
#include "../display/proto.h"
#include "../display/screenfile.h"
static int rtg;
static u32 nglyphs;
static char setting[24] = "auto";
static u8 *file; static u32 flen; static int reads;
int dpy_screenfile(const char *p, struct dpyscreen *s, const char *w) { (void)p; (void)w; strcpy(s->cfont, setting); return 0; }
char *zslurp(const char *path, u32 max, u32 *n)
{
    reads++;
    if (!strstr(path, "/microknight7.zcf") || flen > max) return 0;
    u8 *d = malloc(flen); memcpy(d, file, flen); *n = flen; return (char *)d;
}
static u32 next_cp(const u8 *s, u32 n, u32 *i)      /* well-formed UTF-8 only */
{
    u32 c = s[(*i)++]; (void)n;
    if (c < 0x80) return c;
    int k = c < 0xE0 ? 1 : 2;
    c &= k == 1 ? 31 : 15;
    while (k--) c = c << 6 | (s[(*i)++] & 63);
    return c;
}
static void bm_mask(struct bm *b, int bx0, int y0, int rows, const u8 *mask, int ms, int x0, int x1, int fg, int bg)
{
    if (x0 < 0) x0 = 0;
    if (x1 > 700) x1 = 700;
    if (x0 >= x1) return;
    if (x0 < bx0 * 8 || x1 > (bx0 + ms) * 8) { printf("FAIL outside the mask\n"); exit(1); }
    for (int y = 0; y < rows; y++)
        for (int x = x0; x < x1; x++)
            b->px[y0 + y][x] = (u8)(mask[y * ms + (x >> 3) - bx0] >> (7 - (x & 7)) & 1 ? fg : bg);
}
#include "../display/server/cell7.c"
static int bad;
static void ck(int ok, const char *w) { printf("%s %s\n", ok ? "PASS" : "FAIL", w); bad |= !ok; }
int main(int argc, char **argv)
{
    FILE *f = fopen(argc > 1 ? argv[1] : "", "rb");
    if (!f) return 2;
    file = malloc(100000); flen = (u32)fread(file, 1, 100000, f); fclose(f);
    strcpy(setting, "zenix-8x8"); ck(!cell_load() && !cell_on(), "console-font zenix-8x8: the terminals 8 x 8");
    strcpy(setting, "none"); ck(!cell_load(), "none: 8 x 8");
    strcpy(setting, "auto"); rtg = 1; ck(!cell_load() && !reads, "a card: 8 x 8, no file read"); rtg = 0;
    int took = 0, tried = 0;
    for (u32 cut = 0; cut < flen; cut += 97) { took += cell_ok(file, cut); tried++; }
    static const u16 at[] = { 0, 5, 8, 9, 10, 12, 13, 16, 18, 19 };
    for (u32 i = 0; i < sizeof at / sizeof *at; i++) { file[at[i]] ^= 0x41; took += cell_ok(file, flen); tried++; file[at[i]] ^= 0x41; }
    file[32] = 255; took += cell_ok(file, flen); file[32] = 1; tried++;
    file[flen - 3] |= 1; took += cell_ok(file, flen); file[flen - 3] &= 0xFE; tried++;
    printf("%d damaged files\n", tried); ck(!took, "every damaged file refused");
    ck(cell_load() && cell_on() && reads == 1 && cell_load() && reads == 1, "auto: loaded, once");
    static const u32 some[] = { 0xE5, 0xF6, 0x2500, 0x2502, 0x2588, 0x2022, 0x20AC, 0x3042, 0xFFFD, 0x7F, 0x90 };
    static struct bm a, m;
    srand(7);
    int fails = 0;
    for (int t = 0; t < 60000 && !fails; t++) {
        u8 s[800]; u32 n = 0; int nc = rand() % (t % 9 ? 95 : 200), x = rand() % 760 - 60, y = rand() % 50;
        u32 cps[200];
        for (int i = 0; i < nc; i++) {
            u32 c = cps[i] = rand() % 5 ? 32 + (u32)rand() % 95 : some[(u32)rand() % 11];
            if (c < 0x80) s[n++] = (u8)c;
            else if (c < 0x800) { s[n++] = (u8)(0xC0 | c >> 6); s[n++] = (u8)(0x80 | (c & 63)); }
            else { s[n++] = (u8)(0xE0 | c >> 12); s[n++] = (u8)(0x80 | (c >> 6 & 63)); s[n++] = (u8)(0x80 | (c & 63)); }
        }
        struct rect c = { (s16)(rand() % 300), (s16)(rand() % 30), (s16)(300 + rand() % 400), (s16)(30 + rand() % 30) };
        if (rand() % 3 == 0) c = (struct rect){ 0, 0, 700, 64 };
        int fg = rand() & 15, bg = rand() & 15, at7 = rand() & 7;
        memset(&a, 0xEE, sizeof a); memset(&m, 0xEE, sizeof m);
        cell_run(&a, x, y, s, n, fg, bg, at7, &c);
        const u8 *gl = file + 544 + 256 * c16(file + 12);
        for (int i = 0; i < nc; i++)
            for (int r = 0; r < 7; r++)
                for (int k = 0; k < 7; k++) {
                    int px = x + 7 * i + k, py = y + r;
                    if (px < c.x0 || px >= c.x1 || py < c.y0 || py >= c.y1) continue;
                    u8 g = gl[8 * cell_no(file, cps[i]) + (u32)r];
                    int on = g >> (7 - k) & 1;
                    if ((at7 & TA_BOLD) && k) on |= g >> (8 - k) & 1;
                    if ((at7 & TA_UNDER) && r == 6) on = 1;
                    if (at7 & TA_INV) on = !on;
                    m.px[py][px] = (u8)(on ? fg : bg);
                }
        fails += memcmp(&a, &m, sizeof a) != 0;
    }
    ck(!fails, "60000 random runs: every pixel as the font file's, none outside the clip");
    return bad;
}
