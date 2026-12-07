/* SPDX-License-Identifier: GPL-2.0-only */
/* gpoke (DESIGN D57 12.7): writes the custom chips' COLOR00. With memory protection the guest ends (139) */
    .text
    move.w  #0x0F00,0xDFF180
    moveq   #0,%d0
    rts
