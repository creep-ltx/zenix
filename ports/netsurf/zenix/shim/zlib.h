/* SPDX-License-Identifier: GPL-2.0-only */
/* The part of zlib's interface NetSurf's core names (utils/hashtable.c: the messages file): gzopen/gzgets/gzclose
 * read a plain file (Zenix installs the messages unpacked, docs/d82-browser.md section 3); inflate refuses (no
 * gzip-packed messages are built in). zenix/zlib.c. */
#pragma once
#include <stddef.h>
#define Z_NULL 0
#define Z_OK 0
#define Z_STREAM_END 1
#define Z_NO_FLUSH 0
#define Z_DATA_ERROR (-3)
#define MAX_WBITS 15
typedef struct z_stream_s {
    const unsigned char *next_in; unsigned avail_in; unsigned long total_in;
    unsigned char *next_out; unsigned avail_out; unsigned long total_out;
    void *zalloc, *zfree, *opaque;
} z_stream;
typedef struct zgz *gzFile;
int inflateInit2(z_stream *s, int bits);
int inflate(z_stream *s, int flush);
int inflateEnd(z_stream *s);
gzFile gzopen(const char *path, const char *mode);
char *gzgets(gzFile f, char *buf, int len);
int gzclose(gzFile f);
