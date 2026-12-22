/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's downloads (docs/d82-browser.md section 12): NetSurf's download table over zdlcore.c, the downloads both
 * browsers share (D124: zenith-web-remote's come from the render server). A file NetSurf does not show (or a link
 * Shift+clicked) is handed to zdlc_new; its bytes, its end and its failure follow; the chooser's Cancel or the
 * program's end stops NetSurf's fetch. */
#include <stdlib.h>
#include "zt.h"

#include "utils/errors.h"
#include "utils/nsurl.h"
#include "netsurf/download.h"
#include "desktop/download.h"
#include "zweb.h"

struct gui_download_window {
    struct zdlc *c;
    struct download_context *ctx;
};

static void stop(struct zdlc *c)
{
    struct gui_download_window *d = c->src;
    if (d->ctx) download_context_abort(d->ctx);
}

/* NetSurf's side ends (once: its context destroyed, NetSurf calls no more) */
static void release(struct zdlc *c)
{
    struct gui_download_window *d = c->src;
    if (d->ctx) download_context_destroy(d->ctx);
    free(d);
}

static struct gui_download_window *dl_create(struct download_context *ctx, struct gui_window *parent)
{
    (void)parent;
    struct gui_download_window *d = calloc(1, sizeof *d);
    if (!d)
        return 0;
    d->ctx = ctx;
    zweb_log("download %s", nsurl_access(download_context_get_url(ctx)));
    d->c = zdlc_new(download_context_get_filename(ctx), (unsigned long)download_context_get_total_length(ctx), d, stop,
                    release);
    if (!d->c) {
        free(d);
        return 0;
    }
    return d;
}

static nserror dl_data(struct gui_download_window *d, const char *data, unsigned int size)
{
    return zdlc_data(d->c, data, size) < 0 ? NSERROR_SAVE_FAILED : NSERROR_OK;
}

static void dl_error(struct gui_download_window *d, const char *msg) { zdlc_fail(d->c, msg); }
static void dl_done(struct gui_download_window *d) { zdlc_finish(d->c); }

static struct gui_download_table table = { .create = dl_create, .data = dl_data, .error = dl_error, .done = dl_done };
struct gui_download_table *zweb_download = &table;
