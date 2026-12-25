/* SPDX-License-Identifier: GPL-2.0-only */
/* The wall clock behind SYS_time and SYS_settime (audit 2026-10-26 F8). The time is the seconds since 1970 (UTC) at
 * boot (`base`, set by the battery clock at boot or by SYS_settime) plus the whole seconds since boot (`secs`), which
 * the 100 Hz tick counts itself: every 100th tick adds one. The old form, base + ticks / 100, jumped back 497 days
 * when the 32-bit tick count wrapped (after 497 days of uptime); `secs` wraps only after 136 years.
 * The time is unsigned (u32): seconds since 1970 up to 2106. SYS_time hands back these 32 bits unchanged, as it always
 * did; a caller reads them as an unsigned number (libz's sys_time is u32), so 2038 is no limit.
 * Plain inline arithmetic, no system calls: tools/clock-host-test.c runs the same code across the wraps. */
#ifndef ZENIX_CLOCK_H
#define ZENIX_CLOCK_H

struct wclock {
    u32 base;                   /* seconds since 1970 at boot (whatever secs counted is taken off when set) */
    volatile u32 secs;          /* whole seconds since boot */
    volatile u8 sub;            /* ticks into the current second, 0-99 */
    u8 trust;                   /* CLOCK_RTC, CLOCK_NET (kernel.h): who set the time this boot; SYS_ticks 2 */
    /* audit 2026-12-24 DRV-10: the tick is not exactly 1/100 s (PAL: 7,094 E-clock counts of 709,379 a second:
     * 99.997 Hz), and a clock that called 100 ticks a second lost 2.5 s a day. With period set, a second is hz
     * E-clock counts, counted a tick's period at a time: exact for ever; most seconds have 100 ticks, one in about 340
     * has 99 (PAL) or 101 (NTSC). period 0: 100 ticks a second, as before (the host test's clocks) */
    u32 acc, period, hz;
};

#define WCLOCK_HZ 100           /* the tick's rate (main.c's CIA-A timer A) */

/* the tick (interrupt): one hundredth of a second */
static inline void wclock_tick(struct wclock *c)
{
    if (c->period) {
        c->acc += c->period;
        if (c->acc >= c->hz) {
            c->acc -= c->hz;
            c->sub = 0;
            c->secs++;
        } else
            c->sub++;
        return;
    }
    if (++c->sub >= WCLOCK_HZ) {
        c->sub = 0;
        c->secs++;
    }
}

/* seconds since 1970, unsigned */
static inline u32 wclock_now(const struct wclock *c)
{
    return c->base + c->secs;
}

/* D96: microseconds into the current tick from d, the E-clock counts since it (hz the E-clock's rate): at most one
 * tick's worth (a reading while the next tick waits for its interrupt stays below it, so the time never goes back),
 * d * 2^16 * 10^6 / hz with the scale for PAL or NTSC (no divide; the 68020's 32-bit multiply; masked after the shift,
 * as Emu68 wants) */
static inline u32 wclock_us_in_tick(u32 d, u32 hz)
{
    if (d > 7159)                       /* (an NTSC tick's E-clock counts: no overflow below) */
        d = 7159;
    u32 us = ((d * (hz > 712644u ? 91542u : 92385u)) >> 16) & 0xFFFFu;
    return us < 1000000u / WCLOCK_HZ ? us : 1000000u / WCLOCK_HZ - 1;
}

/* set the time to t (seconds since 1970): call with the tick masked, so secs does not move in between */
static inline void wclock_set(struct wclock *c, u32 t)
{
    c->base = t - c->secs;
}

#endif
