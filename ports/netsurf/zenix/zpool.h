/* SPDX-License-Identifier: GPL-2.0-only */
/* zpool.c: zenith-web's small-block pool (DESIGN D85) */
#ifndef ZPOOL_H
#define ZPOOL_H
#include <stddef.h>
#define ZPOOL_MAX 256u                  /* blocks up to this many bytes come from the pool */
void *zpool_alloc(size_t n);            /* -> a block of at least n (<= ZPOOL_MAX) bytes, 0 when memory is out */
int zpool_free(void *p);                /* -> 1 p was the pool's (freed), 0 not the pool's */
size_t zpool_size(const void *p);       /* -> the bytes p's block holds, 0 not the pool's */
extern void (*zpool_bad)(const void *p, int why);  /* told of a free of a pool block already free (1) or of a place
                                                     * inside a slab that is no block's start (2); it is ignored */
unsigned long zpool_trim(void);         /* empty slabs back to the allocator -> the bytes given back */
unsigned long zpool_held(void);         /* the slabs' bytes */
void zpool_zone_set(int z);             /* (D87) new blocks from zone z: 1 those a page's slimming lets go early, 0 the rest */
/* the allocator under the pool (the program's) */
void *zpool_sys_alloc(size_t n);
void zpool_sys_free(void *p);
#endif
