/* SPDX-License-Identifier: GPL-2.0-only */
/* a local common symbol (what gcc 16 writes for an uninitialised static) and a quoted macro argument */
.macro STR id
    .asciz "\id"
.endm
    .text
    STR "zscreen 40.1 (8.12.2026) a, b"
    move.b  (said),%d0
    move.l  (cols),%d1
    .local  said
    .comm   said,1,1
    .local  cols
    .comm   cols,392,2
    .local  big
    .comm   big,6,8
    .bss
    .lcomm  after,4
