// SPDX-License-Identifier: GPL-2.0-only
/* The calendar's core on the PC (DESIGN D80, docs/d80-calendar.md 12, tools/cal-host-test.sh's `units`), under ASan
 * and UBSan: net/cal/ical.c (events written and read back by D73's reader, edits that keep every other line, folding,
 * EXDATEs, import's split and export's join), net/cal/dav.c (the XML reader and the multistatus answers in the shapes
 * Nextcloud and iCloud send, hostile XML, the requests' bytes, hrefs, the accounts file), then a fuzz step
 * (CAL_FUZZ mutations, default 20000) through both readers. */
#include <time.h>
#include "../../net/cal/cal.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static zc_t ut(int y, int m, int d, int hh, int mm) { return (zc_t)zc_days(y, m, d) * 86400 + hh * 3600 + mm * 60; }

/* an event file read by ics.c: its first occurrence in zone tz */
static int first_of(const char *t, u32 n, const struct zc_rule *tz, struct ics_span *o, struct ics_ev *ev)
{
    struct ics_store s;
    ics_init(&s);
    int r = ics_parse(&s, t, n);
    ics_done(&s);
    if (r < 1) { ics_free(&s); return -1; }
    ics_first(&s, tz, 0, o);
    if (ev) *ev = s.ev[0];
    ics_free(&s);
    return 0;
}
static int count_in(const char *t, u32 n, const struct zc_rule *tz, long day0, int days)
{
    struct ics_store s;
    ics_init(&s);
    ics_parse(&s, t, n);
    ics_done(&s);
    unsigned char mk[64];
    ics_marks(&s, tz, day0, days, mk);
    int c = 0;
    for (int i = 0; i < days; i++) c += mk[i];
    ics_free(&s);
    return c;
}
static int lines_ok(const char *t, u32 n)       /* CRLF everywhere, no line over 75 bytes */
{
    u32 ls = 0;
    for (u32 i = 0; i < n; i++)
        if (t[i] == '\n') {
            if (i == 0 || t[i - 1] != '\r' || i - 1 - ls > 75) return 0;
            ls = i + 1;
        }
    return ls == n;
}

static void t_new(void)
{
    struct zc_rule sto, utc;
    zc_zone(&sto, "Europe/Stockholm");
    zc_utc(&utc);
    struct cal_edit e = { 0 };
    e.what = CE_SUMMARY | CE_LOCATION | CE_NOTES | CE_TIME | CE_RRULE;
    e.summary = "Fika, with \"cake\"; and; more";
    e.location = "Kök 2, plan 3";
    e.notes = "Line one\nLine two \\ with a backslash";
    e.sday = zc_days(2026, 12, 16);
    e.ssec = 10 * 3600;
    e.eday = e.sday;
    e.esec = 11 * 3600 + 30 * 60;
    e.freq = ICS_WEEKLY;
    e.tzname = "Europe/Stockholm";
    e.tz = &sto;
    e.now = ut(2026, 12, 16, 12, 0);
    u32 n;
    char *t = ical_edit(0, 0, "abc123@zenix", &e, &n);
    CHECK(t && lines_ok(t, n), "a new event: CRLF, lines of at most 75 bytes");
    CHECK(t && strstr(t, "DTSTART;TZID=Europe/Stockholm:20261216T100000\r\n") && strstr(t, "BEGIN:VTIMEZONE\r\nTZID:Europe/Stockholm\r\n")
          && strstr(t, "RRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=-1SU\r\n") && strstr(t, "RRULE:FREQ=WEEKLY\r\n") &&
          strstr(t, "UID:abc123@zenix\r\n") && strstr(t, "DTSTAMP:20261216T120000Z\r\n"), "a new event's lines:\n%s", t ? t : "");
    CHECK(t && strstr(t, "SUMMARY:Fika\\, with \"cake\"\\; and\\; more\r\n") && strstr(t, "LOCATION:Kök 2\\, plan 3\r\n") &&
          strstr(t, "DESCRIPTION:Line one\\nLine two \\\\ with a backslash\r\n"), "TEXT escapes");
    struct ics_span o;
    struct ics_ev ev;
    CHECK(t && first_of(t, n, &sto, &o, &ev) == 0 && o.a == ut(2026, 12, 16, 10, 0) && o.b == ut(2026, 12, 16, 11, 30) && !o.allday,
          "read back by ics.c in Stockholm: 10:00-11:30");
    CHECK(t && first_of(t, n, &utc, &o, 0) == 0 && o.a == ut(2026, 12, 16, 9, 0), "and at 09:00 UTC (the written VTIMEZONE's winter)");
    CHECK(t && count_in(t, n, &sto, zc_days(2027, 6, 1), 30) == 5 && first_of(t, n, &sto, &o, &ev) == 0 && ev.freq == ICS_WEEKLY,
          "weekly: five Wednesdays in June 2027");
    /* the summer: 10:00 Stockholm stays 10:00 (08:00 UTC) */
    {
        struct ics_store s;
        ics_init(&s);
        ics_parse(&s, t, n);
        ics_done(&s);
        struct ics_occ oc[2];
        int k = ics_day(&s, &utc, zc_days(2027, 6, 16), oc, 2);
        CHECK(k == 1 && oc[0].start == 8 * 3600, "summer: 08:00 UTC (%d %ld)", k, k ? oc[0].start : -1L);
        ics_free(&s);
    }
    struct cal_ev r;
    CHECK(t && ical_read(&r, t, n) == 0 && !strcmp(r.summary, e.summary) && !strcmp(r.location, e.location) &&
          !strcmp(r.notes, e.notes) && !strcmp(r.uid, "abc123@zenix") && r.freq == ICS_WEEKLY && !r.custom,
          "ical_read: the texts back exactly, the repeat");
    free(t);
    /* all day, UTC, a POSIX rule */
    e.what = CE_SUMMARY | CE_TIME;
    e.summary = "Holiday";
    e.allday = 1;
    e.sday = zc_days(2026, 12, 24);
    e.eday = zc_days(2026, 12, 26);
    t = ical_edit(0, 0, "h@zenix", &e, &n);
    CHECK(t && strstr(t, "DTSTART;VALUE=DATE:20261224\r\n") && strstr(t, "DTEND;VALUE=DATE:20261227\r\n") && !strstr(t, "VTIMEZONE"),
          "all day: VALUE=DATE, DTEND the day after, no VTIMEZONE");
    CHECK(t && first_of(t, n, &sto, &o, 0) == 0 && o.allday && o.a == zc_days(2026, 12, 24) && o.b == zc_days(2026, 12, 27),
          "all day read back: three days");
    free(t);
    e.allday = 0;
    e.tzname = "UTC";
    e.tz = &utc;
    e.sday = e.eday = zc_days(2026, 12, 16);
    t = ical_edit(0, 0, "u@zenix", &e, &n);
    CHECK(t && strstr(t, "DTSTART:20261216T100000Z\r\n") && !strstr(t, "TZID"), "UTC: ...Z, no TZID");
    free(t);
    struct zc_rule pz;
    zc_rule_parse(&pz, "EST5EDT,M3.2.0,M11.1.0");
    e.tzname = "EST5EDT,M3.2.0,M11.1.0";
    e.tz = &pz;
    t = ical_edit(0, 0, "p@zenix", &e, &n);
    char id[64];
    ical_tzid(id, sizeof id, e.tzname, &pz);
    CHECK(t && !strncmp(id, "Zenix-", 6) && strstr(t, id) && strstr(t, "BYMONTH=11;BYDAY=1SU") && strstr(t, "BYMONTH=3;BYDAY=2SU"),
          "a POSIX rule: TZID Zenix-HASH with its rules (%s)", id);
    CHECK(t && first_of(t, n, &utc, &o, 0) == 0 && o.a == ut(2026, 12, 16, 15, 0), "and read back: 10:00 EST is 15:00 UTC");
    free(t);
    /* long lines fold inside no UTF-8 character */
    char lng[400];
    int k = 0;
    while (k < 390) { memcpy(lng + k, "åäö ", 7); k += 7; }
    lng[k] = 0;
    e.what = CE_SUMMARY;
    e.summary = lng;
    t = ical_edit(0, 0, "l@zenix", &e, &n);
    CHECK(t && lines_ok(t, n), "a long UTF-8 summary folded at 75 bytes");
    CHECK(t && ical_read(&r, t, n) == 0 && strlen(r.summary) > 200 && !strncmp(r.summary, lng, strlen(r.summary)) &&
          ((unsigned char)r.summary[strlen(r.summary) - 1] & 0xC0) != 0xC0, "read back unfolded, cut on a whole character");
    {
        static char big[1200];
        int c1, c2;
        struct cal_edit f = e;
        memset(big, 'n', sizeof big - 1);
        f.what = CE_NOTES;
        f.notes = big;
        u32 m;
        char *q = ical_edit(0, 0, "n@zenix", &f, &m);
        c1 = q && ical_read(&r, q, m) == 0 && r.notes_cut && strlen(r.notes) == sizeof r.notes - 1;
        free(q);
        big[sizeof r.notes - 1] = 0;
        q = ical_edit(0, 0, "n@zenix", &f, &m);
        c2 = q && ical_read(&r, q, m) == 0 && !r.notes_cut && !strcmp(r.notes, big);
        free(q);
        big[sizeof r.notes - 1] = 'n';
        f.what = CE_SUMMARY | CE_LOCATION;
        f.summary = f.location = big;
        q = ical_edit(0, 0, "n@zenix", &f, &m);
        CHECK(q && ical_read(&r, q, m) == 0 && r.summary_cut && r.location_cut && !r.notes_cut, "a title and a place longer than their room are marked so");
        free(q);
        CHECK(c1 && c2, "notes longer than their room are marked so (the window leaves them alone), those that just fit are not");
    }
    {
        int okfold = 1;
        for (u32 i = 0; t && i + 2 < n; i++)
            if (t[i] == '\r' && t[i + 1] == '\n' && t[i + 2] == ' ' && i + 3 < n && ((unsigned char)t[i + 3] & 0xC0) == 0x80) okfold = 0;
        CHECK(okfold, "no fold splits a character");
    }
    free(t);
}

static const char other[] =
    "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Other//EN\r\n"
    "BEGIN:VTIMEZONE\r\nTZID:America/New_York\r\nBEGIN:STANDARD\r\nDTSTART:19701101T020000\r\nTZOFFSETFROM:-0400\r\n"
    "TZOFFSETTO:-0500\r\nRRULE:FREQ=YEARLY;BYMONTH=11;BYDAY=1SU\r\nEND:STANDARD\r\nBEGIN:DAYLIGHT\r\nDTSTART:19700308T020000\r\n"
    "TZOFFSETFROM:-0500\r\nTZOFFSETTO:-0400\r\nRRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=2SU\r\nEND:DAYLIGHT\r\nEND:VTIMEZONE\r\n"
    "BEGIN:VEVENT\r\nUID:series@other\r\nDTSTAMP:20261101T000000Z\r\nSEQUENCE:4\r\nSUMMARY:Weekly sync\r\n"
    "DTSTART;TZID=America/New_York:20261102T090000\r\nDTEND;TZID=America/New_York:20261102T093000\r\n"
    "RRULE:FREQ=WEEKLY;BYDAY=MO,TH;COUNT=20\r\nATTENDEE;CN=\"Bo, B\";PARTSTAT=ACCEPTED:mailto:bo@example.org\r\n"
    "DESCRIPTION:A long description that someone else's program folded at a column of its own choosi\r\n ng\\, kept.\r\n"
    "BEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER:-PT10M\r\nDESCRIPTION:Reminder\r\nEND:VALARM\r\nEND:VEVENT\r\n"
    "BEGIN:VEVENT\r\nUID:series@other\r\nRECURRENCE-ID;TZID=America/New_York:20261105T090000\r\nSUMMARY:Moved once\r\n"
    "DTSTART;TZID=America/New_York:20261105T110000\r\nDTEND;TZID=America/New_York:20261105T113000\r\nEND:VEVENT\r\n"
    "END:VCALENDAR\r\n";

static void t_edit(void)
{
    struct zc_rule sto;
    zc_zone(&sto, "Europe/Stockholm");
    struct cal_ev r;
    u32 n = sizeof other - 1, m;
    CHECK(ical_read(&r, other, n) == 0 && !strcmp(r.summary, "Weekly sync") && r.freq == ICS_WEEKLY && r.custom &&
          !strcmp(r.rrule, "FREQ=WEEKLY;BYDAY=MO,TH;COUNT=20") && strstr(r.notes, "choosing, kept."),
          "another program's series read: the master (not the override), a rule of its own, the folded notes");
    struct cal_edit e = { 0 };
    e.what = CE_SUMMARY;
    e.summary = "Weekly sync (renamed)";
    e.now = ut(2026, 12, 16, 12, 0);
    e.tzname = "Europe/Stockholm";
    e.tz = &sto;
    char *t = ical_edit(other, n, 0, &e, &m);
    CHECK(t && strstr(t, "SUMMARY:Weekly sync (renamed)\r\n") && strstr(t, "SEQUENCE:5\r\n") && strstr(t, "LAST-MODIFIED:20261216T120000Z\r\n"),
          "a title edit: the new SUMMARY, SEQUENCE + 1, LAST-MODIFIED");
    const char *keep[] = { "RRULE:FREQ=WEEKLY;BYDAY=MO,TH;COUNT=20\r\n", "ATTENDEE;CN=\"Bo, B\";PARTSTAT=ACCEPTED:mailto:bo@example.org\r\n",
                           "choosi\r\n ng\\, kept.\r\n", "BEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER:-PT10M\r\nDESCRIPTION:Reminder\r\nEND:VALARM\r\n",
                           "DTSTART;TZID=America/New_York:20261102T090000\r\n", "SUMMARY:Moved once\r\n",
                           "RECURRENCE-ID;TZID=America/New_York:20261105T090000\r\n", "TZID:America/New_York\r\n" };
    int kept = 1;
    for (unsigned i = 0; i < sizeof keep / sizeof *keep; i++) if (!t || !strstr(t, keep[i])) { kept = 0; printf("  missing: %s", keep[i]); }
    CHECK(kept, "every other line kept byte for byte (the rule, the attendee, the folded notes, the alarm, the override)");
    CHECK(t && !strstr(t, "SEQUENCE:4") && !strstr(t, "DTSTAMP:20261101") && !strstr(t, "SUMMARY:Weekly sync\r\n"), "the old lines gone");
    free(t);
    /* the times and the repeat changed: DTSTART/DTEND in our zone with its VTIMEZONE, the rule replaced */
    e.what = CE_TIME | CE_RRULE;
    e.sday = e.eday = zc_days(2026, 11, 2);
    e.ssec = 15 * 3600;
    e.esec = 16 * 3600;
    e.freq = ICS_MONTHLY;
    t = ical_edit(other, n, 0, &e, &m);
    CHECK(t && strstr(t, "DTSTART;TZID=Europe/Stockholm:20261102T150000\r\n") && strstr(t, "RRULE:FREQ=MONTHLY\r\n") &&
          !strstr(t, "COUNT=20") && strstr(t, "TZID:Europe/Stockholm\r\n") && strstr(t, "TZID:America/New_York\r\n") &&
          strstr(t, "RECURRENCE-ID;TZID=America/New_York"), "times and repeat changed: our zone added, the override kept");
    free(t);
    /* EXDATE in each DTSTART form */
    e.what = CE_EXDATE;
    e.exday = zc_days(2026, 11, 9);
    e.exsec = 9 * 3600;
    t = ical_edit(other, n, 0, &e, &m);
    CHECK(t && strstr(t, "EXDATE;TZID=America/New_York:20261109T090000\r\n"), "EXDATE in the series' own zone");
    {
        struct ics_store s;
        ics_init(&s);
        ics_parse(&s, t, m);
        ics_done(&s);
        struct zc_rule ny;
        zc_zone(&ny, "America/New_York");
        struct ics_occ oc[2];
        CHECK(ics_day(&s, &ny, zc_days(2026, 11, 9), oc, 2) == 0 && ics_day(&s, &ny, zc_days(2026, 11, 12), oc, 2) == 1,
              "that Monday gone, the Thursday after still there");
        ics_free(&s);
    }
    free(t);
    static const char ad[] = "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:a\r\nDTSTART;VALUE=DATE:20261201\r\nRRULE:FREQ=DAILY\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
    static const char uz[] = "BEGIN:VCALENDAR\nBEGIN:VEVENT\nUID:z\nDTSTART:20261201T080000Z\nRRULE:FREQ=DAILY\nEND:VEVENT\nEND:VCALENDAR\n";
    e.exday = zc_days(2026, 12, 3);
    e.exsec = 8 * 3600;
    t = ical_edit(ad, sizeof ad - 1, 0, &e, &m);
    CHECK(t && strstr(t, "EXDATE;VALUE=DATE:20261203\r\n"), "EXDATE for an all-day series");
    free(t);
    t = ical_edit(uz, sizeof uz - 1, 0, &e, &m);
    CHECK(t && strstr(t, "EXDATE:20261203T080000Z\r\n") && lines_ok(t, m), "EXDATE in UTC; LF lines written as CRLF");
    free(t);
    CHECK(!ical_edit("BEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n", 31, 0, &e, &m), "no VEVENT: refused");
}

struct got { int n; char uid[8][40]; char *text[8]; };
static void on_split(void *u, const char *uid, const char *t, u32 n)
{
    struct got *g = u;
    if (g->n >= 8) return;
    snprintf(g->uid[g->n], 40, "%s", uid);
    g->text[g->n] = malloc(n + 1);
    memcpy(g->text[g->n], t, n);
    g->text[g->n][n] = 0;
    g->n++;
}
static void t_split_join(void)
{
    static const char many[] =
        "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VTIMEZONE\r\nTZID:Europe/Berlin\r\nBEGIN:STANDARD\r\nDTSTART:19701025T030000\r\n"
        "TZOFFSETFROM:+0200\r\nTZOFFSETTO:+0100\r\nRRULE:FREQ=YEARLY;BYMONTH=10;BYDAY=-1SU\r\nEND:STANDARD\r\nEND:VTIMEZONE\r\n"
        "BEGIN:VEVENT\r\nUID:one\r\nDTSTART;TZID=Europe/Berlin:20261201T100000\r\nSUMMARY:One\r\nRRULE:FREQ=DAILY\r\nEND:VEVENT\r\n"
        "BEGIN:VTODO\r\nUID:todo\r\nEND:VTODO\r\n"
        "BEGIN:VEVENT\r\nUID:two\r\nDTSTART:20261202T100000Z\r\nSUMMARY:Two\r\nEND:VEVENT\r\n"
        "BEGIN:VEVENT\r\nUID:one\r\nRECURRENCE-ID;TZID=Europe/Berlin:20261203T100000\r\nDTSTART;TZID=Europe/Berlin:20261203T120000\r\n"
        "SUMMARY:One moved\r\nEND:VEVENT\r\nBEGIN:VEVENT\r\nDTSTART:20261204T100000Z\r\nSUMMARY:No uid\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
    struct got g = { 0 };
    int k = ical_split(many, sizeof many - 1, on_split, &g);
    CHECK(k == 3 && g.n == 3 && !strcmp(g.uid[0], "one") && !strcmp(g.uid[1], "two") && !strncmp(g.uid[2], "import-", 7),
          "split: three groups by UID (one with its override; a UID made for the one without) (%d)", k);
    CHECK(g.n == 3 && strstr(g.text[0], "SUMMARY:One moved") && strstr(g.text[0], "TZID:Europe/Berlin") && !strstr(g.text[0], "Two") &&
          !strstr(g.text[0], "VTODO") && strstr(g.text[2], "UID:import-"), "each group a VCALENDAR with the zones, no VTODO");
    struct ical_join j;
    ical_join_init(&j);
    for (int i = 0; i < g.n; i++) ical_join_add(&j, g.text[i], (u32)strlen(g.text[i]));
    u32 n;
    char *t = ical_join_end(&j, &n);
    int ntz = 0;
    for (const char *p = t; p && (p = strstr(p, "BEGIN:VTIMEZONE")); p++) ntz++;
    int nev = 0;
    for (const char *p = t; p && (p = strstr(p, "BEGIN:VEVENT")); p++) nev++;
    CHECK(t && ntz == 1 && nev == 4 && lines_ok(t, n), "join: four VEVENTs, the zone once (%d %d)", ntz, nev);
    free(t);
    for (int i = 0; i < g.n; i++) free(g.text[i]);
    CHECK(ical_split("hello", 5, on_split, &g) == -1, "split: not iCalendar");
    char nm[80];
    ical_fname(nm, sizeof nm, "abc@zenix");
    CHECK(!strcmp(nm, "abc@zenix.ics"), "a plain UID's file name");
    ical_fname(nm, sizeof nm, "../../etc/passwd");
    CHECK(!strchr(nm, '/') && nm[0] != '.' && strstr(nm, ".ics"), "an odd UID: no slash, no dot first (%s)", nm);
    ical_fname(nm, sizeof nm, "");
    CHECK(nm[0] == 'e' && strstr(nm, ".ics"), "an empty UID");
    unsigned char rnd[16];
    for (int i = 0; i < 16; i++) rnd[i] = (unsigned char)(i * 17);
    ical_uid(nm, rnd);
    CHECK(!strcmp(nm, "00112233445566778899aabbccddeeff@zenix"), "a UID from 16 bytes");
}

/* ---------------------------------------------------------------- dav */
static const char nextcloud[] =
    "<?xml version=\"1.0\"?>\n<d:multistatus xmlns:d=\"DAV:\" xmlns:s=\"http://sabredav.org/ns\" xmlns:cal=\"urn:ietf:params:xml:ns:caldav\" "
    "xmlns:cs=\"http://calendarserver.org/ns/\" xmlns:oc=\"http://owncloud.org/ns\" xmlns:x1=\"http://apple.com/ns/ical/\">"
    "<d:response><d:href>/remote.php/dav/calendars/alice/</d:href><d:propstat><d:prop><d:resourcetype><d:collection/></d:resourcetype>"
    "</d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
    "<d:response><d:href>/remote.php/dav/calendars/alice/personal/</d:href><d:propstat><d:prop><d:resourcetype><d:collection/>"
    "<cal:calendar/></d:resourcetype><d:displayname>Personal &amp; family</d:displayname><x1:calendar-color>#0082c9</x1:calendar-color>"
    "<cal:supported-calendar-component-set><cal:comp name=\"VEVENT\"/><cal:comp name=\"VTODO\"/></cal:supported-calendar-component-set>"
    "<cs:getctag>http://sabre.io/ns/sync/42</cs:getctag><d:sync-token>http://sabre.io/ns/sync/42</d:sync-token>"
    "<d:current-user-privilege-set><d:privilege><d:write/></d:privilege><d:privilege><d:read/></d:privilege></d:current-user-privilege-set>"
    "</d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
    "<d:response><d:href>/remote.php/dav/calendars/alice/contact_birthdays/</d:href><d:propstat><d:prop><d:resourcetype><d:collection/>"
    "<cal:calendar/></d:resourcetype><d:displayname>Contact birthdays</d:displayname>"
    "<cal:supported-calendar-component-set><cal:comp name=\"VEVENT\"/></cal:supported-calendar-component-set>"
    "<d:current-user-privilege-set><d:privilege><d:read/></d:privilege></d:current-user-privilege-set></d:prop>"
    "<d:status>HTTP/1.1 200 OK</d:status></d:propstat><d:propstat><d:prop><cs:getctag/></d:prop>"
    "<d:status>HTTP/1.1 404 Not Found</d:status></d:propstat></d:response>"
    "<d:response><d:href>/remote.php/dav/calendars/alice/tasks/</d:href><d:propstat><d:prop><d:resourcetype><d:collection/>"
    "<cal:calendar/></d:resourcetype><cal:supported-calendar-component-set><cal:comp name=\"VTODO\"/></cal:supported-calendar-component-set>"
    "</d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response></d:multistatus>";
static const char icloud[] =
    "<?xml version='1.0' encoding='UTF-8'?><multistatus xmlns='DAV:'><response><href>/123456/calendars/home/ABCD-1.ics</href>"
    "<propstat><prop><getetag>\"mbfh2e1s\"</getetag><calendar-data xmlns='urn:ietf:params:xml:ns:caldav'><![CDATA[BEGIN:VCALENDAR\r\n"
    "VERSION:2.0\r\nBEGIN:VEVENT\r\nUID:ABCD-1\r\nDTSTART:20261216T100000Z\r\nSUMMARY:x < y & z\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n]]>"
    "</calendar-data></prop><status>HTTP/1.1 200 OK</status></propstat></response>"
    "<response><href>/123456/calendars/home/gone.ics</href><status>HTTP/1.1 404 Not Found</status></response>"
    "<sync-token>HwoQEgwAAAAAAAAAAAAAAAAYAhgAIhUI</sync-token></multistatus>";
static const char principal[] =
    "<?xml version=\"1.0\"?><A:multistatus xmlns:A=\"DAV:\"><A:response><A:href>/</A:href><A:propstat><A:prop>"
    "<A:current-user-principal><A:href>/123456/principal/</A:href></A:current-user-principal></A:prop>"
    "<A:status>HTTP/1.1 200 OK</A:status></A:propstat></A:response></A:multistatus>";
static const char home[] =
    "<multistatus xmlns=\"DAV:\"><response><href>/123456/principal/</href><propstat><prop><calendar-home-set "
    "xmlns=\"urn:ietf:params:xml:ns:caldav\"><href xmlns=\"DAV:\">https://p42-caldav.icloud.com:443/123456/calendars/</href>"
    "</calendar-home-set></prop><status>HTTP/1.1 200 OK</status></propstat></response></multistatus>";

static void t_dav(void)
{
    struct dav_ms m;
    CHECK(dav_multistatus(&m, nextcloud, sizeof nextcloud - 1) == 0 && m.n == 4, "Nextcloud's calendar home: four answers");
    if (m.n == 4) {
        struct dav_item *p = &m.it[1], *b = &m.it[2], *t = &m.it[3];
        CHECK(!strcmp(p->href, "/remote.php/dav/calendars/alice/personal/") && (p->flags & DI_CALENDAR) && (p->flags & DI_VEVENT) &&
              (p->flags & DI_WRITE) && !strcmp(p->name, "Personal & family") && !strcmp(p->color, "#0082c9") &&
              !strcmp(p->token, "http://sabre.io/ns/sync/42") && !strcmp(p->ctag, "http://sabre.io/ns/sync/42"),
              "a calendar: href, kind, components, write, name with an entity, colour, token, ctag");
        CHECK((b->flags & DI_PRIVS) && !(b->flags & DI_WRITE) && !b->ctag[0], "the birthdays: read only; a 404 propstat ignored");
        CHECK((t->flags & DI_COMPSET) && !(t->flags & DI_VEVENT), "tasks: no VEVENT");
        CHECK(!(m.it[0].flags & DI_CALENDAR) && (m.it[0].flags & DI_COLL), "the home itself: a collection, not a calendar");
    }
    dav_ms_free(&m);
    CHECK(dav_multistatus(&m, icloud, sizeof icloud - 1) == 0 && m.n == 2 && !strcmp(m.token, "HwoQEgwAAAAAAAAAAAAAAAAYAhgAIhUI"),
          "iCloud's default namespaces, a sync-collection's token");
    if (m.n == 2) {
        CHECK(!strcmp(m.it[0].etag, "\"mbfh2e1s\"") && m.it[0].data && strstr(m.it[0].data, "SUMMARY:x < y & z\r\n") &&
              m.it[0].status == 200, "CDATA calendar-data, the ETag with its quotes");
        CHECK(m.it[1].status == 404 && !m.it[1].data, "a removed one: 404");
    }
    dav_ms_free(&m);
    CHECK(dav_multistatus(&m, principal, sizeof principal - 1) == 0 && m.n == 1 && m.it[0].principal &&
          !strcmp(m.it[0].principal, "/123456/principal/"), "a principal (prefix A:)");
    dav_ms_free(&m);
    CHECK(dav_multistatus(&m, home, sizeof home - 1) == 0 && m.n == 1 && m.it[0].home &&
          !strcmp(m.it[0].home, "https://p42-caldav.icloud.com:443/123456/calendars/"), "a calendar home on another host");
    dav_ms_free(&m);
    /* hostile */
    char deep[2000];
    int k = 0;
    for (int i = 0; i < 100; i++) k += sprintf(deep + k, "<a>");
    CHECK(dav_multistatus(&m, deep, (u32)k) == -1, "too deep: refused");
    CHECK(dav_multistatus(&m, "<d:multistatus xmlns:d=\"DAV:\"><d:response>", 41) == -1, "unclosed: refused");
    CHECK(dav_multistatus(&m, "<a></b>", 7) == -1, "a wrong end tag: refused");
    CHECK(dav_multistatus(&m, "", 0) == -1, "empty: refused");
    int bad = 0;
    for (u32 cut = 0; cut < sizeof nextcloud - 1; cut++) {
        if (dav_multistatus(&m, nextcloud, cut) == 0) dav_ms_free(&m), bad += cut + 20 < sizeof nextcloud - 1;
    }
    CHECK(!bad, "cut at every byte: never read whole before its end (%d)", bad);
    /* requests */
    struct http_url u;
    http_url_parse(&u, "https://cloud.example.org/remote.php/dav/");
    char b[600], au[200];
    dav_basic(au, sizeof au, "alice", "s3cret:x");
    int n = dav_request(b, sizeof b, "PROPFIND", &u, au, "Depth: 1\r\n", "application/xml; charset=utf-8", 120);
    CHECK(n > 0 && !strcmp(b, "PROPFIND /remote.php/dav/ HTTP/1.1\r\nHost: cloud.example.org\r\nUser-Agent: calsync/" CAL_VERSION
                           " (Zenix)\r\nAuthorization: Basic YWxpY2U6czNjcmV0Ong=\r\nDepth: 1\r\nContent-Type: application/xml; "
                           "charset=utf-8\r\nContent-Length: 120\r\n\r\n"), "a request's head:\n%s", b);
    http_url_parse(&u, "http://10.0.2.2:8080/x");
    n = dav_request(b, sizeof b, "GET", &u, 0, 0, 0, 0);
    CHECK(n > 0 && !strcmp(b, "GET /x HTTP/1.1\r\nHost: 10.0.2.2:8080\r\nUser-Agent: calsync/" CAL_VERSION " (Zenix)\r\n\r\n"),
          "a GET without a body, a port");
    struct cbuf q;
    cb_init(&q);
    char *hr[2] = { "/c/a&b.ics", "/c/<x>.ics" };
    dav_body_multiget(&q, hr, 2);
    CHECK(q.p && strstr(q.p, "<d:href>/c/a&amp;b.ics</d:href><d:href>/c/&lt;x&gt;.ics</d:href>"), "multiget hrefs escaped");
    cb_free(&q);
    dav_body_query(&q, ut(2025, 12, 16, 13, 0));
    CHECK(q.p && strstr(q.p, "<c:time-range start=\"20251216T000000Z\"/>"), "calendar-query's time-range");
    cb_free(&q);
    /* hrefs */
    struct http_url base, r;
    http_url_parse(&base, "https://cloud.example.org/dav/cal/alice/personal/");
    CHECK(dav_resolve(&r, &base, "/dav/cal/alice/personal/x.ics", DR_UNDER) == 0 && !strcmp(r.path, "/dav/cal/alice/personal/x.ics"),
          "an href under the calendar");
    CHECK(dav_resolve(&r, &base, "x%40y.ics", DR_UNDER) == 0 && !strcmp(r.path, "/dav/cal/alice/personal/x%40y.ics"), "a relative one");
    CHECK(dav_resolve(&r, &base, "/dav/cal/alice/other/x.ics", DR_UNDER) == -1, "another calendar's: refused");
    CHECK(dav_resolve(&r, &base, "/dav/cal/alice/personal/../../../x.ics", DR_UNDER) == -1, "dot segments out: refused");
    CHECK(dav_resolve(&r, &base, "https://evil.example/dav/cal/alice/personal/x.ics", DR_UNDER) == -1, "another host: refused");
    CHECK(dav_resolve(&r, &base, "http://cloud.example.org/x", DR_ANY) == -1, "https to http: refused");
    CHECK(dav_resolve(&r, &base, "https://p42-caldav.icloud.com/1/calendars/", DR_ANY) == 0 && !strcmp(r.host, "p42-caldav.icloud.com"),
          "discovery may change host");
    char h1[200], h2[200];
    dav_hnorm(h1, sizeof h1, "/c/abc%40zenix.ics");
    dav_hnorm(h2, sizeof h2, "https://h.example/c/abc@zenix.ics");
    CHECK(!strcmp(h1, h2) && !strcmp(h1, "/c/abc@zenix.ics"), "hrefs compared: %%40 and @, a full URL and a path");
    dav_hnorm(h1, sizeof h1, "/c/a%2fb%20c.ics");
    CHECK(!strcmp(h1, "/c/a%2Fb%20c.ics"), "other escapes kept, upper case (%s)", h1);
}

static void t_cfg(void)
{
    struct cal_cfg c;
    char err[120];
    char *t = strdup("# x\npast 30\naccount cloud\n    url https://cloud.example.org/\n    user alice\n\nsubscription hol\n"
                     "  url webcal://example.org/h.ics\n  name Public holidays\naccount icloud\n url https://caldav.icloud.com/\n"
                     " user a@icloud.com\n passcmd cat ~/.p\n");
    CHECK(cal_cfg_parse(&c, t, err, sizeof err) == 0 && c.n == 3 && c.past == 30 && !strcmp(c.a[0].user, "alice") && c.a[1].sub &&
          !strcmp(c.a[1].title, "Public holidays") && !strcmp(c.a[2].passcmd, "cat ~/.p"), "the accounts file read");
    cal_cfg_free(&c);
    t = strdup("account bad/name\n url x\n");
    CHECK(cal_cfg_parse(&c, t, err, sizeof err) == -1, "a bad name refused (%s)", err);
    cal_cfg_free(&c);
    t = strdup("account a\n user x\n");
    CHECK(cal_cfg_parse(&c, t, err, sizeof err) == -1, "no url refused");
    cal_cfg_free(&c);
    const char *old = "# mine\npast 30\naccount cloud\n    url https://a/\n    user u\nsubscription hol\n    url https://h/\n# end\n";
    const char *ls[2] = { "url https://b/", "user v" };
    char *n = cal_cfg_set(old, "cloud", 0, ls, 2);
    CHECK(n && !strcmp(n, "# mine\npast 30\naccount cloud\n    url https://b/\n    user v\nsubscription hol\n    url https://h/\n# end\n"),
          "a block replaced in place:\n%s", n ? n : "");
    free(n);
    n = cal_cfg_set(old, "hol", 1, 0, 0);
    CHECK(n && !strcmp(n, "# mine\npast 30\naccount cloud\n    url https://a/\n    user u\n"), "a block removed (to the end):\n%s", n ? n : "");
    free(n);
    n = cal_cfg_set(0, "new", 0, ls, 1);
    CHECK(n && !strcmp(n, "account new\n    url https://b/\n"), "a block added to nothing");
    free(n);
}

/* ---------------------------------------------------------------- fuzz */
static unsigned rs = 12345;
static unsigned rnd(void) { rs = rs * 1103515245u + 12345u; return rs >> 8; }
static void noop(void *u, const char *uid, const char *t, u32 n) { (void)u; (void)uid; (void)t; (void)n; }
static void fuzz(int rounds)
{
    const char *fx[] = { other, nextcloud, icloud, principal, home };
    u32 fl[] = { sizeof other - 1, sizeof nextcloud - 1, sizeof icloud - 1, sizeof principal - 1, sizeof home - 1 };
    struct zc_rule sto;
    zc_zone(&sto, "Europe/Stockholm");
    for (int r = 0; r < rounds; r++) {
        int f = (int)(rnd() % 5);
        u32 n = fl[f];
        char *b = malloc(n + 64);
        memcpy(b, fx[f], n);
        int k = 1 + (int)(rnd() % 8);
        for (int i = 0; i < k; i++) {
            u32 at = rnd() % (n ? n : 1);
            switch (rnd() % 4) {
            case 0: b[at] = (char)rnd(); break;
            case 1: n = at; break;
            case 2: if (n + 8 < fl[f] + 64) { memmove(b + at + 8, b + at, n - at); n += 8; } break;
            case 3: b[at] = "<>&;:\r\n\"'/ "[rnd() % 11]; break;
            }
        }
        char *e = malloc(n ? n : 1);    /* (exactly n bytes: ASan sees a read past the end) */
        memcpy(e, b, n);
        free(b);
        struct dav_ms m;
        if (dav_multistatus(&m, e, n) == 0) dav_ms_free(&m);
        struct cal_ev ev;
        ical_read(&ev, e, n);
        struct cal_edit ed = { 0 };
        ed.what = CE_SUMMARY | CE_TIME | CE_EXDATE;
        ed.summary = "x";
        ed.tzname = "Europe/Stockholm";
        ed.tz = &sto;
        ed.sday = ed.eday = 20000;
        u32 on;
        char *o = ical_edit(e, n, 0, &ed, &on);
        if (o) {
            struct ics_store s;
            ics_init(&s);
            ics_parse(&s, o, on);
            ics_free(&s);
        }
        free(o);
        ical_split(e, n, noop, 0);
        struct ical_join j;
        ical_join_init(&j);
        ical_join_add(&j, e, n);
        free(ical_join_end(&j, &on));
        free(e);
    }
}

int main(void)
{
    clock_t t0 = clock();
    t_new();
    t_edit();
    t_split_join();
    t_dav();
    t_cfg();
    int fz = getenv("CAL_FUZZ") ? atoi(getenv("CAL_FUZZ")) : 20000;
    if (fails == 0) printf("PASS %d of %d checks (events written and read back, edits, EXDATE, split, join, XML, requests, hrefs, accounts)\n", checks, checks);
    else printf("FAIL %d of %d checks\n", fails, checks);
    fuzz(fz);
    printf("PASS the fuzz step: %d mutated files through the XML reader, ical_read, ical_edit, split and join\n", fz);
    printf("cal-core-test: %.1f s\n", (double)(clock() - t0) / CLOCKS_PER_SEC);
    return fails != 0;
}
