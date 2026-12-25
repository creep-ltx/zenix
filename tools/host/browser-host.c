/* SPDX-License-Identifier: GPL-2.0-only */
/* tools/browser-host-test.sh's front end (DESIGN D82, docs/d82-browser.md section 9): NetSurf's core and libraries as
 * zenith-web builds them (ports/netsurf: the same pinned copy, generated files, overrides and zsys.c), on the PC with
 * a headless front end in the way of upstream's monkey: a file:// page loaded until NetSurf says it is done, then
 * drawn once whole; every plot order written as a line on stdout, which the test script reads.
 *   browser-host URL [WIDTH]
 * Lines: "title T", "extent W H", "text X Y SIZE WEIGHT 'TEXT'", "rect X0 Y0 X1 Y1 FILL", "bitmap X Y W H",
 * "line ...", "done", "error TEXT". The layout measures every character as SIZE/2 pixels wide (a fixed rule the
 * checks can reason with), the font's size in pixels at 96 dpi.
 * Built a second time with HOST_JS (section 14: zenith-web-js's Duktape, bindings and zjs.c): JavaScript on, and from
 * the environment ZJS_LIMIT (the time limit, ms), ZJS_CAP (a heap's KB), WAIT (ms the scheduler runs on after the
 * load: timers), CLICK (a text of the page clicked after the first drawing: "click X Y" and a second drawing,
 * "redraw", follow), REDRAW (D107: ms the scheduler runs on after the first drawing, then "redraw" and a second
 * drawing: running CSS animations), ESC (Esc is "pressed" once a script has run 1 s). Then also "log ..." (zjs.c's -v lines),
 * "jsevent N" (zjs_event's) and "jsbytes N". Section 17: the http: fetcher is linked into this build (plain HTTP to
 * the test's local server, tools/host/net/usys.h), and STEPS ("click TEXT|xy X Y|type TEXT|key ret|wait MS|draw", run in
 * order, each followed by the scheduler for 200 ms or MS and until the page is loaded) is what a user does after the
 * first drawing: "step ..." lines, then "steps done" and the page drawn again. */
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "utils/errors.h"
#include "utils/nsoption.h"
#include "utils/nsurl.h"
#include "utils/messages.h"
#include "netsurf/netsurf.h"
#include "netsurf/misc.h"
#include "netsurf/window.h"
#include "netsurf/fetch.h"
#include "netsurf/browser_window.h"
#include "netsurf/plotters.h"
#include "netsurf/layout.h"
#include "netsurf/bitmap.h"
#include "netsurf/content.h"
#include "css/utils.h"
#include "html/box.h"
#include "html/box_inspect.h"
#include "desktop/scrollbar.h"
#include <dom/dom.h>
#include "html/html_save.h"
#ifndef HOST_JS                         /* (zenith-web-js keeps the whole DOM: no slimming, DESIGN D85) */
#include "zslim.h"
#endif
#include "netsurf/mouse.h"
#include "netsurf/keypress.h"
#include <stdarg.h>
#include "zweb.h"
struct zset zweb_set;                   /* (D110: fetch_http.c's Accept-Language, zlogin.c's settings) */
void zweb_log(const char *fmt, ...)    /* (both: zsvg.c's, D111) */
{
    va_list ap;
    va_start(ap, fmt);
    printf("log ");
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
}
#ifdef HOST_JS
#include "zanim.h"
#include "html/box_inspect.h"
/* (D120, patches 0041, 0051) the stack a script's layout may use: the PC's is big; STACKLEFT=BYTES */
unsigned long zweb_stack_left(void) { return getenv("STACKLEFT") ? strtoul(getenv("STACKLEFT"), 0, 10) : ~0ul; }
int zweb_js_running(unsigned ms) { (void)ms; return getenv("ESC") != NULL; }
bool zweb_busy(void) { return false; }  /* (fetch_http.c: the status line's words, not wanted here) */
void zweb_status(const char *fmt, ...)  /* (round 14: STATUS=1 prints it, "status TEXT") */
{
    if (!getenv("STATUS")) return;
    va_list ap;
    va_start(ap, fmt);
    printf("status ");
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
}
/* (section 18: zpopup.c's new tab and its bar, said as lines "open URL" and "bar TEXT") */
unsigned zweb_acts = 1;                 /* (zweb.c's: the user's clicks and keys) */
void host_open_here(const char *url);   /* (OPENHERE=1: a new tab's page shown in place of the first) */
void zweb_open(const char *url, int tab)
{
    printf("open %s %d\n", url, tab);
    if (getenv("OPENHERE")) host_open_here(url);
}
/* zweb_info: tools/host/zlogin-host.c ("bar TEXT | BUTTON ...", answered by the step "answer N") */
static nserror schedule(int t, void (*cb)(void *), void *p);
nserror zweb_schedule(int ms, void (*cb)(void *), void *p) { return schedule(ms, cb, p); }
unsigned zweb_free_kb(void) { return getenv("FREEKB") ? (unsigned)atoi(getenv("FREEKB")) : 1u << 20; }
unsigned long long zweb_clock_us(void)       /* (zweb.c's on Zenix: zwebaudio.c's figures) */
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long long)t.tv_sec * 1000000u + (unsigned long long)t.tv_nsec / 1000u;
}
#endif

/* (D111) MEMCAP=KB: every allocation that would take the program's live blocks past KB fails (malloc NULL), as Zenix's
 * memory runs out (zmem.c's wrappers there): NetSurf's and QuickJS's paths for a failed request run under the
 * sanitizers, which name a use after free or a double free there. Linked with --wrap (tools/browser-host-test.sh). */
#include <malloc.h>
void *__real_malloc(size_t n);
void *__real_calloc(size_t n, size_t m);
void *__real_realloc(void *p, size_t n);
void __real_free(void *p);
static long long mc_live, mc_cap = -1;
static unsigned long mc_failed;
static bool mc_room(size_t n)
{
    if (mc_cap < 0)
        mc_cap = getenv("MEMCAP") ? atoll(getenv("MEMCAP")) << 10 : 0;
    if (mc_cap && mc_live + (long long)n > mc_cap) {
        if (!mc_failed++)
            fprintf(stderr, "memcap: a request of %zu bytes refused at %lld KB live\n", n, mc_live >> 10);
        return false;
    }
    return true;
}
/* (D113) MEMSITES=1: the live bytes by the allocating caller, printed at the end of the load ("site ADDR BYTES COUNT":
 * addr2line -f -e browser-host ADDR names it); each block's caller and size in a table beside the heap (blocks the C
 * library made itself, strdup's, are not in it and are passed over) */
static int ms_on = -1;
#define MS_N 65536
static struct { void *pc; long long bytes; long n; } ms_tab[MS_N];
#define MB_N (1u << 23)
static struct mblk { void *p, *pc; size_t n; } *mb;
static int ms_get(void)
{
    if (ms_on < 0) {
        ms_on = getenv("MEMSITES") != NULL;
        if (ms_on && !(mb = __real_calloc(MB_N, sizeof *mb))) ms_on = 0;
    }
    return ms_on;
}
static void ms_add(void *pc, long long n, long c)
{
    unsigned h = (unsigned)(((unsigned long)pc >> 2) * 2654435761u) % MS_N;
    while (ms_tab[h].pc && ms_tab[h].pc != pc) h = (h + 1) % MS_N;
    ms_tab[h].pc = pc;
    ms_tab[h].bytes += n;
    ms_tab[h].n += c;
}
static unsigned mb_h(const void *p) { return (unsigned)(((unsigned long)p >> 4) * 2654435761u) & (MB_N - 1); }
/* (D114) the sites at the peak of the load too: the table copied each time the live bytes pass the last copy's by
 * 64 KB ("psite" lines, "peak N KB") */
static struct { void *pc; long long bytes; long n; } ms_ptab[MS_N];
static long long ms_peak;
static void ms_new(void *p, size_t n, void *pc)
{
    if (!p) return;
    unsigned h = mb_h(p);
    while (mb[h].p && mb[h].p != (void *)1) h = (h + 1) & (MB_N - 1);
    mb[h].p = p, mb[h].pc = pc, mb[h].n = n;
    ms_add(pc, (long long)n, 1);
    if (mc_live > ms_peak + 65536) {
        ms_peak = mc_live;
        memcpy(ms_ptab, ms_tab, sizeof ms_tab);
    }
}
static void ms_gone(void *p)
{
    if (!p) return;
    for (unsigned h = mb_h(p); mb[h].p; h = (h + 1) & (MB_N - 1))
        if (mb[h].p == p) {
            ms_add(mb[h].pc, -(long long)mb[h].n, -1);
            mb[h].p = (void *)1;        /* (a tombstone) */
            return;
        }
}
void browser_host_sites(void);
void browser_host_sites(void)
{
    extern char __executable_start;
    for (int i = 0; i < MS_N; i++)
        if (ms_tab[i].pc && ms_tab[i].bytes > 20000)
            printf("site %#lx %lld %ld\n", (unsigned long)((char *)ms_tab[i].pc - &__executable_start),
                   ms_tab[i].bytes, ms_tab[i].n);
    printf("peak %lld KB\n", ms_peak >> 10);
    for (int i = 0; i < MS_N; i++)
        if (ms_ptab[i].pc && ms_ptab[i].bytes > 20000)
            printf("psite %#lx %lld %ld\n", (unsigned long)((char *)ms_ptab[i].pc - &__executable_start),
                   ms_ptab[i].bytes, ms_ptab[i].n);
}
/* (D116) MEMDEPTH=N: the caller N frames further up named instead (zjs.c's zmalloc hides QuickJS's callers: 3 names
 * them), through the C library's backtrace() */
#include <execinfo.h>
static int ms_depth = -1;
static void *ms_pc(void *pc)
{
    if (ms_depth < 0) ms_depth = getenv("MEMDEPTH") ? atoi(getenv("MEMDEPTH")) : 0;
    if (ms_depth > 0 && ms_depth < 14) {
        void *b[16];
        int n = backtrace(b, ms_depth + 2);
        if (n == ms_depth + 2) return b[ms_depth + 1];
    }
    return pc;
}
void *__wrap_malloc(size_t n)
{
    if (!mc_room(n)) return NULL;
    void *p = __real_malloc(n);
    if (p) mc_live += (long long)malloc_usable_size(p);
    if (ms_get()) ms_new(p, n, ms_pc(__builtin_return_address(0)));
    return p;
}
void *__wrap_calloc(size_t n, size_t m)
{
    if (m && n > (size_t)-1 / m) return NULL;
    if (!mc_room(n * m)) return NULL;
    void *p = __real_calloc(n, m);
    if (p) mc_live += (long long)malloc_usable_size(p);
    if (ms_get()) ms_new(p, n * m, ms_pc(__builtin_return_address(0)));
    return p;
}
void __wrap_free(void *p)
{
    if (p) mc_live -= (long long)malloc_usable_size(p);
    if (ms_get()) ms_gone(p);
    __real_free(p);
}
void *__wrap_realloc(void *p, size_t n)
{
    size_t was = p ? malloc_usable_size(p) : 0;
    if (n > was && !mc_room(n - was)) return NULL;
    void *q = __real_realloc(p, n);
    if (q || !n) mc_live += (long long)(q ? malloc_usable_size(q) : 0) - (long long)was;
    if (ms_get() && (q || !n)) {
        ms_gone(p);
        if (q) ms_new(q, n, ms_pc(__builtin_return_address(0)));
    }
    return q;
}

/* (D111) after a pass in which a request failed: NetSurf's caches emptied, as zweb.c's low_memory does on Zenix */
#include "content/llcache.h"
#include "content/fetch.h"
static void mc_low(void)
{
    static unsigned long seen;
    if (mc_failed != seen) {
        seen = mc_failed;
        llcache_clean(true);
    }
}

static int page_w = 800;
static bool quiet;                      /* (a drawing that only finds the texts' places: CLICK) */
static const char *find_text;
static int found_x = -1, found_y;
static bool busy = true, started, quitting;
static struct browser_window *bw;

/* ---- the scheduler ---- */
struct job { long at; void (*cb)(void *); void *p; struct job *next; };
static struct job *jobs;
static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000;
}
static nserror schedule(int t, void (*cb)(void *), void *p)
{
    for (struct job **pp = &jobs; *pp; pp = &(*pp)->next)
        if ((*pp)->cb == cb && (*pp)->p == p) { struct job *j = *pp; *pp = j->next; free(j); break; }
    if (t < 0) return NSERROR_OK;
    struct job *j = malloc(sizeof *j), **pp;
    if (!j) return NSERROR_NOMEM;       /* (D111: MEMCAP reaches here too; zweb.c's checks it) */
    j->at = now_ms() + t; j->cb = cb; j->p = p;
    for (pp = &jobs; *pp && (*pp)->at <= j->at; pp = &(*pp)->next) ;
    j->next = *pp; *pp = j;
    return NSERROR_OK;
}
static void sched_run(void)
{   /* (D103) only what was due on entry: a job that sets itself again at 0 (a slow page's frames) ran for ever */
    long t = now_ms();
    while (jobs && jobs->at <= t) {
        struct job *j = jobs; jobs = j->next;
        void (*cb)(void *) = j->cb; void *p = j->p;
        free(j);
        cb(p);
    }
}
static struct gui_misc_table misc = { .schedule = schedule };
#ifdef HOST_JS
void host_open_here(const char *url)
{
    nsurl *u;
    if (nsurl_create(url, &u) != NSERROR_OK) return;
    browser_window_navigate(bw, u, NULL, BW_NAVIGATE_HISTORY, NULL, NULL, NULL);
    nsurl_unref(u);
}
#endif

#ifndef HOST_JS
/* (Zenix patch 0036) the core tells the front end of a form the user sends: zenith-web's saved logins (zlogin.c, in
 * the harness with JavaScript); this one only says so */
struct form;
void zweb_form_sent(struct form *form, struct nsurl *page, struct browser_window *bw, bool native);
void zweb_form_sent(struct form *form, struct nsurl *page, struct browser_window *bw, bool native)
{
    (void)form; (void)bw;
    printf("form sent from %s%s\n", page ? nsurl_access(page) : "?", native ? "" : " (a script's)");
}
#else
void host_answer(int n);                /* (D110, tools/host/zlogin-host.c) */
#endif

/* ---- the window ---- */
struct gui_window { int dummy; };
static struct gui_window gw1;
static struct gui_window *gw_create(struct browser_window *b, struct gui_window *e, gui_window_create_flags f)
{ (void)b; (void)e; (void)f; return &gw1; }
static void gw_destroy(struct gui_window *g) { (void)g; }
static nserror gw_invalidate(struct gui_window *g, const struct rect *r)
{   /* (D103) INVALIDATE=1: the areas the core asks to be drawn again ("invalidate X0 Y0 X1 Y1", or "all") */
    (void)g;
    if (getenv("INVALIDATE")) {
        static int n;
        if (n++ < 20) {
            if (r) printf("invalidate %d %d %d %d\n", r->x0, r->y0, r->x1, r->y1);
            else printf("invalidate all\n");
        }
    }
    return NSERROR_OK;
}
static bool gw_get_scroll(struct gui_window *g, int *x, int *y) { (void)g; *x = *y = 0; return true; }
static nserror gw_set_scroll(struct gui_window *g, const struct rect *r) { (void)g; (void)r; return NSERROR_OK; }
static nserror gw_dims(struct gui_window *g, int *w, int *h) { (void)g; *w = page_w; *h = 600; return NSERROR_OK; }
static bool caret;                      /* (section 17) keys go to the page with a caret or a hidden one, as zweb.c */
static void gw_place_caret(struct gui_window *g, int x, int y, int h, const struct rect *clip)
{ (void)g; (void)x; (void)y; (void)h; (void)clip; caret = true; }
static nserror gw_event(struct gui_window *g, enum gui_window_event e)
{
    (void)g;
    if (e == GW_EVENT_REMOVE_CARET || e == GW_EVENT_NEW_CONTENT) caret = false;
    if (e == GW_EVENT_START_THROBBER) { busy = true; started = true; }
    if (e == GW_EVENT_STOP_THROBBER) busy = false;
#ifdef HOST_JS
    if (e == GW_EVENT_STOP_THROBBER && bw)  /* (D110: a saved login filled in, or offered, as zweb.c does) */
        zlogin_page_done(bw, browser_window_access_url(bw));
#endif
    return NSERROR_OK;
}
static void gw_title(struct gui_window *g, const char *t) { (void)g; printf("title %s\n", t); }
static struct gui_window_table win = {
    .create = gw_create, .destroy = gw_destroy, .invalidate = gw_invalidate, .get_scroll = gw_get_scroll,
    .set_scroll = gw_set_scroll, .get_dimensions = gw_dims, .event = gw_event, .set_title = gw_title,
    .place_caret = gw_place_caret,
};

/* ---- fetch: the resources from the pinned copy ---- */
static const char *res_dir;
static const char *ft_type(const char *p)
{
    const char *e = strrchr(p, '.');
    if (e && !strcmp(e, ".css")) return "text/css";
    if (e && (!strcmp(e, ".html") || !strcmp(e, ".htm"))) return "text/html";
    if (e && !strcmp(e, ".gif")) return "image/gif";
    if (e && (!strcmp(e, ".js") || !strcmp(e, ".mjs"))) return "application/javascript";
    return "text/plain";
}
static struct nsurl *ft_res(const char *path)
{
    char b[1024];
    nsurl *u = 0;
    snprintf(b, sizeof b, "file://%s/%s", res_dir, path);
    nsurl_create(b, &u);
    return u;
}
static struct gui_fetch_table fetch = { .filetype = ft_type, .get_resource_url = ft_res };

/* ---- bitmaps ---- */
struct bitmap { int w, h; bool opaque; unsigned char *px; };
static void *b_create(int w, int h, enum gui_bitmap_flags f)
{
    struct bitmap *b = calloc(1, sizeof *b);
    b->w = w; b->h = h; b->opaque = f & BITMAP_OPAQUE;
    b->px = calloc((size_t)w * h, 4);
    return b;
}
static void b_destroy(void *v) { struct bitmap *b = v; free(b->px); free(b); }
static void b_set_opaque(void *v, bool o) { ((struct bitmap *)v)->opaque = o; }
static bool b_get_opaque(void *v) { return ((struct bitmap *)v)->opaque; }
static unsigned char *b_buf(void *v) { return ((struct bitmap *)v)->px; }
static size_t b_stride(void *v) { return (size_t)((struct bitmap *)v)->w * 4; }
static int b_w(void *v) { return ((struct bitmap *)v)->w; }
static int b_h(void *v) { return ((struct bitmap *)v)->h; }
static void b_mod(void *v) { (void)v; }
static nserror b_render(struct bitmap *b, struct hlcache_handle *c) { (void)b; (void)c; return NSERROR_NOT_IMPLEMENTED; }
static struct gui_bitmap_table bitmaps = {
    .create = b_create, .destroy = b_destroy, .set_opaque = b_set_opaque, .get_opaque = b_get_opaque,
    .get_buffer = b_buf, .get_rowstride = b_stride, .get_width = b_w, .get_height = b_h, .modified = b_mod,
    .render = b_render,
};

/* ---- layout: SIZE/2 pixels a character ---- */
static int px_of(const plot_font_style_t *f) { return (int)(((long)f->size * 4 / 3) >> PLOT_STYLE_RADIX); }
static int chw(const plot_font_style_t *f) { int w = px_of(f) / 2; return w < 1 ? 1 : w; }
static size_t nchars(const char *s, size_t n)
{
    size_t c = 0;
    for (size_t i = 0; i < n; i++) if (((unsigned char)s[i] & 0xC0) != 0x80) c++;
    return c;
}
static nserror l_width(const plot_font_style_t *f, const char *s, size_t n, int *w)
{ *w = (int)nchars(s, n) * chw(f); return NSERROR_OK; }
static nserror l_position(const plot_font_style_t *f, const char *s, size_t n, int x, size_t *off, int *ax)
{
    int w = 0, cw = chw(f);
    size_t i = 0;
    while (i < n) {
        size_t j = i + 1;
        while (j < n && ((unsigned char)s[j] & 0xC0) == 0x80) j++;
        if (x < w + cw / 2) break;
        w += cw; i = j;
    }
    *off = i; *ax = w;
    return NSERROR_OK;
}
static nserror l_split(const plot_font_style_t *f, const char *s, size_t n, int x, size_t *off, int *ax)
{
    int w = 0, cw = chw(f), spx = 0;
    size_t i = 0, sp = 0;
    while (i < n) {
        if (s[i] == ' ' && i) { sp = i; spx = w; }
        size_t j = i + 1;
        while (j < n && ((unsigned char)s[j] & 0xC0) == 0x80) j++;
        w += cw; i = j;
        if (w > x && sp) { *off = sp; *ax = spx; return NSERROR_OK; }
    }
    *off = n; *ax = w;
    return NSERROR_OK;
}
static struct gui_layout_table layout = { .width = l_width, .position = l_position, .split = l_split };

/* ---- D94 (docs/d94-render.md): with ZFONTS=DIR (display/ttf), Zenix's own measures instead of SIZE/2: the Go
 * fonts at the sizes zplot.c takes (zfont.h), each character's advance in whole pixels as ttf2font -a makes it, and
 * at SCALE the measuring at the drawn size divided back (zplot.c's measure_font/css_px) ---- */
#include "zfont.h"
#include "../../display/ttf/ttf.h"
struct zf { struct ttf t; unsigned char *d; int hi, lo; struct { int lines, em64; int adv[256], a64[256]; } c[8]; int nc; };
static int zfrac = 1;                   /* (D107) zplot.c's 1/64 pixel and stretch (a server with DPYCAP_FRAC); ZFRAC=0 off */
static struct zf zfs[3];                /* go, go-medium, go-mono */
#include "zsym.h"
#include "zpath.h"
static struct zf zsym;                  /* (D116) the symbols font (zenix-symbols.ttf), read with the Go fonts */
static int zq = 2;
static bool zf_load(struct zf *f, const char *dir, const char *name)
{
    char p[1024];
    snprintf(p, sizeof p, "%s/%s.ttf", dir, name);
    FILE *fp = fopen(p, "rb");
    if (!fp) return false;
    f->d = malloc(1 << 20);
    unsigned n = (unsigned)fread(f->d, 1, 1 << 20, fp);
    fclose(fp);
    if (ttf_open(&f->t, f->d, n)) return false;
    f->hi = f->t.asc; f->lo = f->t.desc;    /* (ttfont.c's layout(): the Latin-1 extent) */
    for (unsigned ch = 33; ch < 256; ch++) {
        if (ch >= 0x7F && ch < 0xA0) continue;
        unsigned g = ttf_index(&f->t, ch);
        int x0, y0, x1, y1;
        if (!g || ttf_box(&f->t, g, &x0, &y0, &x1, &y1)) continue;
        if (y1 > f->hi) f->hi = y1;
        if (y0 < f->lo) f->lo = y0;
    }
    return true;
}
static int zf_adv(struct zf *f, int em64, unsigned cp)
{
    unsigned g = ttf_index(&f->t, cp);
    int a, l;
    if (!g) return cp == 32 ? (em64 / 4 + 32) >> 6 : 8;
    ttf_hmetrics(&f->t, g, &a, &l);
    return (a * em64 / (int)f->t.upem + 32) >> 6;
}
/* (D107) the exact advance in 1/64 as ttf2font -a keeps it (ZAFF_FRAC: whole + fraction) */
static int zf_adv64(struct zf *f, int em64, unsigned cp)
{
    unsigned g = ttf_index(&f->t, cp);
    int a, l;
    if (!g) return zf_adv(f, em64, cp) * 64;
    ttf_hmetrics(&f->t, g, &a, &l);
    return a * em64 / (int)f->t.upem;
}
static int *zf_table(const plot_font_style_t *fs, int **em)
{
    struct zf *f = &zfs[fs->family == PLOT_FONT_FAMILY_MONOSPACE ? 2 : fs->weight >= 600 ? 1 : 0];
    int lines = zfont_lines((long)fs->size * zq / 2, PLOT_STYLE_RADIX);
    for (int i = 0; i < f->nc; i++)
        if (f->c[i].lines == lines) { *em = &f->c[i].em64; return f->c[i].adv; }
    int i = f->nc < 8 ? f->nc++ : 7;
    int e = lines * 64 * (int)f->t.upem / (f->hi - f->lo);
    if (e > 64 * 128) e = 64 * 128;
    f->c[i].lines = lines; f->c[i].em64 = e;
    for (unsigned c = 0; c < 256; c++) f->c[i].adv[c] = zf_adv(f, e, c), f->c[i].a64[c] = zf_adv64(f, e, c);
    *em = &f->c[i].em64;
    return f->c[i].adv;
}
static int zf_cw(const plot_font_style_t *fs, const char *s, size_t n, size_t *i)
{
    const unsigned char *u = (const unsigned char *)s;
    unsigned c = u[*i];
    int k = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
    if (k <= 0 || *i + (size_t)k >= n + (k > 0)) { (*i)++; }
    else {
        c &= 0x3F >> k;
        for (int j = 1; j <= k; j++) c = c << 6 | (u[*i + j] & 0x3F);
        *i += (size_t)k + 1;
    }
    int *em, *t = zf_table(fs, &em);
    /* (D107) in 1/64 pixel: with zfrac the exact advance stretched to the CSS size (zplot.c's TA_FRAC run) */
    int lines = zfont_lines((long)fs->size * zq / 2, PLOT_STYLE_RADIX);
    int kk = zfrac ? zfont_stretch((long)fs->size * zq / 2, PLOT_STYLE_RADIX, lines) : 2048;
    if (c < 256) return c == 0xAD ? 0 : zfrac ? zfont_step(t[256 + c], kk) : t[c] * 64;   /* (D102: a soft hyphen
                                                 * takes no room, as zplot.c; t + 256: the a64 table) */
    if (c >= 0x2000 && c < 0x3000 && zsym_is(c) && zsym.d) {     /* (D116) the symbols font's, as zplot.c */
        unsigned g = ttf_index(&zsym.t, c);
        int a, l;
        if (g && !ttf_hmetrics(&zsym.t, g, &a, &l)) {
            int a64 = zsym_a64(a, zsym.t.upem, zsym_em64(lines));
            return zfrac ? zfont_step(a64, kk) : (a64 + 32) >> 6 << 6;
        }
    }
    int w = zf_adv(&zfs[fs->family == PLOT_FONT_FAMILY_MONOSPACE ? 2 : fs->weight >= 600 ? 1 : 0], *em, c) * 64;
    return zfrac ? zfont_step(w, kk) : w;
}
static int zf_css(int w) { return zq == 2 ? w : (w * 2 + zq - 1) / zq; }
/* (D100) letter-/word-spacing as zplot.c adds it */
static int zf_sp(const plot_font_style_t *f, const char *s, size_t at)
{ return f->letter_spacing + (s[at] == ' ' ? f->word_spacing : 0); }
static nserror z_width(const plot_font_style_t *f, const char *s, size_t n, int *w)
{
    int x = 0, sp = 0;
    for (size_t i = 0; i < n; ) { size_t at = i; x += zf_cw(f, s, n, &i); sp += zf_sp(f, s, at); }
    *w = zf_css((x + 63) >> 6) + (sp >> 10);
    return NSERROR_OK;
}
static nserror z_position(const plot_font_style_t *f, const char *s, size_t n, int x, size_t *off, int *ax)
{
    int w = 0;
    size_t i = 0;
    x = x * zq / 2 * 64;
    while (i < n) {
        size_t at = i;
        int cw = zf_cw(f, s, n, &i) + ((zf_sp(f, s, at) * zq / 2) >> 4);
        if (x < w + cw / 2) { i = at; break; }
        w += cw;
    }
    *off = i; *ax = zf_css((w + 63) >> 6);
    return NSERROR_OK;
}
/* (D102, patch 0026: as zplot.c) a line may break after a hyphen between letters (not before a digit) and after a slash
 * before a letter or digit (not in "//"), as Firefox's line breaker does: "long-|distance", "example.com/|path" */
static int brk_after(const char *s, size_t n, size_t i)
{
    unsigned char c = (unsigned char)s[i], p, x;
    if (i == 0 || i + 1 >= n || (c != '-' && c != '/'))
        return 0;
    p = (unsigned char)s[i - 1];
    x = (unsigned char)s[i + 1];
    if (c == '-')
        return (p >= 0x80 || ((p | 32) >= 'a' && (p | 32) <= 'z')) && x != ' ' && x != '-' && !(x >= '0' && x <= '9');
    return p != '/' && p != ' ' && (x >= 0x80 || (x >= '0' && x <= '9') || ((x | 32) >= 'a' && (x | 32) <= 'z'));
}

static nserror z_split(const plot_font_style_t *f, const char *s, size_t n, int x, size_t *off, int *ax)
{
    int w = 0, spx = 0;
    size_t i = 0, sp = 0;
    x = x * zq / 2 * 64;
    while (i < n) {
        if (s[i] == ' ' && i) { sp = i; spx = w; }
        size_t at = i;
        w += zf_cw(f, s, n, &i) + ((zf_sp(f, s, at) * zq / 2) >> 4);
        if (w > x && sp) { *off = sp; *ax = zf_css((spx + 63) >> 6); return NSERROR_OK; }
        if (brk_after(s, n, at)) { sp = i; spx = w; }
    }
    *off = n; *ax = zf_css((w + 63) >> 6);
    return NSERROR_OK;
}
static struct gui_layout_table zlayout = { .width = z_width, .position = z_position, .split = z_split };

/* ---- the plotters: one line each ---- */
static struct rect hclip = { -100000, -100000, 100000, 100000 };
static nserror p_clip(const struct redraw_context *c, const struct rect *r)
{   /* "clip X0 Y0 X1 Y1" with CLIPS set (section 18: what a part's drawing is cut to) */
    (void)c;
    hclip = *r;                         /* (D106: a repeated picture fills it) */
    if (!quiet && getenv("CLIPS")) printf("clip %d %d %d %d\n", r->x0, r->y0, r->x1, r->y1);
    return NSERROR_OK;
}
static nserror p_arc(const struct redraw_context *c, const plot_style_t *s, int x, int y, int r, int a, int b)
{ if (quiet) return NSERROR_OK; (void)c; (void)s; printf("arc %d %d %d %d %d\n", x, y, r, a, b); return NSERROR_OK; }
static unsigned rgb(colour c) { return (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF); }
static nserror p_disc(const struct redraw_context *c, const plot_style_t *s, int x, int y, int r)
{ if (quiet) return NSERROR_OK; (void)c; printf("disc %d %d %d %06x\n", x, y, r, rgb(s->fill_colour)); return NSERROR_OK; }
static nserror p_line(const struct redraw_context *c, const plot_style_t *s, const struct rect *l)
{ if (quiet) return NSERROR_OK; (void)c; printf("line %d %d %d %d %06x\n", l->x0, l->y0, l->x1, l->y1, s->stroke_colour & 0xFFFFFF); return NSERROR_OK; }
static nserror p_rect(const struct redraw_context *c, const plot_style_t *s, const struct rect *r)
{ if (quiet) return NSERROR_OK;
    (void)c;
    if (s->fill_type != PLOT_OP_TYPE_NONE)
        printf("rect %d %d %d %d %06x\n", r->x0, r->y0, r->x1, r->y1, rgb(s->fill_colour));
    return NSERROR_OK;
}
static nserror p_poly(const struct redraw_context *c, const plot_style_t *s, const int *p, unsigned n)
{   /* "polygon N FILL X Y X Y ..." (D98: the render harness paints them) */
    if (quiet) return NSERROR_OK;
    (void)c;
    printf("polygon %u %06x", n, rgb(s->fill_colour));
    int x0 = p[0], y0 = p[1], x1 = p[0], y1 = p[1];
    for (unsigned i = 0; i < n * 2; i++) {
        printf(" %d", p[i]);
        if (i & 1) { if (p[i] < y0) y0 = p[i]; if (p[i] > y1) y1 = p[i]; }
        else { if (p[i] < x0) x0 = p[i]; if (p[i] > x1) x1 = p[i]; }
    }
    /* "pbox X0 Y0 X1 Y1 FILL": its bounding box, as a rect line reads (patch 0023's rounded backgrounds) */
    printf("\npbox %d %d %d %d %06x\n", x0, y0, x1, y1, rgb(s->fill_colour));
    return NSERROR_OK;
}
/* (round 14) zplot.c's path drawing itself (zpath.c): "span X0 Y X1 COV RRGGBB" lines, COV of 256 */
static void path_span(void *u, int x0, int y, int x1, unsigned cov)
{
    printf("span %d %d %d %u %06x\n", x0, y, x1, cov, *(unsigned *)u);
}
static nserror p_path(const struct redraw_context *c, const plot_style_t *s, const float *p, unsigned n, const float t[6])
{   /* "path N X Y STROKE FILL": its number of floats, where its first point lands, its colours (section 16); then
     * its spans as zplot.c draws them (ZPATH_AA as on a server that blends; ZAA=0: whole pixels) */
    if (quiet || n < 3) return NSERROR_OK;
    (void)c;
    printf("path %u %d %d %06x", n, (int)(t[0] * p[1] + t[2] * p[2] + t[4]), (int)(t[1] * p[1] + t[3] * p[2] + t[5]),
           s->stroke_colour == NS_TRANSPARENT ? 0x1000000u : rgb(s->stroke_colour));
    printf(" %06x\n", s->fill_colour == NS_TRANSPARENT ? 0x1000000u : rgb(s->fill_colour));
    int clip[4] = { hclip.x0 < -4096 ? -4096 : hclip.x0, hclip.y0 < -4096 ? -4096 : hclip.y0,
                    hclip.x1 > 8192 ? 8192 : hclip.x1, hclip.y1 > 16384 ? 16384 : hclip.y1 };
    int fl = (getenv("ZAA") && !atoi(getenv("ZAA"))) || s->fill_type == PLOT_OP_TYPE_DASH ? 0 : ZPATH_AA;
    if (s->fill_type == PLOT_OP_TYPE_DOT)       /* (patch 0043: svg.c's fill-rule evenodd; DASH a gradient's piece) */
        fl |= ZPATH_EVENODD;
    unsigned col;
    if (s->fill_colour != NS_TRANSPARENT) {
        col = rgb(s->fill_colour);
        if (zpath_draw(p, n, t, 0, fl, clip, path_span, &col) < 0)
            printf("log path: too big to draw\n");
    }
    if (s->stroke_colour != NS_TRANSPARENT) {
        col = rgb(s->stroke_colour);
        float w = (float)s->stroke_width / (1 << PLOT_STYLE_RADIX);
        if (zpath_draw(p, n, t, w > 0 ? w : 1, fl | (s->stroke_type == PLOT_OP_TYPE_DOT ? ZPATH_ROUND : 0), clip,
                       path_span, &col) < 0)
            printf("log path: too big to draw\n");
    }
    return NSERROR_OK;
}
static nserror p_bitmap(const struct redraw_context *c, struct bitmap *b, int x, int y, int w, int h, colour bg,
                        bitmap_flags_t f)
{ if (quiet) return NSERROR_OK;
    (void)c; (void)bg;
    unsigned px0 = 0;
    if (b && b->px) {                   /* (D104: its first pixel over white, as a faded picture shows) */
        unsigned al = b->px[3];
        for (int k = 0; k < 3; k++) px0 = px0 << 8 | (b->px[k] * al + 255 * (255 - al)) / 255;
    }
    if (f & BITMAPF_REPEAT_X) { w = hclip.x1 - hclip.x0; x = hclip.x0; }   /* (D106: the tiles as one) */
    if (f & BITMAPF_REPEAT_Y) { h = hclip.y1 - hclip.y0; y = hclip.y0; }
    if (b && b->px && getenv("BMPPIX") && b->w * b->h <= 160 * 160 && !(f & (BITMAPF_REPEAT_X | BITMAPF_REPEAT_Y))) {
        /* (D116) the picture's own pixels too, RGBA in hex, for the render harness (browser-render.sh sets it) */
        printf("bitmap %d %d %d %d %06x %d %d ", x, y, w, h, px0, b->w, b->h);
        for (long i = 0; i < (long)b->w * b->h * 4; i++) printf("%02x", b->px[i]);
        printf("\n");
    } else
        printf("bitmap %d %d %d %d %06x\n", x, y, w, h, px0);
    if (b && b->px && getenv("BMPDUMP")) {      /* (D103) the picture's own pixels as a PPM, and how many are lit */
        static int nd;
        char fn[512];
        snprintf(fn, sizeof fn, "%s-%d.ppm", getenv("BMPDUMP"), nd++);
        FILE *fp = fopen(fn, "wb");
        unsigned lit = 0, clear = 0;
        if (fp) fprintf(fp, "P6\n%d %d\n255\n", b->w, b->h);
        for (long i = 0; i < (long)b->w * b->h; i++) {
            const unsigned char *q = b->px + i * 4;
            lit += (q[0] | q[1] | q[2]) != 0;
            clear += q[3] == 0;
            if (fp) fwrite(q, 1, 3, fp);
        }
        if (fp) fclose(fp);
        printf("bitmapdump %s %dx%d lit %u clear %u\n", fn, b->w, b->h, lit, clear);
    }
    return NSERROR_OK;
}
static nserror p_text(const struct redraw_context *c, const plot_font_style_t *f, int x, int y, const char *s, size_t n)
{
    (void)c;
    if (find_text && found_x < 0 && n == strlen(find_text) && !memcmp(s, find_text, n)) {
        found_x = x + 2;
        found_y = y - 2;
    }
    if (quiet) return NSERROR_OK;
    if (zfs[0].d)                       /* (D94: the Go font and its lines, for the render harness's picture) */
        printf("zfont %d %d\n", f->family == PLOT_FONT_FAMILY_MONOSPACE ? 2 : f->weight >= 600 ? 1 : 0,
               zfont_lines(f->size, PLOT_STYLE_RADIX));
    if (PLOT_FONT_TURN(f->flags))       /* (D107, ZTURN=1: a turned run, as zplot.c sends it to the server) */
        printf("turn %d\n", PLOT_FONT_TURN(f->flags));
    printf("text %d %d %d %d %06x '%.*s'\n", x, y, px_of(f), f->weight, rgb(f->foreground), (int)n, s);
    return NSERROR_OK;
}
static struct plotter_table plot = {     /* (D103: KNOCKOUT=1 as zplot.c, NetSurf's reordering on) */
    .clip = p_clip, .arc = p_arc, .disc = p_disc, .line = p_line, .rectangle = p_rect, .polygon = p_poly,
    .path = p_path, .bitmap = p_bitmap, .text = p_text, .option_knockout = false,
};

/* (D113) WIDE=N: "wide X Y W H TYPE tag.class < parent < ..." for each box wider than N pixels whose parent is not
 * (where a page's width runs away) */
static void box_name(struct box *b, char *o, size_t n)
{
    dom_string *nm = NULL, *cl = NULL;
    o[0] = 0;
    if (!b->node) { snprintf(o, n, "(anon %d)", b->type); return; }
    if (dom_node_get_node_name(b->node, &nm) == DOM_NO_ERR && nm)
        snprintf(o, n, "%.*s", (int)dom_string_byte_length(nm), dom_string_data(nm));
    dom_string *k = NULL;
    if (dom_string_create((const uint8_t *)"class", 5, &k) == DOM_NO_ERR &&
        dom_element_get_attribute(b->node, k, &cl) == DOM_NO_ERR && cl) {
        size_t l = strlen(o);
        snprintf(o + l, n - l, ".%.*s", (int)(dom_string_byte_length(cl) > 90 ? 90 : dom_string_byte_length(cl)),
                 dom_string_data(cl));
        dom_string_unref(cl);
    }
    if (k) dom_string_unref(k);
    if (nm) dom_string_unref(nm);
}
static void scroll_box(struct box *b, const char *id, int dy)
{
    for (; b; b = b->next) {
        if (b->id && !strcmp(lwc_string_data(b->id), id) && b->scroll_y)
            scrollbar_set(b->scroll_y, dy, false);
        scroll_box(b->children, id, dy);
    }
}
static void dump_wide(struct box *b, int n)
{
    for (; b; b = b->next) {
        if (n < 0) {                    /* (WIDE=-1: every box, its width, minimum and maximum) */
            char t[200];
            box_name(b, t, sizeof t);
            int d = 0;
            for (struct box *p = b->parent; p; p = p->parent) d++;
            printf("all %*s%d x %d min %d max %d type %d %s\n", d, "", b->width, b->height, b->min_width, b->max_width,
                   b->type, t);
        } else if (b->width > n && (!b->parent || b->parent->width <= n)) {
            int x, y;
            box_coords(b, &x, &y);
            char t[200];
            box_name(b, t, sizeof t);
            printf("wide %d %d %d %d type %d %s", x, y, b->width, b->height, b->type, t);
            int k = 0;
            for (struct box *p = b->parent; p && k < 4; p = p->parent, k++) {
                box_name(p, t, sizeof t);
                printf(" < %s(%d)", t, p->width);
            }
            printf("\n");
            static struct box *said;
            if (getenv("WIDEKIDS") && b->parent && b->parent != said && (said = b->parent))
                for (struct box *c = b->parent->children; c; c = c->next) {   /* (its siblings, the first time) */
                    box_name(c, t, sizeof t);
                    printf("  kid %d x %d min %d max %d type %d %s\n", c->width, c->height, c->min_width,
                           c->max_width, c->type, t);
                }
        }
        dump_wide(b->children, n);
    }
}

/* (D94) "box ID X Y W H" for each element with an id (its first box; an inline one joined with its pieces up to its
 * end on later lines), in CSS pixels from the page's top left, for tools/browser-render.sh */
static void dump_boxes(struct box *b)
{
    for (; b; b = b->next) {
        if (b->id && b->type != BOX_INLINE_END) {
            int x, y;
            box_coords(b, &x, &y);
            int bl = b->border ? b->border[LEFT].width : 0, bt = b->border ? b->border[TOP].width : 0;
            int br = b->border ? b->border[RIGHT].width : 0, bb = b->border ? b->border[BOTTOM].width : 0;
            int x0 = x - bl, y0 = y - bt;
            int x1 = x + b->padding[LEFT] + b->width + b->padding[RIGHT] + br;
            int y1 = y + b->padding[TOP] + b->height + b->padding[BOTTOM] + bb;
            int carea = 0, ch = 0;
            if (b->type == BOX_INLINE && b->style && !b->object && !b->gadget) {  /* (an inline: its font's content area) */
                css_fixed fs = 0;
                css_unit fu = CSS_UNIT_PX;
                css_computed_font_size(b->style, &fs, &fu);
                int a = (int)(((long)fs * 1935 / 32 + 512) / 1024), d = (int)(((long)fs * 432 / 32 + 512) / 1024);
                ch = (a + 63) / 64 + (d + 63) / 64;
                if (fu == CSS_UNIT_PX && ch < y1 - y0 - bt - bb - b->padding[TOP] - b->padding[BOTTOM]) {
                    int lead = (b->height - ch) / 2;
                    y0 += lead; y1 -= b->height - ch - lead;
                    carea = 1;
                }
            }
            if (b->type == BOX_INLINE && b->inline_end)
                for (struct box *c = b->next; c && c != b->inline_end->next; c = c->next) {
                    int cx, cy;
                    box_coords(c, &cx, &cy);
                    if (c->type == BOX_INLINE_END) {     /* (D102: the inline's right padding and border) */
                        int e = cx + c->padding[RIGHT] + (c->border ? c->border[RIGHT].width : 0);
                        if (c == b->inline_end && e > x1) x1 = e;
                        continue;
                    }
                    if (cx < x0) x0 = cx;
                    if (cx + c->width > x1) x1 = cx + c->width;
                    if (carea && c->type == BOX_TEXT && c->style == b->style) {
                        int t0 = cy + (c->height - ch) / 2;    /* (D107: its own text: its content area, as
                                                                 * Firefox's; on a later line too) */
                        if (t0 < y0) y0 = t0;
                        if (t0 + ch > y1) y1 = t0 + ch;
                        continue;
                    }
                    if (cy < y0) y0 = cy;
                    if (cy + c->height > y1) y1 = cy + c->height;
                }
            for (struct box *p = b; p; p = p->parent) {     /* (D102: drawn scaled about a scaled box's centre) */
                float k = box_transform_scale(p), cs, sn;
                if (k == 1 && !box_transform_rotation(p, &cs, &sn)) continue;
                int px, py;
                box_coords(p, &px, &py);
                float cx = px - p->border[LEFT].width + (p->border[LEFT].width + p->padding[LEFT] + p->width +
                           p->padding[RIGHT] + p->border[RIGHT].width) / 2;
                float cy = py - p->border[TOP].width + (p->border[TOP].width + p->padding[TOP] + p->height +
                           p->padding[BOTTOM] + p->border[BOTTOM].width) / 2;
                x0 = (int)(cx + (x0 - cx) * k); x1 = (int)(cx + (x1 - cx) * k);
                y0 = (int)(cy + (y0 - cy) * k); y1 = (int)(cy + (y1 - cy) * k);
                if (box_transform_rotation(p, &cs, &sn)) {  /* (D104: a turned box: its corners' bounding box) */
                    float X[4] = { x0, x1, x1, x0 }, Y[4] = { y0, y0, y1, y1 }, a0 = 1e9, a1 = -1e9, b0 = 1e9, b1 = -1e9;
                    for (int q = 0; q < 4; q++) {
                        float u = cx + (X[q] - cx) * cs - (Y[q] - cy) * sn, v = cy + (X[q] - cx) * sn + (Y[q] - cy) * cs;
                        if (u < a0) a0 = u; if (u > a1) a1 = u; if (v < b0) b0 = v; if (v > b1) b1 = v;
                    }
                    x0 = (int)(a0 + .5f); x1 = (int)(a1 + .5f); y0 = (int)(b0 + .5f); y1 = (int)(b1 + .5f);
                }
            }
            printf("box %s %d %d %d %d\n", lwc_string_data(b->id), x0, y0, x1 - x0, y1 - y0);
        }
        if (b->children) dump_boxes(b->children);
    }
}

/* downloads: counted ("download NAME", "download done N bytes" or "download failed: WHY") */
#include "netsurf/download.h"
#include "desktop/download.h"
struct gui_download_window { unsigned long got; struct download_context *c; };
static struct gui_download_window *d_create(struct download_context *c, struct gui_window *g)
{
    (void)g;
    struct gui_download_window *w = calloc(1, sizeof *w);
    w->c = c;
    printf("download %s\n", download_context_get_filename(c));
    return w;
}
static nserror d_data(struct gui_download_window *w, const char *p, unsigned int n) { (void)p; w->got += n; return NSERROR_OK; }
static void d_error(struct gui_download_window *w, const char *why)
{ printf("download failed: %s\n", why); download_context_destroy(w->c); free(w); }
static void d_done(struct gui_download_window *w)
{ printf("download done %lu bytes\n", w->got); download_context_destroy(w->c); free(w); }
static struct gui_download_table downloads = { .create = d_create, .data = d_data, .error = d_error, .done = d_done };

static nserror defaults(struct nsoption_s *d)
{
    (void)d;
    nsoption_set_int(font_size, getenv("ZFONTS") ? 120 : 105);     /* (D94: zweb.c's 16 pixels with Zenix's fonts) */
    if (getenv("ZFONTS"))               /* (D107: zweb.c's minimum, 5 pt) */
        nsoption_set_int(font_min_size, 50);
    if (getenv("SCALE"))                /* (D93) the page's scale in percent, as zweb.c sets the desktop's */
        nsoption_set_int(scale, atoi(getenv("SCALE")));
#ifdef HOST_JS
    nsoption_set_bool(enable_javascript, true);
#else
    nsoption_set_bool(enable_javascript, false);
#endif
    return NSERROR_OK;
}

#ifndef HOST_JS
nserror zweb_http_register(void) { return NSERROR_OK; }     /* (no network here: file:// pages) */
#endif
/* a measuring build's hook (tools/browser-memprof.sh): the live blocks after the page is drawn */
void browser_host_measure(const char *when) __attribute__((weak));

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: browser-host RESOURCES URL [WIDTH]\n");
        return 2;
    }
    res_dir = argv[1];
    if (argc > 3) page_w = atoi(argv[3]);
#ifdef HOST_JS
    zset_read(&zweb_set, 0);            /* (D110: the settings, as zweb.c reads them; HOME's, else the defaults) */
    zqjs_source_max = zweb_set.script_source ? (size_t)-1 : 256;     /* (D116: script-source, as zweb.c) */
    if (getenv("ZQJS_SOURCE_MAX")) zqjs_source_max = (size_t)atol(getenv("ZQJS_SOURCE_MAX"));    /* (a measure) */
#endif
#ifndef HOST_JS
    if (!getenv("ZSLIM_OFF") && !getenv("ZSLIM_NOHOOK"))
        zslim_install();
#endif
#ifdef HOST_JS
    if (getenv("ZJS_LIMIT")) zjs_limit = (unsigned)atoi(getenv("ZJS_LIMIT"));
    if (getenv("ZJS_CAP")) zjs_cap = (size_t)atol(getenv("ZJS_CAP")) << 10;
    /* (section 17: AddressSanitizer's frames are several times a 68k's; React's click handling passed 160 KB here) */
    zjs_stack = (size_t)(getenv("ZJS_STACK") ? atol(getenv("ZJS_STACK")) : 1024) << 10;
    {   /* (D120) the running CSS animations, the JavaScript part's on Zenix (zanim.c; zjspart.c sets these there) */
        extern void (*nscss_anim_record)(const char *, size_t);
        nscss_anim_record = zak_record;
        box_anim_hook = zak_hook;
        box_anim_forget = zak_forget;
    }
#endif
    struct netsurf_table t = { .misc = &misc, .window = &win, .fetch = &fetch, .bitmap = &bitmaps, .layout = &layout,
                              .download = &downloads };
    if (getenv("PAGEMAX")) fetch_size_max = (size_t)atol(getenv("PAGEMAX")) << 10;     /* (audit desktop2-05) */
    if (getenv("ZFRAC") && *getenv("ZFRAC") == '0')
        zfrac = 0;
    plot_text_turns = getenv("ZTURN") && *getenv("ZTURN") == '1';
    if (getenv("ZFONTS")) {             /* (D94) Zenix's own font measures */
        if (!zf_load(&zfs[0], getenv("ZFONTS"), "go") || !zf_load(&zfs[1], getenv("ZFONTS"), "go-medium") ||
            !zf_load(&zfs[2], getenv("ZFONTS"), "go-mono")) {
            printf("error fonts\n");
            return 1;
        }
        if (!getenv("ZSYM") || *getenv("ZSYM") != '0')     /* (D116; ZSYM=0: without it, as before) */
            if (!zf_load(&zsym, getenv("ZFONTS"), "zenix-symbols")) zsym.d = 0;
        if (getenv("SCALE")) zq = atoi(getenv("SCALE")) / 50;
        if (zq < 2) zq = 2;
        t.layout = &zlayout;
    }
    if (netsurf_register(&t) != NSERROR_OK || nsoption_init(defaults, &nsoptions, &nsoptions_default) != NSERROR_OK ||
        netsurf_init(NULL) != NSERROR_OK) {
        printf("error init\n");
        return 1;
    }
    bitmap_fmt_t fmt = { .layout = BITMAP_LAYOUT_R8G8B8A8, .pma = false };
    bitmap_set_format(&fmt);
    nscss_screen_dpi = F_96;            /* (D94: zweb.c's: a CSS pixel is a pixel) */
    zsvg_init();                        /* (both browsers: SVG and var(), D111) */
    nsurl *u;
    if (nsurl_create(argv[2], &u) != NSERROR_OK ||
        browser_window_create(BW_CREATE_HISTORY, u, NULL, NULL, &bw) != NSERROR_OK) {
        printf("error url\n");
        return 1;
    }
    nsurl_unref(u);
    long end = now_ms() + (getenv("LOADMS") ? atol(getenv("LOADMS")) : 10000);    /* (D111: the MEMCAP test's 2 s) */
    while ((busy || !started) && now_ms() < end) {
        sched_run();
        mc_low();
        struct timespec ts = { 0, 2000000 };
        nanosleep(&ts, 0);
    }
#ifdef HOST_JS
    long wait = getenv("WAIT") ? atol(getenv("WAIT")) : 0;
    for (long until = now_ms() + wait; now_ms() < until || busy; ) {
        sched_run();
        mc_low();
        struct timespec ts = { 0, 2000000 };
        nanosleep(&ts, 0);
        if (now_ms() > end + wait) break;
    }
#endif
    if (browser_host_measure && getenv("MEASURE_BUILT"))
        browser_host_measure("built");
#ifndef HOST_JS
    if (!getenv("ZSLIM_OFF"))           /* (zenith-web lets go of what a page without scripts no longer needs) */
        printf("slimmed %lu\n", zslim_page(browser_window_get_content(bw)));
    browser_window_reformat(bw, false, page_w + 200, 600);     /* (laid out again from the boxes after the slimming) */
#endif
    browser_window_reformat(bw, false, page_w, 600);
    int w, h;
    browser_window_get_extents(bw, true, &w, &h);
    printf("extent %d %d\n", w, h);
    if (getenv("KNOCKOUT")) plot.option_knockout = true;
    struct redraw_context ctx = { .interactive = true, .background_images = true, .plot = &plot };
    struct rect clip = { 0, 0, w, h };
    if (getenv("SCROLLBOX")) {          /* (D114) "ID DY": the box with that id scrolled down DY pixels */
        char idb[64];
        int dy = 0;
        if (sscanf(getenv("SCROLLBOX"), "%63s %d", idb, &dy) == 2) {
            quiet = true;               /* (the scroll bars are made by a first drawing) */
            browser_window_redraw(bw, 0, 0, &clip, &ctx);
            quiet = false;
            scroll_box(html_get_box_tree(browser_window_get_content(bw)), idb, dy);
        }
    }
    if (getenv("SCROLLY")) {            /* (D113) drawn scrolled down SCROLLY pixels, the view's top at 0 */
        extern int html_redraw_view_y;
        int sy = atoi(getenv("SCROLLY"));
        struct rect view = { 0, 0, page_w, 600 };
        html_redraw_view_y = 0;
        browser_window_redraw(bw, 0, -sy, &view, &ctx);
        html_redraw_view_y = INT_MIN;
    } else
        browser_window_redraw(bw, 0, 0, &clip, &ctx);
    printf("done\n");
    if (getenv("BOXES"))                /* (D94) every element with an id: its border box in CSS pixels */
        dump_boxes(html_get_box_tree(browser_window_get_content(bw)));
    if (getenv("WIDE"))
        dump_wide(html_get_box_tree(browser_window_get_content(bw)), atoi(getenv("WIDE")));
    fflush(stdout);
    if (browser_host_measure)
        browser_host_measure("drawn");
#ifdef HOST_JS
    if (getenv("JSMEM")) {              /* (D116) QuickJS's memory by kind after the load */
        void zjs_memdump(FILE *f);
        zjs_memdump(stdout);
    }
#endif
    if (getenv("MEMSITES")) {
        printf("live %lld KB\n", mc_live >> 10);
        browser_host_sites();
    }
#ifdef HOST_JS
    if (getenv("REDRAW")) {             /* (D107) the scheduler run REDRAW ms after the drawing, then drawn again
                                         * (running CSS animations: their state then) */
        for (long until = now_ms() + atol(getenv("REDRAW")); now_ms() < until; ) {
            sched_run();
            struct timespec ts = { 0, 2000000 };
            nanosleep(&ts, 0);
        }
        printf("redraw\n");
        browser_window_redraw(bw, 0, 0, &clip, &ctx);
        fflush(stdout);
    }
#endif
    if (getenv("CLICKXY") && getenv("TYPE")) {          /* a field clicked at X Y and TYPE typed into it */
        int x = atoi(getenv("CLICKXY")), y = atoi(strchr(getenv("CLICKXY"), ' ') + 1);
        browser_window_mouse_click(bw, BROWSER_MOUSE_PRESS_1, x, y);
        browser_window_mouse_click(bw, BROWSER_MOUSE_CLICK_1, x, y);
        for (const char *k = getenv("TYPE"); *k; k++) {
            printf("key %c %d\n", *k, browser_window_key_press(bw, (uint32_t)(unsigned char)*k));
            for (long until = now_ms() + 100; now_ms() < until; ) {
                sched_run();
                struct timespec ts = { 0, 2000000 };
                nanosleep(&ts, 0);
            }
        }
        browser_window_reformat(bw, false, page_w, 600);
        printf("typed\n");
        browser_window_redraw(bw, 0, 0, &clip, &ctx);
    }
#ifdef HOST_JS
    if ((find_text = getenv("CLICK")) != NULL) {        /* the text clicked, the timers run, drawn again */
        quiet = true;
        browser_window_redraw(bw, 0, 0, &clip, &ctx);
        quiet = false;
        printf("click %d %d\n", found_x, found_y);
        if (found_x >= 0) {
            zweb_acts++;
            browser_window_mouse_click(bw, BROWSER_MOUSE_PRESS_1, found_x, found_y);
            browser_window_mouse_click(bw, BROWSER_MOUSE_CLICK_1, found_x, found_y);
        }
        for (long until = now_ms() + 300 + wait; now_ms() < until || busy; ) {
            sched_run();
            struct timespec ts = { 0, 2000000 };
            nanosleep(&ts, 0);
            if (now_ms() > until + 10000) break;
        }
        browser_window_reformat(bw, false, page_w, 600);
        browser_window_get_extents(bw, true, &w, &h);
        struct rect c2 = { 0, 0, w, h };
        printf("redraw\n");
        browser_window_redraw(bw, 0, 0, &c2, &ctx);
    }
    if (getenv("STEPS")) {                              /* (section 17) a user's steps, then drawn again */
        char *all = strdup(getenv("STEPS")), *save = 0;
        for (char *st = strtok_r(all, "|", &save); st; st = strtok_r(0, "|", &save)) {
            long ms = 200;
            printf("step %s\n", st);
            if (!strncmp(st, "click ", 6) || !strncmp(st, "xy ", 3)) {
                int x = -1, y = 0;
                if (st[0] == 'x') {
                    x = atoi(st + 3);
                    y = atoi(strchr(st + 3, ' ') ? strchr(st + 3, ' ') + 1 : st + 3);
                } else {
                    browser_window_reformat(bw, false, page_w, 600);
                    browser_window_get_extents(bw, true, &w, &h);
                    struct rect c3 = { 0, 0, w, h };
                    find_text = st + 6; found_x = -1; quiet = true;
                    browser_window_redraw(bw, 0, 0, &c3, &ctx);
                    quiet = false; find_text = 0;
                    x = found_x; y = found_y;
                }
                printf("at %d %d\n", x, y);
                if (x >= 0) {
#ifdef HOST_JS
                    zweb_acts++;
#endif
                    browser_window_mouse_click(bw, BROWSER_MOUSE_PRESS_1, x, y);
                    browser_window_mouse_click(bw, BROWSER_MOUSE_CLICK_1, x, y);
                }
            } else if (!strncmp(st, "type ", 5)) {            /* (zweb.c sends keys to the page only with a caret) */
                for (const char *k = st + 5; *k; k++) {
                    if (!caret && !(browser_window_get_editor_flags(bw) & BW_EDITOR_CAN_PASTE)) {
                        printf("no caret\n");
                        break;
                    }
                    browser_window_key_press(bw, (uint32_t)(unsigned char)*k);
                    for (long until = now_ms() + 20; now_ms() < until; ) {
                        sched_run();
                        struct timespec ts = { 0, 2000000 };
                        nanosleep(&ts, 0);
                    }
                }
            } else if (!strcmp(st, "key ret")) {
                if (!caret && !(browser_window_get_editor_flags(bw) & BW_EDITOR_CAN_PASTE)) printf("no caret\n");
                else printf("key ret %d\n", browser_window_key_press(bw, NS_KEY_CR));
            } else if (!strncmp(st, "wait ", 5))
                ms = atol(st + 5);
#ifdef HOST_JS
            else if (!strncmp(st, "answer ", 7))      /* (D110) the bar's button N */
                host_answer(atoi(st + 7));
            else if (!strncmp(st, "go ", 3))            /* (an address typed; stop: the Stop button) */
                host_open_here(st + 3);
#endif
            else if (!strcmp(st, "stop"))
                browser_window_stop(bw);
            else if (!strcmp(st, "draw")) {             /* the page as it is now */
                browser_window_reformat(bw, false, page_w, 600);
                browser_window_get_extents(bw, true, &w, &h);
                struct rect c5 = { 0, 0, w, h };
                browser_window_redraw(bw, 0, 0, &c5, &ctx);
                ms = 0;
            }
            for (long until = now_ms() + ms; now_ms() < until || busy; ) {
                sched_run();
                struct timespec ts = { 0, 2000000 };
                nanosleep(&ts, 0);
                if (now_ms() > until + 10000) break;
            }
        }
        free(all);
        browser_window_reformat(bw, false, page_w, 600);
        browser_window_get_extents(bw, true, &w, &h);
        struct rect c4 = { 0, 0, w, h };
        printf("steps done\n");
        browser_window_redraw(bw, 0, 0, &c4, &ctx);
    }
    printf("jsevent %d\njsbytes %lu\njspeak %lu\n", zjs_event(), (unsigned long)zjs_bytes(), (unsigned long)zjs_peak());
#endif
    browser_window_destroy(bw);
    netsurf_exit();
    nsoption_finalise(nsoptions, nsoptions_default);
    (void)quitting;
    return 0;
}
