/* SPDX-License-Identifier: GPL-2.0-only */
/* The whole-machine mode's layers.library (docs/d29-zine.md 16.25): layers on the program's own BitMaps and the rest of
 * graphics' drawing, the window mode's own files (glayer.c, garea.c, gdraw.c, gimage.c, gmore.c, gutil.c, g47.c, bdraw.c) built
 * once more, with what they ask of the runtime given here. Read by zine beside the program (LIBS:) and loaded when the
 * program opens layers.library or first makes one of these calls (blob.c zb_late): the others pay nothing for it. The
 * CPU draws, so the blitter is waited for before each call. */
#include "../guest.h"

extern u8 *zl_sys, *zl_dos;
u32 zl_call(void *base, s32 lvo, u32 *r);
#define D(n) (n)
#define A(n) (8 + (n))

struct gstate G;
const struct zs_ops *gx_zs;                    /* no screens of the runtime's */
const struct cx_ops *gx_cx;            /* (no graphics card's BitMaps) */
u16 gx_pens[12];                        /* the window's background is pen 0 */
int gx_covered = 1;                     /* (zd_enter then calls gx_uncover) */
int gx_depth = 1;                       /* (GetRPAttrsA of a RastPort without a BitMap) */

zu32 zx_AllocMem(zu32 n, zu32 f) { u32 r[14] = { [D(0)] = n, [D(1)] = f }; return zl_call(zl_sys, -198, r); }
void zx_FreeMem(zu32 p, zu32 n) { u32 r[14] = { [A(1)] = p, [D(0)] = n }; zl_call(zl_sys, -210, r); }
u32 gx_alloc(u32 n, u32 f) { return zx_AllocMem(n, f); }
zu32 c_TypeOfMem(zu32 a) { (void)a; return MEMF_PUBLIC; }      /* (a check of a guest's pixels: the machine is the program's) */
void *zmemset(void *d, int c, zu32 n) { return memset(d, c, n); }

u32 g_AllocBitMap(u32 w, u32 h, u32 depth, u32 fl, u8 *fr)
{
    u32 r[14] = { [D(0)] = w, [D(1)] = h, [D(2)] = depth, [D(3)] = fl, [A(0)] = (u32)fr };
    return zl_call(G.gfx, -918, r);
}
void g_FreeBitMap(u8 *bm) { u32 r[14] = { [A(0)] = (u32)bm }; zl_call(G.gfx, -924, r); }

/* the program's own blits may still run: before anything is drawn or read. A frame's 313 lines are 20 ms: WaitBlit has its
 * own end (blob.c) */
static void blitter(void) { u32 r[14] = { 0 }; zl_call(G.gfx, -228, r); }
struct gw *gx_gw_of_layer(u8 *ly) { (void)ly; blitter(); return 0; }    /* (no window's layer; asked at every drawing) */
void gx_uncover(u8 *ly) { (void)ly; blitter(); }
int gx_barred;                          /* (no screens here: 23.51) */
int gx_top(const u8 *ly, const u8 *bm) { (void)ly, (void)bm; return 0; }
void gx_under(const u8 *bm, int on) { (void)bm, (void)on; }
void gx_drew(u8 *rp, int x0, int y0, int x1, int y1) { (void)rp, (void)x0, (void)y0, (void)x1, (void)y1; }
int gx_dot(u8 *rp, int x, int y) { (void)rp, (void)x, (void)y; return 1; }
void gx_drew_bm(u8 *bm, int x0, int y0, int x1, int y1) { (void)bm, (void)x0, (void)y0, (void)x1, (void)y1; }
void gx_say(const char *f, ...)         /* the text as it is, "ZINE: " before it (no numbers in this mode's) */
{
    u32 n = 0, o[14] = { 0 };
    u32 fh = zl_call(zl_dos, -60, o);   /* Output */
    while (f[n])
        n++;
    const char *t[3] = { "ZINE: ", f, "\n" };
    u32 l[3] = { 6, n, 1 };
    for (int i = 0; fh && i < 3; i++) {
        u32 r[14] = { [D(1)] = fh, [D(2)] = (u32)t[i], [D(3)] = l[i] };
        zl_call(zl_dos, -48, r);        /* Write */
    }
}

s32 g_BltBitMap(const u8 *s, s16 sx, s16 sy, u8 *d, s16 dx, s16 dy, s16 w, s16 h, u8 mt, u8 mask, u8 *tmp);
s32 t_BltBitMap(const u8 *s, s16 sx, s16 sy, u8 *d, s16 dx, s16 dy, s16 w, s16 h, u8 mt, u8 mask, u8 *tmp)
{
    blitter();
    return g_BltBitMap(s, sx, sy, d, dx, dy, w, h, mt, mask, tmp);
}

/* AddFont(font a1), RemFont(font a1): on and off the list OpenFont looks through (the default font stays) */
void t_AddFont(u8 *tf)
{
    u32 r[14] = { [A(0)] = (u32)G.gfx + ZO_GfxBase_TextFonts, [A(1)] = (u32)tf };
    if (tf)
        zl_call(zl_sys, -246, r);       /* AddTail */
}
void t_RemFont(u8 *tf)
{
    u32 r[14] = { [A(1)] = (u32)tf };
    if (tf && tf != zd_topaz)
        zl_call(zl_sys, -252, r);       /* Remove */
}

/* gimage.c's: OpenFont; the BOOPSI images of an Image chain are left out (no classes in this mode) */
u32 g_OpenFont(const u8 *ta) { u32 r[14] = { [A(0)] = (u32)ta }; return zl_call(G.gfx, -72, r); }
size_t strlen(const char *s) { const char *p = s; while (*p) p++; return (size_t)(p - s); }
u8 *gx_dri_rp(u8 *rp) { (void)rp; return 0; }
u32 gx_dometh(u8 *obj, const u32 *msg) { (void)obj, (void)msg; return 0; }

struct tl_call { s32 lvo; void (*fn)(void); };
extern const struct tl_call tl_table[], tl_itable[];
static void put(u8 *lib, const struct tl_call *t)
{
    for (; lib && t->fn; t++) {
        u32 r[14] = { [A(1)] = (u32)lib, [A(0)] = (u32)t->lvo, [D(0)] = (u32)t->fn };
        zl_call(zl_sys, -420, r);       /* SetFunction */
    }
}
void tl_setup(void)                     /* at the library's initialisation: the calls into graphics' and Intuition's slots */
{
    u32 o[14] = { [A(1)] = (u32)"graphics.library", [D(0)] = 0 };
    G.exec = zl_sys;
    G.gfx = (u8 *)zl_call(zl_sys, -552, o);
    if (!G.gfx)
        return;
    zd_topaz = (u8 *)P32(G.gfx, ZO_GfxBase_DefaultFont);
    put(G.gfx, tl_table);
    u32 i[14] = { [A(1)] = (u32)"intuition.library", [D(0)] = 0 };
    put((u8 *)zl_call(zl_sys, -552, i), tl_itable);
}
