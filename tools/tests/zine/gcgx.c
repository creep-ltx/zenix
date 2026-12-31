/* SPDX-License-Identifier: GPL-2.0-only */
/* gcgx (DESIGN D137, docs/d137-zine-rtg.md): a graphics card's screens and windows for the guest's programs, built like
 * gscreen. The names and numbers are the NDK's and CyberGraphX's documents' (no file of theirs used). For each format (8, 16 and
 * 32 bits) a 640 x 480 screen: graphics.library's drawing on it gives the same pens as the same drawing on a planar BitMap,
 * pixel by pixel; blits between it, a planar BitMap and the two other formats; true colours written and read back
 * (WritePixelArray, ReadPixelArray, WriteRGBPixel, FillPixelArray, ScalePixelArray, WriteLUTPixelArray); its address
 * (LockBitMapTagList); two windows over each other; a second ScreenBuffer; a friend BitMap that outlives it. Then a window on
 * the desktop. Each line "gcgx: FORMAT NAME ok" or "... BAD how-many"; "gcgx: shown FORMAT" with a block in the
 * format's own colour at 100,100 and a key waited for (tools/zine-card-test.sh looks at the glass); "gcgx: end BADS" */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef short s16;
typedef unsigned char u8;
u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos, *Int, *Gfx, *Cgx;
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
#define SA(n) (0x80000020u + (n))
#define WA(n) (0x80000063u + (n))
#define CY(n) (0x80000000u + (n))       /* CYBRMATTR_ */
static const char *const fname[4] = { "lut8", "rgb16", "argb32", "window" };
static const char *fm;
static u32 bads;
static void said(const char *what, u32 bad)
{
    if (bad)
        pr("gcgx: %s %s BAD %ld\n", (u32)fm, (u32)what, bad, 0), bads++;
    else
        pr("gcgx: %s %s ok\n", (u32)fm, (u32)what, 0, 0);
}
static void pen(u8 *rp, u32 p) { C(Gfx, -342, _r[A1] = (u32)rp, _r[D0] = p); }
static void bpen(u8 *rp, u32 p) { C(Gfx, -348, _r[A1] = (u32)rp, _r[D0] = p); }
static void mode(u8 *rp, u32 m) { C(Gfx, -354, _r[A1] = (u32)rp, _r[D0] = m); }
static void fill(u8 *rp, u32 a, u32 b, u32 c, u32 d) { C(Gfx, -306, _r[A1] = (u32)rp, _r[D0] = a, _r[D1] = b, _r[D2] = c, _r[D3] = d); }
static void move(u8 *rp, u32 x, u32 y) { C(Gfx, -240, _r[A1] = (u32)rp, _r[D0] = x, _r[D1] = y); }
static void draw(u8 *rp, u32 x, u32 y) { C(Gfx, -246, _r[A1] = (u32)rp, _r[D0] = x, _r[D1] = y); }
static void text(u8 *rp, u32 x, u32 y, const char *s) { u32 n = 0; while (s[n]) n++; move(rp, x, y); C(Gfx, -60, _r[A1] = (u32)rp, _r[A0] = (u32)s, _r[D0] = n); }
static u32 rdpen(u8 *rp, u32 x, u32 y) { return C(Gfx, -318, _r[A1] = (u32)rp, _r[D0] = x, _r[D1] = y); }
static u32 rgb(u8 *rp, u32 x, u32 y) { return C(Cgx, -108, _r[A1] = (u32)rp, _r[D0] = x, _r[D1] = y) & 0xFFFFFF; }
static void blit(u8 *s, u32 sx, u32 sy, u8 *rp, u32 dx, u32 dy, u32 w, u32 h, u32 mt)     /* BltBitMapRastPort */
{
    C(Gfx, -606, _r[A0] = (u32)s, _r[D0] = sx, _r[D1] = sy, _r[A1] = (u32)rp, _r[D2] = dx, _r[D3] = dy, _r[D4] = w, _r[D5] = h, _r[D6] = mt);
}
static u8 *bmap(u32 w, u32 h, u32 d, u32 fl, u8 *fr) { return (u8 *)C(Gfx, -918, _r[D0] = w, _r[D1] = h, _r[D2] = d, _r[D3] = fl, _r[A0] = (u32)fr); }
static void bfree(u8 *b) { C(Gfx, -924, _r[A0] = (u32)b); }
static void rport(u8 *rp, u8 *bm) { C(Gfx, -198, _r[A1] = (u32)rp); P32(rp, 4) = (u32)bm; }
#define W 200
#define H 120
static const u16 patt[4] = { 0xF0F0, 0x3333, 0x0F0F, 0xCCCC };
static const u32 pal16[16] = { 0x000000, 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFF00, 0xFF00FF, 0x00FFFF, 0x840000,
                               0x008200, 0x000084, 0x848200, 0x840084, 0x008284, 0xFF8200, 0x8400FF, 0xFFFFFF };
static void scene(u8 *rp, int xor)      /* what is drawn on both: pens 0 to 15 */
{
    C(Gfx, -234, _r[A1] = (u32)rp, _r[D0] = 9);         /* SetRast */
    pen(rp, 1), fill(rp, 3, 3, 60, 40);
    pen(rp, 2), fill(rp, 61, 5, 61, 90);
    pen(rp, 3), move(rp, 0, 0), draw(rp, 199, 119), draw(rp, 0, 119), draw(rp, 77, 2);
    P16(rp, 34) = 0xF3C1, pen(rp, 4), move(rp, 5, 100), draw(rp, 190, 60), P16(rp, 34) = 0xFFFF;     /* LinePtrn */
    pen(rp, 5), bpen(rp, 6), mode(rp, 1), text(rp, 70, 20, "Zenix: Jam2");
    pen(rp, 7), mode(rp, 0), text(rp, 73, 33, "Jam1 gjpq");
    pen(rp, 8), mode(rp, 5), text(rp, 71, 47, "Inversvid"), mode(rp, 0);
    P32(rp, 8) = (u32)patt, P8(rp, 29) = 2;             /* AreaPtrn, AreaPtSz */
    pen(rp, 10), bpen(rp, 11), mode(rp, 1), fill(rp, 101, 60, 170, 100);
    pen(rp, 12), mode(rp, 0), fill(rp, 120, 50, 150, 80);
    static const u16 multi[8 * 2] = { 0xFF00, 0xFF00, 0xF0F0, 0x0F0F, 0xCCCC, 0xCCCC, 0xAAAA, 0x5555 };      /* a pattern a plane (29.20) */
    P32(rp, 8) = (u32)multi, P8(rp, 29) = (u8)-1;
    pen(rp, 255), bpen(rp, 0), mode(rp, 1), fill(rp, 3, 80, 39, 98);
    P32(rp, 8) = 0, P8(rp, 29) = 0;
    pen(rp, 13), C(Gfx, -180, _r[A1] = (u32)rp, _r[D0] = 40, _r[D1] = 70, _r[D2] = 30, _r[D3] = 20);     /* DrawEllipse */
    pen(rp, 14);
    for (u32 i = 0; i < 40; i++)
        C(Gfx, -324, _r[A1] = (u32)rp, _r[D0] = i * 5, _r[D1] = 110 - i);      /* WritePixel */
    C(Gfx, -396, _r[A1] = (u32)rp, _r[D0] = 7, _r[D1] = (u32)-3, _r[D2] = 20, _r[D3] = 10, _r[D4] = 99, _r[D5] = 70);  /* ScrollRaster */
    C(Gfx, -552, _r[A0] = (u32)rp, _r[D0] = 60, _r[D1] = 10, _r[A1] = (u32)rp, _r[D2] = 133, _r[D3] = 13, _r[D4] = 50, _r[D5] = 30, _r[D6] = 0xC0);
    if (xor) {
        mode(rp, 2), fill(rp, 30, 30, 90, 90), text(rp, 100, 90, "flip"), mode(rp, 0);
        P8(rp, 24) = 0x05, pen(rp, 15), fill(rp, 150, 5, 195, 30), P8(rp, 24) = 0xFF;  /* a write mask */
    }
}
static u32 differ(u8 *a, u8 *b)         /* the pixels whose pens differ */
{
    u32 n = 0;
    for (u32 y = 0; y < H; y++)
        for (u32 x = 0; x < W; x++)
            n += rdpen(a, x, y) != rdpen(b, x, y);
    return n;
}
static u32 lossy(u32 c, int f) { return f == 1 ? c & 0xF8FCF8 : c; }
static u32 near(u32 a, u32 b, int f)    /* the same colour in the format's own steps */
{
    return (f == 0) || lossy(a, f) == lossy(b, f);
}
static u32 buf[64 * 64];
#define Y 20                            /* below a window's title */
static void colours(u8 *rp, int f)      /* the format */
{
    u32 bad = 0;
    for (u32 y = 0; y < 64; y++)
        for (u32 x = 0; x < 64; x++)
            buf[y * 64 + x] = x << 18 | y << 10 | (x ^ y) << 2;
    u32 n = C(Cgx, -126, _r[A0] = (u32)buf, _r[D2] = 256, _r[A1] = (u32)rp, _r[D3] = 10, _r[D4] = Y, _r[D5] = 64, _r[D6] = 64, _r[D7] = 2);
    for (u32 y = 0; y < 64; y += 3)
        for (u32 x = 0; x < 64; x++)
            bad += !near(rgb(rp, 10 + x, Y + y), buf[y * 64 + x], f);
    said("WritePixelArray", bad + (n != 4096));
    static u8 back[64 * 3 * 4];
    bad = C(Cgx, -120, _r[A0] = (u32)back, _r[D2] = 192, _r[A1] = (u32)rp, _r[D3] = 10, _r[D4] = Y + 10, _r[D5] = 64, _r[D6] = 4, _r[D7] = 0) != 256;
    for (u32 i = 0; f && i < 256; i++)  /* RECTFMT_RGB */
        bad += !near((u32)back[3 * i] << 16 | (u32)back[3 * i + 1] << 8 | back[3 * i + 2], buf[640 + i], f);
    said("ReadPixelArray", bad);
    C(Cgx, -114, _r[A1] = (u32)rp, _r[D0] = 100, _r[D1] = Y + 1, _r[D2] = 0x8040C0);
    C(Cgx, -150, _r[A1] = (u32)rp, _r[D0] = 110, _r[D1] = Y, _r[D2] = 20, _r[D3] = 9, _r[D4] = 0x204060);
    if (f)
        said("single, fill", !near(rgb(rp, 100, Y + 1), 0x8040C0, f) + !near(rgb(rp, 110, Y), 0x204060, f) + !near(rgb(rp, 129, Y + 8), 0x204060, f) +
                             near(rgb(rp, 130, Y + 8), 0x204060, f));
    C(Cgx, -90, _r[A0] = (u32)buf, _r[D0] = 64, _r[D1] = 64, _r[D2] = 256, _r[A1] = (u32)rp, _r[D3] = 10, _r[D4] = 100, _r[D5] = 128, _r[D6] = 128, _r[D7] = 2);
    bad = 0;
    for (u32 i = 0; f && i < 64; i++)
        bad += !near(rgb(rp, 10 + 2 * i, 100 + 2 * i), buf[65 * i], f);
    said("ScalePixelArray", bad);
    static u8 idx[64];
    for (u32 i = 0; i < 64; i++)
        idx[i] = (u8)(63 - i);
    C(Cgx, -198, _r[A0] = (u32)idx, _r[D2] = 64, _r[A1] = (u32)rp, _r[A2] = (u32)buf, _r[D3] = 200, _r[D4] = Y, _r[D5] = 64, _r[D6] = 1, _r[D7] = 0);
    bad = 0;
    for (u32 i = 0; f && i < 64; i++)
        bad += !near(rgb(rp, 200 + i, Y), buf[63 - i], f);
    said("WriteLUTPixelArray", bad);
}
static void locks(u8 *bm, u8 *rp, u32 ox, u32 oy, int f)
{
    u32 base = 0, bpr = 0, bpp = 0, pf = 99, w = 0;
    u32 t[] = { 0x84001001, (u32)&w, 0x84001004, (u32)&pf, 0x84001005, (u32)&bpp, 0x84001006, (u32)&bpr, 0x84001007, (u32)&base, 0 };
    u32 h = C(Cgx, -168, _r[A0] = (u32)bm, _r[A1] = (u32)t);
    if (!h || !base || bpp != 1u << f || pf != (f == 0 ? 0 : f == 1 ? 5 : 11)) {
        said("LockBitMap", 1000);
        if (h)
            C(Cgx, -174, _r[A0] = h);
        return;
    }
    u8 *p = (u8 *)base + (oy + 77) * bpr + (ox + 300) * bpp;
    if (f == 0) *p = 5;
    if (f == 1) *(u16 *)p = 0xF81F;
    if (f == 2) *(u32 *)p = 0xFF00FF;
    C(Cgx, -174, _r[A0] = h);
    said("LockBitMap", rgb(rp, 300, 77) != 0xFF00FF && rdpen(rp, 300, 77) != 5);
}
static u8 *window(u8 *sc, u32 x, u32 y, u32 w, u32 h)
{
    u32 t[] = { WA(1), x, WA(2), y, WA(3), w, WA(4), h, WA(0xD), (u32)sc, WA(8), 0x2 | 0x1000, WA(7), 0x200000 | 8, 0 };
    return (u8 *)C(Int, -606, _r[A0] = 0, _r[A1] = (u32)t);
}
static void delay(u32 n) { C(Dos, -198, _r[D1] = n); }
static void key(u8 *win)                /* a VANILLAKEY */
{
    for (;;) {
        u8 *port = (u8 *)P32(win, 86), *m;
        C(Sys, -384, _r[A0] = (u32)port);
        while ((m = (u8 *)C(Sys, -372, _r[A0] = (u32)port))) {
            u32 cl = P32(m, 20);
            C(Sys, -378, _r[A1] = (u32)m);
            if (cl == 0x200000)
                return;
        }
    }
}
static u32 modes(void)                  /* the display database has the cards' modes: how many it lists */
{
    u32 n = 0, bad = 0;
    static u8 dim[88], nm[56];
    for (u32 id = 0xFFFFFFFF; (id = C(Gfx, -732, _r[D0] = id)) != 0xFFFFFFFF;)
        if (C(Cgx, -54, _r[D0] = id)) {
            n++;
            if (!C(Gfx, -726, _r[D0] = id) || !C(Gfx, -756, _r[A1] = (u32)dim, _r[D0] = 88, _r[D1] = 0x80001000, _r[D2] = id) ||
                !C(Gfx, -756, _r[A1] = (u32)nm, _r[D0] = 56, _r[D1] = 0x80003000, _r[D2] = id) || !nm[16] ||
                C(Cgx, -102, _r[D0] = CY(2), _r[D1] = id) != (u32)P16(dim, 30) + 1 || C(Cgx, -102, _r[D0] = CY(4), _r[D1] = id) != P16(dim, 16) ||
                C(Gfx, -798, _r[D0] = id))
                bad++;
        }
    fm = "all";
    said("modes", bad);
    return n;
}
static u8 pr8[100], fr8[100];           /* RastPorts: the planar BitMap's, the friend's */
static void one(int f)
{
    fm = fname[f];
    u32 bt[] = { 0x80050000, 8u << f, 0x80050001, 640, 0x80050002, 480, 0 };
    u32 id = C(Cgx, -60, _r[A0] = (u32)bt);
    static u32 cols[1 + 48 + 1];
    cols[0] = 16 << 16;
    for (int k = 0; k < 16; k++)
        for (int c = 0; c < 3; c++)
            cols[1 + 3 * k + c] = (pal16[k] >> (16 - 8 * c) & 255) * 0x01010101u;
    u32 err = 0, t[] = { SA(3), 640, SA(4), 480, SA(5), 8, SA(0x12), id, SA(0x23), (u32)cols, SA(0x0A), (u32)&err, SA(8), (u32)"gcgx", 0 };
    u8 *sc = (u8 *)C(Int, -612, _r[A0] = 0, _r[A1] = (u32)t);
    if (!sc) {
        said("screen", err ? err : 99);
        return;
    }
    u8 *bm = (u8 *)P32(sc, 88), *ref = bmap(W, H, 8, 1, 0), *fr = bmap(W, H, 8u << f, 1 | 0x10, bm), *rp = sc + 84;
    u32 a = C(Cgx, -96, _r[A0] = (u32)bm, _r[D0] = CY(7)), b = C(Cgx, -96, _r[A0] = (u32)bm, _r[D0] = CY(8));
    said("screen", (a != 8u << f) + !b + (C(Gfx, -792, _r[A0] = (u32)(sc + 44)) != id) + (C(Gfx, -960, _r[A0] = (u32)bm, _r[D1] = 8) < 640));
    if (!ref || !fr) {
        said("AllocBitMap", 1);
        return;
    }
    said("friend", !C(Cgx, -96, _r[A0] = (u32)fr, _r[D0] = CY(8)) + (C(Cgx, -96, _r[A0] = (u32)ref, _r[D0] = CY(8)) != 0));
    rport(pr8, ref), rport(fr8, fr);
    scene(pr8, f == 0), scene(fr8, f == 0);
    said("drawing", differ(pr8, fr8));
    C(Gfx, -234, _r[A1] = (u32)fr8, _r[D0] = 0), blit(ref, 0, 0, fr8, 0, 0, W, H, 0xC0);
    said("planar to card", differ(pr8, fr8));
    C(Gfx, -234, _r[A1] = (u32)pr8, _r[D0] = 0), blit(fr, 3, 5, pr8, 3, 5, W - 10, H - 10, 0xC0);
    scene(fr8, 0);
    if (f == 0)
        scene(pr8, 0), said("card to planar", differ(pr8, fr8));
    else {
        C(Gfx, -234, _r[A1] = (u32)pr8, _r[D0] = 0), blit(fr, 0, 0, pr8, 0, 0, W, H, 0xC0);
        said("card to planar", differ(pr8, fr8));
    }
    u8 *w1 = window(sc, 0, 20, 600, 400), *w2 = window(sc, 50, 60, 150, 100);
    if (!w1 || !w2) {
        said("windows", 99);
        return;
    }
    rp = (u8 *)P32(w1, 50);
    blit(fr, 0, 0, rp, 20, 20, W, H, 0xC0);     /* partly under w2 */
    C(Int, -168, _r[A0] = (u32)w2, _r[D0] = 200, _r[D1] = 200);   /* MoveWindow */
    delay(10);
    C(Gfx, -234, _r[A1] = (u32)pr8, _r[D0] = 0);
    C(Gfx, -552, _r[A0] = (u32)rp, _r[D0] = 20, _r[D1] = 20, _r[A1] = (u32)pr8, _r[D4] = W, _r[D5] = H, _r[D6] = 0xC0);
    said("windows", differ(pr8, fr8));
    C(Int, -72, _r[A0] = (u32)w2);
    pen(rp, 0), fill(rp, 4, 12, 590, 390);
    colours(rp, f);
    locks(bm, rp, 0, 20, f);
    u32 *sb = (u32 *)C(Int, -768, _r[A0] = (u32)sc, _r[A1] = 0, _r[D0] = 1), *s2 = (u32 *)C(Int, -768, _r[A0] = (u32)sc, _r[A1] = 0, _r[D0] = 2);
    if (sb && s2) {
        u32 was = rgb(rp, 300, 77), ok = C(Int, -780, _r[A0] = (u32)sc, _r[A1] = (u32)s2);
        delay(5);
        said("second buffer", !ok + (rgb(rp, 300, 77) != was));
        C(Int, -780, _r[A0] = (u32)sc, _r[A1] = (u32)sb);
        delay(5);
        C(Int, -774, _r[A0] = (u32)sc, _r[A1] = (u32)s2), C(Int, -774, _r[A0] = (u32)sc, _r[A1] = (u32)sb);
    } else
        said("second buffer", 99);
    pen(rp, (u32)(1 + f)), fill(rp, 100, 80, 139, 119);         /* (the window's at 0, 20) */
    pr("gcgx: shown %s\n", (u32)fm, 0, 0, 0);
    key(w1);
    C(Int, -72, _r[A0] = (u32)w1);
    C(Int, -66, _r[A0] = (u32)sc);
    scene(fr8, 0);                      /* (its screen is gone) */
    said("a friend's end", rdpen(fr8, 60, 40) > 15);
    bfree(fr), bfree(ref);
}
u32 gmain(void)
{
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));
    Dos = lib("dos.library"), Int = lib("intuition.library"), Gfx = lib("graphics.library");
    Cgx = lib("cybergraphics.library");
    if (!Cgx) {
        pr("gcgx: no cybergraphics.library\n", 0, 0, 0, 0);
        return 20;
    }
    pr("gcgx: modes %ld\n", modes(), 0, 0, 0);
    for (int f = 0; f < 3; f++)
        one(f);
    fm = fname[3];                      /* the desktop, as a 32-bit card's screen */
    u8 *ps = (u8 *)C(Int, -510, _r[A0] = 0), *win = window(0, 60, 60, 400, 300);
    said("desktop", (C(Cgx, -96, _r[A0] = P32(ps, 88), _r[D0] = CY(7)) != 32) + !C(Cgx, -54, _r[D0] = C(Gfx, -792, _r[A0] = (u32)(ps + 44))) + !win);
    static u8 px[32 * 4];               /* the desktop's own BitMap has no pixels: pen 0 read, a write does nothing (28) */
    for (int i = 0; i < 128; i++)
        px[i] = 0xAA;
    u32 srp = (u32)(ps + 84), n = C(Gfx, -780, _r[A0] = srp, _r[D0] = 40, _r[D1] = 5, _r[D2] = 71, _r[D3] = 7, _r[A2] = (u32)px, _r[A1] = 0), odd = 0;
    for (int i = 0; i < 128; i++)
        odd += px[i] != (i < 96 ? 0 : 0xAA);
    C(Gfx, -786, _r[A0] = srp, _r[D0] = 40, _r[D1] = 5, _r[D2] = 71, _r[D3] = 7, _r[A2] = (u32)px, _r[A1] = 0);
    said("desktop pixels", (n != 96) + (odd != 0));
    if (win) {
        u8 *rp = (u8 *)P32(win, 50);
        colours(rp, 2);
        locks((u8 *)P32(rp, 4), rp, P16(win, 4), P16(win, 6), 2);
        u8 *bm = (u8 *)P32(rp, 4);      /* cleared and set by BltBitMap: the pens' colours (28), 0, then 5 through its planes */
        for (u32 i = 0, mt = 0, m = 255; i < 4; i++, mt = i == 3 ? 0xFF : 0, m = i == 2 ? 0xFA : 5)
            if (i != 1)
                C(Gfx, -30, _r[A0] = _r[A1] = (u32)bm, _r[D2] = i ? 60 : 50, _r[D3] = 50, _r[D4] = _r[D5] = 8, _r[D6] = mt, _r[D7] = m);
        pen(rp, 0), fill(rp, 70, 50, 77, 57), pen(rp, 5), fill(rp, 80, 50, 87, 57);
        said("cleared and set", (rgb(rp, 53, 53) != rgb(rp, 73, 53)) + (rgb(rp, 63, 53) != rgb(rp, 83, 53)));
        C(Cgx, -150, _r[A1] = (u32)rp, _r[D0] = 100, _r[D1] = 100, _r[D2] = 40, _r[D3] = 40, _r[D4] = 0x123456);
        pr("gcgx: shown window\n", 0, 0, 0, 0);
        key(win);
        C(Int, -72, _r[A0] = (u32)win);
    }
    C(Int, -516, _r[A1] = (u32)ps);
    pr("gcgx: end %ld\n", bads, 0, 0, 0);
    return bads ? 5 : 0;
}
