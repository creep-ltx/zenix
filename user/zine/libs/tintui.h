/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* tintui.library (docs/d29-zine.md 16.73): what its questions and pointer (tintui.c) and its windows (twin.c) share. The includer
 * has the types (zlib.h or guest.h). */
#include "../ztui.h"
#define REG(o)   (*(volatile u16 *)(0xDFF000 + (o)))
#define INTENAR  REG(0x01C)
#define DMACON   REG(0x096)
#define INTENA   REG(0x09A)
#define COLOR(n) REG(0x180 + 2 * (n))

#define LMB 0x68
#define RMB 0x69
#define UP 0x80
#define MOVE 0xFF                       /* (no key's code) */
#define NRING 32
/* the events the vertical blank has put aside: own: whose they are (a task; 0 a question's), w: the window */
struct tev { u16 code, qual; s16 x, y; u32 w, own; };
struct ring { u32 n; struct tev e[NRING]; };
void tt_put(struct ring *r, const struct tev *e);       /* (interrupts off) */
int tt_take(struct ring *r, struct tev *e, u32 own);

/* hardware sprite 0 as the mouse pointer */
#define PMAX 64                         /* its rows */
#define SPRSZ ((PMAX + 2) * 16)
struct ptr { u32 spr, data; u8 sx, sy, pw, own; };      /* its chip RAM, the image in it, the screen's halvings; the sprite's width in
                                         * words; own: on a display of the library's */
void tt_pointer(struct ptr *p, const u8 *win, s16 x, s16 y);
extern const u16 tt_cols[7];            /* a screen's first four colours and the pointer's three */

extern struct ztui *tt_t;
void tt_hooks(void);                    /* a question or the windows came or went */
int tt_asking(void);
void tt_beam(void);                     /* to the next frame */
static inline u16 irq_off(void) { u16 s = INTENAR & 0x4000; INTENA = 0x4000; return s; }
static inline void irq_on(u16 s) { if (s) INTENA = 0xC000; }

/* twin.c */
void tw_start(u8 *gfx, u8 *intui);
int tw_any(void);
void tw_frame(void);                    /* every frame no question is up, interrupts off */
void tw_ptr_gone(void);                 /* a question had sprite 0 */
