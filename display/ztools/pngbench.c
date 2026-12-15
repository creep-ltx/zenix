/* SPDX-License-Identifier: GPL-2.0-only */
/* pngbench (a test program, not in a package; DESIGN D71 12): a screen's pixels (a file of W x H RGB bytes) written as a
 * PNG by pngw.c at a zdefl level, or by miniz's tdefl as batch 1 did (-t: runs only, with -T: 4 probes), timed by the
 * 100 Hz tick: the time of the PNG alone, the file already in memory. tools/png68k-test.sh runs it on the 68020. */
#include "libz.h"
#include "miniz.h"
#include "pngw.h"
#include "zdefl.h"

static const char USAGE[] = "usage: pngbench [-n] [-c | -t | -T | -l LEVEL] W H IN OUT\n";
static int ofd, null;
static u32 obytes;
static int out(void *ctx, const void *p, unsigned n)
{
    (void)ctx;
    obytes += n;
    return null || sys_write(ofd, p, n) == (int)n ? 0 : -EIO;     /* -n: the bytes counted, not written */
}

/* batch 1's way (pngw.c before D71 12): the zlib stream from tdefl, its header and Adler-32 around it */
static unsigned char obuf[32768];
static u32 on;
static mz_bool tput(const void *p, int len, void *user)
{
    (void)user;
    const unsigned char *s = p;
    while (len > 0) {
        u32 c = sizeof obuf - on;
        if (c > (u32)len) c = (u32)len;
        memcpy(obuf + on, s, c);
        on += c; s += c; len -= (int)c;
        if (on == sizeof obuf) { if (out(0, obuf, on)) return 0; on = 0; }
    }
    return 1;
}
static int tdefl_png(const unsigned char *rgb, int w, int h, int probes)
{
    tdefl_compressor *d = malloc(sizeof *d);
    unsigned char *row = malloc((u32)w * 3 + 1);
    if (!d || !row) return -ENOMEM;
    tdefl_init(d, tput, 0, probes == 1 ? (TDEFL_RLE_MATCHES | 1) : probes);
    u32 adler = 1;
    for (int y = 0; y < h; y++) {
        const unsigned char *s = rgb + (u32)y * (u32)w * 3;
        row[0] = 1;
        for (int x = 0; x < w * 3; x++) row[1 + x] = (unsigned char)(s[x] - (x >= 3 ? s[x - 3] : 0));
        adler = zdefl_adler(adler, row, (u32)w * 3 + 1);
        if (tdefl_compress_buffer(d, row, (size_t)w * 3 + 1, TDEFL_NO_FLUSH) == TDEFL_STATUS_PUT_BUF_FAILED) return -EIO;
    }
    if (tdefl_compress_buffer(d, 0, 0, TDEFL_FINISH) == TDEFL_STATUS_PUT_BUF_FAILED) return -EIO;
    unsigned char t[4] = { (unsigned char)(adler >> 24), (unsigned char)(adler >> 16), (unsigned char)(adler >> 8), (unsigned char)adler };
    tput(t, 4, 0);
    int r = on ? out(0, obuf, on) : 0;
    free(d);
    free(row);
    return r;
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int level = ZDEFL_DEFAULT, old = 0, c;
    int conv = 0, parts = 0;
    while ((c = zoptget(argc, argv, "pcntTl:", USAGE)) != -1) {
        if (c == 'p') parts = 1;
        if (c == 'n') null = 1;
        else if (c == 'c') conv = 1;
        else if (c == 't') old = 1;
        else if (c == 'T') old = 4;
        else if (c == 'l') level = atoi(zoptval);
    }
    if (argc - zoptnext != 4) zusage(USAGE);
    int w = atoi(argv[zoptnext]), h = atoi(argv[zoptnext + 1]);
    u32 n = (u32)w * (u32)h * 3;
    unsigned char *rgb = malloc(n);
    unsigned *px = malloc((u32)w * 4);
    int fd = sys_open(argv[zoptnext + 2], O_RDONLY);
    if (!rgb || !px || fd < 0 || (u32)sys_read(fd, rgb, n) != n) { dprintf(2, "pngbench: %s: cannot read\n", argv[zoptnext + 2]); return 1; }
    sys_close(fd);
    ofd = null ? 0 : sys_open(argv[zoptnext + 3], O_WRONLY | O_CREAT | O_TRUNC);
    if (ofd < 0) { dprintf(2, "pngbench: %s: %s\n", argv[zoptnext + 3], zstrerror(ofd)); return 1; }
    if (parts) {                        /* -p: the pieces of the PNG's time, each over the whole screen's bytes */
        u32 t = sys_ticks(), a = zdefl_adler(1, rgb, n);
        dprintf(1, "pngbench: part adler %u ticks (%x)\n", sys_ticks() - t, a);
        t = sys_ticks(); a = zdefl_crc(0, rgb, n);
        dprintf(1, "pngbench: part crc %u ticks (%x)\n", sys_ticks() - t, a);
        unsigned char *row = malloc((u32)w * 3 + 4);
        t = sys_ticks();
        for (int y = 0; y < h; y++) {
            const unsigned *q = (const unsigned *)(rgb + (u32)y * (u32)w * 3 / 4 * 4);
            u32 pr = 0;
            for (int x = 0; x < w; x++) {
                u32 v = q[x & 255];
                u32 d = ((v | 0x80808080u) - (pr & 0x7F7F7F7Fu)) ^ ((v ^ ~pr) & 0x80808080u);
                *(u32 *)(void *)(row + 1 + 3 * x) = d << 8;
                pr = v;
            }
        }
        dprintf(1, "pngbench: part filter %u ticks\n", sys_ticks() - t);
        struct zdefl *z = zdefl_new(0, out, 0);
        null = 1;
        t = sys_ticks();
        for (int y = 0; y < h; y++) zdefl_write(z, rgb + (u32)y * (u32)w * 3, (u32)w * 3 + 1 > n - (u32)y * (u32)w * 3 ? (u32)w * 3 : (u32)w * 3 + 1);
        zdefl_finish(z);
        dprintf(1, "pngbench: part stored %u ticks\n", sys_ticks() - t);
        zdefl_free(z);
        free(row);
        return 0;
    }
    u32 t0 = sys_ticks();
    int r;
    if (conv) {                         /* the rows only made from the file's bytes: this program's own share */
        for (int y = 0; y < h; y++) {
            const unsigned char *q = rgb + (u32)y * (u32)w * 3;
            for (int x = 0; x < w; x++) px[x] = (u32)q[3 * x] << 16 | (u32)q[3 * x + 1] << 8 | q[3 * x + 2];
        }
        r = 0;
    } else if (old) {
        /* the PNG's frame by pngw with the stored level would differ: write the same frame by hand around tdefl */
        static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
        unsigned char ih[25] = { 0, 0, 0, 13, 'I', 'H', 'D', 'R', (unsigned char)(w >> 24), (unsigned char)(w >> 16),
                                 (unsigned char)(w >> 8), (unsigned char)w, (unsigned char)(h >> 24), (unsigned char)(h >> 16),
                                 (unsigned char)(h >> 8), (unsigned char)h, 8, 2, 0, 0, 0 };
        u32 cr = zdefl_crc(0, ih + 4, 17);
        ih[21] = (unsigned char)(cr >> 24); ih[22] = (unsigned char)(cr >> 16); ih[23] = (unsigned char)(cr >> 8); ih[24] = (unsigned char)cr;
        out(0, sig, 8);
        out(0, ih, 25);
        /* one IDAT of unknown length: written to the file as raw zlib after a marker; the test checks only the time and
         * the size for this mode (the stream is inflated on the PC) */
        static const unsigned char zh[2] = { 0x78, 0x01 };
        tput(zh, 2, 0);
        r = tdefl_png(rgb, w, h, old);
    } else {
        pngw_level = level;
        struct pngw p;
        r = pngw_open(&p, w, h, out, 0);
        for (int y = 0; !r && y < h; y++) {
            const unsigned char *s = rgb + (u32)y * (u32)w * 3;
            for (int x = 0; x < w; x++) px[x] = (u32)s[3 * x] << 16 | (u32)s[3 * x + 1] << 8 | s[3 * x + 2];
            r = pngw_row(&p, px);
        }
        r = r ? (pngw_free(&p), r) : pngw_close(&p);
    }
    u32 t = sys_ticks() - t0;
    if (!null) sys_close(ofd);
    dprintf(1, "pngbench: %s%s %u.%02u s %u bytes\n", null ? "(not written) " : "", conv ? "rows-only" : old ? (old == 1 ? "tdefl-runs" : "tdefl-4probes") : level == 0 ? "zdefl-0" : level == 1 ? "zdefl-1" : "zdefl-2",
           t / 100, t % 100, obytes);
    return r ? 1 : 0;
}
