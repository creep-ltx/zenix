/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's assembly (DESIGN D57, docs/d57-zine-guest.md 12.2-12.4): the library vectors' stubs (the
 * registers the autodocs name onto the C stack, zcf.i), the way into the program and out of it, the task switch (a
 * user-mode coroutine swap), a new task's first steps, the stop for a vector guest mode lacks, exec's Supervisor and
 * the entry the kernel sends Unix signals to (K2: a guest's privileged instruction as SIGILL, its vector in d1). */
#include "zcf.i"

    .text
/* void gx_swap(u32 *save, u32 sp): the running task's registers on its stack, its stack pointer into *save; the other
 * task's stack pointer loaded and its registers taken back: it returns from its own gx_swap (or into gx_task_entry) */
    .globl  gx_swap
gx_swap:
    move.l  4(%sp),%a0
    move.l  8(%sp),%d0
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  %sp,(%a0)
    move.l  %d0,%sp
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts

/* a new task's first return address (gx_task_new built its stack: 11 registers, this, then the task's pc and the
 * return address its pc returns to, finalpc): a6 ExecBase, the registers clear */
    .globl  gx_task_entry
gx_task_entry:
    move.l  (%sp)+,%a0
    move.l  4.w,%a6
    moveq   #0,%d0
    moveq   #0,%d1
    jmp     (%a0)

/* a task's or a process's end when its code returns (finalpc 0): RemTask(0) */
    .globl  gx_task_end
gx_task_end:
    move.l  %d0,-(%sp)
    jsr     gx_task_done            /* never returns */

/* u32 gx_run(pc, sp, args, arglen): the runtime's registers on its own stack, then the program on its stack (sp: the
 * stack size longword at 4(sp) as the CLI puts it), d0 the length of the arguments, a0 them, a6 ExecBase. Its rts, or
 * dos Exit (gx_exit), comes back here with the return code */
    .globl  gx_run, gx_exit
gx_run:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  %sp,gx_rootsp
    move.l  48(%sp),%a1             /* pc */
    move.l  52(%sp),%a2             /* sp */
    move.l  56(%sp),%a0             /* args */
    move.l  60(%sp),%d0             /* arglen */
    move.l  %a2,%sp
    pea     gx_ret
    move.l  4.w,%a6
    moveq   #0,%d1
    sub.l   %a5,%a5
    jmp     (%a1)
gx_ret:
    move.l  %d0,%d1
    bra.s   1f
gx_exit:
    move.l  4(%sp),%d1
1:  move.l  gx_rootsp,%sp
    move.l  %d1,%d0
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts

/* a vector guest mode lacks: "jsr gx_missing" in its slot, so the return address is the slot + 6 */
    .globl  gx_missing, gx_missing_slot
gx_missing:
    move.l  (%sp)+,%d0
    subq.l  #6,%d0
    move.l  %d0,-(%sp)
    jsr     gx_missing_c            /* never returns */
gx_missing_slot:
    jsr     gx_missing

/* Supervisor(userFunc a5) (exec -30): in a guest the function runs in user mode on a 68010-style frame (SR, PC, a
 * format word) as exec builds it; its privileged instructions and its RTE come to gx_signal through K2 */
    .globl  gs_Supervisor
gs_Supervisor:
    move.l  (%sp),%d0               /* the return address becomes the frame's PC */
    subq.l  #4,%sp
    move.l  %d0,2(%sp)
    move.w  #0x0020,6(%sp)          /* format 0, vector 8 (the privilege violation) */
    move.w  %ccr,(%sp)              /* the condition codes (move from SR is privileged in user mode) */
    jmp     (%a5)

/* Forbid, Permit, Disable, Enable: exec's nest counts (ExecBase's TDNestCnt 295, IDNestCnt 294); only the guest's own
 * tasks are held off. Permit and Enable going below 0 take a switch the runtime held (gx_held) */
    .globl  gs_Forbid, gs_Permit, gs_Disable, gs_Enable
gs_Forbid:
    move.l  4.w,%a0
    addq.b  #1,295(%a0)
    rts
gs_Disable:
    move.l  4.w,%a0
    addq.b  #1,294(%a0)
    rts
gs_Permit:
    move.l  4.w,%a0
    subq.b  #1,295(%a0)
    bra.s   1f
gs_Enable:
    move.l  4.w,%a0
    subq.b  #1,294(%a0)
1:  bge.s   2f
    tst.b   gx_held
    beq.s   2f
    movem.l %d0-%d1/%a0-%a1,-(%sp)
    jsr     gx_resched
    movem.l (%sp)+,%d0-%d1/%a0-%a1
2:  rts

/* RawDoFmt's PutChProc: called with d0 the character, a3 its data (zb_putch(proc, &a3, c)) */
    .globl  zb_putch
zb_putch:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  48(%sp),%a0
    move.l  52(%sp),%a1
    move.l  (%a1),%a3
    move.l  56(%sp),%d0
    move.l  %a1,-(%sp)
    jsr     (%a0)
    move.l  (%sp)+,%a1
    move.l  %a3,(%a1)
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts

/* the Unix signals' entry (D16): d0 the signal, d1 a guest fault's vector (K2), a0 the frame; gx_signal decides,
 * then SYS_sigreturn (86) takes the frame back */
    .globl  gx_sigentry
gx_sigentry:
    move.l  %a0,-(%sp)              /* kept for SYS_sigreturn */
    move.l  %a0,-(%sp)
    move.l  %d1,-(%sp)
    move.l  %d0,-(%sp)
    jsr     gx_signal
    lea     12(%sp),%sp
    move.l  (%sp)+,%d1
    moveq   #86,%d0
    trap    #0
1:  bra.s   1b

/* gx_jumptable(base, slots, lvo[], fn[], n): every slot "jsr gx_missing", then each of the n functions "jmp fn" */
    .globl  gx_jumptable
gx_jumptable:
    movem.l %d2/%a2-%a3,-(%sp)
    move.l  16(%sp),%a0
    move.l  20(%sp),%d0
    move.l  %a0,%a1
    bra.s   2f
1:  move.l  #gx_missing,-(%a1)
    move.w  #0x4EB9,-(%a1)
2:  dbra    %d0,1b
    move.l  24(%sp),%a2
    move.l  28(%sp),%a3
    move.l  32(%sp),%d0
    bra.s   4f
3:  moveq   #0,%d1
    move.w  (%a2)+,%d1
    move.l  %a0,%a1
    sub.l   %d1,%a1
    move.w  #0x4EF9,(%a1)+
    move.l  (%a3)+,(%a1)
4:  dbra    %d0,3b
    movem.l (%sp)+,%d2/%a2-%a3
    rts

/* CFD: a drawing call: as CF, after gx_drawn is set (the canvas changed: gintui.c shows it at the next wait) */
.macro CFD name, fn, n, r1=%d0, r2=%d0, r3=%d0, r4=%d0, r5=%d0
    CF  \name\()_c, \fn, \n, \r1, \r2, \r3, \r4, \r5
    .globl  \name
\name:
    st      gx_drawn
    bra.w   \name\()_c
.endm

/* ---- the stubs ---- */
    /* exec */
    CF  gs_Alert, c_Alert, 1, %d7
    CF  gs_SetSR, g_SetSR, 2, %d0, %d1
    CF  gs_Allocate, c_Allocate, 2, %a0, %d0
    CF  gs_Deallocate, c_Deallocate, 3, %a0, %a1, %d0
    CF  gs_AllocMem, zx_AllocMem, 2, %d0, %d1
    CF  gs_FreeMem, zx_FreeMem, 2, %a1, %d0
    CF  gs_AvailMem, g_AvailMem, 1, %d1
    CF  gs_Insert, c_Insert, 3, %a0, %a1, %a2
    CF  gs_AddHead, c_AddHead, 2, %a0, %a1
    CF  gs_AddTail, c_AddTail, 2, %a0, %a1
    CF  gs_Remove, c_Remove, 1, %a1
    CF  gs_RemHead, c_RemHead, 1, %a0
    CF  gs_RemTail, c_RemTail, 1, %a0
    CF  gs_Enqueue, c_Enqueue, 2, %a0, %a1
    CF  gs_FindName, c_FindName, 2, %a0, %a1
    CF  gs_AddTask, g_AddTask, 3, %a1, %a2, %a3
    CF  gs_RemTask, g_RemTask, 1, %a1
    CF  gs_FindTask, c_FindTask, 1, %a1
    CF  gs_SetTaskPri, g_SetTaskPri, 2, %a1, %d0
    CF  gs_SetSignal, c_SetSignal, 2, %d0, %d1
    CF  gs_Wait, c_Wait, 1, %d0
    CF  gs_Signal, c_Signal, 2, %a1, %d0
    CF  gs_AllocSignal, c_AllocSignal, 1, %d0
    CF  gs_FreeSignal, c_FreeSignal, 1, %d0
    CF  gs_AddPort, g_AddPort, 1, %a1
    CF  gs_RemPort, g_RemPort, 1, %a1
    CF  gs_PutMsg, c_PutMsg, 2, %a0, %a1
    CF  gs_GetMsg, c_GetMsg, 1, %a0
    CF  gs_ReplyMsg, c_ReplyMsg, 1, %a1
    CF  gs_WaitPort, c_WaitPort, 1, %a0
    CF  gs_FindPort, g_FindPort, 1, %a1
    CF  gs_OldOpenLibrary, g_OldOpenLibrary, 1, %a1
    CF  gs_CloseLibrary, g_CloseLibrary, 1, %a1
    CF  gs_OpenLibrary, g_OpenLibrary, 2, %a1, %d0
    CF  gs_RawDoFmt, c_RawDoFmt, 4, %a0, %a1, %a2, %a3
    CF  gs_TypeOfMem, c_TypeOfMem, 1, %a1
    CF  gs_InitSemaphore, g_InitSemaphore, 1, %a0
    CF  gs_ObtainSemaphore, g_ObtainSemaphore, 1, %a0
    CF  gs_ReleaseSemaphore, g_ReleaseSemaphore, 1, %a0
    CF  gs_AttemptSemaphore, g_AttemptSemaphore, 1, %a0
    CF  gs_CopyMem, c_CopyMem, 3, %a0, %a1, %d0
    CF  gs_CacheClearU, g_CacheClearU, 0
    CF  gs_CacheClearE, g_CacheClearU, 0
    CF  gs_CacheControl, g_CacheControl, 2, %d0, %d1
    CF  gs_CreateMsgPort, c_CreateMsgPort, 0
    CF  gs_DeleteMsgPort, c_DeleteMsgPort, 1, %a0
    CF  gs_AllocVec, c_AllocVec, 2, %d0, %d1
    CF  gs_FreeVec, c_FreeVec, 1, %a1
    CF  gs_CreatePool, c_CreatePool, 3, %d0, %d1, %d2
    CF  gs_DeletePool, c_DeletePool, 1, %a0
    CF  gs_AllocPooled, c_AllocPooled, 2, %a0, %d0
    CF  gs_FreePooled, c_FreePooled, 3, %a0, %a1, %d0
    /* dos */
    CF  gs_Open, g_Open, 2, %d1, %d2
    CF  gs_Close, g_Close, 1, %d1
    CF  gs_Read, g_Read, 3, %d1, %d2, %d3
    CF  gs_Write, c_Write, 3, %d1, %d2, %d3
    CF  gs_Input, g_Input, 0
    CF  gs_Output, c_Output, 0
    CF  gs_Seek, g_Seek, 3, %d1, %d2, %d3
    CF  gs_DeleteFile, g_DeleteFile, 1, %d1
    CF  gs_Lock, g_Lock, 2, %d1, %d2
    CF  gs_UnLock, g_UnLock, 1, %d1
    CF  gs_DupLock, g_DupLock, 1, %d1
    CF  gs_Examine, g_Examine, 2, %d1, %d2
    CF  gs_CurrentDir, g_CurrentDir, 1, %d1
    CF  gs_IoErr, g_IoErr, 0
    CF  gs_SetIoErr, g_SetIoErr, 1, %d1
    CF  gs_Delay, c_Delay, 1, %d1
    CF  gs_DateStamp, g_DateStamp, 1, %d1
    CF  gs_IsInteractive, g_IsInteractive, 1, %d1
    CF  gs_CreateNewProc, g_CreateNewProc, 1, %d1
    CF  gs_Cli, g_Cli, 0
    CF  gs_GetArgStr, g_GetArgStr, 0
    CF  gs_PutStr, g_PutStr, 1, %d1
    CF  gs_VPrintf, g_VPrintf, 2, %d1, %d2
    CF  gs_VFPrintf, g_VFPrintf, 3, %d1, %d2, %d3
    CF  gs_FPuts, g_FPuts, 2, %d1, %d2
    CF  gs_FPutC, g_FPutC, 2, %d1, %d2
    CF  gs_FGetC, g_FGetC, 1, %d1
    CF  gs_Flush, g_Flush, 1, %d1
    CF  gs_FilePart, g_FilePart, 1, %d1
    CF  gs_PathPart, g_PathPart, 1, %d1
    CF  gs_AddPart, g_AddPart, 3, %d1, %d2, %d3
    CF  gs_Exit, gx_exit, 1, %d1
    /* graphics */
    CF  gs_TextLength, c_TextLength, 3, %a1, %a0, %d0
    CFD gs_Text, c_Text, 3, %a1, %a0, %d0
    CF  gs_SetFont, c_SetFont, 2, %a1, %a0
    CF  gs_OpenFont, g_OpenFont, 1, %a0
    CF  gs_CloseFont, c_CloseFont, 1, %a1
    CF  gs_AskFont, c_AskFont, 2, %a1, %a0
    CF  gs_InitRastPort, g_InitRastPort, 1, %a1
    CF  gs_InitBitMap, g_InitBitMap, 4, %a0, %d0, %d1, %d2
    CFD gs_SetRast, c_SetRast, 2, %a1, %d0
    CF  gs_Move, c_Move, 3, %a1, %d0, %d1
    CFD gs_Draw, c_Draw, 3, %a1, %d0, %d1
    CFD gs_PolyDraw, c_PolyDraw, 3, %a1, %d0, %a0
    CFD gs_RectFill, c_RectFill, 5, %a1, %d0, %d1, %d2, %d3
    CF  gs_ReadPixel, c_ReadPixel, 3, %a1, %d0, %d1
    CFD gs_WritePixel, c_WritePixel, 3, %a1, %d0, %d1
    CF  gs_SetAPen, c_SetAPen, 2, %a1, %d0
    CF  gs_SetBPen, c_SetBPen, 2, %a1, %d0
    CF  gs_SetDrMd, c_SetDrMd, 2, %a1, %d0
    CF  gs_WaitTOF, g_WaitTOF, 0
    CF  gs_SetABPenDrMd, g_SetABPenDrMd, 4, %a1, %d0, %d1, %d2
    /* intuition */
    CF  gs_CloseWindow, g_CloseWindow, 1, %a0
    CF  gs_CurrentTime, g_CurrentTime, 2, %a0, %a1
    CF  gs_DisplayBeep, g_DisplayBeep, 1, %a0
    CF  gs_ModifyIDCMP, g_ModifyIDCMP, 2, %a0, %d0
    CF  gs_OpenWindow, g_OpenWindow, 1, %a0
    CF  gs_SetWindowTitles, g_SetWindowTitles, 3, %a0, %a1, %a2
    CF  gs_SizeWindow, g_SizeWindow, 3, %a0, %d0, %d1
    CF  gs_WindowLimits, g_WindowLimits, 5, %a0, %d0, %d1, %d2, %d3
    CF  gs_BeginRefresh, g_BeginRefresh, 1, %a0
    CF  gs_EndRefresh, g_EndRefresh, 2, %a0, %d0
    CF  gs_ActivateWindow, g_ActivateWindow, 1, %a0
    CF  gs_RefreshWindowFrame, g_RefreshWindowFrame, 1, %a0
    CF  gs_ChangeWindowBox, g_ChangeWindowBox, 5, %a0, %d0, %d1, %d2, %d3
    CF  gs_LockPubScreen, g_LockPubScreen, 1, %a0
    CF  gs_UnlockPubScreen, g_UnlockPubScreen, 2, %a0, %a1
    CF  gs_OpenWindowTagList, g_OpenWindowTagList, 2, %a0, %a1
    CF  gs_GetScreenDrawInfo, g_GetScreenDrawInfo, 1, %a0
    CF  gs_FreeScreenDrawInfo, g_FreeScreenDrawInfo, 2, %a0, %a1

    .bss
gx_rootsp: .long 0
