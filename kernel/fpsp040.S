/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D105 step 2 (docs/d105-fpu.md 5.5, 5.6, 6): the 68040's FPSP part, /lib/fpu/fpsp040.kmod: Motorola's M68040
 * Floating Point Software Package (user/zine/msp/040, the GNU assembler form the Linux kernel carries, unchanged, under
 * Motorola's licence in msp/040/README) with the kernel's call-outs in place of the package's sample skeleton. What
 * they do with the FPU's state (its E1 and E3 flags, the 68040's inexact bug) is as in ZINE's (user/zine/zsp040.S). */
#include "fpsp.h"
#include "../user/zine/msp/040/fpsp.h"
    FPSP_HEAD

    STUB    s_fline, fpsp_fline, 1
    STUB    s_unsupp, fpsp_unsupp, 1
    STUB    s_bsun, fpsp_bsun, 1
    STUB    s_inex, z_inex, 1
    STUB    s_dz, z_dz, 1
    STUB    s_unfl, fpsp_unfl, 1
    STUB    s_operr, fpsp_operr, 1
    STUB    s_ovfl, fpsp_ovfl, 1
    STUB    s_snan, fpsp_snan, 1
    FPSP_EXITS

/* the exception taken off the FPU's state, then a fault: a program that enabled an FP exception in FPCR has no handler
 * for it (D16) */
.macro E1ONLY
    link    %a6,#-LOCAL_SIZE
    fsave   -(%sp)
    bclrb   #E1,E_BYTE(%a6)
    frestore (%sp)+
    unlk    %a6
.endm
.macro E3E1
    link    %a6,#-LOCAL_SIZE
    fsave   -(%sp)
    bclrb   #E3,E_BYTE(%a6)
    bnes    1f
    bclrb   #E1,E_BYTE(%a6)
1:  frestore (%sp)+
    unlk    %a6
.endm

    .globl  real_dz, real_inex, real_ovfl, real_unfl, real_snan, real_operr, real_bsun, real_fline, real_trace
    .globl  fpsp_done, fpsp_fmt_error, mem_read, mem_write
z_dz:
real_dz:
    E1ONLY
    bra.l   st_exc
real_snan:
real_operr:
    E1ONLY
    bra.l   st_exc
real_ovfl:
real_unfl:
    E3E1
    bra.l   st_exc
real_bsun:
    link    %a6,#-LOCAL_SIZE
    fsave   -(%sp)
    bclrb   #E1,E_BYTE(%a6)
    fmovel  %fpsr,-(%sp)
    bclrb   #nan_bit,(%sp)
    fmovel  (%sp)+,%fpsr
    frestore (%sp)+
    unlk    %a6
    bra.l   st_exc

/* inexact: on the original 68040 mask set (frame version $40) an inexact may stand for an SNAN, overflow or
 * underflow taken with it (bug 1232): those go to their own handlers first */
z_inex:
    link    %a6,#-LOCAL_SIZE
    fsave   -(%sp)
    cmpib   #VER_40,(%sp)
    bnes    2f
    fmovel  %fpsr,-(%sp)
    btstb   #E1,E_BYTE(%a6)
    beqs    1f
    btstb   #snan_bit,2(%sp)
    beqs    3f
    addql   #4,%sp
    frestore (%sp)+
    unlk    %a6
    jmp     fpsp_snan
3:  btstb   #ovfl_bit,2(%sp)
    beqs    4f
    addql   #4,%sp
    frestore (%sp)+
    unlk    %a6
    jmp     fpsp_ovfl
4:  btstb   #unfl_bit,2(%sp)
    beqs    1f
    addql   #4,%sp
    frestore (%sp)+
    unlk    %a6
    jmp     fpsp_unfl
1:  addql   #4,%sp
    frestore (%sp)+
    unlk    %a6
real_inex:
    link    %a6,#-LOCAL_SIZE
    fsave   -(%sp)
2:  bclrb   #E3,E_BYTE(%a6)
    beqs    5f
    moveml  %d0/%d1,USER_DA(%a6)
    bfextu  CMDREG1B(%a6){#6:#3},%d0    /* the destination register: its dirty bit cleared */
    bclrb   %d0,FPR_DIRTY_BITS(%a6)
    bsrl    b1238_fix
    moveml  USER_DA(%a6),%d0/%d1
    bras    6f
5:  bclrb   #E1,E_BYTE(%a6)
6:  frestore (%sp)+
    unlk    %a6
    bra.l   st_exc

real_fline:                             /* an F-line that is no FPU instruction */
real_trace:
    bra.l   st_exc
/* an FPU state frame the package does not know (a program whose first FPU instruction is one it lacks: a null frame).
 * It comes here with its own frame still on the stack: back to the CPU's, or exc_common would read the program's d0 as
 * the frame's format */
fpsp_fmt_error:
    movem.l fsp_regs,%d0-%d7/%a0-%a6
    move.l  fsp_regs+60,%sp
    bra.l   st_exc
fpsp_done:
    bra.l   st_done

/* a0 source, a1 destination, d0 bytes (more than 0). The package has no answer for "failed": f_fail unwinds */
mem_read:
    move.l  %d1,-(%sp)
    pea     0
    move.l  %d0,-(%sp)
    move.l  %a0,-(%sp)
    move.l  %a1,-(%sp)
    bra.s   1f
mem_write:
    move.l  %d1,-(%sp)
    pea     1
    move.l  %d0,-(%sp)
    move.l  %a1,-(%sp)
    move.l  %a0,-(%sp)
1:  bsr.l   fsp_copy
    tst.l   %d0
    bne.s   f_fail
    lea     16(%sp),%sp
    move.l  (%sp)+,%d1
    rts

/* the operand (4(sp) its address, 12(sp) a write) is outside the program's memory: back to the stack and the registers
 * the CPU's frame came with, the FPU's pending state dropped, and that frame made an access error's (format 7: the
 * SSW's direction, the address), so the kernel says what every such fault says. The FPU's registers are not the
 * program's any more: a guest's handler must not go on, so for one the access is said to be a locked one, which it
 * never takes (signal.c guest_access) */
f_fail:
    move.l  4(%sp),%d2
    move.w  #0x0100,%d3                 /* SSW: RW, a read */
    tst.l   12(%sp)
    beq.s   1f
    clr.w   %d3
1:  move.l  fsp_regs+60,%a2             /* the CPU's frame */
    fsave   -(%sp)
    bsr.l   fsp_said
    tst.l   %d0
    beq.s   2f
    move.w  #0x0200,%d3
2:
    move.w  (%a2),%d4                   /* its SR and PC */
    move.l  2(%a2),%d5
    move.w  6(%a2),%d6
    lsr.w   #8,%d6
    lsr.w   #4,%d6                      /* its format: 0 and 1 8 bytes, 2 and 3 12, 4 16 */
    addq.l  #8,%a2
    cmp.w   #2,%d6
    bcs.s   3f
    addq.l  #4,%a2
    cmp.w   #4,%d6
    bcs.s   3f
    addq.l  #4,%a2
3:  move.l  %a2,%sp
    moveq   #8,%d0
4:  clr.l   -(%sp)                      /* the write-backs' data and the push's: none (36 bytes) */
    dbf     %d0,4b
    move.l  %d2,-(%sp)                  /* the address */
    clr.l   -(%sp)                      /* write-backs 1 and 2: none */
    clr.w   -(%sp)                      /* write-back 3 */
    move.w  %d3,-(%sp)
    move.l  %d2,-(%sp)                  /* the effective address */
    move.w  #0x7008,-(%sp)
    move.l  %d5,-(%sp)
    move.w  %d4,-(%sp)
    movem.l fsp_regs,%d0-%d7/%a0-%a6
    bra.l   st_exc

    .section .bss
    .balign 4
fsp_regs: .space 64                     /* d0-a6 and the supervisor stack at the last entry (no switch inside it) */

    .section .rodata
    .balign 4
    .globl  fsp_info
fsp_info:                               /* struct fspinfo: the count, then the vectors and their entries */
    .long   fsp_count, 9
    .long   11, s_fline, 48, s_bsun, 49, s_inex, 50, s_dz, 51, s_unfl, 52, s_operr, 53, s_ovfl, 54, s_snan
    .long   55, s_unsupp
