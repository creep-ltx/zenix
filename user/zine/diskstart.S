/* SPDX-License-Identifier: GPL-2.0-only */
/* diskstart's entry (diskstart.c): the program's start first in its hunk, with its arguments (a0, d0); lcall(base, lvo,
 * r): d0-d7/a0-a5 from r[14], a6 the base, the vector called; d0 back */
    .section .text.start,"ax"
    .globl  _start
_start:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  %d0,-(%sp)
    move.l  %a0,-(%sp)
    jsr     dsmain
    addq.l  #8,%sp
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts

    .text
    .globl  lcall
lcall:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  56(%sp),%a1             /* r */
    move.l  48(%sp),%a6             /* base */
    move.l  52(%sp),%d0             /* lvo */
    pea     1f(%pc)
    pea     0(%a6,%d0.l)
    movem.l (%a1),%d0-%d7/%a0-%a5
    rts
1:  movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts

/* bootcall(pc, io, sys, a0): pc called with A1 the request and A6 ExecBase, all else saved; d0 back, its A0 stored */
    .globl  bootcall
bootcall:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  48(%sp),%a0
    move.l  52(%sp),%a1
    move.l  56(%sp),%a6
    jsr     (%a0)
    move.l  60(%sp),%a1
    move.l  %a0,(%a1)
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
