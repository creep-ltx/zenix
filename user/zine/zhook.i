/* SPDX-License-Identifier: GPL-2.0-only */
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
