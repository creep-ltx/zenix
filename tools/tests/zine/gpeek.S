/* SPDX-License-Identifier: GPL-2.0-only */
/* gpeek (DESIGN D57 12.7): reads fast RAM at 0x08000000 (not its own). With memory protection the guest
 * ends (139) */
    .text
    move.l  0x08000000,%d0
    moveq   #0,%d0
    rts
