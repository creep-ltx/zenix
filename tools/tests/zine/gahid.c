/* SPDX-License-Identifier: GPL-2.0-only */
/* gahid (docs/d141-ahi.md): zenix.audio, the driver ahi.device plays through, called as ahi.device calls it (its mixer and
 * player are this program's hooks, so no AHI is needed). Two things of ZINE's are held here as well: two writes in turn
 * must leave no gap (audio.device), and a soft interrupt must neither wait for a task nor lose one that waits (exec).
 * Built like gaud. "gahid: NAME ok" or "FAILED" with its numbers (times in 1/50 s):
 *  attrs    four rates, and the one nearest to 15,000
 *  alloc    the driver mixes, in stereo, at a rate near 22,050
 *  play     4 s while this task sleeps: as many frames asked for as 4 s has, the player called before each pass, the task
 *           awake on time
 *  busy     2 s while this task computes and asks for nothing: the same
 *  stop     nothing is mixed after Stop
 *  again    started once more, freed while it plays, and the channels are there for the next */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef short s16;
typedef unsigned char u8;
u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos, *Drv;
void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
#define P32(p, o) (*(u32 *)((u8 *)(p) + (o)))
static void say(const char *n, int ok, s32 a, s32 b, s32 c)
{
    u32 v[4] = { (u32)n, (u32)a, (u32)b, (u32)c };
    C(Dos, -954, _r[D1] = (u32)(ok ? "gahid: %s ok (%ld %ld %ld)\n" : "gahid: %s FAILED (%ld %ld %ld)\n"), _r[D2] = (u32)v);
}
static u32 now(void)
{
    u32 d[3];
    C(Dos, -192, _r[D1] = (u32)d);      /* DateStamp */
    return d[1] * 3000 + d[2];
}
static void Delay(u32 t) { C(Dos, -198, _r[D1] = t); }

static u8 ac[256];                      /* struct AHIAudioCtrlDrv: what the driver reads and sets */
static volatile u32 mixed, passes, players, order;
/* hooks: h_Entry is called with the hook in a0, the object in a2, the message in a1 */
void e_mix(void), e_player(void);
asm(".text\n\t.even\ne_mix:\n\tmove.l %a1,-(%sp)\n\tjsr c_mix\n\taddq.l #4,%sp\n\trts\n"
    "e_player:\n\tjsr c_player\n\trts\n");
__attribute__((used)) void c_player(void) { players++; }
__attribute__((used)) void c_mix(s16 *o)
{
    u32 n = P32(ac, 52);
    passes++;
    order += players != passes;
    for (u32 i = 0; i < n; i++, o += 2)
        o[0] = o[1] = (mixed + i) & 32 ? 2000 : -2000;
    mixed += n;
}
static u32 hmix[5] = { 0, 0, (u32)e_mix }, hplay[5] = { 0, 0, (u32)e_player };
static u32 alloc(void)
{
    memset(ac, 0, sizeof ac);
    P32(ac, 4) = 8, P32(ac, 28) = 22050;        /* AHIACF_KNOWSTEREO, the rate wanted */
    P32(ac, 12) = (u32)hplay, P32(ac, 40) = (u32)hmix;
    u32 r = C(Drv, -30, _r[A2] = (u32)ac);
    u32 n = P32(ac, 28) / 50;                   /* the player 50 times a second */
    P32(ac, 52) = P32(ac, 56) = P32(ac, 60) = n, P32(ac, 64) = n * 4 + 80, P32(ac, 68) = 3;     /* AHIST_S16S */
    return r;
}
static u32 start(void) { return C(Drv, -54, _r[D0] = 1, _r[A2] = (u32)ac); }
static void stop(void) { C(Drv, -66, _r[D0] = 1, _r[A2] = (u32)ac); }
static void done(void) { C(Drv, -36, _r[A2] = (u32)ac); }
/* t fiftieths of sound: what was asked for, less the two blocks of 40 ms ahead at the start */
static int right(u32 frames, u32 t) { u32 n = P32(ac, 28) * t / 50, one = P32(ac, 28) / 10; return frames + one > n && frames < n + 3 * one; }

s32 gmain(void);
s32 gmain(void)
{
    Sys = *(void **)4;
    Dos = (void *)C(Sys, -552, _r[A1] = (u32)"dos.library", _r[D0] = 37);
    Drv = (void *)C(Sys, -552, _r[A1] = (u32)"DEVS:AHI/zenix.audio", _r[D0] = 4);
    if (!Drv) {
        say("driver", 0, 0, 0, 0);
        return 20;
    }
    u32 n = C(Drv, -108, _r[D0] = 0x80000073, _r[D2] = 0), i = C(Drv, -108, _r[D0] = 0x8000007C, _r[D1] = 15000, _r[D2] = 99);
    u32 f = C(Drv, -108, _r[D0] = 0x80000075, _r[D1] = i, _r[D2] = 0);
    say("attrs", n == 4 && f == 16000, (s32)n, (s32)i, (s32)f);

    u32 r = alloc(), rate = P32(ac, 28);
    say("alloc", r == (2 | 4 | 8) && rate > 21900 && rate < 22200, (s32)r, (s32)rate, 0);

    u32 e = start(), t = now();
    Delay(200);
    t = now() - t;
    u32 m = mixed;
    say("play", !e && right(m, t) && !order && t >= 199 && t < 215, (s32)(m * 50 / rate), (s32)t, (s32)order);

    static volatile u32 x;
    m = mixed, t = now();
    u32 t2;
    do {
        for (u32 k = 0; k < 20000; k++)
            x += k;
    } while ((t2 = now() - t) < 100);
    m = mixed - m;
    say("busy", right(m + rate / 20, t2), (s32)(m * 50 / rate), (s32)t2, 0);

    stop();
    m = mixed;
    Delay(20);
    say("stop", m == mixed, (s32)(mixed - m), 0, 0);

    m = mixed;
    e = start();
    Delay(25);
    u32 got = mixed - m;
    done();                             /* (freed while it plays) */
    m = mixed;
    Delay(10);
    r = alloc();
    say("again", !e && got > rate / 4 && m == mixed && r == (2 | 4 | 8), (s32)(got * 50 / rate), (s32)(mixed - m), (s32)r);
    done();
    C(Sys, -414, _r[A1] = (u32)Drv);    /* CloseLibrary */
    return 0;
}
