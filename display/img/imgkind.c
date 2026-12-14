/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith's picture library (display/img/img.h): a picture's format by its first bytes, as the decoders check them
 * (JPEG's SOI and a marker, PNG's signature, BMP's "BM", IFF's FORM ... ILBM, GIF87a/89a), naming the decoder program
 * /lib/img/NAME. Its own file: a program that starts the decoders links this and none of them. */
#include "img.h"

const char *img_kind(const unsigned char *f, unsigned n)
{
    static const unsigned char png[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    if (n >= 3 && f[0] == 0xFF && f[1] == 0xD8 && f[2] == 0xFF)
        return "jpeg";
    if (n >= 8) {
        int k = 0;
        while (k < 8 && f[k] == png[k]) k++;
        if (k == 8)
            return "png";
    }
    if (n >= 26 && f[0] == 'B' && f[1] == 'M')
        return "bmp";
    if (n >= 12 && f[0] == 'F' && f[1] == 'O' && f[2] == 'R' && f[3] == 'M' && f[8] == 'I' && f[9] == 'L' &&
        f[10] == 'B' && f[11] == 'M')
        return "ilbm";
    if (n >= 6 && f[0] == 'G' && f[1] == 'I' && f[2] == 'F' && f[3] == '8' && (f[4] == '7' || f[4] == '9') &&
        f[5] == 'a')
        return "gif";
    return 0;
}
