/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith Web's downloads, shared by both browsers (docs/d82-browser.md section 12; D110; D124, docs/d124-remote-full.md
 * section 4): zenith-web's (zdl.c, NetSurf's download table) and zenith-web-remote's (zrxfer.c, files streamed by the
 * render server) call these, so the two cannot drift apart. A file is written to the downloads folder (D110: the
 * setting "downloads", ~/Downloads by default; the folder made when missing) as NAME ("-1", "-2" ... put before its
 * extension when taken). The status line counts the bytes; when it is done the window's bar says so with a button
 * that shows the folder in zenith-files. A failed or stopped download removes its file. With "download-ask yes" the
 * kit's chooser asks where to save it while it is already coming in: the file then moves there (copied when the
 * folder is on another disk), and Cancel stops the download and removes it. */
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
#include "zset.h"
#include "zweb.h"

#define DLMAX 8

static struct zdlc *asking;             /* (D110) the download the chooser asks about (one at a time) */
static struct zdlc *D[DLMAX];
static int files_pid;

static unsigned long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long)t.tv_sec * 1000UL + (unsigned long)(t.tv_nsec / 1000000);
}

static int folder(char *out, int room)
{
    if (zset_downloads(&zweb_set, out, room) < 0)
        return -ENOENT;
    mkdir(out, 0755);
    return 0;
}

/* a suggested name made safe: no folders, no leading dot, no control characters */
static void clean(char *n)
{
    char *s = strrchr(n, '/');
    if (s) memmove(n, s + 1, strlen(s));
    for (char *p = n; *p; p++)
        if ((unsigned char)*p < 0x20 || *p == '\\') *p = '_';
    while (n[0] == '.') memmove(n, n + 1, strlen(n));
    if (!n[0]) strcpy(n, "download");
}

static void chosen(const char *path);

struct zdlc *zdlc_new(const char *suggested, unsigned long total, void *src, void (*stop)(struct zdlc *),
                      void (*release)(struct zdlc *))
{
    int slot = 0;
    while (slot < DLMAX && D[slot])
        slot++;
    if (slot == DLMAX) {
        zweb_info(ZTI_WARN, 0, 0, 0, "At most %d downloads at once", DLMAX);
        return 0;
    }
    struct zdlc *d = calloc(1, sizeof *d);
    char dir[200], name[96];
    if (!d)
        return 0;
    if (folder(dir, sizeof dir) < 0) {
        free(d);
        return 0;
    }
    snprintf(name, sizeof name, "%s", suggested ? suggested : "");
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
    d->src = src;
    d->stop = stop;
    d->release = release;
    d->name = strrchr(d->path, '/') + 1;
    d->total = total;
    D[slot] = d;
    zweb_log("download to %s (%lu bytes said)", d->path, d->total);
    zweb_status("Downloading %s...", d->name);
    if (zweb_set.download_ask) {
        if (asking)                     /* (the kit has one chooser: this one goes into the folder) */
            zweb_info(ZTI_INFO, 0, 0, 0, "%s goes into the downloads folder (another download is being asked about)",
                      d->name);
        else if (zt_choose("Save the download as", dir, d->name, 1, chosen))
            asking = d;
    }
    return d;
}

/* (D110) the file moved to the path chosen: renamed, or copied and removed across disks -> 0, -errno */
static int move_to(struct zdlc *d, const char *to)
{
    if (rename(d->path, to) == 0)
        return 0;
    if (errno != EXDEV)
        return -errno;
    int in = open(d->path, O_RDONLY), out = in >= 0 ? open(to, O_WRONLY | O_CREAT | O_EXCL, 0644) : -1;
    char *b = out >= 0 ? malloc(8192) : 0;
    int e = in < 0 || out < 0 ? -errno : b ? 0 : -ENOMEM;
    ssize_t n;
    while (!e && (n = read(in, b, 8192)) != 0)
        if (n < 0 || write(out, b, (size_t)n) != n) e = -(errno ? errno : ENOSPC);
    free(b);
    if (in >= 0) close(in);
    if (out >= 0 && close(out) < 0 && !e) e = -errno;
    if (e) { if (out >= 0) unlink(to); return e; }
    unlink(d->path);
    return 0;
}

static struct zdlc *alive(struct zdlc *d)
{
    for (int i = 0; i < DLMAX; i++)
        if (D[i] == d) return d;
    return 0;
}

static void chosen(const char *path)
{
    struct zdlc *d = alive(asking);
    asking = 0;
    if (!d)                             /* (it failed meanwhile: said already) */
        return;
    if (!path) {
        zweb_log("download %s: cancelled in the chooser", d->path);
        zweb_status("Download cancelled: %s", d->name);
        if (!d->done && d->stop) d->stop(d);
        zdlc_end(d, 0);
        return;
    }
    if (strcmp(path, d->path)) {
        int e = access(path, F_OK) == 0 ? -EEXIST : move_to(d, path);    /* (never over another file) */
        if (e < 0) {
            zweb_info(ZTI_ERROR, 0, 0, 0, "%s stays in the downloads folder: %s", d->name, strerror(-e));
        } else {
            snprintf(d->path, sizeof d->path, "%s", path);
            d->name = strrchr(d->path, '/') ? strrchr(d->path, '/') + 1 : d->path;
            zweb_log("download moved to %s", d->path);
        }
    }
    if (d->done)
        zdlc_finish(d);
}

void zdlc_end(struct zdlc *d, int keep)
{
    for (int i = 0; i < DLMAX; i++)
        if (D[i] == d) D[i] = 0;
    if (d == asking)
        asking = 0;
    if (d->fd >= 0)
        close(d->fd);
    if (!keep)
        unlink(d->path);
    if (d->release)
        d->release(d);
    free(d);
}

int zdlc_data(struct zdlc *d, const void *data, unsigned size)
{
    for (unsigned off = 0; off < size; ) {
        ssize_t n = write(d->fd, (const char *)data + off, size - off);
        if (n <= 0) {
            int e = n < 0 ? errno : ENOSPC;
            zweb_info(ZTI_ERROR, 0, 0, 0, "The download %s stopped: %s", d->name, strerror(e));
            return -e;
        }
        off += (unsigned)n;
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
    return 0;
}

void zdlc_fail(struct zdlc *d, const char *msg)
{
    zweb_log("download %s failed: %s", d->path, msg ? msg : "?");
    zweb_info(ZTI_ERROR, 0, 0, 0, "The download %s failed: %s", d->name, msg ? msg : "the connection ended");
    zdlc_end(d, 0);
}

static void on_show(struct zt_w *w) { (void)w; zdl_show_folder(); }

void zdlc_finish(struct zdlc *d)
{
    static const char *const b[] = { "Show in Files" };
    if (d == asking) {                  /* (D110: kept until the chooser answers) */
        d->done = 1;
        if (d->fd >= 0) { close(d->fd); d->fd = -1; }
        if (d->release) { d->release(d); d->release = 0; }
        zweb_status("Downloaded %s: choose where to keep it", d->name);
        return;
    }
    zweb_log("download done %s: %lu bytes", d->path, d->got);
    zweb_status("Downloaded %s", d->name);
    char where[256];
    snprintf(where, sizeof where, "%.*s", (int)(d->name - d->path - 1), d->path);
    zweb_info(ZTI_OK, b, 1, on_show, "Saved %s in %s (%lu KB)", d->name, where, (d->got + 1023) / 1024);
    zdlc_end(d, 1);
}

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
            struct zdlc *d = D[i];
            if (!d->done && d->stop) d->stop(d);
            zweb_log("download %s stopped at the end", d->path);
            zdlc_end(d, 0);
        }
}
