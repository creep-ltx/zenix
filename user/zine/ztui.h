/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* zine.blob and its tintui.library (docs/d29-zine.md 16.73): what the two share, built and shipped together. The blob loads the
 * library at the first question and gives it this at its first vector (-30); while ask is 0 there is no library, and while hook is 0 it
 * asks nothing. */
enum { TT_EASY, TT_AUTO, TT_ALERT };
#define TT_NO 0x80000000u               /* ask: it could not be asked: said and answered as without the library */
struct ztui {
    u32 (*ask)(u32 what, const u32 *a); /* the library's: a question with the call's arguments; its answer, or TT_NO */
    u32 (*hook)(u32 chain);             /* the library's, while it asks: every frame (chain 0) and every chain of InputEvents, interrupts
                                         * off; 1: Intuition's part gets none of them */
    s16 x, y;                           /* the pointer on the active window's screen */
    u32 n;                              /* zi_frame's count of frames */
    void (*update)(void);               /* hook changed */
    u32 (*spr0)(u32 data);              /* hardware sprite 0 on the screens shown: 0 when it is not the pointer's (any more) */
    const u32 *shown;                   /* the screen shown */
    const u16 *sprfm;                   /* FMODE's sprite width bits */
    const u8 *on, *chips;               /* more than one task; AGA, ECS, PAL */
    /* windows with something to see (step 3) */
    void (*open)(u8 *w, const u8 *nw, const u32 *tags);         /* the library's: a Window the blob has made is finished */
    u32 (*ev)(const void *ie);          /* ... an InputEvent for Intuition, interrupts off; 1: it was taken. The active window may be another then */
    void (*activate)(u8 *w);
    void (*idcmp)(u8 *w, u32 cls, u16 code, u16 q, int once, u32 iaddr);        /* iaddr 0: the previous keys */
    u32 (*key)(u16 code, u16 q, u8 *b); /* a key as characters */
    u8 *const *wins;                    /* the open windows, the active one last */
    const u8 *nwin;
    const u32 *stk;                     /* the supervisor stack's top */
};
#define TT_WSEQ 310                     /* a Window's number in the order of opening: behind what blibs.c WIN_ALL has */
#define TT_PENS 338                     /* SA_Pens, in the Screen's ExtData */
#define TT_LIST 414                     /* a screen's Copper list: 68 past the Screen (blibs.c show_screen) */
#define TT_COP1 0x0B60u                 /* list 1 (blob.h ZCOP1: 32 bytes, the list itself 8) */
