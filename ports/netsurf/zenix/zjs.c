/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-js's hold on JavaScript (docs/d82-browser.md section 14): QuickJS's memory and time. The back end
 * (netsurf-switch's, content/handlers/javascript/quickjs, with Zenix patch 0004) asks this file for its runtimes and
 * at every interrupt while a script runs:
 *  - a runtime takes its blocks through the program's malloc (the wrapped one, zmem.c: memory that runs out empties
 *    NetSurf's caches and shows the bar), every block counted with the allocator's own size (malloc_usable_size); a
 *    runtime may hold zjs_cap bytes, past that a request fails and the script gets QuickJS's out-of-memory error.
 *  - its C stack is limited to ZJS_STACK below where it was made (the program's stack is netsurf.mk's
 *    STACK_zenith-web-js: deep scripts end in QuickJS's "stack overflow", never past the stack's end);
 *  - a page whose scripts would start with less than ZJS_START free is not given them (qjs_platform_thread_ok): the
 *    page is shown without its scripts and the bar says why, rather than failing on the way (a 4 MB machine);
 *  - a script that has run zjs_limit ms in one go is stopped, and so are the page's later scripts; after 2 s the
 *    front end is asked whether the user pressed Esc (zweb_js_running). A stopped page's scripts stay stopped until
 *    the tab shows another page (zjs_page_new) or the user runs them again. */
#include <malloc.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <quickjs/quickjs.h>
#include "utils/errors.h"
#include "javascript/quickjs/qjs_private.h"
#include "zweb.h"

#define NHEAP 24                        /* (a runtime a tab, TABMAX 16, and the frames' of a page) */
#define ZJS_STACK (160u << 10)

static struct zjsheap {
    struct jsheap *heap;
    size_t bytes, peak;
    uint64_t run, first;                /* the run (its start_ms) and when it was first interrupted */
} H[NHEAP];

size_t zjs_cap = 8192u << 10;           /* a runtime's bytes at most (the setting script-memory) */
unsigned zjs_limit = 10000;             /* one script's run at most, ms (the setting script-time) */
unsigned zjs_start_kb = 1536;           /* free memory a page's scripts need to start, KB */
static volatile int event;              /* for the loop: ZJS_* of the last stop, 0 none */
static int full;                        /* a request refused for the cap */

static void count(struct zjsheap *h, size_t add, size_t sub)
{
    h->bytes = h->bytes + add > sub ? h->bytes + add - sub : 0;
    if (h->bytes > h->peak) h->peak = h->bytes;
}

static void *zmalloc(void *o, size_t n)
{
    struct zjsheap *h = o;
    if (h->bytes + n > zjs_cap) {
        full = 1;
        return 0;
    }
    void *p = malloc(n ? n : 1);
    if (p) count(h, malloc_usable_size(p), 0);
    return p;
}

static void *zcalloc(void *o, size_t k, size_t n)
{
    if (n && k > (size_t)-1 / n)
        return 0;
    void *p = zmalloc(o, k * n);
    if (p) memset(p, 0, k * n);
    return p;
}

static void zfree(void *o, void *p)
{
    if (!p)
        return;
    count(o, 0, malloc_usable_size(p));
    free(p);
}

static void *zrealloc(void *o, void *p, size_t n)
{
    struct zjsheap *h = o;
    if (!p)
        return zmalloc(o, n);
    if (!n) {
        zfree(o, p);
        return 0;
    }
    size_t k = malloc_usable_size(p);
    if (n > k && h->bytes - k + n > zjs_cap) {
        full = 1;
        return 0;
    }
    void *q = realloc(p, n);
    if (q) count(h, malloc_usable_size(q), k);
    return q;
}

static size_t zusable(const void *p) { return malloc_usable_size((void *)p); }

static const JSMallocFunctions zfuncs = { zcalloc, zmalloc, zfree, zrealloc, zusable };

static struct zjsheap *find(struct jsheap *heap)
{
    for (int i = 0; i < NHEAP; i++)
        if (H[i].heap == heap)
            return &H[i];
    return 0;
}

JSRuntime *qjs_platform_runtime(struct jsheap *heap)
{
    struct zjsheap *h = find(0);
    if (!h) {
        zweb_log("js: no room for another runtime (%d)", NHEAP);
        return 0;
    }
    memset(h, 0, sizeof *h);
    h->heap = heap;
    JSRuntime *rt = JS_NewRuntime2(&zfuncs, h);
    if (!rt) {
        h->heap = 0;
        return 0;
    }
    JS_SetMaxStackSize(rt, ZJS_STACK);
    zweb_log("js: runtime made, %lu KB", (unsigned long)(h->bytes >> 10));
    return rt;
}

void qjs_platform_heap_gone(struct jsheap *heap)
{
    struct zjsheap *h = find(heap);
    if (h) {
        zweb_log("js: runtime gone, %lu KB at the most", (unsigned long)(h->peak >> 10));
        h->heap = 0;
    }
}

int qjs_platform_thread_ok(struct jsheap *heap)
{
    unsigned kb = zweb_free_kb();
    if (kb >= zjs_start_kb)
        return 1;
    heap->stopped = ZJS_MEMORY;
    event = ZJS_MEMORY;
    zweb_log("js: %u KB free, %u KB needed: the page's scripts not run", kb, zjs_start_kb);
    return 0;
}

int qjs_platform_interrupt(struct jsheap *heap, uint64_t ran)
{
    /* QuickJS compiles a script before it runs it and is not interrupted while it compiles (lastguide's 525 KB
     * module: minutes on a 68020): the time counts from the first interrupt of a run, so a big script is not stopped
     * before it ever ran; the back end's own deadline is moved with it */
    struct zjsheap *h = find(heap);
    if (h) {
        if (h->run != heap->start_ms) {
            h->run = heap->start_ms;
            h->first = heap->start_ms + ran;
            if (ran > 1000)
                zweb_log("js: %lu ms to compile a script", (unsigned long)ran);
        }
        ran = heap->start_ms + ran - h->first;
        heap->deadline_ms = h->first + zjs_limit + 1000;
    }
    int why = 0;
    if (ran > zjs_limit)
        why = ZJS_TIME;
    else if (ran > 2000 && zweb_js_running((unsigned)ran))
        why = ZJS_USER;
    if (!why)
        return 0;
    heap->stopped = why;
    event = why;
    zweb_log("js: a script stopped after %lu ms (%s)", (unsigned long)ran, why == ZJS_TIME ? "the time limit" : "Esc");
    return 1;
}

/* -> ZJS_TIME, ZJS_USER, ZJS_MEMORY: scripts were stopped (or not started) since the last call; ZJS_FULL: a runtime
 * reached its cap; 0 */
int zjs_event(void)
{
    int e = event;
    event = 0;
    if (!e && full)
        e = ZJS_FULL;
    full = 0;
    return e;
}

void zjs_stop(void *jsheap)
{
    struct jsheap *h = jsheap;
    if (h && !h->stopped) {
        h->stopped = ZJS_USER;
        zweb_log("js: the page's scripts stopped");
    }
}

void zjs_page_new(void *jsheap)
{
    struct jsheap *h = jsheap;
    if (h) h->stopped = 0;
}

int zjs_stopped(void *jsheap)
{
    struct jsheap *h = jsheap;
    return h ? h->stopped : 0;
}

size_t zjs_bytes(void)
{
    size_t n = 0;
    for (int i = 0; i < NHEAP; i++)
        if (H[i].heap) n += H[i].bytes;
    return n;
}
