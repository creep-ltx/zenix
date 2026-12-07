/* SPDX-License-Identifier: GPL-2.0-only */
/* gwin (DESIGN D57 12.8): guest mode's step (a). A window on the public screen (the desktop) with a title, an Amiga
 * frame, text and two boxes; prints "gwin: open W H BORDERTOP", then one line for each IDCMP message: "gwin: key C"
 * (VANILLAKEY; the key s also asks for a bigger window with SizeWindow), "gwin: raw XX" (RAWKEY, hex), "gwin: button XX
 * X Y" (MOUSEBUTTONS), "gwin: newsize W H" (NEWSIZE: the boxes drawn again), and "gwin: close" (CLOSEWINDOW), after
 * which it closes the window and ends 0. */
#include "gt.i"
#define SYS 0
#define DOS 4
#define GFX 8
#define INT 12
#define WIN 16
#define ARGS 20
    .text
start:
    lea     data(%pc),%a4
    move.l  4.w,%a6
    move.l  %a6,SYS(%a4)
    lea     dosname(%pc),%a1
    moveq   #36,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,DOS(%a4)
    lea     gfxname(%pc),%a1
    moveq   #36,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,GFX(%a4)
    lea     intname(%pc),%a1
    moveq   #36,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,INT(%a4)
    beq     fail
    move.l  %d0,%a6
    sub.l   %a0,%a0
    lea     wtags(%pc),%a1
    lea     t_title(%pc),%a2
    move.l  %a2,wtitle-wtags(%a1)
    jsr     LVO_OpenWindowTagList(%a6)
    move.l  %d0,WIN(%a4)
    beq     fail
    bsr     draw
    move.l  WIN(%a4),%a0
    moveq   #0,%d0
    move.w  wd_Width(%a0),%d0
    move.l  %d0,ARGS(%a4)
    move.w  wd_Height(%a0),%d0
    move.l  %d0,ARGS+4(%a4)
    move.b  wd_BorderTop(%a0),%d0
    move.l  %d0,ARGS+8(%a4)
    lea     t_open(%pc),%a0
    bsr     printf
loop:
    move.l  WIN(%a4),%a0
    move.l  wd_UserPort(%a0),%a0
    move.l  SYS(%a4),%a6
    jsr     LVO_WaitPort(%a6)
next:
    move.l  WIN(%a4),%a0
    move.l  wd_UserPort(%a0),%a0
    move.l  SYS(%a4),%a6
    jsr     LVO_GetMsg(%a6)
    tst.l   %d0
    beq.s   loop
    move.l  %d0,%a1
    move.l  im_Class(%a1),%d5
    moveq   #0,%d4
    move.w  im_Code(%a1),%d4
    move.w  im_MouseX(%a1),%d3
    ext.l   %d3
    move.w  im_MouseY(%a1),%d2
    ext.l   %d2
    jsr     LVO_ReplyMsg(%a6)
    cmp.l   #0x200,%d5                  /* IDCMP_CLOSEWINDOW */
    beq     close
    cmp.l   #0x200000,%d5               /* IDCMP_VANILLAKEY */
    bne.s   1f
    move.l  %d4,ARGS(%a4)
    lea     t_key(%pc),%a0
    bsr     printf
    cmp.b   #'s',%d4
    bne.s   next
    move.l  INT(%a4),%a6
    move.l  WIN(%a4),%a0
    moveq   #40,%d0
    moveq   #20,%d1
    jsr     LVO_SizeWindow(%a6)
    bra.s   next
1:  cmp.l   #0x400,%d5                  /* IDCMP_RAWKEY */
    bne.s   2f
    move.l  %d4,ARGS(%a4)
    lea     t_raw(%pc),%a0
    bsr     printf
    bra.s   next
2:  cmp.l   #8,%d5                      /* IDCMP_MOUSEBUTTONS */
    bne.s   3f
    move.l  %d4,ARGS(%a4)
    move.l  %d3,ARGS+4(%a4)
    move.l  %d2,ARGS+8(%a4)
    lea     t_button(%pc),%a0
    bsr     printf
    bra     next
3:  cmp.l   #2,%d5                      /* IDCMP_NEWSIZE */
    bne     next
    bsr     draw
    move.l  WIN(%a4),%a0
    moveq   #0,%d0
    move.w  wd_Width(%a0),%d0
    move.l  %d0,ARGS(%a4)
    move.w  wd_Height(%a0),%d0
    move.l  %d0,ARGS+4(%a4)
    lea     t_newsize(%pc),%a0
    bsr     printf
    bra     next
close:
    lea     t_close(%pc),%a0
    bsr     printf
    move.l  INT(%a4),%a6
    move.l  WIN(%a4),%a0
    jsr     LVO_CloseWindow(%a6)
    moveq   #0,%d0
    rts
fail:
    moveq   #20,%d0
    rts

/* the inside: the text at 8, 12 from the borders, a box in pen 3 and one in pen 2 */
draw:
    move.l  GFX(%a4),%a6
    move.l  WIN(%a4),%a0
    move.l  wd_RPort(%a0),%a1
    moveq   #0,%d6
    move.b  wd_BorderLeft(%a0),%d6
    moveq   #0,%d7
    move.b  wd_BorderTop(%a0),%d7
    move.l  %a1,-(%sp)
    moveq   #1,%d0
    jsr     LVO_SetAPen(%a6)
    move.l  (%sp),%a1
    move.l  %d6,%d0
    addq.l  #8,%d0
    move.l  %d7,%d1
    add.l   #12,%d1
    jsr     LVO_Move(%a6)
    move.l  (%sp),%a1
    lea     t_text(%pc),%a0
    moveq   #t_text_end-t_text,%d0
    jsr     LVO_Text(%a6)
    move.l  (%sp),%a1
    moveq   #3,%d0
    jsr     LVO_SetAPen(%a6)
    move.l  (%sp),%a1
    move.l  %d6,%d0
    addq.l  #8,%d0
    move.l  %d7,%d1
    add.l   #20,%d1
    move.l  %d0,%d2
    add.l   #99,%d2
    move.l  %d1,%d3
    add.l   #29,%d3
    jsr     LVO_RectFill(%a6)
    move.l  (%sp),%a1
    moveq   #2,%d0
    jsr     LVO_SetAPen(%a6)
    move.l  (%sp)+,%a1
    move.l  %d6,%d0
    add.l   #120,%d0
    move.l  %d7,%d1
    add.l   #20,%d1
    move.l  %d0,%d2
    add.l   #59,%d2
    move.l  %d1,%d3
    add.l   #29,%d3
    jsr     LVO_RectFill(%a6)
    rts

printf:                                 /* a0 the format, ARGS(a4) its longs */
    move.l  DOS(%a4),%a6
    move.l  %a0,%d1
    lea     ARGS(%a4),%a0
    move.l  %a0,%d2
    jsr     LVO_VPrintf(%a6)
    rts

    .even
wtags:  .long   WA_Left, 40, WA_Top, 40, WA_Width, 300, WA_Height, 110
        .long   WA_IDCMP, 0x200 + 0x200000 + 0x400 + 8 + 2
        .long   WA_Flags, 1 + 2 + 4 + 8 + 0x1000        /* SIZEGADGET DRAGBAR DEPTHGADGET CLOSEGADGET ACTIVATE */
        .long   WA_MinWidth, 100, WA_MinHeight, 60, WA_MaxWidth, 600, WA_MaxHeight, 240
        .long   WA_Title
wtitle: .long   0
        .long   0, 0
dosname: .asciz "dos.library"
gfxname: .asciz "graphics.library"
intname: .asciz "intuition.library"
t_title: .asciz "gwin: an Amiga window"
t_text: .ascii  "Hello from AmigaOS"
t_text_end:
t_open: .asciz "gwin: open %ld %ld %ld\n"
t_key:  .asciz "gwin: key %lc\n"
t_raw:  .asciz "gwin: raw %lx\n"
t_button: .asciz "gwin: button %lx %ld %ld\n"
t_newsize: .asciz "gwin: newsize %ld %ld\n"
t_close: .asciz "gwin: close\n"
    .even
data:   .space  64
