/* SPDX-License-Identifier: GPL-2.0-only */
/* Exact decimal numbers (DESIGN D127 4.2, docs/d127-office.md; first zenith-calc's, D71 4.1): up to 18 digits and a
 * power of ten, so 0.1 + 0.2 is 0.3. No FPU, no library, no division of 64 bits by 64 (the 68k's software one is
 * slow): zenith-calc's and the office programs' one number type. Results are rounded half away from zero, once.
 * zdec.c is the arithmetic; zdecfn.c the functions that are not exact (roots, logarithms, powers, the trigonometric
 * ones), about 17 correct digits. Built on the PC too (tools/office-host-test.sh, tools/ztools-host-test.sh). */
#pragma once

struct dec {                            /* (-1)^neg * m * 10^e, m < 10^18; 0 is m 0, e 0, neg 0 */
    unsigned long long m;
    short e;
    unsigned char neg;
    unsigned char t;                    /* free for the user (the formula engine: the value's type) */
};
enum { DEC_OK, DEC_DIV0 = 2, DEC_RANGE, DEC_DOMAIN };   /* (calcnum.h's CE_*: the same numbers) */
#define DEC_DIGITS 18
#define DEC_EMAX 9999                   /* past 10^EMAX: DEC_RANGE; below 10^-EMAX: 0 */

/* a = a op b -> DEC_* (a unchanged in meaning when not DEC_OK; t is kept) */
int dec_add(struct dec *a, const struct dec *b);
/* dec_add's usual step without the call, for a sum's loop: the same sign, places that differ by 0-3, everything short */
extern const unsigned dec_p10s[4];
static inline __attribute__((always_inline)) int dec_add_in(struct dec *a, const struct dec *b)
{
    int k = b->e - a->e;
    if (!a->m) { a->m = b->m; a->e = b->e; a->neg = b->neg; return DEC_OK; }     /* (the first of them) */
    if ((unsigned)k < 4 && a->neg == b->neg) {
        unsigned hi = (unsigned)(a->m >> 32), v = (unsigned)b->m;
        if (!(unsigned)(b->m >> 32) && hi < 0x00100000u) {
            if (!k) { a->m += v; return DEC_OK; }
            if (v < 0x10000u) { a->m += v * dec_p10s[k]; return DEC_OK; }
        }
    }
    return dec_add(a, b);
}
int dec_sub(struct dec *a, const struct dec *b);
int dec_mul(struct dec *a, const struct dec *b);
int dec_div(struct dec *a, const struct dec *b);
int dec_cmp(const struct dec *a, const struct dec *b);  /* -1, 0, 1 */
struct dec dec_of(int v);
void dec_seti(struct dec *d, int v);
void dec_strip(struct dec *d);          /* the zeros at the end of m gone (e up) */
int dec_ndig(unsigned long long m);     /* its digits (0 has 1) */
/* rounded to `places` digits after the point (negative: before it); mode 0 half away from zero, 1 toward zero,
 * 2 away from zero, 3 down (toward minus infinity), 4 up */
int dec_round(struct dec *d, int places, int mode);
int dec_toint(const struct dec *d, int *v);     /* a whole number that fits an int -> 1 */
int dec_trunc(const struct dec *d);     /* its whole part, clamped to an int */
int dec_powi(struct dec *a, int n);     /* a to a whole power */
/* a number at s (at most n bytes): digits, one `point`, E notation (no sign, no spaces) -> the bytes taken (0: none);
 * *err DEC_RANGE when it is too large */
int dec_parse(const char *s, int n, char point, struct dec *d, int *err);
/* as text: at most `digits` (1-18) significant digits, then E notation from 10^digits up or below 10^-7; into o (40
 * bytes) -> its length */
int dec_text(const struct dec *d, int digits, char point, char *o);

/* zdecfn.c */
int dec_sqrt(struct dec *a);
int dec_exp(struct dec *a);
int dec_ln(struct dec *a);
int dec_pow(struct dec *a, const struct dec *b);        /* any power (a < 0: whole powers only) */
int dec_sin(struct dec *a);
int dec_cos(struct dec *a);
int dec_tan(struct dec *a);
int dec_atan(struct dec *a);
extern const struct dec dec_pi, dec_ln10;
