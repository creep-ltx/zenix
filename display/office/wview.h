/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-write: what the window (write.c) and its other pieces (wextra.c: pictures, tables, spelling) know of each other */
#pragma once
#include "wdoc.h"
struct zt_win;
extern struct wdoc *D;
extern struct wlay L;
extern struct wpos cur, anc;
extern struct zt_win *win;
extern char wv_path[256];
extern int wv_verbose;
void wv_say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void wv_info(int kind, int ticks, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
void wv_relayout(void);                 /* everything measured, broken and drawn again */
void wv_redraw(int para);               /* from this paragraph on */
int wv_family(const char *name);        /* a font's name -> 0 sans, 1 mono, 2 serif */
const char *wv_face_path(int face);     /* the .ttf a face (WFA_*) is drawn from */
const char *wv_today(void);
int wv_tx(int twips);                   /* twips -> pixels across, down */
int wv_ty(int twips);
unsigned wv_paper(void);                /* the paper's colour */
/* wextra.c */
int wv_cell_x(const struct wpara *p);   /* a table cell's left from the column's, pixels (0: no cell) */
int wv_cell_hit(const struct wpara *p, int xm);         /* 1/1000 point from the column's left lies in p's cell */
void wv_cell_frame(int para, int px, int top, int a, int b);    /* the lines around a row's cells, at its first paragraph */
void wv_obj_draw(unsigned obj, int x, int y, int w, int h);
void wv_obj_forget(void);               /* the pictures scaled for the screen are let go (the zoom changed) */
extern int wv_spell_on;
void wv_spell_marks(int para, const struct wseg *s, int x, int y, int xe);
void wv_spell_para(int para);
void wv_spell_typed(int para, int at, int delta);
void wv_spell_idle(void);              /* the keys rest: what was typed is looked at */
void wv_spell_newdoc(void);
void wv_spell_start(void);
int wv_spell_key(int c);                /* a typed character while suggestions are shown -> 1 taken */
void wv_damage_para(int para);          /* a paragraph's lines drawn again */
void wv_put(struct wpos a, struct wpos b, const char *t, int n);        /* text in place of a stretch, in its looks; one step */
int wv_pic_size(const unsigned char *d, unsigned n, int *w, int *h);     /* a PNG's or a JPEG's pixels -> 0, -EINVAL */
unsigned *wv_pic_rgb(const struct wobj *o, int *w, int *h);     /* its pixels, 0x00RRGGBB (malloc's; 0: none) */
void wv_picture(const char *path);      /* a picture file put in at the cursor */
void wv_picture_chosen(const char *path);
void wv_table(int rows, int cols);      /* a table put in at the cursor */
void wv_row(int d);                     /* a row after the cursor's (1), the cursor's taken out (-1) */
void wv_cell_next(int d);               /* the cursor to the next cell, the one before */
void wv_spell_toggle(void);
void wv_spell_lang(const char *lang);
void wv_spell_next(void);
void wv_spell_suggest(void);
void wv_spell_add(void);
int wv_spell_menu_off(void);            /* the suggestions put away -> 1 when they were shown */
void wv_go(struct wpos a, struct wpos b);       /* a stretch chosen and shown */
