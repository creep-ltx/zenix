/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* Chunky BitMaps for the guest's programs, a graphics card's (DESIGN D137, docs/d137-zine-rtg.md): a private interface of
 * the runtime, zscreen.library and cybergraphics.library, built and shipped together (CX_ABI). The drawing is in
 * cybergraphics.library, so a program that never opens it pays one compare a call. Plain types only.
 *
 * The mark is the BitMap's pad word: 0xC000 | palette << 4 | format. Planes[0] are the pixels, the other planes 0; Depth
 * 8, 16 or 32; BytesPerRow a row's bytes. A planar BitMap of 8 planes with rubbish in pad has a second plane. */
#define CX_ABI 1
#define CX_LUT8 0                       /* the formats: a byte a pixel, the palette's colour */
#define CX_RGB16 1                      /* 5-6-5, big-endian */
#define CX_ARGB32 2                     /* 0x..RRGGBB */
#define CX_NPAL 5                       /* palettes: four screens' and the last, the desktop's and everybody else's */
#define CX_DESK 4
#define CX_PAD(fmt, slot) ((unsigned short)(0xC000u | (unsigned)(slot) << 4 | (unsigned)(fmt)))
#define CX_BYTES(fmt) (1u << (fmt))     /* a pixel's */
#define CX_DEPTH(fmt) (8u << (fmt))     /* its bits: 8, 16, 32, as CyberGraphX says it (CYBRMATTR_DEPTH) */
#define CX_IDS 0x50000000u              /* the modes' IDs: CX_IDS | size << 16 | format << 8 */

struct cx_clip { short dx, dy, x0, y0, x1, y1; };      /* bshare.h's zdclip begins so: x0..x1, y0..y1 inclusive */
struct cx_ops {
    unsigned abi;
    /* the coordinates of all but bits, blit and scale are inside the BitMap and the clip; mode a RastPort's DrawMode, mask its
     * write mask (it counts in CX_LUT8 only); pens become the BitMap's palette's colours when they are drawn */
    void (*fill)(unsigned char *bm, int x0, int y0, int x1, int y1, unsigned pen, unsigned mode, unsigned mask);
    void (*pat)(unsigned char *bm, int x0, int y0, int x1, int y1, const unsigned char *rp, unsigned pen, unsigned mode);
    void (*bits)(unsigned char *bm, int x, int y, int w, int h, const unsigned char *src, int mod, int bit, unsigned fg,
                 unsigned bg, unsigned mode, unsigned mask, const struct cx_clip *c);  /* a one-plane picture in two pens (src 0: none set) */
    void (*dot)(unsigned char *bm, int x, int y, unsigned pen, unsigned mode, unsigned mask);
    unsigned (*get)(const unsigned char *bm, int x, int y);    /* the pen whose colour it is, else the nearest */
    /* between any two BitMaps of which one at least is chunky, inside both; a minterm other than a copy works on the pixels'
     * values, a source of one plane is all ones or zeros then (a mask) */
    void (*blit)(const unsigned char *s, int sx, int sy, unsigned char *d, int dx, int dy, int w, int h, unsigned mt, unsigned mask);
    void (*scale)(const unsigned char *s, int sx, int sy, int sw, int sh, unsigned char *d, int dx, int dy, int dw, int dh);
    unsigned *(*pal)(int slot);         /* a palette, 256 longs 0x00RRGGBB; changed: palnew */
    void (*palnew)(int slot);
    int (*mode)(unsigned id, int *w, int *h);  /* one of the modes: its format, or -1 */
    unsigned (*next)(unsigned id);      /* the mode after it (0: the first), 0 at the end */
    void (*name)(unsigned id, char *d);        /* its name, at most 31 bytes */
    int *locked;                        /* BitMaps locked now (LockBitMapTagList) */
    int *touched;                       /* the program has had a BitMap's address: it may write there at any time */
};
struct cx_rt {                          /* what cybergraphics.library is given (cx_setup, its vector -30) */
    unsigned abi;
    unsigned char *gfx, *intui;
    void (*say)(const char *s);
    void (*drew)(unsigned char *bm, int x0, int y0, int x1, int y1);   /* pixels written there without graphics.library */
    void (*whole)(void);                /* every window's canvas holds its picture whole (before an address is given) */
    unsigned char *(*win_bm)(unsigned char *bm, int *x, int *y);  /* a window's BitMap: the window's place on its screen (else 0) */
};
extern const struct cx_ops *gx_cx;     /* the runtime's: 0 until the library is loaded on a display that can show them */
static inline int cx_mark(const unsigned char *bm)     /* its format + 1, 0 a planar one */
{
    unsigned p = *(const unsigned short *)(bm + 6);
    return (p & 0xFF0C) == 0xC000 && (p & 3) < 3 && !*(const unsigned *)(bm + 12) ? (int)(p & 3) + 1 : 0;
}
/* (the desktop's own BitMap has no pixels to give: drawing there draws nothing) */
static inline int cx_fmt(const unsigned char *bm) { return *(const unsigned *)(bm + 8) ? cx_mark(bm) : 0; }
