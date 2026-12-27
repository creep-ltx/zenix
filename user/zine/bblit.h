/* SPDX-License-Identifier: GPL-2.0-only */
/* One row of a blit by the CPU (DESIGN D57 22.6): w bits of s from bit sx (s 0: a constant, konst all ones or 0) onto d from bit dx
 * by a blitter minterm (A all ones, B the source, C what was there), 32 pixels at a time in the middle, never a byte
 * read or written that holds none of the row's bits. Pure: tools/host/zblit-test.c compares it with the bit by bit
 * way. The numbers are big-endian, so the host's test runs it with its own long read. */
#ifndef BBLIT_H
#define BBLIT_H
#ifndef BB_LONG
#define BB_LONG(p) (*(const u32 *)(p))          /* (a source at an odd address: every CPU from the 68020 on) */
#define BB_PUT(p, v) (*(u32 *)(p) = (v))
#endif
/* n (1 to 8) bits from bit x, at the right */
static inline u32 bb_bits(const u8 *r, s32 x, u32 n)
{
    r += x >> 3;
    x &= 7;
    u32 v = (u32)*r << 8;
    if ((u32)x + n > 8)
        v |= r[1];
    return v >> (16 - (u32)x - n) & ((1u << n) - 1);
}
struct bb_mt { u32 bc, bn, nc, nn; };           /* the minterm's four bits, each as a whole long */
static inline struct bb_mt bb_minterm(u32 mt)
{
    struct bb_mt m = { mt & 0x80 ? ~0u : 0, mt & 0x40 ? ~0u : 0, mt & 0x20 ? ~0u : 0, mt & 0x10 ? ~0u : 0 };
    return m;
}
#define BB_OP(b, c) (((b) & (((c) & m->bc) | (~(c) & m->bn))) | (~(b) & (((c) & m->nc) | (~(c) & m->nn))))
__attribute__((optimize("O2"), noinline))
static void bb_row(u8 *d, s32 dx, const u8 *s, s32 sx, s32 w, u32 konst, const struct bb_mt *m)
{
    d += dx >> 3;
    dx &= 7;
    if (dx || w < 8) {                          /* the first byte's part (or the only one's) */
        u32 n = 8 - (u32)dx < (u32)w ? 8 - (u32)dx : (u32)w, sh = 8 - (u32)dx - n, k = ((1u << n) - 1) << sh;
        u32 b = (s ? bb_bits(s, sx, n) : konst & ((1u << n) - 1)) << sh, c = *d;
        *d = (u8)((c & ~k) | (BB_OP(b, c) & k));
        d++, sx += (s32)n, w -= (s32)n;
    }
    for (; w >= 8 && ((unsigned long)d & 3); w -= 8, sx += 8, d++) {
        u32 b = s ? bb_bits(s, sx, 8) : konst, c = *d;
        *d = (u8)BB_OP(b, c);
    }
    if (w >= 32) {
        int copy = m->bc & m->bn & ~m->nc & ~m->nn;     /* 0xC0: what was there is not read */
        const u8 *p = s ? s + (sx >> 3) : 0;
        u32 sh = (u32)sx & 7, b = konst;
        for (; w >= 32; w -= 32, sx += 32, d += 4) {
            if (p) {
                b = BB_LONG(p);
                if (sh)
                    b = b << sh | p[4] >> (8 - sh);
                p += 4;
            }
            if (copy)
                BB_PUT(d, b);
            else {
                u32 c = BB_LONG(d);
                BB_PUT(d, BB_OP(b, c));
            }
        }
    }
    for (; w >= 8; w -= 8, sx += 8, d++) {
        u32 b = s ? bb_bits(s, sx, 8) : konst, c = *d;
        *d = (u8)BB_OP(b, c);
    }
    if (w > 0) {
        u32 n = (u32)w, sh = 8 - n, k = ((1u << n) - 1) << sh;
        u32 b = (s ? bb_bits(s, sx, n) : konst & ((1u << n) - 1)) << sh, c = *d;
        *d = (u8)((c & ~k) | (BB_OP(b, c) & k));
    }
}
#endif
