/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's assembly (DESIGN D57, docs/d57-zine-guest.md 12.2-12.4): the library vectors' stubs (the
 * registers the autodocs name onto the C stack, zcf.i), the way into the program and out of it, the task switch (a
 * user-mode coroutine swap), a new task's first steps, the stop for a vector guest mode lacks, exec's Supervisor and
 * the entry the kernel sends Unix signals to (K2: a guest's privileged instruction as SIGILL, its vector in d1). */
#include "zcf.i"

    .text
    .globl  gx_stub0, gx_stub1      /* (gx_caller: the code that calls the program by address) */
gx_stub0:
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
    move.l  4.w,%a6
    move.l  %d2,%d0                     /* a process's arguments (gx_task_args), else 0 */
    move.l  %a2,%a0
    moveq   #0,%d1
    moveq   #0,%d2
    sub.l   %a2,%a2
    rts                                 /* to pc, finalpc under it */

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
gx_ret:                             /* the main task's code returned: the guest ends, or lives on with its other
                                     * tasks (14.5) */
    move.l  %d0,-(%sp)
    jsr     gx_task_done            /* returns only through gx_exit */
gx_exit:
    move.l  4(%sp),%d1
    move.l  gx_rootsp,%sp
    move.l  %d1,%d0
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts

/* a vector guest mode lacks: "jsr gx_missing" in its slot, so the return address is the slot + 6 */
    .globl  gx_missing, gx_missing_slot
gx_missing:
    move.l  (%sp)+,%d0
    subq.l  #6,%d0
    move.l  %d0,-(%sp)
    jsr     gx_missing_c            /* returns for a reserved vector, and with $ZINE_GPROBE: 0 */
    addq.l  #4,%sp
    moveq   #0,%d0
    rts
gx_missing_slot:
    jsr     gx_missing
/* the old function SetFunction gives for such a slot: "jsr gx_missing_old", then the slot (guest.c g_SetFunction) */
    .globl  gx_missing_old
gx_missing_old:
    move.l  (%sp)+,%a0
    move.l  (%a0),-(%sp)
    jsr     gx_missing_c
    addq.l  #4,%sp
    moveq   #0,%d0
    rts

/* $ZINE_GTRACE (18): "jsr gx_trace" in a traced slot: the call said (gx_trace_c, which answers the slot's real
 * target), then on to that target with every register, the condition codes and the caller's return address as they were */
    .globl  gx_trace
gx_trace:
    movem.l %d0-%d7/%a0-%a6,-(%sp)
    move.w  %ccr,-(%sp)
    subq.l  #2,%sp
    pea     4(%sp)                  /* the registers */
    move.l  68(%sp),-(%sp)          /* the slot + 6 */
    jsr     gx_trace_c
    addq.l  #8,%sp
    move.l  %d0,64(%sp)             /* the target in the return address's place */
    addq.l  #2,%sp
    move.w  (%sp)+,%ccr
    movem.l (%sp)+,%d0-%d7/%a0-%a6
    rts

/* BOOPSI's intuition slots before boopsi.library is loaded (16.4): "jsr gx_boopsi"; the library loaded and its vectors
 * copied into intuition's table by gx_boopsi_load, then on into the slot, now a jmp to the library, with every register
 * as the program left it */
    .globl  gx_boopsi
gx_boopsi:
    movem.l %d0-%d7/%a0-%a6,-(%sp)
    move.l  60(%sp),-(%sp)          /* the slot + 6 */
    jsr     gx_boopsi_load          /* returns only when the library is in place (else the guest stops) */
    addq.l  #4,%sp
    movem.l (%sp)+,%d0-%d7/%a0-%a6
    subq.l  #6,(%sp)                /* back to the slot */
    rts

/* the Workbench's datatypes.library before its descriptors are read (23.2): as gx_boopsi */
    .globl  gx_dtslot
gx_dtslot:
    movem.l %d0-%d7/%a0-%a6,-(%sp)
    jsr     gx_dtlist
    movem.l (%sp)+,%d0-%d7/%a0-%a6
    subq.l  #6,(%sp)
    rts

/* the custom screens' slots before zscreen.library is loaded (20.4): as gx_boopsi */
    .globl  gx_zscreen
gx_zscreen:
    movem.l %d0-%d7/%a0-%a6,-(%sp)
    move.l  60(%sp),-(%sp)          /* the slot + 6 */
    jsr     gx_zscreen_load         /* returns only when the library is in place (else the guest stops) */
    addq.l  #4,%sp
    movem.l (%sp)+,%d0-%d7/%a0-%a6
    subq.l  #6,(%sp)                /* back to the slot */
    rts

/* u32 gx_dometh(object, message): the object's class's hook (its h_Entry, offset 8) with a0 the class, a2 the object,
 * a1 the message, as amiga.lib's DoMethod; 0 for no object or no dispatcher */
    .globl  gx_dometh
gx_dometh:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  48(%sp),%a2
    move.l  52(%sp),%a1
    moveq   #0,%d0
    move.l  %a2,%d1
    beq.s   1f
    move.l  -4(%a2),%a0
    move.l  %a0,%d1
    beq.s   1f
    move.l  8(%a0),%d1
    beq.s   1f
    move.l  %d1,%a3
    jsr     (%a3)
1:  movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts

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
gs_Forbid:                          /* (the autodocs: these four keep every register) */
    move.l  %a0,-(%sp)
    move.l  4.w,%a0
    addq.b  #1,295(%a0)
    move.l  (%sp)+,%a0
    rts
gs_Disable:
    move.l  %a0,-(%sp)
    move.l  4.w,%a0
    addq.b  #1,294(%a0)
    move.l  (%sp)+,%a0
    tst.b   gx_watching             /* (23.19: does it take the machine over? gx_alarm looks) */
    bne.s   1f
    movem.l %d0-%d1/%a0-%a1,-(%sp)
    jsr     gx_watch
    movem.l (%sp)+,%d0-%d1/%a0-%a1
1:  rts
gs_Permit:
    movem.l %d0-%d1/%a0-%a1,-(%sp)
    move.l  4.w,%a0
    subq.b  #1,295(%a0)
    bra.s   1f
gs_Enable:
    movem.l %d0-%d1/%a0-%a1,-(%sp)
    move.l  4.w,%a0
    subq.b  #1,294(%a0)
    bge.s   2f
    tst.b   gx_tblate               /* (22: a timer interrupt held off meanwhile: now) */
    beq.s   3f
    jsr     gx_late
3:  moveq   #-1,%d0
1:  bge.s   2f
    tst.b   gx_held
    beq.s   2f
    jsr     gx_resched
2:  movem.l (%sp)+,%d0-%d1/%a0-%a1
    rts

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

/* (23.46) a task cut in its own code makes way: its condition codes and pc are in gx_cut (guest.c gx_signal), every register is
 * kept, the FPU's too */
    .globl  gx_preempt
gx_preempt:
    move.l  gx_cut+2,-(%sp)
    move.w  gx_cut,-(%sp)
    movem.l %d0-%d7/%a0-%a6,-(%sp)
    tst.b   zm_fpu
    beq.s   1f
    fmovem.x %fp0-%fp7,-(%sp)
    fmovem.l %fpcr/%fpsr/%fpiar,-(%sp)
    jsr     gx_yield
    fmovem.l (%sp)+,%fpcr/%fpsr/%fpiar
    fmovem.x (%sp)+,%fp0-%fp7
    bra.s   2f
1:  jsr     gx_yield
2:  movem.l (%sp)+,%d0-%d7/%a0-%a6
    rtr
    .globl  gx_fpsave, gx_fprest
gx_fpsave:
    move.l  4(%sp),%a0
    fmove.l %fpcr,(%a0)+
    fmovem.x %fp2-%fp7,(%a0)
    rts
gx_fprest:
    move.l  4(%sp),%a0
    fmove.l (%a0)+,%fpcr
    fmovem.x (%a0),%fp2-%fp7
    rts

/* gx_onstack(fn, top): fn() on a stack of its own */
    .globl  gx_onstack
gx_onstack:
    move.l  4(%sp),%a0
    move.l  8(%sp),%a1
    move.l  %a2,-(%sp)
    move.l  %sp,%a2
    move.l  %a1,%sp
    jsr     (%a0)
    move.l  %a2,%sp
    move.l  (%sp)+,%a2
    rts

/* gx_libcall(fn, a6, d0, a0, d1, a1): a library's vector or init code called as exec calls it (14.4); d2-d7/a2-a6
 * kept */
/* gx_stkcall(fn, a, b): a function of the program's that takes its arguments on the stack */
    .globl  gx_stkcall
gx_stkcall:
    move.l  4(%sp),%a0
    move.l  12(%sp),-(%sp)
    move.l  12(%sp),-(%sp)
    jsr     (%a0)
    addq.l  #8,%sp
    rts
    .globl  gx_libcall
gx_libcall:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  48(%sp),%a5
    move.l  52(%sp),%a6
    move.l  56(%sp),%d0
    move.l  60(%sp),%a0
    move.l  64(%sp),%d1
    move.l  68(%sp),%a1
    jsr     (%a5)
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts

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

/* CFD: a drawing call without a wrapper of its own: as CF, after gx_drawn is set (every window counts as changed at
 * the next show; the drawing calls with wrappers add their own rectangles, 13.4) */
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
/* SetSR(newSR d0, mask d1) -> the old SR: a user program's condition codes are all it can change, and they are what it
 * finds set when the call returns (CanDo's interpreter keeps its flags this way, 23.50) */
    .globl  gs_SetSR
gs_SetSR:
    move.w  %ccr,-(%sp)
    and.w   %d1,%d0
    not.w   %d1
    and.w   (%sp),%d1
    or.w    %d0,%d1
    moveq   #0,%d0
    move.w  (%sp),%d0
    move.w  %d1,(%sp)
    move.w  (%sp)+,%ccr
    rts
    CF  gs_Allocate, c_Allocate, 2, %a0, %d0
    CF  gs_Deallocate, c_Deallocate, 3, %a0, %a1, %d0
/* the block in a1 too, as the ROM's (blobs.S zs_AllocMem) */
    CF  gs_AllocMem_c, zx_AllocMem, 2, %d0, %d1
    .globl  gs_AllocMem
gs_AllocMem:
    bsr.s   gs_AllocMem_c
    move.l  %d0,%a1
    rts
    CFK gs_FreeMem, %d0/%a1, zx_FreeMem, 2, %a1, %d0
    CFK gs_AvailMem, %d1/%a0, g_AvailMem, 1, %d1
    CFK gs_Insert, %a0, c_Insert, 3, %a0, %a1, %a2
    CFK gs_AddHead, %a0, c_AddHead, 2, %a0, %a1
    CF  gs_AddTail, c_AddTail, 2, %a0, %a1
    CF  gs_Remove, c_Remove, 1, %a1
    CFK gs_RemHead, %a0, c_RemHead, 1, %a0
    CFK gs_RemTail, %a0, c_RemTail, 1, %a0
    CFK gs_Enqueue, %a0-%a1, c_Enqueue, 2, %a0, %a1
    CFK gs_FindName, %a1, c_FindName, 2, %a0, %a1
    CF  gs_AddTask, g_AddTask, 3, %a1, %a2, %a3
    CF  gs_RemTask, g_RemTask, 1, %a1
    CFK gs_FindTask, %a0, c_FindTask, 1, %a1
    CFK gs_SetTaskPri, %a0-%a1, g_SetTaskPri, 2, %a1, %d0
    CFK gs_SetSignal, %d1, c_SetSignal, 2, %d0, %d1
    CF  gs_SetExcept, c_SetExcept, 2, %d0, %d1
    CFK gs_Wait, %d1/%a0, c_Wait, 1, %d0
    CFK gs_Signal, %a1, c_Signal, 2, %a1, %d0
    CFK gs_AllocSignal, %a0, c_AllocSignal, 1, %d0
    CFK gs_FreeSignal, %d0/%a0, c_FreeSignal, 1, %d0
    CF  gs_AddPort, g_AddPort, 1, %a1
    CF  gs_RemPort, g_RemPort, 1, %a1
    CF  gs_PutMsg, c_PutMsg, 2, %a0, %a1
    CFK gs_GetMsg, %d1/%a1, c_GetMsg, 1, %a0
    CF  gs_ReplyMsg, c_ReplyMsg, 1, %a1
    .globl  gs_WaitPort            /* a0 and d1 kept, the message in a1 too: "WaitPort, GetMsg" with a0 set once is common (d57 29.5) */
gs_WaitPort:
    movem.l %d1/%a0,-(%sp)
    CFB     gs_WaitPort_k, c_WaitPort, 1, %a0
    move.l  %d0,%a1
    movem.l (%sp)+,%d1/%a0
    rts
    CF  gs_FindPort, g_FindPort, 1, %a1
    CFK gs_OldOpenLibrary, %a1, g_OldOpenLibrary, 1, %a1
    CF  gs_CloseLibrary, g_CloseLibrary, 1, %a1
    CFK gs_OpenLibrary, %a1, g_OpenLibrary, 2, %a1, %d0
    CF  gs_RawDoFmt, c_RawDoFmt, 4, %a0, %a1, %a2, %a3
    CFK gs_TypeOfMem, %d1/%a1, c_TypeOfMem, 1, %a1
    CF  gs_InitSemaphore, g_InitSemaphore, 1, %a0
/* ObtainSemaphore (and its shared form), ReleaseSemaphore: every register as it was (exec's autodocs promise it, and
 * HippoPlayer keeps a list's index in d0 across them, 22) */
    .globl  gs_ObtainSemaphore, gs_ReleaseSemaphore
gs_ObtainSemaphore:
    movem.l %d0-%d1/%a0-%a1,-(%sp)
    move.l  %a0,-(%sp)
    jsr     g_ObtainSemaphore
    bra.s   1f
gs_ReleaseSemaphore:
    movem.l %d0-%d1/%a0-%a1,-(%sp)
    move.l  %a0,-(%sp)
    jsr     g_ReleaseSemaphore
1:  addq.l  #4,%sp
    movem.l (%sp)+,%d0-%d1/%a0-%a1
    rts
    CF  gs_AttemptSemaphore, g_AttemptSemaphore, 1, %a0
    CF  gs_CopyMem, g_CopyMem, 3, %a0, %a1, %d0
    CFK gs_CacheClearU, %a1, g_CacheClearU, 0
    CFK gs_CacheClearE, %a1, g_CacheClearU, 0
    CFK gs_CacheControl, %a0, g_CacheControl, 2, %d0, %d1
    CF  gs_CreateMsgPort, c_CreateMsgPort, 0
    CF  gs_DeleteMsgPort, c_DeleteMsgPort, 1, %a0
/* the block in a0, 4 bytes before it in a1, as the ROM leaves them (zalloc step 23) */
    CF  gs_AllocVec_c, c_AllocVec, 2, %d0, %d1
    .globl  gs_AllocVec
gs_AllocVec:
    bsr.s   gs_AllocVec_c
    move.l  %d0,%a0
    move.l  %d0,%a1
    subq.l  #4,%a1
    rts
    CF  gs_FreeVec, c_FreeVec, 1, %a1
    CF  gs_CreatePool, c_CreatePool, 3, %d0, %d1, %d2
    CF  gs_DeletePool, c_DeletePool, 1, %a0
    CF  gs_AllocPooled, c_AllocPooled, 2, %a0, %d0
    CF  gs_FreePooled, c_FreePooled, 3, %a0, %a1, %d0
    /* dos */
    CFDD gs_Open, g_Open, 2, %d1, %d2
    CFZ gs_Close, g_Close, 1, %d1
    CFDD gs_Read, g_Read, 3, %d1, %d2, %d3
    CFDD gs_Write, c_Write, 3, %d1, %d2, %d3
    CFDD gs_Input, g_Input, 0
    CFDDK gs_Output, c_Output, 0
    CFDD gs_Seek, g_Seek, 3, %d1, %d2, %d3
    CFDD gs_DeleteFile, g_DeleteFile, 1, %d1
    CFDD gs_Lock, g_Lock, 2, %d1, %d2
    CFZ gs_UnLock, g_UnLock, 1, %d1
    CF  gs_DupLock, g_DupLock, 1, %d1
    CF  gs_Examine, g_Examine, 2, %d1, %d2
    CFDD gs_CurrentDir, g_CurrentDir, 1, %d1
    CFDDK gs_IoErr, g_IoErr, 0
    CFDD gs_SetIoErr, g_SetIoErr, 1, %d1
    CF  gs_Delay, c_Delay, 1, %d1
    CFDD gs_DateStamp, g_DateStamp, 1, %d1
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
    CFK gs_TextLength, %a0, c_TextLength, 3, %a1, %a0, %d0
    CF  gs_Text, g_Text, 3, %a1, %a0, %d0
    CFK gs_SetFont, %a0, c_SetFont, 2, %a1, %a0
    CF  gs_OpenFont, g_OpenFont, 1, %a0
    CF  gs_AddFont, g_AddFont, 1, %a1
    CF  gs_RemFont, g_RemFont, 1, %a1
    CFK gs_CloseFont, %d0-%d1/%a0-%a1, c_CloseFont, 1, %a1
    CF  gs_AskFont, c_AskFont, 2, %a1, %a0
    CF  gs_InitRastPort, g_InitRastPort, 1, %a1
    CFK gs_InitBitMap, %d0/%a0-%a1, g_InitBitMap, 4, %a0, %d0, %d1, %d2
    CFK gs_SetRast, %d0/%a0, g_SetRast, 2, %a1, %d0
    CFK gs_Move, %a0, c_Move, 3, %a1, %d0, %d1
    CFK gs_Draw, %a1, g_Draw, 3, %a1, %d0, %d1
    CFK gs_PolyDraw, %a1, g_PolyDraw, 3, %a1, %d0, %a0
    CFK gs_RectFill, %a1, g_RectFill, 5, %a1, %d0, %d1, %d2, %d3
    CF  gs_ReadPixel, c_ReadPixel, 3, %a1, %d0, %d1
    CFK gs_WritePixel, %a1, g_WritePixel, 3, %a1, %d0, %d1
    CF  gs_SetAPen, c_SetAPen, 2, %a1, %d0
    CF  gs_SetBPen, c_SetBPen, 2, %a1, %d0
    CF  gs_SetDrMd, c_SetDrMd, 2, %a1, %d0
    CF  gs_WaitTOF, g_WaitTOF, 0
    CFK gs_SetABPenDrMd, %a1, g_SetABPenDrMd, 4, %a1, %d0, %d1, %d2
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

    /* step (c) (14.3, 14.5): areas, ellipses, blits, regions, layers, GetScreenData */
    CF  gs_InitArea, g_InitArea, 3, %a0, %a1, %d0
    CF  gs_AreaMove, g_AreaMove, 3, %a1, %d0, %d1
    CF  gs_AreaDraw, g_AreaDraw, 3, %a1, %d0, %d1
    CF  gs_AreaEnd, g_AreaEnd, 1, %a1
    CF  gs_AreaEllipse, g_AreaEllipse, 5, %a1, %d0, %d1, %d2, %d3
    CF  gs_DrawEllipse, g_DrawEllipse, 5, %a1, %d0, %d1, %d2, %d3
    CF  gs_InitTmpRas, g_InitTmpRas, 3, %a0, %a1, %d0
    CFK gs_AllocRaster_c, %d1, g_AllocRaster, 2, %d0, %d1
    .globl  gs_AllocRaster
gs_AllocRaster:                         /* (the block in a1, as AllocMem) */
    bsr.s   gs_AllocRaster_c
    move.l  %d0,%a1
    rts
    CFK gs_FreeRaster, %d0, g_FreeRaster, 3, %a0, %d0, %d1
    CF  gs_SetOutlinePen, g_SetOutlinePen, 2, %a0, %d0
    CF  gs_GetOutlinePen, g_GetOutlinePen, 1, %a0
    CFK gs_BltClear, %d1/%a1, g_BltClear, 3, %a1, %d0, %d1
    CF  gs_BltBitMap, g_BltBitMap, 11, %a0, %d0, %d1, %a1, %d2, %d3, %d4, %d5, %d6, %d7, %a2
    CF  gs_BltBitMapRastPort, g_BltBitMapRastPort, 9, %a0, %d0, %d1, %a1, %d2, %d3, %d4, %d5, %d6
    CF  gs_ClipBlit, g_ClipBlit, 9, %a0, %d0, %d1, %a1, %d2, %d3, %d4, %d5, %d6
    CF  gs_BltTemplate, g_BltTemplate, 8, %a0, %d0, %d1, %a1, %d2, %d3, %d4, %d5
    CF  gs_ScrollRaster, g_ScrollRaster, 7, %a1, %d0, %d1, %d2, %d3, %d4, %d5
    CF  gs_NewRegion, g_NewRegion, 0
    CF  gs_DisposeRegion, g_DisposeRegion, 1, %a0
    CF  gs_ClearRegion, g_ClearRegion, 1, %a0
    CF  gs_OrRectRegion, g_OrRectRegion, 2, %a0, %a1
    CF  gs_AndRectRegion, g_AndRectRegion, 2, %a0, %a1
    CF  gs_XorRectRegion, g_XorRectRegion, 2, %a0, %a1
    CF  gs_ClearRectRegion, g_ClearRectRegion, 2, %a0, %a1
    CF  gs_OrRegionRegion, g_OrRegionRegion, 2, %a0, %a1
    CF  gs_AndRegionRegion, g_AndRegionRegion, 2, %a0, %a1
    CF  gs_XorRegionRegion, g_XorRegionRegion, 2, %a0, %a1
    CF  gs_GetScreenData, g_GetScreenData, 4, %a0, %d0, %d1, %a1
    CF  gs_ZipWindow, g_ZipWindow, 1, %a0
    CF  gs_MoveWindowInFrontOf, g_MoveWindowInFrontOf, 2, %a0, %a1
    CFDD gs_LoadSeg, g_LoadSeg, 3, %d1, %d2, %d3
    CF  gs_AllocEntry, c_AllocEntry, 1, %a0
    CF  gs_RawKeyConvert, c_RawKeyConvert, 3, %a0, %a1, %d1
    CF  gs_MapANSI, c_MapANSI, 4, %a0, %d0, %a1, %d1
    CF  gs_AskKeyMapDefault, gx_keymap, 0
    CF  gs_CreateProc, g_CreateProc, 4, %d1, %d2, %d3, %d4
    CF  gs_AssignLock, g_AssignLock, 2, %d1, %d2
    CF  gs_Execute, g_Execute, 3, %d1, %d2, %d3
    CF  gs_SystemTagList, g_SystemTagList, 2, %d1, %d2
    CF  gs_FindCliProc, g_FindCliProc, 1, %d1
    CF  gs_MaxCli, g_MaxCli, 0
    CF  gs_DisplayAlert, g_DisplayAlert, 3, %d0, %a0, %d1
    CF  gs_AssignPath, g_AssignPath, 2, %d1, %d2
    CF  gs_AssignAdd, g_AssignAdd, 2, %d1, %d2
    CF  gs_RemAssignList, g_RemAssignList, 2, %d1, %d2
    CF  gs_LockDosList, g_LockDosList, 1, %d1
    CF  gs_UnLockDosList, g_UnLockDosList, 1, %d1
    CF  gs_NextDosEntry, g_NextDosEntry, 2, %d1, %d2
    CF  gs_FindDosEntry, g_FindDosEntry, 3, %d1, %d2, %d3
    CF  gs_FreeEntry, c_FreeEntry, 1, %a0
    CF  gs_UnLoadSeg, g_UnLoadSeg, 1, %d1
    CF  gs_InstallClipRegion, l_InstallClipRegion, 2, %a0, %a1
    CF  gs_NewLayerInfo, l_NewLayerInfo, 0
    CF  gs_DisposeLayerInfo, l_DisposeLayerInfo, 1, %a0
    CF  gs_InitLayers, l_InitLayers, 1, %a0
    CF  gs_CreateUpfront, l_CreateUpfront, 8, %a0, %a1, %d0, %d1, %d2, %d3, %d4, %a2
    CF  gs_CreateBehind, l_CreateBehind, 8, %a0, %a1, %d0, %d1, %d2, %d3, %d4, %a2
    CF  gs_DeleteLayer, l_DeleteLayer, 1, %a1
    CF  gs_ScrollLayer, l_ScrollLayer, 3, %a1, %d0, %d1
    CF  gs_WhichLayer, l_WhichLayer, 3, %a0, %d0, %d1
    CF  gs_InstallLayerHook, l_InstallLayerHook, 2, %a0, %a1
    CF  gs_LockAll, l_LockAll, 0
    CF  gs_InstallLayerInfoHook, l_InstallLayerInfoHook, 2, %a0, %a1
    CF  gs_DoHookClipRects, l_DoHookClipRects, 3, %a0, %a1, %a2
    CF  gs_UpfrontHook, l_UpfrontHook, 9, %a0, %a1, %d0, %d1, %d2, %d3, %d4, %a3, %a2
    CF  gs_BehindHook, l_BehindHook, 9, %a0, %a1, %d0, %d1, %d2, %d3, %d4, %a3, %a2
    .globl  gs_lnop, gs_ltrue, gs_lzero
gs_lzero:
    moveq   #0,%d0
    rts
gs_lnop:
    rts
gs_ltrue:
    moveq   #1,%d0
    rts

    /* step (b) (13.3): exec's IO, dos's rest, graphics' pens, intuition's gadgets, menus and requesters, gadtools,
     * timer.device's base */
    CF  gs_VideoControl, g_VideoControl, 2, %a0, %a1
    CF  gs_LoadView, g_LoadView, 1, %a1
    CF  gs_MakeVPort, g_MakeVPort, 2, %a0, %a1
    CFK gs_ClearEOL_c, %a1, g_ClearEOL, 1, %a1
    .globl  gs_ClearEOL
gs_ClearEOL:
    st      gx_drawn
    bra.w   gs_ClearEOL_c
    CF  gs_ScalerDiv, g_ScalerDiv, 3, %d0, %d1, %d2
    CF  gs_BitMapScale, g_BitMapScale, 1, %a0
    .globl  gs_OwnBlitter           /* every register kept, as Kickstart 3.2.1 (d29 16.25) */
gs_OwnBlitter:
    movem.l %d0-%d1/%a0-%a1,-(%sp)
    jsr     g_OwnBlitter
    movem.l (%sp)+,%d0-%d1/%a0-%a1
    rts
    CF  gs_ABeginIO, g_AudioBeginIO, 1, %a1
    CF  gs_AAbortIO, g_AudioAbortIO, 1, %a1
    CF  gs_InitRequester, g_InitRequester, 1, %a0
    CF  gs_Request, g_Request, 2, %a0, %a1
    CF  gs_EndRequest, g_EndRequest, 2, %a0, %a1
    CF  gs_AddIntServer, g_AddIntServer, 2, %d0, %a1    /* 22 */
    CF  gs_RemIntServer, g_RemIntServer, 2, %d0, %a1
    CF  gs_Cause, g_Cause, 1, %a1
    CF  gs_OpenResource, g_OpenResource, 1, %a1
    CF  gs_ReadBattClock, g_ReadBattClock, 0
    CF  gs_AllocPotBits, g_AllocPotBits, 1, %d0
    CF  gs_FreePotBits, g_FreePotBits, 1, %d0
    CF  gs_AddICRVector, g_AddICRVector, 3, %a6, %d0, %a1
    CF  gs_RemICRVector, g_RemICRVector, 3, %a6, %d0, %a1
    CF  gs_AbleICR, g_AbleICR, 0
    CF  gs_SetICR, g_SetICR, 0
    CF  gs_OpenDevice, g_OpenDevice, 4, %a0, %d0, %a1, %d1
    CF  gs_CloseDevice, g_CloseDevice, 1, %a1
    CFK gs_DoIO, %a1, g_DoIO, 1, %a1
    CFK gs_SendIO, %a1, g_SendIO, 1, %a1
    CF  gs_CheckIO, g_CheckIO, 1, %a1
    CFK gs_WaitIO, %a1, g_WaitIO, 1, %a1
    CF  gs_AbortIO, g_AbortIO, 1, %a1
    CF  gs_CreateIORequest, g_CreateIORequest, 2, %a0, %d0
    CF  gs_DeleteIORequest, g_DeleteIORequest, 1, %a0
    CF  gs_ExNext, g_ExNext, 2, %d1, %d2
    CF  gs_ExamineFH, g_ExamineFH, 2, %d1, %d2
    CF  gs_ParentDir, g_ParentDir, 1, %d1
    CF  gs_NameFromLock, g_NameFromLock, 3, %d1, %d2, %d3
    CFDD gs_CreateDir, g_CreateDir, 1, %d1
    CF  gs_Rename, g_Rename, 2, %d1, %d2
    CFDD gs_SetProtection, g_SetProtection, 2, %d1, %d2
    CF  gs_SetComment, g_SetComment, 2, %d1, %d2
    CF  gs_Info, g_Info, 2, %d1, %d2
    CF  gs_FRead, g_FRead, 4, %d1, %d2, %d3, %d4
    CF  gs_FWrite, g_FWrite, 4, %d1, %d2, %d3, %d4
    CF  gs_FGets, g_FGets, 3, %d1, %d2, %d3
    CF  gs_UnGetC, g_UnGetC, 2, %d1, %d2
    CFDD gs_WaitForChar, g_WaitForChar, 2, %d1, %d2     /* 19.4 */
    CF  gs_SetMode, g_SetMode, 2, %d1, %d2
    CF  gs_GetVar, g_GetVar, 4, %d1, %d2, %d3, %d4
    CF  gs_SetVar, g_SetVar, 4, %d1, %d2, %d3, %d4
    CF  gs_DeleteVar, g_DeleteVar, 2, %d1, %d2
    CF  gs_MatchPattern, g_MatchPattern, 2, %d1, %d2
    CF  gs_MatchPatternNoCase, g_MatchPatternNoCase, 2, %d1, %d2
    CF  gs_ParsePattern, g_ParsePattern, 3, %d1, %d2, %d3
    CF  gs_ParsePatternNoCase, g_ParsePatternNoCase, 3, %d1, %d2, %d3
    CF  gs_IsFileSystem, g_IsFileSystem, 1, %d1
    CFDD gs_GetProgramDir, g_GetProgramDir, 0
    CF  gs_GetCurrentDirName, g_GetCurrentDirName, 2, %d1, %d2
    CF  gs_GetProgramName, g_GetProgramName, 2, %d1, %d2
    CF  gs_MakeLibrary, c_MakeLibrary, 5, %a0, %a1, %a2, %d0, %d1
    CF  gs_AllocAbs, g_AllocAbs, 2, %d0, %a1
    /* step (e) (16.5): what OpenMUI's library and programs reach */
    CF  gs_AddLibrary, c_AddLibrary, 1, %a1
    CF  gs_RemLibrary, c_RemLibrary, 1, %a1
    CF  gs_SetFunction, g_SetFunction, 3, %a1, %a0, %d0     /* 17.7 */
    CF  gs_StartNotify, g_StartNotify, 1, %d1
    CF  gs_EndNotify, g_EndNotify, 1, %d1
    CF  gs_AllocDosObject, g_AllocDosObject, 2, %d1, %d2
    CF  gs_FreeDosObject, g_FreeDosObject, 2, %d1, %d2
    CF  gs_CompareDates, g_CompareDates, 2, %d1, %d2
    CF  gs_SameLock, g_SameLock, 2, %d1, %d2
    CF  gs_GetDeviceProc, g_GetDeviceProc, 2, %d1, %d2     /* 17.3 */
    CF  gs_FreeDeviceProc, g_FreeDeviceProc, 1, %d1
    CF  gs_MatchFirst, g_MatchFirst, 2, %d1, %d2
    CF  gs_MatchNext, g_MatchNext, 1, %d1
    CF  gs_MatchEnd, g_MatchEnd, 1, %d1
    CFK gs_TextFit, %d1/%a0-%a1, g_TextFit, 8, %a1, %a0, %d0, %a2, %a3, %d1, %d2, %d3
/* StackSwap(newStack a0) (-732, 17.3): the task's stack bounds and the stack pointer exchanged with the
 * StackSwapStruct's (stk_Lower, stk_Upper, stk_Pointer), the return address taken from the old stack first */
    .globl  gs_StackSwap
gs_StackSwap:
    move.l  (%sp)+,%a1
    move.l  %a2,-(%sp)
    move.l  4.w,%a2
    move.l  276(%a2),%a2            /* ThisTask */
    move.l  58(%a2),%d1             /* tc_SPLower */
    move.l  (%a0),58(%a2)
    move.l  %d1,(%a0)
    move.l  62(%a2),%d1             /* tc_SPUpper */
    move.l  4(%a0),62(%a2)
    move.l  %d1,4(%a0)
    move.l  (%sp)+,%a2
    move.l  %sp,%d1
    move.l  8(%a0),%sp
    move.l  %d1,8(%a0)
    jmp     (%a1)
    CF  gs_ObtainPen, g_ObtainPen, 6, %a0, %d0, %d1, %d2, %d3, %d4
    CF  gs_GetRGB32, g_GetRGB32, 4, %a0, %d0, %d1, %a1
    CF  gs_SetRGB32, g_SetRGB32, 5, %a0, %d0, %d1, %d2, %d3
    CF  gs_ScrollWindowRaster, g_ScrollWindowRaster, 7, %a1, %d0, %d1, %d2, %d3, %d4, %d5
    CF  gs_DoubleClick, g_DoubleClick, 4, %d0, %d1, %d2, %d3
    CF  gs_LockPubScreenList, g_LockPubScreenList, 0
    CF  gs_LockIBase, g_LockIBase, 1, %d0
    CFK gs_GetAPen, %d1/%a0-%a1, g_GetAPen, 1, %a0
    CF  gs_GetBPen, g_GetBPen, 1, %a0
    CF  gs_GetDrMd, g_GetDrMd, 1, %a0
    CFK gs_SetSoftStyle, %a1, g_SetSoftStyle, 3, %a1, %d0, %d1
    CFK gs_AskSoftStyle, %d1/%a1, g_AskSoftStyle, 1, %a1
    CF  gs_AllocBitMap, g_AllocBitMap, 5, %d0, %d1, %d2, %d3, %a0
    CF  gs_FreeBitMap, g_FreeBitMap, 1, %a0
    CF  gs_SetRPAttrsA, g_SetRPAttrsA, 2, %a0, %a1
    CF  gs_GetRPAttrsA, g_GetRPAttrsA, 2, %a0, %a1
    CF  gs_FilterTagChanges, g_FilterTagChanges, 3, %a0, %a1, %d0
    CF  gs_MapTags, g_MapTags, 3, %a0, %a1, %d0
    CF  gs_RefreshTagItemClones, g_RefreshTagItemClones, 2, %a0, %a1
    CF  gs_FilterTagItems, g_FilterTagItems, 3, %a0, %a1, %d0
    CF  gs_ApplyTagChanges, g_ApplyTagChanges, 2, %a0, %a1
    CF  gs_PackStructureTags, g_PackStructureTags, 3, %a0, %a1, %a2
    CF  gs_UnpackStructureTags, g_UnpackStructureTags, 3, %a0, %a1, %a2
    CF  gs_SetDesignFontA, g_SetDesignFontA, 3, %a0, %a1, %a2   /* g47.c (23.2) */
    CF  gs_ScaleGadgetRectA, g_ScaleGadgetRectA, 2, %a0, %a1
    CF  gs_AddNamedObject, g_AddNamedObject, 2, %a0, %a1    /* gname.c (23.1) */
    CF  gs_AllocNamedObjectA, g_AllocNamedObjectA, 2, %a0, %a1
    CF  gs_AttemptRemNamedObject, g_AttemptRemNamedObject, 1, %a0
    CF  gs_FindNamedObject, g_FindNamedObject, 3, %a0, %a1, %a2
    CF  gs_FreeNamedObject, g_FreeNamedObject, 1, %a0
    CF  gs_NamedObjectName, g_NamedObjectName, 1, %a0
    CF  gs_ReleaseNamedObject, g_ReleaseNamedObject, 1, %a0
    CF  gs_RemNamedObject, g_RemNamedObject, 2, %a0, %a1
    CF  gs_VSNPrintf, g_VSNPrintf, 4, %a0, %d0, %a1, %a2
    CF  gs_Strncpy, g_Strncpy, 3, %a1, %a0, %d0
    CF  gs_Strncat, g_Strncat, 3, %a1, %a0, %d0
/* UDivMod64, SDivMod64(d1:d0 / d2) (-456, -450): d0 the quotient, d1 the remainder; too big for 32 bits, or by 0: the
 * registers as they were and V set. By shifts: the 68060 has no 64-bit divide. Every other register is kept. */
    .globl  gs_UDivMod64, gs_SDivMod64
gs_UDivMod64:
    cmp.l   %d2,%d1
    bcc.s   9f                          /* (d2 0 comes here too) */
    move.l  %d3,-(%sp)
    moveq   #31,%d3
1:  add.l   %d0,%d0
    addx.l  %d1,%d1
    bcs.s   2f
    cmp.l   %d2,%d1
    bcs.s   3f
2:  sub.l   %d2,%d1
    addq.l  #1,%d0
3:  dbra    %d3,1b
    move.l  (%sp)+,%d3
    tst.l   %d0                         /* (V clear) */
    rts
9:  move.w  #2,%ccr
    rts
gs_SDivMod64:
    movem.l %d0-%d4,-(%sp)
    move.l  %d1,%d3                     /* the remainder's sign: the dividend's */
    move.l  %d1,%d4
    eor.l   %d2,%d4                     /* the quotient's */
    tst.l   %d3
    bpl.s   1f
    neg.l   %d0
    negx.l  %d1
1:  tst.l   %d2
    bpl.s   2f
    neg.l   %d2
2:  bsr.s   gs_UDivMod64
    bvs.s   8f
    tst.l   %d4
    bpl.s   3f
    neg.l   %d0
    ble.s   4f                          /* (0 or below: it fits) */
    bra.s   8f
3:  tst.l   %d0
    bmi.s   8f
4:  tst.l   %d3
    bpl.s   5f
    neg.l   %d1
5:  addq.l  #8,%sp
    movem.l (%sp)+,%d2-%d4
    tst.l   %d0
    rts
8:  movem.l (%sp)+,%d0-%d4
    move.w  #2,%ccr
    rts
    CF  gs_SetCurrentDirName, g_SetCurrentDirName, 1, %d1
    CF  gs_FindArg, g_FindArg, 2, %d1, %d2
    CF  gs_StrToLong, g_StrToLong, 2, %d1, %d2
    CF  gs_ReadArgs, c_ReadArgs, 3, %d1, %d2, %d3
    CF  gs_FreeArgs, c_FreeArgs, 1, %d1
    CF  gs_Fault, c_Fault, 4, %d1, %d2, %d3, %d4
    CF  gs_PrintFault, c_PrintFault, 2, %d1, %d2
    CF  gs_EraseRect, g_EraseRect, 5, %a1, %d0, %d1, %d2, %d3
    CF  gs_SetWriteMask, g_SetWriteMask, 2, %a0, %d0
    CF  gs_SetRGB4, g_SetRGB4, 5, %a0, %d0, %d1, %d2, %d3
    CF  gs_LoadRGB4, g_LoadRGB4, 3, %a0, %a1, %d0
    CF  gs_LoadRGB32, g_LoadRGB32, 2, %a0, %a1
    CFK gs_SetRGB4CM, %a0, g_SetRGB4CM, 5, %a0, %d0, %d1, %d2, %d3
    /* step (f) (20.5): screens in front and behind, the public screens */
    CF  gs_ScreenToFront, g_ScreenToFront, 1, %a0
    CF  gs_ScreenToBack, g_ScreenToBack, 1, %a0
    CF  gs_ScreenDepth, g_ScreenDepth, 3, %a0, %d0, %a1
    CF  gs_WBenchToFront, g_WBenchToFront, 0
    CF  gs_WBenchToBack, g_WBenchToBack, 0
    CF  gs_GetDefaultPubScreen, g_GetDefaultPubScreen, 1, %a0
    CF  gs_SetDefaultPubScreen, g_SetDefaultPubScreen, 1, %a0
    CF  gs_NextPubScreen, g_NextPubScreen, 2, %a0, %a1
    CFK gs_GetRGB4, %d1/%a1, g_GetRGB4, 2, %a0, %d0
    CF  gs_ObtainBestPenA, g_ObtainBestPenA, 5, %a0, %d1, %d2, %d3, %a1
    CF  gs_FindColor, g_FindColor, 5, %a3, %d1, %d2, %d3, %d4
    CF  gs_ReleasePen, g_ReleasePen, 2, %a0, %d0
    CFK gs_TextExtent, %a0, g_TextExtent, 4, %a1, %a0, %d0, %a2
    CF  gs_GetBitMapAttr, g_GetBitMapAttr, 2, %a0, %d1
    CF  gs_AddGadget, g_AddGadget, 3, %a0, %a1, %d0
    CF  gs_AddGList, g_AddGList, 5, %a0, %a1, %d0, %d1, %a2
    CF  gs_RemoveGadget, g_RemoveGadget, 2, %a0, %a1
    CF  gs_RemoveGList, g_RemoveGList, 3, %a0, %a1, %d0
    CF  gs_RefreshGadgets, g_RefreshGadgets, 3, %a0, %a1, %a2
    CF  gs_RefreshGList, g_RefreshGList, 4, %a0, %a1, %a2, %d0
    CF  gs_OnGadget, g_OnGadget, 3, %a0, %a1, %a2
    CF  gs_OffGadget, g_OffGadget, 3, %a0, %a1, %a2
    CF  gs_ActivateGadget, g_ActivateGadget, 3, %a0, %a1, %a2
    CF  gs_NewModifyProp, g_NewModifyProp, 9, %a0, %a1, %a2, %d0, %d1, %d2, %d3, %d4, %d5
    CF  gs_DrawBorder, g_DrawBorder, 4, %a0, %a1, %d0, %d1
    CF  gs_DrawImage, g_DrawImage, 4, %a0, %a1, %d0, %d1
    CFK gs_PrintIText, %d1, g_PrintIText, 4, %a0, %a1, %d0, %d1
    CF  gs_IntuiTextLength, g_IntuiTextLength, 1, %a0
    CF  gs_SetMenuStrip, g_SetMenuStrip, 2, %a0, %a1
    CF  gs_ResetMenuStrip, g_ResetMenuStrip, 2, %a0, %a1
    CF  gs_ClearMenuStrip, g_ClearMenuStrip, 1, %a0
    CF  gs_OnMenu, g_OnMenu, 2, %a0, %d0
    CF  gs_OffMenu, g_OffMenu, 2, %a0, %d0
    CF  gs_ItemAddress, g_ItemAddress, 2, %a0, %d0
    CF  gs_EasyRequestArgs, g_EasyRequestArgs, 4, %a0, %a1, %a2, %a3
    CF  gs_BuildEasyRequestArgs, g_BuildEasyRequestArgs, 4, %a0, %a1, %d0, %a3
    CF  gs_SysReqHandler, g_SysReqHandler, 3, %a0, %a1, %d0
    CF  gs_FreeSysRequest, g_FreeSysRequest, 1, %a0
    CF  gs_AutoRequest, g_AutoRequest, 4, %a0, %a1, %a2, %a3
    CFK gs_ReportMouse, %d0-%d1/%a0-%a1, g_ReportMouse, 2, %d0, %a0
    CF  gs_MoveWindow, g_MoveWindow, 3, %a0, %d0, %d1
    CF  gs_WindowToFront, g_WindowToFront, 1, %a0
    CF  gs_WindowToBack, g_WindowToBack, 1, %a0
    CF  gs_SetPointer, g_SetPointer, 6, %a0, %a1, %d0, %d1, %d2, %d3
    CF  gs_ClearPointer, g_ClearPointer, 1, %a0
    CF  gs_SetWindowPointerA, g_SetWindowPointerA, 2, %a0, %a1
    CF  gs_AllocRemember, g_AllocRemember, 3, %a0, %d0, %d1
    CF  gs_FreeRemember, g_FreeRemember, 2, %a0, %d0
    CF  gs_ModifyProp, g_NewModifyProp, 8, %a0, %a1, %a2, %d0, %d1, %d2, %d3, %d4
    CF  gs_CreateGadgetA, g_CreateGadgetA, 4, %d0, %a0, %a1, %a2
    CF  gs_FreeGadgets, g_FreeGadgets, 1, %a0
    CF  gs_GT_SetGadgetAttrsA, g_GT_SetGadgetAttrsA, 4, %a0, %a1, %a2, %a3
    CF  gs_CreateMenusA, g_CreateMenusA, 2, %a0, %a1
    CF  gs_FreeMenus, g_FreeMenus, 1, %a0
    CF  gs_LayoutMenuItemsA, g_LayoutMenuItemsA, 3, %a0, %a1, %a2
    CF  gs_LayoutMenusA, g_LayoutMenusA, 3, %a0, %a1, %a2
    CF  gs_GT_GetIMsg, g_GT_GetIMsg, 1, %a0
    CF  gs_GT_ReplyIMsg, g_GT_ReplyIMsg, 1, %a1
    CF  gs_GT_RefreshWindow, g_GT_RefreshWindow, 2, %a0, %a1
    CF  gs_GT_BeginRefresh, g_GT_BeginRefresh, 1, %a0
    CF  gs_GT_EndRefresh, g_GT_EndRefresh, 2, %a0, %d0
    CF  gs_GT_FilterIMsg, g_GT_FilterIMsg, 1, %a1
    CF  gs_GT_PostFilterIMsg, g_GT_PostFilterIMsg, 1, %a1
    CF  gs_CreateContext, g_CreateContext, 1, %a0
    CF  gs_DrawBevelBoxA, g_DrawBevelBoxA, 6, %a0, %d0, %d1, %d2, %d3, %a1
    CF  gs_GetVisualInfoA, g_GetVisualInfoA, 2, %a0, %a1
    CF  gs_FreeVisualInfo, g_FreeVisualInfo, 1, %a0
    CF  gs_GT_GetGadgetAttrsA, g_GT_GetGadgetAttrsA, 4, %a0, %a1, %a2, %a3
    CF  gs_TAddTime, g_AddTime, 2, %a0, %a1
    CF  gs_TSubTime, g_SubTime, 2, %a0, %a1
    CF  gs_TCmpTime, g_CmpTime, 2, %a0, %a1
    CF  gs_TReadEClock, g_ReadEClock, 1, %a0
    CF  gs_TGetSysTime, g_GetSysTime, 1, %a0
    CF  gs_TBeginIO, g_TimerBeginIO, 1, %a1
    CF  gs_InputBeginIO, g_InputBeginIO, 1, %a1
    CF  gs_PeekQualifier, g_PeekQualifier, 0
    CF  gs_KbdBeginIO, g_KbdBeginIO, 1, %a1
    CF  gs_KbdAbortIO, g_KbdAbortIO, 1, %a1
    CF  gs_TAbortIO, g_TimerAbortIO, 1, %a1
    /* utility and the math libraries (zlibx.i, shared with take-over) */
#include "zlibx.i"
    .globl  zs_rts
zs_rts:
    rts
gx_stub1:

    .bss
gx_rootsp: .long 0
