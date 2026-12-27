/* SPDX-License-Identifier: GPL-2.0-only */
/* Exact decimal numbers (zdec.h): the arithmetic. What a 68030 does well is used: 32 x 32 bit products and divisions
 * by numbers of 16 bits (10^4 at a time); the common sums and products of a sheet (whole numbers and money, both
 * mantissas in 32 bits) take the short ways. */
#include "zdec.h"

typedef unsigned long long u64;
typedef unsigned int u32;
#define COLD __attribute__((cold))      /* small, not fast (the file is built -O2 for the sums and products) */

/* 32 x 32 -> 64 bits: four 16-bit products (a 68060 has no 64-bit mulu.l, the compiler would call its library) */
static inline u64 m32(u32 a, u32 b)
{
    u32 a1 = a >> 16, b1 = b >> 16, a0 = (unsigned short)a, b0 = (unsigned short)b;
    if (!(a1 | b1)) return a0 * b0;
    u32 lo = a0 * b0, x = a1 * b0, y = a0 * b1, mid = (lo >> 16) + (unsigned short)x + (unsigned short)y;
    return (u64)(a1 * b1 + (x >> 16) + (y >> 16) + (mid >> 16)) << 32 | (mid << 16 | (unsigned short)lo);
}

static const u64 P10[20] = {
    1ULL, 10ULL, 100ULL, 1000ULL, 10000ULL, 100000ULL, 1000000ULL, 10000000ULL, 100000000ULL, 1000000000ULL,
    10000000000ULL, 100000000000ULL, 1000000000000ULL, 10000000000000ULL, 100000000000000ULL, 1000000000000000ULL,
    10000000000000000ULL, 100000000000000000ULL, 1000000000000000000ULL, 10000000000000000000ULL,
};
#define E18 1000000000000000000ULL
const u32 dec_p10s[4] = { 1, 10, 100, 1000 };

int dec_ndig(u64 m)
{
    if (!m) return 1;
    int n = (64 - __builtin_clzll(m)) * 1233 >> 12;     /* (log10(2) * bits: this or one more) */
    return n + (m >= P10[n]);
}
/* v (limbs, the highest first) divided by d < 65536 -> the rest */
static __attribute__((noinline)) u32 divs(u32 *v, int n, u32 d)
{
    u32 r = 0;
    for (int i = 0; i < n; i++) {
        if (!r && !v[i]) continue;
        u32 a = r << 16 | v[i] >> 16, q1 = a / d;
        r = a - q1 * d;
        a = r << 16 | (v[i] & 0xFFFF);
        u32 q0 = a / d;
        r = a - q0 * d;
        v[i] = q1 << 16 | q0;
    }
    return r;
}
static __attribute__((noinline)) u32 div64(u64 *m, u32 d)         /* *m divided by d < 65536 -> the rest */
{
    u32 v[2] = { (u32)(*m >> 32), (u32)*m };
    if (!v[0]) { u32 q = v[1] / d, r = v[1] - q * d; *m = q; return r; }
    u32 r = divs(v, 2, d);
    *m = (u64)v[0] << 32 | v[1];
    return r;
}
static u64 mul3264(u64 m, u32 k)        /* (the product fits 64 bits) */
{
    u32 hi = (u32)(m >> 32);
    u64 p = m32((u32)m, k);
    return hi ? p + ((u64)(hi * k) << 32) : p;
}
static __attribute__((noinline)) u64 up10(u64 m, int k)           /* m * 10^k (it fits) */
{
    for (; k >= 9; k -= 9) m = mul3264(m, 1000000000u);
    return k ? mul3264(m, (u32)P10[k]) : m;
}
/* m divided by 10^k (k >= 1), rounded: half 1 half up, 0 cut; *lost 1 when anything was cut */
static __attribute__((noinline)) u64 down10(u64 m, int k, int half, int *lost)
{
    int l = 0;
    if (k > 19) { if (lost) *lost = m != 0; return 0; }
    for (; k > 4; k -= 4) l |= div64(&m, 10000) != 0;
    u32 d = (u32)P10[k], r = div64(&m, d);
    if (half && r * 2 >= d) m++;        /* (what was cut before cannot reach the half: d is even) */
    if (lost) *lost = l || r;
    return m;
}
static int norm(struct dec *d)
{
    if (d->m >= E18) {
        u32 r = div64(&d->m, 10);       /* (only after an add or a rounding up: one digit) */
        if (r >= 5) d->m++;
        d->e++;
    }
    if (!d->m) { d->e = 0; d->neg = 0; return DEC_OK; }
    if ((u32)(d->m >> 32) >> 16 && !((u32)d->m & 1)) dec_strip(d);      /* (long mantissas kept short: the short ways next time) */
    if (d->e > DEC_EMAX - 18 || d->e < -DEC_EMAX) {
        int t = d->e + dec_ndig(d->m);
        if (t > DEC_EMAX) return DEC_RANGE;
        if (t < -DEC_EMAX) { d->m = 0; d->e = 0; d->neg = 0; }
    }
    return DEC_OK;
}
COLD void dec_strip(struct dec *d)
{
    if (!d->m) { d->e = 0; d->neg = 0; return; }
    while (!(d->m & 15)) {              /* (10^4 divides only what 16 does) */
        u64 q = d->m;
        if (div64(&q, 10000)) break;
        d->m = q;
        d->e += 4;
    }
    while (!(d->m & 1)) {
        u64 q = d->m;
        if (div64(&q, 10)) break;
        d->m = q;
        d->e++;
    }
}
void dec_seti(struct dec *d, int v)
{
    d->neg = v < 0;
    d->m = v < 0 ? 0u - (u32)v : (u32)v;
    d->e = 0;
}
struct dec dec_of(int v) { struct dec d; d.t = 0; dec_seti(&d, v); return d; }

static __attribute__((noinline)) int add(struct dec *a, const struct dec *b, int bneg)
{
    if (!b->m) return DEC_OK;
    if (!a->m) { a->m = b->m; a->e = b->e; a->neg = (unsigned char)bneg; return DEC_OK; }
    u64 am = a->m, bm = b->m;
    int e = a->e, k = a->e - b->e;
    if (k) {
        u64 *hi = k > 0 ? &am : &bm, *lo = k > 0 ? &bm : &am;   /* the larger exponent's, the smaller's */
        int s = k > 0 ? k : -k, he = k > 0 ? a->e : b->e, room;
        u64 p;
        if (s <= 9 && !(*hi >> 32) && (p = m32((u32)*hi, (u32)P10[s])) < E18) { *hi = p; e = he - s; }      /* (money and whole numbers) */
        else if (s <= (room = 18 - dec_ndig(*hi))) { *hi = up10(*hi, s); e = he - s; }
        else {
            *hi = up10(*hi, room);
            *lo = down10(*lo, s - room, 1, 0);
            e = he - room;
        }
    }
    if (a->neg == bneg) am += bm;
    else if (am >= bm) am -= bm;
    else { am = bm - am; a->neg = (unsigned char)bneg; }
    a->m = am;
    a->e = (short)e;
    return norm(a);
}
/* a sum's usual step: the same sign, places that differ little, everything short; else the whole of it */
int dec_add(struct dec *a, const struct dec *b)
{
    int k = b->e - a->e;
    if ((unsigned)k < 5 && a->neg == b->neg && !(u32)(b->m >> 32) && (u32)(a->m >> 32) < 0x00100000u && a->m) {
        u32 v = (u32)b->m;
        if (!k) { a->m += v; return DEC_OK; }
        if (v < 0x10000u) { a->m += v * (u32)P10[k]; return DEC_OK; }
    }
    return add(a, b, b->neg);
}
int dec_sub(struct dec *a, const struct dec *b) { return add(a, b, !b->neg); }

int dec_mul(struct dec *a, const struct dec *b)
{
    u32 a1 = (u32)(a->m >> 32), a0 = (u32)a->m, b1 = (u32)(b->m >> 32), b0 = (u32)b->m;
    int e = a->e + b->e;
    a->neg ^= b->neg;
    u64 lo = m32(a0, b0);
    if (!(a1 | b1) && lo < E18)
        a->m = lo;
    else {
        u64 x = m32(a1, b0), y = m32(a0, b1), hi = m32(a1, b1);
        u64 mid = (lo >> 32) + (u32)x + (u32)y;
        hi += (x >> 32) + (y >> 32) + (mid >> 32);
        u32 v[4] = { (u32)(hi >> 32), (u32)hi, (u32)mid, (u32)lo };
        /* cut by 10^4 while above 10^22 (at least 5 digits too many), the last cut rounded: once */
        static const u32 E22hi = 542;   /* 10^22 >> 64 */
        static const u64 E22lo = 1864712049423024128ULL;
        for (;;) {
            u64 l = (u64)v[2] << 32 | v[3];
            if (!v[0] && (v[1] < E22hi || (v[1] == E22hi && l < E22lo))) break;
            divs(v, 4, 10000);
            e += 4;
        }
        int k = 0;
        u64 l = (u64)v[2] << 32 | v[3];
        if (v[1] || l >= E18) {         /* how many of 1-4 digits still too many */
            if (!v[1]) k = l >= P10[19] ? 2 : 1;
            else {                      /* 2^64 (1.8 x 10^19) and up: 20-22 digits */
                static const u32 h20 = 5, h21 = 54;     /* 10^20, 10^21 >> 64 */
                static const u64 l20 = 7766279631452241920ULL, l21 = 3875820019684212736ULL;
                k = v[1] > h21 || (v[1] == h21 && l >= l21) ? 4 : v[1] > h20 || (v[1] == h20 && l >= l20) ? 3 : 2;
            }
            u32 d = (u32)P10[k], r = divs(v, 4, d);
            l = (u64)v[2] << 32 | v[3];
            if (r * 2 >= d) l++;
            e += k;
        }
        a->m = l;
    }
    if (e < -30000) { a->m = 0; e = 0; }
    a->e = (short)(e > 30000 ? 30000 : e);
    return norm(a);
}
int dec_div(struct dec *a, const struct dec *b0)
{
    if (!b0->m) return DEC_DIV0;
    if (!a->m) return DEC_OK;
    u64 r = a->m, b = b0->m, q = 0;
    int s = dec_ndig(r) - dec_ndig(b), e = a->e - b0->e, nq = 0;
    if (s > 0) b = up10(b, s);
    else if (s < 0) r = up10(r, -s);
    if (r < b) { r = (r << 3) + (r << 1); s--; }        /* now b <= r < 10 b: the first digit is not 0 */
    u64 b2 = b << 1, b4 = b << 2, b8 = b << 3;
    for (;;) {
        u32 d = 0;
        if (r >= b8) { r -= b8; d = 8; }
        else if (r >= b4) { r -= b4; d = 4; }
        if (r >= b2) { r -= b2; d += 2; }
        if (r >= b) { r -= b; d++; }
        q = (q << 3) + (q << 1) + d;
        nq++;
        if (!r || nq == 18) break;
        r = (r << 3) + (r << 1);
    }
    if (r && r + r >= b) q++;
    e += s - (nq - 1);
    a->m = q;
    a->neg ^= b0->neg;
    if (e < -30000) { a->m = 0; e = 0; }
    a->e = (short)(e > 30000 ? 30000 : e);
    return norm(a);
}
int dec_cmp(const struct dec *a, const struct dec *b)
{
    if (!a->m || !b->m) return a->m ? (a->neg ? -1 : 1) : b->m ? (b->neg ? 1 : -1) : 0;
    if (a->neg != b->neg) return a->neg ? -1 : 1;
    int s = a->neg ? -1 : 1;
    if (a->e != b->e) {
        int x = dec_ndig(a->m) + a->e, y = dec_ndig(b->m) + b->e;
        if (x != y) return x > y ? s : -s;
        u64 am = a->m, bm = b->m;       /* the same size: the one with the larger exponent has room to go up */
        if (a->e > b->e) am = up10(am, a->e - b->e);
        else bm = up10(bm, b->e - a->e);
        return am > bm ? s : am < bm ? -s : 0;
    }
    return a->m > b->m ? s : a->m < b->m ? -s : 0;
}
COLD int dec_round(struct dec *d, int places, int mode)
{
    if (places > 20000) places = 20000;
    if (places < -20000) places = -20000;
    int k = -d->e - places, lost = 0;
    if (k <= 0 || !d->m) return DEC_OK;
    int half = mode == 0, away = mode == 2 || (mode == 3 && d->neg) || (mode == 4 && !d->neg);
    d->m = down10(d->m, k, half, &lost);
    if (away && lost) d->m++;
    d->e = (short)-places;
    return norm(d);
}
int dec_toint(const struct dec *d0, int *v)
{
    struct dec d = *d0;
    if (d.e < 0) {
        dec_strip(&d);
        if (d.e < 0) return 0;
    }
    if (d.e > 9 || dec_ndig(d.m) + d.e > 10) return 0;
    u64 m = up10(d.m, d.e);
    if (m > 2147483647ULL) return 0;
    *v = d.neg ? -(int)m : (int)m;
    return 1;
}
COLD int dec_trunc(const struct dec *d0)
{
    struct dec d = *d0;
    int v;
    dec_round(&d, 0, 1);
    if (dec_toint(&d, &v)) return v;
    return d.neg ? -2147483647 : 2147483647;
}
COLD int dec_powi(struct dec *a, int n)
{
    struct dec r = dec_of(1), x = *a;
    int neg = n < 0, e = DEC_OK;
    u32 k = neg ? 0u - (u32)n : (u32)n;
    while (k && !e) {
        if (k & 1) e = dec_mul(&r, &x);
        k >>= 1;
        if (k && !e) e = dec_mul(&x, &x);
    }
    if (e && (!neg || e != DEC_RANGE)) return e;
    if (e) { r = dec_of(0); e = DEC_OK; }       /* (1 through more than can be written) */
    else if (neg) {
        if (!r.m && a->m) return DEC_RANGE;
        struct dec one = dec_of(1);
        e = dec_div(&one, &r);
        r = one;
    }
    r.t = a->t;
    *a = r;
    return e;
}
COLD int dec_parse(const char *s, int n, char point, struct dec *d, int *err)
{
    int i = 0, any = 0, frac = 0, e = 0, rnd = -1;
    u32 v = 0;
    for (int k = 0; i < n; i++) {       /* the first nine digits in 32 bits: most numbers end there */
        char c = s[i];
        if (c == point && !frac) { frac = 1; continue; }
        if (c < '0' || c > '9' || k == 9) break;
        v = v * 10 + (u32)(c - '0');
        any = 1;
        k++;
        if (frac) e--;
    }
    u64 m = v;
    for (; i < n; i++) {
        char c = s[i];
        if (c == point && !frac) { frac = 1; continue; }
        if (c < '0' || c > '9') break;
        if (m < P10[17]) { m = (m << 3) + (m << 1) + (u32)(c - '0'); if (frac) e--; }
        else {
            if (rnd < 0) rnd = c >= '5';        /* the 19th digit rounds */
            if (!frac && e < 100000) e++;
        }
    }
    *err = DEC_OK;
    if (!any) return 0;
    if (i + 1 < n && (s[i] == 'e' || s[i] == 'E')) {
        int j = i + 1, neg = 0, x = 0;
        if (s[j] == '-' || s[j] == '+') neg = s[j++] == '-';
        if (j < n && s[j] >= '0' && s[j] <= '9') {
            for (; j < n && s[j] >= '0' && s[j] <= '9'; j++) if (x < 100000) x = x * 10 + (s[j] - '0');
            e += neg ? -x : x;
            i = j;
        }
    }
    d->m = m + (rnd == 1);
    d->neg = 0;
    d->e = (short)(e > 30000 ? 30000 : e < -30000 ? -30000 : e);
    *err = norm(d);
    return i;
}
COLD int dec_text(const struct dec *d0, int digits, char point, char *o)
{
    struct dec d = *d0;
    int k = 0, n = 0;
    char ds[24];
    if (d.m) {
        int over = dec_ndig(d.m) - digits;
        if (over > 0) { d.m = down10(d.m, over, 1, 0); d.e = (short)(d.e + over); }
        dec_strip(&d);
    }
    if (!d.m) { o[0] = '0'; o[1] = 0; return 1; }
    for (u64 m = d.m; m;) {             /* (the last digit first) */
        u32 r = div64(&m, 10000);
        for (int i = 0; i < 4 && (m || r); i++) { ds[n++] = (char)('0' + r % 10); r /= 10; }
    }
    int X = n - 1 + d.e;                /* the first digit's power of ten */
    if (d.neg) o[k++] = '-';
    if (X >= digits || X < -7) {        /* d.ddd E X */
        o[k++] = ds[n - 1];
        if (n > 1) { o[k++] = point; for (int i = n - 2; i >= 0; i--) o[k++] = ds[i]; }
        o[k++] = 'E';
        if (X < 0) { o[k++] = '-'; X = -X; }
        char xs[8];
        int xn = 0;
        do { xs[xn++] = (char)('0' + X % 10); X /= 10; } while (X);
        while (xn) o[k++] = xs[--xn];
    } else if (X < 0) {
        o[k++] = '0'; o[k++] = point;
        for (int i = -1; i > X; i--) o[k++] = '0';
        for (int i = n - 1; i >= 0; i--) o[k++] = ds[i];
    } else {
        for (int i = 0; i <= X; i++) o[k++] = i < n ? ds[n - 1 - i] : '0';
        if (n > X + 1) { o[k++] = point; for (int i = n - 2 - X; i >= 0; i--) o[k++] = ds[i]; }
    }
    o[k] = 0;
    return k;
}
