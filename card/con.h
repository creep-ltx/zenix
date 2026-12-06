/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* DESIGN D65: what card/con.c (the consoles on a card, shared by every driver) and a card's driver give each other */
#include "../kernel/kernel.h"          /* the types, the console's limits and structs (nothing of the kernel is linked) */
#include "../kernel/card.h"
#include "../kernel/cardproto.h"
#include "../kernel/hwinfo.h"

/* the consoles' text on a card at most: 128 x 100 (the remote control's grid, wasabid's WSB_GRID) */
#define CON_COLS 128
#define CON_ROWS 100

struct conpic {
    u8 *base;                           /* the first pixel (8 bits, pens) */
    u32 bpr;                            /* bytes a row, a multiple of 4 */
    u16 w, h;
};
extern const struct cardenv *cenv;
extern struct conpic cpic;

/* card/con.c */
int con_geom(int w, int h, int *cell, int *cols, int *rows);  /* cell (D66): cw | ch << 8, 0 auto; the cell taken out */
int con_set(int w, int h, int *cell, int *cols, int *rows);
extern u16 con_ow;                  /* (D66) the output's width when it enlarges the picture, 0 not (the driver sets it) */
void con_cells(int row, int x0, int x1, const u8 *ch, const u8 *at, const u8 *co);
void con_ucell(int row, int col, u16 v, u8 attr, u8 colour, int part);
void con_fill(int row, int n, u8 colour);
void con_move(int dst, int src, int n);
int con_jump(int k);
void con_clear(u8 colour);
void con_show(int cga);
void con_panic(void);
long con_line(u32 line, struct uconline *d);
unsigned short con_size(int which);

/* the driver's */
int drv_consize(int *w, int *h);                    /* a consoles' size it takes (0 x 0: its default, filled) -> 0, -EINVAL */
int drv_conpic(int w, int h, struct conpic *out);  /* the consoles' picture at that size -> 0, -errno */
void drv_conpal(const u16 *pal12);                  /* the consoles' 16 pens, 12-bit colours */
void drv_fill(int x, int y, int w, int h, u32 pen); /* in the consoles' picture */
void drv_copy(int sx, int sy, int dx, int dy, int w, int h);
void drv_sync(void);                                /* no blit writes the card any more */

/* waits: E-clock ticks */
static inline u32 ecl_us(u32 us) { return us * (cenv->eclock_hz / 1000u) / 1000u + 1; }
