/* SPDX-License-Identifier: GPL-2.0-only */
/* gsmore (DESIGN D57, docs/d57-zine-guest.md 21.2-21.5): custom screens, part 2. Written in C with the NDK's names and
 * numbers (no NDK file used), built like gscreen. Its lines go to Output():
 *   screen C: 256 x 200 lores, 32 colours (pens 0 black, 1 white, 2 grey 888, 3 grey 444, 4 red, 5 green, 6 blue;
 *   17-19 the pointer's: yellow, magenta, cyan),
 *   public as GSMORE and the default public screen, SA_Font zfixed 9 (OpenDiskFont first: "gsmore: font 9"), its
 *   BarHeight ("gsmore: bar B"); window "w1" (BorderTop "gsmore: border T", a red box); ObtainPen(-1) twice, an
 *   exclusive ObtainPen of a pen taken, ReleasePen, ObtainPen(-1) again ("gsmore: pens 31 30 -1 31"), pen 31 white
 *   in a box drawn on the screen's own RastPort at 200,150; w1's own pointer (SetPointer: a 16 x 16 block of colour
 *   17). Then keys on the active window act:
 *     c  ClearPointer(w1)          p  SetPointer(w1) again
 *     f  an ASL file requester with ASLFR_PubScreenName "GSMORE" and no window (on C): "gsmore: file R"
 *     m  the screen mode requester over w1: "gsmore: mode ID W H D"
 *     e  an EasyRequest without a window (the default public screen: C): "gsmore: easy R"
 *     d  screen D: 480 x 256 lores, 8 colours, stripes of 16 pixels in pens 1-7 on its own RastPort, window "w2"
 *     x  D scrolled by RxOffset 100 (ScrollVPort)      a  ScreenToFront(C)      n  ScreenToFront(D)
 *     u  C's user Copper list: the background blue from line 100, green from 150; again: freed ("gsmore: copper N")
 *     b  C shows a BitMap of the program's own through its RasInfo; again: its own ("gsmore: bitmap N 1")
 *     s  hardware sprite 2 on C, yellow; moved down; freed
 *     v  a VSprite on C, cyan; taken off
 *     w  a desktop window "w0" (WA_PubScreenName "Workbench": the default public screen is C) with its own pointer
 *     q  (or w1's close gadget) everything closed: "gsmore: end" */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef short s16;
typedef unsigned char u8;

u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos, *Int, *Gfx, *Asl, *Dfont;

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
static void *lib(const char *n) { return (void *)C(Sys, -552, _r[A1] = (u32)n, _r[D0] = 0); }
#define TAG_DONE 0
#define SA(n) (0x80000020u + (n))
#define WA(n) (0x80000063u + (n))
#define ASL(n) (0x80080000u + (n))
static void SetAPen(u8 *rp, u32 p) { C(Gfx, -342, _r[A1] = (u32)rp, _r[D0] = p); }
static void RectFill(u8 *rp, s32 a, s32 b, s32 c, s32 d)
{
    C(Gfx, -306, _r[A1] = (u32)rp, _r[D0] = (u32)a, _r[D1] = (u32)b, _r[D2] = (u32)c, _r[D3] = (u32)d);
}
static u8 *Cs, *Ds, *w0, *w1, *w2;
static u16 pens[] = { 0, 1, 1, 2, 1, 3, 1, 0, 2, 1, 2, 1, 0xFFFF };
static u16 ptrdata[2 + 32 + 2];         /* SetPointer's data: two control words, 16 rows of two words, two end words */
static u8 *window(u8 *scr, s32 x, s32 y, s32 w, s32 h, const char *title, u32 pen)
{
    u32 t[] = { WA(1), (u32)x, WA(2), (u32)y, WA(3), (u32)w, WA(4), (u32)h, WA(0xB), (u32)title,
                scr ? WA(0xD) : WA(0x15), scr ? (u32)scr : (u32)"Workbench", WA(7), 0x200u | 0x8u | 0x200000u,   /* CLOSEWINDOW MOUSEBUTTONS VANILLAKEY */
                WA(8), 0x2u | 0x4u | 0x8u | 0x1000u, TAG_DONE };
    u8 *win = (u8 *)C(Int, -606, _r[A0] = 0, _r[A1] = (u32)t);
    if (!win)
        return 0;
    u8 *rp = (u8 *)P32(win, 50);
    int bl = P8(win, 54), bt = P8(win, 55);
    SetAPen(rp, pen);
    RectFill(rp, bl + 4, bt + 4, bl + 60, bt + 40);
    return win;
}
static void setptr(u8 *w) { C(Int, -270, _r[A0] = (u32)w, _r[A1] = (u32)ptrdata, _r[D0] = 16, _r[D1] = 16, _r[D2] = 0, _r[D3] = 0); }
static void screen_d(void)
{
    u32 t[] = { SA(3), 480, SA(4), 256, SA(5), 3, SA(0x12), 0x00021000, SA(8), (u32)"gsmore D", SA(0x1A), (u32)pens,
                SA(0x18), 1, TAG_DONE };
    Ds = (u8 *)C(Int, -612, _r[A0] = 0, _r[A1] = (u32)t);
    if (!Ds) {
        pr("gsmore: screen D refused\n", 0, 0, 0, 0);
        return;
    }
    static const u16 c4[8] = { 0x000, 0xF00, 0x0F0, 0x00F, 0xFF0, 0xF0F, 0x0FF, 0xFFF };
    C(Gfx, -192, _r[A0] = (u32)(Ds + 44), _r[A1] = (u32)c4, _r[D0] = 8);    /* LoadRGB4 */
    u8 *rp = Ds + 84;
    for (int i = 0; i < 30; i++) {      /* 16-pixel stripes: pen 1 + i % 7 */
        SetAPen(rp, (u32)(1 + i % 7));
        RectFill(rp, i * 16, 0, i * 16 + 15, 255);
    }
    w2 = window(Ds, 300, 150, 150, 80, "w2", 0);
    pr("gsmore: open D %ld\n", (u32)(w2 != 0), 0, 0, 0);
}

u32 gmain(void)
{
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));
    Dos = lib("dos.library");
    Int = lib("intuition.library");
    Gfx = lib("graphics.library");
    Asl = lib("asl.library");
    Dfont = lib("diskfont.library");
    static u8 ta[8];
    P32(ta, 0) = (u32)"zfixed.font", P16(ta, 4) = 9;
    u8 *font = Dfont ? (u8 *)C(Dfont, -30, _r[A0] = (u32)ta) : 0;        /* OpenDiskFont */
    pr("gsmore: font %ld\n", font ? P16(font, 20) : 0, 0, 0, 0);
    static u8 cg[8];                    /* a scalable font of every AmigaOS: topaz stands in for it */
    P32(cg, 0) = (u32)"CGTimes.font", P16(cg, 4) = 24;
    u8 *cf = Dfont ? (u8 *)C(Dfont, -30, _r[A0] = (u32)cg) : 0;
    pr("gsmore: scalable font %ld\n", cf ? P16(cf, 20) : 0, 0, 0, 0);
    if (cf)
        C(Gfx, -78, _r[A1] = (u32)cf);
    static u32 cols[1 + 3 * 32 + 1];
    cols[0] = 32 << 16;
    for (int k = 0; k < 32; k++)
        for (int c = 0; c < 3; c++)
            cols[1 + 3 * k + c] = (u32)(k * 8) * 0x01010101u;          /* a grey ramp, then: */
    static const u32 set[][4] = { { 0, 0, 0, 0 }, { 1, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu },
                                  { 2, 0x88888888u, 0x88888888u, 0x88888888u }, { 3, 0x44444444u, 0x44444444u, 0x44444444u },
                                  { 4, 0xFFFFFFFFu, 0, 0 }, { 5, 0, 0xFFFFFFFFu, 0 },
                                  { 6, 0, 0, 0xFFFFFFFFu }, { 17, 0xFFFFFFFFu, 0xFFFFFFFFu, 0 },
                                  { 18, 0xFFFFFFFFu, 0, 0xFFFFFFFFu }, { 19, 0, 0xFFFFFFFFu, 0xFFFFFFFFu } };
    for (u32 i = 0; i < sizeof set / sizeof set[0]; i++)
        for (int c = 0; c < 3; c++)
            cols[1 + 3 * set[i][0] + c] = set[i][1 + c];
    u32 t[] = { SA(3), 256, SA(4), 200, SA(5), 5, SA(0x12), 0x00021000, SA(8), (u32)"gsmore C", SA(0x1A), (u32)pens,
                SA(0x23), (u32)cols, SA(0xF), (u32)"GSMORE", SA(0x0B), (u32)ta, TAG_DONE };
    Cs = (u8 *)C(Int, -612, _r[A0] = 0, _r[A1] = (u32)t);
    if (!Cs) {
        pr("gsmore: screen C refused\n", 0, 0, 0, 0);
        return 20;
    }
    C(Int, -552, _r[A0] = (u32)Cs, _r[D0] = 0);                /* PubScreenStatus: public */
    C(Int, -540, _r[A0] = (u32)"GSMORE");                      /* SetDefaultPubScreen */
    pr("gsmore: bar %ld\n", P8(Cs, 30), 0, 0, 0);
    w1 = window(Cs, 10, 20, 180, 100, "w1", 4);
    pr("gsmore: border %ld\n", w1 ? P8(w1, 55) : 0, 0, 0, 0);
    pr("gsmore: window font %ld %ld\n", P32(P32(w1, 50), 52) == (u32)font, P32(w1, 128) == (u32)font, 0, 0);   /* (table 3-4) */
    u8 *cm = (u8 *)P32(Cs, 48);
    s32 p1 = (s32)C(Gfx, -954, _r[A0] = (u32)cm, _r[D0] = (u32)-1, _r[D1] = 0xFFFFFFFFu, _r[D2] = 0xFFFFFFFFu,
                    _r[D3] = 0xFFFFFFFFu, _r[D4] = 0);
    s32 p2 = (s32)C(Gfx, -954, _r[A0] = (u32)cm, _r[D0] = (u32)-1, _r[D1] = 0, _r[D2] = 0, _r[D3] = 0, _r[D4] = 0);
    s32 p3 = (s32)C(Gfx, -954, _r[A0] = (u32)cm, _r[D0] = (u32)p1, _r[D1] = 0, _r[D2] = 0, _r[D3] = 0, _r[D4] = 1);
    C(Gfx, -948, _r[A0] = (u32)cm, _r[D0] = (u32)p1);          /* ReleasePen */
    s32 p4 = (s32)C(Gfx, -954, _r[A0] = (u32)cm, _r[D0] = (u32)-1, _r[D1] = 0xFFFFFFFFu, _r[D2] = 0xFFFFFFFFu,
                    _r[D3] = 0xFFFFFFFFu, _r[D4] = 0);
    pr("gsmore: pens %ld %ld %ld %ld\n", (u32)p1, (u32)p2, (u32)p3, (u32)p4);
    u8 *rp = Cs + 84;
    SetAPen(rp, (u32)p4);
    RectFill(rp, 200, 150, 239, 189);
    for (int y = 0; y < 16; y++)
        ptrdata[2 + 2 * y] = 0xFFFF;    /* plane 0 only: colour 17 */
    if (w1)
        setptr(w1);
    pr("gsmore: open C %ld\n", (u32)(w1 != 0), 0, 0, 0);
    for (int done = 0; !done;) {
        u32 mask = 0;
        u8 *ws[3] = { w1, w2, w0 };
        for (int i = 0; i < 3; i++)
            if (ws[i])
                mask |= 1u << P8(P32(ws[i], 86), 15);
        C(Sys, -318, _r[D0] = mask);    /* Wait */
        for (int i = 0; i < 3 && !done; i++) {
            u8 *m;
            while (!done && ws[i] && (m = (u8 *)C(Sys, -372, _r[A0] = P32(ws[i], 86)))) {
                u32 cls = P32(m, 20), code = P16(m, 24);
                u8 *w = (u8 *)P32(m, 44);
                C(Sys, -378, _r[A1] = (u32)m);
                if (cls == 0x200 && w == w1)
                    done = 1;
                else if (cls == 0x8)
                    pr("gsmore: button %ld %lx\n", (u32)(w == w1 ? 1 : w == w2 ? 2 : 0), code, 0, 0);
                else if (cls == 0x200000) {
                    pr("gsmore: key %lc\n", code, 0, 0, 0);
                    if (code == 'q')
                        done = 1;
                    else if (code == 'c')
                        C(Int, -60, _r[A0] = (u32)w1), pr("gsmore: cleared\n", 0, 0, 0, 0);
                    else if (code == 'p')
                        setptr(w1), pr("gsmore: pointer\n", 0, 0, 0, 0);
                    else if (code == 'f' && Asl) {
                        u32 at[] = { ASL(41), (u32)"GSMORE", ASL(1), (u32)"gsmore file", TAG_DONE };
                        u8 *fr = (u8 *)C(Asl, -48, _r[D0] = 0, _r[A0] = (u32)at);
                        u32 r = fr ? C(Asl, -60, _r[A0] = (u32)fr, _r[A1] = 0) : 99;
                        if (fr)
                            C(Asl, -54, _r[A0] = (u32)fr);
                        pr("gsmore: file %ld\n", r, 0, 0, 0);
                    } else if (code == 'm' && Asl) {
                        u32 at[] = { ASL(2), (u32)w1, TAG_DONE };
                        u8 *sm = (u8 *)C(Asl, -48, _r[D0] = 2, _r[A0] = (u32)at);
                        u32 r = sm ? C(Asl, -60, _r[A0] = (u32)sm, _r[A1] = 0) : 0;
                        if (r)
                            pr("gsmore: mode %lx %ld %ld %ld\n", P32(sm, 0), P32(sm, 4), P32(sm, 8), P16(sm, 12));
                        else
                            pr("gsmore: mode cancelled\n", 0, 0, 0, 0);
                        if (sm)
                            C(Asl, -54, _r[A0] = (u32)sm);
                    } else if (code == 'e') {
                        u32 es[5] = { 20, 0, (u32)"gsmore", (u32)"On the default public screen", (u32)"Yes|No" };
                        s32 r = (s32)C(Int, -588, _r[A0] = 0, _r[A1] = (u32)es, _r[A2] = 0, _r[A3] = 0);
                        pr("gsmore: easy %ld\n", (u32)r, 0, 0, 0);
                    } else if (code == 'd' && !Ds)
                        screen_d();
                    else if (code == 'x' && Ds) {
                        u8 *ri = (u8 *)P32(Ds, 44 + 36);
                        *(s16 *)(ri + 8) = 100;
                        C(Gfx, -588, _r[A0] = (u32)(Ds + 44));         /* ScrollVPort */
                        pr("gsmore: scrolled\n", 0, 0, 0, 0);
                    } else if (code == 's') {   /* a hardware sprite: 16 x 20 of colour 21 at 220, 40; again: moved to 220, 80; then freed */
                        static u8 ss[12];
                        static u16 sd[2 + 40 + 2];
                        static int at;
                        s32 n = P16(ss, 10);
                        if (!at) {
                            for (int j = 0; j < 20; j++)
                                sd[2 + 2 * j] = 0xFFFF;
                            P32(ss, 0) = (u32)sd, P16(ss, 4) = 20;
                            n = (s32)C(Gfx, -408, _r[A0] = (u32)ss, _r[D0] = 2);
                            C(Gfx, -288, _r[A0] = (u32)(Cs + 44), _r[D0] = 21, _r[D1] = 15, _r[D2] = 15, _r[D3] = 0);
                        }
                        if (at < 2)
                            C(Gfx, -426, _r[A0] = (u32)(Cs + 44), _r[A1] = (u32)ss, _r[D0] = 220, _r[D1] = at ? 80 : 40);
                        else
                            C(Gfx, -414, _r[D0] = (u32)n);
                        at = (at + 1) % 3;
                        pr("gsmore: sprite %ld %ld\n", (u32)n, (u32)at, 0, 0);
                    } else if (code == 'v') {   /* a VSprite (23.24): 16 x 20, its own colour cyan, at 220, 120; again: taken off */
                        static u8 vs[60], hd[60], tl[60], gi[40], rp[100];
                        static u16 vd[40], vc[3] = { 0x0FF, 0, 0 };
                        static int in;
                        if (!in) {
                            for (int j = 0; j < 20; j++)
                                vd[2 * j] = 0xFFFF;
                            C(Gfx, -198, _r[A1] = (u32)rp);
                            P32(rp, 4) = P32(Cs, 84 + 4), P32(rp, 20) = (u32)gi;       /* the screen's BitMap, GelsInfo */
                            C(Gfx, -120, _r[A0] = (u32)hd, _r[A1] = (u32)tl, _r[A2] = (u32)gi);
                            P16(vs, 20) = 1, P16(vs, 22) = 120, P16(vs, 24) = 220, P16(vs, 26) = 20, P16(vs, 28) = 1, P16(vs, 30) = 2;
                            P32(vs, 36) = (u32)vd, P32(vs, 48) = (u32)vc;
                            C(Gfx, -102, _r[A0] = (u32)vs, _r[A1] = (u32)rp);
                        } else
                            C(Gfx, -138, _r[A0] = (u32)vs);
                        C(Gfx, -150, _r[A1] = (u32)rp);
                        C(Gfx, -114, _r[A1] = (u32)rp, _r[A0] = (u32)(Cs + 44));
                        in = !in;
                        pr("gsmore: vsprite %ld\n", (u32)in, 0, 0, 0);
                    } else if (code == 'u') {   /* its Copper list: COLOR00 blue from line 100, green from 150; again: none */
                        static u32 ucl[3];
                        u8 *vp = Cs + 44;
                        if (P32(vp, 20))
                            C(Gfx, -540, _r[A0] = (u32)vp);
                        else {
                            static const u16 l[][3] = { { 1, 100, 0 }, { 0, 0x180, 0x00F }, { 1, 150, 0 }, { 0, 0x180, 0x0F0 }, { 1, 10000, 255 } };
                            C(Gfx, -594, _r[A0] = (u32)ucl, _r[D0] = 3);
                            for (int j = 0; j < 5; j++) {
                                C(Gfx, l[j][0] ? -378 : -372, _r[A1] = (u32)ucl, _r[D0] = l[j][1], _r[D1] = l[j][2]);
                                C(Gfx, -366, _r[A1] = (u32)ucl);
                            }
                            P32(vp, 20) = (u32)ucl;
                        }
                        C(Int, -390);           /* RethinkDisplay */
                        pr("gsmore: copper %ld\n", P32(vp, 20) != 0, 0, 0, 0);
                    } else if (code == 'b') {   /* a BitMap of its own (2 planes, pen 2 from line 100) in the RasInfo, through a View of its own; again: C's */
                        static u8 view[18], bm[40];
                        static u32 own, pl;
                        u8 *vp = Cs + 44, *ri = (u8 *)P32(vp, 36);
                        u32 rb = P32(Cs, 84 + 4);
                        if (!pl) {
                            pl = C(Sys, -198, _r[D0] = 2 * 32 * 200, _r[D1] = 0x10002);
                            own = P32(ri, 4);
                            C(Gfx, -390, _r[A0] = (u32)bm, _r[D0] = 2, _r[D1] = 256, _r[D2] = 200);     /* InitBitMap */
                            P32(bm, 8) = pl, P32(bm, 12) = pl + 32 * 200;
                            for (u32 j = 32 * 100; pl && j < 32 * 200; j++)
                                P8(P32(bm, 12), j) = 0xFF;
                            C(Gfx, -360, _r[A1] = (u32)view);           /* InitView */
                            P32(view, 0) = (u32)vp;
                        }
                        P32(ri, 4) = P32(ri, 4) == own ? (u32)bm : own;
                        C(Gfx, -216, _r[A0] = (u32)view, _r[A1] = (u32)vp);     /* MakeVPort, MrgCop, LoadView */
                        C(Gfx, -210, _r[A1] = (u32)view);
                        C(Gfx, -222, _r[A1] = (u32)view);
                        pr("gsmore: bitmap %ld %ld\n", P32(ri, 4) == (u32)bm, P32(Cs, 84 + 4) == rb, 0, 0);
                    } else if (code == 'a')
                        C(Int, -252, _r[A0] = (u32)Cs), pr("gsmore: front C\n", 0, 0, 0, 0);
                    else if (code == 'n' && Ds)
                        C(Int, -252, _r[A0] = (u32)Ds), pr("gsmore: front D\n", 0, 0, 0, 0);
                    else if (code == 'w' && !w0) {
                        w0 = window(0, 300, 60, 200, 100, "w0", 2);
                        if (w0)
                            setptr(w0);
                        pr("gsmore: desk %ld\n", (u32)(w0 != 0), 0, 0, 0);
                    }
                }
                ws[0] = w1, ws[1] = w2, ws[2] = w0;
            }
        }
    }
    if (w0) C(Int, -72, _r[A0] = (u32)w0);
    if (w2) C(Int, -72, _r[A0] = (u32)w2);
    if (w1) C(Int, -72, _r[A0] = (u32)w1);
    C(Int, -540, _r[A0] = 0);
    if (Ds) C(Int, -66, _r[A0] = (u32)Ds);
    u32 ok = C(Int, -66, _r[A0] = (u32)Cs);
    if (font)
        C(Gfx, -78, _r[A1] = (u32)font);
    pr("gsmore: end %ld\n", ok, 0, 0, 0);
    return 0;
}
