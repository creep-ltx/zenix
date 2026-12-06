/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D65 (docs/d65-native-rtg.md 6-7): the consoles on a graphics card, the code every card driver links. The
 * kernel's terminal (kernel/term.c) draws through gfx.c's calls; with the consoles on a card each of them comes here
 * (struct cardops' con_*). The picture is chunky, one byte a pixel, pens 0-15 of the card's palette, a cell 8 x 8
 * pixels; the glyph's 8 bytes are the kernel's (cardenv.glyph: gfx_glyph, one set of rules), expanded here as gfx.c's
 * put_bytes does (bold smeared one pixel right, underline the last line, inverse). The CPU never reads the card to
 * draw; rectangles are filled and copied by the driver (drv_fill, drv_copy: its blitter, or the CPU), which also owns
 * the picture's memory and mode (drv_conpic) and the palette (drv_conpal). Built -O2 for the glyph path (the console
 * is felt), into a driver file that is only loaded on a machine with that card. */
#include "con.h"

const struct cardenv *cenv;
struct conpic cpic;                     /* the consoles' picture: base, bytes a row, size */
static int ccols, crows, ox, oy;        /* the text's size and its top-left pixel (centred) */
static int ccga;                        /* the CGA palette is shown */
static int cpanic;
static u32 cgen = 0x40000000u;          /* CON_LINE's generation (apart from the chipset's) */

/* the colours of a cell: the console's 16 (a card always shows 16); inverse swaps them, and where foreground and
 * background are the same it uses the default colours, so the cursor stays visible (gfx.c's pens at 4 planes) */
static inline u32 pens(u32 attr, u32 colour, u32 *fgp, u32 *bgp)
{
    u32 fg = colour & 15, bg = colour >> 4;
    if (attr & 1) {
        u32 t = fg;
        if (fg == bg)
            t = 7, bg = 0;
        fg = bg;
        bg = t;
    }
    *fgp = fg;
    *bgp = bg;
    return attr;
}

/* four pixels of a glyph line's nibble in fg/bg, as a long (a table made again when the two pens change) */
static u32 ntab[16], nfg = 99, nbg = 99;
static void ntab_for(u32 fg, u32 bg)
{
    if (fg == nfg && bg == nbg)
        return;
    nfg = fg;
    nbg = bg;
    for (u32 n = 0; n < 16; n++) {
        u32 v = 0;
        for (int i = 0; i < 4; i++) {   /* pixel i (bit 3 - i) at byte i in memory */
            u32 px = (n >> (3 - i) & 1) ? fg : bg;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
            v |= px << (8 * i);         /* (the PC's test) */
#else
            v |= px << (8 * (3 - i));   /* the 68k */
#endif
        }
        ntab[n] = v;
    }
}

static inline u8 *cell_at(int row, int col)
{
    return cpic.base + (u32)(oy + row * 8) * cpic.bpr + (u32)(ox + col * 8);
}

/* one cell from its 8 glyph bytes */
static void put_glyph(int row, int col, const u8 *g, u32 attr, u32 colour)
{
    u32 fg, bg;
    attr = pens(attr, colour, &fg, &bg);
    ntab_for(fg, bg);
    u8 *p = cell_at(row, col);
    u32 bpr = cpic.bpr;
    for (int y = 0; y < 8; y++) {
        u32 b = g[y];
        if (attr & 4)
            b |= b >> 1;
        if ((attr & 2) && y == 7)
            b = 0xFF;
        ((u32 *)p)[0] = ntab[b >> 4];
        ((u32 *)p)[1] = ntab[b & 15];
        p += bpr;
    }
}

/* cells x0..x1-1 of row `row` from a console's grids (none above U+00FF) */
void con_cells(int row, int x0, int x1, const u8 *ch, const u8 *at, const u8 *co)
{
    drv_sync();                         /* (a blit in progress may still write the card) */
    for (int x = x0; x < x1; x++) {
        int i = x - x0;
        put_glyph(row, x, cenv->glyph(ch[i], 0), at[i], co[i]);
    }
}

/* a cell above U+00FF: part 0 one cell, 1 the left half of a wide character, 2 its right half (gfx_ucell's rules) */
void con_ucell(int row, int col, u16 v, u8 attr, u8 colour, int part)
{
    drv_sync();
    put_glyph(row, col, cenv->glyph(v, part), attr, colour);
}

/* rows [row, row + n) take the background of `colour` */
void con_fill(int row, int n, u8 colour)
{
    if (n > 0)
        drv_fill(ox, oy + row * 8, ccols * 8, n * 8, colour >> 4);
}

/* n rows from src to dst (they may overlap) */
void con_move(int dst, int src, int n)
{
    if (n > 0 && dst != src)
        drv_copy(ox, oy + src * 8, ox, oy + dst * 8, ccols * 8, n * 8);
}

/* the screen up k rows: the rows k.. move to 0..; the terminal fills and draws the k rows that come in -> k, or all */
int con_jump(int k)
{
    if (k >= crows)
        return crows;
    con_move(0, k, crows - k);
    return k;
}

void con_clear(u8 colour)
{
    drv_fill(0, 0, cpic.w, cpic.h, colour >> 4);
}

static void palette_now(void)
{
    u16 p[16];
    const u16 *src = ccga ? cenv->cga : cenv->palette;
    for (int i = 0; i < 16; i++)
        p[i] = cpanic ? (i ? 0xFFF : 0x800) : src[i];
    drv_conpal(p);
    cgen++;
}

/* the shown console asked for the CGA palette, or not */
void con_show(int cga)
{
    cga = cga != 0;
    if (cga != ccga) {
        ccga = cga;
        palette_now();
    }
}

/* a panic: dark red and white, as gfx_panic does on the chipset; the text stays */
void con_panic(void)
{
    cpanic = 1;
    palette_now();
}

/* the text a picture of w x h gives (0: the driver's default): cols rounded down to a multiple of 4 */
static int geom(int w, int h, int *cols, int *rows)
{
    int c = (w / 8) & ~3, n = h / 8;
    if (c > CON_COLS || n > CON_ROWS || c < 20 || n < 10)
        return -EINVAL;
    *cols = c;
    *rows = n;
    return 0;
}
int con_geom(int w, int h, int *cols, int *rows)
{
    int r = drv_consize(&w, &h);
    return r < 0 ? r : geom(w, h, cols, rows);
}

/* the consoles' picture at w x h (0: the driver's default): its mode, the text's size and place */
int con_set(int w, int h, int *cols, int *rows)
{
    int r = drv_consize(&w, &h);
    if (r < 0 || (r = geom(w, h, cols, rows)) < 0)
        return r;
    struct conpic np;
    if ((r = drv_conpic(w, h, &np)) < 0)
        return r;
    cpic = np;
    ccols = *cols;
    crows = *rows;
    ox = ((np.w - ccols * 8) / 2) & ~3;
    oy = (np.h - crows * 8) / 2;
    nfg = nbg = 99;
    cpanic = 0;
    palette_now();
    con_clear(0);
    return 0;
}

unsigned short con_size(int which) { return which ? cpic.h : cpic.w; }

/* CON_LINE: line `line` of the consoles' picture as pens, the facts (the kernel checked d and its pens buffer) */
long con_line(u32 line, struct uconline *d)
{
    if (line >= cpic.h)
        return -EINVAL;
    u32 k = d->npens < cpic.w ? d->npens : cpic.w;
    drv_sync();
    const u8 *p = cpic.base + line * cpic.bpr;
    u8 *o = (u8 *)d->pens;
    for (u32 x = 0; x < k; x++)
        o[x] = p[x];
    d->width = cpic.w;
    d->height = cpic.h;
    d->depth = 4;
    d->pad = 0;
    d->generation = cgen;
    d->size = UCONLINE_FIRST;
    const u16 *src = ccga ? cenv->cga : cenv->palette;
    for (int i = 0; i < 16; i++)
        d->palette[i] = cpanic ? (i ? 0xFFF : 0x800) : src[i];
    return (long)k;
}

#ifndef CARD_HOST                       /* (the PC's test links its C library's) */
/* the driver has no kernel to link against: its own (gcc may call these for struct copies and loops) */
void *memset(void *d, int c, unsigned long n)
{
    u8 *p = d;
    while (n--)
        *p++ = (u8)c;
    return d;
}
void *memcpy(void *d, const void *s, unsigned long n)
{
    u8 *p = d;
    const u8 *q = s;
    while (n--)
        *p++ = *q++;
    return d;
}
#endif
