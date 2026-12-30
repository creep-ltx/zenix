/* SPDX-License-Identifier: GPL-2.0-only */
/* utility.library's tag calls beyond the shared butil.c, for the guest runtime only (DESIGN D57,
 * docs/d57-zine-guest.md 16.5: "hooks and tag lists in full"; take-over's blob does not carry them): FilterTagChanges,
 * MapTags, RefreshTagItemClones, FilterTagItems, ApplyTagChanges. Written from the utility autodoc and the NDK's
 * names and numbers (utility/tagitem.h); never from AmigaOS code. */
#include "guest.h"

u32 c_TagInArray(u32 tag, const u32 *a);    /* butil.c */
#define TAG_IGNORE 1
#define TAGFILTER_AND 0
#define MAP_KEEP_NOT_FOUND 1

/* PackStructureTags, UnpackStructureTags (-210, -216; V39, 23.48): tag values into a structure and back by a table (the
 * NDK's utility/pack.h): its first long the base tag, then an entry a long: bit 31 signed (a flag: turned over), 30 not
 * out of the structure, 29 not into it, 28-27 byte, word, long or flag, 26 the tag's being there is TRUE, 25-16 the tag from
 * the base, 15-13 the flag's bit, 12-0 the offset; -1: a new base follows, 0: the end. How many were done */
static u32 pack(u8 *st, const u32 *tab, u32 *tl, int in)
{
    u32 n = 0, base = 0, e;
    if (!st || !tab || !tl)
        return 0;
    base = *tab++;
    while ((e = *tab++)) {
        if (e == ~0u) {
            base = *tab++;
            continue;
        }
        u32 *t = e & (in ? 1u << 29 : 1u << 30) ? 0 : (u32 *)c_FindTagItem(base + (e >> 16 & 0x3FF), (zu32 *)tl);
        if (!t)
            continue;
        u8 *p = st + (e & 0x1FFF), m = (u8)(1 << (e >> 13 & 7));
        int kind = e >> 27 & 3, neg = (e >> 31) != 0;
        n++;
        if (in) {
            u32 v = t[1];
            if (kind == 0) *p = (u8)v;
            else if (kind == 1) P16(p, 0) = (u16)v;
            else if (kind == 2) P32(p, 0) = v;
            else *p = (e & 1u << 26 || v) != neg ? *p | m : *p & (u8)~m;
        } else
            *(u32 *)t[1] = kind == 0 ? neg ? (u32)(s8)*p : *p : kind == 1 ? neg ? (u32)(s16)P16(p, 0) : P16(p, 0) :
                           kind == 2 ? P32(p, 0) : (u32)(((*p & m) != 0) != neg);
    }
    return n;
}
u32 g_PackStructureTags(u8 *st, const u32 *tab, u32 *tl) { return pack(st, tab, tl, 1); }
u32 g_UnpackStructureTags(u8 *st, const u32 *tab, u32 *tl) { return pack(st, tab, tl, 0); }

/* FilterTagChanges(changeList a0, originalList a1, apply d0) (-54): a change equal to the original made TAG_IGNORE; the
 * others written into the original when apply */
void g_FilterTagChanges(u32 *chg, u32 *orig, u32 apply)
{
    u32 *t;
    zu32 *l = (zu32 *)chg;
    while ((t = (u32 *)c_NextTagItem(&l))) {
        u32 *o = (u32 *)c_FindTagItem(t[0], (zu32 *)orig);
        if (o && o[1] == t[1])
            t[0] = TAG_IGNORE;
        else if (o && apply)
            o[1] = t[1];
    }
}
/* MapTags(tagList a0, mapList a1, mapType d0) (-60): each tag found in mapList as a pair's first becomes its second;
 * one not found is kept (MAP_KEEP_NOT_FOUND) or made TAG_IGNORE (MAP_REMOVE_NOT_FOUND) */
void g_MapTags(u32 *tl, u32 *map, u32 type)
{
    u32 *t;
    zu32 *l = (zu32 *)tl;
    while ((t = (u32 *)c_NextTagItem(&l))) {
        u32 *m = map ? (u32 *)c_FindTagItem(t[0], (zu32 *)map) : 0;
        if (m)
            t[0] = m[1];
        else if (type != MAP_KEEP_NOT_FOUND)
            t[0] = TAG_IGNORE;
    }
}
/* RefreshTagItemClones(clone a0, original a1) (-84): the clone (CloneTagItems' copy) made the original again */
void g_RefreshTagItemClones(u32 *clone, u32 *orig)
{
    u32 *t;
    zu32 *l = (zu32 *)orig;
    if (!clone)
        return;
    while ((t = (u32 *)c_NextTagItem(&l)))
        *clone++ = t[0], *clone++ = t[1];
    *clone = 0;
}
/* FilterTagItems(tagList a0, filterArray a1, logic d0) (-96): the tags kept (TAGFILTER_AND: those in the array;
 * TAGFILTER_NOT: those not in it), the others TAG_IGNORE; the number kept */
u32 g_FilterTagItems(u32 *tl, const u32 *arr, u32 logic)
{
    u32 *t, n = 0;
    zu32 *l = (zu32 *)tl;
    while ((t = (u32 *)c_NextTagItem(&l))) {
        int in = (int)c_TagInArray(t[0], arr);
        if (in == (logic == TAGFILTER_AND))
            n++;
        else
            t[0] = TAG_IGNORE;
    }
    return n;
}
/* ApplyTagChanges(list a0, changeList a1) (-186): each change's data written into the list's tag of the same ID */
void g_ApplyTagChanges(u32 *list, u32 *chg)
{
    u32 *t;
    zu32 *l = (zu32 *)chg;
    while ((t = (u32 *)c_NextTagItem(&l))) {
        u32 *o = (u32 *)c_FindTagItem(t[0], (zu32 *)list);
        if (o)
            o[1] = t[1];
    }
}

/* graphics' VideoControl(cm a0, tags a1) (-708) for the desktop's windows (22): the questions a program asks of a
 * screen's ColorMap are answered (its mode's ID, its ViewPort, everything else 0: no genlock, no blanked border, the
 * default sprites); what would change the display is the desktop's and is left alone. 0, as for a list understood */
u32 g_VideoControl(u8 *cm, u32 *t)
{
    for (int n = 0; cm && t && n < 200; n++) {
        u32 tag = t[0];
        if (tag == 0)
            break;
        if (tag == 2) {                 /* TAG_MORE */
            t = (u32 *)t[1];
            continue;
        }
        if (tag == 3)                   /* TAG_SKIP */
            t += 2 * t[1];
        else if (tag == 0x80000020u)    /* VTAG_VPMODEID_GET */
            t[1] = P8(cm, 1) == 2 ? P32(cm, 36) : ~0u;
        else if (tag == 0x80000013u) {  /* VTAG_VIEWPORTEXTRA_GET: DisplayClip the part seen, the whole ViewPort (reqtools
                                         * sizes its requesters by it) */
            static u8 vpe[72];
            const u8 *vp = (const u8 *)P32(cm, 20);
            P32(vpe, 24) = (u32)vp;
            P16(vpe, 32) = vp ? (u16)(P16(vp, 24) - 1) : 639, P16(vpe, 34) = vp ? (u16)(P16(vp, 26) - 1) : 255;
            t[1] = (u32)vpe;
        } else if (tag == 0x8000001Bu)  /* VTAG_ATTACH_CM_GET */
            t[1] = P32(cm, 20);
        else if (tag == 0x80000037u) {  /* VTAG_IMMEDIATE: 0, no MakeVPort needed */
            if (t[1])
                *(u32 *)t[1] = 0;
        } else {                        /* the other questions (graphics/videocontrol.h's VTAG_*_GET) */
            static const u8 get[] = { 0x0F, 0x11, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1C, 0x1D, 0x23, 0x26, 0x27,
                                      0x28, 0x29, 0x2E, 0x32, 0x34, 0x36, 0x39, 0x3C };
            for (u32 i = 0; i < sizeof get; i++)
                if (tag == 0x80000000u + get[i])
                    t[1] = 0;
        }
        t += 2;
    }
    return 0;
}

/* ScalerDiv(factor d0, numerator d1, denominator d2) (-684): factor * numerator / denominator, to the nearest, >= 1 */
u32 g_ScalerDiv(u16 f, u16 n, u16 d)
{
    u32 r = d ? (f * n + d / 2) / d : 0;
    return r ? r : 1;
}
/* BitMapScale(bitScaleArgs a0) (-678): a part of one BitMap made larger or smaller into another; the size it got is
 * written back. Planes in ordinary memory: a pixel at a time, by the CPU */
void g_BitMapScale(u8 *a)
{
    if (!a)
        return;
    u32 sx = P16(a, 0), sy = P16(a, 2), sw = P16(a, 4), sh = P16(a, 6), dx = P16(a, 12), dy = P16(a, 14);
    u32 dw = g_ScalerDiv(sw, P16(a, 20), P16(a, 8)), dh = g_ScalerDiv(sh, P16(a, 22), P16(a, 10));
    const u8 *s = (const u8 *)P32(a, 24);
    u8 *d = (u8 *)P32(a, 28);
    P16(a, 16) = (u16)dw, P16(a, 18) = (u16)dh;
    if (!s || !d || !sw || !sh)
        return;
    if (zbm_cx(s) || zbm_cx(d)) {
        gx_cx->scale(s, (int)sx, (int)sy, (int)sw, (int)sh, d, (int)dx, (int)dy, (int)dw, (int)dh);
        return;
    }
    u32 sb = P16(s, 0), db = P16(d, 0), deep = P8(s, 5) < P8(d, 5) ? P8(s, 5) : P8(d, 5);
    for (u32 y = 0; y < dh && dy + y < P16(d, 2); y++) {
        u32 fy = sy + y * sh / dh;
        for (u32 p = 0; p < deep && p < 8 && fy < P16(s, 2); p++) {
            const u8 *sp = (const u8 *)P32(s, 8 + 4 * p);
            u8 *dp = (u8 *)P32(d, 8 + 4 * p);
            if (!dp || !sp)
                continue;
            dp += (dy + y) * db;
            u32 e = 0, fx = sx;         /* (x * sw / dw without a division a pixel) */
            for (u32 x = dx; x < dx + dw && x < db * 8; x++) {
                u8 m = (u8)(0x80 >> (x & 7));
                int on = sp == (const u8 *)~0u ? 1 : fx < sb * 8 ? (sp[fy * sb + (fx >> 3)] << (fx & 7)) & 0x80 : 0;
                dp[x >> 3] = on ? dp[x >> 3] | m : dp[x >> 3] & (u8)~m;
                for (e += sw; e >= dw; e -= dw)
                    fx++;
            }
        }
    }
}
