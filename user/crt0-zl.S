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
    /* DESIGN D105 (docs/d105-fpu.md 5.3, 8.2): an FPU build: every operation rounded to double, round to nearest, no
     * traps (FENV_FPCR_DFL), before any of the program's code runs */
    fmove.l #0x80,%fpcr
#endif
    move.l  #main,-(%sp)
    jsr     _zlstart                    /* never returns */
2:  bra.s   2b
_zl_abi_ref:                            /* (a label of its own: mkzexe's a5 check does not read this word as code; D73:
                                         * __zl_abi_2's slot disassembles as "asrw %a5@") */
    .long   ZL_ABI                      /* (never read: its import is the check) */
