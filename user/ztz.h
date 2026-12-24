/* SPDX-License-Identifier: GPL-2.0-only */
/* Local time (DESIGN D128, docs/d128-local-time.md): days and dates, POSIX TZ rules, the zones' names (/lib/zones), and the
 * one lookup of the zone shown: TZ, ~/.config/zenith/settings, /etc/zenith, /etc/clock. One source for libz, the C
 * library (its tzset: libc/zenix/tzset.c) and libzt.1; display/zenith/zclock.h adds the panel clock's settings and texts.
 * Built on the PC too (HOST: tools/ztz-host-test.sh, tools/zclock-host-test.sh). */
#pragma once

typedef long long zc_t;                 /* seconds since 1970-01-01 00:00 UTC (signed: an .ics date before 1970) */

/* ---- days ---- */
long zc_days(int y, int m, int d);      /* the days from 1970-01-01 to y-m-d (m 1-12; any d: it carries) */
void zc_civil(long day, int *y, int *m, int *d);
int zc_wday(long day);                  /* 0 Sunday .. 6 Saturday */
int zc_mdays(int y, int m);             /* the days of month m */
long zc_day(zc_t t);                    /* the day of second t (rounded down; no 64-bit division: |t| < 2^38) */
/* the n-th (1..5, or -1..-5 from the end) weekday wd of month m of y -> its day, or ZC_NODAY */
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
int zc_zone(struct zc_rule *z, const char *s); /* a POSIX rule or a name of /lib/zones (any case) -> 0, -1 (z: UTC) */
const char *zc_zone_rule(const char *name);    /* a name's rule, 0 none (until the next call) */
/* the names Settings offers, in the file's order, until each answers not 0 -> how many it was given */
int zc_zone_names(int (*each)(void *u, const char *name), void *u);
int zc_isdst(const struct zc_rule *z, zc_t utc);
long zc_offset(const struct zc_rule *z, zc_t utc);
zc_t zc_tolocal(const struct zc_rule *z, zc_t utc);
zc_t zc_toutc(const struct zc_rule *z, zc_t local);    /* a skipped local time moves forward, a twice one: the first */
/* D121: daylight saving as set: ZC_DST_AUTO the rule's, ZC_DST_ON its summer offset all year (a zone without one: its
 * offset + 1 h), ZC_DST_OFF its standard offset all year; the rule changed once, so the sums above are unchanged */
enum { ZC_DST_AUTO, ZC_DST_ON, ZC_DST_OFF };
void zc_dst_mode(struct zc_rule *z, int mode);
int zc_dst_word(const char *v);         /* "auto", "on", "off" (any case) -> ZC_DST_*, -1 none of them */

/* ---- the lookup ---- */
#define ZC_CLOCKFILE "/etc/clock"       /* D121: the machine's zone, daylight saving and battery clock */
#define ZTZ_ZONES "/lib/zones"
#define ZTZ_NAME 48
enum {
    ZTZ_USER,                           /* the one shown: TZ, the user's settings, /etc/zenith, /etc/clock */
    ZTZ_SAVED,                          /* the same without TZ: what Settings edits */
    ZTZ_MACHINE,                        /* /etc/zenith, /etc/clock: nobody has logged in (the greeter) */
    ZTZ_CLOCK                           /* /etc/clock: the battery clock's, and AmigaOS's on its disks */
};
struct ztz_found {
    struct zc_rule tz;                  /* with dst applied (zc_dst_mode) */
    char name[ZTZ_NAME];                /* as it was written ("UTC": none) */
    unsigned char dst;                  /* ZC_DST_* */
};
void ztz_look(struct ztz_found *f, int who);           /* read now */
#define ZTZ_PATH 160
int ztz_file(int f, int who, char *path);      /* the file f (0-2) of who's lookup into path (ZTZ_PATH) -> 1, 0 not asked */
/* a text file a line at a time, without malloc */
struct ztz_rd { int fd, at, n; char b[512]; };
int ztz_open(struct ztz_rd *r, const char *path);      /* -> 0 or more, negative: none (then nothing to close) */
char *ztz_text(struct ztz_rd *r);       /* the next line, 0 at the end */
char *ztz_line(struct ztz_rd *r, char **val);          /* the next "key value  # comment" line -> the key, 0 at the end */
void ztz_close(struct ztz_rd *r);

/* the process's own zone: looked up at the first use, again when a file of the lookup changed (asked at most every 5 s) */
void ztz_who(int who);                  /* whose, before the first use (ZTZ_USER when never said) */
unsigned int ztz_gen(void);             /* a number that is another one after the zone changed */
const struct ztz_found *ztz_now(void);
unsigned int zlocal(unsigned int t);    /* UTC -> local seconds (for zdate) */
unsigned int zutc(unsigned int l);      /* local seconds (a time typed) -> UTC */
const char *zlzone(unsigned int t);     /* "CET", "CEST", "+0530" (until the next call) */
struct zdt;
void zldate(unsigned int t, struct zdt *d);            /* zdate(zlocal(t), d) */
