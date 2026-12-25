/* SPDX-License-Identifier: GPL-2.0-only */
/* The clock's settings and texts (docs/d73-zenith-clock.md 3-4): ISO and US week numbers, the settings' lines and the
 * panel's text, over user/ztz.c's days and zones (DESIGN D128). No system calls but zc_cfg_read and its kin: built on the
 * PC for tools/zclock-host-test.sh.
 * Shared by the session (the panel, the calendar) and zenith-settings (its Date & time pane). */
#pragma once

#include "../../user/ztz.h"              /* days, zones, the lookup */

/* the week number of day: start 1 (Monday) ISO 8601 (week 1 holds the year's first Thursday), else the week holding
 * 1 January is week 1 (weeks starting on `start`, 0 Sunday, 6 Saturday) */
int zc_week(long day, int start);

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
/* ~/.config/zenith/settings, else /etc/zenith, else (D121) /etc/clock, key by key -> keys found but the zone's; the
 * zone and its daylight saving as ztz_look finds them (ZTZ_USER) */
int zc_cfg_read(struct zc_cfg *c);
int zc_cfg_saved(struct zc_cfg *c);     /* the same whatever TZ says: what Settings edits (ZTZ_SAVED) */
int zc_cfg_machine(struct zc_cfg *c);   /* without a user's file: before anyone has logged in (ZTZ_MACHINE) */
/* D121: one file's lines into c (keys in `skip` passed over) -> the keys it set; -errno when it cannot be read */
int zc_cfg_file(struct zc_cfg *c, const char *path, int skip);
#endif

/* ---- texts ---- */
extern const char *const zc_wdname[7], *const zc_mname[12];
/* the panel's text for the UTC second t: [date][  week][  time] -> its length */
int zc_text(const struct zc_cfg *c, zc_t t, char *out, int cap);
int zc_time(const struct zc_cfg *c, long sec, int secs, char *out, int cap);   /* a time of day: "14:05", "2:05 PM" */
int zc_datestr(const struct zc_cfg *c, long day, int lng, char *out, int cap); /* "Tue 15 Dec", "Tuesday 15 December 2026" */
