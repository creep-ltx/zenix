/* SPDX-License-Identifier: GPL-2.0-only */
/* PNG and JPEG in zenith-web (DESIGN D82, docs/d82-browser.md section 3): NetSurf content handlers over Zenith's own
 * decoders, /lib/img/png and /lib/img/jpeg (display/lib/imgload.c, D70 stage 10), not libpng and libjpeg: one decoder a
 * format in the system, and a hostile picture from the web can only end its decoder's process. The picture's bytes
 * go into a file of this user's in /tmp for the decoder (it reads a file), which is removed at once; the rows come
 * back A R G B premultiplied, the layout of zweb's bitmaps. A big picture is decoded smaller (MAXPX pixels at most:
 * the page is drawn at its own size from the smaller bitmap, so the layout does not change). Upstream's GIF and BMP
 * handlers (libnsgif, libnsbmp) stay in the process. */
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "imgload.h"

#include "utils/errors.h"
#include "utils/messages.h"
#include "netsurf/bitmap.h"
#include "netsurf/content.h"
#include "netsurf/plotters.h"
#include "content/llcache.h"
#include "content/content_protected.h"
#include "content/content_factory.h"
#include "desktop/gui_internal.h"
#include "zweb.h"

#define MAXPX (512u * 1024)             /* a decoded picture at most (2 MB of bitmap) */

typedef struct zimg_content {
    struct content base;
    struct bitmap *bitmap;
    int bw, bh;
} zimg_content;

static nserror zimg_create(const struct content_handler *h, lwc_string *mime, const struct http_parameter *params,
                           llcache_handle *llcache, const char *fallback_charset, bool quirks, struct content **c)
{
    zimg_content *z = calloc(1, sizeof *z);
    if (!z)
        return NSERROR_NOMEM;
    nserror e = content__init(&z->base, h, mime, params, llcache, fallback_charset, quirks);
    if (e != NSERROR_OK) {
        free(z);
        return e;
    }
    *c = &z->base;
    return NSERROR_OK;
}

static void head(struct imgload *l)
{
    zimg_content *z = l->ctx;
    if (l->w <= 0 || l->h <= 0)
        return;
    z->bitmap = guit->bitmap->create(l->w, l->h, BITMAP_CLEAR);
    z->bw = l->w;
    z->bh = l->h;
}
static void row(struct imgload *l, int y, const unsigned char *argb)
{
    zimg_content *z = l->ctx;
    if (!z->bitmap || y < 0 || y >= z->bh || l->w != z->bw)
        return;
    memcpy(guit->bitmap->get_buffer(z->bitmap) + (size_t)y * guit->bitmap->get_rowstride(z->bitmap), argb,
           (size_t)z->bw * 4);
}

static bool zimg_convert(struct content *c)
{
    zimg_content *z = (zimg_content *)c;
    size_t size;
    const uint8_t *data = content__get_source_data(c, &size);
    char path[32] = "/tmp/zweb-XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) {
        content_broadcast_error(c, NSERROR_SAVE_FAILED, NULL);
        return false;
    }
    size_t off = 0;
    while (off < size) {
        ssize_t n = write(fd, data + off, size - off);
        if (n <= 0) break;
        off += (size_t)n;
    }
    close(fd);
    struct imgload l;
    memset(&l, 0, sizeof l);
    l.head = head;
    l.row = row;
    l.ctx = z;
    l.maxpx = MAXPX;
    int r = off == size ? imgl_start(&l, path, IMGL_FIT, 4096, 4096, 0, 0, 0, 0) : -EIO;
    if (r >= 0)
        r = imgl_wait(&l);
    unlink(path);
    if (r < 0 || !z->bitmap) {
        zweb_log("picture %s: %s", nsurl_access(llcache_handle_get_url(c->llcache)), l.why[0] ? l.why : "failed");
        if (strstr(l.why, "memory"))
            zweb_pictures_short++;      /* (D87: the bar says so when the page is done) */
        if (z->bitmap && z->bh) {       /* rows given before the reason stay (a cut file) */
        } else {
            content_broadcast_error(c, NSERROR_PNG_ERROR, l.why[0] ? l.why : NULL);
            return false;
        }
    }
    guit->bitmap->set_opaque(z->bitmap, !(l.flags & 1));    /* (IMGF_ALPHA) */
    guit->bitmap->modified(z->bitmap);
    c->width = l.aw > 0 ? l.aw : z->bw;     /* the picture's own size: the layout's */
    c->height = l.ah > 0 ? l.ah : z->bh;
    c->size += (size_t)z->bw * z->bh * 4;
    char *title = messages_get_buff("PNGTitle", nsurl_access_leaf(llcache_handle_get_url(c->llcache)), c->width,
                                    c->height);
    if (title) {
        content__set_title(c, title);
        free(title);
    }
    content_set_ready(c);
    content_set_done(c);
    content_set_status(c, "");
    return true;
}

static bool zimg_redraw(struct content *c, struct content_redraw_data *d, const struct rect *clip,
                        const struct redraw_context *ctx)
{
    (void)clip;
    zimg_content *z = (zimg_content *)c;
    bitmap_flags_t f = BITMAPF_NONE;
    if (!z->bitmap)
        return true;
    if (d->repeat_x) f |= BITMAPF_REPEAT_X;
    if (d->repeat_y) f |= BITMAPF_REPEAT_Y;
    return ctx->plot->bitmap(ctx, z->bitmap, d->x, d->y, d->width, d->height, d->background_colour, f) == NSERROR_OK;
}

static void zimg_destroy(struct content *c)
{
    zimg_content *z = (zimg_content *)c;
    if (z->bitmap)
        guit->bitmap->destroy(z->bitmap);
    z->bitmap = 0;
}

static nserror zimg_clone(const struct content *old, struct content **nc)
{
    zimg_content *z = calloc(1, sizeof *z);
    if (!z)
        return NSERROR_NOMEM;
    nserror e = content__clone(old, &z->base);
    if (e != NSERROR_OK) {
        content_destroy(&z->base);
        return e;
    }
    if ((old->status == CONTENT_STATUS_READY || old->status == CONTENT_STATUS_DONE) && !zimg_convert(&z->base)) {
        content_destroy(&z->base);
        return NSERROR_CLONE_FAILED;
    }
    *nc = &z->base;
    return NSERROR_OK;
}

static void *zimg_internal(const struct content *c, void *ctx)
{
    (void)ctx;
    return ((const zimg_content *)c)->bitmap;
}
static content_type zimg_type(void) { return CONTENT_IMAGE; }
static bool zimg_opaque(struct content *c)
{
    zimg_content *z = (zimg_content *)c;
    return z->bitmap && guit->bitmap->get_opaque(z->bitmap);
}

static const content_handler zimg_handler = {
    .create = zimg_create, .data_complete = zimg_convert, .destroy = zimg_destroy, .redraw = zimg_redraw,
    .clone = zimg_clone, .get_internal = zimg_internal, .type = zimg_type, .is_opaque = zimg_opaque, .no_share = false,
};

static const char *const zimg_types[] = { "image/png", "image/x-png", "image/jpeg", "image/jpg", "image/pjpeg" };

int zimage_register(void)
{
    for (size_t i = 0; i < sizeof zimg_types / sizeof zimg_types[0]; i++) {
        nserror e = content_factory_register_handler(zimg_types[i], &zimg_handler);
        if (e != NSERROR_OK)
            return e;
    }
    return NSERROR_OK;
}
