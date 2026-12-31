/* SPDX-License-Identifier: GPL-2.0-only */
/* gint's instructions (gint.c): i_NAME(u32 *v): d0-d3, a0 and a1 from v[0]-v[5], every condition code set, the instruction, the
 * registers back and the condition codes in v[6]. A 68060 lacks all of them */
    .chip   68020
    .text
/* (the condition codes: right behind the instruction) */
#define I(name, ...) \
    .globl  i_##name; \
i_##name: \
    movem.l %d2-%d3/%a2,-(%sp); \
    move.l  16(%sp),%a2; \
    move.w  d1F(%pc),%ccr; \
    movem.l (%a2),%d0-%d3/%a0-%a1; \
    __VA_ARGS__; \
    move.w  %ccr,26(%a2); \
    movem.l %d0-%d3/%a0-%a1,(%a2); \
    movem.l (%sp)+,%d2-%d3/%a2; \
    rts
I(mulu, mulu.l %d0,%d1:%d2)
I(muls, muls.l %d0,%d1:%d2)
I(mulsinc, muls.l (%a0)+,%d1:%d2)
I(muluimm, mulu.l #0xDEADBEEF,%d1:%d2)
I(mulupc, mulu.l pcdat(%pc),%d1:%d2)
I(mulsidx, muls.l (8,%a0,%d3.w*4),%d1:%d2)
I(mulubd, mulu.l (0x1234.l,%a1,%d3.l*8),%d1:%d2)
I(mulspre, muls.l ([4,%a0,%d3.l*4],6),%d1:%d2)
I(mulupost, mulu.l ([4,%a0],%d3.w*4,8),%d1:%d2)
I(divu, divu.l %d0,%d1:%d2)
I(divs, divs.l %d0,%d1:%d2)
I(divudec, divu.l -(%a1),%d1:%d2)
I(divsabs, divs.l absdat,%d1:%d2)
I(mpwl, movep.l %d0,1(%a0))
I(mpww, movep.w %d0,2(%a0))
I(mprl, movep.l 1(%a0),%d1)
I(mprw, movep.w 2(%a0),%d1)
I(cmpb, cmp2.b (%a0),%d0)
I(cmpw, cmp2.w (%a0),%d0)
I(cmpl, cmp2.l (%a0),%d0)
I(cmpab, cmp2.b (%a0),%a1)
I(cmpaw, cmp2.w (%a0),%a1)
I(chkl, chk2.l (%a0),%d0)
I(cas2w, cas2.w %d0:%d1,%d2:%d3,(%a0):(%a1))
I(cas2l, cas2.l %d0:%d1,%d2:%d3,(%a0):(%a1))
I(casl, cas.l %d0,%d1,1(%a0))
I(casw, cas.w %d0,%d1,3(%a0))
    .balign 4
pcdat: .long 0x87654321
absdat: .long 0xFFFF1235
d1F: .word 0x1F
/* the exceptions they take: the vector's number noted by the task's trap handler (its number on the stack, then the frame) */
    .globl  i_chktrap, i_divtrap, taker, took
i_chktrap:
    move.w  #0,which
    moveq   #5,%d0
    chk2.l  far(%pc),%d0
after:
    rts
i_divtrap:
    move.w  #4,which
    move.l  %d2,-(%sp)
    moveq   #0,%d0
    moveq   #1,%d1
    moveq   #1,%d2
    divu.l  %d0,%d1:%d2
    move.l  (%sp)+,%d2
    rts
taker:
    move.l  %a0,-(%sp)
    lea     took,%a0
    add.w   which,%a0
    move.l  4(%sp),(%a0)
    cmp.l   #6,4(%sp)
    bne.s   1f
    lea     after(%pc),%a0          /* (an emulated 68020 gives CHK2's own address, and would go round for ever) */
    move.l  %a0,10(%sp)
1:  move.l  (%sp)+,%a0
    addq.l  #4,%sp
    rte
    .balign 4
far: .long 10, 100
    .data
took: .long 0, 0
which: .word 0
