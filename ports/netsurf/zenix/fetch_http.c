/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's fetcher for http: and https: (DESIGN D82, docs/d82-browser.md section 6), registered where upstream
 * registers curl's (zenix/override/content/fetchers/curl.h). The socket through the one connect helper
 * (zconnect_begin/zconnect_end: one time limit), TLS through the one TLS path (/lib/tls/tlspipe: the socket its
 * descriptor 2, the plain text through two pipes, its first line "ok" or "error KIND: TEXT"), the response through
 * the HTTP core's parser (net/http/http.c: the status, Content-Length, chunked bodies). Every header line goes to
 * NetSurf as curl's fetcher sends it; 304, 3xx with a Location, 401 and non-2xx (when only 2xx is wanted) are reported
 * as curl's reports them. Step 2 (section 12): the header lines are held until the head is complete and then sent,
 * so that a body in gzip or deflate (Accept-Encoding) is inflated as it comes through the kit's tinfl_decompress and
 * its Content-Encoding and Content-Length are not passed on; NetSurf's urldb's login for the address goes out as
 * Basic auth (curl's fetcher's way). A finished connection is kept for the next request to the same server (at most POOLMAX,
 * for IDLE_KEEP seconds): on a 68020 a TLS handshake takes up to a minute, so a site's pictures and CSS must not pay
 * one each. Nothing here blocks: every descriptor is polled with no wait from NetSurf's fetch poll. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#define ZENIX_LIBC 1                    /* (the system calls of user/usys.h over the C library's headers) */
#include "usys.h"
#ifndef POLLRDBAND
#define POLLRDBAND 0x0080
#endif
#include <sys/socket.h>
#include "http.h"

#include "utils/errors.h"
#include "utils/nsurl.h"
#include "utils/corestrings.h"
#include "utils/useragent.h"
#include "utils/messages.h"
#include "content/fetch.h"
#include "content/fetchers.h"
#include "content/urldb.h"
#include "zweb.h"
#include "zinflate.h"

#define TLSPIPE   "/lib/tls/tlspipe"
#define POOLMAX   4                     /* idle connections kept */
#define IDLE_KEEP 60                    /* seconds an idle connection is kept */
#define IDLE_MS   60000                 /* a request with nothing from the server for this long fails */
#define SLOW_MS   300000u               /* and one that after this long got less than SLOW_BPS bytes a second (a byte */
#define SLOW_BPS  16                    /* now and then held one of the 4 fetches for as long as it liked) */
#define TLS_MS    240000                /* the handshake (a 68020's RSA) */
#ifdef ZHOST_NET                        /* (round 14: the PC's test of the random pool's wait, a shorter limit) */
#undef TLS_MS
#undef SLOW_MS
#define SLOW_MS (getenv("ZSLOW_MS") ? (unsigned)atoi(getenv("ZSLOW_MS")) : 300000u)
#define TLS_MS (getenv("ZTLS_MS") ? (unsigned)atoi(getenv("ZTLS_MS")) : 240000u)
#endif
#define REQMAX    (64u << 10)           /* the request's head; a POST body comes after it */
#define BODY_MAX  0x7FFFFFF0UL
#define HEADMAX   (64u << 10)           /* (D109) a response's head: github.com's is 5.9 KB (a 4.5 KB policy line) */
#define NAME_MS   20000                 /* (D117) a name's lookup at most */
#define NAMES     16                    /* (D117) names remembered */
#define NAME_OK   600                   /* (D117) seconds a looked-up name is kept, and a name that failed */
#define NAME_BAD  120

enum { S_CONNECT, S_TLS, S_SEND, S_RECV, S_DONE, S_RESOLVE };

struct conn {                           /* a connection: plain (rfd == wfd, the socket) or through tlspipe */
    int rfd, wfd, pid, tls, port;
    char host[HTTP_HOSTMAX + 1];
    char line[200];                     /* (tlspipe's first lines: a session line is 186 characters) */
    int ln;
    int pool;                           /* (round 14) tlspipe said it waits for the random pool */
    unsigned long since;                /* (idle in the pool: since when, seconds) */
};

struct hf {
    struct fetch *parent;
    nsurl *url;
    bool only_2xx, aborted, locked, reused, gotany;
    bool cross;                         /* (a script's request to another origin: no cookies, no login, none kept) */
    bool challenged;                    /* (a 401 with WWW-Authenticate: a login asked for) */
    bool starting, late_said;           /* (D111) in hf_start: NetSurf's fetch_start has not given the fetch out yet */
    char *late;                         /* (D111) a failure in hf_start, said at the next poll (malloc; 0: none) */
    int st;
    struct conn c;
    char *req;                          /* the whole request (head and body) */
    size_t reqlen, reqoff;
    struct http_resp *resp;             /* (D114) made when the fetch starts: 5.5 KB, and a page's queued fetches
                                         * (a shop's 113 pictures) held 620 KB of them before */
    char *location, *realm;
    char *hbuf;                         /* the header lines, each NUL-ended, until the head is complete */
    size_t hlen, hcap;
    int enc;                            /* the body's coding: 0 none, 1 gzip, 2 deflate */
    struct zinflate *inf;
    bool first;                         /* a packed body is read by little pieces until something came out, and what */
    unsigned char *held;                /* was read after it (heldn bytes) waits for the next poll: NetSurf knows only */
    size_t heldn;                       /* then whether it is a download, which may be of any size */
    unsigned held_at;                   /* (the poll that kept it) */
    unsigned long last;                 /* when the server last gave something (ms) */
    unsigned long began;                /* (D117, -v) when it started (ms) */
    unsigned long asked;                /* when the request was sent (ms) */
    unsigned long got;                  /* (D117, -v) the body's bytes, a gzip or deflate one's unpacked */
    struct hf *next;
};

static struct hf *ring;
static struct conn pool[POOLMAX];
static int npool;
static int zombies[16], nzomb;

static unsigned long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long)t.tv_sec * 1000UL + (unsigned long)(t.tv_nsec / 1000000);
}

static void reap(void)
{
    for (int i = 0; i < nzomb; ) {
        int st;
        if (waitpid(zombies[i], &st, WNOHANG) != 0)
            zombies[i] = zombies[--nzomb];
        else
            i++;
    }
}

static void conn_close(struct conn *c)
{
    if (c->wfd >= 0 && c->wfd != c->rfd)
        close(c->wfd);
    if (c->rfd >= 0)
        close(c->rfd);
    if (c->pid > 0) {                   /* tlspipe ends on its input's end (close_notify sent); reaped later */
        if (nzomb < (int)(sizeof zombies / sizeof zombies[0]))
            zombies[nzomb++] = c->pid;
        else
            kill(c->pid, SIGTERM);
    }
    c->rfd = c->wfd = c->pid = -1;
}

static void pool_put(struct conn *c)
{
    if (npool == POOLMAX) {             /* the oldest goes */
        conn_close(&pool[0]);
        memmove(&pool[0], &pool[1], sizeof pool[0] * (POOLMAX - 1));
        npool--;
    }
    c->since = (unsigned long)time(0);
    pool[npool++] = *c;
    c->rfd = c->wfd = c->pid = -1;
}

/* (2026-12-22) the main loop's once a second, fetches or not: ended tlspipes collected and idle connections past
 * IDLE_KEEP closed. Only hf_poll did it, which NetSurf calls while fetches run: after a page's last fetch, its
 * connections' tlspipes stayed in the process table as zombies (four after a few pages on the PiStorm; with Zenix's
 * 32 processes, other programs could no longer start: "resource temporarily unavailable") */
void zfetch_idle(void)
{
    static time_t last;
    time_t t = time(0);
    if (t == last)
        return;
    last = t;
    for (int i = 0; i < npool; )
        if ((unsigned long)t - pool[i].since > IDLE_KEEP) {
            conn_close(&pool[i]);
            pool[i] = pool[--npool];
        } else
            i++;
    reap();
}

static int pool_take(struct conn *c)
{
    unsigned long t = (unsigned long)time(0);
    for (int i = 0; i < npool; ) {      /* idle too long, or closed by the server (readable while idle): gone */
        struct pollfd p = { pool[i].rfd, POLLIN, 0 };
        if (t - pool[i].since > IDLE_KEEP || poll(&p, 1, 0) != 0) {
            conn_close(&pool[i]);
            pool[i] = pool[--npool];
        } else
            i++;
    }
    for (int i = 0; i < npool; i++)
        if (pool[i].port == c->port && pool[i].tls == c->tls && !strcasecmp(pool[i].host, c->host)) {
            c->rfd = pool[i].rfd;
            c->wfd = pool[i].wfd;
            c->pid = pool[i].pid;
            pool[i] = pool[--npool];
            return 1;
        }
    return 0;
}

static void send_msg(struct hf *f, fetch_msg *m)
{
    f->locked = true;
    fetch_send_callback(m, f->parent);
    f->locked = false;
}
/* (D117) a fetch's address for -v: without its query (a form sent with GET carries what was typed, a password too) */
static const char *log_url(const struct hf *f)
{
    static char b[160];
    const char *u = nsurl_access(f->url);
    size_t n = strcspn(u, "?#");
    snprintf(b, sizeof b, "%.*s%s", (int)(n < sizeof b - 4 ? n : sizeof b - 8), u, u[n] ? "?..." : "");
    return b;
}
static void fail(struct hf *f, const char *why)
{
    fetch_msg m;
    zweb_log("fetch %s: %s", log_url(f), why);
    if (f->starting) {                  /* (D111) see hf_start */
        free(f->late);
        f->late = strdup(why);
    } else if (!f->aborted) {
        m.type = FETCH_ERROR;
        m.data.error = why;
        send_msg(f, &m);
    }
    conn_close(&f->c);
    f->st = S_DONE;
}

/* ---- the request ---- */
static int put(char **b, size_t *n, size_t *cap, const char *s, size_t len)
{
    if (*n + len + 1 > *cap) {
        size_t nc = (*n + len + 1) * 2;
        char *nb = realloc(*b, nc);
        if (!nb)
            return -1;
        *b = nb;
        *cap = nc;
    }
    memcpy(*b + *n, s, len);
    *n += len;
    (*b)[*n] = 0;
    return 0;
}
#define PUTS(s) put(&b, &n, &cap, (s), strlen(s))

int zb64enc(const void *in, unsigned n, char *out);   /* libz's (user/zenc.c) */

static const char *mp_boundary = "----zenithweb0d82zenixform";

/* one of the request's own headers (a script's fetch: Content-Type, Accept ...) is NAME: then the fetcher's default
 * for it is left out, so that the server sees the header once (docs/d82-browser.md section 17) */
static bool has_header(const char **headers, const char *name)
{
    size_t n = strlen(name);
    for (int i = 0; headers && headers[i]; i++)
        if (!strncasecmp(headers[i], name, n) && headers[i][n] == ':')
            return true;
    return false;
}

static int make_request(struct hf *f, const char *post_urlenc, const struct fetch_multipart_data *mp,
                        const char **headers)
{
    char *b = 0, *path = 0, line[HTTP_HOSTMAX + 64];
    /* (NetSurf patch 0046: the JavaScript part's own lines to this fetcher, never sent; it lets no script give them) */
    bool options = has_header(headers, "X-Zenix-Method");
    f->cross = has_header(headers, "X-Zenix-Cross");
    size_t n = 0, cap = 0, plen;
    int r = 0;
    if (nsurl_get(f->url, NSURL_PATH | NSURL_QUERY, &path, &plen) != NSERROR_OK)
        return -1;
    /* the body: NetSurf's encoded form, or its parts as multipart/form-data */
    char *body = 0;
    size_t bn = 0, bcap = 0;
    if (mp) {
        for (const struct fetch_multipart_data *p = mp; p && !r; p = p->next) {
            r |= put(&body, &bn, &bcap, "--", 2) | put(&body, &bn, &bcap, mp_boundary, strlen(mp_boundary));
            r |= put(&body, &bn, &bcap, "\r\nContent-Disposition: form-data; name=\"", 40);
            r |= put(&body, &bn, &bcap, p->name, strlen(p->name));
            r |= put(&body, &bn, &bcap, "\"\r\n\r\n", 5);
            if (!p->file)               /* (a file field: step 2, the file chooser; sent empty) */
                r |= put(&body, &bn, &bcap, p->value, strlen(p->value));
            r |= put(&body, &bn, &bcap, "\r\n", 2);
        }
        r |= put(&body, &bn, &bcap, "--", 2) | put(&body, &bn, &bcap, mp_boundary, strlen(mp_boundary));
        r |= put(&body, &bn, &bcap, "--\r\n", 4);
    } else if (post_urlenc)
        r |= put(&body, &bn, &bcap, post_urlenc, strlen(post_urlenc));
    r |= PUTS(options ? "OPTIONS " : body ? "POST " : "GET ") | PUTS(path) | PUTS(" HTTP/1.1\r\nHost: ") | PUTS(f->c.host);
    if (f->c.port != (f->c.tls ? 443 : 80)) {
        snprintf(line, sizeof line, ":%d", f->c.port);
        r |= PUTS(line);
    }
    r |= PUTS("\r\nUser-Agent: ") | PUTS(user_agent_string()) | PUTS("\r\n");
    if (!has_header(headers, "Accept"))
        r |= PUTS("Accept: */*\r\n");
    if (!has_header(headers, "Accept-Language"))
        r |= PUTS("Accept-Language: ") | PUTS(zweb_set.language[0] ? zweb_set.language : "en") |
             PUTS(", *;q=0.1\r\n");        /* (D110: the setting, "en" by default) */
    r |= PUTS("Accept-Encoding: gzip, deflate\r\nConnection: keep-alive\r\n");
    const char *auth = f->cross ? 0 : urldb_get_auth_details(f->url, NULL);
    if (auth && strlen(auth) < 300) {
        char b64[408];
        zb64enc(auth, (unsigned)strlen(auth), b64);       /* at most 400 characters */
        r |= PUTS("Authorization: Basic ") | PUTS(b64) | PUTS("\r\n");
    }
    if (body) {
        snprintf(line, sizeof line, "Content-Length: %lu\r\n", (unsigned long)bn);
        r |= PUTS(line);
        if (mp) {
            r |= PUTS("Content-Type: multipart/form-data; boundary=") | PUTS(mp_boundary) | PUTS("\r\n");
        } else if (!has_header(headers, "Content-Type"))
            r |= PUTS("Content-Type: application/x-www-form-urlencoded\r\n");
    }
    char *cookie = f->cross ? 0 : urldb_get_cookie(f->url, true);
    if (cookie) {
        r |= PUTS("Cookie: ") | PUTS(cookie) | PUTS("\r\n");
        free(cookie);
    }
    for (int i = 0; headers && headers[i] && !r; i++)       /* NetSurf's own (If-None-Match, Referer ...) */
        if (strncasecmp(headers[i], "X-Zenix-", 8))
            r |= PUTS(headers[i]) | PUTS("\r\n");
    r |= PUTS("\r\n");
    if (body)
        r |= put(&b, &n, &cap, body, bn);
    free(body);
    free(path);
    if (r || n > REQMAX + bn) {
        free(b);
        return -1;
    }
    f->req = b;
    f->reqlen = n;
    return 0;
}

/* ---- the response's header lines, to NetSurf as curl's fetcher sends them ---- */
static void hdr(void *u, const char *name, const char *value)
{
    struct hf *f = u;
    size_t nl = strlen(name), vl = strlen(value);
    if (f->aborted)
        return;
    if (!strcasecmp(name, "Content-Encoding")) {
        if (!strcasecmp(value, "gzip") || !strcasecmp(value, "x-gzip")) f->enc = 1;
        else if (!strcasecmp(value, "deflate")) f->enc = 2;
        else if (strcasecmp(value, "identity")) f->enc = -1;
    }
    if (!strcasecmp(name, "Location")) {
        free(f->location);
        f->location = strdup(value);
    } else if (!strcasecmp(name, "Set-Cookie") && !f->aborted) {
        if (!f->cross) fetch_set_cookie(f->parent, value);
    } else if (!strcasecmp(name, "WWW-Authenticate")) {
        f->challenged = true;
        const char *r = strcasestr(value, "realm=\"");
        if (r) {
            r += 7;
            const char *e = strchr(r, '"');
            free(f->realm);
            f->realm = e ? strndup(r, (size_t)(e - r)) : 0;
        }
    }
    if (f->hlen + nl + vl + 3 > f->hcap) {
        size_t nc = (f->hlen + nl + vl + 3) * 2;
        char *nb = nc <= 65536 ? realloc(f->hbuf, nc) : 0;
        if (!nb)
            return;                     /* (a head this big: the rest of its lines are not passed on) */
        f->hbuf = nb;
        f->hcap = nc;
    }
    char *l = f->hbuf + f->hlen;
    memcpy(l, name, nl);
    memcpy(l + nl, ": ", 2);
    memcpy(l + nl + 2, value, vl + 1);
    f->hlen += nl + vl + 3;
}

/* the head complete: its lines to NetSurf, a coded body's Content-Encoding and Content-Length left out */
static void headers_send(struct hf *f)
{
    for (size_t at = 0; at < f->hlen && !f->aborted; ) {
        const char *l = f->hbuf + at;
        size_t n = strlen(l);
        at += n + 1;
        if (f->enc > 0 && (!strncasecmp(l, "Content-Encoding:", 17) || !strncasecmp(l, "Content-Length:", 15)))
            continue;
        fetch_msg m;
        m.type = FETCH_HEADER;
        m.data.header_or_data.buf = (const uint8_t *)l;
        m.data.header_or_data.len = n;
        send_msg(f, &m);
    }
    free(f->hbuf);
    f->hbuf = 0;
    f->hlen = f->hcap = 0;
}

/* a coded body's bytes, inflated (zinflate.c), to NetSurf */
static int inflate_out(void *u, const unsigned char *p, size_t n)
{
    struct hf *f = u;
    fetch_msg m;
    f->got += n;
    m.type = FETCH_DATA;
    m.data.header_or_data.buf = p;
    m.data.header_or_data.len = n;
    send_msg(f, &m);
    return f->aborted ? -1 : 0;
}
static int inflate_feed(struct hf *f, const unsigned char *in, size_t left, bool more)
{
    int r = zinflate(&f->inf, f->enc, in, left, more, inflate_out, f);
    if (r == ZINF_NOMEM)
        fail(f, "no memory to unpack the page");
    else if (r == ZINF_BAD && !f->aborted)
        fail(f, "the page's gzip or deflate data is damaged");
    return r < 0 ? -1 : 0;
}

/* the headers are complete: NetSurf told, as curl's fetch_curl_process_headers does -> 1 the fetch ends here */
static int headers_done(struct hf *f)
{
    fetch_msg m;
    long code = f->resp->status;
    fetch_set_http_code(f->parent, code);
    if (code == 304 && !strncmp(f->req, "GET ", 4)) {
        m.type = FETCH_NOTMODIFIED;
        send_msg(f, &m);
        return 1;
    }
    if (code >= 300 && code < 400 && f->location) {
        m.type = FETCH_REDIRECT;
        m.data.redirect = f->location;
        send_msg(f, &m);
        return 1;
    }
    /* a 401 that asks for a login (WWW-Authenticate) goes to NetSurf's login bar; one without is an answer like any
     * other (a site's JSON "not logged in" to its script's fetch: docs/d82-browser.md section 17) */
    if (code == 401 && f->challenged) {
        m.type = FETCH_AUTH;
        m.data.auth.realm = f->realm;
        send_msg(f, &m);
        return 1;
    }
    if (f->only_2xx && (code < 200 || code > 299)) {
        m.type = FETCH_ERROR;
        m.data.error = messages_get("Not2xx");
        send_msg(f, &m);
        return 1;
    }
    return 0;
}

/* ---- the operations ---- */
static bool hf_initialise(lwc_string *scheme) { (void)scheme; return true; }
static void hf_finalise(lwc_string *scheme)
{
    (void)scheme;
    while (npool)
        conn_close(&pool[--npool]);
    reap();
}
static bool hf_acceptable(const struct nsurl *url) { (void)url; return true; }

static void *hf_setup(struct fetch *parent, struct nsurl *url, bool only_2xx, bool downgrade_tls,
                      const char *post_urlenc, const struct fetch_multipart_data *post_multipart, const char **headers)
{
    (void)downgrade_tls;                /* (tlspipe offers TLS 1.2 only: nothing to downgrade) */
    struct hf *f = calloc(1, sizeof *f);
    if (!f)
        return 0;
    f->parent = parent;
    f->url = nsurl_ref(url);
    f->only_2xx = only_2xx;
    f->c.rfd = f->c.wfd = f->c.pid = -1;
    lwc_string *s = nsurl_get_component(url, NSURL_SCHEME), *h = nsurl_get_component(url, NSURL_HOST),
               *p = nsurl_get_component(url, NSURL_PORT);
    bool https = false;
    if (s) {
        lwc_string_caseless_isequal(s, corestring_lwc_https, &https);
        lwc_string_unref(s);
    }
    f->c.tls = https;
    f->c.port = p ? atoi(lwc_string_data(p)) : https ? 443 : 80;
    if (p)
        lwc_string_unref(p);
    if (!h || lwc_string_length(h) > HTTP_HOSTMAX || f->c.port <= 0 || f->c.port > 65535) {
        if (h) lwc_string_unref(h);
        nsurl_unref(f->url);
        free(f);
        return 0;
    }
    memcpy(f->c.host, lwc_string_data(h), lwc_string_length(h));
    f->c.host[lwc_string_length(h)] = 0;
    lwc_string_unref(h);
    if (make_request(f, post_urlenc, post_multipart, headers) < 0) {
        nsurl_unref(f->url);
        free(f);
        return 0;
    }
    f->next = ring;
    ring = f;
    return f;
}

/* ---- (D117, docs/d94-render.md section 24) names looked up without waiting ----
 * zconnect_begin looked a host's name up while the whole browser waited (netd's answer, or lwIP's last retry: about 15
 * s for a name no server answers), once for every fetch: a shop's 113 pictures on hosts the 68020 could not resolve
 * held the page's style sheets and scripts back for half an hour. Now a fetch asks netd (SOCK_RESOLVE on a datagram
 * socket, readable when the answer is in) and goes on in hf_poll; the answer is kept for the other fetches of that host
 * (NAME_OK s; a name that failed NAME_BAD s, so its pictures fail at once); a second fetch of a name being looked up
 * waits for the first's answer. The PC's front end (ZHOST_NET) looks up as before. */
static struct name {
    char host[HTTP_HOSTMAX + 1];
    unsigned long when;                 /* seconds; 0 a free entry */
    int busy;                           /* a lookup under way */
    unsigned int addr;                  /* the answer (network order), 0 failed */
    const char *why;
} names[NAMES];
static struct name *name_find(const char *host)
{
    unsigned long t = (unsigned long)time(0);
    for (int i = 0; i < NAMES; i++)
        if (names[i].when && !strcasecmp(names[i].host, host)) {
            if (names[i].busy ? t - names[i].when > NAME_MS / 1000 + 10 :
                t - names[i].when > (names[i].addr ? NAME_OK : NAME_BAD)) {
                names[i].when = 0;      /* (too old, or its asker gone: asked again) */
                return 0;
            }
            return &names[i];
        }
    return 0;
}
static struct name *name_new(const char *host)
{
    struct name *n = &names[0];
    for (int i = 0; i < NAMES; i++) {
        if (!names[i].when) { n = &names[i]; break; }
        if (!names[i].busy && names[i].when < n->when) n = &names[i];
    }
    memset(n, 0, sizeof *n);
    snprintf(n->host, sizeof n->host, "%s", host);
    n->when = (unsigned long)time(0);
    return n;
}
static int is_numeric(const char *h)
{
    for (; *h; h++)
        if (!((*h >= '0' && *h <= '9') || *h == '.')) return 0;
    return 1;
}
static int conn_connect(struct hf *f, const char *to);
/* the connection to the name's address, or the name's failure */
static int name_use(struct hf *f, struct name *n)
{
    if (!n->addr) {
        fail(f, n->why ? n->why : "no such host");
        return -1;
    }
    char a[16];
    const unsigned char *b = (const unsigned char *)&n->addr;
    snprintf(a, sizeof a, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    return conn_connect(f, a);
}
#ifndef ZHOST_NET
#define ASK_NETD 1
#else
#define ASK_NETD (getenv("ZHOST_NAMEMS") != 0)  /* (tools/host/net/usys.h's stand-in for netd's answer) */
#endif
/* kernel/netproto.h's SYS_sock request and SOCK_RESOLVE (frozen interfaces; that header's socket constants clash with
 * the C library's, so the two are repeated here) */
#define ZSOCK_RESOLVE 14
struct zusockreq {
    u32 buf, len, flags;
    u32 addr, alen;
    unsigned short level, option;
    u32 val, vlen;
};
static int name_ask(const char *host)
{
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return -1;
    struct zusockreq r;
    memset(&r, 0, sizeof r);
    r.buf = (u32)host;
    r.len = strlen(host);
    if (sys_sock(ZSOCK_RESOLVE | (u32)sizeof r << 16, s, &r) < 0) {
        close(s);
        return -1;
    }
    return s;
}
/* a lookup's answer, if in: 1 (n filled), 0 not yet */
static int name_take(struct hf *f, struct name *n)
{
    struct pollfd p = { f->c.rfd, POLLIN, 0 };
    if (poll(&p, 1, 0) <= 0) {
        if (now_ms() - f->last <= NAME_MS) return 0;
        n->why = "the name was not answered in time";
    } else {
        u32 a[4];
        ssize_t k = recv(f->c.rfd, a, sizeof a, 0);
        int e = errno;
        if (k >= 4) n->addr = a[0];
        else n->why = k == 0 || e == ENOENT ? "no such host" :
                      e == ETIMEDOUT || e == EAGAIN ? "temporary failure in name resolution" : "the name cannot be looked up";
    }
    close(f->c.rfd);
    f->c.rfd = f->c.wfd = -1;
    n->busy = 0;
    n->when = (unsigned long)time(0);
    zweb_log("name %s: %s", n->host, n->addr ? "looked up" : n->why);
    return 1;
}

static int conn_start(struct hf *f)
{
    if (pool_take(&f->c)) {
        f->reused = true;
        f->st = S_SEND;
        return 0;
    }
    f->reused = false;
    if (ASK_NETD && !is_numeric(f->c.host)) {
        struct name *n = name_find(f->c.host);
        if (n && !n->busy)
            return name_use(f, n);
        f->st = S_RESOLVE;
        f->last = now_ms();
        if (n)                          /* (another fetch's lookup: its answer awaited) */
            return 0;
        n = name_new(f->c.host);
        if ((f->c.rfd = name_ask(f->c.host)) < 0) {
            n->why = "the name cannot be looked up";
            return name_use(f, n);
        }
        n->busy = 1;
        if (zweb_busy()) zweb_status("Looking up %s...", f->c.host);
        return 0;
    }
    return conn_connect(f, f->c.host);
}
static int conn_connect(struct hf *f, const char *to)
{
    const char *why = 0;
    if (zweb_busy()) zweb_status("Connecting to %s...", f->c.host);
    int fd = zconnect_begin(to, f->c.port, ZC_NONBLOCK, &why);
    if (fd < 0) {
        fail(f, why ? why : "the connection failed");
        return -1;
    }
    f->c.rfd = f->c.wfd = fd;
    f->st = S_CONNECT;
    f->last = now_ms();
    return 0;
}

/* (D111) NetSurf's fetch_start dispatches the fetch, so calls this, before it hands the fetch to llcache
 * (object->fetch.fetch); an error sent from here (a name that does not resolve fails at once) reached llcache first,
 * which cleared object->fetch.fetch, and then fetch_start set it: llcache kept the fetch after hf_poll freed it, and a
 * later abort of that object (a picture of an unacceptable type, a page left) jumped through the freed fetch's
 * table: zenith-web-js on a shop's copy with unreachable pictures, killed at pc 0x2a, and without the kernel's
 * catch a write anywhere. So a failure here is said at the next poll. */
static bool hf_start(void *v)
{
    struct hf *f = v;
    f->last = now_ms();
    f->began = f->last;
    zweb_log("fetch %s: started", log_url(f));
    f->starting = true;
    if (!f->resp && (f->resp = malloc(sizeof *f->resp)) != NULL) {
        http_resp_init(f->resp, BODY_MAX, 0);
        f->resp->hdr = hdr;
        f->resp->hu = f;
        f->resp->hmax = HEADMAX;
    }
    if (!f->resp) {
        fail(f, "no memory for the answer");
        f->starting = false;
        return true;                    /* (said at the next poll, as conn_start's failures) */
    }
    bool ok = conn_start(f) == 0 || f->st == S_DONE;
    f->starting = false;
    return ok;
}

static void hf_abort(void *v) { ((struct hf *)v)->aborted = true; }

static void hf_free(void *v)
{
    struct hf *f = v;
    for (struct hf **pp = &ring; *pp; pp = &(*pp)->next)
        if (*pp == f) { *pp = f->next; break; }
    if (f->st == S_RESOLVE && f->c.rfd >= 0) {  /* (stopped: nobody is left to take the answer; another fetch of */
        struct name *n = name_find(f->c.host);  /* that host asks again: it waited 25 s and failed) */
        if (n && n->busy)
            n->when = 0;
    }
    conn_close(&f->c);
    nsurl_unref(f->url);
    free(f->req);
    free(f->location);
    free(f->realm);
    free(f->late);
    free(f->hbuf);
    free(f->held);
    free(f->resp);
    zinflate_free(&f->inf);
    free(f);
}

/* (round 14, docs/d94-render.md section 25) TLS sessions kept for resumption: tlspipe -r takes the one kept for the
 * host and port on its input and says the new one before "ok"; a resumed connection skips the key exchange and the
 * certificates (a 68020's minute), as long as the server keeps the session. Held only in this process, wiped when
 * replaced; never in tlspipe's arguments (ps shows those) */
#define TLS_SESS 8
static struct { char host[HTTP_HOSTMAX + 1]; int port; char hex[171]; } tls_sess[TLS_SESS];
static int tls_sess_next;
/* and the intermediate certificates a helper saw verified (SHA-256, hex): later helpers take them as anchors, so a
 * chain through one checks only the leaf's signature (an RSA-4096 or P-384 signature is 35-110 s on an emulated
 * 68020). In this process only, for its run */
#define TLS_CAS 16
static char tls_ca[TLS_CAS][65];
static int tls_ca_next;
static void tls_ca_keep(const char *h)
{
    if (strlen(h) != 64)
        return;
    for (int i = 0; i < TLS_CAS; i++)
        if (!strcmp(tls_ca[i], h))
            return;
    memcpy(tls_ca[tls_ca_next], h, 65);
    tls_ca_next = (tls_ca_next + 1) % TLS_CAS;
}
static int tls_sess_find(const char *host, int port)
{
    for (int i = 0; i < TLS_SESS; i++)
        if (tls_sess[i].hex[0] && tls_sess[i].port == port && !strcasecmp(tls_sess[i].host, host))
            return i;
    return -1;
}
static void tls_sess_keep(const char *host, int port, const char *line)
{
    int i = tls_sess_find(host, port);
    const char *h = !strncmp(line, "session new ", 12) ? line + 12 : !strncmp(line, "session resumed ", 16) ? line + 16 : 0;
    if (!h || strlen(h) != 170) {       /* "session none": the server keeps none; forget ours */
        if (i >= 0)
            memset(&tls_sess[i], 0, sizeof tls_sess[i]);
        return;
    }
    if (i < 0) {
        i = tls_sess_next;
        tls_sess_next = (tls_sess_next + 1) % TLS_SESS;
    }
    memset(&tls_sess[i], 0, sizeof tls_sess[i]);
    snprintf(tls_sess[i].host, sizeof tls_sess[i].host, "%s", host);
    tls_sess[i].port = port;
    memcpy(tls_sess[i].hex, h, 170);
}

/* the TLS helper over the connected socket */
static int tls_begin(struct hf *f)
{
    int in[2] = { -1, -1 }, out[2] = { -1, -1 };
    if (pipe(in) < 0 || pipe(out) < 0) {
        if (in[0] >= 0) { close(in[0]); close(in[1]); }
        fail(f, "no pipes for TLS");
        return -1;
    }
    char ps[8], *argv[6];
    snprintf(ps, sizeof ps, "%d", f->c.port);
    argv[0] = "tlspipe"; argv[1] = "-r"; argv[2] = f->c.host; argv[3] = ps; argv[4] = "http/1.1"; argv[5] = 0;
    int io[3] = { in[0], out[1], f->c.rfd };
    int pid = sys_spawn(TLSPIPE, argv, io);
    close(in[0]);
    close(out[1]);
    close(f->c.rfd);                    /* the helper has it now */
    f->c.rfd = out[0];
    f->c.wfd = in[1];
    if (pid < 0) {
        fail(f, "cannot start " TLSPIPE " (the package tls)");
        return -1;
    }
    f->c.pid = pid;
    f->c.ln = 0;
    f->c.pool = 0;
    {                                   /* (-r: the kept session or none, the known intermediates, an empty line;
                                         * the pipe takes the 1.3 KB at most at once) */
        static char sl[180 + TLS_CAS * 68 + 2];
        int k = tls_sess_find(f->c.host, f->c.port), n;
        n = k >= 0 ? snprintf(sl, sizeof sl, "session %s\n", tls_sess[k].hex) : snprintf(sl, sizeof sl, "none\n");
        for (int i = 0; i < TLS_CAS; i++)
            if (tls_ca[i][0])
                n += snprintf(sl + n, sizeof sl - (size_t)n, "ca %s\n", tls_ca[i]);
        sl[n++] = '\n';
        if (write(f->c.wfd, sl, (size_t)n) != n)
            zweb_log("fetch %s: the TLS session not handed over", log_url(f));
        memset(sl, 0, sizeof sl);
    }
    f->st = S_TLS;
    if (zweb_busy()) zweb_status("TLS handshake with %s...", f->c.host);
    return 0;
}

/* tlspipe's first lines: "info TEXT" while it waits, then "ok..." or "error KIND: TEXT" */
static void tls_step(struct hf *f)
{
    static char why[200];
    char ch;
    /* (D117) only what is there: tlspipe's pipe blocks, and a read with nothing in it held the whole browser until
     * the helper said something (a handshake with a server that never answered: forever; prisjakt.nu's pictures on
     * the 68020 stopped the page after its first style sheet) */
    for (struct pollfd p = { f->c.rfd, POLLIN, 0 }; poll(&p, 1, 0) > 0 && read(f->c.rfd, &ch, 1) == 1; ) {
        f->last = now_ms();
        if (ch != '\n') {
            if (f->c.ln < (int)sizeof f->c.line - 1)
                f->c.line[f->c.ln++] = ch;
            continue;
        }
        f->c.line[f->c.ln] = 0;
        f->c.ln = 0;
        if (!strncmp(f->c.line, "info ", 5)) {
            /* (round 14) a new machine without a seed file: /dev/random waits until about 130 key presses, or two
             * minutes of moving the mouse, have filled it (docs/d126-entropy.md); said plainly, as the error page
             * says it if it times out */
            if (strstr(f->c.line, "random pool")) {
                f->c.pool = 1;
                zweb_log("fetch %s: TLS waits for the random pool", log_url(f));
                zweb_status("TLS with %s waits for the random pool: type about 130 keys or move the mouse for "
                            "2 minutes", f->c.host);
            } else if (zweb_busy())
                zweb_status("%s", f->c.line + 5);
            continue;
        }
        if (!strncmp(f->c.line, "ca ", 3)) {
            tls_ca_keep(f->c.line + 3);
            zweb_log("fetch %s: TLS: an intermediate certificate verified (kept for later chains)", log_url(f));
            continue;
        }
        if (!strncmp(f->c.line, "session ", 8)) {
            tls_sess_keep(f->c.host, f->c.port, f->c.line);
            zweb_log("fetch %s: TLS session %s", log_url(f), !strncmp(f->c.line, "session resumed", 15) ? "resumed" :
                     !strncmp(f->c.line, "session new", 11) ? "new (kept)" : "none (the server keeps none)");
            memset(f->c.line, 0, sizeof f->c.line);
            continue;
        }
        if (!strncmp(f->c.line, "ok", 2)) {
            if (f->c.pool && zweb_busy())
                zweb_status("TLS with %s...", f->c.host);
            f->c.pool = 0;
            f->st = S_SEND;
            return;
        }
        snprintf(why, sizeof why, "TLS: %s", strncmp(f->c.line, "error ", 6) ? f->c.line : f->c.line + 6);
        fail(f, why);
        return;
    }
    if (now_ms() - f->last > TLS_MS)
        fail(f, f->c.pool ? "TLS could not start: the random pool is still empty (a new machine without a seed file "
             "waits for about 130 key presses or 2 minutes of moving the mouse). Do either, then load the page again." :
             "TLS: the handshake took too long");
}

static void send_step(struct hf *f)
{
    while (f->reqoff < f->reqlen) {
        struct pollfd p = { f->c.wfd, POLLOUT, 0 };
        if (poll(&p, 1, 0) <= 0)
            return;
        size_t k = f->reqlen - f->reqoff;
        if (k > 4096) k = 4096;
        ssize_t n = write(f->c.wfd, f->req + f->reqoff, k);
        if (n <= 0) {
            if (f->reused && !f->gotany) {  /* a kept connection the server had closed: once more, fresh */
                conn_close(&f->c);
                f->reqoff = 0;
                f->reused = false;
                conn_start(f);
                return;
            }
            fail(f, "the server closed the connection");
            return;
        }
        f->reqoff += (size_t)n;
        f->last = now_ms();
    }
    f->st = S_RECV;
    f->asked = now_ms();
    if (zweb_busy()) zweb_status("Waiting for %s...", f->c.host);
}

static unsigned polls;                  /* hf_poll's rounds: NetSurf calls it for http and for https, one after the other */
/* the response: fed to the parser; HTTP_HEAD, HTTP_DATA and HTTP_END to NetSurf */
static void recv_step(struct hf *f)
{
    static unsigned char buf[8192];
    unsigned long took = now_ms() - f->asked;
    if (took > SLOW_MS && f->got / SLOW_BPS < took / 1000) {
        fail(f, "the server sends too slowly");
        return;
    }
    unsigned long was = f->got;         /* (a packed body: what came out is handed on before more is read) */
    for (int rounds = 0; rounds < 8 && f->got - was < (128u << 10) && f->st == S_RECV && !f->aborted; rounds++) {
        struct pollfd p = { f->c.rfd, POLLIN, 0 };
        ssize_t n = (ssize_t)f->heldn;
        int r;
        if (n && f->held_at == polls)
            return;
        if (n) {
            memcpy(buf, f->held, f->heldn);
            free(f->held);
            f->held = 0;
            f->heldn = 0;
        } else if (poll(&p, 1, 0) <= 0) {
            if (now_ms() - f->last > IDLE_MS)
                fail(f, "the server did not answer in time");
            return;
        } else
            n = read(f->c.rfd, buf, sizeof buf);
        size_t used = 0;
        if (n <= 0) {
            if (f->reused && !f->gotany) {
                conn_close(&f->c);
                f->reqoff = 0;
                f->reused = false;
                conn_start(f);
                return;
            }
            r = http_resp_eof(f->resp);
            if (r == HTTP_END)
                goto finished;
            fail(f, "the connection ended before the page did");
            return;
        }
        f->gotany = true;
        f->last = now_ms();
        const unsigned char *in = buf;
        size_t left = (size_t)n;
        while (f->st == S_RECV) {       /* (also with nothing left: a body that just ended answers HTTP_END) */
            const unsigned char *body;
            size_t blen;
            r = http_resp_feed(f->resp, in, f->first && left > 64 ? 64 : left, &used, &body, &blen);
            in += used;
            left -= used;
            if (r == HTTP_NEED && left)
                continue;
            if (r == HTTP_NEED)
                break;
            if (r == HTTP_HEAD) {
                headers_send(f);
                if (f->enc < 0 && f->resp->status >= 200 && f->resp->status < 300) {
                    fail(f, "the server used a content coding Zenix does not read");
                    return;
                }
                if (f->aborted || headers_done(f)) {
                    conn_close(&f->c);  /* (the body of a redirect or an error is not read) */
                    f->st = S_DONE;
                    return;
                }
                if (zweb_busy()) zweb_status("Loading %s...", f->c.host);
                f->first = f->enc > 0;
                continue;
            }
            if (r == HTTP_DATA && f->enc > 0) {
                if (inflate_feed(f, body, blen, true) < 0)
                    return;
                if (f->first && f->got) {
                    f->first = false;
                    if (left && (f->held = malloc(left)) != 0) {
                        memcpy(f->held, in, f->heldn = left);
                        f->held_at = polls;
                        return;
                    }
                }
                continue;
            }
            if (r == HTTP_DATA) {
                fetch_msg m;
                f->got += blen;
                m.type = FETCH_DATA;
                m.data.header_or_data.buf = body;
                m.data.header_or_data.len = blen;
                send_msg(f, &m);
                if (f->aborted)
                    return;
                continue;
            }
            if (r == HTTP_END) {
                if (left || f->resp->close)
                    conn_close(&f->c);
                goto finished;
            }
            fail(f, r == HTTP_E2BIG ? "the server's answer was too large" : r == HTTP_ENOTSUP ?
                    "the server used a transfer coding Zenix does not read" : "the server's answer was not HTTP");
            return;
        }
    }
    return;
finished:
    if (f->enc > 0 && inflate_feed(f, (const unsigned char *)"", 0, false) < 0)
        return;
    if (f->c.rfd >= 0)
        pool_put(&f->c);
    f->st = S_DONE;
    zweb_log("fetch %s: done, %lu bytes in %lu ms", log_url(f), f->got, now_ms() - f->began);
    if (!f->aborted) {
        fetch_msg m;
        m.type = FETCH_FINISHED;
        send_msg(f, &m);
    }
}

/* (D117, -v) every 20 s while fetches are under way: each one's state and age, to see what a page waits for */
static void fetch_states(void)
{
    static unsigned long said;
    static const char *const st[] = { "connecting", "TLS", "sending", "receiving", "done", "looking up" };
    unsigned long t = now_ms();
    int n = 0, q = 0;
    if (t - said < 20000) return;
    said = t;
    for (struct hf *f = ring; f; f = f->next)
        if (!f->began)
            q++;                        /* (set up, waiting in NetSurf's queue) */
        else if (!f->aborted && f->st != S_DONE && n++ < 8)
            zweb_log("fetch %s: %s for %lu s", log_url(f), st[f->st], (t - f->began) / 1000);
    if (q) zweb_log("fetches waiting to start: %d", q);
}
static void hf_poll(lwc_string *scheme)
{
    if (scheme == corestring_lwc_http)
        polls++;
    reap();
    fetch_states();
    struct hf *f = ring, *next;
    for (; f; f = next) {
        next = f->next;
        if (f->locked)
            continue;
        if (f->late && !f->late_said) { /* (D111) hf_start's failure, now that llcache holds the fetch (the text
                                         * lives as long as the fetch, as fail()'s do) */
            f->late_said = true;
            if (!f->aborted) {
                fetch_msg m;
                m.type = FETCH_ERROR;
                m.data.error = f->late;
                send_msg(f, &m);
            }
        }
        if (!f->aborted) {
            if (f->st == S_RESOLVE) {   /* (D117) the name's answer: this fetch's lookup, or another's */
                struct name *n = name_find(f->c.host);
                if (n && n->busy && f->c.rfd >= 0)
                    name_take(f, n);
                if (!n)
                    conn_start(f);      /* (the lookup's entry gave way: asked again) */
                else if (!n->busy)
                    name_use(f, n);
                else if (f->c.rfd < 0 && now_ms() - f->last > NAME_MS + 5000)
                    fail(f, "the name was not answered in time");
            }
            if (f->st == S_CONNECT) {
                const char *why = 0;
                int r = zconnect_end(f->c.rfd, 0, &why);
                if (r < 0) {
                    f->c.rfd = f->c.wfd = -1;   /* (closed by the helper) */
                    fail(f, why ? why : "the connection failed");
                } else if (r > 0) {
                    f->last = now_ms();
                    if (f->c.tls)
                        tls_begin(f);
                    else
                        f->st = S_SEND;
                }
            }
            if (f->st == S_TLS)
                tls_step(f);
            if (f->st == S_SEND)
                send_step(f);
            if (f->st == S_RECV)
                recv_step(f);
        }
        if (f->aborted || f->st == S_DONE) {
            /* finished: the fetch ends (NetSurf frees it through hf_free); the ring may have changed under us */
            fetch_remove_from_queues(f->parent);
            fetch_free(f->parent);
            next = ring;                /* (start over: hf_free took f out) */
        }
    }
}

static int hf_fdset(lwc_string *scheme, fd_set *r, fd_set *w, fd_set *e)
{
    (void)scheme;
    (void)e;
    int max = -1;
    for (struct hf *f = ring; f; f = f->next) {
        if (f->st == S_DONE || f->aborted)
            continue;
        if (f->st == S_CONNECT || f->st == S_SEND) {
            FD_SET(f->c.wfd, w);
            if (f->c.wfd > max) max = f->c.wfd;
        } else if (f->c.rfd >= 0) {
            FD_SET(f->c.rfd, r);
            if (f->c.rfd > max) max = f->c.rfd;
        }
    }
    return max;
}

nserror zweb_http_register(void)
{
    const struct fetcher_operation_table ops = {
        .initialise = hf_initialise, .acceptable = hf_acceptable, .setup = hf_setup, .start = hf_start,
        .abort = hf_abort, .free = hf_free, .poll = hf_poll, .fdset = hf_fdset, .finalise = hf_finalise,
    };
    nserror e = fetcher_add(lwc_string_ref(corestring_lwc_http), &ops);
    if (e == NSERROR_OK)
        e = fetcher_add(lwc_string_ref(corestring_lwc_https), &ops);
    return e;
}
