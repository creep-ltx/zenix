/* SPDX-License-Identifier: GPL-2.0-only */
/* gpoke (DESIGN D57 12.7): writes the custom chips' COP1LCH (D57 22.14: a colour would be dropped). With memory protection the guest ends (139) */
    .text
    move.w  #0x0000,0xDFF080
    moveq   #0,%d0
    rts
