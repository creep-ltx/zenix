/* SPDX-License-Identifier: GPL-2.0-only */
/* The JavaScript part's new windows and printing (docs/d82-browser.md section 18): the natives runtime.js's
 * window.open() and print() use (Zenix patches 0013, 0049).
 *   __ns.openPage(html)       a page a script wrote into window.open('', '_blank') (document.write, close): the HTML
 *                             goes to ~/.cache/zenith-web/window-1.html .. -8.html (0600, round, removed at the end),
 *                             shown in a new tab as window:N by the small fetcher below, with the origin and the base
 *                             address of the page whose script wrote it (html_opener_hook), not as a file: page
 *   __ns.openURL(url)         window.open(url, '_blank'): the address in a new tab
 *   __ns.savePage(title, html)  print(): Zenix has no printing, so the bar asks whether to save the page as
 *                             ~/Documents/TITLE.html (~ when there is no Documents folder; "-1", "-2" ... when the
 *                             name is taken, never over a file); once for each key or click of the user's
 * The tab is opened from the scheduler, after the script has returned (a new browser window is not made from inside a
 * running script). */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <quickjs/quickjs.h>
#include "utils/errors.h"
#include "utils/nsurl.h"
#include "netsurf/content_type.h"
#include "content/fetch.h"
#include "content/fetchers.h"
#include "html/html.h"
#include "javascript/quickjs/qjs_private.h"
#include "zweb.h"
#include "zt.h"

static void open_later(void *p)
{
    zweb_open(p, 1);
    free(p);
}

static int open_url_later(const char *url)
{
    if (!zweb_set.popups) {             /* (D110: the setting "popups no": the bar offers it instead) */
        zweb_offer_tab(url);
        return 0;
    }
    char *u = strdup(url);
    if (!u || zweb_schedule(0, open_later, u) != NSERROR_OK) {
        free(u);
        return -ENOMEM;
    }
    return 0;
}

/* all of s (n bytes) into the new file path -> 0, -errno (-EEXIST: there; a short write removes the file) */
static int write_new(const char *path, const char *s, size_t n, int mode)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, mode);
    if (fd < 0)
        return -errno;
    while (n) {
        ssize_t w = write(fd, s, n);
        if (w <= 0) {
            int e = w < 0 ? errno : ENOSPC;
            close(fd);
            unlink(path);
            return -e;
        }
        s += w;
        n -= (size_t)w;
    }
    if (close(fd) < 0) {
        int e = errno;
        unlink(path);
        return -e;
    }
    return 0;
}

/* ---- the pages scripts wrote: window:N ---- */
#define NWIN 8
static struct { unsigned n; struct nsurl *opener; } W[NWIN];
static unsigned nwin;

static int win_path(unsigned slot, char *out, size_t room)
{
    const char *h = getenv("HOME");
    return h && *h && snprintf(out, room, "%s/.cache/zenith-web/window-%u.html", h, slot + 1) < (int)room ? 0 : -ENOENT;
}
/* the slot of window:N while its page is kept, -1 */
static int win_slot(struct nsurl *u)
{
    const char *a = nsurl_access(u);
    unsigned n = !strncmp(a, "window:", 7) ? (unsigned)strtoul(a + 7, 0, 10) : 0;
    return n && W[(n - 1) % NWIN].n == n ? (int)((n - 1) % NWIN) : -1;
}
static struct nsurl *opener(struct nsurl *u)
{
    int s = win_slot(u);
    return s < 0 ? 0 : W[s].opener;
}

struct wf { struct fetch *parent; struct nsurl *url; bool aborted, locked; struct wf *next; };
static struct wf *ring;
static bool wf_init(lwc_string *s) { (void)s; return true; }
static bool wf_ok(const struct nsurl *u) { (void)u; return true; }
static void *wf_setup(struct fetch *parent, struct nsurl *url, bool only_2xx, bool downgrade, const char *post,
                      const struct fetch_multipart_data *mp, const char **headers)
{
    (void)only_2xx, (void)downgrade, (void)post, (void)mp, (void)headers;
    struct wf *f = calloc(1, sizeof *f);
    if (!f)
        return 0;
    f->parent = parent;
    f->url = nsurl_ref(url);
    f->next = ring;
    return ring = f;
}
static bool wf_start(void *v) { (void)v; return true; }
static void wf_abort(void *v) { ((struct wf *)v)->aborted = true; }
static void wf_free(void *v)
{
    struct wf *f = v;
    for (struct wf **pp = &ring; *pp; pp = &(*pp)->next)
        if (*pp == f) { *pp = f->next; break; }
    nsurl_unref(f->url);
    free(f);
}
static void wf_send(struct wf *f, fetch_msg_type type, const char *d, size_t n)
{
    if (f->aborted)
        return;
    fetch_msg m;
    m.type = type;
    m.data.header_or_data.buf = (const uint8_t *)d;
    m.data.header_or_data.len = n;
    if (type == FETCH_ERROR)
        m.data.error = d;
    f->locked = true;
    fetch_send_callback(&m, f->parent);
    f->locked = false;
}
static void wf_poll(lwc_string *scheme)
{
    static const char type[] = "Content-Type: text/html; charset=utf-8";
    char b[1024];
    (void)scheme;
    for (struct wf *f = ring; f; f = ring) {
        while (f && f->locked)
            f = f->next;
        if (!f)
            return;
        int s = win_slot(f->url);
        FILE *in = s >= 0 && win_path((unsigned)s, b, sizeof b) == 0 ? fopen(b, "rb") : 0;
        if (in) {
            fetch_set_http_code(f->parent, 200);
            wf_send(f, FETCH_HEADER, type, sizeof type - 1);
            for (size_t n; !f->aborted && (n = fread(b, 1, sizeof b, in)) > 0; )
                wf_send(f, FETCH_DATA, b, n);
            fclose(in);
            wf_send(f, FETCH_FINISHED, 0, 0);
        } else
            wf_send(f, FETCH_ERROR, "the page a script wrote is no longer kept", 0);
        fetch_remove_from_queues(f->parent);
        fetch_free(f->parent);
    }
}
static void wf_finalise(lwc_string *s)
{
    char path[256];
    (void)s;
    for (unsigned i = 0; i < NWIN; i++)
        if (W[i].n) {
            if (win_path(i, path, sizeof path) == 0)
                unlink(path);
            nsurl_unref(W[i].opener);
            W[i].n = 0;
        }
}

static JSValue nat_open_page(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    const char *h = getenv("HOME");
    char path[256], url[24];
    size_t n;
    unsigned s = nwin % NWIN;
    struct nsurl *u;
    (void)this_val;
    if (argc < 1 || !h || !*h)
        return JS_FALSE;
    const char *t = JS_ToCStringLen(ctx, &n, argv[0]);
    if (!t)
        return JS_EXCEPTION;
    snprintf(path, sizeof path, "%s/.cache", h);
    mkdir(path, 0755);
    snprintf(path, sizeof path, "%s/.cache/zenith-web", h);
    mkdir(path, 0700);
    free(qjs_page_origin(ctx, &u));     /* (its address only) */
    int r = !u ? -EINVAL : win_path(s, path, sizeof path);
    if (r == 0) {
        if (W[s].n)
            nsurl_unref(W[s].opener);
        W[s].n = 0;
        unlink(path);
        r = write_new(path, t, n, 0600);
    }
    JS_FreeCString(ctx, t);
    if (r == 0) {
        W[s].n = ++nwin;
        W[s].opener = nsurl_ref(u);
        snprintf(url, sizeof url, "window:%u", nwin);
        r = open_url_later(url);
    }
    zweb_log("window.open: a written page of %lu bytes -> window:%u: %s", (unsigned long)n, nwin, r ? strerror(-r) : "ok");
    if (r)
        zweb_info(ZTI_ERROR, 0, 0, 0, "The page the script made could not be shown: %s", strerror(-r));
    return JS_NewBool(ctx, r == 0);
}

static JSValue nat_open_url(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 1)
        return JS_FALSE;
    const char *s = JS_ToCString(ctx, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    int r = open_url_later(s);
    zweb_log("window.open: %s in a new tab", s);
    JS_FreeCString(ctx, s);
    return JS_NewBool(ctx, r == 0);
}

/* the page's title as a file name (at most 60 bytes): letters, digits, '.' and '_' kept, and letters past ASCII as
 * whole UTF-8 sequences; anything else one '-'; no leading '.' or '-'; "page" when nothing is left */
void zpopup_file_name(const char *title, char *out, size_t room)
{
    size_t o = 0, max = room - 1 < 60 ? room - 1 : 60;
    const unsigned char *p = (const unsigned char *)title;
    while (*p) {
        unsigned char c = *p;
        size_t k = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
        size_t j = 1;
        while (j < k && (p[j] & 0xC0) == 0x80)
            j++;
        if (k > 1 && j == k) {          /* a whole sequence */
            if (o + k > max)
                break;
            memcpy(out + o, p, k);
            o += k;
            p += k;
            continue;
        }
        p += k > 1 ? j : 1;
        int keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.';
        if (keep && o < max && (o || c != '.'))
            out[o++] = (char)c;
        else if (!keep && o && out[o - 1] != '-' && o < max)
            out[o++] = '-';
        else if (o >= max)
            break;
    }
    while (o && (out[o - 1] == '-' || out[o - 1] == '.'))
        o--;
    out[o] = 0;
    if (!o)
        snprintf(out, room, "page");
}

/* ---- print(): asked, then saved ---- */
static struct { char *html, name[72]; size_t n; } Q;    /* the page the bar asks about */

/* the k-th name of the page to save -> the folder as it is said */
static const char *save_path(unsigned k, char *out, size_t room)
{
    const char *h = getenv("HOME");
    struct stat st;
    char no[12] = "";
    int docs = snprintf(out, room, "%s/Documents", h) < (int)room && stat(out, &st) == 0 && S_ISDIR(st.st_mode);
    if (k)
        snprintf(no, sizeof no, "-%u", k);
    if (snprintf(out, room, "%s%s/%s%s.html", h, docs ? "/Documents" : "", Q.name, no) >= (int)room)
        *out = 0;                       /* (no file has that name) */
    return docs ? "~/Documents/" : "~/";
}

static void save_answer(struct zt_w *w)
{
    char path[300];
    const char *in = "";
    int r = -EEXIST;
    if (w->value == 0 && Q.html) {
        for (unsigned k = 0; k < 100 && r == -EEXIST; k++) {
            in = save_path(k, path, sizeof path);
            r = write_new(path, Q.html, Q.n, 0644);
        }
        const char *leaf = strrchr(path, '/');
        leaf = leaf ? leaf + 1 : path;
        zweb_log("print: %lu bytes saved as %s: %s", (unsigned long)Q.n, path, r ? strerror(-r) : "ok");
        if (r == 0)
            zweb_info(ZTI_OK, 0, 0, 0, "The page is saved as %s%s", in, leaf);
        else
            zweb_info(ZTI_ERROR, 0, 0, 0, "The page could not be saved: %s", strerror(-r));
    }
    free(Q.html);
    Q.html = 0;
}

static JSValue nat_save_page(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    static const char *const b[] = { "Save", "No" };
    static unsigned asked;              /* (zweb_acts then: one question for a key or a click) */
    const char *h = getenv("HOME");
    char path[300], *o;
    struct nsurl *u;
    struct stat st;
    size_t n;
    (void)this_val;
    if (argc < 2 || !h || !*h)
        return JS_FALSE;
    if (asked == zweb_acts) {
        zweb_log("print: asked already, nothing pressed or clicked since");
        return JS_FALSE;
    }
    const char *t = JS_ToCString(ctx, argv[0]);
    if (!t)
        return JS_EXCEPTION;
    const char *s = JS_ToCStringLen(ctx, &n, argv[1]);
    if (!s) {
        JS_FreeCString(ctx, t);
        return JS_EXCEPTION;
    }
    asked = zweb_acts;
    free(Q.html);
    if ((Q.html = malloc(n + 1)) != 0)
        memcpy(Q.html, s, Q.n = n);
    zpopup_file_name(t, Q.name, sizeof Q.name);
    JS_FreeCString(ctx, t);
    JS_FreeCString(ctx, s);
    if (!Q.html) {
        zweb_info(ZTI_ERROR, 0, 0, 0, "The page could not be saved for printing: %s", strerror(ENOMEM));
        return JS_FALSE;
    }
    unsigned k = 0;
    const char *in = save_path(0, path, sizeof path);
    while (k < 99 && stat(path, &st) == 0)
        in = save_path(++k, path, sizeof path);
    o = qjs_page_origin(ctx, &u);
    const char *who = o ? strstr(o, "://") : 0, *leaf = strrchr(path, '/');
    zweb_info(ZTI_INFO, b, 2, save_answer, "No printing here: save %.40s%s page as %s%s?",
              who ? who + 3 : "the", who ? "'s" : "", in, leaf ? leaf + 1 : path);
    free(o);
    return JS_TRUE;
}

void zpopup_natives(JSContext *ctx, JSValue ns)
{
    static bool on;
    if (!on) {                          /* (the first page with scripts) */
        const struct fetcher_operation_table ops = {
            .initialise = wf_init, .acceptable = wf_ok, .setup = wf_setup, .start = wf_start, .abort = wf_abort,
            .free = wf_free, .poll = wf_poll, .finalise = wf_finalise,
        };
        lwc_string *w;
        on = true;
        if (lwc_intern_string("window", 6, &w) == lwc_error_ok && fetcher_add(w, &ops) == NSERROR_OK)
            html_opener_hook = opener;
    }
    JS_SetPropertyStr(ctx, ns, "openPage", JS_NewCFunction(ctx, nat_open_page, "openPage", 1));
    JS_SetPropertyStr(ctx, ns, "openURL", JS_NewCFunction(ctx, nat_open_url, "openURL", 1));
    JS_SetPropertyStr(ctx, ns, "savePage", JS_NewCFunction(ctx, nat_save_page, "savePage", 2));
}
