/* SPDX-License-Identifier: GPL-2.0-only */
/* What the functions' files share (fxfn.c: the program's own; fxfin.c, fxstat.c, fxeng.c: the part loaded when a formula
 * names one of theirs, docs/d127-office.md 24). */
#pragma once
#include "fx.h"

#define FN(name) static void name(struct fxctx *x, struct val *a, int n, struct val *out)
#define UNUSED (void)x, (void)a, (void)n
/* an argument as a number, a whole number, a text: the function ends with the error when it is none */
#define NUM(k) do { int e_ = fx_num(x, &a[k]); if (e_) { v_err(out, e_); return; } } while (0)
#define STR(k) do { int e_ = fx_strv(x, &a[k]); if (e_) { v_err(out, e_); return; } } while (0)
#define INT(k, v) int v; do { NUM(k); v = fx_whole(&a[k]); } while (0)
#define OPT(k, v, dflt) int v = dflt; if (n > (k) && a[k].t != VT_MISS) { NUM(k); v = fx_whole(&a[k]); }
#define ERR(e) do { v_err(out, e); return; } while (0)
#define DONE(e) do { int d_ = (e); if (d_) v_err(out, fx_decerr(d_)); } while (0)
#define DAY(k, d) int d; do { int e_ = fx_day_of(x, &a[k], &d); if (e_) ERR(e_); } while (0)

/* all the values of the arguments, one by one */
struct each {
    struct fxctx *x;
    struct val *a;
    int n, k;                           /* the arguments, the next one */
    int in, r, c;                       /* inside an area: the next cell */
    struct area ar;
    const struct column *col;
    struct val one;
};
void fx_each_init(struct each *e, struct fxctx *x, struct val *a, int n);
const struct val *fx_each_next(struct each *e);         /* (the empty ones of areas passed over) -> 0 at the end; e->in: an area's cell */
int fx_each_num(struct each *e, struct val *o);         /* the next number -> 1, 0 the end, -E_* */
struct dec *fx_numbers(struct fxctx *x, struct val *a, int n, int *count, int *err);
struct dec *fx_sorted(struct fxctx *x, struct val *a, int n, int *count, int *err);
void fx_r16(struct dec *d);
int fx_whole(const struct val *v);
int fx_area_of(struct fxctx *x, const struct val *v, struct area *a);
void fx_at(struct fxctx *x, const struct area *a, int r, int c, struct val *v);
int fx_rows_used(struct fxctx *x, const struct area *a);
int fx_day_of(struct fxctx *x, struct val *v, int *day);        /* 0, E_* */
