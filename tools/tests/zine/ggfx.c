/* SPDX-License-Identifier: GPL-2.0-only */
/* ggfx (DESIGN D57, docs/d57-zine-guest.md 14.8): guest mode's step (c) beyond what VClock, Lister and Calci call.
 * Written in C with the NDK's names and numbers (no NDK file used), built like ggad (ggadc.S's start and lcall, one
 * code hunk). A GimmeZeroZero window; each drawing call is checked by reading the window's canvas planes directly
 * (RPort->BitMap: the canvas, at the canvas's coordinates, the frame included; never ReadPixel, which shares the
 * drawing code's origin: review 4). One line per check, "ggfx: NAME ok" or "ggfx: NAME BAD ...": GetScreenData, the
 * GZZ origin and clip, Area (a polygon with its outline, an ellipse), a clip region of two rectangles, BltTemplate,
 * ClipBlit, ScrollRaster, icon.library (an icon it writes itself, its tool types), console.device's RawKeyConvert and
 * keymap's MapRawKey, locale.library (its English strings, FormatDate, FormatString), dos (GetVar's rule for a value longer than the buffer, ExNext over 40 files, Assign, RAM:Env, the program's own lock), OpenLibrary's versions, interleaved BitMaps and screens, MoveWindow (CHANGEWINDOW at
 * its new place, "ggfx: moved X Y"), WindowToBack and WindowToFront. Then "ggfx: ready"; the close gadget ends it
 * ("ggfx: end"). */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef short s16;
typedef unsigned char u8;

u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
extern u32 lcall_d1;
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos, *Int, *Gfx, *Lay, *Icon, *Key;

void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
static int seq(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }

#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
#define TAG(n) (0x80000063u + (n))
static void pr(const char *f, u32 a, u32 b, u32 c, u32 d)
{
    u32 v[4] = { a, b, c, d };
    C(Dos, -954, _r[D1] = (u32)f, _r[D2] = (u32)v);    /* VPrintf */
}
static void *lib(const char *n) { return (void *)C(Sys, -552, _r[A1] = (u32)n, _r[D0] = 0); }
static void ok(const char *what, int good, u32 a, u32 b)
{
    if (good)
        pr("ggfx: %s ok\n", (u32)what, 0, 0, 0);
    else
        pr("ggfx: %s BAD %ld %ld\n", (u32)what, a, b, 0);
}

/* the canvas: the window's BitMap (its planes one after another), at the canvas's coordinates */
static u8 *bm;
static int bl, bt;                      /* the GZZ inside's place in the canvas */
static int pen(int x, int y)            /* at the inside's x, y */
{
    x += bl, y += bt;
    u32 bpr = *(u16 *)bm, p = 0;
    for (int k = 0; k < bm[5]; k++) {
        u8 *pl = *(u8 **)(bm + 8 + 4 * k);
        if (pl[(u32)y * bpr + (u32)x / 8] & (0x80 >> (x & 7)))
            p |= 1u << k;
    }
    return (int)p;
}
static int cpen(int x, int y) { return pen(x - bl, y - bt); }      /* at the canvas's x, y */

static void rect(void *rp, int a, int b, int c, int d) { C(Gfx, -306, _r[A1] = (u32)rp, _r[D0] = a, _r[D1] = b, _r[D2] = c, _r[D3] = d); }
static void apen(void *rp, int p) { C(Gfx, -342, _r[A1] = (u32)rp, _r[D0] = p); }

/* areas and ellipses, pixel for pixel as AmigaOS 3.2.1 draws them (D57 23.12) */
static const s16 shapes[] = {       /* 1 AreaMove x, y; 2 AreaDraw; 3 AreaEllipse x, y, a, b; 4 DrawEllipse; 0 the end */
    1,10,50,2,57,50,2,66,50,2,57,50,2,10,50,0, 1,10,50,2,55,58,2,64,60,2,54,60,2,10,50,0,
    1,10,20,2,30,58,2,33,66,2,28,60,2,10,20,0, 1,40,60,2,38,20,2,40,10,2,42,20,2,40,60,0, 1,10,10,2,10,30,0,
    1,40,30,2,10,10,0, 1,10,10,0, 1,10,10,2,10,10,0, 1,10,10,2,20,10,2,20,15,2,10,15,0, 1,10,10,2,40,20,2,15,35,0,
    1,50,10,2,40,40,2,70,22,0, 1,10,10,2,40,30,2,40,10,2,10,30,0, 1,40,5,2,50,40,2,20,18,2,60,18,2,30,40,0,
    1,10,10,2,40,10,2,40,40,2,10,40,1,20,20,2,30,20,2,30,30,2,20,30,0,
    1,10,10,2,40,10,2,40,40,2,10,40,1,30,30,2,50,30,2,50,50,2,30,50,0,
    1,10,10,2,20,10,2,20,20,2,10,20,1,20,10,2,30,10,2,30,20,2,20,20,0, 3,60,49,30,30,3,60,49,15,12,0,
    3,60,49,30,30,3,80,49,25,12,0, 3,60,49,30,30,1,40,40,2,100,40,2,100,60,2,40,60,0,
    1,40,40,2,100,40,2,100,60,2,40,60,3,60,49,30,4,0, 4,75,49,0,0,0, 3,75,49,0,0,0, 4,75,49,1,1,0, 3,75,49,1,1,0,
    4,75,49,3,2,0, 3,75,49,3,2,0, 4,75,49,9,4,0, 3,75,49,9,4,0, 4,75,49,47,46,0, 3,75,49,47,46,0, 4,75,49,4,40,0,
    3,75,49,4,40,0, 4,75,49,60,3,0, 3,75,49,60,3,0, 4,75,49,1,5,0, 3,75,49,1,5,0, 4,75,49,0,6,0, 3,75,49,0,6,0,
    4,75,49,6,0,0, 3,75,49,6,0,0, 1,10,10,2,40,20,2,15,35,0, 4,60,49,30,10,0,
    -1 };
static const u32 want[] = {         /* each shape's picture on AmigaOS 3.2.1: a sum of its plane */
    0x4B792BBF, 0x4333030E, 0xFF7B8FCE, 0x4AFAEB80, 0xB90B2AA0, 0x16F73D80, 0x00000000, 0x5FEB6820, 0x02CEE8AA,
    0x184017E0, 0x217049EF, 0x5B6F64EE, 0x5AAC0F13, 0xAB669E83, 0x22EC7481, 0xCC17400A, 0xBC44D37A, 0xD337C5DE,
    0x6D2308AF, 0xAA613B09, 0xEF125C10, 0xEF125C10, 0xE3B69E48, 0xD2C8FA58, 0x8C1996FE, 0x3A0664EA, 0xCB795A28,
    0x33BC5104, 0x8FE81D54, 0xC4F78930, 0xC7673110, 0xF5BCD2E6, 0x2A1BCAA6, 0x7A739322, 0x4BBABB58, 0x73B33FC8,
    0x29FAACD0, 0x29FAACD0, 0x16943318, 0x16943318, 0x184017E0, 0x75BD8D6C
};
#define NCOMPL 2                       /* the last ones in COMPLEMENT: a pixel drawn twice would be missing */
/* 23.43: pictures larger than any screen: a strip 9600 lines high, a BitMap 16400 pixels wide (TileFall, PhotoAlbum) */
static void check_big(void)
{
    u8 *r = (u8 *)C(Gfx, -492, _r[D0] = 40, _r[D1] = 9600);
    int z = r && !r[0] && !r[6 * 9600 - 1];
    if (r)
        C(Gfx, -498, _r[A0] = (u32)r, _r[D0] = 40, _r[D1] = 9600);
    u8 *b = (u8 *)C(Gfx, -918, _r[D0] = 16400, _r[D1] = 1, _r[D2] = 4, _r[D3] = 1, _r[A0] = 0);
    ok("big pictures", z && b && *(u16 *)b == 2050 && *(u16 *)(b + 2) == 1 && b[5] == 4, z, b ? *(u16 *)b : 0);
    C(Gfx, -924, _r[A0] = (u32)b);
}
static void check_shapes(void)
{
    static u8 rp[100], ai[24], tr[8], buf[5 * 20];
    u8 *b = (u8 *)C(Gfx, -918, _r[D0] = 160, _r[D1] = 100, _r[D2] = 1, _r[D3] = 1, _r[A0] = 0);     /* AllocBitMap */
    u32 ras = C(Gfx, -492, _r[D0] = 160, _r[D1] = 100), n = 0, bad = 0, got = 0;
    C(Gfx, -198, _r[A1] = (u32)rp);                                     /* InitRastPort */
    C(Gfx, -282, _r[A0] = (u32)ai, _r[A1] = (u32)buf, _r[D0] = 20);     /* InitArea */
    *(u32 *)(rp + 4) = (u32)b, *(u32 *)(rp + 16) = (u32)ai;
    *(u32 *)(rp + 12) = C(Gfx, -468, _r[A0] = (u32)tr, _r[A1] = ras, _r[D0] = 20 * 100);            /* InitTmpRas */
    for (const s16 *p = shapes; b && ras && *p >= 0; p++, n++) {
        C(Gfx, -234, _r[A1] = (u32)rp, _r[D0] = 0);                     /* SetRast */
        apen(rp, 1);
        C(Gfx, -354, _r[A1] = (u32)rp, _r[D0] = n + NCOMPL < sizeof want / 4 ? 0 : 2);              /* SetDrMd */
        for (int k; (k = *p); p += k > 2 ? 5 : 3)
            C(Gfx, k == 1 ? -252 : k == 2 ? -258 : k == 3 ? -186 : -180, _r[A1] = (u32)rp, _r[D0] = (u32)p[1], _r[D1] = (u32)p[2],
              _r[D2] = k > 2 ? (u32)p[3] : 0, _r[D3] = k > 2 ? (u32)p[4] : 0);
        C(Gfx, -264, _r[A1] = (u32)rp);                                 /* AreaEnd */
        u32 h = 0, bpr = *(u16 *)b;
        for (u32 y = 0; y < 100; y++)
            for (u32 x = 0; x < 20; x++)
                h = h * 31 + (*(u8 **)(b + 8))[y * bpr + x];
        if (h != want[n] && !bad)
            bad = n + 1, got = h;
    }
    ok("shapes", n == sizeof want / 4 && !bad, bad, got);
    if (ras)
        C(Gfx, -498, _r[A0] = ras, _r[D0] = 160, _r[D1] = 100);
    if (b)
        C(Gfx, -924, _r[A0] = (u32)b);
}
/* cybergraphics.library (23.34) onto a window of pens: colours that pens have come out as those pens, by every format */
static void check_cgx(u8 *rp)
{
    void *Cg = (void *)C(Sys, -552, _r[A1] = (u32)"cybergraphics.library", _r[D0] = 41);
    static u8 px[8 * 4 * 4], idx[8 * 4], back[8 * 3];
    u32 c[4], ct[4];
    int bad = 0;
    if (!Cg) {
        ok("cybergraphics", 0, 0, 0);
        return;
    }
    for (int k = 0; k < 4; k++) {               /* the colours of pens 0 to 3, read from the window */
        apen(rp, k), rect(rp, 20 + 4 * k, 80, 23 + 4 * k, 83);
        ct[k] = c[k] = C(Cg, -108, _r[A1] = (u32)rp, _r[D0] = 21 + 4 * k, _r[D1] = 81);     /* ReadRGBPixel */
    }
    for (int i = 0; i < 32; i++) {
        u32 v = c[i & 3];
        idx[i] = (u8)(i & 3);
        px[4 * i] = 0, px[4 * i + 1] = (u8)(v >> 16), px[4 * i + 2] = (u8)(v >> 8), px[4 * i + 3] = (u8)v;
    }
#define AT(x, y, k) (bad = bad ? bad : pen(x, y) != (k) ? (x) * 1000 + (y) : 0)
    /* WritePixelArray, ARGB: 7 x 3 from 1, 1 of 8 x 4 */
    C(Cg, -126, _r[A0] = (u32)px, _r[D0] = 1, _r[D1] = 1, _r[D2] = 32, _r[A1] = (u32)rp, _r[D3] = 100, _r[D4] = 80,
      _r[D5] = 7, _r[D6] = 3, _r[D7] = 2);
    AT(100, 80, 1), AT(101, 81, 2), AT(102, 82, 3), AT(106, 82, 3);
    /* ScalePixelArray, twice as big; WriteLUTPixelArray; RECTFMT_LUT8 */
    C(Cg, -90, _r[A0] = (u32)px, _r[D0] = 8, _r[D1] = 4, _r[D2] = 32, _r[A1] = (u32)rp, _r[D3] = 110, _r[D4] = 80,
      _r[D5] = 16, _r[D6] = 8, _r[D7] = 2);
    AT(110, 80, 0), AT(113, 81, 1), AT(114, 87, 2), AT(125, 87, 3);
    C(Cg, -198, _r[A0] = (u32)idx, _r[D0] = 0, _r[D1] = 0, _r[D2] = 8, _r[A1] = (u32)rp, _r[A2] = (u32)ct, _r[D3] = 130,
      _r[D4] = 80, _r[D5] = 8, _r[D6] = 4, _r[D7] = 0);
    C(Cg, -126, _r[A0] = (u32)idx, _r[D0] = 0, _r[D1] = 0, _r[D2] = 8, _r[A1] = (u32)rp, _r[D3] = 140, _r[D4] = 80,
      _r[D5] = 8, _r[D6] = 4, _r[D7] = 3);
    AT(131, 80, 1), AT(137, 83, 3), AT(142, 80, 2), AT(147, 83, 3);
    /* FillPixelArray, MovePixelArray, InvertPixelArray, WriteRGBPixel; the pen kept */
    apen(rp, 3);
    C(Cg, -150, _r[A1] = (u32)rp, _r[D0] = 150, _r[D1] = 80, _r[D2] = 5, _r[D3] = 5, _r[D4] = c[2]);
    C(Cg, -132, _r[D0] = 150, _r[D1] = 80, _r[A1] = (u32)rp, _r[D2] = 160, _r[D3] = 80, _r[D4] = 5, _r[D5] = 5);
    C(Cg, -114, _r[A1] = (u32)rp, _r[D0] = 152, _r[D1] = 82, _r[D2] = c[1]);
    AT(150, 80, 2), AT(154, 84, 2), AT(160, 80, 2), AT(164, 84, 2), AT(152, 82, 1);
    int was = pen(140, 80);
    C(Cg, -144, _r[A1] = (u32)rp, _r[D0] = 140, _r[D1] = 80, _r[D2] = 2, _r[D3] = 2);
    if (pen(140, 80) == was && !bad)
        bad = 1;
    if (rp[25] != 3 && !bad)
        bad = 2;
    /* ReadPixelArray, RGB */
    u32 n = C(Cg, -120, _r[A0] = (u32)back, _r[D2] = 24, _r[A1] = (u32)rp, _r[D3] = 130, _r[D4] = 80, _r[D5] = 8,
              _r[D6] = 1);
    for (int i = 0; i < 8 && !bad; i++)
        if (((u32)back[3 * i] << 16 | (u32)back[3 * i + 1] << 8 | back[3 * i + 2]) != c[i & 3])
            bad = 10 + i;
    ok("cybergraphics", !bad && n == 8, (u32)bad, n);
    /* what it is asked: no BitMap or mode of its own */
    u32 is = C(Cg, -96, _r[A0] = (u32)bm, _r[D0] = 0x80000008u), dp = C(Cg, -96, _r[A0] = (u32)bm, _r[D0] = 0x80000007u);
    u32 id = C(Cg, -60, _r[A0] = 0), lk = C(Cg, -168, _r[A0] = (u32)bm);
    ok("cybergraphics says no", !is && dp == bm[5] && id == ~0u && !lk && !C(Cg, -54, _r[D0] = 0x29000), is, dp);
}
/* lines and pixels of every direction, pen and mode, some out over the inside's left and top edges, beside the same worked out
 * here a pixel at a time (23.37: the runtime's quick ways); then pixels through a RastPort of the program's own, no layer */
#define LW 64
#define LH 40
static u8 lines[LH][LW];
static int want_dot(int x, int y, int p, int mode)
{
    if (x < 0 || y < 0)
        return -1;
    if (x < LW && y < LH)
        lines[y][x] = (u8)(mode == 2 ? lines[y][x] ^ ((1 << bm[5]) - 1) : p);
    return 0;
}
static void check_lines(void *rp)
{
    static u8 own[100];
    u32 s = 12345, bad = 0, n = 0, at = 0;
    apen(rp, 0), rect(rp, 0, 0, LW - 1, LH - 1);
    for (int i = 0; i < 150; i++) {
        int v[4], p = (int)(s >> 9 & 3), mode = i % 5 == 4 ? 2 : i % 5 == 3;    /* JAM1, JAM2, COMPLEMENT */
        for (int k = 0; k < 4; k++)
            s = s * 1103515245 + 12345, v[k] = (int)((s >> 16) % (k & 1 ? LH + 6 : LW + 10)) - (k & 1 ? 6 : 10);
        if (i % 7 == 5) v[3] = v[1];
        if (i % 7 == 6) v[2] = v[0];
        apen(rp, p);
        C(Gfx, -354, _r[A1] = (u32)rp, _r[D0] = (u32)mode);             /* SetDrMd */
        if (i % 3 == 2) {
            s32 r = (s32)C(Gfx, -324, _r[A1] = (u32)rp, _r[D0] = (u32)v[0], _r[D1] = (u32)v[1]);        /* WritePixel */
            bad += r != want_dot(v[0], v[1], p, mode);
        } else {
            C(Gfx, -240, _r[A1] = (u32)rp, _r[D0] = (u32)v[0], _r[D1] = (u32)v[1]);     /* Move, Draw */
            C(Gfx, -246, _r[A1] = (u32)rp, _r[D0] = (u32)v[2], _r[D1] = (u32)v[3]);
            int x = v[0], y = v[1], sx = x < v[2] ? 1 : -1, sy = y < v[3] ? 1 : -1, dx = v[2] > x ? v[2] - x : x - v[2], dy = v[3] > y ? y - v[3] : v[3] - y, e = dx + dy, e2;
            for (;;) {
                want_dot(x, y, p, mode);
                if (x == v[2] && y == v[3])
                    break;
                e2 = 2 * e;
                if (e2 >= dy) e += dy, x += sx;
                if (e2 <= dx) e += dx, y += sy;
            }
        }
        for (int y = 0; i % 10 == 9 && y < LH; y++)
            for (int x = 0; x < LW; x++)
                if (pen(x, y) != lines[y][x] && !n++)
                    at = (u32)(i * 1000000 + x * 10000 + y * 100 + pen(x, y) * 10 + lines[y][x]);
    }
    C(Gfx, -198, _r[A1] = (u32)own);                                    /* InitRastPort */
    *(u32 *)(own + 4) = (u32)bm;
    apen(own, 2);
    s32 in = (s32)C(Gfx, -324, _r[A1] = (u32)own, _r[D0] = (u32)(bl + 5), _r[D1] = (u32)(bt + 7));
    s32 out = (s32)C(Gfx, -324, _r[A1] = (u32)own, _r[D0] = 30000, _r[D1] = 7);
    ok("lines", !n && !bad && !in && out == -1 && pen(5, 7) == 2, at, bad);
    C(Gfx, -354, _r[A1] = (u32)rp, _r[D0] = 1);
    apen(rp, 0), rect(rp, 0, 0, LW - 1, LH - 1);
}
/* a font of the program's own, put on the list by AddFont, named in an IntuiText (AIBB's buttons), and the system time finer than
 * a tick (its clock speeds): 23.35 */
static void check_ownfont(void *rp)
{
    static u32 loc[4];
    static s16 sp[4] = { 3, 3, 3, 3 }, kn[4] = { 1, 1, 1, 1 };
    static u8 cd[16], tf[52], it[20];
    static struct { const char *n; u16 y; u8 s, f; } ta = { "ggfx-own.font", 8, 0, 0 };
    for (int i = 0; i < 4; i++)
        loc[i] = 3;
    for (int i = 0; i < 16; i++)
        cd[i] = 0xFF;
    tf[8] = 12, *(u32 *)(tf + 10) = (u32)ta.n, *(u16 *)(tf + 18) = 52, *(u16 *)(tf + 20) = 8, tf[23] = 0x62;
    *(u16 *)(tf + 24) = 4, *(u16 *)(tf + 26) = 5, *(u16 *)(tf + 28) = 1, tf[32] = 'A', tf[33] = 'C';
    *(u32 *)(tf + 34) = (u32)cd, *(u16 *)(tf + 38) = 2, *(u32 *)(tf + 40) = (u32)loc, *(u32 *)(tf + 44) = (u32)sp, *(u32 *)(tf + 48) = (u32)kn;
    C(Gfx, -480, _r[A1] = (u32)tf);
    it[0] = 2, it[2] = 0, *(u32 *)(it + 8) = (u32)&ta, *(u32 *)(it + 12) = (u32)"ABCA";
    u32 n = C(Int, -330, _r[A0] = (u32)it), old = *(u32 *)((u8 *)rp + 52);
    apen(rp, 0), rect(rp, 180, 80, 220, 95);
    C(Int, -216, _r[A0] = (u32)rp, _r[A1] = (u32)it, _r[D0] = 180, _r[D1] = 82);
    int good = pen(180, 84) == 0 && pen(181, 82) == 2 && pen(183, 89) == 2 && pen(184, 84) == 0 && pen(195, 84) == 2 && pen(196, 84) == 0;
    ok("own font", good && n == 16 && old == *(u32 *)((u8 *)rp + 52), n, (u32)good);
    C(Gfx, -486, _r[A1] = (u32)tf);
    static u32 io[10];
    u32 a[2], b[2], least = ~0u;
    C(Sys, -444, _r[A0] = (u32)"timer.device", _r[A1] = (u32)io);
    void *Tim = (void *)io[5];
    C(Tim, -66, _r[A0] = (u32)a);
    for (int i = 0; i < 200; i++) {     /* (the shortest step: a display's answer may come between two) */
        C(Tim, -66, _r[A0] = (u32)b);
        u32 d = (b[0] - a[0]) * 1000000 + b[1] - a[1];
        if (d && d < least)
            least = d;
        a[0] = b[0], a[1] = b[1];
    }
    ok("fine time", least < 9000 && b[1] < 1000000, least, b[1]);
    C(Sys, -450, _r[A1] = (u32)io);
}
/* more big blocks than a process has regions (23.34) */
static void check_blocks(void)
{
    static u8 *b[24];
    int n = 0, bad = 0;
    while (n < 24 && (b[n] = (u8 *)C(Sys, -684, _r[D0] = 40000 + 1000 * n, _r[D1] = 0)))
        b[n][0] = b[n][39999 + 1000 * n] = (u8)(n + 1), n++;
    for (int i = 0; i < n; i++)
        bad += b[i][0] != i + 1 || b[i][39999 + 1000 * i] != i + 1;
    for (int i = 0; i < n; i++)
        C(Sys, -690, _r[A1] = (u32)b[i]);
    ok("many big blocks", n == 24 && !bad, (u32)n, (u32)bad);
}
static void check_icon(void)
{
    /* an icon written by hand: a tool, no images (GadgetRender 0), a default tool, two tool types */
    static u8 f[78 + 4 + 5 + 4 + (4 + 8) + (4 + 10)];
    u8 *d = f;
    *(u16 *)d = 0xE310, *(u16 *)(d + 2) = 1;
    d[48] = 3;                          /* WBTOOL */
    *(u32 *)(d + 50) = 1, *(u32 *)(d + 54) = 1;     /* a default tool and tool types follow */
    *(u32 *)(d + 74) = 8192;
    u8 *p = f + 78;
    *(u32 *)p = 5, memcpy(p + 4, "more", 5), p += 9;
    *(u32 *)p = 12, p += 4;             /* two tool types: (2 + 1) x 4 */
    *(u32 *)p = 8, memcpy(p + 4, "SIZE=12", 8), p += 12;
    *(u32 *)p = 10, memcpy(p + 4, "TYPE=text", 10), p += 14;
    u32 fh = C(Dos, -30, _r[D1] = (u32)"T:ggfx.info", _r[D2] = 1006);
    if (fh) {
        C(Dos, -48, _r[D1] = fh, _r[D2] = (u32)f, _r[D3] = (u32)(p - f));
        C(Dos, -36, _r[D1] = fh);
    }
    u8 *dob = (u8 *)C(Icon, -78, _r[A0] = (u32)"T:ggfx");
    char **tt = dob ? *(char ***)(dob + 54) : 0;
    const char *sz = tt ? (const char *)C(Icon, -96, _r[A0] = (u32)tt, _r[A1] = (u32)"size") : 0;
    const char *ty = tt ? (const char *)C(Icon, -96, _r[A0] = (u32)tt, _r[A1] = (u32)"TYPE") : 0;
    u32 m1 = ty ? C(Icon, -102, _r[A0] = (u32)"doc|TEXT", _r[A1] = (u32)ty) : 0;
    u32 m2 = ty ? C(Icon, -102, _r[A0] = (u32)"doc|txt", _r[A1] = (u32)ty) : 1;
    u32 none = tt ? C(Icon, -96, _r[A0] = (u32)tt, _r[A1] = (u32)"SIZ") : 1;
    ok("icon", dob && sz && seq(sz, "12") && m1 && !m2 && !none && *(u32 *)(dob + 74) == 8192 &&
       seq(*(const char **)(dob + 50), "more"), (u32)dob, (u32)sz);
    /* an array of the program's own without the 0 at its end, a string right behind it (23.32) */
    static const u32 noend[] = { (u32)"ONE=1", (u32)"TWO=2", 0x4368616F, 0x73000000 };
    const char *two = (const char *)C(Icon, -96, _r[A0] = (u32)noend, _r[A1] = (u32)"two");
    u32 past = C(Icon, -96, _r[A0] = (u32)noend, _r[A1] = (u32)"THREE");
    ok("tool types without an end", two && seq(two, "2") && !past, (u32)two, past);
    if (dob)
        C(Icon, -90, _r[A0] = (u32)dob);
    u8 bad[] = { 0xE3, 0x10, 0, 1 };    /* a damaged icon (cut short): refused */
    fh = C(Dos, -30, _r[D1] = (u32)"T:ggfx2.info", _r[D2] = 1006);
    if (fh) {
        C(Dos, -48, _r[D1] = fh, _r[D2] = (u32)bad, _r[D3] = 4);
        C(Dos, -36, _r[D1] = fh);
    }
    u32 b = C(Icon, -78, _r[A0] = (u32)"T:ggfx2");
    ok("icon refused", !b && C(Dos, -132) == 212, b, 0);
}

static void check_keys(void)
{
    u8 ie[22];
    memset(ie, 0, sizeof ie);
    ie[4] = 1;                          /* IECLASS_RAWKEY */
    *(u16 *)(ie + 6) = 0x20;            /* "a" on the USA keymap */
    char b[8];
    s32 n = (s32)C(Key, -42, _r[A0] = (u32)ie, _r[A1] = (u32)b, _r[D1] = 8, _r[A2] = 0);
    *(u16 *)(ie + 8) = 1;               /* with the left Shift */
    s32 n2 = (s32)C(Key, -42, _r[A0] = (u32)ie, _r[A1] = (u32)b + 1, _r[D1] = 7, _r[A2] = 0);
    *(u16 *)(ie + 6) = 0x50, *(u16 *)(ie + 8) = 0;      /* F1: the console's CSI 0 ~ */
    u8 io[48];
    memset(io, 0, sizeof io);
    s32 od = (s32)C(Sys, -444, _r[A0] = (u32)"console.device", _r[D0] = 0xFFFFFFFFu, _r[A1] = (u32)io, _r[D1] = 0);
    void *con = *(void **)(io + 20);
    s32 n3 = od == 0 && con ? (s32)C(con, -48, _r[A0] = (u32)ie, _r[A1] = (u32)b + 2, _r[D1] = 6, _r[A2] = 0) : -9;
    ok("keys", n == 1 && b[0] == 'a' && n2 == 1 && b[1] == 'A' && n3 == 3 && (u8)b[2] == 0x9B && b[3] == '0' &&
       b[4] == '~', (u32)n, (u32)n3);
}

static void check_dos(void)
{
    /* GetVar's rule: a value longer than the buffer is cut and 0-ended; the characters put there back, IoErr the
     * variable's whole size (the autodoc) */
    C(Dos, -900, _r[D1] = (u32)"ggfxv", _r[D2] = (u32)"abcdefghij", _r[D3] = 10, _r[D4] = 0x100);  /* SetVar global */
    char b[6];
    s32 n = (s32)C(Dos, -906, _r[D1] = (u32)"ggfxv", _r[D2] = (u32)b, _r[D3] = 6, _r[D4] = 0x100);
    u32 e = C(Dos, -132);
    ok("getvar", n == 5 && seq(b, "abcde") && e == 10, (u32)n, e);
    /* ExNext over 40 files: each one once */
    C(Dos, -120, _r[D1] = (u32)"T:ggfxd");
    char nm[] = "T:ggfxd/f00";
    for (int i = 0; i < 40; i++) {
        nm[9] = (char)('0' + i / 10), nm[10] = (char)('0' + i % 10);
        u32 fh = C(Dos, -30, _r[D1] = (u32)nm, _r[D2] = 1006);
        if (fh)
            C(Dos, -36, _r[D1] = fh);
    }
    static u32 fib[65];                 /* a FileInfoBlock, longword aligned */
    u32 lk = C(Dos, -84, _r[D1] = (u32)"T:ggfxd", _r[D2] = (u32)-2);
    u32 cnt = 0;
    if (lk && C(Dos, -102, _r[D1] = lk, _r[D2] = (u32)fib))
        while (C(Dos, -108, _r[D1] = lk, _r[D2] = (u32)fib) && cnt < 100) {
            const char *fn = (const char *)fib + 8;
            if (fn[0] == 'f')
                cnt++;
        }
    u32 end = C(Dos, -132);
    if (lk)
        C(Dos, -90, _r[D1] = lk);
    ok("exnext", cnt == 40 && end == 232, cnt, end);    /* ERROR_NO_MORE_ENTRIES */
    /* Assign: a name for the folder, a file opened through it; then removed */
    u32 l2 = C(Dos, -84, _r[D1] = (u32)"T:ggfxd", _r[D2] = (u32)-2);
    u32 as = l2 ? C(Dos, -612, _r[D1] = (u32)"GGFX", _r[D2] = l2) : 0;  /* AssignLock: the lock is the assign's */
    u32 fh = as ? C(Dos, -30, _r[D1] = (u32)"ggfx:f07", _r[D2] = 1005) : 0;
    if (fh)
        C(Dos, -36, _r[D1] = fh);
    u32 rm = C(Dos, -612, _r[D1] = (u32)"GGFX", _r[D2] = 0);              /* AssignLock 0: removed */
    u32 fh2 = C(Dos, -30, _r[D1] = (u32)"GGFX:f07", _r[D2] = 1005);
    u32 ap = C(Dos, -624, _r[D1] = (u32)"GGFP", _r[D2] = (u32)"T:ggfxd");  /* AssignPath */
    u32 fh3 = ap ? C(Dos, -30, _r[D1] = (u32)"GGFP:f39", _r[D2] = 1005) : 0;
    if (fh3)
        C(Dos, -36, _r[D1] = fh3);
    ok("assign", as && fh && rm && !fh2 && ap && fh3, fh, fh3);
    /* RAM:Env is ENV:'s folder */
    fh = C(Dos, -30, _r[D1] = (u32)"ram:env/ggfxe", _r[D2] = 1006);
    if (fh)
        C(Dos, -36, _r[D1] = fh);
    fh2 = C(Dos, -30, _r[D1] = (u32)"ENV:ggfxe", _r[D2] = 1005);
    if (fh2)
        C(Dos, -36, _r[D1] = fh2);
    C(Dos, -72, _r[D1] = (u32)"ENV:ggfxe");
    ok("ram env", fh && fh2, fh, fh2);
    /* the user's fonts, a file programs count on: IFF PREF with three FONT chunks, the first's name */
    static u8 fp[600];
    fh = C(Dos, -30, _r[D1] = (u32)"ENV:SYS/Font.Prefs", _r[D2] = 1005);
    u32 fn = fh ? C(Dos, -42, _r[D1] = fh, _r[D2] = (u32)fp, _r[D3] = 600) : 0;
    if (fh)
        C(Dos, -36, _r[D1] = fh);
    ok("font prefs", fn == 518 && *(u32 *)(fp + 4) == 510 && *(u32 *)(fp + 26) == 0x464F4E54 && *(u16 *)(fp + 26 + 8 + 24) == 8 &&
       *(u32 *)(fp + 26 + 8 + 28) == 0x746F7061, fn, *(u32 *)(fp + 4));
    /* the program's folder's lock given back by mistake (twice): still good */
    char d1[80], d2[80];
    u32 pd = C(Dos, -600), a = C(Dos, -402, _r[D1] = pd, _r[D2] = (u32)d1, _r[D3] = 80);
    C(Dos, -90, _r[D1] = pd);
    C(Dos, -90, _r[D1] = pd);
    pd = C(Dos, -600);
    u32 b2 = C(Dos, -402, _r[D1] = pd, _r[D2] = (u32)d2, _r[D3] = 80);
    ok("program dir", pd && a && b2 && seq(d1, d2), a, b2);
}
/* OpenLibrary's version: the low words compared, signed (seen on AmigaOS 3.2) */
static int opens(u32 v)
{
    u32 l = C(Sys, -552, _r[A1] = (u32)"intuition.library", _r[D0] = v);
    if (l)
        C(Sys, -414, _r[A1] = l);
    return l != 0;
}
/* interleaved: a row of each plane in turn, BytesPerRow counting them all (seen on AmigaOS 3.2) */
static void check_interleaved(void)
{
    ok("versions", opens(39) && opens(0xB960000) && opens(0xFFFFFFFF) && !opens(200) && !opens(0x100C8), 0, 0);
    /* a path with no file behind it: the library of that name (Audio Gallery) */
    u32 l1 = C(Sys, -552, _r[A1] = (u32)"nodir/diskfont.library", _r[D0] = 0), l2 = C(Sys, -552, _r[A1] = (u32)"diskfont.library", _r[D0] = 0);
    ok("library path", l1 && l1 == l2 && !C(Sys, -552, _r[A1] = (u32)"nodir/nosuch.library", _r[D0] = 0), l1, l2);
    u8 *b = (u8 *)C(Gfx, -918, _r[D0] = 100, _r[D1] = 50, _r[D2] = 3, _r[D3] = 5);
    u32 gap = b ? *(u32 *)(b + 12) - *(u32 *)(b + 8) : 0, fl = C(Gfx, -960, _r[A0] = (u32)b, _r[D1] = 12);
    ok("interleaved", b && gap == 14 && *(u16 *)b == 42 && C(Gfx, -960, _r[A0] = (u32)b, _r[D1] = 8) == 112 && (fl & 12) == 12, gap, fl);
    if (b)
        C(Gfx, -924, _r[A0] = (u32)b);
    static const u32 t[] = { 0x80000023, 320, 0x80000024, 100, 0x80000025, 2, 0x80000042, 1, 0x80000037, 1, 0x80000038, 1, 0 };
    u8 *s = (u8 *)C(Int, -612, _r[A0] = 0, _r[A1] = (u32)t);
    int good = 0;
    if (s) {
        u8 *sb = s + 184;
        u32 row = *(u32 *)(sb + 12) - *(u32 *)(sb + 8), p = *(u32 *)(sb + 8), bpr = *(u16 *)sb;
        apen(s + 84, 2);
        rect(s + 84, 16, 50, 31, 50);   /* plane 1 only, one line of it */
        good = row == 40 && bpr == 80 && *(u16 *)(p + 50 * 80 + 40 + 2) == 0xFFFF && !*(u16 *)(p + 50 * 80 + 2) &&
               !*(u16 *)(p + 51 * 80 + 2) && !*(u16 *)(p + 49 * 80 + 40 + 2);
        fl = row, gap = bpr;
        C(Int, -66, _r[A0] = (u32)s);
    }
    ok("interleaved screen", good, fl, gap);
}
/* 23.23. A trap with the task's own handler (tc_TrapCode): the vector's number, then the frame; its rte goes on after the
 * trap with the stack move An,usp left */
extern u32 gt_hits, gt_try(void);
extern void gt_code(void);
__asm__("    .text\n    .even\ngt_code:\n    move.w  #0x2700,%sr\n    cmp.l   #39,(%sp)+\n    bne.s   1f\n"
        "    addq.l  #1,gt_hits\n    move.l  %usp,%a0\n    addq.l  #4,%a0\n    move.l  %a0,%usp\n1:  rte\n"
        "gt_try:\n    pea     5.w\n    pea     3.w\n    trap    #7\n    move.l  (%sp)+,%d0\n    rts\n"
        "    .data\n    .even\ngt_hits: .long 0\n    .text\n");
static void check_23(void)
{
    u8 *me = (u8 *)C(Sys, -294, _r[A1] = 0);
    u32 old = *(u32 *)(me + 50), n = C(Sys, -342, _r[D0] = 7), v = 0;
    *(u32 *)(me + 50) = (u32)gt_code;
    if (n == 7)
        v = gt_try();
    *(u32 *)(me + 50) = old;
    C(Sys, -348, _r[D0] = 7);
    ok("trap handler", n == 7 && v == 5 && gt_hits == 1, v, gt_hits);
    /* the way up from the current folder has an end, and its top a name */
    static u32 fib[65];
    u32 l = C(Dos, -84, _r[D1] = (u32)"", _r[D2] = (u32)-2), k = 0;
    for (; l && k < 40; k++) {
        C(Dos, -102, _r[D1] = l, _r[D2] = (u32)fib);
        u32 up = C(Dos, -210, _r[D1] = l);
        C(Dos, -90, _r[D1] = l);
        l = up;
    }
    ok("parents", k && !l && seq((char *)fib + 8, "Zenix") && fib[1] == 1, k, fib[1]);
    /* a library in the current folder, LIBS: without it */
    u32 dir = C(Dos, -84, _r[D1] = (u32)"Zenix:lib/zine", _r[D2] = (u32)-2);
    u32 was = C(Dos, -126, _r[D1] = dir), q = C(Sys, -552, _r[A1] = (u32)"libs/iffparse.library", _r[D0] = 0);
    if (q)
        C(Sys, -414, _r[A1] = q);
    C(Dos, -90, _r[D1] = C(Dos, -126, _r[D1] = was));
    ok("library here", dir && q, dir, q);
    /* WeighTAMatch, as AmigaOS 3.2 weighs */
    static const struct { u16 y; u8 s, f; } w[][2] = { { { 8, 0, 0 }, { 8, 0, 0 } }, { { 8, 0, 0 }, { 6, 0, 0 } },
        { { 8, 0, 0 }, { 9, 0, 0 } }, { { 8, 7, 0 }, { 8, 0, 0 } }, { { 8, 0, 0 }, { 8, 7, 0 } }, { { 8, 1, 0 }, { 7, 2, 0 } },
        { { 8, 0, 4 }, { 8, 0, 0 } }, { { 8, 0, 64 }, { 8, 0, 32 } }, { { 8, 0, 32 }, { 8, 0, 64 } } };
    static const s16 want[] = { 32767, 32703, 32639, 32739, 29183, 32219, 0, 0, 32767 };
    int good = 1;
    for (u32 i = 0; i < sizeof want / 2; i++) {
        struct { u32 n; u16 y; u8 s, f; } a = { 0, w[i][0].y, w[i][0].s, w[i][0].f }, b = { 0, w[i][1].y, w[i][1].s, w[i][1].f };
        s16 r = (s16)C(Gfx, -804, _r[A0] = (u32)&a, _r[A1] = (u32)&b);
        if (r != want[i])
            good = 0, k = i, v = (u32)r;
    }
    ok("font weights", good, k, v);
    /* a window not stored yet: the front screen's ViewPort, never 0 */
    u32 vf = C(Int, -300, _r[A0] = 0);
    ok("no window", vf == *(u32 *)((u8 *)Int + 60) + 44, vf, 0);
    /* a user Copper list: a full block goes on in the next; freed with its ViewPort */
    u32 ucl[3] = { 0, 0, 0 };
    static u8 vp[40];
    u32 cl = C(Gfx, -594, _r[A0] = (u32)ucl, _r[D0] = 2);
    for (u32 i = 0; i < 3; i++) {
        C(Gfx, -378, _r[A1] = (u32)ucl, _r[D0] = i, _r[D1] = 0), C(Gfx, -366, _r[A1] = (u32)ucl);
        C(Gfx, -372, _r[A1] = (u32)ucl, _r[D0] = 0x180, _r[D1] = i), C(Gfx, -366, _r[A1] = (u32)ucl);
    }
    u32 nx = cl ? *(u32 *)cl : 0;
    const u16 *in = nx ? *(const u16 **)(nx + 12) : 0;
    good = cl && ucl[1] == cl && nx && *(u16 *)(cl + 28) == 2 && in[0] == 1 && in[1] == 1 && in[3] == 0 && in[4] == 0x180 && in[5] == 1;
    *(u32 *)(vp + 20) = (u32)ucl;
    C(Gfx, -540, _r[A0] = (u32)vp);
    ok("user copper", good && !*(u32 *)(vp + 20) && !ucl[1], cl, nx);
}

extern void hook_put(void);             /* ggadc.S */
static void check_locale(void)
{
    void *Loc = lib("locale.library");
    if (!Loc) {
        pr("ggfx: locale BAD no library\n", 0, 0, 0, 0);
        return;
    }
    u8 *l = (u8 *)C(Loc, -156, _r[A0] = 0);                             /* OpenLocale */
    const char *mon = l ? (const char *)C(Loc, -78, _r[A0] = (u32)l, _r[D0] = 2) : 0;   /* GetLocaleStr DAY_2 */
    u32 cat = C(Loc, -150, _r[A0] = (u32)l, _r[A1] = (u32)"ggfx.catalog", _r[A2] = 0);
    const char *def = (const char *)C(Loc, -72, _r[A0] = cat, _r[D0] = 5, _r[A1] = (u32)"built in");
    static char out[64];
    static u32 hook[5];
    hook[2] = (u32)hook_put, hook[4] = (u32)out;
    u32 ds[3] = { 17872, 12 * 60 + 45, 0 };                             /* 2026-12-07 12:45 */
    C(Loc, -60, _r[A0] = (u32)l, _r[A1] = (u32)"%A %d-%b-%Y %H:%M", _r[A2] = (u32)ds, _r[A3] = (u32)hook);
    int fd_ok = seq(out, "Monday 07-Dec-2026 12:45");
    hook[4] = (u32)out;
    u32 args[2] = { 42, (u32)"x" };
    C(Loc, -66, _r[A0] = (u32)l, _r[A1] = (u32)"%ld-%s", _r[A2] = (u32)args, _r[A3] = (u32)hook);
    int fs_ok = seq(out, "42-x");
    hook[4] = (u32)out;
    u32 ds2[3] = { 17872, 13 * 60 + 5, 0 };
    C(Loc, -60, _r[A0] = (u32)l, _r[A1] = (u32)"%q/%Q", _r[A2] = (u32)ds2, _r[A3] = (u32)hook);
    fs_ok = fs_ok && seq(out, "13/1");          /* %q the 24-hour hour, %Q the 12-hour one (the autodoc) */
    u32 up = C(Loc, -54, _r[A0] = (u32)l, _r[D0] = 0xE4);              /* ConvToUpper: a-umlaut */
    s32 cmp = (s32)C(Loc, -180, _r[A0] = (u32)l, _r[A1] = (u32)"abc", _r[A2] = (u32)"ABD", _r[D0] = 3, _r[D1] = 1);
    ok("locale", mon && seq(mon, "Monday") && !cat && seq(def, "built in") && fd_ok && fs_ok && up == 0xC4 && cmp < 0,
       (u32)fd_ok, (u32)fs_ok);
    if (!fd_ok)
        pr("ggfx: formatdate gave %s\n", (u32)out, 0, 0, 0);
    C(Loc, -42, _r[A0] = (u32)l);
}

int gmain(void)
{
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));
    Dos = lib("dos.library");
    Int = lib("intuition.library");
    Gfx = lib("graphics.library");
    Lay = lib("layers.library");
    Icon = lib("icon.library");
    Key = lib("keymap.library");
    if (!Dos || !Int || !Gfx || !Lay || !Icon || !Key) {
        if (Dos)
            pr("ggfx: a library is missing %lx %lx %lx\n", (u32)Lay, (u32)Icon, (u32)Key, 0);
        return 20;
    }
    static u8 sd[346];
    u32 g = C(Int, -426, _r[A0] = (u32)sd, _r[D0] = 346, _r[D1] = 1, _r[A1] = 0);   /* GetScreenData */
    ok("screendata", g && *(u16 *)(sd + 12) >= 320 && *(u32 *)(sd + 40) && *(u32 *)(sd + 22) &&
       *(u16 *)(sd + 76) & 0x8000, g, *(u16 *)(sd + 12));
    u32 idcmp = 0x200 | 0x2000000;      /* CLOSEWINDOW, CHANGEWINDOW */
    u32 wt[] = { TAG(1), 300, TAG(2), 40, TAG(0x13), 200, TAG(0x14), 100, TAG(0xB), (u32)"ggfx", TAG(7), idcmp,
                 TAG(0x1F), 1, TAG(0x20), 1, TAG(0x21), 1, TAG(0x2E), 1, 0 };   /* InnerWidth/Height, GZZ */
    u8 *w = (u8 *)C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt);
    if (!w) {
        pr("ggfx: no window\n", 0, 0, 0, 0);
        return 20;
    }
    void *rp = *(void **)(w + 50);
    bm = *(u8 **)((u8 *)rp + 4);
    bl = *(u8 *)(w + 54), bt = *(u8 *)(w + 55);
    void *ly = *(void **)(w + 124);
    pr("ggfx: open %ld %ld %ld %ld\n", *(u16 *)(w + 112), *(u16 *)(w + 114), (u32)bl, (u32)bt);
    /* the GZZ origin and clip: (0, 0) the inside's corner; a fill past the inside leaves the border alone */
    apen(rp, 3);
    rect(rp, 0, 0, 9, 9);
    int b0 = cpen(bl - 1, bt + 5);
    rect(rp, -5, 20, 4, 24);
    ok("gzz", pen(0, 0) == 3 && pen(9, 9) == 3 && cpen(bl - 1, bt + 22) == b0 && pen(0, 22) == 3 &&
       *(u32 *)(w + 58) && *(void **)(w + 58) != rp && *(u16 *)(w + 112) == 200 && *(u8 **)((u8 *)rp + 0) == ly,
       (u32)pen(0, 0), (u32)cpen(bl - 1, bt + 22));
    rect(rp, 0, 0, 199, 99);            /* (a clean inside in pen 3) */
    /* Area: a square with its outline in pen 1, an ellipse */
    static u8 abuf[5 * 20];
    static u8 ai[24], tr[8];
    u32 ras = C(Gfx, -492, _r[D0] = 200, _r[D1] = 100);                 /* AllocRaster */
    C(Gfx, -282, _r[A0] = (u32)ai, _r[A1] = (u32)abuf, _r[D0] = 20);    /* InitArea */
    u32 trr = C(Gfx, -468, _r[A0] = (u32)tr, _r[A1] = ras, _r[D0] = 200 / 8 * 100);  /* InitTmpRas */
    *(u32 *)((u8 *)rp + 16) = (u32)ai, *(u32 *)((u8 *)rp + 12) = trr;
    apen(rp, 2);
    C(Gfx, -978, _r[A0] = (u32)rp, _r[D0] = 1);                         /* SetOutlinePen */
    C(Gfx, -252, _r[A1] = (u32)rp, _r[D0] = 10, _r[D1] = 20);           /* AreaMove */
    C(Gfx, -258, _r[A1] = (u32)rp, _r[D0] = 40, _r[D1] = 20);
    C(Gfx, -258, _r[A1] = (u32)rp, _r[D0] = 40, _r[D1] = 50);
    C(Gfx, -258, _r[A1] = (u32)rp, _r[D0] = 10, _r[D1] = 50);
    s32 ae = (s32)C(Gfx, -264, _r[A1] = (u32)rp);                       /* AreaEnd */
    C(Gfx, -186, _r[A1] = (u32)rp, _r[D0] = 100, _r[D1] = 50, _r[D2] = 20, _r[D3] = 10);   /* AreaEllipse */
    s32 ae2 = (s32)C(Gfx, -264, _r[A1] = (u32)rp);
    ok("area", trr == (u32)tr && ae == 0 && ae2 == 0 && pen(25, 35) == 2 && pen(10, 35) == 1 && pen(25, 20) == 1 &&
       pen(9, 35) == 3 && pen(100, 50) == 2 && pen(100, 65) == 3 && pen(80, 50) == 1,
       (u32)pen(25, 35), (u32)pen(10, 35));
    *(u16 *)((u8 *)rp + 32) &= (u16)~8u;    /* (the outline off again: RastPort Flags AREAOUTLINE) */
    /* a clip region of two rectangles: a fill across both leaves the gap between them */
    u8 *rg = (u8 *)C(Gfx, -516);
    s16 r1[4] = { 0, 60, 49, 79 }, r2[4] = { 100, 60, 149, 79 };
    C(Gfx, -510, _r[A0] = (u32)rg, _r[A1] = (u32)r1);
    C(Gfx, -510, _r[A0] = (u32)rg, _r[A1] = (u32)r2);
    u32 old = C(Lay, -174, _r[A0] = (u32)ly, _r[A1] = (u32)rg);
    apen(rp, 1);
    rect(rp, 0, 60, 149, 79);
    C(Lay, -174, _r[A0] = (u32)ly, _r[A1] = old);
    ok("region", rg && pen(10, 70) == 1 && pen(75, 70) == 3 && pen(120, 70) == 1 && pen(160, 70) == 3,
       (u32)pen(75, 70), (u32)pen(120, 70));
    C(Gfx, -534, _r[A0] = (u32)rg);
    /* BltTemplate: 0xF0F0 in pen 2, JAM1 */
    static const u16 tpl[2] = { 0xF0F0, 0xF0F0 };
    apen(rp, 2);
    C(Gfx, -354, _r[A1] = (u32)rp, _r[D0] = 0);                         /* SetDrMd JAM1 */
    C(Gfx, -36, _r[A0] = (u32)tpl, _r[D0] = 0, _r[D1] = 2, _r[A1] = (u32)rp, _r[D2] = 160, _r[D3] = 5, _r[D4] = 16,
      _r[D5] = 2);
    ok("template", pen(160, 5) == 2 && pen(163, 6) == 2 && pen(164, 5) == 3 && pen(168, 6) == 2, (u32)pen(160, 5),
       (u32)pen(164, 5));
    /* ClipBlit: the square copied 50 to the right */
    C(Gfx, -552, _r[A0] = (u32)rp, _r[D0] = 10, _r[D1] = 20, _r[A1] = (u32)rp, _r[D2] = 60, _r[D3] = 20, _r[D4] = 31,
      _r[D5] = 31, _r[D6] = 0xC0);
    ok("clipblit", pen(75, 35) == 2 && pen(60, 35) == 1 && pen(59, 35) == 3, (u32)pen(75, 35), (u32)pen(60, 35));
    /* again with the source and the destination at the same bit offset (the byte copy) */
    C(Gfx, -552, _r[A0] = (u32)rp, _r[D0] = 0, _r[D1] = 20, _r[A1] = (u32)rp, _r[D2] = 128, _r[D3] = 20, _r[D4] = 32,
      _r[D5] = 31, _r[D6] = 0xC0);
    ok("clipblit bytes", pen(140, 35) == 2 && pen(138, 35) == 1 && pen(137, 35) == 3, (u32)pen(140, 35),
       (u32)pen(138, 35));
    /* ScrollRaster: up by 10; the strip left at the bottom in BgPen */
    C(Gfx, -348, _r[A1] = (u32)rp, _r[D0] = 0);                         /* SetBPen 0 */
    C(Gfx, -396, _r[A1] = (u32)rp, _r[D0] = 0, _r[D1] = 10, _r[D2] = 0, _r[D3] = 0, _r[D4] = 199, _r[D5] = 99);
    ok("scroll", pen(25, 25) == 2 && pen(25, 95) == 0 && cpen(bl - 1, bt + 95) == b0, (u32)pen(25, 25),
       (u32)pen(25, 95));
    C(Gfx, -498, _r[A0] = ras, _r[D0] = 200, _r[D1] = 100);
    check_big();
    check_shapes();
    check_cgx((u8 *)rp);
    check_lines(rp);
    check_ownfont((u8 *)rp);
    check_blocks();
    check_icon();
    check_keys();
    check_dos();
    check_interleaved();
    check_23();
    check_locale();
    /* MoveWindow: CHANGEWINDOW at the new place */
    s16 x0 = *(s16 *)(w + 4), y0 = *(s16 *)(w + 6);
    C(Int, -168, _r[A0] = (u32)w, _r[D0] = 40, _r[D1] = 20);
    u8 *port = *(u8 **)(w + 86);
    int run = 1, moved = 0;
    while (run) {
        C(Sys, -384, _r[A0] = (u32)port);
        u8 *m;
        while ((m = (u8 *)C(Sys, -372, _r[A0] = (u32)port))) {
            u32 cls = *(u32 *)(m + 20);
            C(Sys, -378, _r[A1] = (u32)m);
            if (cls == 0x2000000 && !moved) {
                moved = 1;
                pr("ggfx: moved %ld %ld (from %ld %ld)\n", (u32)*(s16 *)(w + 4), (u32)*(s16 *)(w + 6), (u32)x0, (u32)y0);
                C(Int, -306, _r[A0] = (u32)w);  /* WindowToBack, then WindowToFront */
                C(Int, -312, _r[A0] = (u32)w);
                pr("ggfx: ready\n", 0, 0, 0, 0);
            }
            if (cls == 0x200)
                run = 0;
        }
    }
    C(Int, -72, _r[A0] = (u32)w);
    pr("ggfx: end\n", 0, 0, 0, 0);
    return 0;
}
