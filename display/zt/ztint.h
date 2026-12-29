/* SPDX-License-Identifier: GPL-2.0-only */
/* libzt's inside (DESIGN D72): what zt.c and ztw.c (the table, segments, inline bar and canvas) share. In the
 * library's export list only what the sheet grid uses (ztsheet.c, linked into its programs): a program sees zt.h. */
#pragma once
#include "zt.h"

/* zt.c's */
int zt__text_y(int f, int y, int h);            /* the top of text in font f centred on a box at y of height h */
int zt__pw(int part, int dflt);                 /* a part's width, height (dflt when the theme has none) */
int zt__ph(int part, int dflt);
unsigned zt__bg(const struct zt_w *w);          /* the colour behind w (a group's or the window's) */
int zt__outset(void);                           /* how far a part draws outside its control */
extern char zt__prog[24];                      /* (D112, theme.c) the program's name, for its "@NAME" look lines */
void zt__look_heights(int s);
void zt__bg_unknown(void);
extern unsigned short zt__qual;
unsigned zt__stripe(void);                      /* (D112 step 9, ztw.c) a striped row's colour */                 /* (D112, zt.c) the qualifiers of the event being handled */                      /* (zt.c) the background pictures found again when first drawn */
void zt__styles(const unsigned char *st);       /* (D112 step 5, zt.c) the frames' styles: flat[] and the parts' pictures */                    /* (D112) zt_lk's margin, bar, status from the step s */
void zt__relayout(struct zt_win *z);            /* laid out again, drawn whole */
/* the rectangle being drawn now (window coords x0, y0, x1, y1; x1 0: all of it): rows outside it are skipped (D72 6) */
extern short zt__clip[4];
extern int zt__ntimed;                         /* (ztw.c) inline bars that go by themselves at a time */
static inline int zt__seen(int y, int h)        /* a row from y of height h meets the rectangle being drawn */
{
    return !zt__clip[2] || (y < zt__clip[3] && y + h > zt__clip[1]);
}
/* rows rh high from y0 inside x..x+ww of w moved by the view's change from oldtop to w->top (fewer than rows): the
 * rows that stay copied by the server (dpy_copy), the rest drawn; 0 when it cannot (the window is being drawn whole
 * this pass, or the jump is a page or more): the caller draws w whole */
int zt__scroll(struct zt_w *w, int x, int ww, int y0, int rh, int rows, int oldtop);
/* D122 (docs/d122-workbench-themes.md 3.5): scroll-arrows: an arrow button's height (0: none), the two drawn at a bar
 * of x ending at y1 (up, then down), which one is at y of a bar ending at y1 (-1 up, 1 down, 0 neither) */
int zt__arw(void);
void zt__arrows(int id, int bx, int y1);
int zt__arrow_at(int y, int y1);

/* ztw.c's, for the kinds ZW_TABLE and on */
void ztw_measure(struct zt_w *w, int *mw, int *mh);
void ztw_draw(struct zt_w *w, int foc, unsigned bg);
int ztw_sub(struct zt_w *w, int x, int y);      /* the hover part under x, y (0 none) */
void ztw_drawsub(struct zt_w *w, int sub);      /* that part drawn again */
void ztw_press(struct zt_win *z, struct zt_w *w, int x, int y, int dbl);
void ztw_motion(struct zt_win *z, struct zt_w *w, const struct dpyev *e);     /* while w is pressed */
void ztw_release(struct zt_win *z, struct zt_w *w, const struct dpyev *e);
int ztw_key(struct zt_win *z, struct zt_w *w, int k, const struct dpyev *e);  /* -> 1 taken */
void ztw_wheel(struct zt_w *w, const struct dpyev *e, int d);     /* (D135) d rows down, up negative */
void ztw_tick(struct zt_w *root);               /* inline bars whose time is up hidden */

/* the sheet grid's (D127, ztsheet.c), for ZW_SHEET. Its code is the program's (ztsheet.h), so the kit reaches it by the
 * table its struct zt_sheet begins with */
struct zts_ops {
    void (*measure)(struct zt_w *w, int *mw, int *mh);
    void (*draw)(struct zt_w *w, int foc);
    void (*press)(struct zt_win *z, struct zt_w *w, int x, int y, int dbl);
    void (*motion)(struct zt_w *w, const struct dpyev *e);
    void (*release)(struct zt_w *w);
    int (*key)(struct zt_w *w, int k, const struct dpyev *e);
    void (*edited)(struct zt_w *w);
    void (*focus)(struct zt_w *w);
    void (*state)(const struct zt_w *w, char *v, int cap);      /* the cursor's cell, for zt_ui's list */
};
#define ZTS(w) (*(const struct zts_ops *const *)(w)->ext)
int zt__field_key(struct zt_w *w, int k, const struct dpyev *e);        /* (zt.c) a line editor's key into w->buf */
