/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith's picture library (DESIGN D70, docs/d70-zenith.md 6 and 26): one decoder a format (png.c, jpeg.c, bmp.c and
 * show's pic.c: IFF ILBM and GIF), each giving its picture as rows to one sink (struct imgout), and the box
 * reducer every program shares (imgscale.c). No system calls: the decoders, the reducer and the PC's tests build the
 * same files. Programs do not link the decoders: each is a small program of its own, /lib/img/NAME (imgdec.c:
 * NAME [-s W H | -z W H] [-m PIXELS] [-c X Y W H] FILE), run for one picture and writing it as a ZIM1 stream (below)
 * on its standard output; a program pays only for the
 * formats it opens, and a damaged file can only end its decoder. imgload.c (display/lib) starts them. */
#pragma once

#define IMG_MAXW 8192            /* a file's own size at most (pixels across, and lines) */
#define IMG_MAXH 8192
#define IMG_MAXOUT 4096          /* a picture given out at most (across, and lines) */

/* imginfo.flags */
#define IMGF_ALPHA  0x01         /* it has see-through pixels */
#define IMGF_CUT    0x02         /* the file ended inside the picture: the rest is black (or clear) */
#define IMGF_LACE   0x04         /* interlaced or progressive (shown when complete) */
#define IMGF_GREY   0x08         /* grey only */

struct imginfo {
    int fw, fh;                  /* the file's own size in pixels */
    int aw, ah;                  /* its size in square pixels (an Amiga picture's hires or lace lines corrected) */
    unsigned flags;              /* IMGF_* */
    int shrinks;                 /* the decoder can give it 1/2, 1/4, 1/8 as large (JPEG: 3), else 0 */
    int minshrink;               /* the least it can afford (a large progressive JPEG's memory) */
    const char *fmt;             /* "JPEG", "PNG", "BMP", "ILBM", "GIF" */
    char mode[48];               /* in words: "4:2:0, progressive", "HAM6, hires", "8-bit palette" */
};
/* a decoder's sink: begin once (it may set *shrink to 0..in->shrinks: the rows then come (fw + 2^s - 1) >> s
 * pixels across and as many lines fewer; return < 0 to stop: the decoder then gives back what it took and says
 * "stopped"), then every row in order, top first, w pixels of R G B A (straight alpha) */
struct imgout {
    void *ctx;
    int (*begin)(struct imgout *o, const struct imginfo *in, int *shrink);
    void (*row)(struct imgout *o, int y, const unsigned char *rgba, int w);
    /* set by begin (0, 0, 0: all): only the columns nx0..nx1 - 1 and the rows before ny1 of the rows given are read
     * (a tile of a large picture): a decoder may leave the rest undone and stop after row ny1 - 1 */
    int nx0, nx1, ny1;
};

typedef void *(*img_alloc)(unsigned);
typedef void (*img_release)(void *);

/* ---- the decoders: the file f (n bytes) -> 0 (every row given), or the reason (nothing kept) ---- */
const char *jpeg_rows(const unsigned char *f, unsigned n, struct imgout *o, img_alloc, img_release);
const char *bmp_rows(const unsigned char *f, unsigned n, struct imgout *o, img_alloc, img_release);
const char *png_rows(const unsigned char *f, unsigned n, struct imgout *o, img_alloc, img_release);
const char *ilbm_rows(const unsigned char *f, unsigned n, struct imgout *o, img_alloc, img_release);
const char *gif_rows(const unsigned char *f, unsigned n, struct imgout *o, img_alloc, img_release);
/* the format of a file by its first 16 bytes: "jpeg", "png", "bmp", "ilbm", "gif" (the decoders' program names)
 * or 0 */
const char *img_kind(const unsigned char *f, unsigned n);

/* ---- the box reducer (imgscale.c): rows of sw pixels (RGBA straight) in, rows of dw x dh premultiplied
 * 0xAARRGGBB out (bytes A R G B), each the average of the area it covers (dw <= sw, dh <= sh: smaller; larger: each
 * pixel repeated, nearest; smaller by less than half both ways: the two nearest pixels each way weighed, which is
 * nearly the area's average there and a third of the work), only the part x0..x0+cw, y0..y0+ch of the result
 * given ---- */
struct imgscale {
    int sw, sh, dw, dh, x0, y0, cw, ch;
    int sy;                      /* the next source row */
    int oy;                      /* the next output row */
    unsigned *acc;               /* the output row's sums (4 a pixel), cw * 4 */
    unsigned short *hx;          /* the columns' weights (two a source column) */
    unsigned short *hi;          /* the first output column a source column touches */
    unsigned char *hrow;         /* a row reduced across (cw * 4 * 2 bytes, 8.8 fixed) */
    unsigned char *out;          /* an output row, cw * 4 */
    int upx;                     /* across: repeat (1) or average (0) */
    int lin;                     /* made smaller by less than half both ways: linear (two rows of the made row) */
    unsigned short *li;          /* (linear) the first source column, then its weight 0-255, for each column made */
    unsigned char *lrow[2];      /* (linear) source rows made across, A R G B (rows y & 1) */
    void (*emit)(void *ctx, int y, const unsigned char *argb, int w);
    void *ctx;
};
/* -> 0, or -1 (no memory: nothing kept) */
int img_scale_init(struct imgscale *s, int sw, int sh, int dw, int dh, int x0, int y0, int cw, int ch,
                   img_alloc al);
void img_scale_row(struct imgscale *s, const unsigned char *rgba);   /* the next source row */
void img_scale_end(struct imgscale *s, img_release rl);              /* rows not given yet given as clear */

/* ---- the ZIM1 stream: a decoder program's standard output (frozen with D70 stage 10, docs/frozen-interfaces.md).
 * All numbers big-endian. Either
 *   "ZIM1", u32 header bytes (from its start, at least ZIM_HDR), u16 w, h (the rows that follow: w x h), u16 fw, fh,
 *   aw, ah (imginfo's), u16 x0, y0 (where the rows lie in a picture of u16 dw, dh: the whole when x0 = y0 = 0 and
 *   w = dw, h = dh), u16 flags (IMGF_*), u16 shrink (the decoder's own: 0-3), char fmt[8], char mode[48]
 *   (0-padded); then h rows of w pixels, 4 bytes each: A R G B, premultiplied; then "ZIMD" and a u32 0 (done) or
 *   "ZIME", u32 n, n bytes of a reason (the file was damaged after its rows began: the rows given are kept, the rest
 *   clear), or
 *   "ZIME", u32 n, n bytes of the reason nothing came (and no rows).
 * A reader takes a header longer than ZIM_HDR (a later version's) by skipping to its end. */
#define ZIM_HDR 92
