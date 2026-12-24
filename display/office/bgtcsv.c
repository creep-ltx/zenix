/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith Budget: a bank's statement read, the transactions written, both as CSV (bgt.h; docs/d127-office.md 18).
 * A statement is whatever a bank's page gives: lines of words before the headings, `;` `,` or a tab between the
 * fields, UTF-8 or Latin-1, days and amounts written the Swedish or the English way. The columns are found by their
 * headings, else by what they hold. The file is untrusted: nothing is read past it, a line has at most 32 fields. */
#include "bgt.h"

#define NF 32
#define SAMPLE 200
struct fld { const char *p; int n; };
/* the line at *pp (before end) cut into fields -> how many (more than NF: the rest left out); *pp after it. A field
 * in quotes: p after the first quote, n up to the last (a quote written twice inside stays twice) */
static int row(const char **pp, const char *end, char sep, struct fld *f)
{
    const char *p = *pp;
    int n = 0;
    for (;;) {
        const char *s = p;
        int len;
        if (p < end && *p == '"') {
            s = ++p;
            while (p < end && (*p != '"' || (p + 1 < end && p[1] == '"' && ++p))) p++;
            len = (int)(p - s);
            if (p < end) p++;
            while (p < end && *p != sep && *p != '\n') p++;     /* (anything after the quote: dropped) */
        } else {
            while (p < end && *p != sep && *p != '\n') p++;
            len = (int)(p - s);
            while (len && (s[len - 1] == '\r' || s[len - 1] == ' ')) len--;
        }
        while (len && *s == ' ') s++, len--;
        if (n < NF) { f[n].p = s; f[n].n = len; n++; }
        if (p >= end) break;
        if (*p++ == '\n') break;
    }
    *pp = p;
    return n;
}
static int utf8_ok(const u8 *p, unsigned n)
{
    for (unsigned i = 0; i < n; ) {
        u8 c = p[i];
        int k = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
        if (k < 0 || i + (unsigned)k + 1 > n) return 0;
        for (int j = 1; j <= k; j++) if ((p[i + j] & 0xC0) != 0x80) return 0;
        i += (unsigned)k + 1;
    }
    return 1;
}
/* a field as a note: quotes written twice once, spaces in a row once, Latin-1 made UTF-8 -> its length */
static int text_of(const struct fld *f, int latin, char *o, int cap)
{
    int k = 0, sp = 0;
    for (int i = 0; i < f->n && k < cap - 3; i++) {   /* (cap: three more than the longest) */
        u8 c = (u8)f->p[i];
        if (c == '"' && i + 1 < f->n && f->p[i + 1] == '"') i++;
        if (c < ' ' || c == 0x7F) c = ' ';
        if (c == ' ') { if (sp || !k) continue; sp = 1; }
        else sp = 0;
        if (latin && c >= 0x80) {
            if (c < 0xA0) c = '?';      /* (Windows' own signs: not Latin-1) */
            else { o[k++] = (char)(0xC0 | c >> 6); c = (u8)(0x80 | (c & 63)); }
        }
        o[k++] = (char)c;
    }
    if (k > cap - 4) { k = cap - 4; while (k && ((u8)o[k] & 0xC0) == 0x80) k--; }       /* (cut at a whole character) */
    while (k && o[k - 1] == ' ') k--;
    o[k] = 0;
    return k;
}
static int head_has(const struct fld *f, int latin, const char *what)
{
    char t[80];
    struct fld g = *f;
    if (g.n > 60) g.n = 60;
    text_of(&g, latin, t, sizeof t);
    return bg_has(t, what);
}
static int col_named(const struct fld *f, int n, int latin, const char *const *names, int but1, int but2)
{
    for (int k = 0; names[k]; k++)
        for (int c = 0; c < n; c++)
            if (c != but1 && c != but2 && head_has(&f[c], latin, names[k]) && !head_has(&f[c], latin, "saldo") && !head_has(&f[c], latin, "balance")) return c;
    return -1;
}
static int any_date(const struct fld *f) { int d; return bg_filedate(f->p, f->n, 0, &d) || bg_filedate(f->p, f->n, 1, &d) || bg_filedate(f->p, f->n, 2, &d); }
static int is_amount(const struct fld *f, s64 *v)
{
    int digits = 0;
    for (int i = 0; i < f->n; i++) digits += f->p[i] >= '0' && f->p[i] <= '9';
    return digits && digits <= 15 && bg_amount(f->p, f->n, 2, ',', v, 0);
}
static unsigned fnv(unsigned h, const char *p, int n)
{
    for (int i = 0; i < n; i++) { u8 c = (u8)p[i]; if (c >= 'A' && c <= 'Z') c += 32; h = (h ^ c) * 0x01000193u; }
    return h;
}

int bg_import(struct budget *b, char *data, unsigned n, int acct, int def, struct bg_imp *r)
{
    static const char *const dn[] = { "bokf", "transaktionsda", "datum", "date", "dag", 0 };
    static const char *const an[] = { "belopp", "amount", "summa", 0 };
    static const char *const tn[] = { "text", "beskrivning", "description", "rubrik", "meddelande", "mottagare", "namn", "name", "referens", "specifikation",
                                      "message", "payee", "details", "transaktion", 0 };
    struct fld f[NF];
    const char *p = data, *end, *start = 0, *q;
    int latin, nf, dc = -1, ac = -1, tc = -1, lines = 0, cnt[3] = { 0, 0, 0 };
    unsigned hash = 0x811C9DC5u;
    char sep;
    memset(r, 0, sizeof *r);
#define NO(w) do { snprintf(r->why, sizeof r->why, "%s", w); return -EINVAL; } while (0)
    if (n >= 2 && ((u8)p[0] == 0xFF || (u8)p[0] == 0xFE) && ((u8)p[1] == 0xFE || (u8)p[1] == 0xFF)) NO("the file is UTF-16: save it as UTF-8 or as plain CSV");
    if (n >= 3 && (u8)p[0] == 0xEF && (u8)p[1] == 0xBB && (u8)p[2] == 0xBF) { p += 3; n -= 3; }
    end = p + n;
    if (n >= 4 && !memcmp(p, "PK\3\4", 4)) NO("this is a zip file or an Excel document, not CSV: save it as CSV in the bank's page");
    for (unsigned i = 0; i < n; i++) if (!p[i]) NO("this is not a text file");
    latin = !utf8_ok((const u8 *)p, n);
    /* the sign between the fields: the one most lines have */
    for (q = p; q < end && lines < 30; lines++) {
        int in = 0, got[3] = { 0, 0, 0 };
        for (; q < end && *q != '\n'; q++) {
            if (*q == '"') in = !in;
            else if (in) continue;
            else if (*q == ';') got[0] = 1;
            else if (*q == '\t') got[1] = 1;
            else if (*q == ',') got[2] = 1;
        }
        if (q < end) q++;
        for (int i = 0; i < 3; i++) cnt[i] += got[i];
    }
    sep = cnt[0] * 2 >= lines && cnt[0] >= cnt[1] ? ';' : cnt[1] * 2 >= lines && cnt[1] ? '\t' : ',';
    /* the headings: a line naming a day and an amount; else the first line that has both */
    lines = 0;
    for (q = p; q < end && lines < 40 && !start; lines++) {
        nf = row(&q, end, sep, f);
        int d = col_named(f, nf, latin, dn, -1, -1), a = d < 0 ? -1 : col_named(f, nf, latin, an, d, -1);
        if (d >= 0 && a >= 0 && !any_date(&f[d])) {
            dc = d;
            ac = a;
            tc = col_named(f, nf, latin, tn, d, a);
            start = q;
            for (int i = 0; i < nf; i++) hash = fnv(hash, f[i].p, f[i].n), hash = fnv(hash, "|", 1);
            break;
        }
    }
    if (!start) {
        lines = 0;
        for (q = p; q < end && lines < 40 && !start; lines++) {
            const char *at = q;
            s64 v;
            nf = row(&q, end, sep, f);
            for (int i = 0; i < nf && !start; i++) {
                if (!any_date(&f[i])) continue;
                for (int k = 0; k < nf; k++) if (k != i && !any_date(&f[k]) && is_amount(&f[k], &v)) { start = at; dc = i; break; }
            }
        }
        if (!start) NO("no column of days and no column of amounts were found in the file");
        hash = fnv(hash, &sep, 1);
    }
    /* a look at the first lines: the days' order, the amounts' column and decimal sign, the text's column */
    int order = 1, yfirst = 0, ylast = 0, mfirst = 0, dfirst = 0, dash2 = 0, comma = 0, point = 0, rows = 0, isnum[NF], neg[NF], tlen[NF];
    s64 prev[NF], pamt[NF];
    int bal[NF];
    memset(isnum, 0, sizeof isnum);
    memset(neg, 0, sizeof neg);
    memset(tlen, 0, sizeof tlen);
    memset(bal, 0, sizeof bal);
    for (q = start; q < end && rows < SAMPLE; ) {
        s64 v[NF];
        u8 ok[NF];
        nf = row(&q, end, sep, f);
        if (dc >= nf || !any_date(&f[dc])) continue;
        int v3[3], l3[3];
        char ds;
        if (bg_dateparts(f[dc].p, f[dc].n, v3, l3, &ds) == 3 && l3[0] <= 2) {   /* (not a year of four digits first) */
            if (v3[0] > 31) yfirst++;
            else if (v3[0] > 12) dfirst++;
            if (v3[1] > 12) mfirst++;
            if (l3[2] == 4 || v3[2] > 31) ylast++;
            else if (ds == '-') dash2++;
        }
        for (int i = 0; i < nf; i++) {
            ok[i] = 0;
            if (i == dc) continue;
            if (is_amount(&f[i], &v[i]) && !any_date(&f[i])) {
                ok[i] = 1;
                isnum[i]++;
                for (int k = f[i].n; k-- > 0 && k >= f[i].n - 4; ) {
                    if (f[i].p[k] == ',' && k >= f[i].n - 3) { comma++; break; }
                    if (f[i].p[k] == '.' && k >= f[i].n - 3) { point++; break; }
                }
                if (v[i] < 0) neg[i]++;
            } else tlen[i] += f[i].n;
        }
        /* a column that goes up and down by another's numbers is the balance after each line */
        for (int i = 0; i < nf && rows; i++) for (int k = 0; k < nf; k++) {
            if (i == k || !ok[i] || !ok[k]) continue;
            s64 dlt = v[i] - prev[i];
            if (dlt < 0) dlt = -dlt;
            s64 a1 = v[k] < 0 ? -v[k] : v[k], a2 = pamt[k] < 0 ? -pamt[k] : pamt[k];
            if (dlt && (dlt == a1 || dlt == a2)) bal[i]++;
        }
        for (int i = 0; i < nf; i++) { prev[i] = ok[i] ? v[i] : 0; pamt[i] = prev[i]; }
        rows++;
    }
    if (!rows) NO("no line with a day and an amount was found in the file");
    order = yfirst || (dash2 && !ylast && !mfirst) ? 0 : mfirst && !dfirst ? 2 : 1;      /* 26-12-24 is Sweden's; 24.12.26, 24/12/2026; 12/24/2026 */
    if (ac < 0) {
        for (int i = 0; i < NF && ac < 0; i++) if (isnum[i] * 10 >= rows * 9 && neg[i] && (rows < 3 || bal[i] * 2 < rows)) ac = i;
        for (int i = 0; i < NF && ac < 0; i++) if (isnum[i] * 10 >= rows * 9 && (rows < 3 || bal[i] * 2 < rows)) ac = i;
        for (int i = 0; i < NF && ac < 0; i++) if (isnum[i] * 10 >= rows * 9) ac = i;
        if (ac < 0) NO("no column of amounts was found in the file");
    }
    if (tc < 0) { int best = 0; for (int i = 0; i < NF; i++) if (i != dc && i != ac && tlen[i] > best) { best = tlen[i]; tc = i; } }
    char pt = comma >= point ? ',' : '.';
    /* where to */
    int known = -1;
    for (int i = 0; i < BG_N(b, BO_BANK); i++) if (BG_BANK(b)[i].hash == hash) known = i;
    if (!acct) acct = known >= 0 && bg_acct_ok(b, BG_BANK(b)[known].acct) ? BG_BANK(b)[known].acct : def;
    if (!bg_acct_ok(b, acct)) NO("there is no account to put the lines on");
    r->acct = acct;
    for (q = start; q < end; ) {
        char note[BG_NOTE + 4];
        struct bg_txn t;
        int sign;
        nf = row(&q, end, sep, f);
        if (nf == 1 && !f[0].n) continue;
        if (dc >= nf || ac >= nf || !bg_filedate(f[dc].p, f[dc].n, order, &t.day) || !bg_amount(f[ac].p, f[ac].n, b->decimals, pt, &t.amt, &sign)) { r->bad++; continue; }
        if (t.day < BG_DAY0) { r->bad++; continue; }
        r->rows++;
        note[0] = 0;
        if (tc >= 0 && tc < nf) text_of(&f[tc], latin, note, sizeof note);
        /* there already? each line of before stands for one line of the file */
        struct bg_txn *x = BG_TXN(b);
        int dup = 0;
        for (int i = bg_first(b, t.day); i < BG_N(b, BO_TXN) && x[i].day == t.day; i++)
            if (!(x[i].flags & BT_TMP) && x[i].amt == t.amt && x[i].acct == acct && !x[i].to && !strcmp(bg_note(b, x[i].note), note)) { x[i].flags |= BT_TMP; dup = 1; break; }
        if (dup) { r->dup++; continue; }
        t.cat = (u16)bg_rule_for(b, note);
        t.acct = (u8)acct;
        t.to = 0;
        t.flags = BT_BANK;
        int at = bg_txn_add(b, &t, note);
        if (at < 0) { if (at == -ENOMEM || at == -ENOSPC) { snprintf(r->why, sizeof r->why, "%s", at == -ENOSPC ? "a document holds a million transactions" : "not enough memory"); break; } r->bad++; r->rows--; continue; }
        BG_TXN(b)[at].flags |= BT_TMP;
        if (t.cat) r->ruled++;
        if (!r->added || t.day < r->first) r->first = t.day;
        if (!r->added || t.day > r->last) r->last = t.day;
        r->added++;
    }
    for (int i = 0; i < BG_N(b, BO_TXN); i++) BG_TXN(b)[i].flags &= (u8)~BT_TMP;
    if (r->why[0]) return -ENOMEM;
    if (!r->rows) NO("no line with a day and an amount was found in the file");
    struct bg_bank k = { hash, (u8)acct };
    bg_bank_put(b, known, &k);
    return 0;
}

static int put(char **o, unsigned *n, unsigned *cap, const char *s, int len, char sep, char last)
{
    int quote = 0;
    for (int i = 0; i < len; i++) if (s[i] == sep || s[i] == '"' || s[i] == '\n' || s[i] == '\r') quote = 1;
    unsigned need = *n + (unsigned)len * 2 + 4;
    if (need > *cap) {
        unsigned c = *cap + *cap / 2 + need;
        char *q = realloc(*o, c);
        if (!q) return -ENOMEM;
        *o = q;
        *cap = c;
    }
    char *p = *o + *n;
    if (quote) *p++ = '"';
    for (int i = 0; i < len; i++) { if (s[i] == '"') *p++ = '"'; *p++ = s[i]; }
    if (quote) *p++ = '"';
    *p++ = last;
    *n = (unsigned)(p - *o);
    return 0;
}
int bg_export(const struct budget *b, const int *idx, int n, char sep, char **out)
{
    static const char *const h[6] = { "Date", "Amount", "Category", "Account", "To", "Note" };
    char *o = 0, t[40];
    unsigned len = 0, cap = 0;
    int e = 0;
    if (!idx) n = BG_N(b, BO_TXN);
    for (int i = 0; i < 6 && !e; i++) e = put(&o, &len, &cap, h[i], (int)strlen(h[i]), sep, i == 5 ? '\n' : sep);
    for (int i = 0; i < n && !e; i++) {
        int k = idx ? idx[i] : i;
        if (k < 0 || k >= BG_N(b, BO_TXN)) continue;
        const struct bg_txn *x = &BG_TXN(b)[k];
        const char *c = bg_cat_ok(b, x->cat) ? BG_CAT(b)[x->cat].name : "", *a = bg_acct_ok(b, x->acct) ? BG_ACCT(b)[x->acct].name : "",
                   *to = bg_acct_ok(b, x->to) ? BG_ACCT(b)[x->to].name : "", *s = bg_note(b, x->note);
        e = put(&o, &len, &cap, t, bg_datetext(x->day, t), sep, sep);
        if (!e) e = put(&o, &len, &cap, t, bg_money(x->amt, b->decimals, b->point, 0, t), sep, sep);
        if (!e) e = put(&o, &len, &cap, c, (int)strlen(c), sep, sep);
        if (!e) e = put(&o, &len, &cap, a, (int)strlen(a), sep, sep);
        if (!e) e = put(&o, &len, &cap, to, (int)strlen(to), sep, sep);
        if (!e) e = put(&o, &len, &cap, s, (int)strlen(s), sep, '\n');
    }
    if (e) { free(o); return e; }
    *out = o;
    return (int)len;
}
