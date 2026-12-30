/* SPDX-License-Identifier: GPL-2.0-only */
/* gpeek (DESIGN D57 12.7, 23.47): reads memory that is not its own: 60 pages of fast RAM and of nothing, zeros every
 * one (else it ends with 20); writes at the last addresses of all, where no Amiga has anything, are dropped (29.4); then on and on: with memory protection the guest ends (139) at the 65th page */
    .text
    move.l  0x4,%a6
    moveq   #60-1,%d2
    sub.l   %a0,%a0                 /* a pointer of 0 less a few bytes */
    clr.b   -1(%a0)
    move.l  #0x12345678,-88(%a0)
    move.w  %d2,-4(%a0)
    lea     0x57000010,%a0
1:  tst.l   (%a0)
    bne.s   9f
    lea     0x1000(%a0),%a0
    dbf     %d2,1b
    tst.l   0x08000010
    bne.s   9f
    move.w  #400,%d2
2:  tst.l   (%a0)
    lea     0x1000(%a0),%a0
    dbf     %d2,2b
    moveq   #10,%d0
    rts
9:  moveq   #20,%d0
    rts
