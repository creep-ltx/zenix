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

/* (D124) IMA ADPCM's tables (the IMA's 1992 recommendation) */
static const unsigned short steps[89] = { 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449,
    494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024,
    3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289,
    16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767 };
static const signed char idxd[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

void zr_adpcm(const unsigned char *p, int n, int ch, int pred[2], int ix[2], signed char *out)
{
    for (int i = 0; i < n; i++) {
        int c = ch == 2 ? i & 1 : 0, code = p[i >> 1] >> (4 * (i & 1)) & 15, st = steps[ix[c]], d = st >> 3;
        if (code & 4) d += st;
        if (code & 2) d += st >> 1;
        if (code & 1) d += st >> 2;
        int v = pred[c] + (code & 8 ? -d : d);
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        pred[c] = v;
        int k = ix[c] + idxd[code & 7];
        ix[c] = k < 0 ? 0 : k > 88 ? 88 : k;
        out[i] = (signed char)(v >> 8);
    }
}
