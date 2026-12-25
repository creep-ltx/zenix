/* SPDX-License-Identifier: GPL-2.0-only */
/* tzset (DESIGN D128, docs/d128-local-time.md 2), instead of picolibc's: the zone is the one every Zenix program shows
 * (user/ztz.c: TZ, the user's settings, /etc/zenith, /etc/clock; names too), put into picolibc's fields, which its
 * localtime, mktime and strftime read. They call it every time: a look costs nothing until ztz_gen says it changed. */
#define _DEFAULT_SOURCE
#include <time.h>
#include <string.h>
#include <sys/_tz_structs.h>
#include <zenix.h>
#include "ztz.h"

int __tzcalc_limits(int year);
void _tzset_unlocked(void);

static void rule(__tzrule_type *r, const struct zc_when *w, long offset)
{
    r->ch = "MJD"[w->kind];
    r->m = w->m;
    r->n = w->w;
    r->d = w->kind ? w->n : w->d;
    r->s = (int)w->time;
    r->offset = -offset;                /* (picolibc's way: seconds west) */
}
void _tzset_unlocked(void)
{
    static unsigned int gen;
    static char none[8];                /* a zone's hour without a name ("+0630") */
    unsigned int g = ztz_gen();
    if (g == gen)
        return;
    gen = g;
    const struct zc_rule *z = &ztz_now()->tz;
    __tzinfo_type *tz = __gettzinfo();
    rule(&tz->__tzrule[0], &z->on, z->std);     /* [0]: summer's start, and the offset before it */
    rule(&tz->__tzrule[1], &z->off, z->has_dst ? z->dst : z->std);
    strcpy(none, zlzone(0));
    tzname[0] = z->sname[0] ? (char *)z->sname : none;
    tzname[1] = z->has_dst ? (char *)z->dname : tzname[0];
    _timezone = -z->std;
    _daylight = z->has_dst;
    __tzcalc_limits(tz->__tzyear);
}
void tzset(void) { _tzset_unlocked(); }
