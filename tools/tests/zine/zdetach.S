/* SPDX-License-Identifier: GPL-2.0-only */
/* zdetach (d29 16.16): a program that detaches from its Shell, as compiled AMOS programs and many tools do: with a
 * CLI it starts its own first segment with CreateProc and returns 3 at once; the new process (no CLI) sleeps half a
 * second, says so and ends with 5. The session must go on until that process ends, and answer 3. */
#include "zt.i"
#define LVO_FindTask    -294
#define LVO_CreateProc  -138
#define LVO_Delay       -198
#define pr_CLI          172
    .text
start:
    movem.l %d2-%d5/%a2/%a6,-(%sp)
    move.l  4.w,%a6
    lea     dosname(%pc),%a1
    moveq   #0,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,%d5
    beq.s   9f
    sub.l   %a1,%a1
    jsr     LVO_FindTask(%a6)
    move.l  %d0,%a2
    move.l  %d5,%a6
    tst.l   pr_CLI(%a2)
    beq.s   child
    lea     name(%pc),%a0
    move.l  %a0,%d1
    moveq   #0,%d2
    lea     start-4(%pc),%a0
    move.l  %a0,%d3
    lsr.l   #2,%d3
    move.l  #4096,%d4
    jsr     LVO_CreateProc(%a6)
    tst.l   %d0
    beq.s   9f
    moveq   #3,%d0
    bra.s   10f
child:
    moveq   #25,%d1
    jsr     LVO_Delay(%a6)
    jsr     LVO_Output(%a6)
    move.l  %d0,%d1
    lea     said(%pc),%a0
    move.l  %a0,%d2
    moveq   #saidend-said,%d3
    jsr     LVO_Write(%a6)
    moveq   #5,%d0
    bra.s   10f
9:  moveq   #20,%d0
10: movem.l (%sp)+,%d2-%d5/%a2/%a6
    rts
dosname: .asciz "dos.library"
name:   .asciz "zdetach"
said:   .ascii "zdetach: the second process ran on\n"
saidend:
