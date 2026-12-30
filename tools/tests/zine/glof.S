/* SPDX-License-Identifier: GPL-2.0-only */
/* glof (docs/d57-zine-guest.md 28): puts a Copper list of its own into GfxBase's LOFlist, which graphics' vertical blank
 * server shows on an Amiga. No window can: the guest must stop with the line that asks for the whole machine (status 3). */
#include "gt.i"
    .text
    move.l  4.w,%a6
    lea     gname(%pc),%a1
    moveq   #0,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,%a2
    lea     dname(%pc),%a1
    moveq   #0,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,%a6
    move.l  50(%a2),%d4                 /* gb_LOFlist */
    lea     list(%pc),%a0
    move.l  %a0,50(%a2)
    moveq   #50,%d1
    jsr     LVO_Delay(%a6)
    move.l  %d4,50(%a2)
    moveq   #0,%d0
    rts
    .balign 4
list:   .long   0xFFFFFFFE
gname:  .asciz "graphics.library"
dname:  .asciz "dos.library"
