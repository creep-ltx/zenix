/* SPDX-License-Identifier: GPL-2.0-only */
/* Numbers, dates and times as text by a format code (Excel's: #,##0.00 ; yyyy-mm-dd ; 0% ; text in "") and typed text
 * as a value (fx.h). Dates are day numbers of the 1900 system: 1 is 1900-01-01, 60 the 29 February 1900 there never
 * was (kept for the files' sake), the time of day the fraction. */
#include "fx.h"

const char *const fmt_code[FMT_N] = { "General", "0", "0.00", "#,##0", "#,##0.00", "0%", "0.00%", "0.00E+00", "yyyy-mm-dd",
                                      "hh:mm", "yyyy-mm-dd hh:mm", "@" };

/* ================================================================ the calendar */
static long civil(int y, int m, int d)  /* days since 1970-01-01 (y >= 0, m 1-12) */
{
    y -= m <= 2;
    long era = y / 400;
    unsigned yoe = (unsigned)(y - era * 400), doy = (153u * (unsigned)(m + (m > 2 ? -3 : 9)) + 2) / 5 + (unsigned)d - 1;
    return era * 146097 + (long)(yoe * 365 + yoe / 4 - yoe / 100 + doy) - 719468;
}
int dt_days(int y, int m, int d)
{
    int k = m - 1;
    y += k / 12;
    k %= 12;
    if (k < 0) { k += 12; y--; }
    if (y < 1 || y > 20000) return -1;
    long n = civil(y, k + 1, 1) + d - 1 + 25569;
    return (int)(n < 61 ? n - 1 : n);   /* (before the 29 February 1900 that is counted) */
}
void dt_date(int day, int *y, int *m, int *d)
{
    if (day == 60) { *y = 1900; *m = 2; *d = 29; return; }
    if (day == 0) { *y = 1900; *m = 1; *d = 0; return; }        /* (as Excel shows day 0) */
    long z = (long)day - 25569 + (day < 60) + 719468;
    long era = z / 146097;
    unsigned doe = (unsigned)(z - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)((long)yoe + era * 400 + (*m <= 2));
}
int dt_weekday(int day) { return (day + 6) % 7; }       /* (day 1, a Sunday in this calendar) */

/* ================================================================ a value by a format code */
static char *O;
static int no, ocap;
static void put(int c) { if (no < ocap - 1) O[no++] = (char)c; }
static void puts_(const char *s) { while (*s) put(*s++); }
static void putn(int v, int w)
{
    char t[12];
    int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n < w && n < 12) t[n++] = '0';
    while (n) put(t[--n]);
}
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
/* past a part shown as it stands ("text", \x, _x, *x, [..]) at s -> its end; 0: none here */
static const char *quoted(const char *s, const char *e)
{
    if (*s == '"') { s++; while (s < e && *s != '"') s++; return s < e ? s + 1 : e; }
    if (*s == '\\' || *s == '_' || *s == '*') return s + 1 < e ? s + 2 : e;
    if (*s == '[') { while (s < e && *s != ']') s++; return s < e ? s + 1 : e; }
    return 0;
}
static void show_quoted(const char *s, const char *q)
{
    if (*s == '"') { for (s++; s < q && *s != '"'; s++) put(*s); }
    else if (*s == '\\') { if (s + 1 < q) put(s[1]); }
    else if (*s == '_') put(' ');
    else if (*s == '[' && s[1] == '$') for (s += 2; s < q && *s != '-' && *s != ']'; s++) put(*s);   /* [$kr-41D] */
}
static int isdate(const char *s, const char *e)
{
    while (s < e) {
        const char *q = quoted(s, e);
        if (q) { if (*s == '[' && s[2] == ']' && (lower(s[1]) == 'h' || lower(s[1]) == 'm' || lower(s[1]) == 's')) return 1; s = q; continue; }
        int c = lower((u8)*s);
        if (c == 'g') return 0;         /* General */
        if (c == 'y' || c == 'm' || c == 'd' || c == 'h' || c == 's') return 1;
        s++;
    }
    return 0;
}
int nf_isdate(const char *code) { return isdate(code, code + strlen(code)); }
static const char *const mon[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September",
                                     "October", "November", "December" };
static const char *const wd[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static void name3(const char *s, int full) { for (int i = 0; s[i] && (full || i < 3); i++) put(s[i]); }
static void date_part(const char *s, const char *e, const struct dec *v)
{
    struct dec w = *v, f = *v, k = dec_of(86400);
    int day, sec, y, m, d, ampm = 0, hours = 0;
    dec_round(&w, 0, 3);
    dec_sub(&f, &w);
    dec_mul(&f, &k);
    dec_round(&f, 0, 0);
    sec = dec_trunc(&f);
    if (!dec_toint(&w, &day) || day < 0 || day > 2958465) { puts_("######"); return; }
    if (sec >= 86400) { sec -= 86400; day++; }
    dt_date(day, &y, &m, &d);
    for (const char *p = s; p < e; p++) if (lower(*p) == 'a' && p + 1 < e && (lower(p[1]) == 'm' || p[1] == '/')) ampm = 1;
    while (s < e) {
        const char *q = quoted(s, e);
        int c = lower((u8)*s), n = 1;
        if (q) {
            if (*s == '[' && s + 2 < e && lower(s[1]) == 'h' && s[2] == ']') { putn(day * 24 + sec / 3600, 1); hours = 1; }
            else show_quoted(s, q);
            s = q;
            continue;
        }
        while (s + n < e && lower((u8)s[n]) == c) n++;
        switch (c) {
        case 'y': if (n > 2) putn(y, 4); else putn(y % 100, 2); break;
        case 'd': if (n > 2) name3(wd[dt_weekday(day)], n > 3); else putn(d, n); break;
        case 'h': { int h = sec / 3600; if (ampm) h = h % 12 ? h % 12 : 12; putn(h, n > 1 ? 2 : 1); hours = 1; break; }
        case 's': putn(sec % 60, n > 1 ? 2 : 1); hours = 0; break;
        case 'm': {
            const char *t = s + n;      /* minutes after hours or before seconds, else the month */
            while (t < e && *t == ':') t++;
            if (n < 3 && (hours || (t > s + n && lower((u8)*t) == 's'))) { putn(sec / 60 % 60, n); hours = 0; }
            else if (n > 2) name3(mon[m - 1], n > 3);
            else putn(m, n);
            break;
        }
        case 'a':
            if (s + 4 < e && s[2] == '/') { puts_(sec < 43200 ? "AM" : "PM"); n = 5; break; }
            if (s + 2 < e && s[1] == '/') { put(sec < 43200 ? 'A' : 'P'); n = 3; break; }
            /* fallthrough */
        default: for (int i = 0; i < n; i++) put(s[i]);
        }
        s += n;
    }
}
static void group3(const char *ds, int nd, int min, int group, char sep)       /* the whole part's digits */
{
    int w = nd < min ? min : nd;
    for (int i = w - 1; i >= 0; i--) {
        put(i < nd ? ds[nd - 1 - i] : '0');
        if (group && i && i % 3 == 0) put(sep);
    }
}
static void number_part(const char *s, const char *e, struct dec v, int neg, char point)
{
    int iz = 0, dz = 0, dn = 0, dot = 0, group = 0, pct = 0, th = 0, sci = 0, ez = 0, any = 0;
    const char *lastd = 0;
    for (const char *p = s; p < e; ) {
        const char *q = quoted(p, e);
        if (q) { p = q; continue; }
        if (*p == '0' || *p == '#' || *p == '?') {
            any = 1;
            if (sci) ez++;
            else if (dot) { dn++; if (*p != '#') dz = dn; }
            else { if (*p == '0') iz++; if (th) { group = 1; th = 0; } }
            lastd = p;
        } else if (*p == '.') dot = 1;
        else if (*p == ',' && lastd) th++;
        else if (*p == '%') pct++;
        else if ((*p == 'E' || *p == 'e') && p + 1 < e && (p[1] == '+' || p[1] == '-')) { sci = p[1]; p++; }
        p++;
    }
    int ex = 0;
    v.e = (short)(v.m ? v.e + 2 * pct - 3 * th : 0);
    if (sci && v.m) {
        int w = iz > 1 ? iz : 1;
        ex = dec_ndig(v.m) + v.e - w;
        v.e = (short)(v.e - ex);
        dec_round(&v, dn, 0);
        if (dec_ndig(v.m) + v.e > w) { v.e--; ex++; }
    } else dec_round(&v, dn, 0);
    dec_strip(&v);
    /* the digits: the whole part, the decimals */
    char ds[24];
    int nd = 0, X = 0;
    if (v.m) {
        char r[24];
        u64 m = v.m;
        while (m) {                     /* (nine digits at a time: 32-bit divisions) */
            unsigned lo = (unsigned)(m % 1000000000u);
            m /= 1000000000u;
            for (int i = 0; i < 9 && (m || lo); i++) { r[nd++] = (char)('0' + lo % 10); lo /= 10; }
        }
        for (int i = 0; i < nd; i++) ds[i] = r[nd - 1 - i];
        X = nd + v.e;                   /* digits before the point */
    }
    if (neg && v.m) put('-');
    int done = 0, sep = point == ',' ? ' ' : ',';
    if (!any && !dot) done = 1;
    for (const char *p = s; p < e; ) {
        const char *q = quoted(p, e);
        if (q) { show_quoted(p, q); p = q; continue; }
        if (*p == '0' || *p == '#' || *p == '?' || (*p == '.' && !done)) {
            if (!done) {
                done = 1;
                if (X > 60) { char t[40]; dec_text(&v, 15, point, t); puts_(t + (t[0] == '-')); }
                else {
                    char wh[80];
                    int k = 0;
                    for (; k < X && k < (int)sizeof wh; k++) wh[k] = k < nd ? ds[k] : '0';
                    group3(wh, k, iz, group, (char)sep);
                    int last = nd - X > dz ? nd - X : dz;       /* decimals to show */
                    if (dot && (last > 0 || dn)) {
                        if (last > 0) put(point);
                        for (int i = 0; i < last; i++) { int j = X + i; put(j >= 0 && j < nd ? ds[j] : '0'); }
                    } else if (dot) put(point);
                }
            }
            p++;
            continue;
        }
        if (*p == '.' || (*p == ',' && lastd)) { p++; continue; }
        if (sci && (*p == 'E' || *p == 'e') && p + 1 < e && (p[1] == '+' || p[1] == '-')) {
            put('E');
            if (ex < 0) put('-');
            else if (sci == '+') put('+');
            putn(ex < 0 ? -ex : ex, ez);
            p += 2;
            while (p < e && (*p == '0' || *p == '#')) p++;
            continue;
        }
        put(*p++);
    }
}
static unsigned colour_of(const char *s, const char *e)         /* [Red] and its family */
{
    static const struct { const char *n; unsigned c; } t[] = { { "red]", 0xC00000 }, { "blue]", 0x0000C0 }, { "green]", 0x008000 },
        { "black]", 0 }, { "white]", 0xFFFFFF }, { "yellow]", 0xC0A000 }, { "cyan]", 0x008080 }, { "magenta]", 0xA000A0 } };
    if (s < e && *s == '[')
        for (int i = 0; i < 8; i++) {
            int k = 0;
            while (t[i].n[k] && s + 1 + k < e && lower((u8)s[1 + k]) == t[i].n[k]) k++;
            if (!t[i].n[k]) return 0x01000000u | t[i].c;
        }
    return 0;
}
int nf_format(const char *code, const struct val *v, char point, char *o, int cap, unsigned *colour)
{
    O = o;
    no = 0;
    ocap = cap;
    if (colour) *colour = 0;
    const char *sec[4], *end[4], *p = code;
    int ns = 0;
    while (ns < 4) {                    /* the sections: over 0; under; 0; text */
        const char *q, *all = code + strlen(code);
        sec[ns] = p;
        while (*p && *p != ';') p = (q = quoted(p, all)) ? q : p + 1;
        end[ns++] = p;
        if (!*p) break;
        p++;
    }
    if (v->t == VT_BOOL) puts_(v->i ? "TRUE" : "FALSE");
    else if (v->t == VT_ERR) puts_(fx_errname[v->i]);
    else if (v->t == VT_STR) {
        const char *s = 0, *e = 0;
        if (ns == 4) { s = sec[3]; e = end[3]; }
        else for (const char *x = code; x < end[ns - 1]; x++) if (*x == '@') { s = sec[ns - 1]; e = end[ns - 1]; }
        if (!s) for (int i = 0; i < v->len; i++) put(v->s[i]);
        else {
            if (colour) *colour = colour_of(s, e);
            while (s < e) {
                const char *q = quoted(s, e);
                if (q) { show_quoted(s, q); s = q; continue; }
                if (*s == '@') for (int i = 0; i < v->len; i++) put(v->s[i]);
                else put(*s);
                s++;
            }
        }
    } else if (v->t == VT_NUM) {
        int k = 0, neg = v->neg;
        struct dec d = v->d;
        if (neg && ns > 1) { k = 1; neg = 0; }
        else if (!d.m && ns > 2) k = 2;
        d.neg = 0;
        const char *s = sec[k], *e = end[k];
        if (colour) *colour = colour_of(s, e);
        const char *g = s;
        while (g < e && *g == '[') { const char *q = quoted(g, e); if (!q || g[1] == '$') break; g = q; }
        if (g < e && (lower((u8)*g) == 'g' || *g == '@')) {     /* General: 10 digits with decimals, whole numbers whole */
            char t[40];
            dec_strip(&d);
            dec_text(&d, d.e >= 0 || dec_ndig(d.m) + d.e > 10 ? 15 : 10, point, t);
            if (neg) put('-');
            puts_(t);
        } else if (isdate(s, e)) { if (neg || v->neg) puts_("######"); else date_part(s, e, &d); }
        else number_part(s, e, d, neg, point);
    }
    o[no] = 0;
    return no;
}

/* ================================================================ typed text */
static int isd(int c) { return c >= '0' && c <= '9'; }
int nf_number(const char *s, int n, char point, struct dec *d)
{
    char t[72];
    int i = 0, k = 0, neg = 0, digits = 0, run = 0, groups = 0, comma = 0, err;
    if (i < n && (s[i] == '-' || s[i] == '+')) neg = s[i++] == '-';
    if (n - i > 64 || i >= n) return 0;
    char other = point == '.' ? ',' : 0;
    for (; i < n; i++) {
        int c = (u8)s[i];
        if (isd(c)) { t[k++] = (char)c; digits++; run++; continue; }
        int w = c == ' ' ? 1 : c == 0xC2 && i + 1 < n && (u8)s[i + 1] == 0xA0 ? 2 : c == other && other ? 1 : 0;
        if (w && digits && (groups ? run == 3 : run < 4)) {     /* a thousands separator: groups of three */
            int j = i + w, g = 0;
            while (j + g < n && isd((u8)s[j + g])) g++;
            if (g == 3) { groups++; run = 0; comma |= c == ','; i += w - 1; continue; }
        }
        break;
    }
    if (groups && run != 3) return 0;
    if (i < n && (s[i] == point || (s[i] == ',' && !comma))) {      /* (3,5 typed where the point is .) */
        t[k++] = '.';
        for (i++; i < n && isd((u8)s[i]); i++) { t[k++] = s[i]; digits++; }
    }
    if (!digits) return 0;
    if (i < n && (s[i] == 'e' || s[i] == 'E')) {
        t[k++] = 'E';
        i++;
        if (i < n && (s[i] == '-' || s[i] == '+')) t[k++] = s[i++];
        if (i >= n || !isd((u8)s[i])) return 0;
        for (; i < n && isd((u8)s[i]); i++) t[k++] = s[i];
    }
    if (i != n || dec_parse(t, k, '.', d, &err) != k || err) return 0;
    if (d->m && neg) d->neg = 1;
    return 1;
}
static int num2(const char *s, int n, int *i, int max)  /* up to max digits at s[*i] -> the number, -1 none */
{
    int v = 0, k = 0;
    while (*i < n && k < max && isd((u8)s[*i])) { v = v * 10 + s[(*i)++] - '0'; k++; }
    return k ? v : -1;
}
static int time_at(const char *s, int n, int i, struct dec *f)  /* h:mm[:ss] to the end -> 1 */
{
    int h = num2(s, n, &i, 4), m, c = 0;
    if (h < 0 || i >= n || s[i] != ':') return 0;
    i++;
    int at = i;
    m = num2(s, n, &i, 2);
    if (m < 0 || m > 59 || i - at != 2) return 0;
    if (i < n && s[i] == ':') { i++; at = i; c = num2(s, n, &i, 2); if (c < 0 || c > 59 || i - at != 2) return 0; }
    if (i != n) return 0;
    struct dec k = dec_of(86400);
    *f = dec_of(h * 3600 + m * 60 + c);
    dec_div(f, &k);
    return 1;
}
int nf_input(const char *s, int n, char point, struct val *v)
{
    int a = 0, fmt = FMT_GENERAL;
    const char *s0 = s;
    int n0 = n;
    while (a < n && (s[a] == ' ' || s[a] == '\t')) a++;
    s += a;
    n -= a;
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) n--;
    if (!n) { if (n0) { v_str(v, s0, n0); return fmt; } v_empty(v); return fmt; }
    int c = (u8)s[0];
    if (isd(c) || c == '-' || c == '+' || c == '.' || c == ',') {
        int pct = s[n - 1] == '%', m = n - pct;
        while (pct && m && s[m - 1] == ' ') m--;
        if (nf_number(s, m, point, &v->d)) {
            v->t = VT_NUM;
            if (pct && v->m) v->d.e = (short)(v->d.e - 2);
            if (pct) { for (int i = 0; i < m; i++) if (s[i] == point || s[i] == ',') return FMT_PCT2; return FMT_PCT; }
            return fmt;
        }
        int i = 0, x = num2(s, n, &i, 4), w = i;
        if (x >= 0 && i < n && (s[i] == '-' || s[i] == '/' || s[i] == '.')) {   /* 2026-12-24, 24/12/2026, 24.12.2026 */
            char sep = s[i++];
            int y = num2(s, n, &i, 2), ok = i < n && s[i] == sep && y > 0;
            int at = ++i, z = ok ? num2(s, n, &i, 4) : -1, zw = i - at, yy = x, mm = y, dd = z;
            if (w <= 2 && zw == 4) { yy = z; dd = x; if (mm > 12 && dd <= 12) { mm = x; dd = y; } }
            else if (w != 4 || zw > 2) ok = 0;
            struct dec f = dec_of(0);
            int timed = 0;
            if (ok && i < n) { while (i < n && (s[i] == ' ' || s[i] == 'T')) i++; ok = timed = time_at(s, n, i, &f); }
            if (ok && z > 0 && yy >= 1900 && yy <= 9999 && mm >= 1 && mm <= 12 && dd >= 1 && dd <= 31) {
                int day = dt_days(yy, mm, dd), y2, m2, d2;
                dt_date(day, &y2, &m2, &d2);
                if (m2 == mm && d2 == dd) {     /* (no 30 February) */
                    v_int(v, day);
                    if (timed) dec_add(&v->d, &f);
                    return timed ? FMT_DATETIME : FMT_DATE;
                }
            }
        }
        if (time_at(s, n, 0, &v->d)) { v->t = VT_NUM; return FMT_TIME; }
    } else if ((c == 't' || c == 'T' || c == 'f' || c == 'F') && (n == 4 || n == 5)) {
        const char *w = n == 4 ? "true" : "false";
        int i = 0;
        while (i < n && lower((u8)s[i]) == w[i]) i++;
        if (i == n) { v_bool(v, n == 4); return fmt; }
    } else if (c == '#') {
        for (int e = 1; e < E_N; e++) if ((int)strlen(fx_errname[e]) == n && !strncmp(s, fx_errname[e], (size_t)n)) { v_err(v, e); return fmt; }
    }
    v_str(v, s0, n0);
    return fmt;
}
