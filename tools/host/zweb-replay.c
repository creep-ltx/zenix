/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's memory on the PC (tools/browser-memprof.sh, docs/d87-browser-memory.md): a trace of the program's
 * allocations (tools/host/memtrace.c) replayed as zenith-web makes them: zmem.c's wrappers (its 128 KB reserve, given
 * back and the pool trimmed when a request fails, then tried once more), zpool.c for blocks up to ZPOOL_MAX bytes
 * (unless -n), user/zmalloc.c under it, and the kernel's SYS_memalloc imitated as kernel/mem.c gives it: NREG regions
 * a process, each with a 16-byte header rounded to 16 bytes, so "held" is what `ps` counts for the heap.
 *   zweb-replay [-n] [-k KB] [-r N] TRACE
 *   -n     no pool (every block from the allocator)
 *   -k KB  the kernel's free memory: one range of KB kilobytes, its blocks placed as kernel/mem.c places them (16 KB and
 *          more from the high end of the first free block they fit, smaller from the low end), so a request can fail
 *          for want of memory or of one free piece big enough
 *   -r N   N regions a process (default 16, kernel/kernel.h NREG)
 *   -s F   the bytes in use by call site at the peak and when drawn, into F (a trace made with MEMSITES=1)
 * Printed: at the "D" line (the page drawn) and at the end, the bytes in use as zenith-web -v counts them (each
 * block's capacity: the allocator's, or the pool's class), the bytes held, the regions; the peaks; the requests that
 * failed even after the reserve (the first one's call number). The trace's "z N" lines set zpool.c's zone (zslim.c's
 * hints, D87), "t" trims the pool (zweb.c after a page).
 * Diagnostics (environment): ZW_CURVE=1 the bytes in use, held and the pool's every 10,000 calls; ZW_REGIONS=1 the
 * regions' sizes when drawn and at the end; with zpool.c built -DZPOOL_STATS: ZW_STATS_AT=N each zone's and class's
 * slabs at call N, ZPOOL_STATS=1 the same when drawn, ZW_ZONE1=1 -s counts only zone 1's blocks when drawn. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <setjmp.h>
#include "zpool.h"

void *zm_malloc(size_t n);
void zm_free(void *p);
void *zm_realloc(void *p, size_t n);

/* ---- the kernel ---- */
#define NREGMAX 64
static int reg_max = 16;
static struct { void *p; uint32_t n, off, cost; } reg[NREGMAX];
static uint32_t held, held_peak, nreg, nreg_peak;
static uint32_t kcost(uint32_t n) { return ((n + 15) & ~15u) + 16; }
/* -k: the range as blocks, sorted by offset (free ones and used ones) */
static uint32_t klimit;
struct kb { uint32_t off, size; int used; };
static struct kb kbl[256]; static int nkb;
static int kalloc(uint32_t need, uint32_t *off)
{
    for (int i = 0; i < nkb; i++) {
        struct kb *b = &kbl[i];
        if (b->used || b->size < need) continue;
        uint32_t rest = b->size - need;
        if (rest < 32) { b->used = 1; *off = b->off; return 1; }   /* too small to stay free: taken whole */
        if (nkb == 256) return 0;
        memmove(kbl + i + 1, kbl + i, (size_t)(nkb - i) * sizeof *kbl);
        nkb++;
        if (need >= 16384) {            /* big: from the high end */
            kbl[i] = (struct kb){ b->off, rest, 0 };
            kbl[i + 1] = (struct kb){ b->off + rest, need, 1 };
            *off = kbl[i + 1].off;
        } else {
            kbl[i] = (struct kb){ b->off, need, 1 };
            kbl[i + 1] = (struct kb){ b->off + need, rest, 0 };
            *off = kbl[i].off;
        }
        return 1;
    }
    return 0;
}
static void kfree_off(uint32_t off)
{
    for (int i = 0; i < nkb; i++)
        if (kbl[i].off == off && kbl[i].used) {
            kbl[i].used = 0;
            if (i + 1 < nkb && !kbl[i + 1].used) {
                kbl[i].size += kbl[i + 1].size;
                memmove(kbl + i + 1, kbl + i + 2, (size_t)(nkb - i - 2) * sizeof *kbl);
                nkb--;
            }
            if (i > 0 && !kbl[i - 1].used) {
                kbl[i - 1].size += kbl[i].size;
                memmove(kbl + i, kbl + i + 1, (size_t)(nkb - i - 1) * sizeof *kbl);
                nkb--;
            }
            return;
        }
    fprintf(stderr, "FAIL: the kernel model lost a block\n");
    exit(1);
}
/* the tail of a used block given back (SYS_memshrink): the block keeps need bytes, the rest joins the free block after */
static void kshrink_off(uint32_t off, uint32_t need)
{
    for (int i = 0; i < nkb; i++)
        if (kbl[i].off == off && kbl[i].used) {
            uint32_t rest = kbl[i].size - need;
            if (rest < 32) return;
            kbl[i].size = need;
            if (i + 1 < nkb && !kbl[i + 1].used) {
                kbl[i + 1].off -= rest;
                kbl[i + 1].size += rest;
            } else if (nkb < 256) {
                memmove(kbl + i + 2, kbl + i + 1, (size_t)(nkb - i - 1) * sizeof *kbl);
                nkb++;
                kbl[i + 1] = (struct kb){ off + need, rest, 0 };
            }
            return;
        }
}
void *sys_memalloc(uint32_t n)
{
    if (!n || nreg >= (uint32_t)reg_max) return 0;
    uint32_t off = 0;
    if (klimit && !kalloc(kcost(n), &off)) return 0;
    for (int i = 0; i < NREGMAX; i++)
        if (!reg[i].p) {
            void *p = aligned_alloc(16, (n + 15) & ~15u);
            if (!p) return 0;
            reg[i].p = p; reg[i].n = n; reg[i].off = off; reg[i].cost = kcost(n);
            nreg++; held += kcost(n);
            if (nreg > nreg_peak) nreg_peak = nreg;
            if (held > held_peak) held_peak = held;
            return p;
        }
    return 0;
}
int sys_memfree(void *p)
{
    for (int i = 0; i < NREGMAX; i++)
        if (reg[i].p == p && p) {
            held -= reg[i].cost; nreg--;
            if (klimit) kfree_off(reg[i].off);
            free(p); reg[i].p = 0;
            return 0;
        }
    fprintf(stderr, "FAIL: SYS_memfree of %p, not a region\n", p);
    exit(1);
}
/* SYS_memshrink (docs/d87-browser-memory.md): the region keeps its first n bytes (rounded up to 16), 0 or -EINVAL */
int sys_memshrink(void *p, uint32_t n)
{
    for (int i = 0; i < NREGMAX; i++)
        if (reg[i].p == p && p) {
            if (!n || n > reg[i].n) return -22;
            uint32_t c = kcost(n);
            if (reg[i].cost - c < 32) return 0;
            held -= reg[i].cost - c;
            if (klimit) kshrink_off(reg[i].off, c);
            reg[i].cost = c; reg[i].n = n;
            return 0;
        }
    return -22;
}
int sys_meminfo(uint32_t out[4]) { out[0] = 0; out[1] = 64u << 20; out[2] = out[3] = 0; return 0; }
int sys_write(int fd, const void *b, uint32_t n) { return (int)fwrite(b, 1, n, fd == 2 ? stderr : stdout); }
int zm_dprintf(const char *f, ...)
{
    va_list a; va_start(a, f);
    int n = vfprintf(stderr, f, a); va_end(a);
    return n;
}
void sys_exit(int c) { fprintf(stderr, "FAIL: the allocator stopped the program (%d)\n", c); exit(1); }

/* ---- zmem.c's wrappers ---- */
static int pool = 1;
static void *reserve;
static unsigned long nfail, first_fail, ncall, nlow;
static uint32_t cap_of(void *p)
{
    size_t z = pool ? zpool_size(p) : 0;
    return z ? (uint32_t)z : ((uint32_t *)p)[-2];
}
void *zpool_sys_alloc(size_t n) { return zm_malloc(n); }
void zpool_sys_free(void *p) { zm_free(p); }
static void *get(size_t n)
{
    void *p;
    if (pool && n <= ZPOOL_MAX && (p = zpool_alloc(n))) return p;
    return zm_malloc(n);
}
static void put(void *p) { if (!(pool && zpool_free(p))) zm_free(p); }
static void *reget(void *o, size_t n)
{
    size_t z = o && pool ? zpool_size(o) : 0;
    if (!o) return get(n);
    if (!z) return zm_realloc(o, n);
    if (n <= z) return o;
    void *p = get(n);
    if (p) { memcpy(p, o, z); zpool_free(o); }
    return p;
}
static void low(void)
{
    nlow++;
    if (reserve) { zm_free(reserve); reserve = 0; }
    if (pool) zpool_trim();
}
static void failed(void) { if (!nfail++) first_fail = ncall; }

/* ---- the trace's blocks: trace address -> our block ---- */
struct blk { uint32_t key; void *p; uint32_t site; };
static struct blk *bt; static uint32_t bcap, bn;
static uint32_t hsh(uint32_t k) { return (k * 2654435761u) & (bcap - 1); }
static struct blk *bfind(uint32_t key, int add)
{
    if (add && (bn + 1) * 2 > bcap) {
        struct blk *o = bt; uint32_t oc = bcap;
        bcap = bcap ? bcap * 2 : 1024; bt = calloc(bcap, sizeof *bt); bn = 0;
        for (uint32_t i = 0; i < oc; i++) if (o[i].p) *bfind(o[i].key, 1) = o[i];
        free(o);
    }
    if (!bcap) return 0;
    for (uint32_t i = hsh(key);; i = (i + 1) & (bcap - 1)) {
        if (bt[i].p && bt[i].key == key) return &bt[i];
        if (!bt[i].p) { if (!add) return 0; bt[i].key = key; bn++; return &bt[i]; }
    }
}
static void bdel(struct blk *b)
{
    uint32_t i = (uint32_t)(b - bt);
    b->p = 0; bn--;
    for (uint32_t j = (i + 1) & (bcap - 1); bt[j].p; j = (j + 1) & (bcap - 1)) {
        struct blk t = bt[j]; bt[j].p = 0; bn--;
        *bfind(t.key, 1) = t;
    }
}
static uint32_t inuse, inuse_peak, nblocks;
void zpool_stats(void) __attribute__((weak));       /* (zpool.c built with -DZPOOL_STATS: each class's slabs) */
static uint32_t pool_inuse;             /* the pool's blocks in use (their classes' bytes) */
/* -s FILE: the bytes in use by call site (memtrace.c's MEMSITES) at the peak (a snapshot each 16 KB higher) and when
 * drawn, written to FILE as "peak|drawn site bytes blocks" */
#define NSITES 8193
static uint32_t sbytes[NSITES], sblocks[NSITES], pbytes[NSITES], pblocks[NSITES], snap;
static const char *sitefile;
static void give(uint32_t key, void *p, uint32_t site)
{
    struct blk *b = bfind(key, 1);
    uint32_t c = cap_of(p);
    b->p = p; b->site = site < NSITES ? site : 0;
    inuse += c; nblocks++;
    if (pool && zpool_size(p)) pool_inuse += c;
    sbytes[b->site] += c; sblocks[b->site]++;
    if (inuse > inuse_peak) inuse_peak = inuse;
    if (sitefile && inuse > snap + 16384) {
        snap = inuse;
        memcpy(pbytes, sbytes, sizeof sbytes); memcpy(pblocks, sblocks, sizeof sblocks);
    }
}
static void unsite(struct blk *b, uint32_t c) { sbytes[b->site] -= c; sblocks[b->site]--; }
static void take(struct blk *b)
{
    uint32_t c = cap_of(b->p);
    if (pool && zpool_size(b->p)) pool_inuse -= c;
    unsite(b, c); inuse -= c; nblocks--; bdel(b);
}
int zpool_zone_of(const void *p) __attribute__((weak));
static void sites_out(const char *when, uint32_t *by, uint32_t *bl)
{
    if (getenv("ZW_ZONE1") && zpool_zone_of && !strcmp(when, "drawn")) {    /* (only the blocks of zone 1) */
        static uint32_t zb[NSITES], zn[NSITES];
        for (uint32_t i = 0; i < bcap; i++)
            if (bt[i].p && zpool_zone_of(bt[i].p) == 1) { zb[bt[i].site] += cap_of(bt[i].p); zn[bt[i].site]++; }
        by = zb, bl = zn;
    }
    FILE *o = fopen(sitefile, "a");
    if (!o) return;
    for (int i = 0; i < NSITES; i++) if (by[i]) fprintf(o, "%s %d %u %u\n", when, i, by[i], bl[i]);
    fclose(o);
}


/* (ZW_TAILS=1) what giving back each region's tail past its last block in use would return (a region-shrink call):
 * the bytes, and the regions that would go wholly */
static void tails_out(const char *when)
{
    uint64_t back = 0; int whole = 0;
    for (int i = 0; i < NREGMAX; i++) {
        if (!reg[i].p) continue;
        uintptr_t lo = (uintptr_t)reg[i].p, hi = lo + reg[i].n, top = lo;
        for (uint32_t k = 0; k < bcap; k++) {
            if (!bt[k].p) continue;
            uintptr_t a = (uintptr_t)bt[k].p;
            if (a >= lo && a < hi) {
                uintptr_t e = a + cap_of(bt[k].p);
                if (pool && zpool_size(bt[k].p)) e = a + 4096;       /* (its slab's end, at most) */
                if (e > hi) e = hi;
                if (e > top) top = e;
            }
        }
        if (top == lo) whole++;
        back += hi - top;
    }
    printf("%s: the regions' tails past their last block: %llu KB (%d regions with none)\n", when,
           (unsigned long long)(back >> 10), whole);
}
static void regions_out(void)
{
    printf("regions:");
    for (int i = 0; i < NREGMAX; i++)
        if (reg[i].p) printf(" %u", reg[i].n >> 10);
    printf(" (KB)\n");
}
static void report(const char *when)
{
    printf("%s: in use %u B in %u blocks (peak %u); held %u B (peak %u); regions %u (peak %u); pool %lu B for %u in "
           "use; low %lu, failed %lu (first at call %lu)\n", when, inuse, nblocks, inuse_peak, held, held_peak, nreg,
           nreg_peak, pool ? zpool_held() : 0ul, pool_inuse, nlow, nfail, first_fail);
}

int main(int argc, char **argv)
{
    int i = 1;
    for (; i < argc && argv[i][0] == '-'; i++) {
        if (!strcmp(argv[i], "-n")) pool = 0;
        else if (!strcmp(argv[i], "-k") && i + 1 < argc) klimit = (uint32_t)atoi(argv[++i]) << 10;
        else if (!strcmp(argv[i], "-r") && i + 1 < argc) reg_max = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-s") && i + 1 < argc) { sitefile = argv[++i]; remove(sitefile); }
        else { fprintf(stderr, "usage: zweb-replay [-n] [-k KB] [-r N] [-s FILE] TRACE\n"); return 2; }
    }
    if (i != argc - 1) { fprintf(stderr, "usage: zweb-replay [-n] [-k KB] [-r N] [-s FILE] TRACE\n"); return 2; }
    if (reg_max > NREGMAX) reg_max = NREGMAX;
    if (klimit) { kbl[0] = (struct kb){ 0, klimit, 0 }; nkb = 1; }
    FILE *f = fopen(argv[i], "r");
    if (!f) { perror(argv[i]); return 1; }
    reserve = zm_malloc(128u << 10);
    char line[128];
    while (fgets(line, sizeof line, f)) {
        uint32_t a = 0, b = 0, c = 0, d = 0; char op = line[0];
        if (op == 't') { if (pool) zpool_trim(); if (!reserve) reserve = zm_malloc(128u << 10); continue; }
        if (op == 'D') {
            report("drawn");
            if (getenv("ZW_REGIONS")) regions_out();
            if (getenv("ZW_TAILS")) tails_out("drawn");
            if (getenv("ZPOOL_STATS") && zpool_stats) zpool_stats();
            if (sitefile) sites_out("drawn", sbytes, sblocks);
            continue;
        }
        if (op == 's') continue;
        if (op == 'z') { if (pool) zpool_zone_set(line[2] == '1'); continue; }
        int k = op == 's' ? 0 : sscanf(line, "%c %x %x %x %x", &op, &a, &b, &c, &d);
        if (k < 2) continue;
        ncall++;
        if (getenv("ZW_STATS_AT") && ncall == strtoul(getenv("ZW_STATS_AT"), 0, 0) && zpool_stats)
            zpool_stats();
        if (getenv("ZW_CURVE") && ncall % 10000 == 0)
            printf("curve %lu %u %u %lu %u\n", ncall, inuse, held, pool ? zpool_held() : 0ul, pool_inuse);
        if (op == 'm' || op == 'a') {
            uint32_t n = op == 'a' ? b + a : a, key = op == 'a' ? c : b, site = op == 'm' && k == 4 ? c : 0;
            if (!key) continue;
            void *p = get(n);
            if (!p && n) { low(); p = get(n); }
            if (!p) { failed(); continue; }
            give(key, p, site);
        } else if (op == 'f') {
            struct blk *x = bfind(a, 0);
            if (!x) continue;
            void *p = x->p;
            take(x);
            put(p);
        } else if (op == 'r' && k >= 4) {
            struct blk *x = a ? bfind(a, 0) : 0;
            if (!c) continue;
            void *o = x ? x->p : 0;
            uint32_t was = o ? cap_of(o) : 0, wasp = o && pool && zpool_size(o) ? was : 0;
            void *p = reget(o, b);
            if (!p) { low(); p = reget(o, b); }
            if (!p) { failed(); continue; }
            uint32_t site = k == 5 ? d : x ? x->site : 0;
            if (x) { pool_inuse -= wasp; unsite(x, was); inuse -= was; nblocks--; bdel(x); }
            give(c, p, site);
        }
    }
    fclose(f);
    report("end");
    if (getenv("ZW_REGIONS")) regions_out();
    if (getenv("ZW_TAILS")) tails_out("end");
    if (sitefile) sites_out("peak", pbytes, pblocks);
    return nfail ? 3 : 0;
}
