/* SPDX-License-Identifier: GPL-2.0-only */
/* zenix.audio's start and vectors (docs/d141-ahi.md): a driver for ahi.device. The registers are those of AHI's own
 * ahi_sub_lib.sfd */
#include "zlib.i"
    LIBRARY zenix.audio, 4, 1, "zenix.audio 4.1 (2.1.2027) Zenix guest"
    VEC za_AllocAudio               /* -30 */
    VEC za_FreeAudio                /* -36 */
    VEC za_Disable                  /* -42 */
    VEC za_Enable                   /* -48 */
    VEC za_Start                    /* -54 */
    VEC za_Update                   /* -60 */
    VEC za_Stop                     /* -66 */
    VEC za_Unknown                  /* -72 SetVol: AHI mixes itself */
    VEC za_Unknown                  /* -78 SetFreq */
    VEC za_Unknown                  /* -84 SetSound */
    VEC za_Unknown                  /* -90 SetEffect */
    VEC za_Unknown                  /* -96 LoadSound */
    VEC za_Unknown                  /* -102 UnloadSound */
    VEC za_GetAttr                  /* -108 */
    VEC za_Hardware                 /* -114 */
    ENDLIB
    CF  za_AllocAudio, c_AllocAudio, 2, %a1, %a2
    CF  za_FreeAudio, c_FreeAudio, 1, %a2
    CF  za_Disable, c_Disable, 0
    CF  za_Enable, c_Enable, 0
    CF  za_Start, c_Start, 2, %d0, %a2
    CF  za_Stop, c_Stop, 2, %d0, %a2
    CF  za_GetAttr, c_GetAttr, 3, %d0, %d1, %d2
    CF  za_soft, c_soft, 1, %a1
za_Update:
za_Hardware:
    moveq   #0,%d0
    rts
za_Unknown:
    moveq   #-1,%d0                 /* AHIS_UNKNOWN */
    rts
/* za_hook(hook, object, message): a struct Hook called; d2-d7 and a2-a6 are kept whatever it does */
    .globl  za_hook
za_hook:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    movem.l 48(%sp),%a0/%a2/%a3
    move.l  %a3,%a1
    move.l  8(%a0),%a3              /* h_Entry */
    jsr     (%a3)
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
/* za_timer(function, AudioCtrl): PreTimer or PostTimer, its argument in a2 */
    .globl  za_timer
za_timer:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    movem.l 48(%sp),%a0/%a2
    jsr     (%a0)
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
