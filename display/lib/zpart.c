/* SPDX-License-Identifier: GPL-2.0-only */
/* A program's parts loaded on demand (zpart.h; the file's format: tools/mkpart.py). Moved from zsvg.c (D113) when
 * the symbols font's rasteriser became the second part (D116), from ports/netsurf when Zenith Office became the
 * second program with parts (D127): built with the C library (zenith-web) or libz (the rest). (D120, docs/d120-js-module.md 3.1) Read as it is
 * placed: the 32-byte header, the image straight into the part's memory, then the relocations through a 4 KB
 * buffer, so the JS part's load (about 1 MB) never holds the file twice. */
#ifdef ZPART_HOST
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define sys_open(p, f) open(p, f)
#define sys_read(fd, b, n) read(fd, b, n)
#define sys_close(fd) close(fd)
#define sys_lseek(fd, o, w) lseek(fd, o, w)
#else
#include "libz.h"
#endif
#include "zpart.h"

typedef __UINTPTR_TYPE__ uptr;
typedef __UINT32_TYPE__ word;
#define PARTMAX (512u << 10)            /* a part file at most by default (the SVG part is about 40 KB, the rasteriser 9 KB) */
#define CHUNK 4096u                     /* the relocations read this much at a time (a multiple of 8 and of 4) */

#define NLOADED 8                       /* the parts whose memory zpart_unload can find */
static struct { void *base, *entry; } loaded[NLOADED];
void (*zpart_log)(const char *path, void *at, unsigned long mem, unsigned long entry);

static unsigned long be32(const unsigned char *p)
{
    return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 | (unsigned long)p[2] << 8 | p[3];
}

static int readall(int fd, void *b, unsigned long n)
{
    unsigned char *p = b;
    while (n) {
        long r = sys_read(fd, p, n > 65536 ? 65536u : (unsigned)n);
        if (r <= 0)
            return -1;
        p += r, n -= (unsigned long)r;
    }
    return 0;
}

struct hdr { unsigned long len, image, mem, entry, nown, nimp; };

/* the file opened and its header checked against imp -> fd, or -1 and *why */
static int open_part(const char *path, const struct zpart_imports *imp, struct hdr *h, const char **why)
{
    unsigned long max = imp->max ? imp->max : PARTMAX;
    int fd = sys_open(path, O_RDONLY);
    *why = 0;
    if (fd < 0) {
        *why = "cannot be read";
        return -1;
    }
    unsigned char f[32];
    long size = sys_lseek(fd, 0, 2);
    if (size < 32 || (unsigned long)size > max || sys_lseek(fd, 0, 0) != 0)
        *why = "is not a part (its size)";
    else if (readall(fd, f, 32) < 0)
        *why = "cannot be read";
    if (!*why) {
        h->len = (unsigned long)size;
        h->image = be32(f + 4), h->mem = be32(f + 8), h->entry = be32(f + 12), h->nown = be32(f + 16);
        h->nimp = be32(f + 20);
        unsigned long rest = h->len - 32;
        if (memcmp(f, "ZPT1", 4))
            *why = "is not a part";
        else if (be32(f + 24) != *imp->n || be32(f + 28) != *imp->hash)
            *why = "was made for another build of this program";
        else if (h->image < 4 || h->image > rest || h->mem < h->image || h->mem > max || h->entry >= h->image ||
                 (h->entry & 1) || h->nown > (rest - h->image) / 4 || h->nimp > (rest - h->image - 4 * h->nown) / 8)
            *why = "is damaged (its header)";
    }
    if (*why) {
        sys_close(fd);
        return -1;
    }
    return fd;
}

unsigned long zpart_mem(const char *path, const struct zpart_imports *imp, const char **why)
{
    struct hdr h;
    int fd = open_part(path, imp, &h, why);
    if (fd < 0)
        return 0;
    sys_close(fd);
    return h.mem;
}

void *zpart_load(const char *path, const struct zpart_imports *imp, const char **why)
{
    struct hdr h;
    int fd = open_part(path, imp, &h, why);
    if (fd < 0)
        return 0;
    unsigned char *b = malloc(h.mem), *r = b ? malloc(CHUNK) : 0;
    if (!b || !r)
        *why = "does not fit in memory";
    else if (readall(fd, b, h.image) < 0)
        *why = "cannot be read";
    if (!*why)
        memset(b + h.image, 0, h.mem - h.image);
    /* the own relocations (4 bytes each), then the program's (8 bytes: offset, index), read a CHUNK at a time */
    for (int pass = 0; pass < 2 && !*why; pass++) {
        unsigned long left = pass ? h.nimp : h.nown, sz = pass ? 8 : 4;
        while (left && !*why) {
            unsigned long n = left < CHUNK / sz ? left : CHUNK / sz;
            if (readall(fd, r, n * sz) < 0) {
                *why = "cannot be read";
                break;
            }
            for (unsigned long i = 0; i < n; i++) {
                const unsigned char *q = r + i * sz;
                unsigned long o = be32(q), k = pass ? be32(q + 4) : 0;
                if (o > h.image - 4 || (o & 1) || (pass && k >= *imp->n)) {
                    *why = "is damaged (a relocation)";
                    break;
                }
                *(word *)(void *)(b + o) += pass ? (word)(uptr)imp->tab[k] : (word)(uptr)b;   /* (the PC's test: the low words) */
            }
            left -= n;
        }
    }
    sys_close(fd);
    free(r);
    if (*why) {
        free(b);
        return 0;
    }
#ifndef ZPART_HOST
    sys3(103, 2, 0, 0);                 /* guest(GUEST_CACHE): the code just written, no stale lines or translations */
#endif
    if (zpart_log)
        zpart_log(path, b, h.mem, h.entry);
    for (int i = 0; i < NLOADED; i++)
        if (!loaded[i].base) { loaded[i].base = b; loaded[i].entry = b + h.entry; break; }
    return b + h.entry;
}
void zpart_unload(void *entry)
{
    for (int i = 0; i < NLOADED && entry; i++)
        if (loaded[i].entry == entry) { free(loaded[i].base); loaded[i].base = loaded[i].entry = 0; return; }
}
