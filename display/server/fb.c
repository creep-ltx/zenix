/* SPDX-License-Identifier: GPL-2.0-only */
/* The display server's chunky drawing and the card's pixels (DESIGN D43, docs/d43-rtg.md 4; fb.h). Cold enough for
 * -Os except the conversion's inner loops, which are a load, a table look-up and a store a pixel. */
#include "fb.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned u32;

void *memset(void *, int, unsigned long);
void *memmove(void *, const void *, unsigned long);
void *memcpy(void *, const void *, unsigned long);

static u8 *at(const struct fbmap *b, int x, int y) { return b->p + (u32)y * b->stride + (u32)x; }

void fb_fill(const struct fbmap *b, const struct fbr *r, int pen)
{
    u32 w = (u32)(r->x1 - r->x0);
    for (int y = r->y0; y < r->y1; y++)
        memset(at(b, r->x0, y), pen & 15, w);
}

void fb_xor(const struct fbmap *b, const struct fbr *r, int pen)
{
    u8 m = (u8)(pen & 15);
    for (int y = r->y0; y < r->y1; y++) {
        u8 *p = at(b, r->x0, y);
        for (int x = r->x0; x < r->x1; x++)
            *p++ ^= m;
    }
}

void fb_copy(const struct fbmap *s, int sx, int sy, const struct fbmap *d, const struct fbr *r)
{
    int h = r->y1 - r->y0, up = s->p == d->p && r->y0 > sy;   /* the same bitmap downwards: the last row first */
    u32 w = (u32)(r->x1 - r->x0);
    for (int j = 0; j < h; j++) {
        int k = up ? h - 1 - j : j;
        memmove(at(d, r->x0, r->y0 + k), at(s, sx, sy + k), w);    /* (memmove: one row overlapping sideways) */
    }
}

void fb_glyph(const struct fbmap *b, int x, int y, const u8 *g, int fg, int bg, int attr, const struct fbr *c)
{
    u8 f = (u8)(fg & 15), k = (u8)(bg & 15);
    for (int yy = c->y0; yy < c->y1; yy++) {
        int row = yy - y;
        u8 bits = g[row];
        if (attr & FBA_BOLD)
            bits = (u8)(bits | bits >> 1);
        if ((attr & FBA_UNDER) && row == 7)
            bits = 0xFF;
        u8 *p = at(b, c->x0, yy);
        u32 m = (u32)bits << (c->x0 - x);  /* (dpy-speed: the row's bits shifted along, not shifted a pixel) */
        for (int n = c->x1 - c->x0; n > 0; n--, m <<= 1)
            *p++ = m & 0x80 ? f : k;
    }
}

void fb_mask(const struct fbmap *b, int bx0, int y0, const u8 *mask, int ms, const struct fbr *c, int fg, int bg)
{
    u8 f = (u8)(fg & 15), k = (u8)(bg & 15);
    for (int y = c->y0; y < c->y1; y++) {
        const u8 *m = mask + (u32)(y - y0) * (u32)ms - bx0;     /* m[x >> 3]: the byte of the pixel column x */
        u8 *p = at(b, c->x0, y);
        int x = c->x0;
        u32 v = (u32)m[x >> 3] << (x & 7);  /* (dpy-speed: a mask byte read once for its eight pixels) */
        for (; x < c->x1; x++, v <<= 1) {
            if (!(x & 7))
                v = m[x >> 3];
            *p++ = v & 0x80 ? f : k;
        }
    }
}

void fb_planar(const u8 *img, unsigned stride, unsigned bpr, int depth, const u8 *mask, int sx, int sy,
               const struct fbmap *d, const struct fbr *r)
{
    for (int y = r->y0; y < r->y1; y++) {
        int iy = sy + y - r->y0;
        const u8 *l = img + (u32)iy * stride, *ml = mask ? mask + (u32)iy * bpr : 0;
        u8 *p = at(d, r->x0, y);
        u8 pl[4] = { 0, 0, 0, 0 }, mb = 0xFF;
        int nd = depth < 4 ? depth : 4;
        for (int x = r->x0; x < r->x1; x++, p++) {
            int ix = sx + x - r->x0, sh = 7 - (ix & 7);
            u32 o = (u32)ix >> 3;
            if (x == r->x0 || sh == 7) {    /* (dpy-speed: each plane's byte read once for its eight pixels, not once
                                             * a pixel: an image in chip RAM is slow to read) */
                for (int k = 0; k < nd; k++)
                    pl[k] = l[(u32)k * bpr + o];
                mb = ml ? ml[o] : 0xFF;
            }
            if (!(mb >> sh & 1))
                continue;
            u8 v = 0;
            for (int k = 0; k < nd; k++)
                v |= (u8)((pl[k] >> sh & 1) << k);
            *p = v;
        }
    }
}

/* ---- the card ---- */
int fb_format_ok(int format, int bpp)
{
    if (format == RGBFB_CLUT)
        return bpp == 1;                /* D63: the Pi's 8-bit picture, whose palette its driver gives (d63 8) */
    if (format == RGBFB_R8G8B8 || format == RGBFB_B8G8R8)
        return bpp == 3;
    if (format >= RGBFB_A8R8G8B8 && format <= RGBFB_B8G8R8A8)
        return bpp == 4;
    if (format == RGBFB_R5G6B5PC || format == RGBFB_R5G5B5PC || (format >= RGBFB_R5G6B5 && format <= RGBFB_B5G5R5PC))
        return bpp == 2;
    return 0;
}

int fb_size_ok(unsigned width, unsigned height, unsigned bpp, unsigned bpr)
{
    return width >= 320 && height >= 200 && width <= 4096 && height <= 4096 && bpp >= 1 && bpp <= 4 &&
           bpr >= width * bpp && bpr <= 65536;
}

void fb_colour(int format, unsigned rgb12, u8 out[4])
{
    u32 r = (rgb12 >> 8 & 15) * 17, g = (rgb12 >> 4 & 15) * 17, b = (rgb12 & 15) * 17, v = 0;
    int pc = 0;
    out[0] = out[1] = out[2] = out[3] = 0;     /* the unused alpha byte 0, as Picasso96's own drawing leaves it */
    switch (format) {
    case RGBFB_R8G8B8:   out[0] = (u8)r; out[1] = (u8)g; out[2] = (u8)b; return;
    case RGBFB_B8G8R8:   out[0] = (u8)b; out[1] = (u8)g; out[2] = (u8)r; return;
    case RGBFB_A8R8G8B8: out[1] = (u8)r; out[2] = (u8)g; out[3] = (u8)b; return;
    case RGBFB_A8B8G8R8: out[1] = (u8)b; out[2] = (u8)g; out[3] = (u8)r; return;
    case RGBFB_R8G8B8A8: out[0] = (u8)r; out[1] = (u8)g; out[2] = (u8)b; return;
    case RGBFB_B8G8R8A8: out[0] = (u8)b; out[1] = (u8)g; out[2] = (u8)r; return;
    case RGBFB_R5G6B5PC: pc = 1; /* fall through */
    case RGBFB_R5G6B5:   v = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3; break;
    case RGBFB_R5G5B5PC: pc = 1; /* fall through */
    case RGBFB_R5G5B5:   v = (r >> 3) << 10 | (g >> 3) << 5 | b >> 3; break;
    case RGBFB_B5G6R5PC: v = (b >> 3) << 11 | (g >> 2) << 5 | r >> 3; pc = 1; break;
    case RGBFB_B5G5R5PC: v = (b >> 3) << 10 | (g >> 3) << 5 | r >> 3; pc = 1; break;
    default: return;
    }
    out[pc ? 1 : 0] = (u8)(v >> 8);             /* PC: the low byte first */
    out[pc ? 0 : 1] = (u8)v;
}

void fb_pens(struct fbcard *c, const unsigned short *pal, int n, const unsigned short ptrcol[3])
{
    for (int i = 0; i < FB_PENS + 3; i++) {
        fb_colour(c->format, i < FB_PENS ? (i < n ? pal[i] : 0) : ptrcol[i - FB_PENS], c->pix[i]);
        if (c->format == RGBFB_CLUT)
            c->pix[i][0] = (u8)i;       /* D63: a pen is its own byte, the pointer's colours entries 16-18 */
    }
}

/* the pens' table in the card's own bytes, made once a call (D66: 32 entries, 16-18 the pointer's colours, the rest
 * folded to their low four bits) */
union ptab { u32 t4[32]; u16 t2[32]; };
static void ptab_for(const struct fbcard *c, union ptab *t)
{
    for (int i = 0; i < 32; i++) {       /* (the bytes in the card's order whatever this CPU's order is) */
        const u8 *p = c->pix[i < FB_PENS + 3 ? i : i & 15];
        if (c->bpp == 4)
            memcpy(&t->t4[i], p, 4);
        else if (c->bpp == 2)
            memcpy(&t->t2[i], p, 2);
    }
}
/* a row of pens into the card: n pixels from s to d (the card's bytes); a value 16-18 is the pointer's colour (D66:
 * the scaled path puts the pointer into the row), anything else above 15 its low four bits */
static void put_row(const struct fbcard *c, const union ptab *t, u8 *d, const u8 *s, int n)
{
    if (c->bpp == 4) {
        if (!((unsigned long)d & 3)) {
            u32 *q = (u32 *)d;
            while (n--)
                *q++ = t->t4[*s++ & 31];
            return;
        }
        while (n--) {
            memcpy(d, &t->t4[*s++ & 31], 4);
            d += 4;
        }
    } else if (c->bpp == 2) {
        if (!((unsigned long)d & 1)) {
            u16 *q = (u16 *)d;
            while (n--)
                *q++ = t->t2[*s++ & 31];
            return;
        }
        while (n--) {
            memcpy(d, &t->t2[*s++ & 31], 2);
            d += 2;
        }
    } else if (c->bpp == 1) {
        memcpy(d, s, (unsigned long)n);  /* D63: the pens are the picture's bytes (fb_fill and the rest keep them 0-15) */
    } else {
        while (n--) {
            u32 v = *s++ & 31;
            const u8 *p = c->pix[v < FB_PENS + 3 ? v : v & 15];
            *d++ = p[0];
            *d++ = p[1];
            *d++ = p[2];
        }
    }
}

int fb_up(int a, int q)
{
    int v = a * q;
    return v >= 0 ? (v + 1) / 2 : -(-v / 2);
}

void fb_strip(const struct fbcard *c)
{
    if (!c->row || c->q <= 2)
        return;
    int x = fb_up(c->w, c->q), y = fb_up(c->h, c->q);
    if (x > c->pw) x = c->pw;
    if (y > c->ph) y = c->ph;
    union ptab t;
    ptab_for(c, &t);
    memset(c->row, 0, c->pw);
    for (int k = 0; k < c->ph; k++)
        if (k >= y)
            put_row(c, &t, c->base + (u32)k * c->bpr, c->row, c->pw);
        else if (x < c->pw)
            put_row(c, &t, c->base + (u32)k * c->bpr + (u32)x * c->bpp, c->row, c->pw - x);
}

/* D66: r (logical, clipped) with the scale q: each card row from the row buffer, its logical row expanded once */
static void put_scaled(const struct fbcard *c, const struct fbmap *s, const struct fbr *r, int px, int py,
                       const u16 *pa, const u16 *pb)
{
    int q = c->q, X0 = fb_up(r->x0, q), X1 = fb_up(r->x1, q), Y0 = fb_up(r->y0, q), Y1 = fb_up(r->y1, q);
    if (X1 > c->pw) X1 = c->pw;
    if (Y1 > c->ph) Y1 = c->ph;
    int PX = fb_up(px, q), PY = fb_up(py, q), PS = FB_PTRW * q / 2, last = -1;
    u8 *row = c->row;
    union ptab t;
    ptab_for(c, &t);
    for (int Y = Y0; Y < Y1; Y++) {
        int sy = 2 * Y / q;
        if (sy != last) {               /* (a row the pointer was put into is made again) */
            const u8 *p = at(s, r->x0, sy);
            int X = X0;
            for (int x = r->x0; x < r->x1; x++) {
                int e = fb_up(x + 1, q);
                if (e > X1) e = X1;
                u8 v = (u8)(*p++ & 15);
                while (X < e)
                    row[X++ - X0] = v;
            }
            last = sy;
        }
        if (Y >= PY && Y < PY + PS && PX < X1 && PX + PS > X0) {
            int k0 = 2 * (Y - PY) / q, put = 0;
            for (int X = PX > X0 ? PX : X0; X < PX + PS && X < X1; X++) {
                int i = 2 * (X - PX) / q;
                int k = (pa[k0] << i & 0x8000 ? 1 : 0) | (pb[k0] << i & 0x8000 ? 2 : 0);
                if (k)
                    row[X - X0] = (u8)(FB_PENS + k - 1), put = 1;
            }
            if (put)
                last = -1;
        }
        put_row(c, &t, c->base + (u32)Y * c->bpr + (u32)X0 * c->bpp, row, X1 - X0);
    }
}

void fb_put(const struct fbcard *c, const struct fbmap *s, const struct fbr *rr, int px, int py, const u16 *pa,
            const u16 *pb)
{
    struct fbr r = *rr;
    if (r.x0 < 0) r.x0 = 0;
    if (r.y0 < 0) r.y0 = 0;
    if (r.x1 > c->w) r.x1 = (short)c->w;
    if (r.y1 > c->h) r.y1 = (short)c->h;
    if (r.x0 >= r.x1 || r.y0 >= r.y1)
        return;
    if (c->q > 2 && c->row) {
        put_scaled(c, s, &r, px, py, pa, pb);
        return;
    }
    u32 bp = c->bpp;
    union ptab t;
    ptab_for(c, &t);
    for (int y = r.y0; y < r.y1; y++) {
        u8 *d = c->base + (u32)y * c->bpr + (u32)r.x0 * bp;
        put_row(c, &t, d, at(s, r.x0, y), r.x1 - r.x0);
        int row = y - py;
        if (row < 0 || row >= FB_PTRW || px + FB_PTRW <= r.x0 || px >= r.x1)
            continue;
        for (int x = px > r.x0 ? px : r.x0; x < px + FB_PTRW && x < r.x1; x++) {
            int k = (pa[row] << (x - px) & 0x8000 ? 1 : 0) | (pb[row] << (x - px) & 0x8000 ? 2 : 0);
            if (k)
                memcpy(c->base + (u32)y * c->bpr + (u32)x * bp, c->pix[FB_PENS + k - 1], bp);
        }
    }
}
