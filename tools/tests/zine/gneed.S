/* SPDX-License-Identifier: GPL-2.0-only */
/* gneed (docs/d57-zine-guest.md 23.26): started as the Workbench starts a tool; asks for a library nobody has and
 * ends without a window, as an Amiga program does then: the runtime's last line must name the library. In between, what
 * must not hide it (24): a library found at the second try, a key file
 * asked for as a library, and a screen call that opens no screen. Started with a
 * file, it looks for NoAssign:passwd instead (26.3): the last line names the assign. With two, it asks for a version of
 * iffparse.library nobody has; with three, it opens a window first, asks for the library then and closes it at once (28). */
#include "gt.i"
    .text
    move.l  4.w,%a6
    move.l  276(%a6),%a2                /* ThisTask */
    lea     92(%a2),%a0                 /* pr_MsgPort */
    jsr     -384(%a6)                   /* WaitPort */
    lea     92(%a2),%a0
    jsr     -372(%a6)                   /* GetMsg: the WBStartup */
    move.l  %d0,%a2
    moveq   #1,%d0
    cmp.l   28(%a2),%d0                 /* sm_NumArgs */
    bne     6f
    lea     lname(%pc),%a1
    moveq   #37,%d0
    jsr     LVO_OpenLibrary(%a6)
    lea     vname(%pc),%a1              /* too old ... */
    moveq   #99,%d0
    jsr     LVO_OpenLibrary(%a6)
    lea     vname(%pc),%a1              /* ... but this one does */
    moveq   #37,%d0
    jsr     LVO_OpenLibrary(%a6)
    tst.l   %d0
    beq     5f
    move.l  %d0,%a1
    jsr     LVO_CloseLibrary(%a6)
    lea     kname(%pc),%a1              /* a key file asked for as a library: zine add would not take it */
    moveq   #0,%d0
    jsr     LVO_OpenLibrary(%a6)
    lea     iname(%pc),%a1
    moveq   #37,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,%a6
    sub.l   %a0,%a0
    jsr     -66(%a6)                    /* CloseScreen(0): zscreen.library is loaded */
    move.l  4.w,%a6
    bra     5f
6:  moveq   #3,%d0
    cmp.l   28(%a2),%d0
    blt.s   7f
    bne.s   8f
    lea     vname(%pc),%a1
    moveq   #99,%d0
    jsr     LVO_OpenLibrary(%a6)
    bra     5f
7:  lea     iname(%pc),%a1
    moveq   #37,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,%a6
    lea     nw(%pc),%a0
    jsr     -204(%a6)                   /* OpenWindow */
    move.l  %d0,%d4
    move.l  %a6,%d5
    move.l  4.w,%a6
    lea     lname(%pc),%a1
    moveq   #37,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d5,%a6
    move.l  %d4,%a0
    jsr     -72(%a6)                    /* CloseWindow */
    move.l  4.w,%a6
    bra     5f
8:
    lea     dname(%pc),%a1
    moveq   #0,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,%a6
    move.l  #pname,%d1
    moveq   #-2,%d2
    jsr     LVO_Lock(%a6)
    move.l  %d0,%d1
    jsr     LVO_UnLock(%a6)             /* (0 is fine) */
    move.l  4.w,%a6
5:
    jsr     -132(%a6)                   /* Forbid */
    move.l  %a2,%a1
    jsr     -378(%a6)                   /* ReplyMsg */
    moveq   #0,%d0
    rts
nw:     .word   40, 40, 200, 60         /* struct NewWindow */
        .byte   -1, -1
        .long   0, 0x1006, 0, 0, 0, 0, 0
        .word   0, 0, 0, 0, 1           /* WBENCHSCREEN */
vname:  .asciz "iffparse.library"
kname:  .asciz "s:gneed.key"
lname:  .asciz "nosuch.library"
iname:  .asciz "intuition.library"
dname:  .asciz "dos.library"
pname:  .asciz "NoAssign:passwd"
