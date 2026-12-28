/* SPDX-License-Identifier: GPL-2.0-only */
/* gfpu N (DESIGN D57 12.3 K3): FP0 holds N (the argument's first digit) across 40 Delays while another guest does
 * the same with its own number; "gfpu: N ok" or "gfpu: N bad". First the FPU reset as
 * Aztec C's start does it (23.30): frestore of a null frame in a Supervisor() function, and fsave with it back */
#include "gt.i"
    .text
    move.l  4.w,%a6
    moveq   #0,%d7
    move.b  (%a0),%d7                   /* the argument's first character */
    sub.b   #'0',%d7
    lea     reset(%pc),%a5
    jsr     -30(%a6)                    /* Supervisor */
    lea     dosname(%pc),%a1
    moveq   #36,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,%a6
    fmove.l %d7,%fp0
    fmove.l %d7,%fp7
    moveq   #39,%d6
1:  moveq   #1,%d1
    jsr     LVO_Delay(%a6)
    fmove.l %fp0,%d0
    cmp.l   %d7,%d0
    bne.s   bad
    fmove.l %fp7,%d0
    cmp.l   %d7,%d0
    bne.s   bad
    dbra    %d6,1b
    lea     t_ok(%pc),%a0
    bra.s   2f
bad:
    lea     t_bad(%pc),%a0
2:  add.b   #'0',%d7
    move.b  %d7,6(%a0)
    move.l  %a0,%d1
    jsr     LVO_PutStr(%a6)
    moveq   #0,%d0
    rts
reset:
    clr.l   -(%sp)
    frestore (%sp)+
    fsave   -(%sp)
    frestore (%sp)+
    rte
dosname: .asciz "dos.library"
t_ok:   .asciz "gfpu: N ok\n"
t_bad:  .asciz "gfpu: N bad\n"
