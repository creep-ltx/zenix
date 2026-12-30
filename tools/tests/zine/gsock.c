/* SPDX-License-Identifier: GPL-2.0-only */
/* gsock (docs/d57-zine-guest.md 25): bsdsocket.library as an AmiTCP program calls it (names and numbers only), against
 * nettest's echo servers on the Amiga's own loopback (tcp 7001, udp 7003) and against itself. Built as gcalls is. One
 * line a check: "gsock: NAME ok" or "gsock: NAME BAD a b"; "gsock: end" last. "gsock wait": blocks in recv (Ctrl-C). */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef unsigned char u8;
u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos, *S;
void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
#define SC(lvo, ...) ((s32)C(S, lvo, __VA_ARGS__))
static void pr(const char *f, u32 a, u32 b, u32 c) { u32 v[3] = { a, b, c }; C(Dos, -954, _r[D1] = (u32)f, _r[D2] = (u32)v); }
static int bad;
static void ok(const char *w, int good, s32 a, s32 b)
{
    bad += !good;
    pr(good ? "gsock: %s ok\n" : "gsock: %s BAD %ld %ld\n", (u32)w, (u32)a, (u32)b);
}
static int seq(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static int eq(const char *a, const char *b, int n) { while (n-- > 0) if (*a++ != *b++) return 0; return 1; }

struct sa { u8 len, fam; u16 port; u32 ip; u8 z[8]; };
static s32 err;
static s32 sock(s32 type) { return SC(-30, _r[D0] = 2, _r[D1] = (u32)type, _r[D2] = 0); }
static s32 adr(s32 lvo, s32 s, u16 port)
{
    struct sa a = { 16, 2, port, 0x7F000001, { 0 } };
    return SC(lvo, _r[D0] = (u32)s, _r[A0] = (u32)&a, _r[D1] = 16);
}
static s32 conn(s32 s, u16 port) { return adr(-54, s, port); }
static s32 snd(s32 s, const char *b, s32 n) { return SC(-66, _r[D0] = (u32)s, _r[A0] = (u32)b, _r[D1] = (u32)n, _r[D2] = 0); }
static s32 rcv(s32 s, char *b, s32 n, u32 f) { return SC(-78, _r[D0] = (u32)s, _r[A0] = (u32)b, _r[D1] = (u32)n, _r[D2] = f); }
static s32 cls(s32 s) { return SC(-120, _r[D0] = (u32)s); }
static s32 setopt(s32 s, s32 o, void *v, u32 n) { return SC(-90, _r[D0] = (u32)s, _r[D1] = 0xFFFF, _r[D2] = (u32)o, _r[A0] = (u32)v, _r[D3] = n); }
static s32 getopt(s32 s, s32 o, s32 *v) { u32 n = 4; return SC(-96, _r[D0] = (u32)s, _r[D1] = 0xFFFF, _r[D2] = (u32)o, _r[A0] = (u32)v, _r[A1] = (u32)&n); }
static s32 ioctl(s32 s, u32 q, s32 *v) { return SC(-114, _r[D0] = (u32)s, _r[D1] = q, _r[A0] = (u32)v); }
static s32 sel(s32 n, u32 *r, u32 *w, u32 *tv, u32 *sg) { return SC(-126, _r[D0] = (u32)n, _r[A0] = (u32)r, _r[A1] = (u32)w, _r[A3] = (u32)tv, _r[D1] = (u32)sg); }
static u32 setsig(u32 n, u32 m) { return C(Sys, -306, _r[D0] = n, _r[D1] = m); }
static s32 tag(u32 code, u32 *v) { u32 t[4] = { 0x80000000u | code, *v, 0, 0 }; s32 r = SC(-294, _r[A0] = (u32)t); *v = t[1]; return r; }
#define GET(c) ((c) << 1)
#define SET(c) ((c) << 1 | 1)

static volatile int beats, stop;
static void beside(void) { while (!stop) { C(Dos, -198, _r[D1] = 2); beats++; } stop = 2; }

int gmain(void);
int gmain(void)
{
    static char b[4096], c[4096];
    char *args;
    __asm__ volatile("move.l 4.w,%0" : "=d"(Sys));
    Dos = (void *)C(Sys, -552, _r[A1] = (u32)"dos.library", _r[D0] = 37);
    if (!Dos) return 20;
    args = (char *)C(Dos, -534);        /* GetArgStr */
    S = (void *)C(Sys, -552, _r[A1] = (u32)"bsdsocket.library", _r[D0] = 4);
    ok("open", S != 0, 0, 0);
    if (!S) return 10;
    SC(-168, _r[A0] = (u32)&err, _r[D0] = 4);           /* SetErrnoPtr */
    if (args && args[0] == 'w') {
        s32 s = sock(1), v = conn(s, 7001);
        pr("gsock: waiting %ld\n", (u32)v, 0, 0);
        v = rcv(s, b, 10, 0);
        ok("Ctrl-C", v == -1 && err == 4 && setsig(0, 0) & 0x1000, v, err);
        return 0;
    }
    void *S2 = (void *)C(Sys, -552, _r[A1] = (u32)"bsdsocket.library", _r[D0] = 3);
    ok("a base each", S2 && S2 != S && *(u16 *)((u8 *)S2 + 20) == 4, (s32)S2, 0);
    ok("no such version", !C(Sys, -552, _r[A1] = (u32)"bsdsocket.library", _r[D0] = 9), 0, 0);

    s32 s = sock(1), v, w;
    ok("socket", s == 0, s, err);
    v = conn(s, 7999);
    ok("refused", v == -1 && err == 61 && SC(-162) == 61, v, err);
    cls(s);
    ok("closed number", rcv(s, b, 1, 0) == -1 && err == 9, 0, err);

    s = sock(1);
    for (int i = 0; i < 50 && (v = conn(s, 7001)) < 0; i++) /* the server starts beside us */
        cls(s), C(Dos, -198, _r[D1] = 10), s = sock(1);
    ok("connect", !v, v, err);
    struct sa pa;
    u32 n = 16;
    v = SC(-108, _r[D0] = (u32)s, _r[A0] = (u32)&pa, _r[A1] = (u32)&n);
    ok("getpeername", !v && n == 16 && pa.len == 16 && pa.fam == 2 && pa.port == 7001 && pa.ip == 0x7F000001, (s32)n, pa.len << 8 | pa.fam);
    v = snd(s, "hello", 5), w = rcv(s, b, 100, 0);
    ok("send and recv", v == 5 && w == 5 && eq(b, "hello", 5), v, w);
    v = rcv(s, b, 10, 0x80);
    ok("MSG_DONTWAIT", v == -1 && err == 35, v, err);
    static u32 tv[2] = { 0, 300000 };
    setopt(s, 0x1006, tv, 8);
    v = rcv(s, b, 10, 0);
    ok("SO_RCVTIMEO", v == -1 && err == 35, v, err);
    static u32 tv0[2] = { 0, 0 };
    setopt(s, 0x1006, tv0, 8);

    /* a task beside goes on while a call waits */
    static u32 pt[] = { 0x800003EBu, (u32)beside, 0x800003F4u, (u32)"beside", 0 };      /* NP_Entry, NP_Name */
    C(Dos, -498, _r[D1] = (u32)pt);
    u32 one[2] = { 1, 0 }, rd[2] = { 1u << s, 0 };
    v = sel(s + 1, rd, 0, one, 0);
    w = beats;
    ok("WaitSelect's time; a task beside", !v && !rd[0] && w >= 8, v, w);
    stop = 1;
    while (stop != 2) C(Dos, -198, _r[D1] = 1);

    u32 wr[2] = { 1u << s, 0 };
    rd[0] = 1u << s;
    v = sel(s + 1, rd, wr, one, 0);
    ok("WaitSelect: writable", v == 1 && !rd[0] && wr[0] == 1u << s, v, (s32)rd[0]);
    snd(s, "abc", 3);
    rd[0] = 1u << s;
    v = sel(s + 1, rd, 0, 0, 0);
    s32 q = 0;
    ioctl(s, 0x4004667F, &q);
    ok("WaitSelect: readable; FIONREAD", v == 1 && rd[0] == 1u << s && q > 0, v, q);
    v = rcv(s, b, 3, 0x2), w = rcv(s, b + 8, 3, 0x40);
    ok("MSG_PEEK, MSG_WAITALL", v > 0 && w == 3 && eq(b + 8, "abc", 3), v, w);
    u32 sg = 0x10000000;
    rd[0] = 1u << s;
    setsig(0x10000000, 0x10000000);
    v = sel(s + 1, rd, 0, 0, &sg);
    ok("WaitSelect's signal", !v && sg == 0x10000000 && !(setsig(0, 0) & 0x10000000), v, (s32)sg);
    setsig(0x1000, 0x1000);
    rd[0] = 1u << s;
    v = sel(s + 1, rd, 0, 0, 0);
    ok("WaitSelect's break", v == -1 && err == 4 && rd[0] == 1u << s && setsig(0, 0x1000) & 0x1000, v, err);

    for (int i = 0; i < 4096; i++) c[i] = (char)(i * 7);
    v = w = 0;
    for (int i = 0; i < 8; i++) {
        s32 k = snd(s, c, 4096), g = 0;
        v += k;
        while (g < 4096 && (k = rcv(s, b + g, 4096 - g, 0)) > 0) g += k;
        w += eq(b, c, 4096) ? g : 0;
    }
    ok("32 KB there and back", v == 32768 && w == 32768, v, w);
    struct { const void *p; u32 n; } io[2] = { { "two ", 4 }, { "parts", 5 } }, in[2] = { { b, 3 }, { b + 100, 50 } };
    u32 m[7] = { 0, 0, (u32)io, 2, 0, 0, 0 };
    v = SC(-270, _r[D0] = (u32)s, _r[A0] = (u32)m, _r[D1] = 0);
    C(Dos, -198, _r[D1] = 10);
    m[2] = (u32)in;
    w = SC(-276, _r[D0] = (u32)s, _r[A0] = (u32)m, _r[D1] = 0);
    ok("sendmsg, recvmsg", v == 9 && w == 9 && eq(b, "two", 3) && eq(b + 100, " parts", 6), v, w);
    v = SC(-264, _r[D0] = (u32)s, _r[D1] = 20);
    cls(s);
    snd(20, "dup", 3);
    w = rcv(20, b, 10, 0);
    ok("Dup2Socket", v == 20 && w == 3 && eq(b, "dup", 3), v, w);
    v = SC(-150, _r[D0] = 20, _r[D1] = (u32)-1);
    void *S1 = S;
    S = S2;
    s = SC(-144, _r[D0] = (u32)v, _r[D1] = 2, _r[D2] = 1, _r[D3] = 0);
    snd(s, "given", 5);
    w = rcv(s, b, 10, 0);
    ok("ReleaseSocket, ObtainSocket", v > 65535 && !s && w == 5, v, w);
    S = S1;
    ok("the number is free again", rcv(20, b, 1, 0) == -1 && err == 9, 0, err);
    C(Sys, -414, _r[A1] = (u32)S2);

    /* itself: a listener, a connection that does not wait, events */
    u32 ev = 0x20000000, t;
    tag(SET(4), &ev);                   /* SBTC_SIGEVENTMASK */
    s32 l = sock(1), a, on = 1;
    setopt(l, 4, &on, 4);
    v = adr(-36, l, 7055), w = SC(-42, _r[D0] = (u32)l, _r[D1] = 5);
    ok("bind, listen", !v && !w, v, w);
    t = 1;
    setopt(l, 0x2001, &t, 4);           /* FD_ACCEPT */
    ioctl(l, 0x8004667E, &on);
    v = SC(-48, _r[D0] = (u32)l);
    ok("accept does not wait", v == -1 && err == 35, v, err);
    s = sock(1);
    ioctl(s, 0x8004667E, &on);
    t = 2 | 8 | 64;
    setopt(s, 0x2001, &t, 4);           /* FD_CONNECT, FD_READ, FD_CLOSE */
    v = conn(s, 7055);
    ok("connect does not wait", v == -1 && err == 36, v, err);
    u32 seen = 0, got;
    for (int i = 0; i < 20 && seen != 3; i++) {
        got = 0x20000000;
        u32 half[2] = { 0, 500000 };
        sel(0, 0, 0, half, &got);
        while ((v = SC(-300, _r[A0] = (u32)&got)) >= 0) seen |= got;
    }
    ok("events: FD_ACCEPT, FD_CONNECT", seen == 3, (s32)seen, v);
    v = getopt(s, 0x1007, &q);
    ok("SO_ERROR", !v && !q, v, q);
    n = 16;
    a = SC(-48, _r[D0] = (u32)l, _r[A0] = (u32)&pa, _r[A1] = (u32)&n);
    ok("accept", a > 0 && n == 16 && pa.len == 16 && pa.ip == 0x7F000001, a, err);
    snd(a, "x", 1);
    u32 five[2] = { 5, 0 };
    got = 0x20000000, sel(0, 0, 0, five, &got), v = SC(-300, _r[A0] = (u32)&got);
    ok("events: FD_READ", v == s && got == 8, v, (s32)got);
    rcv(s, b, 10, 0);
    cls(a);
    got = 0x20000000, sel(0, 0, 0, five, &got), v = SC(-300, _r[A0] = (u32)&got);
    ok("events: FD_CLOSE", v == s && got == 64, v, (s32)got);
    v = rcv(s, b, 10, 0);
    ok("the end", !v, v, err);
    cls(s), cls(l);

    s = sock(2);
    v = -1;
    static u32 half[2] = { 0, 300000 };
    setopt(s, 0x1006, half, 8);
    for (int i = 0; i < 30 && v < 0; i++) {
        struct sa ua = { 16, 2, 7003, 0x7F000001, { 0 } };
        w = SC(-60, _r[D0] = (u32)s, _r[A0] = (u32)"gram", _r[D1] = 4, _r[A1] = (u32)&ua, _r[D3] = 16);
        n = 16;
        v = SC(-72, _r[D0] = (u32)s, _r[A0] = (u32)b, _r[D1] = 100, _r[A1] = (u32)&pa, _r[A2] = (u32)&n);
    }
    ok("sendto, recvfrom", w == 4 && v == 4 && pa.port == 7003 && pa.len == 16, w, v);
    cls(s);

    s32 **h = (s32 **)SC(-210, _r[A0] = (u32)"localhost");
    ok("gethostbyname", h && (s32)h[3] == 4 && *((s32 **)h[4])[0] == 0x7F000001 && !((s32 **)h[4])[1], (s32)h, err);
    h = (s32 **)SC(-210, _r[A0] = (u32)"10.1.2.3");
    ok("gethostbyname of a number", h && *((s32 **)h[4])[0] == 0x0A010203, (s32)h, 0);
    h = (s32 **)SC(-210, _r[A0] = (u32)"no-such-host.invalid");
    t = 0, tag(GET(7), &t);
    ok("no such host", !h && t >= 1 && t <= 3, (s32)h, (s32)t);
    v = SC(-282, _r[A0] = (u32)b, _r[D0] = 64);
    h = (s32 **)SC(-210, _r[A0] = (u32)b);
    ok("gethostname", !v && b[0] && h, v, (s32)h);
    s32 *se = (s32 *)SC(-234, _r[A0] = (u32)"telnet", _r[A1] = (u32)"tcp"), *pe = (s32 *)SC(-246, _r[A0] = (u32)"udp");
    ok("getservbyname, getprotobyname", se && se[2] == 23 && pe && pe[2] == 17, 0, 0);
    v = SC(-180, _r[A0] = (u32)"192.168.1.77");
    ok("inet_addr, Inet_NtoA", v == (s32)0xC0A8014D && seq((char *)SC(-174, _r[D0] = (u32)v), "192.168.1.77") &&
       SC(-180, _r[A0] = (u32)"1.2.3.x") == -1, v, 0);
    ok("Inet_NetOf, LnaOf, MakeAddr", SC(-192, _r[D0] = (u32)v) == 0xC0A801 && SC(-186, _r[D0] = (u32)v) == 77 &&
       SC(-198, _r[D0] = 0xC0A801, _r[D1] = 77) == v, 0, 0);
    t = 61, v = tag(GET(14), &t);
    ok("the error's text", !v && seq((char *)t, "Connection refused"), v, 0);
    t = 1, v = tag(GET(47), &t);
    ok("no Roadshow calls said", !v && !t && tag(GET(999), &t) == 1, v, (s32)t);

    v = 0;
    for (int i = 0; i < 12; i++) {      /* CloseLibrary closes the sockets: Zenix has room for no 24 */
        S = (void *)C(Sys, -552, _r[A1] = (u32)"bsdsocket.library", _r[D0] = 4);
        if (!S) break;
        v += sock(1) == 0 && sock(2) == 1;
        C(Sys, -414, _r[A1] = (u32)S);
    }
    ok("CloseLibrary closes them", v == 12, v, 0);
    S = S1;
    for (v = 0; v < 40 && sock(1) >= 0; v++) ;
    ok("too many", v >= 8 && err == 24, v, err);
    C(Sys, -414, _r[A1] = (u32)S);
    pr("gsock: end %ld\n", (u32)bad, 0, 0);
    return bad ? 5 : 0;
}
