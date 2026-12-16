/* SPDX-License-Identifier: GPL-2.0-only */
/* calsync: the calendar's sync (DESIGN D80, docs/d80-calendar.md 7-8; docs/man/calsync.txt). Every account and
 * subscription of ~/.config/calendar/accounts (or the ones named) synced into ~/.local/share/calendar, the store the
 * clock's pop-up and zenith-calendar read; `import` and `export` move .ics files in and out. The sync itself is
 * net/cal/sync.c; this file gives it the network (the one connect helper, the TLS helper /lib/tls/tlspipe through
 * user/mailconn.c, net/http's parser, one connection kept while the server stays the same), the files and the
 * passwords (a command, the keyring's service caldav, or asked). With -Z it is zenith-calendar's helper: lines both ways
 * (docs/d80-calendar.md 8), so the window keeps drawing while a 68020 does a minute of TLS. */
#include "socket.h"
#include "mailconn.h"
#include "zkr.h"
#include "zpw.h"
#include "../net/cal/cal.h"

static const char USAGE[] = "usage: calsync [-v] [-q] [-Z] [-o FOLDER] [NAME...]\n"
                            "       calsync import FILE FOLDER\n"
                            "       calsync export FOLDER FILE\n";
static int verbose, quiet, zmode;
static volatile int stop_req;
static char store[ZPATH_MAX], accpath[ZPATH_MAX];

static void out(const char *fmt, ...)    /* -Z: a line on standard output */
{
    char b[400];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n >= (int)sizeof b - 1) n = sizeof b - 2;
    for (int i = 0; i < n; i++) if (b[i] == '\n' || b[i] == '\r') b[i] = ' ';
    b[n++] = '\n';
    sys_write(1, b, (u32)n);
}
static void err(const char *fmt, ...)
{
    char b[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (zmode) out("info %s", b);
    else dprintf(2, "calsync: %s\n", b);
}

/* ---- -Z's input: "stop", "password R TEXT", "skip" ---- */
static char inb[320];
static int inn;
static int in_line(char *l, int cap, int ms)   /* a line within ms (-1: wait) -> its length, -1 none, -2 the end */
{
    for (;;) {
        for (int i = 0; i < inn; i++)
            if (inb[i] == '\n') {
                int n = i < cap - 1 ? i : cap - 1;
                memcpy(l, inb, (u32)n);
                l[n] = 0;
                memmove(inb, inb + i + 1, (u32)(inn - i - 1));
                inn -= i + 1;
                return n;
            }
        if (inn == (int)sizeof inb) inn = 0;
        struct pollfd p = { 0, POLLIN, 0 };
        if (poll(&p, 1, ms) <= 0) return -1;
        int k = sys_read(0, inb + inn, (u32)(sizeof inb - (u32)inn));
        if (k <= 0) return -2;
        inn += k;
    }
}
static void check_stop(void)
{
    char l[320];
    int n;
    while (zmode && !stop_req && (n = in_line(l, sizeof l, 0)) != -1) {
        if (n == -2 || !strcmp(l, "stop")) stop_req = 1;
    }
}
static void on_int(int s) { (void)s; stop_req = 1; }

/* ---- the network: one connection kept while the server stays the same ---- */
static int wait_hook(int fd, int outw, int ms)
{
    while (ms > 0) {
        check_stop();
        if (stop_req) return -1;
        int slice = ms < 500 ? ms : 500;
        struct pollfd p[2] = { { fd, outw ? POLLOUT : POLLIN, 0 }, { 0, POLLIN, 0 } };
        int r = poll(p, zmode ? 2 : 1, slice);
        if (r > 0 && p[0].revents) return 1;
        ms -= slice;
    }
    return 0;
}
static void link_say(const char *m) { if (verbose || zmode) err("%s", m); }
static struct mlink L = MLINK_INIT;
static struct mconn M;
static struct http_url at;
static int open_;
static unsigned char rb[4096];
static int rhave, roff;
static void net_close(void) { if (open_) ml_close(&L); open_ = 0; rhave = roff = 0; }
static void on_hdr(void *u, const char *n, const char *v)
{
    struct cal_http *x = u;
    char k[16];
    int i = 0;
    for (; n[i] && i < 15; i++) k[i] = (char)tolower((unsigned char)n[i]);
    k[i] = 0;
    if (n[i]) return;
    if (!strcmp(k, "etag")) snprintf(x->etag, sizeof x->etag, "%s", v);
    else if (!strcmp(k, "content-type")) snprintf(x->ctype_in, sizeof x->ctype_in, "%s", v);
    else if (!strcmp(k, "last-modified")) snprintf(x->lastmod, sizeof x->lastmod, "%s", v);
}
static int z_http(void *u, const struct http_url *url, const char *auth, struct cal_http *x)
{
    (void)u;
    static char head[HTTP_PATHMAX + HTTP_HOSTMAX + 1024];
    static struct http_resp r;
    char e[200];
    for (int tries = 0; tries < 2; tries++) {
        int reused = open_ && at.tls == url->tls && at.port == url->port && !strcmp(at.host, url->host);
        if (!reused) {
            net_close();
            if (ml_open(&L, &M, url->host, (int)url->port, url->tls ? TLS_ON : TLS_OFF, e, sizeof e) < 0) {
                err("%s", stop_req ? "cancelled" : e);
                return stop_req ? -4 : -111;
            }
            open_ = 1;
            at = *url;
        }
        int n = dav_request(head, sizeof head, x->method, url, auth, x->extra, x->ctype, x->blen);
        if (n < 0) return -22;
        if (M.wr(M.u, head, n) < 0 || (x->blen && M.wr(M.u, x->body, (int)x->blen) < 0)) {
            net_close();
            if (reused && !stop_req) continue;
            return stop_req ? -4 : -32;
        }
        http_resp_init(&r, x->limit ? x->limit : 0xFFFFFFFFul, !strcmp(x->method, "HEAD"));
        r.hdr = on_hdr;
        r.hu = x;
        free(x->rbody);
        x->rbody = 0;
        x->rlen = 0;
        u32 cap = 0;
        int got = 0, need = roff == rhave;
        for (;;) {
            if (need) {
                need = 0;
                int k = M.rd(M.u, (char *)rb, sizeof rb);
                if (k <= 0) {
                    int end = k == 0 ? http_resp_eof(&r) : -1;
                    net_close();
                    if (end == HTTP_END) break;
                    if (reused && !got && !stop_req) goto again;
                    return stop_req ? -4 : -5;
                }
                rhave = k;
                roff = 0;
                got = 1;
            }
            const unsigned char *b;
            size_t used, bl;
            int ev = http_resp_feed(&r, rb + roff, (size_t)(rhave - roff), &used, &b, &bl);
            roff += (int)used;
            if (ev == HTTP_NEED) { need = 1; continue; }
            if (ev == HTTP_E2BIG) { x->cut = 1; net_close(); break; }
            if (ev < 0) { net_close(); return -71; }
            if (ev == HTTP_HEAD) { x->status = r.status; snprintf(x->location, sizeof x->location, "%s", r.location); continue; }
            if (ev == HTTP_DATA) {
                if (x->rlen + bl + 1 > cap) {
                    u32 nc = (x->rlen + (u32)bl + 1) * 2;
                    char *nb = realloc(x->rbody, nc);
                    if (!nb) { net_close(); return -12; }
                    x->rbody = nb;
                    cap = nc;
                }
                memcpy(x->rbody + x->rlen, b, bl);
                x->rlen += (u32)bl;
                x->rbody[x->rlen] = 0;
                continue;
            }
            if (r.close) net_close();
            break;
        }
        return 0;
again:;
    }
    return -5;
}

/* ---- the files ---- */
static char *z_load(void *u, const char *p, u32 max, u32 *len) { (void)u; return zslurp(p, max, len); }
static int z_save(void *u, const char *p, const char *d, u32 n)
{
    (void)u;
    char t[ZPATH_MAX];
    if (strlen(p) + 5 >= sizeof t) return -ENAMETOOLONG;
    snprintf(t, sizeof t, "%s.new", p);
    sys_unlink(t);
    int fd = sys_open(t, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) return fd;
    int w = n ? sys_write(fd, d, n) : 0;
    sys_close(fd);
    if (w != (int)n) { sys_unlink(t); return w < 0 ? w : -EIO; }
    int r = sys_rename(t, p);
    if (r < 0) sys_unlink(t);
    return r;
}
static int z_remove(void *u, const char *p) { (void)u; return sys_unlink(p); }
static int z_stat(void *u, const char *p, u32 *mt, u32 *sz, int *dir)
{
    (void)u;
    struct ustat s;
    int r = sys_stat(p, &s);
    if (r < 0) return r;
    *mt = s.mtime;
    *sz = s.size;
    *dir = (s.mode & S_IFMT) == S_IFDIR;
    return 0;
}
static int mk700(const char *p) { int r = sys_mkdir(p); if (r == 0) sys_chmod(p, 0700); return r; }
static int z_mkdir(void *u, const char *p) { (void)u; return mk700(p); }
static int z_list(void *u, const char *d, void (*fn)(void *, const char *, int), void *a)
{
    (void)u;
    struct zdir *D = zdir_open(d);
    if (!D) return -zerrno;
    const struct udirx *x;
    while ((x = zdir_next(D))) {
        if (!strcmp(x->name, ".") || !strcmp(x->name, "..")) continue;
        fn(a, x->name, x->type == 2);
    }
    zdir_close(D);
    return 0;
}
static void z_say(void *u, int level, const char *t)
{
    (void)u;
    if (zmode) { if (level <= 1 || verbose) out("info %s", t); return; }
    if (level == 0 || (level == 1 && !quiet) || verbose) dprintf(2, "calsync: %s\n", t);
}
static int z_stop(void *u) { (void)u; check_stop(); return stop_req; }
static zc_t z_now(void *u) { (void)u; return (zc_t)sys_time(); }
static const struct cal_io IO = { 0, z_http, z_load, z_save, z_remove, z_stat, z_mkdir, z_list, z_say, z_stop, z_now };

/* ---- the passwords ---- */
static void wipe(char *p, u32 n) { volatile char *v = p; while (n--) *v++ = 0; }
static void host_of(const char *url, char *h, int cap)
{
    struct http_url u;
    if (http_url_parse(&u, url) == 0) snprintf(h, (u32)cap, "%s", u.host);
    else h[0] = 0;
}
/* the password of a: 0 one in pw (*typed: asked now; *keep: kept in the keyring if the server takes it), -1 none */
static int password(const struct cal_acct *a, char *pw, int cap, int again, int *typed, int *keep)
{
    char host[HTTP_HOSTMAX + 1];
    host_of(a->url, host, sizeof host);
    *typed = *keep = 0;
    if (a->passcmd && !again) {
        if (ml_passcmd(a->passcmd, pw, cap) == 0) return 0;
        err("%s: the password command failed", a->name);
        return -1;
    }
    if (!again) {
        int r = zkr_get("caldav", a->user, host, pw, cap);
        if (r > 0) { if (verbose) err("%s: the password from the keyring", a->name); return 0; }
    }
    if (zmode) {
        out("password %s %s %s", a->name, a->user, host);
        char l[320];
        for (;;) {
            int n = in_line(l, sizeof l, -1);
            if (n == -2) return -1;
            if (n < 0) continue;
            if (!strcmp(l, "stop")) { stop_req = 1; return -1; }
            if (!strcmp(l, "skip")) return -1;
            if (!strncmp(l, "password ", 9) && (l[9] == '0' || l[9] == '1') && l[10] == ' ') {
                snprintf(pw, (u32)cap, "%s", l + 11);
                *keep = l[9] == '1';
                *typed = 1;
                wipe(l, sizeof l);
                return pw[0] ? 0 : -1;
            }
        }
    }
    if (!sys_isatty(0)) return -1;
    char q[200];
    snprintf(q, sizeof q, "Password for %s on %s: ", a->user, host);
    if (read_secret(q, pw, cap) < 0 || !pw[0]) return -1;
    *typed = 1;
    char yn[8];
    dprintf(2, "Keep it in your keyring? [y/N] ");
    int k = sys_read(0, yn, sizeof yn - 1);
    *keep = k > 0 && (yn[0] == 'y' || yn[0] == 'Y');
    return 0;
}

static int sync_one(const struct cal_cfg *c, const struct cal_acct *a, const char *only)
{
    struct cal_res r;
    char pw[256] = "";
    int typed = 0, keep = 0, have = 0;
    if (!a->sub && a->user) {
        if (password(a, pw, sizeof pw, 0, &typed, &keep) < 0) {
            if (zmode) out("error %s no password", a->name);
            else err("%s: no password (zenith-calendar's \"Remember the password\", passcmd, or run calsync in a terminal)", a->name);
            return -1;
        }
        have = 1;
    }
    int rc;
    for (int tries = 0;; tries++) {
        if (!quiet && !zmode) err("%s: syncing", a->name);
        rc = cal_sync(&IO, store, c, a, have ? pw : 0, only, &r);
        if (!r.auth || tries >= 2 || stop_req) break;
        if (zmode) out("refused %s", a->name);
        else err("%s: the server refused the password", a->name);
        wipe(pw, sizeof pw);
        if (password(a, pw, sizeof pw, 1, &typed, &keep) < 0) break;
    }
    if (!r.auth && rc == 0 && typed && keep) {
        char host[HTTP_HOSTMAX + 1];
        host_of(a->url, host, sizeof host);
        int k = zkr_put("caldav", a->user, host, pw);
        if (k < 0) err("%s: the password could not be kept in the keyring: %s", a->name, zkr_why(k));
        else if (zmode || verbose) err("%s: the password kept in the keyring", a->name);
    }
    wipe(pw, sizeof pw);
    if (zmode) {
        if (rc < 0) out("error %s %s", a->name, r.err[0] ? r.err : stop_req ? "cancelled" : "failed");
        out("done %s %d %d %d %d", a->name, r.in, r.out, r.gone, r.conflicts);
    } else if (rc < 0)
        dprintf(2, "calsync: %s\n", r.err[0] ? r.err : stop_req ? "cancelled" : "failed");
    else if (!quiet && (r.in || r.out || r.gone || r.conflicts))
        dprintf(2, "calsync: %s: %d in, %d out, %d removed%s\n", a->name, r.in, r.out, r.gone, r.conflicts ? ", conflicts kept" : "");
    return rc;
}

/* ---- the lock (two syncs never at once) ---- */
static char lockp[ZPATH_MAX];
static int lock(void)
{
    snprintf(lockp, sizeof lockp, "%s/.lock", store);
    for (int t = 0; t < 2; t++) {
        int fd = sys_open(lockp, O_WRONLY | O_CREAT | O_EXCL);
        if (fd >= 0) {
            char b[16];
            int n = snprintf(b, sizeof b, "%d\n", sys_getpid());
            sys_write(fd, b, (u32)n);
            sys_close(fd);
            return 0;
        }
        char *o = zslurp(lockp, 64, 0);
        int pid = o ? atoi(o) : 0;
        free(o);
        if (pid > 0 && sys_killsig(pid, 0) >= 0) return -1;
        sys_unlink(lockp);              /* (its sync ended without removing it) */
    }
    return -1;
}

/* ---- import and export ---- */
struct imp { const char *dir; int n, bad; };
static void imp_one(void *u, const char *uid, const char *t, u32 n)
{
    struct imp *m = u;
    char nm[80], p[ZPATH_MAX];
    ical_fname(nm, sizeof nm, uid);
    if (strlen(m->dir) + strlen(nm) + 2 > sizeof p) { m->bad++; return; }
    snprintf(p, sizeof p, "%s/%s", m->dir, nm);
    if (z_save(0, p, t, n) < 0) m->bad++;
    else m->n++;
}
static int readonly_folder(const char *dir)
{
    char p[ZPATH_MAX];
    snprintf(p, sizeof p, "%s/.caldav", dir);
    char *t = zslurp(p, 1u << 20, 0);
    int ro = t && (strstr(t, "\nreadonly 1") || strstr(t, "\nkind subscription"));
    free(t);
    return ro;
}
static int folder_ok(const char *f)
{
    return f[0] && f[0] != '.' && !strchr(f, '/') && strlen(f) < 80;
}
static int do_import(const char *file, const char *folder)
{
    char dir[ZPATH_MAX];
    if (!folder_ok(folder)) { dprintf(2, "calsync: %s: not a calendar's folder name\n", folder); return 2; }
    snprintf(dir, sizeof dir, "%s/%s", store, folder);
    u32 len;
    char *t = zslurp(file, 4u << 20, &len);
    if (!t) { dprintf(2, "calsync: %s: %s\n", file, zwhy("cannot read")); return 1; }
    cal_mkdirs(store, mk700);
    struct ustat st;
    if (sys_stat(dir, &st) < 0) {
        z_mkdir(0, dir);
        char p[ZPATH_MAX];
        snprintf(p, sizeof p, "%s/displayname", dir);
        z_save(0, p, folder, (u32)strlen(folder));
    }
    if (readonly_folder(dir)) { free(t); dprintf(2, "calsync: %s: a read-only calendar\n", folder); return 1; }
    struct imp m = { dir, 0, 0 };
    int k = ical_split(t, len, imp_one, &m);
    free(t);
    if (k < 0) { dprintf(2, "calsync: %s: not an iCalendar file\n", file); return 1; }
    if (zmode) out("done import %d %d", m.n, m.bad);
    else dprintf(2, "calsync: %d event%s imported into %s%s\n", m.n, m.n == 1 ? "" : "s", folder, m.bad ? " (some could not be written)" : "");
    return m.bad ? 1 : 0;
}
struct exp { const char *dir; struct ical_join j; };
static void exp_one(void *u, const char *name, int isdir)
{
    struct exp *x = u;
    int l = (int)strlen(name);
    if (isdir || name[0] == '.' || l < 5 || strcmp(name + l - 4, ".ics")) return;
    char p[ZPATH_MAX];
    snprintf(p, sizeof p, "%s/%s", x->dir, name);
    u32 len;
    char *t = zslurp(p, CAL_EVMAX, &len);
    if (t) ical_join_add(&x->j, t, len);
    free(t);
}
static int do_export(const char *folder, const char *file)
{
    char dir[ZPATH_MAX];
    if (!folder_ok(folder)) { dprintf(2, "calsync: %s: not a calendar's folder name\n", folder); return 2; }
    snprintf(dir, sizeof dir, "%s/%s", store, folder);
    struct exp x;
    x.dir = dir;
    ical_join_init(&x.j);
    if (z_list(0, dir, exp_one, &x) < 0) { dprintf(2, "calsync: %s: %s\n", folder, zwhy("cannot read")); free(ical_join_end(&x.j, 0)); return 1; }
    int nev = x.j.nev;
    u32 len;
    char *t = ical_join_end(&x.j, &len);
    if (!t) { dprintf(2, "calsync: out of memory\n"); return 1; }
    int r = !strcmp(file, "-") ? (sys_write(1, t, len) == (int)len ? 0 : -EIO) : z_save(0, file, t, len);
    free(t);
    if (r < 0) { dprintf(2, "calsync: %s: %s\n", file, zstrerror(r) ? zstrerror(r) : "cannot write"); return 1; }
    if (zmode) out("done export %d", nev);
    else if (strcmp(file, "-")) dprintf(2, "calsync: %d event%s written to %s\n", nev, nev == 1 ? "" : "s", file);
    return 0;
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    const char *only = 0;
    int c;
    while ((c = zoptget(argc, argv, "vqZo:", USAGE)) != -1) {
        if (c == 'v') verbose = 1;
        else if (c == 'q') quiet = 1;
        else if (c == 'Z') zmode = 1;
        else if (c == 'o') only = zoptval;
    }
    const char *h = getenv("HOME");
    if (!h || !*h || strlen(h) > 180) { dprintf(2, "calsync: no HOME\n"); return 1; }
    snprintf(store, sizeof store, "%s/.local/share/calendar", h);
    snprintf(accpath, sizeof accpath, "%s/.config/calendar/accounts", h);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, on_int);
    L.say = link_say;
    L.wait = wait_hook;
    int n = argc - zoptnext;
    char **a = argv + zoptnext;
    if (n >= 1 && !strcmp(a[0], "import")) { if (n != 3) zusage(USAGE); return do_import(a[1], a[2]); }
    if (n >= 1 && !strcmp(a[0], "export")) { if (n != 3) zusage(USAGE); return do_export(a[1], a[2]); }
    int pr = getpriority(PRIO_PROCESS, 0);  /* (one level lower, as wget: the handshake's arithmetic) */
    if (pr < 19) setpriority(PRIO_PROCESS, 0, pr + 1);
    u32 len;
    char *t = zslurp(accpath, 1u << 16, &len), e[160];
    struct cal_cfg cfg;
    if (!t) {
        if (zmode) out("end 0");
        else if (!quiet) dprintf(2, "calsync: no accounts yet (%s)\n", accpath);
        return 0;
    }
    if (cal_cfg_parse(&cfg, t, e, sizeof e) < 0) {
        if (zmode) out("error - %s: %s", accpath, e);
        dprintf(2, "calsync: %s: %s\n", accpath, e);
        cal_cfg_free(&cfg);
        if (zmode) out("end 1");
        return 1;
    }
    struct ustat st;
    if (sys_stat(accpath, &st) == 0 && st.uid != (u32)sys_getuid()) {
        dprintf(2, "calsync: %s: not your file\n", accpath);
        cal_cfg_free(&cfg);
        return 1;
    }
    char ofolder[80] = "";
    if (only) {                         /* one calendar: its account from its state */
        char p[ZPATH_MAX];
        if (!folder_ok(only)) zusage(USAGE);
        snprintf(p, sizeof p, "%s/%s/.caldav", store, only);
        char *s = zslurp(p, 1u << 20, 0), *ac = s ? strstr(s, "\naccount ") : 0;
        if (ac) {
            ac += 9;
            int k = 0;
            while (ac[k] && ac[k] != '\n' && k < (int)sizeof ofolder - 1) k++;
            memcpy(ofolder, ac, (u32)k);
            ofolder[k] = 0;
        } else if (s && strstr(s, "\nkind subscription"))
            snprintf(ofolder, sizeof ofolder, "%s", only);
        free(s);
        if (!ofolder[0]) {              /* a local calendar: nothing to sync */
            cal_cfg_free(&cfg);
            if (zmode) out("end 0");
            return 0;
        }
    }
    cal_mkdirs(store, mk700);
    if (lock() < 0) {
        if (zmode) { out("error - another sync is running"); out("end 1"); }
        else dprintf(2, "calsync: another sync is running (%s)\n", lockp);
        cal_cfg_free(&cfg);
        return 1;
    }
    int failed = 0;
    for (int i = 0; i < cfg.n && !stop_req; i++) {
        int want = n == 0 && !only;
        for (int k = 0; k < n; k++) if (!strcmp(a[k], cfg.a[i].name)) want = 1;
        if (only && !strcmp(ofolder, cfg.a[i].name)) want = 1;
        if (!want) continue;
        if (sync_one(&cfg, &cfg.a[i], only && !cfg.a[i].sub ? only : 0) < 0) failed++;
    }
    for (int k = 0; k < n; k++) {
        int found = 0;
        for (int i = 0; i < cfg.n; i++) found |= !strcmp(a[k], cfg.a[i].name);
        if (!found) { err("%s: no such account or subscription", a[k]); failed++; }
    }
    net_close();
    sys_unlink(lockp);
    cal_cfg_free(&cfg);
    if (zmode) out("end %d", failed);
    return failed ? 1 : 0;
}
