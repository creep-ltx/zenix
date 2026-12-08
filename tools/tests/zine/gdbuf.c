/* SPDX-License-Identifier: GPL-2.0-only */
/* gdbuf (DESIGN D57, docs/d57-zine-guest.md 21.1): double buffering on a custom screen. Written in C with the NDK's
 * names and numbers (no NDK file used), built like gscreen. A 320 x 256 lores screen of 16 colours (SA_Quiet), two
 * ScreenBuffers (SB_SCREEN_BITMAP, SB_COPY_BITMAP), FRAMES frames: frame i has a band at the top (lines 0-7) and one
 * at the bottom (248-255) in pen 1 + i % 14 and a white box (24 x 24, lines 100-123) at x = 2i % 280, so a whole frame
 * has both bands in pen 1 + (x / 2) % 14; drawn top band first, bottom band last (a frame drawn on the glass shows two
 * pens). Default: the autodoc's way (AllocDBufInfo's fragment: the safe message before drawing, the disp message
 * before changing); `gdbuf tof`: ChangeScreenBuffer then WaitTOF, no messages (the pace); `gdbuf nodraw`: the same
 * without drawing. Its lines: "gdbuf: start", then "gdbuf: frames N ticks T" (fiftieths of a second by timer.device's
 * E-clock) and "gdbuf: end"; with the messages also "gdbuf: at N" at frames 200, 300, 400 and 500 (the test takes a
 * picture at each). A key or a click ends it early. */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef short s16;
typedef unsigned char u8;

u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos, *Int, *Gfx;

void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
#define P8(p, o)  (*(u8 *)((u8 *)(p) + (o)))
#define P16(p, o) (*(u16 *)((u8 *)(p) + (o)))
#define P32(p, o) (*(u32 *)((u8 *)(p) + (o)))
static void pr(const char *f, u32 a, u32 b, u32 c, u32 d)
{
    u32 v[4] = { a, b, c, d };
    C(Dos, -954, _r[D1] = (u32)f, _r[D2] = (u32)v);    /* VPrintf */
}
static void *lib(const char *n) { return (void *)C(Sys, -552, _r[A1] = (u32)n, _r[D0] = 39); }
#define TAG_DONE 0
#define SA(n) (0x80000020u + (n))
#define WA(n) (0x80000063u + (n))
#define FRAMES 750
static void SetAPen(u8 *rp, u32 p) { C(Gfx, -342, _r[A1] = (u32)rp, _r[D0] = p); }
static void RectFill(u8 *rp, s32 a, s32 b, s32 c, s32 d)
{
    C(Gfx, -306, _r[A1] = (u32)rp, _r[D0] = (u32)a, _r[D1] = (u32)b, _r[D2] = (u32)c, _r[D3] = (u32)d);
}
static void *Tim;                       /* timer.device's base: ReadEClock (-60) */
static u32 ticks(void)                  /* fiftieths of a second by the E-clock */
{
    u32 ev[2];
    u32 hz = C(Tim, -60, _r[A0] = (u32)ev);
    if (!hz)
        return 0;
    return ev[1] / (hz / 50);           /* (the low long: it wraps after about 100 minutes) */
}
static u32 eclo(void) { u32 ev[2]; C(Tim, -60, _r[A0] = (u32)ev); return ev[1]; }
static u8 rp[2][100];                   /* a RastPort for each buffer */
static void draw(int b, int i)
{
    u8 *r = rp[b];
    int x = (2 * i) % 280, ox = (2 * (i - 2) + 560) % 280, pen = 1 + (x / 2) % 14;
    SetAPen(r, (u32)pen);
    RectFill(r, 0, 0, 319, 7);          /* the top band first */
    SetAPen(r, 0);
    RectFill(r, ox, 100, ox + 23, 123); /* the box of two frames ago (this buffer's) gone */
    SetAPen(r, 15);
    RectFill(r, x, 100, x + 23, 123);
    SetAPen(r, (u32)pen);
    RectFill(r, 0, 248, 319, 255);      /* the bottom band last */
}
u32 gmain(void)
{
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));
    Dos = lib("dos.library");
    Int = lib("intuition.library");
    Gfx = lib("graphics.library");
    u32 args = C(Dos, -534, (void)0);   /* GetArgStr */
    int tof = args && *(const char *)args == 't', nodraw = args && *(const char *)args == 'n';
    int waitonly = args && *(const char *)args == 'w';
    nodraw |= waitonly;
    static u8 tio[40];                  /* a timerequest: OpenDevice("timer.device", UNIT_ECLOCK) for its base */
    C(Sys, -444, _r[A0] = (u32)"timer.device", _r[D0] = 4, _r[A1] = (u32)tio, _r[D1] = 0);
    Tim = (void *)P32(tio, 20);
    static u32 cols[1 + 3 * 16 + 1];
    cols[0] = 16 << 16;
    static const u32 rgb[16] = { 0x000000, 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFF00, 0xFF00FF, 0x00FFFF, 0x800000,
                                 0x008000, 0x000080, 0x808000, 0x800080, 0x008080, 0xFF8000, 0x8000FF, 0xFFFFFF };
    for (int k = 0; k < 16; k++)
        for (int c = 0; c < 3; c++)
            cols[1 + 3 * k + c] = (rgb[k] >> (16 - 8 * c) & 255) * 0x01010101u;
    u32 t[] = { SA(3), 320, SA(4), 256, SA(5), 4, SA(0x12), 0x00021000, SA(0x18), 1, SA(0x16), 0, SA(0x23), (u32)cols,
                TAG_DONE };
    u8 *sc = (u8 *)C(Int, -612, _r[A0] = 0, _r[A1] = (u32)t);
    if (!sc) {
        pr("gdbuf: screen refused\n", 0, 0, 0, 0);
        return 20;
    }
    u32 wt[] = { WA(0xD), (u32)sc, WA(0x26), 1, WA(0x25), 1, WA(0x27), 1, WA(7), 0x200000u | 0x8u, WA(0x22), 1,
                 TAG_DONE };   /* backdrop, borderless, activate, RMBTrap; VANILLAKEY, MOUSEBUTTONS */
    u8 *win = (u8 *)C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt);
    u32 *sb[2];
    sb[0] = (u32 *)C(Int, -768, _r[A0] = (u32)sc, _r[A1] = 0, _r[D0] = 1);  /* SB_SCREEN_BITMAP */
    sb[1] = (u32 *)C(Int, -768, _r[A0] = (u32)sc, _r[A1] = 0, _r[D0] = 2);  /* SB_COPY_BITMAP */
    u8 *ports[2] = { (u8 *)C(Sys, -666, (void)0), (u8 *)C(Sys, -666, (void)0) };   /* CreateMsgPort: safe, disp */
    if (!win || !sb[0] || !sb[1] || !ports[0] || !ports[1]) {
        pr("gdbuf: set-up failed %lx %lx %lx\n", (u32)win, (u32)sb[0], (u32)sb[1], 0);
        return 20;
    }
    for (int b = 0; b < 2; b++) {
        C(Gfx, -198, _r[A1] = (u32)rp[b]);              /* InitRastPort */
        P32(rp[b], 4) = sb[b][0];
        if (!tof && !nodraw) {
            u8 *dbi = (u8 *)sb[b][1];
            P32(dbi, 8 + 14) = (u32)ports[0];          /* dbi_SafeMessage.mn_ReplyPort */
            P32(dbi, 40 + 14) = (u32)ports[1];         /* dbi_DispMessage.mn_ReplyPort */
        }
    }
    if (args && *(const char *)args == 'b') {  /* `gdbuf bench`: a band's RectFill into the screen (chip RAM), into a
                                         * BitMap in fast RAM, and SetAPen alone, in us a call */
        static u8 fbm[40], frp[100];
        u8 *mem = (u8 *)C(Sys, -198, _r[D0] = 40 * 32 * 4, _r[D1] = 4 | 0x10000);   /* AllocMem FAST | CLEAR */
        C(Gfx, -390, _r[A0] = (u32)fbm, _r[D0] = 4, _r[D1] = 320, _r[D2] = 32);     /* InitBitMap */
        for (int k = 0; k < 4; k++)
            P32(fbm, 8 + 4 * k) = (u32)(mem + k * 40 * 32);
        C(Gfx, -198, _r[A1] = (u32)frp);
        P32(frp, 4) = (u32)fbm;
        u32 r[3];
        for (int k = 0; k < 3; k++) {
            u32 e0 = eclo();
            for (int n = 0; n < 50; n++) {
                u8 *q = k == 1 ? frp : rp[0];
                SetAPen(q, (u32)(1 + n % 14));
                if (k < 2)
                    RectFill(q, 0, 0, 319, 31);
            }
            r[k] = (eclo() - e0) * 1000 / 709 / 50;
        }
        pr("gdbuf: bench chip %ld fast %ld call %ld\n", r[0], mem ? r[1] : 0, r[2], 0);
    }
    pr("gdbuf: start %s\n", (u32)(waitonly ? "wait" : nodraw ? "nodraw" : tof ? "tof" : "messages"), 0, 0, 0);
    int safe = 1, change = 1, cur = 1, i = 0, stop = args && *(const char *)args == 'b';
    u32 dsum = 0;                       /* the drawing's E-clock ticks */
    u32 t0 = ticks();
    for (; i < FRAMES && !stop; i++) {
        if (!tof && !nodraw && !safe) {
            while (!C(Sys, -372, _r[A0] = (u32)ports[0]))
                C(Sys, -318, _r[D0] = 1u << P8(ports[0], 15));
            safe = 1;
        }
        if (!nodraw) {
            u32 e0 = eclo();
            draw(cur, i);
            dsum += eclo() - e0;
        }
        if (!tof && !nodraw && !change) {
            while (!C(Sys, -372, _r[A0] = (u32)ports[1]))
                C(Sys, -318, _r[D0] = 1u << P8(ports[1], 15));
            change = 1;
        }
        C(Gfx, -228, (void)0);          /* WaitBlit */
        while (!waitonly && !C(Int, -780, _r[A0] = (u32)sc, _r[A1] = (u32)sb[cur]))     /* ChangeScreenBuffer */
            C(Gfx, -270, (void)0);
        if (tof || nodraw)
            C(Gfx, -270, (void)0);      /* WaitTOF: the old buffer is off the glass from here */
        else
            safe = change = 0;
        cur ^= 1;
        if (!tof && !nodraw && i % 100 == 0 && i >= 200 && i <= 500)
            pr("gdbuf: at %ld\n", (u32)i, 0, 0, 0);    /* (the test's pictures: one now) */
        u8 *m;
        while ((m = (u8 *)C(Sys, -372, _r[A0] = P32(win, 86)))) {
            C(Sys, -378, _r[A1] = (u32)m);
            stop = 1;
        }
    }
    u32 t1 = ticks();
    pr("gdbuf: frames %ld ticks %ld drawing %ld us a frame\n", (u32)i, t1 - t0, i ? dsum / (u32)i * 1000 / 709 : 0, 0);
    if (!tof && !nodraw) {              /* the messages still out collected (the autodoc's clean-up) */
        if (!change)
            while (!C(Sys, -372, _r[A0] = (u32)ports[1]))
                C(Sys, -318, _r[D0] = 1u << P8(ports[1], 15));
        if (!safe)
            while (!C(Sys, -372, _r[A0] = (u32)ports[0]))
                C(Sys, -318, _r[D0] = 1u << P8(ports[0], 15));
    }
    C(Int, -774, _r[A0] = (u32)sc, _r[A1] = (u32)sb[1]);
    C(Int, -774, _r[A0] = (u32)sc, _r[A1] = (u32)sb[0]);
    C(Int, -72, _r[A0] = (u32)win);
    u32 ok = C(Int, -66, _r[A0] = (u32)sc);
    C(Sys, -672, _r[A0] = (u32)ports[0]);
    C(Sys, -672, _r[A0] = (u32)ports[1]);
    pr("gdbuf: end %ld\n", ok, 0, 0, 0);
    return 0;
}
