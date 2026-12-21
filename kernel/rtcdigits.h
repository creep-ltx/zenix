/* SPDX-License-Identifier: GPL-2.0-only */
/* The battery clock's digits and the seconds since 1970 (DESIGN D121, docs/d121-time.md 4): no hardware, no system
 * calls, so tools/rtc-host-test.c runs the same code against the PC's gmtime. kernel/rtc.c reads the chip's registers
 * into the MSM6242's order and writes them back from it:
 *
 *     n[]:  0   1   2   3   4   5   6   7   8   9   10  11  12
 *           s1  s10 m1  m10 h1  h10 d1  d10 mo1 mo10 y1  y10 wd      (each 0-15, a nibble)
 *
 * The hour: 24-hour digits, or with h24 0 the chip's 12-hour form (1-12, the PM bit `pm` in the tens of hours: 4 on
 * the MSM6242, 2 on the RP5C01). The year: two digits (78-99 19xx, 00-77 20xx), or years since 1900 (tens 10-15: FS-UAE's
 * MSM6242 keeps them so, it seems as Kickstart does): decoded mod 100, written back in the form the clock had.
 * The weekday: 0 Sunday. Unsigned seconds (to 2106). */
#ifndef ZENIX_RTCDIGITS_H
#define ZENIX_RTCDIGITS_H

/* SYS_rtc's record (frozen, 16 bytes): RTC_READ fills it; RTC_WRITE writes n[] (each masked to 4 bits) into the chip.
 * The kernel only moves the digits; their meaning (this file's functions) is the caller's (hwclock). */
struct urtc {
    unsigned char n[13];                /* the digits in the order above */
    unsigned char h24;                  /* 1: the chip counts 24 hours; 0: 12, the PM bit `pm` in n[5] */
    unsigned char pm;                   /* 4 (MSM6242) or 2 (RP5C01) */
    unsigned char kind;                 /* RTCK_MSM6242 1, RTCK_RP5C01 2 */
};
#define RTCK_MSM6242 1
#define RTCK_RP5C01  2

static inline unsigned long rtcd_days(unsigned long y, unsigned long m, unsigned long d)
{
    y -= m <= 2;
    unsigned long era = y / 400, yoe = y - era * 400;
    unsigned long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    unsigned long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

/* the digits -> *t; 0, or -1 (not a time) */
static inline int rtcd_decode(const unsigned char n[13], int h24, unsigned char pm, unsigned long *t)
{
    unsigned long sec = n[0] + 10 * n[1], min = n[2] + 10 * n[3], hh = n[4], h10 = n[5], ispm = 0;
    if (!h24) { ispm = (h10 & pm) != 0; h10 &= 1; }
    hh += 10 * (h10 & 3);
    if (!h24) {
        if (hh < 1 || hh > 12) return -1;
        if (hh == 12) hh = 0;
        if (ispm) hh += 12;
    }
    unsigned long day = n[6] + 10 * n[7], mon = n[8] + 10 * n[9], yr = (n[10] + 10 * n[11]) % 100;
    if (n[0] > 9 || n[2] > 9 || n[4] > 9 || n[6] > 9 || n[8] > 9 || n[10] > 9 ||
        sec > 59 || min > 59 || hh > 23 || day < 1 || day > 31 || mon < 1 || mon > 12)
        return -1;
    unsigned long year = yr >= 78 ? 1900 + yr : 2000 + yr;
    *t = rtcd_days(year, mon, day) * 86400 + hh * 3600 + min * 60 + sec;
    return 0;
}

/* t (1978-2106) -> the digits; h24/pm as the chip counts; since1900: the clock kept years since 1900 (its tens digit
 * read 10 or more), kept while it fits a nibble (to 2059), else two digits */
static inline void rtcd_encode(unsigned long t, int h24, unsigned char pm, int since1900, unsigned char n[13])
{
    unsigned long days = t / 86400, s = t % 86400;
    unsigned long z = days + 719468, era = z / 146097, doe = z - era * 146097;
    unsigned long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    unsigned long y = yoe + era * 400, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    unsigned long d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
    y += m <= 2;
    unsigned long hh = s / 3600, mi = s / 60 % 60, se = s % 60, yv = y - 1900;
    if (!since1900 || yv > 159)
        yv = y % 100;
    unsigned char ispm = 0;
    if (!h24) { ispm = hh >= 12; hh %= 12; if (!hh) hh = 12; }
    n[0] = (unsigned char)(se % 10); n[1] = (unsigned char)(se / 10);
    n[2] = (unsigned char)(mi % 10); n[3] = (unsigned char)(mi / 10);
    n[4] = (unsigned char)(hh % 10); n[5] = (unsigned char)(hh / 10 | (ispm ? pm : 0));
    n[6] = (unsigned char)(d % 10); n[7] = (unsigned char)(d / 10);
    n[8] = (unsigned char)(m % 10); n[9] = (unsigned char)(m / 10);
    n[10] = (unsigned char)(yv % 10); n[11] = (unsigned char)(yv / 10);
    n[12] = (unsigned char)((days + 4) % 7);       /* 1970-01-01 was a Thursday */
}

#endif
