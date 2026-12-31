// SPDX-License-Identifier: GPL-2.0-only
/* bench's floating-point tests, compiled twice from this one source: BENCH_HARD with -m68881 (the FPU), and without
 * (the compiler's software arithmetic, what every other Zenix program uses). Both must give the PC's answer to the
 * last bit: with FPCR rounding to double, + - * / and the square root have only one right result (IEEE 754). Nothing
 * floating crosses this file's border (the two calling conventions differ, docs/d105-fpu.md 8.3). */
#include "bench.h"
#ifdef BENCH_HARD
#define F(x) fh_##x
#define T bench_hard_t
#define TN bench_hard_n
#define P "fpu."
#else
#define F(x) fs_##x
#define T bench_soft_t
#define TN bench_soft_n
#define P "soft."
#endif

static u32 F(bits)(double d)
{
    union { double d; bu64 u; } v;
    v.d = d;
    return (u32)(v.u >> 32) * 31 ^ (u32)v.u;
}
static double F(root)(double x)
{
#ifdef BENCH_HARD
    double r;
    __asm__("fsqrt.x %1,%0" : "=f"(r) : "f"(x));
    return r;
#else                                           /* 1 <= x < 2^52: one result bit a step, the last rounded */
    union { double d; bu64 u; } v;
    v.d = x;
    int e = (int)(v.u >> 52) - 1023;
    bu64 m = (v.u & 0xFFFFFFFFFFFFFull) | 1ull << 52, q = 0, r = 0;
    if (e & 1) m <<= 1;                         /* the root of m * 2^54 has 54 bits: 53 and the one to round by */
    for (int i = 53; i >= 0; i--) {
        u32 two = i >= 27 ? (u32)(m >> (2 * i - 54)) & 3 : 0;
        r = r << 2 | two;
        bu64 t = q << 2 | 1;
        q <<= 1;
        if (r >= t) { r -= t; q |= 1; }
    }
    q = (q + 1) >> 1;
    v.u = ((bu64)((e >> 1) + 1023) << 52) + (q - (1ull << 52));
    return v.d;
#endif
}

#define N 32
static double F(a)[N], F(b)[N];
static const char *F(prep)(void)
{
    double x = 1.0;
    for (int i = 0; i < N; i++) { F(a)[i] = x; F(b)[i] = 3.0 + (double)i / 7.0; x = x * 1.37 + 0.1; }
    return 0;
}
WORK u32 F(add)(void) { double s = 0.1; for (int i = 0; i < N; i++) { s += F(a)[i]; s -= F(b)[i]; } return F(bits)(s); }
WORK u32 F(mul)(void) { double s = 1.1; for (int i = 0; i < N; i++) { s *= F(b)[i]; s *= 0.17; } return F(bits)(s); }
WORK u32 F(div)(void) { double s = 1e9; for (int i = 0; i < N; i++) { s /= F(b)[i]; s = 1e9 / s; } return F(bits)(s); }
WORK u32 F(sqrt)(void) { double s = 0; for (int i = 0; i < N; i++) s += F(root)(F(a)[i]); return F(bits)(s); }
#define M 12
WORK u32 F(matrix)(void)
{
    static double a[M][M], b[M][M], c[M][M];
    double t = 0;
    for (int i = 0; i < M; i++) for (int j = 0; j < M; j++) { a[i][j] = F(a)[(i + j) & (N - 1)]; b[i][j] = F(b)[(i * 3 + j) & (N - 1)]; }
    for (int i = 0; i < M; i++) for (int j = 0; j < M; j++) {
        double s = 0;
        for (int k = 0; k < M; k++) s += a[i][k] * b[k][j];
        c[i][j] = s;
    }
    for (int i = 0; i < M; i++) t += c[i][M - 1 - i];
    return F(bits)(t);
}
/* the Mandelbrot set, 24 x 16 points, at most 32 rounds a point: whole numbers out */
WORK u32 F(mandel)(void)
{
    u32 h = 0;
    double ci = -1.2;
    for (int y = 0; y < 16; y++, ci += 0.15) {
        double cr = -2.1;
        for (int x = 0; x < 24; x++, cr += 0.125) {
            double r = 0, i = 0, r2 = 0, i2 = 0;
            u32 k = 0;
            while (k < 32 && r2 + i2 < 4.0) { i = 2.0 * r * i + ci; r = r2 - i2 + cr; r2 = r * r; i2 = i * i; k++; }
            h = h * 5 + k;
        }
    }
    return h;
}
/* four bodies pulling at each other, 4 steps: + - * / and roots mixed, as real calculations are */
WORK u32 F(bodies)(void)
{
    double p[4][3], v[4][3], m[4], e = 0;
    for (int i = 0; i < 4; i++) {
        m[i] = F(b)[i];
        for (int k = 0; k < 3; k++) { p[i][k] = F(b)[(i * 5 + k * 7) & (N - 1)] * (double)(i + 1); v[i][k] = 0; }
    }
    for (int s = 0; s < 4; s++) {
        for (int i = 0; i < 4; i++) for (int j = i + 1; j < 4; j++) {
            double d[3], q = 1.0;
            for (int k = 0; k < 3; k++) { d[k] = p[i][k] - p[j][k]; q += d[k] * d[k]; }
            double g = 0.01 / (q * F(root)(q));
            for (int k = 0; k < 3; k++) { v[i][k] -= d[k] * m[j] * g; v[j][k] += d[k] * m[i] * g; }
        }
        for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++) p[i][k] += 0.01 * v[i][k];
    }
    for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++) e += p[i][k];
    return F(bits)(e);
}

#ifdef BENCH_HOST
#define WANT(k, v) static u32 want_##k;
#else
#define WANT(k, v) static const u32 want_##k = v;
#endif
#include "want-flt.h"
#if defined BENCH_HARD && !defined BENCH_HOST
#include "../fpupart.h"
#endif
#define RUN(k) static u32 F(run_##k)(u32 n) { u32 bad = 0; do bad += F(k)() != want_##k; while (--n); return bad; }
RUN(add) RUN(mul) RUN(div) RUN(sqrt) RUN(matrix) RUN(mandel) RUN(bodies)

struct btest T[] = {
    { P "add",    "additions and subtractions",      BK_OPS, 1, N * 2, F(run_add), F(prep), 0 },
    { P "mul",    "multiplications",                 BK_OPS, 1, N * 2, F(run_mul), F(prep), 0 },
    { P "div",    "divisions",                       BK_OPS, 1, N * 2, F(run_div), F(prep), 0 },
    { P "sqrt",   "square roots",                    BK_OPS, 1, N,     F(run_sqrt), F(prep), 0 },
    { P "matrix", "matrix 12 x 12",                  BK_OPS, 1, 1,     F(run_matrix), F(prep), 0 },
    { P "mandel", "Mandelbrot set, pictures",        BK_OPS, 1, 1,     F(run_mandel), F(prep), 0 },
    { P "bodies", "four bodies' orbits, steps",      BK_OPS, 1, 4,     F(run_bodies), F(prep), 0 },
};
const int TN = sizeof T / sizeof T[0];

#if defined BENCH_HARD && !defined BENCH_HOST
int bench_hard_on(void)
{
    fpu_part_load();                            /* (a real 68040/060: what its FPU lacks) */
    int r = sys3(104, 1, 0, 0);                 /* fpu(FPU_ON): from here the kernel keeps our registers */
    if (r < 0) return r;
    __asm__ volatile("fmove.l %0,%%fpcr" : : "d"(0x80));    /* to nearest, double: C's rounding */
    return 0;
}
#endif
