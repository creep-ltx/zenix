/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-calc's numbers and expressions (calcnum.h). */
#include "calcnum.h"

const char *const calc_why[] = { "", "Not a complete expression", "Cannot divide by zero", "Too large",
                                  "Not defined for that number", "", "Too many brackets" };

static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

/* ================================================================ decimals (display/lib/zdec.c) */
static int ddiv(struct dec *a, struct dec b) { return dec_div(a, &b); }
static int dint_of(struct dec d, cs64 *v)         /* a whole number that fits -> 1 */
{
    dec_strip(&d);
    if (d.e < 0 || d.e + dec_ndig(d.m) > 18) return 0;
    cu64 m = d.m;
    for (int i = 0; i < d.e; i++) m *= 10;
    *v = d.neg ? -(cs64)m : (cs64)m;
    return 1;
}
static int dpow(struct dec *a, struct dec b)
{
    cs64 n;
    if (!dint_of(b, &n)) return CE_DOMAIN;          /* whole powers only */
    if (n < -9999 || n > 9999) return CE_RANGE;
    return dec_powi(a, (int)n);
}
void dec_format(const struct dec *d, char *o) { dec_text(d, 16, '.', o); }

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
    V v = { { 0, 0, 0, 0 }, 0 };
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
    char t[256];                        /* (a decimal comma, as Swedish keyboards type, read as a point) */
    int n = 0, e, dot = 0, i;
    for (i = 0; p[i] && n < (int)sizeof t - 1; i++) {
        char c = p[i];
        if (c == ',') c = '.';
        if (c == '.' && dot++) break;
        t[n++] = c;
    }
    struct dec d;
    n = dec_parse(t, n, '.', &d, &e);
    if (!n) { err = CE_SYNTAX; return v; }
    p += n;
    if (e) err = err ? err : e;
    v.d = d;
    return v;
}
static void ierr(int e) { if (e && !err) err = e; }
static V unary(void);
static V primary(void)
{
    V v = { { 0, 0, 0, 0 }, 0 };
    sp();
    if (sym("(")) {
        v = expr();
        if (!sym(")") && !err) { sp(); if (*p) err = CE_SYNTAX; }   /* (a missing last ")" is forgiven) */
    } else if (!M->prog && (word("sqrt") || sym("\xe2\x88\x9a"))) {
        v = unary();
        ierr(dec_sqrt(&v.d));
    } else if (!M->prog && (word("pi"))) {
        v.d = dec_pi;
    } else
        v = number();
    for (;;) {                          /* postfix: percent (standard), the square sign */
        sp();
        if (!M->prog && *p == '%') { p++; struct dec h = dec_of(100); ierr(ddiv(&v.d, h)); }
        else if (!M->prog && (unsigned char)p[0] == 0xC2 && (unsigned char)p[1] == 0xB2) { p += 2; struct dec x = v.d; ierr(dec_mul(&v.d, &x)); }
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
/* Every way the parser calls itself goes through unary (a bracket: primary -> expr -> ... -> unary; a sign: unary ->
 * unary; a power's right side), so the depth is counted here: CALC_DEPTH levels and no more, whatever is typed or
 * pasted ("Too many brackets"); the signs in front of a value are a loop (CALC_SIGNS of them), not a level each. A level costs up to 1 KB of the program's 16 KB stack on the 68k (audit 2026-12-24,
 * desktop-04: forty "(" wrote past the stack's end; tools/stack-check.py holds the sum now). */
static int depth;
static V unary(void)
{
    V v = { { 0, 0, 0, 0 }, 0 };
    unsigned char ops[CALC_SIGNS];      /* the signs in front, applied from the last to the first: 1 minus, 2 not */
    int nops = 0;
    for (;;) {                          /* (a loop: a sign is no level of the stack) */
        sp();
        int op = (sym("-") || sym("\xe2\x88\x92")) ? 1 : sym("+") ? 0 : (M->prog && (sym("~") || word("not"))) ? 2 : -1;
        if (op < 0) break;
        if (!op) continue;
        if (nops == CALC_SIGNS) { if (!err) err = CE_DEPTH; return v; }
        ops[nops++] = (unsigned char)op;
    }
    if (depth >= CALC_DEPTH) {
        if (!err) err = CE_DEPTH;
        return v;
    }
    depth++;
    v = power();
    depth--;
    while (nops--) {
        if (ops[nops] == 2) v.i = int_cut(~v.i, M);
        else if (M->prog) v.i = int_cut(0 - v.i, M);
        else if (v.d.m) v.d.neg ^= 1;
    }
    return v;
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
        } else if (op == 1) ierr(dec_mul(&v.d, &b.d));
        else if (op == 2) ierr(ddiv(&v.d, b.d));
        else {                          /* a mod b = a - b * floor(a / b) for whole numbers */
            cs64 x, y;
            if (!dint_of(v.d, &x) || !dint_of(b.d, &y)) err = CE_DOMAIN;
            else if (!y) err = CE_DIV0;
            else { cs64 r = x % y; if (r && ((r < 0) != (y < 0))) r += y; v.d.m = (cu64)(r < 0 ? -r : r); v.d.e = 0; v.d.neg = r < 0; dec_strip(&v.d); }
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
        else ierr(op == 2 ? dec_sub(&v.d, &b.d) : dec_add(&v.d, &b.d));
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
    depth = 0;
    sp();
    if (!*p) return CE_EMPTY;
    V v = expr();
    sp();
    if (!err && *p) err = CE_SYNTAX;
    if (!err) *out = v;
    return err;
}
