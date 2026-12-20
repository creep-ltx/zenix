/* SPDX-License-Identifier: GPL-2.0-only */
/* The frame Zenith's small tools share (DESIGN D71 3, docs/d71-zenith-tools.md): one window drawn by the program in
 * the theme's way (libzt's drawing), and the pieces the kit has no widget for yet: a header bar, a sidebar's rows, a
 * segmented control, buttons from the theme's parts with hover and press, a table with columns and a header to sort
 * by, a one-line field over libz's line editor, an inline bar (a message, an error or a question with buttons, never
 * a requester), a status line, a progress bar, a scroll bar. The program keeps its parts' rectangles and marks what
 * changed (zx_dirty); its draw callback draws only those, each pass one DPY_DRAW batch. Linked into each tool
 * (--gc-sections). docs/d71-zenith-tools.md 11 names the kit change that would take these into libzt. */
#pragma once
#include "libz.h"
#include "../zt/zt.h"
#include "../keys.h"

typedef unsigned char u8;
typedef unsigned short u16;

/* ---- the window ---- */
extern int zx_win, zx_W, zx_H;          /* the window's id, its inside */
extern int U;                           /* the theme's unit in pixels (at the scale) */
extern int zx_quit, zx_verbose, zx_active;
extern unsigned zx_dirty;               /* the program's parts to draw again (its own bits; ZX_ALL all) */
#define ZX_ALL 0xFFFFFFFFu
/* what the program gives: its parts placed (after a resize, a theme), drawn (the bits), its events */
struct zx_app {
    const char *prog;                   /* "zenith-calc": its keys and settings folder */
    const char *title;
    int w, h;                           /* the wanted inside (0: a share of the screen) */
    int minw, minh;
    void (*layout)(void);
    void (*draw)(unsigned bits);
    void (*key)(const struct dpyev *e, int code);   /* a key down (code: keys_code's) */
    void (*button)(const struct dpyev *e);          /* a press or release (code & 0x80 up) */
    void (*motion)(const struct dpyev *e);
    void (*menu)(int menu, int item);
    void (*drop)(const char *paths);    /* paths dropped (DND_PATHS: lines), or 0 */
    void (*idle)(void);                 /* after each pass's events */
    void (*setting)(const char *key, const char *value);   /* a line of ~/.config/PROG/settings */
};
extern struct zx_app *zx_app;
/* the connection, the settings (the remembered size), the window -> 0, -errno (said) */
int zx_open(struct zx_app *a, int ax, int ay, int ww, int wh);
int zx_connect(struct zx_app *a);      /* only the connection and the settings (zx_open does it when not done) */
/* the program's loop: events, idle, draw; extra descriptors waited for too (fds[0..nfd)) at most ticks a pass */
void zx_run(const int *fds, int nfd, int ticks);
int zx_step(const int *fds, int nfd, int ticks);  /* one pass -> 0 when the program should end */
void zx_end(void);                      /* the size kept in the settings, the connection closed */
/* the window taken away (its place kept) and back at its place, of a new inside size (0: as it was) */
void zx_hide(void);
int zx_show(int w, int h);
void zx_say_verbose(const char *fmt, ...);        /* "PROG: ..." on the output with -v (the tests read it) */
/* the program's settings file: the named keys' lines replaced (value 0: removed), the window line kept */
void zx_setting_set(const char *key, const char *value);
/* D112: a kit-made tool's remembered window size ("window W H"): read (*w, *h kept when none), saved */
void zx_size_load(const char *prog, int *w, int *h);
/* the same with the program's other lines given to setting(key, value); zx_setting_set works for it after */
void zx_kit_app(const char *prog, void (*setting)(const char *key, const char *value), int *w, int *h);
void zx_size_save(const char *prog, int w, int h);

/* ---- colours and text ---- */
static inline unsigned C(int role) { return zt_th.col[role]; }
unsigned zx_mix(unsigned a, unsigned b, int t);   /* a to b by t/256 */
int zx_ty(int font, int y, int h);      /* the top for text centred on a box by its cap height */
int zx_fit(int font, const char *s, int n, int room);  /* bytes of s (whole characters) that fit in room */
/* text cut with ".." to room; bg -1: none */
void zx_text(int font, int x, int y, int room, unsigned fg, int bg, const char *s);
void zx_textr(int font, int xr, int y, unsigned fg, int bg, const char *s);   /* right-aligned at xr */
int zx_tw(int font, const char *s);
int zx_fh(int font);                    /* a font's height */
void zx_frame(int x, int y, int w, int h, unsigned c);   /* a 1-pixel outline */
void zx_size(char *o, unsigned bytes);  /* "12 KB", "3.4 MB" */

/* the theme's mono font, fixed width (the kit's ZF_MONO: DESIGN D72 3 makes it fixed in every theme) */
const struct dpyfont *zx_mono(void);
int zx_ftextw(const struct dpyfont *f, const char *s, int n);
void zx_ftext(int win, const struct dpyfont *f, int x, int y, unsigned fg, int bg, const char *s, int n);

/* ---- buttons, a segmented control ---- */
#define ZXB_HOT 1
#define ZXB_DOWN 2
#define ZXB_DEF 4
#define ZXB_OFF 8
#define ZXB_ON 16                       /* a toggle on: the select colour */
#define ZXB_FLAT 32                     /* no part until hovered (a header's button) */
#define ZXB_SMALL 64                    /* the label in the small font (a low window's keypad) */
void zx_button(int x, int y, int w, int h, const char *label, int st, unsigned bg);
int zx_head_h(void);                    /* a tool's header bar: the kit's bar (D108) */
int zx_buttonw(const char *label);      /* a button's width for its label */
struct zx_seg { int x, y, h, n, sel, hot; const char *const *label; short xs[9]; };
void zx_seg_draw(struct zx_seg *s, unsigned bg);
int zx_seg_at(const struct zx_seg *s, int x, int y);   /* -> the piece, -1 */
int zx_segw(const char *const *label, int n);

/* ---- a field: one line over libz's line editor ---- */
struct zx_field {
    struct zled e;
    char buf[256];
    int x, y, w, h, focus, secret;
    int scroll;                         /* the first byte shown */
    const char *hint;                   /* the empty field's grey text */
};
void zx_field_init(struct zx_field *f, const char *text, const char *hint);
void zx_field_draw(struct zx_field *f, unsigned bg);
int zx_field_key(struct zx_field *f, int code);   /* ZLED_* (ZLED_MORE: changed or moved) */
void zx_field_click(struct zx_field *f, int x);
void zx_field_set(struct zx_field *f, const char *t);
void zx_field_paste(struct zx_field *f);         /* the clipboard's text (its first line) inserted */

/* ---- the inline bar ---- */
enum { ZXI_NONE, ZXI_INFO, ZXI_OK, ZXI_ERR, ZXI_ASK };
struct zx_bar {
    int kind;
    char msg[200];
    const char *btn[3];                 /* buttons (0: none), the last the default */
    int nbtn, hot, down;
    struct zx_field *field;             /* a field in the bar (a password), or 0 */
    int x, y, w, h;
    short bx[3], bw[3];
    unsigned until;                     /* a message goes away at this tick (0: stays) */
    const char *check;                  /* (D75) a tick box beside the field ("Remember the password"), or 0 */
    int checked;
    short cx, cw;                       /* its place, after drawing */
};
#define ZX_BAR_CHECK 8                  /* zx_bar_at: the tick box (or its label) */
int zx_bar_h(void);
void zx_bar_set(struct zx_bar *b, int kind, const char *fmt, ...);
void zx_bar_draw(struct zx_bar *b);
int zx_bar_at(struct zx_bar *b, int x, int y);   /* -> a button, ZX_BAR_CHECK, -1 */
int zx_bar_tick(struct zx_bar *b);      /* a timed message ended -> 1 */

/* ---- a progress bar, a scroll bar ---- */
void zx_progress(int x, int y, int w, int done, int total);
struct zx_scroll { int x, y, w, h, total, view, pos, drag, dy; };
void zx_scroll_draw(struct zx_scroll *s, unsigned bg);
int zx_scroll_press(struct zx_scroll *s, int x, int y);  /* -> 1 taken (pos may move) */
int zx_scroll_motion(struct zx_scroll *s, int y);        /* during a drag -> 1 pos moved */
void zx_scroll_clamp(struct zx_scroll *s);

/* ---- a table ---- */
#define ZXT_RIGHT 1                     /* a column's text at its right (numbers) */
#define ZXT_NOSORT 2
struct zx_col { const char *name; short w; u8 flags; };   /* w: units, 0: the rest */
struct zx_table {
    int x, y, w, h;
    const struct zx_col *col;
    int ncol, count, sel, top, sortcol, desc, hot;
    const char *(*cell)(int row, int col);   /* a row's text in a column (the table's own order) */
    int (*icon)(int row);                    /* an icon's id for the first column, 0 none */
    unsigned (*colour)(int row, int col);    /* the text's colour (0: the theme's) */
    struct zx_scroll sb;
    short cx[12];                       /* the columns' left edges, after drawing */
};
int zx_table_rows(const struct zx_table *t);     /* rows in view */
void zx_table_draw(struct zx_table *t);
void zx_table_row(struct zx_table *t, int r);    /* one row drawn again (in view) */
int zx_table_head_at(struct zx_table *t, int x, int y);   /* a header's column, -1 */
int zx_table_at(struct zx_table *t, int x, int y);        /* a row, -1 */
int zx_table_key(struct zx_table *t, int code);           /* arrows move the choice -> 1 taken */
void zx_table_show(struct zx_table *t);                   /* the choice in view */

/* ---- the clipboard ---- */
int zx_copy(const char *text);          /* CLIP_TEXT -> its serial, -errno */
int zx_paste(char *buf, unsigned room); /* the clipboard's text -> bytes, -errno */

/* ---- keys ---- */
/* the built-in keys, then the user's ~/.config/PROG/keys (bad lines said on the error stream) */
void zx_keys(struct keyset *ks, const char *defaults, unsigned len);
int zx_action(struct keyset *ks, int code);   /* the action bound to code (two-key prefixes too) -> 0 none */
