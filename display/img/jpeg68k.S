/* SPDX-License-Identifier: GPL-2.0-only */
/* The JPEG decoder's two hot loops in 68020 assembler (DESIGN D70, docs/d70-zenith.md 27.2): a sequential block's AC
 * coefficients (the entropy decoding: most of a photo's time, also at 1/8 where they are only passed over) and the
 * 8 x 8 IDCT. display/img/jpeg.c keeps the same code in C: the PC's build and its test (img-host-test, exact against
 * libjpeg-turbo) use the C, and these give exactly the C's results (the same table look-ups, the same 16 x 16
 * multiplies, the same rounding and wrapping), checked pixel for pixel on the 68k by tools/jpeg68k-test.sh. Runs on
 * every 68020-68060 (no 64-bit multiply, no bit-field instruction on the hot path). */

        .text

/* int jpeg_block68k(struct jd *j, const struct jblk *x): one block of a sequential scan, block_seq's work (jpeg.c):
 * the DC (its code through the 9-bit table, the difference, the prediction, dequantised into b[0]) and the AC
 * coefficients 1..63, dequantised into b in natural order while they are below x->lim (the rest passed over). The
 * bits are j's acc (offset 12) and nb (16), kept in d0/d1 for the block; fill() and the slow ways (a code longer than
 * the tables' bits, or an AC code and value that do not fit them) are jpeg.c's, called with j's copy written back.
 * -> the last zigzag index set. struct jblk: 0 the DC table's fast[], 4 the AC fac[], 8 q, 12 b, 16 &pred, 20 lim,
 * 24 the AC table, 28 the DC table */
JACC = 12
JNB = 16
        .globl  jpeg_block68k
jpeg_block68k:
        movem.l %d2-%d7/%a2-%a6,-(%sp)          | 44 bytes: j at 48(sp), x at 52(sp)
        move.l  48(%sp),%a4                     | j
        move.l  52(%sp),%a0                     | x
        move.l  4(%a0),%a5                      | fac
        move.l  8(%a0),%a6                      | q (zigzag order)
        move.l  12(%a0),%a2                     | b
        move.l  20(%a0),%d3                     | lim (at most 64)
        lea     zzw(%pc),%a3                    | zigzag -> the block's byte offset
        moveq   #0,%d7                          | last
        move.l  JACC(%a4),%d0
        move.l  JNB(%a4),%d1
        cmp.w   #16,%d1                         | the DC's code: hdec's 16 bits
        bge.s   60f
        bsr     90f
60:     move.l  52(%sp),%a0
        move.l  (%a0),%a1                       | the DC table's fast[]
        move.l  %d0,%d4
        moveq   #23,%d5
        lsr.l   %d5,%d4
        moveq   #0,%d5
        move.w  (%a1,%d4.l*2),%d5               | length << 8 | value
        beq     70f                             | longer than 9 bits: jpeg.c's
        move.l  %d5,%d4
        lsr.l   #8,%d4
        lsl.l   %d4,%d0
        sub.l   %d4,%d1
        and.w   #255,%d5                        | t, the difference's bits
        cmp.w   #15,%d5
        bls.s   61f
        moveq   #15,%d5
61:     moveq   #0,%d6                          | the difference
        tst.w   %d5
        beq.s   62f
        cmp.w   %d5,%d1
        bge.s   63f
        bsr     90f
63:     move.l  %d0,%d6
        moveq   #32,%d4
        sub.l   %d5,%d4
        lsr.l   %d4,%d6                         | v = the next t bits
        lsl.l   %d5,%d0
        sub.l   %d5,%d1
        moveq   #1,%d4
        lsl.l   %d5,%d4                         | 1 << t
        move.l  %d4,%d2
        lsr.l   #1,%d2
        cmp.l   %d2,%d6
        bcc.s   62f                             | ext(): v < 1 << (t - 1) is negative
        sub.l   %d4,%d6
        addq.l  #1,%d6
62:     move.l  52(%sp),%a0
        move.l  16(%a0),%a1
        add.l   (%a1),%d6
        move.l  %d6,(%a1)                       | pred += the difference
        muls.w  (%a6),%d6                       | M(pred, q[0])
        move.w  %d6,%d5
        ext.l   %d5
        cmp.l   %d6,%d5
        beq.s   64f
        tst.l   %d6                             | (held to 16 bits by the whole product's sign)
        bmi.s   66f
        move.w  #32767,%d6
        bra.s   64f
66:     move.w  #-32768,%d6
64:     move.w  %d6,(%a2)
65:     moveq   #1,%d2                          | k
        moveq   #21,%d6                         | 32 - FAC_BITS
1:      cmp.w   #16,%d1                         | at least 16 bits held (as hdec wants)
        blt.s   20f
2:      move.l  %d0,%d4
        lsr.l   %d6,%d4
        move.l  (%a5,%d4.l*4),%d4               | value << 16 | run << 8 | flags | bits
        beq     30f                             | not in the table's bits: the slow way
        moveq   #15,%d5
        and.l   %d4,%d5
        lsl.l   %d5,%d0
        sub.l   %d5,%d1
        tst.b   %d4
        bmi.s   9f                              | FAC_EOB: the block ends
        btst    #6,%d4
        bne.s   10f                             | FAC_ZRL: 16 zeros
        move.w  %d4,%d5
        lsr.w   #8,%d5                          | the run
        add.w   %d5,%d2
        cmp.w   %d3,%d2
        bge.s   3f                              | past what the transform needs (or past 63): passed over
        swap    %d4
        muls.w  (%a6,%d2.w*2),%d4               | M(value, q[k])
        move.w  %d4,%d5
        ext.l   %d5
        cmp.l   %d4,%d5
        bne.s   11f                             | beyond 16 bits (a damaged table): held
4:      move.w  (%a3,%d2.w*2),%a0
        move.w  %d4,(%a2,%a0.w)
        move.w  %d2,%d7
3:      addq.w  #1,%d2
        cmp.w   #64,%d2
        blt.s   1b
9:      move.l  %d0,JACC(%a4)
        move.l  %d1,JNB(%a4)
        move.l  %d7,%d0
        movem.l (%sp)+,%d2-%d7/%a2-%a6
        rts
10:     add.w   #16,%d2
        cmp.w   #64,%d2
        blt.s   1b
        bra.s   9b
11:     tst.l   %d4
        bmi.s   12f
        move.w  #32767,%d4
        bra.s   4b
12:     move.w  #-32768,%d4
        bra.s   4b
20:     bsr     90f
        bra.s   2b
30:     move.l  %d0,JACC(%a4)                   | jpeg_acslow(j, ac, b, q, k, lim, &last) -> the next k
        move.l  %d1,JNB(%a4)
        move.l  52(%sp),%a0
        move.l  24(%a0),%a0                     | the AC table
        move.l  %d7,-(%sp)                      | last, in memory for the call
        move.l  %sp,%a1
        move.l  %a1,-(%sp)
        move.l  %d3,-(%sp)
        ext.l   %d2
        move.l  %d2,-(%sp)
        move.l  %a6,-(%sp)
        move.l  %a2,-(%sp)
        move.l  %a0,-(%sp)
        move.l  %a4,-(%sp)
        jsr     jpeg_acslow
        lea     28(%sp),%sp
        move.l  (%sp)+,%d7
        move.l  %d0,%d2
        move.l  JACC(%a4),%d0
        move.l  JNB(%a4),%d1
        cmp.w   #64,%d2
        blt     1b
        bra     9b
70:     move.l  %d0,JACC(%a4)                   | the DC the slow way: jpeg_dcslow(j, x)
        move.l  %d1,JNB(%a4)
        move.l  %a0,-(%sp)
        move.l  %a4,-(%sp)
        jsr     jpeg_dcslow
        addq.l  #8,%sp
        move.l  JACC(%a4),%d0
        move.l  JNB(%a4),%d1
        bra     65b
90:     move.l  %d0,JACC(%a4)                   | fill(j): j's bits topped up to more than 24
        move.l  %d1,JNB(%a4)
        move.l  %a4,-(%sp)
        jsr     jpeg_fill
        addq.l  #4,%sp
        move.l  JACC(%a4),%d0
        move.l  JNB(%a4),%d1
        rts

zzw:    .short  0*2, 1*2, 8*2, 16*2, 9*2, 2*2, 3*2, 10*2, 17*2, 24*2, 32*2, 25*2, 18*2, 11*2, 4*2, 5*2
        .short  12*2, 19*2, 26*2, 33*2, 40*2, 48*2, 41*2, 34*2, 27*2, 20*2, 13*2, 6*2, 7*2, 14*2, 21*2, 28*2
        .short  35*2, 42*2, 49*2, 56*2, 57*2, 50*2, 43*2, 36*2, 29*2, 22*2, 15*2, 23*2, 30*2, 37*2, 44*2, 51*2
        .short  58*2, 59*2, 52*2, 45*2, 38*2, 31*2, 39*2, 46*2, 53*2, 60*2, 61*2, 54*2, 47*2, 55*2, 62*2, 63*2

/* void jpeg_idct8_68k(const s16 *b, u8 *o, u32 os, const u8 *clampt): jpeg.c's idct8, the same sums in the same
 * order: columns into a work area of 64 longs on the stack (2 extra bits), then rows into samples through the
 * clamping table (clampt[(v + 128) & 1023]; the 128 is folded into the rounding constant: the same index after the
 * mask, also when a damaged block's sum wraps). Constants: jpeg.c's 13-bit F* values. */
        .globl  jpeg_idct8_68k
jpeg_idct8_68k:
        movem.l %d2-%d7/%a2-%a6,-(%sp)
        lea     -256(%sp),%sp                   | ws[64]
        move.l  304(%sp),%a0                    | b
        move.l  %sp,%a1                         | ws + column
        moveq   #7,%d7
        move.l  %d7,%a6                         | a6: the loop counter (every data register is in use)
40:     move.w  16(%a0),%d0                     | a column with only its DC: one value (<< PB)
        or.w    32(%a0),%d0
        or.w    48(%a0),%d0
        or.w    64(%a0),%d0
        or.w    80(%a0),%d0
        or.w    96(%a0),%d0
        or.w    112(%a0),%d0
        bne.s   41f
        move.w  (%a0),%d0
        ext.l   %d0
        lsl.l   #2,%d0
        move.l  %d0,(%a1)
        move.l  %d0,32(%a1)
        move.l  %d0,64(%a1)
        move.l  %d0,96(%a1)
        move.l  %d0,128(%a1)
        move.l  %d0,160(%a1)
        move.l  %d0,192(%a1)
        move.l  %d0,224(%a1)
        bra     49f
41:     move.w  112(%a0),%d0                    | X7      (the odd part: every sum only through M, so in words)
        move.w  48(%a0),%d2                     | X3
        move.w  80(%a0),%d1                     | X5
        move.w  16(%a0),%d3                     | X1
        move.w  %d0,%d6
        add.w   %d2,%d6                         | q3
        move.w  %d1,%d7
        add.w   %d3,%d7                         | q4
        move.w  %d6,%d4
        add.w   %d7,%d4
        muls.w  #9633,%d4                       | q5 = M(q3 + q4, F1175)
        muls.w  #-16069,%d6
        add.l   %d4,%d6                         | q3 = -M(q3, F1961) + q5
        muls.w  #-3196,%d7
        add.l   %d4,%d7                         | q4 = -M(q4, F0390) + q5
        move.w  %d0,%d4
        add.w   %d3,%d4
        muls.w  #-7373,%d4                      | q1 = -M(X7 + X1, F0899)
        move.w  %d1,%d5
        add.w   %d2,%d5
        muls.w  #-20995,%d5                     | q2 = -M(X5 + X3, F2562)
        muls.w  #2446,%d0                       | o0
        muls.w  #16819,%d1                      | o1
        muls.w  #25172,%d2                      | o2
        muls.w  #12299,%d3                      | o3
        add.l   %d4,%d0
        add.l   %d6,%d0                         | o0 += q1 + q3
        add.l   %d5,%d1
        add.l   %d7,%d1                         | o1 += q2 + q4
        add.l   %d5,%d2
        add.l   %d6,%d2                         | o2 += q2 + q3
        add.l   %d4,%d3
        add.l   %d7,%d3                         | o3 += q1 + q4
        move.w  32(%a0),%d4                     | the even part
        move.w  96(%a0),%d5
        move.w  %d4,%d6
        add.w   %d5,%d6
        muls.w  #4433,%d6                       | z1
        muls.w  #6270,%d4
        add.l   %d6,%d4                         | t2 = z1 + M(x2, F0765)
        muls.w  #15137,%d5
        sub.l   %d5,%d6                         | t3 = z1 - M(x6, F1847)
        move.w  (%a0),%d5
        ext.l   %d5
        move.w  64(%a0),%d7
        ext.l   %d7
        move.l  %d5,%a2
        sub.l   %d7,%a2                         | x0 - x4
        add.l   %d7,%d5                         | x0 + x4
        asl.l   #8,%d5
        asl.l   #5,%d5                          | a0 (<< CB)
        move.l  %a2,%d7
        asl.l   #8,%d7
        asl.l   #5,%d7                          | a1
        add.l   #1024,%d5                       | (the rounding of the >> 11, in each e)
        add.l   #1024,%d7
        move.l  %d5,%a2
        add.l   %d4,%d5                         | e0
        sub.l   %d4,%a2                         | e3
        move.l  %d7,%a3
        add.l   %d6,%d7                         | e1
        sub.l   %d6,%a3                         | e2
        moveq   #11,%d6                         | CB - PB
        move.l  %d5,%d4
        add.l   %d3,%d4
        asr.l   %d6,%d4
        move.l  %d4,(%a1)                       | w0 = e0 + o3
        sub.l   %d3,%d5
        asr.l   %d6,%d5
        move.l  %d5,224(%a1)                    | w7 = e0 - o3
        move.l  %d7,%d4
        add.l   %d2,%d4
        asr.l   %d6,%d4
        move.l  %d4,32(%a1)                     | w1 = e1 + o2
        sub.l   %d2,%d7
        asr.l   %d6,%d7
        move.l  %d7,192(%a1)                    | w6 = e1 - o2
        move.l  %a3,%d4
        add.l   %d1,%d4
        asr.l   %d6,%d4
        move.l  %d4,64(%a1)                     | w2 = e2 + o1
        move.l  %a3,%d4
        sub.l   %d1,%d4
        asr.l   %d6,%d4
        move.l  %d4,160(%a1)                    | w5 = e2 - o1
        move.l  %a2,%d4
        add.l   %d0,%d4
        asr.l   %d6,%d4
        move.l  %d4,96(%a1)                     | w3 = e3 + o0
        move.l  %a2,%d4
        sub.l   %d0,%d4
        asr.l   %d6,%d4
        move.l  %d4,128(%a1)                    | w4 = e3 - o0
49:     addq.l  #2,%a0
        addq.l  #4,%a1
        move.l  %a6,%d7
        subq.l  #1,%d7
        move.l  %d7,%a6
        bpl     40b

        move.l  %sp,%a0                         | the rows: ws, 32 bytes a row
        move.l  308(%sp),%a1                    | o
        move.l  316(%sp),%a4                    | clampt
        moveq   #7,%d7
        move.l  %d7,%a6
50:     move.l  4(%a0),%d0                      | a row with only its DC: one value
        or.l    8(%a0),%d0
        or.l    12(%a0),%d0
        or.l    16(%a0),%d0
        or.l    20(%a0),%d0
        or.l    24(%a0),%d0
        or.l    28(%a0),%d0
        bne.s   51f
        move.l  (%a0),%d0
        add.l   #16+(128<<5),%d0                | CL((x0 + (1 << (PB + 2))) >> (PB + 3))
        asr.l   #5,%d0
        and.w   #1023,%d0
        move.b  (%a4,%d0.w),%d0
        move.b  %d0,%d1
        lsl.w   #8,%d1
        move.b  %d0,%d1
        move.w  %d1,%d0
        swap    %d0
        move.w  %d1,%d0
        move.l  %d0,(%a1)
        move.l  %d0,4(%a1)
        bra     59f
51:     move.w  30(%a0),%d0                     | X7 (a long's low word: only through M)
        move.w  14(%a0),%d2                     | X3
        move.w  22(%a0),%d1                     | X5
        move.w  6(%a0),%d3                      | X1
        move.w  %d0,%d6
        add.w   %d2,%d6
        move.w  %d1,%d7
        add.w   %d3,%d7
        move.w  %d6,%d4
        add.w   %d7,%d4
        muls.w  #9633,%d4
        muls.w  #-16069,%d6
        add.l   %d4,%d6
        muls.w  #-3196,%d7
        add.l   %d4,%d7
        move.w  %d0,%d4
        add.w   %d3,%d4
        muls.w  #-7373,%d4
        move.w  %d1,%d5
        add.w   %d2,%d5
        muls.w  #-20995,%d5
        muls.w  #2446,%d0
        muls.w  #16819,%d1
        muls.w  #25172,%d2
        muls.w  #12299,%d3
        add.l   %d4,%d0
        add.l   %d6,%d0
        add.l   %d5,%d1
        add.l   %d7,%d1
        add.l   %d5,%d2
        add.l   %d6,%d2
        add.l   %d4,%d3
        add.l   %d7,%d3
        move.w  10(%a0),%d4                     | x2
        move.w  26(%a0),%d5                     | x6
        move.w  %d4,%d6
        add.w   %d5,%d6
        muls.w  #4433,%d6
        muls.w  #6270,%d4
        add.l   %d6,%d4                         | t2
        muls.w  #15137,%d5
        sub.l   %d5,%d6                         | t3
        move.l  (%a0),%d5                       | x0, x4: whole longs
        move.l  16(%a0),%d7
        move.l  %d5,%a2
        sub.l   %d7,%a2
        add.l   %d7,%d5
        asl.l   #8,%d5
        asl.l   #5,%d5                          | a0
        move.l  %a2,%d7
        asl.l   #8,%d7
        asl.l   #5,%d7                          | a1
        add.l   #(1<<17)+(128<<18),%d5          | (the rounding of the >> 18 and the table's 128)
        add.l   #(1<<17)+(128<<18),%d7
        move.l  %d5,%a2
        add.l   %d4,%d5                         | e0
        sub.l   %d4,%a2                         | e3
        move.l  %d7,%a3
        add.l   %d6,%d7                         | e1
        sub.l   %d6,%a3                         | e2
        moveq   #18,%d6                         | CB + PB + 3
        move.l  %d5,%d4
        add.l   %d3,%d4
        asr.l   %d6,%d4
        and.w   #1023,%d4
        move.b  (%a4,%d4.w),(%a1)               | o0 = e0 + o3
        sub.l   %d3,%d5
        asr.l   %d6,%d5
        and.w   #1023,%d5
        move.b  (%a4,%d5.w),7(%a1)              | o7 = e0 - o3
        move.l  %d7,%d4
        add.l   %d2,%d4
        asr.l   %d6,%d4
        and.w   #1023,%d4
        move.b  (%a4,%d4.w),1(%a1)              | o1 = e1 + o2
        sub.l   %d2,%d7
        asr.l   %d6,%d7
        and.w   #1023,%d7
        move.b  (%a4,%d7.w),6(%a1)              | o6 = e1 - o2
        move.l  %a3,%d4
        add.l   %d1,%d4
        asr.l   %d6,%d4
        and.w   #1023,%d4
        move.b  (%a4,%d4.w),2(%a1)              | o2 = e2 + o1
        move.l  %a3,%d4
        sub.l   %d1,%d4
        asr.l   %d6,%d4
        and.w   #1023,%d4
        move.b  (%a4,%d4.w),5(%a1)              | o5 = e2 - o1
        move.l  %a2,%d4
        add.l   %d0,%d4
        asr.l   %d6,%d4
        and.w   #1023,%d4
        move.b  (%a4,%d4.w),3(%a1)              | o3 = e3 + o0
        move.l  %a2,%d4
        sub.l   %d0,%d4
        asr.l   %d6,%d4
        and.w   #1023,%d4
        move.b  (%a4,%d4.w),4(%a1)              | o4 = e3 - o0
59:     lea     32(%a0),%a0
        add.l   312(%sp),%a1                    | os
        move.l  %a6,%d7
        subq.l  #1,%d7
        move.l  %d7,%a6
        bpl     50b
        lea     256(%sp),%sp
        movem.l (%sp)+,%d2-%d7/%a2-%a6
        rts

/* void jpeg_idct4_68k(const s16 *b, u8 *o, u32 os, const u8 *clampt): jpeg.c's idct4 (the picture at 1/2: the
 * 4-point transform on the low 4 x 4 coefficients), the same sums; ws[16] on the stack */
        .globl  jpeg_idct4_68k
jpeg_idct4_68k:
        movem.l %d2-%d7/%a2,-(%sp)              | 28 bytes
        lea     -64(%sp),%sp
        move.l  96(%sp),%a0                     | b
        move.l  %sp,%a1
        moveq   #3,%d7
80:     move.w  (%a0),%d0
        ext.l   %d0                             | x0
        move.w  32(%a0),%d1
        ext.l   %d1                             | x2 (row 2)
        move.l  %d0,%d2
        add.l   %d1,%d0
        sub.l   %d1,%d2
        moveq   #13,%d1
        asl.l   %d1,%d0                         | e0
        asl.l   %d1,%d2                         | e1
        add.l   #1024,%d0
        add.l   #1024,%d2
        move.w  16(%a0),%d3                     | x1 (row 1)
        move.w  48(%a0),%d4                     | x3 (row 3)
        move.w  %d3,%d5
        muls.w  #10703,%d5
        move.w  %d4,%d6
        muls.w  #4433,%d6
        add.l   %d6,%d5                         | o0 = M(x1, F1306) + M(x3, F0541)
        muls.w  #4433,%d3
        muls.w  #10703,%d4
        sub.l   %d4,%d3                         | o1 = M(x1, F0541) - M(x3, F1306)
        moveq   #11,%d1
        move.l  %d0,%d4
        add.l   %d5,%d4
        asr.l   %d1,%d4
        move.l  %d4,(%a1)                       | ws[c] = e0 + o0
        sub.l   %d5,%d0
        asr.l   %d1,%d0
        move.l  %d0,48(%a1)                     | ws[12 + c] = e0 - o0
        move.l  %d2,%d4
        add.l   %d3,%d4
        asr.l   %d1,%d4
        move.l  %d4,16(%a1)                     | ws[4 + c] = e1 + o1
        sub.l   %d3,%d2
        asr.l   %d1,%d2
        move.l  %d2,32(%a1)                     | ws[8 + c] = e1 - o1
        addq.l  #2,%a0
        addq.l  #4,%a1
        dbra    %d7,80b
        move.l  %sp,%a0
        move.l  100(%sp),%a1                    | o
        move.l  108(%sp),%a2                    | clampt
        moveq   #3,%d7
81:     move.l  (%a0),%d0                       | x0
        move.l  8(%a0),%d1                      | x2
        move.l  %d0,%d2
        add.l   %d1,%d0
        sub.l   %d1,%d2
        moveq   #13,%d1
        asl.l   %d1,%d0                         | e0
        asl.l   %d1,%d2                         | e1
        add.l   #(1<<17)+(128<<18),%d0
        add.l   #(1<<17)+(128<<18),%d2
        move.w  6(%a0),%d3                      | x1 (its low word: only through M)
        move.w  14(%a0),%d4                     | x3
        move.w  %d3,%d5
        muls.w  #10703,%d5
        move.w  %d4,%d6
        muls.w  #4433,%d6
        add.l   %d6,%d5                         | o0
        muls.w  #4433,%d3
        muls.w  #10703,%d4
        sub.l   %d4,%d3                         | o1
        moveq   #18,%d1
        move.l  %d0,%d4
        add.l   %d5,%d4
        asr.l   %d1,%d4
        and.w   #1023,%d4
        move.b  (%a2,%d4.w),(%a1)               | o[0] = e0 + o0
        sub.l   %d5,%d0
        asr.l   %d1,%d0
        and.w   #1023,%d0
        move.b  (%a2,%d0.w),3(%a1)              | o[3] = e0 - o0
        move.l  %d2,%d4
        add.l   %d3,%d4
        asr.l   %d1,%d4
        and.w   #1023,%d4
        move.b  (%a2,%d4.w),1(%a1)              | o[1] = e1 + o1
        sub.l   %d3,%d2
        asr.l   %d1,%d2
        and.w   #1023,%d2
        move.b  (%a2,%d2.w),2(%a1)              | o[2] = e1 - o1
        lea     16(%a0),%a0
        add.l   104(%sp),%a1                    | os
        dbra    %d7,81b
        lea     64(%sp),%sp
        movem.l (%sp)+,%d2-%d7/%a2
        rts
