/* SPDX-License-Identifier: GPL-2.0-only */
/* The PNG decoder of Zenith's picture library (DESIGN D70, docs/d70-zenith.md 6), written from the PNG specification
 * (W3C / ISO 15948): every colour type and bit depth (1-16), PLTE, tRNS, Adam7 interlace, the five filters, each
 * chunk's CRC; the zlib stream through miniz's tinfl (the copy gzip and zup use). No system calls and no libz: Zenith's
 * programs and the PC's test (tools/png-host-test.c) build the same file. Everything read is checked; a damaged or
 * hostile file gives a reason and gives back what it took. */
#pragma once

#define PNG_MAXW 4096           /* pixels across, and lines */
#define PNG_MAXH 4096
#define PNG_MAXBYTES (16u << 20) /* the decoded picture's memory (w * h * 4) */

#define PNG_ALPHA  0x01         /* the picture has transparency (an alpha channel or tRNS) */
#define PNG_LACE   0x02         /* Adam7 interlaced */
#define PNG_CUT    0x04         /* the file ended inside the picture: the rest is transparent black */

struct png {
    int w, h;                   /* pixels */
    int depth, ctype;           /* as IHDR says: bits a sample, colour type (0 grey, 2 RGB, 3 palette, 4 grey+alpha,
                                 * 6 RGBA) */
    unsigned flags;             /* PNG_* */
    unsigned char *rgba;        /* h rows of w pixels, 4 bytes each: R G B A, not premultiplied (alloc's; the caller
                                 * frees it) */
};

/* is it a PNG? (the first 8 bytes) -> 1 or 0 */
int png_kind(const unsigned char *f, unsigned n);
/* the file f (n bytes) -> 0 and p filled, or the reason (nothing kept); alloc and release are the caller's
 * (the decoder takes about 44 KB of work memory while it runs, besides the picture) */
const char *png_decode(const unsigned char *f, unsigned n, struct png *p, void *(*alloc)(unsigned),
                       void (*release)(void *));
