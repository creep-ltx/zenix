/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's further exec, graphics and intuition calls (DESIGN D57, docs/d57-zine-guest.md 22.7): the ones
 * ordinary Workbench programs use beside those of the earlier steps (a survey of Aminet programs, 2026-12-27). Rare
 * calls, so small rather than fast, but for the chunky pixels, which a program may draw every frame. Written from the
 * RKRM's and the NDK's autodocs and include files (names, numbers, documented behaviour); never from AmigaOS code. */
#include "guest.h"

#define THIS ((u8 *)EXEC(ZO_ExecBase_ThisTask))

/* ---- exec ---- */
void g_InitSemaphore(u8 *s);
void g_ObtainSemaphore(u8 *s);
void g_ReleaseSemaphore(u8 *s);
#define SEMS ((struct zlist *)(G.exec + ZO_ExecBase_SemaphoreList))

u32 g_FindSemaphore(const char *name) { return name ? c_FindName(SEMS, name) : 0; }
void g_AddSemaphore(u8 *s)              /* (its name and priority are the program's; the rest initialised) */
{
    if (!s)
        return;
    u32 name = P32(s, ZO_Node_ln_Name);
    u8 pri = P8(s, 9);
    g_InitSemaphore(s);
    P32(s, ZO_Node_ln_Name) = name, P8(s, 9) = pri;
    c_Enqueue(SEMS, (struct znode *)s);
}
void g_RemNode(struct znode *n) { if (n) c_Remove(n); }
void g_AddDevice(struct znode *n)
{
    if (!n)
        return;
    n->type = NT_DEVICE;
    c_Enqueue((struct zlist *)(G.exec + ZO_ExecBase_DeviceList), n);
}
void g_ObtainSemaphoreList(struct zlist *l)
{
    for (struct znode *n = l ? l->head : 0; n && n->succ; n = n->succ)
        g_ObtainSemaphore((u8 *)n);
}
void g_ReleaseSemaphoreList(struct zlist *l)
{
    for (struct znode *n = l ? l->head : 0; n && n->succ; n = n->succ)
        g_ReleaseSemaphore((u8 *)n);
}
/* Procure(semaphore a0, bidMessage a1), Vacate (V39): the bid answered when the semaphore is had (ssm_Semaphore 20);
 * here the asking task waits for it, so the answer is there at once */
void g_Procure(u8 *s, u8 *m)
{
    if (!s || !m)
        return;
    g_ObtainSemaphore(s);
    P32(m, 20) = (u32)s;
    c_ReplyMsg(m);
}
void g_Vacate(u8 *s, u8 *m) { if (m) P32(m, 20) = 0; if (s) g_ReleaseSemaphore(s); }
/* AllocTrap(number d0) (-342), FreeTrap (-348): tc_TrapAlloc's bits (34), the number or -1 */
s32 g_AllocTrap(s32 n)
{
    u8 *t = THIS;
    n = (s8)n;
    if (n < 0)
        for (n = 0; n < 16 && (P16(t, 34) >> n & 1); n++) ;
    if (n > 15 || (P16(t, 34) >> n & 1))
        return -1;
    P16(t, 34) |= (u16)(1u << n);
    return n;
}
void g_FreeTrap(u32 n) { if (n < 16) P16(THIS, 34) &= (u16)~(1u << n); }
void g_ColdReboot(void)
{
    gx_say("asked for a restart of the machine: the program ends instead");
    gx_exit(20);
}

/* ---- graphics ---- */
/* WeighTAMatch(reqTextAttr a0, targetTextAttr a1, tags a2) (-804): 32767 as asked, less for each difference, 0 no match
 * (numbers measured on AmigaOS 3.2, 23.23: the other direction or a proportional-by-design font asked for and not had: none; a
 * pixel lower 32, higher 128; a style asked for that can be made: 4, 8, 16; one it has that was not asked for: 2048, 512,
 * 1024). The tags (FSF_TAGGED's) do not count here */
s32 g_WeighTAMatch(const u8 *q, const u8 *t)
{
    if (!q || !t || ((q[7] ^ t[7]) & 4) || (q[7] & ~t[7] & 64))
        return 0;
    static const u16 lack[3] = { 4, 8, 16 }, extra[3] = { 2048, 512, 1024 };
    s32 d = P16(t, 4) - P16(q, 4), w = 32767 - (d > 0 ? d * 128 : -d * 32);
    for (int k = 0; k < 3; k++)
        w -= q[6] & ~t[6] & 1 << k ? lack[k] : t[6] & ~q[6] & 1 << k ? extra[k] : 0;
    return w > 0 ? w : 0;
}
void g_RectFill(u8 *rp, s16 x0, s16 y0, s16 x1, s16 y1);
void g_ClearEOL(u8 *rp);
void g_BltTemplate(const u8 *src, s16 xs, s16 mod, u8 *rp, s16 xd, s16 yd, s16 w, s16 h);
s32 g_BltBitMap(const u8 *s, s16 sx, s16 sy, u8 *d, s16 dx, s16 dy, s16 w, s16 h, u8 mt, u8 mask, u8 *tmp);
void g_BltBitMapRastPort(const u8 *s, s16 sx, s16 sy, u8 *rp, s16 dx, s16 dy, s16 w, s16 h, u8 mt);
void g_ClipBlit(u8 *srp, s16 sx, s16 sy, u8 *rp, s16 dx, s16 dy, s16 w, s16 h, u8 mt);
u32 g_AllocBitMap(u32 w, u32 h, u32 depth, u32 fl, u8 *fr);
void g_FreeBitMap(u8 *bm);
s32 g_WritePixel(u8 *rp, s16 x, s16 y);

static u8 *rp_bm(u8 *rp) { return rp ? (u8 *)P32(rp, RP_BitMap) : 0; }
/* a RastPort's drawing area: its layer's size, or its BitMap's */
static void area(u8 *rp, s32 *w, s32 *h)
{
    u8 *l = (u8 *)P32(rp, RP_Layer), *bm = rp_bm(rp);
    if (gx_layer_ok(l))
        *w = S16(l, 20) - S16(l, 16) + 1, *h = S16(l, 22) - S16(l, 18) + 1;
    else
        *w = (s32)zbm_width(bm), *h = P16(bm, 2);
}
/* ClearScreen(rp a1) (-48): from the pen's place to the line's end, then everything below the text line */
void g_ClearScreen(u8 *rp)
{
    if (!rp_bm(rp))
        return;
    s32 w, h, y = S16(rp, RP_cp_y) - P16(rp, 62) + P16(rp, 58);
    area(rp, &w, &h);
    g_ClearEOL(rp);
    u8 fg = P8(rp, RP_FgPen), md = P8(rp, RP_DrawMode);
    P8(rp, RP_FgPen) = md & 1 ? P8(rp, RP_BgPen) : 0, P8(rp, RP_DrawMode) = 1;
    if (y < h)
        g_RectFill(rp, 0, y, w - 1, h - 1);
    P8(rp, RP_FgPen) = fg, P8(rp, RP_DrawMode) = md;
}
void g_InitVPort(u8 *vp) { if (vp) zmemset(vp, 0, 40); }
void g_InitView(u8 *v)                  /* DyOffset, DxOffset: the standard display's top left */
{
    if (v)
        zmemset(v, 0, 18), P16(v, 12) = 0x2C, P16(v, 14) = 0x81;
}
/* VBeamPos (-384): a line that moves on at each call, for the loops that wait for one (there is no beam here) */
u32 g_VBeamPos(void)
{
    static u32 line;
    return line = (line + 7) % 312;
}
/* BltPattern(rp a1, mask a0, xMin d0, yMin d1, xMax d2, yMax d3, maskBPR d4) (-312): an area fill through the mask.
 * Where the mask is clear nothing is drawn, in any mode (Chess 2.02's pieces keep their squares); the pattern of
 * SetAfPt (one plane) counts within it: its 1s in FgPen, its 0s in BgPen with JAM2 */
void g_BltPattern(u8 *rp, const u8 *mask, s16 x0, s16 y0, s16 x1, s16 y1, u16 bpr)
{
    if (!rp_bm(rp) || x1 < x0 || y1 < y0)
        return;
    if (!mask) {
        g_RectFill(rp, x0, y0, x1, y1);
        return;
    }
    s16 w = x1 - x0 + 1, h = y1 - y0 + 1;
    u8 md = P8(rp, RP_DrawMode), fg = P8(rp, RP_FgPen);
    const u16 *pat = (const u16 *)P32(rp, 8);           /* AreaPtrn, AreaPtSz */
    P8(rp, RP_DrawMode) = md & 2;
    if (!pat)
        g_BltTemplate(mask, 0, bpr, rp, x0, y0, w, h);
    else {
        u32 mod = ((u32)w + 7) >> 3;
        u8 *t = (u8 *)gx_alloc(mod * (u32)h, MEMF_PUBLIC);
        s8 sz = (s8)P8(rp, 29);
        u32 rows = 1u << ((sz < 0 ? -sz : sz) & 7);
        zd_clip.fixed = 0;
        zd_enter(rp);                   /* (the pattern lies still in the bitmap, as in bdraw.c's fill) */
        u32 ox = (u32)(x0 + zd_clip.dx) & 15, oy = (u32)(y0 + zd_clip.dy);
        for (u32 inv = 0; t && inv <= ((md & 3) == 1); inv++) {
            for (u32 y = 0; y < (u32)h; y++) {
                u32 pw = pat[(oy + y) & (rows - 1)];
                pw = (pw << 16 | pw) >> (16 - ox) & 0xFFFF;     /* bit 15 the mask's first pixel */
                if (inv)
                    pw = ~pw;
                for (u32 k = 0; k < mod; k++)
                    t[y * mod + k] = mask[y * bpr + k] & (u8)(k & 1 ? pw : pw >> 8);
            }
            if (inv)
                P8(rp, RP_FgPen) = P8(rp, RP_BgPen);
            g_BltTemplate(t, 0, (s16)mod, rp, x0, y0, w, h);
        }
        P8(rp, RP_FgPen) = fg;
        if (t)
            zx_FreeMem((u32)t, mod * (u32)h);
    }
    P8(rp, RP_DrawMode) = md;
}
/* BltMaskBitMapRastPort(src a0, xSrc d0, ySrc d1, rp a1, xDest d2, yDest d3, xSize d4, ySize d5, minterm d6, mask a2)
 * (-636): the source where the mask (a plane of the source's shape) is set, complemented with minterm ANBC (0x20),
 * the destination kept elsewhere: a masked copy of the source, then the hole cut and the copy put in it */
void g_BltMaskBitMapRastPort(const u8 *s, s16 sx, s16 sy, u8 *rp, s16 dx, s16 dy, s16 w, s16 h, u8 mt, u32 mask)
{
    u8 *bm = rp_bm(rp);
    if (!s || !bm || !mask || w <= 0 || h <= 0)
        return;
    u32 depth = P8(bm, ZO_BitMap_Depth), one = zbm_cx(bm) || depth > 8;
    u8 m[ZO_BitMap_SIZEOF];             /* the mask as a BitMap: every plane the same (onto a chunky one: a single one) */
    zmemset(m, 0, sizeof m);
    P16(m, 0) = zbm_cx(s) ? (u16)((zbm_width(s) + 15) / 16 * 2) : P16(s, 0), P16(m, 2) = P16(s, 2);
    P8(m, ZO_BitMap_Depth) = (u8)(one ? 1 : depth);
    for (u32 k = 0; k < (one ? 1 : depth) && k < 8; k++)
        P32(m, ZO_BitMap_Planes + 4 * k) = mask;
    u8 *t = (u8 *)g_AllocBitMap((u32)w, (u32)h, depth, zbm_cx(bm) ? 0x11 : 1, zbm_cx(bm) ? bm : 0);
    if (!t)
        return;
    g_BltBitMap(s, sx, sy, t, 0, 0, w, h, (mt & 0xF0) == 0x20 ? 0x30 : 0xC0, 0xFF, 0);
    g_BltBitMap(m, sx, sy, t, 0, 0, w, h, 0x80, 0xFF, 0);       /* B and C */
    g_BltBitMapRastPort(m, sx, sy, rp, dx, dy, w, h, 0x20);     /* the hole: C where B is clear */
    g_BltBitMapRastPort(t, 0, 0, rp, dx, dy, w, h, 0xE0);       /* B or C */
    g_FreeBitMap(t);
}
/* FontExtent(font a0, textExtent a1) (-762): the largest any of its characters reaches */
void g_FontExtent(const u8 *tf, u8 *te)
{
    if (!tf || !te)
        return;
    u32 ys = P16(tf, 20), xs = P16(tf, 24), base = P16(tf, 26);
    P16(te, 0) = (u16)xs, P16(te, 2) = (u16)ys;
    P16(te, 4) = 0, P16(te, 6) = (u16)-(s32)base;
    P16(te, 8) = (u16)(xs - 1), P16(te, 10) = (u16)(ys - base - 1);
}
u32 g_SetChipRev(void) { return P8(G.gfx, ZO_GfxBase_ChipRevBits0); }      /* (-888: as the chips are) */
/* SetMaxPen(rp a0, maxpen d0) (-990): the planes the pens up to it need */
void g_SetMaxPen(u8 *rp, u32 max)
{
    u32 m = 1;
    while (m < max && m < 0xFF)
        m = m << 1 | 1;
    if (rp)
        P8(rp, RP_Mask) = (u8)m;
}

/* ---- chunky pixels: eight pixels at a time between a byte each and a bit in each of eight planes (the 8 x 8 bit
 * square turned over, two longs in, two out) ---- */
static void turn8(u32 *hi, u32 *lo)
{
    u32 a = *hi, b = *lo, t;
    t = (a ^ a >> 7) & 0x00AA00AA, a ^= t ^ t << 7;
    t = (b ^ b >> 7) & 0x00AA00AA, b ^= t ^ t << 7;
    t = (a ^ a >> 14) & 0x0000CCCC, a ^= t ^ t << 14;
    t = (b ^ b >> 14) & 0x0000CCCC, b ^= t ^ t << 14;
    t = (a & 0xF0F0F0F0) | (b >> 4 & 0x0F0F0F0F);
    b = (a << 4 & 0xF0F0F0F0) | (b & 0x0F0F0F0F);
    *hi = t, *lo = b;
}
#define BAND 8                          /* lines a blit: a band's planes from the heap */
static void pix_cx(const u8 *bm, const u8 *px, s32 w, s32 h, u32 mod, u8 *rp, s32 x, s32 y, int get)
{
    u8 t[ZO_BitMap_SIZEOF], trp[RP_SIZEOF];
    s32 band = mod >= (u32)w && mod <= 0xFFFF ? h : 1;
    zmemset(t, 0, sizeof t), zmemset(trp, 0, sizeof trp);
    P16(t, ZO_BitMap_BytesPerRow) = (u16)(band == 1 ? (u32)w : mod), P16(t, ZO_BitMap_Rows) = (u16)band;
    P8(t, ZO_BitMap_Depth) = 8, P16(t, 6) = CX_PAD(CX_LUT8, P16(bm, 6) >> 4 & 15);
    P32(trp, RP_BitMap) = (u32)t, P8(trp, RP_Mask) = 0xFF;
    for (s32 at = 0; at < h; at += band, px += mod) {
        P32(t, ZO_BitMap_Planes) = (u32)px;
        if (get)
            g_ClipBlit(rp, x, y + at, trp, 0, 0, w, band, 0xC0);
        else
            g_BltBitMapRastPort(t, 0, 0, rp, x, y + at, w, band, 0xC0);
    }
}
/* the true-colour desktop's own BitMap: more than 8 planes and no pixels (a write there does nothing, pen 0 is read) */
static int no_pix(const u8 *bm) { return !P32(bm, ZO_BitMap_Planes) && P8(bm, ZO_BitMap_Depth) > 8; }
static void pix_put(u8 *rp, s32 x, s32 y, s32 w, s32 h, const u8 *px, u32 mod)
{
    u8 *bm = rp_bm(rp);
    if (!bm || !px || w <= 0 || h <= 0 || w > 8192 || no_pix(bm))
        return;
    if (zbm_cx(bm)) {                   /* (the pens as they are: a BitMap of theirs, in the target's palette) */
        u8 m = P8(rp, RP_Mask);
        if (!m)                         /* (as below) */
            P8(rp, RP_Mask) = 0xFF;
        pix_cx(bm, px, w, h, mod, rp, x, y, 0);
        P8(rp, RP_Mask) = m;
        return;
    }
    u32 depth = P8(bm, ZO_BitMap_Depth);
    u8 *t = (u8 *)g_AllocBitMap((u32)w, BAND, depth, 1, 0);
    if (!t)
        return;
    u32 bpr = P16(t, 0);
    u8 mask = P8(rp, RP_Mask);
    if (!mask)                          /* a RastPort never set up (penmap.image's): every plane, as AmigaOS draws it */
        P8(rp, RP_Mask) = 0xFF;
    u8 *pl[8];
    for (u32 k = 0; k < 8; k++)
        pl[k] = k < depth ? (u8 *)P32(t, ZO_BitMap_Planes + 4 * k) : 0;
    for (s32 at = 0; at < h; at += BAND) {
        s32 n = h - at < BAND ? h - at : BAND;
        for (s32 r = 0; r < n; r++, px += mod)
            for (s32 i = 0; i < w; i += 8) {
                union { u8 b[8]; u32 l[2]; } v = { .l = { 0, 0 } };
                if (w - i >= 8)
                    v.l[0] = *(const u32 *)(px + i), v.l[1] = *(const u32 *)(px + i + 4);     /* (68020: any address) */
                else
                    memcpy(v.b, px + i, (u32)(w - i));
                turn8(&v.l[0], &v.l[1]);        /* b[0]: the pixels' bits 7, ... b[7]: bits 0 */
                u32 o = (u32)r * bpr + (u32)i / 8;
                for (u32 k = 0; k < depth && k < 8; k++)
                    pl[k][o] = v.b[7 - k];
            }
        g_BltBitMapRastPort(t, 0, 0, rp, x, y + at, w, n, 0xC0);
    }
    P8(rp, RP_Mask) = mask;
    g_FreeBitMap(t);
}
static s32 pix_get(u8 *rp, s32 x, s32 y, s32 w, s32 h, u8 *px, u32 mod)
{
    u8 *bm = rp_bm(rp);
    if (!bm || !px || w <= 0 || h <= 0 || w > 8192)
        return -1;
    if (zbm_cx(bm))
        return pix_cx(bm, px, w, h, mod, rp, x, y, 1), w * h;
    if (no_pix(bm)) {
        for (s32 r = 0; r < h; r++, px += mod)
            zmemset(px, 0, (u32)w);
        return w * h;
    }
    u32 depth = P8(bm, ZO_BitMap_Depth);
    u8 *t = (u8 *)g_AllocBitMap((u32)w, BAND, depth, 1, 0), trp[RP_SIZEOF];
    if (!t)
        return -1;
    zmemset(trp, 0, sizeof trp);
    P32(trp, RP_BitMap) = (u32)t, P8(trp, RP_Mask) = 0xFF;
    u32 bpr = P16(t, 0);
    for (s32 at = 0; at < h; at += BAND) {
        s32 n = h - at < BAND ? h - at : BAND;
        g_ClipBlit(rp, x, y + at, trp, 0, 0, w, n, 0xC0);
        for (s32 r = 0; r < n; r++, px += mod)
            for (s32 i = 0; i < w; i += 8) {
                union { u8 b[8]; u32 l[2]; } v = { .l = { 0, 0 } };
                u32 o = (u32)r * bpr + (u32)i / 8;
                for (u32 k = 0; k < depth && k < 8; k++)
                    v.b[7 - k] = ((u8 *)P32(t, ZO_BitMap_Planes + 4 * k))[o];
                turn8(&v.l[0], &v.l[1]);
                memcpy(px + i, v.b, w - i < 8 ? (u32)(w - i) : 8);
            }
    }
    g_FreeBitMap(t);
    return w * h;
}
/* ReadPixelLine8 (-768), WritePixelLine8 (-774): (rp a0, xstart d0, ystart d1, width d2, array a2, tempRP a1);
 * ReadPixelArray8 (-780), WritePixelArray8 (-786): (rp a0, xstart d0, ystart d1, xstop d2, ystop d3, array a2, tempRP
 * a1), a line's bytes rounded up to 16; WriteChunkyPixels (-1056, V40): the bytes a line in d4. The temporary RastPort
 * is not needed here */
s32 g_ReadPixelLine8(u8 *rp, u16 x, u16 y, u16 w, u8 *a) { return pix_get(rp, (s16)x, (s16)y, (u16)w, 1, a, 0); }
s32 g_WritePixelLine8(u8 *rp, u16 x, u16 y, u16 w, const u8 *a)
{
    pix_put(rp, (s16)x, (s16)y, (u16)w, 1, a, 0);
    return (u16)w;
}
s32 g_ReadPixelArray8(u8 *rp, u16 x0, u16 y0, u16 x1, u16 y1, u8 *a)
{
    s32 w = (s16)x1 - (s16)x0 + 1;
    return pix_get(rp, (s16)x0, (s16)y0, w, (s16)y1 - (s16)y0 + 1, a, (u32)(w + 15) & ~15u);
}
s32 g_WritePixelArray8(u8 *rp, u16 x0, u16 y0, u16 x1, u16 y1, const u8 *a)
{
    s32 w = (s16)x1 - (s16)x0 + 1, h = (s16)y1 - (s16)y0 + 1;
    pix_put(rp, (s16)x0, (s16)y0, w, h, a, (u32)(w + 15) & ~15u);
    return w > 0 && h > 0 ? w * h : 0;
}
void g_WriteChunkyPixels(u8 *rp, u16 x0, u16 y0, u16 x1, u16 y1, const u8 *a, s32 bpr)
{
    pix_put(rp, (s16)x0, (s16)y0, (s16)x1 - (s16)x0 + 1, (s16)y1 - (s16)y0 + 1, a, (u32)bpr);
}

/* Flood(rp a1, mode d2, x d0, y d1) (-330): the area round x, y in FgPen: mode 1 every connected pixel of the first
 * one's pen, mode 0 up to the pen AOlPen; spans, each remembered by its first pixel; the ones done in a plane of bits
 * (the area pattern may leave a pixel its old pen) */
s32 g_Flood(u8 *rp, u32 mode, s16 x, s16 y)
{
    s32 w, h;
    if (!rp_bm(rp))
        return 0;
    area(rp, &w, &h);
    if (x < 0 || y < 0 || x >= w || y >= h || w > 4096 || h > 4096)
        return 0;
    u32 bpr = ((u32)w + 7) / 8, dsz = bpr * (u32)h, cap = 4096, n = 0;
    u8 *done = (u8 *)gx_alloc(dsz, MEMF_PUBLIC | MEMF_CLEAR);
    s16 (*st)[2] = (s16 (*)[2])gx_alloc(cap * 4, MEMF_PUBLIC);
    u8 *line = (u8 *)gx_alloc((u32)w + 8, MEMF_PUBLIC);
    s32 ok = done && st && line, pen = mode ? c_ReadPixel(rp, x, y) : P8(rp, 27);     /* (27: AOlPen) */
#define IN(px) ((mode ? line[px] == pen : line[px] != pen) && !(done[(u32)yy * bpr + (u32)(px) / 8] & 0x80 >> ((px) & 7)))
    if (ok)
        st[0][0] = (s16)x, st[0][1] = (s16)y, n = 1;
    while (ok && n) {
        s32 xx = st[--n][0], yy = st[n][1], a, b;
        pix_get(rp, 0, yy, w, 1, line, 0);      /* (what a filled span holds now is masked by its done bits) */
        if (!IN(xx))
            continue;
        for (a = xx; a > 0 && IN(a - 1); a--) ;
        for (b = xx; b < w - 1 && IN(b + 1); b++) ;
        for (s32 i = a; i <= b; i++)
            done[(u32)yy * bpr + (u32)i / 8] |= (u8)(0x80 >> (i & 7));
        g_RectFill(rp, a, yy, b, yy);
        for (int d = -1; d <= 1; d += 2) {
            yy += d == -1 ? -1 : 2;
            if (yy < 0 || yy >= h)
                continue;
            pix_get(rp, 0, yy, w, 1, line, 0);
            for (s32 i = a; i <= b; i++)
                if (IN(i) && (i == a || !IN(i - 1))) {
                    if (n >= cap) {     /* (a picture too torn: said, the rest left) */
                        gx_say("Flood: an area of too many pieces");
                        ok = 0;
                        break;
                    }
                    st[n][0] = (s16)i, st[n++][1] = (s16)yy;
                }
        }
    }
#undef IN
    if (done) zx_FreeMem((u32)done, dsz);
    if (st) zx_FreeMem((u32)st, cap * 4);
    if (line) zx_FreeMem((u32)line, (u32)w + 8);
    return ok;
}

/* ---- intuition ---- */
/* GetPrefs(buffer a0, size d0) (-132), GetDefPrefs (-126): struct Preferences (232 bytes) as Workbench 3.1's defaults:
 * topaz 8, the key repeat and the double click, the pointer's and the screen's colours, the printer's page */
u32 g_GetPrefs(u8 *b, s16 n)
{
    static const struct { u8 o, z; u16 v; } set[] = {
        { 0, 1, 8 }, { 2, 2, 5 },                               /* FontHeight, BaudRate (9600) */
        { 10, 2, 0x9C40 }, { 16, 2, 9 }, { 18, 2, 0x27C0 },     /* KeyRptSpeed 40 ms, KeyRptDelay 600 ms */
        { 22, 2, 1 }, { 24, 2, 7 }, { 26, 2, 0xA120 },          /* DoubleClick 1.5 s */
        { 102, 2, 0xE44 }, { 104, 2, 0 }, { 106, 2, 0xEEC }, { 108, 2, 1 },
        { 110, 2, 0xAAA }, { 112, 2, 0 }, { 114, 2, 0xFFF }, { 116, 2, 0x68B },
        { 120, 2, 0x81 }, { 122, 2, 0x2C }, { 124, 2, 1 },      /* the View's place, EnableCLI */
        { 126, 2, 7 }, { 164, 2, 5 }, { 166, 2, 75 }, { 174, 2, 7 }, { 178, 2, 66 } };    /* the printer: its margins, page length */
    u8 p[232];
    if (!b)
        return 0;
    memset(p, 0, sizeof p);
    for (u32 i = 0; i < sizeof set / sizeof set[0]; i++)
        if (set[i].z == 1)
            p[set[i].o] = (u8)set[i].v;
        else
            P16(p, set[i].o) = set[i].v;
    if (n > 0)
        memcpy(b, p, n < (s32)sizeof p ? (u32)n : sizeof p);
    return (u32)b;
}
/* ViewAddress (-294): IntuitionBase's ViewLord (34), its first ViewPort the public screen's */
u32 g_ViewAddress(void)
{
    u8 *v = G.intui + 34, *s = gx_wb();
    if (!P32(v, 0) && s) {
        g_InitView(v);
        P32(v, 0) = (u32)s + SC_ViewPort;
    }
    return (u32)v;
}
/* ViewPortAddress(window a0) (-300): without a window AmigaOS answers from low memory, never 0, which a program may take as
 * done (Solitaire Sampler asks before it has kept its window, 23.23): the front screen's here */
u32 g_ViewPortAddress(const u8 *w)
{
    u32 s = w ? P32(w, WD_WScreen) : P32(G.intui, IB_FirstScreen);
    return s ? s + SC_ViewPort : 0;
}
s32 g_SetMouseQueue(u8 *w, u32 n)       /* the old length: Intuition's 5 at first */
{
    static u8 *of;
    static u32 len;
    s32 o = w && w == of ? (s32)len : w ? 5 : -1;
    of = w, len = n;
    return o;
}
