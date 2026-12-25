// SPDX-License-Identifier: GPL-2.0-only
/* (from the desktop audit of 2026-12-24) libFuzzer harness for display/img decoders (png, jpeg, bmp, ilbm, gif) through the same sink as imgdec.c */
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "img.h"
static struct imgscale S; static int scaling, began, sel;
static void *al(unsigned n) { if (n > (64u << 20)) return 0; return malloc(n ? n : 1); }
static void rl(void *p) { free(p); }
static volatile unsigned sink;
static void emit(void *c, int y, const unsigned char *a, int w) { (void)c; (void)y; unsigned s = 0; for (int i = 0; i < w * 4; i++) s += a[i]; sink += s; }
static int begin(struct imgout *o, const struct imginfo *in, int *shrink)
{
    began = 1;
    if (in->fw < 1 || in->fh < 1 || in->aw < 1 || in->ah < 1 || in->fw > IMG_MAXW || in->fh > IMG_MAXH) abort();
    int s = (sel >> 3) & 3; if (s < in->minshrink) s = in->minshrink; if (s > in->shrinks) s = in->shrinks;
    *shrink = s;
    int sw = (in->fw + (1 << s) - 1) >> s, sh = (in->fh + (1 << s) - 1) >> s;
    scaling = 1;
    int dw = sw > 64 ? 64 : sw, dh = sh > 48 ? 48 : sh;
    if (img_scale_init(&S, sw, sh, dw, dh, 0, 0, dw, dh, al) < 0) { scaling = 0; return -1; }
    S.emit = emit;
    (void)o;
    return 0;
}
static void row(struct imgout *o, int y, const unsigned char *rgba, int w) { (void)o; (void)y; (void)w; img_scale_row(&S, rgba); }
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    if (n < 2) return 0;
    sel = d[0]; d++; n--;
    struct imgout o = { 0, begin, row, 0, 0, 0 };
    began = scaling = 0;
    switch (sel % 5) {
    case 0: png_rows(d, n, &o, al, rl); break;
    case 1: jpeg_rows(d, n, &o, al, rl); break;
    case 2: bmp_rows(d, n, &o, al, rl); break;
    case 3: ilbm_rows(d, n, &o, al, rl); break;
    default: gif_rows(d, n, &o, al, rl); break;
    }
    if (began && scaling) img_scale_end(&S, rl);
    return 0;
}
