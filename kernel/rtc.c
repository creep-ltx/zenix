// SPDX-License-Identifier: GPL-2.0-only
/* Battery-backed clock at $DC0000: the Oki MSM6242 (A500/A600/A2000 add-ons, most A1200 trapdoor clocks) or the
 * Ricoh RP5C01 (A3000, A4000, some add-ons). Both have 16 four-bit registers, register n is the low nibble of the
 * byte at $DC0003 + 4n:
 *
 *     n:  0   1   2   3   4   5   6   7   8   9   10  11  12  13  14  15
 *   MSM:  s1  s10 m1  m10 h1  h10 d1  d10 mo1 mo10 y1 y10 wd  CD  CE  CF
 *   RP:   s1  s10 m1  m10 h1  h10 wd  d1  d10 mo1 mo10 y1 y10 MODE TEST RESET     (bank 0; bank 1 reg 10 bit 0 = 24 h)
 *
 * Without a clock this space mirrors the custom chips, so nothing is written, and the clock counts as present only
 * when its seconds are seen ticking. Same logic as the Fuzix Amiga port (verified in FS-UAE with both chip types).
 * Two year digits: 78-99 are 19xx, 00-77 are 20xx (FS-UAE's MSM6242 keeps years since 1900: taken mod 100). */
#include "kernel.h"
#include "hw.h"
#include "rtcdigits.h"

#define RTC(n)  (*(volatile u8 *)(0xDC0003UL + ((n) << 2)))
#define VHPOSR  (*(volatile u8 *)0xDFF006)
#define RTC_INTENAR (*(volatile u16 *)0xDC001C)       /* where a mirror of the custom chips would show INTENAR */

static u8 nib(u8 n) { return RTC(n) & 0x0F; }

KCOLD static void wait_lines(u16 n)                  /* a scan line is about 64 us (bounded: a beam that never moves ends it) */
{
    while (n--) { u8 c = VHPOSR; u32 k = 0; while (VHPOSR == c && ++k < 200000) ; }
}

KINIT static int date_ok(u8 d, u8 wd)         /* do the registers from d on hold a sane date? (day d, month d + 2) */
{
    u8 day = nib(d) + 10 * nib(d + 1), mon = nib(d + 2) + 10 * nib(d + 3);
    return day >= 1 && day <= 31 && mon >= 1 && mon <= 12 && nib(d + 4) <= 9 && nib(wd) <= 6;
}

/* On a machine without a clock $DC0000 can mirror the custom chips (hardware hand-off note, 2026-10-23, item C1): then
 * a write to a clock register would land in a chip register. Checked before anything is written, without writing
 * there: an audio channel's enable bit is set and cleared in the real INTENA (with the CPU's interrupts masked - kmain
 * runs at level 7 until the boot is done - and put back), and a mirror shows the same INTENAR at offset $1C both times.
 * A clock shows its register 7 there, which does not follow. */
KINIT static int custom_mirror(void)
{
    u16 was = INTENAR & 0x0400, same = 1;
    INTENA = INTF_SETCLR | 0x0400;
    if (RTC_INTENAR != INTENAR) same = 0;
    INTENA = 0x0400;
    if (RTC_INTENAR != INTENAR) same = 0;
    INTENA = was ? (INTF_SETCLR | 0x0400) : 0x0400;
    return same;
}

u8 rtc_ok;                              /* rtc_read found a ticking clock (D29: the session's seconds) */
static u8 rtc_kind;                     /* D121: the chip the boot found: 0 none, RTCK_MSM6242, RTCK_RP5C01 */

/* The MSM6242's hold: set, and BUSY waited for (within 190 us) */
KCOLD static void msm_hold(void)
{
    RTC(13) = 1;
    for (u8 i = 0; i < 8 && (nib(13) & 2); i++) { RTC(13) = 0; wait_lines(1); RTC(13) = 1; wait_lines(2); }
}

/* D121: the digits in rtcdigits.h's order, read or (wr) written, with the chip held (MSM6242) or its timer stopped
 * (RP5C01) so no rollover mixes old and new digits; *h24 and *pm the chip's hour form. Called with interrupts masked
 * at run time (zine.c reads the minutes and seconds), or at boot (all masked). */
KCOLD static void rtc_digits(u8 n[13], int wr, int *h24, u8 *pm)
{
    static const u8 rp[13] = { 0, 1, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12, 6 };    /* the RP5C01's register of each */
    u8 i;
    if (rtc_kind == RTCK_MSM6242) {
        msm_hold();
        *h24 = (nib(15) & 4) != 0; *pm = 4;
        for (i = 0; i < 13; i++)
            if (wr) RTC(i) = n[i]; else n[i] = nib(i);
        RTC(13) = 0;                            /* the hold released */
        return;
    }
    u8 mode = nib(13);
    RTC(13) = (mode & 0x0C) | 1;                /* bank 1: the 12/24-hour bit; the leap-year counter when written */
    *h24 = nib(10) & 1; *pm = 2;
    if (wr) {
        u8 y = (u8)(n[10] + 10 * n[11]);
        RTC(11) = y % 4;                        /* (years since 1900 or two digits: the same mod 4) */
    }
    RTC(13) = mode & 0x04;                      /* bank 0 with the timer stopped while the digits are read (C4) */
    for (i = 0; i < 13; i++)
        if (wr) RTC(rp[i]) = n[i]; else n[i] = nib(rp[i]);
    RTC(13) = mode | 0x08;                      /* the timer runs again, the bank as it was */
}

u8 rtc_pending;                         /* DRV-09: the boot's clock has not been seen to tick yet (rtc_check) */
static u32 rtc_s0;                      /* the clock's five lowest digits at the boot's reading */
static u32 rtc_t0;

/* the idle loop, while rtc_pending: 1.3 s after the boot read the clock, did its seconds digit move? */
KCOLD void rtc_check(void)
{
    if ((u32)(hr_time() - rtc_t0) < eclock_hz / 10 * 13)
        return;
    rtc_pending = 0;
    /* (seconds, tens of seconds, minutes, tens of minutes and hours together: the first idle moment may be exactly
     * 10 s after the boot's reading, when the seconds digit alone is the same again) */
    u32 now5 = nib(0) | (u32)nib(1) << 4 | (u32)nib(2) << 8 | (u32)nib(3) << 12 | (u32)nib(4) << 16;
    if (now5 != rtc_s0 && nib(0) <= 9)
        return;
    kprintf("clock: the battery clock stands still: not used\n");
    rtc_kind = 0;
    rtc_ok = 0;
    u16 sv = irq_save();
    if ((wclock.trust & (CLOCK_RTC | CLOCK_NET)) == CLOCK_RTC)     /* (not a time set since, by hand or the network) */
        wclock.base = 0;
    wclock.trust &= (u8)~CLOCK_RTC;
    irq_restore(sv);
}

/* Seconds since 1970, or 0 when there is no usable clock. */
KINIT u32 rtc_read(void)
{
    u8 i, s, mode = 0, n[13], pm;
    int h24;
    unsigned long t;
    if (custom_mirror()) {
        kprintf("clock: none (the custom chips are mirrored at $DC0000)\n");
        return 0;
    }
    if ((nib(13) & 8) && (nib(13) & 3)) {       /* Kickstart leaves an RP5C01 on bank 1: the time is in bank 0 */
        mode = nib(13);
        RTC(13) = mode & 0x0C;
    }
    for (i = 1; i < 16 && nib(i) == nib(0); i++) ;
    if (i == 16) goto none;                     /* all registers alike: nothing there */
    if (nib(0) > 9 || nib(1) > 5 || nib(2) > 9 || nib(3) > 5) goto none;
    /* A clock is one whose seconds move. Until the audit of 2026-12-24 (DRV-09) the boot waited here for that, 0.5 s
     * on average and up to 1.2 s of every boot, interrupts off. Now the time is taken at once and the digit looked at
     * again by the idle loop 1.3 s later (rtc_check): a clock that did not move is dropped then and the time it gave
     * taken back. Only an RP5C01 that Kickstart left on bank 1 is still waited for (its seconds are in the other
     * bank: rtc_check would have to switch banks under a running system). */
    s = nib(0);
    if (mode) {
        for (i = 0; i < 120 && nib(0) == s; i++) wait_lines(160);   /* up to 1.2 s, read only */
        if (nib(0) == s || nib(0) > 9) goto none;
    } else {
        rtc_s0 = nib(0) | (u32)nib(1) << 4 | (u32)nib(2) << 8 | (u32)nib(3) << 12 | (u32)nib(4) << 16;
        rtc_t0 = hr_time();
        rtc_pending = 1;
    }

    int msm = date_ok(6, 12), rp = date_ok(7, 6);
    if (rp && !msm) rtc_kind = RTCK_RP5C01;
    else if (msm && !rp) rtc_kind = RTCK_MSM6242;
    else rtc_kind = (nib(13) & 8) ? RTCK_RP5C01 : RTCK_MSM6242;      /* the RP5C01 runs with its timer bit set in MODE */
    rtc_digits(n, 0, &h24, &pm);
    if (mode) RTC(13) = mode;                   /* Kickstart's bank 1 as it was */
    if (rtcd_decode(n, h24, pm, &t) < 0) { rtc_kind = 0; goto none; }
    rtc_ok = rtc_kind == RTCK_MSM6242 || !mode;    /* an RP5C01 left in Kickstart's bank 1 shows no time at registers 0-3 */
    u32 yr = (n[10] + 10 * n[11]) % 100, year = yr >= 78 ? 1900 + yr : 2000 + yr;
    u32 sd = (u32)t % 86400, hh = sd / 3600, mi = sd / 60 % 60, se = sd % 60;
    kprintf("clock: %s %u-%u%u-%u%u %s%u:%s%u:%s%u\n", rtc_kind == RTCK_MSM6242 ? "MSM6242" : "RP5C01", year, n[9], n[8],
            n[7], n[6], hh < 10 ? "0" : "", hh, mi < 10 ? "0" : "", mi, se < 10 ? "0" : "", se);
    return (u32)t;
none:
    if (mode) RTC(13) = mode;
    kprintf("clock: none\n");
    return 0;
}

/* SYS_rtc (D121, docs/d121-time.md 4): op RTC_READ fills the record; RTC_WRITE (root: syscall.c) writes its digits.
 * The kernel only moves them (their meaning is hwclock's, rtcdigits.h): ~0.6 KB resident. */
KCOLD s32 rtc_call(u32 op, struct urtc *u)
{
    int h24;
    u8 n[13], pm;
    if (!rtc_kind)
        return -ENODEV;
    if (op != RTC_READ && op != RTC_WRITE)
        return -EINVAL;
    if (op == RTC_WRITE)
        for (u8 i = 0; i < 13; i++)
            n[i] = u->n[i] & 15;
    u16 sv = irq_save2();               /* (levels 1-2 only, audit 2026-12-24 DRV-17: the hold may take 1.5 ms, and a
                                         * received serial byte lasts 87 microseconds: level 5 stays on) */
    rtc_digits(n, op == RTC_WRITE, &h24, &pm);
    irq_restore(sv);
    if (op == RTC_READ) {
        for (u8 i = 0; i < 13; i++)
            u->n[i] = n[i];
        u->h24 = (u8)h24;
        u->pm = pm;
        u->kind = rtc_kind;
    }
    return 0;
}
