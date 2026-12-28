/* SPDX-License-Identifier: GPL-2.0-only */
/* gcdev (DESIGN D57, docs/d57-zine-guest.md 22.9): console.device in a window of the program's own. Written in C with
 * the NDK's names and numbers (no NDK file used), built like ggfx. A window at 40,30 with an inside of 300 x 100 (37 x
 * 12 characters of topaz 8) and only CLOSEWINDOW asked for; unit 0 opened on it. Each step writes text and sequences
 * and asks where the cursor is (CSI 6n), or reads the window's pixels: "gcdev: NAME ok" or "gcdev: NAME BAD a b".
 * Then "gcdev: type" and what is typed as "gcdev: read NN NN ..." (hex); q ends it ("gcdev: end"). */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef unsigned char u8;

u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos, *Int, *Gfx;

void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
static int seq(const u8 *a, const char *b, u32 n) { while (n && *a == (u8)*b) a++, b++, n--; return !n && !*b; }

#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
#define TAG(n) (0x80000063u + (n))
static void pr(const char *f, u32 a, u32 b, u32 c)
{
    u32 v[3] = { a, b, c };
    C(Dos, -954, _r[D1] = (u32)f, _r[D2] = (u32)v);    /* VPrintf */
}
static void ok(const char *what, int good, u32 a, u32 b)
{
    pr(good ? "gcdev: %s ok\n" : "gcdev: %s BAD %ld %ld\n", (u32)what, a, b);
}

static u8 *w, *wio, *rio;               /* the window, IOStdReqs for writing and reading */
static u8 in[64];
static void put(const char *s)
{
    *(u16 *)(wio + 28) = 3, *(u32 *)(wio + 36) = 0xFFFFFFFFu, *(const char **)(wio + 40) = s;
    C(Sys, -456, _r[A1] = (u32)wio);    /* DoIO CMD_WRITE, up to the 0 */
}
static u32 get(void)
{
    *(u16 *)(rio + 28) = 2, *(u32 *)(rio + 36) = sizeof in, *(u8 **)(rio + 40) = in;
    C(Sys, -456, _r[A1] = (u32)rio);
    return *(u32 *)(rio + 32);
}
/* s written, then the cursor's place asked: is it row;col? */
static void at(const char *what, const char *s, const char *want)
{
    put(s);
    put("\2336n");
    u32 n = get();
    int g = n > 2 && in[0] == 0x9B && in[n - 1] == 'R' && seq(in + 1, want, n - 2);
    ok(what, g, in[1], in[3]);
}
static u32 pix(int cx, int cy, int dx, int dy)          /* a pixel of the character at cx, cy (from 0) */
{
    return C(Gfx, -318, _r[A1] = *(u32 *)(w + 50), _r[D0] = (u32)(*(u8 *)(w + 54) + cx * 8 + dx), _r[D1] = (u32)(*(u8 *)(w + 55) + cy * 8 + dy));
}
/* how many pixels of a character's cell have the pen */
static int count(int cx, int cy, u32 pen)
{
    int n = 0;
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++)
            n += pix(cx, cy, x, y) == pen;
    return n;
}

int gmain(void)
{
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));
    Dos = (void *)C(Sys, -552, _r[A1] = (u32)"dos.library");
    Int = (void *)C(Sys, -552, _r[A1] = (u32)"intuition.library");
    Gfx = (void *)C(Sys, -552, _r[A1] = (u32)"graphics.library");
    if (!Dos || !Int || !Gfx)
        return 20;
    u32 wt[] = { TAG(1), 40, TAG(2), 30, TAG(0x13), 300, TAG(0x14), 100, TAG(0xB), (u32)"gcdev", TAG(7), 0x200,
                 TAG(0x1E), 1, TAG(0x1F), 1, TAG(0x20), 1, TAG(0x21), 1, TAG(0x11), 500, TAG(0x12), 200, 0 };
    w = (u8 *)C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt);
    if (!w) {
        pr("gcdev: no window\n", 0, 0, 0);
        return 20;
    }
    u32 port = C(Sys, -666);
    wio = (u8 *)C(Sys, -654, _r[A0] = port, _r[D0] = 48), rio = (u8 *)C(Sys, -654, _r[A0] = port, _r[D0] = 48);
    *(u32 *)(wio + 36) = 136, *(u8 **)(wio + 40) = w;
    s32 e = (s32)C(Sys, -444, _r[A0] = (u32)"console.device", _r[D0] = 0, _r[A1] = (u32)wio, _r[D1] = 0);
    ok("opened", !e, (u32)e, 0);
    if (e)
        return 20;
    *(u32 *)(rio + 20) = *(u32 *)(wio + 20), *(u32 *)(rio + 24) = *(u32 *)(wio + 24);
    u8 *cu = *(u8 **)(wio + 24);
    ok("unit", *(u8 **)(cu + 34) == w && *(u16 *)(cu + 42) == 36 && *(u16 *)(cu + 44) == 11 && *(u16 *)(cu + 46) == 8 && *(u16 *)(cu + 48) == 8,
       *(u16 *)(cu + 42), *(u16 *)(cu + 44));
    ok("cursor block", count(0, 0, pix(5, 5, 0, 0)) == 0, (u32)count(0, 0, 0), 0);
    put("\2330 q");
    u32 n = get();
    ok("bounds", seq(in, "\2331;1;12;37 r", n), n, in[5]);
    at("text", "ab\ncd", "2;3");
    at("tab", "\r\t", "2;9");
    at("place", "\23310;20H", "10;20");
    at("moves", "\2332A\2333C\2331B\2335D", "9;18");
    at("next line", "\2332E", "11;1");
    put("\2333");                       /* a sequence in two writes */
    at("split sequence", "C", "11;4");
    at("wrap", "\0142345678901234567890123456789012345678xy", "2;3");
    at("no wrap", "\014\233?7l1234567890123456789012345678901234567890\233?7h", "1;37");
    at("bottom", "\23312;5H\n\n", "12;1");
    at("tab stops", "\r\2335W12\2330W\r\t", "12;3");
    put("\033c");                       /* everything as at the start */
    at("reset", "\t", "1;9");
    /* the picture: pens, inverse, erase, insert, scroll */
    u32 p0 = pix(20, 9, 0, 0), p1;      /* (the ground's and the text's pen on this desktop) */
    put("\014\2330 p\23332;43mA\2330m \2337mB\2330m\2331mC\2330mC");
    ok("colours", count(0, 0, 2) > 8 && count(0, 0, 3) > 8 && count(0, 0, 2) + count(0, 0, 3) == 64, (u32)count(0, 0, 2), (u32)count(0, 0, 3));
    p1 = pix(2, 0, 7, 7);
    ok("inverse", p1 != p0 && count(2, 0, p1) > 24 && count(2, 0, p0) > 8, (u32)count(2, 0, p1), (u32)count(2, 0, p0));
    ok("bold", count(3, 0, p1) > count(4, 0, p1), (u32)count(3, 0, p1), (u32)count(4, 0, p1));
    int a = count(0, 0, 2);
    put("\2331;1H\2332@");
    ok("insert", count(2, 0, 2) == a && count(0, 0, p0) == 64, (u32)count(2, 0, 2), (u32)count(0, 0, p0));
    put("\2332P");
    ok("delete", count(0, 0, 2) == a, (u32)count(0, 0, 2), 0);
    put("\233L");
    ok("insert line", count(0, 1, 2) == a && count(0, 0, p0) == 64, (u32)count(0, 1, 2), 0);
    put("\233S");
    ok("scroll", count(0, 0, 2) == a, (u32)count(0, 0, 2), 0);
    put("\2331;3H\233K");
    ok("erase", count(2, 0, p0) == 64 && count(0, 0, 2) == a, (u32)count(2, 0, 0), 0);
    put("\014\233 p");
    ok("clear", count(0, 0, p0) == 0 && count(1, 0, p0) == 64, (u32)count(0, 0, p0), (u32)count(1, 0, p0));
    /* a read that waits, taken back */
    *(u16 *)(rio + 28) = 2, *(u32 *)(rio + 36) = sizeof in, *(u8 **)(rio + 40) = in;
    C(Sys, -462, _r[A1] = (u32)rio);    /* SendIO */
    u32 busy = C(Sys, -468, _r[A1] = (u32)rio);
    C(Sys, -480, _r[A1] = (u32)rio);
    e = (s32)C(Sys, -474, _r[A1] = (u32)rio);
    ok("abort", !busy && e == -2, busy, (u32)e);
    static u32 km[8];                   /* CD_ASKKEYMAP: keymap.library's KeyMap, copied (23.15) */
    *(u16 *)(wio + 28) = 9, *(u32 *)(wio + 36) = 32, *(u32 **)(wio + 40) = km;
    C(Sys, -456, _r[A1] = (u32)wio);    /* DoIO */
    ok("keymap", !*(u8 *)(wio + 31) && km[0] && *(u8 *)(km[0] + 1) == 1 && (((u32 *)km[1])[1] & 0xFFFF) == 0x2131,
       *(u8 *)(wio + 31), km[0]);
    put("\23312{");                     /* a new size reported */
    C(Int, -288, _r[A0] = (u32)w, _r[D0] = 40, _r[D1] = 24);
    n = get();
    ok("size report", n > 5 && in[0] == 0x9B && in[1] == '1' && in[2] == '2' && in[3] == ';' && in[n - 1] == '|' &&
       *(u16 *)(cu + 42) == 41 && *(u16 *)(cu + 44) == 14, *(u16 *)(cu + 42), *(u16 *)(cu + 44));
    put("\23312}\014type:");
    pr("gcdev: type\n", 0, 0, 0);
    for (int run = 1; run;) {
        n = get();
        pr("gcdev: read", 0, 0, 0);
        for (u32 i = 0; i < n; i++) {
            pr(" %02lx", in[i], 0, 0);
            if (in[i] == 'q')
                run = 0;
        }
        pr("\n", 0, 0, 0);
        in[n < 63 ? n : 63] = 0;
        put((char *)in);
    }
    C(Sys, -450, _r[A1] = (u32)wio);    /* CloseDevice */
    C(Int, -72, _r[A0] = (u32)w);
    pr("gcdev: end\n", 0, 0, 0);
    return 0;
}
