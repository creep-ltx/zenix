/* SPDX-License-Identifier: GPL-2.0-only */
/* Entry of a program that takes its library from a shared one (ZEXL, DESIGN D72, docs/d72-zenith-kit.md 2.3): the
 * ZEXL header (filled in by tools/mkzexe.py) with the library's path, then the start: the kernel has bound the
 * program's imports and set a5 to the library's data part; the stack holds argc and argv. The library's _zlstart(main,
 * argc, argv) sets _zargv, calls main and _zexit. Built with -DZL_PATH="..." (the library's file, under /lib/) and
 * -include of tools/mklib.py's NAME-abi.h: the word after the code names the library's newest interface version mark
 * (an import like any other: an older library without it refuses the program, "library too old"; D72 2.5). */
    .section .text.start
    .globl  _start
_start:
    bra.w   _entry
    .ascii  "ZEXL"
    .long   0, 0, 0, 0, 0, 0            /* image_size, mem_size, nreloc, reloc_off, stack_size, nimp */
1:  .ascii  ZL_PATH
    .space  24 - (. - 1b)               /* the path, 0-padded to 24 bytes (at most 23 characters) */
_entry:
#ifdef ZENIX_FPU
    /* DESIGN D105 (docs/d105-fpu.md 5.3, 8.2): an FPU build: the kernel keeps this process's FPU state (fpu(FPU_ON),
     * system call 104) before any FPU instruction; then every operation rounded to double, round to nearest, no traps
     * (FENV_FPCR_DFL). Refused: "PROG: this build needs an FPU (REASON)" on the error stream, exit status 126. */
    moveq   #104,%d0
    moveq   #1,%d1                      /* FPU_ON */
    moveq   #0,%d2
    moveq   #0,%d3
    trap    #0
    tst.l   %d0
    bmi.s   9f
    fmove.l #0x80,%fpcr
#endif
    move.l  #main,-(%sp)
    jsr     _zlstart                    /* never returns */
2:  bra.s   2b
#ifdef ZENIX_FPU
9:  neg.l   %d0
    lea     fpu_nodev,%a3
    cmp.l   #19,%d0                     /* ENODEV */
    beq.s   1f
    lea     fpu_nosp,%a3
    cmp.l   #11,%d0                     /* EAGAIN */
    beq.s   1f
    lea     fpu_old,%a3
    cmp.l   #38,%d0                     /* ENOSYS */
    beq.s   1f
    lea     fpu_nomem,%a3
1:  move.l  4(%sp),%a0                  /* argv */
    move.l  (%a0),%a2                   /* argv[0] */
    bsr.s   fpu_puts
    lea     fpu_msg,%a2
    bsr.s   fpu_puts
    move.l  %a3,%a2
    bsr.s   fpu_puts
    lea     fpu_end,%a2
    bsr.s   fpu_puts
    moveq   #1,%d0                      /* exit */
    moveq   #126,%d1
    moveq   #0,%d2
    trap    #0
3:  bra.s   3b
fpu_puts:                               /* a2: a string to the error stream */
    move.l  %a2,%a0
4:  tst.b   (%a0)+
    bne.s   4b
    move.l  %a0,%d3
    sub.l   %a2,%d3
    subq.l  #1,%d3
    moveq   #2,%d0                      /* write(2, a2, d3) */
    moveq   #2,%d1
    move.l  %a2,%d2
    trap    #0
    rts
    .section .rodata                    /* (the words below are no code: mkzexe's a5 check reads .text) */
fpu_msg:   .asciz ": this build needs an FPU ("
fpu_nodev: .asciz "this machine has none"
fpu_nosp:  .asciz "its FPSP part is not loaded"
fpu_old:   .asciz "the kernel is too old"
fpu_nomem: .asciz "out of memory"
fpu_end:   .asciz ")\n"
    .even
    .previous
#endif
_zl_abi_ref:                            /* (a label of its own: mkzexe's a5 check does not read this word as code; D73:
                                         * __zl_abi_2's slot disassembles as "asrw %a5@") */
    .long   ZL_ABI                      /* (never read: its import is the check) */
