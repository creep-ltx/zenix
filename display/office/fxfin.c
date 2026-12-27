/* SPDX-License-Identifier: GPL-2.0-only */
/* The part `functions`: loans, savings, worn-out machines, and the days money is counted by. As Excel's: money that is
 * paid out is negative. */
#include "fxmore.h"

/* ((1 + r)^k - 1) / r, q its power: by the binomial series where the difference would lose the digits */
static V grown(V r, V k, V q)
{
    if (!lt(ab(mu(r, k)), K(1, -2))) return dv(su(q, ONE), r);
    LOOP;
    V t = k, s = k;
    for (int i = 1; i < 12 && t->m; i++) { t = dv(mu(mu(t, su(k, N(i))), r), N(i + 1)); s = ad(s, t); }
    END(s);
}
/* what a balance pv becomes after k payments of p at the rate r, by Excel's sign: -(pv q + p (1 + r t)(q - 1) / r) */
static V fv(V r, V k, V p, V pv, int t)
{
    if (!r->m) return ng(ad(pv, mu(p, k)));
    V q = pw(ad(ONE, r), k), g = grown(r, k, q);
    if (t) g = mu(g, ad(ONE, r));
    return ng(ad(mu(pv, q), mu(p, g)));
}
static V pmt(V r, V k, V pv, V f, int t)
{
    if (!r->m) return ng(dv(ad(pv, f), k));
    V q = pw(ad(ONE, r), k), g = grown(r, k, q);
    if (t) g = mu(g, ad(ONE, r));
    return ng(dv(ad(mu(pv, q), f), g));
}
#define THREE NUM(0); NUM(1); NUM(2)
#define REST OPD(3, f, N(0)) OPT(4, t, 0) t = !!t
FN(n_pmt) { THREE; REST; GIVE(pmt(D(0), D(1), D(2), f, t)); }
FN(n_fv) { THREE; REST; GIVE(fv(D(0), D(1), D(2), f, t)); }
FN(n_pv)
{
    THREE; REST;
    V s = su(fv(D(0), D(1), D(2), N(0), t), f);
    if (D(0)->m) s = dv(s, pw(ad(ONE, D(0)), D(1)));
    GIVE(s);
}
FN(n_nper)
{
    THREE; REST;
    V r = D(0), p = D(1), pv = D(2);
    if (!r->m) GIVE(ng(dv(ad(pv, f), p)));
    if (t) p = mu(p, ad(ONE, r));
    V u = su(p, mu(f, r)), v = ad(mu(pv, r), p);
    if (!v->m || sg(u) != sg(v)) ERR(E_NUM);
    GIVE(dv(lg(dv(u, v)), lg(ad(ONE, r))));
}
struct loan { V n, p, pv, f; int t; };
static V rate(const void *c, V r)
{
    const struct loan *l = c;
    return su(fv(r, l->n, l->p, l->pv, l->t), l->f);
}
FN(n_rate)
{
    THREE; REST;
    OPD(5, g, K(1, -1));
    struct loan l = { D(0), D(1), D(2), f, t };
    struct dec r;
    if (sg(l.n) <= 0 || !fxm_solve(rate, &l, g, &r)) ERR(E_NUM);
    GIVE(&r);
}
/* the interest in payment k (1 the first) */
static V interest(V r, V k, V p, V pv, int t)
{
    if (same(k, ONE)) return t ? N(0) : ng(mu(pv, r));
    return mu(r, t ? su(fv(r, su(k, N(2)), p, pv, 1), p) : fv(r, su(k, ONE), p, pv, 0));
}
static void part(struct fxctx *x, struct val *a, int n, struct val *out, int principal)
{
    THREE; NUM(3);
    OPD(4, f, N(0));
    OPT(5, t, 0);
    t = !!t;
    if (lt(D(1), ONE) || lt(D(2), D(1))) ERR(E_NUM);
    V p = pmt(D(0), D(2), D(3), f, t), i = interest(D(0), D(1), p, D(3), t);
    GIVE(principal ? su(p, i) : i);
}
FN(n_ipmt) { part(x, a, n, out, 0); }
FN(n_ppmt) { part(x, a, n, out, 1); }
/* what is left of the loan after k payments (paid first: just after the k-th) */
static V left(V r, int k, V p, V pv, int t)
{
    if (!k) return pv;
    return t ? su(p, fv(r, N(k - 1), p, pv, 1)) : ng(fv(r, N(k), p, pv, 0));
}
static void cum(struct fxctx *x, struct val *a, struct val *out, int principal)
{
    THREE;
    INT(3, s);
    INT(4, e);
    INT(5, t);
    int k = fx_whole(&a[1]);
    if (sg(D(0)) <= 0 || sg(D(2)) <= 0 || s < 1 || e < s || e > k || t < 0 || t > 1) ERR(E_NUM);
    V p = pmt(D(0), D(1), D(2), N(0), t), c = su(left(D(0), e, p, D(2), t), left(D(0), s - 1, p, D(2), t));
    GIVE(principal ? c : su(mu(p, N(e - s + 1)), c));
}
FN(n_cumipmt) { (void)n; cum(x, a, out, 0); }
FN(n_cumprinc) { (void)n; cum(x, a, out, 1); }

FN(n_npv)
{
    struct each e;
    struct val v;
    int r;
    NUM(0);
    V q = ad(ONE, D(0)), w = ONE, s = N(0);
    if (!q->m) ERR(E_DIV0);
    LOCK;
    fx_each_init(&e, x, a + 1, n - 1);
    while ((r = fx_each_num(&e, &v)) > 0) { w = dv(w, q); s = ad(s, mu(&v.d, w)); }
    if (r < 0) ERR(-r);
    GIVE(s);
}
struct flow { const struct dec *v, *day; int n; };
static V worth(const void *c, V r)    /* even steps: by Horner from the last */
{
    const struct flow *f = c;
    V w = dv(ONE, ad(ONE, r)), s = N(0);
    LOOP;
    for (int i = f->n - 1; i >= 0; i--) s = ad(mu(s, w), &f->v[i]);
    END(s);
}
static V worthx(const void *c, V r)   /* on their days */
{
    const struct flow *f = c;
    V l = lg(ad(ONE, r)), s = N(0);
    LOOP;
    for (int i = 0; i < f->n; i++) s = ad(s, mu(&f->v[i], xp(ng(mu(l, dv(su(&f->day[i], &f->day[0]), N(365)))))));
    END(s);
}
static int mixed(V v, int n)            /* something is paid and something comes in */
{
    int s = 0;
    for (int i = 0; i < n; i++) s |= v[i].m ? 1 + v[i].neg : 0;
    return s == 3;
}
FN(n_irr)
{
    int k, e;
    struct dec r;
    OPD(1, g, K(1, -1));
    struct dec *v = fx_numbers(x, a, 1, &k, &e);
    if (!v) ERR(e ? e : E_NUM);
    struct flow f = { v, 0, k };
    if (!mixed(v, k) || !fxm_solve(worth, &f, g, &r)) ERR(E_NUM);
    GIVE(&r);
}
FN(n_mirr)
{
    int k, e;
    (void)n;
    NUM(1);
    NUM(2);
    struct dec *v = fx_numbers(x, a, 1, &k, &e);
    if (!v) ERR(e ? e : E_NUM);
    if (!mixed(v, k)) ERR(E_DIV0);
    struct dec pay = *K(0, 0), get = pay, w = *ONE;
    V q = ad(ONE, D(1)), g = ad(ONE, D(2));
    LOCK;
    for (int i = 0; i < k; i++) {
        if (v[i].neg) pay = *ad(&pay, dv(&v[i], &w));
        w = *mu(&w, q);
        get = *mu(&get, g);
        if (!v[i].neg) get = *ad(&get, &v[i]);
    }
    GIVE(su(pw(dv(&get, ng(&pay)), dv(ONE, N(k - 1))), ONE));
}
static int flows(struct fxctx *x, struct val *a, struct flow *f)        /* values and their days -> 0, E_* */
{
    struct dec *v, *d;
    int k = fxm_pairs(x, a, &v, &d);
    if (k <= 0) return k ? -k : E_NUM;
    for (int i = 0; i < k; i++) { d[i] = *fl(&d[i]); if (lt(&d[i], &d[0])) return E_NUM; }
    *f = (struct flow){ v, d, k };
    return 0;
}
FN(n_xnpv)
{
    struct flow f;
    (void)n;
    NUM(0);
    int e = flows(x, a + 1, &f);
    if (e) ERR(e);
    if (!lt(N(-1), D(0))) ERR(E_NUM);
    GIVE(worthx(&f, D(0)));
}
FN(n_xirr)
{
    struct flow f;
    struct dec r;
    OPD(2, g, K(1, -1));
    int e = flows(x, a, &f);
    if (e) ERR(e);
    if (!mixed(f.v, f.n) || !fxm_solve(worthx, &f, g, &r)) ERR(E_NUM);
    GIVE(&r);
}

/* ================================================================ what a thing loses in worth */
FN(n_sln) { (void)n; THREE; GIVE(dv(su(D(0), D(1)), D(2))); }
FN(n_syd)
{
    (void)n;
    THREE; NUM(3);
    V life = D(2), per = D(3), one = ONE;
    if (sg(life) <= 0 || lt(per, one) || lt(life, per)) ERR(E_NUM);
    GIVE(dv(mu(mu(su(D(0), D(1)), ad(su(life, per), one)), N(2)), mu(life, ad(life, one))));
}
FN(n_ddb)
{
    THREE; NUM(3);
    OPD(4, fac, N(2));
    V c = D(0), s = D(1), life = D(2), per = D(3), one = ONE, old, now;
    if (c->neg || s->neg || lt(c, s) || sg(life) <= 0 || lt(per, one) || lt(life, per) || sg(fac) <= 0) ERR(E_NUM);
    V r = dv(fac, life);
    if (!lt(r, one)) { old = !same(per, one) ? N(0) : c; now = N(0); }
    else {
        r = su(one, r);
        old = mu(c, pw(r, su(per, one)));
        now = mu(old, r);
    }
    old = su(old, lt(now, s) ? s : now);
    GIVE(old->neg ? N(0) : old);
}
FN(n_db)
{
    THREE; NUM(3);
    OPD(4, mon, N(12));
    V c = D(0), s = D(1), one = ONE, sum, d;
    int life = fx_whole(&a[2]), per = fx_whole(&a[3]);
    mon = fl(mon);
    if (c->neg || s->neg || life < 1 || life > 10000 || per < 1 || per > life + 1 || lt(mon, one) || lt(N(12), mon)) ERR(E_NUM);
    if (!c->m) GIVE(c);
    if (per > life && !lt(mon, N(12))) ERR(E_NUM);
    V r = rd(su(one, pw(dv(s, c), dv(one, D(2)))), 3, 0);
    sum = d = dv(mu(mu(c, r), mon), N(12));
    LOCK;
    for (int i = 2; i <= per && i <= life; i++) { d = mu(su(c, sum), r); sum = ad(sum, d); }
    if (per > life) d = dv(mu(mu(su(c, sum), r), su(N(12), mon)), N(12));
    GIVE(d);
}
FN(n_effect)
{
    (void)n;
    NUM(0);
    NUM(1);
    V k = fl(D(1));
    if (sg(D(0)) <= 0 || lt(k, ONE)) ERR(E_NUM);
    GIVE(su(pw(ad(ONE, dv(D(0), k)), k), ONE));
}
FN(n_nominal)
{
    (void)n;
    NUM(0);
    NUM(1);
    V k = fl(D(1));
    if (sg(D(0)) <= 0 || lt(k, ONE)) ERR(E_NUM);
    GIVE(mu(k, su(pw(ad(ONE, D(0)), dv(ONE, k)), ONE)));
}

/* ================================================================ days */
static int leap(int y) { return y % 4 == 0 && (y % 100 || y % 400 == 0); }
struct day { int y, m, d; };
static struct day date(int k) { struct day t; dt_date(k, &t.y, &t.m, &t.d); return t; }
static int feb_end(struct day d) { return d.m == 2 && d.d == 28 + leap(d.y); }
/* months of 30 days: Excel's American way, or the European */
static int d360(struct day a, struct day b, int euro, int feb)
{
    if (euro) { if (a.d == 31) a.d = 30; if (b.d == 31) b.d = 30; }
    else {
        if (feb && feb_end(a)) { if (feb_end(b)) b.d = 30; a.d = 30; }
        if (b.d == 31 && a.d >= 30) b.d = 30;
        if (a.d == 31) a.d = 30;
    }
    return (b.y - a.y) * 360 + (b.m - a.m) * 30 + b.d - a.d;
}
FN(n_days360)
{
    DAY(0, s);
    DAY(1, e);
    int euro = 0;
    if (n > 2 && a[2].t != VT_MISS) { int r = fx_boolv(x, &a[2]); if (r) ERR(r); euro = a[2].i; }
    struct day p = date(s), q = date(e);
    if (!euro) {                        /* (a last of February counts as the 30th; an end on a 31st may be the next month's 1st) */
        if (feb_end(p)) p.d = 30;
        if (p.d == 31) p.d = 30;
        if (q.d == 31) { if (p.d < 30) { q.d = 1; q.m++; } else q.d = 30; }
        v_int(out, (q.y - p.y) * 360 + (q.m - p.m) * 30 + q.d - p.d);
        return;
    }
    v_int(out, d360(p, q, 1, 0));
}
FN(n_yearfrac)
{
    DAY(0, s);
    DAY(1, e);
    OPT(2, basis, 0);
    if (basis < 0 || basis > 4) ERR(E_NUM);
    if (s > e) { int t = s; s = e; e = t; }
    struct day p = date(s), q = date(e);
    if (basis == 0 || basis == 4) GIVE(dv(N(d360(p, q, basis == 4, 1)), N(360)));
    if (basis > 1) GIVE(dv(N(e - s), N(basis == 2 ? 360 : 365)));
    if (p.y == q.y || (q.y == p.y + 1 && (p.m > q.m || (p.m == q.m && p.d >= q.d)))) {        /* a year at most */
        int y = 365, f1 = dt_days(p.y, 2, 29), f2 = dt_days(q.y, 2, 29);
        if ((p.y == q.y && leap(p.y)) || (leap(p.y) && f1 >= s && f1 <= e) || (leap(q.y) && f2 >= s && f2 <= e)) y = 366;
        GIVE(dv(N(e - s), N(y)));
    }
    int all = dt_days(q.y + 1, 1, 1) - dt_days(p.y, 1, 1);
    GIVE(dv(mu(N(e - s), N(q.y - p.y + 1)), N(all)));
}
FN(n_datedif)
{
    (void)n;
    DAY(0, s);
    DAY(1, e);
    STR(2);
    if (s > e) ERR(E_NUM);
    struct day p = date(s), q = date(e);
    int u = a[2].len ? a[2].s[0] & 0xDF : 0, w = a[2].len > 1 ? a[2].s[1] & 0xDF : 0;
    int mon = (q.y - p.y) * 12 + q.m - p.m - (q.d < p.d);
    if (a[2].len > 2) ERR(E_NUM);
    if (u == 'D' && !w) v_int(out, e - s);
    else if (u == 'M' && !w) v_int(out, mon);
    else if (u == 'Y' && !w) v_int(out, mon / 12);
    else if (u == 'Y' && w == 'M') v_int(out, mon % 12);
    else if (u == 'M' && w == 'D') v_int(out, q.d >= p.d ? q.d - p.d : e - dt_days(q.y, q.m - 1, p.d));
    else if (u == 'Y' && w == 'D') v_int(out, e - dt_days(p.y + mon / 12, p.m, p.d));
    else ERR(E_NUM);
}
struct off { int *d, n; };
static int work(int d) { int w = dt_weekday(d); return w && w != 6; }
/* the days off in a[2], in order, each once, those on a weekend left out -> 0, E_* */
static int holidays(struct fxctx *x, struct val *a, int n, struct off *o)
{
    int k, e;
    o->n = 0;
    if (n < 3 || a[2].t == VT_MISS) return 0;
    struct dec *v = fx_sorted(x, a + 2, 1, &k, &e);
    if (!v) return e;
    o->d = (int *)v;                    /* (an int is shorter than a number: written over them from the front) */
    for (int i = 0; i < k; i++) {
        V t = fl(&v[i]);
        int d;
        if (!dec_toint(t, &d) || d < 0 || d > 2958465) return E_NUM;
        if (work(d) && (!o->n || o->d[o->n - 1] != d)) o->d[o->n++] = d;
    }
    return 0;
}
static int is_off(const struct off *o, int d)
{
    int lo = 0, hi = o->n;
    while (lo < hi) { int m = (lo + hi) / 2; if (o->d[m] < d) lo = m + 1; else hi = m; }
    return lo < o->n && o->d[lo] == d;
}
FN(n_networkdays)
{
    struct off o;
    DAY(0, s);
    DAY(1, e);
    int r = holidays(x, a, n, &o), back = s > e, k;
    if (r) ERR(r);
    if (back) { int t = s; s = e; e = t; }
    k = (e - s + 1) / 7 * 5;
    for (int d = s + (e - s + 1) / 7 * 7; d <= e; d++) k += work(d);
    for (int i = 0; i < o.n; i++) k -= o.d[i] >= s && o.d[i] <= e;
    v_int(out, back ? -k : k);
}
FN(n_workday)
{
    struct off o;
    DAY(0, d);
    INT(1, k);
    int r = holidays(x, a, n, &o), dir = k < 0 ? -1 : 1;
    if (r) ERR(r);
    if (k < -2958465 || k > 2958465) ERR(E_NUM);
    for (k *= dir; k; ) {
        d += dir;
        if (d < 0 || d > 2958465) ERR(E_NUM);
        if (work(d) && !is_off(&o, d)) k--;
    }
    v_int(out, d);
}
FN(n_weeknum)
{
    DAY(0, d);
    OPT(1, t, 1);
    int first = t == 1 || t == 17 ? 0 : t == 2 || t == 11 ? 1 : t >= 12 && t <= 16 ? t - 10 : t == 21 ? -1 : -2;
    if (first == -2) ERR(E_NUM);
    if (first < 0) {
        struct day thu = date(d + 3 - (dt_weekday(d) + 6) % 7);
        v_int(out, (d + 3 - (dt_weekday(d) + 6) % 7 - dt_days(thu.y, 1, 1)) / 7 + 1);
        return;
    }
    int jan = dt_days(date(d).y, 1, 1);
    v_int(out, (d - jan + (dt_weekday(jan) - first + 7) % 7) / 7 + 1);
}
FN(n_timevalue)
{
    struct val v;
    (void)n;
    STR(0);
    nf_input(a[0].s, a[0].len, x->b->point, &v);
    if (v.t != VT_NUM || v.neg) ERR(E_VALUE);
    GIVE(su(&v.d, fl(&v.d)));
}
