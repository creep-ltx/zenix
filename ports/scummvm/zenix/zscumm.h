/* SPDX-License-Identifier: GPL-2.0-only */
/* ScummVM on Zenix (docs/d140-scummvm.md 8): the part that speaks with the display and the sound server, in C.
 * zenix.cpp, ScummVM's backend, knows Zenix only through this header. One picture of 8-bit pixels at a time. */
#ifndef ZSCUMM_H
#define ZSCUMM_H
#ifdef __cplusplus
extern "C" {
#endif
enum { ZP_NONE, ZP_KEY, ZP_BUTTON, ZP_MOTION, ZP_REDRAW, ZP_CLOSE };
struct zpev {
    int type;
    int code;                   /* ZP_KEY: the raw key; ZP_BUTTON: 1 left, 2 right, 3 middle */
    int up, repeat;
    int shift, ctrl, alt, amiga, caps;
    int ch;                     /* ZP_KEY: its character (Unicode), 0 none */
    int x, y;                   /* the pointer in the picture's pixels (kept inside it) */
};
enum { ZP_AUTO = -1, ZP_WINDOW, ZP_SCREEN };
/* a picture of w x h: in a window of the desktop, or on a screen of its own (256 colours: AGA). ZP_AUTO: a window where
 * the desktop has many colours, else the screen. tall: a window shows its pixels 6/5 as high as wide.
 * -> what it became, -errno */
int zp_open(const char *title, int w, int h, int how, int tall);
void zp_close(void);
void zp_title(const char *title);
void zp_palette(const unsigned *rgb);       /* 256 of 0x00RRGGBB: kept for zp_push; on a screen they show at once */
int zp_palette_live(void);                  /* 1: a changed palette changes what is shown; 0: push the picture again */
/* x, y, w, h of the picture shown; px its first pixel (0, 0), bpr bytes a row */
void zp_push(const unsigned char *px, int bpr, int x, int y, int w, int h);
int zp_event(struct zpev *e);               /* 1 an event, 0 none now, -errno: the display is gone */
const char *zp_error(int e);

unsigned zp_ms(void);                       /* since the first call */
void zp_sleep(unsigned ms);

int zp_sound(unsigned rate);                /* 0, -errno (then mixed for nobody, and tried again each second) */
int zp_sound_room(void);                    /* the frames to mix now */
void zp_sound_put(const short *lr, int frames);
void zp_sound_go(void);                     /* after the last put of a round: the server plays on if it rested */
void zp_sound_close(void);
#ifdef __cplusplus
}
#endif
#endif
