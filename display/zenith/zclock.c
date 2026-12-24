/* SPDX-License-Identifier: GPL-2.0-only */
/* The clock's dates, zones and texts (docs/d73-zenith-clock.md 3-4; zclock.h). */
#ifdef HOST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#else
#include "libz.h"
#endif
#include "zclock.h"

/* ---------------------------------------------------------------- days */
static long fdiv(long a, long b) { return a / b - (a % b && a < 0); }
long zc_day(zc_t t) { return fdiv((long)(t >> 7), 675); }   /* (86400 = 128 x 675: two floors are one) */
long zc_days(int y, int m, int d)
{
    long yy = y + fdiv(m - 1, 12);      /* (a month out of 1-12 carries into the year) */
    int mm = (int)((m - 1) - fdiv(m - 1, 12) * 12) + 1;
    yy -= mm <= 2;                      /* (H. Hinnant's days_from_civil) */
    long era = fdiv(yy, 400);
    long yoe = yy - era * 400;
    long doy = (153 * (mm + (mm > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}
void zc_civil(long day, int *y, int *m, int *d)
{
    day += 719468;
    long era = fdiv(day, 146097);
    long doe = day - era * 146097;
    long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yoe + era * 400 + (*m <= 2));
}
int zc_wday(long day) { long w = (day + 4) % 7; return (int)(w < 0 ? w + 7 : w); }    /* 1970-01-01 a Thursday */
static int leap(int y) { return (y % 4 == 0 && y % 100) || y % 400 == 0; }
int zc_mdays(int y, int m)
{
    static const unsigned char n[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    return m < 1 || m > 12 ? 30 : n[m - 1] + (m == 2 && leap(y));
}
int zc_week(long day, int start)
{
    int y, m, d;
    if (start == 1) {                   /* ISO 8601: the week's Thursday decides the year */
        long thu = day - (zc_wday(day) + 6) % 7 + 3;
        zc_civil(thu, &y, &m, &d);
        return (int)((thu - zc_days(y, 1, 1)) / 7 + 1);
    }
    long last = day + (6 - (zc_wday(day) - start + 7) % 7);   /* the week's last day: its year counts */
    zc_civil(last, &y, &m, &d);
    long j1 = zc_days(y, 1, 1);
    int off = (zc_wday(j1) - start + 7) % 7;
    return (int)((last - j1 + off) / 7 + 1);
}
long zc_nth(int y, int m, int wd, int n)
{
    if (m < 1 || m > 12 || wd < 0 || wd > 6 || n == 0 || n > 5 || n < -5)
        return ZC_NODAY;
    int md = zc_mdays(y, m);
    long first = zc_days(y, m, 1);
    if (n > 0) {
        long dd = first + (wd - zc_wday(first) + 7) % 7 + 7 * (n - 1);
        if (dd - first >= md)
            return n == 5 ? dd - 7 : ZC_NODAY;  /* (POSIX's week 5 is the last; an .ics 5th one that is not: none) */
        return dd;
    }
    long lastd = first + md - 1;
    long dd = lastd - (zc_wday(lastd) - wd + 7) % 7 + 7 * (n + 1);
    return dd < first ? ZC_NODAY : dd;
}

/* ---------------------------------------------------------------- small string helpers */
static int lc(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int ieq(const char *a, const char *b)
{
    while (*a && lc((unsigned char)*a) == lc((unsigned char)*b))
        a++, b++;
    return !*a && !*b;
}
static int isdig(int c) { return c >= '0' && c <= '9'; }
static int isalp(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

/* ---------------------------------------------------------------- POSIX TZ rules */
void zc_utc(struct zc_rule *z)
{
    memset(z, 0, sizeof *z);
    strcpy(z->sname, "UTC");
}
static const char *pname(const char *s, char *out)    /* "CET" or "<+03>" -> after it, 0 bad */
{
    int n = 0;
    if (*s == '<') {
        s++;
        while (*s && *s != '>' && n < 7)
            out[n++] = *s++;
        if (*s != '>' || n < 1)
            return 0;
        s++;
    } else {
        while (isalp((unsigned char)*s) && n < 7)
            out[n++] = *s++;
        if (isalp((unsigned char)*s) || n < 3)
            return 0;
    }
    out[n] = 0;
    return s;
}
static const char *phms(const char *s, long *v, int sign)  /* [+-]h[:mm[:ss]] -> seconds */
{
    int neg = 0;
    if (sign && (*s == '+' || *s == '-'))
        neg = *s++ == '-';
    if (!isdig((unsigned char)*s))
        return 0;
    long h = 0, m = 0, sec = 0;
    while (isdig((unsigned char)*s) && h < 1000)
        h = h * 10 + (*s++ - '0');
    if (*s == ':') {
        s++;
        if (!isdig((unsigned char)*s)) return 0;
        while (isdig((unsigned char)*s) && m < 100) m = m * 10 + (*s++ - '0');
        if (*s == ':') {
            s++;
            if (!isdig((unsigned char)*s)) return 0;
            while (isdig((unsigned char)*s) && sec < 100) sec = sec * 10 + (*s++ - '0');
        }
    }
    if (h > 167 || m > 59 || sec > 59)
        return 0;
    *v = (h * 3600 + m * 60 + sec) * (neg ? -1 : 1);
    return s;
}
static const char *pnum(const char *s, int *v, int lo, int hi)
{
    if (!isdig((unsigned char)*s))
        return 0;
    int n = 0;
    while (isdig((unsigned char)*s) && n <= hi)
        n = n * 10 + (*s++ - '0');
    if (n < lo || n > hi)
        return 0;
    *v = n;
    return s;
}
static const char *pwhen(const char *s, struct zc_when *w)
{
    int a, b, c;
    memset(w, 0, sizeof *w);
    if (*s == 'M') {
        if (!(s = pnum(s + 1, &a, 1, 12)) || *s++ != '.' || !(s = pnum(s, &b, 1, 5)) || *s++ != '.' ||
            !(s = pnum(s, &c, 0, 6)))
            return 0;
        w->kind = 0; w->m = (unsigned char)a; w->w = (unsigned char)b; w->d = (unsigned char)c;
    } else if (*s == 'J') {
        if (!(s = pnum(s + 1, &a, 1, 365)))
            return 0;
        w->kind = 1; w->n = (short)a;
    } else {
        if (!(s = pnum(s, &a, 0, 365)))
            return 0;
        w->kind = 2; w->n = (short)a;
    }
    w->time = 7200;
    if (*s == '/') {
        if (!(s = phms(s + 1, &w->time, 1)))
            return 0;
    }
    return s;
}
int zc_rule_parse(struct zc_rule *z, const char *s)
{
    struct zc_rule r;
    memset(&r, 0, sizeof r);
    long off;
    if (!s || !(s = pname(s, r.sname)) || !(s = phms(s, &off, 1)))
        goto bad;
    r.std = -off;
    if (*s) {
        if (!(s = pname(s, r.dname)))
            goto bad;
        r.has_dst = 1;
        r.dst = r.std + 3600;
        if (*s && *s != ',') {
            if (!(s = phms(s, &off, 1)))
                goto bad;
            r.dst = -off;
        }
        if (*s == ',') {
            if (!(s = pwhen(s + 1, &r.on)) || *s++ != ',' || !(s = pwhen(s, &r.off)))
                goto bad;
        } else {                        /* (no rule: the US's, as the C libraries take it) */
            r.on = (struct zc_when){ 0, 3, 2, 0, 0, 7200 };
            r.off = (struct zc_when){ 0, 11, 1, 0, 0, 7200 };
        }
    }
    if (*s)
        goto bad;
    *z = r;
    return 0;
bad:
    zc_utc(z);
    return -1;
}

/* the built-in zones: the names people choose first (zc_nzones of them), then other names .ics files carry */
static const char *const rules[] = {
    "UTC0", "GMT0BST,M3.5.0/1,M10.5.0", "GMT0IST,M3.5.0/1,M10.5.0", "WET0WEST,M3.5.0/1,M10.5.0", "GMT0",
    "CET-1CEST,M3.5.0,M10.5.0/3", "EET-2EEST,M3.5.0/3,M10.5.0/4", "<+03>-3", "MSK-3",
    "EST5EDT,M3.2.0,M11.1.0", "CST6CDT,M3.2.0,M11.1.0", "MST7MDT,M3.2.0,M11.1.0", "MST7", "PST8PDT,M3.2.0,M11.1.0",
    "AKST9AKDT,M3.2.0,M11.1.0", "HST10", "AST4ADT,M3.2.0,M11.1.0", "NST3:30NDT,M3.2.0,M11.1.0", "CST6", "<-03>3",
    "<-05>5", "<-04>4<-03>,M9.1.6/24,M4.1.6/24", "EET-2EEST,M4.5.5/0,M10.5.4/24", "SAST-2", "WAT-1", "EAT-3",
    "<+04>-4", "IST-5:30", "<+07>-7", "CST-8", "HKT-8", "<+08>-8", "JST-9", "KST-9", "IST-2IDT,M3.4.4/26,M10.5.0",
    "AWST-8", "ACST-9:30ACDT,M10.1.0,M4.1.0/3", "AEST-10", "AEST-10AEDT,M10.1.0,M4.1.0/3",
    "NZST-12NZDT,M9.5.0,M4.1.0/3",
};
static const struct { const char *name; unsigned char r; } zones[] = {
    { "UTC", 0 },
    { "Europe/London", 1 }, { "Europe/Dublin", 2 }, { "Europe/Lisbon", 3 }, { "Atlantic/Reykjavik", 4 },
    { "Europe/Stockholm", 5 }, { "Europe/Oslo", 5 }, { "Europe/Copenhagen", 5 }, { "Europe/Berlin", 5 },
    { "Europe/Amsterdam", 5 }, { "Europe/Brussels", 5 }, { "Europe/Paris", 5 }, { "Europe/Madrid", 5 },
    { "Europe/Rome", 5 }, { "Europe/Vienna", 5 }, { "Europe/Zurich", 5 }, { "Europe/Prague", 5 },
    { "Europe/Warsaw", 5 }, { "Europe/Budapest", 5 }, { "Europe/Belgrade", 5 },
    { "Europe/Helsinki", 6 }, { "Europe/Tallinn", 6 }, { "Europe/Riga", 6 }, { "Europe/Vilnius", 6 },
    { "Europe/Kyiv", 6 }, { "Europe/Athens", 6 }, { "Europe/Bucharest", 6 }, { "Europe/Sofia", 6 },
    { "Europe/Istanbul", 7 }, { "Europe/Moscow", 8 },
    { "America/New_York", 9 }, { "America/Toronto", 9 }, { "America/Chicago", 10 }, { "America/Denver", 11 },
    { "America/Phoenix", 12 }, { "America/Los_Angeles", 13 }, { "America/Vancouver", 13 },
    { "America/Anchorage", 14 }, { "Pacific/Honolulu", 15 }, { "America/Halifax", 16 }, { "America/St_Johns", 17 },
    { "America/Mexico_City", 18 }, { "America/Sao_Paulo", 19 }, { "America/Argentina/Buenos_Aires", 19 },
    { "America/Bogota", 20 }, { "America/Santiago", 21 },
    { "Africa/Cairo", 22 }, { "Africa/Johannesburg", 23 }, { "Africa/Lagos", 24 }, { "Africa/Nairobi", 25 },
    { "Asia/Dubai", 26 }, { "Asia/Kolkata", 27 }, { "Asia/Bangkok", 28 }, { "Asia/Shanghai", 29 },
    { "Asia/Hong_Kong", 30 }, { "Asia/Singapore", 31 }, { "Asia/Tokyo", 32 }, { "Asia/Seoul", 33 },
    { "Asia/Jerusalem", 34 },
    { "Australia/Perth", 35 }, { "Australia/Adelaide", 36 }, { "Australia/Brisbane", 37 },
    { "Australia/Sydney", 38 }, { "Australia/Melbourne", 38 }, { "Pacific/Auckland", 39 },
    /* (not offered: other spellings, Outlook's Windows names) */
    { "Etc/UTC", 0 }, { "GMT", 4 }, { "Etc/GMT", 4 }, { "Z", 0 }, { "Coordinated Universal Time", 0 },
    { "Europe/Kiev", 6 }, { "Asia/Calcutta", 27 }, { "America/Buenos_Aires", 19 },
    { "W. Europe Standard Time", 5 }, { "Central Europe Standard Time", 5 }, { "Romance Standard Time", 5 },
    { "Central European Standard Time", 5 }, { "GMT Standard Time", 1 }, { "FLE Standard Time", 6 },
    { "GTB Standard Time", 6 }, { "Russian Standard Time", 8 }, { "Eastern Standard Time", 9 },
    { "Central Standard Time", 10 }, { "Mountain Standard Time", 11 }, { "US Mountain Standard Time", 12 },
    { "Pacific Standard Time", 13 }, { "Alaskan Standard Time", 14 }, { "Hawaiian Standard Time", 15 },
    { "Atlantic Standard Time", 16 }, { "E. South America Standard Time", 19 }, { "Tokyo Standard Time", 32 },
    { "China Standard Time", 29 }, { "India Standard Time", 27 }, { "Korea Standard Time", 33 },
    { "Singapore Standard Time", 31 }, { "AUS Eastern Standard Time", 38 }, { "New Zealand Standard Time", 39 },
    { "South Africa Standard Time", 23 }, { "Israel Standard Time", 34 },
};
const int zc_nzones = 65;            /* (the names before "Etc/UTC") */
const char *zc_zone_name(int i) { return i >= 0 && i < zc_nzones ? zones[i].name : 0; }
const char *zc_zone_rule(const char *name)
{
    if (!name)
        return 0;
    if (name[0] == '/')                 /* (a TZID as "/mozilla.org/.../Europe/Stockholm": its last two parts) */
        for (const char *p = name; *p; p++)
            if (*p == '/' && p[1]) {
                const char *q = p + 1;
                int k = 0;
                for (const char *r = q; *r; r++)
                    k += *r == '/';
                if (k == 1) { name = q; break; }
            }
    for (unsigned i = 0; i < sizeof zones / sizeof zones[0]; i++)
        if (ieq(zones[i].name, name))
            return rules[zones[i].r];
    return 0;
}
int zc_zone(struct zc_rule *z, const char *s)
{
    const char *r = zc_zone_rule(s);
    return zc_rule_parse(z, r ? r : s);
}
static long when_day(const struct zc_when *w, int y)
{
    if (w->kind == 0)
        return zc_nth(y, w->m, w->d, w->w == 5 ? -1 : w->w);
    long j1 = zc_days(y, 1, 1);
    if (w->kind == 1)
        return j1 + w->n - 1 + (leap(y) && w->n >= 60);
    return j1 + w->n;
}
int zc_isdst(const struct zc_rule *z, zc_t utc)
{
    if (!z->has_dst)
        return 0;
    int y, m, d;
    zc_civil(zc_day(utc + z->std), &y, &m, &d);
    long a = when_day(&z->on, y), b = when_day(&z->off, y);
    if (a == ZC_NODAY || b == ZC_NODAY)
        return 0;
    zc_t on = (zc_t)a * 86400 + z->on.time - z->std, off = (zc_t)b * 86400 + z->off.time - z->dst;
    if (on < off)
        return utc >= on && utc < off;
    return !(utc >= off && utc < on);  /* (the southern half: summer over the new year) */
}
long zc_offset(const struct zc_rule *z, zc_t utc) { return zc_isdst(z, utc) ? z->dst : z->std; }
zc_t zc_tolocal(const struct zc_rule *z, zc_t utc) { return utc + zc_offset(z, utc); }
zc_t zc_toutc(const struct zc_rule *z, zc_t local)
{
    if (z->has_dst && zc_isdst(z, local - z->dst))
        return local - z->dst;          /* (summer time: also the first of an hour that comes twice) */
    return local - z->std;              /* (standard time; an hour skipped in spring: forward by the difference) */
}
void zc_dst_mode(struct zc_rule *z, int mode)
{
    if (mode == ZC_DST_ON) {
        if (z->has_dst) {
            z->std = z->dst;
            memcpy(z->sname, z->dname, sizeof z->sname);
        } else {
            z->std += 3600;
            z->sname[0] = 0;            /* (no name for an hour the zone does not have) */
        }
    }
    if (mode != ZC_DST_AUTO) {
        z->has_dst = 0;
        z->dst = z->std;
        z->dname[0] = 0;
    }
}

/* ---------------------------------------------------------------- the settings */
const char *const zc_keys[ZC_NKEYS] = { "clock-date", "clock-order", "clock-hours", "clock-seconds", "clock-week",
                                        "week-start", "time-zone", "daylight-saving", "battery-clock" };
static const char *const dstname[3] = { "auto", "on", "off" };
void zc_cfg_default(struct zc_cfg *c)
{
    memset(c, 0, sizeof *c);
    c->date = ZCD_SHORT;
    c->wstart = 1;
    strcpy(c->tzname, "UTC");
    zc_utc(&c->tz);
}
static int yesno(const char *v) { return ieq(v, "yes") || ieq(v, "on") || ieq(v, "true") ? 1 : ieq(v, "no") ||
                                         ieq(v, "off") || ieq(v, "false") ? 0 : -1; }
int zc_cfg_line(struct zc_cfg *c, const char *key, const char *val)
{
    int k = -1;
    for (int i = 0; i < ZC_NKEYS; i++)
        if (!strcmp(key, zc_keys[i]))
            k = i;
    if (k < 0)
        return 0;
    int v = -1;
    switch (k) {
    case 0:
        v = ieq(val, "off") ? ZCD_OFF : ieq(val, "short") ? ZCD_SHORT : ieq(val, "long") ? ZCD_LONG : -1;
        if (v >= 0) c->date = (unsigned char)v;
        break;
    case 1: v = ieq(val, "dm") ? 0 : ieq(val, "md") ? 1 : -1; if (v >= 0) c->md = (unsigned char)v; break;
    case 2: v = !strcmp(val, "24") ? 0 : !strcmp(val, "12") ? 1 : -1; if (v >= 0) c->h12 = (unsigned char)v; break;
    case 3: if ((v = yesno(val)) >= 0) c->secs = (unsigned char)v; break;
    case 4: if ((v = yesno(val)) >= 0) c->week = (unsigned char)v; break;
    case 5:
        v = ieq(val, "monday") ? 1 : ieq(val, "sunday") ? 0 : ieq(val, "saturday") ? 6 : -1;
        if (v >= 0) c->wstart = (unsigned char)v;
        break;
    case 6:
        if (strlen(val) < sizeof c->tzname && zc_zone(&c->tz, val) == 0) {
            strcpy(c->tzname, val);
            v = 0;
        }
        zc_zone(&c->tz, c->tzname);
        zc_dst_mode(&c->tz, c->dst);
        break;
    case 7:
        for (int i = 0; i < 3; i++)
            if (ieq(val, dstname[i]))
                v = i;
        if (v >= 0) c->dst = (unsigned char)v;
        zc_zone(&c->tz, c->tzname);
        zc_dst_mode(&c->tz, c->dst);
        break;
    case 8: v = ieq(val, "local") ? 0 : ieq(val, "utc") ? 1 : -1; if (v >= 0) c->rtcutc = (unsigned char)v; break;
    }
    return v < 0 ? -1 : 1 << k;
}
void zc_cfg_out(const struct zc_cfg *c, int b, char *out, int cap)
{
    static const char *const dn[3] = { "off", "short", "long" };
    int k = 0;
    while (k < ZC_NKEYS && !(b & 1 << k))
        k++;
    const char *v = "";
    char t[8];
    switch (k) {
    case 0: v = dn[c->date % 3]; break;
    case 1: v = c->md ? "md" : "dm"; break;
    case 2: v = c->h12 ? "12" : "24"; break;
    case 3: v = c->secs ? "yes" : "no"; break;
    case 4: v = c->week ? "yes" : "no"; break;
    case 5: v = c->wstart == 0 ? "sunday" : c->wstart == 6 ? "saturday" : "monday"; break;
    case 6: v = c->tzname; break;
    case 7: v = dstname[c->dst % 3]; break;
    case 8: v = c->rtcutc ? "utc" : "local"; break;
    default: snprintf(t, sizeof t, "?"); v = t;
    }
    snprintf(out, (unsigned)cap, "%s %s", k < ZC_NKEYS ? zc_keys[k] : "?", v);
}
#ifndef HOST
int zc_cfg_file(struct zc_cfg *c, const char *path, int skip)
{
    char *t = zslurp(path, 8192, 0);
    if (!t)
        return zerrno ? -zerrno : -ENOENT;
    int here = 0;
    for (char *l = t, *e; *l; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        while (*l == ' ' || *l == '\t') l++;
        char *k = l;
        while (*l && *l != ' ' && *l != '\t') l++;
        if (!*l)
            continue;
        *l++ = 0;
        while (*l == ' ' || *l == '\t') l++;
        char *v = l, *z = v + strlen(v);
        while (z > v && (z[-1] == ' ' || z[-1] == '\t' || z[-1] == '\r')) *--z = 0;
        for (char *p = v; *p; p++)      /* (a # comment after the value) */
            if (*p == '#' && (p == v || p[-1] == ' ' || p[-1] == '\t')) {
                *p = 0;
                while (p > v && (p[-1] == ' ' || p[-1] == '\t')) *--p = 0;
                break;
            }
        int b = 0;
        for (int i = 0; i < ZC_NKEYS; i++)
            if (!strcmp(k, zc_keys[i]))
                b = 1 << i;
        if (!b || (skip & b))
            continue;
        int r = zc_cfg_line(c, k, v);
        if (r > 0)
            here |= r;
    }
    free(t);
    return here;
}
static int cfg_files(struct zc_cfg *c, const char *h)
{
    zc_cfg_default(c);
    int seen = 0;
    char path[160];
    for (int f = 0; f < 3; f++) {
        if (f == 0 && (!h || strlen(h) > 120))
            continue;
        if (f == 0)
            snprintf(path, sizeof path, "%s/.config/zenith/settings", h);
        else
            strcpy(path, f == 1 ? "/etc/zenith" : ZC_CLOCKFILE);
        /* (the user's line wins over the system's; a zone already read keeps its own daylight saving, auto without
         * a line: the next file's would belong to another zone) */
        int r = zc_cfg_file(c, path, seen | (seen & ZCK_TZ ? ZCK_DST : 0) | (f < 2 ? ZCK_RTC : 0));
        if (r > 0)
            seen |= r;
    }
    return seen;
}
int zc_cfg_read(struct zc_cfg *c) { return cfg_files(c, getenv("HOME")); }
int zc_cfg_machine(struct zc_cfg *c) { return cfg_files(c, 0); }
#endif

/* ---------------------------------------------------------------- texts */
const char *const zc_wdname[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
const char *const zc_mname[12] = { "January", "February", "March", "April", "May", "June", "July", "August",
                                   "September", "October", "November", "December" };
int zc_time(const struct zc_cfg *c, long sec, int secs, char *out, int cap)
{
    int h = (int)(sec / 3600 % 24), m = (int)(sec / 60 % 60), s = (int)(sec % 60);
    if (!c->h12)
        return secs ? snprintf(out, (unsigned)cap, "%02d:%02d:%02d", h, m, s) : snprintf(out, (unsigned)cap, "%02d:%02d", h, m);
    int hh = h % 12 ? h % 12 : 12;
    const char *ap = h < 12 ? "AM" : "PM";
    return secs ? snprintf(out, (unsigned)cap, "%d:%02d:%02d %s", hh, m, s, ap) :
                  snprintf(out, (unsigned)cap, "%d:%02d %s", hh, m, ap);
}
int zc_datestr(const struct zc_cfg *c, long day, int lng, char *out, int cap)
{
    int y, m, d, w = zc_wday(day);
    zc_civil(day, &y, &m, &d);
    if (lng)
        return c->md ? snprintf(out, (unsigned)cap, "%s, %s %d, %d", zc_wdname[w], zc_mname[m - 1], d, y) :
                       snprintf(out, (unsigned)cap, "%s %d %s %d", zc_wdname[w], d, zc_mname[m - 1], y);
    return c->md ? snprintf(out, (unsigned)cap, "%.3s %.3s %d", zc_wdname[w], zc_mname[m - 1], d) :
                   snprintf(out, (unsigned)cap, "%.3s %d %.3s", zc_wdname[w], d, zc_mname[m - 1]);
}
int zc_text(const struct zc_cfg *c, zc_t t, char *out, int cap)
{
    zc_t l = zc_tolocal(&c->tz, t);
    long day = zc_day(l), sec = (long)(l - (zc_t)day * 86400);
    int n = 0;
    out[0] = 0;
    if (c->date != ZCD_OFF)
        n += zc_datestr(c, day, c->date == ZCD_LONG, out, cap);
    if (c->week && n < cap - 1)
        n += snprintf(out + n, (unsigned)(cap - n), c->date == ZCD_LONG ? "%sWeek %d" : "%sW%d", n ? "  " : "",
                      zc_week(day, c->wstart));
    if (n < cap - 1) {
        if (n)
            n += snprintf(out + n, (unsigned)(cap - n), "  ");
        if (n < cap - 1)
            n += zc_time(c, sec, c->secs, out + n, cap - n);
    }
    return n < cap ? n : cap - 1;
}
