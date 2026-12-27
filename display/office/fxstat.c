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
static V rough(V q)                     /* the z with q beyond it, to three digits; 0 < q <= 1/2 */
{
    V t = sq(mu(N(-2), lg(q)));
    return su(t, dv(ad(K(2515517, -6), mu(t, ad(K(802853, -6), mu(t, K(10328, -6))))),
                    ad(ONE, mu(t, ad(K(1432788, -6), mu(t, ad(K(189269, -6), mu(t, K(1308, -6)))))))));
}
static V inverse(V p)                 /* 0 < p < 1 */
{
    int up = lt(K(5, -1), p);
    V q = up ? su(ONE, p) : p, z = rough(q);    /* near by a fraction, then by the slope */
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

/* ================================================================ T, chi-squared and F */
/* Everything comes from two curves: chi() for chi-squared, fd() for F, and T squared is F with 1 and df. What multiplies
 * them is written by Stirling's formula around its middle (a power of a ratio near 1, not the quotient of three gammas),
 * so thousands of degrees of freedom lose no digits. a, b: half the degrees of freedom. */
struct tails {
    struct dec lo, up;                  /* the area below v and beyond it, each right to its last digits when small */
    struct dec slope, bend;             /* d lo / d ln v, and d ln slope / d ln v */
};
#define TAU_1 K(159154943091895336ull, -18)     /* 1 / (2 pi) */
static V stirling(V z)                  /* ln gamma(z) - ((z - 1/2) ln z - z + ln(2 pi) / 2), z >= 1/2 */
{
    static const struct dec c[] = { { 295506535947712418ull, -19, 1, 0 }, { 641025641025641026ull, -20, 0, 0 },
        { 191752691752691753ull, -20, 1, 0 }, { 841750841750841751ull, -21, 0, 0 }, { 595238095238095238ull, -21, 1, 0 },
        { 793650793650793651ull, -21, 0, 0 }, { 277777777777777778ull, -20, 1, 0 }, { 833333333333333333ull, -19, 0, 0 } };
    struct dec w = *z, p = *ONE, s = c[0], i, j;
    int m = 0;
    LOOP;
    for (; lt(&w, K(12, 0)); m++) { p = *mu(&p, &w); w = *ad(&w, ONE); }        /* (gamma(z + 1) = z gamma(z)) */
    i = *dv(ONE, &w);
    j = *mu(&i, &i);
    for (int k = 1; k < 8; k++) s = *ad(mu(&s, &j), &c[k]);
    V r = mu(&s, &i), h = K(5, -1);
    if (m) r = ad(r, su(su(mu(su(&w, h), lg(&w)), mu(su(z, h), lg(z))), ad(N(m), lg(&p))));
    END(r);
}
static V ln1(V u, V w)                  /* ln w, w being 1 + u: by u when it is small */
{
    if (lt(K(1, -1), ab(u))) return lg(w);
    struct dec t = *dv(u, ad(K(2, 0), u)), s = t, q = *mu(&t, &t);
    LOOP;
    for (int i = 3; i < 40 && t.m; i += 2) {
        t = *mu(&t, &q);
        V k = dv(&t, N(i));
        s = *ad(&s, k);
        if (lt(ab(k), mu(ab(&s), K(1, -19)))) break;
    }
    END(ad(&s, &s));
}
static V power(V e, V r)                /* sqrt(r / (2 pi)) e^e */
{
    return mu(sq(mu(r, TAU_1)), xp(e));
}
#define NEAR(d) lt(ab(su(d, ONE)), K(5, -17))
static int none(V v, struct tails *t)
{
    if (sg(v) > 0) return 0;
    *t = (struct tails){ *K(0, 0), *ONE, *K(0, 0), *K(0, 0) };
    return 1;
}
static void chi(V a, V v, struct tails *t)      /* v: half of chi-squared */
{
    if (none(v, t)) return;
    struct dec s, k, b, c, d;
    LOOP;
    V u = dv(su(v, a), a);
    t->slope = *power(su(mu(a, su(ln1(u, dv(v, a)), u)), stirling(a)), a);
    t->bend = *su(a, v);
    int low = lt(v, ad(a, ONE)), i;
    if (low) {
        s = k = *dv(ONE, a);
        for (i = 1; i < MANY; i++) {
            k = *mu(&k, dv(v, ad(a, N(i))));
            s = *ad(&s, &k);
            if (lt(&k, mu(&s, K(1, -18)))) break;
        }
    } else {
        b = *ad(su(v, a), ONE);
        c = *K(1, 300);
        s = d = *dv(ONE, &b);
        for (i = 1; i < MANY; i++) {
            k = *mu(N(i), su(a, N(i)));
            b = *ad(&b, K(2, 0));
            d = *dv(ONE, ad(mu(&k, &d), &b));
            c = *ad(&b, dv(&k, &c));
            k = *mu(&c, &d);
            s = *mu(&s, &k);
            if (NEAR(&k)) break;
        }
    }
    if (i == MANY && !fxm_bad) fxm_bad = DEC_RANGE;
    s = *mu(&s, &t->slope);
    t->lo = *(low ? &s : su(ONE, &s));
    t->up = *(low ? su(ONE, &s) : &s);
    (void)fxm_end(base_, ONE);
}
static V fraction(V a, V b, V x)        /* the incomplete beta's, by Lentz's way */
{
    struct dec c = *ONE, d, h, n = *ad(a, b), k;
    LOOP;
    h = d = *dv(ONE, su(ONE, dv(mu(&n, x), ad(a, ONE))));
    for (int m = 1; m < MANY; m++) {
        for (int odd = 0; odd < 2; odd++) {
            V at = ad(a, N(2 * m)), w = N(m);
            k = *(odd ? ng(mu(ad(a, w), ad(&n, w))) : mu(w, su(b, w)));
            k = *dv(mu(&k, x), mu(at, odd ? ad(at, ONE) : su(at, ONE)));
            V r = ad(ONE, mu(&k, &d));
            d = *dv(ONE, r->m ? r : K(1, -30));
            r = ad(ONE, dv(&k, &c));
            c = *(r->m ? r : K(1, -30));
            k = *mu(&c, &d);
            h = *mu(&h, &k);
        }
        if (NEAR(&k)) END(dv(&h, a));
    }
    if (!fxm_bad) fxm_bad = DEC_RANGE;
    END(ONE);
}
static void fd(V a, V b, V v, struct tails *t)
{
    if (none(v, t)) return;
    struct dec n, w, k, x, y, e;
    LOOP;
    n = *ad(a, b);
    w = *ad(mu(a, v), b);
    k = *dv(su(v, ONE), &w);
    x = *dv(mu(a, v), &w);
    y = *dv(b, &w);
    e = *ad(mu(a, ln1(mu(b, &k), dv(mu(&n, v), &w))), mu(b, ln1(ng(mu(a, &k)), dv(&n, &w))));
    e = *su(ad(&e, stirling(&n)), ad(stirling(a), stirling(b)));
    t->slope = *power(&e, dv(mu(a, b), &n));
    t->bend = *su(mu(a, &y), mu(b, &x));
    int low = lt(&x, dv(ad(a, ONE), ad(&n, K(2, 0))));
    e = *mu(&t->slope, low ? fraction(a, b, &x) : fraction(b, a, &y));
    t->lo = *(low ? &e : su(ONE, &e));
    t->up = *(low ? su(ONE, &e) : &e);
    (void)fxm_end(base_, ONE);
}
/* the v whose area below it (up: beyond it) is p, 0 < p <= 1/2; b 0: chi()'s. The area's logarithm bends one way only
 * against ln v, so the steps cannot run in circles. */
static V back(V a, V b, V p, int up)
{
    struct dec v, d, r;                 /* d: the last step, at first the one from the middle */
    struct tails t;
    LOOP;
    V z = rough(p);
    if (b) { d = *ng(mu(z, sq(ad(dv(ONE, a), dv(ONE, b))))); v = *xp(&d); }
    else {                              /* (Wilson and Hilferty: the cube root is nearly normal) */
        V k = dv(ONE, mu(K(9, 0), a)), w = ad(su(ONE, k), mu(up ? z : ng(z), sq(k)));
        if (lt(w, K(3, -1))) w = K(3, -1);
        w = mu(w, mu(w, w));
        d = *lg(w);
        v = *mu(a, w);
    }
    for (int i = 0; i < 100 && !fxm_bad; i++) {
        if (b) fd(a, b, &v, &t); else chi(a, &v, &t);
        V area = up ? &t.up : &t.lo;
        if (sg(area) <= 0 || !t.slope.m) {      /* (too far out: half of the way back) */
            d = *half(&d);
            v = *dv(&v, xp(&d));
            continue;
        }
        r = *dv(&t.slope, area);
        if (up) r = *ng(&r);
        d = *dv(lg(dv(area, p)), &r);
        V h = su(ONE, half(mu(&d, su(&t.bend, &r))));   /* (Halley) */
        d = *ng(lt(K(5, -1), h) && lt(h, K(2, 0)) ? dv(&d, h) : &d);
        if (lt(K(500, 0), ab(&d))) d = *(d.neg ? ng(K(500, 0)) : K(500, 0));
        v = *mu(&v, xp(&d));
        if (lt(ab(&d), K(1, -8))) END(&v);
    }
    if (!fxm_bad) fxm_bad = DEC_RANGE;
    END(ONE);
}
static V fback(V a, V b, V p, V q)      /* F's v with p below it and q beyond, p + q 1: the smaller one counts */
{
    return lt(q, p) ? dv(ONE, back(b, a, q, 0)) : back(a, b, p, 0);     /* (F upside down) */
}
static V tback(V p, V df)               /* T's v with p outside -v .. v, 0 < p <= 1 */
{
    return same(p, ONE) ? K(0, 0) : sq(fback(K(5, -1), half(df), su(ONE, p), p));
}
static V tout(V v, V df)                /* the area outside -v .. v */
{
    struct tails t;
    fd(K(5, -1), half(df), mu(v, v), &t);
    return mu(&t.up, ONE);             /* (t goes away) */
}
#define FREE(k, v) NUM(k); V v = fl(D(k)); if (lt(v, ONE) || lt(K(1, 10), v)) ERR(E_NUM)
#define PART(ok) (void)n; NUM(0); if (sg(D(0)) < 0 || lt(ONE, D(0)) || !(ok)) ERR(E_NUM)
#define FROM0 (void)n; NUM(0); if (D(0)->neg) ERR(E_NUM)
FN(s_tdist)                             /* T.DIST */
{
    (void)n;
    NUM(0);
    FREE(1, df);
    CUM(2, all);
    if (!all) {                         /* (the slope at 0 is the one next to it) */
        struct tails t;
        V v = ab(D(0));
        if (lt(v, K(1, -20))) v = K(1, -20);
        fd(K(5, -1), half(df), mu(v, v), &t);
        GIVE(dv(&t.slope, v));
    }
    V h = half(tout(D(0), df));
    GIVE(a[0].d.neg ? h : su(ONE, h));
}
FN(s_tdistrt) { (void)n; NUM(0); FREE(1, df); V h = half(tout(D(0), df)); GIVE(a[0].d.neg ? su(ONE, h) : h); }
FN(s_tdist2) { FROM0; FREE(1, df); GIVE(tout(D(0), df)); }
FN(s_tdisto)                            /* TDIST */
{
    FROM0;
    FREE(1, df);
    INT(2, sides);
    if (sides != 1 && sides != 2) ERR(E_NUM);
    V p = tout(D(0), df);
    GIVE(sides == 1 ? half(p) : p);
}
FN(s_tinv)
{
    PART(sg(D(0)) && !same(D(0), ONE));
    FREE(1, df);
    if (lt(K(5, -1), D(0))) GIVE(tback(ad(su(ONE, D(0)), su(ONE, D(0))), df));
    GIVE(ng(tback(ad(D(0), D(0)), df)));
}
FN(s_tinv2) { PART(sg(D(0))); FREE(1, df); GIVE(tback(D(0), df)); }
/* the slope against v itself; at 0: none for 1 degree of freedom, then `two` for 2, then 0 */
static void slope(struct val *out, const struct tails *t, V v, V df, V two)
{
    if (v->m) GIVE(dv(&t->slope, v));
    if (same(df, ONE)) ERR(E_NUM);
    GIVE(same(df, K(2, 0)) ? two : K(0, 0));
}
FN(s_chidist)                           /* CHISQ.DIST */
{
    struct tails t;
    FROM0;
    FREE(1, df);
    CUM(2, all);
    chi(half(df), half(D(0)), &t);
    if (!all) { slope(out, &t, D(0), df, K(5, -1)); return; }
    GIVE(&t.lo);
}
FN(s_chidistrt) { struct tails t; FROM0; FREE(1, df); chi(half(df), half(D(0)), &t); GIVE(&t.up); }
static void chiback(struct val *out, V p, V df, int up)
{
    int far = lt(K(5, -1), p);
    V q = far ? su(ONE, p) : p;
    if (!q->m) GIVE(K(0, 0));           /* (all of it lies beyond 0) */
    GIVE(mu(K(2, 0), back(half(df), 0, q, up ^ far)));
}
FN(s_chiinv) { PART(!same(D(0), ONE)); FREE(1, df); chiback(out, D(0), df, 0); }
FN(s_chiinvrt) { PART(sg(D(0))); FREE(1, df); chiback(out, D(0), df, 1); }
FN(s_fdist)                             /* F.DIST */
{
    struct tails t;
    FROM0;
    FREE(1, d1);
    FREE(2, d2);
    CUM(3, all);
    fd(half(d1), half(d2), D(0), &t);
    if (!all) { slope(out, &t, D(0), d1, ONE); return; }
    GIVE(&t.lo);
}
FN(s_fdistrt) { struct tails t; FROM0; FREE(1, d1); FREE(2, d2); fd(half(d1), half(d2), D(0), &t); GIVE(&t.up); }
FN(s_finv)
{
    PART(!same(D(0), ONE));
    FREE(1, d1);
    FREE(2, d2);
    GIVE(D(0)->m ? fback(half(d1), half(d2), D(0), su(ONE, D(0))) : K(0, 0));
}
FN(s_finvrt)
{
    PART(sg(D(0)));
    FREE(1, d1);
    FREE(2, d2);
    V p = su(ONE, D(0));
    GIVE(p->m ? fback(half(d1), half(d2), p, D(0)) : p);
}
