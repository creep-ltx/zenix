/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's own files in ~/.config/zenith-web/ (docs/d82-browser.md section 12) and the list window:
 *  - bookmarks: one "URL<Tab>title" line each, in the order added (rewritten whole when one is added or removed);
 *  - history: "TIME<Tab>URL<Tab>title" lines, the newest last, one appended a visit; at most HMAX kept (the file
 *    rewritten at the start when it holds more); the newest first in the list, and the address field's completion;
 *  - cookies: NetSurf's own format (urldb_load_cookies, urldb_save_cookies), the file mode 600 before it is written.
 * The list window shows the bookmarks or the history in a table (title, address): Return or a double click opens
 * the row, Del removes a bookmark, Esc closes the window. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <zenix.h>
#include "zt.h"
#include "keys.h"

#include "utils/errors.h"
#ifndef ZWEB_REMOTE                     /* (D119: zenith-web-remote keeps the bookmarks and the history, no cookies: the
                                         * render server's Firefox holds those) */
#include "netsurf/url_db.h"
#include "content/urldb.h"
#include "netsurf/cookie_db.h"
#endif
#include "zweb.h"

#define BMAX 500
#define HMAX 500
#define LINEMAX 2048

struct ent { char *url, *title; long t; };
static struct ent *B, *H;               /* (grown as needed: an empty history costs nothing) */
static int nb, nh, capb, caph;

static int room(struct ent **a, int *cap, int n)    /* room for entry n -> 0, -ENOMEM */
{
    if (n < *cap)
        return 0;
    int nc = *cap ? *cap * 2 : 16;
    struct ent *na = realloc(*a, sizeof **a * (size_t)nc);
    if (!na)
        return -ENOMEM;
    *a = na;
    *cap = nc;
    return 0;
}

int zstore_path(const char *leaf, char *out, int room)
{
    const char *h = getenv("HOME");
    if (!h || !*h)
        return -ENOENT;
    if (snprintf(out, (size_t)room, "%s/.config", h) >= room)
        return -ENAMETOOLONG;
    mkdir(out, 0755);
    if (snprintf(out, (size_t)room, "%s/.config/zenith-web", h) >= room)
        return -ENAMETOOLONG;
    mkdir(out, 0700);
    if (snprintf(out, (size_t)room, "%s/.config/zenith-web/%s", h, leaf) >= room)
        return -ENAMETOOLONG;
    return 0;
}

static void ent_free(struct ent *e)
{
    free(e->url);                       /* (the title shares the url's block) */
    e->url = e->title = 0;
}
static int ent_set(struct ent *e, const char *url, const char *title, long t)
{
    size_t u = strlen(url), n = title ? strlen(title) : 0;
    char *b = malloc(u + n + 2);
    if (!b)
        return -ENOMEM;
    memcpy(b, url, u + 1);
    memcpy(b + u + 1, title ? title : "", n + 1);
    for (char *p = b + u + 1; *p; p++)  /* (a title is one line of the file) */
        if (*p == '\t' || *p == '\n' || *p == '\r') *p = ' ';
    e->url = b;
    e->title = b + u + 1;
    e->t = t;
    return 0;
}

#ifndef ZWEB_REMOTE
/* the sites' localStorage (zjsstore.c's files) removed: kept and cleared as the cookies are */
static void storage_clear(void)
{
    char path[400];
    if (zstore_path("storage", path, sizeof path - 260) < 0)
        return;
    DIR *d = opendir(path);
    size_t n = strlen(path);
    int k = 0;
    for (struct dirent *e; d && (e = readdir(d)) != 0; )
        if (e->d_name[0] != '.' && snprintf(path + n, sizeof path - n, "/%s", e->d_name) < (int)(sizeof path - n) &&
            unlink(path) == 0)
            k++;
    if (d) closedir(d);
    if (k) zweb_log("localStorage of %d sites removed", k);
}
#endif

/* the lines of a file -> how many read into e (at most max: the newest when keep_last) */
static int read_file(const char *leaf, struct ent **ep, int *cap, int max, int timed, int *total)
{
    char path[256], *line = malloc(LINEMAX);
    int n = 0;
    *total = 0;
    if (!line || zstore_path(leaf, path, sizeof path) < 0) {
        free(line);
        return 0;
    }
    FILE *f = fopen(path, "r");
    if (!f) {
        free(line);
        return 0;
    }
    while (fgets(line, LINEMAX, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0] || line[0] == '#')
            continue;
        char *p = line, *url, *title;
        long t = 0;
        if (timed) {
            t = strtol(p, &p, 10);
            if (*p != '\t')
                continue;
            p++;
        }
        url = p;
        title = strchr(p, '\t');
        if (title)
            *title++ = 0;
        if (!*url)
            continue;
        (*total)++;
        struct ent *e = *ep;
        if (n == max) {                 /* (full: the oldest goes) */
            ent_free(&e[0]);
            memmove(&e[0], &e[1], sizeof e[0] * (size_t)(max - 1));
            n--;
        }
        if (room(ep, cap, n) < 0)
            break;
        e = *ep;
        if (ent_set(&e[n], url, title, t) == 0)
            n++;
    }
    fclose(f);
    free(line);
    return n;
}

static int write_file(const char *leaf, const struct ent *e, int n, int timed)
{
    char path[256], tmp[264];
    int r = zstore_path(leaf, path, sizeof path);
    if (r < 0)
        return r;
    snprintf(tmp, sizeof tmp, "%s.new", path);
    FILE *f = fopen(tmp, "w");
    if (!f)
        return -errno;
    for (int i = 0; i < n; i++) {
        if (timed)
            fprintf(f, "%ld\t", e[i].t);
        fprintf(f, "%s\t%s\n", e[i].url, e[i].title);
    }
    if (fclose(f) != 0 || rename(tmp, path) != 0) {
        r = -errno;
        unlink(tmp);
        return r;
    }
    return 0;
}

void zstore_load(int handed)
{
    int tb, th;
    char path[256];
    nb = read_file("bookmarks", &B, &capb, BMAX, 0, &tb);
    nh = read_file("history", &H, &caph, HMAX, 1, &th);
    if (th > HMAX + HMAX / 4)           /* the file trimmed to what is kept */
        write_file("history", H, nh, 1);
#ifndef ZWEB_REMOTE
    if (zstore_path("cookies", path, sizeof path) == 0 && access(path, R_OK) == 0) {
        if (zweb_set.cookies_session && !handed)
            unlink(path), storage_clear();  /* (D110: kept until the browser closes; left by an end that failed) */
        else
            urldb_load_cookies(path);
    }
#else
    (void)path;
    (void)handed;
#endif
    zweb_log("store: %d bookmarks, %d pages in the history", nb, nh);
}

#ifndef ZWEB_REMOTE
void zstore_save_cookies(int ending)
{
    char path[256];
    if (zstore_path("cookies", path, sizeof path) < 0)
        return;
    if (ending && zweb_set.cookies_session) {   /* (D110: "until the browser closes"; a hand-over still keeps them) */
        unlink(path);
        storage_clear();
        zweb_log("cookies not kept (the setting)");
        return;
    }
    int fd = open(path, O_WRONLY | O_CREAT, 0600);  /* (made 600 before a cookie is written into it) */
    if (fd >= 0)
        close(fd);
    chmod(path, 0600);
    urldb_save_cookies(path);
    zweb_log("cookies saved");
}
#endif

/* (D110) the options window's Clear buttons: the history (the file and the list) and every cookie */
void zstore_clear_history(void)
{
    while (nh)
        ent_free(&H[--nh]);
    write_file("history", H, 0, 1);
    zweb_log("history cleared");
}
#ifndef ZWEB_REMOTE
struct ck { char *domain, *path, *name; };
static struct ck *cks;
static int ncks, capcks;
static bool ck_take(const struct cookie_data *c)
{
    if (ncks == capcks) {
        int nc = capcks ? capcks * 2 : 32;
        struct ck *n = realloc(cks, sizeof *cks * (size_t)nc);
        if (!n) return false;
        cks = n;
        capcks = nc;
    }
    cks[ncks].domain = strdup(c->domain ? c->domain : "");
    cks[ncks].path = strdup(c->path ? c->path : "/");
    cks[ncks].name = strdup(c->name ? c->name : "");
    ncks++;
    return true;
}
void zstore_clear_cookies(void)
{
    ncks = 0;
    urldb_iterate_cookies(ck_take);     /* (collected first: none is removed while the list is walked) */
    int n = ncks;
    for (int i = 0; i < ncks; i++) {
        if (cks[i].domain && cks[i].path && cks[i].name)
            urldb_delete_cookie(cks[i].domain, cks[i].path, cks[i].name);
        free(cks[i].domain);
        free(cks[i].path);
        free(cks[i].name);
    }
    free(cks);
    cks = 0;
    ncks = capcks = 0;
    char path[256];
    if (zstore_path("cookies", path, sizeof path) == 0)
        unlink(path);
    storage_clear();
    zweb_log("cookies cleared (%d)", n);
}
#endif

/* (D110) a login form sent with GET puts its password into the address: that address stays out of the history */
static char hidden[1024];
void zstore_hide_next(const char *action)
{
    snprintf(hidden, sizeof hidden, "%s", action ? action : "");
    char *q = strchr(hidden, '?');      /* (the form's own query is replaced by its fields) */
    if (q) *q = 0;
}
void zstore_visit(const char *url, const char *title)
{
    size_t hl = strlen(hidden);
    if (hl && !strncmp(url, hidden, hl) && url[hl] == '?') {
        zweb_log("history: a login's address left out");
        return;
    }
    if (nh && !strcmp(H[nh - 1].url, url) && !strcmp(H[nh - 1].title, title))
        return;                         /* (a reload) */
    if (nh == HMAX) {
        ent_free(&H[0]);
        memmove(&H[0], &H[1], sizeof H[0] * (HMAX - 1));
        nh--;
    }
    if (room(&H, &caph, nh) < 0 || ent_set(&H[nh], url, title, (long)time(0)) < 0)
        return;
    nh++;
    char path[256];
    if (zstore_path("history", path, sizeof path) < 0)
        return;
    FILE *f = fopen(path, "a");
    if (f) {
        fprintf(f, "%ld\t%s\t%s\n", H[nh - 1].t, H[nh - 1].url, H[nh - 1].title);
        fclose(f);
    }
}

void zstore_title(const char *url, const char *title)
{
    if (nh && !strcmp(H[nh - 1].url, url) && !H[nh - 1].title[0] && title[0]) {
        struct ent e;
        if (ent_set(&e, url, title, H[nh - 1].t) == 0) {
            ent_free(&H[nh - 1]);
            H[nh - 1] = e;
        }
    }
}

int zstore_bookmark_add(const char *url, const char *title)
{
    for (int i = 0; i < nb; i++)
        if (!strcmp(B[i].url, url))
            return 0;
    if (nb == BMAX)
        return -ENOSPC;
    int r = room(&B, &capb, nb);
    if (r == 0)
        r = ent_set(&B[nb], url, title, 0);
    if (r < 0)
        return r;
    nb++;
    r = write_file("bookmarks", B, nb, 0);
    zweb_log("bookmark %s: %s", url, r < 0 ? strerror(-r) : "saved");
    return r < 0 ? r : 1;
}

/* an address without its scheme and "www." */
static const char *bare(const char *u)
{
    const char *p = strstr(u, "://");
    p = p ? p + 3 : u;
    if (!strncasecmp(p, "www.", 4))
        p += 4;
    return p;
}

const char *zstore_complete(const char *typed)
{
    const char *t = bare(typed);
    size_t n = strlen(t);
    if (!n)
        return 0;
    for (int i = nh - 1; i >= 0; i--) {
        const char *b = bare(H[i].url);
        if (!strncasecmp(b, t, n) && b[n])
            return H[i].url;
    }
    for (int i = nb - 1; i >= 0; i--) {
        const char *b = bare(B[i].url);
        if (!strncasecmp(b, t, n) && b[n])
            return B[i].url;
    }
    return 0;
}

/* ---- the list window ---- */
static struct zt_win *L;
static struct zt_w *table, *b_rm;
static int which;                       /* 0 bookmarks, 1 history */
static const struct zt_col cols[2] = { { "Title", 0, ZTC_NOSORT }, { "Address", 0, ZTC_NOSORT } };

static struct ent *row(int r)
{
    if (r < 0) return 0;
    if (which == 0) return r < nb ? &B[r] : 0;
    return r < nh ? &H[nh - 1 - r] : 0;
}
static const char *cell(struct zt_w *w, int r, int c)
{
    (void)w;
    struct ent *e = row(r);
    return !e ? 0 : c == 0 ? (e->title[0] ? e->title : e->url) : e->url;
}
static void list_close(void)
{
    if (L) {
        zt_close(L);
        L = 0;
    }
}
static void on_lclose(struct zt_win *z) { (void)z; L = 0; zt_close(z); }
static void open_row(int tab)
{
    struct ent *e = row(table->value);
    if (!e) return;
    char *u = strdup(e->url);
    list_close();
    if (u) {
        zweb_log("open %s from the %s", u, which ? "history" : "bookmarks");
        zweb_open(u, tab);
        free(u);
    }
}
static void on_open(struct zt_w *w) { (void)w; open_row(0); }
static void on_tab(struct zt_w *w) { (void)w; open_row(1); }
static void on_remove(struct zt_w *w)
{
    (void)w;
    int r = table->value;
    if (which != 0 || r < 0 || r >= nb)
        return;
    ent_free(&B[r]);
    memmove(&B[r], &B[r + 1], sizeof B[0] * (size_t)(nb - r - 1));
    nb--;
    int e = write_file("bookmarks", B, nb, 0);
    zweb_log("bookmark removed: %s", e < 0 ? strerror(-e) : "saved");
    zt_setcount(table, nb);
    if (table->value >= nb) zt_set(table, nb - 1);
}
static void on_cancel(struct zt_w *w) { (void)w; list_close(); }

void zstore_list(int w)
{
    list_close();
    which = w;
    struct zt_w *root = zt_vbox();
    table = zt_add(root, zt_table(cols, 2, which ? nh : nb, cell, on_open));
    table->flags |= ZWF_GROW | ZWF_FILL;
    table->sw = (short)zt_px(130);
    table->sh = (short)zt_px(60);
    struct zt_w *h = zt_add(root, zt_hbox());
    h->flags |= ZWF_FILL;
    zt_add(h, zt_button("Open", on_open))->flags |= ZWF_DEFAULT;
    zt_add(h, zt_button("Open in a new tab", on_tab));
    b_rm = 0;
    if (!which)
        b_rm = zt_add(h, zt_button("Remove", on_remove));
    zt_add(h, zt_space());
    zt_add(h, zt_button("Close", on_cancel));
    L = zt_window(which ? "History" : "Bookmarks", root, 0, 0);
    if (!L) {
        zweb_info(ZTI_ERROR, 0, 0, 0, "No window for the %s: %s", which ? "history" : "bookmarks", zwhy("no memory"));
        return;
    }
    L->close = on_lclose;
    L->focus = table;
    if ((which ? nh : nb) > 0)
        zt_set(table, 0);
    zweb_log("list %s: %d rows, window %dx%d, table %d %d", which ? "history" : "bookmarks", which ? nh : nb, L->w, L->h,
             table->x, table->y);
}

int zstore_key(const struct dpyev *e)
{
    if (!L || e->type != EV_KEY || (e->code & 0x80) || e->win != L->id)
        return 0;
    int k = keys_code(e);
    if (k == 27) { list_close(); return 1; }
    if (k == 127 && which == 0) { on_remove(0); return 1; }
    return 0;
}
