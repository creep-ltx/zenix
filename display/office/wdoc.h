/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-write's document (DESIGN D127 6.4, docs/d127-office.md 20): paragraphs of UTF-8 text with runs of character
 * styles, formats and named styles kept once each in the document's tables, one call that changes a stretch
 * (wd_replace) and gives back what was there, undo made of that; lines and pages (wlay.c), files (wio.c). No system
 * calls here: the host tests build the same files. Lengths on paper are twips (1/20 point); widths along a line
 * 1/1000 point. */
#pragma once
#include "libz.h"
typedef unsigned char u8;
typedef unsigned short u16;

#define WD_PARA 65000                   /* a paragraph's most bytes */
#define WD_STYLES 64
#define WD_FONTS 32
#define WD_TABS 8
#define WD_OBJ 0xFFFC                   /* the character a picture stands at */
#define WD_BREAK 0x0B                   /* a new line inside a paragraph */

/* ---- looks ---- */
enum { WC_BOLD = 1, WC_ITALIC = 2, WC_UNDER = 4, WC_STRIKE = 8, WC_SUPER = 16, WC_SUB = 32, WC_OBJ = 64 };
struct wcs {                            /* a character style: 12 bytes, as in the file */
    u8 font, flags;
    u16 size;                           /* half points */
    unsigned col;                       /* 0 the theme's text, else 0x01RRGGBB; WC_OBJ: the object's number */
    unsigned hi;                        /* the marker's colour, 0 none */
};
enum { WA_LEFT, WA_CENTRE, WA_RIGHT, WA_BOTH };
enum { WL_NONE, WL_BULLET, WL_NUMBER };
enum { WP_KEEP = 1, WP_PAGE = 2 };
struct wpf {                            /* a paragraph's format: 32 bytes */
    u8 align, list, level, flags;
    short left, right, first;
    u16 before, after, line;            /* line: percent (100 single) */
    u8 ntab, pad;
    u16 tab[WD_TABS];                   /* twips from the left margin; the top two bits the kind */
};
enum { WSK_OWN, WSK_BODY, WSK_TITLE, WSK_H1, WSK_H2, WSK_H3, WSK_LIST };
struct wstyle { char name[24]; u16 cs, pf; u8 next, kind; };

struct wrun { u16 at, cs; };
struct wline {                          /* a line of a paragraph laid out */
    u16 start, end;                     /* its bytes (end: after its hanging spaces and its break) */
    int w;                              /* its width without them, 1/1000 point */
    u16 asc, h;                         /* twips: the baseline below its top, its height */
    u16 nsp;                            /* the spaces a justified line stretches */
    u8 last, pad;                       /* the paragraph's last, or ended by a break: never stretched */
};
extern const struct wline wd_noline;    /* the one line of a paragraph there was no memory to lay out */
struct wpara {
    char *t;                            /* never 0; not NUL-ended */
    struct wrun *r;                     /* r[0].at == 0 */
    u16 n, cap, nr, rcap;
    u16 ps, pf;                         /* the named style, the format */
    u16 tb;                             /* a table's number (0: none), and the cell */
    u8 row, col;
    /* wlay.c's */
    const struct wline *ln;
    u16 nl, page, num;                  /* lines (0: not laid out), the page of its first line, its number in a list */
    u8 spell, pad;                      /* the spelling's marks are there (write.c) */
    int h, y;                           /* twips: its height with the space around it; its top on its page */
};
struct wobj { u8 kind; u16 w, h; unsigned len; u8 *data; void *cache; };   /* kind 1: a picture (the file's bytes) */
struct wtable { u16 id, ncol; u16 *colw; };
struct wpage { int p; u16 line; };      /* the first paragraph and line on a page */
struct wsetup {
    int pw, ph, ml, mr, mt, mb, hd, fd; /* paper, margins, the header's and footer's distance: twips */
    u8 landscape, first;                /* first: page 1 shows its number */
    char lang[4];
    char hf[6][80];                     /* the header's left, middle, right; the footer's */
};

struct wpos { int p, o; };
struct wfpara { char *t; struct wrun *r; u16 n, nr, ps, pf, tb; u8 row, col; };
struct wfrag { int n; struct wfpara *p; };      /* p[0] goes on in the paragraph it is put into; the others begin new ones */

struct wundo;
struct wdoc {
    struct wpara **p;
    int np, cap;
    struct wcs *cs; int ncs, ccap;
    struct wpf *pf; int npf, pcap;
    struct wstyle st[WD_STYLES]; int nst;
    char font[WD_FONTS][32]; int nfont;
    struct wobj *obj; int nobj;
    struct wtable *tab; int ntab;
    struct wsetup su;
    /* undo */
    struct wundo *undo, *redo;
    unsigned edits, saved;              /* counts of changes: the document differs from its file when they do */
    int group;                          /* steps begun together are undone together */
    int nomem;                          /* an allocation failed: the change was not made */
    /* layout (wlay.c) */
    int paged;                          /* the paragraphs whose page and place are known */
    struct wpage *pg; int npg, pgcap;
    int changed_from;                   /* the first paragraph a change touched since the view last looked (np: none) */
    void (*touch)(struct wdoc *d, int first, int last, int same);   /* told of each change (0: nobody) */
};

/* ---- wdoc.c ---- */
struct wdoc *wd_new(void);              /* one empty Body paragraph, A4 */
void wd_free(struct wdoc *d);
void wd_lines_free(struct wpara *p);     /* its lines let go (nl 0: not laid out) */
int wd_cs(struct wdoc *d, const struct wcs *c);         /* the style's number (put in when new), -ENOMEM */
int wd_pf(struct wdoc *d, const struct wpf *f);
int wd_font(struct wdoc *d, const char *name);          /* the font's number (WD_FONTS full: 0) */
int wd_style(struct wdoc *d, const char *name);         /* a named style's number, -1 */
int wd_obj(struct wdoc *d, int kind, int w, int h, const u8 *data, unsigned len);       /* -> its number (1..), -ENOMEM */
struct wtable *wd_table(struct wdoc *d, int id);
int wd_table_new(struct wdoc *d, int ncol, const u16 *colw);    /* -> its number */
int wd_cs_at(const struct wdoc *d, struct wpos a);      /* the character style at (a) the byte before, else the one there */
int wd_run(const struct wpara *p, int o);               /* the run byte o lies in */
/* the stretch a..b made into in (0: nothing put in); out (0: not wanted) gets what was there, *end where the new piece ends
 * -> 0, -ENOMEM (nothing changed), -E2BIG (a paragraph would pass WD_PARA: nothing changed) */
int wd_replace(struct wdoc *d, struct wpos a, struct wpos b, const struct wfrag *in, struct wfrag *out, struct wpos *end);
int wd_copy(const struct wdoc *d, struct wpos a, struct wpos b, struct wfrag *out);     /* the stretch as a piece */
void wd_frag_free(struct wfrag *f);
int wd_frag_text(struct wfrag *f, const char *t, int n, int cs, int ps, int pf);  /* plain text (newlines: paragraphs) -> 0, -errno */
char *wd_plain(const struct wfrag *f, int *len);        /* a piece as text (malloc's) */
struct wpos wd_end(const struct wdoc *d);
int wd_cmp(struct wpos a, struct wpos b);
struct wpos wd_next(const struct wdoc *d, struct wpos a);       /* a character on, back (whole UTF-8 characters) */
struct wpos wd_prev(const struct wdoc *d, struct wpos a);
/* the user's changes: each is one step of undo (letters typed in a row go together) */
void wd_begin(struct wdoc *d);          /* what follows until the next wd_begin is undone together */
int wd_edit(struct wdoc *d, struct wpos a, struct wpos b, const struct wfrag *in, struct wpos *end);
int wd_type(struct wdoc *d, struct wpos a, const char *t, int n, int cs, struct wpos *end);    /* text put in at a */
int wd_looks(struct wdoc *d, struct wpos a, struct wpos b, const struct wcs *set, unsigned mask);  /* WM_* of set onto a..b */
int wd_para_set(struct wdoc *d, int first, int last, int ps, const struct wpf *f, unsigned mask);  /* ps -1: kept */
int wd_row_shift(struct wdoc *d, int first, int last, int delta);       /* table cells' row numbers changed: a step */
int wd_setup(struct wdoc *d, const struct wsetup *s);   /* the paper, the header: one step */
int wd_undo(struct wdoc *d, struct wpos *at);           /* -> 1 done (at: where the cursor goes), 0 nothing to undo */
int wd_redo(struct wdoc *d, struct wpos *at);
void wd_forget(struct wdoc *d);         /* the steps let go (a document just read) */
enum { WM_FONT = 1, WM_SIZE = 2, WM_BOLD = 4, WM_ITALIC = 8, WM_UNDER = 16, WM_STRIKE = 32, WM_COL = 64, WM_HI = 128, WM_SUPER = 256, WM_SUB = 512 };
enum { WF_ALIGN = 1, WF_LIST = 2, WF_LEVEL = 4, WF_LEFT = 8, WF_RIGHT = 16, WF_FIRST = 32, WF_BEFORE = 64, WF_AFTER = 128, WF_LINE = 256,
       WF_TABS = 512, WF_KEEP = 1024, WF_PAGE = 2048, WF_ALL = 4095 };
void wd_words(const struct wdoc *d, struct wpos a, struct wpos b, int *words, int *chars);
/* text looked for from `from` on (back: before it), without case when nocase -> 1 and *at, *len bytes; 0 not there */
int wd_find(const struct wdoc *d, const char *what, struct wpos from, int back, int nocase, struct wpos *at, int *len);
unsigned wd_utf8(const char *s, int n, int *len);       /* the code point at s (n bytes left) and its bytes; bad bytes: U+FFFD, 1 */
int wd_put8(char *o, unsigned cp);      /* -> bytes written (1-4) */
unsigned wd_lower(unsigned cp);         /* Latin, Greek, Cyrillic */

/* ---- wlay.c: fonts' widths, lines, pages ---- */
struct wface {                          /* a font's numbers (made by the program from the .ttf, or by a test) */
    u16 upem;
    short asc, desc, gap;               /* font units (desc below 0) */
    u16 lat[224];                       /* the advances of U+0020-00FF */
    u16 *ext;                           /* of WX_N more code points (wl_ext's order), 0: none */
    u16 other;                          /* of any other character */
    int span; short hi;                 /* the height the server's fonts fit into their lines, its part above the baseline */
};
enum { WFA_SANS, WFA_SANS_B, WFA_MONO, WFA_MONO_B, WFA_SERIF, WFA_SERIF_B, WFA_N };
#define WX_N (0x530 - 0x100 + 0x2300 - 0x2000)
int wl_ext(unsigned cp);                /* a code point's place in ext, -1 */
struct wmetric {                        /* a character style measured: made when first met */
    const struct wface *f;
    int size;                           /* 1/1000 point */
    int asc, desc, lineh;               /* twips */
    int adv[224];                       /* 1/1000 point */
};
struct wlay {
    struct wdoc *d;
    const struct wface *face[WFA_N];    /* set by the program; 0: WFA_SANS's */
    const struct wface *(*want)(struct wlay *l, int face);      /* asked once for a face that is not set (0: nobody) -> it, 0 */
    int (*family)(const char *name);    /* a font's name -> 0 sans, 1 mono, 2 serif (0: all sans) */
    struct wmetric **m; int nm;         /* by character style */
    int textw;                          /* the column's width, twips (from the setup) */
};
void wl_init(struct wlay *l, struct wdoc *d);
void wl_free(struct wlay *l);
void wl_reset(struct wlay *l);          /* the setup, a style or a font changed: every line and page is found again */
const struct wmetric *wl_metric(struct wlay *l, int cs);
int wl_adv(const struct wmetric *m, unsigned cp);       /* 1/1000 point */
int wl_break(struct wlay *l, struct wpara *p);  /* p's lines (again) -> 0, -ENOMEM; p->h set */
int wl_colw(const struct wlay *l, const struct wpara *p);       /* the width p's lines have, twips (a cell's, else the column's) */
/* pages found for more paragraphs: until paragraph `until` is placed (-1: all of them) or `budget` paragraphs were
 * laid out -> 1 when every paragraph is placed, 0 more are left, -ENOMEM (what is placed stays) */
int wl_paginate(struct wlay *l, int until, int budget);
int wl_bodyh(const struct wlay *l);
#define WL_CELLPAD 40                   /* twips above and below a table cell's text (100 at its sides) */
int wl_row(struct wlay *l, int k, int *s, int *e);      /* the table row paragraph k is in: its height, its paragraphs */     /* a page's room for text, twips */
/* a line walked piece by piece: words, tabs, objects, each with its place */
struct wseg { int o, n, cs; int x, w; u8 kind; };       /* kind 0 text, 1 a tab, 2 an object, 3 spaces; x, w: 1/1000 point from the column's left */
struct wwalk { struct wlay *l; const struct wpara *p; const struct wline *ln; int o, x, extra, run, first; };
void wl_walk(struct wwalk *w, struct wlay *l, const struct wpara *p, int line);
int wl_seg(struct wwalk *w, struct wseg *s);    /* -> 0: the line's end */
int wl_x(struct wlay *l, const struct wpara *p, int line, int o);       /* where byte o stands on its line, 1/1000 point */
int wl_at(struct wlay *l, const struct wpara *p, int line, int x);      /* the byte nearest to x */
int wl_line_of(const struct wpara *p, int o, int after);        /* the line byte o stands on (after: at a line's end the next one's start) */
/* where a paragraph's line is: its page and its top on it (twips below the paper's top edge) */
void wl_where(struct wlay *l, int para, int line, int *page, int *y);
int wl_label(struct wlay *l, const struct wpara *p, char *o);  /* a list paragraph's label ("1.", a bullet) -> bytes, 0 none */
void wl_hf(const struct wdoc *d, int which, int page, int pages, const char *date, char *o, int cap);  /* hf[which] with &P &N &D put in */

/* ---- wio.c: files ---- */
int wd_pack(const struct wdoc *d, struct wpos cur, int zoom, u8 **out);      /* FORM ZWRT -> its bytes (malloc's), -ENOMEM */
struct wdoc *wd_unpack(const u8 *p, unsigned n, struct wpos *cur, int *zoom);       /* 0: wd_why says it */
extern const char *wd_why;
extern int wd_cut;                      /* paragraphs of the file just read that were too long and cut */
struct wdoc *wd_from_text(const char *t, unsigned n, int markdown);
char *wd_to_text(const struct wdoc *d, int markdown, int *len);
/* a piece as a small FORM ZWRT (the clipboard's rich form) and back, into another document's tables */
int wd_frag_pack(const struct wdoc *d, const struct wfrag *f, u8 **out);
int wd_frag_unpack(struct wdoc *d, const u8 *p, unsigned n, struct wfrag *f);
/* for the readers of other programs' files (docx.c, odt.c) */
void wd_clear(struct wdoc *d);          /* no paragraphs (until wd_done) */
int wd_append(struct wdoc *d, const char *t, int n, const struct wrun *r, int nr, int ps, int pf, int tb, int row, int col);   /* 0, -ENOMEM */
int wd_done(struct wdoc *d);            /* one paragraph at least */
int wd_check(const struct wdoc *d);     /* the tests': everything in the document is in order -> 0, or a line number */
