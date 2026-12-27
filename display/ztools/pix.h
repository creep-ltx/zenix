/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-pixel's document (DESIGN D134, docs/d134-pixel.md): a picture of at most 128 x 128 pixels with transparency (an
 * icon, a PNG file) or an AmigaOS bitmap font (its characters, one of them open), the drawing in it and the steps back.
 * No system calls, no window: tools/pix-host-test.c builds the same file. */
#pragma once

#define PIX_MAX 128                     /* a picture's side */
#define PIX_GLYPHS 257                  /* 0-255, and 256 the default glyph */
#define PIX_GW 64                       /* a character's widest, and its lines (the reader's) */
#define PIX_INK 0xFF000000u             /* a set pixel of a character; 0 a clear one */
#define PIX_STEPS 100                   /* steps back kept, and their bytes together */
#define PIX_STEPBYTES (256u << 10)

struct pix_glyph { short w, kern, adv; unsigned char have; unsigned char *bits; };  /* bits: h rows of (w + 7) / 8 (0: w 0) */
struct pix_step { short g, w, h, kern, adv; unsigned char have; unsigned n; unsigned *d; };   /* g -1: the picture */
struct pix {
    int font;                           /* 1: a font */
    int w, h;                           /* what is open: the picture, or the character g (w 0: it has no pixels) */
    unsigned *px;                       /* its pixels, 0xAARRGGBB, not premultiplied; room for PIX_MAX * PIX_MAX */
    unsigned state, saved;              /* the state's number; the one that is in the file */
    /* the font */
    char name[26];                      /* "NAME" of NAME.font */
    int base, xsize, style, flags, lo, hi, g;
    struct pix_glyph gl[PIX_GLYPHS];
    /* the steps: st[0..at) back, st[at..n) forward */
    struct pix_step st[PIX_STEPS];
    int nst, at;
    unsigned stbytes, numbers;
    struct pix_step open;               /* pix_begin's */
    unsigned stn[PIX_STEPS];            /* each step's other state's number */
};
struct pix_clip { int w, h; unsigned *px; };

struct pix *pix_new(int w, int h);      /* a clear picture -> 0 no memory */
struct pix *pix_newfont(const char *name, int h, int w);        /* the characters 32-126 and 160-255, empty, w wide */
void pix_free(struct pix *p);
struct pix *pix_read(const unsigned char *d, unsigned n, const char **why);     /* a PNG or a font file */
/* as a file: a PNG, or a font file -> *out (malloc's), *n; 0 or the reason */
const char *pix_write(struct pix *p, unsigned char **out, unsigned *n);
int pix_prop(const struct pix *p);      /* its characters are of different widths */
#define pix_changed(p) ((p)->state != (p)->saved)

/* a change: begin, draw, end (-> 1 when it changed something: a step back is kept) */
int pix_begin(struct pix *p);           /* -> 0, -1 no memory */
int pix_end(struct pix *p);
void pix_back(struct pix *p);           /* the pixels as pix_begin found them: a line's end moved */
int pix_undo(struct pix *p);            /* -> 1 done (another character may be open now) */
int pix_redo(struct pix *p);

void pix_put(struct pix *p, int x, int y, unsigned c);
void pix_line(struct pix *p, int x0, int y0, int x1, int y1, unsigned c);
void pix_box(struct pix *p, int x0, int y0, int x1, int y1, unsigned c, int full);
void pix_oval(struct pix *p, int x0, int y0, int x1, int y1, unsigned c, int full);
void pix_fill(struct pix *p, int x, int y, unsigned c);
void pix_flip(struct pix *p, int down);
int pix_turn(struct pix *p);            /* a quarter right -> 0, -1: a character that is not as wide as it is high */
void pix_shift(struct pix *p, int dx, int dy);  /* what leaves at one side comes in at the other */
void pix_invert(struct pix *p);
int pix_size(struct pix *p, int w, int h, int scale);   /* scale: the pixels stretched, else kept from the top left */
int pix_copy(const struct pix *p, struct pix_clip *c);  /* -> 0, -1 no memory */
void pix_paste(struct pix *p, const struct pix_clip *c);

void pix_open(struct pix *p, int g);    /* the character g open */
void pix_metrics(struct pix *p, int w, int kern, int adv);     /* within its limits */
unsigned pix_glyph_at(const struct pix *p, int g, int x, int y);       /* 1 a set pixel */
/* the picture's colours, the most used first -> how many (at most max) */
int pix_colours(const struct pix *p, unsigned *out, int max);
/* "#RRGGBB", "#RRGGBBAA", "RGB" -> 1 */
int pix_colour(const char *s, unsigned *c);
