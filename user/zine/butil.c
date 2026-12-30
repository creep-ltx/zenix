/* SPDX-License-Identifier: GPL-2.0-only */
/* utility.library's C half (the NDK 3.2's utility/tagitem.h, date.h, hooks.h; utility_lib.fd), shared by the take-over
 * blob and the guest runtime (DESIGN D29 16.12, D57 13.3; moved out of bmore.c unchanged): tags, dates, the 64-bit
 * multiplies, the Latin-1 comparisons. The assembler half (CallHookPkt, the 32-bit multiplies and divides) is in
 * zlibx.i. Written from the RKRM autodocs and the NDK's names and numbers; never from AmigaOS code. */
#include "bshare.h"
typedef zu8 u8;
typedef zu16 u16;
typedef zu32 u32;
typedef int32_t s32;

/* Latin-1's letters as AmigaDOS compares them (zvol.c's rule): ASCII, and 0xE0-0xFE against 0xC0-0xDE but 0xF7 */
u32 zu_up1(u32 c)
{
    c &= 0xFF;
    if ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7))
        return c - 32;
    return c;
}
u32 zu_low1(u32 c)
{
    c &= 0xFF;
    if ((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7))
        return c + 32;
    return c;
}
/* ---- utility.library (the NDK 3.2's utility/tagitem.h, date.h, hooks.h; utility_lib.fd) ---- */
#define TAG_DONE 0
#define TAG_IGNORE 1
#define TAG_MORE 2
#define TAG_SKIP 3
#define TAG_USER 0x80000000u

/* NextTagItem(tagListPtr a0) (-48): the next tag that is not a system one, following TAG_MORE */
u32 c_NextTagItem(u32 **pp)
{
    if (!pp)
        return 0;
    u32 *t = *pp;
    while (t) {
        switch (t[0]) {
        case TAG_DONE:
            *pp = 0;
            return 0;
        case TAG_IGNORE:
            t += 2;
            continue;
        case TAG_MORE:
            t = (u32 *)t[1];
            continue;
        case TAG_SKIP:
            t += 2 + 2 * t[1];
            continue;
        }
        *pp = t + 2;
        return (u32)t;
    }
    *pp = 0;
    return 0;
}
u32 c_FindTagItem(u32 tag, u32 *list)
{
    u32 *t;
    while ((t = (u32 *)c_NextTagItem(&list)))
        if (t[0] == tag)
            return (u32)t;
    return 0;
}
u32 c_GetTagData(u32 tag, u32 def, u32 *list)
{
    u32 *t = (u32 *)c_FindTagItem(tag, list);
    return t ? t[1] : def;
}
u32 c_TagInArray(u32 tag, const u32 *a)
{
    for (; a && *a != TAG_DONE; a++)
        if (*a == tag)
            return 1;
    return 0;
}
/* PackBoolTags(flags d0, tags a0, boolmap a1) (-42): each boolmap tag found in tags sets (data true) or clears its bits */
u32 c_PackBoolTags(u32 flags, u32 *tags, u32 *map)
{
    u32 *t;
    while ((t = (u32 *)c_NextTagItem(&tags))) {
        u32 *m = (u32 *)c_FindTagItem(t[0], map);
        if (m)
            flags = t[1] ? flags | m[1] : flags & ~m[1];
    }
    return flags;
}
u32 c_AllocateTagItems(u32 n) { return n ? c_AllocVec(n * 8, MEMF_PUBLIC | MEMF_CLEAR) : 0; }
void c_FreeTagItems(u32 p) { if (p) c_FreeVec(p); }
u32 c_CloneTagItems(u32 *list)
{
    u32 n = 0, *t, *l = list;
    while (c_NextTagItem(&l))
        n++;
    u32 *c = (u32 *)c_AllocateTagItems(n + 1);
    if (!c)
        return 0;
    u32 *d = c;
    while ((t = (u32 *)c_NextTagItem(&list)))
        d[0] = t[0], d[1] = t[1], d += 2;
    d[0] = TAG_DONE;
    return (u32)c;
}

/* the 32- and 64-bit multiplies (the divides are in blobs.S: two answers) */
typedef unsigned long long u64;
u64 c_UMult64(u32 a, u32 b) { return (u64)a * b; }
u64 c_SMult64(u32 a, u32 b) { return (u64)((long long)(s32)a * (s32)b); }

u32 c_Stricmp(const u8 *a, const u8 *b)
{
    for (;; a++, b++) {
        s32 d = (s32)zu_low1(*a) - (s32)zu_low1(*b);
        if (d || !*a)
            return (u32)(d < 0 ? -1 : d > 0);
    }
}
u32 c_Strnicmp(const u8 *a, const u8 *b, s32 n)
{
    for (; n > 0; a++, b++, n--) {
        s32 d = (s32)zu_low1(*a) - (s32)zu_low1(*b);
        if (d || !*a)
            return (u32)(d < 0 ? -1 : d > 0);
    }
    return 0;
}
u32 c_ToUpper(u8 c) { return zu_up1(c); }
u32 c_ToLower(u8 c) { return zu_low1(c); }

/* Amiga2Date(seconds d0, ClockData a0) (-120), Date2Amiga(a0) (-126), CheckDate(a0) (-132): seconds since 1978-01-01
 * (a Sunday); ClockData sec, min, hour, mday, month (1-12), year, wday (0 Sunday) as UWORDs */
static int leap(u32 y) { return (y % 4 == 0 && y % 100) || y % 400 == 0; }
static u32 mdays(u32 y, u32 m)
{
    static const u8 d[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    return d[m - 1] + (m == 2 && leap(y));
}
void c_Amiga2Date(u32 s, u16 *cd)
{
    u32 days = s / 86400, r = s % 86400;
    cd[0] = (u16)(r % 60), cd[1] = (u16)(r / 60 % 60), cd[2] = (u16)(r / 3600);
    cd[6] = (u16)(days % 7);
    u32 y = 1978;
    while (days >= 365u + leap(y))
        days -= 365u + leap(y), y++;
    u32 m = 1;
    while (days >= mdays(y, m))
        days -= mdays(y, m), m++;
    cd[3] = (u16)(days + 1), cd[4] = (u16)m, cd[5] = (u16)y;
}
u32 c_CheckDate(const u16 *cd)
{
    if (!cd || cd[0] > 59 || cd[1] > 59 || cd[2] > 23 || cd[4] < 1 || cd[4] > 12 || cd[5] < 1978 || cd[5] > 2113 ||
        cd[3] < 1 || cd[3] > mdays(cd[5], cd[4]))
        return 0;
    u32 days = 0;
    for (u32 y = 1978; y < cd[5]; y++)
        days += 365u + leap(y);
    for (u32 m = 1; m < cd[4]; m++)
        days += mdays(cd[5], m);
    days += cd[3] - 1u;
    return days * 86400u + cd[2] * 3600u + cd[1] * 60u + cd[0];
}
u32 c_Date2Amiga(const u16 *cd) { return c_CheckDate(cd); }
u32 c_GetUniqueID(void)
{
    static u32 id;
    return ++id;
}

/* the library's vectors (its .fd's offsets; the four first: Open, Close, Expunge, Reserved) */
#define F(x) extern void zs_##x(void)
F(FindTagItem); F(GetTagData); F(PackBoolTags); F(NextTagItem); F(AllocateTagItems); F(CloneTagItems);
F(FreeTagItems); F(TagInArray); F(CallHookPkt); F(Amiga2Date); F(Date2Amiga); F(CheckDate); F(SMult32); F(UMult32);
F(SDivMod32); F(UDivMod32); F(Stricmp); F(Strnicmp); F(ToUpper); F(ToLower); F(SMult64); F(UMult64);
F(GetUniqueID); F(rts);
const u16 zu_ut_lvo[] = { 30, 36, 42, 48, 66, 72, 78, 90, 102, 120, 126, 132, 138, 144, 150, 156, 162, 168, 174,
                              180, 198, 204, 270, 6, 12, 18, 24 };
void (*const zu_ut_fn[])(void) = { zs_FindTagItem, zs_GetTagData, zs_PackBoolTags, zs_NextTagItem,
    zs_AllocateTagItems, zs_CloneTagItems, zs_FreeTagItems, zs_TagInArray, zs_CallHookPkt, zs_Amiga2Date,
    zs_Date2Amiga, zs_CheckDate, zs_SMult32, zs_UMult32, zs_SDivMod32, zs_UDivMod32, zs_Stricmp, zs_Strnicmp,
    zs_ToUpper, zs_ToLower, zs_SMult64, zs_UMult64, zs_GetUniqueID, zs_rts, zs_rts, zs_rts, zs_rts };
_Static_assert(sizeof zu_ut_lvo / 2 == sizeof zu_ut_fn / sizeof zu_ut_fn[0], "utility table");
const u16 zu_ut_n = sizeof zu_ut_lvo / 2;

/* ---- intuition.library's one call here ---- */
/* GetPrefs(buffer a0, size d0) (-132), GetDefPrefs (-126): struct Preferences (232 bytes) as Workbench 3.1's defaults:
 * topaz 8, the key repeat and the double click, the pointer's and the screen's colours, the printer's page
 * (both modes: d29 16.34) */
u32 c_GetPrefs(u8 *b, int16_t n)
{
    static const struct { u8 o, z; u16 v; } set[] = {
        { 0, 1, 8 }, { 2, 2, 5 },                               /* FontHeight, BaudRate (9600) */
        { 10, 2, 0x9C40 }, { 16, 2, 9 }, { 18, 2, 0x27C0 },     /* KeyRptSpeed 40 ms, KeyRptDelay 600 ms */
        { 22, 2, 1 }, { 24, 2, 7 }, { 26, 2, 0xA120 },          /* DoubleClick 1.5 s */
        { 102, 2, 0xE44 }, { 104, 2, 0 }, { 106, 2, 0xEEC }, { 108, 2, 1 },
        { 110, 2, 0xAAA }, { 112, 2, 0 }, { 114, 2, 0xFFF }, { 116, 2, 0x68B },
        { 120, 2, 0x81 }, { 122, 2, 0x2C }, { 124, 2, 1 },      /* the View's place, EnableCLI */
        { 126, 2, 7 }, { 164, 2, 5 }, { 166, 2, 75 }, { 174, 2, 7 }, { 178, 2, 66 } };    /* the printer: its margins, page length */
    u8 p[232];
    if (!b)
        return 0;
    zmemset(p, 0, sizeof p);
    for (u32 i = 0; i < sizeof set / sizeof set[0]; i++)
        if (set[i].z == 1)
            p[set[i].o] = (u8)set[i].v;
        else
            *(u16 *)(p + set[i].o) = set[i].v;
    if (n > 0)
        zmemcpy(b, p, n < (s32)sizeof p ? (u32)n : sizeof p);
    return (u32)b;
}
