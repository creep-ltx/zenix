/* SPDX-License-Identifier: GPL-2.0-only */
/* The JavaScript part's localStorage (docs/d82-browser.md section 14; Zenix patch 0048): a file a site,
 * ~/.config/zenith-web/storage/local-SCHEME-HOST-PORT.json (the folder 0700, the files 0600), at most STORE_MAX bytes.
 * The name is made here from the page's own origin: a script gives no part of it. A page from the disk has
 * local-file.json; a page without an origin keeps nothing. The natives runtime.js uses:
 *   __ns.storageLoad()      the file's text, or null
 *   __ns.storageSave(text)  the file written whole through FILE.new and a rename -> done
 *   __ns.storageSize(text)  the bytes the text takes in the file as JSON
 * With the setting `cookies session` and at Clear cookies the files go with the cookies (zstore.c). */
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
#include "javascript/quickjs/qjs_private.h"
#include "zweb.h"

#define STORE_MAX (512u << 10)          /* (runtime.js's STORE_MAX too) */

/* the page's file -> 0, -1 none */
static int store_path(JSContext *ctx, char *out, size_t room)
{
    struct nsurl *u;
    char dir[200], *o = qjs_page_origin(ctx, &u);
    int r = -1;
    if (o && zstore_path("storage", dir, sizeof dir) == 0) {
        char *h = strstr(o, "://"), *p = h ? strrchr(h + 3, ':') : 0;
        mkdir(dir, 0700);
        if (h) {
            *h = 0;
            if (p && !strchr(p, ']'))   /* (always a port: "a-80" is a host too) */
                *p++ = 0;
            else
                p = !strcmp(o, "https") ? "443" : "80";
            for (char *c = h += 3; *c; c++)
                if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '.' || *c == '-'))
                    *c = '_';
            r = snprintf(out, room, "%s/local-%s-%s-%s.json", dir, o, h, p) < (int)room ? 0 : -1;
        } else if (u && !strncmp(nsurl_access(u), "file:", 5))
            r = snprintf(out, room, "%s/local-file.json", dir) < (int)room ? 0 : -1;
    }
    free(o);
    return r;
}

static JSValue nat_load(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    char path[400];
    struct stat st;
    JSValue v = JS_NULL;
    (void)this_val, (void)argc, (void)argv;
    FILE *f = store_path(ctx, path, sizeof path) == 0 ? fopen(path, "rb") : 0;
    if (!f)
        return v;
    size_t n = fstat(fileno(f), &st) == 0 && st.st_size > 0 && st.st_size <= (off_t)STORE_MAX ? (size_t)st.st_size : 0;
    char *b = n ? malloc(n) : 0;
    if (b && fread(b, 1, n, f) == n)
        v = JS_NewStringLen(ctx, b, n);
    fclose(f);
    free(b);
    return v;
}

static JSValue nat_save(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    char path[400], tmp[408];
    size_t n;
    int r = 0;
    (void)this_val;
    if (argc < 1 || store_path(ctx, path, sizeof path) < 0)
        return JS_FALSE;
    const char *s = JS_ToCStringLen(ctx, &n, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    if (n > STORE_MAX)
        r = -EFBIG;
    else if (n <= 2)                    /* ("{}": nothing kept) */
        unlink(path);
    else {
        snprintf(tmp, sizeof tmp, "%s.new", path);
        unlink(tmp);
        int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL, 0600);
        FILE *f = fd < 0 ? 0 : fdopen(fd, "wb");
        errno = f ? 0 : errno;
        int ok = f && fwrite(s, 1, n, f) == n;
        if ((f && fclose(f) != 0) || !ok)
            r = errno ? -errno : -ENOSPC;
        if (!r && rename(tmp, path) < 0)
            r = -errno;
        if (r)
            unlink(tmp);
    }
    JS_FreeCString(ctx, s);
    zweb_log("localStorage: %lu bytes -> %s: %s", (unsigned long)n, strrchr(path, '/') + 1, r ? strerror(-r) : "ok");
    return JS_NewBool(ctx, r == 0);
}

static JSValue nat_size(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    size_t n, k;
    (void)this_val;
    const char *s = argc < 1 ? 0 : JS_ToCStringLen(ctx, &n, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    k = n;
    for (const unsigned char *p = (const unsigned char *)s, *e = p + n; p < e; p++)
        if (*p == '"' || *p == '\\' || (*p >= 8 && *p <= 13 && *p != 11))
            k++;
        else if (*p < 32)
            k += 5;                     /* (\u001f) */
        else if (*p == 0xED && p[1] >= 0xA0)
            k += 3;                     /* (half a surrogate pair: \ud800) */
    JS_FreeCString(ctx, s);
    return JS_NewInt64(ctx, (int64_t)k);
}

void zjsstore_natives(JSContext *ctx, JSValue ns);
void zjsstore_natives(JSContext *ctx, JSValue ns)
{
    JS_SetPropertyStr(ctx, ns, "storageLoad", JS_NewCFunction(ctx, nat_load, "storageLoad", 0));
    JS_SetPropertyStr(ctx, ns, "storageSave", JS_NewCFunction(ctx, nat_save, "storageSave", 1));
    JS_SetPropertyStr(ctx, ns, "storageSize", JS_NewCFunction(ctx, nat_size, "storageSize", 1));
}
