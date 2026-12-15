/* SPDX-License-Identifier: GPL-2.0-only */
/* setjmp and longjmp for zenith-lua (DESIGN D74 5): the C library's (picolibc's machine/m68k/setjmp.S) save d2-d7 and
 * a2-a6, a5 among them; a program bound to the kit's library may not name a5 (it is the library's and never changes,
 * so there is nothing to save). The same jmp_buf layout (a6 at 60, a5's word at 56 left alone), linked ahead of
 * libc-zl.a so its setjmp is not pulled in. Lua's errors are longjmps (LUAI_THROW). */
    .text
    .globl  setjmp
    .type   setjmp, @function
setjmp:
    move.l  4(%sp),%a0
    move.l  (%sp),12(%a0)
    move.l  %sp,8(%a0)
    movem.l %d2-%d7/%a2-%a4,20(%a0)
    move.l  %fp,60(%a0)
    moveq   #0,%d0
    rts
    .size   setjmp, . - setjmp
    .globl  longjmp
    .type   longjmp, @function
longjmp:
    move.l  4(%sp),%a0
    move.l  8(%sp),%d0
    bne.s   1f
    moveq   #1,%d0
1:  movem.l 20(%a0),%d2-%d7/%a2-%a4
    move.l  60(%a0),%fp
    move.l  8(%a0),%sp
    move.l  12(%a0),(%sp)
    rts
    .size   longjmp, . - longjmp
