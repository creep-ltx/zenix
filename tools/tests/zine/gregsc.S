/* SPDX-License-Identifier: GPL-2.0-only */
    .text
    .globl rcall
/* rcall(base, lvo, r): d0, d1, a0, a1, d2, d3, a2 from r, the call, its d0, d1, a0, a1 back in r (gregs) */
rcall:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  56(%sp),%a2
    move.l  48(%sp),%a6
    move.l  52(%sp),%d2
    lea     0(%a6,%d2.l),%a4
    suba.l  %a3,%a3                 /* (TextFit's constraining extent: none) */
    move.l  (%a2),%d0
    move.l  4(%a2),%d1
    move.l  8(%a2),%a0
    move.l  12(%a2),%a1
    move.l  16(%a2),%d2
    move.l  20(%a2),%d3
    move.l  %a2,-(%sp)
    move.l  24(%a2),%a2
    jsr     (%a4)
    move.l  (%sp)+,%a2
    movem.l %d0-%d1/%a0-%a1,(%a2)
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
