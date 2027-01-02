/* SPDX-License-Identifier: GPL-2.0-only */
/* gplay (DESIGN D57, docs/d57-zine-guest.md 22): what a music player asks of guest mode. Written in C with the NDK's
 * names and numbers (no NDK file used), built like gscreen. Each check says "gplay: NAME ok" or "gplay: NAME FAILED"
 * with its numbers:
 *  timer    ciaa.resource's timer B at 50 a second for 2 s of Delay: 100 interrupts
 *  busy     the same while the program changes its window's title and reads a file without a pause (it waits for the
 *           display server and the file system all the time): none lost, no two further apart than 1.5 periods
 *  removed  no interrupt after RemICRVector
 *  vblank   an AddIntServer server on the vertical blank: about 50 calls a second
 *  audio    audio.device gives the four channels; Paula's volume and DMA registers can be written; a second opener is
 *           refused; closed again
 *  regs     ObtainSemaphore and ReleaseSemaphore keep d0, d1, a0 and a1
 *  scale    ScalerDiv
 *  scope    a task of the program's own (AddTask) on a stack of 3000 bytes opens a window, draws and waits for the
 *           vertical blank (WaitTOF): the program's Delays keep their time, its window keeps the keys (IDCMP_INACTIVEWINDOW
 *           never comes), the memory below the stack stays as it was, the task ends when asked
 *  raster   AllocRaster and FreeRaster take words: what is above them in the registers is not looked at
 *  read     a Read asking for 8 MB of a short file gives its length
 * `gplay noaudio`: the audio check alone, where the channels are to be refused. `gplay poke`: the chips written after
 * CloseDevice (with memory protection it ends, 139). `gplay crash`: an illegal instruction in the timer's interrupt
 * while the program waits for the display server (139). `gplay hang`: the interrupt never returns (the test kills it) */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef unsigned char u8;
u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos, *Int, *Gfx, *Tim, *Cia;
void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
#define P8(p, o)  (*(u8 *)((u8 *)(p) + (o)))
#define P16(p, o) (*(u16 *)((u8 *)(p) + (o)))
#define P32(p, o) (*(u32 *)((u8 *)(p) + (o)))
#define CIAA(r)   (*(volatile u8 *)(0xBFE001 + (r)))
#define CHIP(r)   (*(volatile u16 *)(0xDFF000 + (r)))
static void pr(const char *f, u32 a, u32 b, u32 c, u32 d)
{
    u32 v[4] = { a, b, c, d };
    C(Dos, -954, _r[D1] = (u32)f, _r[D2] = (u32)v);     /* VPrintf */
}
static void say(const char *n, int ok, u32 a, u32 b)
{
    pr(ok ? "gplay: %s ok (%ld %ld)\n" : "gplay: %s FAILED (%ld %ld)\n", (u32)n, a, b, 0);
}
static void *lib(const char *n) { return (void *)C(Sys, -552, _r[A1] = (u32)n, _r[D0] = 37); }
static void Delay(u32 t) { C(Dos, -198, _r[D1] = t); }
static u32 eclo(void) { u32 ev[2]; C(Tim, -60, _r[A0] = (u32)ev); return ev[1]; }       /* ReadEClock */

#define PERIOD 14188                    /* 709,379 / 50 (PAL; on NTSC a little faster, the checks' margins hold) */
static volatile u32 n, last, longest, at[4], gap[4], late;      /* (the first four late ones: which, how long) */
static char mode;
/* 1: this interrupt runs in the middle of a server call: there the kernel refuses getuid (61) with -EBUSY */
static int incall(void)
{
    register s32 d0 __asm__("d0") = 61;
    __asm__ volatile("trap #0" : "+d"(d0) : : "d1", "a0", "a1", "cc", "memory");
    return d0 == -16;
}
static volatile u32 inside;             /* how many did */
static void ticker(void)                /* timer B's interrupt */
{
    u32 e = eclo();
    int in = incall();
    inside += (u32)in;
    if (n++ && e - last > longest)
        longest = e - last;
    if (n > 1 && e - last > PERIOD * 5 / 4 && late < 4) {
        at[late] = n;
        gap[late++] = e - last;
    }
    last = e;
    if (mode == 'c' && n > 60 && in)
        __asm__ volatile(".word 0x4AFC");
    while (mode == 'h' && n > 60 && in)
        ;
}
static volatile u32 vn;
static u32 vserver(void) { vn++; return 0; }
static u8 tis[22], vis[22];
static void start(void)
{
    n = longest = late = 0;
    CIAA(0x600) = (PERIOD - 1) & 255;
    CIAA(0x700) = (PERIOD - 1) >> 8;
    CIAA(0xF00) = 0x11;                 /* continuous, load, start */
    P32(tis, 18) = (u32)ticker;
    u32 r = C(Cia, -6, _r[D0] = 1, _r[A1] = (u32)tis);  /* AddICRVector */
    if (r)
        say("addicr", 0, r, 0);
}
static void lates(void)
{
    for (u32 i = 0; i < late; i++)
        pr("gplay: late: interrupt %ld came %ld E-clocks after the one before\n", at[i], gap[i], 0, 0);
}
static void stop(void) { C(Cia, -12, _r[D0] = 1, _r[A1] = (u32)tis); }

static u8 aio[2][68], map[1] = { 15 };
static s32 aopen(int i)
{
    P32(aio[i], 34) = (u32)map;
    P32(aio[i], 38) = 1;
    return (s32)C(Sys, -444, _r[A0] = (u32)"audio.device", _r[A1] = (u32)aio[i]) << 24 >> 24;   /* OpenDevice: a byte */
}
static void aclose(int i) { C(Sys, -450, _r[A1] = (u32)aio[i]); }

static u32 readfile(u8 *buf, u32 len)
{
    u32 f = C(Dos, -30, _r[D1] = (u32)"PROGDIR:gplay", _r[D2] = 1005);
    if (!f)
        return 0;
    u32 g = C(Dos, -42, _r[D1] = f, _r[D2] = (u32)buf, _r[D3] = len);
    C(Dos, -36, _r[D1] = f);
    return g;
}

/* `gplay tracker`: what the players of many games do (23.33): a timer of CIA-B's, or CIA-A's timer B when that is taken, and Paula
 * written without a word to audio.device, by words, longs, a byte and a MOVEM; at the end a register that is not Paula's (a
 * Copper list), at which the guest ends (139) under protection. The sound: 64 silent words */
static volatile u32 tn;
static void titick(void) { tn++; }
static int heard(void)                  /* the channel has begun: its bit in INTREQ, within a tenth of a second */
{
    for (u32 t = eclo(); eclo() - t < 5 * PERIOD;)
        if (CHIP(0x1E) & 0x80)
            return 1;
    return 0;
}
static u32 tracker(void)
{
    static const char *const nm[2] = { "ciab.resource", "ciaa.resource" };
    u32 at = 0, r = 1, k;
    P32(tis, 18) = (u32)titick;
    for (k = 0; k < 2; k++) {
        at = k ? 0xBFE001 : 0xBFD000;
        Cia = (void *)C(Sys, -498, _r[A1] = (u32)nm[k]);
        if (!(r = C(Cia, -6, _r[D0] = 1, _r[A1] = (u32)tis)))
            break;
    }
    int node = P32(Cia, 84) == (u32)tis;                        /* (the resource's own word for timer B: StopWatch looks there) */
    u32 other = C(Cia, -6, _r[D0] = 0, _r[A1] = (u32)tis);      /* (one at a time) */
    P8(at, 0x600) = (PERIOD / 2 - 1) & 255, P8(at, 0x700) = (PERIOD / 2 - 1) >> 8, P8(at, 0xF00) = 0x11;
    Delay(20);                          /* (the new period is seen after the first) */
    u32 n0 = tn;
    Delay(100);
    n0 = tn - n0;
    say("tracker timer", !r && other && node && n0 >= 190 && n0 <= 206, n0, k);
    u8 *smp = (u8 *)C(Sys, -198, _r[D0] = 128, _r[D1] = 0x10002);
    CHIP(0x96) = 1, CHIP(0x9C) = 0x80;
    *(volatile u32 *)0xDFF0A0 = (u32)smp;
    CHIP(0xA4) = 64, CHIP(0xA6) = 200, CHIP(0xA8) = 0;
    P8(0xDFF000, 0xA9) = 1;
    CHIP(0x96) = 0x8001;
    int h1 = heard();
    u32 dma = CHIP(2) & 0x20F;
    CHIP(0x96) = 1, CHIP(0x9C) = 0x80;
    Delay(1);
    CHIP(0x9C) = 0x80;
    register u32 d0 __asm__("d0") = (u32)smp, d1 __asm__("d1") = 64u << 16 | 300;
    __asm__ volatile("movem.l %0-%1,0xDFF0A0" : : "d"(d0), "d"(d1) : "memory");
    CHIP(0x96) = 0x8001;
    int h2 = heard();
    CHIP(0x96) = 1;
    say("tracker sound", h1 && h2 && dma == 0x201, (u32)(h1 | h2 << 1), dma);
    C(Cia, -12, _r[D0] = 1, _r[A1] = (u32)tis);
    n0 = tn;
    Delay(10);
    say("tracker stop", tn == n0 && !P32(Cia, 84), tn - n0, 0);
    if (!k)                             /* (without protection it had CIA-A's timer, and this would reach the chip) */
        CHIP(0x80) = 0;
    return 0;
}

static volatile u32 frames, sstop, sdone;
static struct { u8 below[256]; u8 stk[3000]; } *sm;
static u8 st[92];
static void scope(void)                 /* a player's scope: its own task and window */
{
    static const u16 nw[24] = { 60, 120, 300, 60, 0x0102, 0, 0x0200, 0, 0x000E, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 };
    u8 *w = (u8 *)C(Int, -204, _r[A0] = (u32)nw);       /* OpenWindow, no WFLG_ACTIVATE */
    while (w && !sstop) {
        C(Gfx, -270, (void)0);          /* WaitTOF */
        frames++;
        u32 rp = P32(w, 50);
        C(Gfx, -342, _r[A1] = rp, _r[D0] = frames & 3);         /* SetAPen */
        C(Gfx, -306, _r[A1] = rp, _r[D0] = 10, _r[D1] = 20, _r[D2] = 200, _r[D3] = 50);     /* RectFill */
        C(Int, -276, _r[A0] = (u32)w, _r[A1] = (u32)(frames & 16 ? "scope" : "scope of gplay"), _r[A2] = ~0u);
        while (P32(w, 86) && C(Sys, -372, _r[A0] = P32(w, 86)))
            ;
    }
    if (w)
        C(Int, -72, _r[A0] = (u32)w);
    sdone = 1;
}
static void scopes(u8 *w)
{
    sm = (void *)C(Sys, -198, _r[D0] = sizeof *sm, _r[D1] = 1);
    if (!sm)
        return;
    memset(sm->below, 0xA5, sizeof sm->below);
    C(Int, -150, _r[A0] = (u32)w, _r[D0] = 0xC0000);    /* ModifyIDCMP: ACTIVEWINDOW, INACTIVEWINDOW */
    P8(st, 8) = 1, P32(st, 10) = (u32)"gplay scope";
    P8(st, 9) = (u8)-30;
    static const u32 me[6] = { 0, 0, 0, 1, 1, 64 };     /* (a MemList: node, ml_NumEntries at 14, one entry of 64) */
    u32 ml = C(Sys, -222, _r[A0] = (u32)me);            /* AllocEntry: freed with the task */
    P32(st, 74) = (u32)(st + 78), P32(st, 78) = 0, P32(st, 82) = (u32)(st + 74);        /* tc_MemEntry: NewList */
    C(Sys, -240, _r[A0] = (u32)(st + 74), _r[A1] = ml); /* AddHead */
    u32 ras = C(Gfx, -492, _r[D0] = 0x40140, _r[D1] = 0x2000A);  /* AllocRaster(320, 10): words, dirt above them */
    C(Gfx, -498, _r[A0] = ras, _r[D0] = 0x70140, _r[D1] = 0xFFFF000A);  /* FreeRaster: a wrong size is an alert */
    P32(st, 58) = (u32)sm->stk, P32(st, 62) = P32(st, 54) = (u32)(sm->stk + 3000);
    C(Sys, -282, _r[A1] = (u32)st, _r[A2] = (u32)scope);        /* AddTask */
    u32 t0 = eclo();
    for (int i = 0; i < 20; i++)
        Delay(5);
    u32 t = eclo() - t0, f = frames, off = 0, m;
    while ((m = P32(w, 86) ? C(Sys, -372, _r[A0] = P32(w, 86)) : 0)) {
        off += P32(m, 20) == 0x80000;
        C(Sys, -378, _r[A1] = m);
    }
    sstop = 1;
    for (int i = 0; i < 100 && !sdone; i++)
        Delay(2);
    u32 bad = 0;
    for (u32 i = 0; i < sizeof sm->below; i++)
        bad += sm->below[i] != 0xA5;
    say("scope", f > 10 && sdone && t < PERIOD * 250, f, t / PERIOD);
    say("keys", !off, off, 0);
    say("stack", !bad, bad, 0);
    say("raster", ras != 0, ras != 0, 0);
}

u32 gmain(void)
{
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));
    Dos = lib("dos.library");
    Int = lib("intuition.library");
    Gfx = lib("graphics.library");
    static u8 tio[40];
    C(Sys, -444, _r[A0] = (u32)"timer.device", _r[D0] = 4, _r[A1] = (u32)tio);
    Tim = (void *)P32(tio, 20);
    const char *args = (const char *)C(Dos, -534, (void)0);
    mode = args && *args > ' ' ? *args : 0;
    if (mode == 'n') {
        s32 e = aopen(0);
        say("refused", e == -11, (u32)e, 0);
        return 0;
    }
    if (mode == 't')
        return tracker();
    Cia = (void *)C(Sys, -498, _r[A1] = (u32)"ciaa.resource");
    static const u32 wt[] = { 0x80000064, 40, 0x80000065, 40, 0x80000066, 300, 0x80000067, 60, 0x8000006E, (u32)"gplay", 0 };
    u8 *w = (u8 *)C(Int, -606, _r[A1] = (u32)wt);
    u8 *buf = (u8 *)C(Sys, -198, _r[D0] = 40000, _r[D1] = 1);
    if (!Cia || !w || !buf) {
        say("setup", 0, (u32)Cia, (u32)w);
        return 20;
    }
    if (mode == 'p') {
        s32 e = aopen(0);
        CHIP(0xA8) = 0;
        aclose(0);
        say("poke", !e, (u32)e, 0);
        CHIP(0xA8) = 0;                 /* AUD0VOL, not its own any more: dropped (23.21) */
        say("dropped", 1, 0, 0);
        CHIP(0x104) = 0x24;             /* BPLCON2, its usual value: the page is closed (ADKCON is dropped: d57 29.34) */
        say("survived", 1, 0, 0);
        return 0;
    }
    if (mode != 'c' && mode != 'h') {
        start();
        u32 b = eclo();
        Delay(100);
        u32 a = n, ran = (eclo() - b) / PERIOD;     /* (the clock's word: Delay may end late, the desktop paints the window;
                                                         * one interrupt may fall before the first look, one at the last) */
        say("timer", a + 2 >= ran && a <= ran + 2 && ran >= 98 && longest < PERIOD * 3 / 2, a, longest);
        stop();
        lates();
    }
    if (mode == 'h')
        pr("gplay: hangs soon\n", 0, 0, 0, 0);
    start();
    u32 t0 = eclo(), t, k = 0, len = 0;
    do {
        C(Int, -276, _r[A0] = (u32)w, _r[A1] = (u32)(k & 1 ? "gplay: one title and a long one" : "gplay"), _r[A2] = ~0u);
        if (!(k++ & 3))
            len = readfile(buf, 40000);
        t = eclo() - t0;
    } while (t < 100 * PERIOD || mode);
    u32 a = n, l = longest;
    t = eclo() - t0;                    /* (before stop(): that may take longer than an interrupt's time) */
    stop();
    say("busy", a + 2 >= t / PERIOD && a <= t / PERIOD + 1 && l < PERIOD * 3 / 2, a, l);
    pr("gplay: busy: %ld titles, a file of %ld bytes read every fourth, %ld interrupts inside a server call\n", k, len, inside, 0);
    lates();
    a = n;
    Delay(10);
    say("removed", n == a, n - a, 0);

    P8(vis, 8) = 2;                     /* NT_INTERRUPT */
    P32(vis, 18) = (u32)vserver;
    C(Sys, -168, _r[D0] = 5, _r[A1] = (u32)vis);        /* AddIntServer */
    Delay(100);
    a = vn;
    C(Sys, -174, _r[D0] = 5, _r[A1] = (u32)vis);
    Delay(10);
    say("vblank", a >= 90 && a <= 105 && vn <= a + 1, a, vn);

    s32 e = aopen(0), e2 = aopen(1);
    CHIP(0xA8) = 0;                     /* AUD0VOL */
    CHIP(0x96) = 0x000F;                /* DMACON: the four channels off */
    u32 dma = CHIP(2) & 15;
    aclose(0);
    s32 e3 = aopen(1);
    aclose(1);
    say("audio", !e && e2 == -11 && !dma && !e3, (u32)e2, dma);

    scopes(w);

    static u8 sem[46];
    C(Sys, -558, _r[A0] = (u32)sem);    /* InitSemaphore */
    register u32 r0 __asm__("d0") = 0x11111111, r1 __asm__("d1") = 0x22222222;
    register u32 b0 __asm__("a0") = (u32)sem, b1 __asm__("a1") = 0x44444444;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmove.l %4,%%a6\n\tjsr -564(%%a6)\n\tjsr -570(%%a6)\n\tmove.l (%%sp)+,%%a6"
                     : "+d"(r0), "+d"(r1), "+a"(b0), "+a"(b1) : "m"(Sys) : "cc", "memory");
    u32 q0 = r0, q1 = r1, p0 = b0, p1 = b1;
    say("regs", q0 == 0x11111111 && q1 == 0x22222222 && p0 == (u32)sem && p1 == 0x44444444, q0, q1);

    a = C(Gfx, -684, _r[D0] = 10, _r[D1] = 3, _r[D2] = 2) & 0xFFFF;
    say("scale", a == 15, a, 0);
    a = readfile(buf, 0x800000);
    say("read", a == len && a, a, len);
    C(Int, -72, _r[A0] = (u32)w);
    pr("gplay: end\n", 0, 0, 0, 0);
    return 0;
}
