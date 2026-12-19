/* SPDX-License-Identifier: GPL-2.0-only */
/* ZAF1, a smooth (anti-aliased) font at one size (DESIGN D70, docs/d70-zenith.md 4.8 and 5; frozen in
 * docs/frozen-interfaces.md): /var/cache/fonts/NAME/SIZE.aa, written by `ttf2font -a` from a TrueType font, read by
 * Zenith's display server (displayd-zenith). Big-endian, all offsets from the file's start:
 *   0  "ZAF1"
 *   4  u16 the header's size (32)       6  u16 flags (ZAFF_*; 0 in a file of version 1)
 *   8  u16 lines (the line's height)   10  u16 the baseline's line from the top (0 .. lines - 1)
 *  12  u16 the nominal width            14  u16 glyphs (1 .. ZAF_MAXG)
 *  16  u32 the file's size             20  u32 the .ttf's size   24  u32 the .ttf's time (the stamp)
 *  28  u16 the renderer's version (ZAF_VER)                     30  u16 the size asked for (lines)
 *  32  the glyphs' records, ZAF_REC bytes each, by code point (rising, no two the same):
 *      u32 code point, u32 its coverage's offset, u8 w, u8 h (the ink's pixels), s8 x0 (the ink's left edge right
 *      of the pen), u8 top (the ink's first row, from the line's top), u8 advance (whole pixels, rounded),
 *      s8 (D107, with ZAFF_FRAC; else 0) the exact advance minus the whole one in 1/64 pixel (-32 .. 32), 2 bytes 0
 *  then the coverage: each glyph h rows of (w + 1) / 2 bytes, two pixels a byte (the left one in the high half),
 *  0 (nothing) .. 15 (covered); a glyph of w or h 0 (a space) has none.
 * No system calls: ttf2font, the display server and the PC's test read it the same way. */
#pragma once

#define ZAF_HDR  32
#define ZAF_REC  16
#define ZAF_VER  2               /* (D107: 2 adds ZAFF_FRAC; a version-1 file still loads: its stamp only makes the
                                 * server draw the size again once) */
#define ZAFF_FRAC 1             /* (flags) each record's byte 13 holds its advance's fraction (D107) */
#define ZAF_MAXG 1024           /* glyphs a size (Latin, Greek, Cyrillic, the common symbols: docs/d70-zenith.md 4.8) */
#define ZAF_MAXFILE (1u << 20)

static inline unsigned zaf_16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }
static inline unsigned zaf_32(const unsigned char *p)
{
    return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}
/* 0 when d (n bytes) is a whole ZAF1 file whose every record and picture lies inside it, lines 1-64, baseline in
 * them, each ink within the line and 64 pixels; else the reason */
static inline const char *zaf_check(const unsigned char *d, unsigned n)
{
    if (n < ZAF_HDR || d[0] != 'Z' || d[1] != 'A' || d[2] != 'F' || d[3] != '1' || zaf_16(d + 4) != ZAF_HDR)
        return "not a ZAF1 font";
    unsigned lines = zaf_16(d + 8), base = zaf_16(d + 10), ng = zaf_16(d + 14);
    if (zaf_32(d + 16) != n || !lines || lines > 64 || base >= lines || !ng || ng > ZAF_MAXG ||
        ZAF_HDR + ng * ZAF_REC > n)
        return "a damaged ZAF1 font";
    unsigned last = 0;
    for (unsigned i = 0; i < ng; i++) {
        const unsigned char *r = d + ZAF_HDR + i * ZAF_REC;
        unsigned cp = zaf_32(r), off = zaf_32(r + 4), w = r[8], h = r[9], top = r[11];
        int x0 = (signed char)r[10];
        if ((i && cp <= last) || cp > 0x10FFFF || w > 64 || h > lines || top + h > lines || x0 < -64 || x0 > 64 ||
            off > n || ((w + 1) / 2) * h > n - off)
            return "a damaged ZAF1 font";
        last = cp;
    }
    return 0;
}
/* (D107) a record's exact advance in 1/64 pixel (its whole advance when the file has no fractions) */
static inline int zaf_adv64(const unsigned char *d, const unsigned char *r)
{
    return (int)r[12] * 64 + ((d[7] & ZAFF_FRAC) ? (signed char)r[13] : 0);
}
/* the record of code point cp in a checked file, or 0 */
static inline const unsigned char *zaf_find(const unsigned char *d, unsigned cp)
{
    unsigned lo = 0, hi = zaf_16(d + 14);
    while (lo < hi) {
        unsigned m = (lo + hi) / 2, v = zaf_32(d + ZAF_HDR + m * ZAF_REC);
        if (v == cp)
            return d + ZAF_HDR + m * ZAF_REC;
        if (v < cp) lo = m + 1; else hi = m;
    }
    return 0;
}
/* 1 when the checked file d carries the stamp of this .ttf (its size and time), this version and this size */
static inline int zaf_stamp_ok(const unsigned char *d, unsigned tsize, unsigned tmtime, int size)
{
    return zaf_32(d + 20) == tsize && zaf_32(d + 24) == tmtime && zaf_16(d + 28) == ZAF_VER &&
           zaf_16(d + 30) == (unsigned)size;
}
