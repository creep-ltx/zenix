/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* The guest runtime and its custom screens' library, zscreen.library (DESIGN D57, docs/d57-zine-guest.md 20.4): a
 * private interface, the two built and shipped together (ZS_ABI). The library is a small window server for the
 * guest's custom screens: the runtime sends it the requests it sends displayd for a desktop window (DPY_WIN_NEW,
 * DPY_WIN_SET, DPY_CANVAS, DPY_MENU, DPY_WIN_CLOSE) when the window is on a custom screen, and the library answers
 * with the same events (struct dpyev) through rt->event. Plain types only: included by freestanding library code. */

#define ZS_ABI 9
#define ZS_WIN 0x4000                   /* a custom screen's window ids: ZS_WIN + n (the desktop's are small numbers) */
#define ZSR_CANVAS 100                  /* (req, private) a window's canvas is new: a1 struct zs_canvas * */

#define ZSR_DIRECT 101                  /* (req, private, 22.13) a1 1: the window is known to the runtime (it may draw on the
                                         * screen's planes from now on), 0: its own canvas again, 2: it is open
                                         * and has its port (it may become the active one), 3: the program draws through
                                         * its RastPort into the BitMap a2 (1: one of the screen's, 29.20) */
#define ZSR_ACTIVE 102                  /* (req, private, 25.1) the window gets the keys: ActivateWindow */

struct zs_canvas {                      /* a window's canvas: plane after plane */
    unsigned planes, pstride;
    unsigned short bpr, depth, w, h, pad;
    unsigned window;                    /* its struct Window (the bar shows its ScreenTitle while it is active) */
};

struct dpyev;
struct zs_rt {                          /* the runtime's half, given to zs_setup */
    unsigned abi;
    unsigned char *gfx, *intui;         /* the bases (the library draws through graphics.library) */
    int (*dpy)(int type, unsigned a0, unsigned a1, unsigned a2, unsigned a3);  /* displayd (dpy_call) */
    void (*event)(const struct dpyev *e);      /* an event for a window of the guest's (ev.win its id) */
    unsigned (*chip)(unsigned size, unsigned *base, unsigned *rsize);  /* a chip RAM region of its own: its usable
                                         * start (8-aligned), the region's base and size; 0 none */
    void (*chipfree)(unsigned p, unsigned size);
    void (*say)(const char *s);         /* a line on the guest's error output ("zine: NAME: " before it) */
    int (*desk)(unsigned short *wh, unsigned short *pal);  /* the desktop: w, h, then up to 16 colours -> its depth,
                                         * or -1 without a desktop */
    unsigned char *(*wb)(void);         /* the public screen (the Workbench's stand-in) */
    unsigned (*now)(void);              /* 100 Hz ticks */
    int debug;                          /* ZINE_GDEBUG set: the library says what it does */
    int way;                            /* (22.8) how its screens are shown: ZSW_* */
    unsigned short key, kmask, kqual;   /* the key that switches window and full screen: its raw code (0xFFFF none), the
                                         * qualifiers that count (GQ_*) */
    unsigned short kboth;                   /* ... and either Shift (1), either Alt (2) */
    void (*keep)(int way);              /* the user switched: remembered for this program */
    const char *name;                   /* the program's name (a screen without a title) */
    void (*canvas)(int id, unsigned planes, unsigned pstride, unsigned bpr, int top);   /* (22.13) window id draws on these
                                         * planes now (the screen's), its first top lines still on
                                         * its own canvas (the screen's title bar is over them, 23.51); planes 0: on its own again */
    void (*covered)(int d);             /* (23.19) one more (1) or less (-1) such window with others drawn over it: uncover
                                         * is asked for before its picture is touched */
    const struct cx_ops *const *cx;     /* (D137) where a graphics card's drawing is once cybergraphics.library is loaded */
};

#define ZSW_AUTO 0                      /* nothing said: a screen of the display's own where it can, else a window */
#define ZSW_WINDOW 1
#define ZSW_FULL 2

struct zs_ops {                         /* the library's half, the answer of zs_setup */
    unsigned abi;
    int (*req)(int id, int type, unsigned a1, unsigned a2, unsigned a3);   /* DPY_WIN_NEW: id 0, a1 the Screen, a2
                                         * struct dpywin * (kind WK_DESKTOP: a backdrop window), a3 struct zs_canvas * -> the window's id
                                         * (ZS_WIN + n) */
    int (*event)(const struct dpyev *e);       /* a display event the runtime has no window for: 1 if it was ours */
    unsigned char *(*dri)(unsigned char *scr); /* a custom screen of ours: its DrawInfo; else 0 */
    unsigned char *(*pub)(const char *name, int n);    /* a public custom screen by name, or (name 0) the n-th one */
    const char *(*pubname)(unsigned char *scr);        /* its public name, 0 when it is not public */
    void (*front)(unsigned char *scr, int back);       /* ScreenToFront/Back (scr 0: the Workbench, the desktop) */
    int (*colours)(unsigned char *vpcm, unsigned first, unsigned n, unsigned *rgb, int set);   /* a custom screen's
                                         * ViewPort or ColorMap: its colours read (set 0) or set, 3 longs (32-bit
                                         * components) each -> the palette's size; -1 not ours */
    void (*bmdirty)(unsigned char *bm, int x0, int y0, int x1, int y1);  /* drawn on a BitMap no window has */
    void (*flush)(void);                /* the fallback windows' changes shown (the runtime's flush) */
    int (*publock)(unsigned char *scr, int d);  /* a public custom screen's LockPubScreen (+1) or Unlock (-1)
                                         * count (CloseScreen refuses while it is held) -> the count, -1 not ours */
    int (*vnext)(unsigned *vc);         /* (21.1) a screen buffer's messages wait for a vertical blank: 1 and the
                                         * earliest count, else 0 */
    void (*vdue)(unsigned now);         /* ... those whose count came (now: the count) replied */
    int (*pen)(unsigned char *vpcm, int n, unsigned *rgb, unsigned flags);     /* (21.5) ObtainPen on a custom
                                         * screen's ColorMap: n -1 a free pen -> the pen, -1 none; -2 not ours */
    void (*penfree)(unsigned char *vpcm, int n);        /* ReleasePen */
    void (*uncover)(int id);            /* (23.19) the planes hold window id whole until the next flush */
    void (*wrote)(unsigned a, unsigned b);     /* (23.21) the memory a to b was written: a screen's lines there changed */
    void (*vsprites)(unsigned char *vp, unsigned char **v, unsigned n);        /* (23.24) a screen's VSprites are these now */
};
/* (21.3) a window's own pointer reaches the library as DPY_WIN_SET WS_POINTER (a2 its struct dpyptr, copied): the
 * screen shows its active window's (SS_POINTER, the screen's colours 17-19) */
