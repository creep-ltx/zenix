/* SPDX-License-Identifier: GPL-2.0-only */
/* zrow: blocks asked for one after the other in a fresh session lie one after the other, the small one not in a leftover of
 * Zenix's memory (docs/d29-zine.md 16.64). The sizes are two hunks of IRIS' Kilkenny, which jumps to the end of the first and
 * runs on into the second. Exit 0, else the step: 1 no memory, 2 apart. PC-relative code. */
#include "zt.i"
    .text
start:
    movem.l %d2-%d4/%a6,-(%sp)
    move.l  4.w,%a6
    moveq   #1,%d4
    move.l  #0x5708,%d0
    moveq   #1,%d1                  /* MEMF_PUBLIC */
    jsr     LVO_AllocMem(%a6)
    move.l  %d0,%d2
    beq.s   9f
    move.l  #0xE58,%d0
    moveq   #1,%d1
    jsr     LVO_AllocMem(%a6)
    move.l  %d0,%d3
    beq.s   9f
    move.l  %d3,%a1
    move.l  #0xE58,%d0
    jsr     LVO_FreeMem(%a6)
    move.l  %d2,%a1
    move.l  #0x5708,%d0
    jsr     LVO_FreeMem(%a6)
    moveq   #2,%d4
    sub.l   %d2,%d3
    cmp.l   #0x5708,%d3
    bne.s   9f
    moveq   #0,%d4
9:  move.l  %d4,%d0
    movem.l (%sp)+,%d2-%d4/%a6
    rts
