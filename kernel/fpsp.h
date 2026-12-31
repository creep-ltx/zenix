/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D105 step 2 (docs/d105-fpu.md 5.5, 5.6, 6): what fpsp040.S and fpsp060.S share (assembler): the part's header,
 * the entries the CPU's vectors point at, the ways out into the kernel. A jump to a kernel symbol is absolute (jmp):
 * tools/mkkmod.py refuses a PC-relative one. */
    .macro FPSP_HEAD                    /* the ZEXE header (tools/mkkmod.py fills the sizes): the entry at offset 0 */
    .section .text.start,"ax"
    bra.w   fpspmod_entry
    .long   0x5A455845
    .space  24
    .globl  fpspmod_entry
fpspmod_entry:
    move.l  #fsp_info,%d0               /* (the loader's question: what is in it) */
    rts
    .text
    .endm

/* an entry of the CPU's vector table: the package only ever runs for user code of the process whose registers the FPU
 * holds; everything else (the kernel's own fault, a stray) goes where it went before the part was loaded. ALL (the
 * 68040): the registers and the stack pointer kept, to unwind to (fpsp040.S f_fail) */
    .macro STUB name, target, all=0
\name:
    btst    #5,(%sp)                    /* the stacked SR's S bit */
    bne.w   st_exc
    move.l  %a0,-(%sp)
    move.l  current,%a0
    cmp.l   fpu_owner,%a0
    move.l  (%sp)+,%a0                  /* (MOVEA: the flags stay) */
    bne.w   st_exc
    addq.l  #1,fsp_count
    .if \all
    movem.l %d0-%d7/%a0-%a7,fsp_regs
    .endif
    bra.l   \target
    .endm

/* the ways out: st_exc a fault, the kernel's own handler on the CPU's frame; st_done back to the program, as from an
 * interrupt that cut it (5.5: a better process, a signal) */
    .macro FPSP_EXITS
st_exc:
    jmp     exc_common
st_done:
    movem.l %d0-%d7/%a0-%a6,-(%sp)
    move.l  %sp,-(%sp)
    bsr.l   fsp_ret
    addq.l  #4,%sp
    movem.l (%sp)+,%d0-%d7/%a0-%a6
    rte
    .endm
