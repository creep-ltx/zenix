/* SPDX-License-Identifier: GPL-2.0-only */
/* The BMP decoder of Zenith's picture library (DESIGN D70, docs/d70-zenith.md 6 and 26; display/img/img.h), written
 * from Microsoft's documentation of the bitmap file (BITMAPFILEHEADER, BITMAPCOREHEADER, BITMAPINFOHEADER and its V4
 * and V5 growths): 1, 4, 8, 16, 24 and 32 bits a pixel, a palette, RLE8 and RLE4, bit fields (16 and 32 bits, an
 * alpha mask when the header has one), bottom-up and top-down rows. A 32-bit picture without an alpha mask is opaque
 * (its fourth byte is unused, as the format says). Uncompressed rows are read straight from the file (no copy of the
 * picture); a run-length one is unpacked into one byte a pixel first. Everything read is checked. */
#include "img.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
#define HOT __attribute__((optimize("O2")))

static u32 le16(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8; }
static u32 le32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
static void zero(void *d, u32 n) { u8 *q = d; while (n--) *q++ = 0; }

/* a mask's shift and width; a value v of it scaled to 0..255 */
struct field { u32 mask; int sh, bits; };
static void field(struct field *f, u32 m)
{
    f->mask = m;
    f->sh = f->bits = 0;
    if (!m)
        return;
    while (!(m & 1)) { m >>= 1; f->sh++; }
    while (m & 1) { m >>= 1; f->bits++; }
}
static u8 fget(const struct field *f, u32 v)
{
    if (!f->bits)
        return 0;
    u32 x = (v & f->mask) >> f->sh;
    if (f->bits >= 8)
        return (u8)(x >> (f->bits - 8));
    u32 mx = (1u << f->bits) - 1;
    return (u8)((x * 255 + mx / 2) / mx);
}

/* RLE8 / RLE4 into idx (w x h bytes, bottom row first as the file has it) -> 0 complete, 1 cut short */
static int rle(const u8 *s, const u8 *e, u8 *idx, int w, int h, int four)
{
    int x = 0, y = 0;
    while (s + 2 <= e) {
        u32 n = s[0], c = s[1];
        s += 2;
        if (n) {                        /* a run of n pixels */
            for (u32 i = 0; i < n && x < w; i++, x++)
                if (y < h) idx[(u32)y * (u32)w + (u32)x] = (u8)(four ? (i & 1 ? c & 15 : c >> 4) : c);
            continue;
        }
        if (c == 0) { x = 0; y++; }     /* end of line */
        else if (c == 1) return 0;      /* end of picture */
        else if (c == 2) {              /* a move */
            if (s + 2 > e) return 1;
            x += s[0];
            y += s[1];
            s += 2;
            if (x > w)
                x = w;                  /* (a move past the row: held there, never counted on) */
        } else {                        /* c pixels as they are, the run padded to a word */
            u32 bytes = four ? (c + 1) / 2 : c;
            if ((u32)(e - s) < bytes) return 1;
            for (u32 i = 0; i < c && x < w; i++, x++)
                if (y < h)
                    idx[(u32)y * (u32)w + (u32)x] = (u8)(four ? (i & 1 ? s[i / 2] & 15 : s[i / 2] >> 4) : s[i]);
            s += (bytes + 1) & ~1u;
        }
        if (y >= h)
            return 0;
    }
    return 1;
}

const char *bmp_rows(const unsigned char *f, unsigned n, struct imgout *io, img_alloc al, img_release rl)
{
    if (n < 26 || f[0] != 'B' || f[1] != 'M')
        return "not a BMP";
    u32 off = le32(f + 10), hs = le32(f + 14);
    const u8 *h = f + 14;
    int w, ht, bpp, comp = 0, ncol = 0, pal4 = 1;
    u32 masks[4] = { 0, 0, 0, 0 };
    if (hs == 12) {                     /* the OS/2 core header */
        w = (int)le16(h + 4);
        ht = (int)(short)le16(h + 6);
        bpp = (int)le16(h + 10);
        pal4 = 0;
    } else if (hs >= 40 && hs <= 124 && 14 + hs <= n) {
        w = (int)le32(h + 4);
        ht = (int)le32(h + 8);
        bpp = (int)le16(h + 14);
        comp = (int)le32(h + 16);
        ncol = (int)le32(h + 32);
        if (hs >= 52) { masks[0] = le32(h + 40); masks[1] = le32(h + 44); masks[2] = le32(h + 48); }
        if (hs >= 56) masks[3] = le32(h + 52);
    } else
        return "not shown: its header";
    if (14 + hs > n)
        return "damaged (cut short in its header)";
    int topdown = ht < 0;
    if (topdown && ht < -IMG_MAXH)
        return "too big (8192 x 8192 at most)";     /* (before the negation: INT_MIN has no positive) */
    if (topdown)
        ht = -ht;
    if (w <= 0 || ht <= 0)
        return "damaged (no size)";
    if (w > IMG_MAXW || ht > IMG_MAXH)
        return "too big (8192 x 8192 at most)";
    if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32)
        return "not shown: its bits a pixel";
    /* the masks after a 40-byte header (bit fields), or the defaults */
    if ((comp == 3 || comp == 6) && hs == 40) {
        u32 nm = comp == 6 ? 4 : 3;
        if (14 + 40 + nm * 4 > n)
            return "damaged (its bit fields)";
        for (u32 i = 0; i < nm; i++)
            masks[i] = le32(f + 54 + i * 4);
    }
    if (comp == 3 || comp == 6) {
        if (bpp != 16 && bpp != 32)
            return "damaged (bit fields at its bits a pixel)";
    } else if (comp == 0) {
        if (bpp == 16) { masks[0] = 0x7C00; masks[1] = 0x03E0; masks[2] = 0x001F; masks[3] = 0; }
        if (bpp == 32) { masks[0] = 0xFF0000; masks[1] = 0xFF00; masks[2] = 0xFF; masks[3] = 0; }
    } else if (comp == 1) {
        if (bpp != 8) return "damaged (RLE8 at its bits a pixel)";
    } else if (comp == 2) {
        if (bpp != 4) return "damaged (RLE4 at its bits a pixel)";
    } else
        return comp == 4 || comp == 5 ? "not shown: a JPEG or PNG inside a BMP" : "not shown: its compression";
    struct field fl[4];
    for (int i = 0; i < 4; i++)
        field(&fl[i], masks[i]);
    /* the palette */
    u8 pal[256 * 3];
    zero(pal, sizeof pal);
    if (bpp <= 8) {
        int most = 1 << bpp;
        if (ncol <= 0 || ncol > most)
            ncol = most;
        u32 ps = 14 + hs + ((comp == 3) && hs == 40 ? 12 : comp == 6 && hs == 40 ? 16 : 0), es = pal4 ? 4 : 3;
        for (int i = 0; i < ncol; i++) {
            u32 at = ps + (u32)i * es;
            if (at + 3 > n || at + 3 > off)
                break;
            pal[i * 3] = f[at + 2];
            pal[i * 3 + 1] = f[at + 1];
            pal[i * 3 + 2] = f[at];
        }
    }
    if (off >= n)
        return "damaged (no pixels)";
    u32 stride = (((u32)w * (u32)bpp + 31) / 32) * 4;
    struct imginfo in;
    zero(&in, sizeof in);
    in.fw = in.aw = w;
    in.fh = in.ah = ht;
    in.fmt = "BMP";
    in.flags = fl[3].bits ? IMGF_ALPHA : 0;
    const char *md = bpp <= 8 ? (comp ? (bpp == 8 ? "8-bit palette, RLE8" : "4-bit palette, RLE4") :
                                 bpp == 1 ? "1-bit palette" : bpp == 4 ? "4-bit palette" : "8-bit palette") :
                     bpp == 16 ? "16-bit" : bpp == 24 ? "24-bit" : fl[3].bits ? "32-bit with alpha" : "32-bit";
    for (int i = 0; md[i] && i < 47; i++)
        in.mode[i] = md[i];
    int shrink = 0;
    if (io->begin(io, &in, &shrink) < 0)
        return "stopped";
    u8 *row = al((u32)w * 4 + 16), *idx = 0;
    if (!row)
        return "out of memory";
    int cut = 0;
    if (comp == 1 || comp == 2) {
        if ((u32)w * (u32)ht > (16u << 20)) {       /* (each at most 8192: no overflow) */
            rl(row);
            return "too big for memory (16 million pixels run-length coded)";
        }
        idx = al((u32)w * (u32)ht);
        if (!idx) {
            rl(row);
            return "out of memory";
        }
        zero(idx, (u32)w * (u32)ht);
        cut = rle(f + off, f + n, idx, w, ht, comp == 2);
    }
    for (int y = 0; y < ht; y++) {
        int fy = topdown ? y : ht - 1 - y;
        u8 *o = row;
        if (idx) {
            const u8 *s = idx + (u32)fy * (u32)w;
            for (int x = 0; x < w; x++, o += 4) {
                const u8 *c = pal + s[x] * 3;
                o[0] = c[0]; o[1] = c[1]; o[2] = c[2]; o[3] = 255;
            }
        } else {
            u32 at = off + (u32)fy * stride;
            if (at > n || n - at < ((u32)w * (u32)bpp + 7) / 8) {     /* the file ends before this row */
                cut = 1;
                for (int x = 0; x < w; x++, o += 4)
                    o[0] = o[1] = o[2] = o[3] = 0;
            } else {
                const u8 *s = f + at;
                for (int x = 0; x < w; x++, o += 4) {
                    if (bpp <= 8) {
                        u32 v = bpp == 8 ? s[x] : bpp == 4 ? (s[x >> 1] >> (x & 1 ? 0 : 4)) & 15 :
                                (s[x >> 3] >> (7 - (x & 7))) & 1;
                        const u8 *c = pal + v * 3;
                        o[0] = c[0]; o[1] = c[1]; o[2] = c[2]; o[3] = 255;
                    } else if (bpp == 24) {
                        const u8 *p = s + x * 3;
                        o[0] = p[2]; o[1] = p[1]; o[2] = p[0]; o[3] = 255;
                    } else {
                        u32 v = bpp == 16 ? le16(s + x * 2) : le32(s + x * 4);
                        o[0] = fget(&fl[0], v);
                        o[1] = fget(&fl[1], v);
                        o[2] = fget(&fl[2], v);
                        o[3] = fl[3].bits ? fget(&fl[3], v) : 255;
                    }
                }
            }
        }
        io->row(io, y, row, w);
    }
    if (idx)
        rl(idx);
    rl(row);
    return cut ? "damaged (cut short: the rest is black)" : 0;
}
