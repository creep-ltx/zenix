/* SPDX-License-Identifier: GPL-2.0-only */
/* gexe (DESIGN D57, docs/d57-zine-guest.md 22.5): commands from an Amiga program. Built like gplay. Each check says
 * "gexe: NAME ok" or "gexe: NAME FAILED" with its numbers:
 *  code     SystemTagList's return code is the program's (itself, `gexe rc 7`)
 *  args     the quotes and the redirection of the line reach it (`gexe say "two  words" >T:gexe.out`)
 *  folder   it runs in the caller's current directory
 *  unknown  a name that is nothing: -1 from SystemTagList, DOSFALSE from Execute, IoErr 205
 *  cpu      CPU's line, and 0 or 5 for its CHECK
 *  notours  a command of AmigaOS's that is not run: 20 from SystemTagList, never 0
 *  lha      "c:lha >nil: x -q "FILE"" unpacks into the current directory (as HippoPlayer asks)
 *  delete   "c:delete FOLDER ALL QUIET" takes it away; "delete T: ALL" is refused and T: stays
 *  script   Execute of a file: an Assign, then a program whose code is lost; the assign is there after it
 *  async    SYS_Asynch comes back before the program ends (`gexe slow`), which writes its file later
 *  goes on  timer.device's clock and another process run while the caller waits
 *  cli      FindCliProc(1) is this process, MaxCli 1
 *  open     workbench.library's OpenWorkbenchObjectA (23.10): gexe started as from an icon with a file's (it writes the
 *           name it got to T:gexe.wb); a name that is nothing: FALSE, IoErr 205
 * `gexe alert`: DisplayAlert, its answer printed. `gexe rc N`, `gexe say TEXT`, `gexe slow`: what the checks start */
typedef unsigned int u32;
typedef int s32;
typedef unsigned char u8;
u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos, *Int;
void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
static void pr(const char *f, u32 a, u32 b, u32 c)
{
    u32 v[3] = { a, b, c };
    C(Dos, -954, _r[D1] = (u32)f, _r[D2] = (u32)v);     /* VPrintf */
}
static void say(const char *n, int ok, u32 a, u32 b)
{
    pr(ok ? "gexe: %s ok (%ld %ld)\n" : "gexe: %s FAILED (%ld %ld)\n", (u32)n, a, b);
}
static void *lib(const char *n) { return (void *)C(Sys, -552, _r[A1] = (u32)n, _r[D0] = 37); }
static void Delay(u32 t) { C(Dos, -198, _r[D1] = t); }
static u32 sys(const char *c, const u32 *t) { return C(Dos, -606, _r[D1] = (u32)c, _r[D2] = (u32)t); }
static u32 execute(const char *c) { return C(Dos, -222, _r[D1] = (u32)c); }
static u32 ioerr(void) { return C(Dos, -132, (void)0); }
static u32 lock(const char *n) { return C(Dos, -84, _r[D1] = (u32)n, _r[D2] = (u32)-2); }
static void unlock(u32 l) { C(Dos, -90, _r[D1] = l); }
static int there(const char *n) { u32 l = lock(n); if (l) unlock(l); return l != 0; }
static void put(const char *n, const char *s)
{
    u32 f = C(Dos, -30, _r[D1] = (u32)n, _r[D2] = 1006), l = 0;
    while (s[l])
        l++;
    C(Dos, -48, _r[D1] = f, _r[D2] = (u32)s, _r[D3] = l);
    C(Dos, -36, _r[D1] = f);
}
static u32 get(const char *n, char *b, u32 len)
{
    u32 f = C(Dos, -30, _r[D1] = (u32)n, _r[D2] = 1005), g = 0;
    if (f) {
        g = C(Dos, -42, _r[D1] = f, _r[D2] = (u32)b, _r[D3] = len - 1);
        C(Dos, -36, _r[D1] = f);
    }
    if ((s32)g < 0)
        g = 0;
    b[g] = 0;
    return g;
}
static int begins(const char *s, const char *w) { while (*w) if (*s++ != *w++) return 0; return 1; }

static volatile u32 beats, stop;
static void other(void) { while (!stop) { beats++; Delay(5); } stop = 2; }

static const u8 atext[] = "\0\20\20gexe: an alert's first line\0\1\0\20\40and 100% of its second\0";
u32 gmain(void)
{
    static char b[200];
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));
    Dos = lib("dos.library");
    Int = lib("intuition.library");
    u32 me = C(Sys, -294, (void)0);
    if (!*(u32 *)(me + 172)) {          /* no pr_CLI: from an icon, its second argument's name written down */
        C(Sys, -384, _r[A0] = me + 92);
        u32 m = C(Sys, -372, _r[A0] = me + 92);
        const u32 *wa = *(const u32 **)(m + 36);
        if (*(u32 *)(m + 28) == 2 && C(Dos, -402, _r[D1] = wa[2], _r[D2] = (u32)b, _r[D3] = sizeof b)) {
            C(Dos, -882, _r[D1] = (u32)b, _r[D2] = wa[3], _r[D3] = sizeof b);
            if (C(Sys, -330, _r[D0] = 31) != 31)        /* AllocSignal: every signal is the program's (d57 25) */
                b[0] = '?';
            put("T:gexe.wb", b);
        }
        C(Sys, -378, _r[A1] = m);
        return 0;
    }
    const char *a = (const char *)C(Dos, -534, (void)0);
    if (begins(a, "rc "))
        return (u32)(a[3] - '0');
    if (begins(a, "say ")) {
        pr("said %s", (u32)a + 4, 0, 0);
        return 0;
    }
    if (begins(a, "slow")) {
        Delay(100);
        put("T:gexe.slow", "late\n");
        return 0;
    }
    if (begins(a, "alert")) {
        pr("gexe: alert answered %ld\n", C(Int, -90, _r[D0] = 0, _r[A0] = (u32)atext, _r[D1] = 50), 0, 0);
        return 0;
    }
    u32 r = sys("PROGDIR:gexe rc 7", 0);
    say("code", r == 7, r, 0);
    r = sys("PROGDIR:gexe >T:gexe.out say \"two  words\"", 0);
    get("T:gexe.out", b, sizeof b);
    say("args", !r && begins(b, "said \"two  words\"\n"), r, (u32)b[5]);
    C(Dos, -120, _r[D1] = (u32)"T:gexe.dir");           /* CreateDir */
    u32 l = lock("T:gexe.dir"), was = C(Dos, -126, _r[D1] = l);
    r = sys("PROGDIR:gexe >here say x", 0);
    say("folder", !r && there("T:gexe.dir/here"), r, 0);
    r = sys("c:lha >nil: x -IqmMNQw \"Zenix:tests/zine/gexe.lha\"", 0);
    C(Dos, -126, _r[D1] = was);
    unlock(l);
    say("lha", !r && there("T:gexe.dir/sub/deep/x.txt"), r, 0);
    r = sys("nosuchcommand x", 0);
    u32 e = ioerr(), x = execute("nosuchcommand x");
    say("unknown", r == (u32)-1 && e == 205 && !x && ioerr() == 205, r, e);
    r = sys("c:format drive df0: name x", 0);
    say("notours", r == 20, r, 0);
    r = sys("cpu >T:gexe.cpu check 68020", 0);
    x = sys("C:CPU >nil: Check MMU", 0);
    get("T:gexe.cpu", b, sizeof b);
    say("cpu", !r && x == 5 && begins(b, "System: 680"), r, x);
    r = sys("c:delete T: ALL", 0);
    x = execute("c:delete T:gexe.dir ALL QUIET");
    say("delete", r == 20 && x && there("T:") && there("T:gexe.out") && !there("T:gexe.dir"), r, x);
    put("T:gexe.script", "; a comment\nassign GEXE: T:\nPROGDIR:gexe >GEXE:gexe.two say x\n");
    x = execute("execute T:gexe.script");
    say("script", x && there("GEXE:gexe.two"), x, 0);
    static const u32 as[] = { 0x80000023, 1, 0 };
    r = sys("PROGDIR:gexe slow", as);
    x = (u32)there("T:gexe.slow");
    for (int i = 0; i < 30 && !there("T:gexe.slow"); i++)
        Delay(25);
    say("async", !r && !x && there("T:gexe.slow"), r, x);
    const u32 np[] = { 0x800003EB, (u32)other, 0x800003F4, (u32)"beats", 0 };
    C(Dos, -498, _r[D1] = (u32)np);
    Delay(10);
    u32 b0 = beats;
    r = sys("PROGDIR:gexe slow", 0);
    say("goes on", !r && beats >= b0 + 10, beats, b0);
    stop = 1;
    while (stop != 2)
        Delay(5);
    x = C(Dos, -546, _r[D1] = 1);
    say("cli", x == C(Sys, -294, (void)0) && C(Dos, -552, (void)0) == 1 && !C(Dos, -546, _r[D1] = 2), x, 0);
    void *wb = lib("workbench.library");
    l = lock("T:");
    const u32 wt[] = { 0x8000A010, l, 0x8000A011, (u32)"gexe.script", 0 };      /* WBOPENA_ArgLock, WBOPENA_ArgName */
    r = wb ? C(wb, -96, _r[A0] = (u32)"PROGDIR:gexe", _r[A1] = (u32)wt) : 0;
    unlock(l);
    for (int i = 0; i < 30 && !get("T:gexe.wb", b, sizeof b); i++)
        Delay(25);
    u32 bl = 0;
    while (b[bl])
        bl++;
    x = wb ? C(wb, -96, _r[A0] = (u32)"T:gexe.nosuch", _r[A1] = 0) : 1;
    say("open", r && !x && ioerr() == 205 && bl > 12 && begins(b + bl - 11, "gexe.script"), r, bl);
    static const char *const gone[] = { "T:gexe.wb", "T:gexe.cpu", "T:gexe.out", "T:gexe.slow", "T:gexe.script", "T:gexe.two", 0 };
    for (int i = 0; gone[i]; i++)
        C(Dos, -72, _r[D1] = (u32)gone[i]);
    return 0;
}
