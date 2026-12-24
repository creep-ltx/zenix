/* SPDX-License-Identifier: GPL-2.0-only */
/* hwclock [-r | -s | -w] [-v]: the battery clock (DESIGN D121, docs/d121-time.md 5.1; docs/man/hwclock.txt). Its
 * digits come and go through SYS_rtc (the kernel only moves them); their meaning is kernel/rtcdigits.h's, and the
 * machine's zone, daylight saving and what the battery clock keeps (local time by default: AmigaOS's way) are
 * /etc/clock's lines, read with the clock's own code (display/zenith/zclock.c).
 *   -r  what the battery clock says, and the time that is (the default)
 *   -s  init's step before the network: the boot's time, still the battery clock's, from local time into UTC
 *       (SYS_settime 2: once a boot, the clock's trust kept)
 *   -w  root: the system's time into the battery clock (in local time when it keeps local time) */
#include "libz.h"
#include "../kernel/rtcdigits.h"
#include "../display/zenith/zclock.h"

static int verbose;
static struct zc_cfg cfg;

/* the seconds t (the battery clock's own, or zlocal's: every time shown is local, D128) as a date */
static void civil(u32 t, char *out, u32 cap)
{
    struct zdt z;
    zdate(t, &z);
    snprintf(out, cap, "%d-%02d-%02d %02d:%02d:%02d", z.year, z.mon, z.day, z.hour, z.min, z.sec);
}
static const char *keeps(void) { return cfg.rtcutc ? "UTC" : "local time"; }

static int show(void)
{
    struct urtc u;
    unsigned long v;
    char a[32], b[32], c[32];
    int r = sys_rtc_read(&u);
    if (r < 0) {
        dprintf(2, "hwclock: %s\n", r == -ENODEV ? "no battery clock (none was found at boot)" :
                r == -ENOSYS ? "this kernel cannot read the battery clock" : zstrerror(r) ? zstrerror(r) : "cannot read it");
        return 1;
    }
    if (rtcd_decode(u.n, u.h24, u.pm, &v) < 0) {
        dprintf(2, "hwclock: the battery clock's digits are no time (not set?)\n");
        return 1;
    }
    u32 utc = cfg.rtcutc ? (u32)v : (u32)zc_toutc(&cfg.tz, (zc_t)v);
    civil((u32)v, a, sizeof a);
    u32 now = sys_time();
    civil(zlocal(utc), b, sizeof b);
    civil(zlocal(now), c, sizeof c);
    oprintf("hwclock: the battery clock (%s) says %s, %s (%s): %s %s; ", u.kind == RTCK_RP5C01 ? "RP5C01" : "MSM6242",
            a, keeps(), cfg.rtcutc ? "kept so" : cfg.tzname, b, zlzone(utc));
    oprintf("the system clock %s %s\n", c, zlzone(now));
    if (verbose) {
        int bits = sys_clockbits();
        oprintf("hwclock: %s hours; the boot's time %s\n", u.h24 ? "24" : "12",
                bits < 0 ? "unknown" : bits & CLOCK_NET ? "since set from the network" : bits & CLOCK_LOCAL ?
                "corrected from local time" : bits & CLOCK_RTC ? "the battery clock's as read" : "set by hand, or no clock");
    }
    return 0;
}

/* -s: the boot's time from local into UTC */
static int to_system(void)
{
    int bits = sys_clockbits();
    char a[32];
    if (bits < 0 || !(bits & CLOCK_RTC) || (bits & (CLOCK_NET | CLOCK_LOCAL))) {
        if (verbose)
            oprintf("hwclock: nothing to do (%s)\n", bits < 0 || !(bits & CLOCK_RTC) ? "the boot read no battery clock" :
                    bits & CLOCK_LOCAL ? "already corrected" : "the clock was set from the network");
        return 0;
    }
    u32 t = sys_time();
    zc_t u = cfg.rtcutc ? (zc_t)t : zc_toutc(&cfg.tz, (zc_t)t);
    if (u == (zc_t)t) {
        if (verbose)
            oprintf("hwclock: nothing to do (the battery clock keeps %s)\n", cfg.rtcutc ? "UTC" : "UTC's time: zone UTC");
        return 0;
    }
    int r = sys_settime_local((u32)u);
    if (r == -EALREADY) {
        oprintf("hwclock: the clock was set since the boot: left as it is\n");
        return 0;
    }
    if (r < 0) {
        dprintf(2, "hwclock: cannot set the clock: %s\n", zstrerror(r) ? zstrerror(r) : "refused");
        return 1;
    }
    civil(zlocal((u32)u), a, sizeof a);
    oprintf("hwclock: the battery clock keeps local time (%s): the clock set to %s %s\n", cfg.tzname, a, zlzone((u32)u));
    return 0;
}

/* -w: the system's time into the battery clock, at a second's edge */
static int to_battery(void)
{
    struct urtc u;
    char a[32];
    int r = sys_rtc_read(&u);
    if (r < 0) {
        dprintf(2, "hwclock: %s\n", r == -ENODEV ? "no battery clock (none was found at boot)" :
                zstrerror(r) ? zstrerror(r) : "cannot read it");
        return 1;
    }
    u32 t0 = sys_time(), t = t0;
    for (int i = 0; i < 120 && t == t0; i++) {      /* (the next second's start: at most 1.2 s) */
        sys_sleep(1);
        t = sys_time();
    }
    u32 l = cfg.rtcutc ? t : (u32)zc_tolocal(&cfg.tz, (zc_t)t);
    rtcd_encode(l, u.h24, u.pm, u.n[11] >= 10, u.n);
    if ((r = sys_rtc_write(&u)) < 0) {
        dprintf(2, "hwclock: cannot write the battery clock: %s\n",
                r == -EPERM ? "only root may" : zstrerror(r) ? zstrerror(r) : "refused");
        return 1;
    }
    civil(l, a, sizeof a);
    oprintf("hwclock: the battery clock set to %s (%s%s%s)\n", a, keeps(), cfg.rtcutc ? "" : ", ",
            cfg.rtcutc ? "" : cfg.tzname);
    return 0;
}

static const char USAGE[] = "usage: hwclock [-r | -s | -w] [-v]   (--show, --hctosys, --systohc)\n";
int main(int argc, char **argv)
{
    int c, mode = 'r';
    zopt(argc, argv, USAGE);
    for (int i = 1; i < argc; i++) {        /* (Linux's long names) */
        static char r[] = "-r", sv[] = "-s", w[] = "-w";
        if (!strcmp(argv[i], "--show")) argv[i] = r;
        else if (!strcmp(argv[i], "--hctosys")) argv[i] = sv;
        else if (!strcmp(argv[i], "--systohc")) argv[i] = w;
    }
    while ((c = zoptget(argc, argv, "rswv", USAGE)) != -1)
        if (c == 'v') verbose = 1;
        else mode = c;
    if (zoptnext < argc)
        zusage(USAGE);
    zc_cfg_default(&cfg);
    zc_cfg_file(&cfg, ZC_CLOCKFILE, 0);     /* (none: UTC, local: nothing moves) */
    if (mode == 's') return to_system();
    if (mode == 'w') return to_battery();
    return show();
}
