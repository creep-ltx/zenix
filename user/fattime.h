/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* Unix time as a FAT date and time (the DOS format FAT's entries and exFAT's timestamps share: exFAT's 32-bit timestamp is
 * the date << 16 | the time, spec 7.4.8): one copy for fatd (DESIGN D30) and exfatd (D67). Before 1980: the format's
 * first day; past 2107: its last moment. Uses zdate (libz) and u32 from the including file. */
static void unix_to_fat(u32 now, u32 *d, u32 *t)
{
    if (now < 315532800u) { *d = 0x21; *t = 0; return; }   /* before 1980: the format's first day */
    struct zdt z;
    zdate(now, &z);
    u32 y = (u32)z.year, m = (u32)z.mon, day = (u32)z.day;
    if (y > 2107) { *d = 0xFF9F; *t = 0xBF7D; return; }
    *d = (y - 1980) << 9 | m << 5 | day;
    u32 s = now % 86400;
    *t = (s / 3600) << 11 | ((s / 60) % 60) << 5 | (s % 60) / 2;
}
