/* SPDX-License-Identifier: GPL-2.0-only */
/* lowlevel.library's start and vectors (docs/d57-zine-guest.md 23.53; lowlevel_lib.fd's order) */
#include "zlib.i"
    LIBRARY lowlevel.library, 40, 1, "lowlevel 40.1 (29.12.2026) Zenix guest", ll_setup
    VEC ll_ReadJoyPort              /* -30 */
    VEC ll_GetLanguageSelection     /* -36 */
    VEC zl_null                     /* -42 private */
    VEC ll_GetKey                   /* -48 */
    VEC ll_QueryKeys                /* -54 */
    VEC ll_AddKBInt                 /* -60 */
    VEC ll_RemKBInt                 /* -66 */
    VEC zl_null                     /* -72 SystemControlA: every tag taken (the desktop keeps the machine) */
    VEC ll_AddTimerInt              /* -78 */
    VEC ll_RemTimerInt              /* -84 */
    VEC ll_StopTimerInt             /* -90 */
    VEC ll_StartTimerInt            /* -96 */
    VEC ll_ElapsedTime              /* -102 */
    VEC ll_AddVBlankInt             /* -108 */
    VEC ll_RemVBlankInt             /* -114 */
    VEC zl_null                     /* -120 private */
    VEC zl_null                     /* -126 private */
    VEC ll_SetJoyPortAttrsA         /* -132 */
    VEC zl_null                     /* -138 private */
    VEC zl_null                     /* -144 private */
    ENDLIB
    CF  ll_ReadJoyPort, c_ReadJoyPort, 1, %d0
    CF  ll_GetLanguageSelection, c_GetLanguageSelection, 0
    CF  ll_GetKey, c_GetKey, 0
    CF  ll_QueryKeys, c_QueryKeys, 2, %a0, %d1
    CF  ll_AddKBInt, c_AddKBInt, 2, %a0, %a1
    CF  ll_RemKBInt, c_RemKBInt, 1, %a1
    CF  ll_AddTimerInt, c_AddTimerInt, 2, %a0, %a1
    CF  ll_RemTimerInt, c_RemTimerInt, 1, %a1
    CF  ll_StopTimerInt, c_StopTimerInt, 1, %a1
    CF  ll_StartTimerInt, c_StartTimerInt, 3, %a1, %d0, %d1
    CF  ll_ElapsedTime, c_ElapsedTime, 1, %a0
    CF  ll_AddVBlankInt, c_AddVBlankInt, 2, %a0, %a1
    CF  ll_RemVBlankInt, c_RemVBlankInt, 1, %a1
    CF  ll_SetJoyPortAttrsA, c_SetJoyPortAttrsA, 2, %d0, %a1
/* input.device's handler (events a0) and the timer's interrupt */
    CF  ll_handler, c_ll_handler, 1, %a0
    CF  ll_timer, c_ll_timer, 0
/* void ll_call(code, data, key): a program's routine as an interrupt's: a1 its data, a5 itself, d0 the key */
    .globl  ll_call
ll_call:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  48(%sp),%a5
    move.l  52(%sp),%a1
    move.l  56(%sp),%d0
    jsr     (%a5)
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
