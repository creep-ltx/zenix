/* SPDX-License-Identifier: GPL-2.0-only */
/* The terminal windows' 7 x 7 cells (DESIGN D133, docs/d133-console-7x7.md 7a): O_TEXT's font DPYF_CELL. The font is
 * the consoles' own, /etc/screen's console-font when it is a 7 x 7 one, read when the first terminal asks for it. A run
 * is put together eight cells (56 pixels, 7 bytes) at a time in a mask in fast RAM, then written by bm_mask, so chip
 * RAM is read only at a run's two ends. A file of its own so that its host test (tools/cell7-test.c) runs this code
 * against a plain pixel model. */
#ifndef CELL7_HOST
#include "dpyd.h"
#include "../screenfile.h"
#define W32(p, v) (*(u32 *)(p) = (v))   /* (at any byte: a 68020 and up) */
#endif

#define CMB 84                          /* the mask's bytes a row: a strip of 88 cells, 7 pixels of shift, a long's end */
#define CSTRIP 88
#define ZHDR 32
#define ZIX 512
static struct cell7 {
    char name[24];
    const u8 *glyphs;
    u16 latin[256];                     /* a byte's glyph */
    u8 mask[7 * CMB];
    u8 *d;                              /* the file */
} *cf;                                  /* 0: none loaded */

static u16 c16(const u8 *p) { return (u16)(p[0] << 8 | p[1]); }

/* a code point's glyph number, 0 (the box) without one */
static u32 cell_no(const u8 *d, u32 cp)
{
    if (cp > 0xFFFF || !d[ZHDR + (cp >> 7)])
        return 0;
    u32 e = c16(d + ZHDR + ZIX + 256 * (u32)(d[ZHDR + (cp >> 7)] - 1) + 2 * (cp & 127));
    return e ? e - 256 : 0;
}

/* a 7 x 7 ZCF1 of n bytes: the kernel's checks (kernel/confont.c) that keep this code inside the file and a glyph
 * inside its cell */
__attribute__((cold, optimize("Os"))) static int cell_ok(const u8 *d, u32 n)
{
    if (n < ZHDR + ZIX || memcmp(d, "ZCF1", 4) || c16(d + 4) != ZHDR || c16(d + 6) || d[8] != 7 || d[9] != 7)
        return 0;
    u32 g = c16(d + 10), pages = c16(d + 12);
    if (g < 3 || g > 4096 || pages > 255 || ((u32)c16(d + 16) << 16 | c16(d + 18)) != n ||
        n != ZHDR + ZIX + 256 * pages + 8 * g)
        return 0;
    for (u32 i = 0; i < ZIX; i++)
        if (d[ZHDR + i] > pages)
            return 0;
    const u8 *e = d + ZHDR + ZIX, *gl = e + 256 * pages;
    for (u32 i = 0; i < 128 * pages; i++) {
        u32 v = c16(e + 2 * i);
        if (v && (v < 256 || v >= 256 + g))
            return 0;
    }
    for (u32 i = 0; i < 8 * g; i++)
        if (gl[i] & ((i & 7) == 7 ? 0xFF : 1))
            return 0;
    return 1;
}

int cell_on(void) { return cf != 0; }

/* a terminal asks for the cells: -> 1 when the consoles' setting is a 7 x 7 font (loaded now, or before), else 0: the
 * 8 x 8. A changed setting is the next terminal's; those open are drawn in the new font when they draw again. */
__attribute__((cold, optimize("Os"))) int cell_load(void)
{
    struct dpyscreen sf;
    if (rtg)                            /* a card's consoles are 8 x 8 */
        return 0;
    dpy_screenfile(SCREEN_SYS, &sf, "displayd");
    const char *nm = strcmp(sf.cfont, "auto") ? sf.cfont : "microknight7";
    if (!strcmp(nm, "none") || !strcmp(nm, "zenix-8x8"))
        return 0;
    if (cf && !strcmp(cf->name, nm))
        return 1;
    char path[64];
    snprintf(path, sizeof path, "/usr/share/consolefonts/%s.zcf", nm);
    u32 n = 0;
    u8 *d = (u8 *)zslurp(path, 98848, &n);
    struct cell7 *c = d && cell_ok(d, n) ? malloc(sizeof *c) : 0;
    if (!c) {                           /* (an 8 x 8 font of another name, too) */
        free(d);
        return 0;
    }
    strncpy(c->name, nm, sizeof c->name);
    c->d = d;
    c->glyphs = d + ZHDR + ZIX + 256 * c16(d + 12);
    for (u32 i = 0; i < 256; i++)
        c->latin[i] = (u16)cell_no(d, i < 32 ? '?' : i);
    if (cf) {
        free(cf->d);
        free(cf);
    }
    cf = c;
    return 1;
}

__attribute__((cold, optimize("Os"))) void cell_info(struct dpyfont *o)
{
    o->id = DPYF_CELL;
    o->height = o->xsize = o->other = 7;
    o->baseline = 5;
    o->flags = 0;
    memset(o->name, 0, sizeof o->name);
    strcpy(o->name, cf->name);
    memset(o->adv, 7, sizeof o->adv);
}

/* n bytes of UTF-8 at (x, y), fg on bg (TA_*), clipped to clip (bm_mask clips to the bitmap) */
void cell_run(struct bm *b, int x, int y, const u8 *s, u32 n, int fg, int bg, int attr, const struct rect *clip)
{
    int y0 = clip->y0 > y ? clip->y0 : y, y1 = clip->y1 < y + 7 ? clip->y1 : y + 7;
    if (y0 >= y1)
        return;
    if (attr & TA_INV) { int t = fg; fg = bg; bg = t; }
    u32 i = 0;
    int left = clip->x0 > 0 ? clip->x0 : 0;
    for (; i < n && x + 7 <= left; x += 7)      /* the cells left of what is shown */
        next_cp(s, n, &i);
    const u8 *blank = cf->glyphs + 8 * cf->latin[' '];
    while (i < n && x < clip->x1) {             /* a strip */
        int bx0 = x >> 3, sh = x & 7, k = 0;    /* (x < 0: the byte left of it, the shift from there) */
        u8 *m = cf->mask;
        for (; k < CSTRIP && i < n && x + 7 * k < clip->x1; m += 7) {
            const u8 *g[8];
            for (int j = 0; j < 8; j++) {
                g[j] = blank;
                if (i < n) {
                    u32 cp = s[i];
                    if (cp < 0x80)
                        i++;
                    else
                        cp = next_cp(s, n, &i);
                    g[j] = cf->glyphs + 8 * (cp < 256 ? cf->latin[cp] : cell_no(cf->d, cp));
                    k++;
                }
            }
            u8 *q = m;
            for (int r = 0; r < 7; r++, q += CMB) {     /* two halves of 28 bits (row7.c), then shifted by sh */
                u32 v = (((u32)g[0][r] << 7 | g[1][r]) << 7 | g[2][r]) << 7 | g[3][r];
                u32 w = (((u32)g[4][r] << 7 | g[5][r]) << 7 | g[6][r]) << 7 | g[7][r];
                v >>= 1;
                w >>= 1;
                if (attr & TA_BOLD) {                   /* a pixel to the right, inside the cell */
                    v |= v >> 1 & 0x7EFDFBFu;
                    w |= w >> 1 & 0x7EFDFBFu;
                }
                if ((attr & TA_UNDER) && r == 6)
                    v = w = 0x0FFFFFFFu;
                v = v << 4 | w >> 24;
                w <<= 8;
                if (sh) {
                    w = v << (32 - sh) | w >> sh;
                    v >>= sh;
                    if (m != cf->mask)
                        v |= (u32)q[0] << 24;           /* the end of the eight before */
                }
                W32(q, v);
                W32(q + 4, w);
            }
        }
        int x1 = x + 7 * k;
        nglyphs += (u32)k;
        bm_mask(b, bx0, y0, y1 - y0, cf->mask + (y0 - y) * CMB, CMB, x > left ? x : left,
                x1 < clip->x1 ? x1 : clip->x1, fg, bg);
        x = x1;
    }
}
