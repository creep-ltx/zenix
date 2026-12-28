/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's further calls (DESIGN D57, docs/d57-zine-guest.md 22.7): one line each. MORE lib, lvo, cfunc,
 * n, registers: the register-to-C stub (zcf.i) and an entry in gx_more (the library's index in G.lib, the offset, the
 * stub), which guest.c puts into the jump tables. The registers are the NDK's .fd files'. */
#include "zcf.i"
    .text
.macro ENTRY lib, lvo, stub
    .section .rodata.gxmore,"a"
    .word   \lib, \lvo
    .long   \stub
    .text
.endm
.macro MORE lib, lvo, fn, n, r1=%d0, r2=%d0, r3=%d0, r4=%d0, r5=%d0, r6=%d0, r7=%d0, r8=%d0, r9=%d0, r10=%d0
    CF  gm_\lib\()_\lvo, \fn, \n, \r1, \r2, \r3, \r4, \r5, \r6, \r7, \r8, \r9, \r10
    ENTRY \lib, \lvo, gm_\lib\()_\lvo
.endm
    .section .rodata.gxmore,"a"
    .balign 4
    .globl  gx_more
gx_more:
    .text
gm_nop:
    rts
gm_zero:
    moveq   #0,%d0
    rts
gm_true:                                /* DOSTRUE, and the sprites' "none": -1 */
    moveq   #-1,%d0
    rts
gm_super:                               /* SuperState (23.19): the program stays in user mode, its privileged instructions are
                                         * done for it (gx_signal); not 0, which says "was in supervisor mode already" */
    move.l  %sp,%d0
    rts
gm_one:
    moveq   #1,%d0
    rts
gm_a0:                                  /* CachePreDMA: the address as it is */
    move.l  %a0,%d0
    rts
gm_getcc:
    move.w  %ccr,%d0
    rts

    /* AmigaOS 3.5's to 3.2's (g47.c) */
    MORE 0, 828, g_NewMinList, 1, %a0
    MORE 3, 834, g_ShowWindow, 2, %a0, %a1
    MORE 3, 840, g_HideWindow, 1, %a0
    ENTRY 3, 1212, gm_zero                  /* IntuitionControlA: no public tags */
    /* exec (0) */
    ENTRY 0, 72, gm_nop                 /* InitCode */
    MORE 0, 78, c_InitStruct, 3, %a1, %a2, %d0
    MORE 0, 90, c_MakeFunctions, 3, %a0, %a1, %a2
    ENTRY 0, 96, gm_zero                /* FindResident: no resident modules */
    MORE 0, 102, c_InitResident, 2, %a1, %d1
    ENTRY 0, 114, gm_nop                /* Debug */
    ENTRY 0, 150, gm_super              /* SuperState */
    ENTRY 0, 156, gm_nop                /* UserState */
    ENTRY 0, 162, gm_zero               /* SetIntVector */
    MORE 0, 342, g_AllocTrap, 1, %d0
    MORE 0, 348, g_FreeTrap, 1, %d0
    ENTRY 0, 426, gm_nop                /* SumLibrary */
    MORE 0, 432, g_AddDevice, 1, %a1
    MORE 0, 438, g_RemNode, 1, %a1      /* RemDevice */
    MORE 0, 486, c_AddResource, 1, %a1
    MORE 0, 492, g_RemNode, 1, %a1      /* RemResource */
    ENTRY 0, 504, gm_nop                /* RawIOInit */
    ENTRY 0, 510, gm_true               /* RawMayGetChar: none */
    ENTRY 0, 516, gm_nop                /* RawPutChar: no serial port of the guest's */
    ENTRY 0, 528, gm_getcc
    MORE 0, 540, g_Procure, 2, %a0, %a1
    MORE 0, 546, g_Vacate, 2, %a0, %a1
    MORE 0, 582, g_ObtainSemaphoreList, 1, %a0
    MORE 0, 588, g_ReleaseSemaphoreList, 1, %a0
    MORE 0, 594, g_FindSemaphore, 1, %a1
    MORE 0, 600, g_AddSemaphore, 1, %a1
    MORE 0, 606, g_RemNode, 1, %a1      /* RemSemaphore */
    ENTRY 0, 612, gm_zero               /* SumKickData */
    ENTRY 0, 618, gm_nop                /* AddMemList */
    MORE 0, 726, g_ColdReboot, 0
    ENTRY 0, 762, gm_a0                 /* CachePreDMA */
    ENTRY 0, 768, gm_nop                /* CachePostDMA */
    ENTRY 0, 774, gm_nop                /* AddMemHandler, RemMemHandler */
    ENTRY 0, 780, gm_nop

    /* dos (1) */
    MORE 1, 174, g_DeviceProc, 1, %d1
    MORE 1, 240, g_DoPkt, 4, %d1, %d2, %d3, %d4
    MORE 1, 246, g_SendPkt, 3, %d1, %d2, %d3
    MORE 1, 252, g_WaitPkt, 0
    MORE 1, 258, g_ReplyPkt, 3, %d1, %d2, %d3
    ENTRY 1, 264, gm_nop                /* AbortPkt */
    ENTRY 1, 270, gm_true               /* LockRecord .. UnLockRecords: nobody else has the guest's files */
    ENTRY 1, 276, gm_true
    ENTRY 1, 282, gm_true
    ENTRY 1, 288, gm_true
    MORE 1, 294, g_SelectInput, 1, %d1
    MORE 1, 300, g_SelectOutput, 1, %d1
    ENTRY 1, 366, gm_zero               /* SetVBuf: done (nothing is buffered) */
    MORE 1, 372, g_DupLockFromFH, 1, %d1
    MORE 1, 378, g_OpenFromLock, 1, %d1
    MORE 1, 384, g_ParentOfFH, 1, %d1
    MORE 1, 396, g_SetFileDate, 2, %d1, %d2
    MORE 1, 408, g_NameFromFH, 3, %d1, %d2, %d3
    MORE 1, 414, g_SplitName, 5, %d1, %d2, %d3, %d4, %d5
    MORE 1, 432, g_ExAll, 5, %d1, %d2, %d3, %d4, %d5
    MORE 1, 438, g_ReadLink, 5, %d1, %d2, %d3, %d4, %d5
    MORE 1, 444, g_MakeLink, 3, %d1, %d2, %d3
    ENTRY 1, 450, gm_true               /* ChangeMode */
    MORE 1, 456, g_SetFileSize, 3, %d1, %d2, %d3
    MORE 1, 480, g_ErrorReport, 1, %d1
    MORE 1, 504, g_RunCommand, 4, %d1, %d2, %d3, %d4
    MORE 1, 510, g_GetConsoleTask, 0
    MORE 1, 516, g_SetConsoleTask, 1, %d1
    MORE 1, 522, g_GetFileSysTask, 0
    MORE 1, 528, g_SetFileSysTask, 1, %d1
    MORE 1, 540, g_SetArgStr, 1, %d1
    MORE 1, 570, g_SetProgramName, 1, %d1
    MORE 1, 582, g_SetPrompt, 1, %d1
    MORE 1, 588, g_GetPrompt, 2, %d1, %d2
    MORE 1, 594, g_SetProgramDir, 1, %d1
    MORE 1, 666, g_LockDosList, 1, %d1  /* AttemptLockDosList */
    ENTRY 1, 672, gm_zero               /* RemDosEntry, AddDosEntry: the list is the assigns' */
    ENTRY 1, 678, gm_zero
    MORE 1, 726, g_NoAction, 0          /* Inhibit, AddBuffers, Relabel, Format: not this file system's */
    MORE 1, 732, g_NoAction, 0
    MORE 1, 720, g_NoAction, 0
    MORE 1, 714, g_NoAction, 0
    MORE 1, 744, g_DateToStr, 1, %d1
    MORE 1, 750, g_StrToDate, 1, %d1
    MORE 1, 756, g_InternalLoadSeg, 4, %d0, %a0, %a1, %a2
    MORE 1, 762, g_InternalUnLoadSeg, 1, %d1
    MORE 1, 768, g_LoadSeg, 3, %d1, %d3, %d3    /* NewLoadSeg: the tags are not used by AmigaOS either */
    MORE 1, 774, g_AddSegment, 3, %d1, %d2, %d3
    MORE 1, 780, g_FindSegment, 3, %d1, %d2, %d3
    MORE 1, 786, g_RemSegment, 1, %d1
    MORE 1, 792, g_CheckSignal, 1, %d1
    MORE 1, 810, g_ReadItem, 3, %d1, %d2, %d3
    MORE 1, 918, g_FindVar, 0
    MORE 1, 942, g_WriteChars, 2, %d1, %d2
    ENTRY 1, 984, gm_true               /* SameDevice: one file system */
    MORE 1, 990, g_ExAllEnd, 5, %d1, %d2, %d3, %d4, %d5
    ENTRY 1, 996, gm_true               /* SetOwner */

    /* graphics (2) */
    MORE 2, 48, g_ClearScreen, 1, %a1
    MORE 2, 204, g_InitVPort, 1, %a0
    MORE 2, 312, g_BltPattern, 7, %a1, %a0, %d0, %d1, %d2, %d3, %d4
    MORE 2, 330, g_Flood, 4, %a1, %d2, %d0, %d1
    MORE 2, 360, g_InitView, 1, %a1
    MORE 2, 384, g_VBeamPos, 0
    ENTRY 2, 408, gm_true               /* GetSprite: none free (-1) */
    ENTRY 2, 414, gm_nop
    ENTRY 2, 420, gm_nop
    ENTRY 2, 426, gm_nop
    ENTRY 2, 444, gm_nop                /* SyncSBitMap, CopySBitMap */
    ENTRY 2, 450, gm_nop
    MORE 2, 570, c_GetColorMap, 1, %d0
    MORE 2, 576, c_FreeColorMap, 1, %a0
    MORE 2, 636, g_BltMaskBitMapRastPort, 10, %a0, %d0, %d1, %a1, %d2, %d3, %d4, %d5, %d6, %a2
    ENTRY 2, 660, gm_zero               /* GfxNew, GfxFree, GfxAssociate, GfxLookUp, OpenMonitor */
    ENTRY 2, 666, gm_nop
    ENTRY 2, 672, gm_nop
    ENTRY 2, 702, gm_zero
    ENTRY 2, 714, gm_zero
    ENTRY 2, 720, gm_one
    MORE 2, 762, g_FontExtent, 2, %a0, %a1
    MORE 2, 768, g_ReadPixelLine8, 5, %a0, %d0, %d1, %d2, %a2
    MORE 2, 774, g_WritePixelLine8, 5, %a0, %d0, %d1, %d2, %a2
    MORE 2, 780, g_ReadPixelArray8, 6, %a0, %d0, %d1, %d2, %d3, %a2
    MORE 2, 786, g_WritePixelArray8, 6, %a0, %d0, %d1, %d2, %d3, %a2
    ENTRY 2, 816, gm_one                /* ExtendFont */
    ENTRY 2, 822, gm_nop                /* StripFont */
    MORE 2, 888, g_SetChipRev, 0
    ENTRY 2, 930, gm_true               /* GetExtSpriteA: none; AllocSpriteDataA, ChangeExtSpriteA: 0 */
    MORE 2, 990, g_SetMaxPen, 2, %a0, %d0
    ENTRY 2, 1020, gm_zero
    ENTRY 2, 1026, gm_zero
    ENTRY 2, 1032, gm_nop
    MORE 2, 1056, g_WriteChunkyPixels, 7, %a0, %d0, %d1, %d2, %d3, %a2, %d4

    /* intuition (3) */
    ENTRY 3, 48, gm_one                 /* ClearDMRequest, SetDMRequest */
    ENTRY 3, 258, gm_zero
    ENTRY 3, 78, gm_zero                /* CloseWorkBench: it is in use */
    MORE 3, 126, g_GetPrefs, 2, %a0, %d0
    MORE 3, 132, g_GetPrefs, 2, %a0, %d0
    MORE 3, 210, gx_wb, 0               /* OpenWorkBench */
    MORE 3, 294, g_ViewAddress, 0
    MORE 3, 300, g_ViewPortAddress, 1, %a0
    ENTRY 3, 324, gm_a0                 /* SetPrefs: the desktop's own settings stay */
    ENTRY 3, 402, gm_nop                /* AlohaWorkbench */
    ENTRY 3, 492, gm_zero               /* SetEditHook */
    MORE 3, 498, g_SetMouseQueue, 2, %a0, %d0
    ENTRY 3, 804, gm_nop                /* LendMenus */
    MORE 3, 822, g_DisplayAlert, 3, %d0, %a0, %d1       /* TimedDisplayAlert */
    ENTRY 3, 828, gm_nop                /* HelpControl */

    .section .rodata.gxmore,"a"
    .word   -1, 0                       /* the end */
    .long   0
    .text

/* gx_hook(hook, object, message): a struct Hook's h_Entry (8) called with a0, a2, a1 */
    .globl  gx_hook
gx_hook:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  48(%sp),%a0
    move.l  52(%sp),%a2
    move.l  56(%sp),%a1
    move.l  8(%a0),%a3
    jsr     (%a3)
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts

/* gx_readfn(fn, dos, handle, buffer, length): InternalLoadSeg's read function, called with the autodoc's registers (d1, a0,
 * d0) and dos Read's own (d1, d2, d3), which programs that share one function for both take */
    .globl  gx_readfn
gx_readfn:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  48(%sp),%a5
    move.l  52(%sp),%a6
    move.l  56(%sp),%d1
    move.l  60(%sp),%a0
    move.l  64(%sp),%d0
    move.l  %a0,%d2
    move.l  %d0,%d3
    jsr     (%a5)
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts

/* gx_runcmd(pc, sp, args, len): a program's code on a stack of its own, as a CLI starts it (RunCommand) */
    .globl  gx_runcmd
gx_runcmd:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  48(%sp),%a1
    move.l  52(%sp),%a2
    move.l  56(%sp),%a0
    move.l  60(%sp),%d0
    move.l  %sp,-(%a2)
    move.l  %a2,%sp
    move.l  4.w,%a6
    sub.l   %a5,%a5
    jsr     (%a1)
    move.l  (%sp),%sp
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
