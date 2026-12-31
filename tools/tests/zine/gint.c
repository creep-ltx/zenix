/* SPDX-License-Identifier: GPL-2.0-only */
/* gint (docs/d57-zine-guest.md 29.16): the integer instructions a 68060 lacks, each with a hundred random operands, the
 * registers, the memory and the defined condition codes added up. On a 68020-040 the CPU does them, on a 68060 the runtime
 * (user/zine/g060.c): "gint: NAME SUM" must be the same on both, and is compared with the 68030's by tools/zine-guest-test.sh. At the end
 * one CHK2 out of its range and a division by zero, taken by the task's own trap handler. Built like gblit, and gintc.S */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef unsigned char u8;

u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos;
void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
static void pr(const char *f, u32 a, u32 b)
{
    u32 v[2] = { a, b };
    C(Dos, -954, _r[D1] = (u32)f, _r[D2] = (u32)v);    /* VPrintf */
    C(Dos, -360, _r[D1] = C(Dos, -60));     /* Flush(Output()) */
}
static u32 seed = 0x2468ACE1, sum;
static u32 rnd(void)
{
    seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
    /* (now and then a small number or one at an edge) */
    u32 k = seed >> 28;
    return k == 0 ? seed & 7 : k == 1 ? 0x80000000u : k == 2 ? ~(seed & 3) : k == 3 ? seed & 0xFFFF : seed;
}
static void add(u32 x) { sum = (sum << 7 | sum >> 25) ^ (x + 0x9E3779B9u); }

#define L(n) void i_##n(u32 *);
#define ALL(X) X(mulu) X(muls) X(mulsinc) X(muluimm) X(mulupc) X(mulsidx) X(mulubd) X(mulspre) X(mulupost) \
    X(divu) X(divs) X(divudec) X(divsabs) X(mpwl) X(mpww) X(mprl) X(mprw) X(cmpb) X(cmpw) X(cmpl) X(cmpab) X(cmpaw) X(chkl) \
    X(cas2w) X(cas2l) X(casl) X(casw)
ALL(L)
#define T(n) { #n, i_##n },
static const struct { const char *name; void (*f)(u32 *); } t[] = { ALL(T) };
#define NT (sizeof t / sizeof t[0])
static u32 mem[64], mem2[8];
void i_chktrap(void), i_divtrap(void), taker(void);
extern u32 took[2];

static void order(u32 *m, int size, int sg)
{
    u32 n = size == 'b' ? 8 : size == 'w' ? 16 : 32;
    u32 a = m[0] >> (32 - n), b = n == 32 ? m[1] : m[0] >> (32 - 2 * n) & ((1u << n) - 1), x = sg ? 1u << (n - 1) : 0;
    if ((a ^ x) > (b ^ x)) {
        if (n == 32)
            m[0] = b, m[1] = a;
        else
            m[0] = b << (32 - n) | a << (32 - 2 * n) | (n == 8 ? m[0] & 0xFFFF : 0);
    }
}

int gmain(void)
{
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));
    Dos = (void *)C(Sys, -552, _r[A1] = (u32)"dos.library");
    if (!Dos)
        return 20;
    for (u32 i = 0; i < NT; i++) {
        const char *s = t[i].name;
        int mul = s[0] == 'm' && s[1] == 'u', div = s[0] == 'd', cas = s[0] == 'c' && s[1] == 'a', two = cas && s[3] == '2';
        int bounds = s[0] == 'c' && !cas;
        sum = 0;
        for (int k = 0; k < 100; k++) {
            u32 v[7], b0 = (u32)(mem + 16), b1 = two ? (u32)(mem2 + 2) : (u32)(mem + 32);
            for (int j = 0; j < 64; j++)
                mem[j] = rnd();
            for (int j = 0; j < 8; j++)
                mem2[j] = rnd();
            for (int j = 0; j < 4; j++)
                v[j] = rnd();
            v[4] = b0, v[5] = b1, v[6] = 0;
            if (mul && s[4] && (s[4] != 'i' || s[5] == 'd')) {      /* the addressing modes: an index and pointers that reach mem */
                v[3] = (u32)(s32)((s32)(rnd() & 7) - 3);
                if (s[4] == 'b')
                    v[5] = b1 - 0x1234;
                if ((s[4] == 'i' && s[5] == 'd') || (s[4] == 'p' && s[5] == 'o'))
                    v[3] = (v[3] & 0xFFFF) | rnd() << 16;       /* (d3.w: what is above does not count) */
                if (s[4] == 'p')
                    mem[17] = (u32)(mem + 40);
                if (s[5] == 'r')
                    for (int j = 14; j < 24; j++)
                        mem[j] = (u32)(mem + 40) + 2 * (u32)j;
            }
            u32 dv = s[3] == 'u' ? v[0] : v[0] >> 31 ? 0 - v[0] : v[0];
            if (div) {
                if (!v[0])
                    v[0] = dv = 7;
                if (s[4] == 'd' && !mem[31])
                    mem[31] = 9;
                if (k % 8)              /* mostly quotients that fit */
                    v[1] = (dv >> (s[3] == 'u' ? 0 : 1)) > 1 ? v[1] % (dv >> (s[3] == 'u' ? 0 : 1)) : 0;
                if (s[3] == 's' && (k & 1))
                    v[2] = 0 - v[2], v[1] = ~v[1];
            }
            if (bounds)                 /* the lower bound first, as signed or as unsigned numbers (a register An: signed) */
                order(mem + 16, s[3] == 'a' ? s[4] : s[3], s[3] == 'a' || (k & 2));
            if (bounds && (k & 1))      /* (one of the bounds, or between them) */
                v[0] = mem[16] + (rnd() & 1);
            if (bounds && s[3] == 'a')
                v[5] = k & 1 ? (u32)(s32)(signed char)(mem[16] >> 24) + (rnd() & 3) : rnd();
            if (s[1] == 'h')            /* CHK2 inside its range: no exception */
                v[0] = (v[0] & 0x3FFFFFFF) + 0x10000, mem[16] = v[0] - (rnd() & 0xFFFF), mem[17] = v[0] + (rnd() & 0xFFFF);
            if (cas && (k & 3))         /* mostly equal: both written; else the compare registers */
                switch (s[two ? 4 : 3]) {
                case 'w':
                    v[0] = two ? v[0] >> 16 << 16 | mem[16] >> 16 : (v[0] & 0xFFFF0000u) | (mem[16] & 0xFF) << 8 | mem[17] >> 24;
                    if (two && (k & 7) != 7)
                        v[1] = (v[1] & 0xFFFF0000u) | mem2[2] >> 16;
                    break;
                default:
                    v[0] = two ? mem[16] : mem[16] << 8 | mem[17] >> 24;
                    if (two && (k & 7) != 7)
                        v[1] = mem2[2];
                }
            t[i].f(v);
            u32 cc = v[6] & 0x1F;
            if (div && (cc & 2))
                cc &= 0x13;             /* N and Z are undefined after an overflow */
            if (bounds)
                cc &= 0x15;             /* N and V always */
            v[4] -= b0, v[5] -= bounds && s[3] == 'a' ? 0 : b1;
            for (int j = 0; j < 6; j++)
                add(v[j]);
            add(cc);
            if (!mul && !div)
                for (int j = 14; j < 20; j++)
                    add(mem[j]);
            if (two)
                add(mem2[2]), add(mem2[3]);
        }
        pr("gint: %s %08lx\n", (u32)s, sum);
    }
    u32 me = C(Sys, -294);              /* FindTask */
    u32 old = *(u32 *)(me + 50);
    *(u32 *)(me + 50) = (u32)taker;     /* tc_TrapCode */
    i_chktrap();
    pr("gint: chk2 trap %ld\n", took[0], 0);
    i_divtrap();
    pr("gint: div trap %ld\n", took[1], 0);
    *(u32 *)(me + 50) = old;
    pr("gint: end\n", 0, 0);
    return 0;
}
