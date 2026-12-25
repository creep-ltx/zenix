/* SPDX-License-Identifier: GPL-2.0-only */
/* The clock's week numbers, settings and texts (docs/d73-zenith-clock.md 3-4; zclock.h); the dates and zones are
 * user/ztz.c's (DESIGN D128). */
#ifdef HOST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#else
#include "libz.h"
#endif
#include "zclock.h"
#ifdef HOST
#include "../../user/ztz.c"             /* (the PC tests build the two as one) */
#define lc zc_lc
#define ieq zc_ieq
#endif

/* ---------------------------------------------------------------- weeks */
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
/* ---------------------------------------------------------------- small string helpers */
static int lc(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int ieq(const char *a, const char *b)
{
    while (*a && lc((unsigned char)*a) == lc((unsigned char)*b))
        a++, b++;
    return !*a && !*b;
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
        v = zc_dst_word(val);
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
    struct ztz_rd rd;
    char *k, *v;
    int here = ztz_open(&rd, path);
    if (here < 0)
        return here;
    here = 0;
    while ((k = ztz_line(&rd, &v)) != 0) {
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
    ztz_close(&rd);
    return here;
}
static int cfg_files(struct zc_cfg *c, int who)
{
    zc_cfg_default(c);
    int seen = 0;
    char path[ZTZ_PATH];
    for (int f = 0; f < 3; f++) {       /* (the user's line wins over the system's) */
        if (!ztz_file(f, who, path))
            continue;
        int r = zc_cfg_file(c, path, seen | ZCK_TZ | ZCK_DST | (f < 2 ? ZCK_RTC : 0));
        if (r > 0)
            seen |= r;
    }
    struct ztz_found z;                 /* (the zone and its daylight saving: the one lookup, D128) */
    ztz_look(&z, who);
    c->tz = z.tz;
    c->dst = z.dst;
    strcpy(c->tzname, z.name);
    return seen;
}
int zc_cfg_read(struct zc_cfg *c) { return cfg_files(c, ZTZ_USER); }
int zc_cfg_saved(struct zc_cfg *c) { return cfg_files(c, ZTZ_SAVED); }
int zc_cfg_machine(struct zc_cfg *c) { return cfg_files(c, ZTZ_MACHINE); }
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
