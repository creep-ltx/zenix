/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith Budget's part /usr/lib/zenith-office/budget (bgtout.h): a month's or a year's report built as a book of
 * Sheet's (sums as formulas, so the sheet goes on living in Sheet), then written as Sheet's own document, or handed
 * to Sheet's parts: `files` for .xlsx and .ods, `pdf` for paper. A part that loads parts: it carries their tables
 * (zo-filesimp.c, zo-pdfimp.c) and the office core they call. */
#include "bgtout.h"
#include "fx.h"
#include "iff.h"
#include "zdoc.h"
#include "print.h"
#include "../lib/zpart.h"
#include <stdarg.h>

extern const unsigned long filesimp_n, filesimp_hash, pdfimp_n, pdfimp_hash;
extern char *const filesimp_tab[], *const pdfimp_tab[];
static const char *const mname[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };

static struct book *K;
static const struct budget *B;
static int err, st_title, st_head, st_headr, st_money, st_sum, st_sumname, st_day, st_bold;
static void text(int sh, int r, int c, const char *s, int style)
{
    struct val v;
    if (err || !*s) return;
    v_str(&v, s, (int)strlen(s));
    err = bk_put(K, sh, r, c, &v, 0, 0, style);
}
static void amount(int sh, int r, int c, s64 a, int style)
{
    struct val v;
    if (err) return;
    memset(&v, 0, sizeof v);
    v.d.m = (unsigned long long)(a < 0 ? -a : a);
    v.d.e = (short)(a ? -B->decimals : 0);
    v.d.neg = a < 0;
    v.t = VT_NUM;
    err = bk_put(K, sh, r, c, &v, 0, 0, style);
}
static void day(int sh, int r, int c, int d)
{
    struct val v;
    if (err) return;
    v_int(&v, d);
    err = bk_put(K, sh, r, c, &v, 0, 0, st_day);
}
static void formula(int sh, int r, int c, int style, const char *fmt, ...)
{
    char t[80];
    va_list ap;
    if (err) return;
    va_start(ap, fmt);
    vsnprintf(t, sizeof t, fmt, ap);
    va_end(ap);
    err = bk_input(K, sh, r, c, t);
    if (!err) err = bk_style(K, sh, r, c, style);
}
static int style(int fmt, int align, int flags, unsigned bg)
{
    struct style s = { (u16)fmt, (u8)align, (u8)flags, 0, bg };
    int n = bk_mkstyle(K, &s);
    if (n < 0) { err = n; return 0; }
    return n;
}
static void looks(void)
{
    static const char *const mf[4] = { "#,##0", "#,##0.0", "#,##0.00", "#,##0.000" };
    int m = bk_mkfmt(K, mf[B->decimals & 3]), d = bk_mkfmt(K, "yyyy-mm-dd");
    if (m < 0 || d < 0) { err = -ENOMEM; return; }
    st_title = style(0, 0, ST_BOLD, 0);
    st_bold = st_title;
    st_head = style(0, 1, ST_BOLD | ST_LINE_B, 0x01E4E8EE);
    st_headr = style(0, 3, ST_BOLD | ST_LINE_B, 0x01E4E8EE);
    st_money = style(m, 0, 0, 0);
    st_sum = style(m, 0, ST_BOLD | ST_LINE_T, 0);
    st_sumname = style(0, 0, ST_BOLD | ST_LINE_T, 0);
    st_day = style(d, 1, 0, 0);
}
static char col(int c) { return (char)('A' + c); }
/* the transactions of day0 .. day1 on sheet sh from row r on -> the row after them */
static int lines(int sh, int r, int day0, int day1)
{
    static const char *const h[5] = { "Day", "Amount", "Category", "Account", "Note" };
    char t[BG_NAME + 4];
    const struct bg_txn *x = BG_TXN(B);
    for (int i = 0; i < 5; i++) text(sh, r, i, h[i], i == 1 ? st_headr : st_head);
    r++;
    for (int i = bg_first(B, day0); i < BG_N(B, BO_TXN) && x[i].day <= day1 && !err; i++, r++) {
        day(sh, r, 0, x[i].day);
        amount(sh, r, 1, x[i].amt, st_money);
        if (x[i].to && bg_acct_ok(B, x[i].to)) { snprintf(t, sizeof t, "> %s", BG_ACCT(B)[x[i].to].name); text(sh, r, 2, t, 0); }
        else if (bg_cat_ok(B, x[i].cat)) text(sh, r, 2, BG_CAT(B)[x[i].cat].name, 0);
        if (bg_acct_ok(B, x[i].acct)) text(sh, r, 3, BG_ACCT(B)[x[i].acct].name, 0);
        text(sh, r, 4, bg_note(B, x[i].note), 0);
    }
    return r;
}
static int accounts(int r, int upto, const char *when)
{
    s64 bal[BG_ACCTS];
    int r0;
    bg_balances(B, upto, bal);
    text(0, r, 0, "Accounts", st_head);
    text(0, r, 1, when, st_headr);
    r0 = ++r;
    for (int i = 1; i < BG_N(B, BO_ACCT); i++) if (BG_ACCT(B)[i].used) { text(0, r, 0, BG_ACCT(B)[i].name, 0); amount(0, r++, 1, bal[i], st_money); }
    text(0, r, 0, "Together", st_sumname);
    if (r > r0) formula(0, r, 1, st_sum, "=SUM(B%d:B%d)", r0 + 1, r);
    return r + 1;
}
/* the lines of one kind's categories: each with something in it, its items below it (moved in), what is on none of them */
struct row { u16 cat; u8 sub; };        /* sub 1: a line inside the one above, not in the sums again; 2: the category's own part of it */
static struct row *rows;
static int nrows, rfirst[2], rlast[2];
static int any_in(int i, int ncol, const s64 *v, const s64 *bud)
{
    int nc = BG_N(B, BO_CAT), any = bud[i] != 0;
    for (int k = 0; k < ncol; k++) any |= v[k * nc + i] != 0;
    return any;
}
static void list(int kind, int ncol, const s64 *v, const s64 *bud, int none)
{
    int nc = BG_N(B, BO_CAT);
    rfirst[kind] = nrows;
    for (int i = 1; i < nc; i++) {
        const struct bg_cat *c = &BG_CAT(B)[i];
        if (!c->used || c->kind != kind || c->of) continue;
        int at = nrows++, own = 0;
        for (int k = 1; k < nc; k++) if (BG_CAT(B)[k].used && BG_CAT(B)[k].of == i && any_in(k, ncol, v, bud)) rows[nrows].cat = (u16)k, rows[nrows++].sub = 1;
        for (int k = 0; k < ncol; k++) own |= v[k * nc + i] != 0;
        if (nrows == at + 1 && !any_in(i, ncol, v, bud)) { nrows--; continue; }
        rows[at].cat = (u16)i;
        rows[at].sub = 0;
        if (nrows > at + 1 && own) rows[nrows].cat = (u16)i, rows[nrows++].sub = 2;
    }
    if (kind == BC_EXPENSE && none) rows[nrows].cat = 0, rows[nrows++].sub = 0;
    rlast[kind] = nrows;
}
static void row_name(int r, const struct row *q)
{
    char t[BG_NAME + 4];
    snprintf(t, sizeof t, "%s%s", q->sub ? "   " : "", q->sub == 2 ? "Without an item" : q->cat ? BG_CAT(B)[q->cat].name : "Without a category");
    text(0, r, 0, t, 0);
}
static s64 row_val(const struct row *q, const s64 *v)   /* as the report shows it: what was spent is not negative */
{
    s64 x = q->sub == 2 || !q->cat ? v[q->cat] : bg_cat_total(B, v, q->cat);
    return q->cat && BG_CAT(B)[q->cat].kind == BC_INCOME ? x : -x;
}
/* the sums' formula: the lines of a kind that are not inside another, from sheet row r0 on ("=SUM(C7:C9,C13)") */
static void sum(int r, int c, int kind, int r0)
{
    static char t[FX_TEXT];             /* (511 categories: 255 pieces of 12 bytes at most) */
    int n = 0;
    for (int i = rfirst[kind]; i < rlast[kind]; ) {
        int k = i;
        if (rows[i].sub) { i++; continue; }
        while (k + 1 < rlast[kind] && !rows[k + 1].sub) k++;
        n += snprintf(t + n, sizeof t - (size_t)n, "%s%c%d:%c%d", n ? "," : "=SUM(", col(c), r0 + i - rfirst[kind] + 1, col(c), r0 + k - rfirst[kind] + 1);
        i = k + 1;
    }
    if (!n) { amount(0, r, c, 0, st_sum); return; }
    strcpy(t + n, ")");
    if (!err) err = bk_input(K, 0, r, c, t);
    if (!err) err = bk_style(K, 0, r, c, st_sum);
}
static int build(struct bgjob *j)
{
    int nc = BG_N(B, BO_CAT), year = j->year, m0 = j->month ? j->month - 1 : 0, nm = j->month ? 1 : 12, r, sums[2], first[2];
    char t[80];
    s64 tot[2], *v = calloc((size_t)nc * 13 + 1, sizeof *v), *bud = calloc((size_t)nc + 1, sizeof *bud), none = 0;
    rows = malloc((size_t)(nc * 2 + 2) * sizeof *rows);
    nrows = 0;
    if (!v || !bud || !rows) { free(v); free(bud); free(rows); return -ENOMEM; }
    looks();
    for (int m = 0; m < nm; m++) {
        int d0 = bg_day(year, m0 + m + 1, 1), d1 = bg_day(year, m0 + m + 2, 1) - 1;
        bg_sums(B, d0, d1, v + (size_t)m * nc, tot);
        for (int i = 1; i < nc; i++) bud[i] += bg_budget(B, i, year * 12 + m0 + m);
        none |= v[(size_t)m * nc] != 0;
    }
    if (j->month) snprintf(t, sizeof t, "Budget %s %d", mname[m0], year);
    else snprintf(t, sizeof t, "Budget %d", year);
    text(0, 0, 0, t, st_title);
    if (j->month) {
        /* the month: Category, Budget, Outcome, Left. v is moved one column right: the budget stands first */
        static const char *const h[4] = { "Category", "Budget", "Outcome", "Left" };
        for (int i = 0; i < 4; i++) text(0, 2, i, h[i], i ? st_headr : st_head);
        r = 3;
        for (int k = BC_INCOME; k >= BC_EXPENSE; k--) {
            first[k] = r;
            list(k, 1, v, bud, none != 0);
            for (int i = rfirst[k]; i < rlast[k]; i++, r++) {
                const struct row *q = &rows[i];
                row_name(r, q);
                if (q->sub != 2 && q->cat && bud[q->cat]) amount(0, r, 1, bud[q->cat], st_money);
                amount(0, r, 2, row_val(q, v), st_money);
            }
            sums[k] = r;
            text(0, r, 0, k == BC_INCOME ? "Income" : "Expenses", st_sumname);
            r += 2;
        }
        text(0, r, 0, "Left of the month", st_sumname);
        r += 2;
        bg_datetext(bg_day(year, m0 + 2, 1) - 1 < j->today ? bg_day(year, m0 + 2, 1) - 1 : j->today, t);
        r = accounts(r, bg_day(year, m0 + 2, 1) - 1 < j->today ? bg_day(year, m0 + 2, 1) - 1 : j->today, t) + 1;
        if (j->kind == BGO_PDF) lines(0, r, bg_day(year, m0 + 1, 1), bg_day(year, m0 + 2, 1) - 1);
        else if (!err && (err = bk_sheet_add(K, "Transactions", -1)) >= 0) { err = 0; lines(1, 0, bg_day(year, m0 + 1, 1), bg_day(year, m0 + 2, 1) - 1); }
        if (err) goto out;
        bk_reindex(K);
        bk_begin(K, "report");
        for (int k = 0; k < 2 && !err; k++) {
            for (int c = 1; c <= 2; c++) sum(sums[k], c, k, first[k]);
            for (int rr = first[k]; rr <= sums[k]; rr++) {
                const struct cell *q = bk_cell(K, 0, rr, 1);
                if (q && (q->v.t == VT_NUM || q->f)) formula(0, rr, 3, rr == sums[k] ? st_sum : st_money, "=B%d-C%d", rr + 1, rr + 1);
            }
        }
        for (int c = 1; c <= 2; c++) formula(0, sums[0] + 2, c, st_sum, "=%c%d-%c%d", col(c), sums[1] + 1, col(c), sums[0] + 1);
        bk_colw(K, 0, 0, 26 * 8);
        for (int c = 1; c < 4; c++) bk_colw(K, 0, c, 14 * 8);
        if (j->kind == BGO_PDF) { bk_colw(K, 0, 2, 25 * 8); bk_colw(K, 0, 3, 18 * 8); }  /* (the lines below: a category, an account) */
        bk_colw(K, 0, 4, 40 * 8);
        if (K->nsh > 1) { bk_colw(K, 1, 2, 25 * 8); bk_colw(K, 1, 3, 18 * 8); bk_colw(K, 1, 4, 40 * 8); }
    } else {
        /* the year: Category, the twelve months, the year, the year's budget */
        text(0, 2, 0, "Category", st_head);
        for (int m = 0; m < 12; m++) { snprintf(t, sizeof t, "%.3s", mname[m]); text(0, 2, 1 + m, t, st_headr); }
        text(0, 2, 13, "Year", st_headr);
        text(0, 2, 14, "Budget", st_headr);
        r = 3;
        for (int k = BC_INCOME; k >= BC_EXPENSE; k--) {
            first[k] = r;
            list(k, 12, v, bud, none != 0);
            for (int i = rfirst[k]; i < rlast[k]; i++, r++) {
                const struct row *q = &rows[i];
                row_name(r, q);
                for (int m = 0; m < 12; m++) amount(0, r, 1 + m, row_val(q, v + (size_t)m * nc), st_money);
                if (q->sub != 2 && q->cat && bud[q->cat]) amount(0, r, 14, bud[q->cat], st_money);
            }
            sums[k] = r;
            text(0, r, 0, k == BC_INCOME ? "Income" : "Expenses", st_sumname);
            r = sums[k] + 2;
        }
        text(0, r, 0, "Left of the year", st_sumname);
        int left = r;
        bg_datetext(bg_day(year, 13, 1) - 1 < j->today ? bg_day(year, 13, 1) - 1 : j->today, t);
        r = accounts(r + 2, bg_day(year, 13, 1) - 1 < j->today ? bg_day(year, 13, 1) - 1 : j->today, t);
        if (j->kind != BGO_PDF && !err && (err = bk_sheet_add(K, "Transactions", -1)) >= 0) { err = 0; lines(1, 0, bg_day(year, 1, 1), bg_day(year, 13, 1) - 1); }
        if (err) goto out;
        bk_reindex(K);
        bk_begin(K, "report");
        for (int k = 0; k < 2 && !err; k++) {
            for (int rr = first[k]; rr < sums[k]; rr++) formula(0, rr, 13, st_money, "=SUM(B%d:M%d)", rr + 1, rr + 1);
            for (int c = 1; c <= 14; c++) sum(sums[k], c, k, first[k]);
        }
        for (int c = 1; c <= 14; c++) formula(0, left, c, st_sum, "=%c%d-%c%d", col(c), sums[1] + 1, col(c), sums[0] + 1);
        bk_colw(K, 0, 0, 24 * 8);
        for (int c = 1; c <= 12; c++) bk_colw(K, 0, c, 10 * 8);
        bk_colw(K, 0, 13, 12 * 8);
        bk_colw(K, 0, 14, 12 * 8);
        if (K->nsh > 1) { bk_colw(K, 1, 2, 25 * 8); bk_colw(K, 1, 3, 18 * 8); bk_colw(K, 1, 4, 40 * 8); }
    }
    if (!err) err = K->err;
    int e = bk_end(K);
    if (!err) err = e;
    bk_forget(K);
    if (!err) {
        if (j->month) snprintf(t, sizeof t, "%.3s %d", mname[m0], year);
        else snprintf(t, sizeof t, "%d", year);
        bk_rename(K, 0, t);
        K->sh[0]->fr = 3;               /* the headings stay in view */
        K->sh[0]->fc = 1;
    }
out:
    free(v);
    free(bud);
    free(rows);
    rows = 0;
    return err;
}
static struct bgjob *J;
static void file_step(int pct) { char t[40]; if (!J->step) return; snprintf(t, sizeof t, "Writing: %d%%", pct); J->step(t); }
static void pdf_page(int n, int of) { char t[40]; if (!J->step || of < 2) return; snprintf(t, sizeof t, "Page %d of %d", n, of); J->step(t); }
static int out(struct bgjob *j)
{
    const char *w;
    int r;
    B = j->b;
    J = j;
    err = 0;
    j->why[0] = 0;
    if (!(K = bk_new())) return -ENOMEM;
    K->point = B->point;
    r = build(j);
    if (r) { bk_free(K); return r; }
    if (j->kind == BGO_ZSHEET) {
        u8 *d;
        int n = bk_pack(K, &d);
        r = n < 0 ? n : iff_save(j->path, d, (unsigned)n);
        if (n >= 0) free(d);
    } else if (j->kind == BGO_PDF) {
        static const struct zpart_imports imp = { &pdfimp_n, &pdfimp_hash, pdfimp_tab, 0 };
        pdf_fn (*start)(void) = (pdf_fn (*)(void))zpart_load(PDF_PART, &imp, &w);
        if (!start) { snprintf(j->why, sizeof j->why, PDF_PART " %s", w); r = -ENOENT; }
        else {
            char title[80];
            if (j->month) snprintf(title, sizeof title, "Budget %s %d", mname[j->month - 1], j->year);
            else snprintf(title, sizeof title, "Budget %d", j->year);
            struct pdfjob p = { j->path, title, 0, !j->month, 42520, 1, pdf_page, 0, 0 };
            r = start()(K, &p);
            j->pages = p.pages;
            zpart_unload((void *)start);
            if (r == -ENOENT) snprintf(j->why, sizeof j->why, "the font Go is not there");
        }
    } else {
        static const struct zpart_imports imp = { &filesimp_n, &filesimp_hash, filesimp_tab, 0 };
        static struct filejob f;
        file_fn (*start)(void) = (file_fn (*)(void))zpart_load(FILES_PART, &imp, &w);
        if (!start) { snprintf(j->why, sizeof j->why, FILES_PART " %s (the package zenith-sheet brings it)", w); r = -ENOENT; }
        else {
            memset(&f, 0, sizeof f);
            f.path = j->path;
            f.kind = j->kind == BGO_XLSX ? ZD_XLSX : ZD_ODS;
            f.write = 1;
            f.b = K;
            f.step = file_step;
            r = start()(&f);
            if (r) snprintf(j->why, sizeof j->why, "%s", f.why);
            zpart_unload((void *)start);
        }
    }
    bk_free(K);
    K = 0;
    return r;
}
bgout_fn office_budget_start(void);
bgout_fn office_budget_start(void) { return out; }
