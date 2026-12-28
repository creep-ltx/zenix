/* SPDX-License-Identifier: GPL-2.0-only */
/* ggad's start and its library calls (DESIGN D57 13.8): the program's entry first in its hunk; lcall(base, lvo, r)
 * loads d0-d7/a0-a5 from r[14], a6 the base, and calls the vector; d0 back, d1 kept in lcall_d1 (the math libraries'
 * doubles, SDivMod32's remainder). */
    .section .text.start,"ax"
    .globl  _start
_start:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    jsr     gmain
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts

    .text
    .globl  lcall, lcall_d1
lcall:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  56(%sp),%a1             /* r */
    move.l  48(%sp),%a6             /* base */
    move.l  52(%sp),%d0             /* lvo */
    lea     0(%a6,%d0.l),%a0
    pea     1f(%pc)
    move.l  %a0,-(%sp)
    movem.l (%a1),%d0-%d7/%a0-%a5
    rts
1:  move.l  %d1,lcall_d1
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
    .data
lcall_d1: .long 0

/* gcalls (d29 16.25): keeps(base, lvo): the vector called with d0, d1, a0 and a1 known; which of them it changed, bits 0-3 */
    .text
    .globl  keeps
keeps:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  48(%sp),%a6             /* base */
    move.l  52(%sp),%d2             /* lvo */
    pea     1f(%pc)
    pea     0(%a6,%d2.l)
    move.l  #0x11223344,%d0
    move.l  #0x55667788,%d1
    move.l  #0x00ABCDE0,%a0
    move.l  #0x00FEDCB0,%a1
    rts
1:  moveq   #0,%d2
    cmp.l   #0x11223344,%d0
    beq.s   2f
    addq.l  #1,%d2
2:  cmp.l   #0x55667788,%d1
    beq.s   3f
    addq.l  #2,%d2
3:  cmp.l   #0x00ABCDE0,%a0
    beq.s   4f
    addq.l  #4,%d2
4:  cmp.l   #0x00FEDCB0,%a1
    beq.s   5f
    addq.l  #8,%d2
5:  move.l  %d2,%d0
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts

/* ggfx (14.8): a Hook's entry (a0 the hook, a1 a character): the character stored at the hook's h_Data, which moves
 * on (FormatDate's and FormatString's output collected) */
    .text
    .globl  hook_put
hook_put:
    move.l  %a1,%d0
    move.l  16(%a0),%a1
    move.b  %d0,(%a1)+
    move.l  %a1,16(%a0)
    rts

/* gasl (15.12): a Hook's entry giving the bytes at its h_Data one by one in d0 (ParseDate's getCharFunc), 0 at the end */
    .text
    .globl  hook_get
hook_get:
    move.l  16(%a0),%a1
    moveq   #0,%d0
    move.b  (%a1),%d0
    beq.s   1f
    addq.l  #1,16(%a0)
1:  rts

/* gboopsi (D57 16.10): a Hook's entry as amiga.lib's HookEntry: (hook a0, object a2, message a1) onto the C stack and
 * the C function in h_SubEntry (offset 12) called; a BOOPSI class's dispatcher */
    .text
    .globl  hook_c
hook_c:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  %a1,-(%sp)
    move.l  %a2,-(%sp)
    move.l  %a0,-(%sp)
    move.l  12(%a0),%a3
    jsr     (%a3)
    lea     12(%sp),%sp
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
