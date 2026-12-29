/* SPDX-License-Identifier: GPL-2.0-only */
/* gdet (docs/d57-zine-guest.md 23.52): started as the Workbench starts a tool; starts a process and ends, so the main task's stack,
 * a region of its own, is freed while the process lives on. The process writes PROGDIR:gdet.txt and ends. */
#include "gt.i"
    .text
    move.l  4.w,%a6
    move.l  276(%a6),%a2                /* ThisTask */
    lea     92(%a2),%a0                 /* pr_MsgPort */
    jsr     -384(%a6)                   /* WaitPort */
    lea     92(%a2),%a0
    jsr     -372(%a6)                   /* GetMsg: the WBStartup */
    move.l  %d0,%a2
    lea     dname(%pc),%a1
    moveq   #37,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,%d7
    beq.s   1f
    lea     dos(%pc),%a0
    move.l  %d0,(%a0)
    move.l  %d0,%a6
    lea     tags(%pc),%a0
    lea     child(%pc),%a1
    move.l  %a1,4(%a0)
    move.l  %a0,%d1
    jsr     -498(%a6)                   /* CreateNewProc */
    move.l  4.w,%a6
1:  jsr     -132(%a6)                   /* Forbid */
    move.l  %a2,%a1
    jsr     -378(%a6)                   /* ReplyMsg */
    moveq   #0,%d0
    rts
child:
    move.l  dos(%pc),%a6
    moveq   #5,%d1
    jsr     -198(%a6)                   /* Delay */
    lea     fname(%pc),%a0
    move.l  %a0,%d1
    move.l  #1006,%d2                   /* MODE_NEWFILE */
    jsr     -30(%a6)                    /* Open */
    move.l  %d0,%d4
    beq.s   2f
    move.l  %d4,%d1
    lea     text(%pc),%a0
    move.l  %a0,%d2
    moveq   #9,%d3
    jsr     -48(%a6)                    /* Write */
    move.l  %d4,%d1
    jsr     -36(%a6)                    /* Close */
2:  moveq   #0,%d0
    rts
    .balign 4
dos:    .long 0
tags:   .long 0x800003EB, 0, 0          /* NP_Entry */
dname:  .asciz "dos.library"
fname:  .asciz "PROGDIR:gdet.txt"
text:   .ascii "lives on\n"
    .even
