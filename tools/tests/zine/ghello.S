/* SPDX-License-Identifier: GPL-2.0-only */
/* ghello (DESIGN D57 12.8): guest mode's step 0. Prints "hello" with PutStr, then one line per check: VPrintf with
 * numbers and a string, a second process (CreateNewProc) that prints and signals the first (the task switch), a file
 * written and read back on T: (Seek past the end refused; Close leaves d1 0), PROGDIR: found, AvailMem, Delay, Supervisor() with movec VBR and RTE (K2). Ends 0. */
#include "gt.i"
    .text
start:
    lea     data(%pc),%a4
    move.l  4.w,%a6
    move.l  %a6,0(%a4)                  /* SysBase */
    lea     dosname(%pc),%a1
    moveq   #36,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,4(%a4)                  /* DOSBase */
    beq     fail
    move.l  %d0,%a6
    lea     t_hello(%pc),%a0
    move.l  %a0,%d1
    jsr     LVO_PutStr(%a6)
    /* VPrintf: a long, a word-sized %d needs an l in RawDoFmt's rules: %ld */
    lea     12(%a4),%a0
    move.l  #12345,(%a0)
    lea     t_str(%pc),%a1
    move.l  %a1,4(%a0)
    move.l  #0x12ABCDEF,8(%a0)
    move.l  %a0,%d2
    lea     t_fmt(%pc),%a0
    move.l  %a0,%d1
    jsr     LVO_VPrintf(%a6)
    /* the second process */
    move.l  0(%a4),%a6
    sub.l   %a1,%a1
    jsr     LVO_FindTask(%a6)
    move.l  %d0,8(%a4)                  /* this task */
    lea     mainsp(%pc),%a0
    move.l  %sp,(%a0)
    move.l  4(%a4),%a6
    lea     tags(%pc),%a0
    lea     child(%pc),%a1
    move.l  %a1,4(%a0)
    lea     t_cname(%pc),%a1
    move.l  %a1,12(%a0)
    lea     t_args(%pc),%a1
    move.l  %a1,20(%a0)
    move.l  %a0,%d1
    jsr     LVO_CreateNewProc(%a6)
    tst.l   %d0
    beq     fail
    move.l  0(%a4),%a6
    move.l  #0x8000,%d0                 /* SIGBREAKF_CTRL_F */
    jsr     LVO_Wait(%a6)
    move.l  4(%a4),%a6
    lea     t_sig(%pc),%a0
    move.l  %a0,%d1
    jsr     LVO_PutStr(%a6)
    /* a file on T: */
    lea     t_file(%pc),%a0
    move.l  %a0,%d1
    move.l  #MODE_NEWFILE,%d2
    jsr     LVO_Open(%a6)
    move.l  %d0,%d7
    beq     fail
    move.l  %d7,%d1
    lea     t_data(%pc),%a0
    move.l  %a0,%d2
    moveq   #8,%d3
    jsr     LVO_Write(%a6)
    move.l  %d7,%d1
    jsr     LVO_Close(%a6)
    lea     t_file(%pc),%a0
    move.l  %a0,%d1
    move.l  #MODE_OLDFILE,%d2
    jsr     LVO_Open(%a6)
    move.l  %d0,%d7
    beq     fail
    move.l  %d7,%d1
    lea     32(%a4),%a0
    move.l  %a0,%d2
    moveq   #8,%d3
    jsr     LVO_Read(%a6)
    move.l  %d0,%d6
    move.l  %d7,%d1                     /* past the end: -1, and the place stays (8, the end) */
    moveq   #9,%d2
    moveq   #-1,%d3
    jsr     LVO_Seek(%a6)
    addq.l  #1,%d0
    bne     fail
    move.l  %d7,%d1
    moveq   #1,%d2
    moveq   #0,%d3
    jsr     LVO_Seek(%a6)
    addq.l  #1,%d0
    bne     fail
    move.l  %d7,%d1
    moveq   #-3,%d2
    moveq   #1,%d3
    jsr     LVO_Seek(%a6)               /* 3 before the end: it was at 8 */
    subq.l  #8,%d0
    bne     fail
    move.l  %d7,%d1
    moveq   #0,%d2
    moveq   #0,%d3
    jsr     LVO_Seek(%a6)
    subq.l  #5,%d0
    bne     fail
    move.l  %d7,%d1
    jsr     LVO_Close(%a6)
    tst.l   %d1                         /* 0 left there, as on 3.1 (zcf.i CFZ) */
    bne     fail
    cmp.l   #8,%d6
    bne     fail
    move.l  32(%a4),%d0
    cmp.l   t_data(%pc),%d0
    bne     fail
    move.l  36(%a4),%d0
    cmp.l   t_data+4(%pc),%d0
    bne     fail
    lea     t_file(%pc),%a0
    move.l  %a0,%d1
    jsr     LVO_DeleteFile(%a6)
    lea     t_fileok(%pc),%a0
    move.l  %a0,%d1
    jsr     LVO_PutStr(%a6)
    /* PROGDIR: */
    lea     t_prog(%pc),%a0
    move.l  %a0,%d1
    moveq   #SHARED_LOCK,%d2
    jsr     LVO_Lock(%a6)
    tst.l   %d0
    beq     fail
    move.l  %d0,%d1
    jsr     LVO_UnLock(%a6)
    lea     t_progok(%pc),%a0
    move.l  %a0,%d1
    jsr     LVO_PutStr(%a6)
    /* AvailMem, Delay */
    move.l  0(%a4),%a6
    moveq   #0,%d1
    jsr     LVO_AvailMem(%a6)
    tst.l   %d0
    beq     fail
    move.l  4(%a4),%a6
    moveq   #5,%d1
    jsr     LVO_Delay(%a6)
    lea     t_memok(%pc),%a0
    move.l  %a0,%d1
    jsr     LVO_PutStr(%a6)
    /* Supervisor(): movec vbr,d0 and rte come back through K2 */
    move.l  0(%a4),%a6
    moveq   #-1,%d0
    lea     super(%pc),%a5
    jsr     LVO_Supervisor(%a6)
    tst.l   %d0
    bne     fail
    move.l  4(%a4),%a6
    lea     t_superok(%pc),%a0
    move.l  %a0,%d1
    jsr     LVO_PutStr(%a6)
    move.l  0(%a4),%a6
    move.l  4(%a4),%a1
    jsr     LVO_CloseLibrary(%a6)
    moveq   #0,%d0
    rts
fail:
    move.l  4(%a4),%d0
    beq.s   1f
    move.l  %d0,%a6
    lea     t_fail(%pc),%a0
    move.l  %a0,%d1
    jsr     LVO_PutStr(%a6)
1:  moveq   #20,%d0
    rts

super:
    .long   0x4E7A0801                  /* movec vbr,d0 */
    rte

child:                                  /* the second process: prints, signals the first, ends by returning */
    lea     data(%pc),%a4
    move.l  4(%a4),%a6
    lea     t_args(%pc),%a1             /* NP_Arguments: a copy in a0, its length in d0 */
    cmp.l   %a0,%a1
    beq     2f
    subq.l  #5,%d0
    bne     2f
    cmpm.l  (%a0)+,(%a1)+
    bne     2f
    cmpm.w  (%a0)+,(%a1)+
    bne     2f
    lea     t_argok(%pc),%a0
    move.l  %a0,%d1
    jsr     LVO_PutStr(%a6)
2:
    lea     t_child(%pc),%a0
    move.l  %a0,%d1
    jsr     LVO_PutStr(%a6)
    cmp.l   mainsp(%pc),%sp             /* its stack lies above the first's: SAS/C's stack check counts on it (25.4) */
    bls     1f
    lea     t_above(%pc),%a0
    move.l  %a0,%d1
    jsr     LVO_PutStr(%a6)
1:  move.l  0(%a4),%a6
    move.l  8(%a4),%a1
    move.l  #0x8000,%d0
    jsr     LVO_Signal(%a6)
    moveq   #0,%d0
    rts

    .even
mainsp: .long   0
tags:   .long   NP_Entry, 0, NP_Name, 0, 0x800003FD, 0, 0, 0     /* (NP_Arguments) */
dosname: .asciz "dos.library"
t_hello: .asciz "hello\n"
t_fmt:  .asciz "ghello: printf %ld %s %lx\n"
t_str:  .asciz "string"
t_cname: .asciz "gchild"
t_child: .asciz "ghello: child runs\n"
t_above: .asciz "ghello: child's stack above\n"
t_sig:  .asciz "ghello: signalled\n"
t_argok: .asciz "ghello: child's arguments\n"
    .even
t_args: .asciz "12 ab"
t_file: .asciz "T:ghello.txt"
t_prog: .asciz "PROGDIR:ghello"
t_fileok: .asciz "ghello: file ok\n"
t_progok: .asciz "ghello: progdir ok\n"
t_memok: .asciz "ghello: mem and delay ok\n"
t_superok: .asciz "ghello: supervisor ok\n"
t_fail: .asciz "ghello: FAILED\n"
    .even
t_data: .ascii  "ZENIXGST"
    .even
data:   .space  64
