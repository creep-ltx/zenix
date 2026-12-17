/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's small-block pool (DESIGN D85, docs/d85-browser-memory.md section 4): a page is ~100,000 blocks of 4 to
 * 256 bytes (DOM nodes, strings, libcss's data, URLs), and Zenix's allocator gives each an 8-byte header and rounds it
 * up to 16 bytes (1.3 MB of aminet.net's front page). Here they come from slabs: 4 KB blocks of the allocator, each
 * cut into blocks of one size class (4-byte steps up to 64 bytes, 8 up to 128, 16 up to 256), no header per block: the
 * slab says the size. A slab is found from a pointer by a binary search in the sorted table of slabs, so free() knows
 * the pool's blocks from every other (the C library's, libzt's, the big ones). A slab whose blocks are all free again
 * goes back to the allocator when the pool is trimmed (zpool_trim: at the low-memory path and after a page is done).
 * Only zenith-web uses it (zmem.c's wrappers); user/zmalloc.c stays as every other program has it.
 * The backing allocator is zpool_sys_alloc/free (zmem.c: __real_malloc/free; the PC's measuring build: its own). */
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "zpool.h"

#define SLAB     4088u                  /* (with the allocator's 8-byte header: 4 KB) */
#define HDR      8u                     /* a slab's own header: its class, its blocks in use, its untouched rest */
#define NCLASS   32
struct slab {
    uint8_t cls;
    uint8_t pad;
    uint16_t used;                      /* blocks given out (and not freed) */
    uint16_t fresh;                     /* the offset of the untouched rest (blocks never given out yet) */
    uint16_t pad2;
};
static const uint16_t csize[NCLASS] = {
    4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60, 64,
    72, 80, 88, 96, 104, 112, 120, 128, 144, 160, 176, 192, 208, 224, 240, 256,
};
static void *freel[NCLASS];             /* each class's freed blocks (the next one in the block's first word) */
static struct slab *cur[NCLASS];        /* each class's slab with an untouched rest */
static struct slab **tab;               /* every slab, by address */
static unsigned ntab, captab;
static unsigned long pool_bytes;        /* the slabs' bytes (with their allocator headers) */

static inline unsigned cls_of(size_t n)
{
    if (n <= 64) return n ? (unsigned)(n - 1) >> 2 : 0;
    if (n <= 128) return 16 + ((unsigned)(n - 65) >> 3);
    return 24 + ((unsigned)(n - 129) >> 4);
}

/* the slab holding p, or 0 */
static inline struct slab *slab_of(const void *p)
{
    unsigned lo = 0, hi = ntab;
    const char *c = p;
    if (!ntab || c < (char *)tab[0] || c >= (char *)tab[ntab - 1] + SLAB)
        return 0;
    while (lo < hi) {                   /* the last slab starting at or below p */
        unsigned mid = (lo + hi) / 2;
        if ((char *)tab[mid] <= c) lo = mid + 1;
        else hi = mid;
    }
    struct slab *s = lo ? tab[lo - 1] : 0;
    return s && c >= (char *)s + HDR && c < (char *)s + SLAB ? s : 0;
}

static struct slab *slab_new(unsigned k)
{
    if (ntab == captab) {
        unsigned nc = captab ? captab * 2 : 256;
        struct slab **t = zpool_sys_alloc(nc * sizeof *t);
        if (!t) return 0;
        if (tab) {
            memcpy(t, tab, ntab * sizeof *t);
            zpool_sys_free(tab);
        }
        tab = t, captab = nc;
    }
    struct slab *s = zpool_sys_alloc(SLAB);
    if (!s) return 0;
    s->cls = (uint8_t)k, s->used = 0, s->fresh = HDR;
    unsigned i = ntab;
    while (i && tab[i - 1] > s) {       /* (sorted insert: new slabs mostly come at the end) */
        tab[i] = tab[i - 1];
        i--;
    }
    tab[i] = s;
    ntab++;
    pool_bytes += SLAB + 8;
    return s;
}

void *zpool_alloc(size_t n)
{
    if (n > ZPOOL_MAX) return 0;
    unsigned k = cls_of(n);
    void *p = freel[k];
    if (p) {
        freel[k] = *(void **)p;
        slab_of(p)->used++;
        return p;
    }
    struct slab *s = cur[k];
    if (!s || s->fresh + csize[k] > SLAB) {
        if (!(s = cur[k] = slab_new(k))) return 0;
    }
    p = (char *)s + s->fresh;
    s->fresh += csize[k];
    s->used++;
    return p;
}

/* -> 1 p was the pool's (freed), 0 not the pool's */
int zpool_free(void *p)
{
    struct slab *s = slab_of(p);
    if (!s) return 0;
    *(void **)p = freel[s->cls];
    freel[s->cls] = p;
    s->used--;
    return 1;
}

/* -> the block's size class (bytes it can hold), 0 not the pool's */
size_t zpool_size(const void *p)
{
    struct slab *s = slab_of(p);
    return s ? csize[s->cls] : 0;
}

/* slabs whose blocks are all free go back to the allocator: their blocks taken off the free lists first ->
 * the bytes given back */
unsigned long zpool_trim(void)
{
    unsigned long back = 0;
    int any = 0;
    for (unsigned i = 0; i < ntab; i++)
        if (!tab[i]->used) any = 1;
    if (!any) return 0;
    for (unsigned k = 0; k < NCLASS; k++) {
        void **pp = &freel[k];
        while (*pp) {
            struct slab *s = slab_of(*pp);
            if (!s->used) *pp = **(void ***)pp;
            else pp = (void **)*pp;
        }
        if (cur[k] && !cur[k]->used) cur[k] = 0;
    }
    unsigned j = 0;
    for (unsigned i = 0; i < ntab; i++) {
        if (!tab[i]->used) {
            zpool_sys_free(tab[i]);
            back += SLAB + 8;
        } else
            tab[j++] = tab[i];
    }
    ntab = j;
    pool_bytes -= back;
    return back;
}

unsigned long zpool_held(void) { return pool_bytes; }
