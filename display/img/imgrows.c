/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith's picture library (display/img/img.h): PNG, IFF ILBM and GIF given as rows
 * through the library's sink, over their decoders as show and the kit use them (png.c: the picture whole in RGBA;
 * pic.c: the planes or the colour numbers, made into rows by pic_row). Each in its own function section: a decoder
 * program links only its own. No system calls. */
#include "img.h"
#include "png.h"
#include "pic.h"

typedef unsigned char u8;
typedef unsigned int u32;

static void zero(void *d, u32 n) { u8 *q = d; while (n--) *q++ = 0; }
static void put(char *o, const char *s) { int i = 0; for (; s[i] && i < 47; i++) o[i] = s[i]; o[i] = 0; }

const char *png_rows(const unsigned char *f, unsigned n, struct imgout *io, img_alloc al, img_release rl)
{
    struct png p;
    const char *why = png_decode(f, n, &p, al, rl);
    if (why)
        return why;
    struct imginfo in;
    zero(&in, sizeof in);
    in.fw = in.aw = p.w;
    in.fh = in.ah = p.h;
    in.fmt = "PNG";
    in.flags = (p.flags & PNG_ALPHA ? IMGF_ALPHA : 0) | (p.flags & PNG_LACE ? IMGF_LACE : 0) |
               (p.flags & PNG_CUT ? IMGF_CUT : 0) | (p.ctype == 0 || p.ctype == 4 ? IMGF_GREY : 0);
    static const char *const ct[7] = { "grey", "", "RGB", "palette", "grey and alpha", "", "RGB and alpha" };
    char m[48];
    int k = 0, d = p.depth;
    if (d >= 10) m[k++] = (char)('0' + d / 10);
    m[k++] = (char)('0' + d % 10);
    const char *s = "-bit ";
    while (*s) m[k++] = *s++;
    for (s = p.ctype <= 6 ? ct[p.ctype] : ""; *s && k < 40; ) m[k++] = *s++;
    if (p.flags & PNG_LACE)
        for (s = ", interlaced"; *s && k < 47; ) m[k++] = *s++;
    m[k] = 0;
    put(in.mode, m);
    int shrink = 0;
    if (io->begin(io, &in, &shrink) < 0) {
        rl(p.rgba);
        return "stopped";
    }
    for (int y = 0; y < p.h; y++)
        io->row(io, y, p.rgba + (u32)y * (u32)p.w * 4, p.w);
    rl(p.rgba);
    return p.flags & PNG_CUT ? "damaged (cut short: the rest is clear)" : 0;
}

/* an Amiga picture's size in square pixels: a lores pixel is about as wide as a non-interlaced line is tall; hires
 * half as wide, super-hires a quarter; interlaced lines half as tall */
static void square(const struct pic *p, int *aw, int *ah)
{
    u32 wu = p->flags & PIC_SQUARE ? 2 : p->flags & PIC_SHRES ? 1 : p->flags & PIC_HIRES ? 2 : 4;
    u32 hu = p->flags & PIC_SQUARE ? 2 : p->flags & PIC_LACE ? 2 : 4;
    u32 g = wu < hu ? wu : hu;
    *aw = (int)((u32)p->w * wu / g);
    *ah = (int)((u32)p->h * hu / g);
}
static const char *pic_rows(const unsigned char *f, unsigned n, struct imgout *io, img_alloc al, img_release rl,
                            int ilbm)
{
    const char *k = pic_kind(f, n);
    if (!k || (k[0] == 'I') != ilbm)
        return ilbm ? "not an IFF ILBM" : "not a GIF";
    struct pic p;
    const char *why = pic_decode(f, n, &p, al, rl);
    if (why)
        return why;
    struct imginfo in;
    zero(&in, sizeof in);
    in.fw = p.w;
    in.fh = p.h;
    square(&p, &in.aw, &in.ah);
    in.fmt = p.fmt;
    in.flags = p.flags & PIC_CUT ? IMGF_CUT : 0;
    pic_mode(&p, in.mode, sizeof in.mode);
    int shrink = 0;
    u8 *row = al((u32)p.w * 4 + 32);
    if (!row) {
        rl(p.data);
        return "out of memory";
    }
    if (io->begin(io, &in, &shrink) < 0) {
        rl(row);
        rl(p.data);
        return "stopped";
    }
    for (int y = 0; y < p.h; y++) {
        pic_row(&p, y, row);            /* RGB at the start, the rest its scratch */
        for (int x = p.w - 1; x >= 0; x--) {    /* spread to RGBA from the end (the scratch is past 3 w) */
            row[x * 4 + 3] = 255;
            row[x * 4 + 2] = row[x * 3 + 2];
            row[x * 4 + 1] = row[x * 3 + 1];
            row[x * 4] = row[x * 3];
        }
        io->row(io, y, row, p.w);
    }
    rl(row);
    rl(p.data);
    return p.flags & PIC_CUT ? "damaged (cut short: the rest is colour 0)" : 0;
}
const char *ilbm_rows(const unsigned char *f, unsigned n, struct imgout *io, img_alloc al, img_release rl)
{
    return pic_rows(f, n, io, al, rl, 1);
}
const char *gif_rows(const unsigned char *f, unsigned n, struct imgout *io, img_alloc al, img_release rl)
{
    return pic_rows(f, n, io, al, rl, 0);
}
