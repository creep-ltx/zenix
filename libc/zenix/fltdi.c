/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D105 (docs/d105-fpu.md 8.3): the conversions between long long and floating point of the FPU build
 * (-m68881). gcc calls them for (double)x, (float)x, (long double)x of a long long and back; with
 * -fexcess-precision=standard a double expression is evaluated in long double, so the XF (long double) ones are met
 * too (QuickJS). With -m68881 a floating-point result comes back in FP0; libgcc's soft-float helpers (the
 * m68060/softfp multilib the build links) return in D0/D1, so the ones returning floating point must be these. The
 * ones returning a long long have the same convention in both, but libgcc's do their arithmetic in software and pull
 * in the whole soft-float library: they are here too, as integer bit work on the IEEE (and the 68881's extended)
 * layout; the long double to int ones (gcc calls them under -fexcess-precision=standard) are FMOVE.L under
 * round-to-zero, gcc's own sequence for a double. Compiled only into the FPU build (Makefile FPU=1); a soft-float build of this file would call itself.
 *
 * Exact: a long long is split into its two 32-bit halves, hi * 2^32 is exact in a double, and the one addition is the
 * one rounding (the FPU's precision is double, or extended in which the sum of two such terms is exact and the
 * return's store to double rounds once). For float the value is first cut to at most 53 significant bits with the
 * lost bits kept as a sticky bit, so the double is exact and the rounding to float is the only one.
 * tools/libc-host-test.sh checks them against the PC's own conversions. */
typedef unsigned int u32;
typedef int s32;
typedef unsigned long long u64;
typedef long long s64;

double __floatdidf(s64 x);
long double __floatdixf(s64 x);
long double __floatundixf(u64 x);
s64 __fixdfdi(double a);
u64 __fixunsdfdi(double a);
s64 __fixsfdi(float a);
u64 __fixunssfdi(float a);
s64 __fixxfdi(long double a);
u64 __fixunsxfdi(long double a);
s32 __fixxfsi(long double a);
u32 __fixunsxfsi(long double a);
double __floatundidf(u64 x);
float __floatdisf(s64 x);
float __floatundisf(u64 x);

double __floatundidf(u64 x)
{
    return (double)(u32)(x >> 32) * 4294967296.0 + (double)(u32)x;
}

double __floatdidf(s64 x)
{
    return (double)(s32)(x >> 32) * 4294967296.0 + (double)(u32)x;
}

static u64 sticky53(u64 m)      /* m cut to 53 significant bits; any bit cut off leaves the lowest one kept set */
{
    if (m >> 53) {
        int s = 0;
        while (m >> (53 + s))
            s++;
        u64 lost = m & ((1ull << s) - 1);
        m = (m >> s | (lost != 0)) << s;
    }
    return m;
}

float __floatundisf(u64 x)
{
    return (float)__floatundidf(sticky53(x));
}

float __floatdisf(s64 x)
{
    if (x >= 0)
        return (float)__floatundidf(sticky53((u64)x));
    return -(float)__floatundidf(sticky53(-(u64)x));
}

long double __floatundixf(u64 x)
{
    return (long double)(u32)(x >> 32) * 4294967296.0L + (long double)(u32)x;
}

long double __floatdixf(s64 x)
{
    return (long double)(s32)(x >> 32) * 4294967296.0L + (long double)(u32)x;
}

/* to a long long: the magnitude m * 2^sh truncated toward zero; out of range (and NaN) saturates, as libgcc's
 * unsigned ones give 0 for a negative value */
static u64 mag(u64 m, int sh)
{
    if (sh <= -64)
        return 0;
    if (sh < 0)
        return m >> -sh;
    if (sh >= 64 || (m >> (63 - sh)) >> 1)
        return ~0ull;
    return m << sh;
}

static s64 tos(int neg, u64 v)
{
    if (neg)
        return v > 0x8000000000000000ull ? (s64)0x8000000000000000ull : -(s64)v;
    return v > 0x7FFFFFFFFFFFFFFFull ? 0x7FFFFFFFFFFFFFFFll : (s64)v;
}

static u64 dbits(double a, int *neg, int *nan)
{
    union { double d; u64 u; } x = { a };
    int e = (int)(x.u >> 52) & 0x7FF;
    *neg = (int)(x.u >> 63);
    *nan = e == 0x7FF && (x.u << 12);
    if (e == 0)
        return 0;                       /* zero or denormal: below 1 */
    return mag((x.u & 0x000FFFFFFFFFFFFFull) | 0x0010000000000000ull, e - 1075);
}

static u64 xbits(long double a, int *neg, int *nan)
{
    union { long double d; struct { unsigned short se, pad; u64 m; } x; } v = { a };
    int e = v.x.se & 0x7FFF;
    *neg = v.x.se >> 15;
    *nan = e == 0x7FFF && (v.x.m << 1);
    return mag(v.x.m, e - 16383 - 63);
}

s64 __fixdfdi(double a)
{
    int neg, nan;
    u64 v = dbits(a, &neg, &nan);
    return nan ? 0 : tos(neg, v);
}

u64 __fixunsdfdi(double a)
{
    int neg, nan;
    u64 v = dbits(a, &neg, &nan);
    return nan || neg ? 0 : v;
}

s64 __fixsfdi(float a)
{
    return __fixdfdi(a);
}

u64 __fixunssfdi(float a)
{
    return __fixunsdfdi(a);
}

s64 __fixxfdi(long double a)
{
    int neg, nan;
    u64 v = xbits(a, &neg, &nan);
    return nan ? 0 : tos(neg, v);
}

u64 __fixunsxfdi(long double a)
{
    int neg, nan;
    u64 v = xbits(a, &neg, &nan);
    return nan || neg ? 0 : v;
}

/* long double to int: FMOVE.L with FPCR's rounding switched to round-to-zero for the one instruction (as gcc does for
 * a double; FINTRZ is not on a 68040); out of range gives the FPU's own saturation */
static s32 trunc32(long double a)
{
    s32 r;
    u32 cr, rz;
    __asm__ volatile("fmove.l %%fpcr,%1\n\t"
                     "move.l %1,%2\n\t"
                     "and.l #-49,%2\n\t"
                     "or.l #16,%2\n\t"
                     "fmove.l %2,%%fpcr\n\t"
                     "fmove.l %3,%0\n\t"
                     "fmove.l %1,%%fpcr"
                     : "=d"(r), "=&d"(cr), "=&d"(rz) : "f"(a));
    return r;
}

s32 __fixxfsi(long double a)
{
    return trunc32(a);
}

u32 __fixunsxfsi(long double a)
{
    if (!(a >= 2147483648.0L))
        return a > 0 ? (u32)trunc32(a) : 0;
    return (u32)trunc32(a - 2147483648.0L) + 0x80000000u;
}
