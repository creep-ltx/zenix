/* SPDX-License-Identifier: GPL-2.0-only */
/* /lib/img/NAME: one picture format's decoder as a program of its own (DESIGN D70 stage 10, docs/d70-zenith.md 26;
 * display/img/img.h): built once a format (-DFMT_JPEG, -DFMT_PNG, -DFMT_BMP, -DFMT_ILBM, -DFMT_GIF) from this file,
 * the format's decoder and the box reducer, so a program pays only for the formats it opens, and a damaged or hostile
 * file can only end this process. zenith-view, zenith-files' thumbnails and show start them (display/lib/imgload.c).
 *   NAME [-s W H | -z W H] [-m N] [-c X Y W H] FILE
 * The picture goes to the standard output as a ZIM1 stream (img.h): at its size in square pixels, made smaller to fit
 * W x H (-s; never larger) and N pixels (-m: what the reader has room for), or made exactly W x H (-z); of that, only
 * the part X, Y, W x H (-c: a tile). -q (with -s): a JPEG given at its scaled decode's own size, the smallest at least
 * as large as asked, when that is less than half as large again (the reader stretches it: no averaging after the
 * decode, a third of a fitted photo's time on a 68020). A JPEG is
 * decoded at 1/2, 1/4 or 1/8 when that is still at least as large as the result needs; the reducer does the rest.
 * Exit status 0 (the picture given), 1 (a reason given instead, or after the rows), 2 (usage). Not a command: no
 * page; docs/man/zenith-view.txt names them. */
#include "libz.h"
#include "img.h"

#if defined FMT_JPEG
#define DECODE jpeg_rows
#define NAME "jpeg"
#elif defined FMT_PNG
#define DECODE png_rows
#define NAME "png"
#elif defined FMT_BMP
#define DECODE bmp_rows
#define NAME "bmp"
#elif defined FMT_ILBM
#define DECODE ilbm_rows
#define NAME "ilbm"
#elif defined FMT_GIF
#define DECODE gif_rows
#define NAME "gif"
#else
#error "no format"
#endif

#define USAGE "usage: " NAME " [-s W H | -z W H] [-m PIXELS] [-q] [-c X Y W H] FILE"
#define MAXFILE (24u << 20)

typedef unsigned char u8;
typedef unsigned int u32;

static int maxw = IMG_MAXOUT, maxh = IMG_MAXOUT, exact, cx = -1, cy, cww, chh;
static u32 maxpx;                       /* -m: at most this many pixels (0: no limit) */
static int quick;                       /* -q: a JPEG's own scaled size, not averaged to the size asked */
static struct imgscale S;
static int begun, failed;
static u8 obuf[16384];
static u32 on;

static void flush(void)
{
    u32 k = 0;
    while (k < on && !failed) {
        int r = sys_write(1, obuf + k, on - k);
        if (r <= 0)
            failed = 1;                 /* (the reader went away: the rest is not wanted) */
        else
            k += (u32)r;
    }
    on = 0;
}
static void out(const void *p, u32 n)
{
    const u8 *s = p;
    while (n) {
        u32 k = sizeof obuf - on < n ? sizeof obuf - on : n;
        memcpy(obuf + on, s, k);
        on += k; s += k; n -= k;
        if (on == sizeof obuf)
            flush();
    }
}
static void be(u8 *p, u32 v, int n) { for (int i = n - 1; i >= 0; i--, v >>= 8) p[i] = (u8)v; }
static void reason(const char *why)
{
    u8 h[8];
    u32 n = (u32)strlen(why);
    memcpy(h, "ZIME", 4);
    be(h + 4, n, 4);
    out(h, 8);
    out(why, n);
    flush();
}

static void emit(void *ctx, int y, const unsigned char *argb, int w)
{
    (void)ctx; (void)y;
    out(argb, (u32)w * 4);
}
static int begin(struct imgout *o, const struct imginfo *in, int *shrink)
{
    int aw = in->aw, ah = in->ah, dw, dh;
    if (aw < 1 || ah < 1 || aw > 4 * IMG_MAXW || ah > 4 * IMG_MAXH)
        return -1;
    if (exact) {
        dw = maxw;
        dh = maxh;
    } else {                            /* fit inside maxw x maxh, never larger than its own size */
        dw = aw;
        dh = ah;
        if (dw > maxw || dh > maxh) {
            if ((u32)aw * (u32)maxh > (u32)ah * (u32)maxw) {
                dw = maxw;
                dh = (int)(((u32)ah * (u32)maxw + (u32)aw / 2) / (u32)aw);
            } else {
                dh = maxh;
                dw = (int)(((u32)aw * (u32)maxh + (u32)ah / 2) / (u32)ah);
            }
        }
        if (dw < 1) dw = 1;
        if (dh < 1) dh = 1;
        while (maxpx && (u32)dw * (u32)dh > maxpx && (dw > 1 || dh > 1)) {  /* (the shape kept, 1/16 a step) */
            dw = dw * 15 / 16;
            dh = dh * 15 / 16;
            if (dw < 1) dw = 1;
            if (dh < 1) dh = 1;
        }
    }
    if (cx < 0) {
        cx = cy = 0;
        cww = dw;
        chh = dh;
    }
    if (cx + cww > dw || cy + chh > dh)
        return -1;
    /* the smallest decode still as large as the result needs, in the file's own pixels */
    u32 needw = ((u32)dw * (u32)in->fw + (u32)aw - 1) / (u32)aw, needh = ((u32)dh * (u32)in->fh + (u32)ah - 1) / (u32)ah;
    int s = in->minshrink;
    while (s < in->shrinks && (((u32)in->fw + (2u << s) - 1) >> (s + 1)) >= needw &&
           (((u32)in->fh + (2u << s) - 1) >> (s + 1)) >= needh)
        s++;
    *shrink = s;
    int sw = (int)(((u32)in->fw + (1u << s) - 1) >> s), sh = (int)(((u32)in->fh + (1u << s) - 1) >> s);
    /* -q: a JPEG at the size its own scaled decode gives (the reader stretches it): no averaging after it, when that
     * is within the room -m gives and the picture's pixels are square */
    if (quick && !exact && in->shrinks && in->aw == in->fw && in->ah == in->fh && cx == 0 && cy == 0 &&
        cww == dw && chh == dh && (!maxpx || (u32)sw * (u32)sh <= maxpx) && sw * 2 < dw * 3 && sh * 2 < dh * 3 &&
        sw <= IMG_MAXOUT && sh <= IMG_MAXOUT) {
        dw = cww = sw;
        dh = chh = sh;
    }
    if (img_scale_init(&S, sw, sh, dw, dh, cx, cy, cww, chh, (img_alloc)malloc) < 0)
        return -1;
    if (cww < dw || chh < dh) {         /* a part: the decoder may leave the rest (a margin for the reducer's taps) */
        int a0 = (int)((u32)cx * (u32)sw / (u32)dw) - 2, a1 = (int)((u32)(cx + cww) * (u32)sw / (u32)dw) + 3;
        int b1 = (int)((u32)(cy + chh) * (u32)sh / (u32)dh) + 3;
        o->nx0 = a0 < 0 ? 0 : a0;
        o->nx1 = a1 > sw ? sw : a1;
        o->ny1 = b1 > sh ? sh : b1;
    }
    S.emit = emit;
    u8 h[ZIM_HDR];
    memset(h, 0, sizeof h);
    memcpy(h, "ZIM1", 4);
    be(h + 4, ZIM_HDR, 4);
    be(h + 8, (u32)cww, 2); be(h + 10, (u32)chh, 2);
    be(h + 12, (u32)in->fw, 2); be(h + 14, (u32)in->fh, 2);
    be(h + 16, (u32)(aw > 65535 ? 65535 : aw), 2); be(h + 18, (u32)(ah > 65535 ? 65535 : ah), 2);
    be(h + 20, (u32)cx, 2); be(h + 22, (u32)cy, 2);
    be(h + 24, (u32)dw, 2); be(h + 26, (u32)dh, 2);
    be(h + 28, in->flags, 2); be(h + 30, (u32)s, 2);
    for (int i = 0; i < 8 && in->fmt && in->fmt[i]; i++) h[32 + i] = (u8)in->fmt[i];
    for (int i = 0; i < 47 && in->mode[i]; i++) h[40 + i] = (u8)in->mode[i];
    out(h, sizeof h);
    begun = 1;
    return 0;
}
#ifdef ZT_PROFILE
#ifdef FMT_JPEG
extern unsigned jprof[3];
extern unsigned (*jclock)(void);
static unsigned clk(void) { return sys_hrtime(); }
#endif
static u32 t_rows;                      /* (UDIAG=-DZT_PROFILE: the phases' E-clock ticks on standard error) */
#endif
static void row(struct imgout *o, int y, const unsigned char *rgba, int w)
{
    (void)o; (void)y; (void)w;
#ifdef ZT_PROFILE
    u32 t0 = sys_hrtime();
#endif
    if (!failed)
        img_scale_row(&S, rgba);
#ifdef ZT_PROFILE
    t_rows += sys_hrtime() - t0;
#endif
}

static int num(const char *s, int lo, int hi)
{
    char *e;
    long v = strtol(s, &e, 10);
    if (*e || e == s || v < lo || v > hi)
        zusage(USAGE);
    return (int)v;
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1;
    for (; a < argc && argv[a][0] == '-'; a++) {
        if (!strcmp(argv[a], "--")) { a++; break; }
        if ((!strcmp(argv[a], "-s") || !strcmp(argv[a], "-z")) && a + 2 < argc) {
            exact = argv[a][1] == 'z';
            maxw = num(argv[a + 1], 1, IMG_MAXOUT);
            maxh = num(argv[a + 2], 1, IMG_MAXOUT);
            a += 2;
        } else if (!strcmp(argv[a], "-q")) {
            quick = 1;
        } else if (!strcmp(argv[a], "-m") && a + 1 < argc) {
            maxpx = (u32)num(argv[a + 1], 16, 1 << 24);
            a += 1;
        } else if (!strcmp(argv[a], "-c") && a + 4 < argc) {
            cx = num(argv[a + 1], 0, IMG_MAXOUT - 1);
            cy = num(argv[a + 2], 0, IMG_MAXOUT - 1);
            cww = num(argv[a + 3], 1, IMG_MAXOUT);
            chh = num(argv[a + 4], 1, IMG_MAXOUT);
            a += 4;
        } else
            zbadopt(argv[a], USAGE);
    }
    if (a + 1 != argc)
        zusage(USAGE);
    u32 n = 0;
#ifdef ZT_PROFILE
    u32 t0 = sys_hrtime();
#ifdef FMT_JPEG
    jclock = clk;
#endif
#endif
    u8 *f = (u8 *)zslurp(argv[a], MAXFILE, &n);
#ifdef ZT_PROFILE
    u32 t1 = sys_hrtime();
#endif
    if (!f) {
        reason(zerrno == EFBIG ? "too big (24 MB at most)" : zwhy("cannot be read"));
        return 1;
    }
    struct imgout o = { 0, begin, row, 0, 0, 0 };
    const char *why = DECODE(f, n, &o, (img_alloc)malloc, (img_release)free);
    free(f);
#ifdef ZT_PROFILE
    u32 t2 = sys_hrtime();
    dprintf(2, NAME ": prof read %u decode %u rows %u ms\n", (t1 - t0) / 709u, (t2 - t1 - t_rows) / 709u,
            t_rows / 709u);
#ifdef FMT_JPEG
    dprintf(2, NAME ": prof blocks %u colours+rows %u ms\n", jprof[0] / 709u, jprof[2] / 709u);
#endif
#endif
    if (!begun) {
        reason(why ? why : "damaged");
        return 1;
    }
    img_scale_end(&S, (img_release)free);
    if (why) {
        reason(why);
        return 1;
    }
    out("ZIMD\0\0\0\0", 8);
    flush();
    return 0;
}
