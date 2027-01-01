/* SPDX-License-Identifier: GPL-2.0-only */
/* The two inner loops of ChaCha20-Poly1305 in 68020 assembler (crypto/zc/zc_chapoly.c has the rest and the same in C
 * for the PC). Every 68020-68060: no 64-bit multiply. No branch and no address depends on a secret. Measured against
 * the C of BearSSL and Monocypher: docs/d21-crypto-ssh-https.md, "ChaCha20-Poly1305 in assembler". */
#ifdef __mc68020__
        .text

/* ---- void zc_chacha20_blocks(uint32_t st[16], unsigned char *out, const unsigned char *in, unsigned n) ----
 * n (at least 1) blocks of 64 bytes: out = in ^ stream; st[12] counts on. 15 of the 16 words live in registers, the
 * sixteenth (word 10 between turns) in S0. A quarter round wants its four words in data registers, so two quarter
 * rounds fit at a time and exg brings the next eight in; the order of the exchanges is chosen (by a search) so that a
 * turn ends with every word where it began and memory is touched twice. A turn is two rounds, about one 68020
 * instruction cache long. */
S0      = 0
S1      = 4
TURNS   = 8
T       = 12                            /* d0-d7/a0-a6 after the rounds */
CFRAME  = 72
ST      = CFRAME+44+4                   /* the arguments, above 11 saved registers and the return address */
OUT     = ST+4
IN      = ST+8
N       = ST+12

        .macro  QR a, b, c, d
        add.l   \b, \a
        eor.l   \a, \d
        swap    \d
        add.l   \d, \c
        eor.l   \c, \b
        swap    \b                      | 12 to the left
        ror.l   #4, \b
        add.l   \b, \a
        eor.l   \a, \d
        rol.l   #8, \d
        add.l   \d, \c
        eor.l   \c, \b
        rol.l   #7, \b
        .endm
        .macro  WORD off                | the next word of the stream, low byte first, over the data
        move.l  \off(%sp), %d0
        add.l   (%a0)+, %d0
        rol.w   #8, %d0
        swap    %d0
        rol.w   #8, %d0
        move.l  (%a1)+, %d1
        eor.l   %d1, %d0
        move.l  %d0, (%a2)+
        .endm

        .globl  zc_chacha20_blocks
zc_chacha20_blocks:
        movem.l %d2-%d7/%a2-%a6, -(%sp)
        lea     -CFRAME(%sp), %sp
1:      move.l  ST(%sp), %a0
        moveq   #10, %d0
        move.l  %d0, TURNS(%sp)
        move.l  40(%a0), S0(%sp)
        move.l  0(%a0), %d4
        move.l  4(%a0), %d6
        move.l  12(%a0), %a3
        move.l  16(%a0), %d7
        move.l  20(%a0), %d5
        move.l  24(%a0), %a4
        move.l  28(%a0), %a5
        move.l  32(%a0), %d1
        move.l  36(%a0), %d3
        move.l  44(%a0), %a6
        move.l  48(%a0), %d0
        move.l  52(%a0), %d2
        move.l  56(%a0), %a2
        move.l  60(%a0), %a1
        move.l  8(%a0), %a0
2:
        QR      %d4, %d7, %d1, %d0      | 0 4 8 12
        QR      %d6, %d5, %d3, %d2      | 1 5 9 13
        exg     %d6, %a0
        exg     %d1, %a4
        move.l  %d7, S1(%sp)
        move.l  S0(%sp), %d7
        exg     %d2, %a2
        exg     %d4, %a3
        exg     %d3, %a5
        exg     %d0, %a6
        exg     %d5, %a1
        QR      %d6, %d1, %d7, %d2      | 2 6 10 14
        QR      %d4, %d3, %d0, %d5      | 3 7 11 15
        exg     %d2, %a3
        exg     %d4, %a1
        exg     %d6, %a0
        exg     %d3, %a6
        QR      %d2, %d4, %d7, %d5      | 0 5 10 15
        QR      %d6, %d1, %d0, %d3      | 1 6 11 12
        exg     %d6, %a0
        exg     %d0, %a6
        exg     %d1, %a4
        exg     %d2, %a2
        exg     %d5, %a1
        move.l  %d7, S0(%sp)
        move.l  S1(%sp), %d7
        exg     %d3, %a5
        exg     %d4, %a3
        QR      %d6, %d0, %d1, %d2      | 2 7 8 13
        QR      %d5, %d7, %d3, %d4      | 3 4 9 14
        exg     %d4, %a2
        exg     %d0, %a5
        exg     %d6, %a0
        exg     %d5, %a3
        subq.l  #1, TURNS(%sp)
        jbne    2b
        movem.l %d0-%d7/%a0-%a6, T(%sp)
        movem.l ST(%sp), %a0-%a2        | st, out, in
        exg     %a1, %a2
        WORD    T+16
        WORD    T+24
        WORD    T+32
        WORD    T+44
        WORD    T+28
        WORD    T+20
        WORD    T+48
        WORD    T+52
        WORD    T+4
        WORD    T+12
        WORD    S0
        WORD    T+56
        WORD    T+0
        WORD    T+8
        WORD    T+40
        WORD    T+36
        addq.l  #1, -16(%a0)            | st[12]: the block counter
        move.l  %a2, OUT(%sp)
        move.l  %a1, IN(%sp)
        subq.l  #1, N(%sp)
        jbne    1b
        moveq   #CFRAME/4-1, %d0        | no key stream left on the stack
3:      clr.l   (%sp)+
        dbra    %d0, 3b
        movem.l (%sp)+, %d2-%d7/%a2-%a6
        rts

/* ---- void zc_poly1305_blocks(uint32_t h[5], const uint32_t k[9], const unsigned char *in, unsigned n, unsigned end) ----
 * h = (h + block + end * 2^128) * r mod 2^130 - 5, partly reduced, for n (at least 1) blocks of 16 bytes. k: 5/4 of
 * each word of r, r0-r3 (r1-r3 are multiples of 4; of r0 the two bits lost are k[8]): column j multiplies the word i of
 * s = h + block by k[4 + j - i]. A 32 x 32 product is four mulu.w: with s as sh:sl and k as kh:kl, sl * kl go to d5:d4,
 * sh * kh to d5, and the two middle kinds to d7:d6, added 16 bits up at the column's end. kh is below 2^13, so sums with
 * it need no carry. The column is one loop that fits a 68020's instruction cache: unrolled it took a quarter longer. */
K       = 0                             /* k[], copied */
H       = 36                            /* h[] */
S4      = 56
LAST    = 60                            /* a6 after the last column */
PFRAME  = 64
PH      = PFRAME+44+4
PK      = PH+4
PIN     = PH+8
PN      = PH+12
PEND    = PH+16

        .macro  LE r
        rol.w   #8, \r
        swap    \r
        rol.w   #8, \r
        .endm
        .macro  LO s, k                 | sl * kl
        move.l  \s, %d0
        mulu.w  \k+2(%a6), %d0
        add.l   %d0, %d4
        addx.l  %d2, %d5
        .endm
        .macro  MIDL s, k               | sl * kh
        move.l  \s, %d0
        mulu.w  \k(%a6), %d0
        add.l   %d0, %d6
        .endm
        .macro  MIDH s, k               | sh * kl
        move.l  \s, %d0
        mulu.w  \k+2(%a6), %d0
        add.l   %d0, %d6
        addx.l  %d2, %d7
        .endm
        .macro  HI s, k                 | sh * kh
        move.l  \s, %d0
        mulu.w  \k(%a6), %d0
        add.l   %d0, %d5
        .endm

        .globl  zc_poly1305_blocks
zc_poly1305_blocks:
        movem.l %d2-%d7/%a2-%a6, -(%sp)
        lea     -PFRAME(%sp), %sp
        move.l  PK(%sp), %a0
        move.l  %sp, %a1
        moveq   #8, %d0
1:      move.l  (%a0)+, (%a1)+
        dbra    %d0, 1b
        move.l  PH(%sp), %a0
        moveq   #4, %d0
2:      move.l  (%a0)+, (%a1)+
        dbra    %d0, 2b
        lea     K+32(%sp), %a0
        move.l  %a0, LAST(%sp)

3:      move.l  PIN(%sp), %a0
        movem.l (%a0)+, %d0-%d3
        move.l  %a0, PIN(%sp)
        LE      %d0
        LE      %d1
        LE      %d2
        LE      %d3
        movem.l H(%sp), %d4-%d7/%a0     | s = h + block + end * 2^128
        add.l   %d4, %d0
        addx.l  %d5, %d1
        addx.l  %d6, %d2
        addx.l  %d7, %d3
        move.l  PEND(%sp), %d5
        move.l  %a0, %d4
        addx.l  %d5, %d4
        move.l  %d4, S4(%sp)
        move.l  %d0, %a0                | a0-a3 the words; a4, a5, d3, d1 with their halves exchanged
        move.l  %d1, %a1
        move.l  %d2, %a2
        move.l  %d3, %a3
        swap    %d0
        move.l  %d0, %a4
        swap    %d1
        move.l  %d1, %a5
        swap    %d3
        move.l  %d3, %d1
        move.l  %d2, %d3
        swap    %d3
        moveq   #0, %d2
        moveq   #0, %d4
        moveq   #0, %d5
        lea     K+16(%sp), %a6          | column 0: k[4]

4:      moveq   #0, %d6
        moveq   #0, %d7
        LO      %a0, 0
        LO      %a1, -4
        LO      %a2, -8
        LO      %a3, -12
        MIDL    %a0, 0
        MIDL    %a1, -4
        MIDL    %a2, -8
        MIDL    %a3, -12
        MIDH    %a4, 0
        MIDH    %a5, -4
        MIDH    %d3, -8
        MIDH    %d1, -12
        HI      %a4, 0
        HI      %a5, -4
        HI      %d3, -8
        HI      %d1, -12
        swap    %d6
        swap    %d7
        move.w  %d6, %d7
        clr.w   %d6
        add.l   %d6, %d4
        addx.l  %d7, %d5
        move.l  -16(%a6), %d0
        mulu.l  S4(%sp), %d0
        add.l   %d0, %d4
        addx.l  %d2, %d5
        move.l  %d4, H-K-16(%a6)
        move.l  %d5, %d4                | the carry into the next column
        moveq   #0, %d5
        addq.l  #4, %a6
        cmp.l   LAST(%sp), %a6
        jbne    4b

        move.l  K+32(%sp), %d0          | above 2^128: s4 * (r0 & 3) and the carry
        mulu.l  S4(%sp), %d0
        add.l   %d0, %d4
        move.l  %d4, %d0                | its part above 2^130, times 5, back to the bottom
        lsr.l   #2, %d0
        move.l  %d0, %d3
        lsl.l   #2, %d3
        add.l   %d3, %d0
        moveq   #3, %d3
        and.l   %d3, %d4
        add.l   %d0, H+0(%sp)
        move.l  H+4(%sp), %d0
        addx.l  %d2, %d0
        move.l  %d0, H+4(%sp)
        move.l  H+8(%sp), %d0
        addx.l  %d2, %d0
        move.l  %d0, H+8(%sp)
        move.l  H+12(%sp), %d0
        addx.l  %d2, %d0
        move.l  %d0, H+12(%sp)
        addx.l  %d2, %d4
        move.l  %d4, H+16(%sp)
        subq.l  #1, PN(%sp)
        jbne    3b

        move.l  PH(%sp), %a1
        lea     H(%sp), %a0
        moveq   #4, %d0
5:      move.l  (%a0)+, (%a1)+
        dbra    %d0, 5b
        moveq   #PFRAME/4-1, %d0        | no key left on the stack
6:      clr.l   (%sp)+
        dbra    %d0, 6b
        movem.l (%sp)+, %d2-%d7/%a2-%a6
        rts
#endif
