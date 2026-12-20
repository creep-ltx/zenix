/* SPDX-License-Identifier: GPL-2.0-only */
/* What Zenith's small tools share (DESIGN D71 3, docs/d71-zenith-tools.md): their settings file and remembered size,
 * the verbose lines the tests read, a few text helpers, the clipboard's text and the keys file. Since D112 (docs/
 * d112-zenith-prefs.md 10.4 A) every tool's window is made of the kit's classes; the frame this file once drew (a
 * header, buttons, segments, a field, an inline bar, a table, scroll bars) is gone. zenith-irc still draws its own
 * text with zx_text until its conversion. Linked into each tool (--gc-sections). */
#pragma once
#include "libz.h"
#include "../zt/zt.h"
#include "../keys.h"

typedef unsigned char u8;
typedef unsigned short u16;

extern int zx_win;                      /* (zenith-irc: the window zx_text draws in) */
extern int U;                           /* the theme's unit in pixels (at the scale) */
extern int zx_verbose;
/* what a program gives: its name (its keys and settings folder) and its settings' lines; the rest is unused */
struct zx_app {
    const char *prog;                   /* "zenith-calc": its keys and settings folder */
    const char *title;
    int w, h;                           /* the wanted inside (0: a share of the screen) */
    int minw, minh;
    void (*layout)(void);
    void (*draw)(unsigned bits);
    void (*key)(const struct dpyev *e, int code);
    void (*button)(const struct dpyev *e);
    void (*motion)(const struct dpyev *e);
    void (*menu)(int menu, int item);
    void (*drop)(const char *paths);
    void (*idle)(void);
    void (*setting)(const char *key, const char *value);   /* a line of ~/.config/PROG/settings */
};
extern struct zx_app *zx_app;
int zx_connect(struct zx_app *a);      /* the connection and the settings -> 0, -errno (said) */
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
int zx_fit(int font, const char *s, int n, int room);  /* bytes of s (whole characters) that fit in room */
/* text cut with ".." to room; bg -1: none */
void zx_text(int font, int x, int y, int room, unsigned fg, int bg, const char *s);
void zx_textr(int font, int xr, int y, unsigned fg, int bg, const char *s);   /* right-aligned at xr */
int zx_tw(int font, const char *s);
int zx_fh(int font);                    /* a font's height */
void zx_size(char *o, unsigned bytes);  /* "12 KB", "3.4 MB" */

/* the theme's mono font, fixed width (the kit's ZF_MONO: DESIGN D72 3 makes it fixed in every theme) */
const struct dpyfont *zx_mono(void);
int zx_ftextw(const struct dpyfont *f, const char *s, int n);
void zx_ftext(int win, const struct dpyfont *f, int x, int y, unsigned fg, int bg, const char *s, int n);

/* ---- the clipboard ---- */
int zx_copy(const char *text);          /* CLIP_TEXT -> its serial, -errno */
int zx_paste(char *buf, unsigned room); /* the clipboard's text -> bytes, -errno */

/* ---- keys ---- */
/* the built-in keys, then the user's ~/.config/PROG/keys (bad lines said on the error stream) */
void zx_keys(struct keyset *ks, const char *defaults, unsigned len);
