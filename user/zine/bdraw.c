/* SPDX-License-Identifier: GPL-2.0-only */
/* graphics' drawing by the CPU into a RastPort's BitMap, and topaz 8 (DESIGN D29 16.12-16.13; D57 12.2: built into
 * the take-over blob and the guest runtime, bshare.h). Moved unchanged out of bmore.c and bnext.c. Written from the
 * RKRM's graphics autodocs; the glyphs are Zenix's own console font's (zfont.h). */
#include "bshare.h"
#include "zfont.h"
#include "defcol.h"
typedef zu8 u8;
typedef zu16 u16;
typedef zu32 u32;
typedef int32_t s32;
typedef int16_t s16;
_Static_assert(ZD_TOPAZ_BYTES == ZO_TextFont_SIZEOF + ZF_CHARS * 4 + ZF_ROWS * ZF_N, "topaz 8's size");

#define RP_BitMap 4
#define RP_Mask 24
#define RP_FgPen 25
#define RP_BgPen 26
#define RP_DrawMode 28
#define RP_AreaPtrn 8
#define RP_AreaPtSz 29
#define RP_cp_x 36
#define RP_cp_y 38
#define RP_Font 52
#define RP_TxHeight 58
#define RP_TxWidth 60
#define RP_TxBaseline 62
#define RP_TxSpacing 64
#define TF_(f) ZO_TextFont_##f
u8 *zd_topaz;
static const char topaz_name[] = "topaz.font";
/* the layer's origin and clip (bshare.h, D57 14.3): nothing in the take-over build */
#ifdef ZINE_BLOB
#define ENTER(rp) ((void)0)
#define OX 0
#define OY 0
#define OUTX(x) 0
#define OUTY(y) 0
#else
#define ENTER(rp) zd_enter(rp)
#define OX zd_clip.dx
#define OY zd_clip.dy
#define OUTX(x) ((x) < zd_clip.x0 || (x) > zd_clip.x1)
#define OUTY(y) ((y) < zd_clip.y0 || (y) > zd_clip.y1)
#endif
#define topaz zd_topaz

u8 *zd_topaz_make(u8 *tf)
{
    u32 *loc = (u32 *)(tf + ZO_TextFont_SIZEOF);
    u8 *data = (u8 *)(loc + ZF_CHARS);
    for (u32 i = 0; i < ZF_CHARS; i++) {        /* (128-159 and what the font lacks: the box) */
        u32 k = i < ZF_BOX ? i : i < 160 - ZF_LO || i > ZF_HI - ZF_LO ? ZF_BOX : i - (160 - ZF_LO) + ZF_BOX + 1;
        loc[i] = (k * 8) << 16 | 8;
    }
    for (u32 r = 0; r < ZF_ROWS; r++)
        for (u32 i = 0; i < ZF_N; i++)
            data[r * ZF_N + i] = zfont[i][r];
    tf[8] = 12;                         /* ln_Type NT_FONT */
    *(const char **)(tf + 10) = topaz_name;
    *(u16 *)(tf + 18) = ZO_TextFont_SIZEOF;  /* mn_Length */
    *(u16 *)(tf + TF_(tf_YSize)) = ZF_ROWS;
    tf[TF_(tf_Style)] = 0;
    tf[TF_(tf_Style) + 1] = 0x01 | 0x40;    /* tf_Flags: FPF_ROMFONT, FPF_DESIGNED */
    *(u16 *)(tf + TF_(tf_XSize)) = 8;
    *(u16 *)(tf + TF_(tf_Baseline)) = ZF_BASE;
    *(u16 *)(tf + TF_(tf_BoldSmear)) = 1;
    tf[TF_(tf_LoChar)] = ZF_LO;
    tf[TF_(tf_HiChar)] = ZF_HI;
    *(u32 *)(tf + TF_(tf_CharData)) = (u32)data;
    *(u16 *)(tf + TF_(tf_Modulo)) = ZF_N;
    *(u32 *)(tf + TF_(tf_CharLoc)) = (u32)loc;
    zd_topaz = tf;
    return tf;
}

void c_CloseFont(u8 *tf)
{
    if (tf && *(u16 *)(tf + TF_(tf_Accessors)))
        (*(u16 *)(tf + TF_(tf_Accessors)))--;
}

/* (rp_TxSpacing is left as it is: measured on AmigaOS 3.1, d57 23.46) */
void c_SetFont(u8 *rp, u8 *tf)
{
    if (!rp || !tf)
        return;
    *(u32 *)(rp + RP_Font) = (u32)tf;
    *(u16 *)(rp + RP_TxHeight) = *(u16 *)(tf + TF_(tf_YSize));
    *(u16 *)(rp + RP_TxWidth) = *(u16 *)(tf + TF_(tf_XSize));
    *(u16 *)(rp + RP_TxBaseline) = *(u16 *)(tf + TF_(tf_Baseline));
}

/* AskFont(rp a1, textAttr a0) (-474): the RastPort's font as a TextAttr */
void c_AskFont(u8 *rp, u8 *ta)
{
    u8 *tf = rp ? *(u8 **)(rp + RP_Font) : 0;
    if (!ta || !tf)
        return;
    *(u32 *)(ta + ZO_TextAttr_ta_Name) = *(u32 *)(tf + 10);
    *(u16 *)(ta + ZO_TextAttr_ta_YSize) = *(u16 *)(tf + TF_(tf_YSize));
    ta[ZO_TextAttr_ta_Style] = tf[TF_(tf_Style)];
    ta[ZO_TextAttr_ta_Flags] = tf[TF_(tf_Style) + 1];
}

/* a character of a font: its strike's bit offset and width, where it is drawn (kern) and how far the pen then moves
 * (16.13: a disk font may be proportional, FPF_PROPORTIONAL 0x20 and a CharSpace table; the RKM's rule) */
static void glyph(const u8 *tf, u32 ch, u32 *bit, u32 *w, s32 *kern, s32 *adv)
{
    u8 lo = tf[TF_(tf_LoChar)], hi = tf[TF_(tf_HiChar)];
    u32 c = ch >= lo && ch <= hi ? ch - lo : (u32)(hi - lo + 1);
    const u32 *loc = *(const u32 *const *)(tf + TF_(tf_CharLoc));
    const s16 *sp = *(const s16 *const *)(tf + TF_(tf_CharSpace)), *kn = *(const s16 *const *)(tf + TF_(tf_CharKern));
    *bit = loc ? loc[c] >> 16 : 0;
    *w = loc ? loc[c] & 0xFFFF : 0;
    *kern = kn ? kn[c] : 0;
    *adv = (tf[TF_(tf_Style) + 1] & 0x20) && sp ? sp[c] + *kern : *(const u16 *)(tf + TF_(tf_XSize));
}

/* TextLength(rp a1, string a0, count d0) (-54): the pen's movement over the text */
u32 c_TextLength(u8 *rp, const char *s, u16 n)
{
    u8 *tf = rp ? *(u8 **)(rp + RP_Font) : 0;
    if (!tf || !s)
        return n * 8u;
    s32 x = 0;
    for (u32 i = 0; i < n; i++) {
        u32 bit, w;
        s32 k, a;
        glyph(tf, (u8)s[i], &bit, &w, &k, &a);
        x += a;
    }
    return (u32)x;
}

#ifdef ZINE_BLOB
/* IntuiTextLength(itext a0) (-330): the first IntuiText's width in its font (at 8), or the system's */
const char *zb_itext(const u8 *it);
u32 c_OpenFont(const u8 *ta);
u32 c_IntuiTextLength(const u8 *it)
{
    const char *t = zb_itext(it);
    if (!t)
        return 0;
    u8 rp[100];                         /* (only its font is read) */
    u32 n = 0;
    while (t[n])
        n++;
    const u8 *ta = *(const u8 *const *)(it + 8);
    u32 f = ta ? c_OpenFont(ta) : 0;
    *(u32 *)(rp + RP_Font) = f ? f : 0;            /* (none: 8 pixels a character, topaz 8's) */
    n = c_TextLength(rp, t, (u16)n);
    if (f)
        c_CloseFont((u8 *)f);
    return n;
}
#endif

void c_Move(u8 *rp, u16 x, u16 y)
{
    if (!rp)
        return;
    *(s16 *)(rp + RP_cp_x) = (s16)x, *(s16 *)(rp + RP_cp_y) = (s16)y;
    rp[30] = 15, *(u16 *)(rp + 32) |= 1;    /* a line pattern starts afresh (22.19) */
}
void c_SetAPen(u8 *rp, u8 p) { if (rp) rp[RP_FgPen] = (u8)p; }
void c_SetBPen(u8 *rp, u8 p) { if (rp) rp[RP_BgPen] = (u8)p; }
void c_SetDrMd(u8 *rp, u8 m) { if (rp) rp[RP_DrawMode] = (u8)m; }

/* one byte-aligned or not run of 8 pixels into every plane: bits the glyph row's (set: FgPen), the others BgPen
 * (JAM2), left alone (JAM1), or every set pixel complemented (COMPLEMENT); INVERSVID swaps set and clear first */
#define JAM2 1
#define COMPLEMENT 2
#define INVERSVID 4
static void put8(u8 *bm, s32 x, s32 y, u32 bits, u32 nbits, u8 fg, u8 bg, u8 mode, u8 mask)
{
#if !defined ZINE_BLOB && !defined ZINE_NOCX
    u8 row = (u8)bits;
#endif
    CX(bm, bits(bm, x, y, (int)nbits, 1, &row, 1, 0, fg, bg, mode, mask, (const struct cx_clip *)&zd_clip));
    u32 bpr = *(u16 *)(bm + ZO_BitMap_BytesPerRow), rows = *(u16 *)(bm + ZO_BitMap_Rows), depth = bm[ZO_BitMap_Depth];
    if (y < 0 || (u32)y >= rows || OUTY(y))
        return;
    s32 lo = 0, hi = (s32)zbm_width(bm);    /* the columns that may be drawn */
#ifndef ZINE_BLOB
    if (zd_clip.x0 > lo) lo = zd_clip.x0;
    if (zd_clip.x1 + 1 < hi) hi = zd_clip.x1 + 1;
#endif
    u32 vis = 0xFF00u >> nbits & 0xFF;
    if (x + 8 <= lo || x >= hi)
        return;
    if (x < lo)
        vis &= 0xFFu >> (lo - x);
    if (x + 8 > hi)
        vis &= 0xFFu << (x + 8 - hi);
    if (mode & INVERSVID)
        bits = ~bits;
    u32 on = bits & vis, off = (mode & (JAM2 | COMPLEMENT)) == JAM2 ? ~bits & vis : 0, sh = (u32)x & 7, all = (on | off) << (8 - sh);
    s32 o = (s32)((u32)y * bpr) + (x >> 3);
    if (!all)
        return;
    for (u32 pl = 0; pl < depth && pl < 8; pl++) {
        u8 *p = mask & (1u << pl) ? *(u8 **)(bm + ZO_BitMap_Planes + 4 * pl) : 0;
        if (!p || p == (u8 *)-1)
            continue;
        p += o;
        if (mode & COMPLEMENT) {
            if (all >> 8) p[0] ^= (u8)(all >> 8);
            if (all & 0xFF) p[1] ^= (u8)all;
            continue;
        }
        u32 set = ((fg >> pl & 1 ? on : 0) | (bg >> pl & 1 ? off : 0)) << (8 - sh);
        if (all >> 8) p[0] = (u8)((p[0] & ~(all >> 8)) | set >> 8);     /* (never a byte outside: its mask is 0) */
        if (all & 0xFF) p[1] = (u8)((p[1] & ~all) | set);
    }
}

/* a strip of a glyph, nb (1 to 8) pixels wide and h rows high at x, y: src its rows, mod bytes apart, from bit on (0: no
 * picture, all background); as put8 draws a row, but clipped once and a plane at a time (23.37) */
static void strip8(u8 *bm, s32 x, s32 y, s32 h, const u8 *src, u32 mod, u32 bit, u32 nb, const u8 *rp)
{
    CX(bm, bits(bm, x, y, (int)nb, h, src, (int)mod, (int)bit, rp[RP_FgPen], rp[RP_BgPen], rp[RP_DrawMode], rp[RP_Mask],
                (const struct cx_clip *)&zd_clip));
    u32 bpr = *(u16 *)(bm + ZO_BitMap_BytesPerRow), depth = bm[ZO_BitMap_Depth];
    s32 lo = 0, hi = (s32)zbm_width(bm), t = 0, b = *(u16 *)(bm + ZO_BitMap_Rows) - 1;
#ifndef ZINE_BLOB
    if (zd_clip.x0 > lo) lo = zd_clip.x0;
    if (zd_clip.x1 + 1 < hi) hi = zd_clip.x1 + 1;
    if (zd_clip.y0 > t) t = zd_clip.y0;
    if (zd_clip.y1 < b) b = zd_clip.y1;
#endif
    u32 vis = 0xFF00u >> nb & 0xFF, sh = (u32)x & 7;
    if (x + 8 <= lo || x >= hi)
        return;
    if (x < lo)
        vis &= 0xFFu >> (lo - x);
    if (x + 8 > hi)
        vis &= 0xFFu << (x + 8 - hi);
    if (y < t) {
        if (src)
            src += (u32)(t - y) * mod;
        h -= t - y, y = t;
    }
    if (h > b - y + 1)
        h = b - y + 1;
    if (h <= 0 || !vis)
        return;
    u8 fg = rp[RP_FgPen], bg = rp[RP_BgPen], mode = rp[RP_DrawMode], mask = rp[RP_Mask];
    u32 inv = mode & INVERSVID ? 0xFF : 0, jam2 = (mode & (JAM2 | COMPLEMENT)) == JAM2, all = vis << (8 - sh), two = (bit & 7) + nb > 8;
    s32 o = y * (s32)bpr + (x >> 3);
    if (src)
        src += bit >> 3;
    bit = 8 - (bit & 7);
    for (u32 pl = 0; pl < depth && pl < 8; pl++) {
        u8 *p = mask & (1u << pl) ? *(u8 **)(bm + ZO_BitMap_Planes + 4 * pl) : 0;
        if (!p || p == (u8 *)-1)
            continue;
        p += o;
        const u8 *q = src;
        u32 f = mode & COMPLEMENT || (fg >> pl & 1) ? ~0u : 0, g = jam2 && (bg >> pl & 1) ? ~0u : 0;
        u32 clr1 = mode & COMPLEMENT ? 0 : ~0u, clr0 = jam2 ? ~0u : 0;      /* what a 1 and a 0 of the glyph take away first */
        for (s32 r = 0; r < h; r++, p += bpr) {
            u32 v = inv;
            if (q) {
                v ^= ((u32)q[0] << 8 | (two ? q[1] : 0)) >> bit;
                q += mod;
            }
            v &= vis;
            u32 on = v << (8 - sh), off = all & ~on, clr = (on & clr1) | (off & clr0), set = (on & f) | (off & g);
            if (all >> 8) p[0] = (u8)((p[0] & ~(clr >> 8)) ^ set >> 8);     /* (never a byte outside: its mask is 0) */
            if (all & 0xFF) p[1] = (u8)((p[1] & ~clr) ^ set);
        }
    }
}

/* SetSoftStyle's bold, italic and underlined (AlgoStyle 56), made from the plain glyphs: JAM2's background first, as
 * the letters reach over their own cells; bold a second time tf_BoldSmear (28) to the right, italic leaning a pixel
 * every second row round the baseline, the line one row under it */
static void fill(u8 *rp, s32 x0, s32 y0, s32 x1, s32 y1, u8 pen, u8 mode);
#define ZF_MAXW 1024                    /* a glyph's pixels (display/server/amifont.h's AF_BIGH) */
static void style_text(u8 *rp, u8 *bm, u8 *tf, const u8 *s, u32 n, u8 st)
{
    s32 h = *(u16 *)(tf + TF_(tf_YSize)), base = *(s16 *)(tf + TF_(tf_Baseline)), cx = *(s16 *)(rp + RP_cp_x), top = *(s16 *)(rp + RP_cp_y) - base;
    u8 fg = rp[RP_FgPen], bg = rp[RP_BgPen], md = rp[RP_DrawMode];
    if ((md & INVERSVID) && (md & JAM2))
        fg = bg, bg = rp[RP_FgPen], md &= (u8)~INVERSVID;
    s32 end = cx + (s32)c_TextLength(rp, (const char *)s, n), smear = st & 2 ? *(u16 *)(tf + 28) & 7 : 0;
    if ((st & 2) && !smear)
        smear = 1;
    if ((md & (JAM2 | COMPLEMENT)) == JAM2)
        fill(rp, cx, top, end - 1, top + h - 1, bg, 0);
    ENTER(rp);
    const u8 *cd = *(const u8 **)(tf + TF_(tf_CharData));
    u32 mod = *(u16 *)(tf + TF_(tf_Modulo));
    s32 x = cx + OX;
    for (u32 i = 0; i < n; i++) {
        u32 bit, w;
        s32 kern, adv;
        glyph(tf, s[i], &bit, &w, &kern, &adv);
        for (s32 r = 0; cd && r < h; r++) {
            const u8 *row = cd + (u32)r * mod;
            s32 lean = st & 4 ? (base - r) >> 1 : 0;
            u32 carry = 0;              /* (the bold's bits pushed out of the eight before) */
            for (u32 k0 = 0; k0 < (w > ZF_MAXW ? ZF_MAXW : w) + (u32)smear; k0 += 8) {
                u32 b = 0;
                for (u32 k = 0; k < 8 && k0 + k < w; k++)
                    b |= ((row[(bit + k0 + k) >> 3] >> (7 - ((bit + k0 + k) & 7))) & 1u) << (7 - k);
                u32 wide = smear ? b << 8 >> smear : 0;
                put8(bm, x + kern + lean + (s32)k0, top + OY + r, b | (wide >> 8) | carry, 8, fg, 0, md & COMPLEMENT, rp[RP_Mask]);
                carry = wide & 0xFF;
            }
        }
        x += adv;
    }
    if ((st & 1) && end > cx && base + 1 < h)
        fill(rp, cx, top + base + 1, end - 1, top + base + 1, fg, md & COMPLEMENT);
    *(s16 *)(rp + RP_cp_x) = (s16)end;
}

u32 c_Text(u8 *rp, const u8 *s, u16 n)
{
    if (!rp || !s)
        return 0;
    u8 *bm = *(u8 **)(rp + RP_BitMap);
    u8 *tf = *(u8 **)(rp + RP_Font) ? *(u8 **)(rp + RP_Font) : topaz;
    if (!tf)
        return 0;
    if ((rp[56] & 7) && bm) {
        style_text(rp, bm, tf, s, n, rp[56]);
        return 0;
    }
    ENTER(rp);
    s32 x = *(s16 *)(rp + RP_cp_x) + OX, y = *(s16 *)(rp + RP_cp_y) - *(s16 *)(tf + TF_(tf_Baseline)) + OY;
    u32 h = *(u16 *)(tf + TF_(tf_YSize)), mod = *(u16 *)(tf + TF_(tf_Modulo));
    const u8 *cd = *(const u8 **)(tf + TF_(tf_CharData));
    for (u32 i = 0; i < n; i++) {
        u32 bit, w;
        s32 kern, adv;
        glyph(tf, s[i], &bit, &w, &kern, &adv);
        if (w > ZF_MAXW)
            w = ZF_MAXW;
        if (bm && cd && w)
            for (u32 k0 = 0; k0 < w; k0 += 8)       /* 8 pixels at a time, any bit offset */
                strip8(bm, x + kern + (s32)k0, y, (s32)h, cd, mod, bit + k0, w - k0 < 8 ? w - k0 : 8, rp);
        else if (bm && cd && adv > 0)
            strip8(bm, x + kern, y, (s32)h, 0, 0, 0, (u32)(adv < 8 ? adv : 8), rp);
        x += adv;
    }
    *(s16 *)(rp + RP_cp_x) = (s16)(x - OX);
    return 0;
}

/* RectFill(rp a1, xmin d0, ymin d1, xmax d2, ymax d3) (-306) and SetRast(rp a1, pen d0) (-234): FgPen's colour (SetRast
 * the pen given) into the BitMap's planes the Mask allows, clipped; COMPLEMENT flips them */
/* a rectangle in the pen, or complemented (16.18: a byte at a time, the edges masked, the middle of a row whole; it
 * was a pixel at a time, which kept deeppan's frames from the screen for minutes) */
static void fill(u8 *rp, s32 x0, s32 y0, s32 x1, s32 y1, u8 pen, u8 mode)
{
    u8 *bm = rp ? *(u8 **)(rp + RP_BitMap) : 0;
    if (!bm)
        return;
    u32 bpr = *(u16 *)(bm + ZO_BitMap_BytesPerRow);
    s32 w = (s32)zbm_width(bm), h = *(u16 *)(bm + ZO_BitMap_Rows);
#ifndef ZINE_BLOB
    ENTER(rp);
    x0 += OX, x1 += OX, y0 += OY, y1 += OY;
    if (x0 < zd_clip.x0) x0 = zd_clip.x0;
    if (y0 < zd_clip.y0) y0 = zd_clip.y0;
    if (x1 > zd_clip.x1) x1 = zd_clip.x1;
    if (y1 > zd_clip.y1) y1 = zd_clip.y1;
#endif
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= w) x1 = w - 1;
    if (y1 >= h) y1 = h - 1;
    if (x0 > x1 || y0 > y1)
        return;
#ifndef ZINE_BLOB
    if ((mode & 0x40) && *(const u16 **)(rp + RP_AreaPtrn))
        CX(bm, pat(bm, x0, y0, x1, y1, rp, pen, mode));
#endif
    CX(bm, fill(bm, x0, y0, x1, y1, pen, mode, rp[RP_Mask]));
    u32 b0 = (u32)x0 >> 3, b1 = (u32)x1 >> 3;
    u8 lm = (u8)(0xFF >> (x0 & 7)), rm = (u8)(0xFF << (7 - (x1 & 7)));
    if (b0 == b1)
        lm &= rm;
#ifndef ZINE_BLOB
    const u16 *pat = *(const u16 **)(rp + RP_AreaPtrn);
    if (pat && (mode & 0x40)) {         /* SetAfPt's pattern (18: MUI's ghosting of a disabled object), for a program's
                                         * own RectFill and Area fills only (c_RectFillPat): each row the
                                         * pattern's word for the bitmap's row, bit 15 its column 0 modulo 16; JAM1 sets
                                         * the 1s, JAM2 the 0s in BgPen too, COMPLEMENT flips the 1s. A size below 0: a
                                         * pattern for each plane, one after another (the RKM's multi-coloured patterns, 29.20) */
        signed char sz = (signed char)rp[RP_AreaPtSz];
        u32 rows = 1u << ((sz < 0 ? -sz : sz) & 15), multi = sz < 0 ? rows : 0;
        for (u32 pl = 0; pl < bm[ZO_BitMap_Depth] && pl < 8; pl++) {
            u8 *p = *(u8 **)(bm + ZO_BitMap_Planes + 4 * pl);
            if (!p || p == (u8 *)-1 || !(rp[RP_Mask] & (1u << pl)))
                continue;
            int on = (pen >> pl) & 1, off = (rp[RP_BgPen] >> pl) & 1;
            for (s32 y = y0; y <= y1; y++) {
                u8 *r = p + (u32)y * bpr;
                u16 pw = pat[pl * multi + ((u32)y & (rows - 1))];
                for (u32 b = b0; b <= b1; b++) {
                    u8 m = b == b0 ? lm : b == b1 ? rm : 0xFF, pb = (u8)(b & 1 ? pw : pw >> 8);
                    u8 m1 = m & pb, m0 = m & (u8)~pb;
                    if (mode & COMPLEMENT)
                        r[b] ^= m1;
                    else {
                        r[b] = on ? r[b] | m1 : r[b] & (u8)~m1;
                        if (mode & JAM2)
                            r[b] = off ? r[b] | m0 : r[b] & (u8)~m0;
                    }
                }
            }
        }
        return;
    }
#endif
    for (u32 pl = 0; pl < bm[ZO_BitMap_Depth] && pl < 8; pl++) {
        u8 *p = *(u8 **)(bm + ZO_BitMap_Planes + 4 * pl);
        if (!p || p == (u8 *)-1 || !(rp[RP_Mask] & (1u << pl)))
            continue;
        int cpl = mode & COMPLEMENT, set = (pen >> pl) & 1;
        for (s32 y = y0; y <= y1; y++) {
            u8 *r = p + (u32)y * bpr;
            if (!cpl && b1 > b0 + 1) {  /* (21.1: the edges masked, the middle of the row set at once) */
                r[b0] = set ? r[b0] | lm : r[b0] & (u8)~lm;
                r[b1] = set ? r[b1] | rm : r[b1] & (u8)~rm;
                u8 *q = r + b0 + 1;     /* (longs: chip RAM's bus is slow for bytes) */
                u32 k = b1 - b0 - 1, v = set ? 0xFFFFFFFFu : 0;
                for (; k && ((u32)q & 3); k--)
                    *q++ = (u8)v;
                for (; k >= 4; k -= 4, q += 4)
                    *(u32 *)q = v;
                while (k--)
                    *q++ = (u8)v;
                continue;
            }
            for (u32 b = b0; b <= b1; b++) {
                u8 m = b == b0 ? lm : b == b1 ? rm : 0xFF;
                if (cpl)
                    r[b] ^= m;
                else if (set)
                    r[b] |= m;
                else
                    r[b] &= (u8)~m;
            }
        }
    }
}
void c_RectFill(u8 *rp, s16 x0, s16 y0, s16 x1, s16 y1)
{
    if (rp && x0 <= x1 && y0 <= y1)
        fill(rp, x0, y0, x1, y1, rp[RP_FgPen], rp[RP_DrawMode]);
}
#ifndef ZINE_BLOB
/* the program's RectFill and Area fills (18): through the RastPort's area pattern; the runtime's own drawing (frames,
 * gadgets, EraseRect, ScrollRaster's strips) stays solid, as Intuition's own RastPorts are */
void c_RectFillPat(u8 *rp, s32 x0, s32 y0, s32 x1, s32 y1)
{
    if (rp && x0 <= x1 && y0 <= y1)
        fill(rp, x0, y0, x1, y1, rp[RP_FgPen], (u8)(rp[RP_DrawMode] | 0x40));
}
#endif
void c_SetRast(u8 *rp, u8 pen)
{
    u8 *bm = rp ? *(u8 **)(rp + RP_BitMap) : 0;
    if (!bm)
        return;
#ifndef ZINE_BLOB
    ENTER(rp);
    if (zd_clip.dx || zd_clip.dy || zd_clip.x0 > 0 || zd_clip.y0 > 0 || zd_clip.x1 < 0x7FFF || zd_clip.y1 < 0x7FFF) {
        fill(rp, zd_clip.x0 - zd_clip.dx, zd_clip.y0 - zd_clip.dy, zd_clip.x1 - zd_clip.dx, zd_clip.y1 - zd_clip.dy,
             (u8)pen, 0);               /* a layer: its own part only (JAM1, every plane the Mask allows) */
        return;
    }
#endif
    CX(bm, fill(bm, 0, 0, (int)zbm_width(bm) - 1, *(u16 *)(bm + ZO_BitMap_Rows) - 1, pen, 0, 0xFF));
    u32 bpr = *(u16 *)(bm + ZO_BitMap_BytesPerRow), rows = *(u16 *)(bm + ZO_BitMap_Rows), row = zbm_row(bm);
    for (u32 pl = 0; pl < bm[ZO_BitMap_Depth] && pl < 8; pl++) {
        u8 *p = *(u8 **)(bm + ZO_BitMap_Planes + 4 * pl);
        if (!p || p == (u8 *)-1)
            continue;
        if (row == bpr)
            zmemset(p, pen & (1u << pl) ? 0xFF : 0, bpr * rows);
        else                            /* interleaved: the other planes' rows are between */
            for (u32 y = 0; y < rows; y++, p += bpr)
                zmemset(p, pen & (1u << pl) ? 0xFF : 0, row);
    }
}

/* lines into a RastPort's BitMap (Draw -246, PolyDraw -336; intuition's DrawBorder): every pixel the FgPen in the
 * planes the Mask allows (COMPLEMENT flips them), clipped to the BitMap; the pen ends at the line's end */
static void pixel(u8 *bm, s32 x, s32 y, u8 pen, u8 mode, u8 mask)
{
    u32 rows = *(u16 *)(bm + ZO_BitMap_Rows);
    if (x < 0 || y < 0 || (u32)x >= zbm_width(bm) || (u32)y >= rows || OUTX(x) || OUTY(y))
        return;
    zd_dot(bm, x, y, pen, mode, mask);
}
/* the same, x and y inside the BitMap and the clip */
void zd_dot(u8 *bm, s32 x, s32 y, u8 pen, u8 mode, u8 mask)
{
    CX(bm, dot(bm, x, y, pen, mode, mask));
    u32 bpr = *(u16 *)(bm + ZO_BitMap_BytesPerRow);
    u32 o = (u32)y * bpr + (u32)x / 8;
    u8 m = (u8)(0x80 >> (x & 7));
    for (u32 pl = 0; pl < bm[ZO_BitMap_Depth] && pl < 8; pl++) {
        u8 *p = *(u8 **)(bm + ZO_BitMap_Planes + 4 * pl);
        if (!(mask & (1u << pl)) || !p || p == (u8 *)-1)
            continue;
        if (mode & 2)                   /* COMPLEMENT */
            p[o] ^= m;
        else if (pen & (1u << pl))
            p[o] |= m;
        else
            p[o] &= (u8)~m;
    }
}
/* a line of n + 1 pixels from x, y whose ends are inside: one plane after another, its place and bit moved along with the
 * line (23.37). pat: the pattern turned so that its next bit is bit 15 (0xFFFF: solid); and, xor: what the pattern's 1s and
 * its 0s do to the plane's bit (p = p & ~and ^ xor), 0xFF or 0 each */
struct plop { u8 a1, x1, a0, x0; };
static void plane_line(u8 *p, u8 m, s32 down, int left, s32 dx, s32 dy, u32 n, u32 pat, struct plop o)
{
    s32 err = dx + dy;                  /* (dy is negative) */
#define STEP(DRAW) for (;;) {                                                       \
        DRAW;                                                                       \
        if (!n--)                                                                   \
            return;                                                                 \
        s32 e2 = 2 * err;                                                           \
        if (e2 >= dy) {                                                             \
            err += dy;                                                              \
            if (left) {                                                             \
                if (!(m = (u8)(m << 1))) m = 1, p--;                                \
            } else if (!(m >>= 1))                                                  \
                m = 0x80, p++;                                                      \
        }                                                                           \
        if (e2 <= dx)                                                               \
            err += dx, p += down;                                                   \
    }
    if (pat != 0xFFFF)
        STEP(int on = pat & 0x8000; pat = (pat << 1 | (on ? 1 : 0)) & 0xFFFF;
             *p = (u8)((*p & ~(m & (on ? o.a1 : o.a0))) ^ (m & (on ? o.x1 : o.x0))))
    if (!o.a1)
        STEP(*p ^= m)
    if (o.x1)
        STEP(*p |= m)
    STEP(*p &= (u8)~m)
#undef STEP
}
/* dash: the line in the RastPort's own pattern, as AmigaOS draws it (22.19, measured on 3.1): LinePtrn (34) from its
 * bit linpatcnt (30) down, one bit per pixel; FRST_DOT (32, bit 0) starts at bit 15; a 0 bit is the BgPen in JAM2 and
 * nothing in JAM1; INVERSVID turns the pattern round. The count goes on where the line ends */
static void line(u8 *rp, s32 x0, s32 y0, s32 x1, s32 y1, u8 pen, u8 mode, int dash)
{
    u8 *bm = *(u8 **)(rp + RP_BitMap);
    u32 pat = 0xFFFF, cnt = 0;
    if (dash) {
        s32 w = x1 > x0 ? x1 - x0 : x0 - x1, h = y1 > y0 ? y1 - y0 : y0 - y1;
        pat = *(u16 *)(rp + 34) ^ (mode & 4 ? 0xFFFFu : 0);
        cnt = *(u16 *)(rp + 32) & 1 ? 15 : rp[30];
        rp[30] = (u8)(cnt - (u32)(w > h ? w : h));
        *(u16 *)(rp + 32) &= (u16)~1u;
    }
    s32 ex = x1, ey = y1;
    ENTER(rp);
    x0 += OX, y0 += OY, x1 += OX, y1 += OY;
    if (bm && c_TypeOfMem((u32)bm)) {
        u32 bpr = *(u16 *)(bm + ZO_BitMap_BytesPerRow);
        s32 l = 0, t = 0, r = (s32)zbm_width(bm) - 1, b = *(u16 *)(bm + ZO_BitMap_Rows) - 1;     /* what may be drawn on */
#ifndef ZINE_BLOB
        if (zd_clip.x0 > l) l = zd_clip.x0;
        if (zd_clip.y0 > t) t = zd_clip.y0;
        if (zd_clip.x1 < r) r = zd_clip.x1;
        if (zd_clip.y1 < b) b = zd_clip.y1;
#endif
        s32 bx0 = x0 < x1 ? x0 : x1, bx1 = x0 < x1 ? x1 : x0, by0 = y0 < y1 ? y0 : y1, by1 = y0 < y1 ? y1 : y0;
        s32 dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0;
        s32 sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
        if (bx1 < l || bx0 > r || by1 < t || by0 > b)
            goto end;
        if (!dy && pat == 0xFFFF) {     /* a row: its bytes at once */
            fill(rp, bx0 - OX, y0 - OY, bx1 - OX, y0 - OY, pen, mode & COMPLEMENT);
            goto end;
        }
        if (bx0 >= l && bx1 <= r && by0 >= t && by1 <= b && !zbm_cx(bm)) {
            u32 o = (u32)y0 * bpr + ((u32)x0 >> 3), n = (u32)(dx > -dy ? dx : -dy), k = 15 - (cnt & 15);
            pat = (pat << k | pat >> (16 - k)) & 0xFFFF;
            for (u32 pl = 0; pl < bm[ZO_BitMap_Depth] && pl < 8; pl++) {
                u8 *p = *(u8 **)(bm + ZO_BitMap_Planes + 4 * pl);
                if (!(rp[RP_Mask] & (1u << pl)) || !p || p == (u8 *)-1)
                    continue;
                struct plop op = { mode & COMPLEMENT ? 0 : 0xFF, mode & COMPLEMENT || (pen >> pl) & 1 ? 0xFF : 0, 0, 0 };
                if ((mode & 3) == 1)
                    op.a0 = 0xFF, op.x0 = (rp[RP_BgPen] >> pl) & 1 ? 0xFF : 0;
                plane_line(p + o, (u8)(0x80 >> (x0 & 7)), sy < 0 ? -(s32)bpr : (s32)bpr, sx < 0, dx, dy, n, pat, op);
            }
            goto end;
        }
        for (u32 n = 0; n < 4096; n++) {    /* no line on a BitMap is longer */
            if (pat >> ((cnt - n) & 15) & 1)
                pixel(bm, x0, y0, pen, mode, rp[RP_Mask]);
            else if ((mode & 3) == 1)
                pixel(bm, x0, y0, rp[RP_BgPen], mode, rp[RP_Mask]);
            if (x0 == x1 && y0 == y1)
                break;
            s32 e2 = 2 * err;
            if (e2 >= dy)
                err += dy, x0 += sx;
            if (e2 <= dx)
                err += dx, y0 += sy;
        }
    }
end:
    *(s16 *)(rp + RP_cp_x) = (s16)ex, *(s16 *)(rp + RP_cp_y) = (s16)ey;
}
void zd_line(u8 *rp, s32 x0, s32 y0, s32 x1, s32 y1, u8 pen, u8 mode) { line(rp, x0, y0, x1, y1, pen, mode, 0); }
void c_Draw(u8 *rp, s16 x, s16 y)
{
    if (rp)
        line(rp, *(s16 *)(rp + RP_cp_x), *(s16 *)(rp + RP_cp_y), (s16)x, (s16)y, rp[RP_FgPen], rp[RP_DrawMode],
             1);
}
void c_PolyDraw(u8 *rp, s16 n, const s16 *xy)
{
    for (s32 i = 0; rp && xy && i < n && i < 4096; i++)
        c_Draw(rp, xy[2 * i], xy[2 * i + 1]);
}

/* WritePixel(rp a1, x d0, y d1) (-324): the FgPen's colour (a pixel outside the BitMap: -1); ReadPixel (-318): the
 * pen at x, y (-1 outside) */
s32 c_WritePixel(u8 *rp, s16 x, s16 y)
{
    u8 *bm = rp && c_TypeOfMem((u32)rp) ? *(u8 **)(rp + RP_BitMap) : 0;
    ENTER(rp);
    x += OX, y += OY;
#ifndef ZINE_BLOB
    if (OUTX(x) || OUTY(y))
        return -1;
#endif
    if (!bm || !c_TypeOfMem((u32)bm) || x < 0 || y < 0 || (u32)x >= zbm_width(bm) ||
        (u32)y >= *(u16 *)(bm + ZO_BitMap_Rows))
        return -1;
    pixel(bm, x, y, rp[RP_FgPen], rp[RP_DrawMode], rp[RP_Mask]);
    return 0;
}
s32 c_ReadPixel(u8 *rp, s16 x, s16 y)
{
    u8 *bm = rp && c_TypeOfMem((u32)rp) ? *(u8 **)(rp + RP_BitMap) : 0;
    ENTER(rp);
    x += OX, y += OY;
#ifndef ZINE_BLOB
    if (OUTX(x) || OUTY(y))
        return -1;
#endif
    if (!bm || !c_TypeOfMem((u32)bm) || x < 0 || y < 0 || (u32)x >= zbm_width(bm) ||
        (u32)y >= *(u16 *)(bm + ZO_BitMap_Rows))
        return -1;
#ifndef ZINE_BLOB
    if (zbm_cx(bm))
        return (s32)gx_cx->get(bm, x, y);
#endif
    u32 o = (u32)y * *(u16 *)(bm + ZO_BitMap_BytesPerRow) + (u32)x / 8, pen = 0;
    for (u32 pl = 0; pl < bm[ZO_BitMap_Depth] && pl < 8; pl++) {
        u8 *p = *(u8 **)(bm + ZO_BitMap_Planes + 4 * pl);
        if (p && p != (u8 *)-1 && (p[o] & (0x80 >> (x & 7))))
            pen |= 1u << pl;
    }
    return (s32)pen;
}

/* DrawBorder(rp a0, border a1, left d0, top d1) (-108): each Border (LeftEdge 0, TopEdge 2, FrontPen 4, DrawMode 6,
 * Count 7, XY 8, NextBorder 12) drawn as Count - 1 lines through its XY pairs, offset by left/top and its own edges */
void c_DrawBorder(u8 *rp, const u8 *b, s16 left, s16 top)
{
    if (!rp || !c_TypeOfMem((u32)rp))
        return;
    for (u32 k = 0; b && c_TypeOfMem((u32)b) && k < 256; k++, b = *(const u8 *const *)(b + 12)) {
        const s16 *xy = *(const s16 *const *)(b + 8);
        u32 cp = *(u32 *)(rp + RP_cp_x), cnt = *(u32 *)(rp + 30);   /* the caller's place and pattern count stay */
        s32 x0 = (s16)left + *(const s16 *)b, y0 = (s16)top + *(const s16 *)(b + 2);
        if (!xy || !c_TypeOfMem((u32)xy))
            continue;
        *(u16 *)(rp + 32) |= 1;
        for (u32 i = 1; i < b[7]; i++)
            line(rp, x0 + xy[2 * i - 2], y0 + xy[2 * i - 1], x0 + xy[2 * i], y0 + xy[2 * i + 1], b[4], b[6], 1);
        *(u32 *)(rp + RP_cp_x) = cp, *(u32 *)(rp + 30) = cnt;
    }
}

/* GetColorMap(entries d0) (-570), FreeColorMap(colorMap a0) (-576): a V39 ColorMap (cm_Type 2; Count 2, ColorTable
 * 4, LowColorBits 12, VPModeID 36), its two tables of 12-bit colours after it, with AmigaOS's
 * colours (defcol.h) */
u32 c_GetColorMap(u32 n)
{
    if (n > 256)
        n = 256;
    u8 *cm = (u8 *)zx_AllocMem(52 + 4 * n, MEMF_PUBLIC | MEMF_CLEAR);
    if (!cm)
        return 0;
    cm[1] = 2;
    *(u16 *)(cm + 2) = (u16)n;
    *(u32 *)(cm + 4) = (u32)(cm + 52);
    *(u32 *)(cm + 12) = (u32)(cm + 52 + 2 * n);     /* LowColorBits */
    *(u32 *)(cm + 36) = ~0u;                        /* VPModeID: none yet */
    for (u32 i = 0; i < n; i++)
        ((u16 *)(cm + 52))[i] = ((u16 *)(cm + 52))[n + i] = (u16)def_col(i);
    return (u32)cm;
}
void c_FreeColorMap(u8 *cm)
{
    if (cm && c_TypeOfMem((u32)cm) && cm[1] == 2 && *(u32 *)(cm + 4) == (u32)(cm + 52))
        zx_FreeMem((u32)cm, 52 + 4u * *(u16 *)(cm + 2));
}
