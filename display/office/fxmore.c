/* SPDX-License-Identifier: GPL-2.0-only */
/* The part `functions` (/usr/lib/zenith-office/functions, docs/d127-office.md 24): its entry, and what its three files
 * fxfin.c, fxstat.c and fxeng.c count with (fxmore.h says how). */
#include "fxmore.h"

int fxm_bad;
#define RING 256
static struct dec ring[RING];
static short top, base, end = RING;      /* answers go to base .. end-1, round and round; the next is top */
static u8 round_;                        /* been round since base was set */
const struct dec fxm_one = { 1, 0, 0, 0 };

static fx_fun *const table[] = {
#define F(name, min, max, flags, fn) fn,
#include "fxmore.def"
#undef F
};
static void run(int i, struct fxctx *x, struct val *a, int n, struct val *out)
{
    fxm_bad = top = base = round_ = 0;
    end = RING;
    table[i](x, a, n, out);
}
fx_part *office_functions_start(void) { return run; }

static struct dec *slot(V a)
{
    if (top == end) { top = base; round_ = 1; }
    struct dec *r = &ring[top++];
    *r = *a;
    return r;
}
int fxm_loop(void)
{
    int b = base | end << 10 | round_ << 20;
    if (round_ && top - base < 32) end -= 32;           /* (the last 32 answers may lie at both ends) */
    if (end - top >= 64) base = top;
    else { end = top - 32; top = base; }                /* (little is left behind them: the ring goes on before them) */
    round_ = 0;
    return b;
}
V fxm_end(int b, V v)
{
    struct dec t = *v;
    top = base;
    base = (short)(b & 1023);
    end = (short)(b >> 10 & 1023);
    round_ = (u8)(b >> 20);
    return slot(&t);
}
void fxm_give(struct val *out, V v)
{
    if (fxm_bad) { v_err(out, fx_decerr(fxm_bad)); return; }
    out->d = *v;
    out->t = VT_NUM;
}
V N(int i) { struct dec d; dec_seti(&d, i); return slot(&d); }
static V op(int (*f)(struct dec *, const struct dec *), V a, V b)
{
    struct dec t = *a;
    int e = f(&t, b);
    if (e && !fxm_bad) fxm_bad = e;
    return slot(&t);
}
static V op1(int (*f)(struct dec *), V a)
{
    struct dec *t = slot(a);
    int e = f(t);
    if (e && !fxm_bad) fxm_bad = e;
    return t;
}
V ad(V a, V b) { return op(dec_add, a, b); }
V su(V a, V b) { return op(dec_sub, a, b); }
V mu(V a, V b) { return op(dec_mul, a, b); }
V dv(V a, V b) { return op(dec_div, a, b); }
V pw(V a, V b) { return op(dec_pow, a, b); }
V sq(V a) { return op1(dec_sqrt, a); }
V xp(V a) { return op1(dec_exp, a); }
V lg(V a) { return op1(dec_ln, a); }
V ng(V a) { struct dec *t = slot(a); if (t->m) t->neg ^= 1; return t; }
V ab(V a) { struct dec *t = slot(a); t->neg = 0; return t; }
V rd(V a, int places, int mode) { struct dec *t = slot(a); fx_r16(t); dec_round(t, places, mode); return t; }
V fl(V a) { return rd(a, 0, 3); }
V half(V a) { return mu(a, K(5, -1)); }
int lt(V a, V b) { return dec_cmp(a, b) < 0; }
int same(V a, V b) { return !dec_cmp(a, b); }

/* The two sides of the guess go out until f's sign differs between them (a step down goes half of what is left to -1 at
 * most), then the root is closed in by the chord, halved where the chord is slow (Illinois). */
int fxm_solve(V (*f)(const void *c, V r), const void *c, V guess, struct dec *r)
{
    struct dec end[2] = { *guess, *guess }, fe[2], step[2] = { *K(2, -2), *K(2, -2) }, a, b, fa, fb, t, y;
    int on = 3, found = 0, side = 0;
    if (!lt(K(1, 0), ad(guess, K(2, 0)))) return 0;
    LOOP;
    fe[0] = fe[1] = *f(c, guess);
    if (fxm_bad) { fxm_bad = 0; return 0; }
    if (!fe[0].m) { *r = *guess; return 1; }
    for (int i = 0; !found; i++) {
        int k = i & 1;                  /* 0 up, 1 down */
        if (i == 120 || !on) return 0;
        if (!(on >> k & 1)) continue;
        t = *(k ? su(&end[1], &step[1]) : ad(&end[0], &step[0]));
        step[k] = *mu(&step[k], K(16, -1));
        if (k) { V h = half(su(&end[1], ONE)); if (lt(&t, h)) t = *h; }
        y = *f(c, &t);
        if (fxm_bad) { fxm_bad = 0; on &= ~(1 << k); continue; }
        if (sg(&y) != sg(&fe[k])) { a = end[k]; fa = fe[k]; b = t; fb = y; found = 1; }
        end[k] = t;
        fe[k] = y;
    }
    for (int i = 0; i < 120 && fb.m; i++) {
        V w = su(&b, &a);
        if (lt(ab(w), K(1, -15))) break;
        t = *(i % 8 == 7 ? ad(&a, half(w)) : su(&b, dv(mu(&fb, w), su(&fb, &fa))));
        y = *f(c, &t);
        if (fxm_bad) { fxm_bad = 0; return 0; }
        if (same(&t, &a) || same(&t, &b)) { b = t; break; }
        if (sg(&y) == sg(&fa)) { a = t; fa = y; if (side == 2) fb = *half(&fb); side = 2; }
        else { b = t; fb = y; if (side == 1) fa = *half(&fa); side = 1; }
    }
    *r = lt(ab(&b), K(1, -14)) ? *K(0, 0) : b;
    fxm_end(base_, ONE);
    return 1;
}

int fxm_pairs(struct fxctx *x, struct val *a, struct dec **p, struct dec **q)
{
    struct area r, s;
    if (!fx_area_of(x, &a[0], &r) || !fx_area_of(x, &a[1], &s)) return -E_VALUE;
    if (r.r1 - r.r0 != s.r1 - s.r0 || r.c1 - r.c0 != s.c1 - s.c0) return -E_NA;
    int rows = fx_rows_used(x, &r), t = fx_rows_used(x, &s), cols = r.c1 - r.c0 + 1, k = 0;
    if (t < rows) rows = t;
    if (rows > 100000 / cols) return -E_MEM;
    if (!rows) return 0;
    *p = fx_tmp(x->b, (unsigned)(rows * cols) * sizeof **p);
    *q = fx_tmp(x->b, (unsigned)(rows * cols) * sizeof **q);
    if (!*p || !*q) return -E_MEM;
    for (int c = 0; c < cols; c++)
        for (int i = 0; i < rows; i++) {
            struct val v, w;
            fx_at(x, &r, i, c, &v);
            fx_at(x, &s, i, c, &w);
            if (v.t == VT_ERR) return -v.i;
            if (w.t == VT_ERR) return -w.i;
            if (v.t != VT_NUM || w.t != VT_NUM) continue;
            (*p)[k] = v.d;
            (*q)[k++] = w.d;
        }
    return k;
}

V fxm_bell(V z) { return mu(xp(ng(half(mu(z, z)))), K(398942280401432678ull, -18)); }
V fxm_mid(V z)
{
    if (lt(K(4, 0), z)) return su(K(5, -1), fxm_tail(z));
    V z2 = mu(z, z), t = z, s = z;      /* z + z^3/3 + z^5/(3*5) + ...: no differences, so nothing is lost */
    LOOP;
    for (int i = 3; i < 200 && t->m; i += 2) {
        t = dv(mu(t, z2), N(i));
        s = ad(s, t);
        if (lt(t, mu(s, K(1, -18)))) break;
    }
    END(mu(s, fxm_bell(z)));
}
V fxm_tail(V z)
{
    if (!lt(K(3, 0), z)) return su(K(5, -1), fxm_mid(z));
    if (lt(K(150, 0), z)) return K(0, 0);
    LOOP;
    V c = z;                            /* 1/(z + 1/(z + 2/(z + 3/(z + ...)))) from its end */
    for (int i = 90; i > 0; i--) c = ad(z, dv(N(i), c));
    END(dv(fxm_bell(z), c));
}
