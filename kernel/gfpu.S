/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D57 K3 (docs/d57-zine-guest.md 12.3): a guest's FPU state across Zenix's task switches, eager: saved and the
 * FPU reset when a guest leaves the CPU, restored when it comes back, so no other process sees or changes it. ZINE's
 * own task switch's way (d29 16.16): FSAVE first (it takes no pending exception and leaves the FPU idle), the
 * registers only when the frame is not null (its first byte; the 68060's format byte at 2); restored in the other
 * order. A 68060 whose FPU is still off in its PCR (DFP) is not touched. Area (GFPU_BYTES): 0 kept flag, 2
 * FPCR/FPSR/FPIAR, 14 FP0-FP7, 112 the frame. Assembled for the 68881 (the kernel itself is soft-float). */
    .text
    .globl  gfpu_save, gfpu_restore, gfpu_reset, gfpu_060
gfpu_save:
    move.l  4(%sp),%a0
    tst.b   gfpu_060
    beq.s   1f
    .long   0x4E7A0808              /* movec pcr,d0 */
    btst    #1,%d0
    beq.s   1f
    clr.w   (%a0)                   /* off: nothing in it */
    clr.l   112(%a0)
    clr.l   116(%a0)
    clr.l   120(%a0)
    rts
1:  fsave   112(%a0)
    tst.b   gfpu_060
    beq.s   2f
    tst.b   114(%a0)
    bra.s   3f
2:  tst.b   112(%a0)
3:  beq.s   4f
    fmovem.x %fp0-%fp7,14(%a0)
    fmovem.l %fpcr/%fpsr/%fpiar,2(%a0)
    move.w  #1,(%a0)
    bra.s   gfpu_null
4:  clr.w   (%a0)
gfpu_reset:
    tst.b   gfpu_060
    beq.s   gfpu_null
    .long   0x4E7A0808              /* movec pcr,d0 */
    btst    #1,%d0
    bne.s   5f
gfpu_null:                          /* a null frame restored: the FPU as after a reset */
    clr.l   -(%sp)
    clr.l   -(%sp)
    clr.l   -(%sp)
    frestore (%sp)
    lea     12(%sp),%sp
5:  rts
gfpu_restore:
    move.l  4(%sp),%a0
    tst.b   gfpu_060
    beq.s   1f
    .long   0x4E7A0808              /* movec pcr,d0 */
    btst    #1,%d0
    bne.s   2f
1:  tst.w   (%a0)
    beq.s   3f
    fmovem.l 2(%a0),%fpcr/%fpsr/%fpiar
    fmovem.x 14(%a0),%fp0-%fp7
3:  frestore 112(%a0)
2:  rts

/* a full 68060's FPU on (its PCR's DFP bit, set at reset, cleared): K3's save and restore act from then on */
    .globl  gfpu_on060
gfpu_on060:
    .long   0x4E7A0808              /* movec pcr,d0 */
    bclr    #1,%d0
    .long   0x4E7B0808              /* movec d0,pcr */
    rts

    .data
gfpu_060: .byte 0
    .even
