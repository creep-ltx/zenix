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
 * "redraw", follow), ESC (Esc is "pressed" once a script has run 1 s). Then also "log ..." (zjs.c's -v lines),
 * "jsevent N" (zjs_event's) and "jsbytes N". Section 17: the http: fetcher is linked into this build (plain HTTP to
 * the test's local server, tools/host/net/usys.h), and STEPS ("click TEXT|xy X Y|type TEXT|key ret|wait MS|draw", run in
 * order, each followed by the scheduler for 200 ms or MS and until the page is loaded) is what a user does after the
 * first drawing: "step ..." lines, then "steps done" and the page drawn again. */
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
#ifndef HOST_JS                         /* (zenith-web-js keeps the whole DOM: no slimming, DESIGN D85) */
#include "zslim.h"
#endif
#include "netsurf/mouse.h"
#include "netsurf/keypress.h"
#ifdef HOST_JS
#include <stdarg.h>
#include "zweb.h"
void zweb_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    printf("log ");
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
}
int zweb_js_running(unsigned ms) { (void)ms; return getenv("ESC") != NULL; }
bool zweb_busy(void) { return false; }  /* (fetch_http.c: the status line's words, not wanted here) */
void zweb_status(const char *fmt, ...) { (void)fmt; }
/* (section 18: zpopup.c's new tab and its bar, said as lines "open URL" and "bar TEXT") */
void zweb_open(const char *url, int tab) { printf("open %s %d\n", url, tab); }
void zweb_info(int kind, const char *const *buttons, int nbtn, void (*fn)(struct zt_w *), const char *fmt, ...)
{
    va_list ap;
    (void)kind; (void)buttons; (void)nbtn; (void)fn;
    va_start(ap, fmt);
    printf("bar ");
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
}
static nserror schedule(int t, void (*cb)(void *), void *p);
nserror zweb_schedule(int ms, void (*cb)(void *), void *p) { return schedule(ms, cb, p); }
unsigned zweb_free_kb(void) { return getenv("FREEKB") ? (unsigned)atoi(getenv("FREEKB")) : 1u << 20; }
#endif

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
    j->at = now_ms() + t; j->cb = cb; j->p = p;
    for (pp = &jobs; *pp && (*pp)->at <= j->at; pp = &(*pp)->next) ;
    j->next = *pp; *pp = j;
    return NSERROR_OK;
}
static void sched_run(void)
{
    while (jobs && jobs->at <= now_ms()) {
        struct job *j = jobs; jobs = j->next;
        void (*cb)(void *) = j->cb; void *p = j->p;
        free(j);
        cb(p);
    }
}
static struct gui_misc_table misc = { .schedule = schedule };

/* ---- the window ---- */
struct gui_window { int dummy; };
static struct gui_window gw1;
static struct gui_window *gw_create(struct browser_window *b, struct gui_window *e, gui_window_create_flags f)
{ (void)b; (void)e; (void)f; return &gw1; }
static void gw_destroy(struct gui_window *g) { (void)g; }
static nserror gw_invalidate(struct gui_window *g, const struct rect *r) { (void)g; (void)r; return NSERROR_OK; }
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

/* ---- the plotters: one line each ---- */
static nserror p_clip(const struct redraw_context *c, const struct rect *r)
{   /* "clip X0 Y0 X1 Y1" with CLIPS set (section 18: what a part's drawing is cut to) */
    (void)c;
    if (!quiet && getenv("CLIPS")) printf("clip %d %d %d %d\n", r->x0, r->y0, r->x1, r->y1);
    return NSERROR_OK;
}
static nserror p_arc(const struct redraw_context *c, const plot_style_t *s, int x, int y, int r, int a, int b)
{ if (quiet) return NSERROR_OK; (void)c; (void)s; printf("arc %d %d %d %d %d\n", x, y, r, a, b); return NSERROR_OK; }
static nserror p_disc(const struct redraw_context *c, const plot_style_t *s, int x, int y, int r)
{ if (quiet) return NSERROR_OK; (void)c; (void)s; printf("disc %d %d %d\n", x, y, r); return NSERROR_OK; }
static nserror p_line(const struct redraw_context *c, const plot_style_t *s, const struct rect *l)
{ if (quiet) return NSERROR_OK; (void)c; printf("line %d %d %d %d %06x\n", l->x0, l->y0, l->x1, l->y1, s->stroke_colour & 0xFFFFFF); return NSERROR_OK; }
static unsigned rgb(colour c) { return (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF); }
static nserror p_rect(const struct redraw_context *c, const plot_style_t *s, const struct rect *r)
{ if (quiet) return NSERROR_OK;
    (void)c;
    if (s->fill_type != PLOT_OP_TYPE_NONE)
        printf("rect %d %d %d %d %06x\n", r->x0, r->y0, r->x1, r->y1, rgb(s->fill_colour));
    return NSERROR_OK;
}
static nserror p_poly(const struct redraw_context *c, const plot_style_t *s, const int *p, unsigned n)
{ if (quiet) return NSERROR_OK; (void)c; (void)s; (void)p; printf("polygon %u\n", n); return NSERROR_OK; }
static nserror p_path(const struct redraw_context *c, const plot_style_t *s, const float *p, unsigned n, const float t[6])
{   /* "path N X Y STROKE": its number of floats, where its first point lands, the stroke colour (section 16) */
    if (quiet || n < 3) return NSERROR_OK;
    (void)c;
    printf("path %u %d %d %06x\n", n, (int)(t[0] * p[1] + t[2] * p[2] + t[4]), (int)(t[1] * p[1] + t[3] * p[2] + t[5]),
           s->stroke_colour == NS_TRANSPARENT ? 0x1000000u : rgb(s->stroke_colour));
    return NSERROR_OK;
}
static nserror p_bitmap(const struct redraw_context *c, struct bitmap *b, int x, int y, int w, int h, colour bg,
                        bitmap_flags_t f)
{ if (quiet) return NSERROR_OK;
    (void)c; (void)bg; (void)f;
    printf("bitmap %d %d %d %d %06x\n", x, y, w, h, b && b->px ? (unsigned)(b->px[0] << 16 | b->px[1] << 8 | b->px[2]) : 0);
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
    printf("text %d %d %d %d %06x '%.*s'\n", x, y, px_of(f), f->weight, rgb(f->foreground), (int)n, s);
    return NSERROR_OK;
}
static const struct plotter_table plot = {
    .clip = p_clip, .arc = p_arc, .disc = p_disc, .line = p_line, .rectangle = p_rect, .polygon = p_poly,
    .path = p_path, .bitmap = p_bitmap, .text = p_text, .option_knockout = false,
};

static nserror defaults(struct nsoption_s *d)
{
    (void)d;
    nsoption_set_int(font_size, 105);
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
#ifndef HOST_JS
    if (!getenv("ZSLIM_OFF") && !getenv("ZSLIM_NOHOOK"))
        zslim_install();
#endif
#ifdef HOST_JS
    if (getenv("ZJS_LIMIT")) zjs_limit = (unsigned)atoi(getenv("ZJS_LIMIT"));
    if (getenv("ZJS_CAP")) zjs_cap = (size_t)atol(getenv("ZJS_CAP")) << 10;
    /* (section 17: AddressSanitizer's frames are several times a 68k's; React's click handling passed 160 KB here) */
    zjs_stack = (size_t)(getenv("ZJS_STACK") ? atol(getenv("ZJS_STACK")) : 1024) << 10;
#endif
    struct netsurf_table t = { .misc = &misc, .window = &win, .fetch = &fetch, .bitmap = &bitmaps, .layout = &layout };
    if (netsurf_register(&t) != NSERROR_OK || nsoption_init(defaults, &nsoptions, &nsoptions_default) != NSERROR_OK ||
        netsurf_init(NULL) != NSERROR_OK) {
        printf("error init\n");
        return 1;
    }
    bitmap_fmt_t fmt = { .layout = BITMAP_LAYOUT_R8G8B8A8, .pma = false };
    bitmap_set_format(&fmt);
#ifdef HOST_JS
    zsvg_init();
#endif
    nsurl *u;
    if (nsurl_create(argv[2], &u) != NSERROR_OK ||
        browser_window_create(BW_CREATE_HISTORY, u, NULL, NULL, &bw) != NSERROR_OK) {
        printf("error url\n");
        return 1;
    }
    nsurl_unref(u);
    long end = now_ms() + 10000;
    while ((busy || !started) && now_ms() < end) {
        sched_run();
        struct timespec ts = { 0, 2000000 };
        nanosleep(&ts, 0);
    }
#ifdef HOST_JS
    long wait = getenv("WAIT") ? atol(getenv("WAIT")) : 0;
    for (long until = now_ms() + wait; now_ms() < until || busy; ) {
        sched_run();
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
    struct redraw_context ctx = { .interactive = true, .background_images = true, .plot = &plot };
    struct rect clip = { 0, 0, w, h };
    browser_window_redraw(bw, 0, 0, &clip, &ctx);
    printf("done\n");
    fflush(stdout);
    if (browser_host_measure)
        browser_host_measure("drawn");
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
    printf("jsevent %d\njsbytes %lu\n", zjs_event(), (unsigned long)zjs_bytes());
#endif
    browser_window_destroy(bw);
    netsurf_exit();
    nsoption_finalise(nsoptions, nsoptions_default);
    (void)quitting;
    return 0;
}
