/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's low-memory path (docs/d82-browser.md section 12): NetSurf's sources stay unchanged, so the allocator's
 * three entry points are wrapped at the link (netsurf.mk: -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc; every
 * object of the program, the C library's included, calls these). A request that fails gives the reserve back and is
 * tried once more (a big one, a picture's, is not: it is left out); the flag it leaves is seen by the program's loop (zmem_low), which empties NetSurf's caches there,
 * outside the allocator and outside whatever NetSurf was doing, says so in the window and takes the reserve again.
 * Without this, a page whose style sheet could not be made was drawn without it and nothing was said (section 11). */
#include <malloc.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "zpool.h"
#include <zenix.h>
#include "usys.h"
#include "zweb.h"

#define RESERVE (128u << 10)
#define BIG     (256u << 10)           /* a request this big that fails is one picture's: the reserve stays */

void *__real_malloc(size_t n);
void *__real_calloc(size_t k, size_t n);
void *__real_realloc(void *p, size_t n);
void __real_free(void *p);
size_t __real_malloc_usable_size(void *p);

/* (DESIGN D85) blocks up to ZPOOL_MAX bytes come from the small-block pool (zpool.c: no header per block, 4-byte
 * steps), the rest from the allocator; free, realloc and malloc_usable_size know the pool's blocks */
void *zpool_sys_alloc(size_t n) { return __real_malloc(n); }
void zpool_sys_free(void *p) { __real_free(p); }
static void *get(size_t n)
{
    void *p;
    if (n <= ZPOOL_MAX && (p = zpool_alloc(n)))
        return p;
    return __real_malloc(n);
}
static void *getz(size_t k, size_t n)
{
    void *p;
    if (k && n <= ZPOOL_MAX / k && (p = zpool_alloc(k * n))) {
        memset(p, 0, k * n);
        return p;
    }
    return __real_calloc(k, n);
}
static void *reget(void *o, size_t n)
{
    size_t z = o ? zpool_size(o) : 0;
    if (!z)
        return o ? __real_realloc(o, n) : get(n);
    if (n <= z)
        return o;
    void *p = get(n);
    if (p) {
        memcpy(p, o, z);
        zpool_free(o);
    }
    return p;
}
size_t __wrap_malloc_usable_size(void *p)
{
    size_t z = p ? zpool_size(p) : 0;
    return z ? z : __real_malloc_usable_size(p);
}

/* (-v) the bytes in use, as the allocator sizes them (its 8-byte header not counted), and the blocks: the page's own
 * memory, not the chunks the allocator holds */
int zmem_counting;
static unsigned long in_use, in_blocks, in_peak;
/* (ZWEB_MEMPROF=1 at the build: the bytes allocated by each caller, said by zmem_profile; a measuring build only) */
#ifdef ZWEB_MEMPROF
/* the live bytes of each caller: a block's caller found again at its free through a table of blocks (4 MB: a
 * measuring build on a big machine only) */
#define NCALLER 2048
#define NLIVE (1u << 19)
static struct { void *who; long bytes, blocks; } caller[NCALLER];
static struct { void *p; unsigned short c; unsigned n; } *live;
static unsigned short caller_of(void *who)
{
    unsigned i = ((unsigned long)who >> 1) % NCALLER;
    for (unsigned k = 0; k < NCALLER; k++, i = (i + 1) % NCALLER)
        if (caller[i].who == who || !caller[i].who) {
            caller[i].who = who;
            return (unsigned short)i;
        }
    return 0;
}
static void live_add(void *p, void *who)
{
    if (!live && !(live = __real_calloc(NLIVE, sizeof *live)))
        return;
    unsigned c = caller_of(who), i = ((unsigned long)p >> 3) % NLIVE, n = malloc_usable_size(p);
    for (unsigned k = 0; k < NLIVE && live[i].p && live[i].p != (void *)1; k++)
        i = (i + 1) % NLIVE;
    if (live[i].p && live[i].p != (void *)1)
        return;                         /* (full: this block is not counted) */
    live[i].p = p, live[i].c = (unsigned short)c, live[i].n = n;
    caller[c].bytes += n, caller[c].blocks++;
}
static void live_sub(void *p)
{
    if (!live || !p)
        return;
    unsigned i = ((unsigned long)p >> 3) % NLIVE;
    for (unsigned k = 0; k < NLIVE && live[i].p; k++, i = (i + 1) % NLIVE)
        if (live[i].p == p) {
            caller[live[i].c].bytes -= live[i].n, caller[live[i].c].blocks--;
            live[i].p = (void *)1;      /* (a tombstone: the probe chains stay whole) */
            live[i].n = 0;
            return;
        }
}
void zmem_profile(void)
{
    extern int main(int, char **);
    long shown[NCALLER] = { 0 };
    for (int t = 0; t < 40; t++) {
        int best = -1;
        for (int i = 0; i < NCALLER; i++)
            if (caller[i].who && !shown[i] && (best < 0 || caller[i].bytes > caller[best].bytes))
                best = i;
        if (best < 0 || caller[best].bytes <= 0)
            break;
        shown[best] = 1;
        zweb_log("memprof: main%+ld %ld bytes in %ld blocks", (long)((char *)caller[best].who - (char *)main),
                 caller[best].bytes, caller[best].blocks);
    }
}
#define BY_CALLER(p) live_add(p, __builtin_return_address(0))
#define LIVE_SUB(p) live_sub(p)
#else
void zmem_profile(void) {}
#define BY_CALLER(p) ((void)0)
#define LIVE_SUB(p) ((void)0)
#endif

static void count_add(void *p)
{
    if (p && zmem_counting) {
        in_use += malloc_usable_size(p);
        in_blocks++;
        if (in_use > in_peak) in_peak = in_use;
    }
}
static void count_sub(void *p)
{
    if (p && zmem_counting)
        LIVE_SUB(p);
    if (p && zmem_counting && in_blocks) {
        size_t n = malloc_usable_size(p);
        in_use = in_use > n ? in_use - n : 0;
        in_blocks--;
    }
}
/* A free of a block already free or of a pointer no allocator gave out: said with its caller (as an offset from main,
 * for addr2line on the .uelf), the first few times, and ignored. The allocator's blocks are 8-aligned, so an unaligned
 * pointer outside the pool is no block at all; one freed twice in the pool is caught by zpool.c's mark (D109: a page
 * stuck at "Fetching" freed one place once a second for minutes, and the kernel stopped soon after) */
static void *free_caller;
static unsigned bad_frees;
static void bad_free(const void *p, int why)
{
    extern int main(int, char **);
    if (bad_frees++ < 8)
        dprintf(2, "zenith-web: free(%p): %s, called from main%+ld: ignored\n", p,
                 why == 1 ? "freed already" : why == 2 ? "inside a block" : "no allocator gave out",
                 (long)((char *)free_caller - (char *)main));
}
void __wrap_free(void *p)
{
    if (!p) return;
    free_caller = __builtin_return_address(0);
    if (!zpool_bad) zpool_bad = bad_free;
    if (!zmem_counting) {               /* (the usual path: one look-up in the pool's table) */
        if (zpool_free(p)) return;
        if ((unsigned long)p & 7) { bad_free(p, 0); return; }
        __real_free(p);
        return;
    }
    if (zpool_size(p)) {                /* (the pool's: counted, then freed, unless it is bad) */
        count_sub(p);
        zpool_free(p);
        return;
    }
    if ((unsigned long)p & 7) {
        bad_free(p, 0);
        return;
    }
    count_sub(p);
    __real_free(p);
}
void zmem_in_use(unsigned long *bytes, unsigned long *blocks, unsigned long *peak)
{
    *bytes = in_use;
    *blocks = in_blocks;
    *peak = in_peak;
}

static void *reserve;
static volatile int low, lost;          /* the reserve was used; a request failed even after it */
static volatile size_t lost_n;          /* the biggest request that failed since the last zmem_low (-v says it) */
static volatile size_t low_n;           /* the request that made the reserve go (-v says it) */

static volatile int low_regs = -1;      /* the kernel's regions this process had left then (-v says it) */

/* how many of the kernel's regions (kernel.h NREG) are still free for this process: a request that fails with memory
 * free failed for want of a region, not of memory */
static int regions_left(void)
{
    void *r[16];
    int n = 0;
    while (n < 16 && (r[n] = sys_memalloc(16)))
        n++;
    for (int i = 0; i < n; i++)
        sys_memfree(r[i]);
    return n;
}

static void give_back(void)
{
    if (low_regs < 0)
        low_regs = regions_left();
    if (reserve) {
        __real_free(reserve);
        reserve = 0;
    }
    zpool_trim();                       /* (the pool's empty slabs back to the allocator) */
    low = 1;
}

void *__wrap_malloc(size_t n)
{
    void *p = get(n);
    if (!p && n >= BIG)
        lost = 1, lost_n = n > lost_n ? n : lost_n;
    else if (!p && n) {
        give_back();
        low_n = n;
        if (!(p = get(n)))
            lost = 1, lost_n = n > lost_n ? n : lost_n;
    }
    count_add(p);
    if (p && zmem_counting) BY_CALLER(p);
    return p;
}
void *__wrap_calloc(size_t k, size_t n)
{
    void *p = getz(k, n);
    if (!p && k && n && (k >= BIG || n >= BIG / k))
        lost = 1, lost_n = k * n > lost_n ? k * n : lost_n;
    else if (!p && k && n) {
        give_back();
        low_n = k * n;
        if (!(p = getz(k, n)))
            lost = 1, lost_n = k * n > lost_n ? k * n : lost_n;
    }
    count_add(p);
    if (p && zmem_counting) BY_CALLER(p);
    return p;
}
void *__wrap_realloc(void *o, size_t n)
{
    size_t was = o && zmem_counting ? malloc_usable_size(o) : 0;
    void *p = reget(o, n);
    if (p && zmem_counting) {           /* (the old block's bytes go, the new one's come) */
        in_use = in_use > was ? in_use - was : 0;
        in_blocks -= o && in_blocks ? 1 : 0;
        if (o) LIVE_SUB(o);
        BY_CALLER(p);
    }
    if (!p && n >= BIG)
        lost = 1, lost_n = n > lost_n ? n : lost_n;
    else if (!p && n) {
        give_back();
        low_n = n;
        if (!(p = reget(o, n)))
            lost = 1, lost_n = n > lost_n ? n : lost_n;
    }
    if (p) count_add(p);
    return p;
}

int zmem_reserve(void)
{
    if (!reserve)
        reserve = __real_malloc(RESERVE);
    return reserve != 0;
}

/* -> 0 nothing happened; 1 the reserve was used (memory ran low); 2 a request failed even so (something is missing
 * from a page). The flags are cleared */
int zmem_low(void)
{
    int r = lost ? 2 : low ? 1 : 0;
    low = lost = 0;
    return r;
}

unsigned long zmem_lost_size(void)
{
    unsigned long n = lost_n;
    lost_n = 0;
    return n;
}

unsigned long zmem_low_size(void)
{
    unsigned long n = low_n;
    low_n = 0;
    return n;
}

int zmem_low_regions(void)
{
    int n = low_regs;
    low_regs = -1;
    return n;
}

/* ---- the stack's depth (with -v; docs/d82-browser.md section 12): the user stack's bottom is the kernel's guard
 * (kernel.h STACK_GUARD0 at its lowest word, 16 bytes); the words between it and the stack pointer at the start are
 * painted, and at the end the untouched ones counted from the bottom up ---- */
#define GUARD0 0x5A53544Bu              /* "ZSTK" */
#define PAINT  0x7A776562u              /* "zweb" */
#define SCAN   (512u << 10)             /* how far below the stack pointer the guard is looked for (the stack: 128 KB) */
static unsigned *s_lo, *s_hi, *s_guard;

static unsigned *sp_now(void) { return (unsigned *)__builtin_frame_address(0); }

/* (D120, docs/d120-js-module.md 6) the guard found once, at the start: what a script's layout may still use */
void zweb_stack_find(void)
{
    unsigned *p = sp_now() - 64;
    for (unsigned n = 0; n < SCAN / 4 && *p != GUARD0; n++)
        p--;
    if (*p == GUARD0)
        s_guard = p;
}
unsigned long zweb_stack_left(void)
{
    unsigned *sp = sp_now();
    return s_guard && sp > s_guard ? (unsigned long)((char *)sp - (char *)(s_guard + 4)) : ~0ul;
}

void zweb_stack_paint(void)
{
    unsigned *sp = sp_now() - 64;       /* (room for the calls below) */
    if (!s_guard)
        zweb_stack_find();
    if (!s_guard)
        return;
    s_lo = s_guard + 4 + 16;            /* (past the guard's 16 bytes, and a margin) */
    s_hi = sp;
    for (unsigned *q = s_lo; q < s_hi; q++)
        *q = PAINT;
}

void zweb_stack_report(void)
{
    if (!s_lo)
        return;
    unsigned *q = s_lo;
    while (q < s_hi && *q == PAINT)
        q++;
    zweb_log("stack: %lu bytes used at the deepest, %lu never touched (of the %lu painted)",
             (unsigned long)((char *)s_hi - (char *)q) + 256, (unsigned long)((char *)q - (char *)s_lo),
             (unsigned long)((char *)s_hi - (char *)s_lo));
}
