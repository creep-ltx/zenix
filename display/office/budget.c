/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-budget: Zenith's home budget (DESIGN D127 6.2, docs/d127-office.md 17-18; docs/man/zenith-budget.txt). One
 * window of the kit's classes: the views' segments, the month's line, a view (the month's categories with bars are a
 * document view drawn here, everything else is the kit's table), one form line shown while a row is added or changed,
 * a status line. The document is bgt.c's; a month or a year as a sheet or a PDF is made by a part (bgtout.h). */
#include "libz.h"
#include "../zt/zt.h"
#include "../keys.h"
#include "../ztools/zx.h"
#include "bgt.h"
#include "bgtout.h"
#include "iff.h"
#include "keep.h"
#include "../recent.h"
#include "../lib/zpart.h"
#include <stdarg.h>

#define ME "zenith-budget"
static const char USAGE[] = "usage: zenith-budget [-v] [-d DAY] [-at X Y] [-size W H] [FILE [BANKFILE...]]\n       zenith-budget -K\n";
static int verbose, quit;
static void say(const char *fmt, ...)
{
    if (!verbose) return;
    char b[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    dprintf(1, "%s: %s\n", ME, b);
}

/* ================================================================ the state */
enum { V_MONTH, V_YEAR, V_TXN, V_ACCT, V_REC, V_CAT, V_RULE, V_N };
static const char *const vname[V_N] = { "Month", "Year", "Transactions", "Accounts", "Recurring", "Categories", "Rules" };
static const char *const mname[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
static struct budget *B;
static char path[256];
static int today, ym, view, period;     /* the month shown (year * 12 + month - 1); Transactions: 0 the month, 1 the year, 2 all */
static int cur_acct = 1;                /* where a new line goes when no account is typed */
static int due = 1, last_w;                     /* the views' numbers are old */
static unsigned key_t;

static struct zt_win *win;
static struct zt_w *seg_v, *mon_l, *seg_p, *bar, *vw[V_N], *form, *fbox[6], *flab[6], *ffld[6], *stat_l, *b_ok[2], *fbtn[2];
static char fbuf[6][BG_NOTE + 8], mon_t[40], stat_t[200], title[300];

static unsigned usec(unsigned t) { return t < 4000000u ? t * 1000u / 709u : t / 709u * 1000u; }     /* the E-clock's ticks */
static void info(int kind, int ticks, const char *fmt, ...)
{
    static char m[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m, sizeof m, fmt, ap);
    va_end(ap);
    zt_info(bar, kind, m, 0, 0, 0);
    if (ticks) zt_info_timeout(bar, ticks);
    say("bar %s", m);
}
static const char *why(int e) { return e == -ENOMEM ? "not enough memory" : zstrerror(e) ? zstrerror(e) : "failed"; }
static const char *base_of(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }
static void show_title(void)
{
    static char t[300];
    snprintf(t, sizeof t, "%s%s - Budget", bg_changed(B) ? "*" : "", path[0] ? base_of(path) : "Untitled");
    if (!win || !strcmp(t, title)) return;
    strcpy(title, t);
    dpy_title(win->id, title);
}
static int now(int *day, int *sec)
{
    u32 t = zlocal(sys_time());         /* (local time, as the panel shows it: D128) */
    *day = (int)(t / 86400) + 25569;
    *sec = (int)(t % 86400);
    return 0;
}
static const char *money(s64 a)         /* (four at a time: a line's amounts) */
{
    static char t[4][40];
    static int k;
    k = (k + 1) & 3;
    bg_money(a, B->decimals, B->point, 1, t[k]);
    return t[k];
}
static const char *whole(s64 a)         /* without the decimals, rounded, nothing between the thousands: the year's narrow columns
                                         * (no division: the text is cut) */
{
    static char t[40];
    s64 half = B->decimals == 3 ? 500 : B->decimals == 2 ? 50 : B->decimals == 1 ? 5 : 0;
    int n = bg_money(a < 0 ? a - half : a + half, B->decimals, B->point, 0, t);
    if (B->decimals) t[n - B->decimals - 1] = 0;
    return !strcmp(t, "-0") ? "0" : t;
}
static const char *cat_name(int c) { return bg_cat_ok(B, c) ? BG_CAT(B)[c].name : ""; }
static const char *acct_name(int a) { return bg_acct_ok(B, a) ? BG_ACCT(B)[a].name : ""; }
static void month_days(int m, int *d0, int *d1) { *d0 = bg_day(m / 12, m % 12 + 1, 1); *d1 = bg_day(m / 12, m % 12 + 2, 1) - 1; }

/* ================================================================ what the views show */
/* ---- the month: a line a category ---- */
enum { MR_HEAD, MR_INCOME, MR_EXPENSE, MR_CAT, MR_REST, MR_NOCAT, MR_RESULT };  /* MR_REST: a category's own part, on none of its items */
static struct { u8 kind; u16 cat; } *mrow;
static int nmrow, msel = 1;
static s64 *msum, mtot[2], mbud[2], mno;        /* by category; received and spent; budgeted in and out; without a category */
static int ncat_m;
static int amt_w;                       /* an amount's column in the UI font */
static void month_make(void)
{
    int nc = BG_N(B, BO_CAT), d0, d1, n = 0;
    s64 *s = realloc(msum, (size_t)(nc + 1) * sizeof *s);
    void *r = realloc(mrow, (size_t)(2 * nc + 6) * sizeof *mrow);
    if (!s || !r) { if (s) msum = s; if (r) mrow = r; nmrow = 0; return; }
    msum = s;
    mrow = r;
    ncat_m = nc;
    month_days(ym, &d0, &d1);
    bg_sums(B, d0, d1, msum, mtot);
    mno = msum[0];
    mtot[0] = mtot[1] = mbud[0] = mbud[1] = 0;
    mrow[n++].kind = MR_HEAD;
    for (int k = BC_INCOME; k >= BC_EXPENSE; k--) {
        mrow[n++].kind = k == BC_INCOME ? MR_INCOME : MR_EXPENSE;
        for (int i = 1; i < nc; i++) {
            if (!BG_CAT(B)[i].used || BG_CAT(B)[i].kind != k || BG_CAT(B)[i].of) continue;
            mrow[n].kind = MR_CAT;
            mrow[n++].cat = (u16)i;
            mtot[k == BC_EXPENSE] += bg_cat_total(B, msum, i);
            mbud[k == BC_EXPENSE] += bg_budget(B, i, ym);
            if (!BG_CAT(B)[i].open || !bg_cat_items(B, i)) continue;
            for (int j = 1; j < nc; j++) if (BG_CAT(B)[j].used && BG_CAT(B)[j].of == i) { mrow[n].kind = MR_CAT; mrow[n++].cat = (u16)j; }
            if (msum[i]) { mrow[n].kind = MR_REST; mrow[n++].cat = (u16)i; }
        }
        if (k == BC_EXPENSE && mno) { mrow[n++].kind = MR_NOCAT; mtot[1] += mno; }
    }
    mrow[n++].kind = MR_RESULT;
    nmrow = n;
    if (msel >= n) msel = n - 1;
    if (msel < 1) msel = 1;
}
static void bar_draw(int id, int x, int y, int w, int h, s64 out, s64 bud, int income)
{
    if (w < 12 || bud <= 0) return;
    if (out < 0) out = 0;
    while (bud >> 20) { bud >>= 4; out >>= 4; }        /* (small enough to divide in 32 bits) */
    int over = out > bud, in = w - 2, f = over ? in : (int)((unsigned)out * (unsigned)in / (unsigned)bud);
    zt_fill(id, x, y, w, h, zt_th.col[ZC_BORDER]);
    zt_fill(id, x + 1, y + 1, in, h - 2, zt_th.col[ZC_FIELD]);
    if (f > 0) zt_fill(id, x + 1, y + 1, f, h - 2, zt_th.col[income ? ZC_OK : over ? ZC_DANGER : ZC_ACCENT]);
    if (over && !income)                /* more than was meant: striped, so it is seen without colours too */
        for (int k = 3; k < in - 1; k += 4) zt_fill(id, x + 1 + k, y + 1, 1, h - 2, zt_th.col[ZC_FIELD]);
}
/* the mark before a category with items: it points down when they are shown, else to its name */
static void mark_draw(int id, int x, int y, int open, unsigned col)
{
    for (int k = 0; k < 4; k++) if (open) zt_fill(id, x + k, y + 1 + k, 7 - 2 * k, 1, col); else zt_fill(id, x + 1 + k, y + k, 1, 7 - 2 * k, col);
}
static int cat_in(void) { return zt_th.unit * 3 < 10 ? 10 : zt_th.unit * 3; }   /* a category's name is moved in by this (the mark has its room), an item's twice */
static void month_row(struct zt_w *w, int r, int y)
{
    int id = w->win->id, R = zt_th.row, W = w->w - zt_th.scrollbar, u = zt_th.unit, x = w->x, kind = mrow[r].kind, c = mrow[r].cat, sel = r == msel && kind != MR_HEAD;
    int cols = W >= 3 * amt_w + 40 * u ? 3 : 2, right = x + W - u, name_w = W - cols * amt_w - 2 * u, bar_w = 0;
    int want = 24 * zt_font[ZF_UI].adv['0'] + 4 * u;   /* a name's room; the bar takes what is left of it */
    if (name_w > want + 16 * u) { bar_w = name_w - want; if (bar_w > 60 * u) bar_w = 60 * u; name_w -= bar_w + 2 * u; }
    int item = kind == MR_REST || (kind == MR_CAT && BG_CAT(B)[c].of), in = item ? 2 * cat_in() : kind == MR_CAT || kind == MR_NOCAT ? cat_in() : 0;
    int f = kind == MR_CAT || kind == MR_NOCAT || item ? ZF_UI : kind == MR_HEAD ? ZF_SMALL : ZF_BOLD, ty = y + (R - zt_font[f].height + 1) / 2;
    unsigned fg = sel ? zt_th.col[ZC_SELECT_TEXT] : kind == MR_HEAD ? zt_th.col[ZC_DIM] : zt_th.col[ZC_FIELD_TEXT];
    zt_fill(id, x, y, W, R, zt_th.col[sel ? ZC_SELECT : ZC_FIELD]);
    if (kind == MR_INCOME || kind == MR_EXPENSE || kind == MR_RESULT) zt_fill(id, x, y, W, 1, zt_th.col[ZC_BORDER]);
    const char *name = kind == MR_HEAD ? "" : kind == MR_INCOME ? "Income" : kind == MR_EXPENSE ? "Expenses" : kind == MR_NOCAT ? "Without a category" : kind == MR_REST ? "Without an item" : kind == MR_RESULT ? "Left of the month" : cat_name(c);
    const char *t[3] = { "", "", "" };
    s64 out = 0, bud = 0;
    int income = 0, has = 1;
    if (kind == MR_HEAD) { t[0] = "Outcome"; t[1] = "Budget"; t[2] = "Left"; has = 0; }
    else if (kind == MR_INCOME) { out = mtot[0]; bud = mbud[0]; income = 1; }
    else if (kind == MR_EXPENSE) { out = -mtot[1]; bud = mbud[1]; }
    else if (kind == MR_NOCAT) out = -mno;
    else if (kind == MR_RESULT) { out = mtot[0] + mtot[1]; bud = mbud[0] - mbud[1]; }
    else {
        income = BG_CAT(B)[c].kind == BC_INCOME;
        out = kind == MR_REST ? msum[c] : bg_cat_total(B, msum, c);
        if (!income) out = -out;
        bud = kind == MR_REST ? 0 : bg_budget(B, c, ym);
        if (!item && bg_cat_items(B, c)) mark_draw(id, x + u, y + (R - 7) / 2, BG_CAT(B)[c].open, fg);
    }
    int n = zx_fit(f, name, (int)strlen(name), name_w - in);
    zt_text(id, f, x + u + in, ty, fg, -1, name, n);
    if (has) {
        s64 left = kind == MR_RESULT ? 0 : bud - out;
        t[0] = out || bud || kind != MR_CAT ? money(out) : "";
        t[1] = bud || kind == MR_RESULT ? money(bud) : "";
        t[2] = bud && kind != MR_RESULT ? money(left) : "";
        if (bar_w && kind != MR_RESULT) bar_draw(id, x + name_w + 2 * u, y + R / 4, bar_w, R - 2 * (R / 4), out, bud, income);
        if (!sel && ((kind == MR_RESULT && out < 0) || (left < 0 && !income && bud))) {       /* in red; the minus says it too */
            int k = kind == MR_RESULT ? 0 : 2;
            if (k < cols) zt_text(id, f, right - (cols - 1 - k) * amt_w - zt_textw(f, t[k], (int)strlen(t[k])), ty, zt_th.col[ZC_DANGER], -1, t[k], (int)strlen(t[k]));
            t[k] = "";
        }
    }
    for (int k = 0; k < cols; k++) {
        int len = (int)strlen(t[k]);
        if (len) zt_text(id, f, right - (cols - 1 - k) * amt_w - zt_textw(f, t[k], len), ty, fg, -1, t[k], len);
    }
}
static void month_paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    int R = zt_th.row, id = w->win->id, r0 = (y - w->y + w->top) / R, r1 = (y + hh - 1 - w->y + w->top) / R;
    for (int r = r0 < 0 ? 0 : r0; r <= r1; r++) {
        int ry = w->y + r * R - w->top;
        if (r < nmrow) month_row(w, r, ry);
        else { zt_fill(id, w->x, ry, w->w - zt_th.scrollbar, w->y + w->h - ry, zt_th.col[ZC_FIELD]); break; }
    }
    (void)x; (void)ww;
}
static void month_line(int r)
{
    struct zt_w *w = vw[V_MONTH];
    int R = zt_th.row, y = w->y + r * R - w->top;
    if (y + R > w->y && y < w->y + w->h) zt_draw_part(w, w->x, y < w->y ? w->y : y, w->w - zt_th.scrollbar, y + R > w->y + w->h ? w->y + w->h - y : R);
}
static void month_sel(int r)
{
    struct zt_w *w = vw[V_MONTH];
    int R = zt_th.row, old = msel;
    if (r >= nmrow) r = nmrow - 1;
    if (r < 1) r = 1;
    msel = r;
    if (r * R < w->top + R) zt_docview_set(w, nmrow * R, r <= 1 ? 0 : r * R);
    else if ((r + 1) * R > w->top + w->h) zt_docview_set(w, nmrow * R, (r + 1) * R - w->h);
    else { month_line(old); month_line(r); }
}

/* ---- the year: categories down, months across ---- */
static s64 *ysum;                       /* [month * ncat + category]; month 12: the year */
static int *yrow, nyrow, ncat_y;        /* a category; -1 income, -2 expenses, -3 the result, 0 without a category; -(Y_REST + c): c's own part, on none of its items */
#define Y_REST 1000
static void year_make(void)
{
    int nc = BG_N(B, BO_CAT), y = ym / 12, n = 0;
    s64 tot[2], *s = realloc(ysum, (size_t)nc * 13 * sizeof *s);
    int *r = realloc(yrow, (size_t)(2 * nc + 5) * sizeof *r);
    if (!s || !r) { if (s) ysum = s; if (r) yrow = r; nyrow = 0; return; }
    ysum = s;
    yrow = r;
    ncat_y = nc;
    memset(ysum + 12 * nc, 0, (size_t)nc * sizeof *s);
    for (int m = 0; m < 12; m++) {
        int d0, d1;
        month_days(y * 12 + m, &d0, &d1);
        bg_sums(B, d0, d1, ysum + m * nc, tot);
        for (int i = 0; i < nc; i++) ysum[12 * nc + i] += ysum[m * nc + i];
    }
    for (int k = BC_INCOME; k >= BC_EXPENSE; k--) {
        for (int i = 1; i < nc; i++) {
            if (!BG_CAT(B)[i].used || BG_CAT(B)[i].kind != k || BG_CAT(B)[i].of) continue;
            yrow[n++] = i;
            if (!BG_CAT(B)[i].open || !bg_cat_items(B, i)) continue;
            for (int j = 1; j < nc; j++) if (BG_CAT(B)[j].used && BG_CAT(B)[j].of == i) yrow[n++] = j;
            int own = 0;
            for (int m = 0; m < 12; m++) own |= ysum[m * nc + i] != 0;
            if (own) yrow[n++] = -(Y_REST + i);
        }
        if (k == BC_EXPENSE && ysum[12 * nc]) yrow[n++] = 0;
        yrow[n++] = k == BC_INCOME ? -1 : -2;
    }
    yrow[n++] = -3;
    nyrow = n;
}
static s64 year_month(int row, int m)   /* as its line shows it: what was spent is not negative */
{
    int c = yrow[row], nc = ncat_y;
    s64 v = 0;
    if (c >= 0 || c < -Y_REST) {
        v = c < 0 ? ysum[m * nc - Y_REST - c] : c ? bg_cat_total(B, ysum + m * nc, c) : ysum[m * nc];
        if (c < 0) c = -c - Y_REST;
        return c && BG_CAT(B)[c].kind == BC_INCOME ? v : -v;
    }
    for (int i = 0; i < nc; i++) {
        int inc = i && BG_CAT(B)[i].used && BG_CAT(B)[i].kind == BC_INCOME;
        if (i && !BG_CAT(B)[i].used) continue;
        if (c == -3) v += ysum[m * nc + i];
        else if (inc == (c == -1)) v += inc ? ysum[m * nc + i] : -ysum[m * nc + i];
    }
    return v;
}
static int yq;                          /* the year is shown as its quarters: twelve months have no room */
static s64 year_val(int row, int col)   /* a column's number: a month or a quarter, the last one the year */
{
    if (!yq) return year_month(row, col);
    if (col == 4) return year_month(row, 12);
    return year_month(row, col * 3) + year_month(row, col * 3 + 1) + year_month(row, col * 3 + 2);
}
static int year_over(int row, int col)  /* an expense's month or quarter over its budget */
{
    int c = yrow[row], last = yq ? 5 : 13;
    s64 b = 0;
    if (c <= 0 || col >= last || BG_CAT(B)[c].kind != BC_EXPENSE) return 0;
    for (int m = yq ? (col - 1) * 3 : col - 1, e = yq ? m + 3 : m + 1; m < e; m++) b += bg_budget(B, c, ym / 12 * 12 + m);
    return b && year_val(row, col - 1) > b;
}
static const char *cat_line(int c, int mark)    /* a category's name in a table: with a + (its items are not shown) or -, an item's moved in */
{
    static char t[BG_NAME + 8];
    if (!bg_cat_ok(B, c)) return "";
    snprintf(t, sizeof t, "%s%s", BG_CAT(B)[c].of ? "    " : mark && bg_cat_items(B, c) ? BG_CAT(B)[c].open ? "- " : "+ " : "", BG_CAT(B)[c].name);
    return t;
}
static const char *year_cell(struct zt_w *w, int row, int col)
{
    (void)w;
    if (row >= nyrow) return "";
    int c = yrow[row];
    if (!col) return c == -1 ? "Income" : c == -2 ? "Expenses" : c == -3 ? "Left" : c < 0 ? "    Without an item" : c ? cat_line(c, 1) : "Without a category";
    s64 v = year_val(row, col - 1);
    if (!v && (c >= 0 || c < -Y_REST)) return "";
    if (!year_over(row, col)) return whole(v);
    static char t[44];                  /* over its budget: a mark beside the number, for screens where red is no colour */
    snprintf(t, sizeof t, "%s!", whole(v));
    return t;
}
static int year_font(struct zt_w *w, int row, int col) { (void)w; (void)col; return row < nyrow && yrow[row] < 0 && yrow[row] > -Y_REST ? ZF_BOLD : 0; }
static unsigned year_colour(struct zt_w *w, int row, int col)
{
    (void)w;
    if (row >= nyrow || !col) return 0;
    if (yrow[row] == -3) return year_val(row, col - 1) < 0 ? zt_th.col[ZC_DANGER] : 0;
    return year_over(row, col) ? zt_th.col[ZC_DANGER] : 0;
}
static struct zt_w *ytab[2];            /* the year's two tables: months, quarters */
#define Y_NAME 38                       /* the year's columns, in units: the names, the year itself */
#define Y_SUM 18
static int year_fits(void)              /* every month's number, as it is drawn, has room in its column */
{
    int u = zt_th.unit, was = yq, ok = 1;
    int room = win->w - 4 * u - 2 - zt_th.scrollbar - (Y_NAME + Y_SUM) * u;
    room = room / 12 - 3 * u;           /* (what the kit leaves a cell: ztw.c table_row) */
    yq = 0;
    for (int r = 0; ok && r < nyrow; r++) for (int m = 1; ok && m <= 12; m++) {
        const char *t = year_cell(ytab[0], r, m);
        ok = zt_textw(year_font(ytab[0], r, m), t, (int)strlen(t)) <= room;
    }
    yq = was;
    return ok;
}

/* ---- the year's chart, over its table where the window is high enough: a pair of bars a month, income and expenses; on a
 * category's line that category's months, and its budget as a line over them. A click on a month shows it ---- */
static struct zt_w *ychart;
static int ych_row = -1, ych_all = 1;   /* the table's line it is for; all: none was chosen since the year was shown, so the whole */
#define YCH_H 30                        /* its height, in units */
static int ych_room(void) { return win && win->h >= 320 && win->h >= 3 * YCH_H * zt_th.unit; }
static int ych_make(s64 v[2][12], int *cat)     /* -> how many bars a month */
{
    int r = vw[V_YEAR]->value, c = !ych_all && r >= 0 && r < nyrow ? yrow[r] : -1, in = -1, out = -1;
    *cat = c >= 0 ? c : c < -Y_REST ? -c - Y_REST : -1;
    for (int i = 0; i < nyrow; i++) if (yrow[i] == -1) in = i; else if (yrow[i] == -2) out = i;
    if (in < 0 || out < 0) return 0;
    for (int m = 0; m < 12; m++) {
        v[0][m] = year_month(*cat >= 0 ? r : in, m);
        v[1][m] = *cat > 0 && c > 0 ? bg_budget(B, c, ym / 12 * 12 + m) : *cat >= 0 ? 0 : year_month(out, m);
        for (int k = 0; k < 2; k++) if (v[k][m] < 0) v[k][m] = 0;
    }
    return *cat >= 0 ? 1 : 2;
}
static void ych_paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    s64 v[2][12], top = 0;
    int id = w->win->id, u = zt_th.unit, sf = zt_font[ZF_SMALL].height, cat, n = ych_make(v, &cat), sh = 0;
    char t[BG_NAME + 60];
    (void)x; (void)y; (void)ww; (void)hh;
    zt_fill(id, w->x, w->y, w->w, w->h, zt_th.col[ZC_FIELD]);
    if (!n) return;
    for (int m = 0; m < 12; m++) for (int k = 0; k < 2; k++) if (v[k][m] > top) top = v[k][m];
    snprintf(t, sizeof t, "%s", n == 2 ? "Income and expenses" : cat ? cat_name(cat) : "Without a category");
    zt_text(id, ZF_SMALL, w->x + u, w->y + u / 2, zt_th.col[ZC_DIM], -1, t, zx_fit(ZF_SMALL, t, (int)strlen(t), w->w / 2));
    snprintf(t, sizeof t, "highest %s", whole(top));
    zt_text(id, ZF_SMALL, w->x + w->w - u - zt_textw(ZF_SMALL, t, (int)strlen(t)), w->y + u / 2, zt_th.col[ZC_DIM], -1, t, (int)strlen(t));
    while (top >> (20 + sh)) sh++;      /* (small enough to divide in 32 bits) */
    int base = w->y + w->h - sf - 1, high = base - (w->y + sf + u + 1), cw = w->w / 12, gap = cw / 8 + 1, x0 = w->x + (w->w - cw * 12) / 2;
    unsigned tp = (unsigned)(top >> sh);
    if (high > 2047) high = 2047;       /* (the product stays in 32 bits) */
    zt_fill(id, x0, base, cw * 12, 1, zt_th.col[ZC_BORDER]);
    for (int m = 0; m < 12; m++) {
        int bx = x0 + m * cw + gap, bw = (cw - 2 * gap) / n, h[2], lw = zt_textw(ZF_SMALL, mname[m], 3);
        for (int k = 0; k < 2; k++) h[k] = tp ? (int)((unsigned)(v[k][m] >> sh) * (unsigned)high / tp) : 0;
        for (int k = 0; k < 2; k++) if (!h[k] && v[k][m] > 0) h[k] = 1;
        int inc = n == 2 || (cat > 0 && BG_CAT(B)[cat].kind == BC_INCOME), over = n == 1 && !inc && v[1][m] && v[0][m] > v[1][m];
        zt_fill(id, bx, base - h[0], bw, h[0], zt_th.col[inc ? ZC_OK : over ? ZC_DANGER : ZC_ACCENT]);
        if (n == 2) {                   /* told apart without colours: income has an edge, expenses are solid */
            if (h[0] > 2 && bw > 4) { zt_fill(id, bx, base - h[0], bw, 1, zt_th.col[ZC_FIELD_TEXT]); zt_fill(id, bx, base - h[0], 1, h[0], zt_th.col[ZC_FIELD_TEXT]); zt_fill(id, bx + bw - 1, base - h[0], 1, h[0], zt_th.col[ZC_FIELD_TEXT]); }
            zt_fill(id, bx + bw, base - h[1], bw, h[1], zt_th.col[ZC_ACCENT]);
        } else {
            if (over) for (int k = 3; k < h[0] - 1; k += 4) zt_fill(id, bx, base - k, bw, 1, zt_th.col[ZC_FIELD]);      /* (as the month's bars: striped) */
            if (h[1]) zt_fill(id, bx - gap / 2, base - h[1], bw + gap / 2 * 2, u > 3 ? 2 : 1, zt_th.col[ZC_FIELD_TEXT]);
        }
        zt_text(id, ZF_SMALL, x0 + m * cw + (cw - lw) / 2, base + 1, zt_th.col[m == ym % 12 ? ZC_FIELD_TEXT : ZC_DIM], -1, mname[m], 3);
    }
    say("chart of %s, highest %s", n == 2 ? "income and expenses" : cat ? cat_name(cat) : "no category", whole(top));
}
static void view_show(int v);
static int ych_input(struct zt_w *w, const struct dpyev *e)
{
    if (e->type != EV_BUTTON || e->code != 1) return 0;
    int cw = w->w / 12, m = cw ? (e->x - w->x - (w->w - cw * 12) / 2) / cw : 0;
    ym = ym / 12 * 12 + (m < 0 ? 0 : m > 11 ? 11 : m);
    view_show(V_MONTH);
    return 1;
}

/* ---- the transactions: the month's, the year's or all, the ones a text is found in ---- */
static int *shown, nshown, cshown;
static char findt[80];
static int sortcol, sortdesc = 1;
static int find_digit;                  /* the text looked for is digits: days and amounts are looked at too */
static int txn_has(const struct bg_txn *t, const char *what)
{
    char d[12];
    if (bg_has(bg_note(B, t->note), what)) return 1;
    if (find_digit) {
        bg_datetext(t->day, d);
        if (bg_has(d, what) || bg_has(money(t->amt), what)) return 1;
    }
    return 0;
}
static int by_col(const void *pa, const void *pb)
{
    int a = *(const int *)pa, b = *(const int *)pb, r = 0;
    const struct bg_txn *x = &BG_TXN(B)[a], *y = &BG_TXN(B)[b];
    if (sortcol == 1) r = x->amt < y->amt ? -1 : x->amt > y->amt;
    else if (sortcol == 2) r = strcmp(x->to ? acct_name(x->to) : cat_name(x->cat), y->to ? acct_name(y->to) : cat_name(y->cat));
    else if (sortcol == 3) r = strcmp(acct_name(x->acct), acct_name(y->acct));
    else if (sortcol == 4) r = strcmp(bg_note(B, x->note), bg_note(B, y->note));
    return r ? r : a < b ? -1 : a > b;
}
static void txn_make(void)
{
    int d0 = BG_DAY0, d1 = BG_DAY1, n = 0;
    if (period == 0) month_days(ym, &d0, &d1);
    else if (period == 1) { d0 = bg_day(ym / 12, 1, 1); d1 = bg_day(ym / 12 + 1, 1, 1) - 1; }
    int a = bg_first(B, d0), e = bg_first(B, d1 + 1);
    if (e - a > cshown) {
        int *s = realloc(shown, (size_t)(e - a + 64) * sizeof *s);
        if (!s) { nshown = 0; return; }
        shown = s;
        cshown = e - a + 64;
    }
    if (findt[0]) {                     /* a name is looked at once, not once a line */
        static u8 chit[BG_CATS], ahit[BG_ACCTS];
        int nc = BG_N(B, BO_CAT), na = BG_N(B, BO_ACCT);
        find_digit = 1;                 /* only digits and their signs: a day or an amount may be meant */
        for (const char *q = findt; *q; q++) if (!strchr("0123456789-., ", *q)) find_digit = 0;
        for (int i = 0; i < nc; i++) chit[i] = (u8)(i && BG_CAT(B)[i].used && bg_has(BG_CAT(B)[i].name, findt));
        for (int i = 1; i < nc; i++) if (BG_CAT(B)[i].of && bg_has(BG_CAT(B)[BG_CAT(B)[i].of].name, findt)) chit[i] = BG_CAT(B)[i].used;
        for (int i = 0; i < na; i++) ahit[i] = (u8)(i && BG_ACCT(B)[i].used && bg_has(BG_ACCT(B)[i].name, findt));
        for (int i = a; i < e; i++) {
            const struct bg_txn *t = &BG_TXN(B)[i];
            if (chit[t->cat < nc ? t->cat : 0] || ahit[t->acct < na ? t->acct : 0] || ahit[t->to < na ? t->to : 0] || txn_has(t, findt)) shown[n++] = i;
        }
    } else for (int i = a; i < e; i++) shown[n++] = i;
    if (sortcol) qsort(shown, (size_t)n, sizeof *shown, by_col);
    if (sortdesc) for (int i = 0; i < n / 2; i++) { int t = shown[i]; shown[i] = shown[n - 1 - i]; shown[n - 1 - i] = t; }
    nshown = n;
}
static const char *txn_cell(struct zt_w *w, int row, int col)
{
    static char t[BG_NAME + 4];
    (void)w;
    if (row >= nshown || shown[row] >= BG_N(B, BO_TXN)) return "";
    const struct bg_txn *x = &BG_TXN(B)[shown[row]];
    switch (col) {
    case 0: bg_datetext(x->day, t); return t;
    case 1: return money(x->amt);
    case 2: if (!x->to) return cat_name(x->cat); snprintf(t, sizeof t, "> %s", acct_name(x->to)); return t;
    case 3: return acct_name(x->acct);
    }
    return bg_note(B, x->note);
}
static unsigned txn_colour(struct zt_w *w, int row, int col)
{
    (void)w;
    if (row >= nshown || shown[row] >= BG_N(B, BO_TXN)) return 0;
    const struct bg_txn *x = &BG_TXN(B)[shown[row]];
    return col == 1 && x->amt > 0 && !x->to ? zt_th.col[ZC_OK] : col == 2 && !x->cat && !x->to ? zt_th.col[ZC_DIM] : 0;
}
static void txn_sort(struct zt_w *w, int col, int desc) { (void)w; sortcol = col; sortdesc = desc; due = 1; }
static void txn_goto(int i)             /* the line i chosen, when it is among the ones shown */
{
    for (int r = 0; r < nshown; r++) if (shown[r] == i) { vw[V_TXN]->value = r; return; }
}

/* ---- accounts, recurring items, categories, rules ---- */
static int arow[BG_ACCTS], narow, crow_n, *crow;
static s64 abal[BG_ACCTS], aall;
static void acct_make(void)
{
    narow = 0;
    aall = 0;
    bg_balances(B, today, abal);
    for (int i = 1; i < BG_N(B, BO_ACCT); i++) if (BG_ACCT(B)[i].used) { arow[narow++] = i; aall += abal[i]; }
}
static const char *acct_cell(struct zt_w *w, int row, int col)
{
    (void)w;
    if (row == narow) return col == 0 ? "Together" : col == 3 ? money(aall) : "";
    if (row > narow) return "";
    const struct bg_acct *a = &BG_ACCT(B)[arow[row]];
    return col == 0 ? a->name : col == 1 ? bg_kind[a->kind] : col == 2 ? money(a->open) : money(abal[arow[row]]);
}
static int acct_font(struct zt_w *w, int row, int col) { (void)w; (void)col; return row == narow ? ZF_BOLD : 0; }
static unsigned acct_colour(struct zt_w *w, int row, int col) { (void)w; return col == 3 && (row == narow ? aall : row < narow ? abal[arow[row]] : 0) < 0 ? zt_th.col[ZC_DANGER] : 0; }
static const char *every_text(const struct bg_rec *r)
{
    static char t[24];
    static const char *const un[4] = { "", "week", "month", "year" };
    if (r->every == 1) snprintf(t, sizeof t, "%s", un[r->unit & 3]);
    else snprintf(t, sizeof t, "%d %ss", r->every, un[r->unit & 3]);
    return t;
}
static const char *rec_cell(struct zt_w *w, int row, int col)
{
    static char t[BG_NAME + 4];
    (void)w;
    if (row >= BG_N(B, BO_REC)) return "";
    const struct bg_rec *r = &BG_REC(B)[row];
    int d = bg_occ(r, r->n);
    switch (col) {
    case 0: if (!d || (r->end && d > r->end)) return "ended"; bg_datetext(d, t); return t;
    case 1: return money(r->amt);
    case 2: if (!r->to) return cat_name(r->cat); snprintf(t, sizeof t, "> %s", acct_name(r->to)); return t;
    case 3: return acct_name(r->acct);
    case 4: return bg_note(B, r->note);
    }
    return every_text(r);
}
static void cat_make(void)
{
    int nc = BG_N(B, BO_CAT), *r = realloc(crow, (size_t)(nc + 1) * sizeof *r);
    crow_n = 0;
    if (!r) return;
    crow = r;
    for (int k = BC_INCOME; k >= BC_EXPENSE; k--) for (int i = 1; i < nc; i++) {
        if (!BG_CAT(B)[i].used || BG_CAT(B)[i].kind != k || BG_CAT(B)[i].of) continue;
        crow[crow_n++] = i;
        for (int j = 1; j < nc; j++) if (BG_CAT(B)[j].used && BG_CAT(B)[j].of == i) crow[crow_n++] = j;       /* its items under it */
    }
    year_make();
}
static const char *cat_cell(struct zt_w *w, int row, int col)
{
    (void)w;
    if (row >= crow_n) return "";
    const struct bg_cat *c = &BG_CAT(B)[crow[row]];
    if (col == 0) return cat_line(crow[row], 0);
    if (col == 1) return c->of ? "Item" : c->kind == BC_INCOME ? "Income" : "Expense";
    if (col == 2) {                     /* (what its items have together when it has none of its own) */
        s64 b = c->budget;
        for (int i = 1; !c->budget && !c->of && i < BG_N(B, BO_CAT); i++) if (BG_CAT(B)[i].used && BG_CAT(B)[i].of == crow[row]) b += BG_CAT(B)[i].budget;
        return b ? money(b) : "";
    }
    s64 v = ncat_y > crow[row] ? bg_cat_total(B, ysum + 12 * ncat_y, crow[row]) : 0;
    return v ? money(c->kind == BC_INCOME ? v : -v) : "";
}
static const char *rule_cell(struct zt_w *w, int row, int col)
{
    (void)w;
    if (row >= BG_N(B, BO_RULE)) return "";
    return col ? cat_name(BG_RULE(B)[row].cat) : BG_RULE(B)[row].text;
}

/* ---- everything as it is now ---- */
static void label(struct zt_w *w, char *buf, int cap, const char *t)
{
    if (!strcmp(buf, t)) return;
    snprintf(buf, (size_t)cap, "%s", t);
    zt_settext(w, buf);
}
static void refresh(void)
{
    char t[200];
    unsigned t0 = sys_hrtime();
    due = 0;
    if (view == V_YEAR || (view == V_TXN && period == 1)) snprintf(t, sizeof t, "%d", ym / 12);
    else if (view == V_TXN && period == 2) snprintf(t, sizeof t, "All");
    else snprintf(t, sizeof t, "%s %d", mname[ym % 12], ym / 12);
    label(mon_l, mon_t, sizeof mon_t, t);
    t[0] = 0;
    switch (view) {
    case V_MONTH:
        month_make();
        zt_docview_set(vw[view], nmrow * zt_th.row, vw[view]->top);
        snprintf(t, sizeof t, "In %s   Out %s   Left %s %s", money(mtot[0]), money(-mtot[1]), money(mtot[0] + mtot[1]), B->currency);
        say("month %d-%02d: %s", ym / 12, ym % 12 + 1, t);
        break;
    case V_YEAR: {
        year_make();
        int q = !year_fits();
        if (q != yq) {                  /* the other table */
            yq = q;
            ytab[q]->value = vw[V_YEAR]->value;
            vw[V_YEAR]->flags |= ZWF_HIDE;
            vw[V_YEAR] = ytab[q];
            vw[V_YEAR]->flags &= (u8)~ZWF_HIDE;
            win->focus = vw[V_YEAR];
            zt_relayout(win);
        }
        zt_setcount(vw[view], nyrow);
        zt_draw(ychart);
        say("year %d: %s, left %s", ym / 12, yq ? "quarters" : "months", nyrow ? whole(year_month(nyrow - 1, 12)) : "");
        break;
    }
    case V_TXN: {
        s64 s = 0;
        txn_make();
        for (int i = 0; i < nshown; i++) if (!BG_TXN(B)[shown[i]].to) s += BG_TXN(B)[shown[i]].amt;
        zt_setcount(vw[view], nshown);
        say("transactions: %d shown, sum %s, find '%s', period %d", nshown, money(s), findt, period);
        snprintf(t, sizeof t, "%d line%s   Sum %s %s%s%.40s%s", nshown, nshown == 1 ? "" : "s", money(s), B->currency, findt[0] ? "   Found: \"" : "", findt, findt[0] ? "\" (Esc: all)" : "");
        break;
    }
    case V_ACCT:
        acct_make();
        zt_setcount(vw[view], narow + 1);
        say("accounts: %d, together %s", narow, money(aall));
        break;
    case V_REC: zt_setcount(vw[view], BG_N(B, BO_REC)); break;
    case V_CAT:
        cat_make();
        zt_setcount(vw[view], crow_n);
        break;
    case V_RULE:
        zt_setcount(vw[view], BG_N(B, BO_RULE));
        snprintf(t, sizeof t, "A bank's line with the text in it gets the category");
        break;
    }
    label(stat_l, stat_t, sizeof stat_t, t);
    show_title();
    say("view %s %d-%02d: %d rows in %u us", vname[view], ym / 12, ym % 12 + 1, view == V_MONTH ? nmrow : vw[view]->count, usec(sys_hrtime() - t0));
}
static void view_show(int v)
{
    for (int i = 0; i < V_N; i++) vw[i]->flags = (u8)(i == v ? vw[i]->flags & ~ZWF_HIDE : vw[i]->flags | ZWF_HIDE);
    ytab[!yq]->flags |= ZWF_HIDE;
    ychart->flags = (u8)(v == V_YEAR && ych_room() ? ychart->flags & ~ZWF_HIDE : ychart->flags | ZWF_HIDE);
    seg_p->flags = (u8)(v == V_TXN ? seg_p->flags & ~ZWF_HIDE : seg_p->flags | ZWF_HIDE);
    view = v;
    if (seg_v->value != v) { seg_v->value = v; }
    if (win) { win->focus = vw[v]; zt_relayout(win); }
    if (vw[v]->kind == ZW_TABLE && vw[v]->value < 0) vw[v]->value = 0;
    if (v == V_YEAR) { ych_all = 1; ych_row = vw[v]->value; }
    due = 1;
}

/* ================================================================ the form line */
enum { F_NONE, F_TXN, F_ACCT, F_CAT, F_REC, F_RULE, F_BUD, F_FIND, F_ITEM };
static int f_kind, f_row;               /* f_row -1: a new one */
static struct zt_w *form_b;             /* the form's second row */
static const struct { u8 n; const char *l[6]; } fdef[] = {
    { 0, { 0 } },
    { 5, { "Day", "Amount", "Category, or > account", "Account", "Note" } },
    { 3, { "Account", "Bank, cash, savings or card", "Opening balance" } },
    { 4, { "Category", "Expense or income", "Budget a month", "An item of (or nothing)" } },
    { 6, { "First day", "Amount", "Category, or > account", "Account", "Note", "Every" } },
    { 2, { "Text in the bank's line", "Category" } },
    { 2, { "", "Every month" } },
    { 1, { "Find in the transactions" } },
    { 2, { "", "Budget a month" } },
};
static char bud_l[80];
static void form_close(void)
{
    if (!f_kind) return;
    f_kind = F_NONE;
    form->flags |= ZWF_HIDE;
    stat_l->flags &= (u8)~ZWF_HIDE;
    win->focus = vw[view];
    zt_relayout(win);
}
static void form_set(int i, const char *t)
{
    snprintf(fbuf[i], sizeof fbuf[i], "%s", t);
    ffld[i]->len = ffld[i]->cur = (unsigned short)strlen(fbuf[i]);
    ffld[i]->top = 0;
    ffld[i]->xflags |= ZWX_ALL;         /* (typing replaces what stands there) */
}
static const char *signed_money(s64 a)
{
    static char t[44];
    snprintf(t, sizeof t, "%s%s", a > 0 ? "+" : "", money(a));
    return t;
}
static void form_open(int kind, int row)
{
    char d[44];
    f_kind = kind;
    f_row = row;
    for (int i = 0; i < 6; i++) {
        fbox[i]->flags = (u8)(i < fdef[kind].n ? fbox[i]->flags & ~ZWF_HIDE : fbox[i]->flags | ZWF_HIDE);
        if (i >= fdef[kind].n) continue;
        flab[i]->text = fdef[kind].l[i];
        form_set(i, "");
    }
    form_b->flags = (u8)(fdef[kind].n > 3 ? form_b->flags & ~ZWF_HIDE : form_b->flags | ZWF_HIDE);
    fbtn[0]->flags = (u8)(fdef[kind].n > 3 ? fbtn[0]->flags | ZWF_HIDE : fbtn[0]->flags & ~ZWF_HIDE);
    bg_datetext(today, d);
    switch (kind) {
    case F_TXN:
        form_set(0, d);
        form_set(3, acct_name(cur_acct));
        if (row >= 0) {
            const struct bg_txn *t = &BG_TXN(B)[row];
            bg_datetext(t->day, d);
            form_set(0, d);
            form_set(1, signed_money(t->amt));
            if (t->to) { snprintf(d, sizeof d, "> %s", acct_name(t->to)); form_set(2, d); }
            else form_set(2, cat_name(t->cat));
            form_set(3, acct_name(t->acct));
            form_set(4, bg_note(B, t->note));
        } else if (ym != bg_ym(today)) { bg_datetext(bg_day(ym / 12, ym % 12 + 1, 1), d); form_set(0, d); }      /* (another month is shown: a line for it) */
        break;
    case F_ACCT:
        form_set(1, "Bank");
        if (row >= 0) { const struct bg_acct *a = &BG_ACCT(B)[row]; form_set(0, a->name); form_set(1, bg_kind[a->kind]); form_set(2, money(a->open)); }
        break;
    case F_CAT:
        form_set(1, "Expense");
        if (row >= 0) { const struct bg_cat *c = &BG_CAT(B)[row]; form_set(0, c->name); form_set(1, c->kind ? "Income" : "Expense"); form_set(2, c->budget ? money(c->budget) : ""); form_set(3, cat_name(c->of)); }
        break;
    case F_REC:
        form_set(0, d);
        form_set(3, acct_name(cur_acct));
        form_set(5, "month");
        if (row >= 0) {
            const struct bg_rec *r = &BG_REC(B)[row];
            bg_datetext(r->start, d);
            form_set(0, d);
            form_set(1, signed_money(r->amt));
            if (r->to) { snprintf(d, sizeof d, "> %s", acct_name(r->to)); form_set(2, d); }
            else form_set(2, cat_name(r->cat));
            form_set(3, acct_name(r->acct));
            form_set(4, bg_note(B, r->note));
            form_set(5, every_text(r));
        }
        break;
    case F_RULE:
        if (row >= 0) { form_set(0, BG_RULE(B)[row].text); form_set(1, cat_name(BG_RULE(B)[row].cat)); }
        break;
    case F_BUD:
        snprintf(bud_l, sizeof bud_l, "%.24s in %s", cat_name(row), mname[ym % 12]);
        flab[0]->text = bud_l;
        form_set(0, bg_bud_typed(B, row, ym) ? money(bg_bud_typed(B, row, ym)) : "");
        form_set(1, BG_CAT(B)[row].budget ? money(BG_CAT(B)[row].budget) : "");
        break;
    case F_FIND: form_set(0, findt); break;
    case F_ITEM:                        /* row: the category it goes into */
        snprintf(bud_l, sizeof bud_l, "An item of %.39s", cat_name(row));
        flab[0]->text = bud_l;
        break;
    }
    form->flags &= (u8)~ZWF_HIDE;
    if (win->h < 300) stat_l->flags |= ZWF_HIDE;        /* (a small window: the form has its line) */
    win->focus = ffld[kind == F_TXN && row < 0 ? 1 : 0];
    zt_relayout(win);
}
static int ends(int e, const char *what)        /* a step's end: its error said -> 1 when all is well */
{
    int m = bg_end(B);
    due = 1;
    if (e >= 0 && !m) return 1;
    if (e == -ENOMEM || (e >= 0 && m)) info(ZTI_ERROR, 0, "Not enough memory%s", e >= 0 ? ": done, but it cannot be undone" : "");
    else info(ZTI_ERROR, 600, "%s", what);
    return e >= 0;
}
/* a typed category: its number, a transfer's account in *to, or a new category of that name (said in *made) -> 0, -1 */
static int typed_cat(const char *s, int sign, int *cat, int *to, int *made)
{
    *cat = *to = *made = 0;
    while (*s == ' ') s++;
    if (!*s) return 0;
    if (*s == '>') {
        s++;
        if (!(*to = bg_acct_find(B, s, (int)strlen(s)))) { info(ZTI_ERROR, 600, "No account begins with \"%.40s\"", s + (*s == ' ')); return -1; }
        return 0;
    }
    if ((*cat = bg_cat_find(B, s, (int)strlen(s)))) return 0;
    const char *sl = strchr(s, '/'), *it = sl ? sl + 1 : 0;
    while (it && *it == ' ') it++;
    int of = sl ? bg_cat_find(B, s, (int)(sl - s)) : 0;
    if (of && *it && !BG_CAT(B)[of].of) {       /* CATEGORY/ITEM: a new item of it */
        *cat = bg_cat_add(B, it, BG_CAT(B)[of].kind, 0);
        if (*cat == -EEXIST) { info(ZTI_ERROR, 600, "Another category or item is called \"%.40s\"", it); return -1; }
        if (*cat >= 0 && bg_cat_put(B, *cat, of) >= 0) { *made = 1; return 0; }
        info(ZTI_ERROR, 600, "No room for another item");
        return -1;
    }
    if ((*cat = bg_cat_add(B, s, sign > 0 ? BC_INCOME : BC_EXPENSE, 0)) < 0) { info(ZTI_ERROR, 600, "No room for another category"); return -1; }
    *made = 1;
    return 0;
}
static int typed_acct(const char *s, int *acct)
{
    while (*s == ' ') s++;
    *acct = *s ? bg_acct_find(B, s, (int)strlen(s)) : bg_acct_ok(B, cur_acct) ? cur_acct : 0;
    if (!*acct) { if (*s) info(ZTI_ERROR, 600, "No account begins with \"%.40s\": accounts are made in Accounts", s); else info(ZTI_ERROR, 600, "Which account?"); return -1; }
    return 0;
}
static int typed_amount(const char *s, s64 *a, int *sign)
{
    if (bg_amount(s, (int)strlen(s), B->decimals, B->point, a, sign)) return 0;
    info(ZTI_ERROR, 600, "\"%.40s\" is not an amount", s);
    return -1;
}
/* what was spent is typed without a sign: an amount with none is money out, unless its category is income */
static s64 by_kind(s64 a, int sign, int cat) { return sign || !a ? a : cat && BG_CAT(B)[cat].kind == BC_INCOME ? a : -a; }
static int typed_every(const char *s, int *unit, int *every)
{
    int n = 0;
    while (*s == ' ') s++;
    while (*s >= '0' && *s <= '9' && n < 100) n = n * 10 + *s++ - '0';
    while (*s == ' ') s++;
    int c = tolower((u8)*s);
    *every = n ? n : 1;
    *unit = c == 'w' || c == 'v' ? BU_WEEK : c == 'y' || (u8)*s == 0xC3 ? BU_YEAR : BU_MONTH;
    if (c == 'q' || c == 'k') *every *= 3;
    if (c == 'd') { if (*every % 7) return -1; *unit = BU_WEEK; *every /= 7; }
    return (*s && !strchr("wvymqkd", c) && (u8)*s != 0xC3) || *every > 99 ? -1 : 0;
}
static void cat_goto(int c)             /* the line of a category or an item chosen in the view shown */
{
    if (view == V_MONTH) { for (int i = 0; i < nmrow; i++) if (mrow[i].kind == MR_CAT && mrow[i].cat == c) { month_sel(i); return; } }
    else if (view == V_YEAR || view == V_CAT)
        for (int i = 0, n = view == V_YEAR ? nyrow : crow_n; i < n; i++) if ((view == V_YEAR ? yrow : crow)[i] == c) { vw[view]->value = i; zt_setcount(vw[view], n); return; }
}
static void form_commit(void)
{
    int kind = f_kind, row = f_row, e = 0, cat, to, made = 0, acct, sign, day;
    s64 a = 0;
    char key[BG_NAME] = "";
    switch (kind) {
    case F_FIND:
        snprintf(findt, sizeof findt, "%s", fbuf[0]);
        form_close();
        if (view != V_TXN) view_show(V_TXN);
        if (findt[0] && period == 0) { period = 2; seg_p->value = 2; zt_draw(seg_p); }     /* (found among all of them) */
        due = 1;
        return;
    case F_TXN: case F_REC: {
        int unit = BU_MONTH, every = 1, more = 0, at;
        if (!bg_date(fbuf[0], (int)strlen(fbuf[0]), today, &day)) { info(ZTI_ERROR, 600, "\"%.40s\" is not a day: 2026-12-24, 24/12 or 24", fbuf[0]); win->focus = ffld[0]; return; }
        if (typed_amount(fbuf[1], &a, &sign)) { win->focus = ffld[1]; return; }
        if (kind == F_REC && typed_every(fbuf[5], &unit, &every)) { info(ZTI_ERROR, 600, "Every what? week, 2 weeks, month, 3 months, quarter, year"); win->focus = ffld[5]; return; }
        if (typed_acct(fbuf[3], &acct)) { win->focus = ffld[3]; return; }
        bg_begin(B, kind == F_REC ? (row < 0 ? "Add a recurring item" : "Change a recurring item") : row < 0 ? "Add a transaction" : "Change a transaction");
        if (typed_cat(fbuf[2], sign, &cat, &to, &made)) { bg_end(B); win->focus = ffld[2]; return; }
        if (to == acct) { bg_end(B); info(ZTI_ERROR, 600, "A transfer goes to another account"); win->focus = ffld[2]; return; }
        a = by_kind(a, sign, cat);
        if (kind == F_REC) {
            struct bg_rec r = { day, 0, 0, a, 0, (u16)cat, (u8)acct, (u8)to, (u8)unit, (u8)every };
            if (row >= 0 && BG_REC(B)[row].start == day && BG_REC(B)[row].unit == unit && BG_REC(B)[row].every == every) r.n = BG_REC(B)[row].n;   /* (as far as it was entered) */
            e = row < 0 ? bg_rec_add(B, &r, fbuf[4]) : bg_rec_set(B, row, &r, fbuf[4]);
            if (e >= 0) more = bg_due(B, today);
            if (!ends(e, "That is not a recurring item")) return;
            cur_acct = acct;
            vw[V_REC]->value = e;
            form_close();
            if (more) info(ZTI_OK, 600, "%d of it entered up to today (Ctrl+Z takes them back)", more);
            say("recurring %s: %d entered", row < 0 ? "added" : "changed", more);
            return;
        }
        struct bg_txn t = { day, a, 0, (u16)cat, (u8)acct, (u8)to, row >= 0 ? BG_TXN(B)[row].flags : 0 };
        int learn = row >= 0 && cat && !BG_TXN(B)[row].cat && (t.flags & BT_BANK);
        at = e = row < 0 ? bg_txn_add(B, &t, fbuf[4]) : bg_txn_set(B, row, &t, fbuf[4]);
        if (e >= 0 && learn) more = bg_learn(B, e, cat, key);
        if (!ends(e, "That is not a transaction")) return;
        cur_acct = acct;
        if (bg_ym(day) != ym && period == 0 && view == V_TXN) ym = bg_ym(day);     /* (the month it went to) */
        refresh();
        if (view == V_TXN) { txn_goto(at); zt_setcount(vw[V_TXN], nshown); }
        if (key[0]) info(ZTI_OK, 900, "Remembered: \"%s\" is %s%s (Rules)", key, cat_name(cat), more ? ", and the other lines with it" : "");
        else if (made) info(ZTI_OK, 600, "A new %s%s: %s", BG_CAT(B)[cat].of ? "item of " : "category", cat_name(BG_CAT(B)[cat].of), cat_name(cat));
        else if (row < 0) info(ZTI_OK, 300, "Added: %s %s", money(a), to ? acct_name(to) : cat_name(cat));
        say("txn %s at %d: %s cat %d to %d learnt %d", row < 0 ? "added" : "changed", at, money(a), cat, to, more);
        if (row >= 0) { form_close(); return; }
        form_set(1, "");                /* the next one: the day and the account stay */
        form_set(2, "");
        form_set(4, "");
        win->focus = ffld[1];
        zt_relayout(win);
        return;
    }
    case F_ACCT: case F_CAT: {
        int k = -1, c = tolower((u8)fbuf[1][0]);
        if (kind == F_ACCT) { for (int i = 0; i < BA_N; i++) if (c == tolower((u8)bg_kind[i][0]) && (i != BA_CASH || tolower((u8)fbuf[1][2]) != 'r')) { k = i; break; } if (!c) k = BA_BANK; }
        else k = !c || c == 'e' || c == 'u' ? BC_EXPENSE : c == 'i' ? BC_INCOME : -1;
        if (k < 0) { info(ZTI_ERROR, 600, kind == F_ACCT ? "Bank, cash, savings or card?" : "Expense or income?"); win->focus = ffld[1]; return; }
        if (fbuf[2][0] && typed_amount(fbuf[2], &a, &sign)) { win->focus = ffld[2]; return; }
        int of = 0;
        const char *in = fbuf[3];
        while (*in == ' ') in++;
        if (kind == F_CAT && *in) {
            if (!(of = bg_cat_find(B, in, (int)strlen(in)))) { info(ZTI_ERROR, 600, "No category begins with \"%.40s\"", in); win->focus = ffld[3]; return; }
            if (bg_cat_may(B, row < 0 ? 0 : row, of)) { info(ZTI_ERROR, 900, of == row ? "Not an item of itself" : BG_CAT(B)[of].of ? "%s is an item itself: items have none" : "It has items itself: it cannot be one of %s", cat_name(of)); win->focus = ffld[3]; return; }
        }
        bg_begin(B, kind == F_ACCT ? (row < 0 ? "Add an account" : "Change an account") : row < 0 ? "Add a category" : "Change a category");
        if (kind == F_ACCT) e = row < 0 ? bg_acct_add(B, fbuf[0], k, a) : bg_acct_set(B, row, fbuf[0], k, a);
        else {
            e = row < 0 ? bg_cat_add(B, fbuf[0], k, a < 0 ? -a : a) : bg_cat_set(B, row, fbuf[0], k, a < 0 ? -a : a);
            if (e >= 0 && of != BG_CAT(B)[e].of) {
                e = bg_cat_put(B, e, of);
                if (e >= 0 && !of) e = bg_cat_set(B, e, fbuf[0], k, a < 0 ? -a : a);   /* (an item no longer: of the kind typed) */
            }
        }
        if (!ends(e, e == -EEXIST ? "Another one has that name" : e == -ENOSPC ? "There is no room for more" : "It needs a name")) { win->focus = ffld[0]; return; }
        form_close();
        refresh();
        for (int i = 0; i < (kind == F_ACCT ? narow : crow_n); i++) if ((kind == F_ACCT ? arow[i] : crow[i]) == e) vw[view]->value = i;
        zt_draw(vw[view]);
        say("%s %s: %d", kind == F_ACCT ? "account" : "category", row < 0 ? "added" : "changed", e);
        return;
    }
    case F_ITEM:
        if (fbuf[1][0] && typed_amount(fbuf[1], &a, &sign)) { win->focus = ffld[1]; return; }
        bg_begin(B, "Add an item");
        e = bg_cat_add(B, fbuf[0], BG_CAT(B)[row].kind, a < 0 ? -a : a);
        if (e >= 0) e = bg_cat_put(B, e, row);
        if (!ends(e, e == -EEXIST ? "Another category or item has that name" : e == -ENOSPC ? "There is no room for more" : "It needs a name")) { win->focus = ffld[0]; return; }
        BG_CAT(B)[row].open = 1;
        refresh();
        cat_goto(e);
        info(ZTI_OK, 300, "Added: %s in %s", cat_name(e), cat_name(row));
        say("item added: %d of %d, %s", e, row, money(BG_CAT(B)[e].budget));
        form_set(0, "");                /* the next one */
        form_set(1, "");
        win->focus = ffld[0];
        zt_relayout(win);
        return;
    case F_RULE:
        if (!(cat = bg_cat_find(B, fbuf[1], (int)strlen(fbuf[1])))) { info(ZTI_ERROR, 600, "No category begins with \"%.40s\"", fbuf[1]); win->focus = ffld[1]; return; }
        bg_begin(B, row < 0 ? "Add a rule" : "Change a rule");
        e = row < 0 ? bg_rule_add(B, fbuf[0], cat) : bg_rule_set(B, row, fbuf[0], cat);
        if (e >= 0) made = bg_apply_rules(B);
        if (!ends(e, e == -EEXIST ? "Another rule has that text" : "A rule needs a text")) { win->focus = ffld[0]; return; }
        form_close();
        vw[V_RULE]->value = e;
        if (made) info(ZTI_OK, 600, "%d line%s without a category got one", made, made == 1 ? "" : "s");
        say("rule %s: %d lines", row < 0 ? "added" : "changed", made);
        return;
    case F_BUD: {
        s64 all = 0;
        if (fbuf[0][0] && typed_amount(fbuf[0], &a, &sign)) { win->focus = ffld[0]; return; }
        if (fbuf[1][0] && typed_amount(fbuf[1], &all, &sign)) { win->focus = ffld[1]; return; }
        a = a < 0 ? -a : a;
        all = all < 0 ? -all : all;
        const struct bg_cat *c = &BG_CAT(B)[row];
        bg_begin(B, "Change a budget");
        if (all != c->budget) e = bg_cat_set(B, row, c->name, c->kind, all);
        if (e >= 0) e = bg_bud_set(B, row, ym, a, a != all);     /* (the month's own only where it differs) */
        if (!ends(e, "That is not a budget")) return;
        form_close();
        say("budget of %d in %d: %s, every month %s", row, ym, money(a), money(all));
        return;
    }
    }
}
static void f_return(struct zt_w *w) { (void)w; if (f_kind) form_commit(); }
static void b_ok_fn(struct zt_w *w) { (void)w; if (f_kind) form_commit(); }
static void b_cancel_fn(struct zt_w *w) { (void)w; form_close(); }

/* ================================================================ files */
static void newdoc(struct budget *b, const char *p)
{
    form_close();
    keep_drop();                        /* (the one before it was saved, or let go) */
    bg_free(B);
    B = b;
    snprintf(path, sizeof path, "%s", p);
    findt[0] = 0;
    cur_acct = 1;
    for (int i = 1; i < BG_N(B, BO_ACCT); i++) if (BG_ACCT(B)[i].used) { cur_acct = i; break; }
    for (int i = 0; i < V_N; i++) { vw[i]->value = vw[i]->kind == ZW_TABLE ? 0 : vw[i]->value; vw[i]->top = 0; }
    msel = 1;
    bg_begin(B, "Recurring items entered");
    int n = bg_due(B, today);
    bg_end(B);
    if (n) info(ZTI_INFO, 900, "%d recurring item%s entered up to today (Ctrl+Z takes them back)", n, n == 1 ? "" : "s");
    due = 1;
    say("due %d", n);
}
static void imported(const char *p, char *d, unsigned n)
{
    struct bg_imp r;
    char a[12], b[12];
    unsigned t0 = sys_hrtime();
    bg_begin(B, "Read a bank's file");
    int e = bg_import(B, d, n, view == V_ACCT && vw[V_ACCT]->value < narow && vw[V_ACCT]->value >= 0 ? arow[vw[V_ACCT]->value] : 0, cur_acct, &r);
    int m = bg_end(B);
    due = 1;
    if (e) { info(ZTI_ERROR, 0, "%s: %s", base_of(p), r.why[0] ? r.why : why(e)); return; }
    bg_datetext(r.first, a);
    bg_datetext(r.last, b);
    if (!r.added) info(ZTI_INFO, 0, "%s: all %d lines are there already (%s)", base_of(p), r.dup, acct_name(r.acct));
    else {
        static char t[300];
        int k = snprintf(t, sizeof t, "%s: %d line%s to %s, %s to %s", base_of(p), r.added, r.added == 1 ? "" : "s", acct_name(r.acct), a, b);
        if (r.ruled) k += snprintf(t + k, sizeof t - (size_t)k, "; %d got a category by the rules", r.ruled);
        if (r.dup) k += snprintf(t + k, sizeof t - (size_t)k, "; %d were there already", r.dup);
        if (r.bad) k += snprintf(t + k, sizeof t - (size_t)k, "; %d lines were not understood", r.bad);
        if (m) snprintf(t + k, sizeof t - (size_t)k, "; no memory to undo it");
        info(r.bad ? ZTI_WARN : ZTI_OK, 0, "%s", t);
        ym = bg_ym(r.last);
        if (view != V_TXN) view_show(V_TXN);
    }
    say("imported %s: %d rows, %d added, %d there, %d bad, %d ruled, account %d in %u ms", base_of(p), r.rows, r.added, r.dup, r.bad, r.ruled, r.acct, (sys_hrtime() - t0) / 709u);
}
static void open_file(const char *p)
{
    unsigned n = 0, t0 = sys_hrtime();
    char *d = zslurp(p, 32u << 20, &n);         /* (as big as one is written: SB_MAX) */
    if (!d) { info(ZTI_ERROR, 0, "%s: %s", base_of(p), zwhy("not opened")); return; }
    if (n >= 12 && !memcmp(d, "FORM", 4)) {
        struct budget *b = bg_unpack((u8 *)d, n);
        free(d);
        if (!b) { info(ZTI_ERROR, 0, "%s: %s", base_of(p), bg_why); return; }
        newdoc(b, p);
        say("opened %s: %d transactions in %u ms", base_of(p), BG_N(B, BO_TXN), (sys_hrtime() - t0) / 709u);
        return;
    }
    imported(p, d, n);                  /* anything else is a bank's file for this document */
    free(d);
}
static int save_to(const char *p)
{
    u8 *d;
    unsigned t0 = sys_hrtime();
    int n = bg_pack(B, &d), r = n < 0 ? n : iff_save(p, d, (unsigned)n);
    if (n >= 0) free(d);
    if (r) { info(ZTI_ERROR, 0, "%s was not saved: %s", base_of(p), why(r)); return 0; }
    if (p != path) snprintf(path, sizeof path, "%s", p);
    B->saved = B->state;
    show_title();
    info(ZTI_OK, 300, "Saved %s", base_of(p));
    say("saved %s: %d bytes in %u ms", base_of(p), n, (sys_hrtime() - t0) / 709u);
    return 1;
}
static void (*after)(void);             /* what waits for the document to be saved or let go */
static void saved_as(const char *p)
{
    void (*f)(void) = after;
    char t[256];
    after = 0;
    if (!p) return;
    snprintf(t, sizeof t, "%s%s", p, strchr(base_of(p), '.') ? "" : ".zbudget");
    if (save_to(t) && f) f();
}
static const char *dir_now(void)
{
    static char d[256];
    if (path[0] && strrchr(path, '/')) { snprintf(d, sizeof d, "%s", path); char *s = strrchr(d, '/'); s[s == d] = 0; return d; }
    const char *h = getenv("HOME");
    return h ? h : "/";
}
static void save_as(void) { zt_choose("Save as", dir_now(), path[0] ? base_of(path) : "budget.zbudget", 1, saved_as); }
static void save(void)
{
    void (*f)(void) = after;
    if (!path[0]) { save_as(); return; }
    after = 0;
    if (save_to(path) && f) f();
}
static void ask_answer(struct zt_w *w)
{
    int v = w->value;
    void (*f)(void) = after;
    zt_info(bar, 0, 0, 0, 0, 0);
    if (v == 0) { save(); return; }
    after = 0;
    if (v == 1 && f) f();
}
static void unless_changed(void (*f)(void))
{
    static const char *const b[] = { "Save", "Do not save", "Cancel" };
    form_close();
    if (!bg_changed(B)) { f(); return; }
    after = f;
    zt_info(bar, ZTI_WARN, "The budget has changes that are not saved", b, 3, ask_answer);
}
/* the work in no file, kept (keep.h) */
static int keep_pack(u8 **d) { return bg_pack(B, d); }
static int keep_take(const char *p, u8 *d, unsigned n)
{
    struct budget *b = bg_unpack(d, n);
    if (!b) { info(ZTI_ERROR, 0, "The unsaved work: %s", bg_why); return -1; }
    newdoc(b, p);
    B->saved = ~0u;                     /* (no state has this number) */
    say("kept work back: %d transactions", BG_N(B, BO_TXN));
    return 0;
}
static unsigned keep_edits(void) { return B->state; }
static struct keep_ui kui = { 0, keep_take, unless_changed, keep_edits, 0 };
static void do_quit(void) { quit = 1; }
static void do_new(void)
{
    struct budget *b = bg_new(1);
    if (!b) { info(ZTI_ERROR, 0, "Not enough memory"); return; }
    newdoc(b, "");
}
static void opened(const char *p) { if (p) open_file(p); }
static void do_open(void) { zt_choose("Open", dir_now(), 0, 0, opened); }
static void import_chosen(const char *p)
{
    unsigned n = 0;
    if (!p) return;
    char *d = zslurp(p, 16u << 20, &n);
    if (!d) { info(ZTI_ERROR, 0, "%s: %s", base_of(p), zwhy("not opened")); return; }
    if (n >= 12 && !memcmp(d, "FORM", 4)) info(ZTI_ERROR, 0, "%s is a document, not a bank's file: File, Open", base_of(p));
    else imported(p, d, n);
    free(d);
}
static char drop_p[256];
static void do_drop(void) { open_file(drop_p); }
static void on_drop(struct zt_win *w, const char *paths)
{
    unsigned n = 0;
    (void)w;
    snprintf(drop_p, sizeof drop_p, "%s", paths);
    char *e = strchr(drop_p, '\n');
    if (e) *e = 0;
    int fd = sys_open(drop_p, O_RDONLY);
    char h[4] = "";
    if (fd >= 0) { n = (unsigned)sys_read(fd, h, 4); sys_close(fd); }
    if (n == 4 && !memcmp(h, "FORM", 4)) unless_changed(do_drop);
    else do_drop();                     /* (a bank's file goes into this document) */
}
static void export_to(const char *p)
{
    char t[256], *o;
    if (!p) return;
    snprintf(t, sizeof t, "%s%s", p, strchr(base_of(p), '.') ? "" : ".csv");
    if (view != V_TXN) txn_make();
    int n = bg_export(B, shown, nshown, B->point == ',' ? ';' : ',', &o), r = n < 0 ? n : iff_save(t, o, (unsigned)n);
    if (n >= 0) free(o);
    if (r) info(ZTI_ERROR, 0, "%s was not written: %s", base_of(t), why(r));
    else info(ZTI_OK, 600, "%s: %d line%s", base_of(t), nshown, nshown == 1 ? "" : "s");
    say("exported %s: %d lines, %d bytes", base_of(t), nshown, n);
}
/* ---- a month or a year as a sheet, or printed: the part's ---- */
extern const unsigned long budgetimp_n, budgetimp_hash;
extern char *const budgetimp_tab[];
static int out_year, out_pdf, busy;
static void out_step(const char *what) { zt_info(bar, ZTI_INFO, what, 0, 0, 0); zt_step(0); }
static void out_to(const char *p)
{
    static const struct zpart_imports imp = { &budgetimp_n, &budgetimp_hash, budgetimp_tab, 0 };
    static struct bgjob j;
    char t[256];
    const char *w, *x;
    unsigned t0 = sys_hrtime();
    if (!p) return;
    x = strrchr(base_of(p), '.');
    snprintf(t, sizeof t, "%s%s", p, x ? "" : out_pdf ? ".pdf" : ".zsheet");
    x = strrchr(base_of(t), '.');
    memset(&j, 0, sizeof j);
    j.kind = out_pdf ? BGO_PDF : !strcmp(x, ".xlsx") ? BGO_XLSX : !strcmp(x, ".ods") ? BGO_ODS : BGO_ZSHEET;
    bgout_fn (*start)(void) = (bgout_fn (*)(void))zpart_load(BUDGET_PART, &imp, &w);
    if (!start) { info(ZTI_ERROR, 0, "No report: " BUDGET_PART " %s (the package zenith-budget brings it)", w); return; }
    j.b = B;
    j.path = t;
    j.year = ym / 12;
    j.month = out_year ? 0 : ym % 12 + 1;
    j.today = today;
    j.step = out_step;
    busy = 1;
    int r = start()(&j);
    busy = 0;
    zpart_unload((void *)start);
    if (r) info(ZTI_ERROR, 0, "%s was not written: %s", base_of(t), j.why[0] ? j.why : why(r));
    else if (out_pdf) info(ZTI_OK, 600, "%s: %d page%s", base_of(t), j.pages, j.pages == 1 ? "" : "s");
    else info(ZTI_OK, 600, "%s written: Sheet opens it", base_of(t));
    say("report %s: %d in %u ms", base_of(t), r, (sys_hrtime() - t0) / 709u);
}
static void out_ask(int year, int pdf)
{
    char t[80], h[80];
    out_year = year;
    out_pdf = pdf;
    if (year) snprintf(t, sizeof t, "budget-%d.%s", ym / 12, pdf ? "pdf" : "zsheet");
    else snprintf(t, sizeof t, "budget-%d-%02d.%s", ym / 12, ym % 12 + 1, pdf ? "pdf" : "zsheet");
    if (year) snprintf(h, sizeof h, "%d as %s", ym / 12, pdf ? "a PDF" : "a sheet (.zsheet, .xlsx, .ods)");
    else snprintf(h, sizeof h, "%s %d as %s", mname[ym % 12], ym / 12, pdf ? "a PDF" : "a sheet (.zsheet, .xlsx, .ods)");
    static char head[80];
    strcpy(head, h);
    zt_choose(head, dir_now(), t, 1, out_to);
}

/* ================================================================ what the keys and menus do */
enum { A_NONE, A_UP, A_DOWN, A_PGUP, A_PGDN, A_FIRST, A_LAST, A_ADD, A_TRANSFER, A_EDIT, A_DELETE, A_CANCEL, A_UNDO, A_REDO, A_FIND,
       A_NEW, A_OPEN, A_SAVE, A_SAVEAS, A_CLOSE, A_IMPORT, A_EXPORT, A_SHEETM, A_SHEETY, A_PDFM, A_PDFY, A_PREV, A_NEXT, A_PREVY, A_NEXTY, A_TODAY,
       A_VMONTH, A_VYEAR, A_VTXN, A_VACCT, A_VREC, A_VCAT, A_VRULE, A_PERIOD, A_DUE, A_RULES, A_HELP, A_ITEM, A_ITEMS, A_N };
static const char *const actname[A_N] = { "none", "up", "down", "page-up", "page-down", "first", "last", "add", "transfer", "edit", "delete", "cancel", "undo", "redo", "find",
    "new", "open", "save", "save-as", "close", "import", "export-csv", "sheet-month", "sheet-year", "pdf-month", "pdf-year", "previous-month", "next-month",
    "previous-year", "next-year", "this-month", "month", "year", "transactions", "accounts", "recurring", "categories", "rules", "period", "enter-due", "apply-rules", "help", "add-item", "show-items" };
static const char defaults[] =
    "# zenith-budget's keys (docs/man/zenith-budget.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "# While a form's field is filled in, its own keys hold (Left, Right, Tab to the next field, Return, Esc).\n[main]\n"
    "<Up> up\n<Down> down\n<S-Up> page-up\n<S-Down> page-down\n<C-Up> first\n<C-Down> last\n<Left> previous-month\n<Right> next-month\n"
    "<S-Left> previous-year\n<S-Right> next-year\n<C-g> this-month\n<Return> edit\n<F2> edit\na add\n+ add\n<C-a> add\nt transfer\n<C-t> transfer\ni add-item\n<Space> show-items\n"
    "<Del> delete\n<Esc> cancel\n<C-z> undo\n<C-y> redo\n<C-f> find\n/ find\n<C-n> new\n<C-o> open\n<C-s> save\n<C-w> close\n<C-q> close\n"
    "<C-b> import\n<C-e> export-csv\n<M-s> sheet-month\n<M-y> sheet-year\n<C-p> pdf-month\n<M-p> pdf-year\n<F1> help\n<Help> help\n<F3> period\n"
    "<F4> month\n<F5> year\n<F6> transactions\n<F7> accounts\n<F8> recurring\n<F9> categories\n<F10> rules\n<C-d> enter-due\n<C-r> apply-rules\n";
static struct kbind binds[96];
static struct keyset K = { actname, A_N, binds, 0, 96, "" };

static int row_now(void) { return view == V_MONTH ? msel : vw[view]->value; }
static int cat_now(void)                /* the category or the item of the line chosen (0: none) */
{
    int r = row_now(), c = 0;
    if (view == V_MONTH) c = r > 0 && r < nmrow ? mrow[r].cat * (mrow[r].kind == MR_CAT || mrow[r].kind == MR_REST) : 0;
    else if (view == V_YEAR) { c = r >= 0 && r < nyrow ? yrow[r] : 0; c = c < -Y_REST ? -c - Y_REST : c < 0 ? 0 : c; }
    else if (view == V_CAT) c = r >= 0 && r < crow_n ? crow[r] : 0;
    return bg_cat_ok(B, c) ? c : 0;
}
static void items_show(void)            /* the category's items shown or not; on an item: its category closed */
{
    int c = cat_now();
    if (c && BG_CAT(B)[c].of) c = BG_CAT(B)[c].of;
    if (view == V_CAT || (view != V_MONTH && view != V_YEAR)) return;   /* (Categories shows them always) */
    if (!c || !bg_cat_items(B, c)) { info(ZTI_INFO, 400, c ? "%s has no items: i adds one" : "Choose a category to see its items", cat_name(c)); return; }
    BG_CAT(B)[c].open ^= 1;             /* (how it is shown is no change of the document: saved with the next one) */
    refresh();
    cat_goto(c);
    say("items of %d %s", c, BG_CAT(B)[c].open ? "shown" : "hidden");
}
static void item_add(void)
{
    int c = cat_now();
    if (c && BG_CAT(B)[c].of) c = BG_CAT(B)[c].of;
    if (c) form_open(F_ITEM, c);
    else info(ZTI_INFO, 600, "Choose the category first, in Month or Categories: the item goes into it");
}
static void edit_row(void)
{
    int r = row_now();
    switch (view) {
    case V_MONTH: if (r > 0 && r < nmrow && (mrow[r].kind == MR_CAT || mrow[r].kind == MR_REST)) form_open(F_BUD, mrow[r].cat); else info(ZTI_INFO, 400, "Choose a category to give it a budget"); break;
    case V_YEAR: if (r >= 0 && r < nyrow && yrow[r] > 0) { view_show(V_MONTH); refresh(); for (int i = 0; i < nmrow; i++) if (mrow[i].kind == MR_CAT && mrow[i].cat == yrow[r]) month_sel(i); } break;
    case V_TXN: if (r >= 0 && r < nshown) form_open(F_TXN, shown[r]); break;
    case V_ACCT: if (r >= 0 && r < narow) form_open(F_ACCT, arow[r]); break;
    case V_REC: if (r >= 0 && r < BG_N(B, BO_REC)) form_open(F_REC, r); break;
    case V_CAT: if (r >= 0 && r < crow_n) form_open(F_CAT, crow[r]); break;
    case V_RULE: if (r >= 0 && r < BG_N(B, BO_RULE)) form_open(F_RULE, r); break;
    }
}
static void delete_row(void)
{
    int r = row_now(), e = -ENOENT;
    const char *what = "Choose a line first";
    switch (view) {
    case V_MONTH:
        if (r > 0 && r < nmrow && mrow[r].kind == MR_CAT && bg_bud_own(B, mrow[r].cat, ym)) {
            bg_begin(B, "The usual budget again");
            e = bg_bud_set(B, mrow[r].cat, ym, 0, 0);
        } else what = "This month has no budget of its own here";
        break;
    case V_TXN: if (r >= 0 && r < nshown) { bg_begin(B, "Delete a transaction"); e = bg_txn_del(B, shown[r]); } break;
    case V_ACCT:
        if (r >= 0 && r < narow) { bg_begin(B, "Delete an account"); e = bg_acct_del(B, arow[r]); what = "This account has transactions or recurring items: it stays"; }
        break;
    case V_REC: if (r >= 0 && r < BG_N(B, BO_REC)) { bg_begin(B, "Delete a recurring item"); e = bg_rec_del(B, r); } break;
    case V_CAT: if (r >= 0 && r < crow_n) { bg_begin(B, "Delete a category"); e = bg_cat_del(B, crow[r]); } break;
    case V_RULE: if (r >= 0 && r < BG_N(B, BO_RULE)) { bg_begin(B, "Delete a rule"); e = bg_rule_del(B, r); } break;
    }
    if (e == -ENOENT) { info(ZTI_INFO, 400, "%s", what); return; }
    if (ends(e, what)) { info(ZTI_INFO, 300, "Deleted (Ctrl+Z brings it back)"); say("deleted row %d", r); }
}
static void undo(int re)
{
    const char *w = re ? bg_redo(B) : bg_undo(B);
    form_close();
    due = 1;
    if (!w) { info(ZTI_INFO, 300, re ? "Nothing to redo" : "Nothing to undo"); return; }
    info(ZTI_INFO, 300, "%s: %s", re ? "Done again" : "Undone", w);
    say("%s %s", re ? "redo" : "undo", w);
}
static void act(int a)
{
    switch (a) {
    case A_ADD: case A_TRANSFER:
        form_close();
        if (view == V_YEAR || view == V_MONTH) view_show(V_TXN);
        if (due) refresh();
        form_open(view == V_ACCT ? F_ACCT : view == V_REC ? F_REC : view == V_CAT ? F_CAT : view == V_RULE ? F_RULE : F_TXN, -1);
        if (a == A_TRANSFER && (f_kind == F_TXN || f_kind == F_REC)) { form_set(2, "> "); ffld[2]->xflags &= (u8)~ZWX_ALL; }
        break;
    case A_EDIT: if (f_kind) form_commit(); else edit_row(); break;
    case A_DELETE: delete_row(); break;
    case A_CANCEL:
        if (f_kind) form_close();
        else if (findt[0]) { findt[0] = 0; due = 1; }
        break;
    case A_UNDO: undo(0); break;
    case A_REDO: undo(1); break;
    case A_FIND: form_close(); form_open(F_FIND, 0); break;
    case A_NEW: unless_changed(do_new); break;
    case A_OPEN: unless_changed(do_open); break;
    case A_SAVE: save(); break;
    case A_SAVEAS: save_as(); break;
    case A_CLOSE: unless_changed(do_quit); break;
    case A_IMPORT: form_close(); zt_choose("Read a bank's file (CSV)", dir_now(), 0, 0, import_chosen); break;
    case A_EXPORT: form_close(); zt_choose("The transactions shown, as CSV", dir_now(), "transactions.csv", 1, export_to); break;
    case A_SHEETM: case A_SHEETY: case A_PDFM: case A_PDFY: form_close(); out_ask(a == A_SHEETY || a == A_PDFY, a == A_PDFM || a == A_PDFY); break;
    case A_PREV: case A_NEXT: case A_PREVY: case A_NEXTY: {
        int d = a == A_PREV ? -1 : a == A_NEXT ? 1 : a == A_PREVY ? -12 : 12;
        if (view == V_YEAR && (d == 1 || d == -1)) d *= 12;
        if (ym + d >= 1901 * 12 && ym + d < 9999 * 12) ym += d;
        due = 1;
        break;
    }
    case A_TODAY: ym = bg_ym(today); due = 1; break;
    case A_VMONTH: case A_VYEAR: case A_VTXN: case A_VACCT: case A_VREC: case A_VCAT: case A_VRULE: form_close(); view_show(a - A_VMONTH); zt_draw(seg_v); break;
    case A_PERIOD: period = (period + 1) % 3; seg_p->value = period; zt_draw(seg_p); if (view != V_TXN) view_show(V_TXN); due = 1; break;
    case A_DUE: {
        bg_begin(B, "Recurring items entered");
        int n = bg_due(B, today);
        if (!ends(0, "")) break;
        if (n) info(ZTI_INFO, 500, "%d recurring item%s entered", n, n == 1 ? "" : "s");
        else info(ZTI_INFO, 500, "Nothing is due");
        break;
    }
    case A_RULES: {
        bg_begin(B, "Rules applied");
        int n = bg_apply_rules(B);
        if (ends(0, "")) info(ZTI_INFO, 500, "%d line%s got a category by the rules", n, n == 1 ? "" : "s");
        break;
    }
    case A_ITEM: form_close(); if (due) refresh(); item_add(); break;
    case A_ITEMS: items_show(); break;
    case A_HELP: info(ZTI_INFO, 2000, "a adds, Return changes, Del deletes, Ctrl+Z undoes; i adds an item to a category, Space shows or hides its items; Left and Right change the month; Ctrl+B reads a bank's file; all keys: man zenith-budget"); break;
    }
}
static int month_input(struct zt_w *w, const struct dpyev *e)
{
    if (e->type == EV_BUTTON && !(e->code & 0x80) && (e->code & 0x7F) == 1 && e->x < w->x + w->w - zt_th.scrollbar) {
        int r = (e->y - w->y + w->top) / zt_th.row;
        if (r >= 1 && r < nmrow) {
            int mark = mrow[r].kind == MR_CAT && !BG_CAT(B)[mrow[r].cat].of && e->x < w->x + zt_th.unit + cat_in() && bg_cat_items(B, mrow[r].cat);
            month_sel(r);
            if (mark) { form_close(); items_show(); }
            else if (e->arg == 2) edit_row();
        }
        return 1;
    }
    if (e->type != EV_KEY || (e->code & 0x80)) return 0;
    int k = keys_code(e), page = w->h / zt_th.row - 1;
    switch (k) {
    case ZK_UP: month_sel(msel - 1); return 1;
    case ZK_DOWN: month_sel(msel + 1); return 1;
    case ZK_SUP: month_sel(msel - page); return 1;
    case ZK_SDOWN: month_sel(msel + page); return 1;
    case ZK_CUP: month_sel(1); return 1;
    case ZK_CDOWN: month_sel(nmrow - 1); return 1;
    }
    return 0;
}
static int prefix;
static int keyhook(struct dpyev *e)
{
    if (busy) return e->type == EV_KEY || (e->type == EV_BUTTON && !(e->code & 0x80)) || e->type == EV_MENU || e->type == EV_CLOSE || e->type == EV_DROP;
    const char *old = win ? recent_pick(e, win->id) : 0;
    if (old) { snprintf(drop_p, sizeof drop_p, "%s", old); if (old[0]) unless_changed(do_drop); return 1; }
    if (e->type != EV_KEY || !win || e->win != (unsigned)win->id || (e->code & 0x80)) return 0;
    int k = keys_code(e), field = win->focus && win->focus->kind == ZW_FIELD;
    key_t = sys_hrtime();
    if (win->focus == bar) return 0;    /* (a question: its buttons) */
    const struct kbind *b = 0;
    if (k) {
        if (prefix) { b = keys_find(&K, prefix, k); prefix = 0; }
        else if (!field && keys_prefix(&K, k)) { prefix = k; return 1; }
        else b = keys_find(&K, k, 0);
    }
    int a = b ? b->act : 0;
    if (field) {                        /* the field's own keys, but for the ones that end it or do not write */
        if (a == A_CANCEL || a == A_SAVE || a == A_CLOSE) { act(a); return 1; }
        if (k == 13) { form_commit(); return 1; }
        return 0;
    }
    if (f_kind && k != 9 && a != A_CANCEL && a != A_EDIT && win->focus != b_ok[0] && win->focus != b_ok[1]) form_close();      /* (the form was left) */
    if (!a) return 0;
    if (a >= A_UP && a <= A_LAST) {     /* the list's own: given to the kit as the key it knows */
        static const u8 raw[6] = { 0x4C, 0x4D, 0x4C, 0x4D, 0x4C, 0x4D };
        if (win->focus != vw[view]) win->focus = vw[view];
        e->code = raw[a - A_UP];
        e->qual = (unsigned short)(a == A_PGUP || a == A_PGDN ? GQ_LSHIFT : a == A_FIRST || a == A_LAST ? GQ_CTRL : 0);
        e->ch[0] = 0;
        return 0;
    }
    act(a);
    return 1;
}
static void on_menu(struct zt_win *w, int m, int item)
{
    (void)w;
    static const u8 map[3][13] = {
        { A_NEW, A_OPEN, 0, A_SAVE, A_SAVEAS, A_IMPORT, A_EXPORT, A_SHEETM, A_SHEETY, A_PDFM, A_PDFY, A_CLOSE },
        { A_UNDO, A_REDO, A_ADD, A_TRANSFER, A_ITEM, A_EDIT, A_DELETE, A_FIND, A_DUE, A_RULES },
        { A_VMONTH, A_VYEAR, A_VTXN, A_VACCT, A_VREC, A_VCAT, A_VRULE, A_PREV, A_NEXT, A_TODAY, A_PERIOD, A_ITEMS, A_HELP } };
    if (m >= 0 && m < 3 && item >= 0 && item < 13 && map[m][item]) act(map[m][item]);
}
static const char MENUS[] =
    "File\tNew\tOpen...\tSave\tSave as...\tRead a bank's file...\tTransactions as CSV...\tThe month as a sheet...\tThe year as a sheet...\tPrint the month (PDF)...\tPrint the year (PDF)...\tClose\n"
    "Edit\tUndo\tRedo\tAdd\tAdd a transfer\tAdd an item\tChange\tDelete\tFind...\tEnter what is due\tApply the rules\n"
    "View\tMonth\tYear\tTransactions\tAccounts\tRecurring\tCategories\tRules\tPrevious month\tNext month\tThis month\tMonth, year or all\tShow or hide items\tHelp\n";
static void on_close(struct zt_win *w) { (void)w; act(A_CLOSE); }
static void b_act(struct zt_w *w) { int a = (int)(long)w->user; act(a); if (win->focus == w) win->focus = vw[view]; }
static void v_chosen(struct zt_w *w) { form_close(); view_show(w->value); }
static void p_chosen(struct zt_w *w) { period = w->value; win->focus = vw[view]; due = 1; }
static void row_return(struct zt_w *w) { (void)w; edit_row(); }
static void month_scrolled(struct zt_w *w) { (void)w; }
static void theme_changed(void) { amt_w = zt_textw(ZF_BOLD, "-0 000 000,00", 13) + 3 * zt_th.unit; due = 1; }
static char doc_set[256];
static void setting(const char *k, const char *v) { if (!strcmp(k, "document")) snprintf(doc_set, sizeof doc_set, "%s", v); else keep_setting(k, v); }

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0, sec, fresh = 0;
    const char *day = 0;
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", defaults); return 0; }
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) verbose++;
        else if (!strcmp(argv[a], "-d") && a + 1 < argc) day = argv[++a];
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    unsigned t0 = sys_hrtime();
    if (zt_open(ME) < 0) { dprintf(2, "%s: %s\n", ME, zwhy("no desktop")); return 1; }
    int u = zt_th.unit, sw = dpy_w >= 800 ? 180 * u : dpy_w - 24, sh = dpy_h >= 560 ? 120 * u : dpy_h - (dpy_h < 300 ? 60 : 110);
    zx_kit_app(ME, setting, &sw, &sh);
    if (ww <= 0) ww = sw > dpy_w - 16 ? dpy_w - 16 : sw;
    if (wh <= 0) wh = sh > dpy_h - 50 ? dpy_h - 50 : sh;
    if (keys_load(&K, defaults, sizeof defaults - 1, ME) && verbose) dprintf(1, "%s: wrote ~/.config/%s/keys\n", ME, ME);
    if (K.bad[0]) dprintf(2, "%s: keys: %s\n", ME, K.bad);
    if (!(B = bg_new(1))) { dprintf(2, "%s: not enough memory\n", ME); zt_end(); return 1; }
    now(&today, &sec);
    if (today < BG_DAY0 + 366 || today > BG_DAY1 - 366) today = bg_day(2000, 1, 1);     /* (a clock that was never set) */
    if (day && !bg_date(day, (int)strlen(day), today, &today)) { dprintf(2, "%s: %s: not a day (2026-12-24)\n", ME, day); zt_end(); return 2; }
    ym = bg_ym(today);

    static const struct zt_col tc[] = { { "Day", 31, 0 }, { "Amount", 30, ZTC_RIGHT }, { "Category", 36, 0 }, { "Account", 36, 0 }, { "Note", 0, 0 } };
    static const struct zt_col yc[] = { { "", Y_NAME, ZTC_NOSORT }, { "Jan", 0, ZTC_RIGHT | ZTC_NOSORT }, { "Feb", 0, ZTC_RIGHT | ZTC_NOSORT }, { "Mar", 0, ZTC_RIGHT | ZTC_NOSORT },
        { "Apr", 0, ZTC_RIGHT | ZTC_NOSORT }, { "May", 0, ZTC_RIGHT | ZTC_NOSORT }, { "Jun", 0, ZTC_RIGHT | ZTC_NOSORT }, { "Jul", 0, ZTC_RIGHT | ZTC_NOSORT },
        { "Aug", 0, ZTC_RIGHT | ZTC_NOSORT }, { "Sep", 0, ZTC_RIGHT | ZTC_NOSORT }, { "Oct", 0, ZTC_RIGHT | ZTC_NOSORT }, { "Nov", 0, ZTC_RIGHT | ZTC_NOSORT },
        { "Dec", 0, ZTC_RIGHT | ZTC_NOSORT }, { "Year", Y_SUM, ZTC_RIGHT | ZTC_NOSORT } };
    static const struct zt_col ac[] = { { "Account", 0, ZTC_NOSORT }, { "Kind", 24, ZTC_NOSORT }, { "Opening balance", 36, ZTC_RIGHT | ZTC_NOSORT }, { "Balance today", 36, ZTC_RIGHT | ZTC_NOSORT } };
    static const struct zt_col rc[] = { { "Next", 31, ZTC_NOSORT }, { "Amount", 30, ZTC_RIGHT | ZTC_NOSORT }, { "Category", 36, ZTC_NOSORT }, { "Account", 36, ZTC_NOSORT }, { "Note", 0, ZTC_NOSORT }, { "Every", 20, ZTC_NOSORT } };
    static const struct zt_col cc[] = { { "Category", 0, ZTC_NOSORT }, { "Kind", 24, ZTC_NOSORT }, { "Budget a month", 36, ZTC_RIGHT | ZTC_NOSORT }, { "This year", 36, ZTC_RIGHT | ZTC_NOSORT } };
    static const struct zt_col uc[] = { { "Text in the bank's line", 0, ZTC_NOSORT }, { "Category", 60, ZTC_NOSORT } };
    static const char *const pn[3] = { "Month", "Year", "All" };
    struct zt_w *root = zt_vbox(), *top = zt_add(root, zt_hbox()), *nav = zt_add(root, zt_hbox()), *b;
    top->flags |= ZWF_FILL;
    seg_v = zt_add(top, zt_segment(vname, V_N, 0, v_chosen));
    nav->flags |= ZWF_FILL;
    b = zt_add(nav, zt_button("<", b_act));
    b->user = (void *)(long)A_PREV;
    b = zt_add(nav, zt_button(">", b_act));
    b->user = (void *)(long)A_NEXT;
    mon_l = zt_add(nav, zt_head(mon_t));
    mon_l->sw = (short)(zt_textw(ZF_HEAD, "September 2026", 14) + 2 * u);
    seg_p = zt_add(nav, zt_segment(pn, 3, 0, p_chosen));
    zt_add(nav, zt_space());
    b = zt_add(nav, zt_button("Add", b_act));
    b->user = (void *)(long)A_ADD;
    b = zt_add(nav, zt_button("Bank file...", b_act));
    b->user = (void *)(long)A_IMPORT;
    bar = zt_add(root, zt_infobar());
    vw[V_MONTH] = zt_add(root, zt_docview(month_paint, month_input, month_scrolled));
    vw[V_MONTH]->flags |= ZWF_GROW | ZWF_FILL;
    static const struct zt_col qc[] = { { "", 0, ZTC_NOSORT }, { "Jan-Mar", 24, ZTC_RIGHT | ZTC_NOSORT }, { "Apr-Jun", 24, ZTC_RIGHT | ZTC_NOSORT },
        { "Jul-Sep", 24, ZTC_RIGHT | ZTC_NOSORT }, { "Oct-Dec", 24, ZTC_RIGHT | ZTC_NOSORT }, { "Year", 26, ZTC_RIGHT | ZTC_NOSORT } };
    ychart = zt_add(root, zt_canvas(0, YCH_H * zt_th.unit, ych_paint, ych_input));
    ychart->flags = ZWF_FILL | ZWF_HIDE;
    ytab[0] = vw[V_YEAR] = zt_add(root, zt_table(yc, 14, 0, year_cell, row_return));
    ytab[1] = zt_add(root, zt_table(qc, 6, 0, year_cell, row_return));
    for (int i = 0; i < 2; i++) { ytab[i]->font = year_font; ytab[i]->colour = year_colour; }
    zt_rows(ytab[1], 3);
    ytab[1]->flags |= ZWF_HIDE;
    vw[V_TXN] = zt_add(root, zt_table(tc, 5, 0, txn_cell, row_return));
    vw[V_TXN]->sort = txn_sort;
    vw[V_TXN]->colour = txn_colour;
    vw[V_TXN]->desc = 1;
    vw[V_ACCT] = zt_add(root, zt_table(ac, 4, 0, acct_cell, row_return));
    vw[V_ACCT]->font = acct_font;
    vw[V_ACCT]->colour = acct_colour;
    vw[V_REC] = zt_add(root, zt_table(rc, 6, 0, rec_cell, row_return));
    vw[V_CAT] = zt_add(root, zt_table(cc, 4, 0, cat_cell, row_return));
    vw[V_RULE] = zt_add(root, zt_table(uc, 2, 0, rule_cell, row_return));
    for (int i = V_YEAR; i < V_N; i++) { zt_rows(vw[i], 3); vw[i]->flags |= ZWF_HIDE; }
    form = zt_add(root, zt_vbox());
    form->flags |= ZWF_FILL | ZWF_HIDE;
    struct zt_w *form_a = zt_add(form, zt_hbox());
    form_a->flags |= ZWF_FILL;
    form_b = zt_add(form, zt_hbox());
    form_b->flags |= ZWF_FILL;
    for (int i = 0; i < 6; i++) {
        fbox[i] = zt_add(i < 3 ? form_a : form_b, zt_vbox());
        fbox[i]->flags |= ZWF_GROW;
        flab[i] = zt_add(fbox[i], zt_label(""));
        flab[i]->flags |= ZWF_SMALL | ZWF_DIM;
        ffld[i] = zt_add(fbox[i], zt_field(fbuf[i], BG_NOTE + 1, f_return));
        ffld[i]->flags |= ZWF_FILL;
    }
    for (int i = 0; i < 2; i++) {       /* the buttons end the last row shown: Tab goes through the fields first */
        fbtn[i] = zt_add(i ? form_b : form_a, zt_vbox());
        zt_add(fbtn[i], zt_label(""))->flags |= ZWF_SMALL;
        struct zt_w *fh = zt_add(fbtn[i], zt_hbox());
        b_ok[i] = zt_add(fh, zt_button("OK", b_ok_fn));
        zt_add(fh, zt_button("Close", b_cancel_fn));
    }
    stat_l = zt_add(root, zt_label(stat_t));
    stat_l->flags |= ZWF_FILL | ZWF_DIM | ZWF_SMALL;
    seg_p->flags |= ZWF_HIDE;
    strcpy(title, "Budget");
    win = zt_window_at(title, root, ax, ay, ww, wh);
    if (!win) { dprintf(2, "%s: %s\n", ME, zwhy("no window")); zt_end(); return 1; }
    win->menu = on_menu;
    win->close = on_close;
    win->focus = vw[V_MONTH];
    zt_event_hook = keyhook;
    zt_theme_hook = theme_changed;
    theme_changed();
    recent_load(ME);
    recent_menu(win->id, MENUS);
    zt_accept_drops(win, on_drop);
    /* the household's document: the one named, else the one of the settings, else ~/budget.zbudget (made at the first save) */
    if (a < argc) {
        struct ustat st;
        if (sys_stat(argv[a], &st) >= 0) open_file(argv[a]);
        else { snprintf(path, sizeof path, "%s", argv[a]); fresh = 1; }        /* (a new one of that name) */
        for (int i = a + 1; i < argc; i++) { refresh(); import_chosen(argv[i]); }
    } else {
        struct ustat st;
        if (!doc_set[0]) snprintf(doc_set, sizeof doc_set, "%s/budget.zbudget", getenv("HOME") ? getenv("HOME") : "");
        if (sys_stat(doc_set, &st) >= 0) open_file(doc_set);
        else {
            snprintf(path, sizeof path, "%s", doc_set);
            fresh = 1;
        }
    }
    if (fresh) info(ZTI_INFO, 0, "A new budget. a adds what you earn or spend, Ctrl+B reads your bank's file, Return on a category sets its budget");
    keep_start(ME);
    kui.bar = bar;
    keep_ask(&kui);
    refresh();
    zt_step(0);
    say("shown in %u ms (%dx%d), today %d-%02d-%02d", (sys_hrtime() - t0) / 709u, win->w, win->h, ym / 12, ym % 12 + 1, today - bg_day(ym / 12, ym % 12 + 1, 1) + 1);
    while (!quit) {
        recent_see(path, win->id, MENUS);
        if (view == V_YEAR) {
            if (win->w != last_w) due = 1;
            if (((ychart->flags & ZWF_HIDE) == 0) != ych_room()) { ychart->flags ^= ZWF_HIDE; zt_relayout(win); }
            else if (ych_row != vw[V_YEAR]->value && !(ychart->flags & ZWF_HIDE)) { ych_row = vw[V_YEAR]->value; ych_all = 0; zt_draw(ychart); }    /* (another line chosen) */
        }
        last_w = win->w;
        if (due) refresh();
        int r = keep_tick(bg_changed(B), B->state, path, keep_pack);
        if (r < 0) info(ZTI_WARN, 0, "The unsaved work cannot be kept: %s", why(r));
        else if (r) say("kept");
        if (zt_step(50) < 0) break;
        if (key_t && verbose) say("key to screen %u us", usec(sys_hrtime() - key_t));
        key_t = 0;
        if (!f_kind && win->focus && win->focus->kind != ZW_BUTTON && win->focus != bar && win->focus != vw[view] && win->focus != seg_v && win->focus != seg_p) win->focus = vw[view];
    }
    if (quit || !bg_changed(B)) keep_drop();
    else if (keep_minutes) keep_now(path, keep_pack);     /* (the display is gone) */
    zx_size_save(ME, win->w, win->h);
    say("closed");
    zt_end();
    return 0;
}
