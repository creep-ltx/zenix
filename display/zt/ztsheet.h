/* SPDX-License-Identifier: GPL-2.0-only */
/* The sheet grid (DESIGN D127, docs/d127-office.md 5.4), linked into the programs that show one (ztsheet.c), not into
 * /lib/libzt.1: its 15 KB would be in memory on every desktop. The kit knows the kind ZW_SHEET and calls through ops. */
#pragma once
#include "zt.h"

/* D127 (docs/d127-office.md 5.4): a sheet grid, rows x cols cells under headers A, B .. and 1, 2 .., drawn by the
 * program: cell(w, r, c, x, y, ww, hh, sel) draws one cell's contents (its background is there: the field's colour, or
 * the select colour when sel; the drawing is clipped to it) and says 1 when its text goes on into the cell at its
 * right (no line between them; that one draws the rest). The struct is the program's, kept, zeroed at first */
struct zts_ops;
struct zt_sheet {
    const struct zts_ops *ops;          /* first: how the kit reaches the grid's code (zt_sheet sets it) */
    int rows, cols;                     /* how many there are */
    int urows, ucols;                   /* how many are used (the scroll bars' reach) */
    int cr, cc, ar, ac;                 /* the cursor's cell; the chosen area is from it to ar, ac */
    int top, left, fr, fc;              /* the first row and column shown after the fr rows, fc columns that stay */
    short rowh;                         /* the rows' height in pixels, 0 the font's */
    short rh, hh, hw, ew;               /* the kit's: a row, the headers, the edited text's box */
    unsigned char lines, edit;          /* the lines between the cells; the kit's: a cell is being edited */
    int (*colw)(struct zt_w *w, int c); /* a column's width in pixels; 0: it is not shown */
    int (*cell)(struct zt_w *w, int r, int c, int x, int y, int ww, int hh, int sel);
    int (*joined)(struct zt_w *w, int r, int c);        /* 1: the cell at its left goes on into this one (0: none does) */
    void (*moved)(struct zt_w *w);      /* the cursor or the area changed */
    void (*scrolled)(struct zt_w *w);
    void (*resize)(struct zt_w *w, int c, int px);      /* a width dragged; px 0: let go; -1: a double click, what fits */
    int (*pick)(struct zt_w *w, int r, int c, int drag);    /* a cell pressed while one is edited -> 1: used by it */
    int (*ended)(struct zt_w *w, int how);      /* another cell pressed: the edited text to be taken -> 0: it is wrong */
    void (*typed)(struct zt_w *w);      /* the edited text changed (w->buf, len, cur) */
    const unsigned *hid;                /* rows that are not shown: bit r & 31 of hid[r / 32], for rows below nhid (a */
    int nhid;                           /* multiple of 32; 0: all are shown). The program's: zt_draw after a change */
    /* what lies over the cells (charts): drawn after the cells of each pane (bit 0: right of the columns that stay, bit
     * 1: below the rows that stay), clipped to x0, y0 .. x1, y1, the part of it being drawn; zt_sheet_at has the places */
    void (*over)(struct zt_w *w, int pane, int x0, int y0, int x1, int y1);
    int (*press)(struct zt_w *w, int x, int y, int pane, int dbl);      /* a press on the cells -> 1: used, drag gets the rest */
    void (*drag)(struct zt_w *w, int x, int y, int up);
    /* a column's heading instead of its letters (0: the letters): *t the text (kept by the program) -> 1: an arrow up beside
     * it (sorted by it), 2: an arrow down, 0: none */
    int (*head)(struct zt_w *w, int c, const char **t);
    /* how many text lines high a row is (0: every row is one): asked for the rows it draws and passes, so it is to be
     * quick. high: a row's lower edge dragged in the numbers, n lines (0: let go; -1: a double click, what fits) */
    int (*tall)(struct zt_w *w, int r);
    void (*high)(struct zt_w *w, int r, int n);
    short lh;                           /* the kit's: each line after a row's first */
    /* cells that are one: nmg areas, each its first row and column, its last ones. The first cell is the one there is: the
     * cursor stands in it, cell() draws it in all their room; none lies over another. The program's, as hid */
    const int (*mg)[4];
    int nmg;
};
struct zt_w *zt_sheet(struct zt_sheet *s, zt_cb open);      /* open: a double click on the cursor's cell */
void zt_sheet_goto(struct zt_w *w, int r, int c, int extend);   /* the cursor there, in view; extend: the area up to there */
void zt_sheet_select(struct zt_w *w, int r0, int c0, int r1, int c1);
void zt_sheet_scroll(struct zt_w *w, int top, int left);
void zt_sheet_cells(struct zt_w *w, int r0, int c0, int r1, int c1);    /* drawn again */
/* the upper left corner of a cell as a pane has it: it may lie far outside the window */
void zt_sheet_at(const struct zt_w *w, int pane, int r, int c, int *x, int *y);
int zt_sheet_down(const struct zt_w *w, int r, int px); /* the row whose edge is nearest px pixels below r's (above) */
int zt_sheet_row(const struct zt_w *w, int r, int n);   /* the row n shown rows below r (n < 0: above), as far as there are any */
int zt_sheet_col(const struct zt_w *w, int c, int n);   /* the column n shown ones right of c (n < 0: left), as zt_sheet_row; 0: c or the next shown */
/* the cursor's cell edited in place: its text in buf (cap bytes; w->len, w->cur, as a field), all: chosen whole; buf 0: it
 * ends, with cap -1: the program changed the text or the cursor itself, drawn again */
void zt_sheet_edit(struct zt_w *w, char *buf, int cap, int all);
void zt_sheet_area(const struct zt_w *w, int a[4]);      /* the chosen area, with all of every cell that is one of several */
int zt_sheet_page(const struct zt_w *w, int *cols);     /* the whole rows (and columns) shown */
