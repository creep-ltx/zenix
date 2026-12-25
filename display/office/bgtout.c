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
/* one of the two kinds' categories from row r on, their sums below -> the row after; *sum: the sums' row */
static int kind_rows(int r, int kind, int ncol, const s64 *v, const s64 *bud, s64 none, int *sum)
{
    int nc = BG_N(B, BO_CAT), r0 = r;
    for (int i = 1; i < nc; i++) {
        const struct bg_cat *c = &BG_CAT(B)[i];
        int any = bud[i] != 0;
        if (!c->used || c->kind != kind) continue;
        for (int k = 0; k < ncol; k++) any |= v[k * nc + i] != 0;
        if (!any) continue;
        text(0, r, 0, c->name, 0);
        for (int k = 0; k < ncol; k++) amount(0, r, 1 + k, kind == BC_INCOME ? v[k * nc + i] : -v[k * nc + i], st_money);
        r++;
    }
    if (kind == BC_EXPENSE && none) {
        text(0, r, 0, "Without a category", 0);
        for (int k = 0; k < ncol; k++) amount(0, r, 1 + k, -v[k * nc], st_money);
        r++;
    }
    *sum = r;
    text(0, r, 0, kind == BC_INCOME ? "Income" : "Expenses", st_sumname);
    return r0;
}
static int build(struct bgjob *j)
{
    int nc = BG_N(B, BO_CAT), year = j->year, m0 = j->month ? j->month - 1 : 0, nm = j->month ? 1 : 12, r, sums[2], first[2];
    char t[80];
    s64 tot[2], *v = calloc((size_t)nc * 13 + 1, sizeof *v), *bud = calloc((size_t)nc + 1, sizeof *bud), none = 0;
    if (!v || !bud) { free(v); free(bud); return -ENOMEM; }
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
            int r0 = r;
            for (int i = 1; i < nc; i++) {
                const struct bg_cat *c = &BG_CAT(B)[i];
                if (!c->used || c->kind != k || (!v[i] && !bud[i])) continue;
                text(0, r, 0, c->name, 0);
                if (bud[i]) amount(0, r, 1, bud[i], st_money);
                amount(0, r, 2, k == BC_INCOME ? v[i] : -v[i], st_money);
                r++;
            }
            if (k == BC_EXPENSE && none) { text(0, r, 0, "Without a category", 0); amount(0, r, 2, -v[0], st_money); r++; }
            first[k] = r0;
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
            for (int c = 1; c <= 2; c++) {
                if (sums[k] > first[k]) formula(0, sums[k], c, st_sum, "=SUM(%c%d:%c%d)", col(c), first[k] + 1, col(c), sums[k]);
                else amount(0, sums[k], c, 0, st_sum);
            }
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
            first[k] = kind_rows(r, k, 12, v, bud, none, &sums[k]);
            for (int i = 1, rr = first[k]; i < nc; i++) {       /* the budgets beside the lines kind_rows made */
                const struct bg_cat *c = &BG_CAT(B)[i];
                int any = bud[i] != 0;
                if (!c->used || c->kind != k) continue;
                for (int m = 0; m < 12; m++) any |= v[(size_t)m * nc + i] != 0;
                if (!any) continue;
                if (bud[i]) amount(0, rr, 14, bud[i], st_money);
                rr++;
            }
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
            for (int c = 1; c <= 14; c++) {
                if (sums[k] > first[k]) formula(0, sums[k], c, st_sum, "=SUM(%c%d:%c%d)", col(c), first[k] + 1, col(c), sums[k]);
                else amount(0, sums[k], c, 0, st_sum);
            }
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
