/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D65 (docs/d65-native-rtg.md 6-7): the consoles on a graphics card, the code every card driver links. The
 * kernel's terminal (kernel/term.c) draws through gfx.c's calls; with the consoles on a card each of them comes here
 * (struct cardops' con_*). The picture is chunky, one byte a pixel, pens 0-15 of the card's palette, a cell 8 x 8
 * pixels (D66: or 8 x 16, 16 x 16, 16 x 32, the glyph enlarged); the glyph's 8 bytes are the kernel's (cardenv.glyph: gfx_glyph, one set of rules), expanded here as gfx.c's
 * put_bytes does (bold smeared one pixel right, underline the last line, inverse). The CPU never reads the card to
 * draw; rectangles are filled and copied by the driver (drv_fill, drv_copy: its blitter, or the CPU), which also owns
 * the picture's memory and mode (drv_conpic) and the palette (drv_conpal). Built -O2 for the glyph path (the console
 * is felt), into a driver file that is only loaded on a machine with that card. */
#include "con.h"

const struct cardenv *cenv;
struct conpic cpic;                     /* the consoles' picture: base, bytes a row, size */
static int ccols, crows, ox, oy;        /* the text's size and its top-left pixel (centred) */
static int ccw = 8, cch = 8;            /* D66: the cell (8 x 8, 8 x 16, 16 x 16, 16 x 32): the 8 x 8 glyph enlarged */
u16 con_ow;                             /* D66: the output's own width when it enlarges the picture (the Pi's HDMI) */
static u32 m4[16];                      /* a nibble's four pixels as 0xFF/0x00 bytes in memory order (made once) */
static u8 dbl[16];                      /* a nibble's bits doubled: b3 b3 b2 b2 b1 b1 b0 b0 */
static void masks(void)
{
    for (u32 n = 0; n < 16; n++) {
        u32 v = 0;
        u8 e = 0;
        for (int i = 0; i < 4; i++) {
            u32 on = n >> (3 - i) & 1;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
            v |= on * 0xFFu << (8 * i);
#else
            v |= on * 0xFFu << (8 * (3 - i));
#endif
            e |= (u8)(on * 3u << (6 - 2 * i));
        }
        m4[n] = v;
        dbl[n] = e;
    }
}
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
    return cpic.base + (u32)(oy + row * cch) * cpic.bpr + (u32)(ox + col * ccw);
}

/* one cell from its 8 glyph bytes */
static void put_glyph(int row, int col, const u8 *g, u32 attr, u32 colour)
{
    u32 fg, bg;
    attr = pens(attr, colour, &fg, &bg);
    u8 *p = cell_at(row, col);
    u32 bpr = cpic.bpr;
    if (cch == 8) {                      /* (8 x 8: the path as before D66) */
        ntab_for(fg, bg);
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
        return;
    }
    /* D66: each glyph line cch / 8 times, 16 pixels wide at ccw 16; the colours by constant masks (no table to make
     * again: the cursor's inverse changes the colours at every key) */
    int rep = cch >> 3;
    u32 d = (fg ^ bg) * 0x01010101u, bx = bg * 0x01010101u;
    for (int y = 0; y < 8; y++) {
        u32 b = g[y];
        if (attr & 4)
            b |= b >> 1;
        if ((attr & 2) && y == 7)
            b = 0xFF;
        if (ccw == 8) {
            u32 a0 = (m4[b >> 4] & d) ^ bx, a1 = (m4[b & 15] & d) ^ bx;
            for (int k = 0; k < rep; k++, p += bpr) {
                ((u32 *)p)[0] = a0;
                ((u32 *)p)[1] = a1;
            }
        } else {
            u32 hi = dbl[b >> 4], lo = dbl[b & 15];
            u32 a0 = (m4[hi >> 4] & d) ^ bx, a1 = (m4[hi & 15] & d) ^ bx, a2 = (m4[lo >> 4] & d) ^ bx,
                a3 = (m4[lo & 15] & d) ^ bx;
            for (int k = 0; k < rep; k++, p += bpr) {
                ((u32 *)p)[0] = a0;
                ((u32 *)p)[1] = a1;
                ((u32 *)p)[2] = a2;
                ((u32 *)p)[3] = a3;
            }
        }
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
        drv_fill(ox, oy + row * cch, ccols * ccw, n * cch, colour >> 4);
}

/* n rows from src to dst (they may overlap) */
void con_move(int dst, int src, int n)
{
    if (n > 0 && dst != src)
        drv_copy(ox, oy + src * cch, ox, oy + dst * cch, ccols * ccw, n * cch);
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

/* D66 (docs/d66-ui-scaling.md 4): a cell (cw | ch << 8) is one of 8 x 8, 8 x 16, 16 x 16, 16 x 32 */
static int cell_ok(int c)
{
    return c == (8 | 8 << 8) || c == (8 | 16 << 8) || c == (16 | 16 << 8) || c == (16 | 32 << 8);
}
/* the text a picture of w x h gives with cells of c: cols rounded down to a multiple of 4 */
static int geom1(int w, int h, int c, int *cols, int *rows)
{
    int k = (w / (c & 0xFF)) & ~3, n = h / (c >> 8);
    if (k > CON_COLS || n > CON_ROWS || k < 20 || n < 10)
        return -EINVAL;
    *cols = k;
    *rows = n;
    return 0;
}
/* the cell for a picture: c itself, or (0) auto: the biggest of 16 x 32, 16 x 16, 8 x 16 that gives at least 80 x 30,
 * else 8 x 8; and 8 x 8 where the output already shows the picture enlarged twice or more (the Pi's 640 x 360 or
 * 640 x 512 on its HDMI). With the consoles' pictures at most 1024 x 800 (the drivers' limit) this is 8 x 16 from 640
 * x 480 up -> the cell, or -EINVAL */
static int cell_for(int w, int h, int c)
{
    static const u16 big[3] = { 16 | 32 << 8, 16 | 16 << 8, 8 | 16 << 8 };
    int k, n;
    if (c)
        return cell_ok(c) ? c : -EINVAL;
    if (con_ow && con_ow >= 2 * w)
        return 8 | 8 << 8;
    for (int i = 0; i < 3; i++)
        if (geom1(w, h, big[i], &k, &n) == 0 && k >= 80 && n >= 30)
            return big[i];
    return 8 | 8 << 8;
}
/* -> the cell taken, or -EINVAL */
static int geom(int w, int h, int c, int *cols, int *rows)
{
    c = cell_for(w, h, c);
    return c < 0 ? c : geom1(w, h, c, cols, rows) < 0 ? -EINVAL : c;
}
int con_geom(int w, int h, int *cell, int *cols, int *rows)
{
    int r = drv_consize(&w, &h);
    if (r < 0 || (r = geom(w, h, *cell & 0xFFFF, cols, rows)) < 0)
        return r;
    *cell = r;
    return 0;
}

/* the consoles' picture at w x h (0: the driver's default) with cells of *cell (0 auto; the cell taken written back):
 * its mode (not set again when only the cell changes on the shown consoles, CELL_KEEP: no resync, no flash), the
 * text's size and place */
int con_set(int w, int h, int *cell, int *cols, int *rows)
{
    int r = drv_consize(&w, &h), c, keep = *cell & CELL_KEEP;
    if (r < 0 || (r = c = geom(w, h, *cell & 0xFFFF, cols, rows)) < 0)
        return r;
    struct conpic np = cpic;
    if ((!keep || !cpic.base || cpic.w != w || cpic.h != h) && (r = drv_conpic(w, h, &np)) < 0)
        return r;
    if (!m4[1])
        masks();
    *cell = c;
    cpic = np;
    ccols = *cols;
    crows = *rows;
    ccw = c & 0xFF;
    cch = c >> 8;
    ox = ((np.w - ccols * ccw) / 2) & ~3;
    oy = (np.h - crows * cch) / 2;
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
