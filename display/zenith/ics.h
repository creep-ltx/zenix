/* SPDX-License-Identifier: GPL-2.0-only */
/* iCalendar (.ics) events for the calendar pop-up (docs/d73-zenith-clock.md 6.5): VEVENTs with their times, zones
 * (VTIMEZONE or the built-in list) and basic RRULEs, expanded day by day. No system calls: built on the PC for
 * tools/zclock-host-test.sh (and its fuzz step). */
#pragma once
#include "zclock.h"

#define ICS_NEX 6                       /* EXDATEs kept an event */
#define ICS_SUM 40                      /* a summary's bytes kept (cut on a whole UTF-8 character) */
#define ICS_NZONE 16                    /* VTIMEZONEs kept in all */
#define ICS_MAXEV 1000                  /* events in all */
#define ICS_STEPS 2000                  /* a rule's periods walked an expansion */
enum { ICS_NONE, ICS_DAILY, ICS_WEEKLY, ICS_MONTHLY, ICS_YEARLY };
#define ICS_FLOAT (-2)                  /* tz: floating (the clock's zone) */
#define ICS_UTC (-1)
struct ics_ev {
    long sday, ssec;                    /* the start in the event's own zone: its day, seconds (-1: all day) */
    long dur;                           /* timed: seconds; all day: days (at least 1) */
    long uday, usec;                    /* UNTIL in the event's zone (uday ZC_NODAY: none) */
    long ex[ICS_NEX];                   /* EXDATE days (the event's zone) */
    long rid;                           /* RECURRENCE-ID's day (ZC_NODAY: not an override) */
    unsigned uid;                       /* the UID's hash (overrides find their event by it) */
    unsigned short count, interval, months;    /* COUNT (0 none), INTERVAL, BYMONTH (bits 1-12) */
    unsigned char freq, wdmask, nex, wkst;     /* ICS_*; BYDAY's days (bit 0 Sunday); WKST */
    signed char ord, mday, tz;          /* BYDAY's ordinal (0 none); BYMONTHDAY (0 none); ICS_FLOAT, ICS_UTC, a zone */
    char sum[ICS_SUM];
    unsigned short src;                 /* (D80) the store's src while its file was parsed: the caller's file number */
};
struct ics_store {
    struct ics_ev *ev;                  /* (realloc'd as it grows, at most ICS_MAXEV) */
    int n, cap;
    struct zc_rule zone[ICS_NZONE];
    char zname[ICS_NZONE][40];
    int nzone;
    int full;                           /* events left out: ICS_MAXEV reached */
    unsigned short src;                 /* (D80) given to each event parsed (the caller sets it before ics_parse) */
};
void ics_init(struct ics_store *s);
void ics_free(struct ics_store *s);
/* one file's text (len bytes, any bytes): its events added -> how many, -1 not an iCalendar file (nothing added) */
int ics_parse(struct ics_store *s, const char *text, unsigned len);
void ics_done(struct ics_store *s);     /* after the last file: overrides take the place of their occurrences */

struct ics_occ {
    long start, end;                    /* seconds from the day's local midnight (start < 0: began before it; end past
                                         * 86400: goes on after it) */
    const char *sum;
    unsigned char allday;
};
/* the events on local day `day` (the clock's zone tz), all-day first, then by their start -> how many (at most max
 * kept in out; the count is all of them) */
int ics_day(const struct ics_store *s, const struct zc_rule *tz, long day, struct ics_occ *out, int max);
/* mark[i] = 1 for each of the n days from day0 with an event */
void ics_marks(const struct ics_store *s, const struct zc_rule *tz, long day0, int n, unsigned char *mark);

/* D80 (docs/d80-calendar.md 3): every occurrence touching the n local days from day0, for the calendar program's views */
struct ics_span {
    int ev;                             /* its event: s->ev[ev] */
    long eday;                          /* the occurrence's day in the event's own zone (an EXDATE's) */
    zc_t a, b;                          /* timed: local seconds (the clock's zone), b its end; all day: local days, b the
                                         * day after the last */
    unsigned char allday;
};
void ics_span(const struct ics_store *s, const struct zc_rule *tz, long day0, int n,
              void (*fn)(void *u, const struct ics_span *o), void *u);
/* the event's first occurrence (its DTSTART) placed as ics_span places one -> into *o */
void ics_first(const struct ics_store *s, const struct zc_rule *tz, int ev, struct ics_span *o);
