/* SPDX-License-Identifier: GPL-2.0-only */
/* The calendar's core (DESIGN D80, docs/d80-calendar.md 3): no system calls, built on the PC for tools/cal-host-test.sh.
 *   ical.c  one event's editable fields read; an event file's text changed in place or made new; an EXDATE added;
 *           a VTIMEZONE written from a zone's rule; a file of many events split by UID (import) and files joined
 *           (export); line folding, TEXT escapes, UIDs and file names
 *   dav.c   a small XML reader, CalDAV's request bodies and the multistatus answer, hrefs, Basic authorisation, the
 *           accounts file
 *   sync.c  one account's or subscription's sync over the program's hooks (struct cal_io): HTTP and the files
 * Shared by zenith-calendar (ical.c) and calsync (all three); everything from a server or a file is untrusted. */
#pragma once
#ifdef CAL_HOST
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned int u32;
#else
#include "../../user/libz.h"
#endif
#include "../../display/zenith/zclock.h"
#include "../../display/zenith/ics.h"
#include "../http/http.h"

#define CAL_VERSION "0.1b1"
#define CAL_EVMAX   (512u << 10)        /* an event's file (the readers' limit, D73 6.5) */
#define CAL_MSMAX   (4u << 20)          /* a multistatus answer */
#define CAL_NAMEMAX 23                  /* an account's or subscription's name */

/* ---------------------------------------------------------------- a growing text (ical.c) */
struct cbuf { char *p; u32 n, cap; int nomem; };
void cb_init(struct cbuf *b);
void cb_free(struct cbuf *b);
void cb_put(struct cbuf *b, const char *s, u32 n);
void cb_puts(struct cbuf *b, const char *s);
void cb_printf(struct cbuf *b, const char *fmt, ...);

/* ---------------------------------------------------------------- one event (ical.c) */
struct cal_ev {
    char uid[200];
    char summary[256], location[256], notes[1024];      /* TEXT unescaped (UTF-8, line breaks as '\n') */
    int summary_cut, location_cut, notes_cut;   /* the event's is longer than what is here */
    char rrule[200];                    /* the master's RRULE as written ("" none) */
    int freq;                           /* ICS_NONE .. ICS_YEARLY (its FREQ) */
    int custom;                         /* the RRULE says more than FREQ (kept unless the repeat is changed) */
};
/* the first VEVENT without RECURRENCE-ID -> 0, -1 none */
int ical_read(struct cal_ev *e, const char *text, u32 len);

#define CE_SUMMARY  1
#define CE_LOCATION 2
#define CE_NOTES    4
#define CE_TIME     8                   /* DTSTART, DTEND, DURATION written again */
#define CE_RRULE    16
#define CE_EXDATE   32                  /* an EXDATE added (exday, exsec: the event's own zone and DTSTART's form) */
struct cal_edit {
    unsigned what;                      /* CE_*: what is written again */
    const char *summary, *location, *notes;
    int allday;
    long sday, ssec, eday, esec;        /* wall times in the zone: timed: days and seconds; all day: the first and the
                                         * last day (inclusive; DTEND is written as the day after) */
    int freq;                           /* ICS_NONE .. ICS_YEARLY */
    const char *tzname;                 /* the clock's zone as its setting says ("UTC", a name, a POSIX rule) */
    const struct zc_rule *tz;
    zc_t now;                           /* DTSTAMP, LAST-MODIFIED (UTC seconds) */
    long exday, exsec;                  /* CE_EXDATE */
};
/* text (len bytes; 0: a new event of uid) changed by ed -> the new text (malloc'd, NUL-ended; *outlen), 0: out of
 * memory or not an event */
char *ical_edit(const char *text, u32 len, const char *uid, const struct cal_edit *ed, u32 *outlen);
/* a VTIMEZONE of the rule z named tzid into b */
void ical_vtimezone(struct cbuf *b, const char *tzid, const struct zc_rule *z);
/* the TZID written for the clock's zone setting (a name as it is; a POSIX rule "Zenix-HASH"; "" UTC) */
void ical_tzid(char *out, int cap, const char *tzname, const struct zc_rule *z);
/* a UID from 16 random bytes ("HEX@zenix"), and a file name for a UID ("UID.ics", odd ones by their hash) */
void ical_uid(char *out, const unsigned char rnd[16]);
void ical_fname(char *out, int cap, const char *uid);
/* import: each VEVENT group of one UID (a series with its overrides) as its own VCALENDAR with the file's
 * VTIMEZONEs -> fn(u, uid, text, n) for each; the groups' count, -1 not an iCalendar file */
int ical_split(const char *text, u32 len, void (*fn)(void *u, const char *uid, const char *t, u32 n), void *u);
/* export: the VEVENTs of many files in one VCALENDAR, each VTIMEZONE (by TZID) once */
struct ical_join { struct cbuf tz, ev; char (*seen)[64]; int nseen; int nev; };
void ical_join_init(struct ical_join *j);
int ical_join_add(struct ical_join *j, const char *text, u32 len);     /* -> the VEVENTs added */
char *ical_join_end(struct ical_join *j, u32 *len);                   /* the file (malloc'd); j freed */
/* TEXT escaping (\\ \; \, \n) into b */
void ical_text(struct cbuf *b, const char *s);
/* a content line folded at 75 bytes (never inside a UTF-8 character) with its CRLF */
void ical_line(struct cbuf *b, const char *line, u32 n);

/* ---------------------------------------------------------------- XML and CalDAV (dav.c) */
enum { NS_OTHER, NS_DAV, NS_CALDAV, NS_APPLE, NS_CS };
#define DI_CALENDAR 1                   /* resourcetype holds calendar */
#define DI_VEVENT   2                   /* supported-calendar-component-set names VEVENT */
#define DI_COMPSET  4                   /* (a component set was given) */
#define DI_WRITE    8                   /* current-user-privilege-set grants write, write-content or all */
#define DI_PRIVS    16                  /* (a privilege set was given) */
#define DI_COLL     32                  /* resourcetype holds collection */
#define DI_BIG      64                  /* calendar-data longer than CAL_EVMAX (left out) */
struct dav_item {
    char *href;                         /* as the server wrote it (entities resolved) */
    int status;                         /* the response's own status (sync-collection's 404), else 200 */
    unsigned flags;
    char etag[96], ctag[96], color[16];
    char *token;                        /* sync-token */
    char *name;                         /* displayname */
    char *data;                         /* calendar-data */
    u32 dlen;
    char *principal, *home;             /* the hrefs in current-user-principal and calendar-home-set */
};
struct dav_ms {
    struct dav_item *it;
    int n, cap;
    char token[256];                    /* sync-collection's new sync-token */
    int full;                           /* answers left out (more than DAV_NMAX) */
};
#define DAV_NMAX 4000
/* a 207 body -> 0, -1 not a multistatus (or bad XML) */
int dav_multistatus(struct dav_ms *m, const char *body, u32 len);
void dav_ms_free(struct dav_ms *m);
/* the XML reader: start(u, ns, name, depth), text(u, s, n) (each piece of character data), end(u, ns, name, depth) ->
 * 0, -1 bad or too deep (64 levels) */
struct xml_cb {
    void *u;
    void (*attr)(void *u, const char *name, const char *value);   /* an element's attributes, before its start */
    void (*start)(void *u, int ns, const char *name, int depth);
    void (*text)(void *u, const char *s, u32 n);
    void (*end)(void *u, int ns, const char *name, int depth);
};
int xml_parse(const char *s, u32 len, const struct xml_cb *cb);

/* request bodies (static text or into b) */
extern const char dav_body_principal[], dav_body_home[], dav_body_calendars[], dav_body_etags[];
void dav_body_query(struct cbuf *b, zc_t from);     /* calendar-query: VEVENTs from `from` on, getetag */
void dav_body_sync(struct cbuf *b, const char *token);
void dav_body_multiget(struct cbuf *b, char *const *hrefs, int n);
/* "METHOD PATH HTTP/1.1" and the headers (Host, User-Agent, Authorization: Basic when auth, the extra lines,
 * Content-Type and Content-Length when there is a body) into buf -> its length, -1 when it does not fit */
int dav_request(char *buf, u32 cap, const char *method, const struct http_url *u, const char *auth, const char *extra,
                const char *ctype, u32 blen);
/* "Basic BASE64(user:password)" into out (cap bytes) -> 0, -1 too long */
int dav_basic(char *out, int cap, const char *user, const char *pw);
/* an href resolved against base into u (a full URL, a path, a relative reference); mode DR_ANY: any host but never
 * from https to http; DR_HOST: base's scheme, host and port; DR_UNDER: those and under base's path -> 0, -1 */
#define DR_ANY   0
#define DR_HOST  1
#define DR_UNDER 2
int dav_resolve(struct http_url *u, const struct http_url *base, const char *href, int mode);
/* an href's comparable form (%XX of unreserved characters and '@' decoded, other hex upper case) */
void dav_hnorm(char *out, int cap, const char *href);
/* a URL's text ("https://host[:port]/path") */
void dav_urltext(char *out, int cap, const struct http_url *u);
#ifdef CAL_HOST
int zb64enc(const void *in, unsigned n, char *out);         /* base64, 0-ended: 4 * ((n + 2) / 3) + 1 bytes (user/zenc.c) */
#endif

/* the accounts file (docs/d80-calendar.md 4.3) */
struct cal_acct {
    char name[CAL_NAMEMAX + 1];
    int sub;                            /* a subscription */
    char *url, *user, *passcmd, *title; /* title: a subscription's `name` */
    int insecure;
};
struct cal_cfg {
    int past;                           /* days */
    struct cal_acct *a;
    int n;
    char *text;                         /* (the file's text the strings point into) */
};
/* text (malloc'd: kept by c) -> 0, -1 with err */
int cal_cfg_parse(struct cal_cfg *c, char *text, char *err, int errn);
void cal_cfg_free(struct cal_cfg *c);
int cal_name_ok(const char *s);
/* every folder of path made that is missing ("mkdir -p"), through mk (0 or < 0: an existing one is fine) -> 0, -1 */
int cal_mkdirs(const char *path, int (*mk)(const char *p));
/* the file's text with the block of `name` replaced by the lines given (0: removed), other lines kept -> malloc'd */
char *cal_cfg_set(const char *old, const char *name, int sub, const char *const *lines, int n);

/* ---------------------------------------------------------------- the sync (sync.c) */
struct cal_http {
    const char *method;
    const char *extra;                  /* more header lines ("Depth: 1\r\n") */
    const char *ctype;                  /* the body's Content-Type */
    const char *body;
    u32 blen;
    u32 limit;                          /* the most body bytes taken */
    /* the answer */
    int status;
    char etag[96], ctype_in[64], lastmod[64];
    char location[HTTP_HOSTMAX + HTTP_PATHMAX + 16];
    char *rbody;                        /* malloc'd by the hook (0: none) */
    u32 rlen;
    int cut;                            /* the body was longer than limit */
};
struct cal_io {
    void *u;
    /* one exchange with the server at url (Authorization from auth when not 0) -> 0 an answer (x->status), < 0 errno */
    int (*http)(void *u, const struct http_url *url, const char *auth, struct cal_http *x);
    char *(*load)(void *u, const char *path, u32 max, u32 *len);      /* 0: missing or unreadable */
    int (*save)(void *u, const char *path, const char *data, u32 n);  /* written whole (a .new renamed) -> 0, < 0 */
    int (*remove)(void *u, const char *path);
    int (*stat)(void *u, const char *path, u32 *mtime, u32 *size, int *dir);   /* 0, < 0 missing */
    int (*mkdir)(void *u, const char *path);
    /* each name in dir (not . and ..) -> fn(a, name, isdir); 0, < 0 */
    int (*list)(void *u, const char *dir, void (*fn)(void *a, const char *name, int isdir), void *a);
    void (*say)(void *u, int level, const char *text);    /* level 0 the result, 1 progress, 2 -v */
    int (*stop)(void *u);               /* 1: cancelled (checked between requests) */
    zc_t (*now)(void *u);
};
struct cal_res {
    int in, out, gone, conflicts, failed;
    int auth;                           /* the server refused the password (401) */
    char err[320];
};
/* one account (a->sub 0) or subscription: store the store's folder; pw the password (0: none) -> 0, -1 (r->err) */
int cal_sync(const struct cal_io *io, const char *store, const struct cal_cfg *c, const struct cal_acct *a,
             const char *pw, const char *only, struct cal_res *r);
