/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's low-memory path (docs/d82-browser.md section 12): NetSurf's sources stay unchanged, so the allocator's
 * three entry points are wrapped at the link (netsurf.mk: -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc; every
 * object of the program, the C library's included, calls these). A request that fails gives the reserve back and is
 * tried once more (a big one, a picture's, is not: it is left out); the flag it leaves is seen by the program's loop (zmem_low), which empties NetSurf's caches there,
 * outside the allocator and outside whatever NetSurf was doing, says so in the window and takes the reserve again.
 * Without this, a page whose style sheet could not be made was drawn without it and nothing was said (section 11). */
#include <stddef.h>
#include <stdlib.h>
#include <zenix.h>
#include "usys.h"
#include "zweb.h"

#define RESERVE (128u << 10)
#define BIG     (256u << 10)           /* a request this big that fails is one picture's: the reserve stays */

void *__real_malloc(size_t n);
void *__real_calloc(size_t k, size_t n);
void *__real_realloc(void *p, size_t n);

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
        free(reserve);
        reserve = 0;
    }
    low = 1;
}

void *__wrap_malloc(size_t n)
{
    void *p = __real_malloc(n);
    if (!p && n >= BIG)
        lost = 1, lost_n = n > lost_n ? n : lost_n;
    else if (!p && n) {
        give_back();
        low_n = n;
        if (!(p = __real_malloc(n)))
            lost = 1, lost_n = n > lost_n ? n : lost_n;
    }
    return p;
}
void *__wrap_calloc(size_t k, size_t n)
{
    void *p = __real_calloc(k, n);
    if (!p && k && n && (k >= BIG || n >= BIG / k))
        lost = 1, lost_n = k * n > lost_n ? k * n : lost_n;
    else if (!p && k && n) {
        give_back();
        low_n = k * n;
        if (!(p = __real_calloc(k, n)))
            lost = 1, lost_n = k * n > lost_n ? k * n : lost_n;
    }
    return p;
}
void *__wrap_realloc(void *o, size_t n)
{
    void *p = __real_realloc(o, n);
    if (!p && n >= BIG)
        lost = 1, lost_n = n > lost_n ? n : lost_n;
    else if (!p && n) {
        give_back();
        low_n = n;
        if (!(p = __real_realloc(o, n)))
            lost = 1, lost_n = n > lost_n ? n : lost_n;
    }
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
#define SCAN   (256u << 10)             /* how far below the stack pointer the guard is looked for */
static unsigned *s_lo, *s_hi;

static unsigned *sp_now(void) { return (unsigned *)__builtin_frame_address(0); }

void zweb_stack_paint(void)
{
    unsigned *sp = sp_now() - 64;       /* (room for the calls below) */
    unsigned *p = sp;
    for (unsigned n = 0; n < SCAN / 4 && *p != GUARD0; n++)
        p--;
    if (*p != GUARD0)
        return;
    s_lo = p + 4 + 16;                  /* (past the guard's 16 bytes, and a margin) */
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
