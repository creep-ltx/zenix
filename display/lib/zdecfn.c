/* SPDX-License-Identifier: GPL-2.0-only */
/* Exact decimal numbers (zdec.h): the functions that are not exact in any representation. Range reduction with
 * constants in two parts, then a series in decimals; the answer rounded to 16 digits (what a double holds, so
 * 8^(1/3) is 2). No FPU. Used rarely: small, not fast. */
#include "zdec.h"

#define D(m, e) { m##ULL, e, 0, 0 }
const struct dec dec_pi = D(314159265358979324, -17), dec_ln10 = D(230258509299404568, -17);
/* the first 14 digits and the next 18: a whole number of 4 digits times the first part is exact */
static const struct dec ln10h = D(23025850929940, -13), ln10l = D(456840179914546844, -31),
                        pi2h = D(15707963267948, -13), pi2l = D(966192313216916398, -31);
static const struct dec lnj[10] = {
    D(0, 0), D(0, 0), D(693147180559945309, -18), D(109861228866810969, -17), D(138629436111989062, -17),
    D(160943791243410037, -17), D(179175946922805500, -17), D(194591014905531331, -17), D(207944154167983593, -17),
    D(219722457733621938, -17),
};
static const struct dec one = D(1, 0), half = D(5, -1);

static int size_of(const struct dec *a) { return a->m ? dec_ndig(a->m) + a->e : -30000; }    /* |a| < 10^this */
static int out(struct dec *a, const struct dec *v, int e)       /* the answer, 16 digits */
{
    if (e) return e;
    unsigned char t = a->t;
    if (a != v) *a = *v;
    a->t = t;
    if (a->m) dec_round(a, 16 - size_of(a), 0);
    dec_strip(a);
    return DEC_OK;
}
/* the sum of t, t * x2 / (n+1)(n+2) ... with alternating signs (step 2: sin, cos), or t * x / (n+1) (step 1: exp) */
static struct dec series(struct dec t, const struct dec *x, int n, int step, int alt)
{
    struct dec s = t;
    int end = size_of(&t) - 20;
    for (int i = 0; i < 40 && t.m && size_of(&t) > end; i++) {
        dec_mul(&t, x);
        struct dec q = dec_of(step == 2 ? (n + 1) * (n + 2) : n + 1);
        dec_div(&t, &q);
        n += step;
        if (alt && !(i & 1)) dec_sub(&s, &t);
        else dec_add(&s, &t);
    }
    return s;
}
int dec_sqrt(struct dec *a)
{
    if (!a->m) return DEC_OK;
    if (a->neg) return DEC_DOMAIN;
    struct dec g = *a, x;
    int k = dec_ndig(g.m) - 8;          /* 8 or 9 digits and an even power: a guess of 4 digits */
    if ((g.e + k) & 1) k--;
    int e = g.e + k;
    dec_round(&g, -e, 1);
    g.e = (short)(g.e - e);
    unsigned v = (unsigned)g.m, r = 0;
    for (int i = g.e; i > 0; i--) v *= 10;      /* (dec_round may have stripped its zeros) */
    for (unsigned b = 1u << 16; b; b >>= 1) if ((unsigned long long)(r + b) * (r + b) <= v) r += b;
    x = dec_of((int)r);
    x.e = (short)(e / 2);
    for (int i = 0; i < 3; i++) {
        struct dec q = *a;
        q.t = 0;
        dec_div(&q, &x);
        dec_add(&x, &q);
        dec_mul(&x, &half);
    }
    x.t = a->t;
    *a = x;
    return DEC_OK;
}
int dec_exp(struct dec *a)
{
    if (!a->m) { dec_seti(a, 1); return DEC_OK; }
    if (size_of(a) > 5) {
        if (!a->neg) return DEC_RANGE;
        dec_seti(a, 0);
        return DEC_OK;
    }
    struct dec q = *a, r = *a;
    dec_div(&q, &dec_ln10);
    dec_round(&q, 0, 0);
    int n = dec_trunc(&q);
    if (n > DEC_EMAX) return DEC_RANGE;
    if (n < -DEC_EMAX) { dec_seti(a, 0); return DEC_OK; }
    struct dec p = q;
    dec_mul(&p, &ln10h);
    dec_sub(&r, &p);
    dec_mul(&q, &ln10l);
    dec_sub(&r, &q);
    r = series(one, &r, 0, 1, 0);
    r.e = (short)(r.e + n);
    return out(a, &r, DEC_OK);
}
static void ln_raw(struct dec *a)       /* (a > 0; all 18 digits kept) */
{
    struct dec z = *a, s;
    int E = size_of(a) - 1, j = 0;      /* a = z * 10^E, z = j * (1..1.5) */
    z.t = 0;
    struct dec lo = { 6, -1, 0, 0 }, hi = { 15, -1, 0, 0 };
    if (dec_cmp(&z, &lo) >= 0 && dec_cmp(&z, &hi) <= 0) E = 0;      /* (near 1: straight, nothing cancels) */
    else {
        z.e = (short)(z.e - E);
        j = dec_trunc(&z);
        struct dec dj = dec_of(j);
        dec_div(&z, &dj);
    }
    struct dec y = z, w = z;            /* 2 atanh((z - 1) / (z + 1)) */
    dec_sub(&y, &one);
    dec_add(&w, &one);
    dec_div(&y, &w);
    struct dec y2 = y, t = y;
    dec_mul(&y2, &y);
    s = y;
    int end = size_of(&y) - 20;
    for (int n = 3; n < 80 && t.m && size_of(&t) > end; n += 2) {
        dec_mul(&t, &y2);
        struct dec u = t, dn = dec_of(n);
        dec_div(&u, &dn);
        dec_add(&s, &u);
    }
    struct dec two = dec_of(2), de = dec_of(E), p = de;
    dec_mul(&s, &two);
    dec_mul(&p, &ln10l);
    dec_add(&s, &p);
    dec_add(&s, &lnj[j]);
    dec_mul(&de, &ln10h);
    dec_add(&s, &de);
    s.t = a->t;
    *a = s;
}
int dec_ln(struct dec *a)
{
    if (!a->m || a->neg) return DEC_DOMAIN;
    ln_raw(a);
    return out(a, a, DEC_OK);
}
int dec_pow(struct dec *a, const struct dec *b)
{
    int n;
    if (dec_toint(b, &n)) return dec_powi(a, n);
    if (!a->m) return b->neg ? DEC_DIV0 : DEC_OK;
    if (b->e >= 0 && !a->neg && a->m == 1 && !a->e) return DEC_OK;
    if (a->neg) return DEC_DOMAIN;
    if (dec_cmp(b, &half) == 0) return dec_sqrt(a);
    struct dec l = *a;
    ln_raw(&l);
    int e = dec_mul(&l, b);
    if (!e) e = dec_exp(&l);
    return out(a, &l, e);
}
/* a less the nearest multiple of pi/2 -> that multiple's number modulo 4; -1 when a is too large */
static int quadrant(struct dec *a)
{
    if (size_of(a) > 9) return -1;
    struct dec q = *a, p;
    dec_div(&q, &pi2h);
    dec_round(&q, 0, 0);
    int n = dec_trunc(&q);
    p = q;
    dec_mul(&p, &pi2h);
    dec_sub(a, &p);
    dec_mul(&q, &pi2l);
    dec_sub(a, &q);
    return n & 3;
}
static int sin_q(struct dec *a, int shift)     /* sin(a + shift pi/2) */
{
    struct dec r = *a, r2;
    int big = size_of(a) > 0, q = quadrant(&r);
    if (q < 0) return DEC_DOMAIN;
    q = (q + shift) & 3;
    r2 = r;
    dec_mul(&r2, &r);
    if (!(q & 1)) r = series(r, &r2, 1, 2, 1);
    else r = series(one, &r2, 0, 2, 1);
    if (r.m && q >= 2) r.neg ^= 1;
    if (big && size_of(&r) < -15) dec_seti(&r, 0);     /* (what is left of pi's 19th digit: sin(PI()) is 0) */
    return out(a, &r, DEC_OK);
}
int dec_sin(struct dec *a) { return sin_q(a, 0); }
int dec_cos(struct dec *a) { return sin_q(a, 1); }
int dec_tan(struct dec *a)
{
    struct dec s = *a, c = *a;
    int e = sin_q(&s, 0);
    if (!e) e = sin_q(&c, 1);
    if (!e) e = dec_div(&s, &c);
    return out(a, &s, e);
}
int dec_atan(struct dec *a)
{
    if (!a->m) return DEC_OK;
    struct dec x = *a;
    int neg = x.neg, inv;
    x.neg = 0;
    x.t = 0;
    if ((inv = dec_cmp(&x, &one) > 0)) { struct dec o = one; dec_div(&o, &x); x = o; }
    int halved = size_of(&x) > -2 ? 2 : 0;      /* atan x = 2 atan(x / (1 + sqrt(1 + x^2))) */
    for (int i = 0; i < halved; i++) {
        struct dec h = x;
        dec_mul(&h, &x);
        dec_add(&h, &one);
        dec_sqrt(&h);
        dec_add(&h, &one);
        dec_div(&x, &h);
    }
    struct dec x2 = x, t = x, s = x;
    dec_mul(&x2, &x);
    int end = size_of(&x) - 20;
    for (int n = 3; n < 80 && t.m && size_of(&t) > end; n += 2) {
        dec_mul(&t, &x2);
        struct dec u = t, dn = dec_of(n);
        dec_div(&u, &dn);
        if (n & 2) dec_sub(&s, &u);
        else dec_add(&s, &u);
    }
    if (halved) { struct dec four = dec_of(4); dec_mul(&s, &four); }
    if (inv) {
        struct dec p = pi2h;
        dec_sub(&p, &s);
        dec_add(&p, &pi2l);
        s = p;
    }
    s.neg = (unsigned char)(s.m ? neg : 0);
    return out(a, &s, DEC_OK);
}
