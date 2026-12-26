/* SPDX-License-Identifier: GPL-2.0-only */
/* The screen file (DESIGN D62, docs/d62-screen-modes.md 6): the system's /etc/screen (the video standard, the console,
 * the desktop's default, the card's size) and a user's ~/.config/screen/screen (the desktop's lines); before D62 the
 * desktop's /etc/zdesk/screen and ~/.config/zdesk/screen (docs/d38-desktop.md "Screen modes", "Fonts",
 * "Preferences"), read when the new file has no desktop line. Read by displayd (the system's, at its start) and
 * screenprefs (and written by it); zdesk reads the user's with its own words (display/zdesk/conf.c). One reader
 * (display/lib/screenfile.c). */
#pragma once

#define SCREEN_SYS "/etc/screen"
#define SCREEN_OLD_SYS "/etc/zdesk/screen"
#define SCREEN_DEFFONT "microknight7"           /* MicroKnight 7/7 by luNix (display/fonts) */
#define SCREEN_DEFSIZE 7
#define SCREEN_USER ".config/screen/screen"     /* under $HOME */
#define SCREEN_OLD_USER ".config/zdesk/screen"

#define SF_DESKTOP 1                /* found: a desktop line (desktop, desktop-depth, desktop-font; mode, font) */
#define SF_CONSOLE 2                /* a console line (console, console-colours, console-font) */
#define SF_VIDEO 4                  /* video */
#define SF_RTG 8                    /* rtg */
#define SF_PI 16                    /* pi (D63) */
#define SF_CCARD 32                 /* console-card (D65) */
#define SF_DCARD 64                 /* desktop-card (D65) */
#define SF_CCELL 128                /* console-cell (D66) */
#define SF_DSCALE 256               /* desktop-scale (D66): alone it is not a desktop line for the older files */
#define SF_ZCARD 512                /* zdesk-card (D65 12.1) */
struct dpyscreen {
    int mode;                   /* DPYM_HIRES, DPYM_LACE, DPYM_SHRES, DPYM_SHRES_LACE ("auto" and no line: hires) */
    char font[32];              /* "font NAME SIZE": NAME; "" the 8 x 8 ("font builtin", "font topaz 8", no line) */
    int size;                   /* SIZE (0 with the 8 x 8) */
    int fdef;                   /* no font line: on the chipset's screen SCREEN_DEFFONT, where it is installed */
    int depth;                  /* desktop-depth: 2, 3 or 4 (0: auto, the machine's) */
    int found;                  /* SF_* */
    /* the system's lines (D62), read but used only by screenprefs and init (which reads them itself) */
    int video;                  /* 0 auto, 1 PAL, 2 NTSC */
    int cmode;                  /* console: 0 hires, 1 hires-lace (auto, no line: hires) */
    int colours;                /* console-colours: 0 auto, 2, 4, 8, 16 */
    char cfont[24];             /* console-font: auto, none or NAME ("auto": no line) */
    int rw, rh, rbits;          /* rtg WxH[xBITS]: 0 0 0 "rtg front" or no line (the front screen as it is) */
    int pw, ph, pbits;          /* (D63) pi WxHxBITS: the Pi's picture (BITS 8, 16, 32); 0 0 0 "pi off" or no line */
    int cc, ccw, cch;           /* (D65) console-card: cc -1 off, 0 auto (and no line), 1 the size ccw x cch */
    int dc, dcw, dch, dcbits;   /* (D65) desktop-card: dc -1 off, 0 auto (no line), 1 the size (dcbits 0: 8) */
    int ccell;                  /* (D66) console-cell: 0 auto (and no line), else cw | ch << 8 */
    int dscale;                 /* (D66) desktop-scale: 0 auto (and no line), else in halves (2 1x, 3 1.5x, 4, 6, 8) */
    int zc;                     /* (D65 12.1) zdesk-card: -1 off (zdesk on the chipset), 0 auto (and no line) */
};
/* D66: "auto|1|1.5|2|3|4" -> 0 or the scale in halves, -1 another word; the scale's word into b (8 bytes) */
int dpy_scaleword(const char *w);
const char *dpy_scalename(int q, char *b);
/* D66: "auto|8x8|8x16|16x16|16x32" -> 0 or cw | ch << 8, -1 another word */
int dpy_cellword(const char *w);
/* path read into s -> 0; -ENOENT (no file: s the defaults). A line not understood is skipped; the first is said on
 * standard error ("WHO: PATH line N: not understood (...): LINE", with how many more there were): one line however
 * broken the file is, and the rest of it still counts */
int dpy_screenfile(const char *path, struct dpyscreen *s, const char *who);
