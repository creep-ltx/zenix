/* SPDX-License-Identifier: GPL-2.0-only */
/* dpy_blit (DESIGN D139, docs/d139-chips-for-programs.md; display/dblit.h): a program's blits in its own chip RAM. The kernel
 * checks each one and starts it on the blitter (CON_BLIT without a descriptor); a big one goes in pieces, so that nobody
 * waits long for the blitter. Where a program may not use it (no display, an older display server, an AmigaOS program
 * running without memory protection) the CPU does the same work here, so the caller never needs to know. An object of
 * its own: only a program that blits carries it. */
#include "libz.h"
#include "../dblit.h"

/* one record by the CPU, as the blitter does it: the masks on A's first and last word, A and B shifted with the bits of
 * the word before (carried from line to line), the minterms, the fill modes (descending only), D last */
void dpy_blit_cpu(const struct ublit *b)
{
    int w = (b->size & 63) ? b->size & 63 : 64, h = (b->size >> 6) ? b->size >> 6 : 1024;
    int desc = b->con1 & 2, sa = b->con0 >> 12, sb = b->con1 >> 12, step = desc ? -1 : 1;
    int ua = b->con0 & 0x800, ub = b->con0 & 0x400, uc = b->con0 & 0x200, ud = b->con0 & 0x100, fill = b->con1 & 0x18;
    unsigned short *a = (unsigned short *)b->apt, *q = (unsigned short *)b->bpt, *c = (unsigned short *)b->cpt,
                   *d = (unsigned short *)b->dpt;
    int ma = desc ? -b->amod / 2 : b->amod / 2, mb = desc ? -b->bmod / 2 : b->bmod / 2,
        mc = desc ? -b->cmod / 2 : b->cmod / 2, md = desc ? -b->dmod / 2 : b->dmod / 2;
    u32 m[8], olda = 0, oldb = 0;
    for (int i = 0; i < 8; i++)
        m[i] = (b->con0 >> i & 1) ? 0xFFFF : 0;
    for (; h; h--) {
        u32 carry = b->con1 >> 2 & 1;
        for (int x = 0; x < w; x++) {
            u32 A = ua ? *a : b->adat, B = b->bdat, C = b->cdat, D;
            if (ua)
                a += step;
            if (!x)
                A &= b->afwm;
            if (x == w - 1)
                A &= b->alwm;
            u32 na = A;
            A = desc ? (A << 16 | olda) << sa >> 16 : (olda << 16 | A) >> sa & 0xFFFF;
            olda = na;
            if (ub) {
                u32 nb = *q;
                q += step;
                B = desc ? (nb << 16 | oldb) << sb >> 16 : (oldb << 16 | nb) >> sb & 0xFFFF;
                oldb = nb;
            }
            if (uc) {
                C = *c;
                c += step;
            }
            D = (A & ((B & ((C & m[7]) | (~C & m[6]))) | (~B & ((C & m[5]) | (~C & m[4]))))) |
                (~A & ((B & ((C & m[3]) | (~C & m[2]))) | (~B & ((C & m[1]) | (~C & m[0])))));
            D &= 0xFFFF;
            if (fill) {                 /* (from the right: bit 0 first) */
                u32 o = 0;
                for (u32 bit = 1; bit < 0x10000; bit <<= 1) {
                    u32 e = (D & bit) != 0, was = carry;
                    carry ^= e;
                    if ((b->con1 & 0x10) ? carry : (carry | (was & e) | e))
                        o |= bit;
                }
                D = o;
            }
            if (ud) {
                *d = (unsigned short)D;
                d += step;
            }
        }
        a += ua ? ma : 0;
        q += mb;
        c += mc;
        d += md;
    }
}

/* n of the caller's records (more than UBLIT_USER words: in pieces of whole lines), in order; wait: the last one has ended */
int dpy_blit(const struct ublit *b, int n, int wait)
{
    struct ublit q[UBLIT_MAX], k;
    static char cpu;                    /* the last call was the CPU's: one record at a time asks for the blitter again */
    int nq = 0, h = 0, w = 0;
    if (n < 0)
        return -EINVAL;
    while (n || h || nq) {
        while (nq < (cpu ? 1 : UBLIT_MAX) && (n || h)) {
            if (!h) {                   /* the next record */
                k = *b++;
                n--;
                w = (k.size & 63) ? k.size & 63 : 64;
                h = (k.size >> 6) ? k.size >> 6 : 1024;
            }
            int p = w * h <= UBLIT_USER ? h : UBLIT_USER / w, up = (k.con1 & 2) ? -p : p;
            k.size = (unsigned short)((p & 1023) << 6 | (w & 63));
            q[nq++] = k;
            k.apt += (u32)(up * (2 * w + k.amod));
            k.bpt += (u32)(up * (2 * w + k.bmod));
            k.cpt += (u32)(up * (2 * w + k.cmod));
            k.dpt += (u32)(up * (2 * w + k.dmod));
            h -= p;
        }
        int last = wait && !n && !h, r = sys_blit(q, (u32)nq | (last ? CONB_WAIT : 0));
        int done = r > 0 ? r : r == 0 ? nq : 0;
        cpu = 0;
        if (r == -ENODEV || r == -EOPNOTSUPP || r == -EBUSY) {
            sys_getpid();               /* (any other call: a blit started before has ended) */
            if (q[0].con1 & 1)
                return -EINVAL;
            dpy_blit_cpu(&q[0]);
            cpu = 1;
            done = 1;
        } else if (r < 0)
            return r;
        nq -= done;
        if (nq)
            memmove(q, q + done, (u32)nq * sizeof q[0]);
    }
    return 0;
}
