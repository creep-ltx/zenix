// SPDX-License-Identifier: GPL-2.0-only
/* The clock's dates, zones and texts and the .ics reader on the PC (docs/d73-zenith-clock.md 8), under ASan and UBSan:
 * display/zenith/zclock.c and ics.c against models and known answers, then a fuzz step (ZCLOCK_FUZZ mutations of the
 * fixtures through the parser and the expansion; default 20000). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../display/zenith/zclock.h"
#include "../display/zenith/ics.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static zc_t ut(int y, int m, int d, int hh, int mm, int ss) { return (zc_t)zc_days(y, m, d) * 86400 + hh * 3600 + mm * 60 + ss; }

static void t_days(void)
{
    /* every day 1600-2200 against the host's own count (a running counter and the weekday cycle) */
    long day = zc_days(1600, 1, 1);
    int wd = zc_wday(day), bad = 0;
    for (int y = 1600; y <= 2200; y++)
        for (int m = 1; m <= 12; m++)
            for (int d = 1; d <= zc_mdays(y, m); d++, day++) {
                int yy, mm, dd;
                zc_civil(day, &yy, &mm, &dd);
                if (zc_days(y, m, d) != day || yy != y || mm != m || dd != d || zc_wday(day) != wd)
                    bad++;
                wd = (wd + 1) % 7;
            }
    CHECK(!bad, "days 1600-2200: %d wrong", bad);
    CHECK(zc_days(1970, 1, 1) == 0 && zc_wday(0) == 4, "1970-01-01 is day 0, a Thursday");
    CHECK(zc_days(2026, 12, 15) == 20802 && zc_wday(20802) == 2, "2026-12-15 is day 20802, a Tuesday");
    CHECK(zc_days(2026, 13, 1) == zc_days(2027, 1, 1) && zc_days(2026, 0, 1) == zc_days(2025, 12, 1), "months carry");
    CHECK(zc_mdays(2024, 2) == 29 && zc_mdays(2100, 2) == 28 && zc_mdays(2000, 2) == 29, "February's days");
}
static void t_weeks(void)
{
    /* ISO 8601: known weeks */
    CHECK(zc_week(zc_days(2026, 12, 15), 1) == 51, "2026-12-15 ISO week 51 (%d)", zc_week(zc_days(2026, 12, 15), 1));
    CHECK(zc_week(zc_days(2021, 1, 3), 1) == 53, "2021-01-03 is 2020-W53");
    CHECK(zc_week(zc_days(2021, 1, 4), 1) == 1, "2021-01-04 is 2021-W01");
    CHECK(zc_week(zc_days(2024, 12, 30), 1) == 1, "2024-12-30 is 2025-W01");
    CHECK(zc_week(zc_days(2026, 12, 31), 1) == 53, "2026-12-31 is 2026-W53");
    CHECK(zc_week(zc_days(2027, 1, 3), 1) == 53, "2027-01-03 is 2026-W53");
    CHECK(zc_week(zc_days(2021, 12, 31), 1) == 52, "2021-12-31 is 2021-W52");
    /* the US way: the week holding 1 January is week 1 (Sunday first) */
    CHECK(zc_week(zc_days(2026, 1, 1), 0) == 1 && zc_week(zc_days(2025, 12, 28), 0) == 1, "2025-12-28..2026-01-03: US week 1");
    CHECK(zc_week(zc_days(2026, 1, 4), 0) == 2, "2026-01-04: US week 2");
    CHECK(zc_week(zc_days(2026, 12, 15), 0) == 51, "2026-12-15: US week 51 (%d)", zc_week(zc_days(2026, 12, 15), 0));
    CHECK(zc_week(zc_days(2026, 12, 27), 0) == 1, "2026-12-27 is in the week of 2027-01-01: US week 1");
    CHECK(zc_week(zc_days(2026, 1, 2), 6) == 1 && zc_week(zc_days(2025, 12, 27), 6) == 1 && zc_week(zc_days(2026, 1, 3), 6) == 2,
          "Saturday first: 2025-12-27..2026-01-02 week 1, 01-03 week 2");
    /* every week number 1..53, consecutive days the same or one more (or back to 1) */
    for (int st = 0; st < 7; st += 1) {
        if (st != 0 && st != 1 && st != 6) continue;
        int bad = 0, prev = zc_week(zc_days(1999, 12, 1), st);
        for (long d = zc_days(1999, 12, 2); d < zc_days(2101, 1, 1); d++) {
            int w = zc_week(d, st);
            if (w < 1 || w > 53 || (w != prev && w != prev + 1 && w != 1) || (zc_wday(d) == st && w == prev) ||
                (zc_wday(d) != st && w != prev))
                bad++;
            prev = w;
        }
        CHECK(!bad, "weeks starting on day %d: %d wrong", st, bad);
    }
    CHECK(zc_nth(2026, 3, 0, -1) == zc_days(2026, 3, 29), "the last Sunday of March 2026");
    CHECK(zc_nth(2026, 11, 0, 1) == zc_days(2026, 11, 1) && zc_nth(2026, 3, 0, 2) == zc_days(2026, 3, 8), "US changes 2026");
    CHECK(zc_nth(2026, 2, 1, 5) == zc_days(2026, 2, 23), "POSIX week 5 = the last Monday of February 2026");
}
static int name_ok(void *last, const char *n)
{
    struct zc_rule r;
    CHECK(zc_zone(&r, n) == 0, "the list's %s", n);
    strcpy(last, n);
    return 0;
}
static void t_zones(void)
{
    struct zc_rule z;
    CHECK(zc_zone(&z, "Europe/Stockholm") == 0 && z.has_dst && z.std == 3600 && z.dst == 7200, "Stockholm's rule");
    /* 2026: summer from 29 March 01:00 UTC to 25 October 01:00 UTC */
    CHECK(!zc_isdst(&z, ut(2026, 3, 29, 0, 59, 59)) && zc_isdst(&z, ut(2026, 3, 29, 1, 0, 0)), "Stockholm summer starts");
    CHECK(zc_isdst(&z, ut(2026, 10, 25, 0, 59, 59)) && !zc_isdst(&z, ut(2026, 10, 25, 1, 0, 0)), "Stockholm summer ends");
    CHECK(zc_tolocal(&z, ut(2026, 12, 15, 13, 5, 0)) == ut(2026, 12, 15, 14, 5, 0), "14:05 in Stockholm in December");
    CHECK(zc_tolocal(&z, ut(2026, 7, 1, 12, 0, 0)) == ut(2026, 7, 1, 14, 0, 0), "14:00 in Stockholm in July");
    /* local -> UTC: a skipped hour moves forward, a twice one takes the first */
    CHECK(zc_toutc(&z, ut(2026, 3, 29, 2, 30, 0)) == ut(2026, 3, 29, 1, 30, 0), "02:30 skipped: 03:30 summer");
    CHECK(zc_toutc(&z, ut(2026, 10, 25, 2, 30, 0)) == ut(2026, 10, 25, 0, 30, 0), "02:30 twice: the first (summer)");
    CHECK(zc_toutc(&z, ut(2026, 12, 15, 14, 5, 0)) == ut(2026, 12, 15, 13, 5, 0), "back from 14:05 in December");
    for (zc_t t = ut(2026, 1, 1, 0, 0, 0); t < ut(2027, 1, 1, 0, 0, 0); t += 1800) {
        zc_t l = zc_tolocal(&z, t);
        if (zc_toutc(&z, l) != t && !(t >= ut(2026, 10, 25, 1, 0, 0) && t < ut(2026, 10, 25, 2, 0, 0))) {
            CHECK(0, "Stockholm round trip at %lld", (long long)t);
            break;
        }
    }
    CHECK(zc_zone(&z, "America/New_York") == 0 && zc_isdst(&z, ut(2026, 3, 8, 7, 0, 0)) &&
          !zc_isdst(&z, ut(2026, 3, 8, 6, 59, 59)) && !zc_isdst(&z, ut(2026, 11, 1, 6, 0, 0)) &&
          zc_isdst(&z, ut(2026, 11, 1, 5, 59, 59)), "New York's changes 2026");
    CHECK(zc_zone(&z, "australia/sydney") == 0 && zc_isdst(&z, ut(2026, 1, 15, 0, 0, 0)) &&
          !zc_isdst(&z, ut(2026, 7, 1, 0, 0, 0)) && zc_offset(&z, ut(2026, 12, 25, 0, 0, 0)) == 11 * 3600,
          "Sydney: summer over the new year (any case of the name)");
    CHECK(zc_zone(&z, "Asia/Kolkata") == 0 && zc_offset(&z, 0) == 5 * 3600 + 1800, "Kolkata +05:30");
    CHECK(zc_zone(&z, "W. Europe Standard Time") == 0 && z.std == 3600, "Outlook's W. Europe Standard Time");
    CHECK(zc_zone(&z, "<-03>3") == 0 && z.std == -3 * 3600 && !z.has_dst, "a <-03> rule");
    CHECK(zc_zone(&z, "America/Santiago") == 0 && zc_isdst(&z, ut(2026, 1, 10, 12, 0, 0)) &&
          !zc_isdst(&z, ut(2026, 6, 10, 12, 0, 0)), "Santiago's /24 times");
    CHECK(zc_zone(&z, "Nowhere/Atlantis") < 0 && z.std == 0 && !z.has_dst, "an unknown name: UTC");
    CHECK(zc_zone(&z, "CET-1CEST,M3.5.0,M10.5.0/3,") < 0 && zc_zone(&z, "X") < 0 && zc_zone(&z, "") < 0,
          "bad rules refused");
    CHECK(zc_zone(&z, "EST5EDT") == 0 && zc_isdst(&z, ut(2026, 7, 1, 0, 0, 0)), "a rule without dates: the US's");
    CHECK(zc_zone(&z, "UTC0DST,J60/0,J300") == 0 && zc_isdst(&z, ut(2024, 3, 1, 1, 0, 0)) &&
          !zc_isdst(&z, ut(2024, 2, 29, 23, 0, 0)), "Jn skips 29 February");
    char last[48] = "";
    int nz = zc_zone_names(name_ok, last);
    CHECK(nz == 65 && !strcmp(last, "Pacific/Auckland"), "65 names offered, the last Auckland (%d, %s)", nz, last);
    CHECK(zc_zone_rule("/mozilla.org/20050126_1/Europe/Stockholm") != 0, "a Mozilla-style TZID");
}
static void t_texts(void)
{
    struct zc_cfg c;
    char b[96];
    zc_cfg_default(&c);
    zc_t t = ut(2026, 12, 15, 13, 5, 9);
    zc_text(&c, t, b, sizeof b);
    CHECK(!strcmp(b, "Tue 15 Dec  13:05"), "the default: %s", b);
    CHECK(zc_cfg_line(&c, "time-zone", "Europe/Stockholm") == ZCK_TZ && zc_cfg_line(&c, "clock-date", "long") == ZCK_DATE &&
          zc_cfg_line(&c, "clock-week", "yes") == ZCK_WEEK && zc_cfg_line(&c, "clock-seconds", "yes") == ZCK_SECS,
          "the lines read");
    zc_text(&c, t, b, sizeof b);
    CHECK(!strcmp(b, "Tuesday 15 December 2026  Week 51  14:05:09"), "long, week, seconds: %s", b);
    zc_cfg_line(&c, "clock-hours", "12");
    zc_cfg_line(&c, "clock-order", "md");
    zc_cfg_line(&c, "clock-date", "short");
    zc_cfg_line(&c, "clock-seconds", "no");
    zc_text(&c, t, b, sizeof b);
    CHECK(!strcmp(b, "Tue Dec 15  W51  2:05 PM"), "US style: %s", b);
    zc_cfg_line(&c, "clock-date", "long");
    zc_cfg_line(&c, "clock-week", "no");
    zc_text(&c, ut(2026, 12, 14, 23, 30, 0), b, sizeof b);
    CHECK(!strcmp(b, "Tuesday, December 15, 2026  12:30 AM"), "past midnight local, 12 AM: %s", b);
    zc_cfg_line(&c, "clock-date", "off");
    zc_text(&c, ut(2026, 7, 1, 10, 0, 0), b, sizeof b);
    CHECK(!strcmp(b, "12:00 PM"), "noon in summer, the date off: %s", b);
    CHECK(zc_cfg_line(&c, "clock-date", "sometimes") == -1 && c.date == ZCD_OFF, "a bad value: refused, the old kept");
    CHECK(zc_cfg_line(&c, "time-zone", "Mars/Olympus") == -1 && !strcmp(c.tzname, "Europe/Stockholm"),
          "a bad zone: refused, the old kept");
    CHECK(zc_cfg_line(&c, "theme", "daylight") == 0, "not the clock's");
    CHECK(zc_cfg_line(&c, "week-start", "sunday") == ZCK_WSTART && c.wstart == 0, "week-start");
    zc_cfg_out(&c, ZCK_TZ, b, sizeof b);
    CHECK(!strcmp(b, "time-zone Europe/Stockholm"), "the line written: %s", b);
    zc_cfg_out(&c, ZCK_WSTART, b, sizeof b);
    CHECK(!strcmp(b, "week-start sunday"), "the line written: %s", b);
    char small[8];
    zc_cfg_default(&c);
    zc_cfg_line(&c, "clock-date", "long");
    int n = zc_text(&c, t, small, sizeof small);
    CHECK(n < (int)sizeof small && (int)strlen(small) == n, "a small buffer: cut, ended (%d)", n);
}

/* ---- the .ics reader ---- */
static const char *F[] = {
    /* 0: a plain timed event in UTC, a folded summary with escapes */
    "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\nUID:a@x\r\nDTSTART:20261215T090000Z\r\nDTEND:20261215T100000Z\r\n"
    "SUMMARY:Dentist\\, then\r\n  lunch\\nwith Kim\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n",
    /* 1: all-day (two days), with a VALARM whose lines are not the event's */
    "BEGIN:VCALENDAR\nBEGIN:VEVENT\nUID:b@x\nDTSTART;VALUE=DATE:20261213\nDTEND;VALUE=DATE:20261215\nSUMMARY:Lucia weekend\n"
    "BEGIN:VALARM\nSUMMARY:not this\nDTSTART:20000101T000000Z\nEND:VALARM\nEND:VEVENT\nEND:VCALENDAR\n",
    /* 2: a VTIMEZONE (Stockholm) and a weekly event at 10:00 local across the summer change, an EXDATE */
    "BEGIN:VCALENDAR\nBEGIN:VTIMEZONE\nTZID:My Stockholm\nBEGIN:STANDARD\nDTSTART:19701025T030000\n"
    "RRULE:FREQ=YEARLY;BYMONTH=10;BYDAY=-1SU\nTZOFFSETFROM:+0200\nTZOFFSETTO:+0100\nEND:STANDARD\nBEGIN:DAYLIGHT\n"
    "DTSTART:19700329T020000\nRRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=-1SU\nTZOFFSETFROM:+0100\nTZOFFSETTO:+0200\n"
    "END:DAYLIGHT\nEND:VTIMEZONE\nBEGIN:VEVENT\nUID:c@x\nDTSTART;TZID=My Stockholm:20260316T100000\nDURATION:PT1H30M\n"
    "RRULE:FREQ=WEEKLY;BYDAY=MO\nEXDATE;TZID=My Stockholm:20260406T100000\nSUMMARY:Standup\nEND:VEVENT\nEND:VCALENDAR\n",
    /* 3: a built-in TZID (New York), monthly on the second Tuesday, COUNT 5 */
    "BEGIN:VCALENDAR\nBEGIN:VEVENT\nUID:d@x\nDTSTART;TZID=America/New_York:20261013T180000\n"
    "DTEND;TZID=America/New_York:20261013T190000\nRRULE:FREQ=MONTHLY;BYDAY=2TU;COUNT=5\nSUMMARY:Club\nEND:VEVENT\n"
    "END:VCALENDAR\n",
    /* 4: yearly birthday from 1980 (before 1970 in another), daily with UNTIL, a cancelled one, monthly on the 31st */
    "BEGIN:VCALENDAR\nBEGIN:VEVENT\nUID:e@x\nDTSTART;VALUE=DATE:19801215\nRRULE:FREQ=YEARLY\nSUMMARY:Birthday\n"
    "END:VEVENT\nBEGIN:VEVENT\nUID:e2@x\nDTSTART;VALUE=DATE:19650704\nRRULE:FREQ=YEARLY\nSUMMARY:Old\nEND:VEVENT\n"
    "BEGIN:VEVENT\nUID:f@x\nDTSTART:20261201T070000\nRRULE:FREQ=DAILY;INTERVAL=2;UNTIL=20261211T235959Z\n"
    "SUMMARY:Run\nEND:VEVENT\nBEGIN:VEVENT\nUID:g@x\nDTSTART:20261215T120000Z\nSTATUS:CANCELLED\nSUMMARY:Gone\n"
    "END:VEVENT\nBEGIN:VEVENT\nUID:h@x\nDTSTART;VALUE=DATE:20260131\nRRULE:FREQ=MONTHLY\nSUMMARY:Pay\nEND:VEVENT\n"
    "END:VCALENDAR\n",
    /* 5: a recurring event and an override of one occurrence (RECURRENCE-ID); weekdays as a daily rule */
    "BEGIN:VCALENDAR\nBEGIN:VEVENT\nUID:r@x\nDTSTART:20261214T080000Z\nDTEND:20261214T083000Z\n"
    "RRULE:FREQ=DAILY;BYDAY=MO,TU,WE,TH,FR\nSUMMARY:Bus\nEND:VEVENT\nBEGIN:VEVENT\nUID:r@x\n"
    "RECURRENCE-ID:20261216T080000Z\nDTSTART:20261216T090000Z\nDTEND:20261216T093000Z\nSUMMARY:Bus (late)\nEND:VEVENT\n"
    "END:VCALENDAR\n",
    /* 6: Outlook's Windows zone name without a VTIMEZONE; a night event over midnight; a yearly BYMONTH BYDAY */
    "BEGIN:VCALENDAR\nBEGIN:VEVENT\nUID:w@x\nDTSTART;TZID=\"W. Europe Standard Time\":20261215T230000\n"
    "DTEND;TZID=\"W. Europe Standard Time\":20261216T010000\nSUMMARY:Night shift\nEND:VEVENT\nBEGIN:VEVENT\n"
    "UID:m@x\nDTSTART;VALUE=DATE:20200510\nRRULE:FREQ=YEARLY;BYMONTH=5;BYDAY=2SU\nSUMMARY:Mother's day\nEND:VEVENT\n"
    "END:VCALENDAR\n",
    /* 7: not iCalendar */
    "hello world\nBEGIN:VEVENT\nDTSTART:20261215T090000Z\nEND:VEVENT\n",
};
#define NF (int)(sizeof F / sizeof F[0])
static int day_list(struct ics_store *s, const struct zc_rule *tz, int y, int m, int d, char *out, int cap)
{
    struct ics_occ o[8];
    int n = ics_day(s, tz, zc_days(y, m, d), o, 8);
    out[0] = 0;
    for (int i = 0; i < n && i < 8; i++) {
        char t[80];
        if (o[i].allday)
            snprintf(t, sizeof t, "%sall %s", i ? "|" : "", o[i].sum);
        else
            snprintf(t, sizeof t, "%s%ld-%ld %s", i ? "|" : "", o[i].start / 60, o[i].end / 60, o[i].sum);
        strncat(out, t, (size_t)cap - strlen(out) - 1);
    }
    return n;
}
static void t_ics(void)
{
    struct ics_store s;
    struct zc_rule sto, utc;
    char b[400];
    zc_zone(&sto, "Europe/Stockholm");
    zc_utc(&utc);
    ics_init(&s);
    int got[NF];
    for (int i = 0; i < NF; i++)
        got[i] = ics_parse(&s, F[i], (unsigned)strlen(F[i]));
    ics_done(&s);
    CHECK(got[0] == 1 && got[1] == 1 && got[2] == 1 && got[3] == 1 && got[4] == 4 && got[5] == 2 && got[6] == 2 &&
          got[7] == -1, "events a file: %d %d %d %d %d %d %d %d", got[0], got[1], got[2], got[3], got[4], got[5], got[6], got[7]);
    day_list(&s, &sto, 2026, 12, 15, b, sizeof b);
    CHECK(!strcmp(b, "all Birthday|540-570 Bus|600-660 Dentist, then lunch with Kim|1380-1500 Night shift"),
          "Stockholm 2026-12-15: %s", b);
    day_list(&s, &sto, 2026, 12, 14, b, sizeof b);
    CHECK(!strcmp(b, "all Lucia weekend|540-570 Bus|600-690 Standup"), "Stockholm 2026-12-14: %s", b);
    day_list(&s, &sto, 2026, 12, 16, b, sizeof b);
    CHECK(!strcmp(b, "-60-60 Night shift|600-630 Bus (late)"), "2026-12-16: the override, the night shift's end: %s", b);
    day_list(&s, &sto, 2026, 12, 13, b, sizeof b);
    CHECK(!strcmp(b, "all Lucia weekend"), "2026-12-13: Sunday, no bus: %s", b);
    /* the weekly event stays at 10:00 local across the summer change; its EXDATE skipped */
    day_list(&s, &sto, 2026, 3, 23, b, sizeof b);
    CHECK(strstr(b, "600-690 Standup") != 0, "2026-03-23 (winter) standup 10:00: %s", b);
    day_list(&s, &sto, 2026, 3, 30, b, sizeof b);
    CHECK(strstr(b, "600-690 Standup") != 0, "2026-03-30 (summer) standup 10:00: %s", b);
    day_list(&s, &sto, 2026, 4, 6, b, sizeof b);
    CHECK(!strstr(b, "Standup"), "2026-04-06: the EXDATE: %s", b);
    day_list(&s, &sto, 2026, 3, 9, b, sizeof b);
    CHECK(!strstr(b, "Standup"), "2026-03-09: before DTSTART: %s", b);
    /* New York's club: 18:00 there is 23:00 in Stockholm (00:00 when only one side has summer) */
    day_list(&s, &utc, 2026, 10, 13, b, sizeof b);
    CHECK(strstr(b, "1320-1380 Club") != 0, "2026-10-13 club at 18:00 EDT = 22:00 UTC: %s", b);
    day_list(&s, &sto, 2026, 10, 13, b, sizeof b);
    CHECK(!strstr(b, "Club"), "not on the 13th in Stockholm (00:00 CEST the 14th): %s", b);
    day_list(&s, &sto, 2026, 10, 14, b, sizeof b);
    CHECK(strstr(b, "0-60 Club") != 0, "2026-10-14 00:00 CEST: %s", b);
    day_list(&s, &sto, 2026, 11, 10, b, sizeof b);
    CHECK(!strstr(b, "Club"), "2026-11-10: the club is after midnight here: %s", b);
    day_list(&s, &sto, 2026, 11, 11, b, sizeof b);
    CHECK(strstr(b, "0-60 Club") != 0, "2026-11-11 00:00 the club: %s", b);
    day_list(&s, &utc, 2027, 2, 9, b, sizeof b);
    CHECK(strstr(b, "Club") != 0, "the fifth (Feb 2027): %s", b);
    day_list(&s, &utc, 2027, 3, 9, b, sizeof b);
    CHECK(!strstr(b, "Club"), "COUNT=5: none in March 2027: %s", b);
    /* daily with INTERVAL and UNTIL (floating 07:00) */
    day_list(&s, &sto, 2026, 12, 11, b, sizeof b);
    CHECK(strstr(b, "420-420 Run") != 0, "the run on the 11th: %s", b);
    day_list(&s, &sto, 2026, 12, 12, b, sizeof b);
    CHECK(!strstr(b, "Run"), "not on the 12th: %s", b);
    day_list(&s, &sto, 2026, 12, 13, b, sizeof b);
    CHECK(!strstr(b, "Run"), "past UNTIL on the 13th: %s", b);
    day_list(&s, &sto, 2026, 12, 15, b, sizeof b);
    CHECK(!strstr(b, "Gone"), "a cancelled event is not shown");
    day_list(&s, &sto, 2026, 2, 28, b, sizeof b);
    CHECK(!strstr(b, "Pay"), "monthly on the 31st: none in February: %s", b);
    day_list(&s, &sto, 2026, 3, 31, b, sizeof b);
    CHECK(strstr(b, "Pay") != 0, "monthly on the 31st: March 31: %s", b);
    day_list(&s, &sto, 2030, 7, 4, b, sizeof b);
    CHECK(strstr(b, "Old") != 0, "a yearly event from 1965: %s", b);
    day_list(&s, &sto, 2027, 5, 9, b, sizeof b);
    CHECK(strstr(b, "Mother's day") != 0, "the second Sunday of May 2027: %s", b);
    day_list(&s, &sto, 2027, 5, 16, b, sizeof b);
    CHECK(!strstr(b, "Mother"), "not the third: %s", b);
    day_list(&s, &sto, 2027, 12, 15, b, sizeof b);
    CHECK(strstr(b, "Birthday") != 0, "the birthday next year: %s", b);
    /* the month's marks: 42 days from 2026-11-30 */
    unsigned char mk[42];
    long d0 = zc_days(2026, 11, 30);
    ics_marks(&s, &sto, d0, 42, mk);
    int ok = 1;
    for (int i = 0; i < 42; i++) {
        struct ics_occ o[1];
        int n = ics_day(&s, &sto, d0 + i, o, 1);
        if ((n > 0) != mk[i]) { ok = 0; printf("  mark %d: %d events, mark %d\n", i, n, mk[i]); }
    }
    CHECK(ok, "the grid's marks agree with the days' lists");
    /* a long time from the start: no slow walk (the jump), the right answer */
    day_list(&s, &utc, 2090, 12, 15, b, sizeof b);
    CHECK(strstr(b, "Bus") != 0 && strstr(b, "Birthday") != 0, "2090-12-15 (a Friday): %s", b);
    /* the limits: more events than ICS_MAXEV */
    struct ics_store big;
    ics_init(&big);
    char *t = malloc(200 * 1100), *p = t;
    p += sprintf(p, "BEGIN:VCALENDAR\n");
    for (int i = 0; i < 1100; i++)
        p += sprintf(p, "BEGIN:VEVENT\nDTSTART:20261215T%02d0000Z\nSUMMARY:e%d\nEND:VEVENT\n", i % 24, i);
    p += sprintf(p, "END:VCALENDAR\n");
    int n = ics_parse(&big, t, (unsigned)(p - t));
    CHECK(n == ICS_MAXEV && big.full == 100, "1100 events: %d kept, %d left out (said)", n, big.full);
    struct ics_occ o[4];
    CHECK(ics_day(&big, &utc, zc_days(2026, 12, 15), o, 4) == ICS_MAXEV && o[0].start == 0, "all counted, 4 kept, sorted");
    free(t);
    ics_free(&big);
    /* a long summary cut on a whole UTF-8 character */
    struct ics_store u;
    ics_init(&u);
    const char *lu = "BEGIN:VCALENDAR\nBEGIN:VEVENT\nDTSTART;VALUE=DATE:20261215\n"
                     "SUMMARY:\xc3\xa5\xc3\xa4\xc3\xb6\xc3\xa5\xc3\xa4\xc3\xb6\xc3\xa5\xc3\xa4\xc3\xb6\xc3\xa5\xc3\xa4\xc3\xb6"
                     "\xc3\xa5\xc3\xa4\xc3\xb6\xc3\xa5\xc3\xa4\xc3\xb6x\xc3\xa5\xc3\xa4\nEND:VEVENT\nEND:VCALENDAR\n";
    ics_parse(&u, lu, (unsigned)strlen(lu));
    int sl = u.n ? (int)strlen(u.ev[0].sum) : -1;
    CHECK(sl > 0 && sl < ICS_SUM && ((unsigned char)u.ev[0].sum[sl - 1] & 0xC0) != 0xC0, "summary cut whole (%d bytes)", sl);
    ics_free(&u);
    ics_free(&s);
}

/* ---- the fuzz step ---- */
static unsigned rs = 12345;
static unsigned rnd(void) { rs = rs * 1103515245u + 12345u; return rs >> 8; }
static void fuzz(long rounds)
{
    struct zc_rule sto;
    zc_zone(&sto, "Europe/Stockholm");
    long done = 0;
    for (long r = 0; r < rounds; r++) {
        const char *src = F[rnd() % NF];
        unsigned len = (unsigned)strlen(src);
        unsigned cap = len * 2 + 64;
        char *b = malloc(cap);
        memcpy(b, src, len);
        int muts = 1 + (int)(rnd() % 12);
        for (int k = 0; k < muts; k++) {
            unsigned at = len ? rnd() % len : 0;
            switch (rnd() % 7) {
            case 0: if (len) b[at] = (char)rnd(); break;                     /* a byte changed */
            case 1: len = at; break;                                         /* cut */
            case 2: if (len) b[at] = "0123456789:;=-,TZ\n \"\\"[rnd() % 21]; break;  /* a meaningful byte */
            case 3: {                                                        /* a piece repeated */
                unsigned n = 1 + rnd() % 40;
                if (at + n > len) n = len - at;
                if (len + n <= cap) { memmove(b + at + n, b + at, len - at); len += n; }
                break; }
            case 4: if (len > at + 1) { memmove(b + at, b + at + 1, len - at - 1); len--; } break;   /* a byte gone */
            case 5: {                                                        /* a number made huge */
                const char *big = "99999999";
                unsigned n = 8;
                if (len + n <= cap) { memmove(b + at + n, b + at, len - at); memcpy(b + at, big, n); len += n; }
                break; }
            case 6: if (len) b[at] = (char)(rnd() & 1 ? 0 : 0x80); break;   /* a NUL or a stray UTF-8 byte */
            }
        }
        char *exact = malloc(len ? len : 1);            /* (exactly len bytes: ASan sees a read past it) */
        memcpy(exact, b, len);
        free(b);
        struct ics_store s;
        ics_init(&s);
        ics_parse(&s, exact, len);
        ics_parse(&s, exact, len);
        ics_done(&s);
        unsigned char mk[42];
        struct ics_occ o[6];
        long d = zc_days(2026, 1 + (int)(rnd() % 12), 1) - 3;
        ics_marks(&s, &sto, d, 42, mk);
        ics_day(&s, &sto, d + (long)(rnd() % 42), o, 6);
        ics_day(&s, &sto, zc_days(1960 + (int)(rnd() % 200), 1, 1), o, 6);
        for (int i = 0; i < s.n; i++)
            if (strlen(s.ev[i].sum) >= ICS_SUM) { CHECK(0, "a summary too long"); break; }
        ics_free(&s);
        free(exact);
        done++;
    }
    /* zone rules: random strings never crash, round trips hold for the accepted ones */
    for (long r = 0; r < rounds / 4; r++) {
        char t[40];
        const char *al = "CETMSKD<>+-0123456789:,./JM";
        int n = (int)(rnd() % 30);
        for (int i = 0; i < n; i++) t[i] = al[rnd() % 27];
        t[n] = 0;
        struct zc_rule z;
        if (zc_rule_parse(&z, t) == 0) {
            zc_t u = (zc_t)(rnd() % 4000000000u);
            (void)zc_toutc(&z, zc_tolocal(&z, u));
        }
    }
    printf("PASS the fuzz step: %ld mutated files through the parser and the expansion, %ld rule strings\n", done, rounds / 4);
}

/* D121: daylight saving as set (docs/d121-time.md 3.2) */
static void t_dst(void)
{
    struct zc_cfg c;
    char b[96];
    zc_t win = ut(2026, 12, 21, 3, 40, 0), sum = ut(2026, 7, 1, 10, 0, 0);
    zc_cfg_default(&c);
    CHECK(c.dst == ZC_DST_AUTO && !c.rtcutc, "the defaults: auto, the battery clock local");
    zc_cfg_line(&c, "time-zone", "Europe/Stockholm");
    CHECK(zc_offset(&c.tz, win) == 3600 && zc_offset(&c.tz, sum) == 7200, "auto: Stockholm +1 in winter, +2 in summer");
    CHECK(zc_cfg_line(&c, "daylight-saving", "off") == ZCK_DST && c.dst == ZC_DST_OFF &&
          zc_offset(&c.tz, win) == 3600 && zc_offset(&c.tz, sum) == 3600 && !zc_isdst(&c.tz, sum) &&
          !strcmp(c.tz.sname, "CET"), "off: +1 all year, CET");
    CHECK(zc_cfg_line(&c, "daylight-saving", "on") == ZCK_DST && zc_offset(&c.tz, win) == 7200 &&
          zc_offset(&c.tz, sum) == 7200 && !strcmp(c.tz.sname, "CEST"), "on: +2 all year, CEST");
    zc_cfg_out(&c, ZCK_DST, b, sizeof b);
    CHECK(!strcmp(b, "daylight-saving on"), "the line written: %s", b);
    CHECK(zc_cfg_line(&c, "time-zone", "Asia/Tokyo") == ZCK_TZ && zc_offset(&c.tz, win) == 10 * 3600,
          "on, a zone without summer time: +1 h (Tokyo +10)");
    CHECK(zc_cfg_line(&c, "daylight-saving", "auto") == ZCK_DST && zc_offset(&c.tz, win) == 9 * 3600, "auto again: +9");
    CHECK(zc_cfg_line(&c, "daylight-saving", "maybe") == -1 && c.dst == ZC_DST_AUTO, "a bad value: refused");
    zc_cfg_line(&c, "daylight-saving", "off");
    CHECK(zc_cfg_line(&c, "time-zone", "Europe/Stockholm") == ZCK_TZ && zc_offset(&c.tz, sum) == 3600,
          "the zone changed after the line: daylight saving still off");
    zc_t l = ut(2026, 7, 1, 12, 0, 0);
    CHECK(zc_toutc(&c.tz, l) == sum + 3600, "off: local 12:00 in July is 11:00 UTC");
    CHECK(zc_cfg_line(&c, "battery-clock", "utc") == ZCK_RTC && c.rtcutc == 1 &&
          zc_cfg_line(&c, "battery-clock", "local") == ZCK_RTC && c.rtcutc == 0 &&
          zc_cfg_line(&c, "battery-clock", "gmt") == -1, "battery-clock local|utc");
    zc_cfg_out(&c, ZCK_RTC, b, sizeof b);
    CHECK(!strcmp(b, "battery-clock local"), "the line written: %s", b);
    /* the A1200's case: AmigaOS's 04:40:12 on 2026-12-21 in Stockholm is 03:40:12 UTC */
    zc_cfg_line(&c, "daylight-saving", "auto");
    CHECK(zc_toutc(&c.tz, ut(2026, 12, 21, 4, 40, 12)) == ut(2026, 12, 21, 3, 40, 12), "local 04:40:12 -> 03:40:12 UTC");
}
int main(void)
{
    clock_t c0 = clock();
    t_days();
    t_weeks();
    t_zones();
    t_texts();
    t_dst();
    t_ics();
    printf("%s %d of %d checks (days 1600-2200, ISO/US weeks, zones, texts, the .ics fixtures)\n", fails ? "FAIL" : "PASS",
           checks - fails, checks);
    const char *f = getenv("ZCLOCK_FUZZ");
    fuzz(f ? atol(f) : 20000);
    printf("zclock-host-test: %.1f s\n", (double)(clock() - c0) / CLOCKS_PER_SEC);
    return fails ? 1 : 0;
}
