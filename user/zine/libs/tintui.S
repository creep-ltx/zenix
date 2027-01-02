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
