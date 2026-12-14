/* SPDX-License-Identifier: GPL-2.0-only */
/* A PNG written row by row (pngw.c; DESIGN D71 3): 8-bit RGB from rows of 0x00RRGGBB, out through a callback (a file,
 * memory for the clipboard). */
#pragma once
#define PNGW_IDAT 32768
struct pngw {
    int (*out)(void *ctx, const void *p, unsigned n);   /* 0, or < 0: the picture fails */
    void *ctx;
    int w, err;
    unsigned char *buf, *row;
    unsigned n, adler;
    void *d;                            /* miniz's tdefl_compressor */
};
int pngw_open(struct pngw *w, int width, int height, int (*out)(void *, const void *, unsigned), void *ctx);
int pngw_row(struct pngw *w, const unsigned *px);
int pngw_close(struct pngw *w);         /* -> 0, -errno (everything freed either way) */
void pngw_free(struct pngw *w);
