/* SPDX-License-Identifier: GPL-2.0-only */
/* gcalls (DESIGN D57, docs/d57-zine-guest.md 22.7): the further exec, dos, graphics and intuition calls (gmore.c,
 * gdosm.c). Written in C with the NDK's names and numbers (no NDK file used), built like ggfx. No window: it draws in a
 * BitMap of its own and reads it with ReadPixel; its files are in T:. One line a check, "gcalls: NAME ok" or
 * "gcalls: NAME BAD a b"; "gcalls: end" at the end. RunCommand runs PROGDIR:ghello. */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef short s16;
typedef unsigned char u8;

u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos, *Int, *Gfx;
static int drawing;             /* "draw": the drawing checks alone, for the whole-machine mode (d29 16.25) */

void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
static u32 len(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
static int seq(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static int differ(const char *a, const char *b, u32 n) { while (n && *a == *b) a++, b++, n--; return n != 0; }
static int ends(const char *a, const char *b) { return len(a) >= len(b) && seq(a + len(a) - len(b), b); }

#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
static void pr(const char *f, u32 a, u32 b, u32 c)
{
    u32 v[3] = { a, b, c };
    C(Dos, -954, _r[D1] = (u32)f, _r[D2] = (u32)v);    /* VPrintf */
}
/* to exec's debug output (RawPutChar) */
static void raw(const char *s)
{
    while (*s)
        C(Sys, -516, _r[D0] = (u32)(unsigned char)*s++);
}
static void ok(const char *what, int good, u32 a, u32 b)
{
    pr(good ? "gcalls: %s ok\n" : "gcalls: %s BAD %ld %ld\n", (u32)what, a, b);
}
static u32 open(const char *n, u32 mode) { return C(Dos, -30, _r[D1] = (u32)n, _r[D2] = mode); }
static void close(u32 fh) { if (fh) C(Dos, -36, _r[D1] = fh); }
static void put(u32 fh, const char *s, u32 n) { C(Dos, -48, _r[D1] = fh, _r[D2] = (u32)s, _r[D3] = n); }
static s32 get(u32 fh, char *b, u32 n) { return (s32)C(Dos, -42, _r[D1] = fh, _r[D2] = (u32)b, _r[D3] = n); }
static void unlock(u32 l) { if (l) C(Dos, -90, _r[D1] = l); }
static u32 ioerr(void) { return C(Dos, -132); }

static void nothing(void) {}

/* AmigaOS 3.2's Palette (23.15): a list view's rows drawn by GTLV_CallBack, the image classes leaving the RastPort's
 * pens as they were, a window without a place on a screen of its own */
u32 lv_n, lv_b[2];
__asm__(".text\n.globl lv_cb\nlv_cb: addq.l #1,lv_n\n cmp.l #0x202,(%a1)\n bne.s 1f\n move.l 12(%a1),lv_b\n move.l 16(%a1),lv_b+4\n1: moveq #0,%d0\n rts\n");
extern void lv_cb(void);
static u32 sl_n;
static s32 sl_disp(u8 *g, s32 v) { sl_n++; return g ? v * 1000 + 600 : 0; }
static void check_palette(void)
{
    static u32 st[] = { 0x80000023u, 320, 0x80000024u, 200, 0x80000025u, 2, 0 }, wt[] = { 0x80000070u, 0, 0x80000066u, 200, 0x80000067u, 100, 0x8000006Cu, 0, 0 };
    static u32 hook[5], hd[3], nd[3][4], ng[8], lt[] = { 0x80080006u, 0, 0x80080000u + 79, 12, 0x80080000u + 83, 0, 0 };
    void *Gt = (void *)C(Sys, -552, _r[A1] = (u32)"gadtools.library", _r[D0] = 0);
    u32 s = C(Int, -612, _r[A0] = 0, _r[A1] = (u32)st), dri = s ? C(Int, -690, _r[A0] = s) : 0, vi = s ? C(Gt, -126, _r[A0] = s) : 0;
    static u32 list, *lp = &list;
    u32 g = C(Gt, -114, _r[A0] = (u32)lp);
    hook[2] = (u32)lv_cb, hd[0] = (u32)nd[0], hd[1] = 0, hd[2] = (u32)nd[2];
    for (int i = 0; i < 3; i++)         /* an exec list of three: "row" */
        nd[i][0] = i < 2 ? (u32)nd[i + 1] : (u32)&hd[1], nd[i][1] = i ? (u32)nd[i - 1] : (u32)hd, *(u32 *)((u8 *)nd[i] + 10) = (u32)"row";
    ((u16 *)ng)[0] = 10, ((u16 *)ng)[1] = 20, ((u16 *)ng)[2] = 100, ((u16 *)ng)[3] = 40, *(u32 *)((u8 *)ng + 22) = vi;
    lt[1] = (u32)hd, lt[5] = (u32)hook;
    g = C(Gt, -30, _r[D0] = 4, _r[A0] = g, _r[A1] = (u32)ng, _r[A2] = (u32)lt);
    static u32 sg[8], slt[] = { 0x80080000u + 40, 9, 0x80080000u + 42, (u32)"%6lD", 0x80080000u + 41, 6, 0x80080000u + 44, 0, 0 };
    ((u16 *)sg)[0] = 100, ((u16 *)sg)[1] = 70, ((u16 *)sg)[2] = 80, ((u16 *)sg)[3] = 10, *(u32 *)((u8 *)sg + 22) = vi;
    slt[7] = (u32)sl_disp;
    g = C(Gt, -30, _r[D0] = 11, _r[A0] = g, _r[A1] = (u32)sg, _r[A2] = (u32)slt);
    static u32 hg[8];                   /* TEXT_KIND, NG_HIGHLABEL | PLACETEXT_IN: only its label, in the middle (29.32) */
    ((u16 *)hg)[0] = 120, ((u16 *)hg)[1] = 30, ((u16 *)hg)[2] = 60, ((u16 *)hg)[3] = 12, hg[2] = (u32)"HH", *(u32 *)((u8 *)hg + 18) = 0x30, *(u32 *)((u8 *)hg + 22) = vi;
    g = C(Gt, -30, _r[D0] = 13, _r[A0] = g, _r[A1] = (u32)hg, _r[A2] = 0);
    wt[1] = s, wt[7] = list;
    u32 w = s && g ? C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt) : 0, rp = w ? *(u32 *)(w + 50) : 0;
    ok("window place", w && *(s16 *)(w + 4) == 0 && *(s16 *)(w + 6) == *(u8 *)(s + 30) + 1, w ? *(u16 *)(w + 6) : 0, w);
    ok("list callback", lv_n == 3 && (lv_b[1] & 0xFFFF) - (lv_b[0] & 0xFFFF) == 11, lv_n, lv_b[1]);
    u32 ink = 0, out = 0;               /* " 9,600" in the 48 pixels left of the slider, 8 from it; none in the first 8 */
    for (int y = 71; rp && y < 79; y++)
        for (int x = 40; x < 100; x++)
            if (C(Gfx, -318, _r[A1] = rp, _r[D0] = (u32)x, _r[D1] = (u32)y) == *(u16 *)(*(u32 *)(dri + 4) + 4))
                x >= 52 && x < 92 ? ink++ : out++;
    u32 hin = 0, hout = 0;
    for (int y = 30; rp && y < 42; y++)
        for (int x = 120; x < 180; x++)
            if (C(Gfx, -318, _r[A1] = rp, _r[D0] = (u32)x, _r[D1] = (u32)y) == *(u16 *)(*(u32 *)(dri + 4) + 16))
                x >= 142 && x < 158 ? hin++ : hout++;
    ok("label inside", hin > 30 && !hout, hin, hout);
    ok("slider level", sl_n && ink > 40 && !out, ink, out);
    /* a list view with GTLV_ShowSelected's string gadget: whole rows, the string right under them with the chosen row's
     * text; one of another width refused (23.18, as AmigaOS 3.2.1) */
    static u32 none, *np = &none, tt[] = { 0x80080000u + 6, 0, 0x80080000u + 53, 0, 0x80080000u + 54, 1, 0 };
    tt[1] = (u32)hd;
    u32 c = C(Gt, -114, _r[A0] = (u32)np);
    ((u16 *)sg)[0] = 100, ((u16 *)sg)[1] = 70, ((u16 *)sg)[2] = 160, ((u16 *)sg)[3] = 14;
    u32 e = tt[3] = C(Gt, -30, _r[D0] = 12, _r[A0] = c, _r[A1] = (u32)sg, _r[A2] = 0);
    ((u16 *)ng)[2] = 160, ((u16 *)ng)[3] = 41;
    u32 lv = C(Gt, -30, _r[D0] = 4, _r[A0] = e, _r[A1] = (u32)ng, _r[A2] = (u32)tt);
    const char *et = e ? *(const char **)*(u32 *)(e + 34) : "";
    ok("list with its text", lv && *(u16 *)(lv + 10) == 20 && *(u16 *)(e + 4) == 16 && *(u16 *)(e + 6) == 43 && et[0] == 'r' && et[2] == 'w',
       lv ? *(u16 *)(lv + 10) : 0, e ? *(u32 *)(e + 4) : 0);
    ((u16 *)ng)[2] = 150;
    ok("list text's width", lv && !C(Gt, -30, _r[D0] = 4, _r[A0] = lv, _r[A1] = (u32)ng, _r[A2] = (u32)tt), lv, 0);
    C(Gt, -36, _r[A0] = none);
    void *Df = (void *)C(Sys, -552, _r[A1] = (u32)"diskfont.library", _r[D0] = 0);
    u32 need = Df ? C(Df, -36, _r[A0] = 0, _r[D0] = 0, _r[D1] = 3) : 0, m = need ? C(Sys, -198, _r[D0] = need, _r[D1] = 1) : 0;
    u32 left = m ? C(Df, -36, _r[A0] = m, _r[D0] = need, _r[D1] = 3) : 1;
    ok("fonts' room", need > 20 && !left && *(u16 *)m > 1, need, left);      /* asked without a buffer, then with one that size */
    if (m)
        C(Sys, -210, _r[A1] = m, _r[D0] = need);
    int na = 0;
    if (C(Dos, -612, _r[D1] = (u32)"many", _r[D2] = C(Dos, -84, _r[D1] = (u32)"SYS:", _r[D2] = (u32)-2)))
        for (int i = 0; i < 9; i++)
            na += C(Dos, -630, _r[D1] = (u32)"many", _r[D2] = C(Dos, -84, _r[D1] = (u32)"SYS:", _r[D2] = (u32)-2)) != 0;
    C(Dos, -612, _r[D1] = (u32)"many", _r[D2] = 0);
    ok("ten folders", na == 9, (u32)na, 0);
    u32 it[] = { 0x80020000u + 11, 1, 0x80020000u + 0x18, 0, 0 };     /* SYSIA_Which ZOOMIMAGE, SYSIA_DrawInfo */
    it[3] = dri;
    u32 im = C(Int, -636, _r[A0] = 0, _r[A1] = (u32)"sysiclass", _r[A2] = (u32)it);
    if (rp && im) {
        C(Gfx, -342, _r[A1] = rp, _r[D0] = 3), C(Gfx, -348, _r[A1] = rp, _r[D0] = 2), C(Gfx, -354, _r[A1] = rp, _r[D0] = 0);
        C(Gfx, -240, _r[A1] = rp, _r[D0] = 7, _r[D1] = 9);
        C(Int, -618, _r[A0] = rp, _r[A1] = im, _r[D0] = 120, _r[D1] = 30, _r[D2] = 0, _r[A2] = dri);
    }
    ok("image keeps pens", rp && im && *(u8 *)(rp + 25) == 3 && *(u8 *)(rp + 26) == 2 && *(u8 *)(rp + 28) == 0 && *(u32 *)(rp + 36) == 0x70009, im, rp ? *(u8 *)(rp + 28) : 9);
    if (im) C(Int, -642, _r[A0] = im);
    if (w) C(Int, -72, _r[A0] = w);
    C(Gt, -36, _r[A0] = list);
    if (vi) C(Gt, -132, _r[A0] = vi);
    if (s) C(Int, -696, _r[A0] = s, _r[A1] = dri), C(Int, -66, _r[A0] = s);
}
/* the display database and keymap.library's KeyMap against what AmigaOS 3.2.1 gives on a PAL A1200 (23.15) */
static void check_modes(void)
{
    static const u32 want[][2] = { { 0x21000, 0x1CEBE0 }, { 0x29000, 0x1CEBE0 }, { 0x29004, 0x1CEBE1 }, { 0x21800, 0x1CEAE8 },
                                   { 0x21080, 0x1CFAE0 }, { 0x29804, 0x1DEAE9 } };
    static u8 b[96];
    u32 bad = 0, fl = 0;
    for (int i = 0; i < 6; i++) {
        u32 n = C(Gfx, -756, _r[A0] = 0, _r[A1] = (u32)b, _r[D0] = 56, _r[D1] = 0x80000000u, _r[D2] = want[i][0]);
        if (n != 48 || *(u32 *)(b + 18) != want[i][1])
            bad = want[i][0], fl = *(u32 *)(b + 18);
    }
    ok("mode flags", !bad, bad, fl);
    u32 n = C(Gfx, -756, _r[A0] = 0, _r[A1] = (u32)b, _r[D0] = 96, _r[D1] = 0x80002000u, _r[D2] = 0x29000);
    const u8 *gb = (const u8 *)Gfx, *ms = *(const u8 **)(gb + 398);     /* GfxBase->default_monitor */
    ok("graphics base", *(u16 *)(gb + 206) == 0x14 && *(u16 *)(gb + 216) == 256 && *(u16 *)(gb + 218) == 640 && ms &&
       *(const u8 **)(gb + 384) == ms && *(u16 *)(ms + 34) == 312 && *(u16 *)(ms + 36) == 226 && seq(*(const char **)(ms + 10), "pal.monitor"),
       *(u16 *)(gb + 206), *(u16 *)(gb + 216));
    ok("monitor info", n == 88 && *(const u8 **)(b + 16) == ms && *(u32 *)(b + 84) == 0x29000 && *(u16 *)(b + 36) == 312 && *(u16 *)(b + 38) == 226 && *(u16 *)(b + 40) == 29, *(u16 *)(b + 36), *(u16 *)(b + 38));
    static const u32 best[][6] = {      /* width, height, depth, flags that must be, the source mode; the answer */
        { 0, 0, 0, 0, 0, 0x29000 }, { 320, 200, 5, 0, 0, 0x21000 }, { 320, 256, 6, 8, 0, 0x21800 }, { 640, 512, 0, 0, 0, 0x29004 },
        { 640, 480, 4, 0, 0, 0x29004 }, { 320, 256, 0, 0, 0, 0x21000 }, { 800, 600, 0, 0, 0, 0x29004 },
        { 0, 0, 0, 0, 0x29000, 0x29000 }, { 0, 0, 0, 0, 0x29004, 0x29004 } };
    bad = 0;
    for (int i = 0; i < 9; i++) {
        u32 t[11], k = 0;
        const u32 *w = best[i];
        if (w[0]) t[k++] = 0x80000004u, t[k++] = w[0], t[k++] = 0x80000005u, t[k++] = w[1];
        if (w[2]) t[k++] = 0x80000008u, t[k++] = w[2];
        if (w[3]) t[k++] = 0x80000001u, t[k++] = w[3];
        if (w[4]) t[k++] = 0x8000000Au, t[k++] = w[4];
        t[k] = 0;
        n = C(Gfx, -1050, _r[A0] = (u32)t);
        if (n != w[5])
            bad = (u32)i + 1, fl = n;
    }
    ok("best mode", !bad, bad, fl);
    u32 kl = C(Sys, -552, _r[D0] = 36, _r[A1] = (u32)"keymap.library"), *km = kl ? (u32 *)C((void *)kl, -36, _r[D0] = 0) : 0;
    const u8 *ty = km ? (const u8 *)km[0] : 0, *hi = km ? (const u8 *)km[4] : 0;
    const u32 *lm = km ? (const u32 *)km[1] : 0, *hm = km ? (const u32 *)km[5] : 0;
    const u8 *up = hm ? (const u8 *)hm[0x0C] : 0;       /* cursor up: a string key */
    ok("keymap", km && ty[1] == 1 && (lm[1] & 0xFFFF) == 0x2131 && ty[0x20] == 7 && (lm[0x20] & 0xFFFF) == 0x4161 &&
       ty[0x0E] == 0x80 && ty[0x0F] == 0 && lm[0x0F] == '0' && hi[1] == 0 && hm[1] == 8 && hi[4] == 4 && hm[4] == 0x0A0D &&
       hi[0x0C] == 0x41 && up[0] == 2 && up[up[1]] == 0x9B && up[up[1] + 1] == 'A' && up[2] == 2 && up[up[3] + 1] == 'T' &&
       ((const u8 *)km[2])[4] == 0xFF && ((const u8 *)km[2])[0] == 0, km ? ty[0x20] : 0, km ? lm[0x20] : 0);
}

static void check_exec(void)
{
    static const u16 tab[] = { 0x0100, 0x1111, 0x2222, 0x3333, 0x4444, 0x9014, 0xBEEF, 0 };
    static u32 m[8];                    /* two longs, then a word at 20 */
    m[7] = 5;
    C(Sys, -78, _r[A1] = (u32)tab, _r[A2] = (u32)m, _r[D0] = 28);
    ok("initstruct", m[0] == 0x11112222 && m[1] == 0x33334444 && m[2] == 0 && *(u16 *)((u8 *)m + 20) == 0xBEEF && m[7] == 5,
       m[0], m[5]);
    static u16 jt[8];
    u32 fn[3] = { (u32)nothing, (u32)nothing, 0xFFFFFFFFu };
    u32 n = C(Sys, -90, _r[A0] = (u32)(jt + 6), _r[A1] = (u32)fn, _r[A2] = 0);
    ok("makefunctions", n == 12 && jt[3] == 0x4EF9 && *(u32 *)(jt + 4) == (u32)nothing && jt[0] == 0x4EF9, n, jt[3]);
    static u8 sem[46];
    *(const char **)(sem + 10) = "gcalls sem";
    u32 none = C(Sys, -594, _r[A1] = (u32)"gcalls sem");
    C(Sys, -600, _r[A1] = (u32)sem);
    u32 f = C(Sys, -594, _r[A1] = (u32)"gcalls sem");
    u32 port = C(Sys, -666);            /* CreateMsgPort */
    static u8 bid[24];
    *(u32 *)(bid + 14) = port, *(u16 *)(bid + 18) = 24;
    C(Sys, -540, _r[A0] = (u32)sem, _r[A1] = (u32)bid);         /* Procure */
    u32 got = C(Sys, -372, _r[A0] = port);
    int had = *(s16 *)(sem + 14) == 1;
    C(Sys, -546, _r[A0] = (u32)sem, _r[A1] = (u32)bid);         /* Vacate */
    C(Sys, -606, _r[A1] = (u32)sem);
    ok("semaphores", !none && f == (u32)sem && got == (u32)bid && had && *(s16 *)(sem + 14) == 0 &&
       !C(Sys, -594, _r[A1] = (u32)"gcalls sem"), f, got);
    C(Sys, -672, _r[A0] = port);
    s32 a = (s32)C(Sys, -342, _r[D0] = 0xFFFFFFFFu), b = (s32)C(Sys, -342, _r[D0] = (u32)a), c = (s32)C(Sys, -342, _r[D0] = 9);
    C(Sys, -348, _r[D0] = (u32)a), C(Sys, -348, _r[D0] = 9);
    ok("traps", a >= 0 && b == -1 && c == 9 && (s32)C(Sys, -342, _r[D0] = 9) == 9, (u32)a, (u32)c);
    C(Sys, -348, _r[D0] = 9);
}

static void check_dates(void)
{
    static const char *const want[4] = { "27-Dec-26", "26-12-27", "12-27-26", "27-12-26" };
    static u8 dt[26];
    static char sd[16], sx[16], st[16];
    int good = 1;
    for (int f = 0; f < 4; f++) {
        *(u32 *)dt = 17892, *(u32 *)(dt + 4) = 9 * 60 + 5, *(u32 *)(dt + 8) = 7 * 50;
        dt[12] = (u8)f, dt[13] = 0;
        *(char **)(dt + 14) = sd, *(char **)(dt + 18) = sx, *(char **)(dt + 22) = st;
        u32 r = C(Dos, -744, _r[D1] = (u32)dt);
        if (!r || !seq(sd, "Sunday") || !seq(sx, want[f]) || !seq(st, "09:05:07")) {
            pr("gcalls: format %ld gave %s %s\n", (u32)f, (u32)sx, (u32)st);
            good = 0;
        }
        *(u32 *)dt = *(u32 *)(dt + 4) = *(u32 *)(dt + 8) = 0;
        r = C(Dos, -750, _r[D1] = (u32)dt);     /* StrToDate: the same date back */
        good = good && r && *(u32 *)dt == 17892 && *(u32 *)(dt + 4) == 545 && *(u32 *)(dt + 8) == 350;
    }
    ok("dates", good, *(u32 *)dt, *(u32 *)(dt + 4));
    *(u32 *)(dt + 14) = 0x19000B96, *(u32 *)(dt + 22) = 0x7F000001, sx[0] = 0;
    ok("a date to nowhere", C(Dos, -744, _r[D1] = (u32)dt) && sx[0], *(u32 *)dt, 0);    /* (fields never set: TMD) */
    *(char **)(dt + 14) = sd, *(char **)(dt + 22) = st;
    *(const char **)(dt + 18) = "12-Foo-26", dt[12] = 0;
    ok("date refused", !C(Dos, -750, _r[D1] = (u32)dt), 0, 0);
    u32 now[3];
    C(Dos, -192, _r[D1] = (u32)now);
    *(const char **)(dt + 18) = "yesterday", *(u32 *)(dt + 22) = 0;
    u32 r = C(Dos, -750, _r[D1] = (u32)dt);
    ok("yesterday", r && *(u32 *)dt == now[0] - 1, *(u32 *)dt, now[0]);
}

static void check_items(void)
{
    static const char line[] = "  name \"two *\"words\" x=5\n";
    static const struct { s32 r; const char *s; } want[] = { { 1, "name" }, { 2, "two \"words" }, { 1, "x" }, { -2, "" }, { 1, "5" }, { 0, "" } };
    u32 cs[3] = { (u32)line, sizeof line - 1, 0 };
    char b[20];
    int i;
    s32 r = 0;
    for (i = 0; i < 6; i++) {
        r = (s32)C(Dos, -810, _r[D1] = (u32)b, _r[D2] = sizeof b, _r[D3] = (u32)cs);
        if (r != want[i].r || !seq(b, want[i].s))
            break;
    }
    ok("readitem", i == 6, (u32)i, (u32)r);
    s32 at = 0;
    char p[3][8];
    for (i = 0; i < 3 && at >= 0; i++)
        at = (s32)C(Dos, -414, _r[D1] = (u32)"a/bc/def", _r[D2] = '/', _r[D3] = (u32)p[i], _r[D4] = (u32)at, _r[D5] = 8);
    ok("splitname", i == 3 && at == -1 && seq(p[0], "a") && seq(p[1], "bc") && seq(p[2], "def"), (u32)i, (u32)at);
}

static void check_files(void)
{
    u32 df = C(Dos, -30, _r[D1] = (u32)"", _r[D2] = 1005), de = C(Dos, -132);   /* a folder does not open (23.20) */
    ok("open a folder", !df && de == 212, df, de);
    char b[120], c[40];
    static u32 fib[65];
    u32 fh = open("T:gcalls.a", 1006);
    u32 r = C(Dos, -408, _r[D1] = fh, _r[D2] = (u32)b, _r[D3] = sizeof b);
    ok("namefromfh", r && ends(b, "gcalls.a"), r, ioerr());
    u32 old = C(Dos, -300, _r[D1] = fh);        /* SelectOutput: VPrintf's text in the file */
    pr("one %ld\n", 1, 0, 0);
    C(Dos, -300, _r[D1] = old);
    s32 sz = (s32)C(Dos, -456, _r[D1] = fh, _r[D2] = 100, _r[D3] = 0xFFFFFFFFu);        /* SetFileSize */
    u32 par = C(Dos, -384, _r[D1] = fh), dup = C(Dos, -372, _r[D1] = fh);
    close(fh);
    u32 f2 = dup ? C(Dos, -378, _r[D1] = dup) : 0;      /* OpenFromLock */
    memset(c, 7, sizeof c);
    s32 n = f2 ? get(f2, c, sizeof c) : -1;
    ok("selectoutput", old && n == 40 && !differ(c, "one 1\n", 6) && c[6] == 0, old, (u32)n);
    C(Dos, -66, _r[D1] = f2, _r[D2] = 0, _r[D3] = 1);
    s32 end = (s32)C(Dos, -66, _r[D1] = f2, _r[D2] = 0, _r[D3] = 0);
    ok("setfilesize", sz == 100 && end == 100, (u32)sz, (u32)end);
    close(f2);
    u32 l = C(Dos, -84, _r[D1] = (u32)"T:", _r[D2] = (u32)-2);
    ok("parentoffh", par && l && C(Dos, -420, _r[D1] = par, _r[D2] = l) == 0, par, l);   /* SameLock: LOCK_SAME 0 */
    unlock(par), unlock(l);
    u32 ds[3] = { 17000, 600, 0 };
    r = C(Dos, -396, _r[D1] = (u32)"T:gcalls.a", _r[D2] = (u32)ds);
    l = C(Dos, -84, _r[D1] = (u32)"T:gcalls.a", _r[D2] = (u32)-2);
    C(Dos, -102, _r[D1] = l, _r[D2] = (u32)fib);
    unlock(l);
    ok("setfiledate", r && fib[33] == 17000 && fib[34] == 600, fib[33], fib[34]);
    C(Dos, -72, _r[D1] = (u32)"T:gcalls.l");    /* (left by an earlier run) */
    r = C(Dos, -444, _r[D1] = (u32)"T:gcalls.l", _r[D2] = (u32)"T:gcalls.a", _r[D3] = 1);
    n = (s32)C(Dos, -438, _r[D1] = 0, _r[D2] = 0, _r[D3] = (u32)"T:gcalls.l", _r[D4] = (u32)b, _r[D5] = sizeof b);
    fh = open("T:gcalls.l", 1005);
    ok("links", r && n > 0 && ends(b, "gcalls.a") && fh, r, (u32)n);
    close(fh);
    C(Dos, -72, _r[D1] = (u32)"T:gcalls.l"), C(Dos, -72, _r[D1] = (u32)"T:gcalls.a");
    /* 40 files open at once (23.30): each written in two goes, one renamed meanwhile, and read back */
    static u32 many[40];
    u32 opened = 0, good = 0;
    char nm[] = "T:gcalls.m00";
    for (int i = 0; i < 40; i++) {
        nm[10] = (char)('0' + i / 10), nm[11] = (char)('0' + i % 10);
        opened += (many[i] = open(nm, 1006)) != 0;
        C(Dos, -48, _r[D1] = many[i], _r[D2] = (u32)(nm + 10), _r[D3] = 2);
    }
    C(Dos, -72, _r[D1] = (u32)"T:gcalls.mm");
    C(Dos, -78, _r[D1] = (u32)"T:gcalls.m07", _r[D2] = (u32)"T:gcalls.mm");
    for (int i = 0; i < 40; i++)
        C(Dos, -48, _r[D1] = many[i], _r[D2] = (u32)"ab", _r[D3] = 2);
    for (int i = 0; i < 40; i++) {
        C(Dos, -66, _r[D1] = many[i], _r[D2] = 0, _r[D3] = (u32)-1);
        n = get(many[i], c, sizeof c);
        good += n == 4 && c[0] == '0' + i / 10 && c[1] == '0' + i % 10 && c[2] == 'a' && c[3] == 'b';
    }
    for (int i = 0; i < 40; i++) {
        nm[10] = (char)('0' + i / 10), nm[11] = (char)('0' + i % 10);
        close(many[i]);
        C(Dos, -72, _r[D1] = (u32)(i == 7 ? "T:gcalls.mm" : nm));
    }
    u32 lo = C(Sys, -552, _r[A1] = (u32)"locale.library", _r[D0] = 38);
    ok("locale patches", lo && *(u16 *)(lo + 34), lo, 0);       /* lb_SysPatches */
    if (lo)
        C(Sys, -414, _r[A1] = lo);
    ok("many files", opened == 40 && good == 40, opened, good);
}

/* 23.44: StartNotify, EndNotify: a file made, written and deleted (messages), a folder (a signal), WAIT_REPLY, and
 * nothing more after EndNotify */
static void put_file(const char *n, const char *s)
{
    u32 f = C(Dos, -30, _r[D1] = (u32)n, _r[D2] = 1006), k = 0;
    while (s[k])
        k++;
    C(Dos, -48, _r[D1] = f, _r[D2] = (u32)s, _r[D3] = k);
    C(Dos, -36, _r[D1] = f);
}
static u8 *told(u32 port, int secs)
{
    u32 m = 0;
    for (int i = 0; i < secs * 5 && !(m = C(Sys, -372, _r[A0] = port)); i++)
        C(Dos, -198, _r[D1] = 10);
    return (u8 *)m;
}
static void check_notify(void)
{
    static u32 a[12], b[12];
    u32 port = C(Sys, -666), n = 0;
    C(Dos, -72, _r[D1] = (u32)"T:gcn/f"), C(Dos, -72, _r[D1] = (u32)"T:gcn");
    unlock(C(Dos, -120, _r[D1] = (u32)"T:gcn"));
    a[0] = (u32)"T:gcn/f", a[3] = 1 | 16, a[4] = port;                  /* SEND_MESSAGE, NOTIFY_INITIAL: not there yet */
    u32 r = C(Dos, -888, _r[D1] = (u32)a);
    u8 *m = (u8 *)C(Sys, -372, _r[A0] = port);
    put_file("T:gcn/f", "one");
    u8 *m1 = told(port, 8);
    n = r && !m && m1 && *(u32 *)(m1 + 20) == 0x40000000 && *(u16 *)(m1 + 24) == 0x1234 && *(u32 *)(m1 + 26) == (u32)a;
    if (m1)
        C(Sys, -378, _r[A1] = (u32)m1);
    C(Dos, -72, _r[D1] = (u32)"T:gcn/f");
    u8 *m2 = told(port, 8);
    if (m2)
        C(Sys, -378, _r[A1] = (u32)m2);
    ok("notify", n && m2, n, (u32)m2);
    s32 bit = (s32)C(Sys, -330, _r[D0] = (u32)-1);
    b[0] = (u32)"T:gcn", b[3] = 2, b[4] = C(Sys, -294, _r[A1] = 0), ((u8 *)b)[20] = (u8)bit;
    r = C(Dos, -888, _r[D1] = (u32)b);
    put_file("T:gcn/f", "two");
    u32 s = 0;
    for (int i = 0; i < 40 && !s; i++)
        C(Dos, -198, _r[D1] = 10), s = C(Sys, -306, _r[D0] = 0, _r[D1] = 1u << bit) & 1u << bit;
    ok("notify signal", r && s, r, s);
    C(Dos, -894, _r[D1] = (u32)b), C(Sys, -336, _r[D0] = (u32)bit);
    m1 = told(port, 8);                 /* the file made again: that one kept, so WAIT_REPLY has nothing more until it is replied */
    a[3] |= 8;
    put_file("T:gcn/f", "three");
    m = told(port, 3);
    if (m1)
        C(Sys, -378, _r[A1] = (u32)m1);
    m2 = told(port, 8);
    ok("notify wait", m1 && !m && m2, (u32)m, (u32)m2);
    if (m2)
        C(Sys, -378, _r[A1] = (u32)m2);
    put_file("T:gcn/f", "four4");
    C(Dos, -198, _r[D1] = 150);         /* told, still on the port: taken back */
    n = a[10];
    C(Dos, -894, _r[D1] = (u32)a);
    m = (u8 *)C(Sys, -372, _r[A0] = port);
    put_file("T:gcn/f", "five55");
    ok("notify ended", n == 1 && !m && !told(port, 2), n, (u32)m);
    C(Dos, -72, _r[D1] = (u32)"T:gcn/f"), C(Dos, -72, _r[D1] = (u32)"T:gcn");
    C(Sys, -672, _r[A0] = port);
}
/* 23.46: two tasks that only compute, calling nothing: a lower one while this one waits (its Delay must end), an equal one
 * beside this one's own loop (both must run); every register of a cut task kept, the condition codes too */
volatile u32 spins, spinbad, spinstop;
static volatile u32 sws, launches;
u32 spinner(void);                      /* below */
void spin_switch(void) { sws++; }
void spin_launch(void) { launches++; }
__asm__(".text\n.even\nspinner:\n"
        "\tmove.l #0x11111111,%d2\n\tmove.l #0x22222222,%d3\n\tmove.l #0x33333333,%d4\n\tmove.l %d2,%a2\n\tmove.l %d3,%a3\n\tmove.l %d4,%a5\n"
        "1:\taddq.l #1,spins\n\tmoveq #5,%d0\n\tmove.l #0x55555,%d1\n\tmove.l %d1,%a0\n\tmove.l %d1,%a1\n"
        "\tcmp.l #0x11111111,%d2\n\tbne.s 2f\n\tcmp.l #0x22222222,%d3\n\tbne.s 2f\n\tcmp.l #0x33333333,%d4\n\tbne.s 2f\n"
        "\tcmp.l %a2,%d2\n\tbne.s 2f\n\tcmp.l %a3,%d3\n\tbne.s 2f\n\tcmp.l %a5,%d4\n\tbne.s 2f\n"
        "\tcmp.l %a0,%d1\n\tbne.s 2f\n\tcmp.l %a1,%d1\n\tbne.s 2f\n\tsubq.l #5,%d0\n\tbne.s 2f\n"
        "\ttst.l spinstop\n\tbeq.s 1b\n\trts\n2:\taddq.l #1,spinbad\n\tbra.s 1b\n");
static u32 stick(void) { static u32 ds[3]; C(Dos, -192, _r[D1] = (u32)ds); return ds[1] * 3000 + ds[2]; }
static u32 endmain, endsig;
static void ending(void) { C(Sys, -324, _r[A1] = endmain, _r[D0] = endsig); C(Sys, -318, _r[D0] = 0); }
static void check_ended(void)           /* a task that signals its maker and waits for nothing until it is removed (d29 16.54) */
{
    static u32 st[500];
    static u8 t[92];
    u32 b = C(Sys, -330, _r[D0] = (u32)-1);
    endmain = C(Sys, -294, _r[A1] = 0), endsig = 1u << b;
    t[8] = 1, t[9] = 5, *(u32 *)(t + 10) = (u32)"ending";
    *(u32 *)(t + 58) = (u32)st, *(u32 *)(t + 62) = *(u32 *)(t + 54) = (u32)(st + 500);
    C(Sys, -282, _r[A1] = (u32)t, _r[A2] = (u32)ending, _r[A3] = 0);
    u32 got = C(Sys, -318, _r[D0] = endsig);
    C(Dos, -198, _r[D1] = 5);
    u32 state = t[15];
    C(Sys, -288, _r[A1] = (u32)t);      /* RemTask */
    C(Dos, -198, _r[D1] = 5), C(Sys, -336, _r[D0] = b);
    ok("a task that is done", got == endsig && state == 4, got, state);
}
static void check_spin(void)
{
    static u32 st[2][500];
    static u8 tc[2][92];
    u32 got[2], mine = 0, ticks;
    for (int k = 0; k < 2; k++) {
        u8 *t = tc[k];
        t[8] = 1, t[9] = k ? 0 : (u8)-5, *(u32 *)(t + 10) = (u32)"spin";
        t[14] = 0xC0, *(u32 *)(t + 66) = (u32)spin_switch, *(u32 *)(t + 70) = (u32)spin_launch;
        *(u32 *)(t + 58) = (u32)st[k], *(u32 *)(t + 62) = *(u32 *)(t + 54) = (u32)(st[k] + 500);
        spins = spinstop = 0;
        u32 t0 = stick();
        C(Sys, -282, _r[A1] = (u32)t, _r[A2] = (u32)spinner, _r[A3] = 0);
        if (!k) {                       /* (three times when it is late: the desktop may be busy with something else) */
            C(Dos, -198, _r[D1] = 50);
            for (int i = 0; i < 2 && stick() - t0 >= 100; i++)
                t0 = stick(), C(Dos, -198, _r[D1] = 50);
        }
        else {                          /* (no call for a while: only the switch gives the other one its turn; then a look at the time) */
            u32 s0 = spins;
            for (volatile u32 i = 0; i < 40000000 && spins == s0; i++)
                mine++;
            for (volatile u32 i = 0; i < 1000; i++)
                ;
        }
        got[k] = spins, spinstop = 1, ticks = k ? ticks : stick() - t0;
        C(Dos, -198, _r[D1] = 20);
    }
    ok("a task that computes", got[0] > 10 && ticks >= 49 && ticks < 100 && !spinbad, got[0], ticks);
    ok("turns", got[1] && mine < 40000000 && !spinbad, got[1], mine);
    ok("tc_Switch, tc_Launch", sws && launches, sws, launches);
}
/* (d141) an interrupt wakes a better task while this one computes and calls nothing: it runs at once, not at the next Wait */
volatile u32 wakeups, wints;
u32 wtask;
void wserver(void);                     /* the vertical blank's server: Signal(wtask, 1 << 31) */
__asm__(".text\n.even\nwserver:\n\tmove.l %a6,-(%sp)\n\taddq.l #1,wints\n\tmove.l wtask,%a1\n\tmove.l #0x80000000,%d0\n\tmove.l 4.w,%a6\n"
        "\tjsr -324(%a6)\n\tmove.l (%sp)+,%a6\n\tmoveq #0,%d0\n\trts\n");
static void waked(void)
{
    C(Sys, -330, _r[D0] = 31);
    for (;;)
        C(Sys, -318, _r[D0] = 1u << 31), wakeups++;
}
static void check_wake(void)
{
    static u32 st[500];
    static u8 t[92], is[22];
    t[8] = 1, t[9] = 1, *(u32 *)(t + 10) = (u32)"waked";
    *(u32 *)(t + 58) = (u32)st, *(u32 *)(t + 62) = *(u32 *)(t + 54) = (u32)(st + 500);
    C(Sys, -282, _r[A1] = wtask = (u32)t, _r[A2] = (u32)waked, _r[A3] = 0);
    is[8] = 2, *(u32 *)(is + 18) = (u32)wserver;
    C(Sys, -168, _r[D0] = 5, _r[A1] = (u32)is);
    for (volatile u32 i = 0; i < 40000000 && wakeups < 10; i++)
        ;
    u32 n = wakeups, k = wints;
    C(Sys, -174, _r[D0] = 5, _r[A1] = (u32)is);
    C(Sys, -288, _r[A1] = (u32)t);
    ok("an interrupt's task", n >= 10 && k <= 2 * n, n, k);
}
static void check_exall(void)
{
    char nm[] = "T:gcallsd/f0", pat[24];
    C(Dos, -120, _r[D1] = (u32)"T:gcallsd");
    for (int i = 0; i < 9; i++) {
        nm[10] = i < 6 ? 'f' : 'g', nm[11] = (char)('0' + i);
        u32 fh = open(nm, 1006);
        put(fh, "123456789", (u32)i);
        close(fh);
    }
    u32 lk = C(Dos, -84, _r[D1] = (u32)"T:gcallsd", _r[D2] = (u32)-2);
    static u32 buf[24];                 /* 96 bytes: a few entries a call */
    for (int k = 0; k < 2; k++) {
        C(Dos, -966, _r[D1] = (u32)"F#?", _r[D2] = (u32)pat, _r[D3] = sizeof pat);      /* ParsePatternNoCase */
        u32 *ctl = (u32 *)C(Dos, -228, _r[D1] = 1, _r[D2] = 0);         /* AllocDosObject DOS_EXALLCONTROL */
        u32 seen = 0, size = 0, rounds = 0, more, n = 0;
        ctl[2] = k ? (u32)pat : 0;
        do {
            more = C(Dos, -432, _r[D1] = lk, _r[D2] = (u32)buf, _r[D3] = sizeof buf, _r[D4] = 3, _r[D5] = (u32)ctl);
            u32 e = ioerr(), left = ctl[0];
            for (u32 *d = buf; left; left--, d = (u32 *)d[0])
                seen |= 1u << (((const char *)d[1])[1] - '0'), size += d[3], n++;
            if (!more && e != 232)
                n = 100 + e;
        } while (more && ++rounds < 20);
        C(Dos, -234, _r[D1] = 1, _r[D2] = (u32)ctl);
        ok(k ? "exall pattern" : "exall", (k ? n == 6 && seen == 0x3F && size == 15 : n == 9 && seen == 0x1FF && size == 36) && rounds, n, seen);
    }
    unlock(lk);
    for (int i = 0; i < 9; i++) {
        nm[10] = i < 6 ? 'f' : 'g', nm[11] = (char)('0' + i);
        C(Dos, -72, _r[D1] = (u32)nm);
    }
    C(Dos, -72, _r[D1] = (u32)"T:gcallsd");
}

static void check_process(void)
{
    C(Sys, -306, _r[D0] = 0x4000, _r[D1] = 0x4000);     /* SetSignal: Ctrl-E */
    u32 a = C(Dos, -792, _r[D1] = 0x4000), b = C(Dos, -792, _r[D1] = 0x4000);
    ok("checksignal", a == 0x4000 && !b, a, b);
    a = C(Dos, -774, _r[D1] = (u32)"gcseg", _r[D2] = 77, _r[D3] = 0);
    u32 s = C(Dos, -780, _r[D1] = (u32)"GCSEG", _r[D2] = 0, _r[D3] = 0);
    b = s ? *(u32 *)(s + 8) : 0;
    u32 rm = C(Dos, -786, _r[D1] = s);
    ok("segments", a && b == 77 && rm && !C(Dos, -780, _r[D1] = (u32)"gcseg", _r[D2] = 0, _r[D3] = 0), s, b);
    u32 seg = C(Dos, -768, _r[D1] = (u32)"PROGDIR:ghello", _r[D2] = 0);
    s32 r = seg ? (s32)C(Dos, -504, _r[D1] = seg, _r[D2] = 8192, _r[D3] = (u32)"\n", _r[D4] = 1) : -1;
    ok("runcommand", seg && r == 0, seg, (u32)r);
    if (seg)
        C(Dos, -156, _r[D1] = seg);
    /* a packet to the console's handler: refused, and answered */
    static u32 pk[12], msg[5];
    u32 port = C(Sys, -666);
    pk[0] = (u32)msg, pk[2] = 12345;
    *(u32 *)((u8 *)msg + 10) = (u32)pk;
    C(Dos, -246, _r[D1] = (u32)pk, _r[D2] = port, _r[D3] = port);
    ok("packets", C(Sys, -372, _r[A0] = port) == (u32)msg && pk[3] == 0 && pk[4] == 209, pk[3], pk[4]);
    /* packets to an open file (25.3): what a program that reads ahead puts on its fh_Type itself, fh_Arg1 naming the handle */
    u32 fh = open("T:gcalls.k", 1006), *h = (u32 *)(fh << 2), nil = open("NIL:", 1006);
    static char rd[8];
    pk[1] = port, pk[2] = 'W', pk[5] = h[9], pk[6] = (u32)"packet", pk[7] = 6;
    C(Sys, -366, _r[A0] = h[2], _r[A1] = (u32)msg);     /* PutMsg */
    u32 back = C(Sys, -372, _r[A0] = port) == (u32)msg, wr = pk[3];
    s32 at = (s32)C(Dos, -240, _r[D1] = h[2], _r[D2] = 1008, _r[D3] = h[9], _r[D4] = 2, _r[D5] = (u32)-1);    /* DoPkt: ACTION_SEEK */
    pk[1] = port, pk[2] = 'R', pk[6] = (u32)rd, pk[7] = 8;
    C(Sys, -366, _r[A0] = h[2], _r[A1] = (u32)msg);
    back += C(Sys, -372, _r[A0] = port) == (u32)msg;
    ok("file packets", back == 2 && wr == 6 && at == 6 && pk[3] == 4 && rd[0] == 'c' && rd[3] == 't' && !rd[4] && pk[1] == h[2] && !((u32 *)(nil << 2))[2],
       wr << 16 | (u32)at, pk[3]);
    close(nil), close(fh);
    C(Dos, -72, _r[D1] = (u32)"T:gcalls.k");
    C(Sys, -672, _r[A0] = port);
}

#define W 64
#define H 32
static u8 rp[100];
static s32 px(s32 x, s32 y) { return (s32)C(Gfx, -318, _r[A1] = (u32)rp, _r[D0] = (u32)x, _r[D1] = (u32)y); }
static void apen(u32 p) { C(Gfx, -342, _r[A1] = (u32)rp, _r[D0] = p); }
static void rect(s32 a, s32 b, s32 c, s32 d) { C(Gfx, -306, _r[A1] = (u32)rp, _r[D0] = (u32)a, _r[D1] = (u32)b, _r[D2] = (u32)c, _r[D3] = (u32)d); }
static void clear(void) { apen(0), rect(0, 0, W - 1, H - 1); }

static void check_gfx(void)
{
    u32 bm = C(Gfx, -918, _r[D0] = W, _r[D1] = H, _r[D2] = 3, _r[D3] = 1), tm = C(Gfx, -918, _r[D0] = W, _r[D1] = H, _r[D2] = 3, _r[D3] = 1);
    static u8 a[10 * 32], b[10 * 32];
    C(Gfx, -198, _r[A1] = (u32)rp);
    *(u32 *)(rp + 4) = bm;
    int bad = 0;
    for (int y = 0; y < 10; y++)
        for (int x = 0; x < 32; x++)
            a[y * 32 + x] = x < 19 ? (u8)((x * 3 + y) & 7) : 5;
    C(Gfx, -786, _r[A0] = (u32)rp, _r[D0] = 3, _r[D1] = 2, _r[D2] = 21, _r[D3] = 11, _r[A2] = (u32)a, _r[A1] = 0);
    for (int y = 0; y < 14; y++)
        for (int x = 0; x < 30; x++)
            bad += px(x, y) != (x >= 3 && x < 22 && y >= 2 && y < 12 ? a[(y - 2) * 32 + x - 3] : 0);
    ok("pixel array written", !bad, (u32)bad, (u32)px(3, 2));
    s32 n = (s32)C(Gfx, -780, _r[A0] = (u32)rp, _r[D0] = 3, _r[D1] = 2, _r[D2] = 21, _r[D3] = 11, _r[A2] = (u32)b, _r[A1] = 0);
    for (int y = bad = 0; y < 10; y++)
        for (int x = 0; x < 19; x++)
            bad += a[y * 32 + x] != b[y * 32 + x];
    ok("pixel array read", n == 190 && !bad, (u32)n, (u32)bad);
    C(Gfx, -774, _r[A0] = (u32)rp, _r[D0] = 40, _r[D1] = 20, _r[D2] = 11, _r[A2] = (u32)(a + 1), _r[A1] = 0);
    n = (s32)C(Gfx, -768, _r[A0] = (u32)rp, _r[D0] = 41, _r[D1] = 20, _r[D2] = 10, _r[A2] = (u32)b, _r[A1] = 0);
    ok("pixel lines", n == 10 && px(40, 20) == a[1] && px(51, 20) == 0 && !differ((char *)b, (char *)a + 2, 10), (u32)n, b[0]);
    clear();
    C(Gfx, -1056, _r[A0] = (u32)rp, _r[D0] = 8, _r[D1] = 1, _r[D2] = 17, _r[D3] = 3, _r[A2] = (u32)a, _r[D4] = 13);
    ok("chunky pixels", px(8, 1) == a[0] && px(17, 1) == a[9] && px(8, 2) == a[13] && px(17, 3) == a[35] && px(18, 1) == 0, (u32)px(8, 2), a[13]);
    /* Flood: a box's inside; a notch in it */
    clear();
    apen(1), rect(10, 5, 40, 25), apen(0), rect(12, 7, 38, 23), apen(1), rect(20, 7, 22, 20);
    apen(5);
    C(Gfx, -330, _r[A1] = (u32)rp, _r[D2] = 1, _r[D0] = 13, _r[D1] = 8);
    ok("flood", px(13, 8) == 5 && px(37, 8) == 5 && px(21, 21) == 5 && px(21, 10) == 1 && px(11, 8) == 1 && px(5, 5) == 0 && px(50, 28) == 0,
       (u32)px(37, 8), (u32)px(5, 5));
    apen(6), rp[27] = 1;                /* up to the outline's pen */
    C(Gfx, -330, _r[A1] = (u32)rp, _r[D2] = 0, _r[D0] = 13, _r[D1] = 8);
    ok("flood outline", px(13, 8) == 6 && px(37, 22) == 6 && px(21, 10) == 1 && px(5, 5) == 0, (u32)px(37, 22), (u32)px(5, 5));
    /* a mask: every second pixel of two lines */
    static const u16 mask[4] = { 0xAAAA, 0, 0x5555, 0 };
    clear();
    apen(3);
    C(Gfx, -354, _r[A1] = (u32)rp, _r[D0] = 0);
    C(Gfx, -312, _r[A1] = (u32)rp, _r[A0] = (u32)mask, _r[D0] = 5, _r[D1] = 4, _r[D2] = 20, _r[D3] = 5, _r[D4] = 4);
    ok("bltpattern", px(5, 4) == 3 && px(6, 4) == 0 && px(5, 5) == 0 && px(6, 5) == 3 && px(21, 5) == 0, (u32)px(5, 4), (u32)px(6, 5));
    /* with JAM2 what the mask leaves out stays; a pattern's 0s in BgPen inside the mask */
    static const u16 full[4] = { 0xFF00, 0, 0xFF00, 0 }, apt[2] = { 0xAAAA, 0x5555 };
    apen(2), rect(0, 0, 40, 10), apen(3);
    C(Gfx, -354, _r[A1] = (u32)rp, _r[D0] = 1);
    C(Gfx, -312, _r[A1] = (u32)rp, _r[A0] = (u32)mask, _r[D0] = 5, _r[D1] = 4, _r[D2] = 20, _r[D3] = 5, _r[D4] = 4);
    ok("bltpattern jam2", px(5, 4) == 3 && px(6, 4) == 2 && px(5, 5) == 2 && px(6, 5) == 3 && rp[28] == 1, (u32)px(5, 4), (u32)px(6, 4));
    *(const u16 **)(rp + 8) = apt, rp[29] = 1, rp[26] = 4;
    C(Gfx, -312, _r[A1] = (u32)rp, _r[A0] = (u32)full, _r[D0] = 5, _r[D1] = 4, _r[D2] = 20, _r[D3] = 5, _r[D4] = 4);
    ok("bltpattern pattern", px(5, 4) == 4 && px(6, 4) == 3 && px(5, 5) == 3 && px(6, 5) == 4 && px(12, 4) == 3 && px(14, 4) == 2, (u32)px(5, 4), (u32)px(6, 4));
    /* a size below 0: a pattern for each plane (29.20), as the RKM has it: APen 255, BPen 0, JAM2 */
    static const u16 mpt[2 * 8] = { 0xFF00, 0x00FF, 0xF0F0, 0xF0F0, 0xCCCC, 0xCCCC };
    *(const u16 **)(rp + 8) = mpt, rp[29] = 0xFF, rp[26] = 0, rp[25] = 255;
    rect(0, 12, 31, 15);
    C(Gfx, -312, _r[A1] = (u32)rp, _r[A0] = (u32)full, _r[D0] = 0, _r[D1] = 4, _r[D2] = 15, _r[D3] = 5, _r[D4] = 4);
    ok("pattern in colours", px(0, 12) == 7 && px(2, 12) == 3 && px(4, 12) == 5 && px(6, 12) == 1 && px(8, 12) == 6 && px(14, 12) == 0 &&
       px(17, 12) == 7 && px(0, 13) == 6 && px(8, 13) == 7 && px(2, 4) == 3 && px(4, 5) == 4 && px(14, 4) == 2 && rp[24] == 255,
       (u32)px(4, 12) << 4 | (u32)px(8, 12), (u32)px(2, 4) << 4 | (u32)px(4, 5));
    *(const u16 **)(rp + 8) = 0, rp[29] = 0, rp[26] = 0;
    C(Gfx, -354, _r[A1] = (u32)rp, _r[D0] = 0);
    /* a masked picture over another: pen 6 where the mask is, pen 1 kept elsewhere */
    static u8 mk[8 * H];
    for (int y = 0; y < H; y++)
        mk[y * 8] = 0xF0;
    apen(6), rect(0, 0, W - 1, H - 1);
    C(Gfx, -30, _r[A0] = bm, _r[D0] = 0, _r[D1] = 0, _r[A1] = tm, _r[D2] = 0, _r[D3] = 0, _r[D4] = W, _r[D5] = H, _r[D6] = 0xC0, _r[D7] = 0xFF, _r[A2] = 0);
    apen(1), rect(0, 0, W - 1, H - 1);
    C(Gfx, -636, _r[A0] = tm, _r[D0] = 0, _r[D1] = 0, _r[A1] = (u32)rp, _r[D2] = 20, _r[D3] = 10, _r[D4] = 16, _r[D5] = 8, _r[D6] = 0xE0, _r[A2] = (u32)mk);
    ok("mask blit", px(19, 12) == 1 && px(20, 12) == 6 && px(23, 17) == 6 && px(24, 12) == 1 && px(20, 18) == 1 && px(20, 9) == 1, (u32)px(20, 12), (u32)px(24, 12));
    u32 cp = *(u32 *)((u8 *)rp + 36);
    C(Gfx, -60, _r[A1] = (u32)rp, _r[A0] = (u32)"minus", _r[D0] = 0xFFFF);
    ok("text of -1", *(u32 *)((u8 *)rp + 36) == cp, cp, 0);
    C(Gfx, -990, _r[A0] = (u32)rp, _r[D0] = 5);
    ok("setmaxpen", rp[24] == 7, rp[24], 0);
    u8 v[18];
    C(Gfx, -360, _r[A1] = (u32)v);
    ok("sprites, views", (s32)C(Gfx, -408, _r[A0] = 0, _r[D0] = 0xFFFFFFFFu) == 1 && *(u16 *)(v + 14) == 0x81, *(u16 *)(v + 14), 0);
    u8 te[12];
    u32 ta[2] = { (u32)"topaz.font", 0x00080000 }, tf = C(Gfx, -72, _r[A0] = (u32)ta);
    if (tf)
        C(Gfx, -762, _r[A0] = tf, _r[A1] = (u32)te);
    ok("topaz latin-1", tf && *(u8 *)(tf + 33) == 255 && (*(u32 **)(tf + 40))[0xA9 - 32] != (*(u32 **)(tf + 40))[0x81 - 32] &&
       (*(u32 **)(tf + 40))[224] == (*(u32 **)(tf + 40))[0x81 - 32], *(u8 *)(tf + 33), (*(u32 **)(tf + 40))[0xA9 - 32]);
    ok("fontextent", tf && *(u16 *)te == 8 && *(u16 *)(te + 2) == 8 && *(s16 *)(te + 6) == -6, *(u16 *)te, *(u16 *)(te + 2));
    C(Gfx, -924, _r[A0] = bm), C(Gfx, -924, _r[A0] = tm);
    if (drawing)
        return;
    static u8 pf[232];
    u32 r = C(Int, -132, _r[A0] = (u32)pf, _r[D0] = 232);
    ok("getprefs", r == (u32)pf && pf[0] == 8 && *(u16 *)(pf + 110) == 0xAAA, pf[0], *(u16 *)(pf + 110));
}

/* a borderless window as big as its screen and the screen itself are one picture (22.13): drawn through either RastPort
 * and into the planes, seen by both; kept when a second window has been over it */
static u32 rpx(u32 r, int x, int y) { return C(Gfx, -318, _r[A1] = r, _r[D0] = (u32)x, _r[D1] = (u32)y); }
/* a big block given back in parts (22.18: Belle's Paint's cruncher frees the end of what it still reads), and
 * rexxsyslib's InitPort and FreePort */
static void check_parts(void)
{
    u32 n = 200000, a0 = C(Sys, -216, _r[D1] = 0), p = C(Sys, -198, _r[D0] = n, _r[D1] = 1), sum = 0;
    if (p) {
        for (u32 i = 0; i < n; i += 4)
            *(u32 *)(p + i) = i;
        C(Sys, -210, _r[A1] = p + 160000, _r[D0] = 40000);
        C(Sys, -210, _r[A1] = p + 100000, _r[D0] = 60000);
        for (u32 i = 0; i < 100000; i += 4)
            sum += *(u32 *)(p + i) != i;
        C(Sys, -210, _r[A1] = p, _r[D0] = 100000);
        sum += *(volatile u32 *)(p + 50000) != 50000;       /* (still there until memory is asked for: AMOS's end, 29.21) */
    }
    u32 a1 = C(Sys, -216, _r[D1] = 0);
    ok("freed in parts", p && !sum && a1 + 8192 > a0, sum, a0 - a1);   /* (the runtime may take a block of its own meanwhile) */
    void *rx = (void *)C(Sys, -552, _r[A1] = (u32)"rexxsyslib.library", _r[D0] = 0);
    static u8 mp[34];
    u32 s = rx ? C(rx, -228, _r[A0] = (u32)mp, _r[A1] = (u32)"GCALLS") : 99;
    int good = s < 32 && mp[15] == s && *(u32 *)(mp + 16) == C(Sys, -294, _r[A1] = 0) && *(u32 *)(mp + 20) == (u32)(mp + 24);
    if (rx)
        C(rx, -234, _r[A0] = (u32)mp), C(Sys, -414, _r[A1] = (u32)rx);
    ok("rexx port", good && mp[15] == 0xFF, s, mp[15]);
}
/* a layer of the program's own on a BitMap of its own (22.18), and ItemAddress as Kickstart 3.1 answers it */
static void check_layer(void)
{
    void *L = (void *)C(Sys, -552, _r[A1] = (u32)"layers.library", _r[D0] = 0);
    u32 bm = C(Gfx, -918, _r[D0] = 64, _r[D1] = 32, _r[D2] = 1, _r[D3] = 1), li = L ? C(L, -144) : 0;
    u32 l = li ? C(L, -36, _r[A0] = li, _r[A1] = bm, _r[D0] = 8, _r[D1] = 4, _r[D2] = 23, _r[D3] = 11, _r[D4] = 1) : 0;
    if (!l) {
        ok("own layer", 0, li, l);
        return;
    }
    C(Gfx, -306, _r[A1] = *(u32 *)(l + 12), _r[D0] = 4, _r[D1] = 2, _r[D2] = 60, _r[D3] = 30);
    u32 in = 0, all = 0, pl = *(u32 *)(bm + 8), bpr = *(u16 *)bm;
    for (u32 y = 0; y < 32; y++)
        for (u32 x = 0; x < 64; x++) {
            u32 b = *(u8 *)(pl + y * bpr + x / 8) >> (7 - x % 8) & 1;
            all += b, in += b && x >= 12 && x <= 23 && y >= 6 && y <= 11;
        }
    /* ScrollLayer (23.15): (0,0) drawn at (3,2) of the layer, its left edge clipped as before */
    u32 lrp = *(u32 *)(l + 12), p2;
    C(L, -72, _r[A1] = l, _r[D0] = (u32)-3, _r[D1] = (u32)-2);
    C(Gfx, -354, _r[A1] = lrp, _r[D0] = 1), C(Gfx, -342, _r[A1] = lrp, _r[D0] = 0);
    C(Gfx, -324, _r[A1] = lrp, _r[D0] = 1, _r[D1] = 1);      /* 8 + 3 + 1, 4 + 2 + 1: one of the pixels set above */
    p2 = *(u8 *)(pl + 7 * bpr + 1);
    C(L, -72, _r[A1] = l, _r[D0] = 3, _r[D1] = 2);
    ok("layer scroll", p2 == 0x07 && *(s16 *)(l + 44) == 0 && *(s16 *)(l + 46) == 0, p2, *(u16 *)(l + 44));
    u32 wl = C(L, -132, _r[A0] = li, _r[D0] = 10, _r[D1] = 5) == l && !C(L, -132, _r[A0] = li, _r[D0] = 40, _r[D1] = 5);
    u32 del = C(L, -90, _r[A1] = l) && !*(u32 *)li;
    C(L, -150, _r[A0] = li), C(Gfx, -924, _r[A0] = bm);
    ok("own layer", all == 72 && in == 72 && wl && del, all, in);
    if (drawing)
        return;
    static u8 mn[30], it[2][34], sub[34];
    *(u32 *)(mn + 18) = (u32)it[0], *(u32 *)it[0] = (u32)it[1], *(u32 *)(it[1] + 28) = (u32)sub;
    #define IA(n) C(Int, -144, _r[A0] = (u32)mn, _r[D0] = (n))
    ok("itemaddress", IA(0) == (u32)it[0] && IA(0x800) == (u32)it[0] && IA(0x20) == (u32)sub && IA(0xF820) == (u32)it[1], IA(0), IA(0x20));
}
/* lines in the RastPort's pattern, and the borders OpenWindow gives a window (22.19): the numbers AmigaOS 3.1 gave */
static u32 lines_at(u32 rp, u32 p, int x0, int y0, int x1, int y1, int mode, int go_on)
{
    if (!go_on) {
        for (int i = 0; i < 40; i++)
            ((u32 *)p)[i] = 0;
        *(u16 *)(rp + 34) = 0xF00A, *(u16 *)(rp + 32) |= 1, *(u8 *)(rp + 30) = 15;
    }
    C(Gfx, -354, _r[A1] = rp, _r[D0] = (u32)mode);
    if (go_on != 1)
        C(Gfx, -240, _r[A1] = rp, _r[D0] = (u32)x0, _r[D1] = (u32)y0);
    C(Gfx, -246, _r[A1] = rp, _r[D0] = (u32)x1, _r[D1] = (u32)y1);
    C(Gfx, -228, (void)0);
    return *(u8 *)(rp + 30) | (u32)(*(u16 *)(rp + 32) & 1) << 8;
}
static void check_lines(void)
{
    static u8 rp[100], bm[40];
    u32 r = (u32)rp, p = C(Sys, -198, _r[D0] = 160, _r[D1] = 0x10002), bad = 0, v = 0;
    C(Gfx, -198, _r[A1] = r), C(Gfx, -390, _r[A0] = (u32)bm, _r[D0] = 1, _r[D1] = 64, _r[D2] = 20);
    *(u32 *)(bm + 8) = p, *(u32 *)(rp + 4) = (u32)bm;
    #define ROW(y, a, b) (((u32 *)p)[2 * (y)] == (a) && ((u32 *)p)[2 * (y) + 1] == (b))
    if (p) {
        bad |= (lines_at(r, p, 0, 0, 40, 0, 0, 0) != 231 || !ROW(0, 0xF00AF00A, 0xF0000000)) << 0;
        bad |= (lines_at(r, p, 0, 0, 63, 0, 0, 1) != 208 || !ROW(0, 0xF00AF00A, 0xF00AF00A)) << 1;
        lines_at(r, p, 40, 1, 0, 1, 0, 0), bad |= !ROW(1, 0x07A807A8, 0x07800000) << 2;
        lines_at(r, p, 3, 0, 3, 19, 0, 0);
        for (int i = 0; i < 20; i++)
            v = v << 1 | (((u32 *)p)[2 * i] >> 28 & 1);
        bad |= (v != 0xF00AF) << 3;
        lines_at(r, p, 0, 2, 40, 2, 5, 0), bad |= !ROW(2, 0x0FF50FF5, 0x0F800000) << 4;
        lines_at(r, p, 5, 3, 10, 3, 0, 0), lines_at(r, p, 20, 3, 40, 3, 0, 2);
        bad |= (!ROW(3, 0x07800F00, 0xAF000000) || rp[30] != 251) << 5;
        ((u32 *)p)[8] = ~0u, *(u16 *)(rp + 32) |= 1;
        C(Gfx, -354, _r[A1] = r, _r[D0] = 1), C(Gfx, -240, _r[A1] = r, _r[D0] = 0, _r[D1] = 4);
        C(Gfx, -246, _r[A1] = r, _r[D0] = 31, _r[D1] = 4), C(Gfx, -228, (void)0);
        bad |= !ROW(4, 0xF00AF00A, 0) << 6;
        C(Sys, -210, _r[A1] = p, _r[D0] = 160);
    }
    ok("line pattern", p && !bad, bad, rp[30]);
}
/* CallHookPkt: the hook's answer, and the caller's a4 back when the hook has left its own in it */
__asm__(".text\nspoil: moveq #7,%d0\n lea 0x44,%a4\n rts\n");
static void check_hook(void)
{
    extern void spoil(void);
    static u32 hook[5];
    void *u = (void *)C(Sys, -552, _r[A1] = (u32)"utility.library", _r[D0] = 0);
    u32 r = 0, k = 0;
    hook[2] = (u32)spoil;
    if (u)
        __asm__ volatile("move.l %%a6,-(%%sp)\n lea 0x4a4,%%a4\n move.l %2,%%a0\n move.l %3,%%a6\n jsr -102(%%a6)\n move.l (%%sp)+,%%a6\n"
                         " move.l %%a4,%1\n move.l %%d0,%0"
                         : "=&d"(r), "=&d"(k) : "d"(hook), "d"(u) : "d0", "d1", "a0", "a1", "a4", "cc", "memory");
    ok("a hook's a4", r == 7 && k == 0x4a4, r, k);
}
/* dos's answers are in d1 too (MeetBall reads with the handle Open left there) */
static void check_d1(void)
{
    u32 a = 0, b = 0, d = (u32)C(Sys, -552, _r[A1] = (u32)"dos.library", _r[D0] = 0);
    __asm__ volatile("move.l %%a6,-(%%sp)\n move.l %3,%%a6\n move.l %2,%%d1\n moveq #-2,%%d2\n jsr -84(%%a6)\n"
                     " move.l %%d0,%0\n move.l %%d1,%1\n jsr -90(%%a6)\n move.l (%%sp)+,%%a6"
                     : "=&d"(a), "=&d"(b) : "d"((u32)"SYS:"), "a"(d) : "d0", "d1", "d2", "a0", "a1", "cc", "memory");
    ok("dos answers in d1", a && a == b, a, b);
}
/* the program's folder by its name, though it was started as ./gcalls: no "." and no / at the end */
static void check_dirname(void)
{
    char nm[128] = "";
    u32 r = C(Dos, -402, _r[D1] = C(Dos, -600), _r[D2] = (u32)nm, _r[D3] = sizeof nm), n = len(nm), bad = 0;     /* NameFromLock */
    for (u32 i = 0; i + 1 < n; i++)
        bad |= nm[i] == '/' && (nm[i + 1] == '.' || nm[i + 1] == '/');
    bad |= differ(nm, "Zenix:", 6) << 1;               /* the volume, never an assign's name (d57 29.19) */
    ok("program dir's name", r && n > 1 && !bad && nm[n - 1] != '/' && nm[n - 1] != '.', n, bad);
}
/* potgo.resource: the mouse port's bits are the system's, the others free once (the same on 3.1 and 3.2) */
static void check_pot(void)
{
    void *p = (void *)C(Sys, -498, _r[A1] = (u32)"potgo.resource");
    u32 a = 0, b = 1, c = 0;
    if (p) {
        a = C(p, -6, _r[D0] = 0xFFFF), b = C(p, -6, _r[D0] = 0xFFFF);
        C(p, -12, _r[D0] = 0xF000), c = C(p, -6, _r[D0] = 0xFFFF);
        C(p, -12, _r[D0] = 0xF001);
    }
    ok("button bits", a == 0xF001 && !b && c == 0xF000, a, c);
}
/* misc.resource and potgo.resource: a part taken once, given back, and the button bits (the whole-machine mode) */
static void check_misc(void)
{
    u32 m = C(Sys, -498, _r[A1] = (u32)"misc.resource"), p = C(Sys, -498, _r[A1] = (u32)"potgo.resource"), a = 1, b = 0, c = 1, d = 0;
    static const char me[] = "gcalls";
    if (m && p) {
        a = C((void *)m, -6, _r[D0] = 2, _r[A1] = (u32)me), b = C((void *)m, -6, _r[D0] = 2, _r[A1] = (u32)"other");
        C((void *)m, -12, _r[D0] = 2), c = C((void *)m, -6, _r[D0] = 2, _r[A1] = (u32)me), C((void *)m, -12, _r[D0] = 2);
        d = C((void *)p, -6, _r[D0] = 0xF000) << 16, d |= C((void *)p, -6, _r[D0] = 0x3000), C((void *)p, -12, _r[D0] = 0xF000);
    }
    ok("misc and potgo", m && p && !a && b == (u32)me && !c && d == 0xF0000000, m, d);
}
/* PrintIText: the letters Text draws at the same place, the RastPort's pens left as they were */
static void check_itext(void)
{
    static u8 rp[100], it[20];
    u32 r = (u32)rp, bm = C(Gfx, -918, _r[D0] = 64, _r[D1] = 32, _r[D2] = 2, _r[D3] = 1), bad = 0, set = 0;
    C(Gfx, -198, _r[A1] = r), *(u32 *)(rp + 4) = bm;
    if (bm) {
        u32 base = *(u16 *)(rp + 62);
        it[0] = 1, *(u16 *)(it + 4) = 2, *(u16 *)(it + 6) = 1, *(const char **)(it + 12) = "Hg";   /* pen 1, JAM1, 2,1 */
        rp[25] = 2;
        C(Int, -216, _r[A0] = r, _r[A1] = (u32)it, _r[D0] = 3, _r[D1] = 2);
        bad = rp[25] != 2;
        C(Gfx, -354, _r[A1] = r, _r[D0] = 0), C(Gfx, -342, _r[A1] = r, _r[D0] = 1);
        C(Gfx, -240, _r[A1] = r, _r[D0] = 5, _r[D1] = 19 + base), C(Gfx, -60, _r[A1] = r, _r[A0] = (u32)"Hg", _r[D0] = 2);
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < 40; x++)
                set += rpx(r, x, y), bad += rpx(r, x, y) != rpx(r, x, y + 16);
        C(Gfx, -924, _r[A0] = bm);
    }
    ok("printitext", set > 20 && !bad, set, bad);
}
/* an interleaved BitMap, its rows, a friend's (3.1's answers, d29 16.49), and drawing in it: SetRast gives each plane its
 * own bit, and nothing past the last row */
static void check_interleaved(void)
{
    static u8 rp[100];
    u32 r = (u32)rp, a = C(Gfx, -918, _r[D0] = 37, _r[D1] = 6, _r[D2] = 4, _r[D3] = 6), bad = 0;
    u32 f = C(Gfx, -918, _r[D0] = 37, _r[D1] = 6, _r[D2] = 4, _r[D3] = 0, _r[A0] = a);
    u32 how = a && f ? *(u16 *)a << 16 | *(u16 *)f : 0, p = a ? *(u32 *)(a + 8) : 0;
    u32 apart = a ? *(u32 *)(a + 12) - p : 0, fl = a ? C(Gfx, -960, _r[A0] = a, _r[D1] = 12) & 12 : 0;
    if (a && f && apart == 8) {
        C(Gfx, -198, _r[A1] = r), *(u32 *)(rp + 4) = a;
        *(u16 *)(a + 2) = 5;            /* a row fewer: the sixth shows what runs over */
        for (int i = 0; i < 32; i++)
            ((u8 *)p)[5 * 32 + i] = 0x5A;
        C(Gfx, -234, _r[A1] = r, _r[D0] = 5);
        for (int i = 0; i < 6 * 32; i++)
            bad += ((u8 *)p)[i] != (i >= 5 * 32 ? 0x5A : i / 8 % 4 == 0 || i / 8 % 4 == 2 ? 0xFF : 0);
        C(Gfx, -342, _r[A1] = r, _r[D0] = 10), C(Gfx, -306, _r[A1] = r, _r[D0] = 3, _r[D1] = 2, _r[D2] = 400, _r[D3] = 2);
        for (int x = 0; x < 64; x++)
            bad += rpx(r, x, 2) != (x < 3 ? 5u : 10u) || rpx(r, x, 3) != 5;
        *(u16 *)(a + 2) = 6;
    }
    ok("interleaved drawing", how == (32u << 16 | 24) && apart == 8 && fl == 12 && !bad, how, bad << 8 | fl);
    C(Gfx, -924, _r[A0] = a), C(Gfx, -924, _r[A0] = f);
}
/* QBlit, whole-machine mode only (d29 16.50): the function called until it answers 0, here the third time, the chips in a0;
 * then the cleanup; nothing while the blitter is owned. SelectOutput, WriteChars, CurrentTime and DoubleClick there too */
asm(".text\n.globl qbfn\nqbfn: addq.l #1,20(%a1)\n cmp.l #0xDFF000,%a0\n beq.s 1f\n add.l #100,20(%a1)\n"
    "1: cmp.l #3,20(%a1)\n sne %d0\n and.l #1,%d0\n rts\n.globl qbcl\nqbcl: addq.l #1,24(%a1)\n rts\n");
static void check_qblit(void)
{
    extern void qbfn(void), qbcl(void);
    static u8 n[2][28];
    for (int i = 0; i < 2; i++)
        *(u32 *)(n[i] + 4) = (u32)qbfn, n[i][8] = i ? 0 : 0x40, *(u16 *)(n[i] + 12) = 200, *(u32 *)(n[i] + 14) = (u32)qbcl;
    C(Gfx, -456), C(Gfx, -276, _r[A1] = (u32)n[0]), C(Gfx, -276, _r[A1] = (u32)n[1]);
    u32 held = *(u32 *)(n[0] + 20) + *(u32 *)(n[1] + 20);
    C(Gfx, -462);
    u32 a = *(u32 *)(n[0] + 20) << 16 | *(u32 *)(n[0] + 24) << 12 | *(u32 *)(n[1] + 20) << 4 | *(u32 *)(n[1] + 24);
    *(u32 *)(n[1] + 20) = 0;
    C(Gfx, -294, _r[A1] = (u32)n[1]);
    ok("qblit", !held && a == 0x31030 && *(u32 *)(n[1] + 20) == 3, held, a);
    u32 fh = open("T:gcalls.q", 1006), old = C(Dos, -300, _r[D1] = fh), w = C(Dos, -942, _r[D1] = (u32)"abcd", _r[D2] = 3);
    C(Dos, -948, _r[D1] = (u32)"ef");
    u32 back = C(Dos, -300, _r[D1] = old);
    char b[8];
    close(fh), fh = open("T:gcalls.q", 1005);
    s32 k = get(fh, b, 8);
    close(fh), C(Dos, -72, _r[D1] = (u32)"T:gcalls.q");
    ok("selectoutput", old && back != old && w == 3 && k == 5 && !differ(b, "abcef", 5), w, (u32)k);
    u32 s = 0, m = ~0u;
    C(Int, -84, _r[A0] = (u32)&s, _r[A1] = (u32)&m);
    static u32 ds[3];
    C(Dos, -192, _r[D1] = (u32)ds);     /* DateStamp: the same time */
    u32 dd = ds[0] * 86400 + ds[1] * 60 + ds[2] / 50 - s;
    /* (0 in both: Zenix does not know the time, as when a warped test machine's battery clock seems to stand still) */
    ok("current time", (s || !ds[0]) && dd < 3, s, dd);
    ok("double click", m < 1000000 && C(Int, -102, _r[D0] = 7, _r[D1] = 900000, _r[D2] = 8, _r[D3] = 300000) &&
       !C(Int, -102, _r[D0] = 7, _r[D1] = 100000, _r[D2] = 7, _r[D3] = 700000), s, m);
}
/* DrawImage: PlanePick, PlaneOnOff, a width that is no whole word, and the RastPort left as it was (22.19) */
static void check_image(void)
{
    static u8 rp[100], im[20];
    static const u16 bits[4] = { 0xA5C3, 0x9000, 0x0FF0, 0x6000 };  /* 20 pixels wide, two rows */
    u32 r = (u32)rp, bm = C(Gfx, -918, _r[D0] = 64, _r[D1] = 8, _r[D2] = 3, _r[D3] = 1), bad = 0;
    u32 chip = C(Sys, -198, _r[D0] = 8, _r[D1] = 2);
    C(Gfx, -198, _r[A1] = r), *(u32 *)(rp + 4) = bm;
    if (bm && chip) {
        for (int i = 0; i < 4; i++)
            ((u16 *)chip)[i] = bits[i];
        *(u16 *)(im + 4) = 20, *(u16 *)(im + 6) = 2, *(u16 *)(im + 8) = 1, *(u32 *)(im + 10) = chip, im[14] = 2, im[15] = 1;
        rp[25] = 5, rp[26] = 4, rp[28] = 0;
        C(Int, -114, _r[A0] = r, _r[A1] = (u32)im, _r[D0] = 3, _r[D1] = 1);
        for (int y = 0; y < 5; y++)
            for (int x = 0; x < 40; x++) {
                int in = x >= 3 && x < 23 && y >= 1 && y < 3, k = x - 3;
                u32 want = in ? 1u | (u32)(bits[(y - 1) * 2 + k / 16] >> (15 - k % 16) & 1) << 1 : 0;
                bad += rpx(r, x, y) != want;
            }
    }
    ok("drawimage", bm && chip && !bad && rp[25] == 5 && rp[26] == 4 && !rp[28], bad, rp[25] << 8 | rp[28]);
    /* the letter spacing stays through SetFont; DrawImage writes every plane whatever the mask (3.1, 23.46) */
    u32 tf = *(u32 *)(rp + 52), px = 0;
    *(u16 *)(rp + 64) = 3, rp[24] = 0;
    if (bm && chip && tf) {
        C(Gfx, -66, _r[A1] = r, _r[A0] = tf);
        C(Int, -114, _r[A0] = r, _r[A1] = (u32)im, _r[D0] = 3, _r[D1] = 5);
        px = rpx(r, 3, 5);
    }
    ok("SetFont, DrawImage", *(u16 *)(rp + 64) == 3 && px == 3 && !rp[24], *(u16 *)(rp + 64), px);
    rp[24] = 0xFF;
    if (chip)
        C(Sys, -210, _r[A1] = chip, _r[D0] = 8);
    if (bm)
        C(Gfx, -924, _r[A0] = bm);
}
static void check_borders(void)
{
    static const struct { u32 fl; s16 l, t, w, h; u16 gf, act; u8 want[4]; } b[] = {    /* left, top, right, bottom */
        { 0, 0, 0, 0, 0, 0, 0, { 4, 2, 4, 2 } }, { 2, 0, 0, 0, 0, 0, 0, { 4, 11, 4, 2 } },
        { 1, 0, 0, 0, 0, 0, 0, { 4, 2, 18, 2 } }, { 0x11, 0, 0, 0, 0, 0, 0, { 4, 2, 18, 2 } },
        { 0x21, 0, 0, 0, 0, 0, 0, { 4, 2, 4, 10 } }, { 0x31, 0, 0, 0, 0, 0, 0, { 4, 2, 18, 10 } },
        { 2, -15, 20, 14, 30, 0x10, 0x10, { 4, 11, 16, 2 } }, { 2, -25, 20, 10, 30, 0x10, 0x10, { 4, 11, 26, 2 } },
        { 2, 20, -12, 50, 11, 8, 0x80, { 4, 11, 4, 13 } }, { 2, 0, 20, 20, 30, 0, 0x20, { 20, 11, 4, 2 } },
        { 2, 5, 20, 20, 30, 0, 0x20, { 25, 11, 4, 2 } }, { 2, 30, 0, 20, 20, 0, 0x40, { 4, 20, 4, 2 } },
        { 0x31, 20, -8, 50, 6, 8, 0x80, { 4, 2, 18, 10 } }, { 2, 270, 20, 14, 30, 0, 0x10, { 4, 11, 30, 2 } },
        { 0x800, -15, 20, 14, 30, 0x10, 0x10, { 0, 0, 16, 0 } } };
    u32 bad = 0, got = 0;
    for (u32 i = 0; i < sizeof b / sizeof *b; i++) {
        static u8 g[44];
        for (int k = 0; k < 44; k++)
            g[k] = 0;
        *(s16 *)(g + 4) = b[i].l, *(s16 *)(g + 6) = b[i].t, *(s16 *)(g + 8) = b[i].w, *(s16 *)(g + 10) = b[i].h;
        *(u16 *)(g + 12) = b[i].gf, *(u16 *)(g + 14) = b[i].act, *(u16 *)(g + 16) = 1;
        u32 wt[] = { 0x80000064, 20, 0x80000065, 20, 0x80000066, 300, 0x80000067, 100, 0x8000006B, b[i].fl,
                     0x8000006C, b[i].act ? (u32)g : 0, 0 };
        u32 w = C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt);
        int same = w != 0;
        for (int k = 0; w && k < 4; k++)
            same &= *(u8 *)(w + 54 + (u32)k) == b[i].want[k];
        if (!same && !bad)
            got = w ? *(u16 *)(w + 54) << 16 | *(u16 *)(w + 56) : 0;
        bad |= (u32)!same << i;
        if (w)
            C(Int, -72, _r[A0] = w);
    }
    ok("borders", !bad, bad, got);
}
/* a window's frame and title are drawn whatever the program set in the window's RastPort (22.16: CygnusEd's mask) */
static void check_frame(void)
{
    u32 wt[] = { 0x80000064, 20, 0x80000065, 20, 0x80000066, 200, 0x80000067, 60, 0x8000006E, (u32)"HW", 0 };
    u32 w = C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt), sum[2] = { 0, 0 };
    if (!w) {
        ok("frame", 0, 0, 0);
        return;
    }
    u32 r = *(u32 *)(w + 50);
    for (int k = 0; k < 50 && !(*(u32 *)(w + 24) & 0x2000); k++)     /* (its title changes when it becomes the active one) */
        C(Dos, -198, _r[D1] = 5);
    for (int k = 0; k < 2; k++) {
        for (int y = 0; y < 10; y++)
            for (int x = 0; x < 40; x++)
                sum[k] = sum[k] * 31 + rpx(r, x, y);
        *(u8 *)(r + 24) = 1;
        C(Int, -276, _r[A0] = w, _r[A1] = (u32)(k ? "HW" : ""), _r[A2] = 0xFFFFFFFFu);
        C(Int, -276, _r[A0] = w, _r[A1] = (u32)"HW", _r[A2] = 0xFFFFFFFFu);
    }
    ok("frame", sum[0] == sum[1] && *(u8 *)(r + 24) == 1, sum[0], sum[1]);
    C(Int, -72, _r[A0] = w);
}

/* 23.48: a library that starts as Kickstart 1.3's did (its start code answers 1, gold13.S) opened by its path; a process with
 * a stack of 4096 bytes that has used 3500 of them itself: the runtime's own code has room, and tc_SPLower is where the
 * program's part ends; AttachCxObj leaves no 0 in d0 */
static volatile u32 deep[4];
void deep_c(u32 sp)
{
    u32 me = C(Sys, -294, _r[A1] = 0), lo = *(u32 *)(me + 58), hi = *(u32 *)(me + 62);
    deep[1] = hi - lo, deep[2] = sp - lo;
    u32 l = C(Dos, -84, _r[D1] = (u32)"PROGDIR:gcalls", _r[D2] = (u32)-2);
    deep[3] = l != 0;
    if (l)
        C(Dos, -90, _r[D1] = l);
    deep[0] = 1;
}
void deep_in(void);
__asm__(".text\n.even\ndeep_in:\n\tlea -3500(%sp),%sp\n\tmove.l %sp,-(%sp)\n\tjsr deep_c\n\taddq.l #4,%sp\n\tlea 3500(%sp),%sp\n\trts\n");
/* a process on a stack of its own writes over the bottom of the one it was given, and waits: no overflow (Messlabor) */
u32 ownstk[1024], ownsp;
void moved_c(void)
{
    u32 lo = *(u32 *)(C(Sys, -294, _r[A1] = 0) + 58);
    for (u32 a = lo - 8192; a < lo - 8192 + 64; a += 4)
        *(u32 *)a = 0;
    C(Dos, -198, _r[D1] = 2);
    deep[0] = 2;
}
void moved_in(void);
__asm__(".text\n.even\nmoved_in:\n\tmove.l %sp,ownsp\n\tlea ownstk+4096,%sp\n\tjsr moved_c\n\tmove.l ownsp,%sp\n\trts\n");
/* the condition codes through exec: SetSR's are set when it returns (one bit of them by its mask), GetCC's are the caller's */
u32 ccs(void *sys);
__asm__(".text\n.even\nccs:\n\tmovem.l %d2-%d4/%a6,-(%sp)\n\tmove.l 20(%sp),%a6\n\tmoveq #0x15,%d0\n\tmoveq #0x1f,%d1\n"
        "\tjsr -144(%a6)\n\tmove.w %ccr,%d2\n\tmove.w #0,%ccr\n\tmoveq #4,%d0\n\tmoveq #4,%d1\n\tmove.w #0x11,%ccr\n"
        "\tjsr -144(%a6)\n\tmove.w %ccr,%d3\n\tmove.l %d0,%d4\n\tmove.w #0x1a,%ccr\n\tjsr -528(%a6)\n\tand.l #0x1f,%d0\n"
        "\tlsl.l #8,%d0\n\tmove.b %d2,%d0\n\tlsl.l #8,%d0\n\tmove.b %d3,%d0\n\tlsl.l #8,%d0\n\tmove.b %d4,%d0\n"
        "\tmovem.l (%sp)+,%d2-%d4/%a6\n\trts\n");
static void check_old(void)
{
    u32 cc = ccs(Sys);
    ok("SetSR, GetCC", cc == 0x1A151511, cc, 0);
    /* no window of ours: IntuitionBase's ActiveWindow is still one, on the Workbench screen (ACE Basic's start code) */
    u32 aw = *(u32 *)((u8 *)Int + 52), as = *(u32 *)((u8 *)Int + 56);
    ok("an active window", aw && as && *(u32 *)(aw + 46) == as && *(u32 *)(aw + 50) == as + 84 && *(u16 *)(aw + 8) == *(u16 *)(as + 12), aw, as);
    void *z = (void *)C(Sys, -552, _r[A1] = (u32)"PROGDIR:gold13", _r[D0] = 3);
    u32 v = z ? *(u16 *)((u8 *)z + 20) : 0, d = z ? C(z, -30, _r[D0] = 20) : 0;
    if (z)
        C(Sys, -414, _r[A1] = (u32)z);
    ok("an old library", v == 3 && d == 41, v, d);
    /* the process's array of segment lists: the program's own is the fourth (CanDo's programs find their pages by it) */
    u32 me = C(Sys, -294, _r[A1] = 0), *sa = (u32 *)(*(u32 *)(me + 128) << 2);
    ok("pr_SegList", sa && sa[0] == 2 && sa[3] && sa[3] == *(u32 *)((*(u32 *)(me + 172) << 2) + 60), sa ? sa[0] : 0, sa ? sa[3] : 0);
    static u32 mp[9];                   /* AddPort: a port kept in 32 bytes, something else of the program's after it */
    u8 *lt = (u8 *)mp + 32;
    mp[2] = 0, mp[8] = 0x636F6E73;
    C(Sys, -354, _r[A1] = (u32)mp);
    u32 lh = mp[5] == (u32)(mp + 6) && !mp[6] && mp[7] == (u32)(mp + 5);
    C(Sys, -360, _r[A1] = (u32)mp);
    ok("a short port", lh && lt[0] == 0x63 && lt[1] == 0x6F, lh, lt[0]);
    u32 l = C(Dos, -84, _r[D1] = (u32)"PROGDIR:gcalls", _r[D2] = (u32)-2), m;
    C(Dos, -90, _r[D1] = l), C(Dos, -90, _r[D1] = l);       /* (nVmDIZ gives its lock back twice) */
    l = C(Dos, -84, _r[D1] = (u32)"PROGDIR:gcalls", _r[D2] = (u32)-2), m = C(Dos, -96, _r[D1] = l);
    ok("a lock given back twice", l && m && l != m, l, m);
    C(Dos, -90, _r[D1] = l), C(Dos, -90, _r[D1] = m);
    static u32 np[] = { 0x800003EB, (u32)deep_in, 0x800003F3, 4096, 0x800003F4, (u32)"deep", 0 };
    deep[0] = 0;
    C(Dos, -498, _r[D1] = (u32)np);
    for (int i = 0; i < 50 && !deep[0]; i++)
        C(Dos, -198, _r[D1] = 2);
    C(Dos, -198, _r[D1] = 2);           /* (its end: a guard overwritten is found at the switch) */
    ok("a small stack", deep[0] && deep[1] == 4096 && deep[2] < 600 && deep[3], deep[1], deep[2]);
    np[1] = (u32)moved_in;
    C(Dos, -498, _r[D1] = (u32)np);
    for (int i = 0; i < 50 && deep[0] != 2; i++)
        C(Dos, -198, _r[D1] = 2);
    C(Dos, -198, _r[D1] = 2);
    ok("a stack left", deep[0] == 2, deep[0], 0);
    /* PackStructureTags and back: a signed byte, a word, a long, a flag, one turned over, a new base, one way only */
    static const u32 pt[] = { 0x80001000, 0x80000000 | 1 << 16 | 1, 0x08000000 | 2 << 16 | 2, 0x10000000 | 3 << 16 | 4, 0x18000000 | 4 << 16 | 3 << 13 | 8,
                              0x98000000 | 5 << 16 | 4 << 13 | 8, 0x30000000 | 6 << 16 | 12, 0xFFFFFFFF, 0x80002000, 0x10000000 | 1 << 16 | 16, 0 };
    u32 st[5] = { 0, 0, 0x10000000, 7, 0 }, o[7] = { 0 }, Ut = C(Sys, -552, _r[A1] = (u32)"utility.library", _r[D0] = 39);
    u32 ti[] = { 0x80001001, (u32)-5, 0x80001002, 0xABCD, 0x80001003, 0x12345678, 0x80001004, 1, 0x80001005, 1, 0x80001006, 9, 0x80002001, 77, 0 };
    u32 to[] = { 0x80001001, (u32)o, 0x80001002, (u32)(o + 1), 0x80001003, (u32)(o + 2), 0x80001004, (u32)(o + 3), 0x80001005, (u32)(o + 4),
                 0x80001006, (u32)(o + 5), 0x80002001, (u32)(o + 6), 0 };
    u32 n1 = C((void *)Ut, -210, _r[A0] = (u32)st, _r[A1] = (u32)pt, _r[A2] = (u32)ti), n2 = C((void *)Ut, -216, _r[A0] = (u32)st, _r[A1] = (u32)pt, _r[A2] = (u32)to);
    ok("PackStructureTags", n1 == 6 && n2 == 7 && st[0] == 0x00FBABCD && st[1] == 0x12345678 && st[2] == 0x08000000 && st[3] == 7 && st[4] == 77 &&
       o[0] == (u32)-5 && o[1] == 0xABCD && o[2] == 0x12345678 && o[3] == 1 && o[4] == 1 && o[5] == 7 && o[6] == 77, n1 << 16 | n2, st[2]);
    void *Cx = (void *)C(Sys, -552, _r[A1] = (u32)"commodities.library", _r[D0] = 0);
    u32 a = Cx ? C(Cx, -30, _r[D0] = 1, _r[A0] = _r[A1] = 0) : 0, b = Cx ? C(Cx, -30, _r[D0] = 3, _r[A0] = _r[A1] = 0) : 0;
    u32 r = a && b ? C(Cx, -84, _r[A0] = a, _r[A1] = b) : 0;
    if (a)
        C(Cx, -54, _r[A0] = a);
    if (Cx)
        C(Sys, -414, _r[A1] = (u32)Cx);
    ok("AttachCxObj", r != 0, a, r);
}

/* CloseWorkBench: yes, but not with a window of the program's on the desktop; the default font's and the desktop's font names
 * are memory, IntuitionBase's old copies of the bases, IsInteractive of no file handle (23.47) */
static void check_closewb(void)
{
    u32 wt[] = { 0x80000064, 20, 0x80000065, 20, 0x80000066, 200, 0x80000067, 60, 0 };
    u32 a = C(Int, -78, (void)0), w = C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt), b = C(Int, -78, (void)0);
    if (w)
        C(Int, -72, _r[A0] = w);
    ok("CloseWorkBench", a == 1 && w && !b, a, b);
    u32 s = C(Int, -510, _r[A0] = 0), bad = 0;
    bad |= !C(Sys, -534, _r[A1] = *(u32 *)(*(u32 *)((u8 *)Gfx + 154) + 10));
    bad |= (!s || !C(Sys, -534, _r[A1] = **(u32 **)(s + 40))) << 1;
    bad |= (*(u32 *)((u8 *)Int + 96) != (u32)Sys || *(u32 *)((u8 *)Int + 100) != (u32)Gfx) << 2;
    bad |= (C(Dos, -216, _r[D1] = 0x02E56CEC) != 0) << 3;
    static u8 px[112], rp2[100];
    u32 got = 0, odd = 0;
    for (int i = 0; i < 112; i++)
        px[i] = 0xAA;
    for (int i = 0; s && i < 100; i++)
        rp2[i] = ((u8 *)s)[84 + i];
    *(u32 *)rp2 = 0;
    if (s)
        got = C(Gfx, -768, _r[A0] = s + 84, _r[D0] = 425, _r[D1] = 2, _r[D2] = 100, _r[A2] = (u32)px, _r[A1] = (u32)rp2);
    for (int i = 0; i < 100; i++)
        odd += px[i] != px[0];
    if (s)
        C(Int, -516, _r[A0] = 0, _r[A1] = s);
    ok("names and bases", !bad, bad, s);
    ok("the screen's pixels", got == 100 && !odd && px[0] < 16 && px[100] == 0xAA, got, odd << 8 | px[0]);
}
/* the colours a new ColorMap and a new screen have (28, measured on 3.1) */
static void check_colours(void)
{
    static const u8 at[8] = { 0, 4, 11, 17, 19, 40, 100, 255 };
    static const u16 map[8] = { 0x000, 0x00F, 0xEB0, 0x111, 0x333, 0x488, 0xAFF, 0x77E },
                     scr[8] = { 0xAAA, 0x00F, 0xEB0, 0xE44, 0xEEC, 0x488, 0xAFF, 0x77E };
    u32 tg[] = { 0x80000025, 8, 0x80000028, 0, 0 };
    u32 cm = C(Gfx, -570, _r[D0] = 256), s = C(Int, -612, _r[A0] = 0, _r[A1] = (u32)tg), bad = 0, rgb[3];
    for (int k = 0; k < 2 && cm && s; k++)
        for (int i = 0; i < 8; i++) {
            C(Gfx, -900, _r[A0] = k ? *(u32 *)(s + 48) : cm, _r[D0] = at[i], _r[D1] = 1, _r[A1] = (u32)rgb);
            u32 v = rgb[0] >> 28 << 8 | rgb[1] >> 28 << 4 | rgb[2] >> 28;
            if (v != (k ? scr[i] : map[i]) && !bad)
                bad = (u32)(k + 1) << 28 | (u32)i << 16 | v;
        }
    if (cm) {                           /* the map is the program's: a colour set in it is read back */
        C(Gfx, -630, _r[A0] = cm, _r[D0] = 200, _r[D1] = 1, _r[D2] = 2, _r[D3] = 3);
        u32 v = C(Gfx, -582, _r[A0] = cm, _r[D0] = 200);
        if (v != 0x123 && !bad)
            bad = 3u << 28 | v;
    }
    if (s)
        C(Int, -66, _r[A0] = s);
    if (cm)
        C(Gfx, -576, _r[A0] = cm);
    ok("default colours", cm && s && !bad, s, bad);
}
/* a new screen's pens and colours, as AmigaOS 3.1 makes them (d29 16.68) */
static void check_newscreen(void)
{
    static const u32 c32[] = { 2 << 16 | 1, 0x44444444, 0x55555555, 0x66666666, 0x77777777, 0x88888888, 0x99999999, 0 };
    static const s16 cs[] = { 1, 4, 5, 6, 2, 15, 14, 13, -1, 0, 0, 0 };
    u32 bad = 0, rgb[6];
    for (u32 k = 0; k < 2; k++) {
        u32 tg[] = { 0x80000025, 4, 0x80000026, 5, 0x80000027, 6, k ? 0x80000043 : 0x80000029, k ? (u32)c32 : (u32)cs, 0 };
        u32 s = C(Int, -612, _r[A0] = 0, _r[A1] = (u32)tg);
        if (!s) {
            bad |= 1;
            continue;
        }
        const u8 *r = (const u8 *)s + 84;
        C(Gfx, -900, _r[A0] = *(u32 *)(s + 48), _r[D0] = 1, _r[D1] = 2, _r[A1] = (u32)rgb);
        if (!drawing && r[25] == 1)     /* (a window mode screen starts with pen 1) */
            ;
        else if (r[25] != 255 || r[27] != 255 || r[26] || r[28] != 1)
            bad |= 2;
        if (((u8 *)s)[330] != 5 || ((u8 *)s)[331] != 6)
            bad |= 4;
        if (rgb[0] >> 24 != 0x44 || rgb[1] >> 24 != 0x55 || rgb[2] >> 24 != 0x66 || rgb[3] >> 24 != (k ? 0x77 : 0xFF) ||
            rgb[5] >> 24 != (k ? 0x99 : 0xDD))
            bad |= 8;
        C(Int, -66, _r[A0] = s);
    }
    ok("new screen", !bad, bad, 0);
}
/* a window that opens smaller than its own WA_MinWidth and WA_MinHeight keeps the size it opened with */
static void check_small(void)
{
    u32 wt[] = { 0x80000064, 20, 0x80000065, 20, 0x80000066, 200, 0x80000067, 60, 0x80000072, 260, 0x80000073, 140, 0x8000006B, 1, 0 };
    u32 w = C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt);
    if (w) {
        C(Dos, -198, _r[D1] = 50);      /* Delay: the desktop's answer is here */
        C(Gfx, -234, _r[A1] = *(u32 *)(w + 50), _r[D0] = 3);    /* SetRast */
        C(Dos, -198, _r[D1] = 10);
    }
    ok("small window", w && *(s16 *)(w + 8) == 200 && *(s16 *)(w + 10) == 60 && *(s16 *)(w + 18) == 140, w ? *(u16 *)(w + 8) : 0,
       w ? *(u16 *)(w + 10) : 0);
    if (w)
        C(Int, -72, _r[A0] = w);
}

/* a proportional gadget without PROPNEWLOOK has the window's own pens: the trough DetailPen, the knob and the frame
 * BlockPen (23.19, measured on AmigaOS 3.2.1); -1 there means the screen's */
static void check_oldprop(void)
{
    static u8 pi[22], im[20];
    static u32 gd[11];
    u32 wt[] = { 0x80000064, 20, 0x80000065, 20, 0x80000066, 200, 0x80000067, 60, 0x80000068, 3, 0x80000069, 2, 0x8000006B, 0x800, 0 };
    u32 w = C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt);
    wt[9] = wt[11] = 0xFFFFFFFFu;
    u32 v = w ? C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt) : 0;
    if (!v) {
        ok("window's pens", 0, w, 0);
        return;
    }
    u8 *g = (u8 *)gd;                   /* a Gadget: 10,20 120 x 12, GTYP_PROPGADGET, AUTOKNOB | FREEHORIZ */
    *(s16 *)(g + 4) = 10, *(s16 *)(g + 6) = 20, *(s16 *)(g + 8) = 120, *(s16 *)(g + 10) = 12;
    *(u16 *)(g + 14) = 1, *(u16 *)(g + 16) = 3, *(u32 *)(g + 18) = (u32)im, *(u32 *)(g + 34) = (u32)pi;
    *(u16 *)pi = 3, *(u16 *)(pi + 2) = 0x4000, *(u16 *)(pi + 6) = 0x5000;
    C(Int, -42, _r[A0] = w, _r[A1] = (u32)g, _r[D0] = 0xFFFF);
    C(Int, -432, _r[A0] = (u32)g, _r[A1] = w, _r[A2] = 0, _r[D0] = 1);
    u32 r = *(u32 *)(w + 50), p = rpx(r, 10, 26) << 8 | rpx(r, 15, 26) << 4 | rpx(r, 50, 26);
    ok("window's pens", p == 0x232 && *(u16 *)(w + 98) == 0x302 && *(u16 *)(v + 98) == 1, p, *(u16 *)(v + 98));
    /* a string gadget's text at its top, one line and whole characters cleared, whatever the gadget's size */
    static u8 sb[8] = "HHHH", su[8];
    static u32 si[9];
    si[0] = (u32)sb, si[1] = (u32)su, *(s16 *)((u8 *)si + 10) = 8;
    memset(g, 0, 44);
    *(s16 *)(g + 4) = 10, *(s16 *)(g + 6) = 40, *(s16 *)(g + 8) = 61, *(s16 *)(g + 10) = 12, *(u16 *)(g + 16) = 4, *(u32 *)(g + 34) = (u32)si;
    C(Gfx, -342, _r[A1] = r, _r[D0] = 3), C(Gfx, -306, _r[A1] = r, _r[D0] = 5, _r[D1] = 35, _r[D2] = 90, _r[D3] = 58);
    C(Int, -42, _r[A0] = w, _r[A1] = (u32)g, _r[D0] = 0xFFFF);
    C(Int, -432, _r[A0] = (u32)g, _r[A1] = w, _r[A2] = 0, _r[D0] = 1);
    p = rpx(r, 11, 40) << 16 | rpx(r, 65, 47) << 12 | rpx(r, 66, 47) << 8 | rpx(r, 11, 48) << 4 | rpx(r, 11, 39);
    ok("string's place", p == 0x10333, p, 0);
    C(Int, -72, _r[A0] = v), C(Int, -72, _r[A0] = w);
}
static void rbox(u32 r, u32 pen, int x, int y)
{
    C(Gfx, -342, _r[A1] = r, _r[D0] = pen);
    C(Gfx, -306, _r[A1] = r, _r[D0] = (u32)x, _r[D1] = (u32)y, _r[D2] = (u32)x + 7, _r[D3] = (u32)y + 7);
}
static void check_onepic(void)
{
    u32 st[] = { 0x80000023, 320, 0x80000024, 200, 0x80000025, 2, 0 };
    u32 s = C(Int, -612, _r[A0] = 0, _r[A1] = (u32)st);
    u32 wt[] = { 0x80000064, 0, 0x80000065, 0, 0x80000066, 320, 0x80000067, 200, 0x80000070, s, 0x8000006B, 0x800, 0 };
    u32 w = s ? C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt) : 0;
    if (!w) {
        ok("one picture", 0, s, w);
        return;
    }
    u32 sr = s + 84, wr = *(u32 *)(w + 50);
    rbox(sr, 1, 40, 40), rbox(wr, 2, 60, 40);
    u8 *bm = (u8 *)(s + 184);
    for (int k = 0; k < 2; k++)         /* pen 3 at 80, 40 by hand */
        *(u8 *)(*(u32 *)(bm + 8 + 4 * k) + 40 * *(u16 *)bm + 10) = 0xFF;
    ok("one picture", rpx(wr, 41, 41) == 1 && rpx(sr, 61, 41) == 2 && rpx(wr, 81, 40) == 3 && rpx(sr, 81, 40) == 3,
       rpx(wr, 41, 41) << 4 | rpx(sr, 61, 41), rpx(wr, 81, 40));
    u32 w2t[] = { 0x80000064, 30, 0x80000065, 30, 0x80000066, 100, 0x80000067, 60, 0x80000070, s, 0 };
    u32 w2 = C(Int, -606, _r[A0] = 0, _r[A1] = (u32)w2t);
    C(Dos, -198, _r[D1] = 10);          /* (painted at the program's next wait) */
    u32 over = rpx(sr, 45, 45);
    rbox(wr, 3, 40, 60);                /* (under the second window) */
    if (w2)
        C(Int, -72, _r[A0] = w2);
    ok("one picture kept", w2 && over != 1 && rpx(sr, 41, 41) == 1 && rpx(sr, 61, 41) == 2 && rpx(sr, 81, 40) == 3 &&
       rpx(sr, 41, 61) == 3 && rpx(wr, 41, 61) == 3, rpx(sr, 41, 41) << 8 | rpx(sr, 61, 41) << 4 | rpx(sr, 41, 61), over);
    rbox(sr, 1, 100, 100);
    ok("one picture again", rpx(wr, 101, 101) == 1, rpx(wr, 101, 101), 0);
    C(Int, -72, _r[A0] = w);
    /* (25.7) a strip at the bottom with a mere place to click: what the program puts on its screen there stays */
    static u32 gd[11];
    *(u16 *)((u8 *)gd + 4) = 20, *(u16 *)((u8 *)gd + 6) = 10, *(u16 *)((u8 *)gd + 8) = 40, *(u16 *)((u8 *)gd + 10) = 14;
    *(u16 *)((u8 *)gd + 16) = 1;
    u32 w3t[] = { 0x80000064, 0, 0x80000065, 150, 0x80000066, 320, 0x80000067, 50, 0x80000070, s, 0x8000006B, 0x800,
                  0x8000006C, (u32)gd, 0 };
    w = C(Int, -606, _r[A0] = 0, _r[A1] = (u32)w3t);
    rbox(sr, 2, 24, 164), rbox(sr, 1, 100, 164);
    C(Dos, -198, _r[D1] = 10);
    ok("a strip's picture", w && rpx(sr, 25, 165) == 2 && rpx(*(u32 *)(w + 50), 25, 15) == 2 && rpx(sr, 101, 165) == 1,
       rpx(sr, 25, 165), w ? rpx(*(u32 *)(w + 50), 25, 15) : 9);
    if (w)
        C(Int, -72, _r[A0] = w);
    C(Int, -66, _r[A0] = s);
}
/* the window's RastPort with a buffer of the screen in it (29.20): what is drawn there stays, a menu's worth of windows over it too */
static void __attribute__((noinline)) check_through(void)
{
    u32 st[] = { 0x80000023, 320, 0x80000024, 200, 0x80000025, 2, 0 }, s = C(Int, -612, _r[A0] = 0, _r[A1] = (u32)st);
    u32 wt[] = { 0x80000064, 0, 0x80000065, 0, 0x80000066, 320, 0x80000067, 200, 0x80000070, s, 0x8000006B, 0x800, 0 };
    u32 w = s ? C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt) : 0;
    u32 b0 = w ? C(Int, -768, _r[A0] = s, _r[D0] = 1) : 0, b1 = b0 ? C(Int, -768, _r[A0] = s, _r[D0] = 2) : 0;
    if (!b1) {
        ok("a window on a buffer", 0, w, b0);
        return;
    }
    u32 sr = s + 84, wr = *(u32 *)(w + 50), own = *(u32 *)(wr + 4);
    *(u32 *)(wr + 4) = *(u32 *)b1;
    rbox(wr, 2, 40, 40);
    C(Dos, -198, _r[D1] = 10);
    u32 before = rpx(sr, 41, 41);       /* (not on the glass yet) */
    C(Int, -780, _r[A0] = s, _r[A1] = b1);      /* ChangeScreenBuffer */
    rbox(wr, 1, 60, 40);
    C(Dos, -198, _r[D1] = 10);          /* (painted at the program's next wait: the window's own canvas over it, once) */
    u32 on = rpx(sr, 41, 41) << 4 | rpx(sr, 61, 41);
    u32 w2t[] = { 0x80000064, 30, 0x80000065, 30, 0x80000066, 100, 0x80000067, 60, 0x80000070, s, 0 };
    u32 w2 = C(Int, -606, _r[A0] = 0, _r[A1] = (u32)w2t);
    C(Dos, -198, _r[D1] = 10);
    if (w2)
        C(Int, -72, _r[A0] = w2);
    C(Dos, -198, _r[D1] = 10);
    u32 after = rpx(sr, 41, 41) << 4 | rpx(sr, 61, 41);
    ok("a window on a buffer", before != 2 && on == 0x21 && w2 && after == 0x21, on, after);
    *(u32 *)(wr + 4) = own;
    C(Int, -774, _r[A0] = s, _r[A1] = b1), C(Int, -774, _r[A0] = s, _r[A1] = b0);
    C(Int, -72, _r[A0] = w), C(Int, -66, _r[A0] = s);
}
/* a window on a BitMap of the program's own, larger than it (29.1): what is in it shown, what is drawn past the window's edge kept,
 * a gadget's picture in it too, another part shown by ScrollLayer, the program's own bytes by CopySBitMap */
static void __attribute__((noinline)) check_super(void)
{
    u32 st[] = { 0x80000023, 320, 0x80000024, 200, 0x80000025, 2, 0 }, s = C(Int, -612, _r[A0] = 0, _r[A1] = (u32)st);
    u32 bm = C(Gfx, -918, _r[D0] = 400, _r[D1] = 300, _r[D2] = 2, _r[D3] = 1), ly = C(Sys, -552, _r[A1] = (u32)"layers.library");
    if (!s || !bm || !ly) {
        ok("super bitmap", 0, s, bm);
        return;
    }
    u32 bpr = *(u16 *)bm;
#define BYHAND(x, y) do { for (int k = 0; k < 2; k++) *(u8 *)(*(u32 *)(bm + 8 + 4 * k) + (y) * bpr + (x) / 8) = 0xFF; } while (0)
    BYHAND(8, 12);
    static u16 im[10] = { 0, 0, 20, 10, 0, 0, 0, 0x0001 };     /* (no planes: all of it pen 1) */
    static u16 gd[22] = { 0, 0, 100, 60, 20, 10, 4, 0, 1 };     /* GFLG_GADGIMAGE, GTYP_BOOLGADGET: in the inside */
    *(u32 *)(gd + 9) = (u32)im;
    static u16 nw[24] = { 20, 20, 200, 120, 0x0001, 0, 0, 0, 0x0480 | 2 };  /* SUPER_BITMAP, GIMMEZEROZERO, DRAGBAR */
    *(u32 *)(nw + 9) = (u32)gd, *(u32 *)(nw + 15) = s, *(u32 *)(nw + 17) = bm, nw[23] = 15;
    u32 w = C(Int, -204, _r[A0] = (u32)nw);
    if (!w) {
        ok("super bitmap", 0, s, 1);
        return;
    }
    u32 r = *(u32 *)(w + 50), b = *(u32 *)(w + 58), l = *(u32 *)(w + 124);
    int bl = *(u8 *)(w + 54), bt = *(u8 *)(w + 55);
    static u8 own[100];                 /* a RastPort on the BitMap itself */
    C(Gfx, -198, _r[A1] = (u32)own);
    *(u32 *)(own + 4) = bm;
    ok("super bitmap", rpx(b, bl + 9, bt + 12) == 3 && rpx(b, bl + 101, bt + 61) == 1, rpx(b, bl + 9, bt + 12), rpx(b, bl + 101, bt + 61));
    rbox(r, 2, 30, 30), rbox(r, 1, 300, 250);
    ok("... drawn on", rpx(b, bl + 31, bt + 31) == 2 && rpx((u32)own, 31, 31) == 2 && rpx((u32)own, 301, 251) == 1 && rpx(r, 301, 251) == 1 &&
       rpx((u32)own, 101, 61) == 1, rpx(b, bl + 31, bt + 31) << 4 | rpx((u32)own, 31, 31), rpx((u32)own, 301, 251) << 4 | rpx((u32)own, 101, 61));
    C((void *)ly, -72, _r[A1] = l, _r[D0] = 280, _r[D1] = 240);         /* ScrollLayer */
    ok("... scrolled", rpx(b, bl + 21, bt + 11) == 1 && rpx(b, bl + 31, bt + 31) == 0, rpx(b, bl + 21, bt + 11), rpx(b, bl + 31, bt + 31));
    C((void *)ly, -72, _r[A1] = l, _r[D0] = (u32)-280, _r[D1] = (u32)-240);
    BYHAND(64, 40);
    C(Gfx, -450, _r[A0] = l);           /* CopySBitMap */
    ok("... by hand", rpx(b, bl + 65, bt + 40) == 3 && rpx(b, bl + 31, bt + 31) == 2 && rpx(b, bl + 101, bt + 61) == 1, rpx(b, bl + 65, bt + 40),
       rpx(b, bl + 101, bt + 61));
#undef BYHAND
    C(Int, -72, _r[A0] = w);
    ok("... the program's own", rpx((u32)own, 65, 40) == 3 && *(u16 *)(bm + 2) == 300, rpx((u32)own, 65, 40), 0);
    *(u32 *)(nw + 9) = 0, nw[8] = 0x0080 | 2;       /* the same without GIMMEZEROZERO: its picture under the borders (29.26) */
    w = C(Int, -204, _r[A0] = (u32)nw), r = w ? *(u32 *)(w + 50) : 0;
    ok("super bitmap, borders", w && rpx(r, 65, 40) == 3 && rpx(r, 31, 31) == 2 && rpx(r, 0, 60) != 0, w ? rpx(r, 65, 40) : 0, w);
    if (w)
        C(Int, -72, _r[A0] = w);
    C(Gfx, -924, _r[A0] = bm);
    C(Int, -66, _r[A0] = s);
    C(Sys, -414, _r[A1] = ly);
}
/* Insert after the list's end, &lh_Tail: added last (23.60; written through its null successor it would be address 4) */
static void __attribute__((noinline)) check_insert(void)
{
    static u32 l[4], a[4], b[4];
    u32 was, now;
    __asm__ volatile("move.l 4.w,%0" : "=d"(was));
    l[0] = (u32)&l[1], l[1] = 0, l[2] = (u32)&l[0];
    C(Sys, -246, _r[A0] = (u32)l, _r[A1] = (u32)a);
    C(Sys, -234, _r[A0] = (u32)l, _r[A1] = (u32)b, _r[A2] = (u32)&l[1]);
    __asm__ volatile("move.l 4.w,%0" : "=d"(now) : : "memory");
    ok("insert at the end", now == was && l[0] == (u32)a && a[0] == (u32)b && b[0] == (u32)&l[1] && b[1] == (u32)a && l[2] == (u32)b && !l[1],
       a[0], l[2]);
}
/* a screen without pens, the old look (23.59): the DrawInfo's pens are the screen's two; an active window's borders are filled
 * with BlockPen, their gadgets drawn in pen 0 */
static void __attribute__((noinline)) check_old_look(void)
{
    /* DetailPen, BlockPen, then what lines and fills are in and what texts on a fill are in (measured on 3.1) */
    static const u8 pair[5][4] = { { 1, 0, 1, 0 }, { 0, 0, 1, 0 }, { 2, 2, 1, 0 }, { 0, 2, 2, 0 }, { 3, 1, 1, 3 } };
    for (int i = 0; i < 5; i++) {
        const u8 *q = pair[i];
        u32 t[] = { 0x80000023, 320, 0x80000024, 60, 0x80000025, 2, 0x80000026, q[0], 0x80000027, q[1], 0 };
        u32 c = C(Int, -612, _r[A0] = 0, _r[A1] = (u32)t), d = c ? C(Int, -690, _r[A0] = c) : 0;
        const u16 *n = d ? *(const u16 **)(d + 4) : 0;
        ok("old look's pens", n && n[0] == q[0] && n[1] == q[1] && n[2] == q[2] && n[3] == q[2] && n[4] == q[2] && n[5] == q[2] &&
           n[6] == q[3] && n[7] == 0 && n[9] == q[3] && n[10] == q[2], i, n ? n[2] << 4 | n[6] : 99);
        if (c)
            C(Int, -66, _r[A0] = c);
    }
    ok("reserved vector", C(Dos, -24) == 0, 0, 0);
    u32 st[] = { 0x80000023, 320, 0x80000024, 200, 0x80000025, 2, 0x80000026, 2, 0x80000027, 3, 0x80000028, (u32)"Old", 0 };
    u32 s = C(Int, -612, _r[A0] = 0, _r[A1] = (u32)st), dri = s ? C(Int, -690, _r[A0] = s) : 0;
    u32 wt[] = { 0x80000064, 20, 0x80000065, 20, 0x80000066, 200, 0x80000067, 60, 0x80000070, s, 0x8000006B, 0x100E, 0 };
    u32 w = s ? C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt) : 0;
    if (!w || !dri) {
        ok("old look", 0, s, w);
        return;
    }
    const u16 *pn = *(const u16 **)(dri + 4);
    u32 wr = *(u32 *)(w + 50);
    C(Dos, -198, _r[D1] = 5);
    ok("old look", pn[0] == 2 && pn[1] == 3 && pn[2] == 3 && pn[5] == 3 && pn[6] == 2 && pn[7] == 0 && rpx(wr, 3, 3) == 3 && rpx(wr, 7, 5) == 0 &&
       rpx(wr, 18, 5) == 0 && rpx(wr, 177, 5) == 0 && rpx(wr, 190, 6) == 0, rpx(wr, 3, 3) << 8 | rpx(wr, 7, 5) << 4 | rpx(wr, 18, 5), pn[2] << 4 | pn[5]);
    /* a borderless window: no border, but a title bar one line over its font when it has a title or a gadget for one, and that
     * gadget two lines higher; a string gadget's text in pens 1 and 0 whatever the screen's (25.2, all measured on 3.1) */
    u32 bt[] = { 0x80000064, 20, 0x80000065, 90, 0x80000066, 200, 0x80000067, 60, 0x80000070, s, 0x8000006B, 0x1800, 0, 0, 0 };
    u32 v = C(Int, -606, _r[A0] = 0, _r[A1] = (u32)bt), plain = v ? *(u32 *)(v + 54) : 1;
    if (v)
        C(Int, -72, _r[A0] = v);
    bt[11] = 0x1808, bt[12] = 0x8000006E, bt[13] = (u32)"T";            /* a close gadget, a title */
    v = C(Int, -606, _r[A0] = 0, _r[A1] = (u32)bt);
    static u8 buf[8] = "HH";
    static u32 si[9], g[11];
    si[0] = (u32)buf, *(u16 *)((u8 *)si + 10) = 8;
    u16 *gp = (u16 *)g;
    gp[2] = 8, gp[3] = 30, gp[4] = 60, gp[5] = 10, gp[8] = 4, *(u32 *)((u8 *)g + 34) = (u32)si;
    if (v) {
        C(Int, -42, _r[A0] = v, _r[A1] = (u32)g, _r[D0] = 0xFFFF);
        C(Int, -432, _r[A0] = (u32)g, _r[A1] = v, _r[A2] = 0, _r[D0] = 1);
        C(Dos, -198, _r[D1] = 5);
        u32 r = *(u32 *)(v + 50), f = 0;
        for (int x = 0; x < 16; x++)
            f |= 1u << rpx(r, 8 + x, 33);
        ok("borderless", !plain && *(u32 *)(v + 54) == 0x00090000, plain, *(u32 *)(v + 54));
        ok("borderless bar", rpx(r, 150, 0) == 0 && rpx(r, 150, 1) == 3 && rpx(r, 150, 7) == 3 && rpx(r, 150, 8) == 0 && rpx(r, 199, 4) == 0 &&
           rpx(r, 30, 8) == 3 && rpx(r, 5, 0) == 3 && rpx(r, 5, 10) == 3 && rpx(r, 5, 11) == 0,
           rpx(r, 150, 1) << 8 | rpx(r, 150, 8) << 4 | rpx(r, 30, 8), rpx(r, 5, 0) << 4 | rpx(r, 5, 10));
        ok("string pens", f == 3, f, 0);
        static u32 ext[9];              /* a StringExtend's pens, 3 on 2, and the text flush right (29.33) */
        *(u8 *)&ext[1] = 3, *((u8 *)&ext[1] + 1) = 2, si[6] = (u32)ext, gp[7] = 0x2400;
        C(Int, -432, _r[A0] = (u32)g, _r[A1] = v, _r[A2] = 0, _r[D0] = 1);
        u32 le = 0, ri = 0;
        for (int x = 8; x < 68; x++)
            *(x < 52 ? &le : &ri) |= 1u << rpx(r, x, 33);
        ok("string extended", le == 4 && ri == 12, le, ri);
        C(Int, -72, _r[A0] = v);
    }
    C(Int, -696, _r[A0] = s, _r[A1] = dri), C(Int, -72, _r[A0] = w), C(Int, -66, _r[A0] = s);
}
/* a window's size changed by its program (23.61, measured on 3.1): one without a size gadget may be any size, one with it is
 * held to its limits; on the desktop and on a screen of its own */
static void __attribute__((noinline)) check_box(void)
{
    u32 st[] = { 0x80000023, 320, 0x80000024, 200, 0x80000025, 2, 0x80000028, (u32)"Box", 0 };
    u32 s = C(Int, -612, _r[A0] = 0, _r[A1] = (u32)st), z[4], dm = 0, now = 0;
    for (int i = 0; i < 4; i++) {
        u32 wt[] = { 0x80000064, 20, 0x80000065, 20, 0x80000066, 100, 0x80000067, 50, i & 2 ? 0x80000070 : 1, s, 0x8000006B, i & 1 ? 0x100F : 0x100E,
                     0x80000072, 80, 0x80000073, 40, 0x80000074, 200, 0x80000075, 90, 0 };
        u32 w = C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt);
        z[i] = 0;
        if (!w)
            continue;
        C(Dos, -198, _r[D1] = 10);
        C(Int, -486, _r[A0] = w, _r[D0] = 40, _r[D1] = 30, _r[D2] = 250, _r[D3] = 120);     /* ChangeWindowBox */
        now = now * 2 + (*(u32 *)(w + 4) == (40u << 16 | 30) && *(u32 *)(w + 8) == (i & 1 ? 200u << 16 | 90 : 250u << 16 | 120));
        C(Dos, -198, _r[D1] = 25);
        z[i] = *(u32 *)(w + 8);
        volatile u16 *lf = (u16 *)(*(u32 *)*(u32 *)(w + 50) + 30);      /* its layer's Flags: LAYERREFRESH until EndRefresh(TRUE) */
        dm = dm * 2 + !!(*lf & 0x80);
        C(Int, -354, _r[A0] = w), C(Int, -366, _r[A0] = w, _r[D0] = 1);
        dm = dm * 2 + !!(*lf & 0x80);
        C(Int, -288, _r[A0] = w, _r[D0] = (u32)-190, _r[D1] = (u32)-90);    /* SizeWindow */
        now = now * 2 + (*(u32 *)(w + 8) == (i & 1 ? 80u << 16 | 40 : 60u << 16 | 30));
        C(Int, -168, _r[A0] = w, _r[D0] = 7, _r[D1] = 5);                   /* MoveWindow */
        now = now * 2 + (*(u32 *)(w + 4) == (47u << 16 | 35));
        C(Dos, -198, _r[D1] = 25);
        z[i] = z[i] == (i & 1 ? 200u << 16 | 90 : 250u << 16 | 120) ? *(u32 *)(w + 8) : z[i];
        C(Int, -72, _r[A0] = w);
    }
    C(Int, -66, _r[A0] = s);
    ok("box at once", now == 0xFFF, now, 0);       /* (Blitz Basic waits for it without a call: 29.26) */
    ok("damage after growing", dm == 0xAA, dm, 0);
    ok("changed box", z[0] == (60u << 16 | 30) && z[1] == (80u << 16 | 40), z[0], z[1]);
    ok("changed box, own screen", z[2] == (60u << 16 | 30) && z[3] == (80u << 16 | 40), z[2], z[3]);
}
/* a backdrop window as big as its screen, the screen's title bar in front of it (23.51): what the program draws on the
 * screen itself stays when the window is drawn on, and the window's drawing does not reach the bar */
static void __attribute__((noinline)) check_bar(void)
{
    u32 st[] = { 0x80000023, 320, 0x80000024, 200, 0x80000025, 2, 0x80000028, (u32)"Bar", 0 };
    u32 s = C(Int, -612, _r[A0] = 0, _r[A1] = (u32)st);
    u32 wt[] = { 0x80000064, 0, 0x80000065, 0, 0x80000066, 320, 0x80000067, 200, 0x80000070, s, 0x8000006B, 0x900, 0 };
    u32 w = s ? C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt) : 0;
    if (!w) {
        ok("under the bar", 0, s, w);
        return;
    }
    u32 sr = s + 84, wr = *(u32 *)(w + 50), was = rpx(sr, 150, 5);
    rbox(wr, 2, 20, 40), rbox(sr, 1, 40, 40), rbox(wr, 2, 60, 40);
    C(Int, -222, _r[A0] = *(u32 *)(w + 62), _r[A1] = w, _r[A2] = 0);   /* RefreshGadgets */
    C(Dos, -198, _r[D1] = 5);
    ok("under the bar", rpx(sr, 21, 41) == 2 && rpx(sr, 41, 41) == 1 && rpx(wr, 41, 41) == 1 && rpx(sr, 61, 41) == 2,
       rpx(sr, 21, 41) << 8 | rpx(sr, 41, 41) << 4 | rpx(sr, 61, 41), rpx(wr, 41, 41));
    C(Gfx, -342, _r[A1] = wr, _r[D0] = was ^ 3);
    C(Gfx, -306, _r[A1] = wr, _r[D0] = 140, _r[D1] = 2, _r[D2] = 160, _r[D3] = 20);
    C(Gfx, -324, _r[A1] = wr, _r[D0] = 150, _r[D1] = 5);                /* (WritePixel) */
    ok("the bar stays", rpx(sr, 150, 5) == was && rpx(sr, 150, 15) == (was ^ 3), rpx(sr, 150, 5), rpx(sr, 150, 15));
    u8 *p = *(u8 **)(*(u32 *)(wr + 4) + 8) + *(u16 *)*(u32 *)(wr + 4) * 60;     /* by hand into the window's BitMap */
    p[10] = 0xFF;
    ok("by the window's BitMap", rpx(sr, 83, 60) & 1, rpx(sr, 83, 60), 0);
    C(Int, -282, _r[A0] = s, _r[D0] = 0);                               /* ShowTitle(FALSE): what was drawn under it */
    ok("behind the bar", rpx(sr, 150, 5) == (was ^ 3) && rpx(sr, 150, 15) == (was ^ 3) && rpx(sr, 41, 41) == 1,
       rpx(sr, 150, 5) << 4 | rpx(sr, 150, 15), was);
    C(Int, -72, _r[A0] = w), C(Int, -66, _r[A0] = s);
}
/* the same with a backdrop window below the bar and another window over it all the time, on a screen in a desktop window
 * (23.19): what is written into the planes stays, what is drawn under the other window is there when that one goes */
static void byhand(u32 s, int x, int y)
{
    u8 *bm = (u8 *)(s + 184);
    for (int k = 0; k < 2; k++)
        *(u8 *)(*(u32 *)(bm + 8 + 4 * k) + (u32)y * *(u16 *)bm + (u32)x / 8) = 0xFF;
}
static void check_over(void)
{
    u32 st[] = { 0x80000023, 640, 0x80000024, 200, 0x80000025, 2, 0x80000032, 0x8000, 0 };
    u32 s = C(Int, -612, _r[A0] = 0, _r[A1] = (u32)st);
    u32 wt[] = { 0x80000064, 0, 0x80000065, 12, 0x80000066, 640, 0x80000067, 188, 0x80000070, s, 0x8000006B, 0x900, 0 };
    u32 vt[] = { 0x80000064, 100, 0x80000065, 50, 0x80000066, 120, 0x80000067, 60, 0x80000070, s, 0 };
    u32 w = s ? C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt) : 0, v = w ? C(Int, -606, _r[A0] = 0, _r[A1] = (u32)vt) : 0;
    if (!v) {
        ok("written over", 0, s, w);
        return;
    }
    u32 sr = s + 84, wr = *(u32 *)(w + 50), vr = *(u32 *)(v + 50);
    C(Dos, -198, _r[D1] = 10);
    byhand(s, 40, 32);
    rbox(wr, 1, 60, 20), rbox(wr, 1, 20, 10), rbox(wr, 1, 60, 40);     /* (around it) */
    C(Dos, -198, _r[D1] = 10);
    ok("written over", rpx(sr, 41, 32) == 3 && rpx(wr, 41, 20) == 3 && rpx(sr, 61, 33) == 1, rpx(sr, 41, 32), rpx(wr, 41, 20));
    rbox(vr, 3, 20, 20), rbox(wr, 2, 104, 60);          /* the second is at 104, 72 of the screen, under the other window */
    u32 r = rpx(wr, 105, 61);
    C(Dos, -198, _r[D1] = 10);
    u32 a = rpx(sr, 105, 73), b = rpx(sr, 121, 71), c = rpx(wr, 105, 61);
    C(Dos, -198, _r[D1] = 10);
    ok("drawn under", r == 2 && a != 2 && b == 3 && c == 2 && rpx(sr, 105, 73) != 2, r << 8 | a << 4 | b, c);
    /* what is drawn is shown though the program only counts from now on: the planes hold the picture shown again */
    rbox(wr, 2, 104, 60);
    volatile u8 *pb = (volatile u8 *)(*(u32 *)(s + 184 + 12) + 73 * *(u16 *)(s + 184) + 13);
    u8 b0 = *pb;
    u32 n = 0;
    while (*pb == b0 && n < 20000000)
        n++;
    ok("shown while busy", b0 == 0xFF && n < 20000000, n, b0);
    C(Int, -168, _r[A0] = v, _r[D0] = 40, _r[D1] = 30); /* MoveWindow */
    C(Dos, -198, _r[D1] = 20);
    ok("moved over", rpx(sr, 105, 73) == 2 && rpx(sr, 161, 101) == 3 && rpx(sr, 41, 32) == 3, rpx(sr, 105, 73), rpx(sr, 161, 101));
    /* a program that draws by hand under the lock: into the window whole, though the other lies over it (25.1) */
    void *lb = (void *)C(Sys, -552, _r[A1] = (u32)"layers.library", _r[D0] = 0);
    C(Dos, -198, _r[D1] = 10);
    C(lb, -120, _r[A0] = s + 224);
    byhand(s, 200, 100);
    C(lb, -138, _r[A0] = s + 224);
    r = rpx(wr, 201, 88);               /* (the other is at 140, 80 now) */
    C(Dos, -198, _r[D1] = 10);
    a = rpx(sr, 201, 100), b = rpx(wr, 201, 88);
    ok("locked under", r == 3 && a != 3 && b == 3, r, a << 4 | b);
    /* the active window: the first one opened, the one ActivateWindow names, and when that closes the one before (25.1) */
#define ACTIVE(x) (*(u32 *)((x) + 24) & 0x2000)
    u32 a0 = ACTIVE(w), a1 = ACTIVE(v);
    C(Int, -450, _r[A0] = v);
    C(Dos, -198, _r[D1] = 5);
    ok("activatewindow", a0 && !a1 && !ACTIVE(w) && ACTIVE(v), a0 | a1 >> 4, ACTIVE(w) | ACTIVE(v) >> 4);
    C(Int, -72, _r[A0] = v);
    C(Dos, -198, _r[D1] = 5);
    ok("active again", ACTIVE(w), *(u32 *)(w + 24), 0);
    ok("gone over", rpx(sr, 105, 73) == 2 && rpx(sr, 161, 101) == 0 && rpx(sr, 41, 32) == 3 && rpx(wr, 61, 41) == 1, rpx(sr, 105, 73), rpx(sr, 161, 101));
    C(Int, -72, _r[A0] = w), C(Int, -66, _r[A0] = s);
}

/* 23.19: the upper halves of registers whose argument AmigaOS declares as 16 or 8 bits hold what they like; a program in
 * what it takes for supervisor mode; what a process finds on its stack */
u32 np_v[4], superst(void);
__asm__("superst: movem.l %d2-%d3/%a6,-(%sp)\n move.l 4.w,%a6\n jsr -150(%a6)\n move.l %d0,%d3\n"
        " move.w %sr,%d2\n move.w #0x2700,%sr\n move.w %d2,%sr\n"
        " move.l %d3,%d0\n jsr -156(%a6)\n move.l %d3,%d0\n movem.l (%sp)+,%d2-%d3/%a6\n rts\n"
        "newproc: move.l 4(%sp),np_v\n move.l 4.w,%a0\n move.l 276(%a0),%a0\n move.l 176(%a0),%d0\n"
        " sub.l %sp,%d0\n move.l %d0,np_v+4\n addq.l #1,np_v+8\n moveq #0,%d0\n rts");
extern void newproc(void);
/* the program's own trap handlers in page 0: Blitz Basic's (it steps over 8 bytes) four times, and one of another kind */
u32 trapt(void);
__asm__("trapt: lea 0x84.w,%a0\n move.l (%a0),-(%sp)\n move.l 8(%a0),-(%sp)\n move.l #th1,(%a0)\n move.l #th3,8(%a0)\n"
        " moveq #0,%d0\n moveq #3,%d1\n"
        "1: trap #1\n .long 0x70637063,0x70637063\n addq.l #1,%d0\n dbf %d1,1b\n"
        " trap #3\n .word 0x7063\n addq.l #1,%d0\n"
        " lea 0x84.w,%a0\n move.l (%sp)+,8(%a0)\n move.l (%sp)+,(%a0)\n rts\n"
        "th1: tst.w thflag\n bne.w 2f\n addq.l #8,2(%sp)\n2: rte\n"
        "th3: addq.l #1,np_v+12\n addq.l #2,2(%sp)\n rte\n"
        ".data\nthflag: .word 0\n.balign 4\n.text");
/* (23.27) traps to the task's own handler (tc_TrapCode): the vector's number on the stack, then the frame. #0, which is a
 * Zenix call's too, with a text's address in d0 as Blitz Basic's programs give it, and #5 */
void tc0(void), tcq(void), tch(void), tci(void), tcs(void);
extern volatile u32 tcn[2];
__asm__("tc0: move.l #tcn,%d0\n trap #0\n move.l %d0,tcn+4\n rts\n"
        "tcq: trap #5\n rts\n"
        "tch: move.l (%sp)+,%d1\n add.l %d1,tcn\n rte\n"
        "tci: .short 0x4AFC\n .short 0xA123\n .short 0xFE3F\n rts\n"        /* illegal, a line-A, an Apollo 68080's */
        "tcs: move.l (%sp)+,%d1\n lsl.l #8,%d0\n or.l %d1,%d0\n addq.l #2,2(%sp)\n rte\n"
        ".data\n.balign 4\ntcn: .long 0,0\n.text");
static void check_traps(void)
{
    u32 t = C(Sys, -294, _r[A1] = 0), was = *(u32 *)(t + 50);
    *(u32 *)(t + 50) = (u32)tch;
    tc0();
    u32 a = tcn[0];
    tcq();
    *(u32 *)(t + 50) = was;
    u32 big = 0x7FFFFFFF, z = 0;
    *(u32 *)(t + 50) = 0;
    __asm__ volatile("addq.l #1,%0\n\ttrapv\n\taddq.l #1,%1" : "+d"(big), "+d"(z));
    ok("trapv", z == 1, z, 0);
    *(u32 *)(t + 50) = (u32)tcs;
    register u32 seen __asm__("d0") = 0;
    __asm__ volatile("jbsr tci" : "+d"(seen) : : "d1", "cc", "memory");
    u32 vs = seen;
    *(u32 *)(t + 50) = was;
    ok("instructions the CPU lacks", vs == 0x040A0B, vs, 0);
    ok("a task's own traps", a == 32 && tcn[0] == 32 + 37 && tcn[1] == (u32)tcn, a, tcn[0]);
}
#define HI 0x5A7B0000u
static void check_registers(void)
{
    static u32 st[] = { 0x80000023u, 320, 0x80000024u, 200, 0x80000025u, 2, 0 }, buf[120];
    u32 s = C(Int, -612, _r[A0] = 0, _r[A1] = (u32)st), rp = s + 84;
    buf[48] = buf[119] = 0x12345678;
    u32 lk = C(Dos, -84, _r[D1] = (u32)"T:", _r[D2] = (u32)-2), v = lk ? *(u32 *)((lk << 2) + 16) << 2 : 0;
    const char *vn = v ? (const char *)(*(u32 *)(v + 40) << 2) : "";
    ok("lock's volume", v && *(u32 *)(v + 4) == 2 && vn[0] == 5 && vn[1] == 'Z' && vn[5] == 'x', lk, v);
    unlock(lk);
    u32 r = C(Int, -426, _r[A0] = (u32)buf, _r[D0] = HI | 190, _r[D1] = HI | 1, _r[A1] = 0);     /* GetScreenData */
    ok("screen data's size", r && buf[3] && buf[48] == 0x12345678 && buf[119] == 0x12345678, r, buf[48]);
    if (!s)
        return;
    C(Gfx, -342, _r[A1] = rp, _r[D0] = HI | 2);                                 /* SetAPen, RectFill, WritePixel, Move, Draw */
    C(Gfx, -306, _r[A1] = rp, _r[D0] = HI | 20, _r[D1] = HI | 50, _r[D2] = HI | 29, _r[D3] = HI | 59);
    C(Gfx, -324, _r[A1] = rp, _r[D0] = HI | 40, _r[D1] = HI | 50);
    C(Gfx, -240, _r[A1] = rp, _r[D0] = HI | 50, _r[D1] = HI | 50);
    C(Gfx, -246, _r[A1] = rp, _r[D0] = HI | 60, _r[D1] = HI | 50);
    static const u8 at[] = { 25, 55, 40, 50, 55, 50, 30, 55, 41, 50 };
    u32 got = 0;
    for (int i = 0; i < 5; i++)
        got = got * 4 + C(Gfx, -318, _r[A1] = rp, _r[D0] = HI | at[2 * i], _r[D1] = HI | at[2 * i + 1]);
    ok("words in registers", got == 0x2A0, got, 0);
    C(Int, -66, _r[A0] = s);
    ok("superstate", superst() != 0, 0, 0);
    u32 tr = trapt();
    ok("own traps", tr == 5 && np_v[3] == 1, tr, np_v[3]);
    static u32 nt[] = { 0x800003E8u + 3, 0, 0x800003E8u + 11, 8192, 0 };
    nt[1] = (u32)newproc;
    C(Dos, -498, _r[D1] = (u32)nt);
    for (int i = 0; i < 50 && !np_v[2]; i++)
        C(Dos, -198, _r[D1] = 2);
    ok("process's stack", np_v[2] == 1 && np_v[0] == 8192 && np_v[1] == 4, np_v[0], np_v[1]);
}

/* writes to colours 30 and 31, to INTENA, INTREQ, DMACON (nothing set or cleared) and address 0 in several ways: under memory protection each is
 * dropped and the program runs on, its registers as after the instruction (22.14) */
u32 chipw(u32 *src);                    /* -> the steps done; src: two longs, the second changed by the last step */
__asm__("chipw: move.l 4(%sp),%a1\n"
        " movem.l %d2/%a2-%a3,-(%sp)\n"
        " moveq #0,%d0\n moveq #0,%d1\n moveq #4,%d2\n"
        " lea 0xDFF000,%a0\n move.l %a1,%a2\n"
        " move.w %d1,0x1BC(%a0)\n addq.l #1,%d0\n"
        " move.w #0,0xDFF096\n addq.l #1,%d0\n"
        " move.w #0x4000,0x9A(%a0)\n move.w #0xC000,0x9A(%a0)\n move.w #0,0x9C(%a0)\n addq.l #1,%d0\n"
        " move.l 0.w,%d1\n move.l %d1,0.w\n moveq #0,%d1\n addq.l #1,%d0\n"
        " move.l #0x00000000,0x1BC(%a0)\n addq.l #1,%d0\n"
        " move.l (%a2)+,0x1B8(%a0,%d2.l)\n addq.l #1,%d0\n"
        " lea 0xDFF1BC,%a3\n move.w %d1,(%a3)+\n move.w %d1,(%a3)+\n addq.l #1,%d0\n"
        " move.w %d1,-(%a3)\n move.w %d1,-(%a3)\n addq.l #1,%d0\n"
        " cmp.l #0xDFF1BC,%a3\n bne.s 1f\n addq.l #1,%d0\n"
        "1: sub.l %a1,%a2\n subq.l #4,%a2\n tst.l %a2\n bne.s 2f\n addq.l #1,%d0\n"
        "2: move.l %d0,4(%a1)\n move.w %d1,0x1BE(%a0)\n"
        " movem.l (%sp)+,%d2/%a2-%a3\n rts");

/* an input handler that counts the timer events (IECLASS_TIMER, ten a second), waited for in a loop without a call (23.20) */
__asm__("ihand: cmp.b #6,4(%a0)\n bne.s 1f\n addq.l #1,(%a1)\n1: move.l %a0,%d0\n rts");
extern void ihand(void);
static void check_input(void)
{
    static volatile u32 n;
    static u8 is[22];
    static u32 ds[3], d2[3];
    u8 *mp = (u8 *)C(Sys, -666), *io = (u8 *)C(Sys, -654, _r[A0] = (u32)mp, _r[D0] = 48);
    u32 bad = !io || C(Sys, -444, _r[A0] = (u32)"input.device", _r[D0] = 0, _r[A1] = (u32)io, _r[D1] = 0);
    is[9] = 60, *(u32 *)(is + 14) = (u32)&n, *(u32 *)(is + 18) = (u32)ihand;
    C(Dos, -192, _r[D1] = (u32)ds);
    if (!bad) {
        *(u16 *)(io + 28) = 9, *(u32 *)(io + 40) = (u32)is;     /* IND_ADDHANDLER */
        C(Sys, -456, _r[A1] = (u32)io);
        do {
            for (volatile u32 i = 0; i < 100000 && n < 10; i++)
                ;
            C(Dos, -192, _r[D1] = (u32)d2);
        } while (n < 10 && (d2[1] - ds[1]) * 3000 + d2[2] - ds[2] < 250);
        *(u16 *)(io + 28) = 10;                                 /* IND_REMHANDLER */
        C(Sys, -456, _r[A1] = (u32)io);
        C(Sys, -450, _r[A1] = (u32)io);
    }
    u32 t = (d2[1] - ds[1]) * 3000 + d2[2] - ds[2];             /* fiftieths: 10 events are 45 to 50 of them */
    ok("input timer", !bad && n >= 10 && t >= 40 && t <= 90, n, t);
    C(Sys, -660, _r[A0] = (u32)io);
    C(Sys, -672, _r[A0] = (u32)mp);
}
/* (23.53) lowlevel.library: the ports at rest, its three interrupts, a key put in for a window of ours (IND_WRITEEVENT) */
static volatile u32 lln[3], llk[2];
void llkb(void), llct(void);
__asm__("llct: addq.l #1,(%a1)\n moveq #0,%d0\n rts\n"
        "llkb: move.l (%a1),4(%a1)\n move.l %d0,(%a1)\n moveq #0,%d0\n rts\n");
static void check_lowlevel(void)
{
    static const u32 pad[] = { 0x80C00101u, 1, 0 }, own[] = { 0x80C00102u, 1, 0 };
    static u32 ctx[2];
    void *L = (void *)C(Sys, -552, _r[A1] = (u32)"lowlevel.library", _r[D0] = 40);
    if (!L) {
        ok("lowlevel ports", 0, 0, 0);
        return;
    }
    u32 j1 = C(L, -30, _r[D0] = 1), j0 = C(L, -30, _r[D0] = 0);
    C(L, -132, _r[D0] = 1, _r[A1] = (u32)pad);
    u32 jp = C(L, -30, _r[D0] = 1);
    C(L, -132, _r[D0] = 1, _r[A1] = (u32)own);
    ok("lowlevel ports", j1 == 3u << 28 && j0 >> 28 == 2 && jp == 1u << 28 && !C(L, -30, _r[D0] = 2) && C(L, -30, _r[D0] = 1) == j1, j1, jp);
    u32 v = C(L, -108, _r[A0] = (u32)llct, _r[A1] = (u32)&lln[0]), t = C(L, -78, _r[A0] = (u32)llct, _r[A1] = (u32)&lln[1]);
    C(L, -102, _r[A0] = (u32)ctx);
    C(L, -96, _r[A1] = t, _r[D0] = 10000, _r[D1] = 1);
    C(Dos, -198, _r[D1] = 50);
    C(L, -90, _r[A1] = t);
    u32 e = C(L, -102, _r[A0] = (u32)ctx), many = lln[1];
    C(L, -96, _r[A1] = t, _r[D0] = 10000, _r[D1] = 0);
    C(Dos, -198, _r[D1] = 10);
    u32 once = lln[1] - many;
    C(L, -84, _r[A1] = t), C(L, -114, _r[A1] = v);
    ok("lowlevel interrupts", v && t && lln[0] >= 40 && many >= 60 && many <= 160 && once == 1, many, once);
    ok("lowlevel time", e >= 0xE000 && e < 0x30000, e, 0);
    C(Sys, -414, _r[A1] = (u32)L);
}
/* (23.55) gameport.device: the joystick at rest: an event only for the timeout (10 fiftieths), an abort */
static void check_gameport(void)
{
    static u8 e[22], ct = 3;
    static u16 tr[4] = { 3, 10, 1, 1 }, tq[4];
    static u32 a[3], b[3];
    u8 *mp = (u8 *)C(Sys, -666), *io = (u8 *)C(Sys, -654, _r[A0] = (u32)mp, _r[D0] = 48), c2 = 9;
    s32 od = (s32)C(Sys, -444, _r[A0] = (u32)"gameport.device", _r[D0] = 1, _r[A1] = (u32)io, _r[D1] = 0);
    if (od) {
        ok("gameport", 0, (u32)od, 0);
        return;
    }
#define GP(cmd, p, n) (*(u16 *)(io + 28) = cmd, *(u32 *)(io + 36) = n, *(u32 *)(io + 40) = (u32)(p), C(Sys, -456, _r[A1] = (u32)io))
    u32 none = GP(9, e, 22), s = GP(11, &ct, 1);
    GP(10, &c2, 1), GP(13, tr, 8), GP(12, tq, 8);
    ok("gameport", none == 1 && !s && c2 == 3 && tq[1] == 10 && tq[3] == 1, none, c2);
    C(Dos, -192, _r[D1] = (u32)a);
    u32 r = GP(9, e, 22);
    C(Dos, -192, _r[D1] = (u32)b);
    u32 t = (b[1] - a[1]) * 3000 + b[2] - a[2];
    tr[1] = 0;
    GP(13, tr, 8);
    *(u16 *)(io + 28) = 9, *(u32 *)(io + 36) = 22, *(u32 *)(io + 40) = (u32)e;
    C(Sys, -462, _r[A1] = (u32)io);
    C(Dos, -198, _r[D1] = 5);
    u32 early = C(Sys, -468, _r[A1] = (u32)io);
    C(Sys, -480, _r[A1] = (u32)io);
    s32 ab = (s32)C(Sys, -474, _r[A1] = (u32)io);
    ok("gameport time", !r && e[4] == 2 && *(u16 *)(e + 6) == 0xFF && !*(u32 *)(e + 10) && t >= 8 && t <= 60 && !early && (signed char)ab == -2, t, (u32)ab);
    C(Sys, -450, _r[A1] = (u32)io), C(Sys, -660, _r[A0] = (u32)io), C(Sys, -672, _r[A0] = (u32)mp);
}
static void check_lowkeys(void)         /* (gcalls over: only a desktop makes a window active) */
{
    static u32 wt[] = { 0x80000064u, 20, 0x80000065u, 30, 0x80000066u, 120, 0x80000067u, 60, 0x80000089u, 1, 0 };
    static u32 ev[6];
    static u16 q[4] = { 0x20, 9, 0x21, 9 };
    void *L = (void *)C(Sys, -552, _r[A1] = (u32)"lowlevel.library", _r[D0] = 40);
    if (!L) {
        ok("lowlevel keys", 0, 0, 0);
        return;
    }
    u32 w = C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt), k0 = C(L, -48), h = C(L, -60, _r[A0] = (u32)llkb, _r[A1] = (u32)llk);
    u8 *mp = (u8 *)C(Sys, -666), *io = (u8 *)C(Sys, -654, _r[A0] = (u32)mp, _r[D0] = 48);
    C(Sys, -444, _r[A0] = (u32)"input.device", _r[D0] = 0, _r[A1] = (u32)io, _r[D1] = 0);
    for (int i = 0; i < 50 && *(u32 *)((u8 *)Int + 52) != w; i++)
        C(Dos, -198, _r[D1] = 2);
    ((u8 *)ev)[4] = 1, ((u16 *)ev)[3] = 0x20;                   /* a RAWKEY event: A down, then up */
    *(u16 *)(io + 28) = 11, *(u32 *)(io + 40) = (u32)ev;
    C(Sys, -456, _r[A1] = (u32)io);
    u32 k1 = C(L, -48);
    C(L, -54, _r[A0] = (u32)q, _r[D1] = 2);
    ((u16 *)ev)[3] = 0xA0;
    C(Sys, -456, _r[A1] = (u32)io);
    ok("lowlevel keys", h && k0 == 0xFF && k1 == 0x20 && q[1] == 0xFFFF && !q[3] && C(L, -48) == 0xFF && llk[1] == 0x20 && llk[0] == 0xA0,
       k1, llk[0]);
    C(L, -66, _r[A1] = h);
    C(Sys, -450, _r[A1] = (u32)io), C(Sys, -660, _r[A0] = (u32)io), C(Sys, -672, _r[A0] = (u32)mp);
    if (w)
        C(Int, -72, _r[A0] = w);
    C(Sys, -414, _r[A1] = (u32)L);
}
/* a vertical blank server: Z set, the next one's turn */
/* OwnBlitter, WaitBlit and DisownBlitter change no register (measured on Kickstart 3.2.1; AMOS counts on it) */
u32 keeps(void *base, s32 lvo);         /* ggadc.S */
static void check_keeps(void)
{
    u32 o = keeps(Gfx, -456), w = keeps(Gfx, -228), d = keeps(Gfx, -462);
    ok("blitter calls keep registers", !(o | w | d), o << 8 | w, d);
    u32 m = keeps(Sys, -216);           /* AvailMem leaves the memory type in d1 (measured on 3.1 and 3.2; d29 16.45) */
    ok("AvailMem keeps d1", !(m & 2), m, 0);
}
/* AssignLock, AssignAdd, RemAssignList, AssignPath (d29 16.26): this program's own folder, then RAM: after it */
static u32 there(const char *p)
{
    u32 l = C(Dos, -84, _r[D1] = (u32)p, _r[D2] = (u32)-2);
    if (l)
        C(Dos, -90, _r[D1] = l);
    return l != 0;
}
static void check_assign(void)
{
    u32 f = C(Dos, -30, _r[D1] = (u32)"RAM:gcas", _r[D2] = 1006), t = 0, r = 0;
    if (f)
        C(Dos, -36, _r[D1] = f);
    u32 l = C(Dos, -84, _r[D1] = (u32)"PROGDIR:", _r[D2] = (u32)-2);
    if (l && C(Dos, -612, _r[D1] = (u32)"GCA", _r[D2] = l))
        r |= there("gca:gcalls") | !there("GCA:gcas") << 1;
    l = C(Dos, -84, _r[D1] = (u32)"RAM:", _r[D2] = (u32)-2);
    if (l && C(Dos, -630, _r[D1] = (u32)"GCA", _r[D2] = l))
        r |= there("GCA:gcalls") << 2 | there("GCA:gcas") << 3;
    t = C(Dos, -84, _r[D1] = (u32)"RAM:", _r[D2] = (u32)-2);
    if (t && C(Dos, -636, _r[D1] = (u32)"GCA", _r[D2] = t))
        r |= there("GCA:gcalls") << 4 | !there("GCA:gcas") << 5;
    r |= !C(Dos, -630, _r[D1] = (u32)"GCNO", _r[D2] = t) << 6;  /* no such assign: the lock stays ours */
    /* removed: nothing to add to (the whole machine takes a name it does not know as the program's folder) */
    r |= (C(Dos, -612, _r[D1] = (u32)"GCA", _r[D2] = 0) && !C(Dos, -630, _r[D1] = (u32)"GCA", _r[D2] = t)) << 7;
    if (t)
        C(Dos, -90, _r[D1] = t);
    if (C(Dos, -624, _r[D1] = (u32)"GCP", _r[D2] = (u32)"RAM:"))
        r |= there("GCP:gcas") << 8;
    C(Dos, -612, _r[D1] = (u32)"GCP", _r[D2] = 0);
    C(Dos, -72, _r[D1] = (u32)"RAM:gcas");
    ok("assigns", r == 0x1FF, r, 0);
    if (!drawing)                       /* (d57 23.26: the test made both beside this program) */
        ok("own folder as a volume", there("GCOWN:gcalls") && there("gcown:Libs/gcown.library") && !there("GCNONE:nosuch"), 0, 0);
    if (!drawing)
        ok("own Libs and Fonts", there("LIBS:gcown.library") && there("FONTS:gcown.font") && there("FONTS:gcbeside.font"), 0, 0);
}
/* CreateDir (d29 16.33): a folder in RAM:, made once, a file in it found, listed and in the way of its deletion */
static void check_mkdir(void)
{
    u32 r = 0, l = C(Dos, -120, _r[D1] = (u32)"RAM:gcdir");
    static u8 fb[260 + 4];
    u8 *fib = (u8 *)(((u32)fb + 3) & ~3u);
    if (l && C(Dos, -102, _r[D1] = l, _r[D2] = (u32)fib) && *(s32 *)(fib + 4) == 2 && seq((char *)fib + 8, "gcdir"))
        r |= 1;
    if (l)
        C(Dos, -90, _r[D1] = l);
    r |= (!C(Dos, -120, _r[D1] = (u32)"RAM:gcdir") && C(Dos, -132) == 203) << 1;        /* ERROR_OBJECT_EXISTS */
    r |= (!C(Dos, -30, _r[D1] = (u32)"RAM:gcdir", _r[D2] = 1006)) << 2;                 /* no file over it */
    u32 f = C(Dos, -30, _r[D1] = (u32)"RAM:gcdir/one", _r[D2] = 1006);
    if (f)
        C(Dos, -36, _r[D1] = f);
    r |= (f && there("ram:GCDIR/one")) << 3;
    l = C(Dos, -84, _r[D1] = (u32)"RAM:gcdir", _r[D2] = (u32)-2);
    if (l && C(Dos, -102, _r[D1] = l, _r[D2] = (u32)fib)) {
        u32 a = C(Dos, -108, _r[D1] = l, _r[D2] = (u32)fib), is = a && seq((char *)fib + 8, "one");
        r |= (is && !C(Dos, -108, _r[D1] = l, _r[D2] = (u32)fib)) << 4;
        u32 was = C(Dos, -126, _r[D1] = l);                                             /* CurrentDir */
        r |= there("one") << 5;
        C(Dos, -126, _r[D1] = was);
    }
    if (l)
        C(Dos, -90, _r[D1] = l);
    r |= (!C(Dos, -72, _r[D1] = (u32)"RAM:gcdir") && C(Dos, -132) == 216) << 6;         /* ERROR_DIRECTORY_NOT_EMPTY */
    C(Dos, -72, _r[D1] = (u32)"RAM:gcdir/one");
    r |= (C(Dos, -72, _r[D1] = (u32)"RAM:gcdir") && !there("RAM:gcdir")) << 7;
    ok("create dir", r == 0xFF, r, C(Dos, -132));
    /* icon.library is there with the whole machine too (it finds no icon; BubbleStones waits until it opens) */
    void *ic = (void *)C(Sys, -552, _r[A1] = (u32)"icon.library", _r[D0] = 0);
    u32 dob = ic ? C(ic, -78, _r[A0] = (u32)"RAM:gcnoicon") : 1;    /* GetDiskObject */
    ok("icon library", ic && !dob, (u32)ic, dob);
    if (ic)
        C(Sys, -414, _r[A1] = (u32)ic);
    /* asl.library opens there as well and gives a requester (NTeddy ends without it and never calls it); with no windows to
     * show one in, asking is a Cancel */
    void *al = (void *)C(Sys, -552, _r[A1] = (u32)"asl.library", _r[D0] = 37);
    u32 fr = al ? C(al, -48, _r[D0] = 0, _r[A0] = 0) : 0;            /* AllocAslRequest(ASL_FileRequest) */
    ok("asl library", al && fr && *(u32 *)(fr + 4) && *(u32 *)(fr + 8), (u32)al, fr);
    if (fr && drawing)
        ok("asl cancelled", !C(al, -60, _r[A0] = fr, _r[A1] = 0), 0, 0);        /* AslRequest */
    if (fr)
        C(al, -54, _r[A0] = fr);        /* FreeAslRequest */
    {                                   /* each port has a signal of its own, given back with it (d29 16.52) */
        u8 *t = (u8 *)C(Sys, -294, _r[A1] = 0), *p1, *p2;
        u32 was = *(u32 *)(t + 18);
        p1 = (u8 *)C(Sys, -666, 0), p2 = (u8 *)C(Sys, -666, 0);
        u32 two = p1 && p2 ? 1u << p1[15] | 1u << p2[15] : 0;
        int apart = two && p1[15] != p2[15] && !(was & two) && *(u32 *)(t + 18) == (was | two);
        C(Sys, -672, _r[A0] = (u32)p1), C(Sys, -672, _r[A0] = (u32)p2);
        ok("port signals", apart && *(u32 *)(t + 18) == was, two, *(u32 *)(t + 18) ^ was);
    }
    {                                   /* a lock for each channel, all remembered (d29 16.53) */
        static u8 one[2] = { 1, 2 };
        u8 *mp = (u8 *)C(Sys, -666, 0), *io[4];
        for (int i = 0; i < 4; i++)
            io[i] = (u8 *)C(Sys, -654, _r[A0] = (u32)mp, _r[D0] = 68);
        u32 bad = C(Sys, -444, _r[A0] = (u32)"audio.device", _r[D0] = 0, _r[A1] = (u32)io[0], _r[D1] = 0);
        s32 r[4] = { 0, 0, 0, 0 };
        for (int i = 0; i < 2 && !bad; i++) {
            *(u32 *)(io[i] + 20) = *(u32 *)(io[0] + 20);
            *(u16 *)(io[i] + 28) = 32, io[i][30] = 0;           /* ADCMD_ALLOCATE */
            *(u32 *)(io[i] + 34) = (u32)(one + i), *(u32 *)(io[i] + 38) = 1;
            C(Sys, -456, _r[A1] = (u32)io[i]), r[i] = (signed char)io[i][31];
            u8 *l = io[i + 2];
            *(u32 *)(l + 20) = *(u32 *)(io[i] + 20), *(u32 *)(l + 24) = *(u32 *)(io[i] + 24), *(u16 *)(l + 32) = *(u16 *)(io[i] + 32);
            *(u16 *)(l + 28) = 13;                              /* ADCMD_LOCK */
            C(Sys, -462, _r[A1] = (u32)l);
        }
        if (!bad) {
            int held = !C(Sys, -468, _r[A1] = (u32)io[2]) && !C(Sys, -468, _r[A1] = (u32)io[3]);
            C(Sys, -480, _r[A1] = (u32)io[2]), r[2] = (signed char)C(Sys, -474, _r[A1] = (u32)io[2]);
            held = held && !C(Sys, -468, _r[A1] = (u32)io[3]);
            for (int i = 1; i >= 0; i--)                        /* ADCMD_FREE: the second lock is done */
                *(u16 *)(io[i] + 28) = 9, C(Sys, -456, _r[A1] = (u32)io[i]);
            r[3] = (signed char)C(Sys, -474, _r[A1] = (u32)io[3]);
            ok("audio locks", held && !r[0] && !r[1] && r[2] == -2 && !r[3], held << 16 | (r[0] & 255) << 8 | (r[1] & 255), (r[2] & 255) << 8 | (r[3] & 255));
            C(Sys, -450, _r[A1] = (u32)io[0]);
        } else
            ok("audio locks", 0, bad, 0);
        for (int i = 0; i < 4; i++)
            C(Sys, -660, _r[A0] = (u32)io[i]);
        C(Sys, -672, _r[A0] = (u32)mp);
    }
    {                                   /* the channels asked for again: given to who holds their key, else not (d29 16.57) */
        static u8 all = 15;
        u8 *mp = (u8 *)C(Sys, -666, 0), *io[2];
        s32 r[4] = { 0, 0, 0, 0 };
        for (int i = 0; i < 2; i++) {
            io[i] = (u8 *)C(Sys, -654, _r[A0] = (u32)mp, _r[D0] = 68);
            *(u32 *)(io[i] + 34) = (u32)&all, *(u32 *)(io[i] + 38) = 1;
        }
        for (int i = 0; i < 4; i++) {   /* the first, the first again, the second, the second when the first is closed */
            u8 *o = io[i > 1];
            if (i == 3 && *(u32 *)(io[0] + 20))
                C(Sys, -450, _r[A1] = (u32)io[0]);
            r[i] = (s32)C(Sys, -444, _r[A0] = (u32)"audio.device", _r[D0] = 0, _r[A1] = (u32)o, _r[D1] = 0);
        }
        u32 k0 = *(u16 *)(io[0] + 32), k1 = *(u16 *)(io[1] + 32);
        if (!r[3])
            C(Sys, -450, _r[A1] = (u32)io[1]);
        ok("channels again", !r[0] && !r[1] && r[2] == -11 && !r[3] && k0 && k1 && k0 != k1, (r[0] & 255) << 8 | (r[1] & 255), (r[2] & 255) << 8 | (r[3] & 255));
        for (int i = 0; i < 2; i++)
            C(Sys, -660, _r[A0] = (u32)io[i]);
        C(Sys, -672, _r[A0] = (u32)mp);
    }
    {   /* d29 16.59: a number freed as if it were memory: said, and the program goes on; no memory comes of it */
        u32 a = C(Sys, -216, _r[D1] = 0);
        C(Sys, -210, _r[A1] = 0x5A, _r[D0] = 14);
        u32 b = C(Sys, -216, _r[D1] = 0);
        ok("a wrong freemem", a == b, a, b);
    }
    check_ended();
    if (al && drawing) {                /* a screen mode is chosen: the one suggested, in the limits (d29 16.51) */
        static u32 tg[] = { 0x80080064, 0x29000, 0x80080065, 640, 0x80080067, 4, 0, 0 }, t2[] = { 0x80080078, 5, 0x80080075, 600, 0, 0 };
        u32 sm = C(al, -48, _r[D0] = 2, _r[A0] = (u32)tg), yes = sm ? C(al, -60, _r[A0] = sm, _r[A1] = (u32)t2) : 0;
        ok("asl screen mode", yes && *(u32 *)sm == 0x29000 && *(u32 *)(sm + 4) == 600 && *(u32 *)(sm + 8) == 256 && *(u16 *)(sm + 12) == 5,
           yes, sm ? *(u32 *)(sm + 4) << 16 | *(u16 *)(sm + 12) : 0);
        if (sm)
            C(al, -54, _r[A0] = sm);
    }
    if (al)
        C(Sys, -414, _r[A1] = (u32)al);
}
/* GetPrefs and GetDefPrefs: the default Preferences, as many bytes as asked for (d29 16.34) */
/* the sprites' numbers: 0 is the pointer's until it is freed, then the lowest first (measured on 3.1 and 3.2, d57 29.12) */
static void check_sprites(void)
{
    static const signed char ask[] = { 0, 1, 1, 8, 6, 6 }, got[] = { -1, 1, -1, -1, 6, -1 };
    u32 bad = 0;
    for (int i = 1; i < 8; i++)
        C(Gfx, -414, _r[D0] = (u32)i);                  /* FreeSprite */
    for (int i = 0; i < 6; i++)
        bad |= (u32)((s16)C(Gfx, -408, _r[D0] = (u32)(s32)ask[i]) != got[i]) << i;
    C(Gfx, -414, _r[D0] = 1);
    bad |= (u32)((s16)C(Gfx, -408, _r[D0] = ~0u) != 1) << 6;
    C(Gfx, -414);
    bad |= (u32)((s16)C(Gfx, -408, _r[D0] = ~0u) != 0 || (s16)C(Gfx, -408, _r[D0] = ~0u) != 2) << 7;
    for (int i = 1; i < 8; i++)
        C(Gfx, -414, _r[D0] = (u32)i);
    ok("sprite numbers", !bad, bad, 0);
}
static void check_prefs(void)
{
    static u8 b[240];
    for (int i = 0; i < 240; i++)
        b[i] = 0x5a;
    u32 r = C(Int, -132, _r[A0] = (u32)b, _r[D0] = 232);
    int whole = r == (u32)b && b[0] == 8 && *(u16 *)(b + 110) == 0xAAA && *(u16 *)(b + 116) == 0x68B && !b[231] && b[232] == 0x5a;
    b[0] = 0, b[100] = 0x5a;
    r = C(Int, -126, _r[A0] = (u32)b, _r[D0] = 100);
    ok("preferences", whole && r == (u32)b && b[0] == 8 && b[100] == 0x5a, (u32)whole, b[0]);
}
/* RemIntServer with a number that is no interrupt: the server is taken off all the same, and once added again it runs
 * (d29 16.35) */
static void check_intserver(void)
{
    static u32 n;
    static const u16 code[] = { 0x5291, 0x7000, 0x4E75 };       /* addq.l #1,(a1); moveq #0,d0; rts */
    static u8 is[22];
    u32 a[2];
    is[8] = 2, *(u32 *)(is + 14) = (u32)&n, *(u32 *)(is + 18) = (u32)code;
    for (int i = 0; i < 2; i++) {
        volatile u32 *vn = &n;
        u32 was = *vn;
        C(Sys, -168, _r[D0] = 5, _r[A1] = (u32)is);
        C(Dos, -198, _r[D1] = 10);
        C(Sys, -174, _r[D0] = 0x1234, _r[A1] = (u32)is);
        a[i] = *vn - was, was = *vn;
        C(Dos, -198, _r[D1] = 5);
        if (*vn != was)
            a[i] = 0;
    }
    ok("interrupt server off", a[0] && a[1], a[0], a[1]);
}
/* the condition codes after a call: as d0's value sets them (d57 29.8) */
static u32 flags_after(void *base, s32 lvo, u32 d0v, u32 d1v)
{
    register u32 d0 __asm__("d0") = d0v;
    register u32 d1 __asm__("d1") = d1v;
    register u8 *a0 __asm__("a0") = (u8 *)base + lvo;
    register void *a6 __asm__("a6") = base;
    __asm__ volatile("jsr (%2)\n\tseq %1\n" : "+d"(d0), "+d"(d1), "+a"(a0) : "a"(a6) : "a1", "cc", "memory");
    return (d1 & 0xFF) << 1 | (d0 == 0);        /* 0x1FF: Z and d0 is 0; 0: neither */
}
/* ReadArgs from a buffer: a template of 40 items, 40 words to a /M item, words behind its keyword, a list of numbers */
static u32 rargs(const char *t, u32 *v, const char *line)
{
    static u32 rd[8];
    u32 n = 0;
    while (line[n])
        n++;
    for (int i = 0; i < 8; i++)
        rd[i] = 0;
    for (int i = 0; i < 40; i++)
        v[i] = 0;
    rd[0] = (u32)line, rd[1] = n;
    return C(Dos, -798, _r[D1] = (u32)t, _r[D2] = (u32)v, _r[D3] = (u32)rd);
}
static void check_readargs(void)
{
    static u32 v[40];
    static char t[200], w[100];
    int k = 0;
    for (int i = 0; i < 40; i++) {      /* "FA/S,FB/S,...": names of two letters */
        t[k++] = (char)('F' + i / 20), t[k++] = (char)('A' + i % 20), t[k++] = '/', t[k++] = 'S';
        t[k++] = i < 39 ? ',' : 0;
    }
    u32 r = rargs(t, v, "GT FB\n"), a = r && v[39] && v[1] && !v[0] && !v[38];
    if (r)
        C(Dos, -858, _r[D1] = r);
    for (k = 0; k < 80; k += 2)
        w[k] = 'x', w[k + 1] = ' ';
    w[80] = '\n';
    r = rargs("NAMES/M,LAST/A", v, w);
    if (r) {
        u32 *m = (u32 *)v[0];
        for (k = 0; m && m[k]; k++)
            ;
        a |= (k == 39 && v[1] && *(char *)v[1] == 'x') << 1;
        C(Dos, -858, _r[D1] = r);
    }
    r = rargs("NAMES/M,TO/K", v, "NAMES one two TO three four\n");
    if (r) {
        u32 *m = (u32 *)v[0];
        a |= (m && m[0] && m[1] && m[2] && !m[3] && *(char *)m[1] == 't' && *(char *)m[2] == 'f') << 2;
        C(Dos, -858, _r[D1] = r);
    }
    r = rargs("N/M/N", v, "5 -7\n");
    if (r) {
        u32 *m = (u32 *)v[0];
        a |= (m && m[0] && m[1] && !m[2] && *(s32 *)m[0] == 5 && *(s32 *)m[1] == -7) << 3;
        C(Dos, -858, _r[D1] = r);
    }
    ok("long templates and lists", a == 15, a, r);
    /* the finer rules, as measured on 3.1 and 3.2 (d57 29.10): the first two items and IoErr */
    static const struct { const char *t, *line, *v0, *v1; u32 err; } ra[] = {
        { "PP,MM/M,Q", "", "-", "0", 0 }, { "PP,QQ", "u;v w\n", "u", "-", 0 }, { "PP,QQ", "PP = u\n", "u", "-", 0 }, { "PP,QQ", "PP=u=v\n", "u", "v", 0 },
        { "PP,QQ", "u = v\n", 0, 0, 120 }, { "PP,QQ", "\"u v\n", 0, 0, 120 }, { "PP,QQ", "\"PP\" \"q*\"x\"\n", "PP", "q\"x", 0 }, { "PP,QQ", "PP 3 PP\n", 0, 0, 117 },
        { "PP,QQ", "PP 3 PP 4\n", 0, 0, 118 }, { "PP/N", "+5\n", 0, 0, 115 }, { "PP,FF/F", "u a  \"b c\"  \n", "u", "a  \"b c\"", 0 }, { "PP,FF/F", "FF\n", "-", "", 0 },
        { "PP/T,QQ", "PP maybe\n", 0, 0, 117 }, { "M1/M,M2/M", "a\n", 0, 0, 114 }, { "PP,TO/K", "x TO\n", 0, 0, 117 }, { "PP,LL/A", "x\n", 0, 0, 116 } };
    int bad = 0;
    for (u32 i = 0; i < sizeof ra / sizeof ra[0]; i++) {
        r = rargs(ra[i].t, v, ra[i].line);
        u32 e = C(Dos, -132);
        if (ra[i].err ? r || e != ra[i].err : !r)
            bad |= 1 << i;
        for (int j = 0; r && j < 2; j++) {
            const char *x = j ? ra[i].v1 : ra[i].v0;
            if (x && (seq(x, "-") || seq(x, "0") ? v[j] != 0 : !v[j] || !seq(x, (const char *)v[j])))
                bad |= 1 << i;
        }
        if (r)
            C(Dos, -858, _r[D1] = r);
    }
    ok("arguments as on AmigaOS", !bad, (u32)bad, 0);
}
static void check_flags(void)
{
    u32 f = flags_after(Sys, -198, 64, 1 << 16), g = flags_after(Sys, -198, 0x7FFFFF00, 2);     /* AllocMem: had, refused */
    ok("flags after a call", f == 0 && g == 0x1FF, f, g);
}
/* CopyMem to an address cut to 16 bits, below and above 0 (d57 29.6, VTrainer): left out, the source as it was */
static void check_cutcopy(void)
{
    static u8 b[72];
    b[0] = 1, b[71] = 2;
    C(Sys, -624, _r[A0] = (u32)b, _r[A1] = 0x1c78, _r[D0] = 72);
    C(Sys, -624, _r[A0] = (u32)b, _r[A1] = 0xffff8010, _r[D0] = 72);
    C(Sys, -630, _r[A0] = (u32)b, _r[A1] = 0xfffffee0, _r[D0] = 72);
    ok("cut copy", b[0] == 1 && b[71] == 2, 0, 0);
    /* InitBitMap writes the 8 bytes before the plane pointers and nothing after them (d57 29.7) */
    for (int i = 0; i < 40; i++)
        b[i] = 0x5a;
    C(Gfx, -390, _r[A0] = (u32)b, _r[D0] = 6, _r[D1] = 320, _r[D2] = 150);
    u32 kept = 0;
    for (int i = 8; i < 40; i++)
        kept += b[i] == 0x5a;
    ok("bitmap's planes kept", *(u16 *)b == 40 && *(u16 *)(b + 2) == 150 && !b[4] && b[5] == 6 && kept == 32, kept, b[5]);
}
/* what AmigaOS 3.1 and 3.2 leave alone (measured: d57 29.18), which old programs count on. The registers with a mark in
 * them are looked at, the others are the call's own */
u32 krin[4], krout[4], krbase, krlvo;   /* d0 d1 a0 a1 */
void krcall(void);
__asm__("krcall: movem.l %d2-%d7/%a2-%a6,-(%sp)\n movem.l krin,%d0-%d1/%a0-%a1\n move.l krbase,%a6\n move.l krlvo,%a3\n"
        " add.l %a6,%a3\n jsr (%a3)\n movem.l %d0-%d1/%a0-%a1,krout\n movem.l (%sp)+,%d2-%d7/%a2-%a6\n rts\n");
static u32 kr(void *b, s32 lvo, u32 d0, u32 d1, u32 a0, u32 a1)         /* -> the changed ones, bits 0-3 */
{
    u32 v = 0;
    krin[0] = d0, krin[1] = d1, krin[2] = a0, krin[3] = a1, krbase = (u32)b, krlvo = (u32)lvo;
    krcall();
    for (int i = 0; i < 4; i++)
        v |= (u32)(krout[i] != krin[i]) << i;
    return v;
}
static void check_kept(u32 w)
{
    u32 rp = *(u32 *)(w + 50), fo = *(u32 *)(rp + 52), m = 0x72011027;
    u32 a = (kr(Gfx, -342, 1, m, m, rp) | kr(Gfx, -348, 0, m, m, rp) | kr(Gfx, -354, 1, m, m, rp) | kr(Gfx, -246, 30, 20, m, rp) |
             kr(Gfx, -42, m, m, m, rp) | kr(Gfx, -48, m, m, m, rp)) & 8;
    u32 b = kr(Gfx, -240, 5, 6, m, rp) | kr(Int, -234, 0, m, w, m), c = kr(Gfx, -66, m, m, fo, rp) & 4;
    ok("registers after a call", !(a | b | c), a << 8 | b, c);
}
/* two screens of the program's own: each keeps its own colours, and one opened low does not hide the other (d29 16.32) */
static void check_screens(void)
{
    static u32 at[] = { 0x80000025u, 2, 0 }, bt[] = { 0x80000022u, 216, 0x80000025u, 2, 0 };
    u32 a = C(Int, -612, _r[A0] = 0, _r[A1] = (u32)at);
    if (!a) {
        ok("two screens", 0, 1, 0);
        return;
    }
    C(Gfx, -288, _r[A0] = a + 44, _r[D0] = 1, _r[D1] = 15, _r[D2] = 2, _r[D3] = 3);     /* SetRGB4 */
    u32 b = C(Int, -612, _r[A0] = 0, _r[A1] = (u32)bt);
    if (b)
        C(Gfx, -288, _r[A0] = b + 44, _r[D0] = 1, _r[D1] = 4, _r[D2] = 5, _r[D3] = 6);
    u32 ca = C(Gfx, -582, _r[A0] = *(u32 *)(a + 48), _r[D0] = 1) & 0xfff;                /* GetRGB4 */
    u32 cb = b ? C(Gfx, -582, _r[A0] = *(u32 *)(b + 48), _r[D0] = 1) & 0xfff : 0;
    ok("two screens", b && ca == 0xf23 && cb == 0x456, ca, cb);
    ok("a low screen", b && *(s16 *)(b + 10) == 216 && !*(s16 *)(a + 10), b ? *(s16 *)(b + 10) : -1, *(s16 *)(a + 10));
    if (b)
        C(Int, -66, _r[A0] = b);
    /* a window's small calls, and the program's directory */
    static u32 wt[] = { 0x80000070u, 0, 0x80000064u, 20, 0x80000065u, 30, 0x80000066u, 100, 0x80000067u, 50, 0 };
    wt[1] = a;
    u8 *w = (u8 *)C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt);
    if (w) {
        C(Int, -168, _r[A0] = (u32)w, _r[D0] = 5, _r[D1] = (u32)-10);                   /* MoveWindow */
        C(Int, -276, _r[A0] = (u32)w, _r[A1] = (u32)"own title", _r[A2] = ~0u);         /* SetWindowTitles */
        ok("window calls", *(s16 *)(w + 4) == 25 && *(s16 *)(w + 6) == 20 && *(char **)(w + 32) && seq(*(char **)(w + 32), "own title") &&
           C(Int, -318, _r[A0] = (u32)w) == 1, *(s16 *)(w + 4), *(s16 *)(w + 6));       /* WindowLimits */
        check_kept((u32)w);
        C(Int, -72, _r[A0] = (u32)w);
    } else
        ok("window calls", 0, 0, 0);
    C(Int, -66, _r[A0] = a);
    u32 d = C(Dos, -600), was = C(Dos, -594, _r[D1] = 0x1234), now = C(Dos, -600);      /* GetProgramDir, SetProgramDir */
    C(Dos, -594, _r[D1] = d);
    ok("program dir", d && was == d && now == 0x1234 && C(Dos, -600) == d, was, now);
}
__asm__("vblank: moveq #0,%d0\n rts");
extern void vblank(void);

/* d29 16.55: what this program prints is on a page of its own in chip RAM while no screen is open: the page found by its
 * Copper list's display window and fetch, this line's "gcalls" in topaz 8 on it; given back when chip RAM runs out */
static void check_page(void)
{
    const u16 *top = (const u16 *)*(u32 *)((u8 *)Sys + 62), *l = (const u16 *)0x1000;
    static u32 ta[2] = { (u32)"topaz.font", 8 << 16 };
    u32 f = C(Gfx, -72, _r[A0] = (u32)ta), rows = 0, n = 0, got[40], size[40], has = 0;
    while (l < top - 8 && !(l[0] == 0x8E && l[1] == 0x2C81 && l[4] == 0x92 && l[5] == 0x3C && l[6] == 0x94 && l[7] == 0xD4))
        l++;
    const u8 *page = l < top - 8 ? (const u8 *)((u32)l[-3] << 16 | l[-1]) : 0;
    for (u32 y = 0; page && f && y < 25; y++) {
        u32 same = 1;
        for (u32 x = 0; x < 6; x++)
            for (u32 r = 0; r < 8; r++)
                same &= page[(y * 8 + r) * 80 + x] == ((const u8 *)*(u32 *)(f + 34))[(u32)"gcalls"[x] - *(u8 *)(f + 32) + r * *(u16 *)(f + 38)];
        rows += same;
    }
    while (page && n < 40 && !has) {
        u32 big = C(Sys, -216, _r[D1] = 0x20002);       /* the largest chip block there is; at last one there is no room for */
        size[n] = big > 64 ? big : 16384;
        if (!(got[n] = C(Sys, -198, _r[D0] = size[n], _r[D1] = 2)))
            break;      /* (AvailMem counted the page: what it said is there, is there) */
        has = (u32)page >= got[n] && (u32)page < got[n] + size[n];
        n++;
    }
    while (n)
        n--, C(Sys, -210, _r[A1] = got[n], _r[D0] = size[n]);
    ok("the text's page", rows > 3 && has, rows, has);
}
/* d29 16.56: what MakeVPort and MrgCop leave in a View of the program's own, and the RKRM's double buffering with it: the
 * lists of two pictures kept, the one to show put into the View; what is shown by the plane pointers in chip RAM */
static u32 bpl1_has(u32 pl)
{
    const u16 *top = (const u16 *)*(u32 *)((u8 *)Sys + 62);
    for (const u16 *l = (const u16 *)0x1000; l < top - 4; l++)
        if (l[0] == 0xE0 && l[1] == pl >> 16 && l[2] == 0xE2 && l[3] == (pl & 0xffff))
            return 1;
    return 0;
}
static void check_viewlists(void)
{
    static u8 vw[20] __attribute__((aligned(4))), vp[40] __attribute__((aligned(4))), bm[2][40] __attribute__((aligned(4)));
    static u32 ri[3];
    u32 cm = C(Gfx, -570, _r[D0] = 2), pl[2], c[2] = { 0, 0 }, dsp = 0, sees = 0;
    C(Gfx, -360, _r[A1] = (u32)vw);                     /* InitView, InitVPort */
    C(Gfx, -204, _r[A0] = (u32)vp);
    *(u32 *)vw = (u32)vp;
    *(u32 *)(vp + 4) = cm, *(u16 *)(vp + 24) = 320, *(u16 *)(vp + 26) = 100, *(u32 *)(vp + 36) = (u32)ri;
    for (int i = 0; i < 2; i++) {
        pl[i] = C(Sys, -198, _r[D0] = 4000, _r[D1] = 0x10002);
        C(Gfx, -390, _r[A0] = (u32)bm[i], _r[D0] = 1, _r[D1] = 320, _r[D2] = 100);      /* InitBitMap */
        *(u32 *)(bm[i] + 8) = pl[i];
        ri[1] = (u32)bm[i];
        *(volatile u32 *)(vw + 4) = 0;
        C(Gfx, -216, _r[A0] = (u32)vw, _r[A1] = (u32)vp);       /* MakeVPort, MrgCop */
        dsp = *(volatile u32 *)(vp + 8);
        C(Gfx, -210, _r[A1] = (u32)vw);
        c[i] = *(volatile u32 *)(vw + 4);
    }
    for (int i = 0; i < 4 && c[0] && c[1]; i++) {       /* (the first's may stay in an old list too: the second's tells) */
        *(volatile u32 *)(vw + 4) = c[i & 1];
        C(Gfx, -222, _r[A1] = (u32)vw);                 /* LoadView */
        C(Gfx, -270), C(Gfx, -270), C(Gfx, -270);       /* WaitTOF */
        sees = sees << 2 | bpl1_has(pl[i & 1]) << 1 | bpl1_has(pl[~i & 1]);
    }
    C(Gfx, -222, _r[A1] = *(u32 *)(Int + 34) ? (u32)Int + 34 : 0);      /* intuition's View again */
    C(Gfx, -540, _r[A0] = (u32)vp);                     /* FreeVPortCopLists, FreeCprList */
    for (int i = 0; i < 2; i++)
        if (c[i])
            C(Gfx, -564, _r[A0] = c[i]);
    ok("a view's lists", dsp && c[0] && c[1] && c[0] != c[1] && (sees & 0xee) == 0xaa && !*(volatile u32 *)(vp + 8), sees, dsp);
    C(Gfx, -576, _r[A0] = cm);
    for (int i = 0; i < 2; i++)
        C(Sys, -210, _r[A1] = pl[i], _r[D0] = 4000);
}
/* d29 16.56: a window on no screen: a RastPort to draw with is there, and the message that the window is active comes */
static void check_window(void)
{
    static u32 wt[] = { 0x80000066u, 100, 0x80000067u, 50, 0x8000006Au, 0x40000, 0 };
    u8 *w = (u8 *)C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt);
    u32 rp = w ? *(u32 *)(w + 50) : 0, cls = 0;
    if (rp) {
        C(Gfx, -240, _r[A1] = rp, _r[D0] = 1, _r[D1] = 1);      /* Move, Draw, RectFill: nothing is drawn */
        C(Gfx, -246, _r[A1] = rp, _r[D0] = 20, _r[D1] = 20);
        C(Gfx, -306, _r[A1] = rp, _r[D0] = 1, _r[D1] = 1, _r[D2] = 9, _r[D3] = 9);
    }
    for (int i = 0; w && i < 50 && !cls; i++) {
        C(Gfx, -270);
        u32 m = C(Sys, -372, _r[A0] = *(u32 *)(w + 86));
        if (m)
            cls = *(u32 *)(m + 20), C(Sys, -378, _r[A1] = m);
    }
    if (w)
        C(Int, -72, _r[A0] = (u32)w);
    ok("a window on no screen", rp && *(u32 *)(rp + 4) && cls == 0x40000, rp, cls);
}
/* "ask" (d29 16.73, the whole-machine mode): questions on the screen. Who answers: a vertical blank server that gives input.device
 * events (IND_WRITEEVENT), as the mouse and the keyboard would */
static struct { u16 at, cls, code, qual; s16 x, y; } as_ev[12];    /* at: that many frames after as_go */
static volatile u32 as_n, as_i, as_tick, as_say;
static u8 as_io[48] __attribute__((aligned(4))), as_port[34] __attribute__((aligned(4)));
static u32 as_ie[6];
u32 as_serve(void)
{
    if (++as_tick == as_say)
        raw("gcalls: the alert is up\n");
    for (; as_i < as_n && as_tick >= as_ev[as_i].at; as_i++) {
        u8 *e = (u8 *)as_ie;
        for (int i = 0; i < 22; i++)
            e[i] = 0;
        e[4] = (u8)as_ev[as_i].cls, *(u16 *)(e + 6) = as_ev[as_i].code, *(u16 *)(e + 8) = as_ev[as_i].qual;
        *(s16 *)(e + 10) = as_ev[as_i].x, *(s16 *)(e + 12) = as_ev[as_i].y;
        *(u16 *)(as_io + 28) = 11, as_io[30] = 1, *(u32 *)(as_io + 36) = 22, *(u32 *)(as_io + 40) = (u32)e;
        C(*(void **)(as_io + 20), -30, _r[A1] = (u32)as_io);       /* BeginIO, IOF_QUICK */
    }
    return 0;
}
__asm__(".text\n.globl as_server\nas_server: movem.l %d2-%d7/%a2-%a6,-(%sp)\n jsr as_serve\n movem.l (%sp)+,%d2-%d7/%a2-%a6\n moveq #0,%d0\n rts\n");
static void as_add(u32 at, u32 cls, u32 code, u32 qual, int x, int y)
{
    as_ev[as_n].at = (u16)at, as_ev[as_n].cls = (u16)cls, as_ev[as_n].code = (u16)code, as_ev[as_n].qual = (u16)qual;
    as_ev[as_n].x = (s16)x, as_ev[as_n].y = (s16)y, as_n++;
}
static void as_new(void) { as_i = as_n = 0; as_tick = 0; }
static void as_click(int x, int y)      /* the mouse to x, y and its left button */
{
    as_i = 99, as_n = 0;
    as_add(20, 2, 0xFF, 0x8000, -2000, -2000);
    as_add(21, 2, 0xFF, 0x8000, x, y);
    as_add(25, 2, 0x68, 0xC000, 0, 0);
    as_add(30, 2, 0xE8, 0x8000, 0, 0);
    as_tick = 0, as_i = 0;
}
static void as_key(u32 key, u32 qual)
{
    as_i = 99, as_n = 0;
    as_add(20, 1, key, qual, 0, 0);
    as_add(22, 1, key | 0x80, qual, 0, 0);
    as_tick = 0, as_i = 0;
}
static void as_wait(u32 n) { while (n--) C(Gfx, -270); }
static u32 as_sum(const u8 *sc)         /* the screen's planes */
{
    const u8 *bm = sc + 184;
    u32 h = 5381, n = *(const u16 *)bm * (u32)*(const u16 *)(bm + 2) / 4;
    for (int k = 0; k < bm[5]; k++)
        for (u32 i = 0; i < n; i++)
            h = h * 33 + (*(const u32 *const *)(bm + 8 + 4 * k))[i];
    return h;
}
static u32 as_col(int i)                /* a colour register as it is (AGA: BPLCON2's RDRAM) */
{
    *(volatile u16 *)0xDFF106 = 0x0C00;
    *(volatile u16 *)0xDFF104 = 0x0124;
    u32 c = ((volatile u16 *)0xDFF180)[i] & 0xFFF;
    *(volatile u16 *)0xDFF104 = 0x0024;
    return c;
}
/* the Copper runs the screen's list (GfxBase LOFlist): that list's eighth sprite's place sets colour 31 for a while */
static int as_runs(void)
{
    u32 *l = (u32 *)(*(u32 *)((u8 *)Gfx + 50) + 56), was = *l;
    ((volatile u16 *)0xDFF180)[31] = 0;
    *l = 0x01BE0ABC;
    as_wait(3);
    *l = was;
    as_wait(1);
    return as_col(31) == 0xABC;
}
static u32 as_easy(void *es, u32 *idcmp) { return C(Int, -588, _r[A0] = 0, _r[A1] = (u32)es, _r[A2] = (u32)idcmp, _r[A3] = 0); }
static u32 as_spr(void)                 /* where the screen's list points sprite 0 */
{
    const u16 *l = *(const u16 *const *)((u8 *)Gfx + 50);
    return (u32)l[1] << 16 | l[3];
}
static u32 as_stack[1024], as_task[32];
static void as_idle(void) { for (;;) C(Dos, -198, _r[D1] = 50); }
static u32 as_up(void *es, const char *said)    /* a question, said on the serial line once it is up */
{
    u32 w = C(Int, -594, _r[A0] = 0, _r[A1] = (u32)es, _r[D0] = 0, _r[A3] = 0), r;
    raw(said);
    do
        r = C(Int, -600, _r[A0] = w, _r[A1] = 0, _r[D0] = 1);
    while (r == (u32)-2);
    C(Int, -372, _r[A0] = w);
    return r;
}
/* "ask me": the same for the keyboard and the mouse (tools/zine-input-test.sh): a question on a screen of the program's, an
 * alert, a question without a screen */
static void ask_me(void)
{
    static u32 st[] = { 0x80000023u, 640, 0x80000024u, 256, 0x80000025u, 3, 0x80000032u, 0x8000, 0 };
    static u32 es[5] = { 20, 0, (u32)"gcalls asks", (u32)"The player answers this one:\nLeft Amiga+V or B, or a click.", (u32)"Yes|No" };
    static const u8 al[] = "\0\x40\x1C" "gcalls: an alert in this mode.\0\1\0\x40\x2C" "The left mouse button: yes. The right one: no.\0";
    u32 s = C(Int, -612, _r[A0] = 0, _r[A1] = (u32)st);
    for (int k = 0; s && k < 3; k++) {
        u8 *p = *(u8 **)((u8 *)s + 192 + 4 * k);
        for (u32 i = 0; i < 80 * 256; i++)
            p[i] = (i / 80 + i % 80 * 3) >> (k + 2) & 1 ? 0xFF : 0;
    }
    extern void as_server(void);
    static u8 vs[22];
    u32 a = as_up(es, "gcalls: a question is up\n");
    vs[8] = 2, *(u32 *)(vs + 18) = (u32)as_server, as_say = 30;
    C(Sys, -168, _r[D0] = 5, _r[A1] = (u32)vs);
    u32 b = C(Int, -90, _r[D0] = 0, _r[A0] = (u32)al, _r[D1] = 72);
    C(Sys, -174, _r[D0] = 5, _r[A1] = (u32)vs);
    pr("gcalls: answered %ld %ld\n", a, (u16)b, 0);
    C(Int, -66, _r[A0] = s);
    a = as_up(es, "gcalls: the last question is up\n");
    pr("gcalls: answered %ld\n", a, 0, 0);
}
static void check_ask(void)
{
    extern void as_server(void);
    static u8 vs[22];
    static u32 st[] = { 0x80000023u, 320, 0x80000024u, 200, 0x80000025u, 2, 0 };
    static u32 es[5] = { 20, 0, (u32)"gcalls asks", (u32)"Which one is it?\nThere are three.", (u32)"Left|Middle|Right" };
    static const u16 dark[4] = { 0, 0, 0, 0 };
    *(u32 *)(as_port + 20) = (u32)as_port + 24, *(u32 *)(as_port + 28) = (u32)as_port + 20, as_port[14] = 2;
    *(u32 *)(as_io + 14) = (u32)as_port, *(u16 *)(as_io + 18) = 48;
    C(Sys, -444, _r[A0] = (u32)"input.device", _r[D0] = 0, _r[A1] = (u32)as_io, _r[D1] = 0);
    u32 s = C(Int, -612, _r[A0] = 0, _r[A1] = (u32)st);
    as_new();
    vs[8] = 2, *(u32 *)(vs + 18) = (u32)as_server;
    C(Sys, -168, _r[D0] = 5, _r[A1] = (u32)vs);
    for (int k = 0; k < 2; k++) {       /* a picture of its own */
        u32 *p = *(u32 **)((u8 *)s + 192 + 4 * k);
        for (u32 i = 0; i < 2000; i++)
            p[i] = i * 0x9E3779B9u + (u32)k;
    }
    u32 was = as_sum((u8 *)s);
    ok("ask: the picture shown", s && as_runs(), s, 0);

    /* BuildEasyRequestArgs: a window on the program's screen, its gadgets, the answer by a click; the picture whole again */
    u8 *w = (u8 *)C(Int, -594, _r[A0] = 0, _r[A1] = (u32)es, _r[D0] = 0, _r[A3] = 0), *g = (u32)w > 1 ? *(u8 **)(w + 62) : 0;
    int gx[3] = { 0 }, gy = 0, id[3] = { -1, -1, -1 };
    for (int i = 0; g && i < 3; i++, g = *(u8 **)g) {
        gx[i] = *(s16 *)(w + 4) + *(s16 *)(g + 4) + *(s16 *)(g + 8) / 2, gy = *(s16 *)(w + 6) + *(s16 *)(g + 6) + 6;
        id[i] = *(u16 *)(g + 38);
    }
    ok("ask: a question's window", (u32)w > 1 && *(u32 *)(w + 46) == s && id[0] == 1 && id[1] == 2 && id[2] == 0 && as_sum((u8 *)s) != was, (u32)w, (u32)id[2]);
    if ((u32)w < 2)
        return;
    s32 r = (s32)C(Int, -600, _r[A0] = (u32)w, _r[A1] = 0, _r[D0] = 0);
    as_i = 99, as_n = 0, as_add(1, 2, 0xFF, 0x8000, -2000, -2000), as_add(2, 2, 0xFF, 0x8000, 100, 50), as_tick = 0, as_i = 0;
    as_wait(6);
    const u16 *sp = (const u16 *)as_spr();
    u32 pos = (u32)sp[0] << 16 | sp[1], img = (u32)sp[2] << 16 | sp[3];
    ok("ask: the pointer's sprite", r == -2 && pos == ((0x2C + 50) << 24 | (0x81 + 100) >> 1 << 16 | (0x2C + 50 + 14) << 8 | 1) && img == 0x00008000 &&
       *(s16 *)((u8 *)s + 18) == 100 && *(s16 *)((u8 *)s + 16) == 50 && as_col(17) == 0xE44, pos, img);
    static u16 pi[] = { 0, 0, 0xF00F, 0x0FF0, 0x1234, 0x5678, 0, 0 };
    C(Int, -270, _r[A0] = (u32)w, _r[A1] = (u32)pi, _r[D0] = 2, _r[D1] = 16, _r[D2] = (u32)-3, _r[D3] = (u32)-4);       /* SetPointer */
    as_wait(3);
    pos = (u32)sp[0] << 16 | sp[1];
    img = (u32)sp[4] << 16 | sp[5];
    int good = pos == ((0x2C + 46) << 24 | (0x81 + 97) >> 1 << 16 | (0x2C + 48) << 8 | 0) && sp[2] == 0xF00F && sp[3] == 0x0FF0 && img == 0x12345678 && !sp[6] && !sp[7];
    C(Int, -60, _r[A0] = (u32)w);       /* ClearPointer */
    as_wait(3);
    ok("ask: SetPointer, ClearPointer", good && sp[2] == 0 && sp[3] == 0x8000, pos, img);
    /* a sprite of 64 pixels beside it: the chips fetch every sprite so wide then, and the pointer's words lie otherwise */
    static u32 et[] = { 0x81000000u, 64, 0 }, gt[] = { 0x82000020u, 2, 0 };
    u32 sb = C(Gfx, -918, _r[D0] = 64, _r[D1] = 8, _r[D2] = 2, _r[D3] = 3), xs = sb ? C(Gfx, -1020, _r[A2] = sb, _r[A1] = (u32)et) : 0;
    s32 xn = xs ? (s32)C(Gfx, -930, _r[A2] = xs, _r[A1] = (u32)gt) : -1;
    as_wait(3);
    good = xn == 2 && sp[4] == ((0x2C + 50 + 14) << 8 | 1) && sp[8] == 0 && sp[12] == 0x8000 && sp[16] == 0 && sp[20] == 0xC000;
    C(Gfx, -414, _r[D0] = 2);
    C(Gfx, -1032, _r[A2] = xs);
    C(Gfx, -924, _r[A0] = sb);
    as_wait(3);
    ok("ask: the pointer beside a wide sprite", good && sp[2] == 0 && sp[3] == 0x8000, (u32)xn, (u32)sp[12]);
    as_click(gx[1], gy);
    do
        r = (s32)C(Int, -600, _r[A0] = (u32)w, _r[A1] = 0, _r[D0] = 1);
    while (r == -2);
    C(Int, -372, _r[A0] = (u32)w);
    ok("ask: a click on the middle one", r == 2, (u32)r, 0);
    ok("ask: the picture whole again", as_sum((u8 *)s) == was && as_runs() && as_spr() == 0xB80, as_sum((u8 *)s), was);
    u32 m0 = C(Sys, -216, _r[D1] = 0);      /* (the library's loaded) */

    /* EasyRequestArgs: the keys, a class of its own, a press let go beside the button */
    as_key(0x34, 0x40);
    u32 v = as_easy(es, 0);
    as_key(0x35, 0x40);
    u32 b = as_easy(es, 0);
    ok("ask: Left Amiga+V and B", v == 1 && b == 0, v, b);
    u32 cls = 0x400;
    as_key(0x20, 0);
    r = (s32)as_easy(es, &cls);
    ok("ask: a class asked for", r == -1 && cls == 0x400, (u32)r, cls);
    as_click(gx[0], gy);
    as_ev[3].at = 40, as_i = 99;
    as_ev[4] = as_ev[3], as_ev[3].at = 30, as_ev[3].code = 0xFF, as_ev[3].y = -60;     /* off it, let go; then Amiga+B */
    as_n = 5, as_add(50, 1, 0x35, 0x40, 0, 0), as_tick = 0, as_i = 0;
    v = as_easy(es, 0);
    ok("ask: let go beside the button", v == 0 && as_i == 6, v, as_i);

    /* AutoRequest: the body's texts, two answers */
    static u8 it[4][20] __attribute__((aligned(4)));
    static const char *const ts[4] = { "Really stop?", "All is lost.", "Yes", "No" };
    for (int i = 0; i < 4; i++)
        *(u32 *)(it[i] + 12) = (u32)ts[i], *(s16 *)(it[i] + 4) = 15, *(s16 *)(it[i] + 6) = (s16)(i == 1 ? 15 : 5);
    *(u32 *)(it[0] + 16) = (u32)it[1];
    as_key(0x34, 0x40);
    v = C(Int, -348, _r[A0] = 0, _r[A1] = (u32)it[0], _r[A2] = (u32)it[2], _r[A3] = (u32)it[3], _r[D2] = 320, _r[D3] = 72);
    as_key(0x35, 0x40);
    b = C(Int, -348, _r[A0] = 0, _r[A1] = (u32)it[0], _r[A2] = (u32)it[2], _r[A3] = (u32)it[3], _r[D2] = 320, _r[D3] = 72);
    ok("ask: AutoRequest", v == 1 && b == 0 && as_sum((u8 *)s) == was, v, b);

    /* alerts: the answer by either button, the display and a colour the program wrote itself as before */
    static const u8 al[] = "\0\x20\x14" "gcalls: an alert\0\1\0\x20\x24" "Left: yes. Right: no.\0";
    ((volatile u16 *)0xDFF180)[1] = 0x357;
    as_click(0, 0);
    v = C(Int, -90, _r[D0] = 0, _r[A0] = (u32)al, _r[D1] = 50);
    as_click(0, 0);
    as_ev[2].code = 0x69, as_ev[3].code = 0xE9;
    b = C(Int, -90, _r[D0] = 0, _r[A0] = (u32)al, _r[D1] = 50);
    ok("ask: an alert's two answers", (u16)v == 1 && (u16)b == 0 && as_i == 4, v, b);
    ok("ask: the display after an alert", as_runs() && as_col(1) == 0x357 && as_sum((u8 *)s) == was, as_col(1), 0);

    /* colours that cannot be told apart: on a display of its own; the same place for the click is not the screen's any more */
    C(Gfx, -192, _r[A0] = s + 44, _r[A1] = (u32)dark, _r[D0] = 4);      /* LoadRGB4 */
    w = (u8 *)C(Int, -594, _r[A0] = 0, _r[A1] = (u32)es, _r[D0] = 0, _r[A3] = 0);
    int own = (u32)w > 1 && *(u32 *)(w + 46) != s && as_sum((u8 *)s) == was && !as_runs();
    g = own ? *(u8 **)(w + 62) : 0;
    if (g) {
        as_click(*(s16 *)(w + 4) + *(s16 *)(g + 4) + 5, *(s16 *)(w + 6) + *(s16 *)(g + 6) + 5);
        do
            r = (s32)C(Int, -600, _r[A0] = (u32)w, _r[A1] = 0, _r[D0] = 1);
        while (r == -2);
    }
    C(Int, -372, _r[A0] = (u32)w);
    ok("ask: a display of its own", own && r == 1 && as_runs() && as_col(0) == 0 && as_col(2) == 0, (u32)own, (u32)r);

    u32 m1 = C(Sys, -216, _r[D1] = 0);
    ok("ask: its memory freed", m1 == m0, m0, m1);
    /* more than one task: the wait is a sleep */
    as_task[2] = 1 << 24, *(u32 *)((u8 *)as_task + 54) = (u32)(as_stack + 1024), *(u32 *)((u8 *)as_task + 58) = (u32)as_stack, *(u32 *)((u8 *)as_task + 62) = (u32)(as_stack + 1024);
    C(Sys, -282, _r[A1] = (u32)as_task, _r[A2] = (u32)as_idle, _r[A3] = 0);
    as_key(0x34, 0x40);
    v = as_easy(es, 0);
    C(Sys, -288, _r[A1] = (u32)as_task);        /* RemTask */
    ok("ask: with a second task", v == 1, v, 0);

    /* what cannot be asked is answered at once, as without the library: no interrupts; a first Copper list of the program's own */
    C(Sys, -120);                       /* Disable */
    v = as_easy(es, 0);
    C(Sys, -126);
    ok("ask: interrupts off", v == 1, v, 0);
    u32 *cl = (u32 *)C(Sys, -198, _r[D0] = 16, _r[D1] = 2);
    cl[0] = 0x01000200, cl[1] = 0x01800040, cl[2] = 0xFFFFFFFE;
    *(volatile u32 *)0xDFF080 = (u32)cl;
    as_wait(2);
    v = as_easy(es, 0);
    b = C(Int, -90, _r[D0] = 0, _r[A0] = (u32)al, _r[D1] = 50);
    *(volatile u32 *)0xDFF080 = *(u32 *)((u8 *)Gfx + 38);       /* copinit */
    as_wait(2);
    C(Sys, -210, _r[A1] = (u32)cl, _r[D0] = 16);
    ok("ask: its own first Copper list", v == 1 && (u16)b == 0 && as_runs(), v, b);

    /* FreeSprite(0) takes the pointer away, and a question then has a display of its own */
    static const u16 wb[4] = { 0xAAA, 0x000, 0xFFF, 0x68B };
    C(Gfx, -192, _r[A0] = s + 44, _r[A1] = (u32)wb, _r[D0] = 4);
    w = (u8 *)C(Int, -594, _r[A0] = 0, _r[A1] = (u32)es, _r[D0] = 0, _r[A3] = 0);
    as_wait(2);
    u32 p0 = as_spr();
    own = (u32)w > 1 && *(u32 *)(w + 46) == s;
    C(Gfx, -414, _r[D0] = 0);
    ok("ask: FreeSprite(0)", own && p0 != 0xB80 && as_spr() == 0xB80, p0, as_spr());
    C(Int, -372, _r[A0] = (u32)w);
    w = (u8 *)C(Int, -594, _r[A0] = 0, _r[A1] = (u32)es, _r[D0] = 0, _r[A3] = 0);
    own = (u32)w > 1 && *(u32 *)(w + 46) != s;
    C(Int, -372, _r[A0] = (u32)w);
    ok("ask: without the pointer's sprite", own && as_sum((u8 *)s) == was && as_runs(), (u32)own, 0);

    /* a dead-end alert: FALSE at once, on the display for five seconds */
    ((volatile u16 *)0xDFF180)[1] = 0x468;
    as_tick = 0;
    v = C(Int, -90, _r[D0] = 0x80000000u, _r[A0] = (u32)al, _r[D1] = 50);
    b = as_tick;
    int up = !as_runs();
    as_wait(270);
    ok("ask: a dead-end alert", (u16)v == 0 && b < 25 && up && as_runs() && as_col(1) == 0x468, b, as_col(1));
    C(Sys, -174, _r[D0] = 5, _r[A1] = (u32)vs);
    C(Sys, -450, _r[A1] = (u32)as_io);
    C(Int, -66, _r[A0] = s);
    pr("gcalls: ask end\n", 0, 0, 0);
}

/* "window" (d29 16.73, the whole-machine mode): windows with something to see and their gadgets, worked by events as above */
static u8 wt_gad[8][44];
static u32 wt_cls, wt_ia, wt_code;
static u8 *wt_g(int i, int next, int x, int y, int w, int h, u32 flags, u32 act, u32 type)
{
    u8 *g = wt_gad[i];
    *(u32 *)g = next < 0 ? 0 : (u32)wt_gad[next];
    *(s16 *)(g + 4) = (s16)x, *(s16 *)(g + 6) = (s16)y, *(s16 *)(g + 8) = (s16)w, *(s16 *)(g + 10) = (s16)h;
    *(u16 *)(g + 12) = (u16)flags, *(u16 *)(g + 14) = (u16)act, *(u16 *)(g + 16) = (u16)type, *(u16 *)(g + 38) = (u16)i;
    return g;
}
static int wt_pix(u32 s, int x, int y)
{
    const u8 *bm = (const u8 *)s + 184;
    int p = 0;
    for (int k = 0; k < bm[5]; k++)
        p |= ((*(const u8 *const *)(bm + 8 + 4 * k))[y * *(const u16 *)bm + x / 8] >> (7 - (x & 7)) & 1) << k;
    return p;
}
static int wt_msg(u8 *w, int frames)    /* the window's next message, its parts kept: 1, or 0 after so many frames */
{
    wt_cls = wt_ia = wt_code = 0;
    for (; frames >= 0; frames--) {
        u32 m = C(Sys, -372, _r[A0] = *(u32 *)(w + 86));
        if (m) {
            wt_cls = *(u32 *)(m + 20), wt_code = *(u16 *)(m + 24), wt_ia = *(u32 *)(m + 28);
            C(Sys, -378, _r[A1] = m);
            return 1;
        }
        C(Gfx, -270);
    }
    return 0;
}
static int wt_is(u8 *w, u32 cls, u32 ia) { return wt_msg(w, 80) && wt_cls == cls && (!ia || wt_ia == ia); }
static void wt_hold(int x, int y, int x1, int y1)       /* pressed at x, y, let go 40 frames later at x1, y1 */
{
    as_i = 99, as_n = 0;
    as_add(3, 2, 0xFF, 0x8000, -2000, -2000);
    as_add(4, 2, 0xFF, 0x8000, x, y);
    as_add(6, 2, 0x68, 0xC000, 0, 0);
    as_add(40, 2, 0xFF, 0xC000, x1 - x, y1 - y);
    as_add(44, 2, 0xE8, 0x8000, 0, 0);
    as_tick = 0, as_i = 0;
}
static u8 *wt_open(u32 s, int x, int y, int w, int h, u32 idcmp, u32 fl, const char *title, u8 *gads)
{
    u32 t[] = { 0x80000064u, (u32)x, 0x80000065u, (u32)y, 0x80000066u, (u32)w, 0x80000067u, (u32)h, 0x8000006Au, idcmp, 0x8000006Bu, fl,
                0x80000070u, s, 0x8000006Eu, (u32)title, 0x8000006Cu, (u32)gads, 0 };
    return (u8 *)C(Int, -606, _r[A0] = 0, _r[A1] = (u32)t);
}
static u32 wt_lib(void) { return C(Sys, -276, _r[A0] = (u32)Sys + 378, _r[A1] = (u32)"tintui.library"); }     /* FindName, LibList */
static u8 wt_vs[22];
static const u16 wt_pens[] = { 0xFFFF };
static u32 wt_st[] = { 0x80000023u, 320, 0x80000024u, 200, 0x80000025u, 2, 0x8000003Au, (u32)wt_pens, 0 };
static u32 wt_begin(void)               /* a screen with a picture of its own, the events' server */
{
    extern void as_server(void);
    *(u32 *)(as_port + 20) = (u32)as_port + 24, *(u32 *)(as_port + 28) = (u32)as_port + 20, as_port[14] = 2;
    *(u32 *)(as_io + 14) = (u32)as_port, *(u16 *)(as_io + 18) = 48;
    C(Sys, -444, _r[A0] = (u32)"input.device", _r[D0] = 0, _r[A1] = (u32)as_io, _r[D1] = 0);
    u32 s = C(Int, -612, _r[A0] = 0, _r[A1] = (u32)wt_st);
    as_new();
    wt_vs[8] = 2, *(u32 *)(wt_vs + 18) = (u32)as_server;
    C(Sys, -168, _r[D0] = 5, _r[A1] = (u32)wt_vs);
    for (int k = 0; k < 2; k++) {
        u32 *p = *(u32 **)((u8 *)s + 192 + 4 * k);
        for (u32 i = 0; i < 2000; i++)
            p[i] = i * 0x9E3779B9u + (u32)k;
    }
    return s;
}
static void wt_end(u32 s)
{
    C(Sys, -174, _r[D0] = 5, _r[A1] = (u32)wt_vs);
    C(Sys, -450, _r[A1] = (u32)as_io);
    C(Int, -66, _r[A0] = s);
}
static void check_windows(void)
{
    u32 s = wt_begin(), was = as_sum((u8 *)s);

    /* a window with nothing to see: as always, and the library is not loaded for it */
    u8 *w = wt_open(s, 10, 10, 100, 50, 8, 0x1800, 0, 0), *v;
    as_click(50, 30);
    ok("window: a bare one", w && *(u16 *)(w + 98) == 1 && !wt_lib() && as_sum((u8 *)s) == was && *(u32 *)(w + 50) == s + 84 && wt_is(w, 8, 0) && wt_code == 0x68 && as_spr() == 0xB80, (u32)w, wt_cls);
    while (wt_msg(w, 10)) ;
    /* gadgets added to it load the library: its RastPort stays the screen's, they lie at the window's place */
    static s16 xy[] = { 0, 0, 39, 0, 39, 11, 0, 11, 0, 0 };
    static u8 bd[16], it[20];
    bd[4] = 1, bd[6] = 1, bd[7] = 5, *(u32 *)(bd + 8) = (u32)xy;
    u8 *a = wt_g(0, -1, 20, 30, 40, 12, 0, 3, 1);
    *(u32 *)(a + 18) = (u32)bd;
    C(Int, -150, _r[A0] = (u32)w, _r[D0] = 0x48);       /* ModifyIDCMP */
    u32 rv = C(Int, -438, _r[A0] = (u32)w, _r[A1] = (u32)a, _r[D0] = 0, _r[D1] = (u32)-1, _r[A2] = 0);  /* AddGList */
    C(Int, -432, _r[A0] = (u32)a, _r[A1] = (u32)w, _r[A2] = 0, _r[D0] = (u32)-1);                       /* RefreshGList */
    int good = wt_lib() && rv == 0 && *(u32 *)(w + 50) == s + 84 && wt_pix(s, 30, 40) == 1 && wt_pix(s, 69, 51) == 1;
    as_click(40, 46);
    ok("window: gadgets added to a bare one", good && wt_is(w, 0x40, (u32)a), rv, wt_cls);
    C(Int, -72, _r[A0] = (u32)w);
    for (int k = 0; k < 2; k++) {       /* (what is drawn into such a window stays) */
        u32 *p = *(u32 **)((u8 *)s + 192 + 4 * k);
        for (u32 i = 0; i < 2000; i++)
            p[i] = i * 0x9E3779B9u + (u32)k;
    }

    /* a title, the close gadget, a drag bar; a boolean gadget with a border and a text, a toggle with an image, a disabled one, one of GadTools' */
    static u16 im[20] __attribute__((aligned(4)));
    it[0] = 2, *(s16 *)(it + 4) = 4, *(s16 *)(it + 6) = 2, *(u32 *)(it + 12) = (u32)"OK";
    *(u16 *)(im + 2) = 16, im[3] = 4, im[4] = 1, *(u32 *)(im + 5) = (u32)(im + 10), ((u8 *)im)[14] = 1;
    im[10] = im[13] = 0xFFFF, im[11] = im[12] = 0x8001;
    wt_g(0, 1, 20, 30, 40, 12, 0, 3, 1);
    u8 *b = wt_g(1, 2, 80, 30, 16, 4, 4, 0x101, 1);
    u8 *d = wt_g(2, 3, 20, 50, 40, 12, 0x100, 1, 1), *e = wt_g(3, -1, 80, 50, 40, 12, 0, 1, 0x101);
    (void)d, (void)e;
    *(u32 *)(a + 18) = (u32)bd, *(u32 *)(a + 26) = (u32)it, *(u32 *)(b + 18) = (u32)im;
    w = wt_open(s, 20, 30, 200, 100, 0x668 | 0x40, 0x100E, "One", a);
    if (!w)
        return;
    u32 m0 = 0, rp = *(u32 *)(w + 50);
    ok("window: its frame", wt_lib() && w[54] == 4 && w[55] == 11 && w[56] == 4 && w[57] == 2 && rp != s + 84 && *(u32 *)rp && wt_pix(s, 20, 30) == 2 &&
       wt_pix(s, 219, 129) == 1 && wt_pix(s, 130, 35) == 3 && wt_pix(s, 100, 120) == 0 && *(u16 *)(w + 112) == 192, w[55], (u32)wt_pix(s, 130, 35));
    ok("window: its gadgets drawn", wt_pix(s, 40, 60) == 1 && wt_pix(s, 79, 71) == 1 && wt_pix(s, 100, 60) == 1 && wt_pix(s, 101, 61) == 0 && wt_pix(s, 40, 80) == 1 &&
       !wt_pix(s, 41, 80) && wt_pix(s, 45, 63) + wt_pix(s, 46, 63) > 0, (u32)wt_pix(s, 40, 60), (u32)wt_pix(s, 100, 60));
    ((u8 *)rp)[25] = 3;
    C(Gfx, -306, _r[A1] = rp, _r[D0] = 150, _r[D1] = 70, _r[D2] = 400, _r[D3] = 72);
    ok("window: drawn in at its place", wt_pix(s, 170, 100) == 3 && wt_pix(s, 169, 100) == 0 && wt_pix(s, 219, 102) == 3 && as_sum((u8 *)s) != was, (u32)wt_pix(s, 170, 100), 0);
    ok("window: the pointer", as_spr() != 0xB80 && as_col(17) == 0xE44, as_spr(), as_col(17));

    wt_hold(50, 65, 52, 66);
    good = wt_is(w, 0x20, (u32)a);
    int in = wt_pix(s, 60, 68);
    u32 sig = 1u << (*(u8 **)(w + 86))[15], got = C(Sys, -318, _r[D0] = sig);      /* Wait: woken for the gadget */
    good = good && in == 3 && got == sig && wt_is(w, 0x40, (u32)a) && wt_pix(s, 60, 68) == 0 && *(s16 *)(w + 14) == 32 && *(s16 *)(w + 12) == 36;
    ok("window: GADGETDOWN, GADGETUP", good, wt_cls, (u32)in);
    wt_hold(50, 65, 150, 120);
    good = wt_is(w, 0x20, (u32)a) && wt_is(w, 8, 0) && wt_code == 0xE8 && wt_pix(s, 60, 68) == 0;
    ok("window: let go beside it", good, wt_cls, wt_code);
    as_click(108, 62);
    C(Sys, -384, _r[A0] = *(u32 *)(w + 86));            /* WaitPort */
    good = wt_is(w, 0x40, (u32)b) && (*(u16 *)(b + 12) & 0x80) && wt_pix(s, 101, 61) == 3;
    as_click(108, 62);
    ok("window: a toggle", good && wt_is(w, 0x40, (u32)b) && !(*(u16 *)(b + 12) & 0x80) && wt_pix(s, 101, 61) == 0, wt_cls, *(u16 *)(b + 12));
    as_click(110, 85);
    good = wt_is(w, 8, 0) && wt_code == 0x68 && wt_is(w, 8, 0) && wt_code == 0xE8;
    as_click(50, 85);
    ok("window: GadTools' and a disabled one left out", good && wt_is(w, 8, 0) && wt_code == 0x68 && wt_is(w, 8, 0) && wt_pix(s, 110, 85) == 0, wt_cls, wt_code);
    C(Int, -186, _r[A0] = (u32)d, _r[A1] = (u32)w, _r[A2] = 0);          /* OnGadget */
    as_click(50, 85);
    ok("window: OnGadget", wt_is(w, 0x40, (u32)d) && !wt_pix(s, 40, 80), wt_cls, (u32)wt_pix(s, 40, 80));
    wt_hold(28, 35, 30, 36);
    good = wt_is(w, 0x200, 0);
    wt_hold(28, 35, 90, 90);
    ok("window: the close gadget", good && !wt_msg(w, 60), wt_cls, 0);

    /* a second one over it, GimmeZeroZero: its inside's own coordinates; the one pressed is the active one, and has the keys */
    u8 *g = wt_g(4, -1, 5, 6, 30, 10, 0, 1, 1);
    *(u32 *)(g + 18) = 0;
    v = wt_open(s, 120, 90, 160, 90, 0x668, 0x140E, "Two", g);
    wt_msg(w, 3);
    rv = v ? *(u32 *)(v + 50) : 0;
    ((u8 *)rv)[25] = 2;
    C(Gfx, -324, _r[A1] = rv, _r[D0] = 0, _r[D1] = 0);
    good = v && *(u32 *)(v + 58) && wt_pix(s, 124, 101) == 2 && wt_pix(s, 123, 101) != 2 && wt_pix(s, 110, 35) == 0 && *(u32 *)((u8 *)Int + 52) == (u32)v;
    as_click(135, 112);
    ok("window: GimmeZeroZero", good && wt_is(v, 0x40, (u32)g), rv, wt_cls);
    as_click(60, 110);
    good = wt_is(w, 8, 0) && wt_is(w, 8, 0) && *(u32 *)((u8 *)Int + 52) == (u32)w && wt_pix(s, 110, 35) == 3 && wt_pix(s, 250, 95) == 0;
    as_key(0x20, 0);
    ok("window: the pressed one is the active one", good && wt_is(w, 0x400, 0) && wt_code == 0x20 && !wt_msg(v, 5), wt_cls, wt_code);
    while (wt_msg(w, 10)) ;
    C(Int, -72, _r[A0] = (u32)v);
    C(Int, -276, _r[A0] = (u32)w, _r[A1] = (u32)"############", _r[A2] = (u32)-1);      /* SetWindowTitles */
    good = wt_pix(s, 52, 33) != 3 || wt_pix(s, 53, 33) != 3 || wt_pix(s, 54, 34) != 3;
    rv = C(Int, -444, _r[A0] = (u32)w, _r[A1] = (u32)b, _r[D0] = 1);    /* RemoveGList */
    as_click(108, 62);
    ok("window: RemoveGList, a new title", good && rv == 1 && *(u32 *)a == (u32)d && wt_is(w, 8, 0), rv, wt_cls);
    C(Int, -72, _r[A0] = (u32)w);
    as_wait(2);
    ok("window: the picture whole again", as_sum((u8 *)s) == was && as_runs() && as_spr() == 0xB80, as_sum((u8 *)s), was);
    m0 = C(Sys, -216, _r[D1] = 0);

    /* one smaller than its screen, now that the library is there: its own RastPort, what is drawn lies at its place */
    w = wt_open(s, 10, 12, 100, 50, 0x48, 0x1800, 0, 0);
    *(u32 *)(a + 0) = 0;
    rv = C(Int, -438, _r[A0] = (u32)w, _r[A1] = (u32)a, _r[D0] = 0, _r[D1] = (u32)-1, _r[A2] = 0);      /* AddGList */
    C(Int, -432, _r[A0] = (u32)a, _r[A1] = (u32)w, _r[A2] = 0, _r[D0] = (u32)-1);                       /* RefreshGList */
    good = rv == 0 && *(u32 *)(w + 50) != s + 84 && wt_pix(s, 30, 42) == 1 && wt_pix(s, 69, 53) == 1;
    C(Gfx, -324, _r[A1] = *(u32 *)(w + 50), _r[D0] = 0, _r[D1] = 0);
    good = good && wt_pix(s, 10, 12) == 1 && wt_pix(s, 11, 12) == 0;
    as_click(40, 48);
    ok("window: a small one draws at its place", good && wt_is(w, 0x40, (u32)a), rv, wt_cls);
    C(Int, -72, _r[A0] = (u32)w);
    w = wt_open(s, 20, 30, 200, 100, 0x40, 0x100E, "Three", a);
    C(Int, -66, _r[A0] = s);            /* the screen first */
    as_click(50, 65);
    C(Int, -432, _r[A0] = (u32)a, _r[A1] = (u32)w, _r[A2] = 0, _r[D0] = (u32)-1);
    good = w && !wt_msg(w, 40);
    C(Int, -72, _r[A0] = (u32)w);
    u32 m1 = C(Sys, -216, _r[D1] = 0);
    s = C(Int, -612, _r[A0] = 0, _r[A1] = (u32)wt_st);
    u32 m2 = C(Sys, -216, _r[D1] = 0);
    ok("window: its screen closed first", good && m2 == m0 && m1 > m0, m0, m2);
    wt_end(s);
    pr("gcalls: window end\n", 0, 0, 0);
}
/* "fields": string and proportional gadgets */
static int wt_str(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static void check_fields(void)
{
    u32 s = wt_begin(), was = as_sum((u8 *)s);
    static char b0[16] = "Hello", b1[8] = "42", u0[16];
    static u32 s0[9], s1[9], kn[2][5];
    static u16 p0[11], p1[11];
    u8 *a = wt_g(0, 1, 20, 30, 64, 8, 0x200, 3, 4), *b = wt_g(1, 2, 20, 50, 48, 8, 0x200, 0x801, 4);
    u8 *p = wt_g(2, 3, 100, 30, 60, 10, 0, 0xB, 3), *q = wt_g(3, 4, 100, 50, 12, 40, 0, 1, 3), *z = wt_g(4, -1, 140, 60, 40, 8, 0x100, 1, 4);
    s0[0] = (u32)b0, s0[1] = (u32)u0, *(u16 *)((u8 *)s0 + 10) = 16;
    s1[0] = (u32)b1, *(u16 *)((u8 *)s1 + 10) = 8;
    p0[0] = 3, p0[3] = 0x4000, p1[0] = 0x15, p1[4] = 0x4000;
    *(u32 *)(a + 34) = (u32)s0, *(u32 *)(b + 34) = (u32)s1, *(u32 *)(z + 34) = (u32)s1;
    *(u32 *)(p + 34) = (u32)p0, *(u32 *)(q + 34) = (u32)p1, *(u32 *)(p + 18) = (u32)kn[0], *(u32 *)(q + 18) = (u32)kn[1];
    u32 m0 = C(Sys, -216, _r[D1] = 0);
    u8 *w = wt_open(s, 20, 30, 200, 100, 0x478, 0x100E, "Fields", a), *v;
    if (!w)
        return;
    as_tick = 0;
    as_wait(50);
    u32 fr = as_tick;
    ok("fields: a frame for each WaitTOF", fr >= 49 && fr <= 51, fr, 0);
    as_click(95, 62);                   /* in the text's box, behind its end */
    int good = wt_is(w, 0x20, (u32)a), cur = wt_pix(s, 81, 61);
    as_key(0x32, 0);                    /* x */
    as_wait(30);
    good = good && cur == 3 && !wt_msg(w, 3) && wt_str(b0, "Hellox");
    as_key(0x41, 0);                    /* Backspace */
    as_wait(30);
    as_key(0x4F, 0);                    /* Left */
    as_wait(30);
    C(Sys, -372, _r[A0] = *(u32 *)(w + 86));
    good = good && wt_str(b0, "Hello") && *(u16 *)((u8 *)s0 + 8) == 4;
    as_key(0x44, 0);                    /* Return */
    ok("fields: a string gadget", good && wt_is(w, 0x40, (u32)a) && wt_code == 0 && wt_pix(s, 81, 61) == 0 && !(*(u16 *)(a + 12) & 0x80), (u32)cur, wt_cls);
    while (wt_msg(w, 10)) ;
    as_click(85, 82);
    wt_msg(w, 40);
    as_key(0x07, 0);                    /* 7 */
    as_wait(30);
    wt_msg(w, 0);
    as_key(0x32, 0);                    /* x: no digit */
    as_wait(30);
    wt_msg(w, 0);
    as_key(0x42, 0);                    /* Tab: on to the next one */
    good = wt_is(w, 0x40, (u32)b) && wt_code == 9 && wt_str(b1, "427") && s1[7] == 427 && *(u16 *)(a + 12) & 0x80;
    as_key(0x32, 0x80);                 /* Right Amiga+X: empty */
    as_wait(30);
    good = good && !wt_msg(w, 3) && !b0[0];
    as_key(0x10, 0x80);                 /* and Right Amiga+Q: as it was */
    as_wait(30);
    good = good && !wt_msg(w, 3) && wt_str(b0, "Hello");
    ok("fields: a number, Tab, Right Amiga+X and Q", good, s1[7], wt_cls);
    as_click(60, 120);                  /* beside: it ends without a word */
    good = wt_is(w, 8, 0) && wt_code == 0x68 && !(*(u16 *)(a + 12) & 0x80) && wt_is(w, 8, 0);
    good = good && C(Int, -462, _r[A0] = (u32)b, _r[A1] = (u32)w, _r[A2] = 0) && !C(Int, -462, _r[A0] = (u32)z, _r[A1] = (u32)w, _r[A2] = 0) &&
           !C(Int, -462, _r[A0] = (u32)p, _r[A1] = (u32)w, _r[A2] = 0) && *(u16 *)(b + 12) & 0x80;
    v = wt_open(s, 200, 150, 60, 30, 0x400, 0x1800, 0, 0);
    as_click(215, 165);                 /* another window's turn */
    as_wait(40);
    wt_msg(w, 0);
    ok("fields: ActivateGadget, and its window's turn over", good && v && !(*(u16 *)(b + 12) & 0x80), *(u16 *)(b + 12), *(u16 *)(a + 12));
    C(Int, -72, _r[A0] = (u32)v);
    while (wt_msg(w, 10)) ;

    good = wt_pix(s, 124, 64) == 1 && wt_pix(s, 137, 64) == 1 && wt_pix(s, 138, 64) == 0 && *(s16 *)((u8 *)kn[0] + 4) == 14;
    wt_hold(126, 64, 210, 64);
    good = good && wt_is(w, 0x20, (u32)p) && p0[0] & 0x100;
    good = good && wt_is(w, 0x10, (u32)p) && p0[1] == 0xFFFF;
    good = good && wt_is(w, 0x40, (u32)p) && !(p0[0] & 0x100) && wt_pix(s, 126, 64) == 0 && wt_pix(s, 170, 64) == 1;
    ok("fields: a knob dragged", good, p0[1], wt_cls);
    while (wt_msg(w, 10)) ;
    as_click(125, 115);                 /* below the knob: a page down */
    good = wt_is(w, 0x40, (u32)q) && p1[2] && p1[2] == p1[8];
    as_click(125, 82);                  /* above it: back */
    ok("fields: a page", good && wt_is(w, 0x40, (u32)q) && p1[2] == 0, p1[2], p1[8]);
    C(Int, -468, _r[A0] = (u32)p, _r[A1] = (u32)w, _r[A2] = 0, _r[D0] = 3, _r[D1] = 0, _r[D2] = 0, _r[D3] = 0x8000, _r[D4] = 0xFFFF, _r[D5] = 1);
    good = p0[1] == 0 && p0[3] == 0x8000 && wt_pix(s, 124, 64) == 1 && wt_pix(s, 148, 64) == 1 && wt_pix(s, 170, 64) == 0;
    C(Int, -156, _r[A0] = (u32)p, _r[A1] = (u32)w, _r[A2] = 0, _r[D0] = 3, _r[D1] = 0xFFFF, _r[D2] = 0, _r[D3] = 0x8000, _r[D4] = 0xFFFF);
    ok("fields: NewModifyProp, ModifyProp", good && wt_pix(s, 124, 64) == 0 && wt_pix(s, 170, 64) == 1, p0[1], p0[3]);
    C(Int, -72, _r[A0] = (u32)w);
    u32 m1 = C(Sys, -216, _r[D1] = 0), now = as_sum((u8 *)s);
    w = wt_open(s, 20, 30, 200, 100, 0x478, 0x100E, "Again", a);
    C(Int, -72, _r[A0] = (u32)w);
    u32 m2 = C(Sys, -216, _r[D1] = 0);
    ok("fields: the picture and the memory as before", now == was && m1 == m2 && m0 > m1 && m0 - m1 < 120000, m1, m2);
    wt_end(s);
    pr("gcalls: fields end\n", 0, 0, 0);
}

/* "requests": requesters of the program's own, a window moved and sized, GetScreenDrawInfo; dos' variables and StrToLong */
static int rq_quiet(u8 *w, int x, int y) { as_click(x, y); return !wt_msg(w, 45); }
static void check_requests(void)
{
    u32 s = wt_begin(), was = as_sum((u8 *)s), m0 = 0;
    static u32 r1[28], r2[28], lp[2];
    static s16 xy[] = { 1, 1, 98, 1, 98, 48, 1, 48, 1, 1 };
    static u8 bd[16], it[20];
    char buf[32];
    u8 *w = 0, *v;
    for (int round = 0; round < 2; round++) {           /* (the second only for the memory) */
        u8 *a = wt_g(0, -1, 20, 30, 40, 12, 0, 1, 1), *c = wt_g(1, 2, 10, 10, 30, 12, 0, 3, 0x1001), *e = wt_g(2, -1, 60, 30, 30, 12, 0, 5, 0x1001);
        if (round)
            m0 = C(Sys, -216, _r[D1] = 0);
        w = wt_open(s, 20, 30, 200, 100, 0x20016EE, 0x100F, "Requests", a);
        if (!w)
            return;
        u32 rp = *(u32 *)(w + 50), sum = as_sum((u8 *)s);
        bd[4] = 1, bd[7] = 5, *(u32 *)(bd + 8) = (u32)xy, it[0] = 3, *(s16 *)(it + 4) = 12, *(s16 *)(it + 6) = 34, *(u32 *)(it + 12) = (u32)"Well?";
        C(Int, -138, _r[A0] = (u32)r1);                 /* InitRequester */
        C(Int, -138, _r[A0] = (u32)r2);
        s16 *q = (s16 *)r1;
        q[2] = 50, q[3] = 20, q[4] = 100, q[5] = 50, r1[4] = (u32)c, r1[5] = (u32)bd, r1[6] = (u32)it, ((u8 *)r1)[30] = 2;
        u32 yes = C(Int, -240, _r[A0] = (u32)r1, _r[A1] = (u32)w);              /* Request */
        int good = (u16)yes == 1 && wt_is(w, 0x80, 0) && *(u32 *)(w + 36) == (u32)r1 && q[14] & 0x2000 && r1[8] && r1[18] == (u32)w && *(u32 *)(w + 24) & 0x4000;
        int px = wt_pix(s, 70, 50), ln = wt_pix(s, 71, 51), n3 = 0;
        for (int y = 84; y < 92; y++)
            for (int x = 82; x < 122; x++)
                n3 += wt_pix(s, x, y) == 3;
        if (round) {
            C(Int, -120, _r[A0] = (u32)r1, _r[A1] = (u32)w);
            C(Int, -72, _r[A0] = (u32)w);
            break;
        }
        ok("requests: shown, REQSET", good && px == 2 && ln == 1 && n3 > 20, yes, (u32)n3);
        good = rq_quiet(w, 50, 65) && rq_quiet(w, 130, 95);
        as_click(28, 35);               /* but for its close gadget, as on AmigaOS */
        good = good && wt_is(w, 0x200, 0);
        as_key(0x20, 0);
        ok("requests: its window holds still", good && !wt_msg(w, 40), wt_cls, wt_ia);
        as_click(90, 65);
        ok("requests: its gadget", wt_is(w, 0x20, (u32)c) && wt_is(w, 0x40, (u32)c) && !wt_msg(w, 3), wt_cls, wt_ia);
        as_click(140, 85);
        good = wt_is(w, 0x40, (u32)e) && wt_is(w, 0x1000, 0) && !*(u32 *)(w + 36) && !(q[14] & 0x2000) && !(*(u32 *)(w + 24) & 0x4000);
        ok("requests: GACT_ENDGADGET ends it, what it lay on whole again", good && as_sum((u8 *)s) == sum, wt_cls, as_sum((u8 *)s));
        as_click(50, 65);
        ok("requests: the window's gadget again", wt_is(w, 0x40, (u32)a), wt_cls, wt_ia);

        q[14] = 4;                      /* NOISYREQ, and a second one over it */
        ((s16 *)r2)[2] = 60, ((s16 *)r2)[3] = 30, ((s16 *)r2)[4] = 30, ((s16 *)r2)[5] = 20, ((u8 *)r2)[30] = 3;
        C(Int, -240, _r[A0] = (u32)r1, _r[A1] = (u32)w);
        C(Int, -240, _r[A0] = (u32)r2, _r[A1] = (u32)w);
        good = wt_is(w, 0x80, 0) && wt_is(w, 0x80, 0) && r2[0] == (u32)r1 && wt_pix(s, 85, 65) == 3 && rq_quiet(w, 85, 65);
        C(Int, -120, _r[A0] = (u32)r2, _r[A1] = (u32)w);        /* EndRequest */
        good = good && wt_is(w, 0x1000, 0) && *(u32 *)(w + 36) == (u32)r1;
        as_click(130, 95);
        good = good && wt_is(w, 8, 0) && wt_code == 0x68 && wt_is(w, 8, 0);
        as_key(0x20, 0);
        good = good && wt_is(w, 0x400, 0);
        while (wt_msg(w, 10)) ;
        C(Int, -120, _r[A0] = (u32)r1, _r[A1] = (u32)w);
        ok("requests: two of them, NOISYREQ", good && wt_is(w, 0x1000, 0) && as_sum((u8 *)s) == sum, wt_cls, as_sum((u8 *)s));
        C(Int, -138, _r[A0] = (u32)r2);
        yes = C(Int, -240, _r[A0] = (u32)r2, _r[A1] = (u32)w);
        good = (u16)yes && wt_is(w, 0x80, 0) && as_sum((u8 *)s) == sum && rq_quiet(w, 50, 65);
        C(Int, -120, _r[A0] = (u32)r2, _r[A1] = (u32)w);
        as_click(50, 65);
        ok("requests: an empty one", good && wt_is(w, 0x1000, 0) && wt_is(w, 0x40, (u32)a), yes, wt_cls);

        ((u8 *)rp)[25] = 3;
        C(Gfx, -306, _r[A1] = rp, _r[D0] = 150, _r[D1] = 70, _r[D2] = 155, _r[D3] = 72);
        C(Int, -168, _r[A0] = (u32)w, _r[D0] = 30, _r[D1] = 20);                /* MoveWindow */
        good = wt_is(w, 0x2000000, 0) && !wt_msg(w, 3) && *(s16 *)(w + 4) == 50 && *(s16 *)(w + 6) == 50 && wt_pix(s, 50, 50) == 2 && wt_pix(s, 200, 120) == 3;
        as_click(80, 85);
        good = good && wt_is(w, 0x40, (u32)a) && *(s16 *)(w + 14) == 30;
        wt_hold(140, 55, 130, 40);      /* by the drag bar; further than it can go: as far as it can */
        good = good && wt_is(w, 0x2000000, 0) && *(s16 *)(w + 4) == 40 && *(s16 *)(w + 6) == 35 && wt_pix(s, 190, 105) == 3;
        C(Int, -168, _r[A0] = (u32)w, _r[D0] = 900, _r[D1] = (u32)-900);
        ok("requests: MoveWindow, the drag bar", good && wt_is(w, 0x2000000, 0) && *(s16 *)(w + 4) == 120 && *(s16 *)(w + 6) == 0 && wt_pix(s, 270, 70) == 3, (u32)*(s16 *)(w + 4), (u32)*(s16 *)(w + 6));
        yes = C(Int, -318, _r[A0] = (u32)w, _r[D0] = 120, _r[D1] = 60, _r[D2] = 260, _r[D3] = 20);      /* WindowLimits: the last one leaves it out */
        good = !yes && *(u16 *)(w + 16) == 120 && *(u16 *)(w + 18) == 60 && *(u16 *)(w + 20) == 260 && *(u16 *)(w + 22) == 100;
        C(Int, -288, _r[A0] = (u32)w, _r[D0] = (u32)-150, _r[D1] = (u32)-20);   /* SizeWindow: no smaller than 120 */
        good = good && wt_is(w, 2, 0) && *(u16 *)(w + 8) == 120 && *(u16 *)(w + 10) == 80 && wt_is(w, 0x2000000, 0) && !wt_msg(w, 3) && wt_pix(s, 239, 79) == 1;
        wt_hold(235, 76, 255, 86);      /* by its gadget */
        good = good && wt_is(w, 2, 0) && *(u16 *)(w + 8) == 140 && *(u16 *)(w + 10) == 90 && wt_is(w, 0x2000000, 0) && wt_is(w, 4, 0) && wt_pix(s, 259, 89) == 1;
        ok("requests: WindowLimits, SizeWindow, the size gadget", good && wt_pix(s, 145, 35) == 0, (u32)*(u16 *)(w + 8), wt_cls);
        v = wt_open(s, 200, 50, 60, 60, 0x8, 0x1000, "Over", 0);
        C(Int, -168, _r[A0] = (u32)w, _r[D0] = (u32)-30, _r[D1] = 0);
        good = v && !wt_msg(w, 3) && *(s16 *)(w + 4) == 120;
        C(Int, -72, _r[A0] = (u32)v);
        C(Int, -486, _r[A0] = (u32)w, _r[D0] = 10, _r[D1] = 15, _r[D2] = 130, _r[D3] = 70);     /* ChangeWindowBox */
        ok("requests: not with another over it; ChangeWindowBox", good && wt_is(w, 2, 0) && *(s16 *)(w + 4) == 10 && *(u16 *)(w + 8) == 130 && wt_pix(s, 139, 84) == 1, (u32)*(s16 *)(w + 4), wt_cls);
        while (wt_msg(w, 10)) ;
        C(Int, -72, _r[A0] = (u32)w);
        as_wait(2);
        ok("requests: the picture whole again", as_sum((u8 *)s) == was, as_sum((u8 *)s), was);

        const u8 *d = (const u8 *)C(Int, -690, _r[A0] = s);     /* GetScreenDrawInfo */
        const u16 *pn = d ? *(const u16 *const *)(d + 4) : 0;
        u32 pw = C(Sys, -198, _r[D0] = 16, _r[D1] = 1);
        good = d && *(const u16 *)d >= 1 && *(const u16 *)(d + 2) >= 9 && pn[*(const u16 *)(d + 2)] == 0xFFFF && pn[2] == 1 && pn[3] == 2 && *(const u32 *)(d + 8) && *(const u16 *)(d + 12) == 2;
        C(Sys, -210, _r[A1] = pw, _r[D0] = 16);
        C(Int, -696, _r[A0] = s, _r[A1] = (u32)d);
        ok("requests: GetScreenDrawInfo", good, (u32)d, d ? *(const u16 *)(d + 2) : 0);
    }
    ok("requests: the memory as before", m0 == C(Sys, -216, _r[D1] = 0), m0, C(Sys, -216, _r[D1] = 0));

    u32 yes = C(Dos, -900, _r[D1] = (u32)"zvar", _r[D2] = (u32)"one two", _r[D3] = (u32)-1, _r[D4] = 0);        /* SetVar, a local one */
    const u8 *lv = (const u8 *)C(Dos, -918, _r[D1] = (u32)"ZVAR", _r[D2] = 0);          /* FindVar */
    u32 n = C(Dos, -906, _r[D1] = (u32)"zvar", _r[D2] = (u32)buf, _r[D3] = 32, _r[D4] = 0), io = C(Dos, -132);
    int good = yes && lv && *(const u32 *)(lv + 20) == 7 && n == 7 && io == 7 && wt_str(buf, "one two");
    C(Dos, -900, _r[D1] = (u32)"zvar", _r[D2] = (u32)"longer than that", _r[D3] = 6, _r[D4] = 0);
    good = good && C(Dos, -906, _r[D1] = (u32)"zvar", _r[D2] = (u32)buf, _r[D3] = 4, _r[D4] = 0) == 3 && wt_str(buf, "lon") && C(Dos, -132) == 6;
    C(Dos, -900, _r[D1] = (u32)"zvar", _r[D2] = (u32)"env", _r[D3] = (u32)-1, _r[D4] = 0x100);      /* and a global one of the same name */
    good = good && C(Dos, -912, _r[D1] = (u32)"zvar", _r[D2] = 0) && !C(Dos, -918, _r[D1] = (u32)"zvar", _r[D2] = 0) &&
           C(Dos, -906, _r[D1] = (u32)"zvar", _r[D2] = (u32)buf, _r[D3] = 32, _r[D4] = 0) == 3 && wt_str(buf, "env");
    ok("requests: SetVar, FindVar, GetVar, DeleteVar", good, n, io);
    n = C(Dos, -816, _r[D1] = (u32)" -1234x", _r[D2] = (u32)lp);        /* StrToLong */
    u32 no = C(Dos, -816, _r[D1] = (u32)"x1", _r[D2] = (u32)(lp + 1));
    ok("requests: StrToLong, Cli", n == 6 && lp[0] == (u32)-1234 && no == (u32)-1 && !lp[1] && C(Dos, -492), n, lp[0]);
    wt_end(s);
    pr("gcalls: requests end\n", 0, 0, 0);
}

int gmain(void)
{
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));
    Dos = (void *)C(Sys, -552, _r[A1] = (u32)"dos.library");
    Int = (void *)C(Sys, -552, _r[A1] = (u32)"intuition.library");
    Gfx = (void *)C(Sys, -552, _r[A1] = (u32)"graphics.library");
    if (!Dos || !Int || !Gfx)
        return 20;
    const u8 *as = (const u8 *)C(Dos, -534);            /* GetArgStr: "over", "ask", "window", "fields", "requests", "draw", "patch", "view", "take" or nothing */
    if (as && as[0] == 'o') {
        check_onepic();
        check_over();
        check_lowkeys();
        pr("gcalls: end\n", 0, 0, 0);
        return 0;
    }
    if (as && as[0] == 'a') {
        if (as[3] == ' ')
            ask_me();
        else
            check_ask();
        return 0;
    }
    if (as && as[0] == 'w') {
        check_windows();
        return 0;
    }
    if (as && as[0] == 'r' && as[1] == 'e') {
        check_requests();
        return 0;
    }
    if (as && as[0] == 'f') {
        check_fields();
        return 0;
    }
    if (as && as[0] == 'd') {
        drawing = 1;
        const u16 *gb = (const u16 *)Gfx;       /* GfxBase's facts of the display, PAL (gfx_facts, blibs.c) */
        ok("display facts", gb[103] == 0x14 && gb[106] == 311 && gb[107] == 455 && gb[108] == 256 && gb[109] == 640 && gb[110] == 1226 &&
           gb[111] == 1299 && gb[116] == 16285 && gb[117] == 93, gb[106], gb[116]);
        static u8 af[64] __attribute__((aligned(4)));       /* a font of the program's own, on the list and off it */
        static struct { const char *n; u16 ys; u8 st, fl; } ta = { "zzadd.font", 8, 0, 0 };
        const u8 *def = *(const u8 *const *)(Gfx + 154);
        for (int i = 0; i < 52; i++)
            af[i] = def[i];
        *(const char **)(af + 10) = ta.n;
        C(Gfx, -480, _r[A1] = (u32)af);                     /* AddFont */
        u32 f1 = C(Gfx, -72, _r[A0] = (u32)&ta);            /* OpenFont */
        C(Gfx, -78, _r[A1] = f1);                           /* CloseFont */
        C(Gfx, -486, _r[A1] = (u32)af);                     /* RemFont */
        u32 f2 = C(Gfx, -72, _r[A0] = (u32)&ta);
        ok("own font", f1 == (u32)af && f2 != (u32)af, f1, f2);
        check_keeps();
        check_assign();
        check_mkdir();
        check_prefs();
        check_flags();
        check_readargs();
        check_sprites();
        check_pot();
        check_qblit();
        check_intserver();
        if (!drawing)
            check_cutcopy();
        check_gfx();
        check_layer();
        check_lines();
        check_image();
        check_interleaved();
        check_newscreen();
        check_itext();
        check_hook();
        check_d1();
        check_misc();
        check_screens();
        check_viewlists();
        check_window();
        u32 in = C(Dos, -54), wc = C(Dos, -204, _r[D1] = in, _r[D2] = 30000);
        ok("no key to wait for", !wc, in, wc);
        *(volatile u8 *)0xBFEA01 = 0;                       /* CIA-A's clock set back, as mod.not does (d29 9.7) */
        *(volatile u8 *)0xBFE901 = 0;
        *(volatile u8 *)0xBFE801 = 0;
        check_page();
        pr("gcalls: end\n", 0, 0, 0);
        return 0;
    }
    if (as && as[0] == 'g') {           /* "gadget": AddGList, which the whole machine lacks: ended, zine -w named (d29 16.32) */
        C(Int, -438);
        return 0;
    }
    if (as && as[0] == 'p') {           /* "patch": QBlit, which window mode lacks, patched; the old one ends the program */
        extern void vblank(void);
        void (*old)(void) = (void (*)(void))C(Sys, -420, _r[A1] = (u32)Gfx, _r[A0] = (u32)-276, _r[D0] = (u32)vblank);
        ok("patched call", old && !C(Gfx, -276), (u32)old, 0);
        old();
        pr("gcalls: end\n", 0, 0, 0);
        return 0;
    }
    if (as && as[0] == 'v') {           /* "view": LoadView of a View of its own ends it too (23.25, 23.27) */
        static u32 view[8];
        raw("view said\r\n");           /* shown: run with ZINE_GDEBUG (25.6) */
        C(Gfx, -222, _r[A1] = (u32)view);
        pr("gcalls: end\n", 0, 0, 0);
        return 0;
    }
    if (as && as[0] == 'n') {           /* "new": GfxNew: a ViewPortExtra is refused, a ViewExtra ends it (23.29) */
        raw("new said\n");              /* not shown: no ZINE_GDEBUG */
        ok("no ViewPortExtra", !C(Gfx, -660, _r[D0] = 2), 0, 0);
        C(Gfx, -660, _r[D0] = 1);
        pr("gcalls: end\n", 0, 0, 0);
        return 0;
    }
    if (as && as[0] == 'r') {           /* "ras": a View whose RasInfo was on a stack: read at MakeVPort only (d29 16.40) */
        static u8 vw[18], bm[40];
        static u8 vp[40] __attribute__((aligned(4)));
        u32 cm = C(Gfx, -570, _r[D0] = 2), pl = C(Sys, -198, _r[D0] = 40 * 200, _r[D1] = 0x10002);
        for (u32 j = 0; pl && j < 40 * 200; j += 4)
            *(u32 *)(pl + j) = 0xFFFFFFFF;
        C(Gfx, -390, _r[A0] = (u32)bm, _r[D0] = 1, _r[D1] = 320, _r[D2] = 200);
        *(u32 *)(bm + 8) = pl;
        C(Gfx, -630, _r[A0] = cm, _r[D0] = 1, _r[D1] = 0, _r[D2] = 15, _r[D3] = 0);     /* SetRGB4CM: pen 1 green */
        C(Gfx, -360, _r[A1] = (u32)vw);
        C(Gfx, -204, _r[A0] = (u32)vp);
        *(u32 *)vw = (u32)vp;
        *(u32 *)(vp + 4) = cm, *(u16 *)(vp + 24) = 320, *(u16 *)(vp + 26) = 200;
        u32 ri[3] = { 0, (u32)bm, 0 };
        *(u32 *)(vp + 36) = (u32)ri;
        C(Gfx, -216, _r[A0] = (u32)vw, _r[A1] = (u32)vp);
        *(volatile u32 *)&ri[1] = 0, *(volatile u32 *)&ri[2] = 0x00400040;      /* (what a returned routine's stack holds) */
        C(Gfx, -210, _r[A1] = (u32)vw);
        C(Gfx, -222, _r[A1] = (u32)vw);
        C(Dos, -198, _r[D1] = 3000);
        C(Gfx, -222, _r[A1] = 0);
        pr("gcalls: ras end\n", 0, 0, 0);
        return 0;
    }
    if (as && as[0] == 't') {           /* "take", "take blitter": its own interrupt handler, then waiting for it: ZINE ends it (23.19, 29.4) */
        if (as[4] == ' ')
            C(Gfx, -456);               /* OwnBlitter */
        else
            C(Sys, -120);
        *(volatile u32 *)0x6C = (u32)vblank;
        for (;;)
            ;
    }
    check_keeps();
    {
        static u32 kt[] = { 0x80000064u, 20, 0x80000065u, 30, 0x80000066u, 100, 0x80000067u, 50, 0 };
        u32 w = C(Int, -606, _r[A0] = 0, _r[A1] = (u32)kt);
        if (w)
            check_kept(w), C(Int, -72, _r[A0] = w);
        else
            ok("registers after a call", 0, 0, 0);
    }
    {   /* WA_PubScreenName goes before a NewWindow's Screen with junk in it (d57 29.30) */
        static u16 nw[24] = { 20, 30, 100, 50, 0xFFFF, [16] = 2, [19] = 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 2 };
        static u32 nt[] = { 0x80000078u, (u32)"Workbench", 0 };
        u32 w = C(Int, -606, _r[A0] = (u32)nw, _r[A1] = (u32)nt);
        ok("junk screen", w != 0, w, 0);
        if (w)
            C(Int, -72, _r[A0] = w);
    }
    check_assign();
    check_mkdir();
    check_prefs();
    check_flags();
    check_readargs();
    check_sprites();
    check_pot();
    check_dirname();
    check_intserver();
    if (!drawing)
        check_cutcopy();
    check_exec();
    check_dates();
    check_items();
    check_files();
    check_exall();
    check_notify();
    check_spin();
    check_wake();
    check_process();
    check_gfx();
    check_parts();
    check_layer();
    check_lines();
    check_borders();
    check_image();
    check_interleaved();
    check_itext();
    check_hook();
    check_d1();
    check_frame();
    check_closewb();
    check_old();
    check_oldprop();
    check_small();
    check_colours();
    check_newscreen();
    check_insert(), check_onepic(), check_through(), check_super(), check_old_look(), check_box(), check_bar();
    check_registers();
    check_traps();
    check_input();
    check_lowlevel();
    check_gameport();
    static u32 cw[2];
    u32 steps = chipw(cw);
    ok("chip writes", steps == 10 && cw[1] == 10, steps, cw[1]);
    /* every page of chip RAM read, as SysInfo's speed test does (what is not the program's own is a page of nothing);
     * chip RAM given to it after that is its own again */
    u32 bad = 0, sum = 0;
    for (u32 a = 0x1000; a < 0x200000; a += 0x1000)
        sum += *(volatile u32 *)a;
    u32 *cm = (u32 *)C(Sys, -198, _r[D0] = 100000, _r[D1] = 2);
    for (u32 i = 0; cm && i < 25000; i++)
        cm[i] = i * 0x10001;
    for (u32 i = 0; cm && i < 25000; i++)
        bad += cm[i] != i * 0x10001;
    if (cm)
        C(Sys, -210, _r[A1] = (u32)cm, _r[D0] = 100000);
    ok("chip reads", cm && !bad, bad, sum);
    /* a read that begins in the program's memory and ends behind it (ColorPicker copies more than its table has), and the
     * PAL or NTSC bit written in passing (ComTracker), the serial port's speed (D110Editor) */
    u32 eb = C(Sys, -198, _r[D0] = 200000, _r[D1] = 1), ev = 0;
    for (u32 k = 0, e = (eb + 200000 + 4095) & ~4095u; eb && k < 3; k++, e += 4096)
        ev += *(volatile u32 *)(e - 2) & 0;
    C(Sys, -210, _r[A1] = eb, _r[D0] = 200000);
    *(volatile u16 *)0xDFF1DC = 0x0020;
    *(volatile u16 *)0xDFF032 = 0x0072;
    *(volatile u16 *)0xDFF09E = 0x00FF;
    ok("reads past the end", eb && !ev, eb, ev);
    /* memory that may lie anywhere is fast RAM while there is some, not the room beside a chip block (23.36) */
    u32 cb = C(Sys, -198, _r[D0] = 1000, _r[D1] = 2), slow = 0, got = 0, *ls = 0, *lb;
    for (; got < 600 && (lb = (u32 *)C(Sys, -198, _r[D0] = 1000, _r[D1] = 1)); got++) {
        slow += !(C(Sys, -534, _r[A1] = (u32)lb) & 4);
        *lb = (u32)ls, ls = lb;
    }
    for (; ls; ls = lb)
        lb = (u32 *)*ls, C(Sys, -210, _r[A1] = (u32)ls, _r[D0] = 1000);
    C(Sys, -210, _r[A1] = cb, _r[D0] = 1000);
    u32 low = C(Sys, -198, _r[D0] = 1071, _r[D1] = 0x10201), la = low ? C(Sys, -534, _r[A1] = low) : 0;     /* MEMF_24BITDMA (ACDPlay) */
    ok("memory for DMA", low && low < 0x1000000 && (la & 0x202) == 0x202, low, la);
    C(Sys, -210, _r[A1] = low, _r[D0] = 1071);
    u32 chip = 0, fast = 0;             /* the machine's memory added up from the MemList (AmyInfo) */
    for (u32 *h = *(u32 **)((u8 *)Sys + 322); *h; h = (u32 *)*h)
        *(((u16 *)h) + 7) & 2 ? (chip += h[6] - h[5]) : (fast += h[6] - h[5]);
    u32 tc = C(Sys, -216, _r[D1] = 2 | 1 << 19), tf = C(Sys, -216, _r[D1] = 4 | 1 << 19);
    ok("MemList", chip + 4096 >= tc && (!tf || fast >= tf), chip, fast);
    ok("fast first", got == 600 && (!slow || !C(Sys, -216, _r[D1] = 4 | 1 << 19)), slow, got);
    ok("no Akiko", *(volatile u16 *)0xB80002 != 0xCAFE, *(volatile u16 *)0xB80002, 0);       /* (StoneBench's look, 23.35) */
    /* the only task, woken, is running: its own SetTaskPri must not list it as ready too (AIBB, 23.35) */
    u8 *me = (u8 *)C(Sys, -294, _r[A1] = 0);
    C(Dos, -198, _r[D1] = 2);
    u32 ts = me[15];
    C(Sys, -300, _r[A1] = (u32)me, _r[D0] = 5), C(Dos, -198, _r[D1] = 2), C(Dos, -198, _r[D1] = 2);
    C(Sys, -300, _r[A1] = (u32)me, _r[D0] = 0);
    ok("a woken task runs", ts == 2 && me[15] == 2, ts, me[15]);
    /* what old programs look for in a machine: an A3000's and A4000's chips (none there), the Kickstart's size (22.11);
     * under memory protection these reads ended the program */
    volatile u8 *rv = (volatile u8 *)0xDE0003;
    u8 r0 = *rv;
    *rv = r0 ^ 4;
    ok("no A3000 chips", *rv == r0 && (C(Sys, -648, _r[D0] = 0, _r[D1] = 0) & 1), *rv, r0);
    u32 rs = *(volatile u32 *)0xFFFFEC;
    (void)*(volatile u8 *)0xDE0003, (void)*(volatile u8 *)0xDE0043;
    u32 bc = C(Sys, -498, _r[A1] = (u32)"battclock.resource"), ds[3], t0 = 0;
    if (bc)
        C(Dos, -192, _r[D1] = (u32)ds), t0 = C((void *)bc, -12, _r[D0] = 0);
    ds[0] = ds[0] * 86400 + ds[1] * 60 + ds[2] / 50;
    ok("battclock", bc && t0 - ds[0] <= 2, t0, ds[0]);
    /* exec's lists hold them, once each, with their types (23.13): programs look there by name */
    u32 dl = (u32)Sys + 350, rl = (u32)Sys + 336;
    u32 td = C(Sys, -276, _r[A0] = dl, _r[A1] = (u32)"timer.device");
    ok("timer.device listed", td && *(u8 *)(td + 8) == 3 && !C(Sys, -276, _r[A0] = td, _r[A1] = (u32)"timer.device"), td, 0);
    td = C(Sys, -276, _r[A0] = dl, _r[A1] = (u32)"keyboard.device");
    ok("keyboard.device listed", td && *(u8 *)(td + 8) == 3 && *(u16 *)(td + 18) >= 116, td, 0);
    /* a game maker's runtime reads the keys held at 310 of the base and the ring at 116 (next read 112 + 4, written 114) */
    u32 kh = 1;
    if (td && *(u16 *)(td + 18) >= 326) {
        kh = ((*(u16 *)(td + 112) + 4) & 127) != *(u16 *)(td + 114);
        for (int i = 0; i < 16; i++)
            kh |= *(u8 *)(td + 310 + i);
    }
    ok("keyboard.device: no key in its base", !kh, td, kh);
    {
        u8 *wb = (u8 *)C(Int, -510, _r[A0] = 0);        /* LockPubScreen */
        const u8 *n = wb ? *(const u8 **)(wb + 26) : 0;
        ok("the Workbench's name", n && *(const u32 *)n == 0x576F726B && *(const u32 *)(n + 10) == 0x53637265, (u32)n, 0); /* Work...Scre */
        C(Int, -516, _r[A0] = 0, _r[A1] = (u32)wb);
    }
    /* (23.28) its keys read; a packer's flicker, BPLCON1, dropped; a 68040's FPU in AttnFlags as a 68881 too */
    {
        u8 *mp = (u8 *)C(Sys, -666), *io = (u8 *)C(Sys, -654, _r[A0] = (u32)mp, _r[D0] = 48), km[17];
        for (int i = 0; i < 17; i++)
            km[i] = 0x55;
        s32 od = (s32)C(Sys, -444, _r[A0] = (u32)"keyboard.device", _r[D0] = 0, _r[A1] = (u32)io, _r[D1] = 0);
        *(u16 *)(io + 28) = 10, *(u32 *)(io + 36) = 16, *(u32 *)(io + 40) = (u32)km;
        C(Sys, -456, _r[A1] = (u32)io);
        ok("keyboard.device read", !od && !io[31] && *(u32 *)(io + 32) == 16 && !km[0] && !km[15] && km[16] == 0x55, km[0], km[16]);
        *(u16 *)(io + 28) = 9, *(u32 *)(io + 36) = 22;
        C(Sys, -462, _r[A1] = (u32)io);
        u32 early = C(Sys, -468, _r[A1] = (u32)io);
        C(Sys, -480, _r[A1] = (u32)io);
        ok("keyboard.device aborted", !early && (signed char)C(Sys, -474, _r[A1] = (u32)io) == -2, early, io[31]);
        C(Sys, -450, _r[A1] = (u32)io);
        C(Sys, -660, _r[A0] = (u32)io);
        C(Sys, -672, _r[A0] = (u32)mp);
        *(volatile u16 *)0xDFF102 = 0;
        u32 af = *(u16 *)((u8 *)Sys + 296);
        ok("packer's flicker", !(af & 0x40) || (af & 0x30) == 0x30, af, 0);
    }
    ok("battclock listed", C(Sys, -276, _r[A0] = rl, _r[A1] = (u32)"battclock.resource") == bc && *(u8 *)(bc + 8) == 8, bc, 0);
    /* CIA-A's counter runs while the program has a vertical blank server: half a second of a busy loop at most 3 s */
    static u8 vs[22];
    vs[8] = 2, *(u32 *)(vs + 18) = (u32)vblank;
    C(Sys, -168, _r[D0] = 5, _r[A1] = (u32)vs);
    C(Dos, -192, _r[D1] = (u32)ds);
    u32 c0 = *(volatile u8 *)0xBFE801, n = 0, e[3];
    do
        n = (u8)(*(volatile u8 *)0xBFE801 - c0), C(Dos, -192, _r[D1] = (u32)e);
    while (n < 25 && (e[1] * 3000 + e[2]) - (ds[1] * 3000 + ds[2]) < 150);
    C(Sys, -174, _r[D0] = 5, _r[A1] = (u32)vs);
    ok("vblank counter", n >= 25, n, 0);
    /* dos's list walked from DosBase's RootNode, as programs older than LockDosList do: Zenix: is in it */
    u32 rn = *(u32 *)((u8 *)Dos + 34), di = rn ? *(u32 *)(rn + 24) << 2 : 0, vol = 0, k = 0;
    for (u32 d = di ? *(u32 *)(di + 4) << 2 : 0; d && k < 100; d = *(u32 *)d << 2, k++) {
        const u8 *bs = (const u8 *)(*(u32 *)(d + 40) << 2);
        vol |= *(u32 *)(d + 4) == 2 && bs[0] == 5 && bs[1] == 'Z' && bs[5] == 'x';
    }
    di = di ? *(u32 *)(di + 4) << 2 : 0;    /* a device first, with its startup message */
    ok("rootnode", vol && *(u32 *)(di + 4) == 0 && *(u32 *)(di + 28) > 2 && k > 3 && k < 100, k, vol);
    ok("machine looked at", rs == 0x80000 || rs == 0x40000 || rs == 0x100000, rs, 0);
    check_modes();
    check_palette();
    static char fb[32];
    static s32 fv[] = { 9600, -1234567, 999 };
    C(Sys, -522, _r[A0] = (u32)"%lD %lD %lD", _r[A1] = (u32)fv, _r[A2] = (u32)"\x16\xC0\x4E\x75", _r[A3] = (u32)fb);
    static const char want[] = "9,600 -1,234,567 999";
    u32 gbad = 0;
    for (int i = 0; i < (int)sizeof want; i++) gbad |= fb[i] != want[i];
    u8 nomsg[64];                       /* (a program answering what is not a message: left alone, d57 29.23) */
    int nmbad = 0;
    void *Gt = (void *)C(Sys, -552, _r[A1] = (u32)"gadtools.library", _r[D0] = 0);
    for (int i = 0; i < 64; i++)
        nomsg[i] = 0xEE;
    if (Gt)
        C(Gt, -78, _r[A1] = (u32)nomsg);
    for (int i = 0; i < 64; i++)
        nmbad += nomsg[i] != 0xEE;
    if (Gt)
        C(Sys, -414, _r[A1] = (u32)Gt);
    ok("GT_ReplyIMsg no message", Gt && !nmbad, nmbad, 0);
    Gt = (void *)C(Sys, -552, _r[A1] = (u32)"gadtools.library", _r[D0] = 0);
    if (Gt) {                           /* CreateGadget: the new gadget ends the list, whatever was behind previous (29.31) */
        static u32 nga[8];
        u32 gl = 0, sc = C(Int, -510, _r[A0] = 0), vi = C(Gt, -126, _r[A0] = sc, _r[A1] = 0), ctx = C(Gt, -114, _r[A0] = (u32)&gl);
        u8 *q = (u8 *)nga;
        *(u32 *)(q + 4) = 40 << 16 | 12, *(u32 *)(q + 8) = (u32)"x", *(u32 *)(q + 22) = vi;
        u32 g1 = C(Gt, -30, _r[D0] = 1, _r[A0] = ctx, _r[A1] = (u32)nga), g2 = C(Gt, -30, _r[D0] = 1, _r[A0] = ctx, _r[A1] = (u32)nga);
        ok("new gadget last", g1 && g2 && *(u32 *)ctx == g2 && !*(u32 *)g2, g1, g2);
        u32 sg = C(Gt, -30, _r[D0] = 12, _r[A0] = g2, _r[A1] = (u32)nga), ss = sg ? *(u32 *)(sg + 34) : 0, se = ss ? *(u32 *)(ss + 24) : 0;
        ok("string has pens", se && *(u32 *)(se + 4) == 0x01000100 && *(u16 *)(sg + 14) == 0x2001, se ? *(u32 *)(se + 4) : 0, sg);
        C(Gt, -36, _r[A0] = gl);
        C(Gt, -132, _r[A0] = vi);
        C(Int, -516, _r[A0] = 0, _r[A1] = sc);
        C(Sys, -414, _r[A1] = (u32)Gt);
    }
    ok("grouped numbers", !gbad, gbad, *(u32 *)fb);
    u32 kr = C(Sys, -498, _r[A1] = (u32)"keymap.resource"), kn = kr ? *(u32 *)(kr + 14) : 0;
    ok("keymap resource", kn && *(u32 *)kn && *(u32 *)*(u32 *)*(u32 *)kn == 0 && ((const u8 *)*(u32 *)(*(u32 *)kn + 10))[3] == '1' && *(u8 *)(*(u32 *)(kn + 10)) == 'u' &&
       ((const u8 *)*(u32 *)(kn + 14))[1] == 1, kr, kn);
    pr("gcalls: end\n", 0, 0, 0);
    return 0;
}
