/* SPDX-License-Identifier: GPL-2.0-only */
/* clipboard.device's start and vectors (DESIGN D57, docs/d57-zine-guest.md 17.6): a device's Open, Close, Expunge and
 * the reserved slot as the libraries have them (zlib.i; OpenDevice in the runtime puts io_Device and io_Unit in
 * first), then BeginIO and AbortIO */
#include "zlib.i"
    LIBRARY clipboard.device, 40, 1, "clipboard 40.1 (8.12.2026) Zenix guest"
    VEC cb_BeginIO                  /* -30 */
    VEC cb_AbortIO                  /* -36 */
    ENDLIB
    CF  cb_BeginIO, c_CbBeginIO, 1, %a1
    CF  cb_AbortIO, c_CbAbortIO, 1, %a1
/* u32 cb_hookcall(hook, object, message): a change hook (h_Entry at 8): a0 the hook, a2 the object, a1 the message */
    .globl  cb_hookcall
cb_hookcall:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  48(%sp),%a0
    move.l  52(%sp),%a2
    move.l  56(%sp),%a1
    move.l  8(%a0),%a3
    jsr     (%a3)
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
