/* SPDX-License-Identifier: GPL-2.0-only */
/* gfakemui (DESIGN D57, docs/d57-zine-guest.md 16.3, 16.10): a library named muimaster.library, version 1, whose Open
 * refuses; put in a prefix's SYS:Libs it must be chosen before OpenMUI's (LIBS: the prefix's folder first). Not MUI,
 * nothing of MUI in it: only the order is tested. */
    .text
    .globl  _start
_start:
    moveq   #-1,%d0
    rts
rt: .word   0x4AFC                  /* RTC_MATCHWORD */
    .long   rt
    .long   rtend
    .byte   0x80, 1, 9, 0           /* RTF_AUTOINIT, version 1, NT_LIBRARY */
    .long   name
    .long   id
    .long   inittab
rtend:
name: .asciz "muimaster.library"
id:   .asciz "muimaster 1.0 (a test library of guest mode's LIBS: order)"
    .even
inittab:
    .long   36, vecs, 0, init
vecs:
    .long   refuse, refuse, refuse, refuse, -1
init:                               /* (base d0): its name and version */
    move.l  %d0,%a0
    move.b  #9,8(%a0)
    move.l  #name,10(%a0)
    move.w  #1,20(%a0)
    rts
refuse:
    moveq   #0,%d0
    rts
