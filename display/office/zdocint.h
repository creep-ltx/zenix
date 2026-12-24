/* SPDX-License-Identifier: GPL-2.0-only */
/* What xlsx.c and ods.c share (zdoc.c): the zip file, the XML as elements, texts that grow, formulas and names of
 * other programs. Everything read is untrusted: each size has a limit, nothing here calls itself. */
#pragma once
#include "zdoc.h"
#include "yxml.h"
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
#define XATTRS 48
#define XDEEP 100                       /* elements inside each other */
struct xml {
    yxml_t y;
    void (*open)(struct xml *x, const char *el);        /* an element with all its attributes (xa) */
    void (*close)(struct xml *x, const char *el);
    void *u;                            /* the caller's */
    struct sb *to;                      /* texts are put here (0: nowhere) */
    int strip;                          /* names without their prefix (x:c is c) */
    int depth, skip;                    /* skip: elements below this depth are passed over (0: none are) */
    int err;                            /* set by the caller: stop with it */
    struct sb a;                        /* the attributes: name NUL value NUL */
    int na, at[XATTRS][2], pend, inat;
    const char *nm[XDEEP + 1];          /* the open elements' names (yxml moves its own pointer while it reads </x>) */
    unsigned char stack[4096];
};
const char *xa(const struct xml *x, const char *name);  /* an attribute of the element just opened; 0: none */
int xa_int(const struct xml *x, const char *name, int none);
int xa_on(const struct xml *x, const char *name, int none);     /* "1", "true" ... */

/* ---- numbers, formulas, names ---- */
int zd_milli(const char *s, const char **end);  /* "2.5cm" -> 2500, *end at "cm"; within +-2000000000 */
/* a number of a file; `round`: 17 digits of a double given back their 15 -> 1 */
int zd_num(const char *s, int n, int round, struct val *v);
struct zname { char *name; char *text; int sheet, ok; };        /* a name for cells: sheet -1 everywhere; ok -1 not looked at yet */
struct zform {                          /* the formulas of one file */
    struct filejob *j;
    struct zname *nm; int nnm;
    char **full; int nfull;             /* the sheets' names as the file has them (where ours is another), by number */
    struct sb t, u;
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
/* a sheet's name others take: put into the book for the time of writing (zd_names_back) -> 0, -ENOMEM */
int zd_names_out(struct filejob *j, char (**old)[32]);
void zd_names_back(struct filejob *j, char (*old)[32]);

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
};
int zo_open(struct zout *o, struct filejob *j);
void zo_begin(struct zout *o, const char *name, int stored);
void zo_end(struct zout *o);
void zo_put(struct zout *o, const char *t, int n);
void zo_s(struct zout *o, const char *t);
void zo_f(struct zout *o, const char *fmt, ...) __attribute__((format(printf, 2, 3)));  /* 300 bytes at most */
void zo_esc(struct zout *o, const char *t, int n, int xls);     /* text as XML has it; xls: _x0007_ for what XML has not */
int zo_close(struct zout *o);           /* -> 0, -errno (the file gone) */
#define XMLHEAD "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
int zd_width_u(int milli_in);           /* a column's width in 1/1000 inch -> 1/8 digits */
int zd_u_width(int u);                  /* ... and back */

/* a sheet's filled cells row by row, the store being by columns: 32 rows at a time */
struct walk { struct book *b; int sh, rows, cols, row, i, n; int *c; };
int wk_open(struct walk *w, struct book *b, int sh);
int wk_row(struct walk *w);             /* the next row that has something in it, -1 none */
const struct cell *wk_cell(struct walk *w, int *c);     /* the row's next filled cell, 0 none */
void wk_close(struct walk *w);

int xlsx_read(struct filejob *j);
int xlsx_write(struct filejob *j);
int ods_read(struct filejob *j);
int ods_write(struct filejob *j);
