/* SPDX-License-Identifier: GPL-2.0-only */
/* Fill series (DESIGN D127 6.1): each column (or row) of an area goes on as its first filled cells began. Numbers by
 * their step, dates by days, months or years, the names of days and months, a text that ends in a number; anything else,
 * formulas too, is repeated. fx.h. No recursion, nothing big on the stack. */
#include "fx.h"

static const char *const names[19] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October",
    "November", "December", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday" };
enum { S_REPEAT, S_STEP, S_MONTHS, S_NAME, S_COUNT };

struct lane {                           /* the cells a series goes through: i the n-th one that is not passed over */
    const struct book *b;
    int sh, right, line, from, to;
};
static int skip(const struct lane *l, int at)   /* rows a filter hides, cells under a merged one */
{
    int r = l->right ? l->line : at, c = l->right ? at : l->line;
    return bk_filtered(l->b->sh[l->sh], r) || bk_under(l->b->sh[l->sh], r, c);
}
static const struct cell *get(const struct lane *l, int at) { return bk_cell(l->b, l->sh, l->right ? l->line : at, l->right ? at : l->line); }
static int next(const struct lane *l, int at) { do at++; while (at <= l->to && skip(l, at)); return at; }
static int has(const struct cell *k) { return k && (k->f || k->v.t != VT_EMPTY); }

static int mdays(int y, int m) { return m == 2 ? 28 + ((y % 4 == 0 && y % 100) || y % 400 == 0) : 30 + ((m + (m > 7)) & 1); }
/* months since year 0 and the day of a whole date -> 1 */
static int date_of(const struct dec *d, int *mon, int *day)
{
    int v, y, m;
    if (!dec_toint(d, &v) || v < 61 || v > 2958465) return 0;   /* (before March 1900 the calendar of the files is not the real one) */
    dt_date(v, &y, &m, day);
    *mon = y * 12 + m - 1;
    return 1;
}
/* one of the names, whole or its first three letters -> its number, -1; *how: 1 short, 2 all capitals, 4 all small */
static int name_of(const char *s, int n, int *how)
{
    for (int i = 0; i < 19; i++) {
        int l = (int)strlen(names[i]);
        if ((n != l && n != 3) || bk_textpos(s, n, names[i], n, 0)) continue;
        *how = (n != l) | (s[1] < 'a' ? 2 : s[0] >= 'a' ? 4 : 0);
        return i;
    }
    return -1;
}
/* the number a text ends in (nine digits at most): where it begins, 0 none */
static int tail_of(const char *s, int n, int *v)
{
    int i = n;
    while (i > 0 && n - i < 9 && s[i - 1] >= '0' && s[i - 1] <= '9') i--;
    if (i == n || (i > 0 && s[i - 1] >= '0' && s[i - 1] <= '9')) return -1;
    for (*v = 0, n = i; s[n]; n++) *v = *v * 10 + s[n] - '0';
    return i;
}

/* what the first cells (n of them) say -> S_*; the step: dstep, or istep */
static int plan(const struct lane *l, int n, struct dec *dstep, int *istep)
{
    const struct cell *k = get(l, l->from), *q;
    int at, i, a, b, x, y;
    *istep = 1;
    *dstep = dec_of(1);
    for (i = 0, at = l->from; i < n; i++, at = next(l, at)) if ((q = get(l, at))->f || q->v.t != k->v.t) return S_REPEAT;
    if (k->v.t == VT_NUM) {
        if (n == 1) return S_STEP;
        int months = nf_isdate(l->b->fmt[l->b->style[k->style].fmt]) && date_of(&k->v.d, &a, &x), even = 1, top = 0, mstep = 0;
        struct dec p = k->v.d, d;
        for (i = 1, at = next(l, l->from), top = months ? x : 0; i < n; i++, at = next(l, at)) {
            q = get(l, at);
            d = q->v.d;
            if (dec_sub(&d, &p)) return S_REPEAT;
            if (i == 1) *dstep = d;
            else if (dec_cmp(&d, dstep)) even = 0;
            p = q->v.d;
            if (months && date_of(&p, &b, &y)) {        /* the same day, or its month's last one when it has no such day */
                if (i == 1) mstep = b - a;
                int last = mdays(b / 12, b % 12 + 1), want = top > last ? last : top;
                if (!mstep || b - a != mstep || y != want) months = 0;
                a = b;
            } else months = 0;
        }
        if (months) { *istep = mstep; return S_MONTHS; }
        return even ? S_STEP : S_REPEAT;
    }
    if (k->v.t != VT_STR) return S_REPEAT;
    int how, base, len, first = name_of(k->v.s, k->v.len, &how), kind = first >= 0 ? S_NAME : S_COUNT;
    if (kind == S_COUNT && (base = tail_of(k->v.s, k->v.len, &first)) < 0) return S_REPEAT;
    int of = first < 12 ? 12 : 7, prev = first;
    for (i = 1, at = next(l, l->from); i < n; i++, at = next(l, at)) {
        q = get(l, at);
        if (kind == S_NAME) {
            x = name_of(q->v.s, q->v.len, &len);
            if (x < 0 || (x < 12) != (first < 12)) return S_REPEAT;
            a = (x - prev + of) % of;
        } else {
            if (tail_of(q->v.s, q->v.len, &x) != base || memcmp(q->v.s, k->v.s, (unsigned)base)) return S_REPEAT;
            a = x - prev;
        }
        if (i == 1) *istep = a;
        else if (a != *istep) return S_REPEAT;
        prev = x;
    }
    return kind;
}

static int put(struct book *b, const struct lane *l, int at, const struct val *v, int style)
{
    return bk_set(b, l->sh, l->right ? l->line : at, l->right ? at : l->line, v, 0, 0, style);
}

/* one column or row -> how many cells it filled, -errno */
static int lane(struct book *b, const struct lane *l, char *t)
{
    int n = 0, at, last = l->from, done = 0, istep, e = 0;
    for (at = l->from; at <= l->to && has(get(l, at)); at = next(l, at)) n++, last = at;
    if (!n || at > l->to) return 0;
    struct dec step;
    int kind = plan(l, n, &step, &istep), src = l->from;
    struct val v = get(l, last)->v;     /* (its text stays the cell's own: that cell is not written) */
    const char *s = v.s;
    int mon = 0, day = 0, x = 0, how = 0, base = 0, wide = 0;
    if (kind == S_MONTHS) { int d; date_of(&v.d, &mon, &d); date_of(&get(l, l->from)->v.d, &x, &day); }
    else if (kind == S_NAME) { x = name_of(s, v.len, &how); name_of(get(l, src)->v.s, get(l, src)->v.len, &how); }     /* (written as the first: May is short and whole) */
    else if (kind == S_COUNT) base = tail_of(s, v.len, &x), wide = v.len - base;
    for (; at <= l->to && !e; at = next(l, at), src = next(l, src), done++) {
        const struct cell *k = get(l, src);     /* (its look; a repeated one: the cell itself, n before) */
        int style = k ? k->style : 0;
        if (kind == S_REPEAT) {
            struct area a = { l->sh, l->right ? l->line : src, l->right ? src : l->line, 0, 0 };
            a.r1 = a.r0, a.c1 = a.c0;
            e = bk_copy(b, b, &a, l->sh, l->right ? l->line : at, l->right ? at : l->line, 1, 1);
            continue;
        }
        if (kind == S_STEP) { if (dec_add(&v.d, &step)) return -ERANGE; }
        else if (kind == S_MONTHS) {
            mon += istep;
            if (mon < 1901 * 12 || mon >= 10000 * 12) return -ERANGE;
            int m = mdays(mon / 12, mon % 12 + 1);
            v.d = dec_of(dt_days(mon / 12, mon % 12 + 1, day < m ? day : m)), v.t = VT_NUM;
        } else if (kind == S_NAME) {
            x = x < 12 ? (x + istep) % 12 : 12 + (x - 12 + istep) % 7;
            strcpy(t, names[x]);
            if (how & 1) t[3] = 0;
            for (int i = 0; t[i]; i++) if (how & 2) t[i] = (char)(t[i] & ~32); else if (how & 4) t[i] = (char)(t[i] | 32);
        } else {
            x += istep;
            if (x < 0 || x > 999999999) return -ERANGE;
            if (base + 11 > FX_STR) return -E2BIG;
            memcpy(t, s, (unsigned)base);
            int w = base + wide, y = x;         /* (its zeros kept: 08, 09, 10) */
            for (int lim = 1, i = 0; i < 9; i++, lim *= 10) if (x >= lim && i + 1 > wide) w = base + i + 1;
            for (t[w] = 0; w > base; y /= 10) t[--w] = (char)('0' + y % 10);
        }
        if (kind >= S_NAME) { memset(&v, 0, sizeof v); v.t = VT_STR; v.s = t; v.len = (short)strlen(t); }
        e = put(b, l, at, &v, style);
    }
    return e ? e : done;
}
/* the empty cells of an area go on as the filled ones before them began; right: along the rows. Inside a step (bk_begin)
 * -> how many were filled, -errno (-ERANGE: a number or date ran out: what came before it stays) */
int bk_series(struct book *b, const struct area *a, int right)
{
    char *t = malloc(FX_STR + 1);
    if (!t) return -ENOMEM;
    int n = 0, k = 0, rows, cols;
    bk_extent(b, a->sh, &rows, &cols);  /* (a column or row past the last used one has nothing to go on from) */
    struct lane l = { b, a->sh, right, 0, right ? a->c0 : a->r0, right ? a->c1 : a->r1 };
    int end = right ? a->r1 : a->c1, used = (right ? rows : cols) - 1;
    for (l.line = right ? a->r0 : a->c0; k >= 0 && l.line <= end && l.line <= used; l.line++) {
        struct lane m = l;
        if (right && bk_filtered(b->sh[a->sh], l.line)) continue;
        while (m.from <= m.to && skip(&m, m.from)) m.from++;
        if (m.from <= m.to && (k = lane(b, &m, t)) > 0) n += k;
    }
    free(t);
    return k < 0 ? k : n;
}
