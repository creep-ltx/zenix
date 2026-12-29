/* SPDX-License-Identifier: GPL-2.0-only */
/* Long words copied or set, eight a round (the kernel's memcpy, memmove and memset, and libz's): with one a round a 68020
 * spends two thirds of the time on the loop. The rest of k / 8 comes first, by a jump into the row; one long after the
 * other, so a copy to a lower address may overlap. k may be 0; p, q and k are used up */
#ifndef ZLCOPY_H
#define ZLCOPY_H
#define LROW(op) \
    "moveq #7,%%d0\n\tand.l %2,%%d0\n\tlsr.l #3,%2\n\tneg.l %%d0\n\tjmp 2f(%%pc,%%d0.l*2)\n" \
    "1:\t" op "\n\t" op "\n\t" op "\n\t" op "\n\t" op "\n\t" op "\n\t" op "\n\t" op "\n2:\tsubq.l #1,%2\n\tbcc.s 1b"
#define LCOPY(p, q, k) __asm__ volatile(LROW("move.l (%1)+,(%0)+") : "+a"(p), "+a"(q), "+d"(k) : : "d0", "memory", "cc")
#define LCOPYDOWN(p, q, k) __asm__ volatile(LROW("move.l -(%1),-(%0)") : "+a"(p), "+a"(q), "+d"(k) : : "d0", "memory", "cc")
#define LSET(p, v, k) \
    do { u32 v_ = (v); __asm__ volatile(LROW("move.l %1,(%0)+") : "+a"(p), "+d"(v_), "+d"(k) : : "d0", "memory", "cc"); } while (0)
/* n blocks of 128 bytes (n > 0) set, eight registers at a time: a big clear (memory given to a program with protection on) */
#define LSETBIG(p, v, n) \
    do { u32 v_ = (v); __asm__ volatile("movem.l %%d2-%%d7/%%a2-%%a3,-(%%sp)\n\tmove.l %1,%%d2\n\tmove.l %2,%%d0\n\tmove.l %%d2,%%d3\n\t" \
        "move.l %%d2,%%d4\n\tmove.l %%d2,%%d5\n\tmove.l %%d2,%%d6\n\tmove.l %%d2,%%d7\n\tmove.l %%d2,%%a2\n\tmove.l %%d2,%%a3\n" \
        "1:\tmovem.l %%d2-%%d7/%%a2-%%a3,(%0)\n\tmovem.l %%d2-%%d7/%%a2-%%a3,32(%0)\n\tmovem.l %%d2-%%d7/%%a2-%%a3,64(%0)\n\t" \
        "movem.l %%d2-%%d7/%%a2-%%a3,96(%0)\n\tlea 128(%0),%0\n\tsubq.l #1,%%d0\n\tbne.s 1b\n\tmovem.l (%%sp)+,%%d2-%%d7/%%a2-%%a3" \
        : "+a"(p) : "d"(v_), "a"(n) : "d0", "memory", "cc"); } while (0)
#endif
