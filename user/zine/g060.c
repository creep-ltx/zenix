/* SPDX-License-Identifier: GPL-2.0-only */
/* zine -g, -w: the integer instructions a 68060 lacks (docs/d57-zine-guest.md 29.16): MULU.L and MULS.L with a 64-bit
 * product, DIVU.L and DIVS.L of 64 bits, MOVEP, CMP2, CHK2, CAS2 and a CAS at an odd address. The CPU gives vector 61 with
 * nothing done yet, the kernel hands it on (guest_fault), and the instruction is carried out here on the signal's registers.
 * AmigaOS has 68060.library for it; the whole-machine mode Motorola's package (zsp060.S). Written from the M68000 Family
 * Programmer's Reference Manual */
#include "guest.h"

static u32 rd(u32 a, u32 n) { return n == 4 ? *(const u32 *)a : n == 2 ? *(const u16 *)a : *(const u8 *)a; }
static void wr(u32 a, u32 v, u32 n)
{
    if (n == 4)
        *(u32 *)a = v;
    else if (n == 2)
        *(u16 *)a = (u16)v;
    else
        *(u8 *)a = (u8)v;
}
static u32 sx(u32 v, u32 n) { return n == 4 ? v : n == 2 ? (u32)(s16)v : (u32)(signed char)v; }
/* the low n bytes of a data register */
static void setd(u32 *d, u32 v, u32 n) { *d = n == 4 ? v : n == 2 ? (*d & 0xFFFF0000u) | (v & 0xFFFF) : (*d & 0xFFFFFF00u) | (v & 0xFF); }
/* N, Z, V and C of a - b in n bytes */
static u32 cmp(u32 a, u32 b, u32 n)
{
    u32 k = 32 - 8 * n, d;
    a <<= k, b <<= k, d = a - b;
    return (d ? 0 : 4) | (d >> 31 ? 8 : 0) | (((a ^ b) & (a ^ d)) >> 31 ? 2 : 0) | (a < b ? 1 : 0);
}
static void neg64(u32 *h, u32 *l) { *l = 0 - *l, *h = ~*h + !*l; }
static void mul64(u32 a, u32 b, u32 *h, u32 *l)
{
    u32 ah = a >> 16, al = a & 0xFFFF, bh = b >> 16, bl = b & 0xFFFF, lo = al * bl;
    u32 m = ah * bl + (lo >> 16), k = al * bh + (m & 0xFFFF);
    *l = k << 16 | (lo & 0xFFFF), *h = ah * bh + (m >> 16) + (k >> 16);
}
/* h:l / d, h < d: the quotient, the rest in *h */
static u32 div64(u32 *h, u32 l, u32 d)
{
    u32 r = *h;
    for (int i = 0; i < 32; i++) {
        u32 top = r >> 31;
        r = r << 1 | l >> 31, l <<= 1;
        if (top || r >= d)
            r -= d, l |= 1;
    }
    *h = r;
    return l;
}
/* mulu.l, muls.l <ea>,Dh:Dl; divu.l, divs.l <ea>,Dr:Dq (the 32-bit forms are the CPU's own): the flags, -1 no such
 * instruction, -2 a division by zero */
static int muldiv(u32 *r, u32 op, const u16 **p)
{
    u32 e = *(*p)++, m = op >> 3 & 7, rg = op & 7, *lo = r + (e >> 12 & 7), *hi = r + (e & 7), h = *hi, l = *lo, v, a, s = 0;
    if (!(e & 0x400) || m == 1)
        return -1;
    if (m == 0)
        v = r[rg];
    else if (m == 7 && rg == 4)
        v = *(const u32 *)*p, *p += 2;
    else if ((a = gx_ea(r, m, rg, 4, p)))
        v = *(const u32 *)a;
    else
        return -1;
    u32 sg = e >> 11 & 1;
    if (sg && v >> 31)
        v = 0 - v, s = 1;
    if (!(op & 0x40)) {
        if (sg && l >> 31)
            l = 0 - l, s ^= 1;
        mul64(l, v, &h, &l);
        if (s)
            neg64(&h, &l);
        *hi = h, *lo = l;
        return (h | l ? 0 : 4) | (h >> 31 ? 8 : 0);
    }
    if (!v)
        return -2;
    u32 t = sg && h >> 31, q;
    if (t)
        neg64(&h, &l), s ^= 1;
    if (h >= v || ((q = div64(&h, l, v)) > 0x7FFFFFFFu + s && sg))
        return 2;                       /* too large: the registers as they were */
    *hi = t ? 0 - h : h, *lo = q = s ? 0 - q : q;
    return (q ? 0 : 4) | (q >> 31 ? 8 : 0);
}

/* the instruction at *pc, its registers r (d0-d7, a0-a7): 0 done (*pc behind it, *ccr its flags), 5 or 6 the exception it
 * takes (a division by zero, CHK2), -1 none of these */
int gx_int060(u32 *r, u32 *pc, u32 *ccr)
{
    const u16 *p = (const u16 *)*pc;
    u32 op = *p++, m = op >> 3 & 7, rg = op & 7, f, a, n, x = 0;
    if ((op & 0xFF80) == 0x4C00) {
        int k = muldiv(r, op, &p);
        if (k == -1)
            return -1;
        f = k < 0 ? *ccr & 0xF : (u32)k, x = k < 0 ? 5 : 0;
    } else if ((op & 0xF138) == 0x0108) {       /* movep */
        u32 *d = r + (op >> 9 & 7), v = 0;
        a = r[8 + rg] + (u32)(s16)*p++, n = op & 0x40 ? 4 : 2, f = *ccr & 0xF;
        for (u32 i = 0; i < n; i++, a += 2)
            if (op & 0x80)
                *(u8 *)a = (u8)(*d >> (8 * (n - 1 - i)));
            else
                v = v << 8 | *(const u8 *)a;
        if (!(op & 0x80))
            setd(d, v, n);
    } else if ((op & 0xF9C0) == 0x00C0 && (op & 0x600) != 0x600) {      /* cmp2, chk2 */
        u32 e = *p++, v = r[e >> 12];
        n = 1u << (op >> 9 & 3);
        if (m < 2 || m == 3 || m == 4 || !(a = gx_ea(r, m, rg, n, &p)))
            return -1;
        u32 lo = sx(rd(a, n), n), hi = sx(rd(a + n, n), n);
        if (!(e & 0x8000))
            v = sx(v, n);
        f = (v == lo || v == hi ? 4 : 0) | (v - lo > hi - lo ? 1 : 0);
        x = (e & 0x800) && (f & 1) ? 6 : 0;
    } else if (op == 0x0CFC || op == 0x0EFC) {  /* cas2 */
        u32 e = p[0], g = p[1], b = r[g >> 12];
        p += 2, n = op == 0x0EFC ? 4 : 2, a = r[e >> 12];
        u32 v = rd(a, n), w = rd(b, n);
        f = cmp(v, r[e & 7], n);
        if (f & 4)
            f = cmp(w, r[g & 7], n);
        if (f & 4)
            wr(a, r[e >> 6 & 7], n), wr(b, r[g >> 6 & 7], n);
        else
            setd(r + (g & 7), w, n), setd(r + (e & 7), v, n);
    } else if ((op & 0xF9C0) == 0x08C0 && (op & 0x600)) {       /* cas */
        u32 e = *p++;
        n = 1u << ((op >> 9 & 3) - 1);
        if (m < 2 || (m == 7 && rg > 1) || !(a = gx_ea(r, m, rg, n, &p)))
            return -1;
        u32 v = rd(a, n);
        f = cmp(v, r[e & 7], n);
        if (f & 4)
            wr(a, r[e >> 6 & 7], n);
        else
            setd(r + (e & 7), v, n);
    } else
        return -1;
    *ccr = (*ccr & 0x10) | f, *pc = (u32)p;
    return (int)x;
}
