/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-js's hold on JavaScript (docs/d82-browser.md section 14): QuickJS's memory and time. The back end
 * (netsurf-switch's, content/handlers/javascript/quickjs, with Zenix patch 0004) asks this file for its runtimes and
 * at every interrupt while a script runs:
 *  - a runtime takes its blocks through the program's malloc (the wrapped one, zmem.c: memory that runs out empties
 *    NetSurf's caches and shows the bar), every block counted with the allocator's own size (malloc_usable_size); a
 *    tab's runtimes (its page's and its frames') may hold zjs_cap bytes together, past that a request fails and the
 *    script gets QuickJS's out-of-memory error.
 *  - its C stack is limited to ZJS_STACK below where it was made (the program's stack is netsurf.mk's
 *    STACK_zenith-web-js: deep scripts end in QuickJS's "stack overflow", never past the stack's end);
 *  - a page whose scripts would start with less than ZJS_START free is not given them (qjs_platform_thread_ok): the
 *    page is shown without its scripts and the bar says why, rather than failing on the way (a 4 MB machine);
 *  - a script that has run zjs_limit ms in one go is stopped, and so are the page's later scripts; after 2 s the
 *    front end is asked whether the user pressed Esc (zweb_js_running). A stopped page's scripts stay stopped until
 *    the tab shows another page (zjs_page_new) or the user runs them again.
 *  - the back end's own JavaScript (runtime.js, 134 KB) is compiled once; its bytecode is kept in
 *    ~/.cache/zenith-web/NAME-KEY.bc (KEY: the source's hash; QuickJS's bytecode is this build's: a header with its
 *    length and a check sum guards it, and the build's QuickJS version is in the name) for the next start. */
#include <malloc.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <quickjs/quickjs.h>
#include "utils/errors.h"
#include "javascript/quickjs/qjs_private.h"
#include "zweb.h"

#define NHEAP 24                        /* (a runtime a tab, TABMAX 16, and the frames' of a page) */
#define ZJS_STACK (160u << 10)

static struct zjsheap {
    struct jsheap *heap;
    JSRuntime *rt;                      /* (the PC's measure, JSMEM: zjs_memdump) */
    size_t bytes, peak;
    uint64_t run, first;                /* the run (its start_ms) and when it was first interrupted */
    void *root;                         /* the tab (its top window) */
    struct zjsheap *lead;               /* the tab's first runtime: its frames' are held to the cap together with it */
    long all;                           /* (in the lead) the bytes of them all */
} H[NHEAP];

size_t zjs_cap = 8192u << 10;           /* a runtime's bytes at most (the setting script-memory) */
unsigned zjs_limit = 10000;             /* one script's run at most, ms (the setting script-time) */
size_t zjs_stack = ZJS_STACK;           /* (the PC's test, tools/host/browser-host.c: its frames are AddressSanitizer's) */
unsigned zjs_start_kb = 1536;           /* free memory a page's scripts need to start, KB */
static volatile int event;              /* for the loop: ZJS_* of the last stop, 0 none */
static int full;                        /* a request refused for the cap */

static void count(struct zjsheap *h, size_t add, size_t sub)
{
    h->bytes = h->bytes + add > sub ? h->bytes + add - sub : 0;
    if (h->bytes > h->peak) h->peak = h->bytes;
    h->lead->all += (long)add - (long)sub;
}
/* it would take the tab past the cap */
static int past_cap(const struct zjsheap *h, size_t more)
{
    return more > zjs_cap || h->lead->all > (long)(zjs_cap - more);
}

static void *zmalloc(void *o, size_t n)
{
    struct zjsheap *h = o;
    if (past_cap(h, n)) {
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
    /* (the growth alone against the cap: h->bytes - k wraps round when the count is below this block's size; D90
     * suspects it in the cracktro's refusal on the 68k with 1.5 MB held) */
    if (n > k && past_cap(h, n - k)) {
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
    h->lead = h;
    JSRuntime *rt = JS_NewRuntime2(&zfuncs, h);
    if (!rt) {
        h->heap = 0;
        return 0;
    }
    h->rt = rt;
    JS_SetMaxStackSize(rt, zjs_stack);
    zweb_log("js: runtime made, %lu KB", (unsigned long)(h->bytes >> 10));
    return rt;
}

/* h goes: its bytes out of the tab's, and another of the tab's runtimes the first when h was */
static void leave(struct zjsheap *h)
{
    struct zjsheap *n = 0;
    if (h->lead != h)
        h->lead->all -= (long)h->bytes;
    else
        for (int i = 0; i < NHEAP; i++)
            if (H[i].heap && H[i].lead == h) {
                if (!n) {
                    n = &H[i];
                    n->all = 0;
                }
                H[i].lead = n;
                n->all += (long)H[i].bytes;
            }
    h->lead = h;
}

void qjs_platform_heap_gone(struct jsheap *heap)
{
    struct zjsheap *h = find(heap);
    if (h) {
        zweb_log("js: runtime gone, %lu KB at the most", (unsigned long)(h->peak >> 10));
        h->heap = 0;
        leave(h);
    }
}

struct browser_window *browser_window_get_root(struct browser_window *bw);     /* (NetSurf's) */
int qjs_platform_thread_ok(struct jsheap *heap, struct browser_window *bw)
{
    struct zjsheap *h = find(heap);
    if (h && bw && !h->root) {          /* (a window's first page: which tab it is in is known now) */
        h->root = browser_window_get_root(bw);
        for (int i = 0; i < NHEAP; i++)
            if (H[i].heap && &H[i] != h && H[i].root == h->root) {
                h->lead = H[i].lead;
                h->lead->all += (long)h->bytes;
                break;
            }
    }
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
    /* (D118) QuickJS's polls between interrupts kept to about every 10-40 ms of script, so the sound below is fed in
     * time on a 68020 as on a PiStorm (patch 0040's zqjs_interrupt_polls: 10,000 at first, 250 at least) */
    extern int zqjs_interrupt_polls;
    static uint64_t last;
    uint64_t now = zweb_clock_us();
    if (last) {                         /* (a wait between two scripts makes it smaller too: busy, it doubles back) */
        if (now - last > 40000u && zqjs_interrupt_polls > 250)
            zqjs_interrupt_polls /= 2;
        else if (now - last < 10000u && zqjs_interrupt_polls < 10000)
            zqjs_interrupt_polls *= 2;
    }
    last = now;
    zwebaudio_feed();                   /* (D118) the page's rendered sound into the stream while a frame's script runs */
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

size_t zjs_peak(void)
{
    size_t n = 0;
    for (int i = 0; i < NHEAP; i++)
        if (H[i].heap && H[i].peak > n) n = H[i].peak;
    return n;
}

/* ---- the bytecode cache: "ZJSB", the length, an FNV-1a of the bytes (big-endian words), then the bytes ---- */
#define BCMAX (1024u << 10)
static uint32_t fnv(const uint8_t *p, size_t n)
{
    uint32_t h = 2166136261u;
    while (n--)
        h = (h ^ *p++) * 16777619u;
    return h;
}

static int cache_path(char *out, size_t room, const char *name, uint32_t key)
{
    const char *home = getenv("HOME");
    if (!home || !*home)
        return -1;
    snprintf(out, room, "%s/.cache", home);
    mkdir(out, 0755);
    snprintf(out, room, "%s/.cache/zenith-web", home);
    mkdir(out, 0700);
    /* (D118, "-z40": Zenix patch 0040's opcode and peepholes: another build's bytecode is never read) */
    return snprintf(out, room, "%s/.cache/zenith-web/%s-%s-z40-%08lx.bc", home, name, JS_GetVersion(),
                    (unsigned long)key) < (int)room ? 0 : -1;
}

uint8_t *qjs_platform_cache_get(const char *name, uint32_t key, size_t *len)
{
    char path[300];
    unsigned char h[12];
    if (cache_path(path, sizeof path, name, key) < 0)
        return 0;
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    uint8_t *b = 0;
    if (fread(h, 1, 12, f) == 12 && !memcmp(h, "ZJSB", 4)) {
        size_t n = (size_t)h[4] << 24 | (size_t)h[5] << 16 | (size_t)h[6] << 8 | h[7];
        uint32_t sum = (uint32_t)h[8] << 24 | (uint32_t)h[9] << 16 | (uint32_t)h[10] << 8 | h[11];
        if (n && n <= BCMAX && (b = malloc(n)) && (fread(b, 1, n, f) != n || fnv(b, n) != sum)) {
            free(b);
            b = 0;
        }
        if (b) *len = n;
    }
    fclose(f);
    zweb_log("js: %s's bytecode %s", name, b ? "read from the cache" : "not cached: compiled");
    return b;
}

void qjs_platform_cache_put(const char *name, uint32_t key, const uint8_t *bc, size_t len)
{
    char path[300], tmp[310];
    if (len > BCMAX || cache_path(path, sizeof path, name, key) < 0)
        return;
    snprintf(tmp, sizeof tmp, "%s.new~", path);
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return;
    uint32_t sum = fnv(bc, len);
    unsigned char h[12] = { 'Z', 'J', 'S', 'B', (unsigned char)(len >> 24), (unsigned char)(len >> 16),
                            (unsigned char)(len >> 8), (unsigned char)len, (unsigned char)(sum >> 24),
                            (unsigned char)(sum >> 16), (unsigned char)(sum >> 8), (unsigned char)sum };
    int ok = fwrite(h, 1, 12, f) == 12 && fwrite(bc, 1, len, f) == len;
    if (fclose(f) != 0 || !ok || rename(tmp, path) != 0) {
        remove(tmp);
        return;
    }
    zweb_log("js: %s's bytecode kept (%lu bytes)", name, (unsigned long)len);
}

/* a script's console text: with -v (zweb_log), cut to a line; an "event handler error" (a handler that threw, such as
 * QuickJS's "Maximum call stack size exceeded") is how a failing page shows itself (docs/d82-browser.md section 17) */
void qjs_platform_console(const char *text)
{
    zweb_log("js console: %.300s", text);
}

/* (Zenix patch 0010) getComputedStyle's custom properties: zcssvar.c's table */
const char *qjs_platform_css_var(const char *name) { return zcssvar_get(name); }

#ifdef HOST_JS
/* (D116, the PC's front end with JSMEM=1) each runtime's memory by kind, as QuickJS counts it */
void zjs_memdump(FILE *f)
{
    for (int i = 0; i < NHEAP; i++)
        if (H[i].heap && H[i].rt) {
            JSMemoryUsage u;
            JS_ComputeMemoryUsage(H[i].rt, &u);
            fprintf(f, "jsmem runtime %d: %lu KB counted, %lu KB at the most\n", i, (unsigned long)(H[i].bytes >> 10),
                    (unsigned long)(H[i].peak >> 10));
            JS_DumpMemoryUsage(f, &u, H[i].rt);
        }
}
#endif
