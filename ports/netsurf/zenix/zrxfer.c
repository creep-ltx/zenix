/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-remote's files and clipboard (DESIGN D124, docs/d124-remote-full.md sections 4, 5 and 10). Downloads come
 * from the render server in pieces (S_DLBEGIN, S_DLDATA, S_DLEND) and go through zdlcore.c, zenith-web's own download
 * handling (the folder, the names, "Save as", the bar); each piece is written from the receive buffer at once and
 * acknowledged (C_DLACK: the server keeps at most 64 KB unacknowledged), so no file is ever held in memory. A page's
 * file field asks (S_FILEASK): the kit's chooser picks a file, which is sent in 16 KB pieces, one a turn of the main
 * loop (the window stays alive); files dropped on the page from Files go the same way with the drop's place. The
 * clipboard: the page's selection asked (C_CLIP) comes back as S_CLIP and becomes the session's clipboard. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#define ZENIX_LIBC 1
#include "usys.h"
#include "zt.h"
#include "zset.h"
#include "zweb.h"
#include "zrint.h"

#define PIECE 16384
#define UPMAX 16

/* ---- downloads ---- */
struct rdl { unsigned long id; struct zdlc *c; };
static struct rdl *DL[8];

static struct rdl *dl_of(unsigned long id)
{
    for (int i = 0; i < 8; i++)
        if (DL[i] && DL[i]->id == id) return DL[i];
    return 0;
}

static void dl_stop(struct zdlc *c)         /* the chooser's Cancel, the end: the server stops sending */
{
    struct rdl *r = c->src;
    unsigned char b[4];
    put32(b, r->id);
    zr_send(C_DLSTOP, b, 4);
}

static void dl_release(struct zdlc *c)      /* nothing more from the server for it */
{
    struct rdl *r = c->src;
    for (int i = 0; i < 8; i++)
        if (DL[i] == r) DL[i] = 0;
    free(r);
}

static void text_of(const unsigned char *p, int n, int *k, char *out, int room)
{
    int l = *k + 2 <= n ? (int)get16(p + *k) : 0;
    if (*k + 2 + l > n) l = n - *k - 2 > 0 ? n - *k - 2 : 0;
    snprintf(out, (size_t)room, "%.*s", l, (const char *)p + *k + 2);
    *k += 2 + l;
}

/* ---- uploads ---- */
static struct {
    int on;                             /* 1 sending */
    unsigned long id;
    int kind, x, y;
    char *paths;                        /* (a drop's: one a line; a field's: one) */
    char *next;                         /* the next path to send */
    int fd, files;
    unsigned long size, sent;
    unsigned char *buf;
    char name[64];
} U;

static void up_clear(void)
{
    if (U.fd >= 0) close(U.fd);
    free(U.paths);
    free(U.buf);
    memset(&U, 0, sizeof U);
    U.fd = -1;
}

/* the files of a list (one a line): the plain files there are, at most UPMAX -> the count */
static int up_count(const char *l)
{
    int n = 0;
    while (*l && n < UPMAX) {
        const char *e = strchr(l, '\n');
        int len = e ? (int)(e - l) : (int)strlen(l);
        char p[256];
        struct stat st;
        if (len > 0 && len < (int)sizeof p) {
            memcpy(p, l, (size_t)len);
            p[len] = 0;
            if (stat(p, &st) == 0 && S_ISREG(st.st_mode)) n++;
        }
        l += len + (e ? 1 : 0);
    }
    return n;
}

static void up_begin(unsigned long id, int kind, int x, int y, const char *paths)
{
    unsigned char b[10];
    int n = paths ? up_count(paths) : 0;
    put32(b, id);
    b[4] = (unsigned char)kind;
    put16(b + 5, (unsigned)(short)x);
    put16(b + 7, (unsigned)(short)y);
    b[9] = (unsigned char)n;
    zr_send(C_UPBEGIN, b, 10);
    if (!n) {
        if (paths) zweb_info(ZTI_WARN, 0, 0, 0, "Only files can be sent to the page");
        return;
    }
    up_clear();
    U.paths = strdup(paths);
    U.buf = malloc(PIECE);
    if (!U.paths || !U.buf) {
        unsigned char e = 0;
        zr_send(C_UPEND, &e, 1);
        up_clear();
        zweb_info(ZTI_ERROR, 0, 0, 0, "The file could not be sent: %s", strerror(ENOMEM));
        return;
    }
    U.on = 1;
    U.id = id;
    U.kind = kind;
    U.next = U.paths;
    zweb_log("upload: %d files (kind %d)", n, kind);
}

/* the next file of the list opened and announced -> 1, 0 none left */
static int up_next(void)
{
    while (U.next && *U.next && U.files < UPMAX) {
        char *e = strchr(U.next, '\n'), p[256];
        int len = e ? (int)(e - U.next) : (int)strlen(U.next);
        snprintf(p, sizeof p, "%.*s", len, U.next);
        U.next += len + (e ? 1 : 0);
        struct stat st;
        if (len <= 0 || len >= (int)sizeof p || stat(p, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        U.fd = open(p, O_RDONLY);
        if (U.fd < 0) continue;
        U.size = (unsigned long)st.st_size;
        U.sent = 0;
        U.files++;
        const char *base = strrchr(p, '/') ? strrchr(p, '/') + 1 : p;
        snprintf(U.name, sizeof U.name, "%s", base);
        unsigned char h[8];
        put32(h, 0);
        put32(h + 4, U.size);
        zr_send_text(C_UPFILE, (const char *)h, 8, base);
        return 1;
    }
    return 0;
}

void zrx_pump(void)
{
    if (!U.on || !zr_connected) return;
    if (U.fd < 0 && !up_next()) {
        unsigned char e = 1;
        zr_send(C_UPEND, &e, 1);
        zweb_status("Sent %s", U.name);
        zweb_log("upload: done");
        up_clear();
        return;
    }
    int n = (int)read(U.fd, U.buf, PIECE);
    if (n < 0) {
        unsigned char e = 0;
        zweb_info(ZTI_ERROR, 0, 0, 0, "%s could not be read: %s", U.name, strerror(errno));
        zr_send(C_UPEND, &e, 1);
        up_clear();
        return;
    }
    if (n > 0) {
        if (U.sent + (unsigned long)n > U.size) n = (int)(U.size - U.sent);   /* (a file that grew: its size said) */
        zr_send(C_UPDATA, U.buf, n);
        U.sent += (unsigned long)n;
        zweb_status("Sending %s: %lu of %lu KB", U.name, U.sent / 1024, U.size / 1024);
    }
    if (n == 0 || U.sent >= U.size) {
        close(U.fd);
        U.fd = -1;
    }
}

int zrx_busy(void) { return U.on; }

static unsigned long asked;             /* the file field's S_FILEASK id the chooser answers */
static void up_chosen(const char *path)
{
    if (!zr_connected) return;
    up_begin(asked, 1, 0, 0, path);
}

void zrx_drop(int x, int y, const char *paths)
{
    if (U.on) { zweb_info(ZTI_INFO, 0, 0, 0, "A file is being sent: drop again when it is done"); return; }
    up_begin(0, 2, x, y, paths);
}

/* ---- the clipboard ---- */
void zrx_copy(int cut)
{
    unsigned char op = (unsigned char)(cut ? 3 : 1);
    zr_send(C_CLIP, &op, 1);
}

int zrx_paste(char *buf, int room)
{
    char type[16];
    unsigned len = 0;
    int n = dpy_clip_get(type, buf, (unsigned)room - 1, &len);
    if (n <= 0 || strcmp(type, CLIP_TEXT)) return 0;
    buf[n] = 0;
    return n;
}

int zrx_message(int t, const unsigned char *p, int n)
{
    switch (t) {
    case S_DLBEGIN: {
        if (n < 12) return -1;
        unsigned long id = get32(p), hi = get32(p + 4), lo = get32(p + 8);
        char name[128], url[200];
        int k = 12;
        text_of(p, n, &k, name, sizeof name);
        text_of(p, n, &k, url, sizeof url);
        zweb_log("download %lu: %s from %s", id, name, url);
        struct rdl *r = calloc(1, sizeof *r);
        int slot = 0;
        while (slot < 8 && DL[slot]) slot++;
        if (r && slot < 8) {
            r->id = id;
            DL[slot] = r;
            r->c = zdlc_new(name, hi == 0 && lo != 0xFFFFFFFFul ? lo : 0, r, dl_stop, dl_release);
            if (r->c) return 0;
            DL[slot] = 0;               /* (said in the bar by zdlc_new) */
        }
        free(r);
        unsigned char b[4];
        put32(b, id);
        zr_send(C_DLSTOP, b, 4);
        return 0;
    }
    case S_DLDATA: {
        if (n < 4) return -1;
        struct rdl *r = dl_of(get32(p));
        if (!r || r->c->done) return 0;     /* (stopped here: what was on its way is dropped) */
        if (zdlc_data(r->c, p + 4, (unsigned)(n - 4)) < 0) {
            r->c->stop(r->c);
            zdlc_end(r->c, 0);
            return 0;
        }
        unsigned char b[8];
        put32(b, r->id);
        put32(b + 4, r->c->got);
        zr_send(C_DLACK, b, 8);
        return 0;
    }
    case S_DLEND: {
        if (n < 13) return -1;
        struct rdl *r = dl_of(get32(p));
        if (!r) return 0;
        char why[160];
        int k = 13;
        text_of(p, n, &k, why, sizeof why);
        r->c->stop = 0;                 /* (the server has ended it) */
        if (p[4] == 0) {
            unsigned long all = get32(p + 9);
            if (all != r->c->got) zdlc_fail(r->c, "bytes were lost on the way");
            else zdlc_finish(r->c);
        } else
            zdlc_fail(r->c, why[0] ? why : "the render server stopped it");
        return 0;
    }
    case S_FILEASK: {
        if (n < 5) return -1;
        char accept[100];
        int k = 5;
        text_of(p, n, &k, accept, sizeof accept);
        asked = get32(p);
        zweb_log("file field %lu asks (%s)", asked, accept);
        const char *home = getenv("HOME");
        if (U.on || !zt_choose("Choose a file to send", home ? home : "/", "", 0, up_chosen))
            up_begin(asked, 1, 0, 0, 0);    /* (one at a time: answered with nothing) */
        return 0;
    }
    case S_CLIP: {
        int l = n >= 2 ? (int)get16(p) : 0;
        if (l > n - 2) l = n - 2;
        if (l <= 0) { zweb_status("Nothing is selected on the page"); return 0; }
        int r = dpy_clip_set(CLIP_TEXT, p + 2, (unsigned)l);
        if (r < 0) zweb_info(ZTI_ERROR, 0, 0, 0, "The clipboard could not be set: %s", strerror(-r));
        else zweb_status("Copied %d bytes to the clipboard", l);
        zweb_log("clipboard: %d bytes from the page", l);
        return 0;
    }
    }
    return 0;
}

void zrx_end(void)
{
    for (int i = 0; i < 8; i++)
        if (DL[i]) {
            struct zdlc *c = DL[i]->c;
            c->stop = 0;
            zdlc_fail(c, "the connection to the render server ended");
        }
    if (U.on) up_clear();
}
