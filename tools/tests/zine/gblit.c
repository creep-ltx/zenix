/* SPDX-License-Identifier: GPL-2.0-only */
/* gblit (DESIGN D57, docs/d57-zine-guest.md 23.21): a program that owns the blitter and writes its registers. Some hundreds
 * of blits with pseudo-random registers, a checksum over the memory after each group: "gblit: GROUP SUM". Run on AmigaOS
 * the real blitter gives the sums the test compares with (tools/zine-guest-test.sh). With "show" it draws in a window's
 * BitMap by blits alone and waits in a loop. Built like gcalls. */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef short s16;
typedef unsigned char u8;
u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos, *Gfx;
void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
#define W(o) (*(volatile u16 *)(0xDFF000 + (o)))
#define L(o) (*(volatile u32 *)(0xDFF000 + (o)))
#define WORDS 4096
static u16 *A, *B, *S, *D;
static u32 seed;
static u32 rnd(void) { seed = seed * 1103515245u + 12345u; return seed >> 8; }
static void wait(void) { C(Gfx, -228); }
static void pr(const char *f, u32 a, u32 b)
{
    u32 v[2] = { a, b };
    C(Dos, -954, _r[D1] = (u32)f, _r[D2] = (u32)v);
}
static u32 sum(void)
{
    u32 h = 0;
    wait();
    for (u32 i = 0; i < WORDS; i++)
        h = (h << 5 | h >> 27) + D[i];
    return h;
}
static void fresh(void)
{
    wait();
    for (u32 i = 0; i < WORDS; i++)
        A[i] = (u16)rnd(), B[i] = (u16)rnd(), S[i] = (u16)rnd(), D[i] = (u16)(i * 0x1357);
}
/* kind 0: up, 1: down, 2: down with a fill */
static u32 areas(int kind, int n)
{
    fresh();
    while (n--) {
        u32 w = 1 + rnd() % 12, h = 1 + rnd() % 20, desc = kind ? 2 : 0, f = kind == 2 ? (rnd() & 1 ? 8 : 0x10) | (rnd() & 4) : 0;
        u32 use = rnd() & 0xE, at[4], mod[4];
        if (kind == 2 && !use)
            use = 8;                    /* (a fill without a source: the real one's result is another, 23.21) */
        for (int i = 0; i < 4; i++) {
            mod[i] = rnd() % 8;
            u32 span = (w + mod[i]) * h;
            at[i] = rnd() % (WORDS - span);
            at[i] += desc ? span - 1 - mod[i] : 0;
        }
        wait();
        W(0x40) = (u16)(rnd() << 12 | (use | 1) << 8 | (rnd() & 0xFF));
        W(0x42) = (u16)(rnd() << 12 | f | desc);
        L(0x44) = rnd() << 16 | (rnd() & 0xFFFF);
        L(0x48) = (u32)(S + at[2]), L(0x4C) = (u32)(B + at[1]), L(0x50) = (u32)(A + at[0]), L(0x54) = (u32)(D + at[3]);
        W(0x60) = (u16)(mod[2] * 2), W(0x62) = (u16)(mod[1] * 2);
        L(0x64) = mod[0] << 17 | mod[3] * 2;
        W(0x70) = (u16)rnd(), W(0x72) = (u16)rnd(), W(0x74) = (u16)rnd();
        W(0x58) = (u16)(h << 6 | w);
    }
    return sum();
}
#define BPR 64                          /* the lines' plane: 512 x 64 dots in D */
static u32 lines(int n, u32 one)
{
    fresh();
    while (n--) {
        s32 x0 = (s32)(rnd() & 511), y0 = (s32)(rnd() & 63), x1 = (s32)(rnd() & 511), y1 = (s32)(rnd() & 63);
        s32 dx = x1 - x0, dy = y1 - y0;
        u32 c = 0;
        s32 ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, hi = ax > ay ? ax : ay, lo = ax > ay ? ay : ax;
        if (ax >= ay)
            c = 0x10 | (dy < 0 ? 8 : 0) | (dx < 0 ? 4 : 0);
        else
            c = (dx < 0 ? 8 : 0) | (dy < 0 ? 4 : 0);
        s32 e = 4 * lo - 2 * hi;
        u32 p = (u32)D + (u32)y0 * BPR + ((u32)x0 >> 3 & ~1u);
        wait();
        W(0x40) = (u16)((x0 & 15) << 12 | 0xB00 | (rnd() & 1 ? 0x4A : 0xCA));
        W(0x42) = (u16)((rnd() & 15) << 12 | c | one | (e < 0 ? 0x40 : 0) | 1);
        W(0x74) = 0x8000, W(0x72) = (u16)(rnd() | 1), L(0x44) = 0xFFFFFFFF;
        L(0x48) = p, L(0x54) = p, W(0x52) = (u16)e;
        W(0x62) = (u16)(4 * lo), W(0x64) = (u16)(4 * lo - 4 * hi), W(0x60) = BPR;
        W(0x58) = (u16)((hi + 1) << 6 | 2);
    }
    return sum();
}
/* the registers written by the instructions programs use: MOVEM, (An)+, -(An), CLR, BLTSIZE as a long's half */
__asm__("forms: movem.l %d2-%d4/%a2-%a3,-(%sp)\n move.l 24(%sp),%a2\n lea 0xDFF000,%a3\n"
        " lea 0x40(%a3),%a1\n move.w #0x09F0,(%a1)+\n clr.w (%a1)+\n moveq #-1,%d2\n move.l %d2,(%a1)\n"
        " move.l (%a2)+,%d3\n move.l (%a2)+,%d4\n movem.l %d3-%d4,0x50(%a3)\n"
        " clr.l 0x64(%a3)\n lea 0x5A(%a3),%a1\n move.w (%a2)+,-(%a1)\n"
        " movem.l (%sp)+,%d2-%d4/%a2-%a3\n rts");
extern void forms(void *);
static u32 insns(void)
{
    static struct { void *a, *d; u16 size; } q;
    fresh();
    q.a = A, q.d = D + 100, q.size = 20 << 6 | 30;
    forms(&q);
    return sum();
}
/* a window of the Workbench's: plane 0 of the inside filled by blits, then a loop without a call */
void waitb(void);                       /* until CIA-A's port has the left button, 60 million looks at most */
__asm__(".text\n .balign 4\nwaitb: move.l #60000000,%d0\n1: btst #6,0xBFE001\n beq.s 2f\n subq.l #1,%d0\n bne.s 1b\n2: rts\n .skip 64\n");
static void show(void)
{
    void *Int = (void *)C(Sys, -552, _r[A1] = (u32)"intuition.library");
    static const u32 tags[] = { 0x80000064, 40, 0x80000065, 40, 0x80000066, 200, 0x80000067, 80, 0x8000006E, (u32)"gblit", 0 };
    u8 *w = (u8 *)C(Int, -606, _r[A0] = 0, _r[A1] = (u32)tags);
    if (!w)
        return;
    u8 *rp = *(u8 **)(w + 50), *bm = *(u8 **)(rp + 4), *ly = *(u8 **)rp;
    s32 x = *(s16 *)(ly + 16) + 16, y = *(s16 *)(ly + 18) + 20;
    u32 bpr = *(u16 *)bm;
    C(Gfx, -456);
    wait();
    W(0x40) = 0x01FF, W(0x42) = 0, W(0x66) = (u16)(bpr - 8);
    L(0x54) = (*(u32 *)(bm + 8) + (u32)y * bpr + (u32)(x >> 3)) & ~1u;
    W(0x58) = 40 << 6 | 4;
    pr("gblit: shown\n", 0, 0);
    u16 *lp = (u16 *)C(Sys, -198, _r[D0] = 64, _r[D1] = 1);      /* the loop in memory of its own, as a program that loads its
                                                                 * code itself has it (d57 23.43) */
    if (!lp)
        return;
    for (int i = 0; i < 32; i++)
        lp[i] = ((const u16 *)waitb)[i];
    C(Sys, -636);                                               /* CacheClearU */
    ((void (*)(void))lp)();
    C(Sys, -210, _r[A1] = (u32)lp, _r[D0] = 64);
    pr(*(volatile u8 *)0xBFE001 & 0x40 ? "gblit: no button\n" : "gblit: button\n", 0, 0);
    C(Gfx, -462);
    C(Int, -72, _r[A0] = (u32)w);
}
int gmain(void)
{
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));
    Dos = (void *)C(Sys, -552, _r[A1] = (u32)"dos.library");
    Gfx = (void *)C(Sys, -552, _r[A1] = (u32)"graphics.library");
    u8 *m = (u8 *)C(Sys, -198, _r[D0] = WORDS * 8, _r[D1] = 2);
    if (!Dos || !Gfx || !m)
        return 20;
    const u8 *as = (const u8 *)C(Dos, -534);
    A = (u16 *)m, B = A + WORDS, S = B + WORDS, D = S + WORDS;
    static u8 io[68], port[36], all = 15;       /* "gblit a": audio.device's four channels held meanwhile (29.28) */
    if (as && as[0] == 'a') {
        port[14] = 2;                           /* (PA_IGNORE) */
        *(u32 *)(port + 20) = (u32)(port + 24), *(u32 *)(port + 28) = (u32)(port + 20);
        *(u32 *)(io + 14) = (u32)port, *(u32 *)(io + 34) = (u32)&all, *(u32 *)(io + 38) = 1;
        pr("gblit: audio %ld\n", C(Sys, -444, _r[A0] = (u32)"audio.device", _r[A1] = (u32)io), 0);
    }
    if (as && as[0] == 's')
        show();
    else {
        C(Gfx, -456);                   /* OwnBlitter */
        seed = 1996;
        pr("gblit: up %08lx\n", areas(0, 150), 0);
        pr("gblit: down %08lx\n", areas(1, 150), 0);
        pr("gblit: fill %08lx\n", areas(2, 150), 0);
        pr("gblit: lines %08lx\n", lines(100, 0), 0);
        pr("gblit: dots %08lx\n", lines(100, 2), 0);
        pr("gblit: forms %08lx\n", insns(), 0);
        C(Gfx, -462);
    }
    if (io[20] | io[21] | io[22] | io[23])
        C(Sys, -450, _r[A1] = (u32)io);
    C(Sys, -210, _r[A1] = (u32)m, _r[D0] = WORDS * 8);
    pr("gblit: end\n", 0, 0);
    return 0;
}
