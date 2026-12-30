/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's own Amiga libraries, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 14.4): the start of
 * each one's single code hunk. LIBRARY name, version, revision, idstring, then VEC lines (a function's stub, or 0: a
 * call not written yet, which the runtime turns into its stop line) and ENDLIB. The library's C code (freestanding: only
 * exec and dos through their bases, zl_call) gets ExecBase and DOSBase in zl_sys and zl_dos at its initialisation.
 * A setup function (C, no arguments) runs last in the initialisation, when one is named; size: the base's bytes, cleared.
 * The RomTag, the auto-init table and Open/Close/Expunge as the RKRM Libraries ("Exec Libraries") describe them. */
#include "../zcf.i"
.macro LIBRARY name, ver, rev, id, setup, size=34 + 2
    .section .text.start,"ax"
    .globl  _start
_start:
    moveq   #-1,%d0                 /* run as a program: nothing */
    rts
zl_romtag:
    .word   0x4AFC                  /* RTC_MATCHWORD */
    .long   zl_romtag
    .long   zl_endskip
    .byte   0x80                    /* RTF_AUTOINIT */
    .byte   \ver
    .byte   9                       /* NT_LIBRARY */
    .byte   0
    .long   zl_name
    .long   zl_id
    .long   zl_inittab
zl_endskip:
zl_name: .asciz "\name"
zl_id:   .asciz "\id"
    .even
zl_inittab:
    .long   \size                  /* struct Library, and a word (or more: rexxsyslib's own fields) */
    .long   zl_vectors
    .long   0
    .long   zl_init
/* init(base d0, seglist a0, ExecBase a6): the Library's fields, the bases kept, dos opened */
zl_init:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  %d0,%a5
    move.b  #9,8(%a5)               /* ln_Type NT_LIBRARY */
    move.l  #zl_name,10(%a5)        /* ln_Name */
    move.b  #6,14(%a5)              /* lib_Flags: LIBF_SUMUSED | LIBF_CHANGED */
    move.w  #\ver,20(%a5)
    move.w  #\rev,22(%a5)
    move.l  #zl_id,24(%a5)
    move.l  %a0,zl_seglist
    move.l  %a6,zl_sys
    move.l  %a5,zl_base
    lea     zl_dosname(%pc),%a1
    moveq   #36,%d0
    jsr     -552(%a6)               /* OpenLibrary */
    move.l  %d0,zl_dos
    .ifnb \setup
    jsr     \setup
    .endif
    move.l  %a5,%d0
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
zl_dosname: .asciz "dos.library"
    .even
zl_open:
    addq.w  #1,32(%a6)              /* lib_OpenCnt */
    bclr    #3,14(%a6)              /* LIBF_DELEXP */
    move.l  %a6,%d0
    rts
zl_close:
    subq.w  #1,32(%a6)
    moveq   #0,%d0                  /* never expunged while the guest runs (14.4) */
    rts
zl_null:
    moveq   #0,%d0
    rts
    .data
    .globl  zl_sys, zl_dos, zl_base
zl_sys:     .long 0
zl_dos:     .long 0
zl_base:    .long 0
zl_seglist: .long 0
    .section .text.start,"ax"
zl_vectors:
    .long   zl_open, zl_close, zl_null, zl_null
.endm
.macro VEC fn
    .long   \fn
.endm
.macro ENDLIB
    .long   -1
    .text
/* zl_call(base, lvo, r): d0-d7/a0-a5 from r[14], a6 the base, the vector called; d0 back */
    .globl  zl_call
zl_call:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  56(%sp),%a1             /* r */
    move.l  48(%sp),%a6             /* base */
    move.l  52(%sp),%d0             /* lvo (negative) */
    lea     0(%a6,%d0.l),%a0
    pea     1f(%pc)
    move.l  %a0,-(%sp)
    movem.l (%a1),%d0-%d7/%a0-%a5
    rts
1:  movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
.endm
