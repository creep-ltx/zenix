/* SPDX-License-Identifier: GPL-2.0-only */
/* What xlsx.c and ods.c share (zdoc.c): the zip file, the XML as elements, texts that grow, formulas and names of
 * other programs. Everything read is untrusted: each size has a limit, nothing here calls itself. */
#pragma once
#include "zdoc.h"
#include "iff.h"
#include "arc.h"

/* ---- a text that grows ---- */
struct sb { char *p; int n, cap, err; };        /* p NUL-ended when it is not 0 */
#define SB_MAX (32 << 20)
void sb_put(struct sb *s, const char *t, int n);
void sb_puts(struct sb *s, const char *t);
void sb_c(struct sb *s, int c);
void sb_zero(struct sb *s);
void sb_free(struct sb *s);
/* room for one more of sz bytes after n of them in *p (its room doubles) -> 0, -ENOMEM */
int zd_grow(void *p, int n, int sz);

/* ---- the file read ---- */
struct xml;
struct zin {
    struct filejob *j;
    int fd, bad, pct;                   /* bad: a member could not be kept (memory) */
    unsigned long got, total;           /* bytes read of the file; bytes unpacked so far */
    struct arcsrc src;
    struct arcent *m;                   /* its members */
    int n;
};
int zi_open(struct zin *z, struct filejob *j);  /* -> 0, -errno (j->why) */
void zi_close(struct zin *z);
int zi_find(const struct zin *z, const char *name);     /* without case; -1 none */
int zi_like(const struct zin *z, const char *start);    /* how many members begin so */
/* the member's elements to x's functions -> 0, -errno (j->why); -ENOENT: there is none */
int zi_xml(struct zin *z, const char *name, struct xml *x);

/* ---- XML as elements ---- */
/* read a tag at a time from the pieces the zip reader gives (up to 32 KB): a tag is taken where it lies, only one that
 * two pieces share is put together first. A tenth of the time of a reader that takes byte after byte */
#define XATTRS 48
#define XDEEP 100                       /* elements inside each other */
#define XTAG (256 << 10)                /* the longest tag */
struct xml {
    void (*open)(struct xml *x, const char *el);        /* an element with all its attributes (xa) */
    void (*close)(struct xml *x, const char *el);
    /* asked first at a tag of one letter that lies in the piece p..e with all that follows: -> the bytes it dealt with,
     * 0 none (then it comes as any element). Only for elements inside the one at depth `in` */
    int (*quick)(struct xml *x, const char *p, const char *e);
    int in;
    void *u;                            /* the caller's */
    struct sb *to;                      /* texts are put here (0: nowhere) */
    int strip;                          /* names without their prefix (x:c is c) */
    int depth, skip;                    /* skip: elements below this depth are passed over (0: none are) */
    int err;                            /* set by the caller: stop with it */
    struct sb a;                        /* the attributes' values, a NUL after each */
    int na;
    struct { const char *name; int n, at; } at[XATTRS];     /* the name (n bytes, where it lies in the file's piece), its value in a */
    int len;                            /* the length of the name open and close are told */
    struct sb part;                     /* a tag (or & and what follows) whose end is in the next piece */
    int pos, quote, roots;              /* how far it was looked through */
    int nn, nat[XDEEP + 1];             /* the open elements' names in ns */
    char ns[2048];
};
void zx_begin(struct xml *x);           /* (zi_xml's steps, for the tests too) */
int zx_feed(struct xml *x, const char *p, int n);       /* -> 1 go on, 0 stop: x->err */
int zx_end(struct xml *x);              /* -> 1: it was cut short */
const char *xa_n(const struct xml *x, const char *name, int n);
#define xa(x, name) xa_n(x, "" name, (int)sizeof(name) - 1)        /* an attribute of the element just opened; 0: none */
int xa_num(const char *s, int none);
int xa_yes(const char *s, int none);
#define xa_int(x, name, none) xa_num(xa(x, name), none)
#define xa_on(x, name, none) xa_yes(xa(x, name), none)     /* "1", "true" ... */

/* ---- numbers, formulas, names ---- */
int zd_milli(const char *s, const char **end);  /* "2.5cm" -> 2500, *end at "cm"; within +-2000000000 */
/* a number of a file; `round`: 17 digits of a double given back their 15 -> 1 */
int zd_num(const char *s, int n, int round, struct val *v);
struct zname { char *name; char *text; int sheet, ok, kept; };  /* a name for cells: sheet -1 everywhere; ok -1 not looked at yet; kept: the book has it */
struct zform {                          /* the formulas of one file */
    struct filejob *j;
    struct zname *nm; int nnm;
    char **full; int nfull;             /* the sheets' names as the file has them (where ours is another), by number */
    struct sb t, u, q;
    u8 *code;                           /* FX_CODE bytes */
};
int zf_init(struct zform *f, struct filejob *j);        /* 0, -ENOMEM */
void zf_free(struct zform *f);
int zf_name(struct zform *f, const char *name, const char *text, int sheet);
int zf_sheet(struct zform *f, int sh, const char *name);        /* the sheet sh gets this name, or one like it -> 0, -errno */
/* a file's formula, in our language but for the names -> f->code, its length; 0: Sheet cannot compute it */
int zf_compile(struct zform *f, const char *text, int sh);
/* ours in the file's language: Excel's prefixes, or OpenFormula's [.A1] */
void zf_out(const char *t, struct sb *o, int ods);
void zd_left(struct filejob *j, int l);
int zd_shown_look(const struct book *b, int style);     /* a look that is seen in an empty cell: a ground, lines */
int zd_format(struct filejob *j, const char *code);     /* -> the book's number for it; what Sheet cannot show: General */
/* a chart read: its series' references gathered part by part, then put on the sheet */
struct zchart { struct zform *f; int sh, kind, flags, nser, len, bad; u8 code[CH_CODE]; };
void zc_begin(struct zchart *z, struct zform *f, int sh);
int zc_ref(struct zchart *z, const char *t, struct area *a);
void zc_part(struct zchart *z, int k, const char *t, int lit);
int zc_end(struct zchart *z, const struct area *place, const char *title);
/* a sheet's name others take: put into the book for the time of writing (zd_names_back) -> 0, -ENOMEM */
int zd_names_out(struct filejob *j, char (**old)[32]);
void zd_names_back(struct filejob *j, char (*old)[32]);

/* a filter's condition read: n texts in t, a NUL after each, for the column at (from the area's first one) -> 0, -ENOMEM */
int zd_fcol(struct sheet *h, int at, int kind, int both, int top, int n, const struct sb *t);
struct pageset *zd_page(struct filejob *j, int sh);      /* how the sheet is printed, to be changed: the usual at first; 0: no memory */
/* a condition of a file, op "<" and its value 0 or "a text": a colour by it for the area; what cannot be is left out */
struct zout;
int zd_rule(struct filejob *j, const struct area *a, const char *op, const char *v, unsigned fg, unsigned bg);     /* 0, -ENOMEM */
void zo_rule(struct zout *o, const struct crule *k, int ods);   /* its value as a file has it */
int zd_span(const char *s, const char *set, int in);     /* s's first bytes that are in the set (in 1) or are not (0) */
int zd_rows_end(const struct sheet *h);          /* past the last row that is hidden or has a height of its own */
const char *zd_part(const struct crule *k);     /* *abc*: abc (static); 0: no such condition */
struct sheet *zd_filter(struct filejob *j, int sh, const struct area *a);      /* the sheet's filter begun; 0: none there */
/* a condition's text ">5" -> its operator (OP_EQ ..), its value as a file has it in t (cap) */
int zd_crit(const char *s, char *t, int cap);

/* ---- the file written ---- */
struct zdefl;
struct zout {
    struct filejob *j;
    int fd, err;
    unsigned at;                        /* bytes written */
    struct zdefl *z;
    unsigned crc, size, packed, head;   /* the open member's */
    int stored, n;
    struct sb dir;                      /* the directory at the end */
    int bn;
    char b[1024];                       /* the member's next bytes */
    char real[ZPATH_MAX], tmp[ZPATH_MAX];       /* iff_open's */
};
int zo_open(struct zout *o, struct filejob *j);
void zo_begin(struct zout *o, const char *name, int stored);
void zo_end(struct zout *o);
void zo_put(struct zout *o, const char *t, int n);
void zo_s(struct zout *o, const char *t);
/* a text between two others, a number between two: what each cell has, without printf */
void zo_3(struct zout *o, const char *a, const char *b, const char *c);
void zo_d(struct zout *o, const char *a, int v, const char *c);
void zo_f(struct zout *o, const char *fmt, ...) __attribute__((format(printf, 2, 3)));  /* 700 bytes at most */
void zo_esc(struct zout *o, const char *t, int n, int xls);     /* text as XML has it; xls: _x0007_ for what XML has not */
int zo_close(struct zout *o);           /* -> 0, -errno (the file gone) */
#define XMLHEAD "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
int zd_width_u(int milli_in);           /* a column's width in 1/1000 inch -> 1/8 digits */
int zd_u_width(int u);                  /* ... and back */

int zc_points(const struct book *b, int sh, const u8 *tok);     /* a series' cells that are used, 200 at most */
void zc_out(struct zout *o, const struct book *b, int sh, const u8 *tok, int ods);      /* a series' reference */
/* a sheet's filled cells row by row, the store being by columns: 32 rows at a time */
struct wkcol { int t, c; };             /* a column and its next block of rows that holds anything */
struct walk { struct book *b; int sh, rows, cols, row, i, n; int *c; struct wkcol *h; int hn; };
extern unsigned wk_steps;               /* the walker's steps so far (the host test holds them against the cells) */
int wk_open(struct walk *w, struct book *b, int sh);
int wk_row(struct walk *w);             /* the next row that has something in it, -1 none */
const struct cell *wk_cell(struct walk *w, int *c);     /* the row's next filled cell, 0 none */
void wk_close(struct walk *w);

int xlsx_read(struct filejob *j);
int xlsx_write(struct filejob *j);
int ods_read(struct filejob *j);
int ods_write(struct filejob *j);
