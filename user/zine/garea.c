/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's area fills, ellipses and blits (DESIGN D57, docs/d57-zine-guest.md 14.5): graphics' Area calls,
 * DrawEllipse, BltTemplate, BltBitMap, BltBitMapRastPort, ClipBlit, ScrollRaster, BltClear, AllocRaster, all by the
 * CPU into BitMaps (a window's canvas through its layer: bdraw.c's origin and clip, glayer.c's clip region). Written
 * from the RKRM (Libraries, "Graphics Primitives": area fills, blitter operations) and the graphics autodocs, with the
 * NDK 3.2's names and numbers (AreaInfo, TmpRas, RastPort's AOlPen and AREAOUTLINE); never from AmigaOS code. */
#include "guest.h"
#include "bblit.h"

#define RP_TmpRas 12
#define RP_AreaInfo 16
#define RP_AOlPen 27
#define RP_Flags 32
#define AREAOUTLINE 0x08
#define AI_VctrTbl 0                    /* struct AreaInfo */
#define AI_VctrPtr 4
#define AI_FlagTbl 8
#define AI_FlagPtr 12
#define AI_Count 16
#define AI_MaxCount 18
#define AI_FirstX 20
#define AI_FirstY 22
#define AF_MOVE 0                       /* the runtime's own flags in the program's flag table */
#define AF_DRAW 1
#define AF_ELLIPSE 2                    /* this vector the centre, the next one the radii */

/* ---- the area table (InitArea, AreaMove, AreaDraw, AreaEllipse) ---- */
void g_InitArea(u8 *ai, u8 *buf, s16 max)
{
    if (!ai)
        return;
    P32(ai, AI_VctrTbl) = P32(ai, AI_VctrPtr) = (u32)buf;
    P32(ai, AI_FlagTbl) = P32(ai, AI_FlagPtr) = (u32)buf + (u32)max * 4;
    S16(ai, AI_Count) = 0, S16(ai, AI_MaxCount) = (s16)max;
    S16(ai, AI_FirstX) = S16(ai, AI_FirstY) = 0;
}
static s32 add(u8 *rp, s32 x, s32 y, u8 flag)
{
    u8 *ai = rp ? (u8 *)P32(rp, RP_AreaInfo) : 0;
    if (!ai || S16(ai, AI_Count) >= S16(ai, AI_MaxCount))
        return -1;
    s16 *v = (s16 *)P32(ai, AI_VctrPtr);
    u8 *f = (u8 *)P32(ai, AI_FlagPtr);
    v[0] = (s16)x, v[1] = (s16)y, *f = flag;
    P32(ai, AI_VctrPtr) += 4, P32(ai, AI_FlagPtr) += 1;
    S16(ai, AI_Count)++;
    return 0;
}
s32 g_AreaMove(u8 *rp, s16 x, s16 y)
{
    u8 *ai = rp ? (u8 *)P32(rp, RP_AreaInfo) : 0;
    if (add(rp, x, y, AF_MOVE) < 0)
        return -1;
    S16(ai, AI_FirstX) = (s16)x, S16(ai, AI_FirstY) = (s16)y;
    return 0;
}
s32 g_AreaDraw(u8 *rp, s16 x, s16 y)
{
    u8 *ai = rp ? (u8 *)P32(rp, RP_AreaInfo) : 0;
    if (ai && !S16(ai, AI_Count))       /* a first point without AreaMove starts the polygon */
        return g_AreaMove(rp, x, y);
    return add(rp, x, y, AF_DRAW);
}
s32 g_AreaEllipse(u8 *rp, s16 cx, s16 cy, s16 a, s16 b)
{
    u8 *ai = rp ? (u8 *)P32(rp, RP_AreaInfo) : 0;
    if (!ai || S16(ai, AI_Count) + 2 > S16(ai, AI_MaxCount))
        return -1;
    add(rp, cx, cy, AF_ELLIPSE);
    add(rp, a, b, AF_ELLIPSE);
    return 0;
}

/* ---- the shapes (23.12: measured on AmigaOS 3.2.1; ggfx's areas). An area is filled row by row, even-odd: an edge crosses a
 * row at the first pixel its line (Draw's, in the direction given) has on it, its lowest row left out, and every edge's line
 * belongs to the area too, so a shape of no width is a line. An ellipse crosses each of its rows at its outermost pixels.
 * Every pixel is drawn once (COMPLEMENT, the area pattern) ---- */
struct item { s32 x0, y0, x1, y1; s16 (*sp)[2]; };      /* an edge; with sp an ellipse: its centre, its radii, its rows */
static s32 lim(s32 v) { return v < -16383 ? -16383 : v > 16383 ? 16383 : v; }  /* (run()'s products stay in 32 bits) */
/* edge e's pixels on its row y: from *i, the first its line comes to, to *j */
static void run(const struct item *e, s32 y, s32 *i, s32 *j)
{
    u32 dx = (u32)(e->x1 > e->x0 ? e->x1 - e->x0 : e->x0 - e->x1), dy = (u32)(e->y1 > e->y0 ? e->y1 - e->y0 : e->y0 - e->y1);
    u32 m = (u32)(y > e->y0 ? y - e->y0 : e->y0 - y), a = 0, b = dx;
    if (dx <= dy)
        a = b = dy ? (2 * dx * m + dy) / (2 * dy) : 0;
    else if (dy) {
        if (m)
            a = ((2 * m - 1) * dx + 2 * dy - 1) / (2 * dy);
        if (m < dy)
            b = ((2 * m + 1) * dx + 2 * dy - 1) / (2 * dy) - 1;
    }
    *i = e->x1 > e->x0 ? e->x0 + (s32)a : e->x0 - (s32)a;
    *j = e->x1 > e->x0 ? e->x0 + (s32)b : e->x0 - (s32)b;
}
/* the rows of an ellipse of radii a, b: on row k from the centre the pixels r[k][0] to r[k][1] beside it (and mirrored): the
 * curve followed by its error at each step, exact in integers (A. Zingl, "A Rasterizing Algorithm for Drawing Curves").
 * 0: too large, or no memory */
#define ELL_MAX 8191
static s16 (*ell_rows(s32 a, s32 b))[2]
{
    s16 (*r)[2] = a < 0 || b < 0 || a > ELL_MAX || b > ELL_MAX ? 0 :
                  (s16 (*)[2])gx_alloc(((u32)b + 1) * 4, MEMF_PUBLIC | MEMF_CLEAR);
    if (!r)
        return 0;
    long long a2 = (u32)(a * a), b2 = (u32)(b * b), ex = (1 - 2 * a) * b2, ey = a2, err = a2 + ex;
    s32 x = a, y = 0;
    r[0][1] = (s16)a;
    while (x >= 0 && y <= b) {
        r[y][0] = (s16)x;
        if (!r[y][1])
            r[y][1] = (s16)x;
        long long e2 = 2 * err;
        if (e2 >= ex)
            x--, ex += 2 * b2, err += ex;
        if (e2 <= ey)
            y++, ey += 2 * a2, err += ey;
    }
    return r;
}
static void ell_free(s16 (*r)[2], s32 b) { zx_FreeMem((u32)r, ((u32)b + 1) * 4); }

/* the runs v (nv pairs), sorted and those that touch made one, drawn on row y */
static void runs_draw(u8 *rp, s16 (*v)[2], int nv, s32 y)
{
    for (int i = 1; i < nv; i++) {
        s16 a = v[i][0], b = v[i][1];
        int k = i;
        for (; k > 0 && v[k - 1][0] > a; k--)
            v[k][0] = v[k - 1][0], v[k][1] = v[k - 1][1];
        v[k][0] = a, v[k][1] = b;
    }
    for (int i = 0; i < nv; ) {
        s32 a = v[i][0], b = v[i][1];
        for (i++; i < nv && v[i][0] <= b + 1; i++)
            if (v[i][1] > b)
                b = v[i][1];
        c_RectFillPat(rp, a, y, b, y);
    }
}
static int run_add(s16 (*v)[2], int n, s32 a, s32 b)
{
    v[n][0] = (s16)(a < b ? a : b), v[n][1] = (s16)(a < b ? b : a);
    return n + 1;
}
/* the rows of the n items within the clip; v, c: room for 3 n runs and 2 n crossings */
static void fillpass(u8 *rp, const struct item *it, int n, s32 y0, s32 y1, s16 (*v)[2], s16 *c)
{
    if (y0 < zd_clip.y0 - zd_clip.dy)
        y0 = zd_clip.y0 - zd_clip.dy;
    if (y1 > zd_clip.y1 - zd_clip.dy)
        y1 = zd_clip.y1 - zd_clip.dy;
    for (s32 y = y0; y <= y1; y++) {
        int nv = 0, nc = 0;
        for (const struct item *e = it; e < it + n; e++) {
            s32 i, j, k;
            if (e->sp) {
                k = y > e->y0 ? y - e->y0 : e->y0 - y;
                if (k > e->y1)
                    continue;
                i = e->sp[k][0], j = e->sp[k][1];
                nv = run_add(v, run_add(v, nv, e->x0 - j, e->x0 - i), e->x0 + i, e->x0 + j);
                c[nc++] = (s16)(e->x0 - j), c[nc++] = (s16)(e->x0 + j);
                continue;
            }
            k = e->y0 > e->y1 ? e->y0 : e->y1;
            if (y > k || y < e->y0 + e->y1 - k)
                continue;
            run(e, y, &i, &j);
            nv = run_add(v, nv, i, j);
            if (y < k)
                c[nc++] = (s16)i;
        }
        for (int i = 1; i < nc; i++)    /* (a few crossings a row: insertion sort) */
            for (int k = i; k > 0 && c[k - 1] > c[k]; k--) {
                s16 t = c[k];
                c[k] = c[k - 1], c[k - 1] = t;
            }
        for (int i = 0; i + 1 < nc; i += 2)
            nv = run_add(v, nv, c[i], c[i + 1]);
        runs_draw(rp, v, nv, y);
    }
}
static void ell_draw(u8 *rp, const struct item *e, u8 pen, u8 mode)     /* its outline, each pixel once */
{
    for (s32 k = 0; k <= e->y1; k++)
        for (s32 y = e->y0 - k; ; y = e->y0 + k) {
            s32 i = e->sp[k][0], j = e->sp[k][1];
            zd_line(rp, e->x0 + i, y, e->x0 + j, y, pen, mode);
            if (j && !i)
                i = 1;
            if (j)
                zd_line(rp, e->x0 - i, y, e->x0 - j, y, pen, mode);
            if (y == e->y0 + k)
                break;
        }
}
static void outline(u8 *rp, const struct item *it, int n)
{
    u8 pen = P8(rp, RP_AOlPen), mode = P8(rp, RP_DrawMode) & 2;    /* COMPLEMENT kept, else the pen */
    s16 cx = S16(rp, RP_cp_x), cy = S16(rp, RP_cp_y);
    for (const struct item *e = it; e < it + n; e++)
        if (e->sp)
            ell_draw(rp, e, pen, mode);
        else
            zd_line(rp, e->x0, e->y0, e->x1, e->y1, pen, mode);
    S16(rp, RP_cp_x) = cx, S16(rp, RP_cp_y) = cy;
}
static struct item *edge(struct item *e, s32 x0, s32 y0, s32 x1, s32 y1)
{
    *e = (struct item){ lim(x0), lim(y0), lim(x1), lim(y1), 0 };
    return e + 1;
}
s32 g_AreaEnd(u8 *rp)
{
    u8 *ai = rp ? (u8 *)P32(rp, RP_AreaInfo) : 0;
    if (!ai || !P32(rp, RP_TmpRas))     /* AmigaOS needs its TmpRas: the same answer without one */
        return -1;
    s32 cnt = S16(ai, AI_Count);
    if (cnt <= 0)
        return 0;
    /* a vector is at most an edge, and one more closes its polygon */
    u32 room = 2 * (u32)cnt, size = room * (sizeof(struct item) + 3 * 4 + 2 * 2);
    struct item *it = (struct item *)gx_alloc(size, MEMF_PUBLIC), *e = it;
    if (!it)
        return -1;
    s16 *v = (s16 *)P32(ai, AI_VctrTbl);
    u8 *f = (u8 *)P32(ai, AI_FlagTbl);
    s32 fx = 0, fy = 0, px = 0, py = 0, ok = 0;
    for (s32 i = 0; i < cnt; i++) {
        s32 x = v[2 * i], y = v[2 * i + 1];
        if (f[i] == AF_DRAW) {
            e = edge(e, px, py, x, y);
            px = x, py = y;
            continue;
        }
        if (px != fx || py != fy)       /* the polygon before is closed */
            e = edge(e, px, py, fx, fy);
        fx = px = x, fy = py = y;
        if (f[i] == AF_ELLIPSE && i + 1 < cnt) {
            i++;
            *e = (struct item){ x, y, v[2 * i], v[2 * i + 1], ell_rows(v[2 * i], v[2 * i + 1]) };
            if (e->sp)
                e++;
            else if (v[2 * i] >= 0 && v[2 * i + 1] >= 0)
                ok = -1;
        }
    }
    if (px != fx || py != fy)
        e = edge(e, px, py, fx, fy);
    int n = (int)(e - it);
    s32 x0 = 0x7FFF, y0 = 0x7FFF, x1 = -0x8000, y1 = -0x8000;
    for (e = it; e < it + n; e++) {
        s32 a = e->sp ? e->x0 - e->x1 : e->x0, b = e->sp ? e->x0 + e->x1 : e->x1,
            c = e->sp ? e->y0 - e->y1 : e->y0, d = e->sp ? e->y0 + e->y1 : e->y1;
        x0 = a < x0 ? a : x0, x0 = b < x0 ? b : x0, x1 = a > x1 ? a : x1, x1 = b > x1 ? b : x1;
        y0 = c < y0 ? c : y0, y0 = d < y0 ? d : y0, y1 = c > y1 ? c : y1, y1 = d > y1 ? d : y1;
    }
    s16 (*vr)[2] = (s16 (*)[2])(it + room);
    if (n) {
        GL_EACH(rp, fillpass(rp, it, n, y0, y1, vr, (s16 *)(vr + 3 * room)); if (P16(rp, RP_Flags) & AREAOUTLINE) outline(rp, it, n));
        gx_drew(rp, x0, y0, x1 + 1, y1 + 1);
    }
    for (e = it; e < it + n; e++)
        if (e->sp)
            ell_free(e->sp, e->y1);
    zx_FreeMem((u32)it, size);
    g_InitArea(ai, (u8 *)P32(ai, AI_VctrTbl), S16(ai, AI_MaxCount));
    return ok;
}

/* DrawEllipse(rp a1, cx d0, cy d1, a d2, b d3) (-180): the outline in FgPen */
void g_DrawEllipse(u8 *rp, s16 cx, s16 cy, s16 a, s16 b)
{
    struct item e = { (s16)cx, (s16)cy, (s16)a, (s16)b, rp ? ell_rows((s16)a, (s16)b) : 0 };
    if (!e.sp)
        return;
    s16 px = S16(rp, RP_cp_x), py = S16(rp, RP_cp_y);
    GL_EACH(rp, ell_draw(rp, &e, P8(rp, RP_FgPen), P8(rp, RP_DrawMode)));
    ell_free(e.sp, e.y1);
    S16(rp, RP_cp_x) = px, S16(rp, RP_cp_y) = py;
    gx_drew(rp, e.x0 - e.x1, e.y0 - e.y1, e.x0 + e.x1 + 1, e.y0 + e.y1 + 1);
}

/* InitTmpRas(tmpras a0, buffer a1, size d0) (-468): filled and given back (our fills need no TmpRas) */
u32 g_InitTmpRas(u8 *tr, u32 buf, u32 size)
{
    if (tr)
        P32(tr, 0) = buf, P32(tr, 4) = size;
    return (u32)tr;
}
/* AllocRaster(width d0, height d1) (-492), FreeRaster(p a0, width d0, height d1) (-498): any memory (review 9: the
 * guest's blits are the CPU's), cleared */
#define RASSIZE(w, h) (((u32)((w) + 15) >> 4) * 2 * (h))
u32 g_AllocRaster(u16 w, u16 h)
{
    if (!w || !h)                       /* (no other limit: a picture strip 9600 lines high is real, 23.43) */
        return 0;
    return gx_alloc(RASSIZE(w, h), MEMF_PUBLIC | MEMF_CLEAR);
}
void g_FreeRaster(u32 p, u16 w, u16 h)
{
    if (p && w && h)
        zx_FreeMem(p, RASSIZE(w, h));
}
/* SetOutlinePen(rp a0, pen d0) (-978): the old one; the outline on from now on (as SetOPen) */
u32 g_SetOutlinePen(u8 *rp, u32 pen)
{
    if (!rp)
        return 0;
    u32 old = P8(rp, RP_AOlPen);
    P8(rp, RP_AOlPen) = (u8)pen;
    P16(rp, RP_Flags) |= AREAOUTLINE;
    return old;
}
u32 g_GetOutlinePen(u8 *rp) { return rp ? P8(rp, RP_AOlPen) : 0; }

/* BltClear(mem a1, count d0, flags d1) (-300): bit 1: count is rows << 16 | bytes a row; bit 2: the upper 16 bits of
 * flags are the words written (else 0) */
void g_BltClear(u8 *mem, u32 count, u32 flags)
{
    u32 n = flags & 2 ? (count >> 16) * (count & 0xFFFF) : count;
    u16 w = flags & 4 ? (u16)(flags >> 16) : 0;
    if (!mem)
        return;
    for (u32 i = 0; i + 1 < n; i += 2)
        *(u16 *)(mem + i) = w;
    if (n & 1)
        mem[n - 1] = (u8)(w >> 8);
}

/* ---- blits by the CPU: a rectangle of planes, any minterm (A is all ones, B the source, C the destination) ---- */
static u8 *plane(const u8 *bm, u32 k)  /* 0: no plane (all zeros); -1: all ones (the autodoc) */
{
    return (u8 *)P32(bm, ZO_BitMap_Planes + 4 * k);
}
/* src's rectangle (sx, sy, w, h) onto dst at (dx, dy), each clipped to its BitMap and dst also to x0..x1, y0..y1;
 * through a copy of the source when the two overlap, unless they are the same plane's rows moved up or down (a scroll, 23.37:
 * the rows then go in the order that reads each before it is written). The planes copied */
static s32 blit(const u8 *sbm, s32 sx, s32 sy, const u8 *dbm, s32 dx, s32 dy, s32 w, s32 h, u32 mt, u32 mask,
                s32 cx0, s32 cy0, s32 cx1, s32 cy1)
{
    if (!sbm || !dbm || w <= 0 || h <= 0)
        return 0;
    u32 sbpr = P16(sbm, ZO_BitMap_BytesPerRow), dbpr = P16(dbm, ZO_BitMap_BytesPerRow);
    s32 sw = (s32)zbm_width(sbm), shh = P16(sbm, ZO_BitMap_Rows), dw = (s32)zbm_width(dbm), dh = P16(dbm, ZO_BitMap_Rows);
    if (cx0 < 0) cx0 = 0;
    if (cy0 < 0) cy0 = 0;
    if (cx1 > dw - 1) cx1 = dw - 1;
    if (cy1 > dh - 1) cy1 = dh - 1;
    /* clip: the source to its BitMap, the destination to the clip, each cut applied to both */
    if (sx < 0) dx -= sx, w += sx, sx = 0;
    if (sy < 0) dy -= sy, h += sy, sy = 0;
    if (dx < cx0) sx += cx0 - dx, w -= cx0 - dx, dx = cx0;
    if (dy < cy0) sy += cy0 - dy, h -= cy0 - dy, dy = cy0;
    if (sx + w > sw) w = sw - sx;
    if (sy + h > shh) h = shh - sy;
    if (dx + w - 1 > cx1) w = cx1 - dx + 1;
    if (dy + h - 1 > cy1) h = cy1 - dy + 1;
    if (w <= 0 || h <= 0)
        return 0;
    if (zbm_cx(sbm) || zbm_cx(dbm)) {
        gx_cx->blit(sbm, sx, sy, (u8 *)dbm, dx, dy, w, h, mt, mask);
        return 8;
    }
    struct bb_mt bm = bb_minterm(mt);
    u32 depth = P8(dbm, ZO_BitMap_Depth), sdepth = P8(sbm, ZO_BitMap_Depth);
    s32 n = 0;
    u32 tb = (u32)((sx & 7) + w + 7) / 8;
    u8 *tmp = 0;
    for (u32 k = 0; k < depth && k < 8; k++) {
        u8 *d = plane(dbm, k);
        const u8 *s = k < sdepth ? plane(sbm, k) : 0;
        if (!d || d == (u8 *)-1 || !(mask & (1u << k)))
            continue;
        int ones = s == (const u8 *)-1;
        if (ones)
            s = 0;
        n++;
        const u8 *src = s;
        u32 spr = sbpr;
        s32 bx = sx, by = sy;
        int rows = s == d && sbpr == dbpr && sy != dy, down = rows && dy > sy;
        if (s && !rows && s + (u32)sy * sbpr < d + (u32)(dy + h) * dbpr && d + (u32)dy * dbpr < s + (u32)(sy + h) * sbpr) {
            if (!tmp && !(tmp = (u8 *)gx_alloc(tb * (u32)h, MEMF_PUBLIC)))
                return n;               /* (out of memory: the rest left) */
            for (s32 y = 0; y < h; y++)
                memcpy(tmp + (u32)y * tb, s + (u32)(sy + y) * sbpr + (sx >> 3), tb);
            src = tmp, spr = tb, bx = sx & 7, by = 0;
        }
        for (s32 i = 0; i < h; i++) {   /* 32 pixels at a time (22.6: bit by bit until then) */
            s32 y = down ? h - 1 - i : i;
            bb_row(d + (u32)(dy + y) * dbpr, dx, src ? src + (u32)(by + y) * spr : 0, bx, w, ones ? ~0u : 0, &bm);
        }
    }
    if (tmp)
        zx_FreeMem((u32)tmp, tb * (u32)h);
    return n;
}

/* BltBitMap(src a0, sx d0, sy d1, dst a1, dx d2, dy d3, w d4, h d5, minterm d6, mask d7, temp a2) (-30) */
s32 g_BltBitMap(const u8 *s, s16 sx, s16 sy, u8 *d, s16 dx, s16 dy, s16 w, s16 h, u8 mt, u8 mask, u8 *tmp)
{
    (void)tmp;
    s32 n = blit(s, (s16)sx, (s16)sy, d, (s16)dx, (s16)dy, (s16)w, (s16)h, mt & 0xFF, mask, 0, 0, 0x7FFF, 0x7FFF);
    gx_drew_bm(d, (s16)dx, (s16)dy, (s16)dx + (s16)w, (s16)dy + (s16)h);   /* a window's canvas written directly */
    return n;
}
/* onto a RastPort: through its layer's place and clip (rectangle by rectangle of a clip region) */
static void to_rp(const u8 *s, s32 sx, s32 sy, u8 *rp, s32 dx, s32 dy, s32 w, s32 h, u32 mt)
{
    u8 *bm = rp ? (u8 *)P32(rp, RP_BitMap) : 0;
    if (!bm)
        return;
    u32 mask = P8(rp, RP_Mask);
    int n = gl_begin(rp);
    for (int i = 0; i < n; i++) {
        gl_rect(i);
        blit(s, sx, sy, bm, dx + zd_clip.dx, dy + zd_clip.dy, w, h, mt, mask, zd_clip.x0, zd_clip.y0, zd_clip.x1,
             zd_clip.y1);
    }
    gl_end();
    gx_drew(rp, dx, dy, dx + w, dy + h);
}
/* BltBitMapRastPort(src a0, sx d0, sy d1, rp a1, dx d2, dy d3, w d4, h d5, minterm d6) (-606) */
void g_BltBitMapRastPort(const u8 *s, s16 sx, s16 sy, u8 *rp, s16 dx, s16 dy, s16 w, s16 h, u8 mt)
{
    to_rp(s, (s16)sx, (s16)sy, rp, (s16)dx, (s16)dy, (s16)w, (s16)h, mt & 0xFF);
}
/* ClipBlit(srcrp a0, sx d0, sy d1, dstrp a1, dx d2, dy d3, w d4, h d5, minterm d6) (-552): the source through its
 * layer's place too */
void g_ClipBlit(u8 *srp, s16 sx, s16 sy, u8 *rp, s16 dx, s16 dy, s16 w, s16 h, u8 mt)
{
    u8 *sbm = srp ? (u8 *)P32(srp, RP_BitMap) : 0;
    if (!sbm)
        return;
    zd_clip.fixed = 0;
    zd_enter(srp);
    s32 ox = zd_clip.dx, oy = zd_clip.dy;
    to_rp(sbm, (s16)sx + ox, (s16)sy + oy, rp, (s16)dx, (s16)dy, (s16)w, (s16)h, mt & 0xFF);
}
/* BltTemplate(source a0, xSrc d0, srcMod d1, rp a1, xDest d2, yDest d3, xSize d4, ySize d5) (-36): a one-plane
 * template's set bits in FgPen (JAM1), its clear ones in BgPen too (JAM2), set ones complemented (COMPLEMENT);
 * INVERSVID swaps set and clear */
void g_BltTemplate(const u8 *src, s16 xs, s16 mod, u8 *rp, s16 xd, s16 yd, s16 w, s16 h)
{
    if (!src || !rp || w <= 0 || h <= 0)
        return;
    u8 *bm = (u8 *)P32(rp, RP_BitMap);
    if (!bm)
        return;
    u32 fg = P8(rp, RP_FgPen), bg = P8(rp, RP_BgPen), md = P8(rp, RP_DrawMode), mask = P8(rp, RP_Mask);
    u32 depth = P8(bm, ZO_BitMap_Depth);
    int n = gl_begin(rp);
    for (int i = 0; i < n; i++) {
        gl_rect(i);
        if (zbm_cx(bm)) {
            gx_cx->bits(bm, xd + zd_clip.dx, yd + zd_clip.dy, w, h, src, mod, xs, fg, bg, md, mask, (const struct cx_clip *)&zd_clip);
            continue;
        }
        u32 bpr = P16(bm, ZO_BitMap_BytesPerRow);       /* (of this rectangle: 23.51) */
        s32 bw = (s32)bpr * 8, bh = P16(bm, ZO_BitMap_Rows);
        s32 cx0 = zd_clip.x0 > 0 ? zd_clip.x0 : 0, cy0 = zd_clip.y0 > 0 ? zd_clip.y0 : 0;
        s32 cx1 = zd_clip.x1 < bw - 1 ? zd_clip.x1 : bw - 1, cy1 = zd_clip.y1 < bh - 1 ? zd_clip.y1 : bh - 1;
        s32 x0 = xd + zd_clip.dx, y0 = yd + zd_clip.dy, x1 = x0 + w - 1, y1 = y0 + h - 1, ox = x0, oy = y0;
        if (x0 < cx0) x0 = cx0;
        if (y0 < cy0) y0 = cy0;
        if (x1 > cx1) x1 = cx1;
        if (y1 > cy1) y1 = cy1;
        if (x0 > x1 || y0 > y1)
            continue;
        for (u32 k = 0; k < depth && k < 8; k++) {
            u8 *d = plane(bm, k);
            if (!d || d == (u8 *)-1 || !(mask & (1u << k)))
                continue;
            u32 f = fg >> k & 1, b = bg >> k & 1;       /* the template is B, the plane C */
            u32 mt = md & 2 ? 0x60 : (f ? 0xC0 : 0) | (md & 1 ? (b ? 0x30 : 0) : 0x20);
            if (md & 4)
                mt = (mt & 0xC0) >> 2 | (mt & 0x30) << 2;
            struct bb_mt m = bb_minterm(mt);
            for (s32 y = y0; y <= y1; y++)
                bb_row(d + (u32)y * bpr, x0, src + (y - oy) * mod, xs + x0 - ox, x1 - x0 + 1, 0, &m);
        }
    }
    gl_end();
    gx_drew(rp, xd, yd, xd + w, yd + h);
}
/* ScrollRaster(rp a1, dx d0, dy d1, xMin d2, yMin d3, xMax d4, yMax d5) (-396), ScrollRasterBF (-1002): the rectangle's
 * pixels move by (-dx, -dy); what they leave is filled with BgPen (the layer's backfill: the same here) */
void g_ScrollRaster(u8 *rp, s16 dx, s16 dy, s16 x0, s16 y0, s16 x1, s16 y1)
{
    u8 *bm = rp ? (u8 *)P32(rp, RP_BitMap) : 0;
    if (!bm || x0 > x1 || y0 > y1)
        return;
    s32 w = x1 - x0 + 1, h = y1 - y0 + 1;
    u8 fg = P8(rp, RP_FgPen), md = P8(rp, RP_DrawMode);
    int n = gl_begin(rp);
    for (int i = 0; i < n; i++) {
        gl_rect(i);
        s32 ox = zd_clip.dx, oy = zd_clip.dy;   /* the rectangle in the canvas, cut to the clip */
        s32 cx0 = x0 + ox > zd_clip.x0 ? x0 + ox : zd_clip.x0, cy0 = y0 + oy > zd_clip.y0 ? y0 + oy : zd_clip.y0;
        s32 cx1 = x1 + ox < zd_clip.x1 ? x1 + ox : zd_clip.x1, cy1 = y1 + oy < zd_clip.y1 ? y1 + oy : zd_clip.y1;
        if (cx0 > cx1 || cy0 > cy1)
            continue;
        if (dx < w && -dx < w && dy < h && -dy < h)
            blit(bm, cx0 + dx, cy0 + dy, bm, cx0, cy0, cx1 - cx0 + 1, cy1 - cy0 + 1, 0xC0, P8(rp, RP_Mask), cx0, cy0,
                 cx1, cy1);
        P8(rp, RP_FgPen) = P8(rp, RP_BgPen), P8(rp, RP_DrawMode) = 1;
        /* the strips left: in the layer's coordinates, clipped by the fill itself */
        if (dx > 0)
            c_RectFill(rp, x1 - dx + 1 > x0 ? x1 - dx + 1 : x0, y0, x1, y1);
        else if (dx < 0)
            c_RectFill(rp, x0, y0, x0 - dx - 1 < x1 ? x0 - dx - 1 : x1, y1);
        if (dy > 0)
            c_RectFill(rp, x0, y1 - dy + 1 > y0 ? y1 - dy + 1 : y0, x1, y1);
        else if (dy < 0)
            c_RectFill(rp, x0, y0, x1, y0 - dy - 1 < y1 ? y0 - dy - 1 : y1);
        P8(rp, RP_FgPen) = fg, P8(rp, RP_DrawMode) = md;
    }
    gl_end();
    gx_drew(rp, x0, y0, x1 + 1, y1 + 1);
}

/* TextFit(rp a1, string a0, strLen d0, textExtent a2, constrainingExtent a3, strDirection d1, constrainingBitWidth d2,
 * constrainingBitHeight d3) (-696, 17.3): how many characters (from the start, or from the end with strDirection -1)
 * fit the width (the constraining extent's when one is given) when the font's height fits; their TextExtent */
u32 g_TextFit(u8 *rp, const char *s, u16 n, u8 *te, const u8 *ce, s16 dir, u16 bw, u16 bh)
{
    u8 *tf = rp ? (u8 *)P32(rp, RP_Font) : 0;
    u32 ys = tf ? P16(tf, 20) : 8, base = tf ? P16(tf, 26) : 6, w = 0, k = 0;
    if (ce)
        bw = (u32)((s16)P16(ce, 4) - (s16)P16(ce, 0) + 1), bh = (u32)((s16)P16(ce, 6) - (s16)P16(ce, 2) + 1);
    if (s && ys <= bh)
        for (; k < n; k++) {
            u32 cw = c_TextLength(rp, dir < 0 ? s - k : s + k, 1);
            if (w + cw > bw)
                break;
            w += cw;
        }
    if (te) {
        P16(te, 0) = (u16)w, P16(te, 2) = (u16)(k ? ys : 0);
        P16(te, 4) = 0, P16(te, 6) = (u16)-(s16)base;
        P16(te, 8) = (u16)((s16)w - 1), P16(te, 10) = (u16)((s16)ys - (s16)base - 1);
    }
    return k;
}
