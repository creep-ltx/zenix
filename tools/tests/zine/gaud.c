/* SPDX-License-Identifier: GPL-2.0-only */
/* gaud (DESIGN D57, docs/d57-zine-guest.md 23.27): audio.device's own playing in guest mode. Written in C with the NDK's
 * names and numbers (no NDK file used), built like gscreen. Each check says "gaud: NAME ok" or "gaud: NAME FAILED" with its
 * numbers (times in 1/50 s, from DateStamp):
 *  alloc    one channel at a time from {1, 2, 4, 8}, each its own key; all four at once refused then
 *  queue    two writes on one channel: the first replied after its 0.8 s, the second's ioa_WriteMsg then, the second itself
 *           after 0.4 s more
 *  cycles   five cycles of 0.1 s at another period, on the right, while a third channel plays its own
 *  turns    fifty short writes, two in turn with ADIOF_WRITEMESSAGE: 2 s in all, fifty messages
 *  forever  ioa_Cycles 0: still playing after 0.6 s; CMD_READ names it; AbortIO ends it (IOERR_ABORTED)
 *  finish   ADCMD_FINISH ends a repeated sound with no error
 *  stop     CMD_STOP holds a channel, CMD_START lets it go on
 *  flush    CMD_FLUSH ends two writes (IOERR_ABORTED)
 *  key      a write with another key: ADIOERR_NOALLOCATION */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef unsigned char u8;
u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos;
void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
#define P8(p, o)  (*(u8 *)((u8 *)(p) + (o)))
#define P16(p, o) (*(u16 *)((u8 *)(p) + (o)))
#define P32(p, o) (*(u32 *)((u8 *)(p) + (o)))
static void say(const char *n, int ok, s32 a, s32 b, s32 c)
{
    u32 v[4] = { (u32)n, (u32)a, (u32)b, (u32)c };
    C(Dos, -954, _r[D1] = (u32)(ok ? "gaud: %s ok (%ld %ld %ld)\n" : "gaud: %s FAILED (%ld %ld %ld)\n"), _r[D2] = (u32)v);
}
static u32 now(void)
{
    u32 d[3];
    C(Dos, -192, _r[D1] = (u32)d);      /* DateStamp */
    return d[1] * 3000 + d[2];
}
static void Delay(u32 t) { C(Dos, -198, _r[D1] = t); }
#define PER 355                         /* PAL: 9,991 bytes a second */
static u8 maps[4] = { 1, 2, 4, 8 }, all[1] = { 15 };
static u8 *port, *wport, io[4][68], w[3][68], *smp;
static s32 aopen(u8 *q, u8 *map, u32 n)
{
    P32(q, 14) = (u32)port, P32(q, 34) = (u32)map, P32(q, 38) = n;
    return (s32)C(Sys, -444, _r[A0] = (u32)"audio.device", _r[A1] = (u32)q) << 24 >> 24;
}
static u8 *wr(int k, int c, u32 len, u32 per, u32 vol, u32 cyc, u32 fl)
{
    u8 *q = w[k];
    memcpy(q, io[c], 68);
    P16(q, 28) = 3, P8(q, 30) = (u8)(0x10 | fl), P32(q, 34) = (u32)smp, P32(q, 38) = len;
    P16(q, 42) = (u16)per, P16(q, 44) = (u16)vol, P16(q, 46) = (u16)cyc;
    P32(q, 48 + 14) = (u32)wport;
    C(Sys, -462, _r[A1] = (u32)q);      /* SendIO: clears the flags' quick bit only */
    return q;
}
static s32 wait(u8 *q) { return (s32)C(Sys, -474, _r[A1] = (u32)q) << 24 >> 24; }
static int done(u8 *q) { return C(Sys, -468, _r[A1] = (u32)q) != 0; }
static s32 cmd(int c, u32 n)
{
    static u8 q[68];
    memcpy(q, io[c], 68);
    P16(q, 28) = (u16)n;
    s32 e = (s32)C(Sys, -456, _r[A1] = (u32)q) << 24 >> 24;     /* DoIO */
    return n == 2 ? (s32)P32(q, 34) : e;
}
static int near(u32 t, u32 want) { return t + 3 >= want && t <= want + 12; }

s32 gmain(void);
s32 gmain(void)
{
    Sys = *(void **)4;
    Dos = (void *)C(Sys, -552, _r[A1] = (u32)"dos.library", _r[D0] = 37);
    port = (u8 *)C(Sys, -666), wport = (u8 *)C(Sys, -666);     /* CreateMsgPort */
    smp = (u8 *)C(Sys, -198, _r[D0] = 8000, _r[D1] = 2);
    if (!Dos || !port || !wport || !smp)
        return 20;
    for (u32 i = 0; i < 8000; i++)
        smp[i] = (u8)(i & 8 ? 100 : -100);      /* 624 Hz */
    s32 e = 0;
    for (int i = 0; i < 3; i++)
        e |= aopen(io[i], maps, 4);
    s32 a = aopen(io[3], all, 1);
    say("alloc", !e && a == -11 && P32(io[0], 24) == 1 && P32(io[1], 24) == 2 && P32(io[2], 24) == 4 && P16(io[0], 32) &&
        P16(io[0], 32) != P16(io[1], 32), e, a, (s32)P32(io[2], 24));

    u32 t = now();
    u8 *q = wr(0, 0, 8000, PER, 64, 1, 0), *q2 = wr(1, 0, 4000, PER, 32, 1, 0x80);
    int early = C(Sys, -372, _r[A0] = (u32)wport) != 0;
    e = wait(q);
    u32 t1 = now() - t;
    C(Sys, -384, _r[A0] = (u32)wport);  /* WaitPort */
    int msg = C(Sys, -372, _r[A0] = (u32)wport) == (u32)(q2 + 48);
    u32 tm = now() - t;
    e |= wait(q2);
    u32 t2 = now() - t;
    say("queue", !e && !early && msg && near(t1, 40) && near(tm, 40) && near(t2, 60), (s32)t1, (s32)tm, (s32)t2);

    t = now();
    q = wr(0, 1, 500, 2 * PER, 64, 5, 0), q2 = wr(1, 2, 3000, 300, 40, 1, 0);
    e = wait(q2);
    t1 = now() - t;
    e |= wait(q);
    t2 = now() - t;
    say("cycles", !e && near(t1, 13) && near(t2, 25), (s32)t1, (s32)t2, e);

    /* two in turn, 50 of 40 ms: no gap, each one's "it starts" message before its own reply, and once */
    t = now();
    s32 order = 0, msgs = 0;
    e = 0;
    wr(0, 0, 400, PER, 30, 1, 0x80), wr(1, 0, 400, PER, 30, 1, 0x80);
    for (int i = 0; i < 50; i++) {
        q = w[i & 1];
        e |= wait(q);
        u32 m, mine = 0;
        while ((m = C(Sys, -372, _r[A0] = (u32)wport)))
            mine += m == (u32)(q + 48), msgs++;
        order += mine > 1;
        if (i < 48)
            wr(i & 1, 0, 400, PER, 30, 1, 0x80);
    }
    t1 = now() - t;
    say("turns", !e && !order && msgs == 50 && near(t1, 99), (s32)t1, msgs, order + e);

    q = wr(0, 0, 32, 1000, 20, 0, 0);
    Delay(30);
    int on = !done(q);
    s32 rd = cmd(0, 2);
    C(Sys, -480, _r[A1] = (u32)q);      /* AbortIO */
    e = wait(q);
    say("forever", on && rd == (s32)(u32)q && e == -2, on, rd == (s32)(u32)q, e);

    q = wr(0, 0, 2000, PER, 20, 0, 0);
    Delay(10);
    t = now();
    s32 f = cmd(0, 11);
    e = wait(q);
    say("finish", !f && !e && now() - t < 12, f, e, (s32)(now() - t));

    q = wr(0, 0, 4000, PER, 20, 1, 0);  /* (longer than ZINE ever mixes ahead, 2 x 120 ms) */
    cmd(0, 6);
    Delay(30);
    on = !done(q);
    cmd(0, 7);
    e = wait(q);
    say("stop", on && !e, on, e, 0);

    q = wr(0, 1, 8000, PER, 20, 1, 0), q2 = wr(1, 1, 8000, PER, 20, 1, 0);
    Delay(5);
    t = now();
    f = cmd(1, 8);
    e = wait(q);
    s32 e2 = wait(q2);
    say("flush", !f && e == -2 && e2 == -2 && now() - t < 5, f, e, e2);

    P16(io[0], 32) ^= 0x55;
    q = wr(0, 0, 100, PER, 20, 1, 0);
    e = wait(q);
    P16(io[0], 32) ^= 0x55;
    say("key", e == -10, e, 0, 0);
    for (int i = 0; i < 3; i++)
        C(Sys, -450, _r[A1] = (u32)io[i]);      /* CloseDevice */
    a = aopen(io[3], maps + 3, 1);
    if (!a)
        C(Sys, -450, _r[A1] = (u32)io[3]);
    memset(io[0], 0, 68), P32(io[0], 14) = (u32)port;
    e = aopen(io[0], 0, 0);             /* no channels asked for: open, and a key of its own all the same */
    say("key only", !e && P16(io[0], 32) && !P32(io[0], 24), e, P16(io[0], 32), (s32)P32(io[0], 24));
    C(Sys, -450, _r[A1] = (u32)io[0]);
    say("closed", !a, a, 0, 0);
    return 0;
}
