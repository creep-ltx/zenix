/* SPDX-License-Identifier: GPL-2.0-only */
/* zintsrv: the interrupts' master switch over AddIntServer, RemIntServer and SetIntVector (docs/d29-zine.md 16.64). Each is called
 * with the master switched off in INTENA (the program's own write, no Disable) and once inside Disable/Enable. It writes the
 * six answers as 0 or 1: the switch after AddIntServer, RemIntServer, SetIntVector; the same three inside Disable. RAMSES'
 * Jesus switches everything off, adds its server and waits for it. Exit 0. PC-relative code. */
#include "zt.i"
    .text
start:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  4.w,%a6
    lea     dosn(%pc),%a1
    moveq   #0,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,%d5
    lea     res(%pc),%a3
    lea     0xDFF000,%a4
    lea     srv(%pc),%a2
    lea     code(%pc),%a0
    move.l  %a0,18(%a2)             /* is_Code */
    bsr     round
    jsr     -120(%a6)               /* Disable */
    bsr     round
    jsr     -126(%a6)               /* Enable */
    move.l  %d5,%a6
    jsr     LVO_Output(%a6)
    move.l  %d0,%d1
    lea     res(%pc),%a0
    move.l  %a0,%d2
    moveq   #7,%d3
    jsr     LVO_Write(%a6)
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    moveq   #0,%d0
    rts

round:
    move.w  #0x4000,0x9A(%a4)
    moveq   #5,%d0
    move.l  %a2,%a1
    jsr     -168(%a6)               /* AddIntServer */
    bsr     look
    moveq   #5,%d0
    move.l  %a2,%a1
    jsr     -174(%a6)               /* RemIntServer */
    bsr     look
    moveq   #0,%d0                  /* the serial port's (TBE): nobody's here */
    sub.l   %a1,%a1
    jsr     -162(%a6)               /* SetIntVector */
look:
    move.w  0x1C(%a4),%d1           /* INTENAR */
    move.w  #0x4000,0x9A(%a4)
    btst    #14,%d1
    sne     %d1
    neg.b   %d1
    add.b   #'0',%d1
    move.b  %d1,(%a3)+
    rts
code:
    moveq   #0,%d0
    rts
    .balign 4
srv:    .long 0, 0
    .byte 2, 0
    .long 0, 0, 0
res:    .space 6
    .byte 10
dosn:   .asciz "dos.library"
