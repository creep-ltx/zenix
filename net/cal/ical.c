/* SPDX-License-Identifier: GPL-2.0-only */
/* iCalendar written (DESIGN D80, docs/d80-calendar.md 6; cal.h): one event's editable fields read, a file changed in
 * place (only the properties the editor changed written again; every other line kept as it was, its folding too), a
 * new event, an EXDATE, a VTIMEZONE from a zone's rule, import's split by UID and export's join. Lines are read
 * unfolded (CRLF, LF or CR), written folded at 75 bytes with CRLF. No system calls; every byte untrusted. */
#include "cal.h"

/* ---------------------------------------------------------------- the growing text */
void cb_init(struct cbuf *b) { memset(b, 0, sizeof *b); }
void cb_free(struct cbuf *b) { free(b->p); cb_init(b); }
void cb_put(struct cbuf *b, const char *s, u32 n)
{
    if (b->nomem) return;
    if (b->n + n + 1 > b->cap) {
        u32 nc = b->cap ? b->cap : 256;
        while (nc < b->n + n + 1) nc *= 2;
        char *p = realloc(b->p, nc);
        if (!p) { b->nomem = 1; return; }
        b->p = p;
        b->cap = nc;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}
void cb_puts(struct cbuf *b, const char *s) { cb_put(b, s, (u32)strlen(s)); }
void cb_printf(struct cbuf *b, const char *fmt, ...)
{
    char t[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(t, sizeof t, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    cb_put(b, t, n < (int)sizeof t ? (u32)n : (u32)sizeof t - 1);
}

/* ---------------------------------------------------------------- small helpers */
static int up(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static int ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if (up((unsigned char)*a) != up((unsigned char)*b)) return 0;
    return *a == *b;
}
static unsigned fnv(const char *s, u32 n)
{
    unsigned h = 2166136261u;
    for (u32 i = 0; i < n; i++) h = (h ^ (unsigned char)s[i]) * 16777619u;
    return h;
}
/* s cut after n bytes copied from a longer text whose next byte is next: never inside a character */
static void cut_utf8(char *s, int n, char next)
{
    if (((unsigned char)next & 0xC0) == 0x80) {
        while (n > 0 && ((unsigned char)s[n - 1] & 0xC0) == 0x80) n--;
        if (n > 0) n--;
    }
    s[n] = 0;
}

void ical_line(struct cbuf *b, const char *s, u32 n)
{
    u32 room = 75;
    while (n > room) {
        u32 k = room;
        while (k > 1 && ((unsigned char)s[k] & 0xC0) == 0x80) k--;
        cb_put(b, s, k);
        cb_put(b, "\r\n ", 3);
        s += k;
        n -= k;
        room = 74;
    }
    cb_put(b, s, n);
    cb_put(b, "\r\n", 2);
}
static void line(struct cbuf *b, const char *fmt, ...)
{
    char t[1200];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(t, sizeof t, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n >= (int)sizeof t) n = sizeof t - 1;
    ical_line(b, t, (u32)n);
}
void ical_text(struct cbuf *b, const char *s)
{
    for (; *s; s++) {
        char c = *s;
        if (c == '\\' || c == ';' || c == ',') { char e[2] = { '\\', c }; cb_put(b, e, 2); }
        else if (c == '\n') cb_put(b, "\\n", 2);
        else if (c == '\r') {}
        else if ((unsigned char)c < 32 || c == 127) cb_put(b, " ", 1);
        else cb_put(b, &c, 1);
    }
}

/* ---------------------------------------------------------------- the lines of a file */
struct ln {
    u32 rs, re;                         /* the raw bytes (the line's folds and its end included) */
    char *s;                            /* unfolded, NUL-ended (in the pool) */
};
struct lines { struct ln *l; int n; char *pool; };
static void lines_free(struct lines *L) { free(L->l); free(L->pool); L->l = 0; L->pool = 0; L->n = 0; }
static int lines_read(struct lines *L, const char *t, u32 len)
{
    memset(L, 0, sizeof *L);
    int cap = 1;
    for (u32 i = 0; i < len; i++) if (t[i] == '\n' || t[i] == '\r') cap++;
    L->l = malloc((u32)cap * sizeof *L->l);
    L->pool = malloc(len + (u32)cap + 1);
    if (!L->l || !L->pool) { lines_free(L); return -1; }
    char *o = L->pool;
    u32 i = 0;
    while (i < len && L->n < cap) {
        struct ln *x = &L->l[L->n];
        x->rs = i;
        x->s = o;
        for (;;) {
            while (i < len && t[i] != '\n' && t[i] != '\r') {
                if (t[i]) *o++ = t[i];
                i++;
            }
            if (i < len && t[i] == '\r') i++;
            if (i < len && t[i] == '\n') i++;
            if (i < len && (t[i] == ' ' || t[i] == '\t')) i++;
            else break;
        }
        *o++ = 0;
        x->re = i;
        if (x->s[0]) L->n++;
        else o = x->s;
    }
    return 0;
}
/* the line's name (upper case, before ';' or ':') */
static void lname(const char *s, char *out, int cap)
{
    int n = 0;
    while (*s && *s != ';' && *s != ':' && n < cap - 1) out[n++] = (char)up((unsigned char)*s++);
    out[n] = 0;
}
static const char *lvalue(const char *s)    /* after the first ':' outside quotes ("" none) */
{
    int q = 0;
    for (; *s; s++) {
        if (*s == '"') q = !q;
        else if (*s == ':' && !q) return s + 1;
    }
    return s;
}
/* a parameter's value (quotes dropped) into out -> 1 found */
static int lparam(const char *s, const char *name, char *out, int cap)
{
    int q = 0;
    const char *p = s;
    while (*p && (q || (*p != ';' && *p != ':'))) { if (*p == '"') q = !q; p++; }
    while (*p == ';') {
        p++;
        const char *k = p;
        while (*p && *p != '=' && *p != ';' && *p != ':') p++;
        int kn = (int)(p - k);
        if (*p != '=') continue;
        p++;
        const char *v = p;
        q = 0;
        while (*p && (q || (*p != ';' && *p != ':'))) { if (*p == '"') q = !q; p++; }
        int vn = (int)(p - v);
        if (vn >= 2 && v[0] == '"' && v[vn - 1] == '"') { v++; vn -= 2; }
        int match = (int)strlen(name) == kn;
        for (int i = 0; match && i < kn; i++) if (up((unsigned char)k[i]) != up((unsigned char)name[i])) match = 0;
        if (match) {
            if (vn >= cap) vn = cap - 1;
            memcpy(out, v, (u32)vn);
            out[vn] = 0;
            return 1;
        }
    }
    return 0;
}
static int is(const struct ln *x, const char *what)  /* "BEGIN:VEVENT" and the like */
{
    char n[16];
    lname(x->s, n, sizeof n);
    const char *c = strchr(what, ':');
    int nl = (int)(c - what);
    if ((int)strlen(n) != nl || memcmp(n, what, (u32)nl)) return 0;
    return ieq(lvalue(x->s), c + 1);
}
/* the raw line written again: its folds kept, every line end CRLF */
static void raw(struct cbuf *b, const char *t, const struct ln *x)
{
    u32 i = x->rs, e = x->re;
    while (i < e) {
        u32 j = i;
        while (j < e && t[j] != '\n' && t[j] != '\r') j++;
        cb_put(b, t + i, j - i);
        cb_put(b, "\r\n", 2);
        if (j < e && t[j] == '\r') j++;
        if (j < e && t[j] == '\n') j++;
        i = j;
    }
}
static int is_begin(const struct ln *x);
static int is_end(const struct ln *x);
/* the master VEVENT's lines [*mb, *me] (its BEGIN and END): the first without RECURRENCE-ID, else the first; -1 none */
static int master(const struct lines *L, int *mb, int *me)
{
    int depth = 0, b = -1, first_b = -1, first_e = -1, rid = 0;
    for (int i = 0; i < L->n; i++) {
        const struct ln *x = &L->l[i];
        if (is_begin(x)) {
            if (depth == 1 && is(x, "BEGIN:VEVENT")) { b = i; rid = 0; }
            depth++;
            continue;
        }
        if (is_end(x)) {
            if (depth == 2 && b >= 0) {
                if (first_b < 0) { first_b = b; first_e = i; }
                if (!rid) { *mb = b; *me = i; return 0; }
                b = -1;
            }
            if (depth > 0) depth--;
            continue;
        }
        char n[24];
        lname(x->s, n, sizeof n);
        if (depth == 2 && b >= 0 && !strcmp(n, "RECURRENCE-ID")) rid = 1;
    }
    if (first_b < 0) return -1;
    *mb = first_b;
    *me = first_e;
    return 0;
}
static int is_begin(const struct ln *x) { char n[8]; lname(x->s, n, sizeof n); return !strcmp(n, "BEGIN"); }
static int is_end(const struct ln *x) { char n[8]; lname(x->s, n, sizeof n); return !strcmp(n, "END"); }

/* ---------------------------------------------------------------- one event read */
static int untext(char *out, int cap, const char *v)        /* -> 1: cut */
{
    int n = 0;
    for (; *v && n < cap - 1; v++) {
        char c = *v;
        if (c == '\\' && v[1]) {
            v++;
            c = *v == 'n' || *v == 'N' ? '\n' : *v;
        } else if (c == '\t')
            c = ' ';
        if ((unsigned char)c < 32 && c != '\n') c = ' ';
        if (c == 127) c = ' ';
        out[n++] = c;
    }
    out[n] = 0;
    if (*v) cut_utf8(out, n, *v);
    return *v != 0;
}
static void cpyn(char *d, const char *s, int cap)
{
    int n = 0;
    while (s[n] && n < cap - 1) { d[n] = s[n]; n++; }
    d[n] = 0;
}
static void rule_of(struct cal_ev *e, const char *v)
{
    e->freq = ICS_NONE;
    e->custom = 0;
    const char *p = v;
    while (*p) {
        const char *k = p;
        while (*p && *p != '=' && *p != ';') p++;
        int kn = (int)(p - k);
        const char *val = *p == '=' ? p + 1 : p;
        while (*p && *p != ';') p++;
        int vn = (int)(p - val);
        if (*p) p++;
        char key[16], vv[16];
        if (kn >= (int)sizeof key || kn <= 0) { e->custom = 1; continue; }
        memcpy(key, k, (u32)kn); key[kn] = 0;
        if (vn >= (int)sizeof vv) vn = sizeof vv - 1;
        memcpy(vv, val, (u32)vn); vv[vn] = 0;
        if (ieq(key, "FREQ"))
            e->freq = ieq(vv, "DAILY") ? ICS_DAILY : ieq(vv, "WEEKLY") ? ICS_WEEKLY : ieq(vv, "MONTHLY") ? ICS_MONTHLY :
                      ieq(vv, "YEARLY") ? ICS_YEARLY : (e->custom = 1, ICS_DAILY);
        else if (ieq(key, "WKST") || (ieq(key, "INTERVAL") && !strcmp(vv, "1"))) {}
        else e->custom = 1;
    }
}
int ical_read(struct cal_ev *e, const char *text, u32 len)
{
    struct lines L;
    memset(e, 0, sizeof *e);
    int mb, me;
    if (lines_read(&L, text, len) < 0) return -1;
    if (master(&L, &mb, &me) < 0) { lines_free(&L); return -1; }
    int depth = 2;
    for (int i = mb + 1; i < me; i++) {
        const struct ln *x = &L.l[i];
        if (is_begin(x)) { depth++; continue; }
        if (is_end(x)) { depth--; continue; }
        if (depth != 2) continue;
        char n[24];
        lname(x->s, n, sizeof n);
        const char *v = lvalue(x->s);
        if (!strcmp(n, "SUMMARY")) e->summary_cut = untext(e->summary, sizeof e->summary, v);
        else if (!strcmp(n, "LOCATION")) e->location_cut = untext(e->location, sizeof e->location, v);
        else if (!strcmp(n, "DESCRIPTION")) e->notes_cut = untext(e->notes, sizeof e->notes, v);
        else if (!strcmp(n, "UID")) cpyn(e->uid, v, sizeof e->uid);
        else if (!strcmp(n, "RRULE")) { cpyn(e->rrule, v, sizeof e->rrule); rule_of(e, e->rrule); }
    }
    lines_free(&L);
    return 0;
}

/* ---------------------------------------------------------------- times and zones written */
static int is_utc(const struct zc_rule *z) { return !z || (z->std == 0 && !z->has_dst); }
void ical_tzid(char *out, int cap, const char *tzname, const struct zc_rule *z)
{
    if (is_utc(z)) { out[0] = 0; return; }
    if (tzname && zc_zone_rule(tzname)) { cpyn(out, tzname, cap); return; }
    snprintf(out, (u32)cap, "Zenix-%08x", fnv(tzname ? tzname : "", tzname ? (u32)strlen(tzname) : 0));
}
static void ymd(char *o, long day)
{
    int y, m, d;
    zc_civil(day, &y, &m, &d);
    snprintf(o, 9, "%04d%02d%02d", y < 0 ? 0 : y > 9999 ? 9999 : y, m, d);
}
static void hms(char *o, long sec)
{
    if (sec < 0) sec = 0;
    if (sec > 86399) sec = 86399;
    snprintf(o, 7, "%02ld%02ld%02ld", sec / 3600, sec / 60 % 60, sec % 60);
}
static void stamp(char *o, zc_t t)         /* YYYYMMDDTHHMMSSZ */
{
    long d = zc_day(t);
    ymd(o, d);
    o[8] = 'T';
    hms(o + 9, (long)(t - (zc_t)d * 86400));
    o[15] = 'Z';
    o[16] = 0;
}
static void offs(char *o, long s)
{
    char sg = s < 0 ? '-' : '+';
    if (s < 0) s = -s;
    if (s > 99 * 3600) s = 99 * 3600;
    if (s % 60) snprintf(o, 24, "%c%02ld%02ld%02ld", sg, s / 3600, s / 60 % 60, s % 60);
    else snprintf(o, 24, "%c%02ld%02ld", sg, s / 3600, s / 60 % 60);
}
static const char wdn[7][3] = { "SU", "MO", "TU", "WE", "TH", "FR", "SA" };
static void part(struct cbuf *b, const char *kind, long from, long to, const char *name, const struct zc_when *w)
{
    char f[24], t[24], d[9], h[7];
    offs(f, from);
    offs(t, to);
    line(b, "BEGIN:%s", kind);
    if (w && w->kind == 0 && w->m >= 1 && w->m <= 12 && w->d <= 6 && w->w >= 1 && w->w <= 5) {
        long day = zc_nth(1970, w->m, w->d, w->w == 5 ? -1 : w->w);
        if (day == ZC_NODAY) day = zc_days(1970, w->m, 1);
        ymd(d, day);
        hms(h, w->time);
        line(b, "DTSTART:%sT%s", d, h);
        line(b, "TZOFFSETFROM:%s", f);
        line(b, "TZOFFSETTO:%s", t);
        if (name && *name) line(b, "TZNAME:%s", name);
        if (w->w == 5) line(b, "RRULE:FREQ=YEARLY;BYMONTH=%d;BYDAY=-1%s", w->m, wdn[w->d]);
        else line(b, "RRULE:FREQ=YEARLY;BYMONTH=%d;BYDAY=%d%s", w->m, w->w, wdn[w->d]);
    } else {
        line(b, "DTSTART:19700101T000000");
        line(b, "TZOFFSETFROM:%s", f);
        line(b, "TZOFFSETTO:%s", t);
        if (name && *name) line(b, "TZNAME:%s", name);
    }
    line(b, "END:%s", kind);
}
void ical_vtimezone(struct cbuf *b, const char *tzid, const struct zc_rule *z)
{
    line(b, "BEGIN:VTIMEZONE");
    line(b, "TZID:%s", tzid);
    int rules = z->has_dst && z->on.kind == 0 && z->off.kind == 0;
    if (rules) {
        part(b, "STANDARD", z->dst, z->std, z->sname, &z->off);
        part(b, "DAYLIGHT", z->std, z->dst, z->dname, &z->on);
    } else
        part(b, "STANDARD", z->std, z->std, z->sname, 0);
    line(b, "END:VTIMEZONE");
}
void ical_uid(char *out, const unsigned char rnd[16])
{
    static const char hx[] = "0123456789abcdef";
    for (int i = 0; i < 16; i++) { out[2 * i] = hx[rnd[i] >> 4]; out[2 * i + 1] = hx[rnd[i] & 15]; }
    strcpy(out + 32, "@zenix");
}
void ical_fname(char *out, int cap, const char *uid)
{
    char t[64];
    int n = 0, odd = 0;
    for (const char *p = uid; *p; p++) {
        char c = *p;
        int ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '@' || c == '.' || c == '_' || c == '-';
        if (!ok) odd = 1;
        if (n < 40) t[n++] = ok ? c : '_';
        else odd = 1;
    }
    t[n] = 0;
    if (!n || t[0] == '.' || odd) snprintf(out, (u32)cap, "%s%s%08x.ics", n && t[0] != '.' ? t : "e", n ? "-" : "", fnv(uid, (u32)strlen(uid)));
    else snprintf(out, (u32)cap, "%s.ics", t);
}

/* ---------------------------------------------------------------- an event changed */
static const char skeleton[] = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Zenix//Zenith Calendar//EN\r\n"
                               "BEGIN:VEVENT\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
static void when(struct cbuf *b, const char *prop, const char *tzid, long day, long sec, int date)
{
    char d[9], h[7];
    ymd(d, day);
    if (date) { line(b, "%s;VALUE=DATE:%s", prop, d); return; }
    hms(h, sec);
    if (!tzid[0]) line(b, "%s:%sT%sZ", prop, d, h);
    else line(b, "%s;TZID=%s:%sT%s", prop, tzid, d, h);
}
static const char *const freqname[5] = { "", "DAILY", "WEEKLY", "MONTHLY", "YEARLY" };
char *ical_edit(const char *text, u32 len, const char *uid, const struct cal_edit *ed, u32 *outlen)
{
    int fresh = !text;
    if (fresh) { text = skeleton; len = sizeof skeleton - 1; }
    struct lines L;
    int mb, me;
    if (lines_read(&L, text, len) < 0) return 0;
    if (master(&L, &mb, &me) < 0) { lines_free(&L); return 0; }
    char tzid[64] = "";
    int need_tz = 0;
    if ((ed->what & CE_TIME) && !ed->allday) {
        ical_tzid(tzid, sizeof tzid, ed->tzname, ed->tz);
        need_tz = tzid[0] != 0;
    }
    /* DTSTART's form and the sequence, read from the master; a VTIMEZONE of our TZID already there? */
    char dform = 'F', dtz[64] = "";
    long seq = -1;
    int depth = 0;
    for (int i = 0; i < L.n; i++) {
        const struct ln *x = &L.l[i];
        if (is_begin(x)) {
            if (depth == 1 && is(x, "BEGIN:VTIMEZONE") && need_tz) {
                for (int j = i + 1; j < L.n && !is_end(&L.l[j]) && !is_begin(&L.l[j]); j++) {
                    char n[8];
                    lname(L.l[j].s, n, sizeof n);
                    if (!strcmp(n, "TZID") && !strcmp(lvalue(L.l[j].s), tzid)) need_tz = 0;
                }
            }
            depth++;
            continue;
        }
        if (is_end(x)) { depth--; continue; }
        if (i <= mb || i >= me || depth != 2) continue;
        char n[24];
        lname(x->s, n, sizeof n);
        const char *v = lvalue(x->s);
        if (!strcmp(n, "SEQUENCE")) seq = strtol(v, 0, 10);
        else if (!strcmp(n, "DTSTART")) {
            char p[16];
            if (lparam(x->s, "VALUE", p, sizeof p) && ieq(p, "DATE")) dform = 'D';
            else if (lparam(x->s, "TZID", dtz, sizeof dtz)) dform = 'T';
            else if (strlen(v) >= 16 && (v[15] == 'Z' || v[15] == 'z')) dform = 'Z';
            else if (strlen(v) == 8) dform = 'D';
        }
    }
    struct cbuf b;
    cb_init(&b);
    depth = 0;
    for (int i = 0; i < L.n; i++) {
        const struct ln *x = &L.l[i];
        if (i == mb && need_tz) ical_vtimezone(&b, tzid, ed->tz);
        if (i == me) {
            char st[17];
            stamp(st, ed->now);
            if (fresh) line(&b, "UID:%s", uid);
            line(&b, "DTSTAMP:%s", st);
            if (!fresh) {
                line(&b, "LAST-MODIFIED:%s", st);
                line(&b, "SEQUENCE:%ld", seq < 0 ? 1 : seq + 1);
            }
            struct cbuf t;
            const char *const val[3] = { ed->summary, ed->location, ed->notes };
            static const char *const nm[3] = { "SUMMARY", "LOCATION", "DESCRIPTION" };
            for (int k = 0; k < 3; k++) {
                if (!(ed->what & (1u << k)) || !val[k] || !val[k][0]) continue;
                cb_init(&t);
                cb_puts(&t, nm[k]);
                cb_puts(&t, ":");
                ical_text(&t, val[k]);
                if (!t.nomem) ical_line(&b, t.p, t.n);
                else b.nomem = 1;
                cb_free(&t);
            }
            if (ed->what & CE_TIME) {
                when(&b, "DTSTART", tzid, ed->sday, ed->ssec, ed->allday);
                when(&b, "DTEND", tzid, ed->allday ? ed->eday + 1 : ed->eday, ed->esec, ed->allday);
            }
            if ((ed->what & CE_RRULE) && ed->freq > ICS_NONE && ed->freq <= ICS_YEARLY)
                line(&b, "RRULE:FREQ=%s", freqname[ed->freq]);
            if (ed->what & CE_EXDATE) {
                if (dform == 'D') when(&b, "EXDATE", "", ed->exday, 0, 1);
                else if (dform == 'T') {
                    char d[9], h[7];
                    ymd(d, ed->exday);
                    hms(h, ed->exsec);
                    int q = strchr(dtz, ',') || strchr(dtz, ';') || strchr(dtz, ':');
                    line(&b, q ? "EXDATE;TZID=\"%s\":%sT%s" : "EXDATE;TZID=%s:%sT%s", dtz, d, h);
                } else if (dform == 'Z') when(&b, "EXDATE", "", ed->exday, ed->exsec, 0);
                else {
                    char d[9], h[7];
                    ymd(d, ed->exday);
                    hms(h, ed->exsec);
                    line(&b, "EXDATE:%sT%s", d, h);
                }
            }
            raw(&b, text, x);
            depth--;
            continue;
        }
        if (is_begin(x)) { depth++; raw(&b, text, x); continue; }
        if (is_end(x)) { depth--; raw(&b, text, x); continue; }
        if (i > mb && i < me && depth == 2) {
            char n[24];
            lname(x->s, n, sizeof n);
            unsigned w = ed->what;
            if (!strcmp(n, "DTSTAMP") || !strcmp(n, "LAST-MODIFIED") || !strcmp(n, "SEQUENCE") ||
                ((w & CE_SUMMARY) && !strcmp(n, "SUMMARY")) || ((w & CE_LOCATION) && !strcmp(n, "LOCATION")) ||
                ((w & CE_NOTES) && !strcmp(n, "DESCRIPTION")) ||
                ((w & CE_TIME) && (!strcmp(n, "DTSTART") || !strcmp(n, "DTEND") || !strcmp(n, "DURATION"))) ||
                ((w & CE_RRULE) && !strcmp(n, "RRULE")))
                continue;
        }
        raw(&b, text, x);
    }
    lines_free(&L);
    if (b.nomem) { cb_free(&b); return 0; }
    if (outlen) *outlen = b.n;
    return b.p;
}

/* ---------------------------------------------------------------- import: split by UID */
struct blk { int b, e, g; unsigned hash; int uidless; };
int ical_split(const char *text, u32 len, void (*fn)(void *u, const char *uid, const char *t, u32 n), void *u)
{
    struct lines L;
    if (lines_read(&L, text, len) < 0) return -1;
    int cal = 0;
    for (int i = 0; i < L.n && !cal; i++) cal = is(&L.l[i], "BEGIN:VCALENDAR");
    if (!cal) { lines_free(&L); return -1; }
    int nb = 0, ng = 0, cap = 16;
    struct blk *bl = malloc((u32)cap * sizeof *bl);
    char (*uids)[200] = malloc(2000 * sizeof *uids);
    struct cbuf tz;
    cb_init(&tz);
    int depth = 0, start = -1, kind = 0, r = -1;
    char uid[200] = "";
    if (!bl || !uids) goto out;
    for (int i = 0; i < L.n; i++) {
        const struct ln *x = &L.l[i];
        if (is_begin(x)) {
            if (depth == 1) {
                start = i;
                kind = is(x, "BEGIN:VEVENT") ? 1 : is(x, "BEGIN:VTIMEZONE") ? 2 : 0;
                uid[0] = 0;
            }
            depth++;
            continue;
        }
        if (is_end(x)) {
            depth--;
            if (depth == 1 && start >= 0) {
                if (kind == 2)
                    for (int j = start; j <= i; j++) raw(&tz, text, &L.l[j]);
                else if (kind == 1) {
                    struct blk B = { start, i, -1, 0, 0 };
                    if (!uid[0]) {      /* (no UID: one made from its text, written in) */
                        B.uidless = 1;
                        B.hash = fnv(text + L.l[start].rs, L.l[i].re - L.l[start].rs);
                        snprintf(uid, sizeof uid, "import-%08x@zenix", B.hash);
                    }
                    for (int g = 0; g < ng; g++) if (!strcmp(uids[g], uid)) B.g = g;
                    if (B.g < 0 && ng < 2000) { B.g = ng; cpyn(uids[ng++], uid, sizeof uids[0]); }
                    if (B.g >= 0) {
                        if (nb == cap) {
                            struct blk *n2 = realloc(bl, (u32)cap * 2 * sizeof *bl);
                            if (!n2) goto out;
                            bl = n2;
                            cap *= 2;
                        }
                        bl[nb++] = B;
                    }
                }
                start = -1;
            }
            continue;
        }
        if (depth == 2 && kind == 1) {
            char n[8];
            lname(x->s, n, sizeof n);
            if (!strcmp(n, "UID")) cpyn(uid, lvalue(x->s), sizeof uid);
        }
    }
    if (tz.nomem) goto out;
    for (int g = 0; g < ng; g++) {
        struct cbuf o;
        cb_init(&o);
        cb_puts(&o, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Zenix//Zenith Calendar//EN\r\n");
        if (tz.n) cb_put(&o, tz.p, tz.n);
        for (int k = 0; k < nb; k++) {
            if (bl[k].g != g) continue;
            for (int j = bl[k].b; j <= bl[k].e; j++) {
                raw(&o, text, &L.l[j]);
                if (j == bl[k].b && bl[k].uidless) line(&o, "UID:%s", uids[g]);
            }
        }
        cb_puts(&o, "END:VCALENDAR\r\n");
        if (!o.nomem) fn(u, uids[g], o.p, o.n);
        cb_free(&o);
    }
    r = ng;
out:
    free(bl);
    free(uids);
    cb_free(&tz);
    lines_free(&L);
    return r;
}

/* ---------------------------------------------------------------- export: join */
void ical_join_init(struct ical_join *j) { memset(j, 0, sizeof *j); cb_init(&j->tz); cb_init(&j->ev); }
int ical_join_add(struct ical_join *j, const char *text, u32 len)
{
    struct lines L;
    if (lines_read(&L, text, len) < 0) return -1;
    int depth = 0, start = -1, kind = 0, added = 0;
    for (int i = 0; i < L.n; i++) {
        const struct ln *x = &L.l[i];
        if (is_begin(x)) {
            if (depth == 1) { start = i; kind = is(x, "BEGIN:VEVENT") ? 1 : is(x, "BEGIN:VTIMEZONE") ? 2 : 0; }
            depth++;
            continue;
        }
        if (!is_end(x)) continue;
        depth--;
        if (depth != 1 || start < 0) continue;
        if (kind == 1) {
            for (int k = start; k <= i; k++) raw(&j->ev, text, &L.l[k]);
            added++;
        } else if (kind == 2) {
            char id[64] = "";
            for (int k = start + 1; k < i; k++) {
                char n[8];
                lname(L.l[k].s, n, sizeof n);
                if (!strcmp(n, "TZID")) { cpyn(id, lvalue(L.l[k].s), sizeof id); break; }
            }
            int seen = 0;
            for (int k = 0; k < j->nseen; k++) if (!strcmp(j->seen[k], id)) seen = 1;
            if (!seen && j->nseen % 16 == 0) {
                char (*ns)[64] = realloc(j->seen, (u32)(j->nseen + 16) * sizeof *ns);
                if (ns) j->seen = ns;
                else seen = 1;
            }
            if (!seen) {
                cpyn(j->seen[j->nseen++], id, 64);
                for (int k = start; k <= i; k++) raw(&j->tz, text, &L.l[k]);
            }
        }
        start = -1;
    }
    lines_free(&L);
    j->nev += added;
    return added;
}
char *ical_join_end(struct ical_join *j, u32 *len)
{
    struct cbuf o;
    cb_init(&o);
    cb_puts(&o, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Zenix//Zenith Calendar//EN\r\n");
    if (j->tz.n) cb_put(&o, j->tz.p, j->tz.n);
    if (j->ev.n) cb_put(&o, j->ev.p, j->ev.n);
    cb_puts(&o, "END:VCALENDAR\r\n");
    int bad = o.nomem || j->tz.nomem || j->ev.nomem;
    cb_free(&j->tz);
    cb_free(&j->ev);
    free(j->seen);
    j->seen = 0;
    if (bad) { cb_free(&o); return 0; }
    if (len) *len = o.n;
    return o.p;
}
