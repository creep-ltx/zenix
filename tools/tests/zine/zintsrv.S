/* SPDX-License-Identifier: GPL-2.0-only */
/* zintsrv: the interrupts' master switch over exec's and dos' calls (docs/d29-zine.md 16.64, 16.65). Each is called with the
 * master switched off in INTENA (the program's own write, no Disable); the answers, 0 or 1, are the switch after: AddIntServer,
 * RemIntServer, SetIntVector; the same three inside Disable/Enable; FindTask, AllocSignal, SetSignal, Signal, CreateMsgPort,
 * GetMsg (empty), PutMsg, GetMsg, DeleteMsgPort, AllocMem, FreeMem, FreeSignal; dos' Output, IoErr, Lock, UnLock, Open, Write,
 * Seek, Read, Close, Delay; exec's Wait and ReplyMsg. The last digit: 1 when Supervisor's function
 * finds the call's return address still on the user stack (Floppy's demos go on in user mode from there). RAMSES' Jesus switches everything off, adds its server and waits for it;
 * BackInTown clears the switch and goes on loading its next part. Exit 0. PC-relative code. */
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
    move.w  #0x4000,0x9A(%a4)       /* exec: FindTask, AllocSignal, SetSignal, Signal, GetMsg, PutMsg, GetMsg, AllocMem */
    sub.l   %a1,%a1
    jsr     -294(%a6)
    move.l  %d0,%d7                 /* this process */
    bsr     look
    moveq   #-1,%d0
    jsr     -330(%a6)
    move.l  %d0,%d6
    bsr     look
    moveq   #0,%d0
    moveq   #0,%d1
    jsr     -306(%a6)
    bsr     look
    move.l  %d7,%a1
    moveq   #0,%d0
    jsr     -324(%a6)
    bsr     look
    jsr     -666(%a6)               /* CreateMsgPort */
    move.l  %d0,%d4
    bsr     look
    move.l  %d4,%a0
    jsr     -372(%a6)
    bsr     look
    move.l  %d4,%a0
    lea     msg(%pc),%a1
    jsr     -366(%a6)
    bsr     look
    move.l  %d4,%a0
    jsr     -372(%a6)
    bsr     look
    move.l  %d4,%a0
    jsr     -672(%a6)               /* DeleteMsgPort */
    bsr     look
    moveq   #64,%d0
    moveq   #1,%d1
    jsr     LVO_AllocMem(%a6)
    move.l  %d0,%d4
    bsr     look
    move.l  %d4,%a1
    moveq   #64,%d0
    jsr     LVO_FreeMem(%a6)
    bsr     look
    move.l  %d6,%d0
    jsr     -336(%a6)
    bsr     look
    move.l  %d5,%a6                 /* dos: Output, IoErr, Lock, UnLock, Open, Read, Seek, Close */
    jsr     LVO_Output(%a6)
    bsr     look
    jsr     -132(%a6)
    bsr     look
    lea     sysn(%pc),%a0
    move.l  %a0,%d1
    moveq   #-2,%d2
    jsr     -84(%a6)
    move.l  %d0,%d4
    bsr     look
    move.l  %d4,%d1
    jsr     -90(%a6)
    bsr     look
    lea     filn(%pc),%a0
    move.l  %a0,%d1
    move.l  #1006,%d2
    jsr     -30(%a6)
    move.l  %d0,%d4
    bsr     look
    move.l  %d4,%d1
    lea     res(%pc),%a0
    move.l  %a0,%d2
    moveq   #8,%d3
    jsr     -48(%a6)
    bsr     look
    move.l  %d4,%d1
    moveq   #0,%d2
    moveq   #-1,%d3
    jsr     -66(%a6)
    bsr     look
    move.l  %d4,%d1
    lea     msg(%pc),%a0
    move.l  %a0,%d2
    moveq   #8,%d3
    jsr     -42(%a6)
    bsr     look
    move.l  %d4,%d1
    jsr     -36(%a6)
    bsr     look
    moveq   #1,%d1
    jsr     -198(%a6)               /* Delay */
    bsr     look
    move.l  4.w,%a6                 /* exec: Wait with the signal there, ReplyMsg */
    move.l  #0x1000,%d0
    move.l  %d0,%d1
    jsr     -306(%a6)
    move.w  #0x4000,0x9A(%a4)
    move.l  #0x1000,%d0
    jsr     -318(%a6)
    bsr     look
    lea     port+20(%pc),%a0        /* an empty list, its port the message's reply port */
    lea     4(%a0),%a1
    move.l  %a1,(%a0)
    move.l  %a0,8(%a0)
    lea     -20(%a0),%a0
    lea     msg(%pc),%a1
    move.l  %a0,14(%a1)
    jsr     -378(%a6)
    bsr     look
    move.l  %sp,%d6                 /* Supervisor: its function sees the user stack as the call left it */
    lea     sfun(%pc),%a5
    jsr     -30(%a6)
    subq.l  #4,%d6
    cmp.l   %d6,%d4
    seq     %d1
    neg.b   %d1
    add.b   #'0',%d1
    move.b  %d1,(%a3)+
    move.w  #0xC000,0x9A(%a4)
    move.l  %d5,%a6
    jsr     LVO_Output(%a6)
    move.l  %d0,%d1
    lea     res(%pc),%a0
    move.l  %a0,%d2
    moveq   #32,%d3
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
sfun:
    move.l  %usp,%a0
    move.l  %a0,%d4
    rte
code:
    moveq   #0,%d0
    rts
    .balign 4
srv:    .long 0, 0
    .byte 2, 0
    .long 0, 0, 0
res:    .space 31
    .byte 10
    .even
msg:    .space 20
port:   .space 14
    .byte 2, 0                      /* PA_IGNORE */
    .space 18
sysn:   .asciz "SYS:"
filn:   .asciz "RAM:zintsrv"
dosn:   .asciz "dos.library"
