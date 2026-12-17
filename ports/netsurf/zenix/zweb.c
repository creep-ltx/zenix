/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web, the web browser (DESIGN D82, docs/d82-browser.md; docs/man/zenith-web.txt): NetSurf's engine with a
 * Zenith front end. Step 1: one window (back, forward, reload, stop, the address field, the page in a canvas with a
 * scroll bar, the status line), the scheduler NetSurf needs, its window and misc tables, and the program's loop:
 * poll on the display's port, the fetchers' descriptors and the scheduler's next time. Step 2 adds tabs, bookmarks,
 * history, downloads, the keyring, keys and menus: gw_create is where a tab's window is made (one G a tab), key_any
 * where the keys file's table goes, the toolbar's hbox where the menus' window gets its zt_menu.
 *   zenith-web [-v] [URL]
 * -v writes what happens on the error stream ("zenith-web: ..."): the window's places, every page's address, title
 * and end, a fetch that failed, the fonts loaded, the memory the program holds (tools/browser-test.sh reads these). */
#include <errno.h>
#include <poll.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>
#include <zenix.h>
#define ZENIX_LIBC 1                    /* (the system calls of user/usys.h over the C library's headers) */
#include "usys.h"
#ifndef POLLRDBAND
#define POLLRDBAND 0x0080
#endif
#include "zt.h"
#include "keys.h"
#ifndef ZK_UP                           /* the key codes keys_code gives (user/libz.h's ZK_*, one numbering) */
#define ZK_UP 300
#define ZK_DOWN 301
#define ZK_LEFT 302
#define ZK_RIGHT 303
#define ZK_SUP 304
#define ZK_SDOWN 305
#define ZK_CUP 320
#define ZK_CDOWN 321
#endif

#include "utils/errors.h"
#include "utils/nsoption.h"
#include "utils/nsurl.h"
#include "utils/messages.h"
#include "utils/filepath.h"
#include "utils/file.h"
#include "netsurf/netsurf.h"
#include "netsurf/misc.h"
#include "netsurf/window.h"
#include "netsurf/fetch.h"
#include "netsurf/browser_window.h"
#include "netsurf/plotters.h"
#include "netsurf/mouse.h"
#include "netsurf/content.h"
#include "netsurf/bitmap.h"
#include "content/fetch.h"
#include "content/hlcache.h"
#include "desktop/browser_history.h"
#include "zweb.h"

#define USAGE "usage: zenith-web [-v] [URL]\n"
#define RES "/usr/share/zenith-web/"    /* the resources: NetSurf's CSS, about: pages, the messages */
#define HOME "about:welcome"

int zweb_verbose;
static bool quitting;

void zweb_log(const char *fmt, ...)
{
    if (!zweb_verbose)
        return;
    char b[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    dprintf(2, "zenith-web: %s\n", b);
}

/* ---- the scheduler (NetSurf's misc.schedule): a list sorted by time ---- */
struct job {
    unsigned long at;                   /* ms */
    void (*cb)(void *);
    void *p;
    struct job *next;
};
static struct job *jobs;

static unsigned long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long)t.tv_sec * 1000UL + (unsigned long)(t.tv_nsec / 1000000);
}

static nserror schedule(int t, void (*cb)(void *), void *p)
{
    for (struct job **pp = &jobs; *pp; pp = &(*pp)->next)    /* one at a time for a callback and its argument */
        if ((*pp)->cb == cb && (*pp)->p == p) {
            struct job *j = *pp;
            *pp = j->next;
            free(j);
            break;
        }
    if (t < 0)
        return NSERROR_OK;
    struct job *j = malloc(sizeof *j), **pp;
    if (!j)
        return NSERROR_NOMEM;
    j->at = now_ms() + (unsigned long)t;
    j->cb = cb;
    j->p = p;
    for (pp = &jobs; *pp && (*pp)->at <= j->at; pp = &(*pp)->next)
        ;
    j->next = *pp;
    *pp = j;
    return NSERROR_OK;
}

/* the jobs due run -> ms until the next one, -1 none */
static int sched_run(void)
{
    for (int guard = 0; jobs && guard < 64; guard++) {
        unsigned long n = now_ms();
        if (jobs->at > n)
            return (int)(jobs->at - n);
        struct job *j = jobs;
        jobs = j->next;
        void (*cb)(void *) = j->cb;
        void *p = j->p;
        free(j);
        cb(p);
    }
    return jobs ? 0 : -1;
}

/* ---- the window ---- */
struct gui_window {
    struct browser_window *bw;
    int sx, sy;                         /* the page's scroll position */
    int ew, eh;                         /* its extent */
    int pw, ph;                         /* the page's part of the canvas, as NetSurf was last told */
    bool busy;
};
static struct gui_window G1, *G;        /* (step 1: one window; step 2's tabs make this a list) */
static struct zt_win *Z;
static struct zt_w *canvas, *field, *b_back, *b_fwd, *b_reload, *b_stop, *status;
static char urlbuf[1024], statusbuf[256], titlebuf[200];
static int sbw;                         /* the scroll bar's width */
static int sb_drag = -1;                /* the thumb being dragged: the pointer's offset in it */

static int page_w(void) { return canvas->w - sbw > 1 ? canvas->w - sbw : 1; }

bool zweb_busy(void) { return G && G->busy; }

void zweb_status(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(statusbuf, sizeof statusbuf, fmt, ap);
    va_end(ap);
    if (status)
        zt_settext(status, statusbuf);
}

static void sb_geom(int *ty, int *th)   /* the thumb's place and size in the canvas */
{
    int h = canvas->h, total = G && G->eh > h ? G->eh : h;
    *th = (int)((long)h * h / total);
    if (*th < zt_px(6)) *th = zt_px(6);
    if (*th > h) *th = h;
    int range = total - h;
    *ty = canvas->y + (range > 0 ? (int)((long)(h - *th) * (G ? G->sy : 0) / range) : 0);
}

static void sb_draw(int win)
{
    int x = canvas->x + page_w(), ty, th;
    zt_fill(win, x, canvas->y, sbw, canvas->h, zt_th.col[ZC_PANEL]);
    zt_part(win, ZP_TRACK, x, canvas->y, sbw, canvas->h);
    sb_geom(&ty, &th);
    zt_part(win, ZP_THUMB, x, ty, sbw, th);
}

static void paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    int win = w->win->id, x1 = x + ww, y1 = y + hh, px1 = w->x + page_w();
    if (x < px1) {
        int pr = x1 < px1 ? x1 : px1;
        if (G && G->bw && browser_window_has_content(G->bw)) {
            struct redraw_context ctx = { .interactive = true, .background_images = true, .plot = &zweb_plotters };
            struct rect clip = { x, y, pr, y1 };
            zplot_begin(win, x, y, pr - x, hh);
            zt_fill(win, x, y, pr - x, hh, 0xFFFFFF);         /* (a page draws its own background over it) */
            browser_window_redraw(G->bw, w->x - G->sx, w->y - G->sy, &clip, &ctx);
            zplot_end();
            dpy_clip(win, x, y, ww, hh);
        } else
            zt_fill(win, x, y, pr - x, hh, zt_th.col[ZC_FIELD]);
    }
    if (x1 > px1)
        sb_draw(win);
}

static void redraw_page(void)
{
    if (canvas)
        zt_draw(canvas);
}

static void scroll_to(int sx, int sy)
{
    if (!G) return;
    int maxy = G->eh - canvas->h, maxx = G->ew - page_w();
    if (sy > maxy) sy = maxy;
    if (sy < 0) sy = 0;
    if (sx > maxx) sx = maxx;
    if (sx < 0) sx = 0;
    if (sx == G->sx && sy == G->sy)
        return;
    G->sx = sx;
    G->sy = sy;
    redraw_page();
}

static void buttons(void)
{
    if (!G || !G->bw) return;
    zt_enable(b_back, browser_window_back_available(G->bw));
    zt_enable(b_fwd, browser_window_forward_available(G->bw));
    zt_enable(b_stop, G->busy);
}

/* a page's position from a window point */
static void page_pt(const struct dpyev *e, int *px, int *py)
{
    *px = e->x - canvas->x + G->sx;
    *py = e->y - canvas->y + G->sy;
}

static int canvas_input(struct zt_w *w, const struct dpyev *e)
{
    (void)w;
    if (!G || !G->bw)
        return 0;
    int px, py;
    page_pt(e, &px, &py);
    if (e->type == EV_BUTTON) {
        bool up = (e->code & 0x80) != 0;
        int b = e->code & 0x7F;
        if (e->x >= canvas->x + page_w() || sb_drag >= 0) {   /* the scroll bar */
            int ty, th;
            sb_geom(&ty, &th);
            if (up) sb_drag = -1;
            else if (e->y >= ty && e->y < ty + th) sb_drag = e->y - ty;
            else scroll_to(G->sx, G->sy + (e->y < ty ? -canvas->h : canvas->h) * 9 / 10);
            return 1;
        }
        if (b != 1 && b != 2)
            return 1;
        browser_mouse_state st = up ? (b == 1 ? BROWSER_MOUSE_CLICK_1 : BROWSER_MOUSE_CLICK_2)
                                    : (b == 1 ? BROWSER_MOUSE_PRESS_1 : BROWSER_MOUSE_PRESS_2);
        if (up)
            browser_window_mouse_click(G->bw, st, px, py);
        else
            browser_window_mouse_click(G->bw, st, px, py);
        return 1;
    }
    if (e->type == EV_MOTION) {
        if (sb_drag >= 0) {
            int ty, th, range = G->eh - canvas->h;
            sb_geom(&ty, &th);
            if (canvas->h > th && range > 0)
                scroll_to(G->sx, (int)((long)(e->y - sb_drag - canvas->y) * range / (canvas->h - th)));
            return 1;
        }
        browser_window_mouse_track(G->bw, BROWSER_MOUSE_HOVER, px, py);
        return 1;
    }
    if (e->type == EV_KEY)
        return 0;                       /* (keys: key_any) */
    return 0;
}

/* the pointer over the page with no button: NetSurf hears it (links in the status line) */
static int hook(struct dpyev *e)
{
    if (e->type == EV_MOTION && Z && e->win == Z->id && canvas && G && G->bw && sb_drag < 0 &&
        e->x >= canvas->x && e->x < canvas->x + page_w() && e->y >= canvas->y && e->y < canvas->y + canvas->h &&
        !(e->qual & (GQ_LBUTTON | GQ_RBUTTON))) {
        int px, py;
        page_pt(e, &px, &py);
        browser_window_mouse_track(G->bw, BROWSER_MOUSE_HOVER, px, py);
    }
    return 0;
}

static void on_back(struct zt_w *w);
static void on_fwd(struct zt_w *w);
static void on_reload(struct zt_w *w);
static void on_stop(struct zt_w *w);
static void key_any(struct zt_win *z, int k)
{
    (void)z;
    if (!G) return;
    int line = zt_px(10), pg = canvas->h * 9 / 10;
    switch (k) {
    case ZK_UP: scroll_to(G->sx, G->sy - line); break;
    case ZK_DOWN: scroll_to(G->sx, G->sy + line); break;
    case ZK_LEFT: scroll_to(G->sx - line, G->sy); break;
    case ZK_RIGHT: scroll_to(G->sx + line, G->sy); break;
    case ZK_SUP: scroll_to(G->sx, G->sy - pg); break;
    case ZK_SDOWN: case ' ': scroll_to(G->sx, G->sy + pg); break;
    case ZK_CUP: scroll_to(G->sx, 0); break;
    case ZK_CDOWN: scroll_to(G->sx, G->eh); break;
    case KM_MUP + 3: on_back(0); break;                     /* Alt-Left, Alt-Right: back, forward */
    case KM_MUP + 2: on_fwd(0); break;
    case 'r' & 0x1F: on_reload(0); break;                   /* Ctrl-R reloads, Esc stops */
    case 27: on_stop(0); break;
    case 'l' & 0x1F: {                                      /* Ctrl-L: the address field */
        struct zt_w *o = Z->focus;
        Z->focus = field;
        if (o) zt_draw(o);
        zt_draw(field);
        break;
    }
    case 'q' & 0x1F: quitting = true; break;                /* Ctrl-Q quits */
    }
}

static void go(const char *text)
{
    char b[sizeof urlbuf + 8];
    nsurl *u;
    if (!*text || !G || !G->bw)
        return;
    if (!strstr(text, "://") && strncmp(text, "about:", 6) && strncmp(text, "data:", 5))
        snprintf(b, sizeof b, text[0] == '/' ? "file://%s" : "http://%s", text);
    else
        snprintf(b, sizeof b, "%s", text);
    if (nsurl_create(b, &u) != NSERROR_OK) {
        zweb_status("Not an address: %s", text);
        return;
    }
    browser_window_navigate(G->bw, u, NULL, BW_NAVIGATE_HISTORY, NULL, NULL, NULL);
    nsurl_unref(u);
}
static void on_field(struct zt_w *w) { go(w->buf); }
static void on_back(struct zt_w *w) { (void)w; if (G && browser_window_back_available(G->bw)) browser_window_history_back(G->bw, false); }
static void on_fwd(struct zt_w *w) { (void)w; if (G && browser_window_forward_available(G->bw)) browser_window_history_forward(G->bw, false); }
static void on_reload(struct zt_w *w) { (void)w; if (G) browser_window_reload(G->bw, true); }
static void on_stop(struct zt_w *w) { (void)w; if (G) browser_window_stop(G->bw); }

static void on_close(struct zt_win *z) { (void)z; quitting = true; }

/* ---- NetSurf's window table ---- */
static struct gui_window *gw_create(struct browser_window *bw, struct gui_window *existing,
                                    gui_window_create_flags flags)
{
    (void)existing;
    (void)flags;
    if (G)                              /* (step 1: one window; a link's new window opens in it) */
        return 0;
    G = &G1;
    memset(G, 0, sizeof *G);
    G->bw = bw;
    return G;
}
static void gw_destroy(struct gui_window *g) { if (g == G) G = 0; }
static nserror gw_invalidate(struct gui_window *g, const struct rect *r)
{
    if (g != G || !canvas)
        return NSERROR_OK;
    if (!r) {
        redraw_page();
        return NSERROR_OK;
    }
    int x = r->x0 - G->sx + canvas->x, y = r->y0 - G->sy + canvas->y, w = r->x1 - r->x0, h = r->y1 - r->y0;
    if (x < canvas->x) { w -= canvas->x - x; x = canvas->x; }
    if (y < canvas->y) { h -= canvas->y - y; y = canvas->y; }
    if (x + w > canvas->x + page_w()) w = canvas->x + page_w() - x;
    if (y + h > canvas->y + canvas->h) h = canvas->y + canvas->h - y;
    if (w > 0 && h > 0)
        zt_draw_part(canvas, x, y, w, h);
    return NSERROR_OK;
}
static bool gw_get_scroll(struct gui_window *g, int *sx, int *sy) { *sx = g->sx; *sy = g->sy; return true; }
static nserror gw_set_scroll(struct gui_window *g, const struct rect *r)
{
    if (g == G) scroll_to(r->x0, r->y0);
    return NSERROR_OK;
}
static nserror gw_get_dimensions(struct gui_window *g, int *w, int *h)
{
    (void)g;
    *w = canvas ? page_w() : 640;
    *h = canvas ? canvas->h : 400;
    return NSERROR_OK;
}
static void extent(void)
{
    int w, h;
    if (G && browser_window_get_extents(G->bw, true, &w, &h) == NSERROR_OK) {
        G->ew = w;
        G->eh = h;
        if (canvas) zt_draw_part(canvas, canvas->x + page_w(), canvas->y, sbw, canvas->h);
    }
}
static nserror gw_event(struct gui_window *g, enum gui_window_event ev)
{
    if (g != G)
        return NSERROR_OK;
    switch (ev) {
    case GW_EVENT_UPDATE_EXTENT:
        extent();
        break;
    case GW_EVENT_NEW_CONTENT:
        G->sx = G->sy = 0;
        extent();
        redraw_page();
        break;
    case GW_EVENT_START_THROBBER:
        G->busy = true;
        buttons();
        break;
    case GW_EVENT_STOP_THROBBER: {
        G->busy = false;
        buttons();
        extent();
        u32 mi[4] = { 0, 0, 0, 0 };
        sys_meminfo(mi);
        zweb_log("done %s: %dx%d, pictures in the server %d KB, fast RAM free %u KB", urlbuf, G->ew, G->eh,
                 zplot_upload_bytes() / 1024, mi[1] / 1024);
        zweb_status("Done");
        break;
    }
    default:
        break;
    }
    return NSERROR_OK;
}
static void gw_set_title(struct gui_window *g, const char *t)
{
    if (g != G || !Z) return;
    snprintf(titlebuf, sizeof titlebuf, "%s", t && *t ? t : "Zenith Web");
    dpy_title(Z->id, titlebuf);
    zweb_log("title %s", titlebuf);
}
static nserror gw_set_url(struct gui_window *g, struct nsurl *u)
{
    if (g != G || !field) return NSERROR_OK;
    snprintf(urlbuf, sizeof urlbuf, "%s", nsurl_access(u));
    field->len = (unsigned short)strlen(urlbuf);
    field->cur = field->len;
    field->top = 0;
    zt_draw(field);
    zweb_log("url %s", urlbuf);
    buttons();
    return NSERROR_OK;
}
static void gw_set_status(struct gui_window *g, const char *t)
{
    if (g == G) zweb_status("%s", t ? t : "");
}
static void gw_set_pointer(struct gui_window *g, enum gui_pointer_shape s) { (void)g; (void)s; }

static struct gui_window_table window_table = {
    .create = gw_create, .destroy = gw_destroy, .invalidate = gw_invalidate, .get_scroll = gw_get_scroll,
    .set_scroll = gw_set_scroll, .get_dimensions = gw_get_dimensions, .event = gw_event,
    .set_title = gw_set_title, .set_url = gw_set_url, .set_status = gw_set_status, .set_pointer = gw_set_pointer,
};

/* ---- misc and fetch tables ---- */
static void misc_quit(void) { quitting = true; }
static struct gui_misc_table misc_table = { .schedule = schedule, .quit = misc_quit };

static const char *ft_filetype(const char *path)
{
    const char *e = strrchr(path, '.');
    static const char *const map[][2] = {
        { ".html", "text/html" }, { ".htm", "text/html" }, { ".css", "text/css" }, { ".png", "image/png" },
        { ".jpg", "image/jpeg" }, { ".jpeg", "image/jpeg" }, { ".gif", "image/gif" }, { ".bmp", "image/bmp" },
        { ".ico", "image/x-icon" }, { ".txt", "text/plain" }, { ".js", "application/javascript" },
        { ".svg", "image/svg+xml" },
    };
    if (e)
        for (size_t i = 0; i < sizeof map / sizeof map[0]; i++)
            if (!strcasecmp(e, map[i][0])) return map[i][1];
    return "text/plain";
}
static struct nsurl *ft_resource(const char *path)
{
    char b[256];
    nsurl *u = 0;
    snprintf(b, sizeof b, "file://" RES "%s", path);
    if (access(b + 7, R_OK) != 0)
        return 0;
    nsurl_create(b, &u);
    return u;
}
static struct gui_fetch_table fetch_table = { .filetype = ft_filetype, .get_resource_url = ft_resource };

/* NetSurf's options for Zenix (docs/d82-browser.md section 7) */
static nserror set_defaults(struct nsoption_s *defaults)
{
    (void)defaults;
    nsoption_set_int(memory_cache_size, 1024 * 1024);
    nsoption_set_int(max_fetchers, 4);
    nsoption_set_int(max_fetchers_per_host, 2);
    nsoption_set_int(max_cached_fetch_handles, 2);
    nsoption_set_int(font_size, 105);   /* 10.5 pt: 14 pixels, the theme's text (no new font for body text) */
    nsoption_set_int(font_min_size, 75);
    nsoption_set_bool(enable_javascript, false);
    nsoption_set_charp(homepage_url, strdup(HOME));
    return NSERROR_OK;
}

static void mem_report(const char *when)
{
    if (!zweb_verbose) return;
    int me = getpid();
    struct uproc p;
    for (u32 i = 0; i < 64; i++)
        if (sys_procinfo(i, &p) >= 0 && (int)p.pid == me) {
            u32 mi[4] = { 0, 0, 0, 0 };
            sys_meminfo(mi);
            zweb_log("memory %s: %u KB held, fast RAM free %u KB", when, p.mem / 1024, mi[1] / 1024);
            return;
        }
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        if (!strcmp(argv[i], "-v")) zweb_verbose = 1;
        else zusage(USAGE);
    }
    if (argc - i > 1)
        zusage(USAGE);
    const char *start = i < argc ? argv[i] : 0;

    if (zt_open("zenith-web") < 0) {
        dprintf(2, "zenith-web: %s\n", zwhy("no desktop"));
        return 1;
    }
    if (!zt_rgb) {
        dprintf(2, "zenith-web: the page needs Zenith's display server (a graphics card's deep screen)\n");
        zt_end();
        return 1;
    }
    mem_report("at start");
    struct netsurf_table t = {
        .misc = &misc_table, .window = &window_table, .fetch = &fetch_table, .bitmap = zweb_bitmap,
        .layout = zweb_layout,
    };
    if (netsurf_register(&t) != NSERROR_OK || nsoption_init(set_defaults, &nsoptions, &nsoptions_default) != NSERROR_OK) {
        dprintf(2, "zenith-web: NetSurf could not start\n");
        return 1;
    }
    messages_add_from_file(RES "Messages");
    bitmap_fmt_t fmt = { .layout = BITMAP_LAYOUT_A8R8G8B8, .pma = true };
    if (netsurf_init(NULL) != NSERROR_OK) {
        dprintf(2, "zenith-web: NetSurf could not start: %s\n", zwhy("no memory"));
        return 1;
    }
    bitmap_set_format(&fmt);
    zimage_register();

    /* the window: the toolbar, the page, the status line */
    sbw = zt_th.scrollbar > 0 ? zt_th.scrollbar : zt_px(4);
    struct zt_w *box = zt_vbox(), *bar = zt_add(box, zt_hbox());
    bar->flags |= ZWF_FILL;
    b_back = zt_add(bar, zt_button("Back", on_back));
    b_fwd = zt_add(bar, zt_button("Forward", on_fwd));
    b_reload = zt_add(bar, zt_button("Reload", on_reload));
    b_stop = zt_add(bar, zt_button("Stop", on_stop));
    field = zt_add(bar, zt_field(urlbuf, sizeof urlbuf, on_field));
    field->flags |= ZWF_GROW;
    canvas = zt_add(box, zt_canvas(zt_px(160), zt_px(100), paint, canvas_input));
    status = zt_add(box, zt_label(statusbuf));
    status->flags |= ZWF_DIM | ZWF_SMALL | ZWF_FILL;       /* (as wide as the window: a shorter text clears a longer one) */
    Z = zt_window("Zenith Web", box, 0, 0);
    if (!Z) {
        dprintf(2, "zenith-web: %s\n", zwhy("no window"));
        return 1;
    }
    Z->close = on_close;
    Z->key = key_any;
    zt_event_hook = hook;
    zt_step(0);
    zweb_log("window %dx%d: back %d %d, address %d %d %dx%d, page %d %d %dx%d", Z->w, Z->h, b_back->x + b_back->w / 2,
             b_back->y + b_back->h / 2, field->x, field->y, field->w, field->h, canvas->x, canvas->y, canvas->w,
             canvas->h);

    struct browser_window *bw;
    nsurl *u;
    if (nsurl_create(start ? start : HOME, &u) != NSERROR_OK && nsurl_create(HOME, &u) != NSERROR_OK)
        return 1;
    if (browser_window_create(BW_CREATE_HISTORY | BW_CREATE_FOREGROUND, u, NULL, NULL, &bw) != NSERROR_OK) {
        dprintf(2, "zenith-web: no browser window\n");
        return 1;
    }
    nsurl_unref(u);
    zt_enable(b_back, 0);
    zt_enable(b_fwd, 0);
    mem_report("with its window");

    while (!quitting) {
        int next = sched_run();
        fd_set r, w, e;
        int maxfd = -1;
        FD_ZERO(&r);
        FD_ZERO(&w);
        FD_ZERO(&e);
        fetch_fdset(&r, &w, &e, &maxfd);
        struct pollfd p[17];
        int k = 0;
        p[k++] = (struct pollfd){ dpy_port(), POLLPORT | POLLRDBAND, 0 };
        for (int fd = 0; fd <= maxfd && k < 17; fd++) {
            short ev = (short)((FD_ISSET(fd, &r) ? POLLIN : 0) | (FD_ISSET(fd, &w) ? POLLOUT : 0));
            if (ev) p[k++] = (struct pollfd){ fd, ev, 0 };
        }
        poll(p, (nfds_t)k, next < 0 || next > 1000 ? 1000 : next);
        if (zt_step(0) < 0)
            break;
        if (G && canvas && (G->pw != page_w() || G->ph != canvas->h)) {    /* the window's new size */
            G->pw = page_w();
            G->ph = canvas->h;
            browser_window_schedule_reformat(G->bw);
        }
    }
    mem_report("at the end");
    if (G && G->bw)
        browser_window_destroy(G->bw);
    netsurf_exit();
    zplot_free_fonts();
    zt_end();
    return 0;
}
