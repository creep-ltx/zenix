/* SPDX-License-Identifier: GPL-2.0-only */
/* A measuring build's allocator (tools/browser-memprof.sh, docs/d87-browser-memory.md): the program's malloc, free,
 * calloc, realloc and the aligned ones replaced (glibc's own strdup and friends come through them too), each call
 * written to $MEMTRACE as tools/zmalloc-host.c's trace lines ("m size block", "f block", "r old size new",
 * "a align size block", hex), and the front end's moments as lines of their own: "t" (zenith-web trims its pool after
 * a page: zweb.c), "D" (the page drawn). tools/host/zweb-replay.c replays the file through zpool.c and
 * user/zmalloc.c. A PC build only (-m32: pointers as on the Amiga). */
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <execinfo.h>

void *__libc_malloc(size_t n);
void *__libc_calloc(size_t k, size_t n);
void *__libc_realloc(void *p, size_t n);
void __libc_free(void *p);
void *__libc_memalign(size_t a, size_t n);

static int fd = -2;
static char buf[1 << 16];
static unsigned used;

static void flush(void)
{
    if (fd >= 0 && used) {
        unsigned o = 0;
        while (o < used) {
            ssize_t w = write(fd, buf + o, used - o);
            if (w <= 0) break;
            o += (unsigned)w;
        }
    }
    used = 0;
}
static int snprintfx(char *o, uintptr_t v)
{
    int k = (int)sizeof(uintptr_t) * 8 - 4, l = 0;
    while (k > 0 && !((v >> k) & 15)) k -= 4;
    for (; k >= 0; k -= 4) o[l++] = "0123456789abcdef"[(v >> k) & 15];
    return l;
}
static void out_end(void) { flush(); }
static void line(char op, int n, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d)
{
    if (fd == -2) {
        const char *p = getenv("MEMTRACE");
        fd = p ? open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644) : -1;
        if (fd >= 0) atexit(out_end);
    }
    if (fd < 0) return;
    if (used > sizeof buf - 64) flush();
    char *o = buf + used;
    uintptr_t v[4] = { a, b, c, d };
    *o++ = op;
    for (int i = 0; i < n; i++) {
        *o++ = ' ';
        int k = (int)sizeof(uintptr_t) * 8 - 4;
        while (k > 0 && !((v[i] >> k) & 15)) k -= 4;
        for (; k >= 0; k -= 4) *o++ = "0123456789abcdef"[(v[i] >> k) & 15];
    }
    *o++ = '\n';
    used = (unsigned)(o - buf);
}

/* MEMSITES=1: each new block's call chain (8 return addresses) as a site number after its line ("m size block site"),
 * each site once as "s site addr..." (tools/browser-memprof.sh sites: resolved with addr2line, a -no-pie build) */
#define NSITE 8192
static struct { uintptr_t a[8]; } site[NSITE];
static int nsite, in_bt, sites = -1;
static uintptr_t site_of(void)
{
    if (sites < 0) sites = getenv("MEMSITES") != 0;
    if (!sites || in_bt) return 0;
    void *b[10];
    in_bt = 1;
    int n = backtrace(b, 10);
    in_bt = 0;
    uintptr_t a[8] = { 0 };
    for (int i = 2; i < n && i < 10; i++) a[i - 2] = (uintptr_t)b[i];
    unsigned h = 0;
    for (int i = 0; i < 8; i++) h = h * 31 + (unsigned)a[i];
    for (unsigned k = 0, j = h % NSITE; k < NSITE; k++, j = (j + 1) % NSITE) {
        if (!memcmp(site[j].a, a, sizeof a)) return j + 1;
        int empty = 1;
        for (int i = 0; i < 8; i++) if (site[j].a[i]) empty = 0;
        if (empty) {
            memcpy(site[j].a, a, sizeof a);
            nsite++;
            char o[200]; int l = 0;
            o[l++] = 's'; o[l++] = ' ';
            l += snprintfx(o + l, j + 1);
            for (int i = 0; i < 8; i++) { o[l++] = ' '; l += snprintfx(o + l, a[i]); }
            o[l++] = '\n';
            if (used > sizeof buf - 256) flush();
            memcpy(buf + used, o, (size_t)l); used += (unsigned)l;
            return j + 1;
        }
    }
    return 0;
}
void *malloc(size_t n) { void *p = __libc_malloc(n); uintptr_t s = site_of(); line('m', s ? 3 : 2, n, (uintptr_t)p, s, 0); return p; }
void free(void *p) { if (p) line('f', 1, (uintptr_t)p, 0, 0, 0); __libc_free(p); }
void *calloc(size_t k, size_t n)
{
    void *p = __libc_calloc(k, n);      /* (never malloc + memset here: gcc makes that a call to calloc) */
    uintptr_t s = site_of();
    line('m', s ? 3 : 2, k * n, (uintptr_t)p, s, 0);
    return p;
}
void *realloc(void *o, size_t n)
{
    void *p = __libc_realloc(o, n);
    uintptr_t s = site_of();
    line('r', s ? 4 : 3, (uintptr_t)o, n, (uintptr_t)p, s);
    return p;
}
void *memalign(size_t a, size_t n) { void *p = __libc_memalign(a, n); line('a', 3, a, n, (uintptr_t)p, 0); return p; }
void *aligned_alloc(size_t a, size_t n) { return memalign(a, n); }
int posix_memalign(void **r, size_t a, size_t n) { void *p = memalign(a, n); if (!p) return 12; *r = p; return 0; }

/* tools/host/browser-host.c's hook: the page drawn (after zslim_page, as zweb.c's page end: the pool trimmed there) */
void browser_host_measure(const char *when)
{
    if (!strcmp(when, "drawn")) {
        line('t', 0, 0, 0, 0, 0);
        line('D', 0, 0, 0, 0, 0);
        flush();
    }
}

/* zslim.c's zone (zpool.c's, D87): a line of its own, "z N", for the replay */
void zpool_zone_set(int z) { line('z', 1, (uintptr_t)(z ? 1 : 0), 0, 0, 0); }
