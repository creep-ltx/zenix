/* SPDX-License-Identifier: GPL-2.0-only */
/* tintui.library (docs/d29-zine.md 16.73), private to the whole-machine mode: its one vector takes what the blob shares with it
 * (ztui.h) and puts Intuition's missing question calls into their slots (tintui.c tt_start). */
#include "zlib.i"
    LIBRARY tintui.library, 1, 0, "tintui 1.0 (2.1.2027) Zenix"
    VEC tz_start                    /* -30: a0 the blob's struct ztui */
    ENDLIB
    CF  tz_start, tt_start, 1, %a0
    CF  tz_build, tt_build, 4, %a0, %a1, %d0, %a3
    CF  tz_handler, tt_handler, 3, %a0, %a1, %d0
    CF  tz_free, tt_free, 1, %a0
/* RawDoFmt's PutChProc: d0 the character, a3 two longs: where it goes, the end */
    .globl  tz_put
tz_put:
    move.l  %a0,-(%sp)
    move.l  (%a3),%a0
    cmp.l   4(%a3),%a0
    bcc.s   1f
    move.b  %d0,(%a0)+
    move.l  %a0,(%a3)
1:  move.l  (%sp)+,%a0
    rts
/* ---- windows (twin.c) ---- */
/* fn on another stack: tz_on(fn, its top) */
    .globl  tz_on
tz_on:
    move.l  4(%sp),%a0
    move.l  8(%sp),%a1
    move.l  %a2,-(%sp)
    move.l  %sp,%a2
    move.l  %a1,%sp
    jsr     (%a0)
    move.l  %a2,%sp
    move.l  (%sp)+,%a2
    rts
/* exec's Wait, WaitPort, GetMsg and SetSignal: what was put aside for the calling task's windows is worked first. The last two cost a
 * test when there is nothing, and keep every register but what the call itself gives */
    CF  tz_Wait, tw_wait, 1, %d0
    CF  tz_WaitPort, tw_waitport, 1, %a0
.macro FIRST name, old
    .globl  \name
\name:
    tst.b   tw_go
    beq.s   1f
    movem.l %d0-%d1/%a0-%a1,-(%sp)
    jsr     tw_enter
    movem.l (%sp)+,%d0-%d1/%a0-%a1
1:  move.l  \old,-(%sp)
    rts
.endm
    FIRST tz_GetMsg, tw_ogetmsg
    FIRST tz_SetSignal, tw_osetsig
    .globl  tz_owait
tz_owait:                           /* (sigs): exec's own Wait */
    move.l  4(%sp),%d0
    move.l  %a6,-(%sp)
    move.l  zl_sys,%a6
    move.l  tw_owait,%a0
    jsr     (%a0)
    move.l  (%sp)+,%a6
    rts
    .globl  tz_CloseWindow
tz_CloseWindow:
    move.l  %a0,-(%sp)
    move.l  %a0,-(%sp)
    jsr     tw_close
    addq.l  #4,%sp
    move.l  (%sp)+,%a0
    move.l  tw_oclose,-(%sp)
    rts
/* Intuition's calls: the offset, the C function, its registers */
.macro TZ lvo, fn, n, r:vararg
    CF  ty_\lvo, \fn, \n, \r
    .section .rodata.tztable,"a"
    .long   -\lvo, ty_\lvo
    .text
.endm
    .section .rodata.tztable,"a"
    .balign 4
    .globl  tz_table
tz_table:
    .text
    TZ  42, tw_AddGadget, 3, %a0, %a1, %d0
    TZ  120, tw_EndRequest, 2, %a0, %a1
    TZ  138, tw_InitRequester, 1, %a0
    TZ  156, tw_NewModifyProp, 8, %a0, %a1, %a2, %d0, %d1, %d2, %d3, %d4       /* ModifyProp */
    TZ  168, tw_MoveWindow, 3, %a0, %d0, %d1
    TZ  174, g_OffGadget, 3, %a0, %a1, %a2
    TZ  186, g_OnGadget, 3, %a0, %a1, %a2
    TZ  222, g_RefreshGadgets, 3, %a0, %a1, %a2
    TZ  228, g_RemoveGadget, 2, %a0, %a1
    TZ  240, tw_Request, 2, %a0, %a1
    TZ  276, tw_SetWindowTitles, 3, %a0, %a1, %a2
    TZ  288, tw_SizeWindow, 3, %a0, %d0, %d1
    TZ  318, tw_WindowLimits, 5, %a0, %d0, %d1, %d2, %d3
    TZ  432, g_RefreshGList, 4, %a0, %a1, %a2, %d0
    TZ  438, tw_AddGList, 5, %a0, %a1, %d0, %d1, %a2
    TZ  444, g_RemoveGList, 3, %a0, %a1, %d0
    TZ  456, tw_RefreshWindowFrame, 1, %a0
    TZ  462, tw_ActivateGadget, 3, %a0, %a1, %a2
    TZ  468, tw_NewModifyProp, 8, %a0, %a1, %a2, %d0, %d1, %d2, %d3, %d4       /* NewModifyProp (and how many gadgets: one) */
    TZ  486, tw_ChangeWindowBox, 5, %a0, %d0, %d1, %d2, %d3
    TZ  690, tw_GetScreenDrawInfo, 1, %a0
    TZ  696, tw_FreeScreenDrawInfo, 2, %a0, %a1
    .section .rodata.tztable,"a"
    .long   0, 0
    .text
