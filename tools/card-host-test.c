/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D65 (docs/d65-native-rtg.md 16): the PC's test of the consoles on a card (card/con.c, every driver's) against
 * a pixel model, with a pretend driver whose picture is a buffer with guard bytes around it, and of the Picasso II
 * driver's mode arithmetic (card/cirrus.c's CRTC words and clock search) against values worked out by hand from
 * cirrusfb's formulas. tools/card-host-test.sh builds it with AddressSanitizer. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../card/con.h"

static int bad, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { bad++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- the pretend driver ---- */
#define PW 800
#define PH 600
#define GUARD 64
static u8 *mem, *pic;                   /* the picture, GUARD bytes of 0xA5 before and after */
static u16 pal[16];
static int syncs;
int drv_consize(int *w, int *h) { if (!*w) *w = PW, *h = PH; return *w <= PW && *h <= PH ? 0 : -EINVAL; }
int drv_conpic(int w, int h, struct conpic *out) { out->base = pic; out->bpr = PW; out->w = (u16)w; out->h = (u16)h; return 0; }
void drv_conpal(const u16 *p) { memcpy(pal, p, sizeof pal); }
void drv_fill(int x, int y, int w, int h, u32 pen)
{
    for (int r = 0; r < h; r++)
        memset(pic + (y + r) * PW + x, (int)pen, (size_t)w);
}
void drv_copy(int sx, int sy, int dx, int dy, int w, int h)
{
    for (int r = 0; r < h; r++) {
        int rr = dy < sy ? r : h - 1 - r;
        memmove(pic + (dy + rr) * PW + dx, pic + (sy + rr) * PW + sx, (size_t)w);
    }
}
void drv_sync(void) { syncs++; }

/* ---- the kernel's side ---- */
static u8 gl[256][8];
static const u8 *glyph(u32 v, int part) { return gl[(v + (u32)part) & 255]; }
static const u16 palette[16] = { 0x000, 0xC22, 0x2B2, 0xBB2, 0x45E, 0xB3B, 0x2BB, 0xBBB, 0x666, 0xF66, 0x6F6, 0xFF6, 0x88F, 0xF7F, 0x6FF, 0xFFF };
static const u16 cga[16] = { 0x000, 0xA00, 0x0A0, 0xA50, 0x00A, 0xA0A, 0x0AA, 0xAAA, 0x555, 0xF55, 0x5F5, 0xFF5, 0x55F, 0xF5F, 0x5FF, 0xFFF };
static u32 now(void) { return 0; }
static void lg(const char *f, ...) { (void)f; }
static struct cardenv env;

/* ---- the model: what a cell must look like (gfx.c's rules at 16 colours) ---- */
static u8 model[PH][PW];
static void model_cell(int row, int col, u32 v, int part, u32 at, u32 co)
{
    u32 fg = co & 15, bg = co >> 4;
    if (at & 1) {
        u32 t = fg;
        if (fg == bg) t = 7, bg = 0;
        fg = bg, bg = t;
    }
    const u8 *g = glyph(v, part);
    for (int y = 0; y < 8; y++) {
        u32 b = g[y];
        if (at & 4) b |= b >> 1;
        if ((at & 2) && y == 7) b = 0xFF;
        for (int x = 0; x < 8; x++)
            model[row * 8 + y][col * 8 + x] = (u8)((b >> (7 - x) & 1) ? fg : bg);
    }
}
static int same(void)
{
    for (int y = 0; y < PH; y++)
        if (memcmp(model[y], pic + y * PW, PW))
            return 0;
    return 1;
}
static int guards(void)
{
    for (int i = 0; i < GUARD; i++)
        if (mem[i] != 0xA5 || mem[GUARD + PW * PH + i] != 0xA5)
            return 0;
    return 1;
}

/* ---- the Picasso II's arithmetic (card/cirrus.c) ---- */
struct timing { u16 w, h, hfp, hs, hbp, vfp, vs, vbp; u32 khz; u8 pol; };
void cl_crtc(const struct timing *t, u32 pitch, u8 *out);
void cl_clock(long freq, int *nom, int *den, int *div);

int main(void)
{
    mem = malloc(PW * PH + 2 * GUARD);
    memset(mem, 0xA5, PW * PH + 2 * GUARD);
    pic = mem + GUARD;
    srand(65);
    for (int i = 0; i < 256; i++)
        for (int y = 0; y < 8; y++)
            gl[i][y] = (u8)rand();
    env.layout = CARD_LAYOUT;
    env.hr_time = now;
    env.eclock_hz = 709379;
    env.log = lg;
    env.glyph = glyph;
    env.palette = palette;
    env.cga = cga;
    cenv = &env;
    int cols, rows;
    CHECK(con_geom(0, 0, &cols, &rows) == 0 && cols == 100 && rows == 75, "geometry of the default 800 x 600: %d x %d", cols, rows);
    CHECK(con_geom(1000, 600, &cols, &rows) == -EINVAL, "a picture wider than the pretend card refused");
    CHECK(con_set(0, 0, &cols, &rows) == 0 && cols == 100 && rows == 75, "con_set 800 x 600");
    memset(model, 0, sizeof model);
    CHECK(same() && guards(), "cleared to pen 0, nothing outside");
    CHECK(!memcmp(pal, palette, sizeof pal), "the console's palette given to the card");
    /* random cells, every attribute and colour */
    for (int n = 0; n < 4000; n++) {
        int row = rand() % rows, x0 = rand() % cols, len = 1 + rand() % 8;
        if (x0 + len > cols) len = cols - x0;
        u8 ch[8], at[8], co[8];
        for (int i = 0; i < len; i++) {
            ch[i] = (u8)rand();
            at[i] = (u8)(rand() & 7);
            co[i] = (u8)rand();
            model_cell(row, x0 + i, ch[i], 0, at[i], co[i]);
        }
        con_cells(row, x0, x0 + len, ch, at, co);
        if (rand() % 4 == 0) {
            int c = rand() % cols, part = rand() % 3;
            u16 v = (u16)(0x100 + rand() % 0x1000);
            u8 a = (u8)(rand() & 7), o = (u8)rand();
            model_cell(row, c, v, part, a, o);
            con_ucell(row, c, v, a, o, part);
        }
    }
    CHECK(same() && guards(), "4000 runs of cells and cells above U+00FF: every pixel as the model, nothing outside");
    /* fills, moves both ways, the jump */
    for (int n = 0; n < 300; n++) {
        int k = rand() % 3, a = rand() % rows, b = rand() % rows, h = 1 + rand() % 10;
        if (k == 0) {
            if (a + h > rows) h = rows - a;
            u8 c = (u8)rand();
            for (int y = a * 8; y < (a + h) * 8; y++)
                memset(model[y], c >> 4, PW);
            con_fill(a, h, c);
        } else if (k == 1) {
            if (a + h > rows) h = rows - a;
            if (b + h > rows) h = rows - b;
            memmove(model[b * 8], model[a * 8], (size_t)h * 8 * PW);
            con_move(b, a, h);
        } else {
            int j = 1 + rand() % 5;
            memmove(model[0], model[j * 8], (size_t)(rows - j) * 8 * PW);
            CHECK(con_jump(j) == j, "the jump answers its rows");
        }
    }
    CHECK(same() && guards(), "300 fills, moves (up and down, overlapping) and jumps as the model");
    CHECK(con_jump(rows) == rows, "a jump of a whole screen: the terminal draws it all");
    con_show(1);
    CHECK(!memcmp(pal, cga, sizeof pal), "the CGA palette rule");
    con_show(0);
    con_panic();
    int pp = pal[0] == 0x800;
    for (int i = 1; i < 16; i++)
        pp &= pal[i] == 0xFFF;
    CHECK(pp, "the panic's colours: dark red and white");
    struct uconline ln;
    u8 pens[PW];
    memset(&ln, 0, sizeof ln);
    ln.pens = (u32)(unsigned long)pens;
    ln.npens = PW;
    if (sizeof(void *) == 4) {
        CHECK(con_line(17, &ln) == PW && !memcmp(pens, pic + 17 * PW, PW) && ln.width == PW, "CON_LINE reads a line's pens");
    }
    /* 640 x 480 inside the 800 x 600 picture: centred, the left edge on 4 pixels */
    CHECK(con_set(640, 480, &cols, &rows) == 0 && cols == 80 && rows == 60, "640 x 480: 80 x 60");
    CHECK(con_geom(1100, 900, &cols, &rows) < 0, "more than 128 x 100 refused");

    /* the Picasso II's modes: the CRTC words of 640 x 480 (VESA DMT) by cirrusfb's formulas, worked out by hand */
    static const struct timing t640 = { 640, 480, 16, 96, 48, 10, 2, 33, 25175, 0 };
    /* (vtotal 525 - 2 = 523 = 0x20B: its bit 9 in CR7 bit 5 and CR1A bit 7; htotal + 5 = 100: CR1A bit 4) */
    static const u8 want640[17] = { 0x5F, 0x4F, 0x50, 0x84, 0x53, 0x9F, 0x0B, 0x3E, 0x40, 0xE9, 0x6B, 0xDF, 0xE0, 0x0B, 0xFF,
                                    0x90, 0x50 };
    u8 w[17];
    cl_crtc(&t640, 640, w);
    CHECK(!memcmp(w, want640, 17), "640 x 480's CRTC words (htotal 0x%02x, overflow 0x%02x, CR1A 0x%02x)", w[0], w[7], w[15]);
    static const long fr[3] = { 25175, 40000, 65000 };
    for (int i = 0; i < 3; i++) {
        int n, d, s;
        cl_clock(fr[i], &n, &d, &s);
        long got = ((14318L * n) / d) >> s;
        CHECK(n >= 32 && n < 128 && d >= 7 && d <= 31 && got > fr[i] * 99 / 100 && got < fr[i] * 101 / 100,
              "the clock for %ld kHz: %ld (n %d, d %d, post %d)", fr[i], got, n, d, s);
    }
    printf("card-host-test: %d checks, %s\n", checks, bad ? "FAILED" : "all passed");
    free(mem);
    return bad != 0;
}
