/* SPDX-License-Identifier: GPL-2.0-only */
/* tools/write-view-test.c: what zenith-write's window takes from libz and the kernel beyond tools/host/ztools/libz.h,
 * from the PC's C library (put before every file of that build) */
#pragma once
#include "libz.h"
#include <stdarg.h>
#include <time.h>
#include <stdint.h>
static inline void zopt(int argc, char **argv, const char *usage) { (void)argc; (void)argv; (void)usage; }
static inline void zusage(const char *usage) { fputs(usage, stderr); exit(2); }
static inline void zbadopt(const char *o, const char *usage) { fprintf(stderr, "unknown option %s\n%s", o, usage); exit(2); }
static inline u32 wv_host_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u32)(t.tv_sec * 1000 + t.tv_nsec / 1000000); }
static inline u32 sys_hrtime(void) { return wv_host_ms() * 709u; }
extern u32 wv_later;                    /* (the test's "wait": ticks the clock is ahead) */
static inline u32 sys_ticks(void) { return wv_host_ms() / 10u + wv_later; }
static inline u32 sys_time(void) { return 1798000000u + wv_later / 100u; }
static inline int sys_getpid(void) { const char *e = getenv("WV_PID"); return e ? atoi(e) : 4242; }
/* another zenith-write that runs, WV_LIVE its number */
struct uproc { u32 pid, ppid, state, mem; char name[16]; };
static inline int sys_procinfo(u32 i, struct uproc *p)
{
    const char *e = getenv("WV_LIVE");
    if (!e || i > 1) return -1;
    memset(p, 0, sizeof *p);
    p->pid = (u32)atoi(e); p->state = 2; strcpy(p->name, "zenith-write");
    return 0;
}
struct zdt { int year, mon, day, hour, min, sec, wday, yday; };
static inline void zldate(u32 t, struct zdt *d)
{
    time_t tt = t;
    struct tm *g = gmtime(&tt);
    d->year = g->tm_year + 1900; d->mon = g->tm_mon + 1; d->day = g->tm_mday; d->hour = g->tm_hour; d->min = g->tm_min; d->sec = g->tm_sec; d->wday = g->tm_wday; d->yday = g->tm_yday;
}
#define GQ_LSHIFT 0x0001
#define GQ_RSHIFT 0x0002
#define GQ_CTRL 0x0008
#define GQ_LAMIGA 0x0040
#define GQ_RAMIGA 0x0080
#define GQ_LBUTTON 0x4000
