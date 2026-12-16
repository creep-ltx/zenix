/* SPDX-License-Identifier: GPL-2.0-only */
/* The sync (DESIGN D80, docs/d80-calendar.md 7; cal.h): one CalDAV account (its calendars found through
 * /.well-known/caldav, the principal and the calendar home; each calendar's changes by its sync-token or a full
 * listing; fetched by calendar-multiget; local changes sent with If-Match / If-None-Match; the server wins a conflict,
 * the local version kept in .conflicts/) or one subscription (GET with If-None-Match / If-Modified-Since). Every
 * request and file goes through the program's hooks (struct cal_io): calsync's sockets and files on Zenix, the PC's in
 * tools/host/cal-client.c. The state of a calendar is its .caldav file (4.2), written after each calendar. */
#include "cal.h"

#define BATCH 20                        /* hrefs a multiget */
#define LISTMAX (1u << 20)              /* a listing's answer (getetag only) */

struct sitem { char *href; char etag[96]; char file[64]; u32 mtime, size; unsigned char seen, gone; };
struct state {
    int sub;
    char account[CAL_NAMEMAX + 1];
    char url[HTTP_HOSTMAX + HTTP_PATHMAX + 16];
    int readonly;
    char ctag[96], token[256], etag[96], modified[64];
    struct sitem *it;
    int n, cap;
};
struct ctx {
    const struct cal_io *io;
    const char *store;
    const struct cal_cfg *cfg;
    const struct cal_acct *a;
    const char *auth;
    struct cal_res *r;
    int changes;                        /* since the state was last written */
};

static void say(struct ctx *c, int level, const char *fmt, ...)
{
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (c->io->say) c->io->say(c->io->u, level, b);
}
static int stopped(struct ctx *c) { return c->io->stop && c->io->stop(c->io->u); }
static void http_free(struct cal_http *x) { free(x->rbody); x->rbody = 0; x->rlen = 0; }
/* one exchange -> its status, < 0 the network (said into r->err) */
static int req(struct ctx *c, const struct http_url *u, const char *method, const char *extra, const char *ctype,
               const char *body, u32 blen, u32 limit, struct cal_http *x)
{
    memset(x, 0, sizeof *x);
    if (stopped(c)) { snprintf(c->r->err, sizeof c->r->err, "cancelled"); return -4; }
    x->method = method;
    x->extra = extra;
    x->ctype = ctype;
    x->body = body;
    x->blen = blen;
    x->limit = limit;
    char t[HTTP_HOSTMAX + HTTP_PATHMAX + 16];
    dav_urltext(t, sizeof t, u);
    say(c, 2, "%s %s", method, t);
    int e = c->io->http(c->io->u, u, c->auth, x);
    if (e < 0) {
        if (!c->r->err[0]) snprintf(c->r->err, sizeof c->r->err, "%s: %s", u->host, e == -4 ? "cancelled" : "no answer");
        return e;
    }
    say(c, 2, "  %d%s%s", x->status, x->etag[0] ? " etag " : "", x->etag);
    if (x->status == 401) {
        c->r->auth = 1;
        snprintf(c->r->err, sizeof c->r->err, "%s: the server refused the user name or password", u->host);
    }
    return x->status;
}
static int ok2(int st) { return st >= 200 && st < 300; }
static const char *path(char *b, int cap, const char *a, const char *x, const char *y)
{
    snprintf(b, (u32)cap, "%s%s%s%s%s", a, x ? "/" : "", x ? x : "", y ? "/" : "", y ? y : "");
    return b;
}

/* ---------------------------------------------------------------- the state file */
static void st_free(struct state *s)
{
    for (int i = 0; i < s->n; i++) free(s->it[i].href);
    free(s->it);
    memset(s, 0, sizeof *s);
}
static struct sitem *st_add(struct state *s, const char *href)
{
    if (s->n == s->cap) {
        int nc = s->cap ? s->cap * 2 : 32;
        struct sitem *ni = realloc(s->it, (u32)nc * sizeof *ni);
        if (!ni) return 0;
        s->it = ni;
        s->cap = nc;
    }
    struct sitem *i = &s->it[s->n];
    memset(i, 0, sizeof *i);
    i->href = malloc(strlen(href) + 1);
    if (!i->href) return 0;
    strcpy(i->href, href);
    strcpy(i->etag, "-");
    s->n++;
    return i;
}
static struct sitem *st_find(struct state *s, const char *href)
{
    for (int i = 0; i < s->n; i++) if (!s->it[i].gone && !strcmp(s->it[i].href, href)) return &s->it[i];
    return 0;
}
static struct sitem *st_file(struct state *s, const char *f)
{
    for (int i = 0; i < s->n; i++) if (!s->it[i].gone && !strcmp(s->it[i].file, f)) return &s->it[i];
    return 0;
}
static void word(char **p, char *out, int cap)
{
    char *s = *p;
    while (*s == ' ') s++;
    int n = 0;
    while (*s && *s != ' ') { if (n < cap - 1) out[n++] = *s; s++; }
    out[n] = 0;
    *p = s;
}
static void st_load(struct ctx *c, const char *folder, struct state *s)
{
    char p[256];
    memset(s, 0, sizeof *s);
    u32 len;
    char *t = c->io->load(c->io->u, path(p, sizeof p, c->store, folder, ".caldav"), 1u << 20, &len);
    for (char *l = t; l && *l;) {
        char *e = strchr(l, '\n');
        if (e) *e = 0;
        char *v = strchr(l, ' ');
        if (v) *v++ = 0;
        else v = l + strlen(l);
        if (!strcmp(l, "kind")) s->sub = !strcmp(v, "subscription");
        else if (!strcmp(l, "account")) snprintf(s->account, sizeof s->account, "%s", v);
        else if (!strcmp(l, "url")) snprintf(s->url, sizeof s->url, "%s", v);
        else if (!strcmp(l, "readonly")) s->readonly = atoi(v);
        else if (!strcmp(l, "ctag")) snprintf(s->ctag, sizeof s->ctag, "%s", v);
        else if (!strcmp(l, "token")) snprintf(s->token, sizeof s->token, "%s", v);
        else if (!strcmp(l, "etag")) snprintf(s->etag, sizeof s->etag, "%s", v);
        else if (!strcmp(l, "modified")) snprintf(s->modified, sizeof s->modified, "%s", v);
        else if (!strcmp(l, "i")) {
            char href[HTTP_PATHMAX + 1], etag[96], file[64], mt[16], sz[16];
            char *q = v;
            word(&q, href, sizeof href); word(&q, etag, sizeof etag); word(&q, file, sizeof file);
            word(&q, mt, sizeof mt); word(&q, sz, sizeof sz);
            if (href[0] && file[0] && file[0] != '.' && !strchr(file, '/')) {
                struct sitem *i = st_add(s, href);
                if (i) {
                    snprintf(i->etag, sizeof i->etag, "%s", etag[0] ? etag : "-");
                    snprintf(i->file, sizeof i->file, "%s", file);
                    i->mtime = (u32)strtoul(mt, 0, 10);
                    i->size = (u32)strtoul(sz, 0, 10);
                }
            }
        }
        l = e ? e + 1 : 0;
    }
    free(t);
}
static int st_save(struct ctx *c, const char *folder, const struct state *s)
{
    struct cbuf b;
    char p[256];
    cb_init(&b);
    cb_puts(&b, "# calsync's state of this calendar (docs/d80-calendar.md 4.2): do not edit\ncaldav 1\n");
    if (s->sub) cb_puts(&b, "kind subscription\n");
    if (s->account[0]) cb_printf(&b, "account %s\n", s->account);
    if (s->url[0]) cb_printf(&b, "url %s\n", s->url);
    cb_printf(&b, "readonly %d\n", s->readonly);
    if (s->ctag[0]) cb_printf(&b, "ctag %s\n", s->ctag);
    if (s->token[0]) cb_printf(&b, "token %s\n", s->token);
    if (s->etag[0]) cb_printf(&b, "etag %s\n", s->etag);
    if (s->modified[0]) cb_printf(&b, "modified %s\n", s->modified);
    for (int i = 0; i < s->n; i++) {
        const struct sitem *x = &s->it[i];
        if (x->gone) continue;
        cb_puts(&b, "i ");
        cb_puts(&b, x->href);
        cb_printf(&b, " %s %s %u %u\n", x->etag[0] ? x->etag : "-", x->file, x->mtime, x->size);
    }
    int r = b.nomem ? -12 : c->io->save(c->io->u, path(p, sizeof p, c->store, folder, ".caldav"), b.p, b.n);
    cb_free(&b);
    c->changes = 0;
    return r;
}
/* a value safe for one word of the state file (ETags hold quotes, never spaces in practice) */
static void oneword(char *d, int cap, const char *s)
{
    int n = 0;
    for (; *s && n < cap - 1; s++) d[n++] = (unsigned char)*s <= ' ' ? '_' : *s;
    d[n] = 0;
    if (!n && cap > 1) { d[0] = '-'; d[1] = 0; }
}

/* ---------------------------------------------------------------- the folder's files */
struct lfile { char name[64]; u32 mtime, size; int known; };
struct scan { struct ctx *c; const char *folder; struct lfile *f; int n, cap; };
static void scan_one(void *a, const char *name, int isdir)
{
    struct scan *s = a;
    int l = (int)strlen(name);
    if (isdir || name[0] == '.' || l < 5 || l >= 64 || strcmp(name + l - 4, ".ics")) return;
    if (s->n == s->cap) {
        int nc = s->cap ? s->cap * 2 : 32;
        struct lfile *nf = realloc(s->f, (u32)nc * sizeof *nf);
        if (!nf) return;
        s->f = nf;
        s->cap = nc;
    }
    struct lfile *f = &s->f[s->n];
    char p[256];
    int dir;
    memset(f, 0, sizeof *f);
    strcpy(f->name, name);
    if (s->c->io->stat(s->c->io->u, path(p, sizeof p, s->c->store, s->folder, name), &f->mtime, &f->size, &dir) == 0 && !dir)
        s->n++;
}
static int stamp(struct ctx *c, const char *folder, const char *name, u32 *mt, u32 *sz)
{
    char p[256];
    int dir;
    return c->io->stat(c->io->u, path(p, sizeof p, c->store, folder, name), mt, sz, &dir);
}
static void conflict_copy(struct ctx *c, const char *folder, const char *name)
{
    char p[256], q[256], d[200];
    u32 len;
    char *t = c->io->load(c->io->u, path(p, sizeof p, c->store, folder, name), CAL_EVMAX, &len);
    if (!t) return;
    snprintf(d, sizeof d, "%s/.conflicts", folder);
    c->io->mkdir(c->io->u, path(q, sizeof q, c->store, d, 0));
    c->io->save(c->io->u, path(q, sizeof q, c->store, d, name), t, len);
    free(t);
    c->r->conflicts++;
    say(c, 0, "%s: %s changed here and on the server: the server's kept, yours in %s/.conflicts", folder, name, folder);
}
/* a file name for an href new here: its last part if it is a plain one, else made from its hash */
static void name_for(struct state *s, const char *href, char *out, int cap)
{
    const char *b = strrchr(href, '/');
    b = b ? b + 1 : href;
    int n = (int)strlen(b), ok = n >= 5 && n < 60 && !strcmp(b + n - 4, ".ics") && b[0] != '.';
    for (int i = 0; ok && i < n; i++) {
        char ch = b[i];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '@' || ch == '.' ||
              ch == '_' || ch == '-'))
            ok = 0;
    }
    if (ok && !st_file(s, b)) { snprintf(out, (u32)cap, "%s", b); return; }
    unsigned h = 2166136261u;
    for (const char *p = href; *p; p++) h = (h ^ (unsigned char)*p) * 16777619u;
    for (int k = 0; k < 100; k++, h++) {
        snprintf(out, (u32)cap, "h%08x.ics", h);
        if (!st_file(s, out)) return;
    }
}

/* ---------------------------------------------------------------- one calendar */
static void store_event(struct ctx *c, const char *folder, struct state *s, struct lfile *lf, int nlf, const char *href,
                        const char *etag, const char *data, u32 dlen)
{
    char p[256], nm[64];
    if (!data || !dlen || dlen > CAL_EVMAX) return;
    struct sitem *it = st_find(s, href);
    if (it) snprintf(nm, sizeof nm, "%s", it->file);
    else name_for(s, href, nm, sizeof nm);
    for (int k = 0; k < nlf; k++)       /* changed here too: the server wins, ours kept */
        if (!strcmp(lf[k].name, nm) && (!it || lf[k].mtime != it->mtime || lf[k].size != it->size)) conflict_copy(c, folder, nm);
    if (c->io->save(c->io->u, path(p, sizeof p, c->store, folder, nm), data, dlen) < 0) {
        say(c, 0, "%s/%s: cannot be written", folder, nm);
        c->r->failed++;
        return;
    }
    if (!it && !(it = st_add(s, href))) return;
    snprintf(it->file, sizeof it->file, "%s", nm);
    oneword(it->etag, sizeof it->etag, etag && *etag ? etag : "-");
    stamp(c, folder, nm, &it->mtime, &it->size);
    for (int k = 0; k < nlf; k++)       /* (written now: not a change here to send) */
        if (!strcmp(lf[k].name, nm)) { lf[k].mtime = it->mtime; lf[k].size = it->size; lf[k].known = 1; }
    c->r->in++;
    if (++c->changes >= 20) st_save(c, folder, s);
}
/* the hrefs fetched (multiget, else GET each) and written */
static int fetch(struct ctx *c, const char *folder, struct state *s, const struct http_url *cal, char **hrefs, int n,
                 struct lfile *lf, int nlf)
{
    int mg = 1;
    for (int i = 0; i < n && !stopped(c); i += BATCH) {
        int k = n - i < BATCH ? n - i : BATCH;
        struct cal_http x;
        if (mg) {
            struct cbuf b;
            cb_init(&b);
            dav_body_multiget(&b, hrefs + i, k);
            int st = b.nomem ? -12 : req(c, cal, "REPORT", "Depth: 1\r\n", "application/xml; charset=utf-8", b.p, b.n, CAL_MSMAX, &x);
            cb_free(&b);
            if (st < 0 || st == 401) { http_free(&x); return -1; }
            struct dav_ms m;
            if (st == 207 && dav_multistatus(&m, x.rbody, x.rlen) == 0) {
                for (int j = 0; j < m.n; j++) {
                    struct dav_item *d = &m.it[j];
                    struct http_url u;
                    char hn[HTTP_PATHMAX + 1];
                    if (d->status != 200 || dav_resolve(&u, cal, d->href, DR_UNDER) < 0) continue;
                    if (d->flags & DI_BIG) { say(c, 0, "%s: an event over %u KB left out", folder, CAL_EVMAX >> 10); continue; }
                    dav_hnorm(hn, sizeof hn, u.path);
                    store_event(c, folder, s, lf, nlf, hn, d->etag, d->data, d->dlen);
                }
                dav_ms_free(&m);
                http_free(&x);
                continue;
            }
            http_free(&x);
            mg = 0;
            say(c, 1, "%s: the server does not take calendar-multiget: one at a time", folder);
        }
        for (int j = i; j < i + k && !stopped(c); j++) {
            struct http_url u;
            if (dav_resolve(&u, cal, hrefs[j], DR_UNDER) < 0) continue;
            int st = req(c, &u, "GET", 0, 0, 0, 0, CAL_EVMAX, &x);
            if (st < 0 || st == 401) { http_free(&x); return -1; }
            char hn[HTTP_PATHMAX + 1];
            dav_hnorm(hn, sizeof hn, u.path);
            if (st == 200 && !x.cut) store_event(c, folder, s, lf, nlf, hn, x.etag, x.rbody, x.rlen);
            http_free(&x);
        }
    }
    return 0;
}
static int listed_add(char ***v, int *n, int *cap, const char *h)
{
    for (int i = 0; i < *n; i++) if (!strcmp((*v)[i], h)) return 0;
    if (*n == *cap) {
        int nc = *cap ? *cap * 2 : 64;
        char **nv = realloc(*v, (u32)nc * sizeof *nv);
        if (!nv) return -1;
        *v = nv;
        *cap = nc;
    }
    (*v)[*n] = malloc(strlen(h) + 1);
    if (!(*v)[*n]) return -1;
    strcpy((*v)[(*n)++], h);
    return 0;
}
static void list_free(char **v, int n) { for (int i = 0; i < n; i++) free(v[i]); free(v); }

static int put_one(struct ctx *c, const char *folder, struct state *s, const struct http_url *cal, struct lfile *f,
                   struct sitem *it)
{
    char p[256], extra[160], hn[HTTP_PATHMAX + 1];
    u32 len, mt = f->mtime, sz = f->size;
    char *t = c->io->load(c->io->u, path(p, sizeof p, c->store, folder, f->name), CAL_EVMAX, &len);
    if (!t) { say(c, 0, "%s/%s: cannot be read", folder, f->name); c->r->failed++; return 0; }
    struct http_url u;
    if (it) {
        if (dav_resolve(&u, cal, it->href, DR_UNDER) < 0) { free(t); return 0; }
        if (strcmp(it->etag, "-")) snprintf(extra, sizeof extra, "If-Match: %s\r\n", it->etag);
        else extra[0] = 0;
    } else {
        if (dav_resolve(&u, cal, f->name, DR_UNDER) < 0) { free(t); return 0; }
        snprintf(extra, sizeof extra, "If-None-Match: *\r\n");
    }
    struct cal_http x;
    int st = req(c, &u, "PUT", extra, "text/calendar; charset=utf-8", t, len, 65536, &x);
    free(t);
    if (st < 0 || st == 401) { http_free(&x); return -1; }
    dav_hnorm(hn, sizeof hn, u.path);
    if (ok2(st)) {
        if (!it && !(it = st_add(s, hn))) { http_free(&x); return 0; }
        snprintf(it->file, sizeof it->file, "%s", f->name);
        oneword(it->etag, sizeof it->etag, x.etag[0] ? x.etag : "-");
        it->mtime = mt;
        it->size = sz;
        c->r->out++;
        if (++c->changes >= 20) st_save(c, folder, s);
    } else if (st == 412 && it) {      /* changed on the server meanwhile: the server wins */
        http_free(&x);
        char *h[1] = { it->href };
        struct lfile one = *f;
        one.mtime = it->mtime + 1;      /* (so that store_event keeps ours as a conflict) */
        return fetch(c, folder, s, cal, h, 1, &one, 1);
    } else if (st == 412) {
        say(c, 0, "%s/%s: the server has an event of that name already: not sent", folder, f->name);
        c->r->failed++;
    } else if (st == 403 || st == 405) {
        say(c, 0, "%s: the server does not allow changes to this calendar (%s not sent)", folder, f->name);
        s->readonly = 1;
        c->r->failed++;
    } else {
        say(c, 0, "%s/%s: the server answered %d", folder, f->name, st);
        c->r->failed++;
    }
    http_free(&x);
    return 0;
}

/* one calendar: folder in the store, cal its URL, the home's view of it (token, ctag; 0: not known) */
static int sync_cal(struct ctx *c, const char *folder, const struct http_url *cal, const struct dav_item *home, int rw)
{
    struct state s;
    struct scan sc = { c, folder, 0, 0, 0 };
    char p[256];
    int rc = 0;
    st_load(c, folder, &s);
    snprintf(s.account, sizeof s.account, "%s", c->a->name);
    dav_urltext(s.url, sizeof s.url, cal);
    s.readonly = !rw;
    c->io->list(c->io->u, path(p, sizeof p, c->store, folder, 0), scan_one, &sc);
    int inb = c->r->in, outb = c->r->out, goneb = c->r->gone;
    /* here: new, changed, deleted */
    int local = 0;
    for (int i = 0; i < s.n; i++) {
        struct sitem *it = &s.it[i];
        it->seen = 0;
        for (int k = 0; k < sc.n; k++)
            if (!strcmp(sc.f[k].name, it->file)) {
                sc.f[k].known = 1;
                it->seen = 1;
                if (sc.f[k].mtime != it->mtime || sc.f[k].size != it->size) local = 1;
            }
        if (!it->seen) local = 1;
    }
    for (int k = 0; k < sc.n; k++) if (!sc.f[k].known) local = 1;
    int remote = 1;
    if (home && home->token && home->token[0] && !strcmp(home->token, s.token)) remote = 0;
    else if (home && (!home->token || !home->token[0]) && home->ctag[0] && !strcmp(home->ctag, s.ctag)) remote = 0;
    if (!remote && !local) { say(c, 1, "%s: no changes", folder); goto done; }
    if (remote) {
        char **ch = 0, **all = 0;
        int nch = 0, cch = 0, nall = 0, call = 0, full = 1;
        struct cal_http x;
        struct dav_ms m;
        if (s.token[0]) {               /* what changed since the token */
            struct cbuf b;
            cb_init(&b);
            dav_body_sync(&b, s.token);
            int st = b.nomem ? -12 : req(c, cal, "REPORT", "Depth: 0\r\n", "application/xml; charset=utf-8", b.p, b.n, LISTMAX, &x);
            cb_free(&b);
            if (st < 0 || st == 401) { http_free(&x); rc = -1; goto done; }
            if (st == 207 && dav_multistatus(&m, x.rbody, x.rlen) == 0) {
                full = 0;
                for (int j = 0; j < m.n; j++) {
                    struct http_url u;
                    char hn[HTTP_PATHMAX + 1];
                    if (dav_resolve(&u, cal, m.it[j].href, DR_UNDER) < 0) continue;
                    dav_hnorm(hn, sizeof hn, u.path);
                    struct sitem *it = st_find(&s, hn);
                    if (m.it[j].status == 404) {
                        if (it) {
                            for (int k = 0; k < sc.n; k++)
                                if (!strcmp(sc.f[k].name, it->file) && (sc.f[k].mtime != it->mtime || sc.f[k].size != it->size))
                                    conflict_copy(c, folder, it->file);
                            c->io->remove(c->io->u, path(p, sizeof p, c->store, folder, it->file));
                            it->gone = 1;
                            c->r->gone++;
                        }
                    } else if (!it || strcmp(it->etag, m.it[j].etag[0] ? m.it[j].etag : "?"))
                        listed_add(&ch, &nch, &cch, hn);
                }
                if (m.token[0]) snprintf(s.token, sizeof s.token, "%s", m.token);
                dav_ms_free(&m);
            } else
                say(c, 1, "%s: the sync-token was refused (%d): a full listing", folder, st);
            http_free(&x);
        }
        if (full) {
            /* the events from `past` days back (getetag), and every href (removed ones told apart) */
            struct cbuf b;
            cb_init(&b);
            dav_body_query(&b, c->io->now(c->io->u) - (zc_t)c->cfg->past * 86400);
            int st = b.nomem ? -12 : req(c, cal, "REPORT", "Depth: 1\r\n", "application/xml; charset=utf-8", b.p, b.n, LISTMAX, &x);
            cb_free(&b);
            if (st < 0 || st == 401) { http_free(&x); rc = -1; goto done; }
            char **win = 0;
            int nwin = 0, cwin = 0, qok = 0;
            if (st == 207 && dav_multistatus(&m, x.rbody, x.rlen) == 0) {
                qok = 1;
                for (int j = 0; j < m.n; j++) {
                    struct http_url u;
                    char hn[HTTP_PATHMAX + 1];
                    if (m.it[j].status != 200 || (m.it[j].flags & DI_COLL) || dav_resolve(&u, cal, m.it[j].href, DR_UNDER) < 0) continue;
                    dav_hnorm(hn, sizeof hn, u.path);
                    struct sitem *it = st_find(&s, hn);
                    listed_add(&win, &nwin, &cwin, hn);
                    if (!it || strcmp(it->etag, m.it[j].etag[0] ? m.it[j].etag : "?")) listed_add(&ch, &nch, &cch, hn);
                }
                dav_ms_free(&m);
            } else
                say(c, 1, "%s: calendar-query answered %d", folder, st);
            http_free(&x);
            st = req(c, cal, "PROPFIND", "Depth: 1\r\n", "application/xml; charset=utf-8", dav_body_etags,
                     (u32)strlen(dav_body_etags), LISTMAX, &x);
            if (st < 0 || st == 401) { http_free(&x); list_free(win, nwin); list_free(ch, nch); rc = -1; goto done; }
            if (st == 207 && dav_multistatus(&m, x.rbody, x.rlen) == 0) {
                for (int j = 0; j < m.n; j++) {
                    struct http_url u;
                    char hn[HTTP_PATHMAX + 1];
                    if (m.it[j].status != 200 || (m.it[j].flags & DI_COLL) || dav_resolve(&u, cal, m.it[j].href, DR_UNDER) < 0) continue;
                    dav_hnorm(hn, sizeof hn, u.path);
                    listed_add(&all, &nall, &call, hn);
                    struct sitem *it = st_find(&s, hn);
                    if (it && strcmp(it->etag, m.it[j].etag[0] ? m.it[j].etag : "?")) listed_add(&ch, &nch, &cch, hn);
                    if (!it && !qok) listed_add(&ch, &nch, &cch, hn);   /* (no calendar-query: every one) */
                }
                dav_ms_free(&m);
                for (int i = 0; i < s.n; i++) {          /* in the state, not on the server: removed there */
                    struct sitem *it = &s.it[i];
                    int found = 0;
                    for (int j = 0; j < nall && !found; j++) found = !strcmp(all[j], it->href);
                    if (found || it->gone) continue;
                    for (int k = 0; k < sc.n; k++)
                        if (!strcmp(sc.f[k].name, it->file) && (sc.f[k].mtime != it->mtime || sc.f[k].size != it->size))
                            conflict_copy(c, folder, it->file);
                    c->io->remove(c->io->u, path(p, sizeof p, c->store, folder, it->file));
                    it->gone = 1;
                    c->r->gone++;
                }
            } else
                say(c, 0, "%s: the calendar's listing failed (%d)", folder, st);
            http_free(&x);
            list_free(win, nwin);
            list_free(all, nall);
            if (home && home->token) snprintf(s.token, sizeof s.token, "%s", home->token);
        }
        if (home) snprintf(s.ctag, sizeof s.ctag, "%s", home->ctag);
        if (nch) say(c, 1, "%s: %d to fetch", folder, nch);
        int e = nch ? fetch(c, folder, &s, cal, ch, nch, sc.f, sc.n) : 0;
        list_free(ch, nch);
        if (e < 0) { rc = -1; goto done; }
    }
    /* sent: new and changed here, deleted here */
    for (int k = 0; k < sc.n && !stopped(c); k++) {
        struct lfile *f = &sc.f[k];
        struct sitem *it = st_file(&s, f->name);
        if (it && it->mtime == f->mtime && it->size == f->size) continue;
        if (!it && f->known) continue;  /* (fetched just now) */
        if (s.readonly) { say(c, 0, "%s: a read-only calendar: %s not sent", folder, f->name); continue; }
        if (put_one(c, folder, &s, cal, f, it) < 0) { rc = -1; goto done; }
    }
    for (int i = 0; i < s.n && !stopped(c); i++) {
        struct sitem *it = &s.it[i];
        if (it->gone || it->seen) continue;
        u32 mt, sz;
        if (stamp(c, folder, it->file, &mt, &sz) == 0) continue;    /* (written by a fetch meanwhile) */
        struct http_url u;
        if (dav_resolve(&u, cal, it->href, DR_UNDER) < 0) { it->gone = 1; continue; }
        char extra[160];
        if (strcmp(it->etag, "-")) snprintf(extra, sizeof extra, "If-Match: %s\r\n", it->etag);
        else extra[0] = 0;
        struct cal_http x;
        int st = s.readonly ? 403 : req(c, &u, "DELETE", extra, 0, 0, 0, 65536, &x);
        if (!s.readonly) http_free(&x);
        if (st < 0 || st == 401) { rc = -1; goto done; }
        if (ok2(st) || st == 404 || st == 410) { it->gone = 1; c->r->out++; }
        else if (st == 412) {            /* changed on the server: it comes back */
            char *h[1] = { it->href };
            strcpy(it->etag, "-");
            if (fetch(c, folder, &s, cal, h, 1, 0, 0) < 0) { rc = -1; goto done; }
            say(c, 0, "%s: an event deleted here was changed on the server: it is back", folder);
            c->r->conflicts++;
        } else {
            say(c, 0, "%s: %s could not be deleted on the server (%d)", folder, it->file, st);
            c->r->failed++;
        }
    }
done:
    if (st_save(c, folder, &s) < 0) { say(c, 0, "%s: its state could not be written", folder); c->r->failed++; }
    if (c->r->in - inb || c->r->out - outb || c->r->gone - goneb)
        say(c, 1, "%s: %d in, %d out, %d removed", folder, c->r->in - inb, c->r->out - outb, c->r->gone - goneb);
    st_free(&s);
    free(sc.f);
    return rc;
}

/* ---------------------------------------------------------------- one account */
static int parse_url(struct http_url *u, const char *s)
{
    char t[HTTP_HOSTMAX + HTTP_PATHMAX + 16];
    if (!strncmp(s, "webcal://", 9) || !strncmp(s, "webcals://", 10)) {
        snprintf(t, sizeof t, "https://%s", s + (s[6] == 's' ? 10 : 9));
        s = t;
    }
    return http_url_parse(u, s);
}
/* PROPFIND body at u (Depth d), redirects followed (u becomes where it answered) -> the status, m read when 207 */
static int propfind(struct ctx *c, struct http_url *u, int depth, const char *body, struct dav_ms *m)
{
    memset(m, 0, sizeof *m);
    for (int hop = 0; hop < 4; hop++) {
        struct cal_http x;
        int st = req(c, u, "PROPFIND", depth ? "Depth: 1\r\n" : "Depth: 0\r\n", "application/xml; charset=utf-8", body,
                     (u32)strlen(body), LISTMAX, &x);
        if (st >= 300 && st < 400 && x.location[0] && hop < 3) {
            struct http_url n;
            if (dav_resolve(&n, u, x.location, DR_ANY) < 0) { http_free(&x); return st; }
            say(c, 2, "  to %s", x.location);
            *u = n;
            http_free(&x);
            continue;
        }
        if (st == 207 && dav_multistatus(m, x.rbody, x.rlen) < 0) st = -71;
        http_free(&x);
        return st;
    }
    return -40;
}
static int discover(struct ctx *c, struct http_url *home)
{
    struct http_url u;
    struct dav_ms m;
    if (parse_url(&u, c->a->url) < 0) { snprintf(c->r->err, sizeof c->r->err, "%s: not an http(s) address", c->a->url); return -1; }
    struct http_url start = u;
    int st;
    if (!u.path[0] || !strcmp(u.path, "/")) {
        snprintf(u.path, sizeof u.path, "/.well-known/caldav");
        st = propfind(c, &u, 0, dav_body_principal, &m);
        if (st != 207) { dav_ms_free(&m); u = start; st = propfind(c, &u, 0, dav_body_principal, &m); }
    } else
        st = propfind(c, &u, 0, dav_body_principal, &m);
    if (st != 207) {
        if (!c->r->err[0]) snprintf(c->r->err, sizeof c->r->err, "%s: no CalDAV server found there (%d)", start.host, st);
        dav_ms_free(&m);
        return -1;
    }
    const char *ph = 0, *hh = 0;
    for (int i = 0; i < m.n; i++) {
        if (!ph && m.it[i].principal) ph = m.it[i].principal;
        if (!hh && m.it[i].home) hh = m.it[i].home;
    }
    if (hh && dav_resolve(home, &u, hh, DR_ANY) == 0) { dav_ms_free(&m); return 0; }
    struct http_url pu;
    if (!ph || dav_resolve(&pu, &u, ph, DR_ANY) < 0) {
        snprintf(c->r->err, sizeof c->r->err, "%s: the server named no principal", start.host);
        dav_ms_free(&m);
        return -1;
    }
    dav_ms_free(&m);
    st = propfind(c, &pu, 0, dav_body_home, &m);
    for (int i = 0; st == 207 && i < m.n; i++)
        if (m.it[i].home && dav_resolve(home, &pu, m.it[i].home, DR_ANY) == 0) { dav_ms_free(&m); return 0; }
    dav_ms_free(&m);
    if (!c->r->err[0]) snprintf(c->r->err, sizeof c->r->err, "%s: the server named no calendar home (%d)", start.host, st);
    return -1;
}
static void folder_of(char *out, int cap, const char *acct, const char *calpath)
{
    int n = (int)strlen(calpath);
    while (n > 0 && calpath[n - 1] == '/') n--;
    int b = n;
    while (b > 0 && calpath[b - 1] != '/') b--;
    char id[41];
    int k = 0;
    for (int i = b; i < n && k < 40; i++) {
        char ch = calpath[i];
        id[k++] = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-' ? ch : '_';
    }
    id[k] = 0;
    snprintf(out, (u32)cap, "%s-%s", acct, k ? id : "calendar");
}
static void write_small(struct ctx *c, const char *folder, const char *leaf, const char *text)
{
    char p[256];
    u32 len;
    char *old = c->io->load(c->io->u, path(p, sizeof p, c->store, folder, leaf), 4096, &len);
    if (!old || strcmp(old, text)) c->io->save(c->io->u, p, text, (u32)strlen(text));
    free(old);
}
struct gone { struct ctx *c; char (*seen)[80]; int n; };
static void gone_one(void *a, const char *name, int isdir)    /* a calendar of this account the server no longer has */
{
    struct gone *g = a;
    struct ctx *c = g->c;
    int l = (int)strlen(c->a->name);
    if (!isdir || strncmp(name, c->a->name, (u32)l) || name[l] != '-') return;
    for (int i = 0; i < g->n; i++) if (!strcmp(g->seen[i], name)) return;
    struct state s;
    st_load(c, name, &s);
    if (!s.sub && !strcmp(s.account, c->a->name))
        say(c, 0, "%s: no longer on the server: its folder is kept (remove it by hand)", name);
    st_free(&s);
}
static int account(struct ctx *c, const char *only)
{
    struct http_url home;
    char p[256], acf[64], t[HTTP_HOSTMAX + HTTP_PATHMAX + 32];
    u32 len;
    snprintf(acf, sizeof acf, ".acct-%s", c->a->name);
    char *cached = c->io->load(c->io->u, path(p, sizeof p, c->store, acf, 0), 4096, &len);
    int have = 0;
    if (cached && !strncmp(cached, "home ", 5)) {
        char *e = strchr(cached, '\n');
        if (e) *e = 0;
        have = http_url_parse(&home, cached + 5) == 0;
    }
    free(cached);
    for (int round = 0; round < 2; round++) {
        if (!have) {
            say(c, 1, "%s: finding the calendars", c->a->name);
            if (discover(c, &home) < 0) return -1;
            dav_urltext(t + 5, sizeof t - 6, &home);
            memcpy(t, "home ", 5);
            strcat(t, "\n");
            c->io->save(c->io->u, path(p, sizeof p, c->store, acf, 0), t, (u32)strlen(t));
        }
        struct dav_ms m;
        struct http_url hu = home;
        int st = propfind(c, &hu, 1, dav_body_calendars, &m);
        if (st == 401 || st < 0) { dav_ms_free(&m); return -1; }
        if (st != 207) {
            dav_ms_free(&m);
            if (have && round == 0) { have = 0; c->io->remove(c->io->u, path(p, sizeof p, c->store, acf, 0)); continue; }
            snprintf(c->r->err, sizeof c->r->err, "%s: the calendar home answered %d", home.host, st);
            return -1;
        }
        int rc = 0, ncal = 0;
        char seen[64][80];
        for (int i = 0; i < m.n && !stopped(c); i++) {
            struct dav_item *d = &m.it[i];
            struct http_url cu;
            if (!(d->flags & DI_CALENDAR) || ((d->flags & DI_COMPSET) && !(d->flags & DI_VEVENT))) continue;
            if (dav_resolve(&cu, &hu, d->href, DR_HOST) < 0) continue;
            if (cu.path[0] && cu.path[strlen(cu.path) - 1] != '/' && strlen(cu.path) < sizeof cu.path - 1) strcat(cu.path, "/");
            char folder[80];
            folder_of(folder, sizeof folder, c->a->name, cu.path);
            if (ncal < 64) snprintf(seen[ncal++], sizeof seen[0], "%s", folder);
            if (only && strcmp(only, folder)) continue;
            c->io->mkdir(c->io->u, path(p, sizeof p, c->store, folder, 0));
            if (d->name && d->name[0] && !strchr(d->name, '\n')) write_small(c, folder, "displayname", d->name);
            if (d->color[0] == '#' && strlen(d->color) >= 7) {
                char col[8];
                memcpy(col, d->color, 7);
                col[7] = 0;
                write_small(c, folder, "color", col);
            }
            int rw = !(d->flags & DI_PRIVS) || (d->flags & DI_WRITE);
            say(c, 1, "%s: %s", folder, d->name && d->name[0] ? d->name : "(no name)");
            if (sync_cal(c, folder, &cu, d, rw) < 0) { rc = -1; break; }
        }
        dav_ms_free(&m);
        if (!rc && !only && !stopped(c)) {
            struct gone g = { c, seen, ncal };
            c->io->list(c->io->u, c->store, gone_one, &g);
            say(c, 2, "%s: %d calendars", c->a->name, ncal);
        }
        return rc;
    }
    return -1;
}

/* ---------------------------------------------------------------- one subscription */
static int subscription(struct ctx *c)
{
    struct state s;
    struct http_url u;
    char p[256];
    const char *folder = c->a->name;
    if (parse_url(&u, c->a->url) < 0) { snprintf(c->r->err, sizeof c->r->err, "%s: not an http(s) or webcal address", c->a->url); return -1; }
    st_load(c, folder, &s);
    s.sub = 1;
    s.readonly = 1;
    snprintf(s.url, sizeof s.url, "%s", c->a->url);
    c->io->mkdir(c->io->u, path(p, sizeof p, c->store, folder, 0));
    write_small(c, folder, "displayname", c->a->title && *c->a->title ? c->a->title : c->a->name);
    int rc = -1;
    for (int hop = 0; hop < 4; hop++) {
        char extra[200] = "";
        int n = 0;
        if (s.etag[0]) n += snprintf(extra + n, sizeof extra - (u32)n, "If-None-Match: %s\r\n", s.etag);
        if (s.modified[0]) snprintf(extra + n, sizeof extra - (u32)n, "If-Modified-Since: %s\r\n", s.modified);
        struct cal_http x;
        int st = req(c, &u, "GET", extra, 0, 0, 0, CAL_EVMAX, &x);
        if (st >= 300 && st < 400 && st != 304 && x.location[0] && hop < 3) {
            struct http_url n2;
            int bad = dav_resolve(&n2, &u, x.location, DR_ANY);
            http_free(&x);
            if (bad < 0) break;
            u = n2;
            continue;
        }
        if (st == 304) { say(c, 1, "%s: no changes", folder); rc = 0; }
        else if (st == 200 && x.cut) { snprintf(c->r->err, sizeof c->r->err, "%s: the file is over %u KB", folder, CAL_EVMAX >> 10); }
        else if (st == 200) {
            int cal = 0;
            for (u32 i = 0; i + 15 <= x.rlen && i < 4096 && !cal; i++) cal = !memcmp(x.rbody + i, "BEGIN:VCALENDAR", 15);
            if (!cal) snprintf(c->r->err, sizeof c->r->err, "%s: not an iCalendar file", folder);
            else if (c->io->save(c->io->u, path(p, sizeof p, c->store, folder, "feed.ics"), x.rbody, x.rlen) < 0)
                snprintf(c->r->err, sizeof c->r->err, "%s/feed.ics: cannot be written", folder);
            else {
                oneword(s.etag, sizeof s.etag, x.etag);
                if (!x.etag[0]) s.etag[0] = 0;
                snprintf(s.modified, sizeof s.modified, "%s", x.lastmod);
                c->r->in++;
                say(c, 1, "%s: fetched (%u bytes)", folder, x.rlen);
                rc = 0;
            }
        } else if (st >= 0)
            snprintf(c->r->err, sizeof c->r->err, "%s: the server answered %d", folder, st);
        http_free(&x);
        break;
    }
    st_save(c, folder, &s);
    st_free(&s);
    return rc;
}

int cal_sync(const struct cal_io *io, const char *store, const struct cal_cfg *cfg, const struct cal_acct *a,
             const char *pw, const char *only, struct cal_res *r)
{
    struct ctx c = { io, store, cfg, a, 0, r, 0 };
    char auth[512];
    memset(r, 0, sizeof *r);
    if (!a->sub && a->user && pw) {
        if (!a->insecure && strncmp(a->url, "https://", 8)) {
            snprintf(r->err, sizeof r->err, "%s: a password is sent only over https (or with \"insecure yes\")", a->name);
            return -1;
        }
        if (dav_basic(auth, sizeof auth, a->user, pw) < 0) { snprintf(r->err, sizeof r->err, "the user name or password is too long"); return -1; }
        c.auth = auth;
    }
    io->mkdir(io->u, store);
    int rc = a->sub ? subscription(&c) : account(&c, only);
    volatile char *v = auth;
    for (u32 i = 0; i < sizeof auth; i++) v[i] = 0;
    if (rc < 0 && !r->err[0]) snprintf(r->err, sizeof r->err, "%s: failed", a->name);
    return rc < 0 || r->failed ? -1 : 0;
}
