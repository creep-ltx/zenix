// SPDX-License-Identifier: GPL-2.0-only
/* The calendar's sync on the PC (DESIGN D80, docs/d80-calendar.md 12): net/cal/sync.c over the host's sockets (plain
 * HTTP, keep-alive) and files, for tools/host/cal-test.py against tools/host/caldav-fake.py.
 *     cal-client STORE ACCOUNTS [NAME...]      the password in CAL_PW (none: no Authorization)
 * Prints one line an account: "result NAME RC in IN out OUT gone GONE conflicts C failed F auth A: ERR", and with
 * CAL_V=1 the sync's own lines ("say LEVEL TEXT"). */
#include <dirent.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "../../net/cal/cal.h"

static int conn = -1;
static struct http_url at;
static unsigned char buf[8192];
static size_t have, off;

static void hclose(void) { if (conn >= 0) close(conn); conn = -1; have = off = 0; }
static int hopen(const struct http_url *u)
{
    if (conn >= 0 && at.port == u->port && !strcmp(at.host, u->host)) return 0;
    hclose();
    struct addrinfo h = { 0 }, *r;
    char port[8];
    h.ai_socktype = SOCK_STREAM;
    snprintf(port, sizeof port, "%u", u->port);
    if (getaddrinfo(u->host, port, &h, &r)) return -1;
    conn = socket(r->ai_family, SOCK_STREAM, 0);
    if (conn < 0 || connect(conn, r->ai_addr, r->ai_addrlen) < 0) { freeaddrinfo(r); hclose(); return -1; }
    freeaddrinfo(r);
    at = *u;
    return 0;
}
static void on_hdr(void *u, const char *n, const char *v)
{
    struct cal_http *x = u;
    if (!strcasecmp(n, "etag")) snprintf(x->etag, sizeof x->etag, "%s", v);
    else if (!strcasecmp(n, "content-type")) snprintf(x->ctype_in, sizeof x->ctype_in, "%s", v);
    else if (!strcasecmp(n, "last-modified")) snprintf(x->lastmod, sizeof x->lastmod, "%s", v);
}
static int h_http(void *uu, const struct http_url *u, const char *auth, struct cal_http *x)
{
    (void)uu;
    static char head[HTTP_PATHMAX + HTTP_HOSTMAX + 1024];
    static struct http_resp r;
    if (u->tls) return -95;
    for (int tries = 0; tries < 2; tries++) {
        int reused = conn >= 0;
        if (hopen(u) < 0) return -111;
        int n = dav_request(head, sizeof head, x->method, u, auth, x->extra, x->ctype, x->blen);
        if (n < 0) return -22;
        if (send(conn, head, (size_t)n, MSG_NOSIGNAL) != n || (x->blen && send(conn, x->body, x->blen, MSG_NOSIGNAL) != (ssize_t)x->blen)) {
            hclose();
            if (reused) continue;
            return -32;
        }
        http_resp_init(&r, x->limit ? x->limit : 0xFFFFFFFFul, !strcmp(x->method, "HEAD"));
        r.hdr = on_hdr;
        r.hu = x;
        free(x->rbody);
        x->rbody = 0;
        x->rlen = 0;
        size_t cap = 0;
        int got = 0, need = off == have;
        for (;;) {
            if (need) {
                need = 0;
                ssize_t k = recv(conn, buf, sizeof buf, 0);
                if (k <= 0) {
                    int e = http_resp_eof(&r);
                    hclose();
                    if (e == HTTP_END) break;
                    if (reused && !got) goto again;
                    return -5;
                }
                have = (size_t)k;
                off = 0;
                got = 1;
            }
            const unsigned char *b;
            size_t used, bl;
            int e = http_resp_feed(&r, buf + off, have - off, &used, &b, &bl);
            off += used;
            if (e == HTTP_NEED) { need = 1; continue; }
            if (e == HTTP_E2BIG) { x->cut = 1; hclose(); break; }
            if (e < 0) { hclose(); return -71; }
            if (e == HTTP_HEAD) { x->status = r.status; snprintf(x->location, sizeof x->location, "%s", r.location); continue; }
            if (e == HTTP_DATA) {
                if (x->rlen + bl + 1 > cap) {
                    cap = (x->rlen + bl + 1) * 2;
                    x->rbody = realloc(x->rbody, cap);
                }
                memcpy(x->rbody + x->rlen, b, bl);
                x->rlen += (u32)bl;
                x->rbody[x->rlen] = 0;
                continue;
            }
            if (r.close) hclose();
            break;
        }
        return 0;
again:;
    }
    return -5;
}
static char *h_load(void *u, const char *p, u32 max, u32 *len)
{
    (void)u;
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    char *t = malloc(max + 1);
    size_t n = t ? fread(t, 1, max + 1, f) : 0;
    fclose(f);
    if (!t || n > max) { free(t); return 0; }
    t[n] = 0;
    if (len) *len = (u32)n;
    return t;
}
static int h_save(void *u, const char *p, const char *d, u32 n)
{
    (void)u;
    char t[600];
    snprintf(t, sizeof t, "%s.new", p);
    FILE *f = fopen(t, "wb");
    if (!f) return -errno;
    int ok = fwrite(d, 1, n, f) == n;
    if (fclose(f) || !ok || rename(t, p)) { unlink(t); return -5; }
    return 0;
}
static int h_remove(void *u, const char *p) { (void)u; return unlink(p) ? -errno : 0; }
static int h_stat(void *u, const char *p, u32 *mt, u32 *sz, int *dir)
{
    (void)u;
    struct stat s;
    if (stat(p, &s)) return -errno;
    *mt = (u32)s.st_mtim.tv_sec ^ (u32)s.st_mtim.tv_nsec;   /* (the PC's files change within a second here) */
    *sz = (u32)s.st_size;
    *dir = S_ISDIR(s.st_mode);
    return 0;
}
static int h_mkdir(void *u, const char *p) { (void)u; return mkdir(p, 0700) && errno != EEXIST ? -errno : 0; }
static int h_list(void *u, const char *d, void (*fn)(void *, const char *, int), void *a)
{
    (void)u;
    DIR *D = opendir(d);
    if (!D) return -errno;
    struct dirent *e;
    char p[600];
    while ((e = readdir(D))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        struct stat s;
        snprintf(p, sizeof p, "%s/%s", d, e->d_name);
        fn(a, e->d_name, !stat(p, &s) && S_ISDIR(s.st_mode));
    }
    closedir(D);
    return 0;
}
static int verbose;
static void h_say(void *u, int level, const char *t) { (void)u; if (verbose || level == 0) printf("say %d %s\n", level, t); }
static zc_t h_now(void *u) { (void)u; return (zc_t)time(0); }

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: cal-client STORE ACCOUNTS [NAME...]\n"); return 2; }
    verbose = getenv("CAL_V") != 0;
    struct cal_io io = { 0, h_http, h_load, h_save, h_remove, h_stat, h_mkdir, h_list, h_say, 0, h_now };
    u32 len;
    char *t = h_load(0, argv[2], 1 << 16, &len), err[200];
    struct cal_cfg c;
    if (!t || cal_cfg_parse(&c, t, err, sizeof err) < 0) { printf("config: %s\n", t ? err : "unreadable"); return 1; }
    int bad = 0;
    for (int i = 0; i < c.n; i++) {
        int want = argc == 3;
        for (int k = 3; k < argc; k++) if (!strcmp(argv[k], c.a[i].name)) want = 1;
        if (!want) continue;
        struct cal_res r;
        int rc = cal_sync(&io, argv[1], &c, &c.a[i], getenv("CAL_PW"), getenv("CAL_ONLY"), &r);
        printf("result %s %d in %d out %d gone %d conflicts %d failed %d auth %d: %s\n", c.a[i].name, rc, r.in, r.out, r.gone,
               r.conflicts, r.failed, r.auth, r.err);
        bad |= rc < 0;
    }
    hclose();
    cal_cfg_free(&c);
    return bad;
}
