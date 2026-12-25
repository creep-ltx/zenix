/* SPDX-License-Identifier: GPL-2.0-only */
/* Host test of the wall clock (kernel/clock.h, audit 2026-10-26 F8): the same inline code the kernel's tick and
 * SYS_time/SYS_settime run. The tick count (a 32-bit number, 100 a second) wraps after 497 days; the time must go on
 * across that wrap without a jump, and times past 2038 (above 2^31) must come back as the unsigned number they are.
 * The old form, base + ticks / 100, is run beside it as the reference that fails. Run by tools/clock-host-test.sh. */
#include <stdio.h>
#include <stdint.h>
typedef uint8_t u8;
typedef uint32_t u32;
typedef int32_t s32;
#include "../kernel/clock.h"
#include "../user/clockfile.h"
#include "../net/sntp/sntp.h"

static int fails;
static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        fails++;
}

/* a clock that has run `t` ticks since boot, as the kernel's tick leaves it */
static void run_to(struct wclock *c, volatile u32 *ticks, u32 t)
{
    c->secs = t / WCLOCK_HZ;            /* where the tick's own count stands after t ticks */
    c->sub = (u8)(t % WCLOCK_HZ);
    *ticks = t;
}

int main(void)
{
    struct wclock c = { 0, 0, 0 };
    volatile u32 ticks = 0;

    /* 1. counting from boot: 100 ticks make a second */
    for (int i = 0; i < 250; i++) { ticks++; wclock_tick(&c); }
    check(c.secs == 2 && c.sub == 50, "250 ticks: 2 seconds and 50 ticks");

    /* 2. across the tick count's wrap (497 days of uptime): no jump, one second per 100 ticks */
    const u32 set = 1800000000u;        /* 2027 */
    run_to(&c, &ticks, 0xFFFFFFFFu - 1000);
    wclock_set(&c, set);
    u32 old_base = set - ticks / 100;   /* the old SYS_settime */
    u32 prev = wclock_now(&c), jumps = 0, old_back = 0, old_prev = old_base + ticks / 100;
    for (int i = 0; i < 5000; i++) {
        ticks++;
        wclock_tick(&c);
        u32 now = wclock_now(&c), old = old_base + ticks / 100;
        if (now != prev && now != prev + 1)
            jumps++;
        if ((s32)(old - old_prev) < 0)
            old_back++;
        prev = now;
        old_prev = old;
    }
    check(ticks < 5000, "the tick count wrapped during the run");
    check(jumps == 0, "the time never jumps across the wrap");
    check(wclock_now(&c) == set + 50, "5,000 ticks after setting it the time is 50 s later (the seconds count on)");
    check(old_back == 1, "the old form (base + ticks / 100) jumps back once there (the bug this fixes)");
    check((u32)(old_prev - old_base) < 100, "... by 497 days");

    /* 3. after 2038: a time above 2^31 comes back unsigned, and setting it is exact */
    run_to(&c, &ticks, 12345);
    wclock_set(&c, 2208988800u);        /* 2040-01-01 */
    check(wclock_now(&c) == 2208988800u, "2040-01-01 (above 2^31) set and read back unchanged");
    s32 r = (s32)wclock_now(&c);        /* what SYS_time puts in d0 */
    check((u32)r == 2208988800u && (u32)r > 0x7FFFFFFFu, "SYS_time's 32 bits read unsigned are 2040");
    for (int i = 0; i < 100; i++) wclock_tick(&c);
    check(wclock_now(&c) == 2208988801u, "and it goes on from there");

    /* 4. the seconds count itself wraps only after 136 years */
    c.secs = 0xFFFFFFFFu; c.sub = 99; c.base = 5;
    wclock_tick(&c);
    check(c.secs == 0 && wclock_now(&c) == 5, "the seconds count wraps after 2^32 s (136 years), modulo arithmetic");

    /* 4b. audit 2026-12-24 DRV-10: with the tick's real length the clock is exact: PAL's tick is 7,094 E-clock counts
     * of 709,379 a second, so 709,379 ticks are exactly 7,094 s (calling 100 ticks a second made them 7,093.79: 2.5 s
     * a day slow); NTSC's 7,159 of 715,909. No second has fewer than 99 or more than 101 ticks */
    {
        struct wclock p = { 0, 0, 0, 0, 0, 7094, 709379 }, n = { 0, 0, 0, 0, 0, 7159, 715909 };
        int lo = 1000, hi = 0, len = 0;
        u32 s = 0;
        for (u32 i = 0; i < 709379u; i++) {
            wclock_tick(&p);
            len++;
            if (p.secs != s) { if (s) { if (len < lo) lo = len; if (len > hi) hi = len; } s = p.secs; len = 0; }
        }
        check(p.secs == 7094 && p.sub == 0 && p.acc == 0, "PAL: 709,379 ticks of 7,094 E-clock counts are exactly 7,094 seconds");
        check(lo == 99 && hi == 100, "PAL: every second has 99 or 100 ticks");
        for (u32 i = 0; i < 715909u; i++) wclock_tick(&n);
        check(n.secs == 7159 && n.acc == 0, "NTSC: 715,909 ticks of 7,159 counts are exactly 7,159 seconds");
    }

    /* 5. reboot's floor (user/clockfile.h, audit 2026-10-29 B2-2): a battery clock far ahead never raises it */
    const u32 fl = 1830000000u, day = 86400u;
    check(CLOCKFILE_RTC_AHEAD == SNTP_AHEAD, "reboot's bound is sntp's 400 days");
    check(clockfile_rises(1, 0, 1, fl, fl + 30 * day), "the battery clock 30 days past the floor raises it");
    check(!clockfile_rises(1, 0, 1, fl, 2954000000u), "a battery clock set to 2063 does not (the old reboot did)");
    check(clockfile_rises(1, 0, 1, fl, fl + 400 * day) && !clockfile_rises(1, 0, 1, fl, fl + 400 * day + 1),
          "400 days past the floor still raises it, a second more does not");
    check(clockfile_rises(0, 1, 1, fl, 2954000000u), "sntp's checked answer raises it however far");
    check(!clockfile_rises(1, 1, 1, fl, fl - 1) && !clockfile_rises(0, 1, 1, fl, fl), "the floor never falls");
    check(!clockfile_rises(0, 0, 1, fl, fl + day) && !clockfile_rises(0, 0, 0, 0, fl), "a hand-set time never raises it");
    check(clockfile_rises(1, 0, 0, 0, fl), "no file yet: the battery clock writes the first one");

    /* 6. D96: the second's microseconds (SYS_ticks 3): the ticks into the second times 10 ms and the E-clock since the
     * tick at the PAL or NTSC rate. Every E-clock count of a tick, for both rates, as the kernel's tick and a reader
     * see them: never back (also across a tick and a second), every step under 10 ms, a reading while the next tick's
     * interrupt waits (d past the tick's length, or wrapped) held under the tick's end */
    const u32 rates[2] = { 709379u, 715909u };
    for (int k = 0; k < 2; k++) {
        u32 hz = rates[k], per = (hz + 50) / 100, prev = 0, back = 0, big = 0, last = 0;
        int first = 1;
        for (u32 sub = 0; sub < 100; sub++)
            for (u32 d = 0; d < per + 40; d += 3) {
                u32 us = sub * 10000u + wclock_us_in_tick(d, hz);
                if (!first && us < prev) back++;
                if (!first && us - prev >= 10000u) big++;
                if (us > 999999u) back++;
                prev = us;
                first = 0;
                last = us;
            }
        char what[120];
        snprintf(what, sizeof what, "%s: the second's microseconds never go back and step under 10 ms (%u steps back, %u big)",
                 k ? "NTSC" : "PAL", (unsigned)back, (unsigned)big);
        check(!back && !big, what);
        snprintf(what, sizeof what, "%s: the second ends at 999,999 us or just under (%u)", k ? "NTSC" : "PAL",
                 (unsigned)last);
        check(last >= 999900u && last <= 999999u, what);
        u32 half = wclock_us_in_tick(per / 2, hz);
        snprintf(what, sizeof what, "%s: half a tick's E-clock is 5 ms (%u us)", k ? "NTSC" : "PAL", (unsigned)half);
        check(half >= 4990u && half <= 5010u, what);
        check(wclock_us_in_tick(0xFFFFFFF0u, hz) == 9999u, "a wrapped count (the tick's stamp just after the reading) stays in the tick");
    }

    printf("%s\n", fails ? "clock-host-test: FAILED" : "clock-host-test: ok");
    return fails != 0;
}
