/* SPDX-License-Identifier: GPL-2.0-only */
/* Local time: the zone's rules, names and the one lookup (user/ztz.h, docs/d128-local-time.md 2-4). */
#if defined ZHOST && !defined HOST      /* (the programs' own PC builds: the file servers, unlha) */
#define HOST
#endif
#ifdef HOST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#else
#include "zshare.h"
#endif
#include "ztz.h"
/* Small on purpose: it is in every program that shows a time. No malloc, no printf, no 64-bit sums in what those
 * programs link (zlocal, zutc, the lookup); the calendar's 64-bit zc_isdst and its kin are links of their own. */
#ifdef HOST
#define zdays zc_days
typedef unsigned int u32;
#endif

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

/* ---------------------------------------------------------------- POSIX TZ rules */
void zc_utc(struct zc_rule *z)
{
    memset(z, 0, sizeof *z);
    strcpy(z->sname, "UTC");
}
static const char *pname(const char *s, char *out)    /* "CET" or "<+03>" -> after it, 0 bad */
{
    int n = 0, q = *s == '<';
    s += q;
    while (n < 7 && (q ? *s && *s != '>' : lc((unsigned char)*s) >= 'a' && lc((unsigned char)*s) <= 'z'))
        out[n++] = *s++;
    out[n] = 0;
    if (q)
        return *s == '>' && n ? s + 1 : 0;
    return n < 3 || (lc((unsigned char)*s) >= 'a' && lc((unsigned char)*s) <= 'z') ? 0 : s;
}
static const char *pnum(const char *s, long *v, long lo, long hi)
{
    long n = 0;
    if (*s < '0' || *s > '9')
        return 0;
    while (*s >= '0' && *s <= '9' && n <= hi)
        n = n * 10 + (*s++ - '0');
    *v = n;
    return n < lo || n > hi ? 0 : s;
}
static const char *phms(const char *s, long *v)  /* [+-]h[:mm[:ss]] -> seconds */
{
    int neg = *s == '-';
    long n, k = 3600, sum = 0;
    s += neg || *s == '+';
    for (;;) {
        if (!(s = pnum(s, &n, 0, k == 3600 ? 167 : 59)))
            return 0;
        sum += n * k;
        if (*s != ':' || k == 1)
            break;
        s++;
        k /= 60;
    }
    *v = neg ? -sum : sum;
    return s;
}
static const char *pwhen(const char *s, struct zc_when *w)
{
    long a = 0, b = 0, c = 0;
    if (*s == 'M') {
        if (!(s = pnum(s + 1, &a, 1, 12)) || *s++ != '.' || !(s = pnum(s, &b, 1, 5)) || *s++ != '.' ||
            !(s = pnum(s, &c, 0, 6)))
            return 0;
    } else {
        w->kind = *s == 'J' ? 1 : 2;
        if (!(s = pnum(s + (*s == 'J'), &a, w->kind == 1, 365)))
            return 0;
        w->n = (short)a;
    }
    w->m = (unsigned char)a; w->w = (unsigned char)b; w->d = (unsigned char)c;
    w->time = 7200;
    return *s == '/' ? phms(s + 1, &w->time) : s;
}
int zc_rule_parse(struct zc_rule *z, const char *s)
{
    long off;
    memset(z, 0, sizeof *z);
    if (!s || !(s = pname(s, z->sname)) || !(s = phms(s, &off)))
        goto bad;
    z->std = z->dst = -off;
    if (*s) {
        if (!(s = pname(s, z->dname)))
            goto bad;
        z->has_dst = 1;
        z->dst += 3600;
        if (*s && *s != ',') {
            if (!(s = phms(s, &off)))
                goto bad;
            z->dst = -off;
        }
        if (!*s)                        /* (no rule: the US's, as the C libraries take it) */
            s = ",M3.2.0,M11.1.0";
        if (*s++ != ',' || !(s = pwhen(s, &z->on)) || *s++ != ',' || !(s = pwhen(s, &z->off)))
            goto bad;
    }
    if (!*s)
        return 0;
bad:
    zc_utc(z);
    return -1;
}
void zc_dst_mode(struct zc_rule *z, int mode)
{
    if (mode == ZC_DST_AUTO)
        return;
    if (mode == ZC_DST_ON) {
        z->std = z->has_dst ? z->dst : z->std + 3600;
        strcpy(z->sname, z->dname);     /* ("": no name for an hour the zone does not have) */
    }
    z->has_dst = 0;
    z->dst = z->std;
    z->dname[0] = 0;
}
int zc_dst_word(const char *v) { return ieq(v, "auto") ? ZC_DST_AUTO : ieq(v, "on") ? ZC_DST_ON : ieq(v, "off") ? ZC_DST_OFF : -1; }

/* the day of a change in year y (POSIX's week 5: the last one) */
static long when_day(const struct zc_when *w, int y)
{
    if (w->kind) {
        long j1 = zdays(y, 1, 1);
        return w->kind == 2 ? j1 + w->n : j1 + w->n - 1 + (w->n >= 60 && zdays(y, 3, 1) - j1 == 60);
    }
    long d = zdays(y, w->m, 1), end = zdays(y, w->m + 1, 1);
    d += (w->d + 7 - (int)((d + 4) % 7)) % 7 + 7 * (w->w - 1);
    while (d >= end)
        d -= 7;
    return d;
}

/* ---- 64-bit seconds: calendars (any year from 1601) ---- */
int zc_isdst(const struct zc_rule *z, zc_t utc)
{
    int y, m, d;
    if (!z->has_dst)
        return 0;
    zc_civil(zc_day(utc + z->std), &y, &m, &d);
    zc_t on = (zc_t)when_day(&z->on, y) * 86400 + z->on.time - z->std;
    zc_t off = (zc_t)when_day(&z->off, y) * 86400 + z->off.time - z->dst;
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

/* ---------------------------------------------------------------- the files, a line at a time */
#ifdef HOST
static int rd_open(const char *path)    /* (the tests' files: under ZTZ_ROOT; the tree's own names) */
{
    char p[512];
    const char *r = getenv("ZTZ_ROOT"), *zf = getenv("ZTZ_ZONEFILE");
    if (!strcmp(path, ZTZ_ZONES))
        snprintf(p, sizeof p, "%s", zf ? zf : "rootfs/lib/zones");
    else
        snprintf(p, sizeof p, "%s%s", r ? r : "", path);
    return open(p, O_RDONLY);
}
#define sys_read read
#define sys_close close
#else
static int rd_open(const char *path) { return sys_open(path, O_RDONLY); }
#endif
int ztz_open(struct ztz_rd *r, const char *path)
{
    r->at = r->n = 0;
    return r->fd = rd_open(path);
}
void ztz_close(struct ztz_rd *r) { if (r->fd >= 0) sys_close(r->fd); }
char *ztz_text(struct ztz_rd *r)
{
    int i = r->at;
    for (;;) {
        for (; i < r->n; i++)
            if (r->b[i] == '\n')
                break;
        if (i < r->n || r->n - r->at >= (int)sizeof r->b - 1)
            break;
        r->n -= r->at;
        i -= r->at;
        for (int k = 0; k < r->n; k++)
            r->b[k] = r->b[r->at + k];
        r->at = 0;
        int n = r->fd < 0 ? 0 : (int)sys_read(r->fd, r->b + r->n, sizeof r->b - 1 - (unsigned)r->n);
        if (n > 0) { r->n += n; continue; }
        if (!r->n)
            return 0;
        break;
    }
    char *l = r->b + r->at;             /* (a line longer than the buffer comes in pieces) */
    r->b[i] = 0;
    r->at = i < r->n ? i + 1 : i;
    return l;
}
static int blank(int c) { return c == ' ' || c == '\t'; }
char *ztz_line(struct ztz_rd *r, char **val)
{
    char *l, *k;
    while ((l = ztz_text(r)) != 0) {
        while (blank(*l)) l++;
        for (k = l; *l && !blank(*l); ) l++;
        if (!*l)
            continue;
        *l++ = 0;
        while (blank(*l)) l++;
        char *v = l;
        for (; *l; l++)                 /* (a # comment after the value) */
            if (*l == '#' && (l == v || blank(l[-1])))
                break;
        while (l > v && (blank(l[-1]) || l[-1] == '\r')) l--;
        *l = 0;
        *val = v;
        return k;
    }
    return 0;
}

/* ---------------------------------------------------------------- the names: /lib/zones */
static int rule_of(const char *name, char *out)     /* NAME's rule into out (ZTZ_NAME bytes) -> 1 */
{
    struct ztz_rd r;
    char *l;
    int ok = 0;
    if (ztz_open(&r, ZTZ_ZONES) < 0)
        return 0;
    while (!ok && (l = ztz_text(&r)) != 0) {
        char *p = strchr(l, '\t');
        if (*l == '#' || !p || p - l >= ZTZ_NAME)
            continue;
        *p = 0;
        for (char *q = p; q && !ok; ) {
            char *n = q + 1;
            if ((q = strchr(n, '\t')) != 0)
                *q = 0;
            ok = ieq(n, name);
        }
        if (ok)
            strcpy(out, l + (*l == '-'));
    }
    ztz_close(&r);
    return ok;
}
const char *zc_zone_rule(const char *name)
{
    static char r[ZTZ_NAME];
    if (!name)
        return 0;
    if (name[0] == '/')                 /* (a TZID as "/mozilla.org/.../Europe/Stockholm": its last two parts) */
        for (const char *p = name; *p; p++)
            if (*p == '/' && p[1]) {
                const char *q = p + 1;
                int k = 0;
                for (const char *s = q; *s; s++)
                    k += *s == '/';
                if (k == 1) { name = q; break; }
            }
    return rule_of(name, r) ? r : 0;
}
int zc_zone_names(int (*each)(void *u, const char *name), void *u)
{
    struct ztz_rd r;
    char *l;
    int k = 0;
    if (ztz_open(&r, ZTZ_ZONES) < 0)
        return 0;
    while ((l = ztz_text(&r)) != 0)
        for (char *q = *l == '#' || *l == '-' ? 0 : strchr(l, '\t'); q; ) {
            char *n = q + 1;
            if ((q = strchr(n, '\t')) != 0)
                *q = 0;
            k++;
            if (each(u, n)) { l = 0; ztz_close(&r); return k; }
        }
    ztz_close(&r);
    return k;
}
int zc_zone(struct zc_rule *z, const char *s)
{
    char r[ZTZ_NAME];
    if (zc_rule_parse(z, s) == 0 || (s && ieq(s, "UTC")))      /* (z is UTC: the usual one without the file) */
        return 0;
    return s && rule_of(s, r) ? zc_rule_parse(z, r) : -1;
}

/* ---------------------------------------------------------------- the lookup */
/* a variable of the environment into out -> 1; a libz program asks the kernel's copy (setenv writes it back): the
 * pointers and the store of getenv would be 1.3 KB more in programs that need no environment */
static int env(const char *name, char *out, int cap)
{
#if defined HOST || defined ZENIX_LIBC
    const char *v = getenv(name);
    if (!v || (int)strlen(v) >= cap)
        return 0;
    strcpy(out, v);
    return 1;
#else
    char b[1025];
    int n = sys_envget(b, 1024), l = (int)strlen(name);
    if (n < 0) n = 0;
    if (n > 1024) n = 1024;
    b[n] = 0;
    for (char *p = b; p < b + n && *p; p += strlen(p) + 1)
        if (!strncmp(p, name, (u32)l) && p[l] == '=') {
            if ((int)strlen(p + l + 1) >= cap)
                return 0;
            strcpy(out, p + l + 1);
            return 1;
        }
    return 0;
#endif
}
int ztz_file(int f, int who, char *path)
{
    if (f == 0) {
        if (who > ZTZ_SAVED || !env("HOME", path, 120))
            return 0;
        strcpy(path + strlen(path), "/.config/zenith/settings");
        return 1;
    }
    strcpy(path, f == 1 ? "/etc/zenith" : ZC_CLOCKFILE);
    return f == 2 || who != ZTZ_CLOCK;
}
void ztz_look(struct ztz_found *f, int who)
{
    char path[ZTZ_PATH];
    int zone = 0, dst = 0;
    memset(f, 0, sizeof *f);
    strcpy(f->name, "UTC");
    zc_utc(&f->tz);
    if (who == ZTZ_USER && env("TZ", path, sizeof path)) {
        char *e = path + (path[0] == ':');
        if (strlen(e) < ZTZ_NAME && zc_zone(&f->tz, e) == 0)
            strcpy(f->name, e);
        return;
    }
    for (int i = 0; i < 3 && !zone; i++) {      /* (daylight saving goes with the zone it is read with: D121 3.1) */
        struct ztz_rd r;
        char *k, *v;
        int had = dst;
        if (!ztz_file(i, who, path) || ztz_open(&r, path) < 0)
            continue;
        while ((k = ztz_line(&r, &v)) != 0) {
            struct zc_rule z;
            int d;
            if (!strcmp(k, "time-zone")) {
                if (strlen(v) < ZTZ_NAME && zc_zone(&z, v) == 0) {
                    f->tz = z;
                    strcpy(f->name, v);
                    zone = 1;
                }
            } else if (!strcmp(k, "daylight-saving") && !had && (d = zc_dst_word(v)) >= 0) {
                f->dst = (unsigned char)d;
                dst = 1;
            }
        }
        ztz_close(&r);
    }
    zc_dst_mode(&f->tz, f->dst);
}

/* ---------------------------------------------------------------- the process's own zone */
#define FRESH 5                         /* seconds a look is good for */
static struct {
    struct ztz_found f;
    u32 sig, seen, gen;                 /* the files as last read, when they were asked, the zone's number */
    u32 lo, hi;                         /* the seconds off holds for: lo .. hi - 1 */
    long off;
    unsigned char who, ok, dst;         /* dst: off is summer time's */
} Z;
#ifdef HOST
struct ustat { u32 ino, mtime, size; };
static u32 sys_uptime(void) { return (u32)time(0); }
static int sys_stat(const char *path, struct ustat *u)
{
    struct stat s;
    int fd = rd_open(path), r = fd < 0 ? -1 : fstat(fd, &s);
    if (fd >= 0)
        close(fd);
    if (r == 0)
        u->ino = (u32)s.st_ino, u->mtime = (u32)s.st_mtime, u->size = (u32)s.st_size;
    return r;
}
#endif
/* what the lookup would read now, as a number */
static u32 files_sig(void)
{
    char path[ZTZ_PATH];
    struct ustat st;
    u32 h = 1;
    if (Z.who == ZTZ_USER && env("TZ", path, sizeof path)) {
        for (const char *p = path; *p; p++)
            h = h * 33 + (unsigned char)*p;
        return h;
    }
    for (int i = 0; i < 3; i++) {
        h = h * 33 + 1;
        if (ztz_file(i, Z.who, path) && sys_stat(path, &st) == 0)
            h += st.ino * 7919 + st.mtime * 31 + st.size;
    }
    return h;
}
void ztz_who(int who) { Z.who = (unsigned char)who; Z.ok = 0; }
u32 ztz_gen(void)
{
    u32 t = sys_uptime(), s;
#if defined HOST || defined ZENIX_LIBC  /* (a C program may set TZ and expect the next localtime to follow) */
    static unsigned char was;
    int now = getenv("TZ") != 0, look = now || was;
    was = (unsigned char)now;
#else
    enum { look = 0 };
#endif
    if (Z.ok && t - Z.seen < FRESH && !look)
        return Z.gen;
    Z.seen = t;
    if (!Z.ok) {                        /* (the first look: a program of a moment never asks what the files are) */
        Z.sig = look ? files_sig() : 0;
    } else if ((s = files_sig()) == Z.sig)
        return Z.gen;
    else
        Z.sig = s;
    struct ztz_found f;
    ztz_look(&f, Z.who);
    if (!Z.ok || memcmp(&f, &Z.f, sizeof f)) {
        Z.f = f;
        Z.lo = Z.hi = 0;
        Z.gen++;
    }
    Z.ok = 1;
    return Z.gen;
}
const struct ztz_found *ztz_now(void) { ztz_gen(); return &Z.f; }
/* off for the second t, and the stretch lo .. hi around it: a year's part before, between or after its two changes
 * (32 bits: the years 1970 to 2106; in 2106's few weeks, before any change, as at the end of 2105) */
static void stretch(u32 t)
{
    const struct zc_rule *z = &Z.f.tz;
    long d = (long)((z->std < 0 && t < (u32)-z->std ? 0 : t + (u32)z->std) / 86400);
    int y = 1970 + (int)(d / 366);
    Z.off = z->std;
    Z.dst = 0;
    Z.lo = 0;
    Z.hi = 0xFFFFFFFFu;
    if (!z->has_dst)
        return;
    while (y < 2105 && zdays(y + 1, 1, 1) <= d)
        y++;
    u32 on = (u32)when_day(&z->on, y) * 86400 + (u32)(z->on.time - z->std);
    u32 off = (u32)when_day(&z->off, y) * 86400 + (u32)(z->off.time - z->dst);
    u32 a = on < off ? on : off, b = on < off ? off : on;
    int in = t >= a && t < b;
    if (in)
        Z.lo = a, Z.hi = b;
    else if (t < a) {
        Z.hi = a;
        if (y > 1970) Z.lo = (u32)zdays(y, 1, 1) * 86400 - (u32)z->std;
    } else {
        Z.lo = b;
        if (y < 2105) Z.hi = (u32)zdays(y + 1, 1, 1) * 86400 - (u32)z->std;
    }
    if (in == (on < off))
        Z.off = z->dst, Z.dst = 1;
}
static u32 plus(u32 t, long off)        /* t + off, held at the ends of the range */
{
    u32 r = t + (u32)off;
    return off < 0 ? (r > t ? 0 : r) : r < t ? 0xFFFFFFFFu : r;
}
static void at(u32 t) { ztz_gen(); if (t < Z.lo || t >= Z.hi) stretch(t); }
u32 zlocal(u32 t)
{
    at(t);
    return plus(t, Z.off);
}
u32 zutc(u32 l)
{
    ztz_gen();
    u32 u = plus(l, -Z.f.tz.dst);       /* (summer time first: the first of an hour that comes twice) */
    if (u < Z.lo || u >= Z.hi) stretch(u);
    if (Z.dst)
        return u;
    return plus(l, -Z.f.tz.std);        /* (an hour skipped in spring: forward by the difference) */
}
const char *zlzone(u32 t)
{
    static char o[8];
    at(t);
    const char *n = Z.dst ? Z.f.tz.dname : Z.f.tz.sname;
    if (*n)
        return n;
    long f = (Z.off < 0 ? -Z.off : Z.off) / 60;
    f = f / 60 * 100 + f % 60;          /* (+0530) */
    for (int i = 4; i; i--, f /= 10)
        o[i] = (char)('0' + f % 10);
    o[0] = Z.off < 0 ? '-' : '+';
    return o;
}
#ifndef HOST
void zldate(u32 t, struct zdt *d) { zdate(zlocal(t), d); }
#endif
