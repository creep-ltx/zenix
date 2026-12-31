/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's blitter (DESIGN D57, docs/d57-zine-guest.md 23.21): a program that owns the blitter (OwnBlitter) writes its
 * registers itself. Under memory protection each such write is an access error; the kernel notes it in gx_blits
 * (GUEST_BLIT) and hands over at the one that starts a blit, which is then done here by the CPU, in the program's own
 * memory. On a CPU that runs the instruction again (a 68060, Emu68) the write is read from the instruction. The registers
 * and what they do: the Hardware Reference Manual, chapter 6 and appendix A. */
#include "guest.h"

struct blits gx_blits;
static u16 bl[32];                      /* the registers from $DFF040, as written */
#define REG(o) bl[((o) - 0x40) >> 1]
#define PTR(o) (((u32)REG(o) << 16 | REG((o) + 2)) & ~1u)
#define CON0 REG(0x40)
#define CON1 REG(0x42)
static u16 bhold;                       /* B's data, shifted when it was written */

static void setptr(u32 o, u32 v) { REG(o) = (u16)(v >> 16), REG(o + 2) = (u16)v; }

static u16 mint(u32 m, u32 a, u32 b, u32 c)
{
    switch (m) {                        /* (the usual ones: a copy, through a mask, a clear) */
    case 0xF0: return (u16)a;
    case 0xCA: return (u16)((a & b) | (~a & c));
    case 0x00: return 0;
    }
    u32 d = 0;
    if (m & 0x80) d |= a & b & c;
    if (m & 0x40) d |= a & b & ~c;
    if (m & 0x20) d |= a & ~b & c;
    if (m & 0x10) d |= a & ~b & ~c;
    if (m & 0x08) d |= ~a & b & c;
    if (m & 0x04) d |= ~a & b & ~c;
    if (m & 0x02) d |= ~a & ~b & c;
    if (m & 0x01) d |= ~a & ~b & ~c;
    return (u16)d;
}
static u16 fill(u32 d, u32 *carry, int excl)
{
    u32 c = *carry, o = 0;
    for (u32 b = 1; b < 0x10000; b <<= 1) {
        u32 was = c;
        if (d & b)
            c ^= 1;
        if (excl ? c : was || (d & b))
            o |= b;
    }
    *carry = c;
    return (u16)o;
}
static void area(u32 w, u32 h)
{
    u32 con0 = CON0, con1 = CON1, ash = con0 >> 12, bsh = con1 >> 12, m = con0 & 0xFF, desc = con1 & 2;
    u32 st = desc ? -2u : 2u, pa = PTR(0x50), pb = PTR(0x4C), pc = PTR(0x48), pd = PTR(0x54);
    s32 ma = (s16)REG(0x64) & ~1, mb = (s16)REG(0x62) & ~1, mc = (s16)REG(0x60) & ~1, md = (s16)REG(0x66) & ~1;
    if (desc)
        ma = -ma, mb = -mb, mc = -mc, md = -md;
    u32 lo = ~0u, hi = 0, aold = 0, bold = 0, a = REG(0x74), b = bhold, c = REG(0x70);
    for (u32 y = 0; y < h; y++) {
        u32 carry = con1 >> 2 & 1;
        if (pd < lo) lo = pd;
        if (pd > hi) hi = pd;
        for (u32 x = 0; x < w; x++) {
            if (con0 & 0x800)
                a = *(const u16 *)pa, pa += st;
            u32 am = a;
            if (!x)
                am &= REG(0x44);
            if (x == w - 1)
                am &= REG(0x46);
            u32 as = desc ? (am << 16 | aold) << ash >> 16 : (aold << 16 | am) >> ash;
            aold = am;
            if (con0 & 0x400) {
                u32 v = *(const u16 *)pb;
                pb += st;
                b = desc ? (v << 16 | bold) << bsh >> 16 : (bold << 16 | v) >> bsh;
                bold = v;
            }
            if (con0 & 0x200)
                c = *(const u16 *)pc, pc += st;
            u16 d = mint(m, as, b, c);
            if (con1 & 0x18)
                d = fill(d, &carry, (con1 & 0x10) != 0);
            if (con0 & 0x100)
                *(u16 *)pd = d, pd += st;
        }
        if (pd - st < lo) lo = pd - st;
        if (pd - st > hi) hi = pd - st;
        if (con0 & 0x800) pa += (u32)ma;
        if (con0 & 0x400) pb += (u32)mb;
        if (con0 & 0x200) pc += (u32)mc;
        if (con0 & 0x100) pd += (u32)md;
    }
    setptr(0x50, pa), setptr(0x4C, pb), setptr(0x48, pc), setptr(0x54, pd);
    REG(0x74) = (u16)a, REG(0x70) = (u16)c, bhold = (u16)b;
    if (con0 & 0x100)
        gx_blitted(lo, hi + 2);
}
/* a line: A the dot, B the pattern, C and D the plane; the error in BLTAPT's low word, its steps BLTBMOD and BLTAMOD */
static void line(u32 h)
{
    u32 con0 = CON0, con1 = CON1, ash = con0 >> 12, bsh = con1 >> 12, neg = con1 & 0x40, dot = 0;
    u32 pc = PTR(0x48), pd = PTR(0x54), lo = pd, hi = pd;
    s32 mc = (s16)REG(0x60) & ~1;
    s16 e = (s16)REG(0x52);
    for (; h; h--) {
        if (con0 & 0x200 && !(con1 & 2 && dot)) {       /* (con1 bit 1: one dot a row, for a fill) */
            *(u16 *)pd = mint(con0 & 0xFF, (u32)(REG(0x74) & REG(0x44)) >> ash, REG(0x72) >> bsh & 1 ? 0xFFFF : 0,
                              *(const u16 *)pc);
            if (pd < lo) lo = pd;
            if (pd > hi) hi = pd;
        }
        dot = 1;
        int dx = 0, dy = 0, sul = con1 & 8 ? -1 : 1, aul = con1 & 4 ? -1 : 1;
        if (con1 & 0x10)
            dx = aul, dy = neg ? 0 : sul;
        else
            dy = aul, dx = neg ? 0 : sul;
        if (con0 & 0x800)
            e = (s16)(e + (s16)(neg ? REG(0x62) : REG(0x64)));
        neg = e < 0;
        if (dy)
            pc += (u32)(dy * mc), dot = 0;
        if (dx > 0 && ++ash == 16)
            ash = 0, pc += 2;
        else if (dx < 0 && ash-- == 0)
            ash = 15, pc -= 2;
        pd = pc;
        bsh = (bsh - 1) & 15;
    }
    REG(0x52) = (u16)e, setptr(0x48, pc), setptr(0x54, pd);
    CON0 = (u16)((con0 & 0xFFF) | ash << 12), CON1 = (u16)((con1 & 0xFBF) | bsh << 12 | (neg ? 0x40 : 0));
    gx_blitted(lo, hi + 2);
}

static void put(u32 a, u32 v)           /* a word to the register at a */
{
    u32 o = a & 0x7E, w = v & 63, h = v >> 6 & 1023;
    REG(o) = (u16)v;
    if (o == 0x5A)                      /* BLTCON0L: the minterms alone */
        CON0 = (u16)((CON0 & 0xFF00) | (v & 0xFF));
    else if (o == 0x72)
        bhold = (u16)(CON1 & 2 ? v << (CON1 >> 12) : v >> (CON1 >> 12));
    else if (o == 0x58 || o == 0x5E) {
        if (o == 0x5E)                  /* BLTSIZV and BLTSIZH, larger */
            h = REG(0x5C) & 0x7FFF, w = v & 0x7FF, h = h ? h : 32768, w = w ? w : 2048;
        h = h ? h : 1024, w = w ? w : 64;
        if (CON1 & 1)
            line(h);
        else
            area(w, h);
    }
}
/* Paula's registers, while the program's writes to them are passed on (23.33; kernel/signal.c is_paula) */
static int is_snd(u32 a) { return a - 0xDFF0A0u < 0x40 || a - 0xDFF096u < 2 || a - 0xDFF09Cu < 4; }
static void put_n(u32 a, u32 v, u32 n)
{
    if (is_snd(a))
        sys3(103, GUEST_PAULA_OP, a | n << 24, v);
    else if (n == 4)
        put(a, v >> 16), put(a + 2, v & 0xFFFF);
    else
        put(a, n == 1 ? (v & 0xFF) * 0x101 : v & 0xFFFF);       /* (a byte is on both halves of the bus) */
}
static int is_blit(u32 a) { return a - 0xDFF040u < 0x40 || (gx_chip == 2 && is_snd(a)); }

/* the address of a memory operand of n bytes, 0 for a kind that is none; *x moves behind its extension, (An)+ and -(An) are
 * carried out in r (g060.c's too) */
u32 gx_ea(u32 *r, u32 mode, u32 reg, u32 n, const u16 **x)
{
    u32 *an = r + 8 + reg, a = *an, st = n == 1 && reg == 7 ? 2 : n;
    if (mode == 2)
        return a;
    if (mode == 3) {
        *an += st;
        return a;
    }
    if (mode == 4)
        return *an -= st;
    if (mode == 7) {
        a = (u32)*x;
        if (reg == 1) {
            *x += 2;
            return *(const u32 *)a;
        }
        if (reg > 3)
            return 0;
        if (reg == 0)
            a = 0;
    }
    u32 e = *(*x)++;
    if (mode == 5 || (mode == 7 && reg != 3))
        return a + (u32)(s16)e;
    u32 i = r[e >> 12];
    i = (e & 0x800 ? i : (u32)(s16)i) << (e >> 9 & 3);
    if (!(e & 0x100))
        return a + (u32)(s8)e + i;
    /* the 68020's long forms: a base or an index left out, long displacements, an address read from memory */
    u32 d[2] = { 0, 0 }, k = e >> 4 & 3;
    for (u32 j = 0; j < 2; j++, k = e & 3)
        if (k == 2)
            d[j] = (u32)(s16)*(*x)++;
        else if (k == 3)
            d[j] = *(const u32 *)*x, *x += 2;
    a = (e & 0x80 ? 0 : a) + d[0], i = e & 0x40 ? 0 : i;
    return !(e & 7) ? a + i : e & 4 ? *(const u32 *)a + i + d[1] : *(const u32 *)(a + i) + d[1];
}
static u32 fetch(u32 a, u32 n) { return n == 4 ? *(const u32 *)a : n == 2 ? *(const u16 *)a : *(const u8 *)a; }
/* the instruction at *pc, when it is a MOVE, CLR or MOVEM to the blitter's registers (or Paula's): done, *pc behind it, 1; else 0
 * and nothing changed */
static int step(u32 *r, u32 *pc, u32 *ccr)
{
    static const u8 msize[4] = { 0, 1, 4, 2 };
    const u16 *p = (const u16 *)*pc;
    u32 op = *p++, top = op >> 12, sm = op >> 3 & 7, sr = op & 7, n, v = 0, to;
    if (top >= 1 && top <= 3) {         /* move */
        u32 dm = op >> 6 & 7, dr = op >> 9 & 7, ks = r[8 + sr], kd = r[8 + dr], from = 0;
        n = msize[top];
        if (dm < 2)
            return 0;
        if (sm < 2)
            v = r[sm * 8 + sr];
        else if (sm == 7 && sr == 4) {
            v = n == 4 ? *(const u32 *)p : *p;
            p += n == 4 ? 2 : 1;
        } else if (!(from = gx_ea(r, sm, sr, n, &p)))
            goto no;
        to = gx_ea(r, dm, dr, n, &p);
        if (!is_blit(to))
            goto no;                    /* (before the operand is read: it may not be the program's) */
        if (from)
            v = fetch(from, n);
        v = n == 4 ? v : n == 2 ? v & 0xFFFF : v & 0xFF;
        *ccr = (*ccr & 0x10) | (v ? 0 : 4) | (v >> (n * 8 - 1) & 1 ? 8 : 0);
        put_n(to, v, n);
        *pc = (u32)p;
        return 1;
    no: r[8 + dr] = kd, r[8 + sr] = ks;
        return 0;
    }
    if ((op & 0xFF00) == 0x4200 && (op & 0xC0) != 0xC0 && sm > 1) {     /* clr */
        u32 ks = r[8 + sr];
        n = 1u << (op >> 6 & 3);
        if (!is_blit(to = gx_ea(r, sm, sr, n, &p))) {
            r[8 + sr] = ks;
            return 0;
        }
        *ccr = (*ccr & 0x10) | 4;
        put_n(to, 0, n);
        *pc = (u32)p;
        return 1;
    }
    if ((op & 0xFF80) == 0x4880 && (sm == 2 || sm > 4)) {               /* movem to memory */
        u32 list = *p++;
        n = op & 0x40 ? 4 : 2;
        if (!is_blit(to = gx_ea(r, sm, sr, n, &p)))
            return 0;
        for (u32 i = 0; i < 16; i++)
            if (list >> i & 1) {
                if (is_blit(to))
                    put_n(to, r[i], n);
                to += n;
            }
        *pc = (u32)p;
        return 1;
    }
    return 0;
}
/* from gx_signal: what the kernel noted, then the instruction at pc (where the CPU would run it again) and those after it
 * that write the blitter too, each of which would come here by itself. 0: an instruction not known here */
int gx_blit(u32 *r, u32 *pc, u32 *ccr)
{
    u32 n = gx_blits.n;
    int k = 0;
    for (u32 i = 0; i < n; i++)
        put_n(gx_blits.w[i].a & 0xFFFFFF, gx_blits.w[i].d, gx_blits.w[i].a >> 24);
    gx_blits.n = 0;
    while (step(r, pc, ccr))
        k++;
    return n || k;
}
