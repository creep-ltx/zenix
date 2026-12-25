/* SPDX-License-Identifier: GPL-2.0-only */
/* ZMV's reader and decoder (user/zmv.c, DESIGN D78, docs/d78-media.md 10) on the PC, under AddressSanitizer and
 * UBSan (tools/zmv-host-test.sh):
 *   zmv-host-test sums FILE        each frame's CRC-32 and the sound's, as zmconv --sums writes them
 *   zmv-host-test fuzz FILE N SEED N mutated copies of FILE read whole; none may crash (the sanitizers say so)
 *   zmv-host-test hostile          headers, packets and codes made to be wrong: each refused */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../user/zmv.h"

unsigned zcrc32(unsigned crc, const void *p, unsigned n);        /* user/zcrc.c (libz.h is not for the PC) */

static int fails, checks;
static void ok(int c, const char *what)
{
    checks++;
    if (!c) {
        fails++;
        printf("FAIL zmv-host-test: %s\n", what);
    }
}

static unsigned char *slurp(const char *path, unsigned *n)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    fseek(f, 0, SEEK_END);
    long l = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *p = malloc((size_t)l + 1);
    if (p && fread(p, 1, (size_t)l, f) != (size_t)l) {
        free(p);
        p = 0;
    }
    fclose(f);
    *n = (unsigned)l;
    return p;
}

/* the whole file read as the player reads it -> 0 read to its END, 1 refused somewhere (said in why); with out, the
 * sums printed */
static int readall(const unsigned char *f, unsigned n, FILE *out, const char **why)
{
    struct zmv_hdr h;
    if (zmv_header(&h, f, n, why) < 0)
        return 1;
    if (h.fsize && h.fsize != n) {
        *why = "the size differs from the header's";
        return 1;
    }
    struct zmv_idx *x = malloc((h.nidx + 1) * sizeof *x);
    if (h.nidx && (h.idxoff + h.nidx * 8 > n || zmv_index(&h, f + h.idxoff, x) < 0)) {
        free(x);
        *why = "a bad index";
        return 1;
    }
    free(x);
    unsigned fb = h.bw * 4 * h.bh * 4, pal[256], acrc = 0, next = 0, sample = 0;
    unsigned char *frame = calloc(fb, 1);
    signed char *snd = malloc(ZMV_PKTMAX * 2 + 2);
    int ret = 1, havepal = 0;
    *why = "no END packet";
    for (unsigned p = h.dataoff; p + 8 <= n;) {
        unsigned tag, len;
        int k = zmv_packet(&h, f + p, &tag, &len);
        if (k < 0 || len > n - p - 8) { *why = "a packet longer than the largest or the file"; break; }
        const unsigned char *d = f + p + 8;
        if (tag == ZMV_END) { ret = 0; *why = 0; break; }
        if (tag == ZMV_PAL) {
            if (zmv_palette(pal, d, len, 1) < 0) { *why = "a bad palette"; break; }
            havepal = 1;
        } else if (tag == ZMV_AUD) {
            unsigned first, fr;
            if (zmv_audio_info(&h, d, len, &first, &fr) < 0 || first != sample) { *why = "a bad sound packet"; break; }
            int r = zmv_audio(&h, d, len, snd, ZMV_PKTMAX * 2 + 2);
            if (r < 0) { *why = "a bad sound packet"; break; }
            acrc = zcrc32(acrc, snd, (unsigned)r * h.chans);
            sample += (unsigned)r;
        } else if (tag == ZMV_VID) {
            unsigned fno, fl;
            int o = zmv_video_info(d, len, &fno, &fl);
            if (o < 0 || fno != next || fno >= h.frames || ((fl & 1) && !havepal)) { *why = "a frame out of order"; break; }
            if (zmv_frame(frame, h.bw, h.bh, d + o, len - (unsigned)o, fl & 1) < 0) { *why = "a frame's codes"; break; }
            if (out)
                fprintf(out, "%u %08x\n", fno, zcrc32(0, frame, fb));
            next++;
        }
        p += (unsigned)k;
    }
    if (out && !ret)
        fprintf(out, "audio %08x\n", acrc);
    free(frame);
    free(snd);
    return ret;
}

static unsigned rnd;
static unsigned rn(void) { rnd = rnd * 1103515245u + 12345u; return rnd >> 8; }

static void put32(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v; }
static void put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }
static void hdr(unsigned char *p, unsigned w, unsigned h, unsigned frames)
{
    memset(p, 0, 64);
    put32(p, ZMV_MAGIC); put16(p + 4, 64); put16(p + 6, 1); put16(p + 8, w); put16(p + 10, h);
    put16(p + 12, 25); put16(p + 14, 2); put32(p + 16, frames); put32(p + 40, 64); put32(p + 48, 4096);
}

/* a frame's codes against the C reference and the rule's own expectation */
static int frame(const unsigned char *codes, unsigned n, int key)
{
    static unsigned char buf[8 * 4 * 4 * 4];
    memset(buf, 0x55, sizeof buf);
    return zmv_frame(buf, 8, 4, codes, n, key);
}

static void hostile(void)
{
    unsigned char h[64];
    struct zmv_hdr z;
    const char *why;
    hdr(h, 320, 180, 10);
    ok(zmv_header(&z, h, 64, &why) == 0 && z.bw == 80 && z.bh == 45, "a good header taken");
    ok(zmv_header(&z, h, 63, &why) < 0, "a short header refused");
    struct { int off, size; unsigned v; const char *what; } bad[] = {
        { 0, 4, 0x5A4D5632, "the magic" }, { 6, 2, 2, "the version" }, { 4, 2, 32, "the header's size" },
        { 8, 2, 3, "a width of 3" }, { 8, 2, 1025, "a width of 1025" }, { 10, 2, 769, "a height of 769" },
        { 12, 2, 0, "a rate of 0" }, { 14, 2, 0, "a denominator of 0" }, { 12, 2, 121, "121/2 fps" },
        { 16, 4, ZMV_FRMAX + 1, "too many frames" }, { 48, 4, ZMV_PKTMAX + 1, "the largest packet" },
        { 48, 4, 4, "a largest packet of 4" }, { 40, 4, 12, "the first packet inside the header" },
        { 32, 4, ZMV_IDXMAX + 1, "too many index entries" }, { 40, 4, 0xFFFFFFF0u, "the first packet at 4 GB" },
    };
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        hdr(h, 320, 180, 10);
        if (bad[i].size == 4) put32(h + bad[i].off, bad[i].v); else put16(h + bad[i].off, bad[i].v);
        char m[96];
        snprintf(m, sizeof m, "a header with %s refused", bad[i].what);
        ok(zmv_header(&z, h, 64, &why) < 0 && why, m);
    }
    hdr(h, 320, 180, 10); h[25] = 2; h[24] = 1; put32(h + 20, 100);
    ok(zmv_header(&z, h, 64, &why) < 0, "a sound rate of 100 refused");
    hdr(h, 320, 180, 10); h[25] = 2; h[24] = 3; put32(h + 20, 22050);
    ok(zmv_header(&z, h, 64, &why) < 0, "three sound channels refused");
    hdr(h, 320, 180, 10); h[25] = 3; h[24] = 1; put32(h + 20, 22050);
    ok(zmv_header(&z, h, 64, &why) < 0, "an unknown sound codec refused");
    hdr(h, 320, 180, 10); put32(h + 32, 4); put32(h + 36, 64); put32(h + 40, 80);
    ok(zmv_header(&z, h, 64, &why) < 0, "an index past the first packet refused");
    /* the index */
    hdr(h, 320, 180, 10); put32(h + 32, 2); put32(h + 36, 64); put32(h + 40, 80); put32(h + 44, 1000);
    ok(zmv_header(&z, h, 64, &why) == 0, "a header with an index taken");
    unsigned char ix[16];
    struct zmv_idx x[2];
    put32(ix, 0); put32(ix + 4, 80); put32(ix + 8, 5); put32(ix + 12, 500);
    ok(zmv_index(&z, ix, x) == 0, "a good index taken");
    put32(ix + 8, 0);
    ok(zmv_index(&z, ix, x) < 0, "an index not ascending refused");
    put32(ix + 8, 10);
    ok(zmv_index(&z, ix, x) < 0, "an index past the last frame refused");
    put32(ix + 8, 5); put32(ix + 12, 1000);
    ok(zmv_index(&z, ix, x) < 0, "an index past the file refused");
    /* packets */
    unsigned tag, len;
    unsigned char pk[8] = { 'V', 'I', 'D', ' ', 0, 0, 0x10, 1 };
    ok(zmv_packet(&z, pk, &tag, &len) < 0, "a packet over the largest refused");
    put32(pk + 4, 7);
    ok(zmv_packet(&z, pk, &tag, &len) == 16, "an odd packet takes its pad");
    /* palettes */
    unsigned pal[256];
    unsigned char pd[8] = { 0, 255, 0, 2, 1, 2, 3, 4 };
    ok(zmv_palette(pal, pd, 8, 1) < 0, "a palette past entry 255 refused");
    pd[1] = 0;
    ok(zmv_palette(pal, pd, 8, 1) < 0, "a palette shorter than its count refused");
    pd[3] = 0;
    ok(zmv_palette(pal, pd, 8, 1) < 0, "an empty palette refused");
    pd[3] = 1;
    ok(zmv_palette(pal, pd, 8, 1) == 0 && pal[0] == 0x010203 && pal[1] == 0, "a palette of one taken");
    /* sound */
    hdr(h, 320, 180, 10); h[25] = 2; h[24] = 2; put32(h + 20, 22050);
    ok(zmv_header(&z, h, 64, &why) == 0, "a stereo ADPCM header taken");
    unsigned char ad[8 + 8 + 5];
    memset(ad, 0, sizeof ad);
    put32(ad + 4, 5);                   /* 5 stereo frames: 8 bytes of state and 5 of codes */
    signed char so[16];
    unsigned first, fr;
    ok(zmv_audio_info(&z, ad, sizeof ad, &first, &fr) == 0 && fr == 5, "a sound packet's size taken");
    ok(zmv_audio_info(&z, ad, sizeof ad - 1, &first, &fr) < 0, "a short sound packet refused");
    ok(zmv_audio(&z, ad, sizeof ad, so, 9) < 0, "a sound packet larger than the room refused");
    ok(zmv_audio(&z, ad, sizeof ad, so, 10) == 5, "a sound packet decoded");
    ad[10] = 200;                        /* a step index past 88: clamped */
    ok(zmv_audio(&z, ad, sizeof ad, so, 10) == 5, "a step index past 88 clamped");
    put32(ad + 4, 0xFFFFFFFFu);
    ok(zmv_audio_info(&z, ad, sizeof ad, &first, &fr) < 0, "a sound packet of 2^32 frames refused");
    /* block codes on an 8 x 4 block picture (32 blocks) */
    unsigned char c[600];
    c[0] = 0x40 + 31; c[1] = 7;
    ok(frame(c, 2, 1) == 0, "32 blocks filled in one code");
    c[0] = 0x40 + 32;
    ok(frame(c, 2, 1) < 0, "33 blocks in a picture of 32 refused");
    c[0] = 0x40 + 30;
    ok(frame(c, 2, 1) < 0, "a block left uncovered refused");
    c[0] = 0x40 + 31; c[2] = 0;
    ok(frame(c, 3, 1) < 0, "a byte after the last block refused");
    c[0] = 31;
    ok(frame(c, 1, 0) == 0, "a frame of SKIP taken");
    ok(frame(c, 1, 1) < 0, "a keyframe with SKIP refused");
    c[0] = 0xC0 + 31;
    memset(c + 1, 3, 512);
    ok(frame(c, 513, 1) == 0, "32 RAW blocks taken");
    ok(frame(c, 512, 1) < 0, "a RAW run one byte short refused");
    c[0] = 0x80 + 31;
    ok(frame(c, 1 + 128, 1) == 0, "32 TWO blocks taken");
    ok(frame(c, 128, 1) < 0, "a TWO run one byte short refused");
    c[0] = 0xA0 + 31;
    ok(frame(c, 1 + 320, 1) == 0, "32 QUAD blocks taken");
    ok(frame(c, 320, 1) < 0, "a QUAD run one byte short refused");
    c[0] = 0xE0 + 31;
    ok(frame(c, 33, 1) == 0, "32 SOLO blocks taken");
    ok(frame(c, 32, 1) < 0, "a SOLO run one byte short refused");
    ok(frame(c, 0, 1) < 0, "an empty frame refused");
    /* every block kind's pixels, against the rule written out (a 2 x 1 block picture) */
    unsigned char b[8 * 4];
    unsigned char two[] = { 0x80 + 1, 0x81, 0x18, 10, 20, 0xF0, 0x0F, 30, 40 };
    memset(b, 0, sizeof b);
    ok(zmv_frame(b, 2, 1, two, sizeof two, 1) == 0, "two TWO blocks decoded");
    /* mask 0x8118: rows 1000 0001 0001 1000 (colours 10, 20); 0xF00F: 1111 0000 0000 1111 (30, 40) */
    static const unsigned char w2[] = { 20,10,10,10, 40,40,40,40,  10,10,10,20, 30,30,30,30,
                                        10,10,10,20, 30,30,30,30,  20,10,10,10, 40,40,40,40 };
    ok(!memcmp(b, w2, 32), "TWO's pixels as the rule says");
    unsigned char quad[] = { 0xA0, 0x96, 0x69, 1, 2, 3, 4, 5, 6, 7, 8, 0x40, 9 };
    memset(b, 0, sizeof b);
    ok(zmv_frame(b, 2, 1, quad, sizeof quad, 1) == 0, "a QUAD and a FILL decoded");
    /* 0x9669: rows 1001 0110 0110 1001; rows 0-1 use (1,2) left and (3,4) right, rows 2-3 (5,6) and (7,8) */
    static const unsigned char wq[] = { 2,1,3,4, 9,9,9,9,  1,2,4,3, 9,9,9,9,  5,6,8,7, 9,9,9,9,  6,5,7,8, 9,9,9,9 };
    ok(!memcmp(b, wq, 32), "QUAD's pixels as the rule says");
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "sums")) {
        unsigned n;
        unsigned char *f = slurp(argv[2], &n);
        if (!f) { printf("FAIL zmv-host-test: %s: cannot read it\n", argv[2]); return 1; }
        const char *why = 0;
        int r = readall(f, n, stdout, &why);
        if (r) printf("FAIL zmv-host-test: %s: %s\n", argv[2], why ? why : "refused");
        free(f);
        return r;
    }
    if (argc == 5 && !strcmp(argv[1], "fuzz")) {
        unsigned n;
        unsigned char *f = slurp(argv[2], &n);
        if (!f) { printf("FAIL zmv-host-test: %s: cannot read it\n", argv[2]); return 1; }
        int count = atoi(argv[3]), refused = 0;
        rnd = (unsigned)atoi(argv[4]);
        unsigned char *m = malloc(n);
        for (int i = 0; i < count; i++) {
            memcpy(m, f, n);
            unsigned len = n;
            int k = 1 + (int)(rn() % 8);
            for (int j = 0; j < k; j++) {
                unsigned at = rn() % 3 == 0 ? rn() % 128 : rn() % n;     /* the header and index often */
                if (at < len)
                    m[at] = (unsigned char)(rn() % 4 == 0 ? 0xFF : rn());
            }
            if (rn() % 8 == 0)
                len = rn() % n;         /* cut short */
            const char *why;
            refused += readall(m, len, 0, &why);
        }
        printf("PASS zmv-host-test: %d mutated copies of %s read (%d refused, %d read to the end), no fault\n", count,
               argv[2], refused, count - refused);
        free(m);
        free(f);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "hostile")) {
        hostile();
        printf("%s zmv-host-test: hostile input: %d checks, %d failed\n", fails ? "FAIL" : "PASS", checks, fails);
        return fails != 0;
    }
    fprintf(stderr, "usage: zmv-host-test sums FILE | fuzz FILE N SEED | hostile\n");
    return 2;
}
