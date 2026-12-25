/* SPDX-License-Identifier: GPL-2.0-only */
/* A deflate compressor (RFC 1951) made for the 68k (zdefl.c; DESIGN D71 12, docs/d71-zenith-tools.md): one hash entry a
 * slot (no chains), the last distance tried first, matches compared four bytes at a time, a faster step through bytes
 * that do not match. Raw deflate out through a callback; the caller wraps it (zlib for PNG, gzip, zip). About 100-140 KB
 * of memory while it works (140 KB at level 2), nothing kept after zdefl_free. */
#pragma once

/* levels: 0 stored (no compression), 1 fast (the fixed Huffman codes), 2 normal (each block's own Huffman codes: about
 * 10-15% smaller than 1 on screens, a little slower). A third level (one byte of lazy matching) was tried on the PC and
 * made screens larger, not smaller: left out. */
#define ZDEFL_LEVELS 3
#define ZDEFL_DEFAULT 2

struct zdefl;
/* -> 0 (no memory); out returns 0 or < 0 (the stream fails with that) */
struct zdefl *zdefl_new(int level, int (*out)(void *ctx, const void *p, unsigned n), void *ctx);
int zdefl_write(struct zdefl *z, const void *p, unsigned n);   /* -> 0, < 0 */
unsigned char *zdefl_room(struct zdefl *z, unsigned n);   /* room for n bytes written in place (0: an error) */
int zdefl_commit(struct zdefl *z, unsigned n);  /* ... and they are the stream's next */
int zdefl_repeat(struct zdefl *z, unsigned n);   /* the last n bytes once more (a PNG row like the one above) */
int zdefl_finish(struct zdefl *z);      /* the last block written -> 0, < 0 */
void zdefl_free(struct zdefl *z);
unsigned zdefl_adler(unsigned adler, const void *p, unsigned n);   /* zlib's check (start with 1) */
unsigned zcrc32(unsigned crc, const void *p, unsigned n);          /* gzip's, zip's and PNG's CRC-32 (start with 0): libz's */
#define zdefl_crc zcrc32
