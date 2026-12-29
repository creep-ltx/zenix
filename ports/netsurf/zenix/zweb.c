/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web, the web browser (DESIGN D82, docs/d82-browser.md; docs/man/zenith-web.txt): NetSurf's engine with a
 * Zenith front end. This file: the window (the toolbar, the tab bar, the bar for messages, the login bar of zauth.c,
 * the page in a canvas with a scroll bar, the status line), the tabs (each a gui_window with its own browser_window),
 * the keys file and the menus, the scheduler NetSurf needs, its window and misc tables, and the program's loop: poll
 * on the display's port, the fetchers' descriptors and the scheduler's next time; the low-memory work after each pass
 * (zmem.c). Bookmarks and history: zstore.c; downloads: zdl.c; logins: zauth.c.
 * JavaScript (D120, docs/d120-js-module.md) is a part of this program, loaded at the first page that may run scripts
 * (zjsmod.c): the setting "javascript" (~/.config/zenith-web/settings) for every site, -j/-J for this run.
 *   zenith-web [-v] [-K] [-H] [-j|-J] [-t N] [-at X Y] [URL...]
 * -v writes what happens on the error stream ("zenith-web: ..." / "zenith-web-js: ..."): the window's places, every
 * page's address, title and end, a fetch that failed, the fonts loaded, the memory the program holds, the scripts
 * stopped (tools/browser-test.sh reads these). -K prints the built-in keys. Several URLs open as tabs, -t N shows
 * the Nth; -at X Y the window's frame there (the hand-over keeps the window's place); -H: started by the other program
 * (the setting is not followed); -R: the first page is shown here although the settings would render it externally
 * (the viewer's "Show on this Amiga", D119). */
#include <errno.h>
#include <poll.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <time.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>
#include <zenix.h>
#define ZENIX_LIBC 1                    /* (the system calls of user/usys.h over the C library's headers) */
#include "usys.h"
#ifndef POLLRDBAND
#define POLLRDBAND 0x0080
#endif
#include "zt.h"
#ifndef ZK_UP                           /* the key codes keys_code gives (user/libz.h's ZK_*, one numbering) */
#define ZK_UP 300
#define ZK_DOWN 301
#define ZK_LEFT 302
#define ZK_RIGHT 303
#define ZK_SUP 304
#define ZK_SDOWN 305
#define ZK_SLEFT 306
#define ZK_SRIGHT 307
#define ZK_HELP 308
#define ZK_F1 310
#define ZK_CUP 320
#define ZK_CDOWN 321
#define ZK_CLEFT 322
#define ZK_CRIGHT 323
#endif
#include "keys.h"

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
#include "netsurf/keypress.h"
#include "netsurf/clipboard.h"
#include "netsurf/content.h"
#include <nsutils/time.h>
#include "css/utils.h"
#include "netsurf/bitmap.h"
#include "netsurf/url_db.h"
#include "content/fetch.h"
#include "content/hlcache.h"
#include "content/llcache.h"
#include "desktop/browser_history.h"
#include "html/private.h"
#include "desktop/browser_private.h"    /* (a tab's JavaScript heap: bw->jsheap, read only: zjsmod.c's record) */
#include "zweb.h"
#include "../../../display/lib/zpart.h"
#include "zpool.h"
#include "zslim.h"

#include "zjsmod.h"
#define PROG "zenith-web"
#define USAGE "usage: " PROG " [-v] [-K] [-H] [-R] [-j|-J] [-t N] [-at X Y] [URL...]\n"
#define REMOTE "/bin/zenith-web-remote"  /* (D119) external rendering's viewer, handed the pages (docs/d119-remote-render.md 3) */
#define RES "/usr/share/zenith-web/"    /* the resources: NetSurf's CSS, about: pages, the messages */
#define HOME "about:welcome"
#define TABMAX 16
#define LOWMEM (2048u << 10)            /* less free than this at the start: the warning (section 12) */

int zweb_verbose;
static bool quitting;
static unsigned held_kb(void);
static unsigned start_held;             /* held_kb() at the start: what the pages hold is held_kb() less this */

void zweb_log(const char *fmt, ...)
{
    if (!zweb_verbose)
        return;
    char b[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    dprintf(2, PROG ": %s\n", b);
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
nserror zweb_schedule(int ms, void (*cb)(void *), void *p) { return schedule(ms, cb, p); }

/* (D118, ZWEB_ANIMLOG) the time each kind of job took (by its callback), the four biggest said with prof_say */
static int prof_cb_on;
static struct { void (*cb)(void *); unsigned long long us; unsigned n; } prof_cbs[12];
static void prof_cb(void (*cb)(void *), unsigned long long us)
{
    for (int i = 0; i < 12; i++)
        if (prof_cbs[i].cb == cb || !prof_cbs[i].cb) {
            prof_cbs[i].cb = cb;
            prof_cbs[i].us += us;
            prof_cbs[i].n++;
            return;
        }
}

/* the jobs due run -> ms until the next one, -1 none */
static int sched_run(void)
{
    unsigned long t0 = now_ms();
    for (int guard = 0; jobs && guard < 64; guard++) {
        unsigned long n = now_ms();
        if (jobs->at > n)
            return (int)(jobs->at - n);
        if (guard && n - t0 >= 100)
            return 0;                   /* (D109) the window's events between jobs after 100 ms: on a 68020 one
                                         * animation frame of the cracktro takes 17 s, and 64 in a row kept Esc,
                                         * clicks and the close gadget waiting for 18 minutes */
        struct job *j = jobs;
        jobs = j->next;
        void (*cb)(void *) = j->cb;
        void *p = j->p;
        free(j);
        if (prof_cb_on) {
            unsigned long long c0 = zweb_clock_us();
            cb(p);
            prof_cb(cb, zweb_clock_us() - c0);
        } else
            cb(p);
    }
    return jobs ? 0 : -1;
}

/* ---- the window and its tabs ---- */
struct gui_window {
    struct browser_window *bw;
    int sx, sy;                         /* the page's scroll position */
    int ew, eh;                         /* its extent */
    int pw, ph;                         /* the page's part of the canvas, as NetSurf was last told */
    bool busy;
    bool stale;                         /* (D109) an error page is shown while another page loads: drawn blank, so that
                                         * an old site's error never stands under the new address */
    unsigned long t0;                   /* when the page began to load (ms; -v says how long it took) */
    int cx, cy, ch;                     /* NetSurf's caret in the page (ch 0: none) */
    char url[1024];
    char title[200];
    char title_url[1024];               /* the address the title came with (the history takes only a page's own) */
    char site[1024];                    /* the last address that was not one of NetSurf's own pages (about:query/...):
                                         * what Reload loads again when an error page is shown */
    char pending[1024];                 /* loaded once the page shown now (about:blank) is done: the low-memory
                                         * Reload, after the old page was let go */
};
static struct gui_window *T[TABMAX], *G;
static int nt, cur;
static struct zt_win *Z;
static struct zt_w *canvas, *field, *b_back, *b_fwd, *b_reload, *b_stop, *status, *bar, *tabbar;
static char urlbuf[1024], statusbuf[256];
static int sbw;                         /* the scroll bar's width */
static int sb_drag = -1;                /* the thumb being dragged: the pointer's offset in it */
static bool low_said;                   /* the bar says memory ran low (until another page is shown) */
static bool low_seen;                   /* memory ran out while the page shown now loaded */
int zweb_pictures_short;                /* (D87) pictures /lib/img could not decode for want of memory, this page */
static bool field_typed;                /* the address field was typed in (the completion looks) */
static const char *completion;          /* the visited page offered for the typed text (Tab takes it) */

static int page_w(void) { return canvas->w - sbw > 1 ? canvas->w - sbw : 1; }
static void mem_report(const char *when);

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

static void (*bar_fn)(struct zt_w *);
void zweb_info(int kind, const char *const *buttons, int nbtn, void (*fn)(struct zt_w *), const char *fmt, ...)
{
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    zweb_log("bar %s", b);
    bar_fn = fn;
    if (bar)
        zt_info(bar, kind, b, buttons, nbtn, fn);
}
/* the question fn answers goes, when it is the one shown */
void zweb_info_off(void (*fn)(struct zt_w *))
{
    if (bar && fn && bar_fn == fn)
        zt_info(bar, 0, 0, 0, 0, 0);
    if (bar_fn == fn)
        bar_fn = 0;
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

/* (D109) ZWEB_ANIMLOG=1: where an animated page's time goes, every 5 s: the scheduler's jobs (JavaScript's timers and
 * animation frames, NetSurf's fetch polls), the page's drawing (NetSurf's redraw and the plotters, pictures' upload
 * apart), the pictures' scaling and sending, the rest of the window's events, and the wait */
static int prof_on = -1;
static unsigned long long prof_paint, prof_sched, prof_events, prof_wait, prof_t0, prof_up0, prof_cv0;
static unsigned long long canvas_us(void)   /* (the JavaScript part's qjs_canvas.c, patch 0033: putImageData's time) */
{
    unsigned long long c, g;
    unsigned n;
    zjs_counters(&c, &g, &n);
    return c;
}
static unsigned prof_paints, prof_jobs;
static void prof_say(unsigned long long now)
{
    zweb_log("anim: %llu ms: the scheduler's jobs %llu ms in %u passes (putImageData %llu ms of it), drawing %llu ms in %u (pictures' upload %llu ms "
             "of it), other events %llu ms, waiting %llu ms", (now - prof_t0) / 1000, prof_sched / 1000, prof_jobs,
             (canvas_us() - prof_cv0) / 1000,
             prof_paint / 1000, prof_paints, (zplot_up_us - prof_up0) / 1000, prof_events / 1000, prof_wait / 1000);
    {
        unsigned long long zqjs_gc_us, cv;
        unsigned zqjs_gc_n;
        zjs_counters(&cv, &zqjs_gc_us, &zqjs_gc_n);
        static unsigned long long gc0;
        static unsigned gcn0;
        char b[200];
        int n = 0;
        for (int i = 0; i < 12 && prof_cbs[i].cb; i++) {
            if (n < (int)sizeof b - 40)
                n += snprintf(b + n, sizeof b - (size_t)n, " %p %llu ms/%u", (void *)prof_cbs[i].cb,
                              prof_cbs[i].us / 1000, prof_cbs[i].n);
            prof_cbs[i].us = 0;
            prof_cbs[i].n = 0;
        }
        zweb_log("anim: jobs by callback:%s; the cycle collector %u runs %llu ms", n ? b : " none",
                 zqjs_gc_n - gcn0, (zqjs_gc_us - gc0) / 1000);
        gc0 = zqjs_gc_us;
        gcn0 = zqjs_gc_n;
    }
    prof_paint = prof_sched = prof_events = prof_wait = 0;
    prof_paints = prof_jobs = 0;
    prof_t0 = now;
    prof_up0 = zplot_up_us;
    prof_cv0 = canvas_us();
}

extern int html_redraw_view_y;           /* (Zenix patch 0035, html/redraw.c: the view's top for position: sticky) */
static void paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    unsigned long long pt0 = prof_on > 0 ? zweb_clock_us() : 0;
    int win = w->win->id, x1 = x + ww, y1 = y + hh, px1 = w->x + page_w();
    if (x < px1) {
        int pr = x1 < px1 ? x1 : px1;
        if (G && G->stale) {
            zt_fill(win, x, y, pr - x, hh, 0xFFFFFF);         /* (D109: another site's error page, not drawn) */
        } else if (G && G->bw && browser_window_has_content(G->bw) && !zauth_active()) {
            struct redraw_context ctx = { .interactive = true, .background_images = true, .plot = &zweb_plotters };
            struct rect clip = { x, y, pr, y1 };
            zplot_begin(win, x, y, pr - x, hh);
            zt_fill(win, x, y, pr - x, hh, 0xFFFFFF);         /* (a page draws its own background over it) */
            html_redraw_view_y = w->y;      /* (D113: position: sticky keeps its place below the view's top) */
            browser_window_redraw(G->bw, w->x - G->sx, w->y - G->sy, &clip, &ctx);
            html_redraw_view_y = INT_MIN;
            if (G->ch) {                                        /* the caret in a text field of the page */
                int cx = w->x - G->sx + G->cx, cy = w->y - G->sy + G->cy;
                zplot_end();
                if (cx >= x && cx < pr && cy < y1 && cy + G->ch > y) {
                    int t = cy > y ? cy : y, b = cy + G->ch < y1 ? cy + G->ch : y1;
                    dpy_clip(win, x, y, pr - x, hh);
                    dpy_rfill(win, cx, t, 1, b - t, 0xFF000000u);
                }
            } else
                zplot_end();
            dpy_clip(win, x, y, ww, hh);
        } else {
            static bool said;
            if (zauth_active() && !said)
                zweb_log("page hidden behind the login bar");
            said = zauth_active();
            zt_fill(win, x, y, pr - x, hh, zt_th.col[ZC_FIELD]);
        }
    }
    if (x1 > px1)
        sb_draw(win);
    if (pt0) {
        prof_paint += zweb_clock_us() - pt0;
        prof_paints++;
    }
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

static char url_shown[sizeof urlbuf];   /* (D114) what show_url last put in the field */
static void show_url(void)
{
    snprintf(urlbuf, sizeof urlbuf, "%s", G ? G->url : "");
    memcpy(url_shown, urlbuf, sizeof url_shown);
    field->len = (unsigned short)strlen(urlbuf);
    field->cur = field->len;
    field->top = 0;
    zt_draw(field);
}

/* ---- the tab bar: one row, each tab as wide as its title (at most TABCAP, "..." when cut), a close mark at its
 * right; all of them narrowed evenly when they do not fit ---- */
#define ELLIPSIS "\xE2\x80\xA6"
static short tbx[TABMAX + 1];           /* the tabs' left edges (window coordinates), and the last one's right */

static const char *tab_text(int i)
{
    return T[i]->title[0] ? T[i]->title : T[i]->url[0] ? T[i]->url : "New tab";
}
static int tab_pad(void) { return zt_px(2); }
static int tab_close_w(void) { return zt_textw(ZF_SMALL, "\xC3\x97", 2) + 2 * tab_pad(); }

static void tab_places(void)
{
    int cap = zt_px(40), fixed = 2 * tab_pad() + tab_close_w() + 2, want[TABMAX], sum = 0;   /* (+2: the gap, a slack) */
    for (int i = 0; i < nt; i++) {
        int tw = zt_textw(ZF_SMALL, tab_text(i), (int)strlen(tab_text(i)));
        want[i] = (tw < cap ? tw : cap) + fixed;
        sum += want[i];
    }
    int room = tabbar->w, x = tabbar->x;
    for (int i = 0; i < nt; i++) {
        tbx[i] = (short)x;
        int w = sum > room ? (int)((long)want[i] * room / sum) : want[i];
        x += w > fixed ? w : fixed;
    }
    tbx[nt] = (short)x;
}

/* the longest start of s (UTF-8) that fits in w pixels, in bytes */
static int fit(int font, const char *s, int w)
{
    int n = (int)strlen(s);
    while (n > 0 && zt_textw(font, s, n) > w) {
        n--;
        while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80)
            n--;
    }
    return n;
}

static void tb_paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    (void)x; (void)y; (void)ww; (void)hh;
    int win = w->win->id, pad = tab_pad(), fh = zt_font[ZF_SMALL].height, cw = tab_close_w();
    int ty = w->y + (w->h - fh) / 2;
    tab_places();
    zt_fill(win, w->x, w->y, w->w, w->h, zt_th.col[ZC_PANEL]);
    zt_part(win, ZP_TABBAR, w->x, w->y, w->w, w->h);
    for (int i = 0; i < nt; i++) {
        int tx = tbx[i], tw = tbx[i + 1] - tbx[i] - 1, room = tw - 2 * pad - cw;
        unsigned fg = zt_th.col[i == cur ? ZC_TEXT : ZC_DIM];
        zt_part(win, i == cur ? ZP_TAB_A : ZP_TAB, tx, w->y, tw, w->h);
        const char *s = tab_text(i);
        int len = (int)strlen(s), n = fit(ZF_SMALL, s, room);
        if (n < len) {                  /* cut: "..." after what fits with it */
            n = fit(ZF_SMALL, s, room - zt_textw(ZF_SMALL, ELLIPSIS, 3));
            zt_text(win, ZF_SMALL, tx + pad, ty, fg, -1, s, n);
            zt_text(win, ZF_SMALL, tx + pad + zt_textw(ZF_SMALL, s, n), ty, fg, -1, ELLIPSIS, 3);
        } else
            zt_text(win, ZF_SMALL, tx + pad, ty, fg, -1, s, n);
        zt_text(win, ZF_SMALL, tx + tw - cw + pad, ty, zt_th.col[ZC_DIM], -1, "\xC3\x97", 2);
    }
}

static void tabs_changed(void)
{
    int hide = nt < 2;
    if (!!(tabbar->flags & ZWF_HIDE) != hide) {
        tabbar->flags = (unsigned char)(hide ? tabbar->flags | ZWF_HIDE : tabbar->flags & ~ZWF_HIDE);
        zt_relayout(Z);
        if (!hide)
            zweb_log("tab bar %dx%d, page %d %d %dx%d", tabbar->w, tabbar->h, canvas->x, canvas->y, canvas->w, canvas->h);
    } else if (!hide)
        zt_draw(tabbar);
}

static void tab_select(int i)
{
    if (i < 0 || i >= nt)
        return;
    cur = i;
    G = T[i];
    show_url();
    dpy_title(Z->id, G->title[0] ? G->title : "Zenith Web");
    buttons();
    tabs_changed();
    redraw_page();
    zweb_log("tab %d of %d: %s", cur + 1, nt, G->url);
}

static void open_url(const char *text, bool tab);

static void tab_close(int i)
{
    if (i < 0 || i >= nt)
        return;
    if (nt == 1) {
        quitting = true;
        return;
    }
    browser_window_destroy(T[i]->bw);   /* (gw_destroy takes it out of T) */
}

static int tb_input(struct zt_w *w, const struct dpyev *e)
{
    (void)w;
    if (e->type != EV_BUTTON || (e->code & 0x80))
        return e->type == EV_BUTTON;
    tab_places();
    int i = 0;
    while (i < nt && e->x >= tbx[i + 1])
        i++;
    if (i >= nt)
        return 1;
    if ((e->code & 0x7F) == 3 || e->x >= tbx[i + 1] - 1 - tab_close_w())    /* the middle button or the mark */
        tab_close(i);
    else
        tab_select(i);
    return 1;
}

/* ---- the pointer and the page ---- */
static void page_pt(const struct dpyev *e, int *px, int *py)
{
    *px = e->x - canvas->x + G->sx;
    *py = e->y - canvas->y + G->sy;
}

static browser_mouse_state mods(unsigned q)
{
    return (q & (GQ_LSHIFT | GQ_RSHIFT) ? BROWSER_MOUSE_MOD_1 : 0) | (q & GQ_CTRL ? BROWSER_MOUSE_MOD_2 : 0) |
           (q & (GQ_LALT | GQ_RALT) ? BROWSER_MOUSE_MOD_3 : 0);
}

static int drag_st, drag_x, drag_y;     /* the left button on the page: 1 held, 2 dragging; where it went down */
static int canvas_input(struct zt_w *w, const struct dpyev *e)
{
    (void)w;
    if (!G || !G->bw)
        return 0;
    int px, py;
    if (keys_wheel(e)) { scroll_to(G->sx, G->sy + keys_wheel(e) * zt_px(5)); return 1; }      /* (D135) */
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
        if (b != 1 && b != 3)           /* (the right button is the menus') */
            return 1;
        /* (audit 2026-12-24, desktop-08) the left button held and moved is a drag, as NetSurf's other front ends tell
         * it: the page's text is chosen (and copied with the keys file's "copy"). Without it nothing could be chosen. */
        if (b == 1 && !up) { drag_st = 1; drag_x = px; drag_y = py; }
        if (b == 1 && up && drag_st == 2) {
            drag_st = 0;
            browser_window_mouse_track(G->bw, mods(e->qual), px, py);   /* (no button: the drag ends there) */
            return 1;
        }
        if (b == 1 && up) drag_st = 0;
        browser_mouse_state st = up ? (b == 1 ? BROWSER_MOUSE_CLICK_1 : BROWSER_MOUSE_CLICK_2)
                                    : (b == 1 ? BROWSER_MOUSE_PRESS_1 : BROWSER_MOUSE_PRESS_2);
        browser_window_mouse_click(G->bw, st | mods(e->qual), px, py);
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
        if (drag_st == 1 && (px - drag_x > 4 || drag_x - px > 4 || py - drag_y > 4 || drag_y - py > 4)) {
            drag_st = 2;
            browser_window_mouse_click(G->bw, BROWSER_MOUSE_DRAG_1 | mods(e->qual), drag_x, drag_y);
        }
        browser_window_mouse_track(G->bw, (drag_st == 2 ? BROWSER_MOUSE_HOLDING_1 | BROWSER_MOUSE_DRAG_ON : BROWSER_MOUSE_HOVER) |
                                   mods(e->qual), px, py);
        return 1;
    }
    return 0;
}

/* ---- keys and menus ---- */
#include "zwebkeys.h"                   /* (D120: the actions and the built-in keys, zenith-web-options reads them too) */
static struct kbind binds[64];
static struct keyset K = { actname, A_N, binds, 0, 64, "" };

static void focus(struct zt_w *w)
{
    struct zt_w *o = Z->focus;
    if (o == w)
        return;
    Z->focus = w;
    if (o) zt_draw(o);
    if (w) zt_draw(w);
}

static void on_back(struct zt_w *w) { (void)w; if (G && browser_window_back_available(G->bw)) browser_window_history_back(G->bw, false); }
static void on_fwd(struct zt_w *w) { (void)w; if (G && browser_window_forward_available(G->bw)) browser_window_history_forward(G->bw, false); }
/* a page of G's own address, not into the history (Reload of an error page, the low-memory Reload) */
static void load_again(const char *url)
{
    nsurl *u;
    if (nsurl_create(url, &u) != NSERROR_OK) return;
    browser_window_navigate(G->bw, u, NULL, BW_NAVIGATE_NONE, NULL, NULL, NULL);
    nsurl_unref(u);
}
static void on_low_reload(struct zt_w *w);
/* Reload; on NetSurf's error page (about:query/fetcherror, which has no address of its own to fetch again: reloaded,
 * it came up empty) the page that failed. (DESIGN D87) When less memory is free than the pages hold, the page is let
 * go first, as the low-memory bar's Reload does: NetSurf keeps it until the new one is ready, so it would need the
 * page twice (aminet.net's front page on an 8 MB machine) */
static void on_reload(struct zt_w *w)
{
    if (!G) return;
    unsigned h = held_kb();
    if (G->site[0] && strncmp(G->url, "about:", 6) && h > start_held && zweb_free_kb() < h - start_held) {
        if (zweb_verbose)
            zweb_log("reload: the page let go first (%u KB free, the pages hold %u KB)", zweb_free_kb(), h - start_held);
        on_low_reload(w);
        return;
    }
    if (!strncmp(G->url, "about:query/", 12) && G->site[0])
        load_again(G->site);
    else
        browser_window_reload(G->bw, true);
}
/* the low-memory bar's Reload: the page shown is let go first (about:blank; NetSurf keeps the old page until the new
 * one is ready, so a reload needed twice the page's memory and failed where the first load had fitted), the caches
 * emptied, then the page loaded again (gw_event, when about:blank is done) */
static void on_low_reload(struct zt_w *w)
{
    (void)w;
    if (!G || !G->site[0]) { on_reload(w); return; }
    snprintf(G->pending, sizeof G->pending, "%s", G->site);
    load_again("about:blank");
}
static void on_stop(struct zt_w *w)
{
    (void)w;
    if (!G) return;
    browser_window_stop(G->bw);
    zjs_stop(G->bw->jsheap);            /* (Stop stops the page's scripts too: its timers, its handlers) */
}

/* ---- the settings (D110: ~/.config/zenith-web/settings, both programs' and zenith-web-options'; zset.c, every
 * setting's range there; docs/man/zenith-web.txt) ---- */
struct zset zweb_set;
/* (D109) script-memory auto (0): a quarter of the fast RAM free at the start, at least 8 MB and at most 32 MB (a 4 MB
 * machine keeps 8 MB, which its memory ends before; the PiStorm's 2 GB give 32 MB: prisjakt.nu's scripts needed
 * more than 8 MB) */
#define JSCAP_MIN 8192u
#define JSCAP_MAX 32768u
static unsigned jscap_kb(void)
{
    if (zweb_set.script_memory) return (unsigned)zweb_set.script_memory;
    u32 mi[4] = { 0, 0, 0, 0 };
    sys_meminfo(mi);
    unsigned q = mi[1] / 4096u;
    return q < JSCAP_MIN ? JSCAP_MIN : q > JSCAP_MAX ? JSCAP_MAX : q;
}
/* (audit desktop2-05) the setting page-max; auto by what was free at the start, so that a page is not refused for the
 * others that are open */
#define PAGEMAX_MIN 2048u
#define PAGEMAX_MAX 32768u
static void page_max_set(void)
{
    static unsigned at_start;
    unsigned kb = (unsigned)zweb_set.page_max;
    if (!at_start) {
        u32 mi[4] = { 0, 0, 0, 0 };
        sys_meminfo(mi);
        at_start = mi[1] / 4096u;
        at_start = at_start < PAGEMAX_MIN ? PAGEMAX_MIN : at_start > PAGEMAX_MAX ? PAGEMAX_MAX : at_start;
    }
    fetch_size_max = (size_t)(kb ? kb : at_start) << 10;
}
static unsigned long settings_mtime;    /* the file's time when it was read (looked at when the window is chosen) */

static unsigned long settings_stamp(void)
{
    char path[300];
    struct stat st;
    return zset_path("settings", path, sizeof path, 0) == 0 && stat(path, &st) == 0 ? (unsigned long)st.st_mtime : 0;
}
static void settings_read(void)
{
    int bad = 0, r = zset_read(&zweb_set, &bad);
    settings_mtime = settings_stamp();
    if (r < 0)
        zweb_log("settings: %s (the defaults)", strerror(-r));
    if (bad)
        zweb_log("settings: %d lines refused (their defaults kept)", bad);
}

static void settings_changed(void);
static void settings_save(void)         /* (the JavaScript tick: only its own line is written) */
{
    int r = zset_set("javascript", zweb_set.javascript ? "yes" : "no");
    if (r < 0) {
        zweb_info(ZTI_ERROR, 0, 0, 0, "The settings could not be saved: %s", strerror(-r));
        return;
    }
    settings_mtime = settings_stamp();
    zweb_log("settings: javascript %s", zweb_set.javascript ? "yes" : "no");
}

/* the hand-over to another program: asked here, done by main after the loop (the cookies saved, the windows and
 * NetSurf gone, so the two never hold their memory at once). (D120) JavaScript no longer hands over: it is this
 * program's part (zjsmod.c); the machinery stays for external rendering's viewer (D119). */
#define OTHER "/bin/zenith-web"
static int handover;                    /* 1 the tab shown, 2 every tab; 3 every tab to external rendering's viewer (D119) */
static char native_host[100];           /* (D119, -R) the site the user chose to see here: not handed over again */

/* (D119) the page's site is rendered externally (the settings and the site list): every tab goes to the viewer */
static bool remote_wanted(const char *url)
{
    char h[100];
    if (zweb_set.render == ZR_NATIVE || !url || (strncmp(url, "http://", 7) && strncmp(url, "https://", 8)))
        return false;
    if (zset_host(url, h, sizeof h) && native_host[0] && !strcmp(h, native_host))
        return false;
    return (zweb_set.render == ZR_EVERY || zset_site_listed(url)) && access(REMOTE, X_OK) == 0;
}

static void menus(void);
/* (D120) the page shown in g was made to run scripts (zjsmod.c's rule said yes when it was made) */
static bool page_scripts(struct gui_window *g)
{
    struct hlcache_handle *h = g && g->bw ? browser_window_get_content(g->bw) : 0;
    if (!h || content_get_type(h) != CONTENT_HTML)
        return false;
    html_content *c = (html_content *)hlcache_handle_get_content(h);
    return c && c->enable_scripting;
}
/* (D120) scripts on or off: the page shown is loaded again, its new content asks zjsmod.c's rule */
static void js_reload_shown(void)
{
    if (G && G->url[0]) on_reload(0);
}
static bool js_bar;                     /* the bar says something about this page's scripts */
/* F6 (javascript_reload): scripts for the site shown the other way round, kept in script-sites (the site's own line
 * written, or taken away when the setting and the names above it already give that), and the page again */
static void js_site_toggle(void)
{
    char h[100];
    if (!G) return;
    if (!zset_host(G->url, h, sizeof h)) {      /* (a file, the welcome page: no site to keep a line for) */
        zweb_info(ZTI_INFO, 0, 0, 0, "This page has no site: scripts are switched for a site");
        js_bar = true;                  /* (gone with the page) */
        return;
    }
    bool on = !zjs_wanted(G->url);
    if (on && !zjs_available()) {
        zweb_info(ZTI_WARN, 0, 0, 0, "JavaScript needs the package zenith-web-js (zpkg install zenith-web-js)");
        return;
    }
    zjs_force = 0;                      /* (-j/-J gave way: the user chose for this site) */
    int r = zset_script_site_set(G->url, -1);
    if (r >= 0 && zjs_wanted(G->url) != on)
        r = zset_script_site_set(G->url, on);
    if (r < 0) {
        zweb_info(ZTI_ERROR, 0, 0, 0, "The site list could not be saved: %s", strerror(-r));
        return;
    }
    zweb_log("js: scripts %s for this site", on ? "on" : "off");
    menus();
    js_reload_shown();
}

static void js_set(int on)              /* Shift+F6 (javascript): the setting, and the page shown again */
{
    zweb_set.javascript = on;
    zjs_force = 0;
    settings_save();
    menus();
    js_reload_shown();
}

/* (D110) the setting changed in zenith-web-options: the page shown follows when the user says so (never a reload
 * under the user's typing) */
static void js_switch_answer(struct zt_w *w)
{
    if (w->value == 0)
        js_reload_shown();
}
static void js_switch_ask(void)
{
    static const char *const b[] = { "Reload", "Later" };
    menus();
    if (G && zjs_wanted(G->url) != page_scripts(G))
        zweb_info(ZTI_INFO, b, 2, js_switch_answer, "JavaScript is %s from the next page. Reload this one?",
                  zweb_set.javascript ? "on" : "off");
}

/* asked by zjs.c while a script runs, after its first 2 s (QuickJS's interrupt: every 10,000 bytecodes): the
 * status line says so and the keys are read; Esc -> 1 (stop it). Other events are dropped (the window is drawn again
 * after the script: zt_redraw_all) */
static bool js_dropped;
int zweb_js_running(unsigned ms)
{
    static unsigned long said;
    unsigned long n = now_ms();
    if (n - said > 900 || !said) {
        said = n;
        char b[80];
        snprintf(b, sizeof b, "A script has run for %u s: Esc stops it", ms / 1000);
        zweb_log("js: %s", b);
        if (status) {
            zt_settext(status, b);
            zt_draw(status);
        }
        dpy_flush();
    }
    /* the display's events, read without waiting: Esc in the window stops the script, and so does the close gadget
     * (the program then ends, as after its close); the rest are dropped (the kit has no way to put one back) */
    struct dpyev e;
    int aside = 0;
    while (dpy_next(&e, 0) > 0) {
        if (Z && e.win == Z->id && e.type == EV_KEY && !(e.code & 0x80) && keys_code(&e) == 27)
            return 1;
        if (Z && e.win == Z->id && e.type == EV_CLOSE) {
            zweb_log("js: the window closed while a script ran: the script stopped");
            quitting = true;
            return 1;
        }
        js_dropped = true;
        aside++;
    }
    if (aside)
        zweb_log("js: a script has run %u ms: %d events set aside", ms, aside);
    return 0;
}

static void js_again(struct zt_w *w)
{
    zt_info(bar, 0, 0, 0, 0, 0);
    if (w->value == 0) on_reload(0);
    else if (G && zjs_wanted(G->url)) js_site_toggle();
}

/* after each pass: a script stopped, or a heap reached its cap (zjs.c); a title a script set. (NetSurf 3.11 keeps a
 * new <title> in the content but tells the window only when the page is laid out again: a script that changes the
 * title and nothing that is drawn, as a form's check, left the old title up, 2026-12-17) */
static void gw_set_title(struct gui_window *g, const char *t);
static void js_events(void)
{
    for (int j = 0; j < nt; j++) {
        struct gui_window *g = T[j];
        const char *t = g->bw && !g->busy ? browser_window_get_title(g->bw) : 0;
        if (t && strncmp(t, g->title, sizeof g->title - 1) && !strcmp(g->url, g->title_url))
            gw_set_title(g, t);
    }
    if (js_dropped) {
        js_dropped = false;
        zweb_status("%s", "");
        zt_redraw_all();
    }
    int e = zjs_event();
    static const char *const b[] = { "Run them again", "Reload without JavaScript" };
    if (e == ZJS_TIME)
        zweb_info(ZTI_WARN, b, 2, js_again, "A script ran over %u s: scripts stopped", (unsigned)zweb_set.script_time);
    else if (e == ZJS_USER)
        zweb_info(ZTI_INFO, b, 2, js_again, "This page's scripts were stopped");   /* (short: two buttons beside) */
    else if (e == ZJS_FULL)
        zweb_info(ZTI_WARN, b + 1, 1, js_again, "This page needs more memory than JavaScript may hold (%u KB)",
                  (unsigned)(zjs_cap >> 10));
    else if (e == ZJS_MEMORY)
        zweb_info(ZTI_WARN, b + 1, 1, js_again, "Too little memory for this page's scripts (%u of %u KB free)",
                  zweb_free_kb(), zjs_start_kb);
    if (e == ZJS_TIME || e == ZJS_USER)
        zweb_status("%s", "Scripts stopped");
    if (e)
        js_bar = true;
}


/* ---- (D110) the options window: zenith-web-options, started with a pipe on its output; its lines read in the loop:
 * "settings" (the file changed), "clear history", "clear cookies", "clear cache", "logins" ---- */
#define OPTIONS "/bin/zenith-web-options"
static int opt_fd = -1, opt_pid = -1;
static char opt_line[64];
static int opt_len;
static void options_open(const char *tab)
{
    if (opt_fd >= 0) {
        zweb_info(ZTI_INFO, 0, 0, 0, "The options window is open already");
        return;
    }
    int fd[2];
    if (sys_pipe2(fd, O_NONBLOCK) < 0) {
        zweb_info(ZTI_ERROR, 0, 0, 0, "The options window could not start: %s", zwhy("no memory"));
        return;
    }
    char *av[10];
    int k = 0;
    av[k++] = (char *)OPTIONS;
    av[k++] = (char *)"-p";
    if (zweb_verbose) av[k++] = (char *)"-v";
    if (G && G->url[0]) { av[k++] = (char *)"-u"; av[k++] = G->url; }
    if (tab) { av[k++] = (char *)"-t"; av[k++] = (char *)tab; }
    av[k] = 0;
    int io[3] = { -1, fd[1], 2 };
    opt_pid = sys_spawn(OPTIONS, av, io);
    close(fd[1]);
    if (opt_pid < 0) {
        close(fd[0]);
        zweb_info(ZTI_ERROR, 0, 0, 0, "The options window could not start: %s", strerror(-opt_pid));
        return;
    }
    opt_fd = fd[0];
    opt_len = 0;
    zweb_log("options: started");
}
static void options_line(const char *l)
{
    zweb_log("options: %s", l);
    if (!strcmp(l, "settings"))
        settings_changed();
    else if (!strcmp(l, "clear history"))
        zstore_clear_history();
    else if (!strcmp(l, "clear cookies"))
        zstore_clear_cookies();
    else if (!strcmp(l, "clear cache")) {
        llcache_clean(true);            /* (the pages not shown; the shown ones keep theirs until they go) */
        zweb_log("cache cleared");
    }
}
static void options_read(void)
{
    if (opt_fd < 0)
        return;
    char b[128];
    int n;
    while ((n = (int)read(opt_fd, b, sizeof b)) > 0)
        for (int i = 0; i < n; i++) {
            if (b[i] == '\n') {
                opt_line[opt_len] = 0;
                options_line(opt_line);
                opt_len = 0;
            } else if (opt_len < (int)sizeof opt_line - 1)
                opt_line[opt_len++] = b[i];
        }
    if (n == 0 || (n < 0 && errno != EAGAIN)) {     /* the window closed */
        close(opt_fd);
        opt_fd = -1;
        if (opt_pid > 0) waitpid(opt_pid, 0, WNOHANG);
        opt_pid = -1;
        zweb_log("options: closed");
    }
}

/* (D119) Page > Render externally: the tabs handed to the viewer now; Page > Always render this site externally: the
 * site added to (and the tabs handed over) or taken off the list */
static void remote_switch(void)
{
    if (access(REMOTE, X_OK) != 0) {
        zweb_info(ZTI_WARN, 0, 0, 0, "External rendering needs the program %s (the package zenith-web)", REMOTE);
        return;
    }
    if (zdl_running()) {
        zweb_info(ZTI_WARN, 0, 0, 0, "A download is running: switch when it is done (or stop it)");
        return;
    }
    handover = 3;
    quitting = true;
}
static void remote_site(void)
{
    char h[100];
    if (!G || !zset_host(G->url, h, sizeof h)) return;
    int on = !zset_site_listed(G->url), r = zset_site_set(G->url, on);
    native_host[0] = 0;
    if (r < 0) {
        zweb_info(ZTI_ERROR, 0, 0, 0, "The site list could not be saved: %s", strerror(-r));
        return;
    }
    if (on && zweb_set.render == ZR_NATIVE && zset_set("render", "sites") == 0) {
        zweb_set.render = ZR_SITES;
        settings_mtime = settings_stamp();
    }
    menus();
    if (on) remote_switch();
}

static void act(int a, const char *arg)
{
    int line = zt_px(10), pg = canvas->h * 9 / 10;
    switch (a) {
    case A_BACK: on_back(0); break;
    case A_FWD: on_fwd(0); break;
    case A_RELOAD: on_reload(0); break;
    case A_STOP: on_stop(0); zt_info(bar, 0, 0, 0, 0, 0); break;
    case A_HOME: open_url(nsoption_charp(homepage_url) ? nsoption_charp(homepage_url) : HOME, false); break;
    case A_ADDRESS:                     /* (as Firefox's Ctrl-L: the address chosen whole, typing replaces it) */
        focus(field);
        field->xflags |= ZWX_ALL;
        field->cur = field->len;
        zt_draw(field);
        break;
    case A_NEWTAB: open_url(nsoption_charp(homepage_url) ? nsoption_charp(homepage_url) : HOME, true); focus(field); break;
    case A_CLOSETAB: tab_close(cur); break;
    case A_NEXTTAB: tab_select((cur + 1) % nt); break;
    case A_PREVTAB: tab_select((cur + nt - 1) % nt); break;
    case A_TAB: if (arg && atoi(arg) >= 1) tab_select(atoi(arg) - 1); break;
    case A_BMADD:
        if (G && G->url[0]) {
            int r = zstore_bookmark_add(G->url, G->title);
            if (r < 0) zweb_info(ZTI_ERROR, 0, 0, 0, "The bookmark could not be saved: %s", strerror(-r));
            else zweb_info(ZTI_OK, 0, 0, 0, r ? "Bookmarked: %s" : "Already bookmarked: %s", G->title[0] ? G->title : G->url);
            if (bar) zt_info_timeout(bar, 400);
        }
        break;
    case A_BOOKMARKS: zstore_list(0); break;
    case A_HISTORY: zstore_list(1); break;
    case A_DOWNLOADS: zdl_show_folder(); break;
    case A_UP: scroll_to(G->sx, G->sy - line); break;
    case A_DOWN: scroll_to(G->sx, G->sy + line); break;
    case A_LEFT: scroll_to(G->sx - line, G->sy); break;
    case A_RIGHT: scroll_to(G->sx + line, G->sy); break;
    case A_PGUP: scroll_to(G->sx, G->sy - pg); break;
    case A_PGDN: scroll_to(G->sx, G->sy + pg); break;
    case A_TOP: scroll_to(G->sx, 0); break;
    case A_END: scroll_to(G->sx, G->eh); break;
    case A_HELP:
        zweb_info(ZTI_INFO, 0, 0, 0, "Ctrl+L address, Ctrl+T new tab, Ctrl+W close, Ctrl+Tab next, Ctrl+D bookmark, "
                  "Ctrl+B bookmarks, Ctrl+H history, Alt+Left back, F6 JavaScript, Ctrl+O options, Ctrl+Q quit "
                  "(keys: ~/.config/zenith-web/keys)");
        break;
    case A_QUIT: quitting = true; break;
    case A_JSRELOAD: js_site_toggle(); break;
    case A_JSSET: js_set(!zweb_set.javascript); break;
    case A_OPTIONS: options_open(0); break;
    case A_RSWITCH: remote_switch(); break;
    case A_RSITE: remote_site(); break;
    case A_JSSTOP:
        if (G && page_scripts(G)) {
            zjs_stop(G->bw->jsheap);
            zweb_status("%s", "Scripts stopped");
        } else
            zweb_info(ZTI_INFO, 0, 0, 0, "No scripts run on this page: JavaScript is off for it");
        break;
    }
}

static void menu(struct zt_win *z, int m, int item)
{
    (void)z;
    static const unsigned char map[4][10] = {
        { A_NEWTAB, A_CLOSETAB, A_ADDRESS, A_RELOAD, A_STOP, A_RSWITCH, A_RSITE, A_DOWNLOADS, A_OPTIONS, A_QUIT },
        { A_BACK, A_FWD, A_HOME, A_HISTORY },
        { A_BMADD, A_BOOKMARKS },
        { A_JSSTOP, A_JSRELOAD, A_JSSET },
    };
    if (m >= 0 && m < 4 && item >= 0 && item < 10 && map[m][item])
        act(map[m][item], 0);
}

/* the panel's menus; the last one's check marks: scripts for the page shown (F6), the setting (Shift+F6) (\x02 off,
 * \x03 on: the display server's marks) */
static void menus(void)
{
    char b[400];
    if (!Z) return;
    snprintf(b, sizeof b, "Page\tNew tab\tClose tab\tAddress\tReload\tStop\tRender externally\t%cAlways render this site externally\t"
                          "Downloads\tOptions...\tQuit\n"
                          "Go\tBack\tForward\tHome\tHistory\n"
                          "Bookmarks\tAdd this page\tShow bookmarks\n"
                          "JavaScript\tStop scripts\t%cScripts on this site\t%cAlways use JavaScript\n",
             G && zset_site_listed(G->url) ? MNU_CHECKED : MNU_CHECKIT, G && zjs_wanted(G->url) ? MNU_CHECKED : MNU_CHECKIT,
             zweb_set.javascript ? MNU_CHECKED : MNU_CHECKIT);
    zt_menu(Z, b);
}

/* a key that types: into the address field or a page's text field when one has the keys */
static bool typing_key(int k, unsigned q)
{
    if (k == KM_STAB)
        return !(q & GQ_CTRL);
    return (k >= ' ' && k < 0x7F) || (k >= 0xA0 && k < ZK_UP) || k >= 0x10000 || k == 8 || k == 127 || k == 13 || k == 9 ||
           k == KM_UP || k == KM_DOWN || k == KM_LEFT || k == KM_RIGHT || k == KM_SUP || k == KM_SDOWN ||
           k == KM_SLEFT || k == KM_SRIGHT;
}

/* the key's character as Unicode (its UTF-8 text), 0 none */
static unsigned key_char(const struct dpyev *e)
{
    const unsigned char *c = e->ch;
    if (!c[0] || c[0] < 0x20 || c[0] == 0x7F) return 0;
    if (c[0] < 0x80) return c[0];
    if ((c[0] & 0xE0) == 0xC0 && (c[1] & 0xC0) == 0x80) return (c[0] & 0x1Fu) << 6 | (c[1] & 0x3F);
    if ((c[0] & 0xF0) == 0xE0 && (c[1] & 0xC0) == 0x80 && (c[2] & 0xC0) == 0x80)
        return (c[0] & 0x0Fu) << 12 | (c[1] & 0x3Fu) << 6 | (c[2] & 0x3F);
    return 0;
}

/* a key for NetSurf's text field */
static bool page_key(int k, const struct dpyev *e)
{
    unsigned u;
    switch (k) {
    case 8: u = NS_KEY_DELETE_LEFT; break;
    case 127: u = NS_KEY_DELETE_RIGHT; break;
    case 13: u = NS_KEY_NL; break;
    case 9: u = NS_KEY_TAB; break;
    case KM_STAB: u = NS_KEY_SHIFT_TAB; break;
    case KM_LEFT: u = NS_KEY_LEFT; break;
    case KM_RIGHT: u = NS_KEY_RIGHT; break;
    case KM_UP: u = NS_KEY_UP; break;
    case KM_DOWN: u = NS_KEY_DOWN; break;
    case KM_SLEFT: u = NS_KEY_LINE_START; break;
    case KM_SRIGHT: u = NS_KEY_LINE_END; break;
    case KM_SUP: u = NS_KEY_PAGE_UP; break;
    case KM_SDOWN: u = NS_KEY_PAGE_DOWN; break;
    default: u = key_char(e);
    }
    return u && browser_window_key_press(G->bw, u);
}

static void complete_look(void)
{
    completion = field->len ? zstore_complete(urlbuf) : 0;
    if (completion)
        zweb_status("Tab: %s", completion);
    else if (!G || !G->busy)
        zweb_status("%s", "");
}

unsigned zweb_acts = 1;                 /* (the first page came by the user's hand) */
static int hook(struct dpyev *e)
{
    if ((e->type == EV_KEY || e->type == EV_BUTTON) && !(e->code & 0x80))
        zweb_acts++;
    /* the pointer over the page with no button: NetSurf hears it (links in the status line) */
    if (e->type == EV_MOTION && Z && e->win == Z->id && canvas && G && G->bw && sb_drag < 0 &&
        e->x >= canvas->x && e->x < canvas->x + page_w() && e->y >= canvas->y && e->y < canvas->y + canvas->h &&
        !(e->qual & (GQ_LBUTTON | GQ_RBUTTON))) {
        int px, py;
        page_pt(e, &px, &py);
        browser_window_mouse_track(G->bw, BROWSER_MOUSE_HOVER | mods(e->qual), px, py);
        return 0;
    }
    if (zstore_key(e) || zauth_key(e))  /* (the list window's and the login bar's own keys) */
        return 1;
    if (e->type != EV_KEY || (e->code & 0x80) || !Z || e->win != Z->id || !G)
        return 0;
    int k = keys_code(e);
    if (!k && key_char(e))
        k = 0x10000 + (int)key_char(e);     /* (a character past keys_code's: typed only) */
    if (!k)
        return 0;
    if (Z->focus == field && typing_key(k, e->qual)) {
        if (k == 9) {                   /* Tab: the completion offered */
            if (completion) {
                snprintf(urlbuf, sizeof urlbuf, "%s", completion);
                field->len = (unsigned short)strlen(urlbuf);
                field->cur = field->len;
                zt_draw(field);
                completion = 0;
                zweb_status("%s", "");
            }
            return 1;
        }
        field_typed = k != 13;
        return 0;                       /* (the field types it) */
    }
    if (zauth_focused(Z->focus) && typing_key(k, e->qual))     /* the login bar's fields type for themselves */
        return 0;
    /* a text field of the page has the keys while its caret is shown, and also while a reformat has only hidden it
     * (NetSurf hides the caret at every reformat, a script's change of the page among them: docs/d82-browser.md
     * section 17; it comes back with the next key) */
    if ((G->ch || (browser_window_get_editor_flags(G->bw) & BW_EDITOR_CAN_PASTE)) && Z->focus != field &&
        typing_key(k, e->qual) && page_key(k, e))
        return 1;
    const struct kbind *b = keys_find(&K, k, 0);
    if (b && (b->act == A_COPY || b->act == A_PASTE || b->act == A_CUT)) {
        /* (audit 2026-12-24, desktop-08: this engine had no clipboard) the kit's own fields copy and paste for
         * themselves; else the page's: what is chosen copied or cut, the clipboard into its text field */
        if (Z->focus && Z->focus->kind == ZW_FIELD)
            return 0;
        browser_window_key_press(G->bw, b->act == A_COPY ? NS_KEY_COPY_SELECTION : b->act == A_PASTE ? NS_KEY_PASTE :
                                 NS_KEY_CUT_SELECTION);
        return 1;
    }
    if (!b || b->act == A_NONE || b->act >= A_SOUND)    /* (D124: those are external rendering's: the key as before) */
        return 0;
    act(b->act, b->arg);
    return 1;
}

/* (D110) typed text that is words, not an address: a space in it, or neither a dot, a colon nor "localhost" */
static bool words(const char *t)
{
    return strchr(t, ' ') || (!strchr(t, '.') && !strchr(t, ':') && strcmp(t, "localhost") &&
                              strncmp(t, "localhost/", 10));
}
static char upgraded[1024];             /* (D110) the https:// address made of the last name typed without a scheme */
/* what is typed, or given on the command line, as an address in b: a file's path, words to search for, or a server's
 * name (*up: https:// put before it) -> 0, or -1 when the search is too long */
static int address(const char *text, char *b, size_t cap, int *up)
{
    *up = 0;
    if (strstr(text, "://") || !strncmp(text, "about:", 6) || !strncmp(text, "data:", 5) ||
        !strncmp(text, "window:", 7))   /* (zpopup.c's: a page a script wrote) */
        snprintf(b, cap, "%s", text);
    else if (text[0] == '/')
        snprintf(b, cap, "file://%s", text);
    else if (words(text)) {             /* (D110) searched: the setting's address, the words encoded */
        if (zset_search_url(&zweb_set, text, b, cap) < 0)
            return -1;
        zweb_log("search: %s", b);
    } else {                            /* (D110) https:// first, http:// on the bar's offer when it fails */
        *up = zweb_set.https_first;
        snprintf(b, cap, "%s%s", *up ? "https://" : "http://", text);
    }
    return 0;
}
static void go(const char *text, bool tab)
{
    char b[sizeof urlbuf + 8];
    nsurl *u;
    int up = 0;
    if (!*text)
        return;
    if (address(text, b, sizeof b, &up) < 0) {
        zweb_status("Too long to search for");
        return;
    }
    if (nsurl_create(b, &u) != NSERROR_OK) {
        zweb_status("Not an address: %s", text);
        return;
    }
    if (up)
        snprintf(upgraded, sizeof upgraded, "%s", nsurl_access(u));
    if (tab || !G || !G->bw) {
        struct browser_window *bw;
        if (nt >= TABMAX)
            zweb_info(ZTI_WARN, 0, 0, 0, "At most %d tabs are open at once", TABMAX);
        else if (browser_window_create(BW_CREATE_HISTORY | BW_CREATE_FOREGROUND | (G ? BW_CREATE_TAB : 0), u, NULL,
                                       G ? G->bw : NULL, &bw) != NSERROR_OK)
            zweb_info(ZTI_ERROR, 0, 0, 0, "No new tab: %s", zwhy("no memory"));
    } else
        browser_window_navigate(G->bw, u, NULL, BW_NAVIGATE_HISTORY, NULL, NULL, NULL);
    nsurl_unref(u);
}
static void open_url(const char *text, bool tab) { go(text, tab); }
void zweb_open(const char *url, int tab) { go(url, tab != 0); }
static char offered[1024];              /* (D110) the pop-up the bar offers */
static void offer_answer(struct zt_w *w)
{
    if (w->value == 0 && offered[0])
        go(offered, true);
    offered[0] = 0;
}
void zweb_offer_tab(const char *url)
{
    static const char *const b[] = { "Open it" };
    snprintf(offered, sizeof offered, "%s", url);
    zweb_log("pop-up held back: %s", url);
    zweb_info(ZTI_INFO, b, 1, offer_answer, "The page wanted to open a new tab (pop-ups are off in the options)");
}
struct zt_w *zweb_page_widget(void) { return canvas; }
void zweb_redraw(void) { redraw_page(); }
static void on_field(struct zt_w *w)
{
    completion = 0;
    field_typed = false;
    go(w->buf, false);
    focus(canvas);
}

static void on_close(struct zt_win *z) { (void)z; quitting = true; }

/* ---- NetSurf's window table ---- */
static struct gui_window *gw_create(struct browser_window *bw, struct gui_window *existing,
                                    gui_window_create_flags flags)
{
    (void)existing;
    if (nt >= TABMAX)
        return 0;
    struct gui_window *g = calloc(1, sizeof *g);
    if (!g)
        return 0;
    g->bw = bw;
    int at = nt ? cur + 1 : 0;
    memmove(&T[at + 1], &T[at], sizeof T[0] * (size_t)(nt - at));
    T[at] = g;
    nt++;
    if (!G || (flags & GW_CREATE_FOREGROUND) || !(flags & GW_CREATE_TAB)) {
        cur = at;
        G = g;
        if (Z) tab_select(at);
    } else {
        if (at <= cur && nt > 1) cur++;
        if (Z) tabs_changed();
    }
    zweb_log("tabs %d", nt);
    return g;
}
static void gw_destroy(struct gui_window *g)
{
    int i = 0;
    while (i < nt && T[i] != g)
        i++;
    if (i == nt) {
        free(g);
        return;
    }
    memmove(&T[i], &T[i + 1], sizeof T[0] * (size_t)(nt - i - 1));
    nt--;
    zauth_drop(g->bw);
    zlogin_drop(g->bw);
    free(g);
    zweb_log("tabs %d", nt);
    if (!nt) {
        G = 0;
        return;
    }
    if (i < cur || cur >= nt)
        cur--;
    if (cur < 0) cur = 0;
    if (G == g || G != T[cur]) {
        G = 0;
        if (Z) tab_select(cur);
        else G = T[cur];
    } else if (Z)
        tabs_changed();
}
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
    else { g->sx = r->x0 > 0 ? r->x0 : 0; g->sy = r->y0 > 0 ? r->y0 : 0; }
    return NSERROR_OK;
}
static nserror gw_get_dimensions(struct gui_window *g, int *w, int *h)
{
    (void)g;
    *w = canvas ? page_w() : 640;
    *h = canvas ? canvas->h : 400;
    return NSERROR_OK;
}
static void extent(struct gui_window *g)
{
    int w, h;
    if (g && browser_window_get_extents(g->bw, true, &w, &h) == NSERROR_OK) {
        g->ew = w;
        g->eh = h;
        if (canvas && g == G) zt_draw_part(canvas, canvas->x + page_w(), canvas->y, sbw, canvas->h);
    }
}
static void caret_damage(struct gui_window *g)
{
    if (g == G && g->ch) {
        struct rect r = { g->cx - 1, g->cy, g->cx + 2, g->cy + g->ch };
        gw_invalidate(g, &r);
    }
}
static nserror gw_event(struct gui_window *g, enum gui_window_event ev)
{
    switch (ev) {
    case GW_EVENT_UPDATE_EXTENT:
        extent(g);
        break;
    case GW_EVENT_NEW_CONTENT:
        g->stale = false;
        low_said = false;
        g->sx = g->sy = 0;
        g->ch = 0;
        extent(g);
        if (g == G) redraw_page();
        break;
    case GW_EVENT_REMOVE_CARET:
        caret_damage(g);
        g->ch = 0;
        break;
    case GW_EVENT_START_THROBBER: {
        struct hlcache_handle *was = browser_window_get_content(g->bw);
        nsurl *wu = was ? hlcache_handle_get_url(was) : NULL;
        g->stale = wu && !strncmp(nsurl_access(wu), "about:query/", 12);
        if (g->stale && g == G) redraw_page();
        g->busy = true;
        low_seen = false;
        zweb_pictures_short = 0;
        g->t0 = now_ms();
        zjs_page_new(g->bw->jsheap);    /* (a page loads: its scripts run, whatever the last page's did) */
        if (g == G && js_bar && bar) {  /* (and the last page's word about its scripts goes) */
            zt_info(bar, 0, 0, 0, 0, 0);
            js_bar = false;
        }
        if (g == G) buttons();
        break;
    }
    case GW_EVENT_STOP_THROBBER: {
        g->busy = false;
        if (g->stale) {                 /* (stopped, or failed before a page came: what is shown is drawn again) */
            g->stale = false;
            if (g == G) redraw_page();
        }
        if (g == G) buttons();
        extent(g);
        if (g == G)                     /* (D110: a saved login filled in, or offered) */
            zlogin_page_done(g->bw, browser_window_access_url(g->bw));
        zslim_page(browser_window_get_content(g->bw));   /* (DESIGN D85: what a page without scripts no longer needs;
                                                          * D120: zslim.c leaves a page with scripts whole) */
        zpool_trim();
        u32 mi[4] = { 0, 0, 0, 0 };
        sys_meminfo(mi);
        unsigned long ub, un, up;
        zmem_in_use(&ub, &un, &up);
        if (zjs_loaded())               /* (D120: the JavaScript figure once its part is in memory) */
            zweb_log("done %s: %dx%d, pictures in the server %d KB, fast RAM free %u KB (in use %lu KB in %lu blocks), "
                     "JavaScript %u KB, %lu ms", g->url, g->ew, g->eh, zplot_upload_bytes() / 1024, mi[1] / 1024,
                     ub >> 10, un, (unsigned)(zjs_bytes() >> 10), g->t0 ? now_ms() - g->t0 : 0);
        else
            zweb_log("done %s: %dx%d, pictures in the server %d KB, fast RAM free %u KB (in use %lu KB in %lu blocks), "
                     "%lu ms", g->url, g->ew, g->eh, zplot_upload_bytes() / 1024, mi[1] / 1024, ub >> 10, un,
                     g->t0 ? now_ms() - g->t0 : 0);
        if (zweb_verbose) {
            mem_report("at done");
            zmem_profile();
        }
        if (zweb_verbose && g->t0)
            zmem_profile();
        g->t0 = 0;                      /* (a second "done" of the same load says 0 ms) */
        if (g == G) zweb_status("Done");
        if (g == G && !strncmp(g->title, "about:query/", 12)) {
            /* NetSurf's error page without its own title: it could not even be made (memory ran out): the bar says
             * what happened, so the window is never just empty */
            static const char *const rb[] = { "Reload" };
            zweb_info(ZTI_ERROR, rb, 1, on_low_reload, low_seen
                      ? "Memory ran out: the page could not be loaded. Close a tab or another program and press Reload."
                      : "The page could not be loaded, and the error page could not be shown either.");
            low_said = true;
        }
        if (g->pending[0] && !strcmp(g->url, "about:blank")) {      /* (the low-memory Reload, its second step) */
            char again[sizeof g->pending];
            snprintf(again, sizeof again, "%s", g->pending);
            g->pending[0] = 0;          /* (before the load: a "done" inside it must not start it again) */
            hlcache_clean_unused(CONTENT_HTML);     /* (D87: the old page now, not at NetSurf's next clean 20 s on;
                                                     * its decoded pictures stay for the page loaded again: decoding
                                                     * them needs /lib/img's memory, which is not free then) */
            llcache_clean(true);
            struct gui_window *was = G;
            G = g;
            load_again(again);
            G = was;
            break;
        }
        if (g == G && zweb_pictures_short && !low_said)        /* (D87: a limit hit says so) */
            zweb_info(ZTI_WARN, 0, 0, 0, "Too little memory to show %d of this page's pictures", zweb_pictures_short);
        if ((!strncmp(g->url, "http", 4) || !strncmp(g->url, "file:", 5)) && !zauth_active())
            zstore_visit(g->url, strcmp(g->title_url, g->url) ? "" : g->title);   /* (a title of this page only) */
        break;
    }
    default:
        break;
    }
    return NSERROR_OK;
}
static void gw_set_title(struct gui_window *g, const char *t)
{
    snprintf(g->title, sizeof g->title, "%s", t ? t : "");
    snprintf(g->title_url, sizeof g->title_url, "%s", g->url);
    if (!g->busy && !zauth_active())
        zstore_title(g->url, g->title);     /* (a title that came after the page was done)*/
    if (g == G && Z)
        dpy_title(Z->id, g->title[0] ? g->title : "Zenith Web");
    if (Z && nt > 1) zt_draw(tabbar);
    zweb_log("title %s", g->title[0] ? g->title : "Zenith Web");
}
static void try_http(struct zt_w *w)
{
    if (w->value == 0 && !strncmp(upgraded, "https://", 8)) {
        char b[sizeof upgraded];
        snprintf(b, sizeof b, "http://%s", upgraded + 8);
        upgraded[0] = 0;
        go(b, false);
    }
}
static nserror gw_set_url(struct gui_window *g, struct nsurl *u)
{
    snprintf(g->url, sizeof g->url, "%s", nsurl_access(u));
    if (g == G && upgraded[0] && !strncmp(g->url, "about:query/fetcherror", 22) && !strcmp(g->site, upgraded)) {
        static const char *const b[] = { "Try http://" };     /* (D110: the name typed had no secure page) */
        zweb_info(ZTI_WARN, b, 1, try_http, "No secure (https) page came from there. The http:// page is not secure.");
        zweb_log("https first: %s failed", upgraded);
    } else if (strncmp(g->url, "about:query/", 12) && strcmp(g->url, upgraded))
        upgraded[0] = 0;
    if (strncmp(g->url, "about:query/", 12) && strcmp(g->url, "about:blank"))
        snprintf(g->site, sizeof g->site, "%s", g->url);
    zweb_log("url %s", g->url);
    if (g == G) {                       /* (D119) the menu's check mark follows the site */
        static int listed = -1;
        int l = zset_site_listed(g->url);
        if (l != listed) { listed = l; menus(); }
    }
    if (g == G && !handover && remote_wanted(g->url)) {    /* (D119) a site rendered externally: the tabs go there */
        zweb_log("%s is rendered externally: handing over", g->url);
        handover = 3;
        quitting = true;
    }
    if (g->stale && strncmp(g->url, "about:query/", 12)) {
        g->title[0] = 0;                /* (D109: the error page's title goes with its drawing; the tab shows the address) */
        if (g == G && Z) dpy_title(Z->id, g->url);
        if (Z && nt > 1) zt_draw(tabbar);
    }
    if (g == G && field) {
        /* (D114) not over what the user is typing: a page that moves its address while it loads (a script's
         * history) wrote it over the first letters of the next address typed */
        bool typing = Z && Z->focus == field &&
                      (field->len != strlen(url_shown) || memcmp(urlbuf, url_shown, field->len));
        if (!typing)
            show_url();
        buttons();
    }
    return NSERROR_OK;
}
static void gw_set_status(struct gui_window *g, const char *t)
{
    if (g == G && !completion) zweb_status("%s", t ? t : "");
}
static void gw_set_pointer(struct gui_window *g, enum gui_pointer_shape s) { (void)g; (void)s; }
static void gw_place_caret(struct gui_window *g, int x, int y, int h, const struct rect *clip)
{
    (void)clip;
    caret_damage(g);
    g->cx = x;
    g->cy = y;
    g->ch = h > 0 ? h : 1;
    caret_damage(g);
    if (g == G && Z && Z->focus != canvas)
        focus(canvas);                  /* (the page has the keys now) */
}

static struct gui_window_table window_table = {
    .create = gw_create, .destroy = gw_destroy, .invalidate = gw_invalidate, .get_scroll = gw_get_scroll,
    .set_scroll = gw_set_scroll, .get_dimensions = gw_get_dimensions, .event = gw_event,
    .set_title = gw_set_title, .set_url = gw_set_url, .set_status = gw_set_status, .set_pointer = gw_set_pointer,
    .place_caret = gw_place_caret,
};

/* ---- misc and fetch tables ---- */
static void misc_quit(void) { quitting = true; }
static struct gui_misc_table misc_table = { .schedule = schedule, .quit = misc_quit, .login = zauth_login };

/* ---- the clipboard (audit 2026-12-24, desktop-08): the session's, as text ---- */
static void clip_get(char **buffer, size_t *length)
{
    char type[16];
    unsigned len = 0;
    *buffer = 0;
    *length = 0;
    if (dpy_clip_get(type, 0, 0, &len) < 0 || strcmp(type, CLIP_TEXT) || !len || len > (256u << 10))
        return;
    char *b = malloc(len);
    int r = b ? dpy_clip_get(type, b, len, 0) : -1;
    if (r <= 0) { free(b); return; }
    *buffer = b;
    *length = (size_t)r;
}
static void clip_set(const char *buffer, size_t length, nsclipboard_styles styles[], int n_styles)
{
    (void)styles; (void)n_styles;
    int r = length ? dpy_clip_set(CLIP_TEXT, buffer, (unsigned)length) : 0;
    if (r < 0) zweb_status("The clipboard could not be set: %s", strerror(-r));
    else if (length) zweb_status("Copied %d bytes", (int)length);
    zweb_log("clipboard: %d bytes from the page (%d)", (int)length, r);
}
static struct gui_clipboard_table clipboard_table = { .get = clip_get, .set = clip_set };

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

/* (D110) the page's scale in halves: the desktop's (D93) times the zoom setting (100, 150, 200 per cent) */
static int page_q(void)
{
    int q = (zt_th.q ? zt_th.q : 2) * zweb_set.zoom / 100;
    return q < 2 ? 2 : q > 8 ? 8 : q;
}
/* (D110) the settings that are NetSurf's options (zweb_set, read before) */
static void set_options(void)
{
    nsoption_set_int(font_size, zweb_set.font_size * 10);   /* 12 pt: 16 pixels, every browser's medium (D94) */
    /* 5 pt with no minimum set: Firefox has none; 7 pt small print stays 7 pt (D107) */
    nsoption_set_int(font_min_size, zweb_set.font_min ? zweb_set.font_min * 10 : 50);
    /* (D93) the page drawn at the desktop's scale as a whole (1.5x on a screen past 1440 pixels, zt_autoscale),
     * times the zoom (D110): NetSurf lays it out in CSS pixels and draws it scaled, fonts, boxes and pictures alike */
    nsoption_set_int(scale, page_q() * 50);
    zplot_set_scale(page_q());
    nsoption_set_bool(foreground_images, zweb_set.pictures);
    nsoption_set_bool(background_images, zweb_set.pictures);
    nsoption_set_bool(animate_images, zweb_set.animations);
    nsoption_set_bool(block_advertisements, zweb_set.adverts_block);
    nsoption_set_bool(send_referer, zweb_set.referer);
    nsoption_set_charp(homepage_url, strdup(zweb_set.home));
    nsoption_set_charp(accept_language, strdup(zweb_set.language));
}

/* NetSurf's options for Zenix (docs/d82-browser.md section 7) */
static nserror set_defaults(struct nsoption_s *defaults)
{
    (void)defaults;
    nsoption_set_int(memory_cache_size, zweb_set.cache_kb * 1024);   /* (D110: the setting, 1 MB by default) */
    nsoption_set_int(max_fetchers, 4);
    nsoption_set_int(max_fetchers_per_host, 2);
    nsoption_set_int(max_cached_fetch_handles, 2);
    nsoption_set_bool(enable_javascript, zweb_set.javascript);     /* (D120: zjsmod.c's rule decides per page) */
    nsoption_set_bool(button_2_tab, true);
    set_options();
    return NSERROR_OK;
}

/* (D110) the settings file changed (zenith-web-options told, or it is newer when the window is chosen): read again,
 * NetSurf's options set, and the tabs laid out (and loaded from the cache) again when what the page shows changed */
static void js_switch_ask(void);
static void settings_changed(void)
{
    struct zset old = zweb_set;
    settings_read();
    set_options();
    zjs_cap = (size_t)jscap_kb() << 10;
    page_max_set();
    zjs_limit = (unsigned)zweb_set.script_time * 1000u;
    zjs_source_max = zweb_set.script_source ? (size_t)-1 : 256;      /* (D116: the next script's functions) */
    zjs_push();                         /* (D120: into the part, when it is loaded) */
    int look = old.font_size != zweb_set.font_size || old.font_min != zweb_set.font_min || old.zoom != zweb_set.zoom ||
               old.pictures != zweb_set.pictures || old.animations != zweb_set.animations ||
               old.adverts_block != zweb_set.adverts_block || strcmp(old.font_sans, zweb_set.font_sans) ||
               strcmp(old.font_serif, zweb_set.font_serif) || strcmp(old.font_mono, zweb_set.font_mono);
    zweb_log("settings read again:%s%s", look ? " the pages laid out again" : "",
             old.javascript != zweb_set.javascript ? " JavaScript changed" : "");
    if (strcmp(old.font_sans, zweb_set.font_sans) || strcmp(old.font_serif, zweb_set.font_serif) ||
        strcmp(old.font_mono, zweb_set.font_mono))
        zplot_free_fonts();             /* (step 9: the faces asked again; the fonts of the old ones given back) */
    if (look)
        for (int j = 0; j < nt; j++) {
            if (old.zoom != zweb_set.zoom)
                browser_window_set_scale(T[j]->bw, (float)page_q() / 2, true);
            if (T[j]->url[0] && strncmp(T[j]->url, "about:query/", 12))
                browser_window_reload(T[j]->bw, false);     /* (from the cache: the styles are made again) */
        }
    if (old.javascript != zweb_set.javascript) {
        menus();
        js_switch_ask();
    }
}

unsigned zweb_free_kb(void)
{
    u32 mi[4] = { 0, 0, 0, 0 };
    sys_meminfo(mi);
    return (mi[0] + mi[1]) / 1024;
}

static unsigned held_kb(void)          /* the program's memory as the kernel counts it, KB */
{
    int me = getpid();
    struct uproc p;
    for (u32 i = 0; i < 64; i++)
        if (sys_procinfo(i, &p) >= 0 && (int)p.pid == me)
            return p.mem / 1024;
    return 0;
}

static void mem_report(const char *when)
{
    if (!zweb_verbose) return;
    u32 mi[4] = { 0, 0, 0, 0 };
    sys_meminfo(mi);
    if (zjs_loaded())
        zweb_log("memory %s: %u KB held, fast RAM free %u KB, JavaScript %u KB (at the most %u)", when, held_kb(),
                 mi[1] / 1024, (unsigned)(zjs_bytes() >> 10), (unsigned)(zjs_peak() >> 10));
    else
        zweb_log("memory %s: %u KB held, fast RAM free %u KB", when, held_kb(), mi[1] / 1024);
}

/* after each pass: the allocator's reserve was used (zmem.c). NetSurf's caches are emptied here, outside the
 * allocator and outside NetSurf's own work, the pictures' copies in the server dropped, and the user told */
static void low_memory(void)
{
    int r = zmem_low();
    if (!r)
        return;
    low_seen = true;
    llcache_clean(true);
    zplot_drop_uploads();
    zpool_trim();
    int back = zmem_reserve();
    if (low_said)
        return;
    low_said = true;
    u32 mi[4] = { 0, 0, 0, 0 };
    sys_meminfo(mi);
    zweb_log("memory low (%s): the caches emptied, %u KB free, the reserve %s; a request of %lu bytes failed first, "
             "%lu bytes the biggest refused; %d regions were left", r == 2 ? "a request failed" : "the reserve used",
             (mi[0] + mi[1]) / 1024, back ? "taken again" : "not taken again", zmem_low_size(), zmem_lost_size(),
             zmem_low_regions());
    static const char *const rb[] = { "Reload" };
    zweb_info(ZTI_WARN, rb, 1, on_low_reload,
              r == 2 ? "Memory ran out: this page lacks parts (styles or pictures). The caches were emptied."
                     : "Memory ran low: the caches were emptied. This page may lack parts (styles or pictures).");
}

static void part_log(const char *path, void *at, unsigned long mem, unsigned long entry)
{
    zweb_log("part %s loaded at %p (%lu bytes: code at +%lu)", path, at, mem, entry);
}
int main(int argc, char **argv)
{
    zpart_log = part_log;
    zopt(argc, argv, USAGE);
    int i = 1, handed = 0, show = 1, ax = -1, ay = -1, norender = 0;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        if (!strcmp(argv[i], "-v")) zweb_verbose = zmem_counting = 1;
        else if (!strcmp(argv[i], "-K")) { (void)!write(1, defkeys, sizeof defkeys - 1); return 0; }
        else if (!strcmp(argv[i], "-H")) handed = 1;
        else if (!strcmp(argv[i], "-j")) zjs_force = 1;     /* (D120) scripts on every site for this run ... */
        else if (!strcmp(argv[i], "-J")) zjs_force = -1;    /* ... or on none */
        else if (!strcmp(argv[i], "-R")) norender = 1;
        else if (!strcmp(argv[i], "-t") && i + 1 < argc && atoi(argv[i + 1]) >= 1) show = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-at") && i + 2 < argc) { ax = atoi(argv[i + 1]); ay = atoi(argv[i + 2]); i += 2; }
        else zusage(USAGE);
    }
    zslim_install();                    /* (DESIGN D85: pages slimmed while their boxes are built; D120: those without scripts) */
    zjs_install();                      /* (D120) the rule whether a page runs scripts, which loads the JavaScript part */
    if (argc - i > TABMAX)
        zusage(USAGE);
    const char *start = i < argc ? argv[i] : 0;
    int first = i;

    settings_read();
    if (norender && start)
        zset_host(start, native_host, sizeof native_host);
    if (!norender && (zweb_set.render == ZR_EVERY || (start && remote_wanted(start))) && access(REMOTE, X_OK) == 0) {
        argv[0] = (char *)REMOTE;       /* (D119) the setting: the viewer starts instead, with the same options */
        int pid = sys_spawn(REMOTE, argv, 0);
        if (pid >= 0)
            return 0;
        dprintf(2, PROG ": %s: %s\n", REMOTE, strerror(-pid));
    }
    (void)handed;                       /* (-H: started by another program; D120: no JavaScript hand-over follows) */
    zjs_cap = (size_t)jscap_kb() << 10;
    page_max_set();
    zjs_limit = (unsigned)zweb_set.script_time * 1000u;
    zjs_source_max = zweb_set.script_source ? (size_t)-1 : 256;      /* (D116: the next script's functions) */

    zmem_reserve();
    zweb_stack_find();                  /* (D120: a script's layout is held to what is left) */
    if (zweb_verbose)
        zweb_stack_paint();
    if (zt_open(PROG) < 0) {
        dprintf(2, PROG ": %s\n", zwhy("no desktop"));
        return 1;
    }
    if (!zt_rgb) {
        dprintf(2, PROG ": the page needs Zenith's display server (a graphics card's deep screen)\n");
        zt_end();
        return 1;
    }
    if (keys_load(&K, defkeys, sizeof defkeys - 1, "zenith-web"))
        zweb_log("wrote ~/.config/zenith-web/keys");
    start_held = held_kb();
    mem_report("at start");
    struct netsurf_table t = {
        .misc = &misc_table, .window = &window_table, .fetch = &fetch_table, .bitmap = zweb_bitmap,
        .layout = zweb_layout, .download = zweb_download, .clipboard = &clipboard_table,
    };
    if (netsurf_register(&t) != NSERROR_OK || nsoption_init(set_defaults, &nsoptions, &nsoptions_default) != NSERROR_OK) {
        dprintf(2, PROG ": NetSurf could not start\n");
        return 1;
    }
    messages_add_from_file(RES "Messages");
    {   /* (the reasons NetSurf's error page gives with nothing after them, or the English messages file lacks: an
         * error page never shows an empty reason) */
        static const char m[] =
            "MiscError:The page could not be made: NetSurf gave no reason. If the bar says memory ran low, that is it.\n"
            "BoxConvert:The page could not be laid out (too little memory?).\n"
            "Unknown:An error with no name.\n"
            "NoHandler:Zenith Web cannot show this kind of file.\n"
            "BadEncoding:The page's character set is not one Zenith Web reads.\n"
            "TooManyRedirects:The server sent the browser round in circles (too many redirects).\n"
            "BadSize:The page's size is wrong.\n"
            "BadContent:The page's content is damaged.\n"
            "NotImplemented:Zenith Web cannot do this yet.\n"
            "InitFailed:A part of the browser could not start.\n"
            "NoSpace:The disk is full.\n"
            "PermissionError:Not allowed.\n";
        messages_add_from_inline((const uint8_t *)m, sizeof m - 1);
    }
    bitmap_fmt_t fmt = { .layout = BITMAP_LAYOUT_A8R8G8B8, .pma = true };
    if (netsurf_init(NULL) != NSERROR_OK) {
        dprintf(2, PROG ": NetSurf could not start: %s\n", zwhy("no memory"));
        return 1;
    }
    bitmap_set_format(&fmt);
    nscss_screen_dpi = F_96;            /* (D94: a CSS pixel is a pixel; NetSurf's 90 made ems and rems 6 % small and
                                         * its point sizes, so the fonts, 7 % large) */
    zimage_register();
    zsvg_init();                        /* (inline <svg>, SVG pictures and var(): zsvg.c, section 16; both browsers
                                         * since D111) */
    zstore_load(handed);

    /* the window: the toolbar, the tab bar, the bar, the login bar, the page, the status line */
    sbw = zt_th.scrollbar > 0 ? zt_th.scrollbar : zt_px(4);
    struct zt_w *box = zt_vbox(), *tb = zt_add(box, zt_hbox());
    tb->flags |= ZWF_FILL;
    b_back = zt_add(tb, zt_button("Back", on_back));
    b_fwd = zt_add(tb, zt_button("Forward", on_fwd));
    b_reload = zt_add(tb, zt_button("Reload", on_reload));
    b_stop = zt_add(tb, zt_button("Stop", on_stop));
    field = zt_add(tb, zt_field(urlbuf, sizeof urlbuf, on_field));
    field->flags |= ZWF_GROW;
    tabbar = zt_add(box, zt_canvas(zt_px(40), zt_th.control, tb_paint, tb_input));
    tabbar->flags = ZWF_FILL | ZWF_HIDE;   /* (one row: a canvas grows by default, this one must not) */
    bar = zt_add(box, zt_infobar());
    bar->flags |= ZWF_FILL;
    zauth_build(box);
    canvas = zt_add(box, zt_canvas(zt_px(160), zt_px(40), paint, canvas_input));
    canvas->flags |= ZWF_GROW | ZWF_FILL;  /* (the page gives room to the tab bar and the bars when they show) */
    status = zt_add(box, zt_label(statusbuf));
    status->flags |= ZWF_DIM | ZWF_SMALL | ZWF_FILL;       /* (as wide as the window: a shorter text clears a longer one) */
    Z = zt_window_at("Zenith Web", box, ax, ay, zt_px(168), zt_px(124));   /* (672 x 496 at 1x: an 800 x 600 screen) */
    if (!Z) {
        dprintf(2, PROG ": %s\n", zwhy("no window"));
        return 1;
    }
    Z->close = on_close;
    Z->menu = menu;
    menus();
    zt_event_hook = hook;
    zt_step(0);
    zweb_log("window %dx%d: back %d %d, address %d %d %dx%d, page %d %d %dx%d", Z->w, Z->h, b_back->x + b_back->w / 2,
             b_back->y + b_back->h / 2, field->x, field->y, field->w, field->h, canvas->x, canvas->y, canvas->w,
             canvas->h);
    if (K.bad[0])
        zweb_info(ZTI_WARN, 0, 0, 0, "%s", K.bad);
    {
        u32 mi[4] = { 0, 0, 0, 0 };
        sys_meminfo(mi);
        if (mi[0] + mi[1] < LOWMEM)
            zweb_info(ZTI_WARN, 0, 0, 0, "Little memory is free (%u KB): pages may lack their styles or pictures. "
                      "Zenith Web wants 8 MB of fast RAM.", (mi[0] + mi[1]) / 1024);
    }

    struct browser_window *bw;
    nsurl *u;
    static char sb[2048];
    int sup = 0;
    if (start && *start && address(start, sb, sizeof sb, &sup) == 0)
        start = sb;
    if (nsurl_create(start ? start : HOME, &u) != NSERROR_OK && nsurl_create(HOME, &u) != NSERROR_OK)
        return 1;
    if (sup)
        snprintf(upgraded, sizeof upgraded, "%s", nsurl_access(u));
    if (browser_window_create(BW_CREATE_HISTORY | BW_CREATE_FOREGROUND, u, NULL, NULL, &bw) != NSERROR_OK) {
        dprintf(2, PROG ": no browser window\n");
        return 1;
    }
    nsurl_unref(u);
    for (int j = first + 1; j < argc; j++)  /* (the other program's tabs) */
        go(argv[j], true);
    if (show > 1)
        tab_select(show - 1);
    zt_enable(b_back, 0);
    zt_enable(b_fwd, 0);
    focus(canvas);
    mem_report("with its window");

    int was_active = Z->active;
    prof_on = getenv("ZWEB_ANIMLOG") != NULL;
    prof_cb_on = prof_on;
    while (!quitting) {
        unsigned long long q0 = prof_on ? zweb_clock_us() : 0, q1 = 0, q2 = 0, pa = prof_paint;
        int next = sched_run();
        unsigned long long pb = prof_paint;
        if (q0) q1 = zweb_clock_us();
        fd_set r, w, e;
        int maxfd = -1;
        FD_ZERO(&r);
        FD_ZERO(&w);
        FD_ZERO(&e);
        fetch_fdset(&r, &w, &e, &maxfd);
        struct pollfd p[17];
        int k = 0;
        p[k++] = (struct pollfd){ dpy_port(), POLLPORT | POLLRDBAND, 0 };
        if (opt_fd >= 0)
            p[k++] = (struct pollfd){ opt_fd, POLLIN, 0 };  /* (D110: the options window's lines) */
        for (int fd = 0; fd <= maxfd && k < 17; fd++) {
            short ev = (short)((FD_ISSET(fd, &r) ? POLLIN : 0) | (FD_ISSET(fd, &w) ? POLLOUT : 0));
            if (ev) p[k++] = (struct pollfd){ fd, ev, 0 };
        }
        /* (D97: the kernel's wait in ticks, rounded up, as poll waited before it was made never to end early: NetSurf's
         * scheduler looks again when woken, and requestAnimationFrame's and the sound's 20 ms keep their pace) */
        sys_evwait(p, (u32)k, next < 0 || next > 1000 ? 100 : (next + 9) / 10);
        if (q0) q2 = zweb_clock_us();
        if (zt_step(0) < 0)
            break;
        if (q0) {
            unsigned long long q3 = zweb_clock_us(), drawn = prof_paint - pb;
            prof_sched += q1 - q0 - (pb - pa);      /* (drawing inside a job counts as drawing) */
            prof_wait += q2 - q1;
            prof_events += q3 - q2 > drawn ? q3 - q2 - drawn : 0;
            prof_jobs++;
            if (!prof_t0) prof_t0 = q0;
            if (q3 - prof_t0 >= 5000000u) prof_say(q3);
        }
        if (field_typed) {
            field_typed = false;
            complete_look();
        }
        zfetch_idle();
        low_memory();
        options_read();
        if (zjs_loaded())               /* (D120: only once the JavaScript part is in memory) */
            js_events();
        if (Z->active != was_active) {  /* (D110) the window chosen: the settings changed meanwhile (another window) */
            was_active = Z->active;
            if (was_active && settings_stamp() != settings_mtime)
                settings_changed();
        }
        if (G && canvas && (G->pw != page_w() || G->ph != canvas->h)) {    /* the window's new size */
            for (int j = 0; j < nt; j++) {
                T[j]->pw = page_w();
                T[j]->ph = canvas->h;
                browser_window_schedule_reformat(T[j]->bw);
            }
        }
    }
    mem_report("at the end");
    /* a hand-over: the addresses kept (the tab shown, or every tab and which one is shown) before the windows go */
    char **av = 0;
    const char *target = handover == 3 ? REMOTE : OTHER;
    int ak = 0;
    if (handover) {
        int n = handover >= 2 ? nt : 1, k = 0;
        av = calloc((size_t)n + 10, sizeof *av);
        char *t = av ? malloc(4 + 24) : 0;
        if (av && t) {
            struct dpyinfo in;
            memset(&in, 0, sizeof in);
            in.size = sizeof in;
            av[k++] = (char *)target;
            if (zweb_verbose) av[k++] = (char *)"-v";
            av[k++] = (char *)"-H";
            if (dpy_info(Z->id, &in) == 0) {    /* (the other's window where this one is) */
                snprintf(t + 4, 12, "%d", in.x);
                snprintf(t + 16, 12, "%d", in.y);
                av[k++] = (char *)"-at";
                av[k++] = t + 4;
                av[k++] = t + 16;
            }
            if (handover >= 2 && cur > 0) {
                snprintf(t, 4, "%d", cur + 1);
                av[k++] = (char *)"-t";
                av[k++] = t;
            }
            for (int j = 0; j < nt && k < n + 8; j++)
                if ((handover >= 2 || j == cur) && T[j]->url[0])
                    av[k++] = strdup(T[j]->url);
            zweb_log("handing %d pages to %s", handover >= 2 ? nt : 1, target);
            ak = k;
        }
    }
    zdl_abort_all();
    zstore_save_cookies(!handover);
    while (nt)
        browser_window_destroy(T[nt - 1]->bw);
    netsurf_exit();
    zplot_free_fonts();
    zt_end();
    zweb_stack_report();
    if (av) {
        int pid = sys_spawn(target, av, 0);
        if (pid < 0) {                  /* the other could not start: this one again, so the pages stay open */
            dprintf(2, PROG ": %s: %s\n", target, strerror(-pid));
            char self[] = "/bin/" PROG, minus_r[] = "-R";
            av[0] = self;
            if (handover == 3 && ak > 0) {  /* (D119: not handed to the viewer again) */
                memmove(av + 2, av + 1, sizeof *av * (size_t)ak);
                av[1] = minus_r;
            }
            pid = sys_spawn(self, av, 0);
            return pid < 0 ? 1 : 0;
        }
    }
    return 0;
}

/* ---- the clock (D95, D96): NetSurf's monotonic milliseconds and, through zjs.c, QuickJS's Date.now() and timeouts,
 * from the C library's CLOCK_MONOTONIC (the kernel's tick and E-clock, microseconds: SYS_ticks 3). libnsutils'
 * time.c would read gettimeofday, the wall clock, which jumps when the time is set ---- */
unsigned long long zweb_clock_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000000u + (unsigned long)ts.tv_nsec / 1000u;
}
nsuerror nsu_getmonotonic_ms(uint64_t *current)
{
    *current = zweb_clock_us() / 1000u;
    return NSUERROR_OK;
}
/* (Zenix patch 0020) QuickJS's clocks: CLOCK_MONOTONIC's microseconds, and the date from gettimeofday (D96: both to
 * the microsecond now) */
uint64_t qjs_platform_mono_us(void) { return zweb_clock_us(); }
int64_t qjs_platform_wall_us(void)
{
    struct timeval tv;
    gettimeofday(&tv, 0);
    return (int64_t)tv.tv_sec * 1000000 + tv.tv_usec;
}

