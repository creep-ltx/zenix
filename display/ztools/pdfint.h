/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-pdf's renderer inside (pdfdraw.c, pdfrast.c; DESIGN D71 12.5): the display list a page's content becomes. */
#pragma once
#include "pdf.h"
#include "../ttf/ttf.h"

/* a font as the page uses it */
struct pfont {
    struct pobj *dict;                  /* the font's dict (the key) */
    struct ttf t;                       /* its TrueType outlines (embedded, or a fallback file) */
    int have;                           /* 1: t is usable */
    u8 *data;                           /* the embedded font file (owned), 0 for a fallback */
    int cid;                            /* a Type0 font: 2-byte codes (Identity-H/V); its CIDs are glyphs or mapped */
    u16 *cidgid;                        /* CIDToGIDMap as a stream (ncidgid entries), 0: identity */
    u32 ncidgid;
    int symbolic, embedded, type3, fallback_mono;
    int first, nw;
    u16 *w;                             /* simple: the widths of codes first .. first + nw - 1 (1/1000 em) */
    int dw;                             /* the missing width / CID's default (1/1000 em) */
    u32 nwr;
    u32 *wr;                            /* CID widths: (first, last, width) triples */
    u16 uni[256];                       /* simple: a code's Unicode */
    u32 ntu;
    u32 *tu;                            /* ToUnicode: (code, unicode) pairs, sorted by code */
    struct pfont *next;
};

enum { IT_FILL, IT_GLYPH, IT_IMAGE };
struct pitem {
    u8 kind, rule;                      /* rule: 0 nonzero, 1 even-odd */
    u16 pad;
    s32 y0, y1;                         /* the rows it touches (pixels) */
    unsigned colour;                    /* 0xAARRGGBB (A: opacity) */
    s32 cx0, cy0, cx1, cy1;             /* the clip, pixels */
    union {
        struct { u32 first, n; } f;     /* IT_FILL: points [first, first + n) of the list (subpaths split by MARK) */
        struct { struct pfont *font; u16 gid; u16 pad; s32 em64, emx64, x, y; } g;   /* IT_GLYPH: 1/16 pixels */
        struct { unsigned *px; s32 w, h, x, y; } im;   /* IT_IMAGE: already at its size on the page */
    };
};
#define PMARK ((s32)0x80000000)         /* between subpaths in the point list */

struct pdl {
    int w, h;
    struct pitem *it;
    u32 nit, cap;
    s32 *pt;                            /* points: x, y in 1/16 pixels */
    u32 npt, ptcap;
    struct pfont *fonts;
    char notes[160];
    void *gcache;                       /* pdfrast.c's glyph cache */
};
int pdl_add(struct pdl *d, const struct pitem *it);   /* -> 0, -ENOMEM */
int pdl_pt(struct pdl *d, s32 x, s32 y);
void pdl_note(struct pdl *d, const char *what);
void pfont_free(struct pfont *f);
const struct ttf *pdf_fallback(int mono);       /* the fallback font (loaded once), 0 when missing */
