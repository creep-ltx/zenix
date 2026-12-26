/* SPDX-License-Identifier: GPL-2.0-only */
/* PDF written (DESIGN D127 4.4, docs/d127-office.md): pages of text, lines and filled boxes, fonts put in as
 * TrueType subsets (only the glyphs used), the streams deflated (display/ztools/zdefl.c), whole numbers only. Places
 * are in 1/1000 point (a point is 1/72 inch) from the page's upper left corner, down: as programs count. */
#pragma once
#include "libz.h"
#include "../ttf/ttf.h"

#define PW_FONTS 8
#define PW_IMGS 24                      /* pictures on one page */
struct pdfw;
#define PW_A4_W 595276
#define PW_A4_H 841890
#define PW_LETTER_W 612000
#define PW_LETTER_H 792000
/* out: the next bytes of the file -> 0, or < 0: the writing ends with that. title UTF-8, may be 0. -> 0: no memory */
struct pdfw *pw_new(int (*out)(void *ctx, const void *p, unsigned n), void *ctx, const char *title);
/* a font from a .ttf in memory (kept by the caller until pw_end) -> its number, -EINVAL, -ENOMEM */
int pw_font(struct pdfw *p, const unsigned char *ttf, unsigned n, const char *name);
int pw_textw(const struct pdfw *p, int font, int size, const char *s, int n);   /* UTF-8's width, 1/1000 point */
int pw_ascent(const struct pdfw *p, int font, int size);
void pw_page(struct pdfw *p, int w, int h);     /* a new page (the last one ends) */
void pw_text(struct pdfw *p, int font, int size, int x, int y, unsigned rgb, const char *s, int n);     /* y: the
                                         * baseline; size below 0: that size, slanted 12 degrees */
void pw_fill(struct pdfw *p, int x, int y, int w, int h, unsigned rgb);
/* a picture of iw x ih pixels (0x00RRGGBB) in the box x, y, w, h (zenith-write's; at most PW_IMGS a page) */
void pw_image(struct pdfw *p, int x, int y, int w, int h, const unsigned *rgb, int iw, int ih);
void pw_poly(struct pdfw *p, const int *xy, int n, unsigned rgb);        /* a filled shape of n points */
void pw_clip(struct pdfw *p, int x, int y, int w, int h);       /* until pw_unclip: only what is inside shows */
void pw_unclip(struct pdfw *p);
int pw_pages(const struct pdfw *p);
int pw_end(struct pdfw *p);             /* the fonts, the lists; p freed -> 0, -errno: the first failure */
