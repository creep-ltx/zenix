/* SPDX-License-Identifier: GPL-2.0-only */
/* libdisplay (DESIGN D38 5, docs/man/libdisplay.txt): a program's side of the display protocol (display/proto.h).
 * One connection a program. Drawing orders are queued in the program's own memory and sent as one DPY_DRAW per
 * window when dpy_flush is called, the buffer is full, or another window is drawn in; events come from the ring
 * displayd writes into (dpy_next, or the program's own poll on dpy_port() with POLLPORT | POLLRDBAND). The library
 * keeps nothing of what was drawn: a program redraws on EV_EXPOSE from its own model. */
#pragma once
#include "proto.h"

int dpy_open(const char *name);         /* 0, or -errno (displayd started on demand: the D11 service "display") */
void dpy_close(void);                   /* DPY_BYE: the windows go */
extern unsigned short dpy_w, dpy_h, dpy_depth;  /* the screen (D66: its logical size on a scaled card) */
extern unsigned short dpy_scale;                /* D66: its scale in halves (2: 1x), from the hello and EV_SCREEN */

/* windows */
int dpy_window(int kind, const char *title, int x, int y, int w, int h, int flags);    /* -> its id, or -errno */
int dpy_newwin(struct dpywin *d);       /* the whole request; filled back */
int dpy_title(int win, const char *title);
int dpy_resize(int win, int w, int h);
int dpy_destroy(int win);
int dpy_info(int win, struct dpyinfo *i);
int dpy_menu(int win, const char *menus, int n);   /* "Title\tItem\tItem\nTitle..." (n bytes): picks come as EV_MENU */

/* drawing (queued) */
void dpy_clip(int win, int x, int y, int w, int h);
void dpy_fill(int win, int x, int y, int w, int h, int pen);
void dpy_xor(int win, int x, int y, int w, int h);
void dpy_text(int win, int x, int y, int fg, int bg, int attr, const char *s, int n);  /* n bytes of UTF-8 */
void dpy_textf(int win, const struct dpyfont *f, int x, int y, int fg, int bg, int attr, const char *s, int n);
                                        /* in font f (dpy_font's; 0: the 8 x 8, as dpy_text) */
void dpy_copy(int win, int sx, int sy, int w, int h, int dx, int dy);
void dpy_image(int win, int id, int sx, int sy, int w, int h, int dx, int dy);
int dpy_flush(void);                    /* 0, or -errno (-EINVAL: an order was refused) */
/* D70 29 (docs/d70-zenith.md 29): no half-drawn change on the screen. dpy_batch: the queue may grow to BYTES (at most
 * 65536, DPY_DRAW's most; the default 2048) so a change is one batch the server applies whole before its push.
 * dpy_clip_base: win's clips are kept within the rectangle (w 0: none) - a damaged part drawn again with the program's
 * own drawing touches nothing else. Both the program's side only: any server */
void dpy_batch(unsigned bytes);
void dpy_clip_base(int win, int x, int y, int w, int h);

/* fonts (docs/d38-desktop.md "Fonts") */
int dpy_font(int font, struct dpyfont *f);     /* 0 the 8 x 8, DPYF_UI the desktop's: its metrics and widths -> 0,
                                                * -errno (then f is the 8 x 8's) */
int dpy_textw(const struct dpyfont *f, const char *s, int n);   /* n bytes of UTF-8: their width in f (0: 8 each) */

/* images and colours */
int dpy_image_new(int w, int h, int depth, int flags, const void *planes);    /* -> its id */
int dpy_image_free(int id);
/* D70 (docs/d70-zenith.md 4.5): Zenith's server (displayd-zenith on a card of 15-32 bits); elsewhere dpy_caps says no
 * flags, the requests answer an error and the orders draw nothing */
int dpy_caps(struct dpycaps *c);        /* -> 0 and c filled; -errno and c all 0 (an older or the base server) */
/* a font of the server's table (DPYFN_SMOOTH: smooth on a DPYCAP_AAFONT server), its metrics into f (may be 0) -> its
 * id, -errno (-ENOSYS: a server without the table) */
int dpy_fontload(const char *name, int size, int flags, struct dpyfont *f);
int dpy_fontfree(int id);
int dpy_rtextw(int font, const char *s, int n);   /* DPY_TEXTW: every code point's width -> pixels, -errno */
void dpy_rfill(int win, int x, int y, int w, int h, unsigned argb);     /* O_RFILL, 0xAARRGGBB */
/* O_RTEXT: fg, bg 0xAARRGGBB (bg's A 0: none, 255 the box); f 0 the 8 x 8 */
void dpy_rtext(int win, const struct dpyfont *f, int x, int y, unsigned fg, unsigned bg, int attr, const char *s, int n);
void dpy_rimage(int win, int id, int sx, int sy, int w, int h, int dx, int dy, int alpha);   /* O_RIMAGE */
int dpy_image_argb(int w, int h, const unsigned *argb);   /* IMG_ARGB: premultiplied 0xAARRGGBB rows -> its id */
/* D70 stages 4-5 (DPYCAP_SHARED; elsewhere an error, and O_NINE draws nothing) */
void dpy_nine(int win, int id, int l, int t, int r, int b, int x, int y, int w, int h, int alpha);  /* O_NINE (alpha
                                         * | NINE_HOLLOW) */
int dpy_image_name(int id, const char *name);   /* the manager's: DPY_IMAGE_NAME (id 0: the name removed) */
int dpy_image_find(const char *name);   /* DPY_IMAGE_FIND -> the id, -errno */
int dpy_style2(const struct dpystyle2 *s);      /* the manager's: DPY_WM_STYLE2 (0: DPY_WM_STYLE's frames) */
int dpy_pointer2(int id, int hx, int hy);       /* the manager's: DPY_POINTER2 (id 0: the classic pointer) */
/* D78 (DPY_PIXELS, DPYCAP_PIXELS; elsewhere an error): w x h bytes of px (rows bpr apart) through pal (256 longs
 * 0x00RRGGBB) at x, y of win, each pixel scale x scale (1-4); the queued orders are sent first -> 0, -errno */
int dpy_pixels(int win, const unsigned char *px, int bpr, int w, int h, const unsigned *pal, int x, int y, int scale);
/* D70 stage 11 (DPY_CLIP; elsewhere an error): the session's clipboard. set: n bytes of type ("text": CLIP_TEXT) ->
 * its serial, -errno; get: at most room bytes into buf, the whole length in *len -> the bytes written, -errno */
int dpy_clip_set(const char *type, const void *data, unsigned n);
int dpy_clip_get(char *type16, void *buf, unsigned room, unsigned *len);
int dpy_palette(unsigned short *pal, int n);    /* -> the screen's depth */
int dpy_mode(int mode);                  /* DPYM_HIRES, DPYM_LACE (DPYM_ASK: only asked) -> the mode now, -errno;
                                         * every client gets EV_SCREEN and dpy_w, dpy_h follow (D38 "Screen modes") */
int dpy_mode2(int mode, int depth);     /* D62: the mode and the depth (0 as it is; mode DPYM_ASK: the depth only;
                                         * depth DPYMD_ASK: only asked) -> mode | depth << 8, -errno; dpy_depth follows */
struct dpycard;
int dpy_card(struct dpycard *c, int set);    /* D63: DPY_CARD (DPYC_SET 0, DPYC_GET 1) -> 0, -errno */
int dpy_scaleset(int q);                     /* D66: DPY_SCALE (0 asks, DPYSC_AUTO, halves) -> q | DPYSCF_AUTO, -errno */
int dpy_fontset(const char *name, int size);    /* the desktop's font now: name in a buffer of DPY_FONTNAME bytes
                                         * (0 or "": the 8 x 8) -> 0, -errno;
                                         * every client gets EV_SCREEN with DPYS_FONT (D38 "Preferences") */

/* a screen of its own (DESIGN D55, docs/d55-screens.md): one a program; its events carry win 0. The answers that
 * change the picture are the vertical-blank count from which it shows: dpy_vwait(it) before drawing into the old */
int dpy_screen(struct dpyscr *s);       /* -> the count, -errno */
int dpy_scr_set(int what, unsigned a1, unsigned a2, int *bad);  /* SS_*: -> the count (SS_FRONT 0), -errno (bad: a[3]) */
int dpy_scr_close(void);
/* (D139) a sprite's two control words as one long, for a sprite whose first pixel is the screen's lores pixel x, line y
 * (interlaced: y / 2), h lines tall: written with one instruction, so that the chips never read half of it */
#ifndef DIW_V
#define DIW_V 0x2C                      /* the picture's first line in the frame (test builds: DIWV) */
#endif
static inline unsigned dpy_sprite_at(int x, int y, int h)
{
    unsigned c = (unsigned)(x + 0x80), v = (unsigned)(y + DIW_V), e = v + (unsigned)h;
    return (v & 255) << 24 | (c >> 1 & 255) << 16 | (e & 255) << 8 | (v >> 8 & 1) << 2 | (e >> 8 & 1) << 1 | (c & 1);
}
int dpy_vwait(unsigned n);              /* until the vertical-blank count is n (at most 100 ms) -> the count now */
int dpy_vcount(void);                   /* the count now */

/* events */
int dpy_port(void);                     /* poll it with POLLPORT | POLLRDBAND */
int dpy_next(struct dpyev *e, int ticks);       /* 1 an event, 0 none in time (ticks -1: wait), -errno */
int dpy_lost(void);                     /* the ring was full and events were dropped since the last call */

/* the window manager's (display/proto.h DPY_WM_*) */
int dpy_call(int type, unsigned a0, unsigned a1, unsigned a2, unsigned a3);
static inline int dpy_joy(void) { return dpy_call(DPY_JOY, 1, 0, 0, 0); }       /* (D139) DPYJ_*, or -errno */
