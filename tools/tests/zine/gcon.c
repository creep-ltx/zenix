/* SPDX-License-Identifier: GPL-2.0-only */
/* gcon (DESIGN D57, docs/d57-zine-guest.md 19.6): console windows. Written in C with the NDK's names and numbers (no
 * NDK file used), built like ggfx (ggadc.S's start and lcall, one code hunk). Its lines go to Output() (the shell's
 * terminal), each step announced so the test can type into the window:
 *   CON:20/30/400/120/gcon test/CLOSE opened ("gcon: open ok"), text with 0x9B colours and a Latin-1 letter written,
 *   the window's bounds asked (CSI 0 SP q: "gcon: bounds ROWS COLS"), a typed line read ("gcon: line TEXT"),
 *   SetMode(1) and single keys ("gcon: key 113", "gcon: csi A" for the Up arrow), WaitForChar with nothing typed
 *   ("gcon: wait 0") and with a key ("gcon: wait 1"), Ctrl-C ("gcon: break ok"), RAW:////gcon raw/AUTO opened, written
 *   and closed, the first window closed, a WAIT window written and closed ("gcon: end"; it stays on the screen).
 * `gcon print`: Output() written and a line read from Input(), the line written to Zenix:tmp/gcon-print (the desktop's
 * start, ZINE_CONSOLE=window: both are one window). */
typedef unsigned int u32;
typedef int s32;
typedef unsigned char u8;

u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos;

void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
static u32 slen(const char *s) { u32 n = 0; while (s[n]) n++; return n; }

#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
static void pr(const char *f, u32 a, u32 b, u32 c, u32 d)
{
    u32 v[4] = { a, b, c, d };
    C(Dos, -954, _r[D1] = (u32)f, _r[D2] = (u32)v);    /* VPrintf: to Output() */
}
static void *lib(const char *n) { return (void *)C(Sys, -552, _r[A1] = (u32)n, _r[D0] = 0); }
static u32 Open(const char *n, s32 m) { return C(Dos, -30, _r[D1] = (u32)n, _r[D2] = (u32)m); }
static void Close(u32 fh) { C(Dos, -36, _r[D1] = fh); }
static s32 Read(u32 fh, void *b, s32 n) { return (s32)C(Dos, -42, _r[D1] = fh, _r[D2] = (u32)b, _r[D3] = (u32)n); }
static s32 Write(u32 fh, const void *b, s32 n) { return (s32)C(Dos, -48, _r[D1] = fh, _r[D2] = (u32)b, _r[D3] = (u32)n); }
static void Puts(u32 fh, const char *s) { Write(fh, s, (s32)slen(s)); }
static s32 WaitForChar(u32 fh, u32 us) { return (s32)C(Dos, -204, _r[D1] = fh, _r[D2] = us); }
static u32 SetMode(u32 fh, s32 m) { return C(Dos, -426, _r[D1] = fh, _r[D2] = (u32)m); }
static void Delay(u32 t) { C(Dos, -198, _r[D1] = t); }
static u32 SetSignal(u32 nw, u32 mask) { return C(Sys, -306, _r[D0] = nw, _r[D1] = mask); }
#define SIGBREAKF_CTRL_C 0x1000u

static int num(const u8 **p)
{
    int v = 0;
    while (**p >= '0' && **p <= '9')
        v = v * 10 + *(*p)++ - '0';
    return v;
}
/* the bounds report: CSI 1;1;ROWS;COLS SP r */
static void bounds(u32 fh)
{
    u8 b[32];
    s32 n = 0, k;
    Puts(fh, "\2330 q");
    while (n < 31 && (k = Read(fh, b + n, 1)) == 1 && b[n++] != 'r')
        ;
    b[n] = 0;
    const u8 *p = b + 1;
    if (n < 10 || b[0] != 0x9B || b[n - 2] != ' ') {
        pr("gcon: bounds BAD %ld bytes\n", (u32)n, 0, 0, 0);
        return;
    }
    num(&p), p++, num(&p), p++;
    int rows = num(&p);
    p++;
    int cols = num(&p);
    pr("gcon: bounds %ld %ld\n", (u32)rows, (u32)cols, 0, 0);
}

/* 23.44: packets put on the handle's port (fh_Type), its fh_Arg1 naming it: a read ('R') is answered when there is something
 * to read, a write ('W') at once */
static u32 pkport, pks[2][17];
static u32 *pk_send(u32 fh, int i, u32 type, const void *b, u32 n)
{
    u32 *m = pks[i], *p = m + 5, *h = (u32 *)(fh << 2);
    if (!pkport)
        pkport = C(Sys, -666, (void)0);
    *(u32 *)((u8 *)m + 10) = (u32)p;
    p[0] = (u32)m, p[1] = pkport, p[2] = type, p[3] = 99, p[5] = h[9], p[6] = (u32)b, p[7] = n;
    C(Sys, -366, _r[A0] = h[2], _r[A1] = (u32)m);
    return p;
}
static u32 *pk_get(int wait)
{
    if (wait)
        C(Sys, -384, _r[A0] = pkport);
    u32 m = C(Sys, -372, _r[A0] = pkport);
    return m ? *(u32 **)(m + 10) : 0;
}
static void packets(u32 fh)
{
    u8 b[32];
    u32 *r = pk_send(fh, 0, 'R', b, 1), early = (u32)pk_get(0);
    Delay(10);
    early |= (u32)pk_get(0);
    u32 *w = pk_send(fh, 1, 'W', "\2330 q", 4), *g = pk_get(1), wr = g == w && w[3] == 4;
    g = pk_get(1);
    u32 rd = g == r && r[3] == 1 && b[0] == 0x9B;
    while (rd && b[0] != 'r') {
        r = pk_send(fh, 0, 'R', b, 1);
        rd = pk_get(1) == r && r[3] == 1;
    }
    pr("gcon: packets early %ld, write %ld, read %ld\n", early, wr, rd, 0);
}

static int print_mode(void)
{
    u32 out = C(Dos, -60, (void)0), in = C(Dos, -54, (void)0);   /* Output(), Input() */
    Puts(out, "gcon says hello\nType a line: ");
    char b[80];
    s32 n = Read(in, b, sizeof b - 1);
    u32 f = Open("Zenix:tmp/gcon-print", 1006);
    if (f) {
        Write(f, "line:", 5);
        if (n > 0)
            Write(f, b, n);
        Close(f);
    }
    Puts(out, "thank you\n");
    return 0;
}

/* "gcon win": CON: on a window of the program's own, WINDOW0xADDR (29.27) */
static int win_mode(void)
{
    void *in = lib("intuition.library");
    static unsigned short nw[24] = { 30, 40, 300, 100, 0x0001, 0, 0, 0, 0x100F };          /* all the gadgets, active */
    *(const char **)(nw + 13) = "own window", nw[23] = 15;
    u32 w = C(in, -204, _r[A0] = (u32)nw);
    char spec[48], *d = spec;
    for (const char *s = "CON:0/0/300/100//NOSIZE/WINDOW0X"; *s; ) *d++ = *s++;
    for (int i = 28; i >= 0; i -= 4) *d++ = "0123456789ABCDEF"[w >> i & 15];
    *d = 0;
    u32 bad = Open("CON://///WINDOW0x1234", 1006), fh = w ? Open(spec, 1006) : 0;
    pr("gcon: own window %ld %ld\n", fh ? 1 : 0, bad ? 1 : 0, 0, 0);
    if (!fh)
        return 20;
    Puts(fh, "\2333;33mBlue\2330m\nName: ");
    pr("gcon: own type\n", 0, 0, 0, 0);
    char b[80];
    s32 n = Read(fh, b, sizeof b - 1);
    b[n > 0 ? n - (b[n - 1] == '\n') : 0] = 0;
    pr("gcon: own line %s (%ld)\n", (u32)b, (u32)n, 0, 0);
    pr("gcon: own quiet %ld\n", WaitForChar(fh, 200000) ? 1 : 0, 0, 0, 0);
    SetMode(fh, 1);
    pr("gcon: own raw\n", 0, 0, 0, 0);
    u8 k[4] = { 0 };
    n = Read(fh, k, 1);
    s32 m = Read(fh, k + 1, 1);
    pr("gcon: own key %ld %ld (%ld)\n", (u32)k[0], (u32)k[1], (u32)(n + m), 0);
    u32 sc = *(u32 *)(w + 46), left = 0;                /* wd_WScreen; Close closes the window too */
    Close(fh);
    for (u32 x = *(u32 *)(sc + 4); x; x = *(u32 *)x)
        left += x == w;
    pr("gcon: own closed %ld\n", left, 0, 0, 0);
    return 0;
}

int gmain(void)
{
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));
    Dos = lib("dos.library");
    const char *args = (const char *)C(Dos, -534, (void)0);
    if (args && args[0] == 'p')
        return print_mode();
    if (args && args[0] == 'w')
        return win_mode();
    u32 fh = Open("CON:20/30/400/120/gcon test/CLOSE", 1006);
    if (!fh) {
        pr("gcon: open BAD %ld\n", C(Dos, -132, (void)0), 0, 0, 0);
        return 20;
    }
    pr("gcon: open ok\n", 0, 0, 0, 0);
    /* "*" in a process without a CLI, its console's port set: the window just opened (23.26) */
    u8 *me = (u8 *)C(Sys, -294, _r[A1] = 0);            /* FindTask(0): pr_ConsoleTask 164, pr_CLI 172 */
    u32 cli = *(u32 *)(me + 172), ct = *(u32 *)(me + 164), *h = (u32 *)(fh << 2);
    *(u32 *)(me + 172) = 0, *(u32 *)(me + 164) = h[2];
    u32 star = Open("*", 1005);
    *(u32 *)(me + 172) = cli, *(u32 *)(me + 164) = ct;
    pr("gcon: star %ld\n", star && ((u32 *)(star << 2))[9] == h[9] && ((u32 *)(star << 2))[10] == h[10], 0, 0, 0);
    Puts(fh, "Hello from \2331;32mgcon\2330m: \23333;42mcaf\351\2330m \233" "0 p\233 p\n");
    bounds(fh);
    packets(fh);
    pr("gcon: type a line\n", 0, 0, 0, 0);
    Puts(fh, "Name: ");
    char b[80];
    s32 n = Read(fh, b, sizeof b - 1);
    b[n > 0 ? n - (b[n - 1] == '\n') : 0] = 0;
    pr("gcon: line %s (%ld)\n", (u32)b, (u32)n, 0, 0);
    SetMode(fh, 1);
    pr("gcon: raw\n", 0, 0, 0, 0);
    u8 k[4];
    n = Read(fh, k, 1);
    pr("gcon: key %ld (%ld)\n", (u32)k[0], (u32)n, 0, 0);
    n = Read(fh, k, 1);
    if (n == 1 && k[0] == 0x9B && Read(fh, k + 1, 1) == 1)
        pr("gcon: csi %lc\n", (u32)k[1], 0, 0, 0);
    else
        pr("gcon: csi BAD %ld %ld\n", (u32)k[0], (u32)n, 0, 0);
    pr("gcon: wait %ld\n", WaitForChar(fh, 300000) ? 1 : 0, 0, 0, 0);
    pr("gcon: press\n", 0, 0, 0, 0);
    s32 w = WaitForChar(fh, 20000000);
    n = w ? Read(fh, k, 1) : 0;
    pr("gcon: wait %ld %ld\n", w ? 1 : 0, (u32)k[0], 0, 0);
    SetSignal(0, SIGBREAKF_CTRL_C);
    pr("gcon: ctrl-c\n", 0, 0, 0, 0);
    int got = 0;
    for (int i = 0; i < 300 && !got; i++) {
        Delay(5);
        got = (SetSignal(0, 0) & SIGBREAKF_CTRL_C) != 0;
    }
    pr(got ? "gcon: break ok\n" : "gcon: break BAD\n", 0, 0, 0, 0);
    SetMode(fh, 0);
    u32 r = Open("KRAW:////gcon raw/AUTO", 1006);
    pr("gcon: raw open %ld\n", r ? 1 : 0, 0, 0, 0);
    if (r) {
        Puts(r, "a raw window\n");
        Delay(50);
        u8 b[4];
        u32 *q = pk_send(r, 0, 'R', b, 4), was = (u32)pk_get(0);
        Close(r);
        pr("gcon: read at close %ld\n", !was && pk_get(1) == q && q[3] == 0, 0, 0, 0);
    }
    Puts(fh, "bye\n");
    Delay(25);
    Close(fh);
    u32 wt = Open("KON:0/150/300/60/gcon wait/WAIT", 1006);
    if (wt) {
        Puts(wt, "this window stays\n");
        Close(wt);
    }
    pr("gcon: end %ld\n", wt ? 1 : 0, 0, 0, 0);
    return 0;
}
