/* SPDX-License-Identifier: GPL-2.0-only */
/* CRC-32 (IEEE 802.3, the reflected polynomial 0xEDB88320): gzip's, zip's, PNG's and Zenix's own files' check, written
 * once for the whole system (libz; /lib/libzt.1 exports zcrc32; the PC's tests build this file too, so it includes
 * nothing). Start with 0 and feed the result back in to go on over the next piece.
 * zcrc32: a byte a table lookup, for data (gzip, PNG, zip). Its table of 1 KB is built at the first call in a
 * program of its own (no bytes in the file); in a shared library (ZCRC_ROM: the Makefile's .po build) it is constant
 * data instead, one copy in memory for every program, none in each one's bss.
 * (A program that checks one small file once, a card driver or ZINE's blob, has libz.h's zcrc32s: a bit a step, no
 * table, inline.) */
#ifdef ZCRC_ROM
#define C1(c) ((c) >> 1 ^ (0xEDB88320u & (0u - ((c) & 1u))))
#define C8(c) C1(C1(C1(C1(C1(C1(C1(C1(c))))))))
#define T4(n) C8(n), C8(n + 1u), C8(n + 2u), C8(n + 3u)
#define T16(n) T4(n), T4(n + 4u), T4(n + 8u), T4(n + 12u)
#define T64(n) T16(n), T16(n + 16u), T16(n + 32u), T16(n + 48u)
static const unsigned crct[256] = { T64(0u), T64(64u), T64(128u), T64(192u) };
#else
static unsigned crct[256];
#endif

unsigned zcrc32(unsigned crc, const void *p, unsigned n)
{
    const unsigned char *s = p;
#ifndef ZCRC_ROM
    if (!crct[1])
        for (unsigned k = 0; k < 256; k++) {
            unsigned v = k;
            for (int j = 0; j < 8; j++)
                v = v >> 1 ^ (0xEDB88320u & (0u - (v & 1)));
            crct[k] = v;
        }
#endif
    unsigned c = ~crc;
#ifdef __mc68000__
    /* the 68k step by hand (the compiler's masks the index with a 6-byte instruction): five instructions a byte. The
     * library's loop does four bytes a turn; a program's own copy one, which is smaller and still ahead of C's */
    register const unsigned char *a __asm__("a0") = s;      /* (else gcc carries it through a data register) */
    unsigned i = 0, v;
#define CB "move.b (%[s])+,%[i]\n\teor.b %[c],%[i]\n\tlsr.l #8,%[c]\n\tmove.l (%[t],%[i].w*4),%[v]\n\teor.l %[v],%[c]\n\t"
#define CRUN(x) __asm__(x : [s] "+a" (a), [c] "+d" (c), [i] "+d" (i), [v] "=&d" (v) : [t] "a" (crct) : "cc", "memory")
#ifdef ZCRC_ROM
    for (; n & 3; n--) CRUN(CB);
    for (n >>= 2; n; n--) CRUN(CB CB CB CB);
#else
    for (; n; n--) CRUN(CB);
#endif
#undef CRUN
#undef CB
#else
    for (; n; n--)
        c = crct[(unsigned char)c ^ *s++] ^ c >> 8;
#endif
    return ~c;
}
