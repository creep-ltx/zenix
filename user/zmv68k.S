/* SPDX-License-Identifier: GPL-2.0-only */
/* ZMV's block decoder in 68020 assembler (DESIGN D78, docs/d78-media.md 4.4): zmv_frame, the player's hot loop.
 * user/zmv.c keeps the same rules in C (zmv_frame_c: the PC's decoder and the reference); tools/player-test.sh checks
 * on the 68k that both give the same frames (the CRC-32 of every frame against the PC's). Every count and length is
 * checked as the C checks it: a damaged frame returns -22 with the blocks before the fault drawn, never a write
 * outside the frame. Runs on every 68020-68060: no bit-field instruction, no 64-bit multiply; misaligned words are
 * read from the codes (the 020+ take them). a5 is never touched (the kit's programs keep it fixed).
 *
 * Registers: d0 c0 in each byte, d1 (c0 ^ c1) in each byte, d2 the mask, d3 a row, d4 the run's count, d5 an index
 * (its upper 24 bits always 0), d6 the blocks left, d7 the stride; a0 the block's top left, a1 the codes, a2 their
 * end, a3 the mask table, a4 the end of the block's first row (where the next block row begins), a6 the colours
 * table (a byte in each byte of a long). */

        .text
NSAVE = 40                                      | d2-d7/a2-a4/a6
A_DST = NSAVE + 4
A_BW = NSAVE + 8
A_BH = NSAVE + 12
A_P = NSAVE + 16
A_N = NSAVE + 20
A_KEY = NSAVE + 24

/* the next block: 4 bytes on, or at the end of a block row down to the next */
        .macro  ADV
        addq.l  #4,%a0
        cmpa.l  %a4,%a0
        bne.s   .Ladv\@
        lea     (%a0,%d7.l*2),%a0
        adda.l  %d7,%a0
        lea     (%a0,%d7.l),%a4
.Ladv\@:
        .endm
/* a row of a two-colour block: the mask's next nibble picks c0 or c1 for each byte */
        .macro  ROW dst
        rol.w   #4,%d2
        move.w  %d2,%d3
        and.w   #15,%d3
        move.l  (%a3,%d3.w*4),%d3
        and.l   %d1,%d3
        eor.l   %d0,%d3
        move.l  %d3,\dst
        .endm

        .globl  zmv_frame
zmv_frame:
        movem.l %d2-%d7/%a2-%a4/%a6,-(%sp)
        lea     zmv_rep,%a6
        tst.l   1020(%a6)                       | the colours table made once (rep[255] is 0xFFFFFFFF)
        bne.s   2f
        move.l  %a6,%a0
        moveq   #0,%d0
        move.w  #255,%d1
1:      move.l  %d0,(%a0)+
        add.l   #0x01010101,%d0
        dbf     %d1,1b
2:      lea     zmv_exp(%pc),%a3
        move.l  A_DST(%sp),%a0
        move.l  A_BW(%sp),%d7
        move.l  A_BH(%sp),%d6
        mulu.w  %d7,%d6                         | blocks (at most 256 x 192)
        lsl.l   #2,%d7                          | the stride
        lea     (%a0,%d7.l),%a4
        move.l  A_P(%sp),%a1
        move.l  %a1,%a2
        add.l   A_N(%sp),%a2
next:   tst.w   %d6
        beq     done
        cmpa.l  %a2,%a1
        bcc     bad
        moveq   #0,%d5
        move.b  (%a1)+,%d5                      | the code
        cmp.b   #0x40,%d5
        bcs     skip
        cmp.b   #0x80,%d5
        bcs     fill
        move.w  %d5,%d4
        and.w   #31,%d4
        addq.w  #1,%d4                          | k blocks
        cmp.w   %d6,%d4
        bhi     bad
        move.l  %a2,%d1
        sub.l   %a1,%d1                         | the bytes left
        moveq   #0,%d3
        move.w  %d4,%d3
        cmp.b   #0xC0,%d5
        bcc     rawsolo
        cmp.b   #0xA0,%d5
        bcc     quad
        lsl.l   #2,%d3                          | TWO: 4 bytes a block
        cmp.l   %d3,%d1
        bcs     bad
        sub.w   %d4,%d6
        subq.w  #1,%d4
two:    move.w  (%a1)+,%d2
        moveq   #0,%d5
        move.b  (%a1)+,%d5
        move.l  (%a6,%d5.w*4),%d0
        move.b  (%a1)+,%d5
        move.l  (%a6,%d5.w*4),%d1
        eor.l   %d0,%d1
        ROW     (%a0)
        ROW     "(%a0,%d7.l)"
        lea     (%a0,%d7.l*2),%a0
        ROW     (%a0)
        ROW     "(%a0,%d7.l)"
        suba.l  %d7,%a0
        suba.l  %d7,%a0
        ADV
        dbf     %d4,two
        bra     next
rawsolo:
        cmp.b   #0xE0,%d5
        bcc.s   solo
        lsl.l   #4,%d3                          | RAW: 16 bytes a block
        cmp.l   %d3,%d1
        bcs     bad
        sub.w   %d4,%d6
        subq.w  #1,%d4
raw:    move.l  (%a1)+,(%a0)
        move.l  (%a1)+,(%a0,%d7.l)
        lea     (%a0,%d7.l*2),%a0
        move.l  (%a1)+,(%a0)
        move.l  (%a1)+,(%a0,%d7.l)
        suba.l  %d7,%a0
        suba.l  %d7,%a0
        ADV
        dbf     %d4,raw
        bra     next
solo:   cmp.l   %d3,%d1                         | SOLO: a colour a block
        bcs     bad
        sub.w   %d4,%d6
        subq.w  #1,%d4
3:      moveq   #0,%d5
        move.b  (%a1)+,%d5
        move.l  (%a6,%d5.w*4),%d0
        move.l  %d0,(%a0)
        move.l  %d0,(%a0,%d7.l)
        lea     (%a0,%d7.l*2),%a0
        move.l  %d0,(%a0)
        move.l  %d0,(%a0,%d7.l)
        suba.l  %d7,%a0
        suba.l  %d7,%a0
        ADV
        dbf     %d4,3b
        bra     next
quad:   move.l  %d3,%d0                         | QUAD: 10 bytes a block
        lsl.l   #3,%d3
        add.l   %d0,%d3
        add.l   %d0,%d3
        cmp.l   %d3,%d1
        bcs     bad
        sub.w   %d4,%d6
        subq.w  #1,%d4
4:      move.w  (%a1)+,%d2
        moveq   #0,%d5
        bsr.s   qcol                            | rows 0-1: the top quarters' colours
        ROW     (%a0)
        ROW     "(%a0,%d7.l)"
        lea     (%a0,%d7.l*2),%a0
        bsr.s   qcol                            | rows 2-3: the bottom quarters'
        ROW     (%a0)
        ROW     "(%a0,%d7.l)"
        suba.l  %d7,%a0
        suba.l  %d7,%a0
        ADV
        dbf     %d4,4b
        bra     next
/* d0 = cL0 cL0 cR0 cR0, d1 = that ^ (cL1 cL1 cR1 cR1) from the next 4 bytes (left c0, c1, right c0, c1) */
qcol:   move.b  (%a1)+,%d5
        move.w  (%a6,%d5.w*4),%d0
        swap    %d0
        move.b  (%a1)+,%d5
        move.w  (%a6,%d5.w*4),%d1
        swap    %d1
        move.b  (%a1)+,%d5
        move.w  (%a6,%d5.w*4),%d0
        move.b  (%a1)+,%d5
        move.w  (%a6,%d5.w*4),%d1
        eor.l   %d0,%d1
        rts
fill:   and.w   #63,%d5                         | FILL: k blocks of one colour
        move.w  %d5,%d4
        addq.w  #1,%d5
        cmp.w   %d6,%d5
        bhi.s   bad
        cmpa.l  %a2,%a1
        bcc.s   bad
        sub.w   %d5,%d6
        moveq   #0,%d5
        move.b  (%a1)+,%d5
        move.l  (%a6,%d5.w*4),%d0
5:      move.l  %d0,(%a0)
        move.l  %d0,(%a0,%d7.l)
        lea     (%a0,%d7.l*2),%a0
        move.l  %d0,(%a0)
        move.l  %d0,(%a0,%d7.l)
        suba.l  %d7,%a0
        suba.l  %d7,%a0
        ADV
        dbf     %d4,5b
        bra     next
skip:   tst.l   A_KEY(%sp)                      | SKIP: k blocks kept (never in a keyframe)
        bne.s   bad
        addq.w  #1,%d5
        cmp.w   %d6,%d5
        bhi.s   bad
        sub.w   %d5,%d6
6:      move.l  %a4,%d3                         | the blocks left in this block row
        sub.l   %a0,%d3
        lsr.l   #2,%d3
        cmp.l   %d5,%d3
        bhi.s   7f
        sub.l   %d3,%d5                         | to the next block row
        move.l  %a4,%a0
        lea     (%a0,%d7.l*2),%a0
        adda.l  %d7,%a0
        lea     (%a0,%d7.l),%a4
        tst.l   %d5
        bne.s   6b
        bra     next
7:      lsl.l   #2,%d5
        adda.l  %d5,%a0
        bra     next
done:   cmpa.l  %a2,%a1
        bne.s   bad
        moveq   #0,%d0
        movem.l (%sp)+,%d2-%d7/%a2-%a4/%a6
        rts
bad:    moveq   #-22,%d0
        movem.l (%sp)+,%d2-%d7/%a2-%a4/%a6
        rts

        .even
/* a mask's nibble -> 0xFF in each byte whose pixel takes c1 (bit 3 the leftmost) */
zmv_exp:
        .long   0x00000000,0x000000FF,0x0000FF00,0x0000FFFF,0x00FF0000,0x00FF00FF,0x00FFFF00,0x00FFFFFF
        .long   0xFF000000,0xFF0000FF,0xFF00FF00,0xFF00FFFF,0xFFFF0000,0xFFFF00FF,0xFFFFFF00,0xFFFFFFFF

        .bss
        .even
zmv_rep:
        .skip   1024

/* void zmv_adpcm68k(const unsigned char *codes, signed char *out, unsigned ns, int chans, int *st): IMA ADPCM's
 * samples (zmv.c's zmv_audio: the same rule, from two tables made once: a step's diff for each code's three bits, and
 * the next step), ns samples from codes (two a byte, the first in the high nibble; stereo: left high, right low), each
 * written as pred >> 8; st: pred[0], idx[0], pred[1], idx[1] (ints), read and written back. The caller has checked
 * the lengths. d6/d7 the left (or mono) pred and idx * 8, a2/a4 the right's; d5 = 32767 */
        .text
        .globl  zmv_adpcm68k
        .globl  zmv_adpcm_tabs
zmv_adpcm68k:
        movem.l %d2-%d7/%a2-%a4/%a6,-(%sp)
        lea     zmv_adiff,%a3
        lea     zmv_anext,%a6
        tst.l   4(%a3)                          | made once (diff[0][1] is 0 only before)
        bne.s   1f
        bsr     zmv_adpcm_tabs
1:      move.l  A_DST(%sp),%a0                  | codes
        move.l  A_BW(%sp),%a1                   | out
        move.l  A_BH(%sp),%d4                   | ns
        move.l  A_N(%sp),%a4                    | st
        move.l  (%a4),%d6
        move.l  4(%a4),%d7
        lsl.w   #3,%d7
        move.l  8(%a4),%d2
        move.l  12(%a4),%d3
        lsl.w   #3,%d3
        move.l  #32767,%d5
        cmp.l   #2,A_P(%sp)                     | chans
        beq     20f
/* mono: both nibbles of a byte through the same state */
10:     subq.l  #1,%d4
        bcs     30f
        moveq   #0,%d0
        move.b  (%a0),%d0
        lsr.b   #4,%d0
        bsr.s   nib_l
        subq.l  #1,%d4
        bcs     30f
        moveq   #15,%d0
        and.b   (%a0)+,%d0
        bsr.s   nib_l
        bra.s   10b
/* stereo: the high nibble the left's, the low the right's */
20:     subq.l  #2,%d4
        bcs     30f
        moveq   #0,%d0
        move.b  (%a0),%d0
        lsr.b   #4,%d0
        bsr.s   nib_l
        moveq   #15,%d0
        and.b   (%a0)+,%d0
        exg     %d2,%d6
        exg     %d3,%d7
        bsr.s   nib_l
        exg     %d2,%d6
        exg     %d3,%d7
        bra.s   20b
30:     lsr.w   #3,%d7
        lsr.w   #3,%d3
        move.l  %d6,(%a4)
        move.l  %d7,4(%a4)
        move.l  %d2,8(%a4)
        move.l  %d3,12(%a4)
        movem.l (%sp)+,%d2-%d7/%a2-%a4/%a6
        rts
/* a code d0 (0-15) through the state d6 (pred), d7 (idx * 8): the sample written */
nib_l:  move.w  %d0,%d1
        and.w   #7,%d1
        or.w    %d7,%d1
        move.w  (%a6,%d1.w*2),%d7
        move.l  (%a3,%d1.w*4),%d1
        btst    #3,%d0
        beq.s   1f
        neg.l   %d1
1:      add.l   %d1,%d6
        cmp.l   %d5,%d6
        bgt.s   2f
        cmp.l   #-32768,%d6
        blt.s   3f
4:      move.w  %d6,%d1
        lsr.w   #8,%d1
        move.b  %d1,(%a1)+
        rts
2:      move.l  %d5,%d6
        bra.s   4b
3:      move.l  #-32768,%d6
        bra.s   4b
/* the tables from IMA's step table (zmv_step, zmv.c's): diff[i][c] for c's three bits, next[i][c] = the next idx * 8 */
zmv_adpcm_tabs:
        movem.l %d2-%d4/%a0-%a2,-(%sp)
        lea     zmv_step,%a0
        lea     zmv_adiff,%a1
        lea     zmv_anext,%a2
        moveq   #0,%d2                          | idx
5:      moveq   #0,%d3                          | the code's bits
6:      move.w  (%a0,%d2.w*2),%d0               | s
        ext.l   %d0
        move.l  %d0,%d1
        asr.l   #3,%d1
        btst    #2,%d3
        beq.s   7f
        add.l   %d0,%d1
7:      btst    #1,%d3
        beq.s   8f
        move.l  %d0,%d4
        asr.l   #1,%d4
        add.l   %d4,%d1
8:      btst    #0,%d3
        beq.s   9f
        move.l  %d0,%d4
        asr.l   #2,%d4
        add.l   %d4,%d1
9:      move.l  %d1,(%a1)+
        moveq   #-1,%d4                         | the next step: -1 for 0-3, 2 4 6 8 for 4-7
        cmp.w   #4,%d3
        bcs.s   11f
        move.w  %d3,%d4
        subq.w  #3,%d4
        add.w   %d4,%d4
11:     add.w   %d2,%d4
        bpl.s   12f
        moveq   #0,%d4
12:     cmp.w   #88,%d4
        bls.s   13f
        moveq   #88,%d4
13:     lsl.w   #3,%d4
        move.w  %d4,(%a2)+
        addq.w  #1,%d3
        cmp.w   #8,%d3
        bcs.s   6b
        addq.w  #1,%d2
        cmp.w   #89,%d2
        bcs.s   5b
        movem.l (%sp)+,%d2-%d4/%a0-%a2
        rts

        .bss
        .even
zmv_adiff:
        .skip   89 * 8 * 4
zmv_anext:
        .skip   89 * 8 * 2
