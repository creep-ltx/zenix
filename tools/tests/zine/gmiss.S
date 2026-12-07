/* SPDX-License-Identifier: GPL-2.0-only */
/* gmiss (DESIGN D57 12.8): calls intuition.library's OpenScreen (-198), which guest mode does not have yet (custom
 * screens: step (f)): the guest must stop with the line that names it (status 3). (DrawImage until step (b) had it.) */
#include "gt.i"
    .text
    move.l  4.w,%a6
    lea     iname(%pc),%a1
    moveq   #0,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,%a6
    jsr     LVO_OpenScreen(%a6)
    moveq   #0,%d0
    rts
iname:  .asciz "intuition.library"
