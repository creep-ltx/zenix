/* SPDX-License-Identifier: GPL-2.0-only */
/* Charts drawn, and the window that asks for one (DESIGN D127, docs/d127-office.md 16.3): a part (tools/mkpart.py's ZPT1,
 * /usr/lib/zenith-office/chart) loaded when a document has a chart. The same drawing serves the screen and the PDF: all
 * places are whole numbers of the target's own unit. */
#pragma once
#include "fx.h"
#define CH_PENS 16                      /* the looks series have; after them they come again */
#define CH_PEN 0x80000000u              /* a colour of a screen of few pens: the pen itself */
struct chlook { unsigned a, b; u8 pat; };       /* pat 0 a alone, 1 a with lines of b lying, 2 standing */
struct chdraw {                         /* where a chart is drawn */
    void (*fill)(struct chdraw *d, int x, int y, int w, int h, unsigned c);     /* 0xAARRGGBB (A below 255 when `alpha`), CH_PEN | pen */
    void (*poly)(struct chdraw *d, const int *xy, int n, unsigned c);   /* n points; 0: everything is made of fills */
    void (*text)(struct chdraw *d, int bold, int x, int y, unsigned c, const char *s, int n);   /* y: its top */
    int (*textw)(struct chdraw *d, int bold, const char *s, int n);
    int th, px, alpha;                  /* a text's height, a thin line's breadth; fills blend */
    unsigned fg, bg, line;
    struct chlook look[CH_PENS];
    int win;                            /* (the screen's) */
    int wide;                           /* 2: a pixel is twice as high as wide (640 x 256), else 0 or 1 */
};
struct chartjob {
    struct book *b;
    int sh, at;                         /* the sheet, the chart asked about (-1: a new one) */
    struct area data, place;            /* a new one's cells, where it goes */
    void (*done)(int how, struct chart *c);     /* 0 cancelled, 1 it is c (malloc's) from now on, 2 taken off */
};
struct chhost {                         /* the program's sheet, as the part sees it */
    struct book *b;
    int sh;
    struct zt_w *grid;                  /* the grid (its struct zt_sheet in ext) */
    int sel, asked;                     /* the chart chosen, -1 none; its window is open */
    void (*step)(const char *what, int i, struct chart *c);     /* chart i (-1: a new one) is c, 0 gone: a step to undo */
    void (*choose)(int i);
    int (*at)(int i, int pane, int r[4]);       /* where chart i lies: x0 y0 x1 y1 -> 1 */
    struct area (*chosen)(void);
    int (*colw)(struct zt_w *w, int c);
};
#define CH_GRIP (2 * zt_th.unit + 2)    /* the corner that changes a chart's size */
struct chartpart {
    void (*draw)(const struct book *b, int sh, const struct chart *c, struct chdraw *d, int x, int y, int w, int h);
    void (*screen)(const struct book *b, int sh, const struct chart *c, int win, int x, int y, int w, int h);
    void (*theme)(void);                /* other colours: the pens looked up again */
    int (*ask)(struct chhost *h);       /* the window about the chart chosen, or for a new one, opened -> 0, -errno */
    int (*press)(struct chhost *h, int x, int y, int pane, int dbl);    /* -> 1: on a chart */
    void (*drag)(struct chhost *h, int x, int y, int up);
    void (*key)(struct chhost *h, int k);       /* 0-3 moved up, down, left, right; 4-7 made larger or smaller */
};
#define CHART_PART "/usr/lib/zenith-office/chart"
int chart_ask(struct chartjob *j);      /* chartui.c */
int chart_open(struct chhost *h);       /* chedit.c */
int chart_press(struct chhost *h, int x, int y, int pane, int dbl);
void chart_drag(struct chhost *h, int x, int y, int up);
void chart_key(struct chhost *h, int k);
struct chart *ch_make(const struct book *b, const struct area *a, const struct area *place, int kind, int flags, const char *title, int *dir);
struct chart *ch_moved(const struct chart *c, const struct area *to);
