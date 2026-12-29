/* SPDX-License-Identifier: GPL-2.0-only */
/* The office suite's formula engine and its sheets (DESIGN D127 5.2-5.3, docs/d127-office.md): cells of exact
 * decimals, text, yes/no and errors; formulas compiled once into a small byte code, their text made again from it;
 * recalculation of what changed only, in dependency order, without recursion (a loop is #CYCLE!, never a hang).
 *   fxcomp.c   text -> byte code -> text, references moved, a foreign byte code checked
 *   fxeval.c   the byte code run; the operators; fxfn.c the functions
 *   numfmt.c   numbers, dates and times as text by a format code; typed text as a value
 *   book.c     sheets, cells, undo, rows and columns inserted and removed
 *   series.c   a column or row that goes on: 1, 2, 3; Monday, Tuesday
 *   filter.c   rows that are not shown, by hand or by a filter
 *   chart.c    what a document keeps of a chart
 *   recalc.c   who depends on whom, recalculation
 *   bookio.c   the native file (FORM ZSHT) and CSV
 * Built on the PC too (tools/office-host-test.sh). No recursion anywhere: the 68k's stacks are small. */
#pragma once
#include "libz.h"
#include "../lib/zdec.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long long u64;
#define FAST __attribute__((optimize("O2")))    /* (a document's opening waits for it) */

#define FX_ROWS 1048576                 /* as Excel's: A1 .. XFD1048576 */
#define FX_COLS 16384
#define FX_SHEETS 250
#define FX_TEXT 8192                    /* a formula's longest text */
#define FX_STR 32767                    /* a cell's longest text, bytes */
#define FX_CODE 16384                   /* the longest byte code */
#define FX_NEST 64                      /* functions and parentheses inside each other */
#define FX_STACK 300                    /* values waiting while a formula runs */

/* ---- values ---- */
enum { VT_EMPTY, VT_NUM, VT_STR, VT_BOOL, VT_ERR,     /* (a file's numbers: frozen) */
       VT_AREA,                         /* only while a formula runs: p at an area's operand in the byte code */
       VT_MISS };                       /* an argument left out */
enum { E_NULL = 1, E_DIV0, E_VALUE, E_REF, E_NAME, E_NUM, E_NA, E_CYCLE, E_MEM, E_N };       /* (frozen) */
struct val {
    union {
        struct dec d;                   /* VT_NUM */
        struct {
            union { u64 m; const char *s; const u8 *p; int i; };     /* VT_STR (NUL-ended), VT_AREA, VT_BOOL and VT_ERR */
            short len;                  /* VT_STR: its bytes */
            u8 neg, t;                  /* VT_* (struct dec's t) */
        };
    };
};
extern const char *const fx_errname[E_N];

/* ---- the byte code (a file's numbers: frozen, only added to) ---- */
enum {
    OP_NUM = 1,     /* u64 mantissa, s16 exponent (a formula's numbers have no sign) */
    OP_INT,         /* u16 */
    OP_STR,         /* u8 length, bytes */
    OP_BOOL,        /* u8 */
    OP_ERR,         /* u8 E_* */
    OP_MISS,
    OP_PAREN,       /* kept for the text: ( the value before ) */
    OP_REF,         /* a cell's value: u16 col | FXR_*, u32 sheet << 24 | row */
    OP_REFR,        /* the same as a function's argument: the cell itself */
    OP_AREA,        /* two of them (the second's sheet byte 0) */
    OP_NAME,        /* u8 length, a name nobody knows: #NAME? */
    OP_ADD = 16, OP_SUB, OP_MUL, OP_DIV, OP_POW, OP_CAT, OP_EQ, OP_NE, OP_LT, OP_GT, OP_LE, OP_GE,
    OP_NEG, OP_PLUS, OP_PCT,
    OP_FN = 32,     /* u8 FN_*, u8 arguments */
    OP_XFN,         /* u8 arguments, u8 length, a function nobody knows: #NAME? */
    OP_JZ,          /* u16 where to go when the value is false (IF) */
    OP_JMP,         /* u16 */
    OP_JNE,         /* u8 (1 any error, 2 #N/A only), u16: there unless the value is such an error */
    OP_LIST,        /* {1,2;3,4}: u8 length, u8 columns, then the values row by row: OP_NUM, OP_INT (OP_NEG before a negative
                     * one), OP_STR, OP_BOOL, OP_ERR */
    OP_LIFT,        /* inside SUMPRODUCT: the operator or function that follows is computed for each cell of an area it is given */
    OP_END };
#define FXR_CABS 0x8000                 /* $A */
#define FXR_RABS 0x4000                 /* A$1 */
#define FXR_COL  0x3FFF
#define FXS_OWN  0                      /* the sheet byte: the formula's own sheet; n: sheet n - 1; gone: #REF! */
#define FXS_GONE 255
#define FX_SCR   253                    /* the sheet (never one of the document's) where lists and what is computed of them lie
                                         * while a formula runs: areas like any other */

struct area { int sh, r0, c0, r1, c1; };        /* both corners inside */

/* ---- the book ---- */
struct cell;
struct form {                           /* a formula */
    struct form *next, *prev;           /* the list of the ones to compute */
    struct cell *cell;
    unsigned row;
    u16 col;
    u8 sheet, flags;                    /* FF_* */
    u16 len;
    u8 code[];
};
#define FF_DIRTY 1
#define FF_BUSY  2                      /* being computed: met again it is a loop */
#define FF_VOL   4                      /* NOW, TODAY, RAND: computed again at F9 and at open */
#define FF_CYCLE 8
struct cell {
    struct val v;                       /* (VT_STR: malloc's) */
    struct form *f;
    u16 style;
};
#define CHUNK 32
struct chunk {                          /* 32 cells of a column, one below the other */
    u8 used, dirty;                     /* cells with something in them; formulas waiting */
    struct cell c[CHUNK];
};
struct column { struct chunk **ch; int n; };    /* ch[row / CHUNK] */
struct sheet {
    char name[32];
    struct column *col;
    int ncol;
    u16 *colw; int ncolw;               /* the columns' widths in 1/8 characters (0: the default), CW_HID: not shown */
    u8 *rowh; int nrowh;                /* the rows' heights in text lines (0: one, or as its broken texts need): RH_* */
    int cr, cc, ar, ac, top, left;      /* the cursor, the selection's other corner, the first cell shown */
    int fr, fc;                         /* rows and columns that stay */
    unsigned *hid; int nhid;            /* rows not shown: bit r & 31 of hid[r / 32], for the first nhid rows (0: all are) */
    struct filter *flt;
    struct chart **ch; int nch;         /* the charts lying on it (0: a place left empty) */
    struct crules *rules;               /* colours by what a cell says (0: none) */
    struct pageset *pr;                 /* how it is printed (0: all of it, A4 upright, fitted to the width) */
    int (*mg)[4]; int nmg;              /* cells that are one: first row and column, last ones; what it says is its first cell's (what
                                         * a file has under the others stays there, not shown). None over another, none of one cell */
};
#define MG_MAX 500
struct fcol {                           /* a filter's condition on one column */
    struct fcol *next;
    u16 col;
    u8 kind, both, top;                 /* FK_* (a file's numbers: frozen); both conditions, or one; FT_* */
    u16 n;                              /* how many texts; FK_TOP: how many rows */
    int len;                            /* of t */
    char t[];                           /* the texts, a NUL after each */
};
enum { FK_LIST = 1,                     /* the texts to show, as fl_key gives them ("" the empty cells) */
       FK_COND,                         /* one or two conditions as COUNTIF has them: ">5", "=a*", "<>"; the sign is '.' */
       FK_TOP };                        /* the largest n */
#define FT_BOTTOM  1                    /* the smallest */
#define FT_PERCENT 2                    /* n in 100 of them */
struct filter { int r0, c0, r1, c1; struct fcol *col; };        /* its headings are row r0 */
#define RH_LINES 63                     /* a row's height: how many lines, */
#define RH_OLD 64                       /* the program's own: to be found again, */
#define RH_HAND 128                     /* set by hand (else the program's, never in a file) */
#define RH_MAX 30
static inline int bk_hand(const struct sheet *s, int r) { return r < s->nrowh && s->rowh[r] & RH_HAND ? s->rowh[r] & RH_LINES : 0; }    /* 0: not by hand */
struct style {                          /* a cell's look; equal ones are shared (the book's table; 0 the plain one) */
    u16 fmt;                            /* the book's format codes */
    u8 align;                           /* 0 by its kind, 1 left, 2 middle, 3 right */
    u8 flags;                           /* ST_* */
    unsigned fg, bg;                    /* 0x01RRGGBB; 0: the theme's */
};
#define ST_BOLD 1
#define ST_ITALIC 2
#define ST_UNDER 4
#define ST_WRAP 8                       /* a text broken into lines, the row as high as they need */
#define ST_LINE_T 16                    /* lines around it */
#define ST_LINE_B 32
#define ST_LINE_L 64
#define ST_LINE_R 128

struct ustep;
struct tile;
struct tmpblk;
/* a name for cells: in a formula it is the cells, with $ and their sheet; such a reference is shown by its name */
struct aname { char s[32]; struct area a; };
#define FX_NAMES 1000
struct book {
    struct sheet *sh[FX_SCR + 1];       /* (FX_SHEETS of them, and the one for lists) */
    int nsh;
    struct aname *nm; int nnm;          /* the names, in the order they came */
    struct style *style; int nstyle;
    char **fmt; int nfmt;               /* the format codes; FMT_N built in first */
    char point;                         /* the decimal point, '.' or ',' (then ';' between arguments) */
    struct form *dirty, *dirty_end;
    struct tile *tile[512];             /* who reads what (book.c) */
    struct form **wide; int nwide, cwide;   /* formulas that read big areas */
    /* the program's, told of every cell whose value or look changed; row -1: rows, columns, widths or the sheets did
     * (0: nobody) */
    void (*touch)(struct book *b, int sh, int r, int c);
    int (*now)(int *day, int *sec);     /* the local time: days since 1899-12-30, seconds since midnight */
    unsigned rnd;                       /* RAND's state */
    /* undo */
    struct ustep *undo, *redo, *cur;
    int nundo;
    unsigned edits, saved, states;      /* the state shown and the one saved ("changed" when they differ), each a number
                                         * of its own; states: the last one given */
    unsigned evals;                     /* formulas computed (the tests read it) */
    /* the area where a formula's texts live while it runs */
    struct tmpblk *tmp;
    int scr, scrows;                    /* FX_SCR: the next free column; the rows used at most */
    int err;                            /* -errno of the last failure inside a step */
    unsigned clip;                      /* the clipboard's file: the clipboard's serial (0: a document) */
};

/* a chunk's cell i: the place from a table (18 bytes each: the compiler would multiply, 44 cycles on a 68030) */
extern const u16 bk_off[CHUNK];
#ifdef __mc68000__
#define CELL_AT(h, i) ((struct cell *)((char *)(h)->c + bk_off[i]))
#else
#define CELL_AT(h, i) (&(h)->c[i])
#endif
static inline struct cell *bk_cell(const struct book *b, int sh, int r, int c)        /* 0: nothing there */
{
    if (sh >= b->nsh && sh != FX_SCR) return 0;
    const struct sheet *s = b->sh[sh];
    if (c >= s->ncol) return 0;
    const struct column *k = &s->col[c];
    int i = (int)((unsigned)r / CHUNK);
    if (i >= k->n || !k->ch[i]) return 0;
    return CELL_AT(k->ch[i], (unsigned)r % CHUNK);
}
struct book *bk_new(void);              /* one empty sheet; 0: no memory */
void bk_free(struct book *b);
struct cell *bk_make(struct book *b, int sh, int r, int c);            /* 0: no memory */
int bk_sheet_add(struct book *b, const char *name, int at);            /* -> its number, -errno; at -1: the end */
int bk_sheet_del(struct book *b, int sh);
int bk_sheet_find(const struct book *b, const char *name, int n);      /* -1: none */
void bk_extent(const struct book *b, int sh, int *rows, int *cols);    /* one past the last used cell */

/* a step that is undone whole: everything set between bk_begin and bk_end; bk_end computes what depends on it */
int bk_begin(struct book *b, const char *what);
int bk_end(struct book *b);             /* -> 0, -errno: the first failure inside (what was done stays, undoable) */
int bk_input(struct book *b, int sh, int r, int c, const char *text);  /* as typed: a number, a date, =a formula ... */
/* a formula's text wrong (bk_input's -EINVAL): what and where */
extern const char *fx_errtext;
extern int fx_errpos;
int bk_set(struct book *b, int sh, int r, int c, const struct val *v, const u8 *code, int len, int style);    /* style -1: kept */
/* a file's cell, straight in: no undo, no index, nothing computed (bk_reindex after) */
int bk_put(struct book *b, int sh, int r, int c, const struct val *v, const u8 *code, int len, int style);
struct form *bk_form(struct cell *k, int sh, int r, int c, const u8 *code, int len, int vol);  /* a sound code becomes k's formula (vol -1: looked up); 0: no memory */
int bk_addfmt(struct book *b, const char *code, int at);        /* a file's format and style: given its number */
int bk_addstyle(struct book *b, const struct style *s);
int bk_style(struct book *b, int sh, int r, int c, int style);
int bk_clear(struct book *b, const struct area *a);     /* the contents (the looks stay) */
int bk_lines(struct book *b, int sh, int col, int at, int n);   /* n rows (col 0) or columns put in at `at`; n < 0: taken out */
int bk_colw(struct book *b, int sh, int c, int w);
int bk_hidecols(struct book *b, int sh, int c0, int c1, int on);        /* on 0: shown again, as wide as before; -E2BIG: more than BK_HIDEMAX */
int bk_rowh(struct book *b, int sh, int r, int n);      /* n lines high by hand; 0: as high as its texts need */
int bk_rawrowh(struct sheet *s, int r, int v);          /* a RH_* byte straight in -> 0, -ENOMEM */
/* the area `from` of src (this book or another: the clipboard's) at r, c, repeated to fill nr x nc cells */
int bk_copy(struct book *b, const struct book *src, const struct area *from, int sh, int r, int c, int nr, int nc);
int bk_series(struct book *b, const struct area *a, int right);    /* series.c: the empty cells go on as those before began -> how many, -errno */
int bk_move(struct book *b, const struct area *from, int sh, int r, int c);      /* who read them reads them there */
int bk_sort(struct book *b, const struct area *a, int key, int down);   /* its rows, by the column key */
void bk_block(const struct book *b, int sh, int r, int c, struct area *a);     /* the filled cells around one */
int bk_rename(struct book *b, int sh, const char *name);
const char *bk_undo(struct book *b);    /* -> what was undone (0: nothing left) */
const char *bk_redo(struct book *b);
void bk_forget(struct book *b);         /* no more undo */

int bk_recalc(struct book *b);          /* the waiting ones -> 0, -ENOMEM */
int bk_recalc_all(struct book *b, int only_volatile);
void bk_settled(struct book *b);         /* the waiting ones' values are right as they are (a file just read) */
void bk_reindex(struct book *b);        /* who reads what, made again */
/* a cell as text: as shown (its format, at most `digits` digits when general), as edited (=formula; 15-18 digits) */
int bk_shown(const struct book *b, const struct cell *c, char *o, int cap, unsigned *colour);
#define BK_EDITMAX (FX_STR + 16)        /* room for any cell's text to edit */
/* a value's text no wider than room, by tw's measure: the general format gives digits away, what cannot be cut is ### */
typedef int (*bk_tw)(void *ctx, int flags, const char *s, int n);       /* a text's width in a style's flags (ST_BOLD) */
int bk_fit(const struct book *b, const struct cell *k, bk_tw tw, void *ctx, int room, char *t, int cap, unsigned *colour);
/* a text's next line no wider than room -> the bytes it takes (at least 1 of n > 0), *show of them to draw */
int bk_wrap(bk_tw tw, void *ctx, int flags, const char *s, int n, int room, int *show);
#define BK_COLW 88                      /* a column's width when none is set, in 1/8 of a digit: a date fits */
#define CW_HID 0x8000                   /* in colw: the column is not shown (its width is kept) */
#define BK_HIDEMAX 256                  /* columns hidden in one step (each is a line of the undo) */
static inline int bk_chid(const struct sheet *s, int c) { return c < s->ncolw && s->colw[c] & CW_HID; }
static inline int bk_width(const struct sheet *s, int c)       /* its width when it is shown */
{
    int u = c < s->ncolw ? s->colw[c] & ~CW_HID : 0;
    return u ? u : BK_COLW;
}
static inline int bk_wide(const struct sheet *s, int c) { return bk_chid(s, c) ? 0 : bk_width(s, c); }      /* its width as it is now */
int bk_edit_text(const struct book *b, const struct cell *c, char *o, int cap);        /* -> its length */
int bk_textpos(const char *s, int n, const char *what, int m, int i);    /* what in s from i on, without case -> its place, -1 */
int bk_replace(struct book *b, int sh, int r, int c, const char *what, const char *with);  /* in the cell's text to edit -> places; with 0: counted; -EINVAL: refused */
int bk_mkstyle(struct book *b, const struct style *s);  /* -> its number, -errno */
int bk_mkfmt(struct book *b, const char *code);

/* ---- charts (chart.c) ---- */
enum { CH_COLUMN = 1, CH_BAR, CH_LINE, CH_PIE, CH_POINTS };     /* (a file's numbers: frozen; points: their labels are the x) */
#define CF_LEGEND 1
#define CF_STACK 2                      /* columns and bars: the series on top of each other (other kinds: not looked at) */
#define CF_AXIS2 4                      /* columns and lines: the last series is a line with an axis of its own, to the right */
extern const unsigned ch_hue[8];        /* the series' colours */
#define CH_SERIES 64
#define CH_SHEET 200                    /* on one sheet */
#define CH_CODE 4096
struct chart {
    u8 kind, flags, nser, tlen;         /* tlen: the title's bytes (UTF-8) */
    u16 len;                            /* the code's */
    u8 d[];                             /* the title, a NUL; the code: OP_AREA the cells it lies on (its own sheet's), then for
                                         * each series its name (OP_REF, OP_STR, OP_MISS), labels (OP_AREA, OP_REF, OP_MISS)
                                         * and values (OP_AREA, OP_REF) */
};
static inline const char *ch_title(const struct chart *c) { return (const char *)c->d; }
static inline int ch_stacks(const struct chart *c) { return (c->flags & CF_STACK) && (c->kind == CH_COLUMN || c->kind == CH_BAR); }
static inline int ch_second(const struct chart *c) { return (c->flags & CF_AXIS2) && (c->kind == CH_COLUMN || c->kind == CH_LINE) && c->nser > 1; }
static inline const u8 *ch_code(const struct chart *c) { return c->d + c->tlen + 1; }
struct chart *ch_new(int kind, int flags, const char *title, int tlen, const u8 *code, int len, int nser);     /* 0: no memory */
int ch_check(const u8 *code, int len, int nser, int nsheets);
int ch_place(const struct chart *c, struct area *a);    /* (a->sh is 0) -> 1 */
int ch_ref(u8 *p, int own, const struct area *a);       /* a reference written -> its 7 or 13 bytes */
const u8 *ch_ser(const struct chart *c, int k, const u8 *tok[3]);
int ch_reads(const struct chart *c, int own, int sh, int r, int col);  /* a series of it has this cell */
int bk_chart(struct book *b, int sh, int at, struct chart *c);  /* the chart at (-1: a new one) is c (taken over), 0: gone -> its place */
int bk_rawchart(struct sheet *s, struct chart *c);
void bk_charts_extent(const struct sheet *s, int *rows, int *cols);
void bk_charts_rewrite(struct book *b, int (*fn)(u8 *code, int len, int own));

/* ---- rows not shown (filter.c) ---- */
static inline int bk_ishid(const struct sheet *s, int r) { return r < s->nhid && s->hid[(unsigned)r >> 5] >> (r & 31) & 1; }
static inline int bk_filtered(const struct sheet *s, int r)    /* a filter hides it: copies, fills and clearing pass over it */
{
    return bk_ishid(s, r) && s->flt && s->flt->col && r > s->flt->r0 && r <= s->flt->r1;
}
int bk_nhid(const struct sheet *s, int r0, int r1);     /* how many of the rows r0 .. r1 are not shown */
int bk_nfiltered(const struct book *b, const struct area *a);  /* how many a filter hides */
int bk_hide(struct book *b, int sh, int r0, int r1, int on);   /* by hand; on 0: shown again */
int bk_rawhide(struct sheet *s, int r0, int r1);        /* a file's, straight in */
int bk_filter(struct book *b, int sh, struct filter *f);        /* f (malloc's, taken over) from now on, applied; 0: none */
int bk_filter_area(const struct book *b, const struct area *a, struct area *o);        /* what a filter goes over -> 1 */
/* how a sheet is printed (print.c). An area or heading rows that are not there end before they begin */
struct pageset {
    int r0, c0, r1, c1;                 /* the cells printed (r1 < 0: all; its last row or column may be the sheet's) */
    int h0, h1;                         /* the rows that begin every page after them (h1 < 0: none) */
    u8 mm;                              /* the margins: PS_MM .. */
    u8 flags;                           /* PS_* */
};
#define PS_MM 15
#define PS_MMMIN 5
#define PS_MMMAX 50
#define PS_SIDE 1                       /* the pages lie on their side */
#define PS_LETTER 2                     /* 8.5 x 11 inches, not A4 */
#define PS_FULL 4                       /* not made smaller to fit the width */
int ps_ok(const struct pageset *p);     /* sound (a file's), 1; no matter what else is in it */
int ps_plain(const struct pageset *p);  /* nothing in it that is not the usual */
int bk_page(struct book *b, int sh, const struct pageset *p);   /* undoable; 0 or a plain one: the usual */
int bk_filter_lines(struct book *b, int sh, int col, int at, int n);
struct fcol *fl_new(int col, int kind, const char *const *t, int n);    /* n texts (t 0: none, n kept) */
struct filter *fl_dup(const struct filter *f, int but);         /* without column but's condition (-1: all) */
void fl_free(struct filter *f);
const struct fcol *fl_col(const struct filter *f, int c);
#define FL_KEY 512
int fl_key(const struct book *b, const struct cell *c, char t[FL_KEY], const char **s);
struct fkeys { char *text; int cap, *at, n, *slot, nslot; };    /* texts, each once (without case): text + at[i]; zeroed at first */
int fk_find(const struct fkeys *k, const char *s, int n);       /* -> its number, -1 */
int fk_add(struct fkeys *k, const char *s, int n);              /* -> its number, -ENOMEM */
void fk_free(struct fkeys *k);
struct crit { int op; struct val v; int wild; };        /* COUNTIF's condition (fxfn.c); v's text is the caller's */
void fx_crit(const char *s, int n, char point, struct crit *c);
int fx_crit_ok(const struct crit *c, const struct val *v);
/* ---- colours by a condition (filter.c): the first rule whose area has the cell and whose condition holds gives them ---- */
#define CR_TEXT 64
#define CR_MAX 100                      /* on one sheet */
struct crule { struct area a; unsigned fg, bg; struct crit q; char t[CR_TEXT]; };      /* fg, bg as a style's (0: not changed); t ">5", numbers with a . */
struct crules { int n; struct crule v[]; };
const struct style *bk_look(const struct book *b, int sh, int r, int c, const struct cell *k, struct style *room);     /* k's look, its rules in it */
/* the area's cells have these colours when t (as typed) holds, before the older rules; t "": the rules that touch the area go. Undoable */
int bk_rule(struct book *b, const struct area *a, const char *t, unsigned fg, unsigned bg);
int bk_rawrule(struct book *b, const struct area *a, const char *t, unsigned fg, unsigned bg);  /* a file's, after the others; 0, -EINVAL, -ENOMEM */
int bk_rule_lines(struct book *b, int sh, int col, int at, int n);
int bk_swap_rules(struct book *b, int sh, struct crules *k);
const int *bk_merged(const struct sheet *s, int r, int c);     /* the area this cell is a part of (0: it is one by itself) */
int bk_under(const struct sheet *s, int r, int c);     /* it lies under another one: not shown */
void bk_merge_extent(const struct sheet *s, int *rows, int *cols);     /* as far as the areas of cells that are there reach */
int bk_merges(const struct sheet *s, const struct area *a);    /* how many of them lie in an area or reach into it */
int bk_merge(struct book *b, const struct area *a, int on);     /* an area one cell from now on, or all in it apart; -> 0 or -errno */
int bk_rawmerge(struct sheet *s, const int m[4]);               /* a file's; -EINVAL: outside, or over another; -ENOSPC */
void bk_span(int *x0, int *x1, int at, int n, int max);         /* x0 .. x1 after n lines came in (n > 0) or went at `at`; *x1 < 0: nothing is left */
/* book.c's, undoable: they take over what they are given */
int bk_swap_hid(struct book *b, int sh, unsigned *w, int n);
int bk_swap_flt(struct book *b, int sh, struct filter *f);
int bk_keep_hid(struct book *b, int sh);        /* the bits as they are now come back at an undo */

/* between book.c and recalc.c */
static inline struct chunk *chunk_of(const struct book *b, int sh, int r, int c) { return b->sh[sh]->col[c].ch[(unsigned)r / CHUNK]; }
int val_dup(struct val *o, const struct val *v);
void val_free(struct val *v);
int val_same(const struct val *a, const struct val *b);
int bk_index(struct book *b, struct form *f, int add);  /* what f reads into the index, or out */
void bk_unindex(struct book *b);
void bk_dirty_on(struct book *b, struct form *f);
void bk_dirty_off(struct book *b, struct form *f);
void bk_spread(struct book *b, int sh, int r, int c);   /* the readers of a cell, and theirs, wait */
void bk_each_form(struct book *b, void (*fn)(struct book *, struct form *));

/* ---- formulas (fxcomp.c) ---- */
/* the text after "=" -> code (cap bytes) -> its length, -EINVAL (fx_errtext, fx_errpos), -E2BIG */
int fx_compile(const struct book *b, const char *s, u8 *code, int cap, int *vol);
int fx_text(const struct book *b, const u8 *code, int len, char *o, int cap);   /* -> the length (without "="), -1 */
extern int fx_volatile;                 /* fx_check's: the code has a TODAY, a RAND .. in it */
int fx_check(const u8 *code, int len, int nsheets);     /* a byte code from a file: 0 sound, -EINVAL */
void fx_offset(u8 *code, int len, int dr, int dc);      /* copied dr, dc away: the relative ones move */
/* rows (col 0) or columns put in (n > 0) or taken out at `at` of sheet sh, seen from sheet own -> 1 changed */
int fx_lines(u8 *code, int len, int own, int sh, int col, int at, int n);
int fx_moved(u8 *code, int len, int own, const struct area *from, int sh, int dr, int dc);  /* the cells of from moved */
int fx_sheets(u8 *code, int len, int at, int n);        /* a sheet put in (n 1) or taken out (-1) at `at` */
int fx_colname(int c, char *o);         /* A, B ... XFD -> its length */
int fx_refname(int r, int c, char *o);  /* B7 */
/* a reference's text at s ("B7", "$A$1", "C1:D4", "A:A") -> the bytes taken, 0 none */
int fx_parse_area(const char *s, int n, struct area *a);
int fx_name_ok(const char *s, int n);   /* a name may be so: 1-31 bytes, begins with a letter or _, no cell's place */
int bk_name_find(const struct book *b, const char *s, int n);   /* -> its number, -1 */
int bk_name_at(const struct book *b, const struct area *a);     /* these cells' name -> its number, -1 */
/* these cells are called so from now on (one name an area: another one they had goes); s 0: they have no name. Formulas follow, and
 * those that waited for the name. Undoable */
int bk_name(struct book *b, const struct area *a, const char *s);
int bk_rawname(struct book *b, const char *s, const struct area *a);    /* a file's: no undo; 0, -EINVAL, -ENOMEM */

/* the token at p -> its length in bytes (the code is sound) */
extern const u8 fx_len[OP_END];
static inline int fx_toklen(const u8 *p) { int n = p[0] < OP_END ? fx_len[p[0]] : 1; return n < 0x80 ? n : (n & 7) + p[(n & 7) - 1]; }
static inline void pu16(u8 *p, unsigned v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }
#ifdef __mc68000__                      /* (a 68020 reads a long anywhere) */
static inline unsigned gu16(const u8 *p) { unsigned short v; __asm__("move.w %1,%0" : "=d" (v) : "m" (*(const u8 (*)[2])p)); return v; }
static inline unsigned gu32(const u8 *p) { unsigned v; __asm__("move.l %1,%0" : "=d" (v) : "m" (*(const u8 (*)[4])p)); return v; }
#else
static inline unsigned gu16(const u8 *p) { return (unsigned)p[0] << 8 | p[1]; }
static inline unsigned gu32(const u8 *p) { return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]; }
#endif
static inline void pu32(u8 *p, unsigned v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
/* a reference at a token's operand; an OP_REF, OP_REFR or OP_AREA token -> 0: gone (#REF!) */
static inline void fx_ref(const u8 *p, int own, int *sh, int *r, int *c)
{
    unsigned x = gu32(p + 2);
    int s = (int)(x >> 24);
    *sh = s == FXS_OWN ? own : s == FXS_GONE ? -1 : s - 1;
    *r = (int)(x & 0xFFFFFF);
    *c = (int)(gu16(p) & FXR_COL);
}
static inline int fx_area(const u8 *tok, int own, struct area *a)
{
    fx_ref(tok + 1, own, &a->sh, &a->r0, &a->c0);
    if (tok[0] == OP_AREA) { a->r1 = (int)gu32(tok + 9); a->c1 = (int)(gu16(tok + 7) & FXR_COL); }
    else { a->r1 = a->r0; a->c1 = a->c0; }
    return a->sh >= 0;
}

/* ---- running (fxeval.c, fxfn.c) ---- */
struct fxctx {
    struct book *b;
    int sh, r, c;                       /* the formula's cell */
    /* a cell it reads is not computed yet: that one goes first (or it is being computed by way of this one: a loop),
     * then this again. What the run answers is nothing then. The look into a big area goes on from the hint */
    struct form *stop;
    const u8 *hp;
    int hr, hc;
};
/* -> out, never an area or a missing argument (nothing when x->stop is set) */
void fx_eval(struct fxctx *x, const u8 *code, int len, struct val *out);
int fx_waits(struct fxctx *x, const u8 *tok);  /* a cell of the area at tok is not computed yet (x->stop) -> 1 */
static inline int fx_dirty(struct fxctx *x, const struct cell *k)      /* the same of one cell */
{
    if (!k->f || !(k->f->flags & FF_DIRTY)) return 0;
    if (!x->stop) x->stop = k->f;
    return 1;
}
void *fx_tmp(struct book *b, unsigned n);       /* memory until the formula ends; 0: none */
void fx_tmp_reset(struct book *b);
void fx_tmp_free(struct book *b);
void fx_scr_free(struct book *b);
static inline void v_err(struct val *v, int e) { v->m = 0; v->i = e; v->len = 0; v->neg = 0; v->t = VT_ERR; }
static inline void v_bool(struct val *v, int on) { v->m = 0; v->i = on; v->len = 0; v->neg = 0; v->t = VT_BOOL; }
static inline void v_int(struct val *v, int n) { dec_seti(&v->d, n); v->t = VT_NUM; }
static inline void v_empty(struct val *v) { v->m = 0; v->len = 0; v->neg = 0; v->t = VT_EMPTY; }
void v_str(struct val *v, const char *s, int n);        /* s stays where it is */
/* the conversions of Excel's operators: 0, or the error's number (v is replaced) */
int fx_num(struct fxctx *x, struct val *v);
int fx_strv(struct fxctx *x, struct val *v);
int fx_boolv(struct fxctx *x, struct val *v);
void fx_deref(struct fxctx *x, struct val *v);  /* an area to one value */
int fx_cmp(const struct val *a, const struct val *b);   /* numbers < texts < yes/no; texts without case */
int fx_decerr(int e);                   /* DEC_* -> E_* */

typedef void fx_fun(struct fxctx *x, struct val *a, int n, struct val *out);
struct fndef { const char *name; u8 min, max, flags; fx_fun *fn; };     /* fn 0: the part's (or the compiler's own) */
#define FNF_REF 1                       /* a cell given alone is given as itself, not its value */
#define FNF_VOL 2
#define FNF_HID 8                       /* what it answers depends on the rows shown */
#define FNF_ERR 4                       /* called with errors among its arguments too (the others give the first back) */
/* a function with FNF_REF: the arguments that are one value each, not an area (the others' all are): given a list there it is
 * computed for each value of it */
#define FNF_S0 16
#define FNF_S1 32
#define FNF_S2 64
#define FNF_SN 128                      /* and every second one after S1 or S2 (COUNTIFS' and SUMIFS' conditions) */
extern const struct fndef fx_fn[];      /* by number (the byte code's: only added to) */
extern const int fx_nfn;
/* the part `functions` (d127-office.md 24): the functions of fxmore.def, after the program's own. fx_load, the program's, gives
 * what runs them the first time one of them is computed, 0 when there is none: they answer #NAME? then */
typedef void fx_part(int i, struct fxctx *x, struct val *a, int n, struct val *out);     /* function FN_MORE + i */
extern fx_part *(*fx_load)(void);
#define FUNCTIONS_PART "/usr/lib/zenith-office/functions"
enum { FN_IF, FN_IFERROR, FN_IFNA, FN_SUMPRODUCT = 11, FN_MORE = 111 };    /* (the compiler's own: jumps) */
int fx_findfn(const char *name, int n); /* -1: none */

/* ---- numbers and text (numfmt.c) ---- */
enum { FMT_GENERAL, FMT_0, FMT_00, FMT_K0, FMT_K00, FMT_PCT, FMT_PCT2, FMT_SCI, FMT_DATE, FMT_TIME, FMT_DATETIME, FMT_TEXT,
       FMT_N };                         /* built in (a file's numbers: frozen) */
extern const char *const fmt_code[FMT_N];
/* a value by a format code -> its length; *colour 0x01RRGGBB when the code names one ([Red]) */
int nf_format(const char *code, const struct val *v, char point, char *o, int cap, unsigned *colour);
int nf_isdate(const char *code);        /* it shows a date or a time */
/* typed text -> a value (a number with its thousands and %, a date, a time, TRUE, an error; else the text, v->s in s)
 * -> the built-in format it asks for (FMT_GENERAL: none) */
int nf_input(const char *s, int n, char point, struct val *v);
int nf_number(const char *s, int n, char point, struct dec *d);        /* the whole text is a number -> 1 */
int dt_days(int y, int m, int d);       /* a date -> its day number, 1900 system (months past the year's end count on) */
void dt_date(int day, int *y, int *m, int *d);
int dt_weekday(int day);                /* 0 Sunday .. 6 */

/* ---- files (bookio.c) ---- */
/* the native file's bytes (malloc's) -> its length, -ENOMEM; read back: 0, -EINVAL (bk_why) */
int bk_pack(struct book *b, u8 **out);
struct book *bk_unpack(const u8 *p, unsigned n);        /* 0: bk_why */
extern const char *bk_why;
extern int bk_left;                     /* formulas of the last file kept as their values only (a later Sheet's) */
int csv_guess(const char *p, unsigned n);               /* the separator: , ; tab | */
int csv_read(struct book *b, int sh, char *p, unsigned n, char sep);   /* -> the rows, -errno */
int csv_write(const struct book *b, int sh, char sep, char **out);      /* -> its length (malloc's), -errno */
/* an area as tab-separated text (the clipboard) */
int bk_tsv(const struct book *b, const struct area *a, char **out);
