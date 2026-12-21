/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's small-block pool (DESIGN D85, docs/d85-browser-memory.md section 4; D87, docs/d87-browser-memory.md):
 * a page is ~100,000 blocks of 4 to 256 bytes (DOM nodes, strings, libcss's data, URLs), and Zenix's allocator gives
 * each an 8-byte header and rounds it up to 16 bytes (1.3 MB of aminet.net's front page). Here they come from slabs:
 * 4 KB blocks of the allocator, each cut into blocks of one size class (4-byte steps up to 64 bytes, 8 up to 128, 16
 * up to 256), no header per block: the slab says the size. A slab is found from a pointer by a binary search in the
 * sorted table of slabs, so free() knows the pool's blocks from every other (the C library's, libzt's, the big ones).
 * Two zones (D87, zpool_zone_set) keep blocks that die early in slabs apart from those that stay.
 * Each slab keeps its own freed blocks (D87: they were one list a class, so a slab was known to be empty only by a
 * walk of every freed block, at a trim), and a class's slabs that have room are on its list. A slab whose last block
 * is freed goes back to the allocator at once, unless it is its class's only slab with room (kept against a
 * malloc/free see-saw; zpool_trim gives those back too): a page's slimming frees thousands of DOM blocks while its
 * boxes are made, and their slabs' memory is the boxes' then, not held until the page is done.
 * Only zenith-web uses it (zmem.c's wrappers); user/zmalloc.c stays as every other program has it.
 * The backing allocator is zpool_sys_alloc/free (zmem.c: __real_malloc/free; the PC's measuring build: its own). */
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "zpool.h"

#define SLAB     4088u                  /* (with the allocator's 8-byte header: 4 KB) */
#define NCLASS   32
struct slab {
    uint8_t cls;
    uint8_t listed;                     /* bit 0: on its class's list of slabs with room; bit 1: its zone */
    uint16_t used;                      /* blocks given out (and not freed) */
    uint16_t fresh;                     /* the offset of the untouched rest (blocks never given out yet) */
    uint16_t freel;                     /* the offset of its first freed block (0: none); each one's first two bytes
                                         * hold the next one's */
    struct slab *next, *prev;           /* its class's list of slabs with room */
};
#define HDR      ((unsigned)(sizeof(struct slab) + 7) & ~7u)  /* a slab's own header (16 bytes on the 68k; the PC's
                                                             * 64-bit pointers make it 24) */
static const uint16_t csize[NCLASS] = {
    4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60, 64,
    72, 80, 88, 96, 104, 112, 120, 128, 144, 160, 176, 192, 208, 224, 240, 256,
};
static struct slab *room[2][NCLASS];    /* each zone's and class's slabs with room (a freed block, an untouched rest) */
static int zone;                        /* the zone new blocks come from (zpool_zone_set) */
static struct slab **tab;               /* every slab, by address */
static unsigned ntab, captab;
static unsigned long pool_bytes;        /* the slabs' bytes (with their allocator headers) */

static inline unsigned cls_of(size_t n)
{
    if (n <= 64) return n ? (unsigned)(n - 1) >> 2 : 0;
    if (n <= 128) return 16 + ((unsigned)(n - 65) >> 3);
    return 24 + ((unsigned)(n - 129) >> 4);
}

/* the index in tab of the last slab starting at or below p (ntab if none) */
static inline unsigned slab_ix(const char *c)
{
    unsigned lo = 0, hi = ntab;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if ((char *)tab[mid] <= c) lo = mid + 1;
        else hi = mid;
    }
    return lo ? lo - 1 : ntab;
}
/* (D118) the slabs found last, by the 4 KB page of the pointer: a script's short-lived objects (an array made and
 * freed in a loop) look up the same few slabs again and again, three to five times a block (its size for QuickJS's
 * count and zjs.c's, then its free); the binary search over thousands of slabs was a good part of a JavaScript
 * object's cost on the 68k. An entry is cleared when its slab goes back to the allocator. */
#define NHIT 64
static struct slab *hit[NHIT];
#define HIT(c) (((uintptr_t)(c) >> 12) & (NHIT - 1))

/* the slab holding p, or 0 */
static inline struct slab *slab_of(const void *p)
{
    const char *c = p;
    struct slab *s = hit[HIT(c)];
    if (s && c >= (char *)s + HDR && c < (char *)s + SLAB)
        return s;
    if (!ntab || c < (char *)tab[0] || c >= (char *)tab[ntab - 1] + SLAB)
        return 0;
    s = tab[slab_ix(c)];
    if (c >= (char *)s + HDR && c < (char *)s + SLAB) {
        hit[HIT(c)] = s;
        return s;
    }
    return 0;
}

#define ZONE(s) ((s)->listed >> 1)
static void list_add(struct slab *s)
{
    struct slab **h = &room[ZONE(s)][s->cls];
    s->prev = 0;
    if ((s->next = *h)) s->next->prev = s;
    *h = s;
    s->listed |= 1;
}
static void list_del(struct slab *s)
{
    if (s->prev) s->prev->next = s->next;
    else room[ZONE(s)][s->cls] = s->next;
    if (s->next) s->next->prev = s->prev;
    s->listed &= ~1;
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
    s->cls = (uint8_t)k, s->used = 0, s->fresh = HDR, s->freel = 0, s->listed = (uint8_t)(zone << 1);
    unsigned i = ntab;
    while (i && tab[i - 1] > s) {       /* (sorted insert: new slabs mostly come at the end) */
        tab[i] = tab[i - 1];
        i--;
    }
    tab[i] = s;
    ntab++;
    pool_bytes += SLAB + 8;
    list_add(s);
    return s;
}

/* a slab with no block in use back to the allocator */
static void slab_free(struct slab *s)
{
    unsigned i = slab_ix((const char *)s);
    for (unsigned h = 0; h < NHIT; h++)
        if (hit[h] == s) hit[h] = 0;
    if (s->listed & 1) list_del(s);
    memmove(tab + i, tab + i + 1, (ntab - i - 1) * sizeof *tab);
    ntab--;
    pool_bytes -= SLAB + 8;
    zpool_sys_free(s);
}

void *zpool_alloc(size_t n)
{
    if (n > ZPOOL_MAX) return 0;
    unsigned k = cls_of(n), j;
    struct slab **r = room[zone], *s = r[k];
    char *p;
    if (!s || !s->freel)                /* none freed in its own class: a freed block of the next two classes up first */
        for (j = k + 1; j <= k + 2 && j < NCLASS; j++)
            if (r[j] && r[j]->freel) {
                s = r[j];
                k = j;
                break;
            }
    if (!s && !(s = slab_new(k))) return 0;
    if (s->freel) {
        p = (char *)s + s->freel;
        s->freel = *(uint16_t *)p;
        ((uint16_t *)p)[1] = 0;         /* (the freed mark gone) */
    } else {
        p = (char *)s + s->fresh;
        s->fresh += csize[k];
    }
    s->used++;
    if (!s->freel && s->fresh + csize[k] > SLAB)
        list_del(s);                    /* full */
    return p;
}

/* is p (marked freed) on its slab's list of freed blocks? */
static int on_freel(const struct slab *s, const char *p)
{
    unsigned n = 0;
    for (uint16_t o = s->freel; o && n < SLAB / 4; n++, o = *(const uint16_t *)((const char *)s + o))
        if ((const char *)s + o == p)
            return 1;
    return 0;
}
void (*zpool_bad)(const void *p, int why);   /* (zmem.c) told of a block freed twice (1) or not a block's start (2) */

/* -> 1 p was the pool's (freed; or a bad free reported and ignored), 0 not the pool's. A freed block's second half
 * word holds FREED (its first the next freed block's offset), so a free of a block already free is caught: the mark
 * alone could be the page's data, the slab's list says for sure */
#define FREED 0x5a46u
int zpool_free(void *p)
{
    struct slab *s = slab_of(p);
    if (!s) return 0;
    unsigned off = (unsigned)((char *)p - (char *)s);
    if ((off - HDR) % csize[s->cls] || off >= s->fresh || (((uint16_t *)p)[1] == FREED && on_freel(s, p))) {
        if (zpool_bad) zpool_bad(p, off >= s->fresh || (off - HDR) % csize[s->cls] ? 2 : 1);
        return 1;                       /* (ignored: the slab's lists stay whole) */
    }
    ((uint16_t *)p)[1] = FREED;
    *(uint16_t *)p = s->freel;
    s->freel = (uint16_t)((char *)p - (char *)s);
    if (!--s->used && (room[ZONE(s)][s->cls] != s || s->next)) {
        slab_free(s);                   /* empty, and not its class's only slab with room */
        return 1;
    }
    if (!(s->listed & 1)) list_add(s);
    return 1;
}

/* -> the block's size class (bytes it can hold), 0 not the pool's */
size_t zpool_size(const void *p)
{
    struct slab *s = slab_of(p);
    return s ? csize[s->cls] : 0;
}

/* the slabs kept empty (at most one a class) back to the allocator -> the bytes given back */
unsigned long zpool_trim(void)
{
    unsigned long back = 0;
    for (unsigned k = 0; k < 2 * NCLASS; k++)
        for (struct slab *s = room[k / NCLASS][k % NCLASS], *nx; s; s = nx) {
            nx = s->next;
            if (!s->used) {
                slab_free(s);
                back += SLAB + 8;
            }
        }
    return back;
}

unsigned long zpool_held(void) { return pool_bytes; }

/* (DESIGN D87) the zone new blocks come from: 0 the usual one, 1 the blocks a page's slimming lets go early (zslim.c,
 * told by libdom's parser what it makes: text, the attributes of elements not kept, inline elements), so that their
 * slabs empty while the boxes are made and the boxes get that memory */
void zpool_zone_set(int z) { zone = z ? 1 : 0; }

#ifdef ZPOOL_STATS
/* (a measuring build of tools/host/zweb-replay.c only) each zone's and class's slabs; the zone of p's slab */
#include <stdio.h>
void zpool_stats(void)
{
    for (unsigned z = 0; z < 2; z++) {
        unsigned long sl[NCLASS] = { 0 }, us[NCLASS] = { 0 };
        for (unsigned i = 0; i < ntab; i++)
            if (ZONE(tab[i]) == z) { sl[tab[i]->cls]++; us[tab[i]->cls] += tab[i]->used; }
        for (unsigned k = 0; k < NCLASS; k++)
            if (sl[k]) printf("zone %u class %3u: %4lu slabs, %6lu blocks in use of %6lu (%lu KB unused)\n", z, csize[k],
                              sl[k], us[k], sl[k] * ((SLAB - HDR) / csize[k]),
                              (sl[k] * (SLAB - HDR) - us[k] * csize[k]) / 1024);
    }
}
int zpool_zone_of(const void *p) { struct slab *s = slab_of(p); return s ? ZONE(s) : -1; }
#endif
