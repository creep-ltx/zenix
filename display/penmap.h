/* SPDX-License-Identifier: GPL-2.0-only */
/* Lines of bitplanes in one set of pens turned into another set (docs/d57-zine-guest.md 23.39): the display server's DPY_CANVAS with
 * a map, and zscreen.library's custom screens in a window. The pens do not go one by one: each plane written is one
 * formula of the planes read, its algebraic normal form (the XOR of the ANDs in f[k], bit s for the planes in the set
 * s), worked out once a picture. A line with no pen above 3, the usual one, goes a plane at a time in the shortest loop its
 * formula has; one with no pen above 15 by the ANDs; any other by turning 32 pixels of planes into bytes and back. */
#pragma once

struct penmap {
    unsigned short f[8];                /* a plane written: which ANDs of the first four planes read it is the XOR of */
    const unsigned char *map;
    int in, out;                        /* planes read (1-8), written (1-8) */
};

static void pens_set(struct penmap *m, int in, int out, const unsigned char *map)
{
    int n = in < 4 ? in : 4;
    m->map = map, m->in = in, m->out = out;
    for (int k = 0; k < out; k++) {
        unsigned f = 0;
        for (int s = 0; s < 1 << n; s++) {
            int x = 0;
            for (int p = 0; p <= s; p++)
                if ((p & s) == p)
                    x ^= map[p] >> k & 1;
            f |= (unsigned)x << s;
        }
        m->f[k] = (unsigned short)f;
    }
}

/* anything set in line p, n bytes (even) */
static unsigned pens_any(const unsigned char *p, unsigned n)
{
    const unsigned *s = (const unsigned *)p;
    unsigned v = 0;
    for (unsigned i = n / 4; i; i--)
        v |= *s++;
    return n & 2 ? v | *(const unsigned short *)s : v;
}

/* a line of n bytes (even): p[k] the line in plane k read, dst the one in plane 0 written, the next plane's dp further */
static void pens_line(const struct penmap *m, unsigned char *dst, unsigned dp, const unsigned char *const *p, unsigned n)
{
    int in = m->in;
    while (in > 2 && !pens_any(p[in - 1], n))
        in--;
    if (in <= 2) {
        for (int k = 0; k < m->out; k++) {
            unsigned f = m->f[k] & (m->in > 1 ? 15 : 3), m0 = f & 1 ? ~0u : 0, *d = (unsigned *)(dst + (unsigned)k * dp);
            const unsigned *a = (const unsigned *)p[0], *b = (const unsigned *)p[m->in > 1];
            if ((f & 14) == 4)
                a = b, f = 2;
            if (!(f & 14)) {
                for (unsigned i = n / 4; i; i--)
                    *d++ = m0;
                if (n & 2)
                    *(unsigned short *)d = (unsigned short)m0;
            } else if ((f & 14) == 2) {
                for (unsigned i = n / 4; i; i--)
                    *d++ = *a++ ^ m0;
                if (n & 2)
                    *(unsigned short *)d = (unsigned short)(*(const unsigned short *)a ^ m0);
            } else {
                unsigned m1 = f & 2 ? ~0u : 0, m2 = f & 4 ? ~0u : 0, m3 = f & 8 ? ~0u : 0, x, y;
                for (unsigned i = n / 4; i; i--) {
                    x = *a++, y = *b++;
                    *d++ = m0 ^ (x & m1) ^ (y & (m2 ^ (x & m3)));
                }
                if (n & 2) {
                    x = *(const unsigned short *)a, y = *(const unsigned short *)b;
                    *(unsigned short *)d = (unsigned short)(m0 ^ (x & m1) ^ (y & (m2 ^ (x & m3))));
                }
            }
        }
        return;
    }
    for (unsigned i = 0; i < n; i += 4) {
        int two = n - i < 4;            /* (the last word) */
        unsigned o[8];
        if (in <= 4) {
            unsigned t[16];             /* the AND of the planes in each set */
            t[0] = ~0u;
            for (int k = 0; k < in; k++) {
                unsigned v = two ? *(const unsigned short *)(p[k] + i) : *(const unsigned *)(p[k] + i);
                for (int j = 0; j < 1 << k; j++)
                    t[(1 << k) + j] = t[j] & v;
            }
            unsigned all = in < 4 ? 0xFF : 0xFFFF;
            for (int k = 0; k < m->out; k++) {
                const unsigned *q = t;
                unsigned v = 0;
                for (unsigned f = m->f[k] & all; f; f >>= 1, q++)
                    if (f & 1)
                        v ^= *q;
                o[k] = v;
            }
        } else {
            unsigned r[8];
            for (int k = 0; k < 8; k++)
                r[7 - k] = k >= in ? 0 : two ? *(const unsigned short *)(p[k] + i) : *(const unsigned *)(p[k] + i);
#define PM_SWAP(x, y, sh, w) ({ unsigned v = (r[x] ^ r[y] >> sh) & w; r[x] ^= v; r[y] ^= v << sh; })
#define PM_4 PM_SWAP(0, 4, 4, 0x0F0F0F0Fu); PM_SWAP(1, 5, 4, 0x0F0F0F0Fu); PM_SWAP(2, 6, 4, 0x0F0F0F0Fu); PM_SWAP(3, 7, 4, 0x0F0F0F0Fu)
#define PM_2 PM_SWAP(0, 2, 2, 0x33333333u); PM_SWAP(1, 3, 2, 0x33333333u); PM_SWAP(4, 6, 2, 0x33333333u); PM_SWAP(5, 7, 2, 0x33333333u)
#define PM_1 PM_SWAP(0, 1, 1, 0x55555555u); PM_SWAP(2, 3, 1, 0x55555555u); PM_SWAP(4, 5, 1, 0x55555555u); PM_SWAP(6, 7, 1, 0x55555555u)
            PM_4; PM_2; PM_1;           /* (planes to pens, a byte each) */
            for (int j = 0; j < 8; j++) {
                unsigned v = r[j];
                r[j] = (unsigned)m->map[v >> 24] << 24 | (unsigned)m->map[v >> 16 & 255] << 16 |
                       (unsigned)m->map[v >> 8 & 255] << 8 | m->map[v & 255];
            }
            PM_1; PM_2; PM_4;           /* (and back) */
#undef PM_1
#undef PM_2
#undef PM_4
#undef PM_SWAP
            for (int k = 0; k < m->out; k++)
                o[k] = r[7 - k];
        }
        for (int k = 0; k < m->out; k++) {
            unsigned char *d = dst + (unsigned)k * dp + i;
            if (two)
                *(unsigned short *)d = (unsigned short)o[k];
            else
                *(unsigned *)d = o[k];
        }
    }
}
