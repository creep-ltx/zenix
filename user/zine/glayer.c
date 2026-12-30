/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's layers (DESIGN D57, docs/d57-zine-guest.md 14.3): the drawing primitives' origin and clip
 * (bdraw.c's zd_clip) from a RastPort's layer, graphics' regions, and the small layers.library a window's canvas needs
 * (InstallClipRegion, the locks as counters). Every window has a canvas of its own, so no other window ever overlaps
 * it: a layer here is a rectangle of the canvas (the whole window, or a GimmeZeroZero window's inside) and the program's
 * clip region inside it. Written from the RKRM (Libraries: "Layers Library", "Graphics Primitives": regions) and the
 * autodocs, with the NDK 3.2's names and numbers (Layer, Region, RegionRectangle); never from AmigaOS code. */
#include "guest.h"

#define LY_bounds 16                    /* MinX, MinY, MaxX, MaxY (the canvas's) */
#define RG_bounds 0                     /* struct Region: bounds, then the first RegionRectangle at 8 */
#define RG_First 8
#define RG_SIZEOF 12
#define RR_Next 0                       /* struct RegionRectangle: Next, Prev, bounds (relative to the region's Min) */
#define RR_Prev 4
#define RR_bounds 8
#define RR_SIZEOF 16

/* the layers a program made itself (22.18), chained through a field of the Layer that is reserved */
#define LY_mine 24
static u8 *mine;
int gx_layer_ok(u8 *ly)
{
    for (u8 *l = mine; ly && l; l = (u8 *)P32(l, LY_mine))
        if (l == ly)
            return 2;
    return gx_gw_of_layer(ly) != 0;
}

struct zdclip zd_clip = { 0, 0, 0, 0, 0x7FFF, 0x7FFF, 0 };

/* zd_enter (bdraw.c's primitives): the layer's place and bounds, or none (a RastPort on a BitMap of the program's) */
void zd_enter(u8 *rp)
{
    if (zd_clip.fixed)
        return;
    u8 *ly = rp ? (u8 *)P32(rp, RP_Layer) : 0;
    if (!gx_layer_ok(ly)) {
        zd_clip = (struct zdclip){ 0, 0, 0, 0, 0x7FFF, 0x7FFF, 0 };
        if (gx_barred && rp)
            zd_clip.y0 = gx_top(0, (u8 *)P32(rp, RP_BitMap));
        return;
    }
    if (LY_SBM(ly) && P32(rp, RP_BitMap) == P32(ly, 32)) {  /* (29.1) the whole of the program's BitMap */
        gx_sbm_take(ly);
        zd_clip = (struct zdclip){ 0, 0, 0, 0, 0x7FFF, 0x7FFF, 0 };
        return;
    }
    if (gx_covered)
        gx_uncover(ly);
    zd_clip.dx = (s16)LY_X0(ly), zd_clip.dy = (s16)LY_Y0(ly);
    zd_clip.x0 = S16(ly, LY_bounds), zd_clip.y0 = S16(ly, LY_bounds + 2);
    zd_clip.x1 = S16(ly, LY_bounds + 4), zd_clip.y1 = S16(ly, LY_bounds + 6);
    if (gx_barred) {                    /* (23.51) the screen's title bar in front of it */
        s32 t = gx_top(ly, (u8 *)P32(rp, RP_BitMap));
        if (zd_clip.y0 < t)
            zd_clip.y0 = t;
    }
}

/* ---- one drawing call, once per rectangle of the layer's clip region (gl_begin, gl_rect, gl_end) ---- */
static s16 cr[NCR][4];
static int ncr;
int gl_seen;
static u8 *under;                       /* the BitMap whose lines under the title bar are being drawn, or 0 */
int gl_begin(u8 *rp)
{
    zd_clip.fixed = 0;
    zd_enter(rp);
    u8 *ly = rp ? (u8 *)P32(rp, RP_Layer) : 0;
    u8 *rg = gx_layer_ok(ly) ? (u8 *)P32(ly, LY_ClipRegion) : 0;
    ncr = 0;
    s32 top = gx_barred && rp ? gx_top(gx_layer_ok(ly) ? ly : 0, (u8 *)P32(rp, RP_BitMap)) : 0;
    if (top)                            /* (all of it here, divided below) */
        zd_clip.y0 = gx_layer_ok(ly) ? S16(ly, LY_bounds + 2) : 0;
    if (!rg) {
        cr[0][0] = zd_clip.x0, cr[0][1] = zd_clip.y0, cr[0][2] = zd_clip.x1, cr[0][3] = zd_clip.y1;
        ncr = 1;
    } else {
        s32 ox = zd_clip.dx + S16(rg, RG_bounds), oy = zd_clip.dy + S16(rg, RG_bounds + 2);
        u8 *r = (u8 *)P32(rg, RG_First);
        static u8 said;
        for (u32 k = 0; r && k < 100000; k++, r = (u8 *)P32(r, RR_Next)) {
            s32 a = ox + S16(r, RR_bounds), b = oy + S16(r, RR_bounds + 2);
            s32 c = ox + S16(r, RR_bounds + 4), d = oy + S16(r, RR_bounds + 6);
            if (a < zd_clip.x0) a = zd_clip.x0;
            if (b < zd_clip.y0) b = zd_clip.y0;
            if (c > zd_clip.x1) c = zd_clip.x1;
            if (d > zd_clip.y1) d = zd_clip.y1;
            if (a > c || b > d)
                continue;
            if (ncr == NCR) {
                if (!said++)
                    gx_say("a clip region of more than %d rectangles: drawn clipped to the first %d", NCR, NCR);
                break;
            }
            cr[ncr][0] = (s16)a, cr[ncr][1] = (s16)b, cr[ncr][2] = (s16)c, cr[ncr][3] = (s16)d;
            ncr++;
        }
    }
    if (!ncr) {                         /* nothing to draw on: the call still runs (the pen moves), clipped to nothing */
        cr[0][0] = 1, cr[0][1] = 1, cr[0][2] = 0, cr[0][3] = 0;
        ncr = 1;
    }
    gl_seen = ncr;
    under = 0;
    for (int i = 0; top && i < gl_seen; i++) {      /* (23.51) what is under the title bar: into the window's own canvas */
        if (cr[i][1] >= top || cr[i][1] > cr[i][3])
            continue;
        if (ncr < NCR) {
            cr[ncr][0] = cr[i][0], cr[ncr][1] = cr[i][1], cr[ncr][2] = cr[i][2];
            cr[ncr][3] = cr[i][3] < top ? cr[i][3] : (s16)(top - 1);
            ncr++;
        }
        cr[i][1] = (s16)top;
        if (cr[i][3] < top)
            cr[i][0] = 1, cr[i][1] = 1, cr[i][2] = 0, cr[i][3] = 0;
        under = (u8 *)P32(rp, RP_BitMap);
    }
    zd_clip.fixed = 1;
    return ncr;
}
void gl_rect(int i)
{
    zd_clip.x0 = cr[i][0], zd_clip.y0 = cr[i][1], zd_clip.x1 = cr[i][2], zd_clip.y1 = cr[i][3];
    if (under && i == gl_seen)
        gx_under(under, 1);
}
void gl_end(void)
{
    zd_clip.fixed = 0;
    if (under && ncr > gl_seen)
        gx_under(under, 0);
    under = 0;
}

/* ---- regions: kept as the NDK's list of disjoint rectangles, worked on as absolute ones ---- */
struct rl { s32 n, cap; s32 (*r)[4]; };
static int rl_add(struct rl *l, s32 a, s32 b, s32 c, s32 d)
{
    if (a > c || b > d)
        return 0;
    if (l->n == l->cap) {
        s32 cap = l->cap ? l->cap * 2 : 16;
        s32 (*nr)[4] = (s32 (*)[4])gx_alloc((u32)cap * 16, MEMF_PUBLIC);
        if (!nr)
            return -1;
        if (l->r) {
            memcpy(nr, l->r, (u32)l->n * 16);
            zx_FreeMem((u32)l->r, (u32)l->cap * 16);
        }
        l->r = nr, l->cap = cap;
    }
    s32 *r = l->r[l->n++];
    r[0] = a, r[1] = b, r[2] = c, r[3] = d;
    return 0;
}
static void rl_free(struct rl *l)
{
    if (l->r)
        zx_FreeMem((u32)l->r, (u32)l->cap * 16);
    l->r = 0, l->n = l->cap = 0;
}
/* x minus y: up to four pieces into out */
static int rl_sub(struct rl *out, const s32 *x, const s32 *y)
{
    if (y[0] > x[2] || y[2] < x[0] || y[1] > x[3] || y[3] < x[1])
        return rl_add(out, x[0], x[1], x[2], x[3]);
    s32 t = x[1] > y[1] ? x[1] : y[1], b = x[3] < y[3] ? x[3] : y[3];
    if (rl_add(out, x[0], x[1], x[2], y[1] - 1) < 0 || rl_add(out, x[0], y[3] + 1, x[2], x[3]) < 0 ||
        rl_add(out, x[0], t, y[0] - 1, b) < 0 || rl_add(out, y[2] + 1, t, x[2], b) < 0)
        return -1;
    return 0;
}
static int rl_get(const u8 *rg, struct rl *l)
{
    *l = (struct rl){ 0, 0, 0 };
    s32 ox = S16(rg, RG_bounds), oy = S16(rg, RG_bounds + 2);
    const u8 *r = (const u8 *)P32(rg, RG_First);
    for (u32 k = 0; r && k < 100000; k++, r = (const u8 *)P32(r, RR_Next))
        if (rl_add(l, ox + S16(r, RR_bounds), oy + S16(r, RR_bounds + 2), ox + S16(r, RR_bounds + 4),
                   oy + S16(r, RR_bounds + 6)) < 0)
            return -1;
    return 0;
}
static void rg_clear(u8 *rg)
{
    u8 *r = (u8 *)P32(rg, RG_First);
    for (u32 k = 0; r && k < 100000; k++) {
        u8 *nx = (u8 *)P32(r, RR_Next);
        zx_FreeMem((u32)r, RR_SIZEOF);
        r = nx;
    }
    memset(rg, 0, RG_SIZEOF);
}
/* the list l written back as the region's rectangles; l freed */
static int rg_put(u8 *rg, struct rl *l)
{
    u8 *first = 0, *prev = 0;           /* the new rectangles first: the region as it was if they cannot be made */
    for (s32 i = 0; i < l->n; i++) {
        u8 *r = (u8 *)gx_alloc(RR_SIZEOF, MEMF_PUBLIC | MEMF_CLEAR);
        if (!r) {
            for (u8 *q = first; q;) {
                u8 *nx = (u8 *)P32(q, RR_Next);
                zx_FreeMem((u32)q, RR_SIZEOF);
                q = nx;
            }
            rl_free(l);
            return -1;
        }
        P32(r, RR_Prev) = (u32)prev;
        if (prev)
            P32(prev, RR_Next) = (u32)r;
        else
            first = r;
        prev = r;
    }
    rg_clear(rg);
    s32 a = 0x7FFF, b = 0x7FFF, c = -0x8000, d = -0x8000;
    for (s32 i = 0; i < l->n; i++) {
        s32 *r = l->r[i];
        if (r[0] < a) a = r[0];
        if (r[1] < b) b = r[1];
        if (r[2] > c) c = r[2];
        if (r[3] > d) d = r[3];
    }
    if (l->n) {
        S16(rg, RG_bounds) = (s16)a, S16(rg, RG_bounds + 2) = (s16)b;
        S16(rg, RG_bounds + 4) = (s16)c, S16(rg, RG_bounds + 6) = (s16)d;
    }
    P32(rg, RG_First) = (u32)first;
    u8 *r = first;
    for (s32 i = 0; i < l->n; i++, r = (u8 *)P32(r, RR_Next)) {
        S16(r, RR_bounds) = (s16)(l->r[i][0] - a), S16(r, RR_bounds + 2) = (s16)(l->r[i][1] - b);
        S16(r, RR_bounds + 4) = (s16)(l->r[i][2] - a), S16(r, RR_bounds + 6) = (s16)(l->r[i][3] - b);
    }
    rl_free(l);
    return 0;
}
static void rect_of(const u8 *rc, s32 *o)
{
    o[0] = S16(rc, 0), o[1] = S16(rc, 2), o[2] = S16(rc, 4), o[3] = S16(rc, 6);
}

u32 g_NewRegion(void) { return gx_alloc(RG_SIZEOF, MEMF_PUBLIC | MEMF_CLEAR); }
void g_ClearRegion(u8 *rg) { if (rg) rg_clear(rg); }
void g_DisposeRegion(u8 *rg)
{
    if (!rg)
        return;
    rg_clear(rg);
    zx_FreeMem((u32)rg, RG_SIZEOF);
}
/* the region's rectangles minus r (ClearRectRegion); x the pieces of r outside them when want_outside (Or, Xor) */
static int cut(struct rl *in, const s32 *r, struct rl *out)
{
    for (s32 i = 0; i < in->n; i++)
        if (rl_sub(out, in->r[i], r) < 0)
            return -1;
    return 0;
}
static int outside(struct rl *in, const s32 *r, struct rl *out)
{
    struct rl p = { 0, 0, 0 };
    if (rl_add(&p, r[0], r[1], r[2], r[3]) < 0)
        return -1;
    for (s32 i = 0; i < in->n; i++) {
        struct rl q = { 0, 0, 0 };
        for (s32 k = 0; k < p.n; k++)
            if (rl_sub(&q, p.r[k], in->r[i]) < 0) {
                rl_free(&p), rl_free(&q);
                return -1;
            }
        rl_free(&p);
        p = q;
    }
    for (s32 k = 0; k < p.n; k++)
        if (rl_add(out, p.r[k][0], p.r[k][1], p.r[k][2], p.r[k][3]) < 0) {
            rl_free(&p);
            return -1;
        }
    rl_free(&p);
    return 0;
}
/* op: 0 Or, 1 And, 2 Xor, 3 Clear (the rectangle out of the region) */
static u32 rect_op(u8 *rg, const s32 *r, int op)
{
    struct rl in, out = { 0, 0, 0 };
    if (!rg || rl_get(rg, &in) < 0)
        return 0;
    int bad = 0;
    if (op == 0) {
        for (s32 i = 0; i < in.n && !bad; i++)
            bad = rl_add(&out, in.r[i][0], in.r[i][1], in.r[i][2], in.r[i][3]);
        bad = bad || outside(&in, r, &out);
    } else if (op == 1) {
        for (s32 i = 0; i < in.n && !bad; i++) {
            s32 *x = in.r[i];
            bad = rl_add(&out, x[0] > r[0] ? x[0] : r[0], x[1] > r[1] ? x[1] : r[1], x[2] < r[2] ? x[2] : r[2],
                         x[3] < r[3] ? x[3] : r[3]);
        }
    } else {
        bad = cut(&in, r, &out);
        if (op == 2 && !bad)
            bad = outside(&in, r, &out);
    }
    rl_free(&in);
    if (bad) {
        rl_free(&out);
        return 0;                       /* out of memory: the region as it was */
    }
    return rg_put(rg, &out) < 0 ? 0 : 1;
}
u32 g_OrRectRegion(u8 *rg, const u8 *rc) { s32 r[4]; if (!rc) return 0; rect_of(rc, r); return rect_op(rg, r, 0); }
void g_AndRectRegion(u8 *rg, const u8 *rc) { s32 r[4]; if (rc) { rect_of(rc, r); rect_op(rg, r, 1); } }
u32 g_XorRectRegion(u8 *rg, const u8 *rc) { s32 r[4]; if (!rc) return 0; rect_of(rc, r); return rect_op(rg, r, 2); }
u32 g_ClearRectRegion(u8 *rg, const u8 *rc) { s32 r[4]; if (!rc) return 0; rect_of(rc, r); return rect_op(rg, r, 3); }
/* region to region (src a0, dst a1): dst changed, src as it was */
static u32 region_op(const u8 *src, u8 *dst, int op)
{
    struct rl s;
    if (!src || !dst || rl_get(src, &s) < 0)
        return 0;
    u32 ok = 1;
    if (op == 1) {                      /* And: every piece of dst that lies in src */
        struct rl d, out = { 0, 0, 0 };
        if (rl_get(dst, &d) < 0) {
            rl_free(&s);
            return 0;
        }
        for (s32 i = 0; i < s.n && ok; i++)
            for (s32 k = 0; k < d.n && ok; k++) {
                s32 *a = s.r[i], *b = d.r[k];
                ok = rl_add(&out, a[0] > b[0] ? a[0] : b[0], a[1] > b[1] ? a[1] : b[1], a[2] < b[2] ? a[2] : b[2],
                            a[3] < b[3] ? a[3] : b[3]) == 0;
            }
        rl_free(&d);
        if (ok)
            ok = rg_put(dst, &out) == 0;
        else
            rl_free(&out);
    } else
        for (s32 i = 0; i < s.n && ok; i++)     /* Or, Xor: rectangle by rectangle (src's are disjoint) */
            ok = rect_op(dst, s.r[i], op);
    rl_free(&s);
    return ok;
}
u32 g_OrRegionRegion(const u8 *s, u8 *d) { return region_op(s, d, 0); }
u32 g_AndRegionRegion(const u8 *s, u8 *d) { return region_op(s, d, 1); }
u32 g_XorRegionRegion(const u8 *s, u8 *d) { return region_op(s, d, 2); }

/* ---- layers.library (built in: a small base, 14.3) ---- */
u32 l_InstallClipRegion(u8 *ly, u8 *rg)
{
    if (!ly)
        return 0;
    u32 old = P32(ly, LY_ClipRegion);
    P32(ly, LY_ClipRegion) = (u32)rg;
    return old;
}
void l_nop(void) {}                     /* LockLayer, UnlockLayer, LockLayerInfo, ...: only the guest's own tasks */
/* LockLayerInfo, LockLayers (25.1): a program that draws into its window's ClipRects itself (DCTelnet 2's renderer) locks
 * first, and finds the window whole in the planes, not what lies over it, until its next wait */
void l_LockAll(void)
{
    if (gx_covered)
        gx_uncover(0);
}
/* ScrollLayer(li a0, layer a1, dx d0, dy d1) (-72): the coordinates moved, nothing drawn; with a
 * SuperBitMap (29.1) another part of it seen */
void l_ScrollLayer(u8 *ly, s32 dx, s32 dy)
{
    if (!ly)
        return;
    if (LY_SBM(ly))
        gx_sbm_take(ly);
    S16(ly, 44) = (s16)(S16(ly, 44) + dx), S16(ly, 46) = (s16)(S16(ly, 46) + dy);
    if (LY_SBM(ly))
        gx_sbm_show(ly, 0, 0, 0x7FFF, 0x7FFF);
}
u32 l_true(void) { return 1; }          /* BeginUpdate: TRUE */

void g_InitRastPort(u8 *rp);
void g_RectFill(u8 *rp, s16 x0, s16 y0, s16 x1, s16 y1);
/* a program's own layers (22.18): NewLayerInfo and Create...Layer on a BitMap of its own give it a RastPort with a
 * place and a clip, which is what programs use them for off the screen. Each layer is a rectangle of the BitMap that
 * may lie past its edges; layers of one Layer_Info do not cover each other (said when a second one overlaps) */
#define LI_top 0
#define LI_SIZEOF 102
#define LY_back 4
#define LY_rp 12
#define LY_Flags 30
#define LY_Info 68
u32 l_NewLayerInfo(void) { return gx_alloc(LI_SIZEOF, MEMF_PUBLIC | MEMF_CLEAR); }
void l_InitLayers(u8 *li) { if (li) zmemset(li, 0, LI_SIZEOF); }
static u32 create(u8 *li, u8 *bm, s32 x0, s32 y0, s32 x1, s32 y1, u32 flags, u8 *super, int behind, u32 hook)
{
    static u8 said;
    if (!li || !bm || x1 < x0 || y1 < y0)
        return 0;
    if (super || (flags & 4)) {         /* LAYERSUPER */
        gx_say("a layer with a super bitmap, which guest mode does not have");
        return 0;
    }
    u8 *l = (u8 *)gx_alloc(LY_SIZEOF + RP_SIZEOF, MEMF_PUBLIC | MEMF_CLEAR), *rp = l + LY_SIZEOF, *last = 0;
    if (!l)
        return 0;
    for (u8 *o = (u8 *)P32(li, LI_top); o; last = o, o = (u8 *)P32(o, LY_back))
        if (x0 <= S16(o, LY_bounds + 4) && x1 >= S16(o, LY_bounds) && y0 <= S16(o, LY_bounds + 6) &&
            y1 >= S16(o, LY_bounds + 2) && !said++)
            gx_say("two of the program's own layers overlap: both are drawn whole");
    S16(l, LY_bounds) = (s16)x0, S16(l, LY_bounds + 2) = (s16)y0, S16(l, LY_bounds + 4) = (s16)x1, S16(l, LY_bounds + 6) = (s16)y1;
    P16(l, LY_Flags) = (u16)flags, P32(l, LY_Info) = (u32)li, P32(l, LY_rp) = (u32)rp;
    g_InitRastPort(rp);
    P32(rp, RP_Layer) = (u32)l, P32(rp, RP_BitMap) = (u32)bm;
    P32(l, LY_mine) = (u32)mine, mine = l;
    if (behind && last)
        P32(last, LY_back) = (u32)l, P32(l, 0) = (u32)last;
    else {
        u8 *top = (u8 *)P32(li, LI_top);
        P32(l, LY_back) = (u32)top, P32(li, LI_top) = (u32)l;
        if (top)
            P32(top, 0) = (u32)l;
    }
    if (hook) {
        P32(l, LY_BackFill) = hook;
        l_DoHookClipRects(hook, rp, 0);
        return (u32)l;
    }
    P8(rp, RP_FgPen) = 0;               /* the backfill: pen 0 */
    g_RectFill(rp, 0, 0, x1 - x0, y1 - y0);
    P8(rp, RP_FgPen) = 1;
    return (u32)l;
}
u32 l_CreateUpfront(u8 *li, u8 *bm, s32 x0, s32 y0, s32 x1, s32 y1, u32 fl, u8 *s) { return create(li, bm, x0, y0, x1, y1, fl, s, 0, 0); }
u32 l_CreateBehind(u8 *li, u8 *bm, s32 x0, s32 y0, s32 x1, s32 y1, u32 fl, u8 *s) { return create(li, bm, x0, y0, x1, y1, fl, s, 1, 0); }
u32 l_UpfrontHook(u8 *li, u8 *bm, s32 x0, s32 y0, s32 x1, s32 y1, u32 fl, u32 h, u8 *s) { return create(li, bm, x0, y0, x1, y1, fl, s, 0, h); }
u32 l_BehindHook(u8 *li, u8 *bm, s32 x0, s32 y0, s32 x1, s32 y1, u32 fl, u32 h, u8 *s) { return create(li, bm, x0, y0, x1, y1, fl, s, 1, h); }
u32 l_DeleteLayer(u8 *l)
{
    if (gx_layer_ok(l) != 2)
        return 0;
    u8 *f = (u8 *)P32(l, 0), *b = (u8 *)P32(l, LY_back), *p = mine;
    P32(f ? f + LY_back : (u8 *)P32(l, LY_Info) + LI_top, 0) = (u32)b;
    if (b)
        P32(b, 0) = (u32)f;
    if (p == l)
        mine = (u8 *)P32(l, LY_mine);
    else {
        while ((u8 *)P32(p, LY_mine) != l)
            p = (u8 *)P32(p, LY_mine);
        P32(p, LY_mine) = P32(l, LY_mine);
    }
    zx_FreeMem((u32)l, LY_SIZEOF + RP_SIZEOF);
    return 1;
}
void l_DisposeLayerInfo(u8 *li)
{
    while (li && P32(li, LI_top) && l_DeleteLayer((u8 *)P32(li, LI_top)))
        ;
    if (li)
        zx_FreeMem((u32)li, LI_SIZEOF);
}
u32 l_WhichLayer(u8 *li, s32 x, s32 y)  /* (of the program's own) */
{
    for (u8 *o = li ? (u8 *)P32(li, LI_top) : 0; o && gx_layer_ok(o) == 2; o = (u8 *)P32(o, LY_back))
        if (x >= S16(o, LY_bounds) && y >= S16(o, LY_bounds + 2) && x <= S16(o, LY_bounds + 4) && y <= S16(o, LY_bounds + 6))
            return (u32)o;
    return 0;
}
