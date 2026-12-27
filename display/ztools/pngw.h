/* SPDX-License-Identifier: GPL-2.0-only */
/* A PNG written row by row (pngw.c; DESIGN D71 3 and 12): 8-bit RGB from rows of 0x00RRGGBB (or RGBA from
 * 0xAARRGGBB), out through a callback (a
 * file, memory for the clipboard), compressed by zdefl (zdefl.h's levels: 0 stored ... 3 better). */
#pragma once
#define PNGW_IDAT 32768
struct pngw {
    int (*out)(void *ctx, const void *p, unsigned n);   /* 0, or < 0: the picture fails */
    void *ctx;
    int w, err;
    unsigned char *buf;
    unsigned n, adler;
    struct zdefl *d;
    unsigned *prev;                     /* the row before, as given: a row like it is repeated, not filtered again */
    int have_prev;
    int alpha;                          /* (D134) rows of 0xAARRGGBB, straight, written as RGBA */
    unsigned ra, rb;                    /* the filtered row's Adler sums from zero (for a repeat) */
};
extern int pngw_level;                  /* the zdefl level of the next pngw_open (ZDEFL_DEFAULT) */
int pngw_open(struct pngw *w, int width, int height, int (*out)(void *, const void *, unsigned), void *ctx);
int pngw_open_rgba(struct pngw *w, int width, int height, int (*out)(void *, const void *, unsigned), void *ctx);
int pngw_row(struct pngw *w, const unsigned *px);
int pngw_close(struct pngw *w);         /* -> 0, -errno (everything freed either way) */
void pngw_free(struct pngw *w);
