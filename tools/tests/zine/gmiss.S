/* SPDX-License-Identifier: GPL-2.0-only */
/* gmiss (DESIGN D57 12.8): calls graphics.library's QBlit (-276), which guest mode lacks (a queued
 * blit; no program has asked for it): the guest must stop with the line that names it (status 3). (DrawImage
 * until step (b) had it, OpenScreen until step (f), LoadView until it got a line of its own: gcalls patch.) */
#include "gt.i"
    .text
    move.l  4.w,%a6
    lea     gname(%pc),%a1
    moveq   #0,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,%a6
    sub.l   %a1,%a1
    jsr     -276(%a6)                   /* QBlit(NULL) */
    moveq   #0,%d0
    rts
gname:  .asciz "graphics.library"
