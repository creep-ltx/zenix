/* SPDX-License-Identifier: GPL-2.0-only */
/* console.device's start and vectors for the guest runtime (DESIGN D57, docs/d57-zine-guest.md 22.9): as clipboard.S's,
 * with the console's own calls after AbortIO, and the runtime's private event call */
#include "zlib.i"
    LIBRARY console.device, 40, 2, "console 40.2 (27.12.2026) Zenix guest"
    VEC cn_BeginIO                  /* -30 */
    VEC cn_AbortIO                  /* -36 */
    VEC cn_InputHandler             /* -42 CDInputHandler: nothing taken */
    VEC cn_RawKeyConvert            /* -48 */
    VEC cn_Event                    /* -54 private: the runtime's (gtimer.c) */
    VEC cn_Unit                     /* -60 private: ... a unit opened (d0 1) or closed (0) */
    ENDLIB
    CF  cn_BeginIO, c_CnBeginIO, 1, %a1
    CF  cn_AbortIO, c_CnAbortIO, 1, %a1
    CF  cn_RawKeyConvert, c_CnRawKeyConvert, 4, %a0, %a1, %d1, %a2
    CF  cn_Event, c_CnEvent, 1, %a1
    CF  cn_Unit, c_CnUnit, 2, %d0, %a1
cn_InputHandler:
    move.l  %a0,%d0
    rts
