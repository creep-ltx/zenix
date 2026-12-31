/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D105 step 2 (docs/d105-fpu.md 5.5, 5.6, 6): the 68060's FPSP part, /lib/fpu/fpsp060.kmod: Motorola's M68060
 * Software Package's floating-point module (user/zine/msp/060/fpsp.sa, unchanged, under Motorola's licence in
 * msp/060/README) with the kernel's call-outs, as its fpsp.doc describes them. The integer module is not here: Zenix's
 * programs have no 64-bit MULU.L, and ZINE's guests do those themselves (user/zine/g060.c). */
#include "fpsp.h"
    FPSP_HEAD

    .macro ST name, off
    STUB    \name, (fp_top + 0x80 + \off)
    .endm
    ST      s_fline, 0x30
    ST      s_snan, 0x00
    ST      s_operr, 0x08
    ST      s_ovfl, 0x10
    ST      s_unfl, 0x18
    ST      s_dz, 0x20
    ST      s_inex, 0x28
    ST      s_unsupp, 0x38
    ST      s_effadd, 0x40
    FPSP_EXITS

/* an exception the program enabled in FPCR, after the package's IEEE handling: taken off the FPU's state (the frame's
 * status made an idle one's, as the package's sample call-outs do), then a fault */
r_fpex:
    fsave   -(%sp)
    move.w  #0x6000,2(%sp)
    frestore (%sp)+
    bra.w   st_exc
r_bsun:
    fmove.l %fpsr,-(%sp)
    andi.b  #0xFE,(%sp)
    fmove.l (%sp)+,%fpsr
    bra.w   st_exc
r_fpu_disabled:                         /* (the owner's FPU is on, 5.2; if not: on, the instruction again) */
    movem.l %d0-%d1/%a0-%a1,-(%sp)
    clr.l   -(%sp)
    jsr     fpu_dfp
    addq.l  #4,%sp
    movem.l (%sp)+,%d0-%d1/%a0-%a1
    move.l  0xC(%sp),2(%sp)             /* the frame's "current PC" */
    rte
r_access:                               /* a memory call-out failed: the package made an access error's frame, the
                                         * address registers as before the instruction */
    movem.l %d0-%d1/%a0-%a1,-(%sp)
    bsr.l   fsp_said
    movem.l (%sp)+,%d0-%d1/%a0-%a1
    bra.w   st_exc

/* memory: a0/a1 the addresses, d0 the count or the data; d1 0, or not 0: failed. Every other register is kept */
    .macro COPY wr
    movem.l %d0/%a0-%a1,-(%sp)
    pea     \wr
    move.l  %d0,-(%sp)
    .if \wr
    move.l  %a1,-(%sp)
    move.l  %a0,-(%sp)
    .else
    move.l  %a0,-(%sp)
    move.l  %a1,-(%sp)
    .endif
    bsr.l   fsp_copy
    move.l  %d0,%d1
    lea     16(%sp),%sp
    movem.l (%sp)+,%d0/%a0-%a1
    rts
    .endm
m_read:                                 /* a0 the program's, a1 the kernel's */
    COPY    0
m_write:                                /* a0 the kernel's, a1 the program's */
    COPY    1
    .macro RD n                         /* n bytes at a0 into d0 (its upper part 0) */
    move.l  %a1,-(%sp)
    clr.l   -(%sp)
    lea     4-\n(%sp),%a1
    moveq   #\n,%d0
    bsr.w   m_read
    move.l  (%sp)+,%d0
    move.l  (%sp)+,%a1
    rts
    .endm
    .macro WR n                         /* d0's low n bytes to a0 */
    movem.l %a0-%a1,-(%sp)
    move.l  %d0,-(%sp)
    move.l  %a0,%a1
    lea     4-\n(%sp),%a0
    moveq   #\n,%d0
    bsr.w   m_write
    move.l  (%sp)+,%d0
    movem.l (%sp)+,%a0-%a1
    rts
    .endm
m_rb:
    RD      1
m_rw:
    RD      2
m_rl:
    RD      4
m_wb:
    WR      1
m_ww:
    WR      2
m_wl:
    WR      4

/* the call-out section, then the package (fpsp.doc: "68060FPSP call-outs"): one section, the offsets differences in it */
    .balign 4
fp_top:
    .long   r_bsun - fp_top, r_fpex - fp_top, r_fpex - fp_top, r_fpex - fp_top     /* bsun snan operr ovfl */
    .long   r_fpex - fp_top, r_fpex - fp_top, r_fpex - fp_top, st_exc - fp_top     /* unfl dz inex fline */
    .long   r_fpu_disabled - fp_top, st_exc - fp_top, st_exc - fp_top, r_access - fp_top   /* (FTRAPcc, a trace: the
                                         * package made the frame of vector 7, 9) */
    .long   st_done - fp_top, 0, 0, 0
    .long   m_read - fp_top, m_read - fp_top, m_write - fp_top, m_rw - fp_top
    .long   m_rl - fp_top, m_rb - fp_top, m_rw - fp_top, m_rl - fp_top
    .long   m_wb - fp_top, m_ww - fp_top, m_wl - fp_top, 0
    .long   0, 0, 0, 0
#include "../user/zine/msp/060/fpsp.sa"

    .section .rodata
    .balign 4
    .globl  fsp_info
fsp_info:                               /* struct fspinfo: the count, then the vectors and their entries */
    .long   fsp_count, 9
    .long   11, s_fline, 49, s_inex, 50, s_dz, 51, s_unfl, 52, s_operr, 53, s_ovfl, 54, s_snan
    .long   55, s_unsupp, 60, s_effadd
