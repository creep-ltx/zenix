/* SPDX-License-Identifier: GPL-2.0-only */
/* gscreen (DESIGN D57, docs/d57-zine-guest.md 20.9): custom screens. Written in C with the NDK's names and numbers
 * (no NDK file used), built like gcon (ggadc.S's start and lcall, one code hunk). Its lines go to Output():
 *   screen A: 640 x 256 hires, 8 colours (SA_Colors32: 4 red, 5 green, 6 blue, 7 yellow), the new look's pens,
 *   public as GSCREEN (LockPubScreen by name), GetScreenData, GetScreenDrawInfo, GetVPModeID; window "one" (red
 *   inside, a menu Project: Hello, Quit) and window "two" (green inside) over it. Then each IDCMP message is said
 *   ("gscreen: button W CODE X Y", "key W C", "menu W CODE", "change W X Y", "active W", "size W W H") and keys on
 *   the active window act:
 *     p  colour 4 to blue (SetRGB32), GetRGB32 asks it back
 *     b  screen B: 320 x 256 lores, 32 colours (LoadRGB4 for 0-15, LoadRGB32 for 16-31), 32 stripes drawn on its own
 *        RastPort, window "three" on it
 *     a  ScreenToFront(A)      n  ScreenToFront(B)      w  WBenchToFront      r  an EasyRequest on window one
 *     c  CloseScreen(B) with "three" open (refused), then "three" closed and B closed
 *     q  (or window one's close gadget) everything closed: "gscreen: end"
 * `gscreen ham`: a HAM8 screen, 320 x 200, the control planes last: the left half the palette's colour 5 (green), the
 *   right half that green held with red full (yellow); until a key.
 * `gscreen desk`: a hires screen as large as the desktop's (GetScreenData), with window "one" only, 40 lines from its foot.
 * `gscreen quick`: screen A at 400 x 180 with window "one" only, until its close gadget (the fallback test,
 * ZINE_SCREEN=window). */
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
#define S16(p, o) (*(s16 *)((u8 *)(p) + (o)))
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
#define IDCMP_NEWSIZE 0x2u
#define IDCMP_MOUSEBUTTONS 0x8u
#define IDCMP_MENUPICK 0x100u
#define IDCMP_CLOSEWINDOW 0x200u
#define IDCMP_ACTIVEWINDOW 0x40000u
#define IDCMP_VANILLAKEY 0x200000u
#define IDCMP_CHANGEWINDOW 0x2000000u
#define WFLG_SIZEGADGET 0x1u
#define WFLG_DRAGBAR 0x2u
#define WFLG_DEPTHGADGET 0x4u
#define WFLG_CLOSEGADGET 0x8u
#define WFLG_ACTIVATE 0x1000u
#define SCREEN_SIZE 346

static u8 *A, *B, *w1, *w2, *w3;
static u16 pensA[] = { 0, 1, 1, 2, 1, 3, 1, 0, 2, 1, 2, 1, 0xFFFF };
static const u32 colsA[] = { 4 << 16 | 4, 0xFFFFFFFF, 0, 0, 0, 0xFFFFFFFF, 0, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0, 0 };

static void SetAPen(u8 *rp, u32 p) { C(Gfx, -342, _r[A1] = (u32)rp, _r[D0] = p); }
static void RectFill(u8 *rp, s32 a, s32 b, s32 c, s32 d)
{
    C(Gfx, -306, _r[A1] = (u32)rp, _r[D0] = (u32)a, _r[D1] = (u32)b, _r[D2] = (u32)c, _r[D3] = (u32)d);
}
static void Text(u8 *rp, s32 x, s32 y, const char *s)
{
    u32 n = 0;
    while (s[n]) n++;
    C(Gfx, -240, _r[A1] = (u32)rp, _r[D0] = (u32)x, _r[D1] = (u32)y);
    C(Gfx, -60, _r[A1] = (u32)rp, _r[A0] = (u32)s, _r[D0] = n);
}
static u8 *window(u8 *scr, s32 x, s32 y, s32 w, s32 h, const char *title, u32 pen)
{
    u32 t[] = { WA(1), (u32)x, WA(2), (u32)y, WA(3), (u32)w, WA(4), (u32)h, WA(0xB), (u32)title, WA(0xD), (u32)scr,
                WA(7), IDCMP_CLOSEWINDOW | IDCMP_MOUSEBUTTONS | IDCMP_VANILLAKEY | IDCMP_MENUPICK | IDCMP_CHANGEWINDOW |
                       IDCMP_NEWSIZE | IDCMP_ACTIVEWINDOW,
                WA(8), WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_CLOSEGADGET | WFLG_SIZEGADGET | WFLG_ACTIVATE,
                WA(0x0C), (u32)"gscreen's screen title", TAG_DONE };
    u8 *win = (u8 *)C(Int, -606, _r[A0] = 0, _r[A1] = (u32)t);
    if (!win)
        return 0;
    u8 *rp = (u8 *)P32(win, 50);
    int bl = P8(win, 54), bt = P8(win, 55);
    SetAPen(rp, pen);
    RectFill(rp, bl + 4, bt + 2, bl + 60, bt + 30);
    SetAPen(rp, 1);
    Text(rp, bl + 70, bt + 12, title);
    return win;
}
/* the menu: Project with Hello and Quit (Intuition's own structures) */
static u8 menu[30], it1[34], it2[34], tx1[20], tx2[20];
static void menus(u8 *win)
{
    P16(menu, 4) = 4, P16(menu, 8) = 80, P16(menu, 10) = 10, P16(menu, 12) = 1, P32(menu, 14) = (u32)"Project";
    P32(menu, 18) = (u32)it1;
    P32(it1, 0) = (u32)it2;
    P16(it1, 8) = 100, P16(it1, 10) = 10, P16(it1, 12) = 0x2 | 0x10 | 0x40, P32(it1, 18) = (u32)tx1;  /* ITEMTEXT ITEMENABLED HIGHCOMP */
    P16(it2, 6) = 10, P16(it2, 8) = 100, P16(it2, 10) = 10, P16(it2, 12) = 0x2 | 0x10 | 0x40 | 0x4, P32(it2, 18) = (u32)tx2;
    P8(it2, 26) = 'Q';                  /* COMMSEQ: Right Amiga+Q */
    P8(tx1, 0) = 1, P32(tx1, 12) = (u32)"Hello";
    P8(tx2, 0) = 1, P32(tx2, 12) = (u32)"Quit";
    C(Int, -264, _r[A0] = (u32)win, _r[A1] = (u32)menu);
}
static int wn(u8 *w) { return w == w1 ? 1 : w == w2 ? 2 : w == w3 ? 3 : 0; }
static void screen_b(void)
{
    u32 t[] = { SA(3), 320, SA(4), 256, SA(5), 5, SA(0x12), 0x00021000, SA(8), (u32)"gscreen B", SA(0x1A), (u32)pensA,
                TAG_DONE };
    B = (u8 *)C(Int, -612, _r[A0] = 0, _r[A1] = (u32)t);
    if (!B) {
        pr("gscreen: screen B refused\n", 0, 0, 0, 0);
        return;
    }
    static u16 c4[16];
    for (int i = 0; i < 16; i++)
        c4[i] = (u16)(i << 8 | (15 - i));       /* red up, blue down */
    C(Gfx, -192, _r[A0] = (u32)(B + 44), _r[A1] = (u32)c4, _r[D0] = 16);    /* LoadRGB4 */
    static u32 c32[1 + 48 + 1];
    c32[0] = 16 << 16 | 16;
    for (int i = 0; i < 16; i++)
        c32[1 + 3 * i] = 0, c32[2 + 3 * i] = (u32)(i * 17) * 0x01010101u, c32[3 + 3 * i] = 0;   /* green up */
    C(Gfx, -882, _r[A0] = (u32)(B + 44), _r[A1] = (u32)c32);              /* LoadRGB32 */
    u8 *rp = B + 84;                    /* its own RastPort: 32 stripes */
    for (int i = 0; i < 32; i++) {
        SetAPen(rp, (u32)i);
        RectFill(rp, i * 10, 20, i * 10 + 9, 250);
    }
    w3 = window(B, 40, 60, 140, 60, "three", 31);
    pr("gscreen: open B %ld\n", (u32)(w3 != 0), 0, 0, 0);
}
static u32 ham(void)
{
    static const u32 col[] = { 1 << 16 | 5, 0, 0xFFFFFFFF, 0, 0 };
    u32 t[] = { SA(3), 320, SA(4), 200, SA(5), 8, SA(0x12), 0x00021800, SA(8), (u32)"gscreen ham", SA(0x23), (u32)col, TAG_DONE };
    A = (u8 *)C(Int, -612, _r[A0] = 0, _r[A1] = (u32)t);
    if (!A) {
        pr("gscreen: ham refused\n", 0, 0, 0, 0);
        return 20;
    }
    u32 wt[] = { WA(1), 0, WA(2), 180, WA(3), 100, WA(4), 20, WA(0xD), (u32)A, WA(7), IDCMP_VANILLAKEY, WA(8), WFLG_ACTIVATE,
                 TAG_DONE };
    w1 = (u8 *)C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt);
    u8 *bm = A + 184;
    for (int k = 0; k < 8; k++)         /* 5: planes 0 and 2; 10 111111 (red, full): planes 0-5 and 7 */
        for (int y = 20; y < 170; y++)
            for (int x = 0; x < 40; x++)
                *(u8 *)(P32(bm, 8 + 4 * k) + (u32)y * P16(bm, 0) + (u32)x) = (x < 20 ? 0x05 : 0xBF) >> k & 1 ? 0xFF : 0;
    pr("gscreen: ham %ld\n", (u32)(w1 != 0), 0, 0, 0);
    if (w1)
        C(Sys, -318, _r[D0] = 1u << P8(P32(w1, 86), 15));
    return 0;
}
static void closeall(void)
{
    if (w3) C(Int, -72, _r[A0] = (u32)w3);
    if (w2) C(Int, -72, _r[A0] = (u32)w2);
    if (w1) {
        if (P32(w1, 28))
            C(Int, -54, _r[A0] = (u32)w1);
        C(Int, -72, _r[A0] = (u32)w1);
    }
    if (B) C(Int, -66, _r[A0] = (u32)B);
    if (A) C(Int, -66, _r[A0] = (u32)A);
}

u32 gmain(void)
{
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));
    Dos = lib("dos.library");
    Int = lib("intuition.library");
    Gfx = lib("graphics.library");
    u32 args = C(Dos, -534, (void)0);   /* GetArgStr */
    int desk = args && *(const char *)args == 'd', quick = desk || (args && *(const char *)args == 'q');
    if (args && *(const char *)args == 'h') {
        u32 r = ham();
        closeall();
        pr("gscreen: end\n", 0, 0, 0, 0);
        return r;
    }
    u32 t[] = { SA(3), 640, SA(4), (u32)-1, SA(5), 3, SA(0x12), 0x8000, SA(8), (u32)"gscreen A", SA(0x1A), (u32)pensA,
                SA(0x23), (u32)colsA, SA(0xF), (u32)"GSCREEN", TAG_DONE };
    if (quick)
        t[1] = 400, t[3] = 180;         /* (a desktop window smaller than the desktop) */
    static u8 wb[SCREEN_SIZE];
    if (desk && C(Int, -426, _r[A0] = (u32)wb, _r[D0] = SCREEN_SIZE, _r[D1] = 1, _r[A1] = 0))   /* GetScreenData, WBENCHSCREEN */
        t[1] = P16(wb, 12), t[3] = P16(wb, 14);
    A = (u8 *)C(Int, -612, _r[A0] = 0, _r[A1] = (u32)t);
    if (!A) {
        pr("gscreen: screen A refused\n", 0, 0, 0, 0);
        return 20;
    }
    C(Int, -552, _r[A0] = (u32)A, _r[D0] = 0);                 /* PubScreenStatus: public */
    u8 *p = (u8 *)C(Int, -510, _r[A0] = (u32)"GSCREEN");     /* LockPubScreen */
    pr("gscreen: pub %ld\n", (u32)(p == A), 0, 0, 0);
    if (p)
        C(Int, -516, _r[A0] = 0, _r[A1] = (u32)p);
    static u8 copy[SCREEN_SIZE];
    u32 ok = C(Int, -426, _r[A0] = (u32)copy, _r[D0] = SCREEN_SIZE, _r[D1] = 15, _r[A1] = (u32)A);  /* GetScreenData */
    u8 *dri = (u8 *)C(Int, -690, _r[A0] = (u32)A);
    u32 id = C(Gfx, -792, _r[A0] = (u32)(A + 44));
    pr("gscreen: data %ld %ld x %ld depth %ld\n", ok, P16(copy, 12), P16(copy, 14), dri ? P16(dri, 12) : 0);
    pr("gscreen: mode %lx pens %ld\n", id, dri ? P16(P32(dri, 4), 2 * 3) : 99, 0, 0);    /* SHINEPEN */
    if (dri)
        C(Int, -696, _r[A0] = (u32)A, _r[A1] = (u32)dri);
    w1 = window(A, 20, desk ? P16(copy, 14) - 160 : 20, 300, 120, "one", 4);
    if (w1)
        menus(w1);
    if (!quick)
        w2 = window(A, 200, 90, 300, 100, "two", 5);
    pr("gscreen: open A %ld %ld\n", (u32)(w1 != 0), (u32)(w2 != 0 || quick), 0, 0);
    for (int done = 0; !done;) {
        u32 mask = 0;
        u8 *ws[3] = { w1, w2, w3 };
        for (int i = 0; i < 3; i++)
            if (ws[i])
                mask |= 1u << P8(P32(ws[i], 86), 15);
        C(Sys, -318, _r[D0] = mask);    /* Wait */
        for (int i = 0; i < 3 && !done; i++) {
            u8 *m;
            while (!done && ws[i] && (m = (u8 *)C(Sys, -372, _r[A0] = P32(ws[i], 86)))) {
                u32 cls = P32(m, 20), code = P16(m, 24);
                s32 mx = S16(m, 32), my = S16(m, 34);
                u8 *w = (u8 *)P32(m, 44);
                C(Sys, -378, _r[A1] = (u32)m);
                int n = wn(w);
                if (cls == IDCMP_CLOSEWINDOW && n == 1)
                    done = 1;
                else if (cls == IDCMP_MOUSEBUTTONS)
                    pr("gscreen: button %ld %lx %ld %ld\n", (u32)n, code, (u32)mx, (u32)my);
                else if (cls == IDCMP_ACTIVEWINDOW)
                    pr("gscreen: active %ld\n", (u32)n, 0, 0, 0);
                else if (cls == IDCMP_CHANGEWINDOW)
                    pr("gscreen: change %ld %ld %ld\n", (u32)n, (u32)S16(w, 4), (u32)S16(w, 6), 0);
                else if (cls == IDCMP_NEWSIZE)
                    pr("gscreen: size %ld %ld %ld\n", (u32)n, P16(w, 8), P16(w, 10), 0);
                else if (cls == IDCMP_MENUPICK) {
                    pr("gscreen: menu %ld %lx\n", (u32)n, code, 0, 0);
                    if (code != 0xFFFF && (code >> 5 & 63) == 1)
                        done = 1;       /* Quit */
                } else if (cls == IDCMP_VANILLAKEY) {
                    pr("gscreen: key %ld %lc\n", (u32)n, code, 0, 0);
                    if (code == 'q')
                        done = 1;
                    else if (code == 'p') {
                        C(Gfx, -852, _r[A0] = (u32)(A + 44), _r[D0] = 4, _r[D1] = 0, _r[D2] = 0, _r[D3] = 0xFFFFFFFF);
                        u32 rgb[3];
                        C(Gfx, -900, _r[A0] = P32(A, 48), _r[D0] = 4, _r[D1] = 1, _r[A1] = (u32)rgb);  /* GetRGB32 */
                        u32 was[3], t[3];       /* (SetRGB4 with values over 15: 23.46) */
                        C(Gfx, -900, _r[A0] = P32(A, 48), _r[D0] = 7, _r[D1] = 1, _r[A1] = (u32)was);
                        C(Gfx, -288, _r[A0] = (u32)(A + 44), _r[D0] = 7, _r[D1] = 0x84, _r[D2] = 0x64, _r[D3] = 9);
                        C(Gfx, -900, _r[A0] = P32(A, 48), _r[D0] = 7, _r[D1] = 1, _r[A1] = (u32)t);
                        C(Gfx, -852, _r[A0] = (u32)(A + 44), _r[D0] = 7, _r[D1] = was[0], _r[D2] = was[1], _r[D3] = was[2]);
                        pr("gscreen: rgb4 %lx %lx %lx\n", t[0] >> 24, t[1] >> 24, t[2] >> 24, 0);
                        pr("gscreen: palette %lx %lx %lx\n", rgb[0] >> 24, rgb[1] >> 24, rgb[2] >> 24, 0);
                    } else if (code == 'b' && !B)
                        screen_b();
                    else if (code == 'a')
                        C(Int, -252, _r[A0] = (u32)A), pr("gscreen: front A\n", 0, 0, 0, 0);
                    else if (code == 'n' && B)
                        C(Int, -252, _r[A0] = (u32)B), pr("gscreen: front B\n", 0, 0, 0, 0);
                    else if (code == 'w')
                        C(Int, -342, (void)0), pr("gscreen: front desktop\n", 0, 0, 0, 0);
                    else if (code == 'r' && w1) {
                        u32 es[5] = { 20, 0, (u32)"gscreen", (u32)"A requester on screen A", (u32)"Yes|No" };
                        s32 r = (s32)C(Int, -588, _r[A0] = (u32)w1, _r[A1] = (u32)es, _r[A2] = 0, _r[A3] = 0);
                        pr("gscreen: req %ld\n", (u32)r, 0, 0, 0);
                    } else if (code == 'c' && B) {
                        u32 r1 = C(Int, -66, _r[A0] = (u32)B);
                        if (w3)
                            C(Int, -72, _r[A0] = (u32)w3), w3 = 0;
                        u32 r2 = C(Int, -66, _r[A0] = (u32)B);
                        if (r2)
                            B = 0;
                        pr("gscreen: closed B %ld %ld\n", r1, r2, 0, 0);
                    }
                }
                ws[0] = w1, ws[1] = w2, ws[2] = w3;
            }
        }
    }
    closeall();
    pr("gscreen: end\n", 0, 0, 0, 0);
    return 0;
}
