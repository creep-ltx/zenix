/* SPDX-License-Identifier: GPL-2.0-only */
/* locale.library for the guest runtime, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 14.4), with the built-in
 * English strings: OpenLocale gives the English locale, OpenCatalogA no catalog (so a program uses its own built-in
 * strings, as AmigaOS does for English), GetCatalogStr the default string, GetLocaleStr the English names, FormatDate,
 * FormatString (exec's RawDoFmt through the program's hook), the Latin-1 character classes and conversions, StrnCmp.
 * Written from the RKRM (Libraries, "Locale Library") and the locale.library autodocs, with the NDK 3.2's names and
 * numbers (struct Locale, the string numbers); never from AmigaOS code. */
#include "zlib.h"

#define LOC_SIZEOF 168
static u8 loc[LOC_SIZEOF];
static const char *const str[51] = { 0,
    "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday",
    "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat",
    "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November",
    "December",
    "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
    "Yes", "No", "AM", "PM", "-", "-", "\"", "\"", "Yesterday", "Today", "Tomorrow", "Future" };

/* OpenLocale(name a0) (-156): the built-in English one, whatever is asked */
u32 c_OpenLocale(const char *name)
{
    (void)name;
    if (!P32(loc, 0)) {
        P32(loc, 0) = (u32)"english.language";      /* loc_LocaleName */
        P32(loc, 4) = (u32)"english.language";      /* loc_LanguageName */
        P32(loc, 8) = (u32)"english";               /* loc_PrefLanguages[0] */
        P32(loc, 52) = 0;                           /* loc_CodeSet: Latin-1 */
        P32(loc, 56) = 0x554B0000u;                 /* loc_CountryCode "UK" */
        P32(loc, 60) = 44;
        P8(loc, 68) = 0;                            /* MS_ISO */
        P8(loc, 69) = 1;                            /* CT_7MON */
        P32(loc, 72) = (u32)"%A %e %B %Y %H:%M:%S"; /* date and time */
        P32(loc, 76) = (u32)"%A %e %B %Y";
        P32(loc, 80) = (u32)"%H:%M:%S";
        P32(loc, 84) = (u32)"%e-%b-%y %H:%M:%S";
        P32(loc, 88) = (u32)"%e-%b-%y";
        P32(loc, 92) = (u32)"%H:%M";
        P32(loc, 96) = (u32)".";                    /* loc_DecimalPoint */
        P32(loc, 100) = (u32)",";
        P32(loc, 104) = (u32)"";
        P32(loc, 108) = P32(loc, 112) = (u32)"\003";
        P32(loc, 116) = (u32)".";
        P32(loc, 120) = (u32)",";
        P32(loc, 124) = (u32)"";
        P32(loc, 128) = P32(loc, 132) = (u32)"\003";
        P8(loc, 136) = 2, P8(loc, 137) = 2;
        P32(loc, 140) = (u32)"\xa3";                /* the pound */
        P32(loc, 144) = (u32)"p";
        P32(loc, 148) = (u32)"GBP";
        P32(loc, 152) = (u32)"";
        P32(loc, 160) = (u32)"-";
    }
    return (u32)loc;
}
void c_CloseLocale(u8 *l) { (void)l; }
/* OpenCatalogA(locale a0, name a1, tags a2) (-150): no catalogs in this step: 0, the program's own strings */
u32 c_OpenCatalogA(u8 *l, const char *n, u32 *t) { (void)l, (void)n, (void)t; return 0; }
void c_CloseCatalog(u8 *c) { (void)c; }
/* GetCatalogStr(catalog a0, id d0, default a1) (-72): the default (built-in) string */
u32 c_GetCatalogStr(u8 *c, s32 id, const char *def) { (void)c, (void)id; return (u32)def; }
/* GetLocaleStr(locale a0, id d0) (-78): the English names; 0 for a number not known */
u32 c_GetLocaleStr(u8 *l, u32 id) { (void)l; return id && id <= 50 ? (u32)str[id] : 0; }

/* the Latin-1 classes (the ISO 8859-1 code set) */
static int up(u32 c) { return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7); }
static int lo(u32 c) { return (c >= 'a' && c <= 'z') || (c >= 0xDF && c <= 0xFF && c != 0xF7); }
static int dg(u32 c) { return c >= '0' && c <= '9'; }
u32 c_IsUpper(u8 *l, u32 c) { (void)l; return up(c & 0xFF); }
u32 c_IsLower(u8 *l, u32 c) { (void)l; return lo(c & 0xFF); }
u32 c_IsAlpha(u8 *l, u32 c) { (void)l; return up(c & 0xFF) || lo(c & 0xFF); }
u32 c_IsDigit(u8 *l, u32 c) { (void)l; return dg(c & 0xFF); }
u32 c_IsXDigit(u8 *l, u32 c) { (void)l; c &= 0xFF; return dg(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
u32 c_IsAlNum(u8 *l, u32 c) { (void)l; c &= 0xFF; return up(c) || lo(c) || dg(c); }
u32 c_IsSpace(u8 *l, u32 c) { (void)l; c &= 0xFF; return c == ' ' || (c >= 9 && c <= 13) || c == 0xA0; }
u32 c_IsCntrl(u8 *l, u32 c) { (void)l; c &= 0xFF; return c < 32 || (c >= 127 && c < 160); }
u32 c_IsPrint(u8 *l, u32 c) { (void)l; c &= 0xFF; return (c >= 32 && c < 127) || c >= 160; }
u32 c_IsGraph(u8 *l, u32 c) { (void)l; c &= 0xFF; return (c > 32 && c < 127) || c > 160; }
u32 c_IsPunct(u8 *l, u32 c)
{
    (void)l;
    c &= 0xFF;
    return c_IsGraph(l, c) && !up(c) && !lo(c) && !dg(c);
}
u32 c_ConvToLower(u8 *l, u32 c) { (void)l; c &= 0xFF; return up(c) ? c + 32 : c; }
u32 c_ConvToUpper(u8 *l, u32 c) { (void)l; c &= 0xFF; return lo(c) && c != 0xDF && c != 0xFF ? c - 32 : c; }
/* StrnCmp(locale a0, s1 a1, s2 a2, len d0, type d1) (-180): SC_ASCII 0 byte by byte, SC_COLLATE1/2 without case;
 * len -1: the whole strings */
s32 c_StrnCmp(u8 *l, const u8 *a, const u8 *b, s32 len, u32 type)
{
    (void)l;
    for (s32 i = 0; len < 0 || i < len; i++) {
        u32 x = a[i], y = b[i];
        if (type)
            x = c_ConvToUpper(0, x), y = c_ConvToUpper(0, y);
        if (x != y)
            return x < y ? -1 : 1;
        if (!x)
            break;
    }
    return 0;
}

/* FormatDate(locale a0, fmt a1, date a2, hook a3) (-60): each character to the hook (a0 the hook, a1 the character,
 * a2 the locale), then a 0 */
static u8 *fh_hook;
static void out(u32 c)
{
    u32 r[14] = { [A(0)] = (u32)fh_hook, [A(1)] = c & 0xFF, [A(2)] = (u32)loc };
    zl_call((void *)P32(fh_hook, 8), 0, r);     /* h_Entry */
}
static void outs(const char *s) { while (*s) out((u8)*s++); }
static void num(u32 v, int w, char pad)
{
    char b[12];
    int n = 0;
    do
        b[n++] = (char)('0' + v % 10), v /= 10;
    while (v && n < 11);
    while (n < w)
        b[n++] = pad;
    while (n)
        out((u8)b[--n]);
}
void c_FormatDate(u8 *l, const char *fmt, const u32 *ds, u8 *hook)
{
    (void)l;
    if (!fmt || !ds || !hook)
        return;
    fh_hook = hook;
    u32 days = ds[0], mins = ds[1], ticks = ds[2];
    u32 wday = (days + 0) % 7;          /* 1978-01-01 was a Sunday */
    u32 y = 1978, d = days;
    if (days > 366u * 200)              /* (beyond 2177: not walked year by year) */
        d = days % (366u * 200);
    static const u8 ml[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    for (;;) {
        u32 yl = (y % 4 == 0 && (y % 100 || y % 400 == 0)) ? 366 : 365;
        if (d < yl)
            break;
        d -= yl, y++;
    }
    u32 yday = d, m = 0;
    for (; m < 11; m++) {
        u32 l2 = ml[m] + (m == 1 && (y % 4 == 0 && (y % 100 || y % 400 == 0)));
        if (d < l2)
            break;
        d -= l2;
    }
    u32 hr = mins / 60, mi = mins % 60, se = ticks / 50;
    for (const char *f = fmt; *f; f++) {
        if (*f != '%' || !f[1]) {
            out((u8)*f);
            continue;
        }
        switch (*++f) {
        case 'a': outs(str[8 + wday]); break;
        case 'A': outs(str[1 + wday]); break;
        case 'b': case 'h': outs(str[27 + m]); break;
        case 'B': outs(str[15 + m]); break;
        case 'c': c_FormatDate(l, "%a %b %d %H:%M:%S %Y", ds, hook); break;
        case 'C': c_FormatDate(l, "%a %b %e %T %Z %Y", ds, hook); break;
        case 'd': num(d + 1, 2, '0'); break;
        case 'D': c_FormatDate(l, "%m/%d/%y", ds, hook); break;
        case 'e': num(d + 1, 2, ' '); break;
        case 'H': num(hr, 2, '0'); break;
        case 'I': num(hr % 12 ? hr % 12 : 12, 2, '0'); break;
        case 'j': num(yday + 1, 3, '0'); break;
        case 'm': num(m + 1, 2, '0'); break;
        case 'M': num(mi, 2, '0'); break;
        case 'n': out('\n'); break;
        case 'p': outs(hr < 12 ? "AM" : "PM"); break;
        case 'q': num(hr, 1, ' '); break;                       /* 24 hours, no padding */
        case 'Q': num(hr % 12 ? hr % 12 : 12, 1, ' '); break;   /* 12 hours */
        case 'r': c_FormatDate(l, "%I:%M:%S %p", ds, hook); break;
        case 'R': c_FormatDate(l, "%H:%M", ds, hook); break;
        case 'S': num(se, 2, '0'); break;
        case 't': out('\t'); break;
        case 'T': c_FormatDate(l, "%H:%M:%S", ds, hook); break;
        case 'w': num(wday, 1, ' '); break;
        case 'x': c_FormatDate(l, "%m/%d/%y", ds, hook); break;
        case 'X': c_FormatDate(l, "%H:%M:%S", ds, hook); break;
        case 'y': num(y % 100, 2, '0'); break;
        case 'Y': num(y, 4, '0'); break;
        case 'U': case 'W': num((yday + 7 - (*f == 'W' ? (wday + 6) % 7 : wday)) / 7, 2, '0'); break;
        default: out((u8)*f); break;
        }
    }
}
/* the end of a FormatDate call: its trailing 0 (the autodoc: the hook gets a 0 last); a wrapper so the nested
 * formats above do not send theirs */
void c_FormatDate0(u8 *l, const char *fmt, const u32 *ds, u8 *hook)
{
    c_FormatDate(l, fmt, ds, hook);
    if (hook && (!fmt || ds)) {         /* the trailing NUL; a NULL template sends only it (the autodoc) */
        fh_hook = hook;
        out(0);
    }
}
/* FormatString(locale a0, fmt a1, data a2, hook a3) (-66): exec's RawDoFmt, each character to the hook (locale.S's
 * zl_puthook); the data stream after the arguments used */
struct ph { u8 *hook, *loc; };
extern void zl_puthook(void);
u32 c_FormatString(u8 *l, const char *fmt, u8 *data, u8 *hook)
{
    struct ph ph = { hook, l ? l : loc };
    u32 r[14] = { [A(0)] = (u32)fmt, [A(1)] = (u32)data, [A(2)] = (u32)zl_puthook, [A(3)] = (u32)&ph };
    return zl_call(zl_sys, -522, r);
}
