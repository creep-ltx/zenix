/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's front end (DESIGN D82, docs/d82-browser.md sections 4 and 12): what its files share. zweb.c the program
 * (the window and its tabs, keys and menus, the loop, the scheduler, NetSurf's window and misc tables), zplot.c the
 * drawing (plotters, fonts and layout, bitmaps), fetch_http.c the http: and https: fetcher (gzip, logins), zimage.c
 * PNG and JPEG through Zenith's decoders, zstore.c bookmarks, history and cookies, zdl.c downloads, zauth.c the login
 * bar and the keyring, zmem.c the low-memory path and the stack's depth, zsys.c what the C library lacks; zenith-web-js
 * only: zjs.c, JavaScript's memory and time (docs/d82-browser.md section 14). */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "utils/errors.h"
#include "zset.h"

/* zweb.c */
extern int zweb_verbose;
extern struct zset zweb_set;            /* (D110) the settings (zset.h), read at the start and when they change */                /* -v: what happens, on the error stream ("zenith-web: ...") */
void zweb_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));     /* (only with -v) */
unsigned long long zweb_clock_us(void);           /* (D95) microseconds, CLOCK_MONOTONIC (zweb.c) */
void zweb_status(const char *fmt, ...) __attribute__((format(printf, 1, 2)));  /* the status line */
bool zweb_busy(void);                   /* a page is loading (the fetcher's words go to the status line only then) */
void zfetch_idle(void);                 /* (fetch_http.c) once a second: ended tlspipes collected, idle connections past their time closed */
struct zt_w;
struct dpyev;
/* the window's bar (zt_info's kinds, ZTI_*): text, up to 3 buttons, fn(bar) with bar->value the button pressed */
void zweb_info(int kind, const char *const *buttons, int nbtn, void (*fn)(struct zt_w *), const char *fmt, ...)
    __attribute__((format(printf, 5, 6)));
struct zt_w *zweb_page_widget(void);
void zweb_redraw(void);                 /* the page drawn again */   /* the page's canvas (the keys go back to it) */
void zweb_open(const char *url, int tab);       /* an address opened in this tab, or a new one */
extern unsigned zweb_acts;              /* the user's keys and clicks so far (print() asks once for each) */
void zweb_offer_tab(const char *url);   /* (D110) a pop-up held back: the bar offers to open it in a tab */
nserror zweb_schedule(int ms, void (*cb)(void *), void *p);    /* NetSurf's scheduler */

/* zplot.c: drawing into window win's part x, y, w x h (window coordinates; clip set by the caller) */
struct plotter_table;
struct gui_layout_table;
struct gui_bitmap_table;
extern const struct plotter_table zweb_plotters;
extern struct gui_layout_table *zweb_layout;
extern struct gui_bitmap_table *zweb_bitmap;
void zplot_begin(int win, int x, int y, int w, int h);
void zplot_end(void);
void zplot_set_scale(int q);            /* (D93) the page's scale in halves (zt_th.q): the layout measures with the
                                         * drawing's fonts */
void zplot_free_fonts(void);            /* the browser's own fonts given back (at the end, or the theme changed) */
int zplot_upload_bytes(void);           /* the server's copies of pictures, bytes (for -v) */

/* zimage.c: PNG and JPEG content handlers over /lib/img/png and /lib/img/jpeg */
int zimage_register(void);              /* -> 0, or NetSurf's error */
void zplot_drop_uploads(void);          /* every picture's copy in the server given back (low memory) */

/* zmem.c */
int zmem_reserve(void);                 /* the reserve taken (again) -> 1 held */
int zmem_low(void);                     /* -> 0 nothing, 1 the reserve was used, 2 a request failed even so; cleared */
unsigned long zmem_lost_size(void);     /* the biggest request that failed since the last call, bytes (-v) */
unsigned long zmem_low_size(void);      /* the request that made the reserve go, bytes (-v) */
int zmem_low_regions(void);             /* the kernel's regions this process had left then (-v; -1 not known) */
extern int zmem_counting;               /* (-v) the bytes in use are counted (free is wrapped too) */
void zmem_in_use(unsigned long *bytes, unsigned long *blocks, unsigned long *peak);
void zmem_profile(void);                /* (a ZWEB_MEMPROF build, -v) the live bytes of the 40 biggest callers said */
void zweb_stack_paint(void);            /* (-v) the stack painted at the start ... */
void zweb_stack_report(void);           /* ... and its deepest use said at the end */
void zweb_stack_find(void);             /* (D120) the stack's guard found, at the start ... */
unsigned long zweb_stack_left(void);   /* ... and the bytes left below the caller (~0: not known) */

/* zstore.c: ~/.config/zenith-web/ (bookmarks, history, cookies) and the list window */
int zstore_path(const char *leaf, char *out, int room);    /* ~/.config/zenith-web/LEAF (the folder made) -> 0, -errno */
void zstore_load(int handed);           /* bookmarks, history and cookies read (handed: a hand-over's start) */
void zstore_save_cookies(int ending);   /* the cookies written (mode 600); ending (not a hand-over) with the setting
                                         * cookies session: the file removed instead */
void zstore_visit(const char *url, const char *title);
void zstore_title(const char *url, const char *title);     /* the newest visit's missing title (in memory) */     /* a page visited: into the history */
int zstore_bookmark_add(const char *url, const char *title);   /* -> 1 added, 0 already there, -errno */
const char *zstore_complete(const char *typed);     /* the newest visited address the text starts (0: none) */
void zstore_list(int which);            /* the list window: 0 bookmarks, 1 history */
int zstore_key(const struct dpyev *e);  /* a key for the list window -> 1 taken */

/* zdl.c: NetSurf's downloads; zdlcore.c (D124): the downloads both browsers share, into ~/Downloads */
struct gui_download_table;
extern struct gui_download_table *zweb_download;
void zdl_show_folder(void);             /* ~/Downloads in zenith-files */
void zdl_abort_all(void);               /* (at the end: part files removed) */
int zdl_running(void);                  /* downloads under way */
struct zdlc {                           /* one download */
    int fd;
    char path[256];
    const char *name;                   /* (in path) */
    unsigned long got, total;           /* bytes written, the size said (0 not known) */
    unsigned long said;                 /* (the status line's last time, ms) */
    int done;                           /* (D110) finished while the chooser is still asking */
    void *src;                          /* the source's own (NetSurf's download, the render server's) */
    void (*stop)(struct zdlc *);        /* the source stopped (the chooser's Cancel, the program's end) */
    void (*release)(struct zdlc *);     /* the source's end: called once, when nothing more comes from it */
};
/* a new download of that name (said in the bar when it cannot be: 0) */
struct zdlc *zdlc_new(const char *suggested, unsigned long total, void *src, void (*stop)(struct zdlc *),
                      void (*release)(struct zdlc *));
int zdlc_data(struct zdlc *d, const void *p, unsigned n);  /* written, the status line -> 0, -errno (said) */
void zdlc_fail(struct zdlc *d, const char *why);           /* said, the file removed, d gone */
void zdlc_finish(struct zdlc *d);       /* the bar with Show in Files (or kept until the chooser answers), d gone */
void zdlc_end(struct zdlc *d, int keep);    /* d gone, its file kept or removed */

/* zlogin.c (D110): saved logins of pages' forms: asked when sent, filled at the next visit (keyring web-form) */
struct browser_window;
struct nsurl;
void zlogin_page_done(struct browser_window *bw, struct nsurl *url);    /* a page loaded: its login form filled */
void zweb_info_off(void (*fn)(struct zt_w *));  /* (zweb.c) the bar's question that fn answers goes */
void zlogin_drop(struct browser_window *bw);    /* a tab closed */
void zstore_hide_next(const char *action);       /* (zstore.c) the next visit to ACTION?... kept out of the history */
void zstore_clear_history(void);        /* (zstore.c, D110) the history emptied, its file too */
void zstore_clear_cookies(void);        /* (zstore.c, D110) every cookie removed, the file too */

/* zauth.c: HTTP logins (NetSurf's misc.login) asked in the window's login bar, the keyring's service "web" */
struct nsurl;
void zauth_build(struct zt_w *box);     /* the login bar (hidden) added to the window's box */
int zauth_key(const struct dpyev *e);   /* Return and Esc in the login bar -> 1 taken */
int zauth_focused(const struct zt_w *w);    /* w is one of the login bar's fields */
void zauth_drop(void *cbpw);
int zauth_active(void);                 /* the login bar is up: the page behind it (NetSurf's own login page) not drawn */            /* a tab's browser_window went: its login asked no more */
nserror zauth_login(struct nsurl *url, const char *realm, const char *username, const char *password,
                    nserror (*cb)(struct nsurl *url, const char *realm, const char *username, const char *password,
                                  void *pw), void *cbpw);

/* zjs.c (zenith-web-js): QuickJS's runtimes counted and capped, scripts stopped after zjs_limit ms or by Esc, a page's
 * scripts not started when too little memory is free */
enum { ZJS_TIME = 1, ZJS_USER = 2, ZJS_FULL = 3, ZJS_MEMORY = 4 };
extern size_t zjs_cap;                  /* a runtime's bytes at most */
extern size_t zjs_stack;                /* a runtime's C stack at most */
extern unsigned zjs_limit;              /* one script's run at most, ms */
extern size_t zqjs_source_max;          /* (D116, patch 0038) QuickJS keeps a function's source up to this (script-source) */
extern unsigned zjs_start_kb;           /* free memory a page's scripts need to start, KB */
int zjs_event(void);                    /* -> ZJS_* since the last call, 0 none */
void zjs_stop(void *jsheap);            /* a tab's scripts stopped (bw->jsheap) */
/* zaudio.c (zenith-web-js, D90): Web Audio's sound through sndd; the PC's host test has its own */
int zaudio_open(void);                  /* -> the rate, <= 0 none */
int zaudio_room(void);                  /* -> frames that can be written now without waiting */
int zaudio_write(const signed char *lr, unsigned frames);   /* interleaved left, right bytes -> 0, <0 gone */
void zaudio_close(void);
int zaudio_ahead(void);                 /* (D118) frames taken and not yet played, -1 no stream */
void zwebaudio_feed(void);              /* (D118, zwebaudio.c) the rendered sound into the stream, from a script's interrupt */
/* zpopup.c (zenith-web-js, section 18): window.open's new tab, print() saving the page (its natives for runtime.js:
 * zpopup_natives, declared where QuickJS's header is, zwebaudio.c) */
void zpopup_file_name(const char *title, char *out, size_t room);
void zcssvar_init(void);                /* zcssvar.c (both browsers since D111): CSS custom properties, var() (D90) */
const char *zcssvar_get(const char *name);
extern int zcssvar_width;
nserror zsvg_init(void);                /* zsvg.c (both browsers since D111): NetSurf's SVG handler, the inline <svg> hook */
void zjs_page_new(void *jsheap);        /* a new page in the tab: its scripts run */
int zjs_stopped(void *jsheap);          /* -> ZJS_* why they are stopped, 0 they run */
size_t zjs_bytes(void);                 /* every runtime's bytes now */
size_t zjs_peak(void);
extern unsigned long long zplot_up_us;  /* (D109, zplot.c) microseconds scaling and sending pictures, all told */                  /* (D109) the most one runtime has held */
int zweb_js_running(unsigned ms);       /* (zweb.c) a script has run ms: said, the keys read -> 1 Esc pressed */
unsigned zweb_free_kb(void);            /* (zweb.c) memory free now, KB */
extern int zweb_pictures_short;         /* (zweb.c, D87) pictures of the page loading left out for want of memory */
