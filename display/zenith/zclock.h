/* SPDX-License-Identifier: GPL-2.0-only */
/* The clock's dates, time zones and texts (docs/d73-zenith-clock.md 3-4): days counted from 1970-01-01 (proleptic
 * Gregorian, signed), weekdays, ISO and US week numbers, POSIX TZ rules and a built-in list of zone names, the
 * settings' lines and the panel's text. No system calls but zc_cfg_read: built on the PC for tools/zclock-host-test.sh.
 * Shared by the session (the panel, the calendar) and zenith-settings (its Date & time pane). */
#pragma once

typedef long long zc_t;                 /* seconds since 1970-01-01 00:00 UTC (signed: an .ics date before 1970) */

/* ---- days ---- */
long zc_days(int y, int m, int d);      /* the days from 1970-01-01 to y-m-d (m 1-12; any d: it carries) */
void zc_civil(long day, int *y, int *m, int *d);
int zc_wday(long day);                  /* 0 Sunday .. 6 Saturday */
int zc_mdays(int y, int m);             /* the days of month m */
long zc_day(zc_t t);                    /* the day of second t (rounded down; no 64-bit division: |t| < 2^38) */
/* the week number of day: start 1 (Monday) ISO 8601 (week 1 holds the year's first Thursday), else the week holding
 * 1 January is week 1 (weeks starting on `start`, 0 Sunday, 6 Saturday) */
int zc_week(long day, int start);
/* the n-th (1..5, or -1..-5 from the end) weekday wd of month m of y -> its day, or a day < 0 none (-0x7FFFFFF) */
#define ZC_NODAY (-0x7FFFFFFL)
long zc_nth(int y, int m, int wd, int n);

/* ---- time zones (POSIX TZ: "CET-1CEST,M3.5.0,M10.5.0/3") ---- */
struct zc_when {                        /* a change: Mm.w.d (kind 0), Jn (1, n 1-365 without 29 Feb), n (2, 0-365) */
    unsigned char kind, m, w, d;
    short n;
    long time;                          /* seconds after local midnight (may be negative or past 24 h) */
};
struct zc_rule {
    long std, dst;                      /* offsets east of UTC, seconds (local = UTC + offset) */
    unsigned char has_dst;
    struct zc_when on, off;             /* summer starts (in standard time), ends (in summer time) */
    char sname[8], dname[8];            /* the abbreviations ("CET", "CEST"; "" none) */
};
int zc_rule_parse(struct zc_rule *z, const char *s);   /* -> 0, -1 not a rule (z: UTC then) */
void zc_utc(struct zc_rule *z);
const char *zc_zone_rule(const char *name);    /* a built-in zone's (IANA or Windows name, any case) rule, 0 none */
int zc_zone(struct zc_rule *z, const char *s); /* a name of the list or a POSIX rule -> 0, -1 (z: UTC) */
extern const int zc_nzones;
const char *zc_zone_name(int i);        /* the list's names to choose from (Settings), i < zc_nzones */
int zc_isdst(const struct zc_rule *z, zc_t utc);
long zc_offset(const struct zc_rule *z, zc_t utc);
zc_t zc_tolocal(const struct zc_rule *z, zc_t utc);
zc_t zc_toutc(const struct zc_rule *z, zc_t local);    /* a skipped local time moves forward, a twice one: the first */
/* D121: daylight saving as set: ZC_DST_AUTO the rule's, ZC_DST_ON its summer offset all year (a zone without one: its
 * offset + 1 h), ZC_DST_OFF its standard offset all year; the rule changed once, so the maths above is unchanged */
enum { ZC_DST_AUTO, ZC_DST_ON, ZC_DST_OFF };
void zc_dst_mode(struct zc_rule *z, int mode);

/* ---- the settings (the file's lines, docs/d73-zenith-clock.md 3) ---- */
enum { ZCD_OFF, ZCD_SHORT, ZCD_LONG };
struct zc_cfg {
    unsigned char date, md, h12, secs, week, wstart;   /* wstart: 1 Monday, 0 Sunday, 6 Saturday */
    char tzname[48];                    /* as the line has it ("UTC": none) */
    struct zc_rule tz;                  /* the zone's rule with dst applied (zc_dst_mode) */
    unsigned char dst;                  /* D121: ZC_DST_* (`daylight-saving auto|on|off`) */
    unsigned char rtcutc;               /* D121: /etc/clock's `battery-clock utc` (0: local, the default) */
};
void zc_cfg_default(struct zc_cfg *c);
/* one "key value" line: the key's bit (ZCK_*) when it is the clock's and read, 0 not the clock's, -1 a bad value */
#define ZCK_DATE 1
#define ZCK_ORDER 2
#define ZCK_HOURS 4
#define ZCK_SECS 8
#define ZCK_WEEK 16
#define ZCK_WSTART 32
#define ZCK_TZ 64
#define ZCK_DST 128                     /* D121: daylight-saving */
#define ZCK_RTC 256                     /* D121: battery-clock (/etc/clock only) */
#define ZC_NKEYS 9
int zc_cfg_line(struct zc_cfg *c, const char *key, const char *val);
extern const char *const zc_keys[ZC_NKEYS];    /* the keys, by bit order */
/* the line of key bit b for c into out ("clock-date short") */
void zc_cfg_out(const struct zc_cfg *c, int b, char *out, int cap);
#ifndef HOST
/* ~/.config/zenith/settings, else /etc/zenith, else (D121) /etc/clock, key by key -> keys found; daylight-saving is
 * taken only with its file's zone or a later file's (a user's zone without the line is auto) */
int zc_cfg_read(struct zc_cfg *c);
int zc_cfg_machine(struct zc_cfg *c);   /* the same without a user's file: before anyone has logged in (dlogin) */
/* D121: one file's lines into c (keys in `skip` passed over) -> the keys it set; -errno when it cannot be read */
int zc_cfg_file(struct zc_cfg *c, const char *path, int skip);
#define ZC_CLOCKFILE "/etc/clock"       /* D121: the machine's zone, daylight saving and battery clock */
#endif

/* ---- texts ---- */
extern const char *const zc_wdname[7], *const zc_mname[12];
/* the panel's text for the UTC second t: [date][  week][  time] -> its length */
int zc_text(const struct zc_cfg *c, zc_t t, char *out, int cap);
int zc_time(const struct zc_cfg *c, long sec, int secs, char *out, int cap);   /* a time of day: "14:05", "2:05 PM" */
int zc_datestr(const struct zc_cfg *c, long day, int lng, char *out, int cap); /* "Tue 15 Dec", "Tuesday 15 December 2026" */
