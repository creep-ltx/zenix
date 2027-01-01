/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith's deep bitmap (DESIGN D70, docs/d70-zenith.md 4.3): the display server's screen on a card of 15-32 bits as
 * 4 bytes a pixel, 0x00RRGGBB in the CPU's order, in fast RAM, drawn by the CPU, and its damage pushed into the card's
 * own format. No system calls and no libz: displayd-zenith and the PC's test (tools/deep-host-test.c) build the same
 * file. As fb.c: every rectangle a drawing function is given is already clipped to its bitmaps by the caller.
 *
 * Colours: an opaque colour is 0x00RRGGBB (the top byte ignored); a colour with alpha is 0xAARRGGBB, not
 * premultiplied (A 255 opaque); an image's pixels are premultiplied 0xAARRGGBB (each gun at most A). Blending is
 * d = s + d * (255 - a) / 255 for each gun, rounded to the nearest (dp_mul). */
#pragma once
#include "fb.h"

typedef unsigned dpx;                   /* a pixel: 0x00RRGGBB, or 0xAARRGGBB where said */
struct dpmap { dpx *p; unsigned stride; };      /* pixel (x, y) at p[y * stride + x]; stride in pixels */

/* round(a * b / 255) for a, b in 0..255 */
static inline unsigned dp_mul(unsigned a, unsigned b) { unsigned t = a * b + 128; return (t + (t >> 8)) >> 8; }

void dp_fill(const struct dpmap *b, const struct fbr *r, dpx rgb);
extern int dp_fast16;                   /* 1: this CPU has MOVE16 (a 68040/68060): dp_fill uses it */
void dp_blend(const struct dpmap *b, const struct fbr *r, dpx argb);   /* a fill blended over (A 0 nothing, 255 fill) */
void dp_xor(const struct dpmap *b, const struct fbr *r, dpx rgb);      /* each pixel's bits xor rgb (an outline, a cursor) */
/* r of d from (sx, sy) of s, also within one bitmap overlapping either way */
void dp_copy(const struct dpmap *s, int sx, int sy, const struct dpmap *d, const struct fbr *r);
/* an 8 x 8 glyph (fb_glyph's rules, FBA_*) in RGB */
void dp_glyph(const struct dpmap *b, int x, int y, const unsigned char *g, dpx fg, dpx bg, int attr, const struct fbr *c);
/* a text run's 1-bit mask (fb_mask's layout) in RGB; with DP_NOBG in bg only the set bits are drawn */
#define DP_NOBG 0xFF000000u
void dp_mask(const struct dpmap *b, int bx0, int y0, const unsigned char *mask, int ms, const struct fbr *c, dpx fg,
             dpx bg);

/* ---- smooth text: a glyph's coverage, 4 bits a pixel (two a byte, the left one in the high half), rows of cs bytes,
 * its top left at (x, y); the part c ---- */
struct dpmix {
    unsigned char a[16];                /* coverage 0-15 -> alpha 0-255 (the theme's gamma; dp_mixinit: linear) */
    dpx fg, bg;                         /* the colours the table was made for */
    dpx c[16];                          /* the 16 mixes of fg over bg */
};
void dp_mixinit(struct dpmix *m, const unsigned char *gamma);   /* gamma 0: c * 17 */
void dp_mixset(struct dpmix *m, dpx fg, dpx bg);                /* the mixes for these colours (kept if the same) */
/* each covered pixel: fg blended over it, one of no coverage left as it is. With bg opaque (DP_NOBG clear) a pixel
 * that is bg takes the table's mix (one look-up: the caller fills the text's box with bg first, so only where glyph
 * boxes overlap is a pixel blended) */
void dp_cov(const struct dpmap *b, int x, int y, const unsigned char *cov, int cs, const struct fbr *c,
            struct dpmix *m, dpx fg, dpx bg);

/* D107: a glyph's coverage (dp_cov's layout, w x h) turned: its upright top left gx, gy pixels from the origin
 * (ox, oy), the whole turned about the origin by the angle whose cosine and sine are cs14, sn14 (16384 = 1); each
 * pixel of c whose centre maps back into the glyph takes that sample's coverage (the nearest), fg blended over it */
void dp_covturn(const struct dpmap *b, const unsigned char *cov, int cs, int w, int h, int ox, int oy, int gx, int gy,
                int cs14, int sn14, const struct fbr *c, const struct dpmix *m, dpx fg);
/* the sine of d degrees (any whole number) * 16384, and the box of a w x h rectangle at gx, gy from the origin
 * (ox, oy) turned so: its pixels' extent [x0, x1) x [y0, y1) */
int dp_sin14(int d);
void dp_turnbox(int ox, int oy, int gx, int gy, int w, int h, int cs14, int sn14, struct fbr *r);

/* D70 stage 12: a glyph's ready runs at (x, y): each "row, x + 64, length" and length bytes, the offsets (0, 4 .. 60)
 * of the pixels' colours in m->c, until a row of 0xFF; the part c of them written. In the columns [sx0, sx1) straight;
 * elsewhere as dp_cov on a background: m->c where the pixel is m->bg, else fg at the coverage's alpha over it. solid:
 * every pixel m->c[15] (a bitmap font's ink: fills, nothing looked at) */
void dp_spans(const struct dpmap *b, int x, int y, const unsigned char *s, const struct fbr *c, const struct dpmix *m,
              int solid, int sx0, int sx1);
/* a row of text's glyphs (font.c's order): each glyph's runs s at (x, y), its ink's columns from x [lo, hi), solid,
 * and its straight columns [s0, s1) as dp_spans'; a glyph inside c (h rows from y) without any clipping */
struct dpglyph { const unsigned char *s; short x, s0, s1; signed char lo, hi; unsigned char solid, pad; };
void dp_spanrun(const struct dpmap *b, int y, int h, const struct dpglyph *g, int n, const struct fbr *c,
                const struct dpmix *m);

/* ---- images ---- */
/* premultiplied ARGB from straight RGBA bytes (a decoder's rows: R G B A), n pixels */
void dp_from_rgba(const unsigned char *rgba, dpx *out, unsigned n);
/* r of d from (sx, sy) of the image s (premultiplied ARGB), blended, with a global opacity 0-255 */
void dp_image(const struct dpmap *s, int sx, int sy, const struct dpmap *d, const struct fbr *r, int alpha);
/* a nine-part picture: the image s of iw x ih with the insets l, t, rr, bb stretched (nearest pixel) to the rectangle
 * dst of d, its corners unstretched (shrunk in proportion when dst is smaller than two insets), drawn only inside c */
void dp_nine(const struct dpmap *s, int iw, int ih, int l, int t, int rr, int bb, const struct dpmap *d,
             const struct fbr *dst, const struct fbr *c, int alpha);
/* the same with a mode: DPN_COPY each pixel written as it is (an opaque frame: its alpha not looked at), DPN_HOLLOW
 * the middle part left out */
#define DPN_COPY 1
#define DPN_HOLLOW 2
void dp_nine2(const struct dpmap *s, int iw, int ih, int l, int t, int rr, int bb, const struct dpmap *d,
              const struct fbr *dst, const struct fbr *c, int alpha, int mode);
/* a classic planar image (fb_planar's layout) with its pens turned into RGB by pens[16] */
void dp_planar(const unsigned char *img, unsigned stride, unsigned bpr, int depth, const unsigned char *mask, int sx,
               int sy, const struct dpmap *d, const struct fbr *r, const dpx *pens);

/* D78 (docs/d78-media.md 5): an 8-bit picture through a palette, each pixel scale x scale (1-4): the part r of d, the
 * picture's pixel (0, 0) at (ox, oy) of d (r lies inside the scaled picture), its rows bpr bytes apart */
void dp_chunky8(const unsigned char *src, unsigned bpr, int ox, int oy, int scale, const dpx *pal,
                const struct dpmap *d, const struct fbr *r);
/* the same, each pixel also written into a 32-bit card's memory in the deep bitmap's own byte order (the push's plain
 * case without its read): the card's pixel (x, y) at cb + y * cbpr + x * 4 (cb 0: no card) */
void dp_chunky8c(const unsigned char *src, unsigned bpr, int ox, int oy, int scale, const dpx *pal,
                 const struct dpmap *d, const struct fbr *r, unsigned char *cb, unsigned cbpr);

/* D137: a picture of w x h pixels in fmt's form (PIXF_RGB32, PIXF_RGB16, PIXF_LUT8 with pal), rows bpr bytes apart,
 * stretched (nearest pixel, as dp_nine2) to the rectangle dst of d, drawn only inside c (which lies in dst and d) */
void dp_rgb(const void *src, unsigned bpr, int fmt, const dpx *pal, int w, int h, const struct dpmap *d,
            const struct fbr *dst, const struct fbr *c);

/* ---- the card ---- */
#define DP_PTRMAX 48                    /* the pointer's picture: at most 48 x 48, premultiplied ARGB (32 x 32 a theme's,
                                         * 48 x 48 with a drag's picture under it, D70 stage 9) */
struct dpcard {
    unsigned char *base;                /* the card's first pixel */
    unsigned bpr;                       /* its bytes a row */
    unsigned short w, h;                /* the deep bitmap's (logical) size */
    unsigned char format, bpp;          /* Picasso96's RGBFormat number, bytes a pixel (fb_format_ok) */
    unsigned char q;                    /* D66's scale in halves (0 or 2: none) */
    unsigned char pad;
    unsigned short pw, ph;              /* the card's own size (with a scale) */
    dpx *row;                           /* the caller's row buffer: at least pw pixels (and w) */
};
struct dpptr { const dpx *img; int w, h; int x, y; };   /* the pointer: its picture's top left (logical); img 0: none */
/* the 8-bit fallback's palette (docs/d70-zenith.md 4.3): 0-15 the classic pens, 16-231 a 6 x 6 x 6 cube, 232-255
 * greys 8, 18 .. 238; with a theme's ramps (dp_pal8set, docs/d70-zenith.md 24.3) 16.. the ramps' entries,
 * DP_P8CUBE.. a 5 x 5 x 5 cube (levels 0, 64, 128, 191, 255), the rest black; rgb[i] 0x00RRGGBB */
void dp_pal8(dpx rgb[256], const dpx *pens);
#define DP_P8MAX 112                    /* DPY_PAL8MAX */
#define DP_P8START 0x01000000u          /* PAL8_START: the entry begins a ramp */
#define DP_P8CUBE 128
/* a theme's ramps (n entries 0x00RRGGBB | DP_P8START, copied; 0: stage 1's palette again) and the limit (gun steps):
 * a colour within the limit of a ramp is dithered between two neighbours on it, any other in the cube */
void dp_pal8set(const dpx *ent, int n, int limit);
int dp_pal8n(void);                     /* the ramps' entries in use (0: stage 1's palette) */
/* the card's index for a colour at (x, y): a pen's exact colour its pen, else the 4 x 4 ordered dither's */
unsigned dp_index8(dpx v, int x, int y, const dpx *pens);
/* r (clipped here to the bitmap) of s into the card in its format, with the pointer over it; pens: the 16 classic
 * colours (the 8-bit fallback only) */
void dp_put(const struct dpcard *c, const struct dpmap *s, const struct fbr *r, const struct dpptr *p,
            const dpx *pens);
