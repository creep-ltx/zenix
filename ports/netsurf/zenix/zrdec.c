/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-remote's decoders (zrdec.h): the inner loops are byte copies and byte fills, the 68020's cheapest
 * (built -O2: the viewer's hot path, with the display server's look-up the cost of every picture). */
#include "zrdec.h"

int zr_unruns(const unsigned char *p, unsigned len, unsigned char *out, unsigned n)
{
    const unsigned char *e = p + len;
    unsigned char *o = out, *oe = out + n;
    while (p < e) {
        unsigned c = *p++;
        if (c < 128) {
            unsigned k = c + 1;
            if ((unsigned)(e - p) < k || (unsigned)(oe - o) < k)
                return -1;
            while (k--)
                *o++ = *p++;
        } else if (c > 128) {
            unsigned k = 257 - c;
            if (p >= e || (unsigned)(oe - o) < k)
                return -1;
            unsigned char v = *p++;
            while (k--)
                *o++ = v;
        } else
            return -1;
    }
    return o == oe ? 0 : -1;
}

int zr_unlz4(const unsigned char *p, unsigned len, unsigned char *out, unsigned n)
{
    const unsigned char *e = p + len;
    unsigned char *o = out, *oe = out + n;
    while (p < e) {
        unsigned tok = *p++, ll = tok >> 4;
        if (ll == 15) {
            unsigned b;
            do {
                if (p >= e)
                    return -1;
                b = *p++;
                ll += b;
                if (ll > n)
                    return -1;
            } while (b == 255);
        }
        if ((unsigned)(e - p) < ll || (unsigned)(oe - o) < ll)
            return -1;
        while (ll--)
            *o++ = *p++;
        if (p == e)
            break;
        if (e - p < 2)
            return -1;
        unsigned off = p[0] | (unsigned)p[1] << 8, ml = (tok & 15) + 4;
        p += 2;
        if ((tok & 15) == 15) {
            unsigned b;
            do {
                if (p >= e)
                    return -1;
                b = *p++;
                ml += b;
                if (ml > n)
                    return -1;
            } while (b == 255);
        }
        if (!off || off > (unsigned)(o - out) || (unsigned)(oe - o) < ml)
            return -1;
        const unsigned char *s = o - off;
        while (ml--)
            *o++ = *s++;                /* (byte by byte: an overlapping match repeats, as LZ4 means) */
    }
    return o == oe ? 0 : -1;
}
