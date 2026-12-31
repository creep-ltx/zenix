/* SPDX-License-Identifier: GPL-2.0-only */
/* zstop: takes the machine over with its own vertical blank handler at $6C and never ends by itself, for ZINE's stop
 * (d29 16.38). "b": both mouse buttons, played by the port's own pins as outputs: held 2 seconds, let go, then held for
 * good (so a stop that counts from the first press comes too early: the seconds in zine's line). "k": waits for Ctrl+Esc,
 * the keyboard ZINE's; "n": the same with no keyboard interrupt let through, so nobody answers the keyboard but ZINE. First the VBR through Supervisor(): 0, as every program that puts vectors at 0 expects. Its return
 * codes: 20 the VBR was not 0, 5 nobody stopped it for 30 seconds. */
#include "zt.i"
    .text
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.b  (%a0),%d7               /* the argument */
    move.l  4.w,%a6
    moveq   #-1,%d0
    lea     getvbr(%pc),%a5
    jsr     LVO_Supervisor(%a6)
    tst.l   %d0
    bne.w   8f
    moveq   #-1,%d0
    move.l  %d0,%a0
    lea     getvbr2(%pc),%a5
    jsr     LVO_Supervisor(%a6)
    move.l  %a0,%d0
    bne.w   8f
    lea     setvbr(%pc),%a5         /* 0 into the VBR, as demos do: still stopped by hand */
    jsr     LVO_Supervisor(%a6)
    sub.l   %a1,%a1
    lea     setvbr2(%pc),%a5
    jsr     LVO_Supervisor(%a6)
    jsr     LVO_Forbid(%a6)
    lea     0xdff000,%a3
    move.w  #0x7fff,0x9a(%a3)
    move.l  0x6c.w,%d6              /* ZINE's handler */
    lea     vbl(%pc),%a0
    move.l  %a0,0x6c.w
    moveq   #0,%d5                  /* frames (vbl) */
    move.w  #0xc020,0x9a(%a3)
    cmp.b   #'k',%d7
    beq.s   3f
    cmp.b   #'n',%d7
    beq.s   4f
    moveq   #10,%d0
    bsr.s   frames
    bsr.s   press
    moveq   #110,%d0
    bsr.s   frames
    bset    #6,0xbfe001             /* both up */
    move.w  #0x0c00,0x34(%a3)
    moveq   #120,%d0
    bsr.s   frames
    bsr.s   press
    bra.s   4f
3:  move.w  #0xc008,0x9a(%a3)       /* the keyboard's interrupt too: ZINE's own handler takes it */
4:  move.l  #1500,%d0
    bsr.s   frames
    move.w  #0x7fff,0x9a(%a3)       /* nobody stopped it */
    move.l  %d6,0x6c.w
    move.w  #0xe028,0x9a(%a3)
    jsr     LVO_Permit(%a6)
    moveq   #5,%d0
    bra.s   9f
8:  moveq   #20,%d0
9:  movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
frames:
    cmp.l   %d0,%d5
    bcs.s   frames
    rts
press:
    bclr    #6,0xbfe001             /* CIA-A port A bit 6, the left button's line: an output, 0 */
    bset    #6,0xbfe201
    move.w  #0x0800,0x34(%a3)       /* POTGO: OUTLY, DATLY 0: the right button's */
    rts
vbl:
    addq.l  #1,%d5
    move.w  %d5,0xdff180
    move.w  #0x0020,0xdff09c
    move.w  #0x0020,0xdff09c
    rte
getvbr:
    movec   %vbr,%d0
    rte
getvbr2:
    movec   %vbr,%a0
    rte
setvbr:
    movec   %d0,%vbr
    rte
setvbr2:
    movec   %a1,%vbr
    rte
