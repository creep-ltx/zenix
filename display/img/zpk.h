/* SPDX-License-Identifier: GPL-2.0-only */
/* A theme's pictures decoded ahead (DESIGN D70, docs/d70-zenith.md 25.1): the file pack.1x in a theme's folder holds
 * its 1x pictures (the parts, the pointer, the icons at 16 and 32, the wallpaper's tile and art) as premultiplied
 * ARGB, each packed by a QOI-like coder of our own words (a byte-oriented run, index, difference and literal code:
 * no inflate, a few operations a pixel), so a theme's first start decodes nothing slow. Written by tools/mkthemes.py
 * from the committed PNGs; the PNGs stay the theme's source (a theme without a pack, or a 2x scale, decodes them).
 *
 * The file (big-endian):
 *   "ZTP1"  u32 hash (FNV-1a 32 of the folder's theme file: a pack for another theme file is not used)
 *   u16 count, u16 0
 *   count entries, sorted by name (strcmp order): u8 n (1-31), n bytes of name, a 0, one more 0 when n is odd (each
 *   entry an even length), u16 w, u16 h (1-2048), u32 offset (from the file's start), u32 bytes
 *   the entries' packed pixels
 * A name is the picture's path in the folder without ".png" ("button-normal", "icons/16/folder", "pointer", "art").
 *
 * The coder: pixels 0xAARRGGBB from the top left, row after row; prev starts at 0 (transparent), an index of 64
 * pixels at 0. Each code:
 *   0x00-0x3F  index[i]
 *   0x40-0x7F  prev with r + (b5..4) - 2, g + (b3..2) - 2, b + (b1..0) - 2 (each gun modulo 256), alpha kept
 *   0x80-0xBF  dg = (b5..0) - 32, then a byte: r + dg + (hi nibble) - 8, g + dg, b + dg + (lo nibble) - 8, alpha kept
 *   0xC0-0xFD  prev repeated (b5..0) + 1 times (1-62)
 *   0xFE r g b       alpha kept
 *   0xFF a r g b
 * after every code but a run, index[(r * 3 + g * 5 + b * 7 + a * 11) & 63] = the pixel (after a run too: the same
 * pixel, so it is already there). */
#pragma once

#define ZPK_MAGIC 0x5A545031u           /* "ZTP1" */
#define ZPK_NAME  32                    /* a name's room, its 0 included */

struct zpk_ent { const char *name; unsigned w, h, off, bytes; };
/* the pack f (n bytes) checked and its entries listed into e (room for max; names point into f) -> the count, -1 a
 * damaged or foreign file; *hash its theme file's */
int zpk_index(const unsigned char *f, unsigned n, struct zpk_ent *e, int max, unsigned *hash);
/* entry e's pixels into out (w * h longs) -> 0, -1 damaged (out partly written) */
int zpk_decode(const unsigned char *f, const struct zpk_ent *e, unsigned *out);
/* FNV-1a 32 of n bytes (the pack's stamp of its theme file) */
unsigned zpk_hash(const unsigned char *p, unsigned n);
