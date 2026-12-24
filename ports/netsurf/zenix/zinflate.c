/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's gzip and deflate bodies (zinflate.h): gzip's header read byte by byte (RFC 1952: 1f 8b 08 FLG, MTIME
 * XFL OS, then FLG's optional fields), then miniz's tinfl (the kit exports tinfl_decompress: no copy in the program)
 * over a 32 KB window that wraps, each piece of output handed on as it comes. gzip's trailer (CRC-32 and size) is
 * checked at the end (a nibble table: 64 bytes), zlib's Adler-32 by tinfl. */
#include <stdlib.h>
#include <string.h>
#include "miniz_tinfl.h"
#include "zinflate.h"

struct zinflate {
    int gz, flg, xl, skip, started, done;   /* gz: the header's state (0 read); skip: bytes of a field left */
    size_t wpos;
    unsigned crc, size, ntr;
    unsigned char tr[8];                /* gzip's trailer */
    tinfl_decompressor d;
    unsigned char win[TINFL_LZ_DICT_SIZE];
};

unsigned zcrc32(unsigned crc, const void *p, unsigned n);   /* libz's (user/zcrc.c), through /lib/libzt.1 */

/* gzip's trailer: its bytes gathered; at the end (more false) checked -> ZINF_OK, ZINF_BAD */
static int trailer(struct zinflate *z, int enc, const unsigned char *in, size_t left, bool more)
{
    if (enc != 1)
        return ZINF_OK;
    while (left-- && z->ntr < 8)
        z->tr[z->ntr++] = *in++;
    if (more)
        return ZINF_OK;
    if (z->ntr < 8)
        return ZINF_BAD;
    unsigned c = (unsigned)z->tr[0] | (unsigned)z->tr[1] << 8 | (unsigned)z->tr[2] << 16 | (unsigned)z->tr[3] << 24,
             n = (unsigned)z->tr[4] | (unsigned)z->tr[5] << 8 | (unsigned)z->tr[6] << 16 | (unsigned)z->tr[7] << 24;
    return c == z->crc && n == z->size ? ZINF_OK : ZINF_BAD;
}

void zinflate_free(struct zinflate **z)
{
    free(*z);
    *z = 0;
}

int zinflate(struct zinflate **zp, int enc, const unsigned char *in, size_t left, bool more,
             int (*out)(void *u, const unsigned char *p, size_t n), void *u)
{
    struct zinflate *z = *zp;
    if (!z) {
        if (!(z = *zp = malloc(sizeof *z)))
            return ZINF_NOMEM;
        memset(z, 0, offsetof(struct zinflate, win));
        tinfl_init(&z->d);
        z->gz = enc == 1 ? 1 : 0;
    }
    if (z->done)
        return trailer(z, enc, in, left, more);
    while (z->gz) {
        if (z->gz == 6 && !(z->flg & 4)) z->gz = 10;        /* (the states that take no byte) */
        if (z->gz == 10 && !(z->flg & 8)) z->gz = 11;
        if (z->gz == 11 && !(z->flg & 16)) z->gz = 12;
        if (z->gz == 12) {
            if (!(z->flg & 2)) { z->gz = 0; break; }
            z->skip = 2;
            z->gz = 13;
        }
        if (!left)
            break;
        unsigned c = *in++;
        left--;
        if (z->skip) {
            if (--z->skip == 0)
                z->gz = z->gz == 5 ? 6 : z->gz == 9 ? 10 : z->gz == 13 ? 0 : z->gz;
            continue;
        }
        switch (z->gz) {
        case 1: if (c != 0x1f) return ZINF_BAD; z->gz = 2; break;
        case 2: if (c != 0x8b) return ZINF_BAD; z->gz = 3; break;
        case 3: if (c != 8) return ZINF_BAD; z->gz = 4; break;
        case 4: z->flg = (int)c; z->skip = 6; z->gz = 5; break;
        case 6: z->xl = (int)c; z->gz = 7; break;
        case 7: z->skip = z->xl | (int)c << 8; z->gz = z->skip ? 9 : 10; break;
        case 10: if (!c) z->gz = 11; break;
        case 11: if (!c) z->gz = 12; break;
        }
    }
    if (z->gz)
        return more ? ZINF_OK : ZINF_BAD;
    if (!z->started && left) {          /* "deflate": zlib's header (CMF, FLG: a multiple of 31), or raw */
        z->started = 1;
        if (enc == 2 && (in[0] & 0x0F) == 8 && ((in[0] << 8) | (left > 1 ? in[1] : 0)) % 31 == 0)
            z->started = 2;
    }
    for (int pending = 0; left || !more || pending; ) {
        size_t ib = left, ob = sizeof z->win - z->wpos;
        tinfl_status st = tinfl_decompress(&z->d, in, &ib, z->win, z->win + z->wpos, &ob,
                                           (z->started == 2 ? TINFL_FLAG_PARSE_ZLIB_HEADER : 0) |
                                           (more ? TINFL_FLAG_HAS_MORE_INPUT : 0));
        in += ib;
        left -= ib;
        if (ob) {
            if (enc == 1) {
                z->crc = zcrc32(z->crc, z->win + z->wpos, (unsigned)ob);
                z->size += (unsigned)ob;
            }
            if (out(u, z->win + z->wpos, ob))
                return ZINF_STOP;
            z->wpos = (z->wpos + ob) & (sizeof z->win - 1);
        }
        pending = st == TINFL_STATUS_HAS_MORE_OUTPUT;
        if (st == TINFL_STATUS_DONE) {
            z->done = 1;
            return trailer(z, enc, in, left, more);
        }
        if (st < 0)
            return ZINF_BAD;
        if (st == TINFL_STATUS_NEEDS_MORE_INPUT && !left)
            return more ? ZINF_OK : ZINF_BAD;
    }
    return ZINF_OK;
}
