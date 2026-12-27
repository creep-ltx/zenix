/* SPDX-License-Identifier: GPL-2.0-only */
/* The part `functions`: more mathematics, numbers in other bases, bits, units. */
#include "fxmore.h"

typedef unsigned long long u64;
static void whole(struct val *out, u64 v, int neg)      /* (at most 2^53) */
{
    v_int(out, 0);
    out->m = v;
    out->neg = v && neg;
}
/* argument v as a whole number 0 .. 2^53 (cut) -> 1 */
static int natural(const struct val *v, u64 *o)
{
    V d = fl(&v->d);
    if (d->neg || lt(K(9007199254740992ull, 0), d)) return 0;
    *o = d->m;
    for (int e = d->e; e > 0; e--) *o *= 10;
    for (int e = d->e; e < 0; e++) *o /= 10;
    return 1;
}
#define NAT(k, v) u64 v; do { NUM(k); if (!natural(&a[k], &v)) ERR(E_NUM); } while (0)

FN(g_fact)
{
    (void)n;
    INT(0, k);
    if (k < 0 || k > 3000) ERR(E_NUM);  /* (3000!: 10^9130) */
    V s = ONE;
    for (int i = 2; i <= k; i++) s = mu(s, N(i));
    GIVE(s);
}
static void choose(struct fxctx *x, struct val *a, struct val *out, int order)
{
    INT(0, m);
    INT(1, k);
    if (k < 0 || m < k) ERR(E_NUM);
    if (!order && k > m - k) k = m - k;
    if (k > 200000) ERR(E_NUM);
    V s = ONE;
    for (int i = 1; i <= k && !fxm_bad; i++) { s = mu(s, N(order ? m - i + 1 : m - k + i)); if (!order) s = dv(s, N(i)); }
    GIVE(s);
}
FN(g_combin) { (void)n; choose(x, a, out, 0); }
FN(g_permut) { (void)n; choose(x, a, out, 1); }
static void common(struct fxctx *x, struct val *a, int n, struct val *out, int lcm)
{
    struct each e;
    struct val v;
    u64 s = lcm, w;
    int r;
    fx_each_init(&e, x, a, n);
    while ((r = fx_each_num(&e, &v)) > 0) {
        if (!natural(&v, &w)) ERR(E_NUM);
        u64 p = s, q = w;
        while (q) { u64 t = p % q; p = q; q = t; }
        if (!lcm) { s = p; continue; }
        if (!s || !w) { s = 0; continue; }
        s /= p;
        if (s > 9007199254740992ull / w) ERR(E_NUM);
        s *= w;
    }
    if (r < 0) ERR(-r);
    whole(out, s, 0);
}
FN(g_gcd) { common(x, a, n, out, 0); }
FN(g_lcm) { common(x, a, n, out, 1); }
FN(g_sumsq)
{
    struct each e;
    struct val v;
    int r;
    V s = N(0);
    fx_each_init(&e, x, a, n);
    while ((r = fx_each_num(&e, &v)) > 0) s = ad(s, mu(&v.d, &v.d));
    if (r < 0) ERR(-r);
    GIVE(s);
}
FN(g_quotient)
{
    (void)n;
    NUM(0); NUM(1);
    GIVE(rd(dv(D(0), D(1)), 0, 1));
}
FN(g_mround)
{
    (void)n;
    NUM(0); NUM(1);
    if (!a[0].m || !a[1].m) GIVE(N(0));
    if (a[0].neg != a[1].neg) ERR(E_NUM);
    GIVE(mu(rd(dv(D(0), D(1)), 0, 0), D(1)));
}
static void pair(struct fxctx *x, struct val *a, struct val *out, int odd)      /* away from 0 to the next even or odd */
{
    NUM(0);
    V q = ab(D(0));
    int neg = a[0].neg;
    if (odd) q = su(q, ONE);
    if (q->neg) q = K(0, 0);
    q = ad(mu(rd(half(q), 0, 4), N(2)), N(odd));
    GIVE(neg ? ng(q) : q);
}
FN(g_even) { (void)n; pair(x, a, out, 0); }
FN(g_odd) { (void)n; pair(x, a, out, 1); }
FN(g_degrees) { (void)n; NUM(0); GIVE(dv(mu(D(0), N(180)), &dec_pi)); }
FN(g_radians) { (void)n; NUM(0); GIVE(dv(mu(D(0), &dec_pi), N(180))); }
FN(g_atan2)                             /* (x first, then y) */
{
    (void)n;
    NUM(0); NUM(1);
    V u = D(0), v = D(1), h = half(&dec_pi);
    struct dec r;
    if (!u->m && !v->m) ERR(E_DIV0);
    if (!u->m) GIVE(v->neg ? ng(h) : h);
    r = *dv(v, u);
    int e = dec_atan(&r);
    if (e) fxm_bad = e;
    GIVE(!u->neg ? &r : v->neg ? su(&r, &dec_pi) : ad(&r, &dec_pi));
}
static void hyper(struct fxctx *x, struct val *a, struct val *out, int what)    /* 0 sinh, 1 cosh, 2 tanh */
{
    NUM(0);
    V v = D(0), p, q;
    if (what != 1 && lt(ab(v), K(3, -1))) {     /* small: by its series, the difference would lose digits */
        V t = v, s = v, c = ONE, w = c, v2 = mu(v, v);
        LOCK;
        for (int i = 2; i < 26; i += 2) {
            w = dv(mu(w, v2), N(i * (i - 1)));
            c = ad(c, w);
            t = dv(mu(t, v2), N(i * (i + 1)));
            s = ad(s, t);
        }
        GIVE(what ? dv(s, c) : s);
    }
    if (what == 2 && lt(N(50), ab(v))) GIVE(N(v->neg ? -1 : 1));
    p = xp(v);
    q = xp(ng(v));
    GIVE(what == 2 ? dv(su(p, q), ad(p, q)) : half(what ? ad(p, q) : su(p, q)));
}
FN(g_sinh) { (void)n; hyper(x, a, out, 0); }
FN(g_cosh) { (void)n; hyper(x, a, out, 1); }
FN(g_tanh) { (void)n; hyper(x, a, out, 2); }
FN(g_sqrtpi) { (void)n; NUM(0); if (a[0].neg) ERR(E_NUM); GIVE(sq(mu(D(0), &dec_pi))); }
static V root2(void) { return K(141421356237309505ull, -17); }
static V erf_(V z)
{
    V r = mu(N(2), fxm_mid(mu(ab(z), root2())));
    return z->neg ? ng(r) : r;
}
FN(g_erf)
{
    NUM(0);
    if (n > 1) { NUM(1); GIVE(su(erf_(D(1)), erf_(D(0)))); }
    GIVE(erf_(D(0)));
}
FN(g_erfc) { (void)n; NUM(0); GIVE(a[0].neg ? su(ONE, erf_(D(0))) : mu(N(2), fxm_tail(mu(D(0), root2())))); }
FN(g_delta) { NUM(0); OPD(1, v, K(0, 0)); v_int(out, same(D(0), v)); }
FN(g_gestep) { NUM(0); OPD(1, v, K(0, 0)); v_int(out, !lt(D(0), v)); }

/* ================================================================ bases: ten digits at most, the first of ten the sign */
static int digit(int c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'z' ? (c | 32) - 'a' + 10 : 99; }
/* text or number a[k] read in the base 2^bits -> 0, E_* */
static int read_base(struct fxctx *x, struct val *a, int bits, long long *v)
{
    int e = fx_strv(x, a);
    if (e) return e;
    if (a->len > 10) return E_NUM;
    long long s = 0;
    for (int i = 0; i < a->len; i++) {
        int d = digit((u8)a->s[i]);
        if (d >> bits) return E_NUM;
        s = s * (1 << bits) + d;
    }
    if (a->len == 10 && s >> (10 * bits - 1)) s -= 1ll << (10 * bits);
    *v = s;
    return 0;
}
static void text_of(struct fxctx *x, struct val *out, u64 v, int base, int places)
{
    char *t = fx_tmp(x->b, 257);
    int k = 0;
    if (!t) ERR(E_MEM);
    char r[60];
    do { int d = (int)(v % (unsigned)base); r[k++] = (char)(d < 10 ? '0' + d : 'A' + d - 10); v /= (unsigned)base; } while (v);
    if (places && places < k) ERR(E_NUM);
    int z = places > k ? places - k : 0;
    memset(t, '0', (size_t)z);
    for (int i = 0; i < k; i++) t[z + i] = r[k - 1 - i];
    v_str(out, t, z + k);
}
static void write_base(struct fxctx *x, struct val *a, int n, struct val *out, long long v, int bits)
{
    OPT(1, places, 0);
    long long lim = 1ll << (10 * bits - 1);
    if (v >= lim || v < -lim || places < 0 || places > 10 || (n > 1 && a[1].t != VT_MISS && !places)) ERR(E_NUM);
    if (v < 0) { v += 2 * lim; places = 0; }
    text_of(x, out, (u64)v, 1 << bits, places);
}
static void from_dec(struct fxctx *x, struct val *a, int n, struct val *out, int bits)
{
    u64 v;
    NUM(0);
    struct val t = a[0];
    dec_round(&t.d, 0, 1);
    t.neg = 0;
    if (!natural(&t, &v)) ERR(E_NUM);
    write_base(x, a, n, out, a[0].neg ? -(long long)v : (long long)v, bits);
}
static void to_dec(struct fxctx *x, struct val *a, struct val *out, int bits)
{
    long long v;
    int e = read_base(x, &a[0], bits, &v);
    if (e) ERR(e);
    whole(out, (u64)(v < 0 ? -v : v), v < 0);
}
static void other(struct fxctx *x, struct val *a, int n, struct val *out, int from, int to)
{
    long long v;
    int e = read_base(x, &a[0], from, &v);
    if (e) ERR(e);
    write_base(x, a, n, out, v, to);
}
FN(g_dec2bin) { from_dec(x, a, n, out, 1); }
FN(g_dec2oct) { from_dec(x, a, n, out, 3); }
FN(g_dec2hex) { from_dec(x, a, n, out, 4); }
FN(g_bin2dec) { (void)n; to_dec(x, a, out, 1); }
FN(g_oct2dec) { (void)n; to_dec(x, a, out, 3); }
FN(g_hex2dec) { (void)n; to_dec(x, a, out, 4); }
FN(g_bin2oct) { other(x, a, n, out, 1, 3); }
FN(g_bin2hex) { other(x, a, n, out, 1, 4); }
FN(g_hex2bin) { other(x, a, n, out, 4, 1); }
FN(g_hex2oct) { other(x, a, n, out, 4, 3); }
FN(g_oct2bin) { other(x, a, n, out, 3, 1); }
FN(g_oct2hex) { other(x, a, n, out, 3, 4); }
FN(g_base)
{
    NAT(0, v);
    INT(1, base);
    OPT(2, places, 0);
    if (base < 2 || base > 36 || places < 0 || places > 255) ERR(E_NUM);
    text_of(x, out, v, base, 0);
    if (out->t == VT_STR && places > out->len) text_of(x, out, v, base, places);
}
FN(g_decimal)
{
    (void)n;
    STR(0);
    INT(1, base);
    if (base < 2 || base > 36) ERR(E_NUM);
    V s = N(0);
    for (int i = 0; i < a[0].len; i++) {
        int d = digit((u8)a[0].s[i]);
        if (d >= base) ERR(E_NUM);
        s = ad(mu(s, N(base)), N(d));
    }
    GIVE(s);
}
#define BITS (1ull << 48)
static void bits(struct fxctx *x, struct val *a, struct val *out, int what)
{
    NAT(0, u);
    NAT(1, v);
    if (u >= BITS || v >= BITS) ERR(E_NUM);
    whole(out, what == 0 ? u & v : what == 1 ? u | v : u ^ v, 0);
}
FN(g_bitand) { (void)n; bits(x, a, out, 0); }
FN(g_bitor) { (void)n; bits(x, a, out, 1); }
FN(g_bitxor) { (void)n; bits(x, a, out, 2); }
static void shift(struct fxctx *x, struct val *a, struct val *out, int left)
{
    NAT(0, u);
    INT(1, k);
    if (!left) k = -k;
    if (u >= BITS || k < -53 || k > 53) ERR(E_NUM);
    if (k > 0 && u >> (48 - (k < 48 ? k : 48))) ERR(E_NUM);
    whole(out, k > 0 ? (k < 48 ? u << k : 0) : u >> -k, 0);
}
FN(g_bitlshift) { (void)n; shift(x, a, out, 1); }
FN(g_bitrshift) { (void)n; shift(x, a, out, 0); }

static const struct { short v; char s[3]; } roman[13] = {
    { 1000, "M" }, { 900, "CM" }, { 500, "D" }, { 400, "CD" }, { 100, "C" }, { 90, "XC" }, { 50, "L" }, { 40, "XL" },
    { 10, "X" }, { 9, "IX" }, { 5, "V" }, { 4, "IV" }, { 1, "I" },
};
FN(g_roman)
{
    (void)n;
    INT(0, v);
    if (v < 0 || v > 3999) ERR(E_VALUE);
    char *t = fx_tmp(x->b, 20);
    int k = 0;
    if (!t) ERR(E_MEM);
    for (int i = 0; i < 13; i++) for (; v >= roman[i].v; v -= roman[i].v) for (const char *s = roman[i].s; *s; s++) t[k++] = *s;
    v_str(out, t, k);
}
FN(g_arabic)
{
    static const char L[] = "IVXLCDM";
    static const short V[] = { 1, 5, 10, 50, 100, 500, 1000 };
    int s = 0, last = 0, i = 0, len, neg = 0;
    (void)n;
    STR(0);
    for (len = a[0].len; len && a[0].s[len - 1] == ' '; len--) ;
    while (i < len && a[0].s[i] == ' ') i++;
    if (i < len && a[0].s[i] == '-') { neg = 1; i++; }
    if (len - i > 255) ERR(E_VALUE);
    for (int k = len - 1; k >= i; k--) {        /* from the end: a smaller one before a larger is taken off */
        const char *p = a[0].s[k] ? strchr(L, a[0].s[k] & 0xDF) : 0;
        if (!p) ERR(E_VALUE);
        int v = V[p - L];
        s += v < last ? -v : v;
        if (v > last) last = v;
    }
    v_int(out, neg ? -s : s);
}

/* ================================================================ units: how many of its kind's first one is */
enum { U_MASS, U_LONG, U_TIME, U_PRESS, U_FORCE, U_WORK, U_POWER, U_VOL, U_AREA, U_SPEED, U_INFO, U_TEMP };
#define PRE 1                           /* k, m, c and so on may stand before it */
static const struct unit { u64 m; char s[5]; u8 kind, pre; signed char e; } unit[] = {       /* m x 10^e */
    { 1, "g", U_MASS, PRE, 0 }, { 45359237, "lbm", U_MASS, 0, -5 }, { 28349523125, "ozm", U_MASS, 0, -9 }, { 635029318, "ston", U_MASS, 0, -5 },
    { 90718474, "ton", U_MASS, 0, -2 }, { 6479891, "grai", U_MASS, 0, -8 },
    { 1, "m", U_LONG, PRE, 0 }, { 1609344, "mi", U_LONG, 0, -3 }, { 1852, "Nmi", U_LONG, 0, 0 }, { 254, "in", U_LONG, 0, -4 },
    { 3048, "ft", U_LONG, 0, -4 }, { 9144, "yd", U_LONG, 0, -4 }, { 1, "ang", U_LONG, PRE, -10 }, { 94607304725808, "ly", U_LONG, PRE, 2 },
    { 1, "sec", U_TIME, PRE, 0 }, { 1, "s", U_TIME, PRE, 0 }, { 60, "mn", U_TIME, 0, 0 }, { 60, "min", U_TIME, 0, 0 }, { 3600, "hr", U_TIME, 0, 0 },
    { 86400, "day", U_TIME, 0, 0 }, { 86400, "d", U_TIME, 0, 0 }, { 31557600, "yr", U_TIME, 0, 0 },
    { 1, "Pa", U_PRESS, PRE, 0 }, { 1, "p", U_PRESS, PRE, 0 }, { 101325, "atm", U_PRESS, PRE, 0 }, { 101325, "at", U_PRESS, PRE, 0 },
    { 133322, "mmHg", U_PRESS, PRE, -3 }, { 6894757293168361, "psi", U_PRESS, 0, -12 },
    { 1, "N", U_FORCE, PRE, 0 }, { 1, "dyn", U_FORCE, PRE, -5 }, { 1, "dy", U_FORCE, PRE, -5 }, { 44482216152605, "lbf", U_FORCE, 0, -13 },
    { 1, "J", U_WORK, PRE, 0 }, { 41868, "cal", U_WORK, PRE, -4 }, { 4184, "c", U_WORK, PRE, -3 }, { 1602176634, "eV", U_WORK, PRE, -28 },
    { 3600, "Wh", U_WORK, PRE, 0 }, { 3600, "wh", U_WORK, PRE, 0 }, { 105505585262, "BTU", U_WORK, 0, -8 }, { 2684519537696, "HPh", U_WORK, 0, -6 },
    { 1, "W", U_POWER, PRE, 0 }, { 1, "w", U_POWER, PRE, 0 }, { 74569987158227, "HP", U_POWER, 0, -11 }, { 73549875, "PS", U_POWER, 0, -5 },
    { 1, "l", U_VOL, PRE, 0 }, { 1, "L", U_VOL, PRE, 0 }, { 1, "lt", U_VOL, PRE, 0 }, { 1000, "m3", U_VOL, 0, 0 },
    { 492892159375, "tsp", U_VOL, 0, -14 }, { 1478676478125, "tbs", U_VOL, 0, -14 }, { 295735295625, "oz", U_VOL, 0, -13 },
    { 2365882365, "cup", U_VOL, 0, -10 }, { 473176473, "pt", U_VOL, 0, -9 }, { 946352946, "qt", U_VOL, 0, -9 }, { 3785411784, "gal", U_VOL, 0, -9 },
    { 1, "m2", U_AREA, 0, 0 }, { 10000, "ha", U_AREA, 0, 0 }, { 100, "ar", U_AREA, PRE, 0 }, { 9290304, "ft2", U_AREA, 0, -8 },
    { 64516, "in2", U_AREA, 0, -8 }, { 2589988110336, "mi2", U_AREA, 0, -6 },
    { 3600, "m/s", U_SPEED, PRE, 0 }, { 1, "m/h", U_SPEED, PRE, 0 }, { 1609344, "mph", U_SPEED, 0, -3 }, { 1852, "kn", U_SPEED, 0, 0 },
    { 1, "bit", U_INFO, PRE, 0 }, { 8, "byte", U_INFO, PRE, 0 },
    { 0, "C", U_TEMP, 0, 0 }, { 1, "F", U_TEMP, 0, 0 }, { 2, "K", U_TEMP, 0, 0 }, { 0, "cel", U_TEMP, 0, 0 }, { 1, "fah", U_TEMP, 0, 0 }, { 2, "kel", U_TEMP, 0, 0 },
};
/* the unit a text names, its prefix's power of ten in *p; 0: none */
static const struct unit *unit_of(const char *s, int n, int *p)
{
    static const char L[] = "YZEPTGMkhedcmunpfa";
    static const signed char P[] = { 24, 21, 18, 15, 12, 9, 6, 3, 2, 1, -1, -2, -3, -6, -9, -12, -15, -18 };
    if (n == 5 && !memcmp(s, "stone", 5)) n = 4;
    else if (n == 5 && !memcmp(s, "grain", 5)) n = 4;
    for (int pre = 0; pre < 2; pre++) {
        if (pre) {
            const char *q = n > 1 && *s ? strchr(L, *s) : 0;
            if (!q) return 0;
            *p = P[q - L];
            s++;
            n--;
            if (*q == 'd' && n > 1 && *s == 'a' && s[1] != 'n' && s[1] != 't') { *p = 1; s++; n--; }
        } else *p = 0;
        for (int i = 0; i < (int)(sizeof unit / sizeof *unit); i++)
            if ((!pre || unit[i].pre) && n < 5 && !memcmp(s, unit[i].s, (size_t)n) && !unit[i].s[n]) return &unit[i];
    }
    return 0;
}
FN(g_convert)
{
    int p, q;
    (void)n;
    NUM(0); STR(1); STR(2);
    const struct unit *u = unit_of(a[1].s, a[1].len, &p), *v = unit_of(a[2].s, a[2].len, &q);
    if (!u || !v || u->kind != v->kind) ERR(E_NA);
    if (u == v && p == q) GIVE(D(0));
    V d = D(0), t0 = K(27315, -2), nine = K(18, -1);
    if (u->kind == U_TEMP) {            /* by way of degrees Celsius */
        d = u->m == 1 ? dv(su(d, N(32)), nine) : u->m == 2 ? su(d, t0) : d;
        GIVE(v->m == 1 ? ad(mu(d, nine), N(32)) : v->m == 2 ? ad(d, t0) : d);
    }
    struct dec f = { u->m, (short)(u->e + p), 0, 0 }, g = { v->m, (short)(v->e + q), 0, 0 };
    GIVE(dv(mu(d, &f), &g));
}
