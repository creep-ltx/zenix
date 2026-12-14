/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith's picture library on the PC (display/img/: jpeg.c, bmp.c, imgrows.c with png.c and pic.c, imgscale.c; DESIGN
 * D70 stage 10, docs/d70-zenith.md 26), under AddressSanitizer and UBSan, driven by tools/img-host-test.sh:
 *   img-host-test rows FILE SHRINK OUT          the decoder's rows (RGBA straight) at 1 / 2^SHRINK (JPEG), as
 *                                               "W H\n" and W x H x 4 bytes; the reason on the output, status 1
 *   img-host-test scale FILE DW DH X Y W H OUT  the rows through the reducer, the part X, Y, W x H of DW x DH (A R G B
 *                                               premultiplied), as above
 *   img-host-test fuzz FILE N SEED              N damaged copies decoded (bytes changed, cut, repeated): none may
 *                                               read or write outside (the sanitizers end the test if one does) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../display/img/img.h"

static unsigned char *outp;
static int ow, oh, want_shrink, got_rows, began;
static struct imgscale S;
static int scaling, dw, dh, cx, cy, cw, ch;

static void *al(unsigned n) { return malloc(n ? n : 1); }
static void rl(void *p) { free(p); }

static void emit(void *ctx, int y, const unsigned char *argb, int w)
{
    (void)ctx;
    if (y < 0 || y >= oh || w != ow) { fprintf(stderr, "emit: row %d width %d\n", y, w); abort(); }
    memcpy(outp + (size_t)y * (size_t)ow * 4, argb, (size_t)w * 4);
    got_rows++;
}
static int begin(struct imgout *o, const struct imginfo *in, int *shrink)
{
    began = 1;
    if (in->fw < 1 || in->fh < 1 || in->aw < 1 || in->ah < 1) { fprintf(stderr, "begin: no size\n"); abort(); }
    int s = want_shrink < in->minshrink ? in->minshrink : want_shrink;
    if (s > in->shrinks) s = in->shrinks;
    *shrink = s;
    int sw = (in->fw + (1 << s) - 1) >> s, sh = (in->fh + (1 << s) - 1) >> s;
    if (scaling) {
        if (img_scale_init(&S, sw, sh, dw, dh, cx, cy, cw, ch, al) < 0) return -1;
        S.emit = emit;
        if (cw < dw || ch < dh) {       /* (the part's hints, as imgdec.c gives them: the decoder may skip the rest) */
            int a0 = (int)((unsigned)cx * (unsigned)sw / (unsigned)dw) - 2, a1 = (int)((unsigned)(cx + cw) * (unsigned)sw / (unsigned)dw) + 3;
            int b1 = (int)((unsigned)(cy + ch) * (unsigned)sh / (unsigned)dh) + 3;
            o->nx0 = a0 < 0 ? 0 : a0;
            o->nx1 = a1 > sw ? sw : a1;
            o->ny1 = b1 > sh ? sh : b1;
        }
        ow = cw; oh = ch;
    } else {
        ow = sw; oh = sh;
    }
    free(outp);
    outp = calloc((size_t)ow * (size_t)oh * 4 + 1, 1);
    if (!outp) return -1;
    fprintf(stderr, "%s %dx%d (%dx%d square) %s shrink %d\n", in->fmt, in->fw, in->fh, in->aw, in->ah, in->mode, s);
    return 0;
}
static void row(struct imgout *o, int y, const unsigned char *rgba, int w)
{
    (void)o;
    if (scaling) {
        img_scale_row(&S, rgba);
        return;
    }
    if (y != got_rows || w != ow || y >= oh) { fprintf(stderr, "row %d (expected %d) width %d of %d\n", y, got_rows, w, ow); abort(); }
    memcpy(outp + (size_t)y * (size_t)ow * 4, rgba, (size_t)w * 4);
    got_rows++;
}
static const char *decode(const unsigned char *f, unsigned n)
{
    struct imgout o = { 0, begin, row, 0, 0, 0 };
    const char *k = img_kind(f, n);
    if (!k) return "not a picture";
    if (!strcmp(k, "jpeg")) return jpeg_rows(f, n, &o, al, rl);
    if (!strcmp(k, "png")) return png_rows(f, n, &o, al, rl);
    if (!strcmp(k, "bmp")) return bmp_rows(f, n, &o, al, rl);
    if (!strcmp(k, "ilbm")) return ilbm_rows(f, n, &o, al, rl);
    return gif_rows(f, n, &o, al, rl);
}
static unsigned char *slurp(const char *p, unsigned *n)
{
    FILE *fp = fopen(p, "rb");
    if (!fp) { perror(p); exit(2); }
    fseek(fp, 0, SEEK_END);
    long l = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    unsigned char *b = malloc((size_t)l + 1);
    if (fread(b, 1, (size_t)l, fp) != (size_t)l) { perror(p); exit(2); }
    fclose(fp);
    *n = (unsigned)l;
    return b;
}

int main(int argc, char **argv)
{
    if (argc >= 5 && !strcmp(argv[1], "rows") ) {
        unsigned n;
        unsigned char *f = slurp(argv[2], &n);
        want_shrink = atoi(argv[3]);
        const char *why = decode(f, n);
        FILE *o = fopen(argv[4], "wb");
        if (!began || (why && !got_rows)) { fprintf(o, "%s\n", why ? why : "?"); fclose(o); return 1; }
        if (got_rows != oh) { fprintf(stderr, "only %d of %d rows\n", got_rows, oh); return 3; }
        fprintf(o, "%d %d\n", ow, oh);
        fwrite(outp, 4, (size_t)ow * (size_t)oh, o);
        fclose(o);
        if (why) fprintf(stderr, "after the rows: %s\n", why);
        return 0;
    }
    if (argc >= 10 && !strcmp(argv[1], "scale")) {
        unsigned n;
        unsigned char *f = slurp(argv[2], &n);
        scaling = 1;
        dw = atoi(argv[3]); dh = atoi(argv[4]); cx = atoi(argv[5]); cy = atoi(argv[6]); cw = atoi(argv[7]); ch = atoi(argv[8]);
        want_shrink = argc > 10 ? atoi(argv[10]) : 0;
        const char *why = decode(f, n);
        if (began && outp) img_scale_end(&S, rl);
        FILE *o = fopen(argv[9], "wb");
        if (!began || !outp) { fprintf(o, "%s\n", why ? why : "?"); fclose(o); return 1; }
        if (got_rows != oh) { fprintf(stderr, "only %d of %d rows\n", got_rows, oh); return 3; }
        fprintf(o, "%d %d\n", ow, oh);
        fwrite(outp, 4, (size_t)ow * (size_t)oh, o);
        fclose(o);
        return 0;
    }
    if (argc >= 5 && !strcmp(argv[1], "fuzz")) {
        unsigned n;
        unsigned char *f = slurp(argv[2], &n);
        int N = atoi(argv[3]);
        srand((unsigned)atoi(argv[4]));
        if (n < 8) {                    /* (too small to change: decoded once) */
            decode(f, n);
            printf("fuzz %s: too small, decoded once\n", argv[2]);
            return 0;
        }
        unsigned char *g = malloc(n * 2 + 64);
        int refused = 0;
        for (int i = 0; i < N; i++) {
            unsigned m = n;
            memcpy(g, f, n);
            int kind = rand() % 4, k = 1 + rand() % 8;
            if (kind == 0)
                for (int j = 0; j < k; j++) g[rand() % m] = (unsigned char)rand();
            else if (kind == 1)
                m = (unsigned)(rand() % (int)n) + 1;
            else if (kind == 2)
                for (int j = 0; j < k; j++) g[rand() % m] ^= (unsigned char)(1 << (rand() % 8));
            else {                          /* a header's byte set to an extreme */
                int at = rand() % (m < 600 ? (int)m : 600);
                g[at] = rand() & 1 ? 0xFF : 0;
            }
            want_shrink = rand() % 4;
            scaling = rand() % 3 == 0;
            if (scaling) {
                dw = 1 + rand() % 300; dh = 1 + rand() % 300;
                cx = rand() % dw; cy = rand() % dh; cw = 1 + rand() % (dw - cx); ch = 1 + rand() % (dh - cy);
            }
            began = got_rows = 0;
            const char *why = decode(g, m);
            if (scaling && began && outp) img_scale_end(&S, rl);
            if (why && !got_rows) refused++;
            if (!why && began && got_rows != oh) { fprintf(stderr, "fuzz %d: %d of %d rows and no reason\n", i, got_rows, oh); return 3; }
            free(outp);
            outp = 0;
        }
        printf("fuzz %s: %d copies, %d refused\n", argv[2], N, refused);
        return 0;
    }
    fprintf(stderr, "usage: img-host-test rows|scale|fuzz ...\n");
    return 2;
}
