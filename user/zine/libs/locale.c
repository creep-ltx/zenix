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

/* lb_SysPatches: AmigaOS has it set, and ARTIKELFinder takes a locale.library without it for none (23.30) */
void c_setup(void);
void c_setup(void) { P16(zl_base, 34) = 1; }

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
/* ---- catalogs (15.7): PROGDIR:Catalogs/LANGUAGE/NAME, then LOCALE:Catalogs/LANGUAGE/NAME, an IFF FORM CTLG whose
 * STRS chunk holds {id, length, the string padded to a long}; every length checked against the file. The language:
 * OC_Language, else the prefix's ENV:Language (a line), else English (built in: no catalog, IoErr 0) ---- */
s32 c_StrnCmp(u8 *l, const u8 *a, const u8 *b, s32 len, u32 type);
#define CAT_SIZEOF 28                   /* struct Catalog: Node, pad, Language, CodeSet, Version, Revision */
struct cat { u8 pub[CAT_SIZEOF]; u32 n; u32 *ids; const char **s; char lang[32]; };
#define OC_TB 0x80090000u
#define MAXCAT (256u * 1024)
static u8 *cat_file(const char *dir, const char *lang, const char *name, u32 *size)
{
    char p[200];
    u32 k = 0, whole = 0;
    for (const char *q = name; *q; q++) whole |= *q == ':';     /* a whole path (regedit) is taken as it is, as AddPart */
    if (whole)
        dir = lang = "";
    for (const char *q = dir; *q && k < 150; q++) p[k++] = *q;
    for (const char *q = lang; *q && k < 180; q++) p[k++] = *q;
    if (!whole)
        p[k++] = '/';
    for (const char *q = name; *q && k < 198; q++) p[k++] = *q;
    p[k] = 0;
    u32 fh = Open(p, MODE_OLDFILE);
    if (!fh)
        return 0;
    Seek(fh, 0, OFFSET_END);
    s32 n = Seek(fh, 0, OFFSET_BEGINNING);
    u8 *b = n >= 12 && (u32)n <= MAXCAT ? (u8 *)AllocVec((u32)n, MEMF_PUBLIC) : 0;
    if (b && Read(fh, b, n) != n)
        FreeVec(b), b = 0;
    Close(fh);
    *size = (u32)n;
    return b;
}
u32 c_OpenCatalogA(u8 *l, const char *name, u32 *tags)
{
    (void)l;
    char lang[32] = "";
    const char *built = "english";
    u32 ver = 0;
    for (u32 *t = tags; t && t[0]; t += 2) {
        if (t[0] == 2) {                /* TAG_MORE */
            t = (u32 *)t[1];
            if (!t)
                break;
            t -= 2;
            continue;
        }
        if (t[0] == OC_TB + 4 && t[1]) {
            u32 i = 0;
            for (const char *q = (const char *)t[1]; *q && i < 31; q++) lang[i++] = *q;
            lang[i] = 0;
        } else if (t[0] == OC_TB + 1)
            built = (const char *)t[1];
        else if (t[0] == OC_TB + 3)
            ver = t[1] & 0xFFFF;
    }
    if (!lang[0]) {                     /* the user's preferred language: ENV:Language (GetVar, global) */
        u32 r[14] = { [D(1)] = (u32)"Language", [D(2)] = (u32)lang, [D(3)] = sizeof lang, [D(4)] = 0x100 };
        if ((s32)zl_call(zl_dos, -906, r) <= 0)
            lang[0] = 0;
        for (u32 i = 0; lang[i]; i++)
            if (lang[i] == '\n' || lang[i] == ' ')
                lang[i] = 0;
    }
    for (u32 i = 0; lang[i]; i++)       /* a language is a folder's name: no path in it */
        if (lang[i] == '/' || lang[i] == ':')
            lang[0] = 0;
    if (!lang[0])                       /* English: a file is looked for only where the program has no English of its own */
        zl_copy(lang, "english", 8);
    SetIoErr(0);
    if (!name || !lang[0] || (built && !c_StrnCmp(0, (const u8 *)built, (const u8 *)lang, -1, 1)))
        return 0;                       /* the built-in strings serve */
    u32 size = 0;
    u8 *f = cat_file("PROGDIR:Catalogs/", lang, name, &size);
    if (!f)
        f = cat_file("LOCALE:Catalogs/", lang, name, &size);
    if (!f || P32(f, 0) != 0x464F524Du || P32(f, 8) != 0x43544C47u || P32(f, 4) > size - 8) {   /* FORM CTLG */
        if (f) FreeVec(f);
        return 0;
    }
    u32 end = 8 + P32(f, 4), vers = 0;
    const u8 *strs = 0;
    u32 slen = 0;
    for (u32 at = 12; at + 8 <= end;) {
        u32 id = P32(f, at), len = P32(f, at + 4);
        if (len > end - at - 8)
            break;
        if (id == 0x53545253u)          /* STRS */
            strs = f + at + 8, slen = len;
        else if (id == 0x46564552u) {   /* FVER: "$VER: name V.R (date)" */
            const u8 *v = f + at + 8;
            for (u32 i = 0; i + 1 < len; i++)
                if (v[i] == ' ' && v[i + 1] >= '0' && v[i + 1] <= '9' && i > 6) {
                    for (i++; i < len && v[i] >= '0' && v[i] <= '9'; i++)
                        vers = vers * 10 + (v[i] - '0');
                    break;
                }
        }
        at += 8 + ((len + 1) & ~1u);
    }
    if (!strs || (ver && vers != ver)) {
        FreeVec(f);
        return 0;
    }
    u32 n = 0;
    for (u32 at = 0; at + 8 <= slen && n < 65536; n++) {   /* counted, every length checked */
        u32 len = P32(strs, at + 4);
        if (len > slen - at - 8)
            break;
        at += 8 + ((len + 3) & ~3u);
    }
    struct cat *c = (struct cat *)AllocVec(sizeof *c + n * 8 + slen + n, MEMF_PUBLIC | MEMF_CLEAR);
    if (!c) {
        FreeVec(f);
        return 0;
    }
    c->ids = (u32 *)(c + 1), c->s = (const char **)(c->ids + n);
    char *z = (char *)(c->s + n);       /* each string copied and 0-ended */
    for (u32 at = 0, i = 0; i < n; i++) {
        u32 len = P32(strs, at + 4);
        c->ids[i] = P32(strs, at);
        c->s[i] = z;
        zl_copy(z, strs + at + 8, len);
        z[len] = 0;
        z += len + 1;
        at += 8 + ((len + 3) & ~3u);
    }
    FreeVec(f);
    c->n = n;
    for (u32 i = 0; lang[i]; i++) c->lang[i] = lang[i];
    P8(c->pub, 8) = 0;
    P32(c->pub, 16) = (u32)c->lang;     /* cat_Language */
    P16(c->pub, 24) = (u16)vers;
    return (u32)c;
}
void c_CloseCatalog(u8 *cp)
{
    struct cat *c = (struct cat *)cp;
    if (!c)
        return;
    FreeVec(c);
}
/* GetCatalogStr(catalog a0, id d0, default a1) (-72): the catalog's string of that number, else the default */
u32 c_GetCatalogStr(u8 *cp, s32 id, const char *def)
{
    struct cat *c = (struct cat *)cp;
    for (u32 i = 0; c && i < c->n; i++)
        if (c->ids[i] == (u32)id)
            return (u32)c->s[i];
    return (u32)def;
}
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

/* StrConvert(locale a0, string a1, buffer a2, size d0, type d1) (-174): SC_ASCII the string as it is; SC_COLLATE1 and
 * 2 its upper case (StrnCmp's built-in English collation, without case); the bytes put minus 1 */
u32 c_StrConvert(u8 *l, const u8 *s, u8 *buf, u32 size, u32 type)
{
    (void)l;
    u32 n = 0;
    if (!s || !buf || !size)
        return 0;
    for (; s[n] && n + 1 < size; n++)
        buf[n] = (u8)(type ? c_ConvToUpper(0, s[n]) : s[n]);
    buf[n] = 0;
    return n;
}

/* ParseDate(locale a0, date a1, template a2, hook a3) (-162): the characters from the hook (a0 the hook, a1 the
 * locale, a2 0; one in d0, 0 at the end) read as the template's %a %A %b %B %d %e %h %H %I %m %M %p %S %y %Y say, into
 * a DateStamp (days since 1978-01-01, minutes, ticks); FALSE when they do not fit it */
static u8 *pd_hook;
static u32 pd_c;
static void pd_next(void)
{
    u32 r[14] = { [A(0)] = (u32)pd_hook, [A(1)] = (u32)loc, [A(2)] = 0 };
    pd_c = zl_call((void *)P32(pd_hook, 8), 0, r) & 0xFF;
}
static int pd_num(int max, u32 *v)
{
    int k = 0;
    *v = 0;
    while (pd_c == ' ' && k == 0)
        pd_next();
    while (pd_c >= '0' && pd_c <= '9' && k < max) {
        *v = *v * 10 + (pd_c - '0');
        pd_next(), k++;
    }
    return k > 0;
}
static int pd_word(int from, int n, u32 *v)     /* one of str[from .. from+n-1], without case (a prefix of 3 at least) */
{
    char w[16];
    int k = 0;
    while (k < 15 && (lo(pd_c) || up(pd_c)))
        w[k++] = (char)pd_c, pd_next();
    w[k] = 0;
    for (int i = 0; i < n && k >= 3; i++) {
        const char *s = str[from + i];
        int j = 0;
        while (j < k && s[j] && c_ConvToUpper(0, (u8)s[j]) == c_ConvToUpper(0, (u8)w[j]))
            j++;
        if (j == k) {
            *v = (u32)i;
            return 1;
        }
    }
    return 0;
}
u32 c_ParseDate(u8 *l, u32 *ds, const char *fmt, u8 *hook)
{
    (void)l;
    if (!fmt || !hook)
        return 0;
    pd_hook = hook;
    pd_next();
    u32 y = 1978, m = 0, d = 1, hr = 0, mi = 0, se = 0, v, pm = 2;
    for (const char *f = fmt; *f; f++) {
        if (*f != '%' || !f[1]) {
            if (*f == ' ') {
                while (pd_c == ' ') pd_next();
            } else if (pd_c == (u8)*f)
                pd_next();
            else
                return 0;
            continue;
        }
        switch (*++f) {
        case 'a': case 'A': if (!pd_word(1, 7, &v) && !pd_word(8, 7, &v)) return 0; break;
        case 'b': case 'B': case 'h':
            if (pd_word(15, 12, &v) || pd_word(27, 12, &v)) m = v; else return 0;
            break;
        case 'd': case 'e': if (!pd_num(2, &d) || !d || d > 31) return 0; break;
        case 'H': if (!pd_num(2, &hr) || hr > 23) return 0; break;
        case 'I': if (!pd_num(2, &hr) || !hr || hr > 12) return 0; break;
        case 'm': if (!pd_num(2, &v) || !v || v > 12) return 0; m = v - 1; break;
        case 'M': if (!pd_num(2, &mi) || mi > 59) return 0; break;
        case 'S': if (!pd_num(2, &se) || se > 59) return 0; break;
        case 'p': if (!pd_word(41, 2, &pm)) return 0; break;
        case 'y': if (!pd_num(2, &v)) return 0; y = v < 78 ? 2000 + v : 1900 + v; break;
        case 'Y': if (!pd_num(4, &y) || y < 1978) return 0; break;
        default: return 0;
        }
    }
    if (pd_c)
        return 0;
    if (pm < 2)
        hr = hr % 12 + (pm ? 12 : 0);
    static const u8 ml[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    u32 leap = y % 4 == 0 && (y % 100 || y % 400 == 0);
    if (d > ml[m] + (m == 1 && leap))
        return 0;
    u32 days = 0;
    for (u32 yy = 1978; yy < y; yy++)
        days += (yy % 4 == 0 && (yy % 100 || yy % 400 == 0)) ? 366 : 365;
    for (u32 k = 0; k < m; k++)
        days += ml[k] + (k == 1 && leap);
    days += d - 1;
    if (ds)
        ds[0] = days, ds[1] = hr * 60 + mi, ds[2] = se * 50;
    return 1;
}
