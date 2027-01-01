/* SPDX-License-Identifier: GPL-2.0-only */
/* zview: how a display's mode is chosen and its planes are shown (docs/d29-zine.md 16.63), each answer as AmigaOS 3.1 gives it
 * (the same program measured there): a screen of 8 HAM planes has the BitMap's planes 6 and 7 in the chips' planes 1 and 2;
 * FindDisplayInfo gives one handle a mode; a View whose mode is set by VideoControl's VTAG_NORMAL_DISP_SET only (the
 * RKRM's way) keeps vp_Modes at 0, GetVPModeID says the mode and the display is in it (BPLCON0: HIRES, HAM, 8 planes).
 * Exit 0, else the step. PC-relative code. */
#include "zt.i"
.macro STEP n
    moveq   #\n,%d7
.endm
    .text
start:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    lea     V(%pc),%a4
    move.l  4.w,%a6
    lea     dosn(%pc),%a1
    moveq   #0,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,%d5             /* d5 dos, a5 graphics, d6 intuition */
    lea     intn(%pc),%a1
    moveq   #39,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,%d6
    lea     gfxn(%pc),%a1
    moveq   #39,%d0
    jsr     LVO_OpenLibrary(%a6)
    move.l  %d0,%a5
    STEP    1
    move.l  %d6,%a6
    sub.l   %a0,%a0
    lea     stags(%pc),%a1
    jsr     LVO_OpenScreenTagList(%a6)
    move.l  %d0,%a3
    tst.l   %d0
    beq     9f
    move.l  %a5,%a6
    jsr     LVO_WaitTOF(%a6)
    jsr     LVO_WaitTOF(%a6)
    bsr     list
    STEP    2
    lea     sc_BitMap+bm_Planes(%a3),%a0
    move.l  %a4,%a1             /* the list's planes: 6, 7, 0 ... 5 */
    move.l  (%a1)+,%d0
    cmp.l   24(%a0),%d0
    bne     8f
    move.l  (%a1)+,%d0
    cmp.l   28(%a0),%d0
    bne     8f
    moveq   #5,%d1
1:  cmpm.l  (%a0)+,(%a1)+
    bne     8f
    dbra    %d1,1b
    STEP    0
8:  move.l  %d6,%a6
    move.l  %a3,%a0
    jsr     LVO_CloseScreen(%a6)
    tst.l   %d7
    bne     9f
    move.l  %a5,%a6
    STEP    3
    move.l  #0x29800,%d0
    jsr     -726(%a6)           /* FindDisplayInfo, twice */
    move.l  %d0,%d4
    beq     9f
    move.l  #0x29800,%d0
    jsr     -726(%a6)
    cmp.l   %d0,%d4
    bne     9f
    STEP    4
    lea     vw(%pc),%a1
    jsr     -360(%a6)           /* InitView */
    lea     vp(%pc),%a0
    jsr     -204(%a6)           /* InitVPort */
    moveq   #64,%d0
    jsr     -570(%a6)           /* GetColorMap */
    move.l  %d0,%a3
    tst.l   %d0
    beq     9f
    lea     vp(%pc),%a0
    move.l  %a0,vw-V(%a4)
    move.l  %a3,4(%a0)
    lea     ri(%pc),%a1
    move.l  %a1,36(%a0)
    move.w  #640,24(%a0)
    move.w  #200,26(%a0)
    lea     vtags(%pc),%a1
    move.l  %a0,4(%a1)
    move.l  %d4,12(%a1)
    move.l  %a3,%a0
    jsr     -708(%a6)           /* VideoControl */
    tst.l   %d0
    bne     9f
    STEP    5
    lea     vp(%pc),%a0
    jsr     -792(%a6)           /* GetVPModeID */
    cmp.l   #0x29800,%d0
    bne     9f
    lea     gtags(%pc),%a1
    move.l  %a3,%a0
    jsr     -708(%a6)
    cmp.l   gtags+4(%pc),%d4    /* VTAG_NORMAL_DISP_GET */
    bne     9f
    STEP    6
    move.l  #640,%d0
    move.l  #200,%d1
    moveq   #8,%d2
    moveq   #3,%d3
    sub.l   %a0,%a0
    jsr     -918(%a6)           /* AllocBitMap */
    move.l  %d0,ri+4-V(%a4)
    beq     9f
    lea     vw(%pc),%a0
    lea     vp(%pc),%a1
    jsr     -216(%a6)           /* MakeVPort */
    tst.l   %d0
    bne     9f
    tst.w   vp+32-V(%a4)        /* vp_Modes */
    bne     9f
    lea     vw(%pc),%a1
    jsr     -210(%a6)           /* MrgCop */
    move.l  gb_ActiView(%a6),%a2
    lea     vw(%pc),%a1
    jsr     LVO_LoadView(%a6)
    jsr     LVO_WaitTOF(%a6)
    jsr     LVO_WaitTOF(%a6)
    bsr     list
    move.l  %a2,%a1
    jsr     LVO_LoadView(%a6)
    jsr     LVO_WaitTOF(%a6)
    jsr     LVO_WaitTOF(%a6)
    STEP    7
    move.w  con0(%pc),%d0       /* HIRES, HAM, BPU3 (8 planes) */
    and.w   #0xF810,%d0
    cmp.w   #0x8810,%d0
    bne     9f
    move.l  ri+4(%pc),%a0
    move.l  %a0,%d0
    move.l  bm_Planes+24(%a0),%d0
    cmp.l   (%a4),%d0
    bne     9f
    move.l  ri+4(%pc),%a0
    jsr     -924(%a6)           /* FreeBitMap */
    move.l  %a3,%a0
    jsr     -576(%a6)           /* FreeColorMap */
    STEP    0
    move.l  %d5,%a6
    lea     m_ok(%pc),%a0
    move.l  %a0,%d1
    jsr     -948(%a6)           /* PutStr */
9:  move.l  %d7,%d0
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
/* list: the plane pointers (V) and BPLCON0 (con0) that the system's Copper list sets, a5 graphics */
list:
    move.l  50(%a5),%a0         /* gb_LOFlist */
    move.l  #2000,%d1
2:  move.w  (%a0)+,%d0
    move.w  (%a0)+,%d2
    cmp.w   #0xFFFF,%d0
    beq.s   4f
    cmp.w   #0x100,%d0
    bne.s   5f
    cmp.w   #0x0200,%d2         /* (not the blank lines') */
    beq.s   3f
    cmp.w   #0x0201,%d2
    beq.s   3f
    move.w  %d2,con0-V(%a4)
    bra.s   3f
5:  sub.w   #0xE0,%d0
    bcs.s   3f
    cmp.w   #0x20,%d0
    bcc.s   3f
    move.w  %d2,(%a4,%d0.w)
3:  subq.l  #1,%d1
    bne.s   2b
4:  rts
m_ok: .asciz "zview: 8 HAM planes in the chips' order; a View's mode by VTAG_NORMAL_DISP_SET\n"
dosn: .asciz "dos.library"
gfxn: .asciz "graphics.library"
intn: .asciz "intuition.library"
    .balign 4
stags: .long 0x80000025, 8, 0x80000032, 0x21800, 0x80000023, 320, 0x80000024, 200, 0, 0
vtags: .long 0x8000000B, 0, 0x80000010, 0, 0, 0
gtags: .long 0x8000000F, 0, 0, 0
V:   .space 32
vw:  .space 20
vp:  .space 40
ri:  .space 12
con0: .long 0
