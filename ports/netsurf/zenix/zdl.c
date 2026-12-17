/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's downloads (docs/d82-browser.md section 12): NetSurf's download table. A file it does not show (or a
 * link Shift+clicked) is written to ~/Downloads/NAME (the folder made when missing; NAME NetSurf's, "-1", "-2" ...
 * put before its extension when taken). The status line counts the bytes; when it is done the window's bar says so
 * with a button that shows the folder in zenith-files. A failed or stopped download removes its file. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#define ZENIX_LIBC 1
#include "usys.h"
#include "zt.h"

#include "utils/errors.h"
#include "utils/nsurl.h"
#include "netsurf/download.h"
#include "desktop/download.h"
#include "zweb.h"

#define DLMAX 8

struct gui_download_window {
    struct download_context *ctx;
    int fd;
    char path[256];
    const char *name;                   /* (in path) */
    unsigned long got, total;
    unsigned long said;                 /* (the status line's last time, ms) */
};
static struct gui_download_window *D[DLMAX];
static int files_pid;

static unsigned long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long)t.tv_sec * 1000UL + (unsigned long)(t.tv_nsec / 1000000);
}

static int folder(char *out, int room)
{
    const char *h = getenv("HOME");
    if (!h || !*h || snprintf(out, (size_t)room, "%s/Downloads", h) >= room)
        return -ENOENT;
    mkdir(out, 0755);
    return 0;
}

/* NetSurf's name made safe: no folders, no leading dot, no control characters */
static void clean(char *n)
{
    char *s = strrchr(n, '/');
    if (s) memmove(n, s + 1, strlen(s));
    for (char *p = n; *p; p++)
        if ((unsigned char)*p < 0x20 || *p == '\\') *p = '_';
    while (n[0] == '.') memmove(n, n + 1, strlen(n));
    if (!n[0]) strcpy(n, "download");
}

static struct gui_download_window *dl_create(struct download_context *ctx, struct gui_window *parent)
{
    (void)parent;
    int slot = 0;
    while (slot < DLMAX && D[slot])
        slot++;
    if (slot == DLMAX) {
        zweb_info(ZTI_WARN, 0, 0, 0, "At most %d downloads at once", DLMAX);
        return 0;
    }
    struct gui_download_window *d = calloc(1, sizeof *d);
    char dir[200], name[96];
    if (!d)
        return 0;
    if (folder(dir, sizeof dir) < 0) {
        free(d);
        return 0;
    }
    snprintf(name, sizeof name, "%s", download_context_get_filename(ctx) ? download_context_get_filename(ctx) : "");
    clean(name);
    char *dot = strrchr(name, '.');
    size_t stem = dot && dot != name ? (size_t)(dot - name) : strlen(name);
    d->fd = -1;
    for (int k = 0; k < 100 && d->fd < 0; k++) {
        if (k)
            snprintf(d->path, sizeof d->path, "%s/%.*s-%d%s", dir, (int)stem, name, k, name + stem);
        else
            snprintf(d->path, sizeof d->path, "%s/%s", dir, name);
        d->fd = open(d->path, O_WRONLY | O_CREAT | O_EXCL, 0644);
        if (d->fd < 0 && errno != EEXIST)
            break;
    }
    if (d->fd < 0) {
        zweb_info(ZTI_ERROR, 0, 0, 0, "The download %s could not be saved: %s", name, strerror(errno));
        free(d);
        return 0;
    }
    d->ctx = ctx;
    d->name = strrchr(d->path, '/') + 1;
    d->total = (unsigned long)download_context_get_total_length(ctx);
    D[slot] = d;
    zweb_log("download %s to %s (%lu bytes said)", nsurl_access(download_context_get_url(ctx)), d->path, d->total);
    zweb_status("Downloading %s...", d->name);
    return d;
}

static void dl_end(struct gui_download_window *d, int keep)
{
    for (int i = 0; i < DLMAX; i++)
        if (D[i] == d) D[i] = 0;
    if (d->fd >= 0)
        close(d->fd);
    if (!keep)
        unlink(d->path);
    if (d->ctx)
        download_context_destroy(d->ctx);
    free(d);
}

static nserror dl_data(struct gui_download_window *d, const char *data, unsigned int size)
{
    for (unsigned int off = 0; off < size; ) {
        ssize_t n = write(d->fd, data + off, size - off);
        if (n <= 0) {
            zweb_info(ZTI_ERROR, 0, 0, 0, "The download %s stopped: %s", d->name, strerror(n < 0 ? errno : ENOSPC));
            return NSERROR_SAVE_FAILED;
        }
        off += (unsigned int)n;
    }
    d->got += size;
    unsigned long t = now_ms();
    if (t - d->said >= 250) {
        d->said = t;
        if (d->total)
            zweb_status("Downloading %s: %lu of %lu KB", d->name, d->got / 1024, d->total / 1024);
        else
            zweb_status("Downloading %s: %lu KB", d->name, d->got / 1024);
    }
    return NSERROR_OK;
}

static void dl_error(struct gui_download_window *d, const char *msg)
{
    zweb_log("download %s failed: %s", d->path, msg ? msg : "?");
    zweb_info(ZTI_ERROR, 0, 0, 0, "The download %s failed: %s", d->name, msg ? msg : "the connection ended");
    dl_end(d, 0);
}

static void on_show(struct zt_w *w) { (void)w; zdl_show_folder(); }

static void dl_done(struct gui_download_window *d)
{
    static const char *const b[] = { "Show in Files" };
    zweb_log("download done %s: %lu bytes", d->path, d->got);
    zweb_status("Downloaded %s", d->name);
    zweb_info(ZTI_OK, b, 1, on_show, "Saved %s in ~/Downloads (%lu KB)", d->name, (d->got + 1023) / 1024);
    dl_end(d, 1);
}

static struct gui_download_table table = { .create = dl_create, .data = dl_data, .error = dl_error, .done = dl_done };
struct gui_download_table *zweb_download = &table;

void zdl_show_folder(void)
{
    static char dir[200];
    if (files_pid > 0 && waitpid(files_pid, 0, WNOHANG) != 0)
        files_pid = 0;
    if (folder(dir, sizeof dir) < 0)
        return;
    char *av[] = { "/bin/zenith-files", dir, 0 };
    files_pid = sys_spawn(av[0], av, 0);
    zweb_log("files %s: %d", dir, files_pid);
    if (files_pid < 0)
        zweb_info(ZTI_ERROR, 0, 0, 0, "Files could not be started: %s", strerror(-files_pid));
}

int zdl_running(void)
{
    int n = 0;
    for (int i = 0; i < DLMAX; i++)
        n += D[i] != 0;
    return n;
}

void zdl_abort_all(void)
{
    for (int i = 0; i < DLMAX; i++)
        if (D[i]) {
            struct gui_download_window *d = D[i];
            download_context_abort(d->ctx);
            zweb_log("download %s stopped at the end", d->path);
            dl_end(d, 0);
        }
}
