/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's parts loaded on demand (zpart.h; the file's format: tools/mkpart.py). Moved from zsvg.c (D113) when
 * the symbols font's rasteriser became the second part (D116). */
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#define ZENIX_LIBC 1
#include "usys.h"
#include "zpart.h"
#include "zweb.h"

#define PARTMAX (512u << 10)            /* a part file at most (the SVG part is about 40 KB, the rasteriser 9 KB) */

static unsigned long be32(const unsigned char *p)
{
    return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 | (unsigned long)p[2] << 8 | p[3];
}

void *zpart_load(const char *path, const struct zpart_imports *imp, const char **why)
{
    int fd = open(path, O_RDONLY);
    *why = 0;
    if (fd < 0) {
        *why = "cannot be read";
        return 0;
    }
    struct stat st;
    unsigned char *f = 0;
    if (fstat(fd, &st) < 0 || st.st_size < 32 || (unsigned long)st.st_size > PARTMAX)
        *why = "is not a part (its size)";
    else if (!(f = malloc((size_t)st.st_size)))
        *why = "does not fit in memory";
    else if (read(fd, f, (size_t)st.st_size) != st.st_size)
        *why = "cannot be read";
    close(fd);
    unsigned long len = (unsigned long)st.st_size;
    unsigned long image = 0, mem = 0, entry = 0, nown = 0, nimp = 0;
    if (!*why) {
        image = be32(f + 4), mem = be32(f + 8), entry = be32(f + 12), nown = be32(f + 16), nimp = be32(f + 20);
        if (memcmp(f, "ZPT1", 4))
            *why = "is not a part";
        else if (be32(f + 24) != *imp->n || be32(f + 28) != *imp->hash)
            *why = "was made for another build of zenith-web";
        else if (image < 4 || image > len - 32 || mem < image || mem > PARTMAX || entry >= image || (entry & 1) ||
                 nown > (len - 32 - image) / 4 || nimp > (len - 32 - image - 4 * nown) / 8)
            *why = "is damaged (its header)";
    }
    unsigned char *b = *why ? 0 : malloc(mem);
    if (!*why && !b)
        *why = "does not fit in memory";
    if (!*why) {
        memcpy(b, f + 32, image);
        memset(b + image, 0, mem - image);
        const unsigned char *r = f + 32 + image;
        for (unsigned long i = 0; i < nown && !*why; i++, r += 4) {
            unsigned long o = be32(r);
            if (o > image - 4 || (o & 1))
                *why = "is damaged (a relocation)";
            else
                *(unsigned long *)(b + o) += (unsigned long)b;
        }
        for (unsigned long i = 0; i < nimp && !*why; i++, r += 8) {
            unsigned long o = be32(r), k = be32(r + 4);
            if (o > image - 4 || (o & 1) || k >= *imp->n)
                *why = "is damaged (a relocation)";
            else
                *(unsigned long *)(b + o) += (unsigned long)imp->tab[k];
        }
    }
    free(f);
    if (*why) {
        free(b);
        return 0;
    }
    sys3(103, 2, 0, 0);                 /* guest(GUEST_CACHE): the code just written, no stale lines or translations */
    zweb_log("part %s loaded at %p (%lu bytes: code at +%lu)", path, (void *)b, mem, entry);
    return b + entry;
}
