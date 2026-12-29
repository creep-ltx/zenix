/* SPDX-License-Identifier: GPL-2.0-only */
/* gfall (docs/d57-zine-guest.md 24): started as the Workbench starts a tool; asks for a library nobody has, does not look
 * whether it came, and calls it: the program ends by a fault, and the library must be named all the same. */
#include "gt.i"
    .text
    move.l  4.w,%a6
    move.l  276(%a6),%a2                /* ThisTask */
    lea     92(%a2),%a0                 /* pr_MsgPort */
    jsr     -384(%a6)                   /* WaitPort */
    lea     92(%a2),%a0
    jsr     -372(%a6)                   /* GetMsg: the WBStartup */
    lea     lname(%pc),%a1
    moveq   #0,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,%a6
    jsr     -30(%a6)
    moveq   #0,%d0
    rts
lname:  .asciz "nowhere.library"
    .even
