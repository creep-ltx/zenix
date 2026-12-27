/* SPDX-License-Identifier: GPL-2.0-only */
/* The part `functions`: statistics. Middles and spreads are taken in two passes (the mean first), so nothing is lost
 * in differences of big squares. */
#include "fxmore.h"

/* the numbers of the arguments, their mean and the sum of the squares of what they are off it -> how many, -E_* */
static int spread(struct fxctx *x, struct val *a, int n, struct dec *mean, struct dec *ss)
{
    struct each e;
    struct val v;
    int k = 0, r;
    V s = K(0, 0), q = s;
    fx_each_init(&e, x, a, n);
    while ((r = fx_each_num(&e, &v)) > 0) { k++; s = ad(s, &v.d); }
    if (r < 0) return r;
    *mean = *s;
    if (k) {
        *mean = *dv(s, N(k));
        fx_each_init(&e, x, a, n);
        while (fx_each_num(&e, &v) > 0) { V d = su(&v.d, mean); q = ad(q, mu(d, d)); }
    }
    *ss = *q;
    return k;
}
static void var(struct fxctx *x, struct val *a, int n, struct val *out, int all, int root)
{
    struct dec m, q;
    int k = spread(x, a, n, &m, &q);
    if (k < 0) ERR(-k);
    if (k < 2 - all) ERR(E_DIV0);
    V r = dv(&q, N(k - 1 + all));
    GIVE(root ? sq(r) : r);
}
FN(s_stdev) { var(x, a, n, out, 0, 1); }
FN(s_stdevp) { var(x, a, n, out, 1, 1); }
FN(s_var) { var(x, a, n, out, 0, 0); }
FN(s_varp) { var(x, a, n, out, 1, 0); }
FN(s_devsq)
{
    struct dec m, q;
    int k = spread(x, a, n, &m, &q);
    if (k <= 0) ERR(k ? -k : E_NUM);
    GIVE(&q);
}
#define NUMBERS(t, k, how, from, args) int k, e_; struct dec *t = how(x, a + from, args, &k, &e_); if (!t) ERR(e_ ? e_ : E_NUM)
FN(s_avedev)
{
    NUMBERS(t, k, fx_numbers, 0, n);
    V s = K(0, 0), q = s;
    for (int i = 0; i < k; i++) s = ad(s, &t[i]);
    s = dv(s, N(k));
    LOCK;
    for (int i = 0; i < k; i++) q = ad(q, ab(su(&t[i], s)));
    GIVE(dv(q, N(k)));
}
static void odd_mean(struct fxctx *x, struct val *a, int n, struct val *out, int geo)
{
    struct each e;
    struct val v;
    int k = 0, r;
    V s = N(0);
    fx_each_init(&e, x, a, n);
    while ((r = fx_each_num(&e, &v)) > 0) {
        if (sg(&v.d) <= 0) ERR(E_NUM);
        s = ad(s, geo ? lg(&v.d) : dv(ONE, &v.d));
        k++;
    }
    if (r < 0 || !k) ERR(r ? -r : E_NUM);
    GIVE(geo ? xp(dv(s, N(k))) : dv(N(k), s));
}
FN(s_geomean) { odd_mean(x, a, n, out, 1); }
FN(s_harmean) { odd_mean(x, a, n, out, 0); }
static void shape(struct fxctx *x, struct val *a, int n, struct val *out, int four)
{
    struct each e;
    struct val v;
    struct dec m, q;
    V s = K(0, 0);
    int k = spread(x, a, n, &m, &q);
    if (k < 0) ERR(-k);
    if (k < 3 + four || !q.m) ERR(E_DIV0);
    V sd = sq(dv(&q, N(k - 1)));
    LOCK;
    fx_each_init(&e, x, a, n);
    while (fx_each_num(&e, &v) > 0) {
        V d = dv(su(&v.d, &m), sd), d2 = mu(d, d);
        s = ad(s, mu(d2, four ? d2 : d));
    }
    V K1 = N(k - 1), K2 = N(k - 2), K3 = N(k - 3);
    if (!four) GIVE(dv(mu(s, N(k)), mu(K1, K2)));
    GIVE(su(dv(mu(mu(s, N(k)), N(k + 1)), mu(mu(K1, K2), K3)), dv(mu(N(3), mu(K1, K1)), mu(K2, K3))));
}
FN(s_skew) { shape(x, a, n, out, 0); }
FN(s_kurt) { shape(x, a, n, out, 1); }
FN(s_trimmean)
{
    (void)n;
    NUM(1);
    if (a[1].neg || !lt(D(1), ONE)) ERR(E_NUM);
    NUMBERS(t, k, fx_sorted, 0, 1);
    V s = K(0, 0);
    int cut = dec_trunc(fl(half(mu(D(1), N(k)))));
    for (int i = cut; i < k - cut; i++) s = ad(s, &t[i]);
    GIVE(dv(s, N(k - 2 * cut)));
}
FN(s_mode)                              /* (of several as frequent: the smallest) */
{
    NUMBERS(t, k, fx_sorted, 0, n);
    int best = 1, at = 0;
    for (int i = 0, j; i < k; i = j) {
        for (j = i + 1; j < k && !dec_cmp(&t[i], &t[j]); j++) ;
        if (j - i > best) { best = j - i; at = i; }
    }
    if (best < 2) ERR(E_NA);
    GIVE(&t[at]);
}
static void rank(struct fxctx *x, struct val *a, int n, struct val *out, int mean)
{
    struct each e;
    struct val v;
    int before = 0, eq = 0, r;
    NUM(0);
    OPT(2, up, 0);
    fx_each_init(&e, x, a + 1, 1);
    while ((r = fx_each_num(&e, &v)) > 0) {
        int c = dec_cmp(&v.d, &a[0].d);
        eq += !c;
        before += up ? c < 0 : c > 0;
    }
    if (r < 0) ERR(-r);
    if (!eq) ERR(E_NA);
    V w = N(before + 1);
    GIVE(mean ? ad(w, half(N(eq - 1))) : w);
}
FN(s_rank) { rank(x, a, n, out, 0); }
FN(s_rankavg) { rank(x, a, n, out, 1); }
/* the value a part p (0-1) of the way through the sorted numbers, between two of them if need be */
static void at_part(struct fxctx *x, struct val *a, struct val *out, V p, int excl)
{
    if (p->neg || lt(ONE, p)) ERR(E_NUM);
    NUMBERS(t, k, fx_sorted, 0, 1);
    V w = excl ? su(mu(p, N(k + 1)), ONE) : mu(p, N(k - 1)), f = fl(w);
    int i = dec_trunc(f);
    if (w->neg || lt(N(k - 1), w)) ERR(E_NUM);
    f = su(w, f);
    if (i >= k - 1) GIVE(&t[k - 1]);
    if (sg(f) <= 0) GIVE(&t[i]);
    GIVE(ad(&t[i], mu(su(&t[i + 1], &t[i]), f)));
}
FN(s_percentile) { (void)n; NUM(1); at_part(x, a, out, D(1), 0); }
FN(s_percentilex) { (void)n; NUM(1); at_part(x, a, out, D(1), 1); }
FN(s_quartile)
{
    (void)n;
    INT(1, q);
    if (q < 0 || q > 4) ERR(E_NUM);
    at_part(x, a, out, mu(N(q), K(25, -2)), 0);
}
FN(s_percentrank)
{
    NUM(1);
    OPT(2, digits, 3);
    if (digits < 1) ERR(E_NUM);
    NUMBERS(t, k, fx_sorted, 0, 1);
    if (lt(D(1), &t[0]) || lt(&t[k - 1], D(1))) ERR(E_NA);
    if (k == 1) GIVE(ONE);
    int i = 0;
    while (lt(&t[i], D(1))) i++;         /* (the first not smaller) */
    V r = N(i);
    if (dec_cmp(&t[i], &a[1].d)) r = ad(N(i - 1), dv(su(D(1), &t[i - 1]), su(&t[i], &t[i - 1])));
    r = dv(r, N(k - 1));
    GIVE(digits < 18 ? rd(r, digits, 1) : r);
}

/* ================================================================ two lists */
struct two { int n; struct dec mx, my, xx, yy, xy; };
static int two(struct fxctx *x, struct val *a, struct two *t)           /* a[0] the first list, a[1] the second -> 0, E_* */
{
    struct dec *p, *q, z = *K(0, 0);
    int k = fxm_pairs(x, a, &p, &q);
    if (k <= 0) return k ? -k : E_DIV0;
    *t = (struct two){ k, z, z, z, z, z };
    for (int i = 0; i < k; i++) { t->mx = *ad(&t->mx, &p[i]); t->my = *ad(&t->my, &q[i]); }
    t->mx = *dv(&t->mx, N(k));
    t->my = *dv(&t->my, N(k));
    for (int i = 0; i < k; i++) {
        V u = su(&p[i], &t->mx), v = su(&q[i], &t->my);
        t->xx = *ad(&t->xx, mu(u, u));
        t->yy = *ad(&t->yy, mu(v, v));
        t->xy = *ad(&t->xy, mu(u, v));
    }
    return 0;
}
#define TWO(from) struct two t; do { int e_ = two(x, a + from, &t); if (e_) ERR(e_); } while (0)
FN(s_correl) { (void)n; TWO(0); if (!t.xx.m || !t.yy.m) ERR(E_DIV0); GIVE(dv(&t.xy, mu(sq(&t.xx), sq(&t.yy)))); }
FN(s_rsq) { (void)n; TWO(0); if (!t.xx.m || !t.yy.m) ERR(E_DIV0); GIVE(dv(mu(&t.xy, &t.xy), mu(&t.xx, &t.yy))); }
FN(s_covar) { (void)n; TWO(0); GIVE(dv(&t.xy, N(t.n))); }
FN(s_covars) { (void)n; TWO(0); GIVE(dv(&t.xy, N(t.n - 1))); }
/* (Excel's order: the y first, then the x) */
FN(s_slope) { (void)n; TWO(0); GIVE(dv(&t.xy, &t.yy)); }
FN(s_intercept) { (void)n; TWO(0); GIVE(su(&t.mx, mu(&t.my, dv(&t.xy, &t.yy)))); }
FN(s_forecast) { (void)n; NUM(0); TWO(1); GIVE(ad(&t.mx, mu(su(D(0), &t.my), dv(&t.xy, &t.yy)))); }
FN(s_steyx)
{
    (void)n;
    TWO(0);
    if (t.n < 3) ERR(E_DIV0);
    V r = su(&t.xx, dv(mu(&t.xy, &t.xy), &t.yy));
    GIVE(sq(dv(r->neg ? N(0) : r, N(t.n - 2))));
}

/* the largest or smallest of a[0]'s numbers where every (area, condition) after it holds */
static void most(struct fxctx *x, struct val *a, int n, struct val *out, int s)
{
    struct area v, r[16];
    struct crit c[16];
    int k = (n - 1) / 2, any = 0;
    if (!(n & 1) || k > 16 || !fx_area_of(x, &a[0], &v)) ERR(E_VALUE);
    for (int i = 0; i < k; i++) {
        struct val *q = &a[2 * i + 2];
        if (!fx_area_of(x, q - 1, &r[i]) || r[i].r1 - r[i].r0 != v.r1 - v.r0 || r[i].c1 - r[i].c0 != v.c1 - v.c0) ERR(E_VALUE);
        fx_deref(x, q);
        if (q->t == VT_STR) fx_crit(q->s, q->len, x->b->point, &c[i]);
        else { c[i].op = OP_EQ; c[i].wild = 0; c[i].v = *q; }
    }
    int rows = fx_rows_used(x, &v);
    v_int(out, 0);
    for (int cc = 0; cc <= v.c1 - v.c0; cc++)
        for (int i = 0; i < rows; i++) {
            struct val w;
            int ok = 1;
            for (int j = 0; j < k && ok; j++) { fx_at(x, &r[j], i, cc, &w); ok = fx_crit_ok(&c[j], &w); }
            if (!ok) continue;
            fx_at(x, &v, i, cc, &w);
            if (w.t == VT_ERR) ERR(w.i);
            if (w.t == VT_NUM && (!any++ || dec_cmp(&w.d, &out->d) == s)) *out = w;
        }
}
FN(s_maxifs) { most(x, a, n, out, 1); }
FN(s_minifs) { most(x, a, n, out, -1); }

/* ================================================================ how likely */
#define CUM(k, v) int v; do { int e_ = fx_boolv(x, &a[k]); if (e_) ERR(e_); v = a[k].i; } while (0)
static V normal(V z) { return z->neg ? fxm_tail(ab(z)) : ad(K(5, -1), fxm_mid(z)); }
FN(s_standardize) { (void)n; NUM(0); NUM(1); NUM(2); if (sg(D(2)) <= 0) ERR(E_NUM); GIVE(dv(su(D(0), D(1)), D(2))); }
FN(s_normsdist)
{
    NUM(0);
    if (n > 1) { CUM(1, all); if (!all) GIVE(fxm_bell(D(0))); }
    GIVE(normal(D(0)));
}
FN(s_normdist)
{
    (void)n;
    NUM(0); NUM(1); NUM(2);
    CUM(3, all);
    if (sg(D(2)) <= 0) ERR(E_NUM);
    V z = dv(su(D(0), D(1)), D(2));
    GIVE(all ? normal(z) : dv(fxm_bell(z), D(2)));
}
static V inverse(V p)                 /* 0 < p < 1 */
{
    int up = lt(K(5, -1), p);
    V q = up ? su(ONE, p) : p, t = sq(mu(N(-2), lg(q)));       /* near by a fraction, then by the slope */
    V z = su(t, dv(ad(K(2515517, -6), mu(t, ad(K(802853, -6), mu(t, K(10328, -6))))),
                   ad(ONE, mu(t, ad(K(1432788, -6), mu(t, ad(K(189269, -6), mu(t, K(1308, -6)))))))));
    LOOP;
    for (int i = 0; i < 6; i++) {
        struct dec r = *(z->neg ? K(0, 0) : z);
        V d = dv(su(fxm_tail(&r), q), fxm_bell(&r));
        d = dv(d, su(ONE, half(mu(d, &r))));                            /* (Halley: the curve's bend too) */
        z = ad(&r, d);
        if (lt(ab(d), K(1, -13))) break;        /* (the next step would be past the last digit) */
    }
    if (z->neg) z = K(0, 0);
    END(up ? z : ng(z));
}
FN(s_normsinv) { (void)n; NUM(0); if (sg(D(0)) <= 0 || !lt(D(0), ONE)) ERR(E_NUM); GIVE(inverse(D(0))); }
FN(s_norminv)
{
    (void)n;
    NUM(0); NUM(1); NUM(2);
    if (sg(D(0)) <= 0 || !lt(D(0), ONE) || sg(D(2)) <= 0) ERR(E_NUM);
    GIVE(ad(D(1), mu(D(2), inverse(D(0)))));
}
FN(s_confidence)
{
    (void)n;
    NUM(0); NUM(1); NUM(2);
    V k = fl(D(2));
    if (sg(D(0)) <= 0 || !lt(D(0), ONE) || sg(D(1)) <= 0 || lt(k, ONE)) ERR(E_NUM);
    GIVE(dv(mu(ng(inverse(half(D(0)))), D(1)), sq(k)));
}
#define MANY 200000                     /* the terms looked at: more would keep the machine for minutes */
FN(s_binomdist)
{
    (void)n;
    INT(0, k);
    INT(1, m);
    NUM(2);
    CUM(3, all);
    V p = D(2), q, r, t, s;
    if (k < 0 || m < k || m > MANY || p->neg || lt(ONE, p)) ERR(E_NUM);
    if (!p->m || same(p, ONE)) GIVE(N(all ? !p->m || k == m : k == (p->m ? m : 0)));
    q = su(ONE, p);
    r = dv(p, q);
    /* the terms with the first as 1, taken down by 10^4000 when they grow; then times q^m, a hundredth power at a time */
    int up = 0;
    s = t = ONE;
    LOCK;
    for (int i = 1; i <= k; i++) {
        t = mu(t, mu(r, dv(N(m - i + 1), N(i))));
        s = ad(s, t);
        if (t->e > 4000) { t = mu(t, K(1, -4000)); s = mu(s, K(1, -4000)); up++; }
    }
    if (all) t = s;
    while (m || up)
        if (up && (!m || t->e < -100)) { t = mu(t, K(1, 4000)); up--; }
        else { int c = m > 100 ? 100 : m; t = mu(t, pw(q, N(c))); m -= c; }
    GIVE(t);
}
FN(s_poisson)
{
    (void)n;
    INT(0, k);
    NUM(1);
    CUM(2, all);
    if (k < 0 || k > MANY || a[1].neg || lt(N(20000), D(1))) ERR(E_NUM);
    V t = xp(ng(D(1))), s = t;
    for (int i = 1; i <= k && t->m; i++) { t = mu(t, dv(D(1), N(i))); s = ad(s, t); }
    GIVE(all ? s : t);
}
