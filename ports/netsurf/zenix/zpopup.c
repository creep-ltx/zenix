/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-js's new windows and printing (docs/d82-browser.md section 18): the natives runtime.js's window.open()
 * and print() use (Zenix patch 0013).
 *   __ns.openPage(html)       a page a script wrote into window.open('', '_blank') (document.write, close): the HTML
 *                             goes to ~/.cache/zenith-web/window-N.html (N 1 to 8, round), shown in a new tab
 *   __ns.openURL(url)         window.open(url, '_blank'): the address in a new tab
 *   __ns.savePage(title, html)  print(): Zenix has no printing, so the page is saved as ~/Documents/TITLE.html (~ when
 *                             there is no Documents folder; "-1", "-2" ... when the name is taken, never over a file);
 *                             the window's bar says where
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
#include "javascript/quickjs/qjs_private.h"
#include "zweb.h"

#define ZTI_OK_KIND 1                   /* (zt.h's ZTI_OK: the bar's kinds) */
#define ZTI_ERROR_KIND 3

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

/* all of s (n bytes) into the new file path -> 0, -errno (a short write removes the file) */
static int write_new(const char *path, const char *s, size_t n, int excl)
{
    int fd = open(path, O_WRONLY | O_CREAT | (excl ? O_EXCL : O_TRUNC), 0644);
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

static JSValue nat_open_page(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    static int next;
    const char *h = getenv("HOME");
    char path[256], url[270];
    size_t n;
    (void)this_val;
    if (argc < 1 || !h || !*h)
        return JS_FALSE;
    const char *s = JS_ToCStringLen(ctx, &n, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    snprintf(path, sizeof path, "%s/.cache", h);
    mkdir(path, 0755);
    snprintf(path, sizeof path, "%s/.cache/zenith-web", h);
    mkdir(path, 0700);
    next = next % 8 + 1;
    int r = snprintf(path, sizeof path, "%s/.cache/zenith-web/window-%d.html", h, next) < (int)sizeof path ?
            write_new(path, s, n, 0) : -ENAMETOOLONG;
    JS_FreeCString(ctx, s);
    if (r == 0) {
        snprintf(url, sizeof url, "file://%s", path);
        r = open_url_later(url);
    }
    zweb_log("window.open: a written page of %lu bytes -> %s: %s", (unsigned long)n, path, r ? strerror(-r) : "ok");
    if (r)
        zweb_info(ZTI_ERROR_KIND, 0, 0, 0, "The page the script made could not be shown: %s", strerror(-r));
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

static JSValue nat_save_page(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    const char *h = getenv("HOME");
    char dir[200], name[72], path[300];
    struct stat st;
    size_t n;
    (void)this_val;
    if (argc < 2 || !h || !*h)
        return JS_FALSE;
    const char *t = JS_ToCString(ctx, argv[0]);
    if (!t)
        return JS_EXCEPTION;
    zpopup_file_name(t, name, sizeof name);
    JS_FreeCString(ctx, t);
    const char *s = JS_ToCStringLen(ctx, &n, argv[1]);
    if (!s)
        return JS_EXCEPTION;
    int indocs = snprintf(dir, sizeof dir, "%s/Documents", h) < (int)sizeof dir && stat(dir, &st) == 0 &&
                 S_ISDIR(st.st_mode);
    if (!indocs)
        snprintf(dir, sizeof dir, "%s", h);
    int r = -EEXIST;
    for (int k = 0; k < 100 && r == -EEXIST; k++) {
        if (k)
            snprintf(path, sizeof path, "%s/%s-%d.html", dir, name, k);
        else
            snprintf(path, sizeof path, "%s/%s.html", dir, name);
        r = write_new(path, s, n, 1);
    }
    JS_FreeCString(ctx, s);
    const char *leaf = strrchr(path, '/') + 1;
    zweb_log("print: %lu bytes saved as %s: %s", (unsigned long)n, path, r ? strerror(-r) : "ok");
    if (r == 0) {
        zweb_status("No printing here: saved as %s%s", indocs ? "~/Documents/" : "~/", leaf);
        zweb_info(ZTI_OK_KIND, 0, 0, 0, "Zenix cannot print: the page is saved as %s%s",
                  indocs ? "~/Documents/" : "~/", leaf);
    } else
        zweb_info(ZTI_ERROR_KIND, 0, 0, 0, "The page could not be saved for printing: %s", strerror(-r));
    return JS_NewBool(ctx, r == 0);
}

void zpopup_natives(JSContext *ctx, JSValue ns)
{
    JS_SetPropertyStr(ctx, ns, "openPage", JS_NewCFunction(ctx, nat_open_page, "openPage", 1));
    JS_SetPropertyStr(ctx, ns, "openURL", JS_NewCFunction(ctx, nat_open_url, "openURL", 1));
    JS_SetPropertyStr(ctx, ns, "savePage", JS_NewCFunction(ctx, nat_save_page, "savePage", 2));
}
