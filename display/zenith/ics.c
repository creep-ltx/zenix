/* SPDX-License-Identifier: GPL-2.0-only */
/* iCalendar events (docs/d73-zenith-clock.md 6.5; ics.h): RFC 5545's lines unfolded, VTIMEZONE as a POSIX-style rule,
 * VEVENT with DTSTART/DTEND/DURATION, RRULE (FREQ, INTERVAL, COUNT, UNTIL, BYDAY, BYMONTHDAY, BYMONTH, WKST), EXDATE,
 * RECURRENCE-ID and STATUS. Every byte untrusted: nothing is read past the text's length. */
#ifdef HOST
#include <stdlib.h>
#include <string.h>
#else
#include "libz.h"
#endif
#include "ics.h"

#define LINEMAX 1024                    /* a logical line's bytes kept (the rest of a longer one is dropped) */

void ics_init(struct ics_store *s) { memset(s, 0, sizeof *s); }
void ics_free(struct ics_store *s)
{
    free(s->ev);
    ics_init(s);
}

/* ---------------------------------------------------------------- small helpers */
static int up(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static int ieqn(const char *a, const char *b, int n)  /* a's first n bytes are b (any case), b n bytes long */
{
    int i = 0;
    for (; i < n && b[i]; i++)
        if (up((unsigned char)a[i]) != up((unsigned char)b[i]))
            return 0;
    return i == n && !b[i];
}
static int isd(int c) { return c >= '0' && c <= '9'; }
static unsigned hash(const char *s)
{
    unsigned h = 2166136261u;
    while (*s)
        h = (h ^ (unsigned char)*s++) * 16777619u;
    return h;
}
static int num(const char **sp, int digits, int *v)  /* exactly `digits` digits */
{
    const char *s = *sp;
    int n = 0;
    for (int i = 0; i < digits; i++) {
        if (!isd((unsigned char)s[i]))
            return 0;
        n = n * 10 + (s[i] - '0');
    }
    *sp = s + digits;
    *v = n;
    return 1;
}
/* "YYYYMMDD[THHMMSS[Z]]" -> 1 and day, sec (-1: a date), *z (UTC); 0 not one */
static int datetime(const char *s, long *day, long *sec, int *z)
{
    int y, m, d, hh, mm, ss;
    if (!num(&s, 4, &y) || !num(&s, 2, &m) || !num(&s, 2, &d) || m < 1 || m > 12 || d < 1 || d > 31)
        return 0;
    *day = zc_days(y, m, d);
    *sec = -1;
    *z = 0;
    if (*s != 'T' && *s != 't')
        return 1;
    s++;
    if (!num(&s, 2, &hh) || !num(&s, 2, &mm) || !num(&s, 2, &ss) || hh > 24 || mm > 59 || ss > 60)
        return 0;
    *sec = hh * 3600L + mm * 60L + (ss > 59 ? 59 : ss);
    *z = *s == 'Z' || *s == 'z';
    return 1;
}
/* "[+-]P[nW][nD][T[nH][nM][nS]]" -> seconds (1: ok) */
static int duration(const char *s, long *out)
{
    int neg = 0;
    long t = 0;
    if (*s == '+' || *s == '-')
        neg = *s++ == '-';
    if (up((unsigned char)*s++) != 'P')
        return 0;
    int intime = 0, any = 0;
    while (*s) {
        if (up((unsigned char)*s) == 'T') {
            intime = 1;
            s++;
            continue;
        }
        long n = 0;
        int k = 0;
        while (isd((unsigned char)*s) && k < 7)
            n = n * 10 + (*s++ - '0'), k++;
        if (!k)
            return 0;
        int u = up((unsigned char)*s++);
        long mul = u == 'W' ? 604800L : u == 'D' ? 86400L : u == 'H' && intime ? 3600L : u == 'M' && intime ? 60L :
                   u == 'S' && intime ? 1L : 0;
        if (!mul || n > 3660L * 86400L / mul)
            return 0;
        t += n * mul;
        if (t > 3660L * 86400L)
            return 0;
        any = 1;
    }
    *out = neg ? -t : t;
    return any;
}
static int wdcode(const char *s)        /* "SU".."SA" -> 0..6, -1 */
{
    static const char c[7][3] = { "SU", "MO", "TU", "WE", "TH", "FR", "SA" };
    for (int i = 0; i < 7; i++)
        if (up((unsigned char)s[0]) == c[i][0] && up((unsigned char)s[1]) == c[i][1])
            return i;
    return -1;
}

/* ---------------------------------------------------------------- a line: NAME;PARAM=V;...:VALUE */
struct line {
    char *name, *value;
    char *tzid;                         /* the TZID parameter (0 none) */
    int isdate;                         /* VALUE=DATE */
};
static int split(char *l, struct line *o)
{
    memset(o, 0, sizeof *o);
    o->name = l;
    int q = 0;
    char *p = l;
    while (*p && (q || (*p != ';' && *p != ':'))) {
        if (*p == '"') q = !q;
        p++;
    }
    if (!*p)
        return 0;
    while (*p == ';') {                 /* the parameters */
        *p++ = 0;
        char *k = p;
        while (*p && *p != '=' && *p != ';' && *p != ':') p++;
        if (*p != '=')
            continue;
        *p++ = 0;
        char *v = p;
        q = 0;
        while (*p && (q || (*p != ';' && *p != ':'))) {
            if (*p == '"') q = !q;
            p++;
        }
        char c = *p;
        *p = 0;
        if (*v == '"') {                /* (a quoted value: the quotes dropped) */
            v++;
            int n = (int)strlen(v);
            if (n && v[n - 1] == '"') v[n - 1] = 0;
        }
        if (ieqn(k, "TZID", (int)strlen(k)))
            o->tzid = v;
        else if (ieqn(k, "VALUE", (int)strlen(k)) && ieqn(v, "DATE", (int)strlen(v)))
            o->isdate = 1;
        *p = c;
    }
    if (*p != ':')
        return 0;
    *p++ = 0;
    o->value = p;
    return 1;
}
static int named(const struct line *l, const char *n) { return ieqn(l->name, n, (int)strlen(l->name)); }

/* ---------------------------------------------------------------- zones */
static int zone_find(struct ics_store *s, const char *name)   /* -> an index, ICS_FLOAT not known */
{
    if (!name || !*name)
        return ICS_FLOAT;
    for (int i = 0; i < s->nzone; i++)
        if (!strcmp(s->zname[i], name))
            return i;
    const char *r = zc_zone_rule(name);
    if (!r || strlen(name) >= sizeof s->zname[0] || s->nzone >= ICS_NZONE)
        return ICS_FLOAT;
    zc_rule_parse(&s->zone[s->nzone], r);
    strcpy(s->zname[s->nzone], name);
    return s->nzone++;
}
/* a VTIMEZONE being read: its STANDARD and DAYLIGHT parts */
struct tzpart { long to, day, sec; int month, ord, wd, have; };
static void tz_finish(struct ics_store *s, const char *name, struct tzpart *p)   /* p[0] standard, p[1] daylight */
{
    if (!name[0] || !p[0].have || s->nzone >= ICS_NZONE || strlen(name) >= sizeof s->zname[0])
        return;
    for (int i = 0; i < s->nzone; i++)
        if (!strcmp(s->zname[i], name))
            return;                     /* (the first file's wins) */
    struct zc_rule *z = &s->zone[s->nzone];
    zc_utc(z);
    z->sname[0] = 0;
    z->std = p[0].to;
    if (p[1].have && p[0].month && p[1].month && p[0].ord && p[1].ord) {
        z->has_dst = 1;
        z->dst = p[1].to;
        z->on = (struct zc_when){ 0, (unsigned char)p[1].month, (unsigned char)(p[1].ord < 0 ? 5 : p[1].ord),
                                  (unsigned char)p[1].wd, 0, p[1].sec < 0 ? 0 : p[1].sec };
        z->off = (struct zc_when){ 0, (unsigned char)p[0].month, (unsigned char)(p[0].ord < 0 ? 5 : p[0].ord),
                                   (unsigned char)p[0].wd, 0, p[0].sec < 0 ? 0 : p[0].sec };
    }
    strcpy(s->zname[s->nzone++], name);
}
static long offset(const char *v)       /* "+0100", "-0530", "+013000" -> seconds east */
{
    int neg = *v == '-', h, m, sec = 0;
    if (*v == '+' || *v == '-')
        v++;
    if (!num(&v, 2, &h) || !num(&v, 2, &m))
        return 0;
    num(&v, 2, &sec);
    long o = h * 3600L + m * 60L + sec;
    return o > 26 * 3600L ? 0 : neg ? -o : o;
}

/* ---------------------------------------------------------------- times of an event */
static zc_t wall_utc(const struct ics_store *s, int tz, long day, long sec)
{
    zc_t w = (zc_t)day * 86400 + sec;
    return tz >= 0 && tz < s->nzone ? zc_toutc(&s->zone[tz], w) : w;   /* (floating: taken as UTC here) */
}
static long utc_day(const struct ics_store *s, int tz, zc_t u, long *sec)   /* a UTC time in the event's zone */
{
    zc_t w = tz >= 0 && tz < s->nzone ? zc_tolocal(&s->zone[tz], u) : u;
    long d = zc_day(w);
    if (sec)
        *sec = (long)(w - (zc_t)d * 86400);
    return d;
}
static void rrule(const struct ics_store *s, struct ics_ev *e, char *v)
{
    e->interval = 1;
    e->wkst = 1;
    while (*v) {
        char *k = v, *val;
        while (*v && *v != '=' && *v != ';') v++;
        if (*v != '=') {
            while (*v && *v != ';') v++;
            if (*v) v++;
            continue;
        }
        *v++ = 0;
        val = v;
        while (*v && *v != ';') v++;
        if (*v) *v++ = 0;
        int kl = (int)strlen(k);
        if (ieqn(k, "FREQ", kl)) {
            int vl = (int)strlen(val);
            e->freq = ieqn(val, "DAILY", vl) ? ICS_DAILY : ieqn(val, "WEEKLY", vl) ? ICS_WEEKLY :
                      ieqn(val, "MONTHLY", vl) ? ICS_MONTHLY : ieqn(val, "YEARLY", vl) ? ICS_YEARLY :
                      (ieqn(val, "HOURLY", vl) || ieqn(val, "MINUTELY", vl) || ieqn(val, "SECONDLY", vl)) ? ICS_DAILY :
                      ICS_NONE;
        } else if (ieqn(k, "INTERVAL", kl) || ieqn(k, "COUNT", kl)) {
            long n = 0;
            for (int i = 0; isd((unsigned char)val[i]) && i < 6; i++)
                n = n * 10 + (val[i] - '0');
            if (n > 60000) n = 60000;
            if (ieqn(k, "COUNT", kl))
                e->count = (unsigned short)(n ? n : 1);
            else
                e->interval = (unsigned short)(n ? n : 1);
        } else if (ieqn(k, "UNTIL", kl)) {
            long d, sec;
            int z;
            if (datetime(val, &d, &sec, &z)) {
                if (sec < 0)
                    e->uday = d, e->usec = 86399;
                else if (z)
                    e->uday = utc_day(s, e->tz, (zc_t)d * 86400 + sec, &e->usec);
                else
                    e->uday = d, e->usec = sec;
            }
        } else if (ieqn(k, "BYDAY", kl)) {
            for (char *p = val; *p;) {
                int sign = 1, n = 0, any = 0;
                if (*p == '+' || *p == '-') sign = *p++ == '-' ? -1 : 1;
                while (isd((unsigned char)*p) && n < 60) n = n * 10 + (*p++ - '0'), any = 1;
                int wd = p[0] && p[1] ? wdcode(p) : -1;
                if (wd >= 0) {
                    e->wdmask |= (unsigned char)(1 << wd);
                    if (any && n >= 1 && n <= 5 && !e->ord)
                        e->ord = (signed char)(sign * n);
                    p += 2;
                }
                while (*p && *p != ',') p++;
                if (*p) p++;
            }
        } else if (ieqn(k, "BYMONTHDAY", kl)) {
            int sign = *val == '-' ? -1 : 1, n = 0;
            char *p = val + (*val == '-' || *val == '+');
            while (isd((unsigned char)*p) && n < 100) n = n * 10 + (*p++ - '0');
            if (n >= 1 && n <= 31)
                e->mday = (signed char)(sign * n);
        } else if (ieqn(k, "BYMONTH", kl)) {
            for (char *p = val; *p;) {
                int n = 0;
                while (isd((unsigned char)*p) && n < 100) n = n * 10 + (*p++ - '0');
                if (n >= 1 && n <= 12)
                    e->months |= (unsigned short)(1 << n);
                while (*p && *p != ',') p++;
                if (*p) p++;
            }
        } else if (ieqn(k, "WKST", kl)) {
            int wd = val[0] && val[1] ? wdcode(val) : -1;
            if (wd >= 0)
                e->wkst = (unsigned char)wd;
        }
    }
}
static void text_copy(char *out, const char *v)  /* a TEXT value unescaped, cut on a whole character */
{
    int n = 0;
    for (; *v && n < ICS_SUM - 1; v++) {
        char c = *v;
        if (c == '\\' && v[1]) {
            v++;
            c = *v == 'n' || *v == 'N' ? ' ' : *v;
        }
        if ((unsigned char)c < 32 || c == 127)
            c = ' ';
        out[n++] = c;
    }
    if (*v && ((unsigned char)*v & 0xC0) == 0x80) {    /* cut inside a UTF-8 character: the whole of it dropped */
        while (n > 0 && ((unsigned char)out[n - 1] & 0xC0) == 0x80)
            n--;
        if (n > 0)
            n--;
    }
    out[n] = 0;
}

/* ---------------------------------------------------------------- a file */
struct evtmp {                          /* an event's lines kept until END:VEVENT (their times need its zone) */
    struct ics_ev e;
    char start[24], end[24], dur[24], rrule[200], rid[24];
    char stz[40], etz[40];
    int sdate, edate, cancelled, has_start;
    char ex[ICS_NEX][24];
    char extz[40];
    int nex;
    char uid[80];
};
static void ev_end(struct ics_store *s, struct evtmp *t)
{
    struct ics_ev *e = &t->e;
    long d, sec, d2, sec2;
    int z, z2;
    if (t->cancelled || !t->has_start || !datetime(t->start, &d, &sec, &z))
        return;
    if (t->sdate)
        sec = -1;
    e->tz = (signed char)(z ? ICS_UTC : sec < 0 ? ICS_FLOAT : zone_find(s, t->stz));
    e->sday = d;
    e->ssec = sec;
    e->uday = ZC_NODAY;
    e->rid = ZC_NODAY;
    e->uid = hash(t->uid);
    if (sec < 0) {                      /* all day: DTEND's date (exclusive), or DURATION's days */
        long dur;
        e->dur = 1;
        if (t->end[0] && datetime(t->end, &d2, &sec2, &z2) && d2 > d)
            e->dur = d2 - d;
        else if (t->dur[0] && duration(t->dur, &dur) && dur >= 86400)
            e->dur = dur / 86400;
        if (e->dur > 3660)
            e->dur = 3660;
    } else {
        long dur;
        e->dur = 0;
        if (t->end[0] && datetime(t->end, &d2, &sec2, &z2) && sec2 >= 0) {
            int etz = z2 ? ICS_UTC : t->etz[0] ? zone_find(s, t->etz) : e->tz;
            zc_t a = wall_utc(s, e->tz, d, sec), b = wall_utc(s, etz, d2, sec2);
            if (etz == ICS_FLOAT && e->tz != ICS_FLOAT)
                b = a + ((zc_t)d2 * 86400 + sec2 - ((zc_t)d * 86400 + sec));
            if (b > a && b - a <= 3660L * 86400L)
                e->dur = (long)(b - a);
        } else if (t->dur[0] && duration(t->dur, &dur) && dur > 0)
            e->dur = dur;
    }
    if (t->rrule[0])
        rrule(s, e, t->rrule);
    if (e->freq == ICS_DAILY && e->wdmask)    /* (every weekday as a daily rule: the same as a weekly one) */
        e->freq = ICS_WEEKLY;
    for (int i = 0; i < t->nex && e->nex < ICS_NEX; i++) {
        if (!datetime(t->ex[i], &d2, &sec2, &z2))
            continue;
        if (z2 && sec2 >= 0)
            d2 = utc_day(s, e->tz, (zc_t)d2 * 86400 + sec2, 0);
        e->ex[e->nex++] = d2;
    }
    if (t->rid[0] && datetime(t->rid, &d2, &sec2, &z2))
        e->rid = z2 && sec2 >= 0 ? utc_day(s, e->tz, (zc_t)d2 * 86400 + sec2, 0) : d2;
    if (s->n >= ICS_MAXEV) {
        s->full++;
        return;
    }
    if (s->n == s->cap) {
        int nc = s->cap ? s->cap * 2 : 32;
        if (nc > ICS_MAXEV) nc = ICS_MAXEV;
        struct ics_ev *ne = realloc(s->ev, (unsigned)nc * sizeof *ne);
        if (!ne) {
            s->full++;
            return;
        }
        s->ev = ne;
        s->cap = nc;
    }
    e->src = s->src;
    s->ev[s->n++] = *e;
}
static void cpy(char *d, const char *v, unsigned cap)
{
    unsigned n = 0;
    while (v[n] && n < cap - 1) { d[n] = v[n]; n++; }
    d[n] = 0;
}
/* pass 0: the VTIMEZONEs; pass 1: the VEVENTs */
static int pass(struct ics_store *s, const char *text, unsigned len, int which, char *l, struct evtmp *t)
{
    unsigned i = 0;
    int incal = 0, inev = 0, intz = 0, part = -1, other = 0, added = 0, cal = 0;
    char tzname[40];
    struct tzpart tp[2], cur;
    tzname[0] = 0;
    memset(tp, 0, sizeof tp);
    memset(&cur, 0, sizeof cur);
    while (i < len) {
        unsigned n = 0;                 /* the next logical line: unfolded */
        for (;;) {
            while (i < len && text[i] != '\n' && text[i] != '\r') {
                if (n < LINEMAX - 1 && text[i])
                    l[n++] = text[i];
                i++;
            }
            if (i < len && text[i] == '\r') i++;
            if (i < len && text[i] == '\n') i++;
            if (i < len && (text[i] == ' ' || text[i] == '\t'))
                i++;                    /* (a folded line goes on) */
            else
                break;
        }
        l[n] = 0;
        struct line ln;
        if (!n || !split(l, &ln))
            continue;
        if (named(&ln, "BEGIN")) {
            int vl = (int)strlen(ln.value);
            if (ieqn(ln.value, "VCALENDAR", vl))
                incal = cal = 1;
            else if (!incal)
                ;
            else if (other)
                other++;
            else if (ieqn(ln.value, "VEVENT", vl) && !inev && !intz) {
                inev = 1;
                memset(t, 0, sizeof *t);
            } else if (ieqn(ln.value, "VTIMEZONE", vl) && !inev && !intz) {
                intz = 1;
                tzname[0] = 0;
                memset(tp, 0, sizeof tp);
            } else if (intz && (ieqn(ln.value, "STANDARD", vl) || ieqn(ln.value, "DAYLIGHT", vl)) && part < 0) {
                part = ieqn(ln.value, "DAYLIGHT", vl);
                memset(&cur, 0, sizeof cur);
                cur.day = ZC_NODAY;
            } else
                other = 1;              /* (VALARM and the rest: their lines are not the event's) */
            continue;
        }
        if (named(&ln, "END")) {
            int vl = (int)strlen(ln.value);
            if (other)
                other--;
            else if (inev && ieqn(ln.value, "VEVENT", vl)) {
                inev = 0;
                if (which == 1) {
                    int had = s->n;
                    ev_end(s, t);
                    added += s->n - had;
                }
            } else if (part >= 0 && (ieqn(ln.value, "STANDARD", vl) || ieqn(ln.value, "DAYLIGHT", vl))) {
                cur.have = 1;               /* (the part with the latest start is the one in use) */
                if (!tp[part].have || cur.day >= tp[part].day)
                    tp[part] = cur;
                part = -1;
            } else if (intz && ieqn(ln.value, "VTIMEZONE", vl)) {
                intz = 0;
                part = -1;
                if (which == 0)
                    tz_finish(s, tzname, tp);
            } else if (ieqn(ln.value, "VCALENDAR", vl))
                incal = inev = intz = 0, part = -1;
            continue;
        }
        if (other)
            continue;
        if (intz && which == 0) {
            if (part < 0 && named(&ln, "TZID"))
                cpy(tzname, ln.value, sizeof tzname);
            else if (part >= 0 && named(&ln, "TZOFFSETTO"))
                cur.to = offset(ln.value);
            else if (part >= 0 && named(&ln, "DTSTART")) {
                long d, sec;
                int z;
                if (datetime(ln.value, &d, &sec, &z))
                    cur.day = d, cur.sec = sec;
            } else if (part >= 0 && named(&ln, "RRULE")) {
                struct ics_ev e;
                memset(&e, 0, sizeof e);
                e.tz = ICS_FLOAT;
                rrule(s, &e, ln.value);
                for (int m = 1; m <= 12; m++)
                    if (e.months & 1 << m) cur.month = m;
                for (int w = 0; w < 7; w++)
                    if (e.wdmask & 1 << w) cur.wd = w;
                cur.ord = e.ord;
            }
            continue;
        }
        if (!inev || which != 1)
            continue;
        if (named(&ln, "SUMMARY"))
            text_copy(t->e.sum, ln.value);
        else if (named(&ln, "DTSTART")) {
            cpy(t->start, ln.value, sizeof t->start);
            cpy(t->stz, ln.tzid ? ln.tzid : "", sizeof t->stz);
            t->sdate = ln.isdate;
            t->has_start = 1;
        } else if (named(&ln, "DTEND")) {
            cpy(t->end, ln.value, sizeof t->end);
            cpy(t->etz, ln.tzid ? ln.tzid : "", sizeof t->etz);
            t->edate = ln.isdate;
        } else if (named(&ln, "DURATION"))
            cpy(t->dur, ln.value, sizeof t->dur);
        else if (named(&ln, "RRULE"))
            cpy(t->rrule, ln.value, sizeof t->rrule);
        else if (named(&ln, "RECURRENCE-ID"))
            cpy(t->rid, ln.value, sizeof t->rid);
        else if (named(&ln, "UID"))
            cpy(t->uid, ln.value, sizeof t->uid);
        else if (named(&ln, "STATUS"))
            t->cancelled = ieqn(ln.value, "CANCELLED", (int)strlen(ln.value));
        else if (named(&ln, "EXDATE"))
            for (char *p = ln.value; *p && t->nex < ICS_NEX;) {
                char *c = p;
                while (*c && *c != ',') c++;
                char k = *c;
                *c = 0;
                cpy(t->ex[t->nex++], p, sizeof t->ex[0]);
                p = k ? c + 1 : c;
            }
    }
    return cal ? added : -1;
}
int ics_parse(struct ics_store *s, const char *text, unsigned len)
{
    char *l = malloc(LINEMAX);
    struct evtmp *t = malloc(sizeof *t);
    int r = -1;
    if (l && t && (r = pass(s, text, len, 0, l, t)) >= 0)
        r = pass(s, text, len, 1, l, t);
    free(l);
    free(t);
    return r;
}
void ics_done(struct ics_store *s)
{
    for (int i = 0; i < s->n; i++) {
        struct ics_ev *o = &s->ev[i];
        if (o->rid == ZC_NODAY)
            continue;
        for (int j = 0; j < s->n; j++) {
            struct ics_ev *m = &s->ev[j];
            if (m->rid == ZC_NODAY && m->freq && m->uid == o->uid && m->nex < ICS_NEX) {
                m->ex[m->nex++] = o->rid;
                break;
            }
        }
    }
}

/* ---------------------------------------------------------------- expanding a rule */
typedef void (*occ_fn)(void *u, const struct ics_ev *e, long day);
struct walk {
    const struct ics_ev *e;
    long d0, d1, n;
    occ_fn fn;
    void *u;
};
static int cand(struct walk *w, long day)   /* -> 0: no more */
{
    const struct ics_ev *e = w->e;
    if (day < e->sday)
        return 1;
    w->n++;
    if (e->count && w->n > e->count)
        return 0;
    if (e->uday != ZC_NODAY && (day > e->uday || (day == e->uday && e->ssec > e->usec)))
        return 0;
    if (day > w->d1)
        return 0;
    if (day >= w->d0) {
        for (int i = 0; i < e->nex; i++)
            if (e->ex[i] == day)
                return 1;
        w->fn(w->u, e, day);
    }
    return 1;
}
static int month_days(struct walk *w, int y, int m, int dflt)  /* a month's candidates in order -> 0: no more */
{
    const struct ics_ev *e = w->e;
    int md = zc_mdays(y, m);
    long first = zc_days(y, m, 1);
    if (e->mday) {
        int d = e->mday > 0 ? e->mday : md + e->mday + 1;
        return d < 1 || d > md ? 1 : cand(w, first + d - 1);
    }
    if (e->wdmask && e->ord) {
        int wd = 0;
        while (!(e->wdmask & 1 << wd)) wd++;
        long d = zc_nth(y, m, wd, e->ord);
        if (e->ord == 5 && d != ZC_NODAY && d - first < 28)
            return 1;                   /* (a fifth one that is not there) */
        return d == ZC_NODAY ? 1 : cand(w, d);
    }
    if (e->wdmask) {
        for (int d = 0; d < md; d++)
            if ((e->wdmask & 1 << zc_wday(first + d)) && !cand(w, first + d))
                return 0;
        return 1;
    }
    return dflt > md ? 1 : cand(w, first + dflt - 1);  /* (the 31st: months without one are skipped) */
}
static void expand(const struct ics_ev *e, long d0, long d1, occ_fn fn, void *u)
{
    struct walk w = { e, d0, d1, 0, fn, u };
    long k = e->interval ? e->interval : 1;
    int y0, m0, dd0;
    zc_civil(e->sday, &y0, &m0, &dd0);
    switch (e->freq) {
    case ICS_NONE:
        cand(&w, e->sday);
        return;
    case ICS_DAILY: {
        long i = 0;
        if (d0 > e->sday)
            i = (d0 - e->sday) / k;
        if (e->count) {                 /* (one occurrence a step: the count is the step's number) */
            if (i >= e->count) return;
            w.n = i;
        }
        for (long g = 0; g < ICS_STEPS && cand(&w, e->sday + i * k); i++, g++)
            ;
        return;
    }
    case ICS_WEEKLY: {
        unsigned char mask = e->wdmask ? e->wdmask : (unsigned char)(1 << zc_wday(e->sday));
        long ws0 = e->sday - (zc_wday(e->sday) - e->wkst + 7) % 7, p = 0;
        if (!e->count && d0 > ws0) {
            p = (d0 - ws0) / (7 * k) - 1;
            if (p < 0) p = 0;
        }
        for (long g = 0; g < ICS_STEPS; p++, g++) {
            long ws = ws0 + 7 * k * p;
            if (ws > d1)
                return;
            for (int j = 0; j < 7; j++)
                if ((mask & 1 << zc_wday(ws + j)) && !cand(&w, ws + j))
                    return;
        }
        return;
    }
    case ICS_MONTHLY: {
        long mi0 = (long)y0 * 12 + (m0 - 1), p = 0;
        if (!e->count && d0 > e->sday) {
            int y, m, d;
            zc_civil(d0, &y, &m, &d);
            p = ((long)y * 12 + (m - 1) - mi0) / k - 1;
            if (p < 0) p = 0;
        }
        for (long g = 0; g < ICS_STEPS; p++, g++) {
            long mi = mi0 + k * p;
            int y = (int)(mi / 12), m = (int)(mi % 12) + 1;
            if (zc_days(y, m, 1) > d1 || !month_days(&w, y, m, dd0))
                return;
        }
        return;
    }
    case ICS_YEARLY: {
        long p = 0;
        if (!e->count && d0 > e->sday) {
            int y, m, d;
            zc_civil(d0, &y, &m, &d);
            p = (y - y0) / k - 1;
            if (p < 0) p = 0;
        }
        unsigned short months = e->months ? e->months : (unsigned short)(1 << m0);
        for (long g = 0; g < ICS_STEPS; p++, g++) {
            long y = y0 + k * p;
            if (y > 9999 || zc_days((int)y, 1, 1) > d1)
                return;
            for (int m = 1; m <= 12; m++)
                if ((months & 1 << m) && !month_days(&w, (int)y, m, dd0))
                    return;
        }
        return;
    }
    }
}

/* ---------------------------------------------------------------- days of the clock's zone */
struct view {
    const struct ics_store *s;
    const struct zc_rule *tz;
    long day0;
    int n;
    unsigned char *mark;                /* ics_marks */
    struct ics_occ *out;                /* ics_day */
    int max, cnt;
    void (*span)(void *u, const struct ics_span *o);   /* ics_span */
    void *su;
};
/* an occurrence's start and end in the clock's local seconds (all day: days) */
static void place(const struct view *v, const struct ics_ev *e, long day, zc_t *a, zc_t *b)
{
    if (e->ssec < 0) {
        *a = day;
        *b = day + e->dur;
        return;
    }
    zc_t wall = (zc_t)day * 86400 + e->ssec;
    *a = e->tz == ICS_FLOAT ? wall : zc_tolocal(v->tz, wall_utc(v->s, e->tz, day, e->ssec));
    *b = *a + e->dur;
}
static void on_mark(void *u, const struct ics_ev *e, long day)
{
    struct view *v = u;
    zc_t a, b;
    place(v, e, day, &a, &b);
    long da, db;
    if (e->ssec < 0)
        da = (long)a, db = (long)b - 1;
    else {
        da = zc_day(a);
        db = b > a ? zc_day(b - 1) : da;
    }
    for (long d = da < v->day0 ? v->day0 : da; d <= db && d < v->day0 + v->n; d++)
        v->mark[d - v->day0] = 1;
}
static void on_day(void *u, const struct ics_ev *e, long day)
{
    struct view *v = u;
    zc_t a, b;
    place(v, e, day, &a, &b);
    struct ics_occ o;
    o.sum = e->sum;
    o.allday = e->ssec < 0;
    if (o.allday) {
        if (v->day0 < a || v->day0 >= b)
            return;
        o.start = o.end = 0;
    } else {
        zc_t m = (zc_t)v->day0 * 86400;
        if (!(a < m + 86400 && (b > m || (b == a && a >= m))))
            return;
        o.start = (long)(a - m);
        o.end = (long)(b - m);
    }
    int i = v->cnt++ < v->max ? v->cnt - 1 : v->max;   /* (sorted in: all-day first, then by the start) */
    while (i > 0 && (o.allday > v->out[i - 1].allday || (o.allday == v->out[i - 1].allday && !o.allday &&
                                                         o.start < v->out[i - 1].start))) {
        if (i < v->max)
            v->out[i] = v->out[i - 1];
        i--;
    }
    if (i < v->max)
        v->out[i] = o;
}
static void each(struct view *v, long lo, long hi, occ_fn fn)
{
    for (int i = 0; i < v->s->n; i++) {
        const struct ics_ev *e = &v->s->ev[i];
        long back = (e->ssec < 0 ? e->dur : e->dur / 86400 + 1) + 2;   /* (an earlier start reaching in; a zone apart) */
        expand(e, lo - back, hi + 2, fn, v);
    }
}
static void on_span(void *u, const struct ics_ev *e, long day)
{
    struct view *v = u;
    struct ics_span o;
    place(v, e, day, &o.a, &o.b);
    o.allday = e->ssec < 0;
    o.ev = (int)(e - v->s->ev);
    o.eday = day;
    zc_t lo = v->day0, hi = v->day0 + v->n;   /* (days; timed: seconds) */
    if (o.allday ? (o.b <= lo || o.a >= hi) : (o.b <= lo * 86400 && !(o.a == o.b && o.a >= lo * 86400)) || o.a >= hi * 86400)
        return;
    v->span(v->su, &o);
}
void ics_span(const struct ics_store *s, const struct zc_rule *tz, long day0, int n,
              void (*fn)(void *u, const struct ics_span *o), void *u)
{
    struct view v = { s, tz, day0, n, 0, 0, 0, 0, fn, u };
    each(&v, day0, day0 + n - 1, on_span);
}
void ics_first(const struct ics_store *s, const struct zc_rule *tz, int ev, struct ics_span *o)
{
    struct view v = { s, tz, 0, 0, 0, 0, 0, 0, 0, 0 };
    const struct ics_ev *e = &s->ev[ev];
    place(&v, e, e->sday, &o->a, &o->b);
    o->allday = e->ssec < 0;
    o->ev = ev;
    o->eday = e->sday;
}
int ics_day(const struct ics_store *s, const struct zc_rule *tz, long day, struct ics_occ *out, int max)
{
    struct view v = { s, tz, day, 1, 0, out, max, 0, 0, 0 };
    each(&v, day, day, on_day);
    return v.cnt;
}
void ics_marks(const struct ics_store *s, const struct zc_rule *tz, long day0, int n, unsigned char *mark)
{
    struct view v = { s, tz, day0, n, mark, 0, 0, 0, 0, 0 };
    memset(mark, 0, (unsigned)n);
    each(&v, day0, day0 + n - 1, on_mark);
}
