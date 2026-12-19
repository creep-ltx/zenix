/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D57 K3 (docs/d57-zine-guest.md 12.3): a guest's FPU state across Zenix's task switches, eager: saved and the
 * FPU reset when a guest leaves the CPU, restored when it comes back, so no other process sees or changes it. ZINE's
 * own task switch's way (d29 16.16): FSAVE first (it takes no pending exception and leaves the FPU idle), the
 * registers only when the frame is not null (its first byte; the 68060's format byte at 2); restored in the other
 * order. A 68060 whose FPU is still off in its PCR (DFP) is not touched. Area (GFPU_BYTES): 0 kept flag, 2
 * FPCR/FPSR/FPIAR, 14 FP0-FP7, 112 the frame. Assembled for the 68881 (the kernel itself is soft-float). */
    .text
    .globl  gfpu_save, gfpu_restore, gfpu_reset, gfpu_060
    .globl  gfpu_null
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

/* DESIGN D105 (docs/d105-fpu.md 5.1): long fpu_probe(void *buf): after one non-conditional FPU instruction (FPCR 0:
 * FSAVE gives a null frame until one has run), the FPU's FSAVE frame into buf (at most 216 bytes); its first long, or
 * -1 when the FPU instruction traps (no FPU, an LC/EC part, a 68060 with DFP set: cleared first by the caller). Boot
 * only, interrupts masked. */
    .globl  fpu_probe
fpu_probe:
    moveq   #-1,%d0
    lea     1f(%pc),%a0
    jsr     ctrap_on
    move.l  16(%sp),%a1             /* (ctrap_on left 12 bytes over our return address) */
    fmove.l #0,%fpcr
    fsave   (%a1)
    move.l  (%a1),%d0
1:  jmp     ctrap_off

/* D105 5.1: long fpu_fullset(void): 1 if FSIN runs (an FPU with the whole 68881 set in hardware: a 6888x, Emu68's,
 * also when the hardware table that names Emu68 is missing), 0 if it traps (a real 68040/060: Motorola's FPSP
 * needed). Boot only, interrupts masked; the FPU is reset after it (fpu_init). */
    .globl  fpu_fullset
fpu_fullset:
    moveq   #0,%d0
    lea     1f(%pc),%a0
    jsr     ctrap_on
    fmove.l #0,%fp0
    fsin.x  %fp0
    fmove.l %fp0,%d0                /* (0: sin 0) */
    moveq   #1,%d0
1:  jmp     ctrap_off

/* D105 5.7: void fpu_dfp(int set): a full 68060's PCR DFP bit set (FPU instructions trap: line F, format 4) or cleared */
    .globl  fpu_dfp
fpu_dfp:
    .long   0x4E7A0808              /* movec pcr,d0 */
    bclr    #1,%d0
    tst.l   4(%sp)
    beq.s   1f
    bset    #1,%d0
1:  .long   0x4E7B0808              /* movec d0,pcr */
    move.b  7(%sp),dfp_now
    rts

    .data
    .globl  dfp_now
dfp_now:  .byte 0                   /* D105: the 68060's DFP as last written by fpu_dfp */
gfpu_060: .byte 0
    .even
