/* SPDX-License-Identifier: GPL-2.0-only */
/* gneed (docs/d57-zine-guest.md 23.26): started as the Workbench starts a tool; asks for a library nobody has and
 * ends without a window, as an Amiga program does then: the runtime's last line must name the library. */
#include "gt.i"
    .text
    move.l  4.w,%a6
    move.l  276(%a6),%a2                /* ThisTask */
    lea     92(%a2),%a0                 /* pr_MsgPort */
    jsr     -384(%a6)                   /* WaitPort */
    lea     92(%a2),%a0
    jsr     -372(%a6)                   /* GetMsg: the WBStartup */
    move.l  %d0,%a2
    lea     lname(%pc),%a1
    moveq   #37,%d0
    jsr     LVO_OpenLibrary(%a6)
    jsr     -132(%a6)                   /* Forbid */
    move.l  %a2,%a1
    jsr     -378(%a6)                   /* ReplyMsg */
    moveq   #0,%d0
    rts
lname:  .asciz "nosuch.library"
