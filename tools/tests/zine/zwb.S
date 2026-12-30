/* SPDX-License-Identifier: GPL-2.0-only */
/* zwb: a program as Blitz Basic makes them (d29 16.31): it begins with jsr and looks for the Workbench's screen from
 * IntuitionBase FirstScreen. The screen must be there, 640 wide, and gone after CloseWorkBench. The end is Blitz's
 * run-time error, trap #0 with a text at d0, which ZINE must say: "zwb finds it and closes it", else what failed. */
#include "zt.i"
    .text
    .word   0x4eb9                  /* jsr begin, long: gas would shorten it */
    .long   begin
    trap    #0
begin:
    move.l  4.w,%a6
    lea     intname(%pc),%a1
    moveq   #0,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,%a6
    bsr.s   find
    lea     tnone(%pc),%a1
    beq.s   9f
    lea     tsize(%pc),%a1
    cmp.w   #640,12(%a0)            /* sc_Width */
    bne.s   9f
    lea     tname(%pc),%a1
    move.l  26(%a0),%a2             /* sc_DefaultTitle: "Workbench Screen", as Blitz's FindScreen looks for */
    cmp.l   #0x576f726b,(%a2)       /* "Work" */
    bne.s   9f
    cmp.l   #0x53637265,10(%a2)     /* "Scre" */
    bne.s   9f
    jsr     -78(%a6)                /* CloseWorkBench */
    lea     tstay(%pc),%a1
    tst.l   %d0
    beq.s   9f
    bsr.s   find
    bne.s   9f
    lea     tgood(%pc),%a1
9:  move.l  %a1,%d0
    rts
find:                               /* the Workbench's screen in a0, or Z */
    lea     60(%a6),%a0             /* FirstScreen */
1:  move.l  (%a0),%d0
    beq.s   2f
    move.l  %d0,%a0
    move.w  20(%a0),%d0             /* sc_Flags */
    .word   0xc07c, 15, 0x0c40, 1   /* and.w #15,d0; cmpi.w #1,d0: the words ZINE looks for */
    bne.s   1b
    moveq   #1,%d0
2:  tst.l   %d0
    rts
intname: .asciz "intuition.library"
tnone:  .asciz "no Workbench screen"
tsize:  .asciz "a Workbench screen of another width"
tname:  .asciz "a Workbench screen of another name"
tstay:  .asciz "the Workbench screen did not close"
tgood:  .asciz "zwb finds it and closes it"
    .even
