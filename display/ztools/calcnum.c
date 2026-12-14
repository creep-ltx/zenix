/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-calc's numbers and expressions (calcnum.h). */
#include "calcnum.h"

#define E18 1000000000000000000ULL
#define E17 100000000000000000ULL
#define E9 1000000000ULL
#define EMAX 9999                       /* past 10^EMAX: "too large" */

const char *const calc_why[] = { "", "Not a complete expression", "Cannot divide by zero", "Too large",
                                  "Not defined for that number", "" };

static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

/* ================================================================ decimals */
static cu64 p10(int k) { cu64 p = 1; while (k-- > 0) p *= 10; return p; }
static int ndig(cu64 m) { int n = 1; while (m >= 10) { m /= 10; n++; } return n; }
static int norm(struct dec *d)
{
    while (d->m >= E18) {               /* (only after an add: at most one digit) */
        cu64 r = d->m % 10;
        d->m /= 10;
        if (r >= 5) d->m++;
        d->e++;
    }
    if (!d->m) { d->e = 0; d->neg = 0; return CE_OK; }
    while (d->m % 10 == 0) { d->m /= 10; d->e++; }
    if (d->e + ndig(d->m) > EMAX) return CE_RANGE;
    if (d->e + ndig(d->m) < -EMAX) { d->m = 0; d->e = 0; d->neg = 0; }
    return CE_OK;
}
static struct dec dint(cu64 v) { struct dec d = { v, 0, 0 }; norm(&d); return d; }
static void up(struct dec *d)           /* the mantissa to 18 digits (the exponent down) */
{
    while (d->m && d->m < E17) { d->m *= 10; d->e--; }
}
static int dadd(struct dec *a, struct dec b, int sub)
{
    if (sub) b.neg ^= 1;
    if (!b.m) return CE_OK;
    if (!a->m) { *a = b; return CE_OK; }
    up(a);
    up(&b);
    struct dec *hi = a->e >= b.e ? a : &b, *lo = a->e >= b.e ? &b : a;
    int k = hi->e - lo->e;
    if (k > 18) { *a = *hi; return norm(a); }
    while (k-- > 0) {                   /* the smaller one rounded down to the larger's exponent */
        cu64 r = lo->m % 10;
        lo->m = lo->m / 10 + (r >= 5);
        lo->e++;
    }
    struct dec r;
    r.e = hi->e;
    if (a->neg == b.neg) { r.m = a->m + b.m; r.neg = a->neg; }
    else if (a->m >= b.m) { r.m = a->m - b.m; r.neg = a->neg; }
    else { r.m = b.m - a->m; r.neg = b.neg; }
    *a = r;
    return norm(a);
}
static int dmul(struct dec *a, struct dec b)
{
    cu64 a1 = a->m / E9, a0 = a->m % E9, b1 = b.m / E9, b0 = b.m % E9;
    cu64 mid = a1 * b0 + a0 * b1, lo = (mid % E9) * E9 + a0 * b0, hi = a1 * b1 + mid / E9 + lo / E18;
    lo %= E18;
    int e = a->e + b.e;
    cu64 m;
    if (!hi) m = lo;
    else {
        int k = ndig(hi);
        cu64 pk = p10(k), r = lo % pk;
        m = hi * p10(18 - k) + lo / pk;
        if (r * 2 >= pk) m++;
        e += k;
    }
    a->m = m;
    a->e = e;
    a->neg ^= b.neg;
    return norm(a);
}
static int ddiv(struct dec *a, struct dec b)
{
    if (!b.m) return CE_DIV0;
    if (!a->m) return CE_OK;
    cu64 r = a->m, q = r / b.m;
    int e = a->e - b.e;
    r %= b.m;
    while (q < E17 && r) {
        r *= 10;
        q = q * 10 + r / b.m;
        r %= b.m;
        e--;
    }
    if (r && (r >= (b.m - r)))          /* the next digit 5 or more: rounded up */
        q++;
    a->m = q;
    a->e = e;
    a->neg ^= b.neg;
    return norm(a);
}
static int dint_of(struct dec d, cs64 *v)         /* a whole number that fits -> 1 */
{
    if (d.e < 0 || d.e > 18) return 0;
    cu64 m = d.m;
    for (int i = 0; i < d.e; i++) { if (m > E18) return 0; m *= 10; }
    *v = d.neg ? -(cs64)m : (cs64)m;
    return 1;
}
static int dpow(struct dec *a, struct dec b)
{
    cs64 n;
    if (!dint_of(b, &n)) return CE_DOMAIN;          /* whole powers only */
    if (n < -9999 || n > 9999) return CE_RANGE;
    struct dec r = dint(1), x = *a;
    int neg = n < 0, e = CE_OK;
    cu64 k = (cu64)(neg ? -n : n);
    while (k && !e) {
        if (k & 1) e = dmul(&r, x);
        k >>= 1;
        if (k && !e) e = dmul(&x, x);
    }
    if (e) return e;
    if (neg) { struct dec one = dint(1); e = ddiv(&one, r); r = one; }
    *a = r;
    return e;
}
static int dsqrt(struct dec *a)
{
    if (a->neg && a->m) return CE_DOMAIN;
    if (!a->m) return CE_OK;
    struct dec x = *a, half = { 5, -1, 0 };
    int ex = a->e + ndig(a->m);         /* a first guess: 10^(digits/2) */
    x.m = 1;
    x.e = ex / 2;
    for (int i = 0; i < 80; i++) {
        struct dec q = *a, n;
        if (ddiv(&q, x)) return CE_RANGE;
        n = x;
        dadd(&n, q, 0);
        dmul(&n, half);
        if (n.m == x.m && n.e == x.e) break;
        x = n;
    }
    *a = x;
    return CE_OK;
}
void dec_format(const struct dec *d0, char *o)
{
    struct dec d = *d0;
    if (!d.m) { o[0] = '0'; o[1] = 0; return; }
    int nd = ndig(d.m);
    if (nd > 16) {                      /* 16 significant digits */
        cu64 pk = p10(nd - 16), r = d.m % pk;
        d.m = d.m / pk + (r * 2 >= pk);
        d.e += nd - 16;
        norm(&d);
        nd = ndig(d.m);
    }
    char ds[24];
    int n = 0;
    for (cu64 m = d.m; m; m /= 10) ds[n++] = (char)('0' + m % 10);
    int X = nd - 1 + d.e, k = 0;
    if (d.neg) o[k++] = '-';
    if (X >= 16 || X < -7) {            /* d.ddd E X */
        o[k++] = ds[n - 1];
        if (n > 1) { o[k++] = '.'; for (int i = n - 2; i >= 0; i--) o[k++] = ds[i]; }
        o[k++] = 'E';
        int x = X;
        if (x < 0) { o[k++] = '-'; x = -x; }
        char xs[8];
        int xn = 0;
        do { xs[xn++] = (char)('0' + x % 10); x /= 10; } while (x);
        while (xn) o[k++] = xs[--xn];
    } else if (X < 0) {
        o[k++] = '0'; o[k++] = '.';
        for (int i = -1; i > X; i--) o[k++] = '0';
        for (int i = n - 1; i >= 0; i--) o[k++] = ds[i];
    } else {
        for (int i = 0; i <= X; i++) o[k++] = i < n ? ds[n - 1 - i] : '0';
        if (n > X + 1) { o[k++] = '.'; for (int i = n - 2 - X; i >= 0; i--) o[k++] = ds[i]; }
    }
    o[k] = 0;
}

/* ================================================================ integers of the word */
cu64 int_cut(cu64 v, const struct calc_mode *m)
{
    if (m->bits >= 64) return v;
    cu64 mask = (1ULL << m->bits) - 1;
    v &= mask;
    if (m->sign && (v >> (m->bits - 1) & 1)) v |= ~mask;
    return v;
}
void int_format(cu64 v, const struct calc_mode *m, int b, char *o)
{
    int bits = m->bits >= 64 ? 64 : m->bits, k = 0;
    cu64 u = bits >= 64 ? v : v & ((1ULL << bits) - 1);
    if (b == 10 && m->sign) {
        cs64 s = (cs64)int_cut(v, m);
        if (s < 0) { o[k++] = '-'; u = (cu64)(-(s + 1)) + 1; }
        else u = (cu64)s;
    }
    char t[72];
    int n = 0;
    do { int d = (int)(u % (cu64)b); t[n++] = (char)(d < 10 ? '0' + d : 'A' + d - 10); u /= (cu64)b; } while (u);
    while (n) o[k++] = t[--n];
    o[k] = 0;
}

/* ================================================================ the parser */
static const char *p;
static const struct calc_mode *M;
static int err;
static void sp(void) { while (*p == ' ' || *p == '\t') p++; }
static int word(const char *w)          /* a word (a name, not part of a longer one) next -> 1, taken */
{
    sp();
    int n = slen(w);
    for (int i = 0; i < n; i++) if (lower((unsigned char)p[i]) != w[i]) return 0;
    int c = lower((unsigned char)p[n]);
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) return 0;
    p += n;
    return 1;
}
static int sym(const char *s)           /* a symbol next -> 1, taken (Latin-1 x and division sign as UTF-8 too) */
{
    sp();
    int n = slen(s);
    for (int i = 0; i < n; i++) if (p[i] != s[i]) return 0;
    p += n;
    return 1;
}
static int digit(int c, int base)
{
    c = lower(c);
    int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 99;
    return d < base ? d : -1;
}
typedef struct calc_val V;
static V expr(void);
static V number(void)
{
    V v = { { 0, 0, 0 }, 0 };
    sp();
    if (M->prog) {
        int base = M->base;
        if (p[0] == '0' && (lower(p[1]) == 'x' || lower(p[1]) == 'b' || lower(p[1]) == 'o') && digit(p[2], 16) >= 0) {
            base = lower(p[1]) == 'x' ? 16 : lower(p[1]) == 'b' ? 2 : 8;
            p += 2;
        }
        if (digit(*p, base) < 0) { err = CE_SYNTAX; return v; }
        cu64 x = 0;
        int d;
        while ((d = digit(*p, base)) >= 0) {
            cu64 n = x * (cu64)base + (cu64)d;
            if ((n - (cu64)d) / (cu64)base != x) err = err ? err : CE_RANGE;
            x = n;
            p++;
        }
        v.i = int_cut(x, M);
        return v;
    }
    int any = 0, frac = 0;
    struct dec d = { 0, 0, 0 };
    for (; (*p >= '0' && *p <= '9') || (*p == '.' && !frac) || *p == ','; p++) {
        if (*p == ',') { if (frac) break; frac = 1; continue; }    /* (a decimal comma, as Swedish keyboards type) */
        if (*p == '.') { frac = 1; continue; }
        any = 1;
        if (d.m < E17) { d.m = d.m * 10 + (cu64)(*p - '0'); if (frac) d.e--; }
        else if (!frac) d.e++;
    }
    if (!any) { err = CE_SYNTAX; return v; }
    if (lower(*p) == 'e' && (p[1] == '-' || p[1] == '+' || (p[1] >= '0' && p[1] <= '9'))) {
        p++;
        int s = *p == '-' ? -1 : 1, x = 0;
        if (*p == '-' || *p == '+') p++;
        if (!(*p >= '0' && *p <= '9')) { err = CE_SYNTAX; return v; }
        while (*p >= '0' && *p <= '9') { if (x < 100000) x = x * 10 + (*p - '0'); p++; }
        d.e += s * x;
    }
    int e = norm(&d);
    if (e) err = err ? err : e;
    v.d = d;
    return v;
}
static void ierr(int e) { if (e && !err) err = e; }
static V unary(void);
static V primary(void)
{
    V v = { { 0, 0, 0 }, 0 };
    sp();
    if (sym("(")) {
        v = expr();
        if (!sym(")") && !err) { sp(); if (*p) err = CE_SYNTAX; }   /* (a missing last ")" is forgiven) */
    } else if (!M->prog && (word("sqrt") || sym("\xe2\x88\x9a"))) {
        v = unary();
        ierr(dsqrt(&v.d));
    } else if (!M->prog && (word("pi"))) {
        v.d = (struct dec){ 3141592653589793238ULL, -18, 0 };
        norm(&v.d);
    } else
        v = number();
    for (;;) {                          /* postfix: percent (standard), the square sign */
        sp();
        if (!M->prog && *p == '%') { p++; struct dec h = dint(100); ierr(ddiv(&v.d, h)); }
        else if (!M->prog && (unsigned char)p[0] == 0xC2 && (unsigned char)p[1] == 0xB2) { p += 2; struct dec x = v.d; ierr(dmul(&v.d, x)); }
        else break;
    }
    return v;
}
static V power(void)
{
    V v = primary();
    if (!M->prog && sym("^")) {
        V b = unary();                  /* right to left: 2^3^2 = 2^9 */
        if (!err) ierr(dpow(&v.d, b.d));
    }
    return v;
}
static V unary(void)
{
    sp();
    if (sym("-") || sym("\xe2\x88\x92")) {
        V v = unary();
        if (M->prog) v.i = int_cut(0 - v.i, M);
        else if (v.d.m) v.d.neg ^= 1;
        return v;
    }
    if (sym("+")) return unary();
    if (M->prog && (sym("~") || word("not"))) { V v = unary(); v.i = int_cut(~v.i, M); return v; }
    return power();
}
static V term(void)
{
    V v = unary();
    for (;;) {
        int op = sym("*") ? 1 : sym("\xc3\x97") ? 1 : sym("/") ? 2 : sym("\xc3\xb7") ? 2 :
                 (M->prog && (sym("%") || word("mod"))) ? 3 : (!M->prog && word("mod")) ? 3 : 0;
        if (!op || err) return v;
        V b = unary();
        if (err) return v;
        if (M->prog) {
            if (op == 1) v.i = int_cut(v.i * b.i, M);
            else if (!int_cut(b.i, M)) err = CE_DIV0;
            else if (M->sign) {
                cs64 x = (cs64)int_cut(v.i, M), y = (cs64)int_cut(b.i, M);
                if (y == -1) v.i = int_cut(op == 2 ? 0 - (cu64)x : 0, M);
                else v.i = int_cut((cu64)(op == 2 ? x / y : x % y), M);
            } else {
                cu64 x = M->bits >= 64 ? v.i : v.i & ((1ULL << M->bits) - 1), y = M->bits >= 64 ? b.i : b.i & ((1ULL << M->bits) - 1);
                v.i = int_cut(op == 2 ? x / y : x % y, M);
            }
        } else if (op == 1) ierr(dmul(&v.d, b.d));
        else if (op == 2) ierr(ddiv(&v.d, b.d));
        else {                          /* a mod b = a - b * floor(a / b) for whole numbers */
            cs64 x, y;
            if (!dint_of(v.d, &x) || !dint_of(b.d, &y)) err = CE_DOMAIN;
            else if (!y) err = CE_DIV0;
            else { cs64 r = x % y; if (r && ((r < 0) != (y < 0))) r += y; v.d = dint((cu64)(r < 0 ? -r : r)); v.d.neg = r < 0; }
        }
    }
}
static V sum(void)
{
    V v = term();
    for (;;) {
        int op = sym("+") ? 1 : (sym("-") || sym("\xe2\x88\x92")) ? 2 : 0;
        if (!op || err) return v;
        V b = term();
        if (err) return v;
        if (M->prog) v.i = int_cut(op == 1 ? v.i + b.i : v.i - b.i, M);
        else ierr(dadd(&v.d, b.d, op == 2));
    }
}
static V shift(void)
{
    V v = sum();
    if (!M->prog) return v;
    for (;;) {
        int op = (sym("<<") || word("shl")) ? 1 : (sym(">>") || word("shr")) ? 2 : word("rol") ? 3 : word("ror") ? 4 : 0;
        if (!op || err) return v;
        V b = sum();
        int bits = M->bits >= 64 ? 64 : M->bits;
        cu64 mask = bits >= 64 ? ~0ULL : (1ULL << bits) - 1, x = v.i & mask;
        int n = (int)(b.i & 127);
        if (op <= 2 && n >= bits) { v.i = op == 2 && M->sign && ((cs64)int_cut(v.i, M) < 0) ? int_cut(~0ULL, M) : 0; continue; }
        if (op == 1) x = x << n;
        else if (op == 2) x = M->sign ? (cu64)((cs64)int_cut(v.i, M) >> n) : x >> n;
        else {
            n %= bits;
            if (n) x = op == 3 ? (x << n | x >> (bits - n)) : (x >> n | x << (bits - n));
        }
        v.i = int_cut(x & mask, M);
    }
}
static V band(void)
{
    V v = shift();
    while (M->prog && !err && (word("and") || (*p == '&' && sym("&")))) { V b = shift(); v.i = int_cut(v.i & b.i, M); }
    return v;
}
static V bxor(void)
{
    V v = band();
    while (M->prog && !err && (word("xor") || sym("^"))) { V b = band(); v.i = int_cut(v.i ^ b.i, M); }
    return v;
}
static V expr(void)
{
    V v = bxor();
    while (M->prog && !err && (word("or") || sym("|"))) { V b = bxor(); v.i = int_cut(v.i | b.i, M); }
    return v;
}
int calc_eval(const char *s, const struct calc_mode *m, struct calc_val *out)
{
    p = s;
    M = m;
    err = 0;
    sp();
    if (!*p) return CE_EMPTY;
    V v = expr();
    sp();
    if (!err && *p) err = CE_SYNTAX;
    if (!err) *out = v;
    return err;
}
