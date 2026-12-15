/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-pdf's renderer (DESIGN D71 12.5, docs/d71-zenith-tools.md): a PDF read from the specification (ISO 32000-1),
 * GPL-2.0-only, no library of another project. pdfobj.c: the file (xref tables and streams, object streams, a broken
 * xref rebuilt), objects, stream filters, the pages. pdfdraw.c: a page's content into a display list (paths in device
 * pixels, glyphs, images) and its text. pdfrast.c: the display list drawn into strips of ARGB pixels (paths filled
 * with 4 x 16 samples a pixel, glyphs through the TrueType rasteriser display/ttf/ttf.c, images scaled). Numbers are
 * fixed point (16.16): Zenix's programs have no floating point. Everything read from the file is checked. */
#pragma once
#include "libz.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef int s32;
typedef short s16;
typedef long long s64;
typedef unsigned long long u64;
#define FX(n) ((s32)(n) * 65536)
static inline s32 fxmul(s32 a, s32 b) { return (s32)(((s64)a * b) >> 16); }
static inline s32 fxdiv(s32 a, s32 b) { return b ? (s32)(((s64)a << 16) / b) : 0; }

/* ---- objects ---- */
enum { PO_NULL, PO_BOOL, PO_NUM, PO_STR, PO_NAME, PO_ARR, PO_DICT, PO_REF, PO_STREAM, PO_OP };
struct pobj {
    u8 t, isint;
    u16 n;                              /* items of an array; pairs of a dict (or a stream's dict) */
    union {
        s32 v;                          /* PO_NUM 16.16, PO_BOOL 0/1 */
        struct { char *s; u32 len; } s; /* PO_STR, PO_NAME (0-terminated too), PO_OP */
        struct pobj *a;                 /* PO_ARR: n items; PO_DICT, PO_STREAM: 2n (a name, a value) */
        struct { u32 num, gen; } r;     /* PO_REF */
    };
    u32 soff, slen;                     /* PO_STREAM: its data's offset in the file (or in an object stream: none) */
};
#define PDF_MAXOBJ 200000

struct pdf {
    int fd;
    u32 size;
    /* the cross-reference: an object's place */
    u32 nobj;
    u32 *off;                           /* type 1: the offset; type 2: the object stream's number */
    u16 *gen;                           /* type 2: the index in the object stream */
    u8 *type;                           /* 0 free, 1 in the file, 2 in an object stream */
    u8 *seen;                           /* (while the xref is read: the entries a newer section gave) */
    struct pobj **cache;                /* objects read (an arena's) */
    struct pobj *trailer;
    /* the arena: objects and strings of this document, freed at once */
    struct arena *ar;
    /* the pages */
    u32 npages;
    struct pobj **page;                 /* the page dicts */
    struct pobj **pres;                 /* their resources (inherited) */
    s32 (*box)[4];                      /* their MediaBox (CropBox when given), 16.16 */
    u16 *rot;                           /* their /Rotate (0, 90, 180, 270) */
    int encrypted, depth;
    char why[96];                       /* the reason a call failed */
    u32 maxstream;                      /* a decoded stream's limit (bytes) */
};
int pdf_open(struct pdf *p, const char *path);   /* -> 0, -errno (why set) */
void pdf_close(struct pdf *p);
struct pobj *pdf_get(struct pdf *p, u32 num);    /* an object by number (0: none) */
struct pobj *pdf_res(struct pdf *p, struct pobj *o);   /* a reference followed (any depth), else o */
struct pobj *pdf_dget(struct pdf *p, struct pobj *d, const char *key);   /* a dict's (or stream's) value, followed */
s32 pdf_num(struct pobj *o, s32 dflt);
int pdf_int(struct pobj *o, int dflt);
int pdf_isname(struct pobj *o, const char *n);
u8 *pdf_stream(struct pdf *p, struct pobj *s, u32 *len);   /* decoded, malloc'd (caller frees); 0 and why */
void *pdf_alloc(struct pdf *p, u32 n);           /* from the document's arena, cleared */

/* a lexer over bytes in memory (content streams, object streams, a window of the file) */
struct plex {
    struct pdf *p;
    const u8 *b;
    u32 n, i;
    int more;                           /* the bytes ran out before the object ended */
};
int plex_obj(struct plex *l, struct pobj *o, int depth);   /* the next object (or operator: PO_OP) -> 1, 0 the end */

/* ---- a page drawn: the display list (pdfdraw.c) ---- */
struct pfont;
struct pdl;
struct ptext { u32 n, cap; u16 *ch; s32 *x, *y, *w, *h; };   /* the page's characters (Unicode) and boxes, pixels */
/* the page's content interpreted at a scale (pixels per point, 16.16), rotated by its /Rotate -> the display list
 * (0 and why), its size in pixels; text is collected when t is not 0 */
struct pdl *pdf_page(struct pdf *p, u32 page, s32 scale, int *w, int *h, struct ptext *t);
void pdl_free(struct pdl *d);
void ptext_free(struct ptext *t);
/* rows y0 .. y0 + h - 1 of the page drawn into argb (w x h, 0xAARRGGBB premultiplied, white first) */
void pdl_draw(struct pdl *d, unsigned *argb, int w, int y0, int h);
const char *pdl_notes(struct pdl *d);   /* what was left out on this page ("shading drawn flat, ..."), "" none */
/* the fonts' files (a fallback TrueType font for those not embedded): the caller sets these before pdf_page */
extern const char *pdf_font_sans, *pdf_font_mono, *pdf_font_serif;
/* a picture's bytes (DCT) decoded to w x h ARGB (the caller's decoder: zenith-pdf's through /lib/img/jpeg); 0 none */
extern unsigned *(*pdf_jpeg)(const u8 *d, u32 n, int w, int h);
