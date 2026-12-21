// SPDX-License-Identifier: GPL-2.0-only
/* The battery clock's digits on the PC (DESIGN D121, docs/d121-time.md 8): kernel/rtcdigits.h's encoding against the
 * PC's gmtime for a time on every day 1978-2105 (24 and 12 hours, two-digit years and years since 1900, both chips' PM
 * bits), decoded back to the same second; digits that are no time refused. The last line counts the checks. */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "../kernel/rtcdigits.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; if (fails < 20) { printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } } while (0)

int main(void)
{
    unsigned long first = rtcd_days(1978, 1, 1), last = rtcd_days(2105, 12, 31);
    CHECK(first == 2922 && rtcd_days(1970, 1, 1) == 0 && rtcd_days(2000, 3, 1) == 11017, "rtcd_days");
    for (unsigned long d = first; d <= last; d++) {
        unsigned long t = d * 86400 + (d * 7919) % 86400;
        time_t tt = (time_t)t;
        struct tm g;
        gmtime_r(&tt, &g);
        for (int form = 0; form < 8; form++) {
            int h24 = form & 1, since = (form >> 1) & 1;
            unsigned char pm = form & 4 ? 4 : 2, n[13];
            rtcd_encode(t, h24, pm, since, n);
            int hh = g.tm_hour, ispm = 0;
            if (!h24) { ispm = hh >= 12; hh %= 12; if (!hh) hh = 12; }
            int yv = since && g.tm_year <= 159 ? g.tm_year : g.tm_year % 100;
            int ok = n[0] + 10 * n[1] == g.tm_sec && n[2] + 10 * n[3] == g.tm_min && n[4] == hh % 10 &&
                     (h24 ? n[5] == hh / 10 : (n[5] & ~pm) == hh / 10 && !!(n[5] & pm) == ispm) && n[6] + 10 * n[7] == g.tm_mday &&
                     n[8] + 10 * n[9] == g.tm_mon + 1 && n[10] + 10 * n[11] == yv && n[12] == g.tm_wday;
            for (int i = 0; i < 13; i++)
                ok &= n[i] < 16;
            CHECK(ok, "encode %lu form %d", t, form);
            unsigned long back = 0;
            if (g.tm_year < 178)        /* (two digits: 78-99 are 19xx, so 2078 on reads as 1978) */
                CHECK(rtcd_decode(n, h24, pm, &back) == 0 && back == t, "decode %lu form %d -> %lu", t, form, back);
        }
    }
    unsigned char n[13];
    unsigned long v;
    rtcd_encode(rtcd_days(2026, 12, 21) * 86400 + 4 * 3600 + 40 * 60 + 12, 1, 4, 1, n);
    CHECK(n[11] == 12 && n[10] == 6 && n[9] == 1 && n[8] == 2 && n[7] == 2 && n[6] == 1 && n[5] == 0 && n[4] == 4 &&
          n[12] == 1, "2026-12-21 04:40:12 in FS-UAE's years since 1900 (tens 12), a Monday");
    n[4] = 4; n[5] = 2;                 /* 24 o'clock */
    CHECK(rtcd_decode(n, 1, 4, &v) < 0, "hour 24 refused");
    rtcd_encode(rtcd_days(2026, 12, 21) * 86400, 1, 4, 0, n);
    n[8] = 3; n[9] = 1;                 /* month 13 */
    CHECK(rtcd_decode(n, 1, 4, &v) < 0, "month 13 refused");
    rtcd_encode(rtcd_days(2026, 12, 21) * 86400, 0, 4, 0, n);
    n[4] = 0; n[5] = 0;                 /* 12-hour clock at 0 */
    CHECK(rtcd_decode(n, 0, 4, &v) < 0, "12-hour clock showing 0 refused");
    rtcd_encode(rtcd_days(2026, 12, 21) * 86400, 0, 4, 0, n);
    CHECK(n[4] == 2 && n[5] == 1 && rtcd_decode(n, 0, 4, &v) == 0 && v % 86400 == 0, "midnight is 12 AM");
    rtcd_encode(rtcd_days(2026, 12, 21) * 86400 + 12 * 3600, 0, 2, 0, n);
    CHECK(n[4] == 2 && n[5] == (1 | 2) && rtcd_decode(n, 0, 2, &v) == 0 && v % 86400 == 12 * 3600, "noon is 12 PM (RP5C01's bit)");
    printf("%s rtc-host-test: %d checks, %d failed\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails != 0;
}
