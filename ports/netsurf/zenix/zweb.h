/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's front end (DESIGN D82, docs/d82-browser.md section 4): what its files share. zweb.c the program (the
 * window, the loop, the scheduler, NetSurf's window and misc tables), zplot.c the drawing (plotters, fonts and
 * layout, bitmaps), fetch_http.c the http: and https: fetcher, zimage.c PNG and JPEG through Zenith's decoders,
 * zsys.c what the C library lacks. */
#pragma once
#include <stdbool.h>

/* zweb.c */
extern int zweb_verbose;                /* -v: what happens, on the error stream ("zenith-web: ...") */
void zweb_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));     /* (only with -v) */
void zweb_status(const char *fmt, ...) __attribute__((format(printf, 1, 2)));  /* the status line */
bool zweb_busy(void);                   /* a page is loading (the fetcher's words go to the status line only then) */

/* zplot.c: drawing into window win's part x, y, w x h (window coordinates; clip set by the caller) */
struct plotter_table;
struct gui_layout_table;
struct gui_bitmap_table;
extern const struct plotter_table zweb_plotters;
extern struct gui_layout_table *zweb_layout;
extern struct gui_bitmap_table *zweb_bitmap;
void zplot_begin(int win, int x, int y, int w, int h);
void zplot_end(void);
void zplot_free_fonts(void);            /* the browser's own fonts given back (at the end, or the theme changed) */
int zplot_upload_bytes(void);           /* the server's copies of pictures, bytes (for -v) */

/* zimage.c: PNG and JPEG content handlers over /lib/img/png and /lib/img/jpeg */
int zimage_register(void);              /* -> 0, or NetSurf's error */
