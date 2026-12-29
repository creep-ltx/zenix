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
#endif
