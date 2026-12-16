/* SPDX-License-Identifier: GPL-2.0-only */
/* CalDAV's words (DESIGN D80, docs/d80-calendar.md 7; cal.h): a small XML reader (elements with their namespaces
 * resolved, attributes, character data, CDATA, the five entities and character references; comments, processing
 * instructions and a DOCTYPE skipped; 64 levels at most), the multistatus answer read into items, the request bodies,
 * the request's head, Basic authorisation, hrefs, and the accounts file. No system calls; every byte untrusted. */
#include "cal.h"

/* ---------------------------------------------------------------- XML */
#define XDEPTH 64
#define XBIND 48
struct xbind { char pfx[16]; int ns, depth; };
struct xstate {
    struct xbind b[XBIND];
    int nb;
    struct { int ns; char name[40]; } st[XDEPTH];
    int depth;
};
static int nsid(const char *uri, u32 n)
{
    static const char *const u[4] = { "DAV:", "urn:ietf:params:xml:ns:caldav", "http://apple.com/ns/ical/",
                                      "http://calendarserver.org/ns/" };
    for (int i = 0; i < 4; i++)
        if (strlen(u[i]) == n && !memcmp(u[i], uri, n)) return i + 1;
    return NS_OTHER;
}
static int nsof(const struct xstate *x, const char *pfx, int pn)
{
    for (int i = x->nb - 1; i >= 0; i--)
        if ((int)strlen(x->b[i].pfx) == pn && !memcmp(x->b[i].pfx, pfx, (u32)pn)) return x->b[i].ns;
    return NS_OTHER;
}
static int isname(int c) { return c > ' ' && c != '>' && c != '/' && c != '=' && c != '<' && c != '"' && c != '\''; }
/* character data with entities decoded, given to the callback in pieces */
static void text_out(const struct xml_cb *cb, const char *s, u32 n)
{
    char o[256];
    u32 k = 0;
    for (u32 i = 0; i < n; i++) {
        if (k > sizeof o - 8) { cb->text(cb->u, o, k); k = 0; }
        if (s[i] != '&') { o[k++] = s[i]; continue; }
        u32 e = i + 1;
        while (e < n && e - i < 12 && s[e] != ';') e++;
        if (e >= n || s[e] != ';') { o[k++] = '&'; continue; }
        const char *t = s + i + 1;
        u32 tn = e - i - 1;
        unsigned long c = 0;
        if (tn == 2 && !memcmp(t, "lt", 2)) c = '<';
        else if (tn == 2 && !memcmp(t, "gt", 2)) c = '>';
        else if (tn == 3 && !memcmp(t, "amp", 3)) c = '&';
        else if (tn == 4 && !memcmp(t, "quot", 4)) c = '"';
        else if (tn == 4 && !memcmp(t, "apos", 4)) c = '\'';
        else if (tn >= 2 && t[0] == '#') {
            int hex = t[1] == 'x' || t[1] == 'X';
            for (u32 j = hex ? 2 : 1; j < tn; j++) {
                int d = t[j] >= '0' && t[j] <= '9' ? t[j] - '0' : hex && t[j] >= 'a' && t[j] <= 'f' ? t[j] - 'a' + 10 :
                        hex && t[j] >= 'A' && t[j] <= 'F' ? t[j] - 'A' + 10 : -1;
                if (d < 0 || c > 0x10FFFF) { c = 0; break; }
                c = c * (hex ? 16 : 10) + (unsigned long)d;
            }
            if (c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) c = 0;
        }
        if (!c) { o[k++] = '&'; continue; }
        if (c < 0x80) o[k++] = (char)c;
        else if (c < 0x800) { o[k++] = (char)(0xC0 | c >> 6); o[k++] = (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { o[k++] = (char)(0xE0 | c >> 12); o[k++] = (char)(0x80 | (c >> 6 & 63)); o[k++] = (char)(0x80 | (c & 63)); }
        else { o[k++] = (char)(0xF0 | c >> 18); o[k++] = (char)(0x80 | (c >> 12 & 63)); o[k++] = (char)(0x80 | (c >> 6 & 63)); o[k++] = (char)(0x80 | (c & 63)); }
        i = e;
    }
    if (k) cb->text(cb->u, o, k);
}
static int skip_to(const char *s, u32 len, u32 *i, const char *end)
{
    u32 n = (u32)strlen(end);
    for (u32 j = *i; j + n <= len; j++)
        if (!memcmp(s + j, end, n)) { *i = j + n; return 0; }
    return -1;
}
int xml_parse(const char *s, u32 len, const struct xml_cb *cb)
{
    static struct xstate X;             /* (2.6 KB: not on a 16 KB stack) */
    struct xstate *x = &X;
    memset(x, 0, sizeof *x);
    u32 i = 0;
    int seen = 0;
    while (i < len) {
        if (s[i] != '<') {
            u32 j = i;
            while (j < len && s[j] != '<') j++;
            if (x->depth > 0 && cb->text) text_out(cb, s + i, j - i);
            i = j;
            continue;
        }
        if (i + 1 >= len) return -1;
        if (s[i + 1] == '?') { i += 2; if (skip_to(s, len, &i, "?>")) return -1; continue; }
        if (len - i >= 4 && !memcmp(s + i, "<!--", 4)) { i += 4; if (skip_to(s, len, &i, "-->")) return -1; continue; }
        if (len - i >= 9 && !memcmp(s + i, "<![CDATA[", 9)) {
            u32 a = i + 9;
            i = a;
            if (skip_to(s, len, &i, "]]>")) return -1;
            if (x->depth > 0 && cb->text) cb->text(cb->u, s + a, i - 3 - a);
            continue;
        }
        if (s[i + 1] == '!') {          /* a DOCTYPE (its internal subset skipped whole) */
            int br = 0;
            for (i += 2; i < len && (br || s[i] != '>'); i++)
                if (s[i] == '[') br++;
                else if (s[i] == ']' && br) br--;
            if (i >= len) return -1;
            i++;
            continue;
        }
        if (s[i + 1] == '/') {          /* an end tag */
            u32 a = i + 2, e = a;
            while (e < len && isname((unsigned char)s[e])) e++;
            u32 j = e;
            while (j < len && s[j] != '>') j++;
            if (j >= len || x->depth == 0) return -1;
            u32 c = a;
            while (c < e && s[c] != ':') c++;
            const char *ln = c < e ? s + c + 1 : s + a;
            u32 lnn = c < e ? e - c - 1 : e - a;
            if (lnn >= sizeof x->st[0].name) lnn = sizeof x->st[0].name - 1;   /* (kept cut so) */
            if (strlen(x->st[x->depth - 1].name) != lnn || memcmp(x->st[x->depth - 1].name, ln, lnn)) return -1;
            x->depth--;
            if (cb->end) cb->end(cb->u, x->st[x->depth].ns, x->st[x->depth].name, x->depth);
            while (x->nb > 0 && x->b[x->nb - 1].depth > x->depth) x->nb--;
            i = j + 1;
            continue;
        }
        /* a start tag: its name, its attributes (xmlns bindings first), "/>" or ">" */
        u32 a = i + 1, e = a;
        while (e < len && isname((unsigned char)s[e])) e++;
        if (e == a || e >= len) return -1;
        if (x->depth >= XDEPTH) return -1;
        u32 j = e;
        struct { u32 k, kn, v, vn; } at[16];
        int na = 0;
        for (;;) {
            while (j < len && (s[j] == ' ' || s[j] == '\t' || s[j] == '\r' || s[j] == '\n')) j++;
            if (j >= len) return -1;
            if (s[j] == '>' || s[j] == '/') break;
            u32 k = j;
            while (j < len && isname((unsigned char)s[j])) j++;
            u32 kn = j - k;
            while (j < len && (s[j] == ' ' || s[j] == '\t' || s[j] == '\r' || s[j] == '\n')) j++;
            if (!kn || j >= len || s[j] != '=') return -1;
            j++;
            while (j < len && (s[j] == ' ' || s[j] == '\t' || s[j] == '\r' || s[j] == '\n')) j++;
            if (j >= len || (s[j] != '"' && s[j] != '\'')) return -1;
            char q = s[j++];
            u32 v = j;
            while (j < len && s[j] != q) j++;
            if (j >= len) return -1;
            if (na < 16) { at[na].k = k; at[na].kn = kn; at[na].v = v; at[na].vn = j - v; na++; }
            j++;
        }
        int self = s[j] == '/';
        if (self) { j++; if (j >= len || s[j] != '>') return -1; }
        for (int t = 0; t < na; t++) {
            const char *k = s + at[t].k;
            if (at[t].kn >= 5 && !memcmp(k, "xmlns", 5) && (at[t].kn == 5 || k[5] == ':')) {
                if (x->nb >= XBIND) return -1;
                struct xbind *b = &x->b[x->nb++];
                u32 pn = at[t].kn > 6 ? at[t].kn - 6 : 0;
                if (pn >= sizeof b->pfx) pn = sizeof b->pfx - 1;
                memcpy(b->pfx, k + 6, pn);
                b->pfx[pn] = 0;
                b->ns = nsid(s + at[t].v, at[t].vn);
                b->depth = x->depth + 1;
            }
        }
        if (cb->attr)
            for (int t = 0; t < na; t++) {
                char k[32], v[64];
                if (at[t].kn >= 5 && !memcmp(s + at[t].k, "xmlns", 5)) continue;
                u32 kn = at[t].kn < sizeof k ? at[t].kn : sizeof k - 1, vn = at[t].vn < sizeof v ? at[t].vn : sizeof v - 1;
                memcpy(k, s + at[t].k, kn); k[kn] = 0;
                memcpy(v, s + at[t].v, vn); v[vn] = 0;
                cb->attr(cb->u, k, v);
            }
        u32 c = a;
        while (c < e && s[c] != ':') c++;
        int ns = c < e ? nsof(x, s + a, (int)(c - a)) : nsof(x, "", 0);
        const char *ln = c < e ? s + c + 1 : s + a;
        u32 lnn = c < e ? e - c - 1 : e - a;
        if (lnn >= sizeof x->st[0].name) lnn = sizeof x->st[0].name - 1;
        x->st[x->depth].ns = ns;
        memcpy(x->st[x->depth].name, ln, lnn);
        x->st[x->depth].name[lnn] = 0;
        if (cb->start) cb->start(cb->u, ns, x->st[x->depth].name, x->depth);
        seen = 1;
        x->depth++;
        if (self) {
            x->depth--;
            if (cb->end) cb->end(cb->u, ns, x->st[x->depth].name, x->depth);
            while (x->nb > 0 && x->b[x->nb - 1].depth > x->depth) x->nb--;
        }
        i = j + 1;
    }
    return seen && x->depth == 0 ? 0 : -1;
}

/* ---------------------------------------------------------------- the multistatus answer */
enum { E_NONE, E_MS, E_RESP, E_HREF, E_STATUS, E_PROPSTAT, E_PROP, E_ETAG, E_NAME, E_RTYPE, E_COLL, E_CAL, E_PRINC,
       E_HOME, E_COMPSET, E_COMP, E_PRIVSET, E_WRITE, E_ALL, E_TOKEN, E_DATA, E_COLOR, E_CTAG, E_N };
static int elem(int ns, const char *n)
{
    static const struct { int ns; const char *n; int id; } t[] = {
        { NS_DAV, "multistatus", E_MS }, { NS_DAV, "response", E_RESP }, { NS_DAV, "href", E_HREF },
        { NS_DAV, "status", E_STATUS }, { NS_DAV, "propstat", E_PROPSTAT }, { NS_DAV, "prop", E_PROP },
        { NS_DAV, "getetag", E_ETAG }, { NS_DAV, "displayname", E_NAME }, { NS_DAV, "resourcetype", E_RTYPE },
        { NS_DAV, "collection", E_COLL }, { NS_CALDAV, "calendar", E_CAL }, { NS_DAV, "current-user-principal", E_PRINC },
        { NS_CALDAV, "calendar-home-set", E_HOME }, { NS_CALDAV, "supported-calendar-component-set", E_COMPSET },
        { NS_CALDAV, "comp", E_COMP }, { NS_DAV, "current-user-privilege-set", E_PRIVSET }, { NS_DAV, "write", E_WRITE },
        { NS_DAV, "write-content", E_WRITE }, { NS_DAV, "all", E_ALL }, { NS_DAV, "sync-token", E_TOKEN },
        { NS_CALDAV, "calendar-data", E_DATA }, { NS_APPLE, "calendar-color", E_COLOR }, { NS_CS, "getctag", E_CTAG } };
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++)
        if (t[i].ns == ns && !strcmp(t[i].n, n)) return t[i].id;
    return E_NONE;
}
struct msb {
    struct dav_ms *m;
    int stack[XDEPTH];
    struct dav_item it, ps;             /* the response's item; the propstat's properties */
    int ps_status, in_ps, collect, bad;
    struct cbuf txt;
    char compname[16];
};
static void item_free(struct dav_item *d)
{
    free(d->href); free(d->token); free(d->name); free(d->data); free(d->principal); free(d->home);
    memset(d, 0, sizeof *d);
}
static int has(const struct msb *b, int depth, int id)  /* an ancestor of depth is id */
{
    for (int i = depth - 1; i >= 0; i--) if (b->stack[i] == id) return 1;
    return 0;
}
static void m_attr(void *u, const char *k, const char *v)
{
    struct msb *b = u;
    if (!strcmp(k, "name")) snprintf(b->compname, sizeof b->compname, "%s", v);
}
static void m_start(void *u, int ns, const char *n, int depth)
{
    struct msb *b = u;
    int id = elem(ns, n);
    if (depth < XDEPTH) b->stack[depth] = id;
    struct dav_item *p = b->in_ps ? &b->ps : &b->it;
    switch (id) {
    case E_RESP: item_free(&b->it); b->it.status = 200; break;
    case E_PROPSTAT: item_free(&b->ps); b->in_ps = 1; b->ps_status = 200; break;
    case E_COLL: if (has(b, depth, E_RTYPE)) p->flags |= DI_COLL; break;
    case E_CAL: if (has(b, depth, E_RTYPE)) p->flags |= DI_CALENDAR; break;
    case E_COMPSET: p->flags |= DI_COMPSET; break;
    case E_COMP: if (has(b, depth, E_COMPSET) && !strcmp(b->compname, "VEVENT")) p->flags |= DI_VEVENT; break;
    case E_PRIVSET: p->flags |= DI_PRIVS; break;
    case E_WRITE: case E_ALL: if (has(b, depth, E_PRIVSET)) p->flags |= DI_WRITE; break;
    case E_HREF: case E_STATUS: case E_ETAG: case E_NAME: case E_TOKEN: case E_DATA: case E_COLOR: case E_CTAG:
        b->collect = id;
        cb_free(&b->txt);
        break;
    }
    b->compname[0] = 0;
}
static void m_text(void *u, const char *s, u32 n)
{
    struct msb *b = u;
    if (!b->collect) return;
    if (b->txt.n + n > (b->collect == E_DATA ? CAL_EVMAX : 4096)) { b->txt.nomem = 2; return; }
    cb_put(&b->txt, s, n);
}
static char *trimdup(const struct cbuf *t)
{
    const char *s = t->p ? t->p : "";
    u32 n = t->n;
    while (n && (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n')) s++, n--;
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) n--;
    char *d = malloc(n + 1);
    if (d) { memcpy(d, s, n); d[n] = 0; }
    return d;
}
static void setstr(char *d, int cap, const struct cbuf *t)
{
    char *s = trimdup(t);
    snprintf(d, (u32)cap, "%s", s ? s : "");
    free(s);
}
static int status_of(const struct cbuf *t)       /* "HTTP/1.1 404 Not Found" -> 404 */
{
    const char *s = t->p ? t->p : "";
    while (*s && *s != ' ') s++;
    return (int)strtol(s, 0, 10);
}
static void m_end(void *u, int ns, const char *n, int depth)
{
    struct msb *b = u;
    int id = elem(ns, n);
    struct dav_item *p = b->in_ps ? &b->ps : &b->it;
    if (id && id == b->collect) {
        b->collect = 0;
        if (b->txt.nomem) {
            if (id == E_DATA) p->flags |= DI_BIG;
            cb_free(&b->txt);
            return;
        }
        int parent = depth > 0 ? b->stack[depth - 1] : E_NONE;
        switch (id) {
        case E_HREF:
            if (parent == E_RESP && !b->it.href) b->it.href = trimdup(&b->txt);
            else if (has(b, depth, E_PRINC) && !p->principal) p->principal = trimdup(&b->txt);
            else if (has(b, depth, E_HOME) && !p->home) p->home = trimdup(&b->txt);
            break;
        case E_STATUS:
            if (parent == E_PROPSTAT) b->ps_status = status_of(&b->txt);
            else if (parent == E_RESP) b->it.status = status_of(&b->txt);
            break;
        case E_ETAG: setstr(p->etag, sizeof p->etag, &b->txt); break;
        case E_CTAG: setstr(p->ctag, sizeof p->ctag, &b->txt); break;
        case E_COLOR: setstr(p->color, sizeof p->color, &b->txt); break;
        case E_NAME: free(p->name); p->name = trimdup(&b->txt); break;
        case E_TOKEN:
            if (parent == E_MS) setstr(b->m->token, sizeof b->m->token, &b->txt);
            else { free(p->token); p->token = trimdup(&b->txt); }
            break;
        case E_DATA:
            free(p->data);
            p->data = b->txt.p ? b->txt.p : 0;  /* (taken whole: no copy of up to 512 KB) */
            p->dlen = b->txt.p ? b->txt.n : 0;
            cb_init(&b->txt);
            break;
        }
        cb_free(&b->txt);
        return;
    }
    if (id == E_PROPSTAT && b->in_ps) {         /* a 2xx propstat's properties join the item */
        b->in_ps = 0;
        struct dav_item *s = &b->ps, *d = &b->it;
        if (b->ps_status >= 200 && b->ps_status < 300) {
            d->flags |= s->flags;
            if (s->etag[0]) memcpy(d->etag, s->etag, sizeof d->etag);
            if (s->ctag[0]) memcpy(d->ctag, s->ctag, sizeof d->ctag);
            if (s->color[0]) memcpy(d->color, s->color, sizeof d->color);
#define MOVE(f) if (s->f) { free(d->f); d->f = s->f; s->f = 0; }
            MOVE(token) MOVE(name) MOVE(principal) MOVE(home)
#undef MOVE
            if (s->data) { free(d->data); d->data = s->data; d->dlen = s->dlen; s->data = 0; }
        }
        item_free(&b->ps);
    } else if (id == E_RESP) {
        struct dav_ms *m = b->m;
        if (!b->it.href) { item_free(&b->it); return; }
        if (m->n >= DAV_NMAX) { m->full++; item_free(&b->it); return; }
        if (m->n == m->cap) {
            int nc = m->cap ? m->cap * 2 : 16;
            struct dav_item *ni = realloc(m->it, (u32)nc * sizeof *ni);
            if (!ni) { b->bad = 1; item_free(&b->it); return; }
            m->it = ni;
            m->cap = nc;
        }
        m->it[m->n++] = b->it;
        memset(&b->it, 0, sizeof b->it);
    }
}
int dav_multistatus(struct dav_ms *m, const char *body, u32 len)
{
    static struct msb b;
    memset(m, 0, sizeof *m);
    memset(&b, 0, sizeof b);
    b.m = m;
    struct xml_cb cb = { &b, m_attr, m_start, m_text, m_end };
    int r = xml_parse(body, len, &cb);
    item_free(&b.it);
    item_free(&b.ps);
    cb_free(&b.txt);
    if (r < 0 || b.bad) { dav_ms_free(m); return -1; }
    return 0;
}
void dav_ms_free(struct dav_ms *m)
{
    for (int i = 0; i < m->n; i++) item_free(&m->it[i]);
    free(m->it);
    memset(m, 0, sizeof *m);
}

/* ---------------------------------------------------------------- the requests */
#define XHEAD "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
#define XNS "xmlns:d=\"DAV:\" xmlns:c=\"urn:ietf:params:xml:ns:caldav\""
const char dav_body_principal[] = XHEAD "<d:propfind " XNS "><d:prop><d:current-user-principal/><c:calendar-home-set/>"
                                  "<d:resourcetype/></d:prop></d:propfind>\n";
const char dav_body_home[] = XHEAD "<d:propfind " XNS "><d:prop><c:calendar-home-set/></d:prop></d:propfind>\n";
const char dav_body_calendars[] = XHEAD "<d:propfind " XNS " xmlns:cs=\"http://calendarserver.org/ns/\" "
                                  "xmlns:a=\"http://apple.com/ns/ical/\"><d:prop><d:resourcetype/><d:displayname/>"
                                  "<a:calendar-color/><c:supported-calendar-component-set/><d:current-user-privilege-set/>"
                                  "<cs:getctag/><d:sync-token/></d:prop></d:propfind>\n";
const char dav_body_etags[] = XHEAD "<d:propfind xmlns:d=\"DAV:\"><d:prop><d:getetag/><d:resourcetype/></d:prop>"
                              "</d:propfind>\n";
static void xesc(struct cbuf *b, const char *s)
{
    for (; *s; s++)
        if (*s == '&') cb_puts(b, "&amp;");
        else if (*s == '<') cb_puts(b, "&lt;");
        else if (*s == '>') cb_puts(b, "&gt;");
        else if ((unsigned char)*s >= 32) cb_put(b, s, 1);
}
void dav_body_query(struct cbuf *b, zc_t from)
{
    long d = zc_day(from);
    int y, m, dd;
    zc_civil(d, &y, &m, &dd);
    cb_printf(b, XHEAD "<c:calendar-query " XNS "><d:prop><d:getetag/></d:prop><c:filter>"
              "<c:comp-filter name=\"VCALENDAR\"><c:comp-filter name=\"VEVENT\">"
              "<c:time-range start=\"%04d%02d%02dT000000Z\"/></c:comp-filter></c:comp-filter></c:filter>"
              "</c:calendar-query>\n", y, m, dd);
}
void dav_body_sync(struct cbuf *b, const char *token)
{
    cb_puts(b, XHEAD "<d:sync-collection xmlns:d=\"DAV:\"><d:sync-token>");
    xesc(b, token);
    cb_puts(b, "</d:sync-token><d:sync-level>1</d:sync-level><d:prop><d:getetag/></d:prop></d:sync-collection>\n");
}
void dav_body_multiget(struct cbuf *b, char *const *hrefs, int n)
{
    cb_puts(b, XHEAD "<c:calendar-multiget " XNS "><d:prop><d:getetag/><c:calendar-data/></d:prop>");
    for (int i = 0; i < n; i++) {
        cb_puts(b, "<d:href>");
        xesc(b, hrefs[i]);
        cb_puts(b, "</d:href>");
    }
    cb_puts(b, "</c:calendar-multiget>\n");
}
int dav_request(char *buf, u32 cap, const char *method, const struct http_url *u, const char *auth, const char *extra,
                const char *ctype, u32 blen)
{
    char host[HTTP_HOSTMAX + 8];
    if (u->port != (u->tls ? 443u : 80u)) snprintf(host, sizeof host, "%s:%u", u->host, u->port);
    else snprintf(host, sizeof host, "%s", u->host);
    int n = snprintf(buf, cap, "%s %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: calsync/" CAL_VERSION " (Zenix)\r\n%s%s%s%s",
                     method, u->path[0] ? u->path : "/", host, auth ? "Authorization: " : "", auth ? auth : "",
                     auth ? "\r\n" : "", extra ? extra : "");
    if (n < 0 || (u32)n >= cap) return -1;
    int k = ctype || blen ? snprintf(buf + n, cap - (u32)n, "Content-Type: %s\r\nContent-Length: %u\r\n\r\n",
                                     ctype ? ctype : "application/octet-stream", blen)
                          : snprintf(buf + n, cap - (u32)n, "\r\n");
    if (k < 0 || (u32)(n + k) >= cap) return -1;
    return n + k;
}
int dav_basic(char *out, int cap, const char *user, const char *pw)
{
    int un = (int)strlen(user), pn = (int)strlen(pw), n = un + 1 + pn;
    if (n > 300 || 6 + 4 * ((n + 2) / 3) + 1 > cap) return -1;
    unsigned char t[302];
    memcpy(t, user, (u32)un);
    t[un] = ':';
    memcpy(t + un + 1, pw, (u32)pn);
    memcpy(out, "Basic ", 6);
    b64_encode(t, n, out + 6);
    volatile unsigned char *v = t;
    for (int i = 0; i < (int)sizeof t; i++) v[i] = 0;
    return 0;
}
static int lc(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int hosteq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) if (lc((unsigned char)*a) != lc((unsigned char)*b)) return 0;
    return *a == *b;
}
int dav_resolve(struct http_url *u, const struct http_url *base, const char *href, int mode)
{
    int hops = 0;
    *u = *base;
    if (!href || !*href || strlen(href) > HTTP_PATHMAX) return -1;
    for (const char *p = href; *p; p++) if ((unsigned char)*p <= ' ' || *p == 127) return -1;
    if (http_redirect_rel(u, href, &hops) < 0) return -1;
    if (base->tls && !u->tls) return -1;
    if (mode == DR_ANY) return 0;
    if (u->tls != base->tls || u->port != base->port || !hosteq(u->host, base->host)) return -1;
    if (mode == DR_UNDER) {
        u32 n = (u32)strlen(base->path);
        while (n > 0 && base->path[n - 1] != '/') n--;
        if (strncmp(u->path, base->path, n) || strstr(u->path + n, "/..") || !strcmp(u->path, base->path)) return -1;
    }
    return 0;
}
void dav_hnorm(char *out, int cap, const char *href)
{
    const char *p = href;
    if (!strncmp(p, "http://", 7) || !strncmp(p, "https://", 8)) {
        p = strchr(p + 8 - (p[4] == ':'), '/');
        if (!p) p = "/";
    }
    static const char hx[] = "0123456789ABCDEF";
    int n = 0;
    for (; *p && n < cap - 4; p++) {
        if (*p == '%' && p[1] && p[2]) {
            int a = p[1], b = p[2];
            int va = a >= '0' && a <= '9' ? a - '0' : lc(a) >= 'a' && lc(a) <= 'f' ? lc(a) - 'a' + 10 : -1;
            int vb = b >= '0' && b <= '9' ? b - '0' : lc(b) >= 'a' && lc(b) <= 'f' ? lc(b) - 'a' + 10 : -1;
            if (va >= 0 && vb >= 0) {
                int c = va * 16 + vb;
                if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.' ||
                    c == '_' || c == '~' || c == '@')
                    out[n++] = (char)c;
                else { out[n++] = '%'; out[n++] = hx[c >> 4]; out[n++] = hx[c & 15]; }
                p += 2;
                continue;
            }
        }
        out[n++] = *p;
    }
    out[n] = 0;
}
void dav_urltext(char *out, int cap, const struct http_url *u)
{
    if (u->port != (u->tls ? 443u : 80u)) snprintf(out, (u32)cap, "%s://%s:%u%s", u->tls ? "https" : "http", u->host, u->port, u->path);
    else snprintf(out, (u32)cap, "%s://%s%s", u->tls ? "https" : "http", u->host, u->path);
}

/* ---------------------------------------------------------------- the accounts file */
int cal_name_ok(const char *s)
{
    int n = 0;
    for (; *s; s++, n++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '_' || *s == '-')) return 0;
    return n >= 1 && n <= CAL_NAMEMAX;
}
int cal_mkdirs(const char *path, int (*mk)(const char *p))
{
    char t[256];
    int n = (int)strlen(path);
    if (n >= (int)sizeof t) return -1;
    memcpy(t, path, (u32)n + 1);
    for (int i = 1; i <= n; i++)
        if (t[i] == '/' || t[i] == 0) {
            char c = t[i];
            t[i] = 0;
            mk(t);
            t[i] = c;
        }
    return 0;
}
void cal_cfg_free(struct cal_cfg *c)
{
    free(c->a);
    free(c->text);
    memset(c, 0, sizeof *c);
}
int cal_cfg_parse(struct cal_cfg *c, char *text, char *err, int errn)
{
    memset(c, 0, sizeof *c);
    c->text = text;
    c->past = 365;
    struct cal_acct *cur = 0;
    int ln = 0;
    for (char *l = text; l && *l;) {
        char *e = strchr(l, '\n');
        if (e) *e = 0;
        ln++;
        char *k = l;
        l = e ? e + 1 : 0;
        while (*k == ' ' || *k == '\t') k++;
        int n = (int)strlen(k);
        while (n && (k[n - 1] == ' ' || k[n - 1] == '\t' || k[n - 1] == '\r')) k[--n] = 0;
        if (!*k || *k == '#') continue;
        char *v = k;
        while (*v && *v != ' ' && *v != '\t') v++;
        if (*v) *v++ = 0;
        while (*v == ' ' || *v == '\t') v++;
        if (!strcmp(k, "account") || !strcmp(k, "subscription")) {
            if (!cal_name_ok(v)) { snprintf(err, (u32)errn, "line %d: a name of A-Z a-z 0-9 _ -, at most %d", ln, CAL_NAMEMAX); return -1; }
            for (int i = 0; i < c->n; i++)
                if (!strcmp(c->a[i].name, v)) { snprintf(err, (u32)errn, "line %d: %s twice", ln, v); return -1; }
            if (c->n % 8 == 0) {
                struct cal_acct *na = realloc(c->a, (u32)(c->n + 8) * sizeof *na);
                if (!na) { snprintf(err, (u32)errn, "out of memory"); return -1; }
                c->a = na;
            }
            cur = &c->a[c->n++];
            memset(cur, 0, sizeof *cur);
            snprintf(cur->name, sizeof cur->name, "%s", v);
            cur->sub = k[0] == 's';
        } else if (!strcmp(k, "past")) {
            c->past = atoi(v);
            if (c->past < 1) c->past = 1;
            if (c->past > 36500) c->past = 36500;
        } else if (!cur) {
            continue;                   /* (another reader's line before the first block) */
        } else if (!strcmp(k, "url")) cur->url = v;
        else if (!strcmp(k, "user")) cur->user = v;
        else if (!strcmp(k, "passcmd")) cur->passcmd = v;
        else if (!strcmp(k, "name")) cur->title = v;
        else if (!strcmp(k, "insecure")) cur->insecure = !strcmp(v, "yes");
    }
    for (int i = 0; i < c->n; i++)
        if (!c->a[i].url) { snprintf(err, (u32)errn, "%s: no url", c->a[i].name); return -1; }
    return 0;
}
char *cal_cfg_set(const char *old, const char *name, int sub, const char *const *lines, int n)
{
    struct cbuf o;
    cb_init(&o);
    const char *p = old ? old : "";
    int skipping = 0, placed = 0;
    while (*p) {
        const char *e = strchr(p, '\n');
        u32 len = e ? (u32)(e - p) + 1 : (u32)strlen(p);
        const char *k = p;
        while (*k == ' ' || *k == '\t') k++;
        int head = 0, mine = 0;
        if (!strncmp(k, "account ", 8) || !strncmp(k, "subscription ", 13)) {
            head = 1;
            const char *v = k + (k[0] == 'a' ? 8 : 13);
            while (*v == ' ') v++;
            u32 vn = 0;
            while (v[vn] && v[vn] != '\n' && v[vn] != ' ' && v[vn] != '\r') vn++;
            mine = (k[0] == 's') == (sub != 0) && strlen(name) == vn && !memcmp(v, name, vn);
        }
        if (head) skipping = mine;
        if (mine && lines && !placed) {
            cb_printf(&o, "%s %s\n", sub ? "subscription" : "account", name);
            for (int i = 0; i < n; i++) cb_printf(&o, "    %s\n", lines[i]);
            placed = 1;
        }
        if (!skipping) {
            cb_put(&o, p, len);
            if (!e) cb_puts(&o, "\n");
        }
        p += len;
    }
    if (lines && !placed) {
        cb_printf(&o, "%s %s\n", sub ? "subscription" : "account", name);
        for (int i = 0; i < n; i++) cb_printf(&o, "    %s\n", lines[i]);
    }
    if (o.nomem) { cb_free(&o); return 0; }
    if (!o.p) cb_puts(&o, "");
    return o.p;
}
