/* SPDX-License-Identifier: GPL-2.0-only */
/* The JPEG decoder of Zenith's picture library (DESIGN D70, docs/d70-zenith.md 6 and 26; display/img/img.h), written
 * from ITU-T T.81 (ISO/IEC 10918-1) and the JFIF and Adobe APP14 notes: baseline and extended sequential Huffman
 * (SOF0, SOF1) and progressive Huffman (SOF2) at 8 bits a sample; 1 (grey), 3 (YCbCr, or RGB) or 4 (Adobe CMYK, YCCK)
 * components with any sampling factors 1-4; restart markers; an integer IDCT (the even/odd split with the 12
 * multiplies of Loeffler, Ligtenberg and Moschytz, derived again in docs/d70-zenith.md 26.3) and the same transform
 * at 4, 2 and 1 points for pictures given 1/2, 1/4 or 1/8 as large (1/8: the DC value alone). Arithmetic coding,
 * 12-bit samples, lossless and hierarchical files are refused with a reason.
 * Memory: a sequential file with one scan is decoded a row of blocks at a time (a few KB to a few hundred KB of
 * rows); a progressive one (or a sequential one in several scans) keeps its coefficients until the end: at 1/1 all 64
 * a block, given smaller only those the smaller transform uses (16, 4 or 1) and a bit a coefficient for the rest
 * (what the refining scans must know), so a large progressive photo is affordable at a smaller size.
 * Everything read is checked: a damaged stream gives grey or wrong colours, never a read or write outside. Built with
 * -fwrapv: a damaged stream's huge coefficients wrap in the transform's sums (wrong pixels, defined behaviour). */
#include "img.h"

typedef unsigned char u8;
typedef signed short s16;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;
#define HOT __attribute__((optimize("O2")))

static void zero(void *d, u32 n) { u8 *q = d; while (n--) *q++ = 0; }
#ifdef ZT_PROFILE
unsigned jprof[3];                      /* (UDIAG=-DZT_PROFILE: the blocks (entropy and transform), -, the rows) */
unsigned (*jclock)(void);               /* (imgdec.c's clock) */
#define JT(k, x) do { unsigned t0_ = jclock ? jclock() : 0; x; if (jclock) jprof[k] += jclock() - t0_; } while (0)
#else
#define JT(k, x) x
#endif
static void zblk(s16 *b) { u32 *q = (u32 *)b; for (int i = 0; i < 32; i += 4) q[i] = q[i + 1] = q[i + 2] = q[i + 3] = 0; }

/* the zigzag order: the k-th coefficient of a scan is the block's natural index zz[k] (row * 8 + column) */
static const u8 zz[64 + 16] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21,
    28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61,
    54, 47, 55, 62, 63,
    63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63 };   /* (a damaged run past 63 lands here) */

#define FAC_BITS 11             /* (a photo's codes and values fit 11 bits nearly always; at most 16, the bits held) */
struct huff {
    u16 fast[512];              /* the next 9 bits -> length << 8 | value (0: longer than 9) */
    s32 maxcode[18];            /* the largest code of each length (-1 none) */
    s32 valptr[17], mincode[17];
    u8 vals[256];
    u8 have;
    s32 fac[1 << FAC_BITS];     /* (AC tables) the next FAC_BITS bits -> a whole coefficient when its code and its value
                                 * fit them: value << 16 | run << 8 | the bits taken (0: not in them); FAC_EOB or
                                 * FAC_ZRL | the bits taken for the end of the block and 16 zeros */
};
#define FAC_EOB 0x80
#define FAC_ZRL 0x40
struct comp {
    int id, h, v, tq, td, ta;
    int bw, bh;                 /* blocks across and down, padded to whole MCUs */
    int ow, oh;                 /* blocks of the component's own picture (a non-interleaved scan's) */
    int pred;                   /* the last DC */
    int bsx, bsy;               /* a block's samples across and down at the output size (chroma made at the luma's
                                 * size by its own smaller transform when it can: no upsampling then) */
    int lim;                    /* the zigzag coefficients its transform needs (1, 3+, 10+, ... 64) */
    u8 *rows;                   /* a row of MCUs' samples (the sequential path), at the output size */
    u32 rstride;
    s16 *co;                    /* the kept coefficients (the progressive path): ncoef a block */
    u32 *nz;                    /* a bit a coefficient: not zero (two words a block) */
};
struct jd {
    const u8 *f, *e, *p;
    u32 acc;
    int nb, marker, bad;
    int w, h, ncomp, prog, hmax, vmax, mcux, mcuy;
    struct comp c[4];
    u16 q[4][64];               /* the quantisation tables, in zigzag order */
    u8 qhave[4];
    struct huff dc[4], ac[4];
    int ri;                     /* the restart interval (MCUs; 0 none) */
    int adobe, transform, jfif;
    int shrink, bs, kk;         /* given 1 / 2^shrink: a block gives bs x bs samples; kk x kk coefficients kept */
    s16 slot[64];               /* a natural index's place among the kept coefficients (-1 not kept) */
    int ncoef;
    int eobrun;
    int ns, cs[4], ss, se, ah, al;  /* the scan */
    int scans;
    int nx0, nx1, ny1;          /* the part the sink reads (img.h): its columns and the rows before ny1 */
};

/* ================================================================ the bits */
HOT static void fill(struct jd *j)
{
    while (j->nb <= 24) {
        u32 c = 0;
        if (!j->marker && j->p < j->e) {
            c = *j->p++;
            if (c == 0xFF) {
                while (j->p < j->e && *j->p == 0xFF)
                    j->p++;             /* fill bytes */
                if (j->p >= j->e)
                    j->marker = 0xD9, c = 0;
                else if (*j->p == 0)
                    j->p++;
                else {
                    j->marker = *j->p;  /* a marker: the stream gives zeros from here; p stays at its code */
                    j->p--;
                    c = 0;
                }
            }
        }
        j->acc |= c << (24 - j->nb);
        j->nb += 8;
    }
}
HOT static inline __attribute__((always_inline)) u32 bits(struct jd *j, int n)
{
    if (!n)
        return 0;
    if (j->nb < n)
        fill(j);
    u32 v = j->acc >> (32 - n);
    j->acc <<= n;
    j->nb -= n;
    return v;
}
static int ext(u32 v, int n) { return v < (1u << (n - 1)) ? (int)v - (1 << n) + 1 : (int)v; }
HOT static inline __attribute__((always_inline)) int hdec(struct jd *j, const struct huff *h)
{
    if (j->nb < 16)
        fill(j);
    u32 v = h->fast[j->acc >> 23];
    if (v) {
        j->acc <<= v >> 8;
        j->nb -= (int)(v >> 8);
        return (int)(v & 0xFF);
    }
    for (int l = 10; l <= 16; l++) {
        s32 code = (s32)(j->acc >> (32 - l));
        if (code <= h->maxcode[l]) {
            j->acc <<= l;
            j->nb -= l;
            s32 k = h->valptr[l] + code - h->mincode[l];
            return k >= 0 && k < 256 ? h->vals[k] : 0;
        }
    }
    j->bad = 1;                         /* no such code: the rest of this interval reads as zeros */
    j->acc = 0;
    j->nb = 32;
    if (!j->marker)
        j->marker = 0x100;
    return 0;
}

/* D70 stage 11 (docs/d70-zenith.md 27.2): on the 68k the AC loop of block_seq and idct8 are jpeg68k.S's, the same
 * arithmetic in assembler (-DJPEG_C: this file's C there too, for the tests' comparison); elsewhere the C below */
#if defined(__m68k__) && !defined(JPEG_C)
#define JASM 1
_Static_assert(__builtin_offsetof(struct jd, acc) == 12 && __builtin_offsetof(struct jd, nb) == 16,
               "jpeg68k.S reads the bits at j + 12 and j + 16");
struct jblk {                   /* jpeg68k.S's view of a scan's component: the offsets are its */
    const u16 *dcfast;
    const s32 *fac;
    const u16 *q;
    s16 *b;
    int *pred;
    int lim;
    const struct huff *ac, *dc;
};
_Static_assert(sizeof(struct jblk) == 32, "jpeg68k.S's offsets of struct jblk");
int jpeg_block68k(struct jd *j, const struct jblk *x);
int jpeg_dcslow(struct jd *j, const struct jblk *x);
void jpeg_idct8_68k(const s16 *b, u8 *o, u32 os, const u8 *clampt);
void jpeg_idct4_68k(const s16 *b, u8 *o, u32 os, const u8 *clampt);
void jpeg_fill(struct jd *j);
int jpeg_acslow(struct jd *j, const struct huff *ac, s16 *b, const u16 *q, int k, int lim, int *last);
void jpeg_fill(struct jd *j) { fill(j); }
#endif

/* ================================================================ the IDCT */
/* constants: sqrt(2) * cos(k pi / 16) sums, in 13-bit fixed point */
#define CB 13
#define PB 2
#define F0298 2446
#define F0390 3196
#define F0541 4433
#define F0765 6270
#define F0899 7373
#define F1175 9633
#define F1306 10703
#define F1501 12299
#define F1847 15137
#define F1961 16069
#define F2053 16819
#define F2562 20995
#define F3072 25172
/* a 16 x 16 -> 32 multiply (muls.w: a 68020's 32-bit one is half as fast; a valid stream's values fit, a damaged
 * one's wrap, which gives wrong pixels, never wrong addresses) */
#define M(v, c) ((s32)(s16)(v) * (s32)(s16)(c))
static u8 clampt[1024];                 /* clampt[(v + 128) & 1023]: v + 128 held to 0..255, for v from -384 to 639 */
static void clamp_init(void)
{
    if (clampt[700])
        return;
    for (int i = 0; i < 1024; i++) {
        int v = i < 768 ? i : i - 1024;     /* i = v + 128 mod 1024 */
        clampt[i] = (u8)(v < 0 ? 0 : v > 255 ? 255 : v);
    }
}
#define CL(v) clampt[((v) + 128) & 1023]

#ifndef JASM
/* the 8 x 8 block of dequantised coefficients b (natural order) -> 8 x 8 samples at o (stride os) */
HOT static void idct8(const s16 *b, u8 *o, u32 os)
{
    s32 ws[64];
    for (int c = 0; c < 8; c++) {
        const s16 *x = b + c;
        s32 *w = ws + c;
        if (!(x[8] | x[16] | x[24] | x[32] | x[40] | x[48] | x[56])) {
            s32 d = (s32)x[0] * (1 << PB);
            w[0] = w[8] = w[16] = w[24] = w[32] = w[40] = w[48] = w[56] = d;
            continue;
        }
        s32 z1 = M(x[16] + x[48], F0541);
        s32 t2 = z1 + M(x[16], F0765), t3 = z1 - M(x[48], F1847);
        s32 a0 = ((s32)x[0] + x[32]) * (1 << CB), a1 = ((s32)x[0] - x[32]) * (1 << CB);
        s32 e0 = a0 + t2, e3 = a0 - t2, e1 = a1 + t3, e2 = a1 - t3;
        s32 X7 = x[56], X5 = x[40], X3 = x[24], X1 = x[8];
        s32 q1 = X7 + X1, q2 = X5 + X3, q3 = X7 + X3, q4 = X5 + X1, q5 = M(q3 + q4, F1175);
        s32 o0 = M(X7, F0298), o1 = M(X5, F2053), o2 = M(X3, F3072), o3 = M(X1, F1501);
        q1 = -M(q1, F0899); q2 = -M(q2, F2562); q3 = -M(q3, F1961) + q5; q4 = -M(q4, F0390) + q5;
        o0 += q1 + q3; o1 += q2 + q4; o2 += q2 + q3; o3 += q1 + q4;
        const int sh = CB - PB;
        const s32 r = 1 << (sh - 1);
        w[0] = (e0 + o3 + r) >> sh; w[56] = (e0 - o3 + r) >> sh;
        w[8] = (e1 + o2 + r) >> sh; w[48] = (e1 - o2 + r) >> sh;
        w[16] = (e2 + o1 + r) >> sh; w[40] = (e2 - o1 + r) >> sh;
        w[24] = (e3 + o0 + r) >> sh; w[32] = (e3 - o0 + r) >> sh;
    }
    for (int rw = 0; rw < 8; rw++, o += os) {
        const s32 *x = ws + rw * 8;
        const int sh = CB + PB + 3;
        const s32 r = 1 << (sh - 1);
        if (!(x[1] | x[2] | x[3] | x[4] | x[5] | x[6] | x[7])) {
            u8 v = CL((x[0] + (1 << (PB + 2))) >> (PB + 3));
            o[0] = o[1] = o[2] = o[3] = o[4] = o[5] = o[6] = o[7] = v;
            continue;
        }
        s32 z1 = M(x[2] + x[6], F0541);
        s32 t2 = z1 + M(x[2], F0765), t3 = z1 - M(x[6], F1847);
        s32 a0 = (x[0] + x[4]) * (1 << CB), a1 = (x[0] - x[4]) * (1 << CB);
        s32 e0 = a0 + t2, e3 = a0 - t2, e1 = a1 + t3, e2 = a1 - t3;
        s32 X7 = x[7], X5 = x[5], X3 = x[3], X1 = x[1];
        s32 q1 = X7 + X1, q2 = X5 + X3, q3 = X7 + X3, q4 = X5 + X1, q5 = M(q3 + q4, F1175);
        s32 o0 = M(X7, F0298), o1 = M(X5, F2053), o2 = M(X3, F3072), o3 = M(X1, F1501);
        q1 = -M(q1, F0899); q2 = -M(q2, F2562); q3 = -M(q3, F1961) + q5; q4 = -M(q4, F0390) + q5;
        o0 += q1 + q3; o1 += q2 + q4; o2 += q2 + q3; o3 += q1 + q4;
        o[0] = CL((e0 + o3 + r) >> sh); o[7] = CL((e0 - o3 + r) >> sh);
        o[1] = CL((e1 + o2 + r) >> sh); o[6] = CL((e1 - o2 + r) >> sh);
        o[2] = CL((e2 + o1 + r) >> sh); o[5] = CL((e2 - o1 + r) >> sh);
        o[3] = CL((e3 + o0 + r) >> sh); o[4] = CL((e3 - o0 + r) >> sh);
    }
}
#endif
/* the 4-point transform (the picture at 1/2): the samples halfway between each pair of the 8 */
#ifndef JASM
HOT static void idct4(const s16 *b, u8 *o, u32 os)
{
    s32 ws[16];
    for (int c = 0; c < 4; c++) {
        const s16 *x = b + c;
        s32 e0 = ((s32)x[0] + x[16]) * (1 << CB), e1 = ((s32)x[0] - x[16]) * (1 << CB);
        s32 o0 = M(x[8], F1306) + M(x[24], F0541), o1 = M(x[8], F0541) - M(x[24], F1306);
        const int sh = CB - PB;
        const s32 r = 1 << (sh - 1);
        ws[c] = (e0 + o0 + r) >> sh; ws[12 + c] = (e0 - o0 + r) >> sh;
        ws[4 + c] = (e1 + o1 + r) >> sh; ws[8 + c] = (e1 - o1 + r) >> sh;
    }
    for (int rw = 0; rw < 4; rw++, o += os) {
        const s32 *x = ws + rw * 4;
        s32 e0 = (x[0] + x[2]) * (1 << CB), e1 = (x[0] - x[2]) * (1 << CB);
        s32 o0 = M(x[1], F1306) + M(x[3], F0541), o1 = M(x[1], F0541) - M(x[3], F1306);
        const int sh = CB + PB + 3;
        const s32 r = 1 << (sh - 1);
        o[0] = CL((e0 + o0 + r) >> sh); o[3] = CL((e0 - o0 + r) >> sh);
        o[1] = CL((e1 + o1 + r) >> sh); o[2] = CL((e1 - o1 + r) >> sh);
    }
}
#endif
static void idct2(const s16 *b, u8 *o, u32 os)
{
    s32 a = b[0] + b[8], c = b[0] - b[8], d = b[1] + b[9], e = b[1] - b[9];
    o[0] = CL((a + d + 4) >> 3); o[1] = CL((a - d + 4) >> 3);
    o[os] = CL((c + e + 4) >> 3); o[os + 1] = CL((c - e + 4) >> 3);
}

/* any of 1, 2, 4, 8 points across and down (a chroma block made at the luma's size): one dimension in 13-bit fixed
 * point, the sums scaled as the 8-point one's; v has n values at stride st */
static void k1d(const s32 *v, int st, int n, s32 *o)
{
    if (n == 1) {
        o[0] = v[0] * (1 << CB);
    } else if (n == 2) {
        o[0] = (v[0] + v[st]) * (1 << CB);
        o[1] = (v[0] - v[st]) * (1 << CB);
    } else if (n == 4) {
        s32 e0 = (v[0] + v[2 * st]) * (1 << CB), e1 = (v[0] - v[2 * st]) * (1 << CB);
        s32 o0 = M(v[st], F1306) + M(v[3 * st], F0541), o1 = M(v[st], F0541) - M(v[3 * st], F1306);
        o[0] = e0 + o0; o[3] = e0 - o0; o[1] = e1 + o1; o[2] = e1 - o1;
    } else {
        s32 z1 = M(v[2 * st] + v[6 * st], F0541);
        s32 t2 = z1 + M(v[2 * st], F0765), t3 = z1 - M(v[6 * st], F1847);
        s32 a0 = (v[0] + v[4 * st]) * (1 << CB), a1 = (v[0] - v[4 * st]) * (1 << CB);
        s32 e0 = a0 + t2, e3 = a0 - t2, e1 = a1 + t3, e2 = a1 - t3;
        s32 X7 = v[7 * st], X5 = v[5 * st], X3 = v[3 * st], X1 = v[st];
        s32 q1 = X7 + X1, q2 = X5 + X3, q3 = X7 + X3, q4 = X5 + X1, q5 = M(q3 + q4, F1175);
        s32 o0 = M(X7, F0298), o1 = M(X5, F2053), o2 = M(X3, F3072), o3 = M(X1, F1501);
        q1 = -M(q1, F0899); q2 = -M(q2, F2562); q3 = -M(q3, F1961) + q5; q4 = -M(q4, F0390) + q5;
        o0 += q1 + q3; o1 += q2 + q4; o2 += q2 + q3; o3 += q1 + q4;
        o[0] = e0 + o3; o[7] = e0 - o3; o[1] = e1 + o2; o[6] = e1 - o2;
        o[2] = e2 + o1; o[5] = e2 - o1; o[3] = e3 + o0; o[4] = e3 - o0;
    }
}
static void idctnm(const s16 *b, u8 *o, u32 os, int nx, int ny)
{
    s32 ws[64], col[8] = { 0 }, t[8];
    for (int c = 0; c < nx; c++) {
        for (int r = 0; r < ny; r++)
            col[r] = b[r * 8 + c];
        k1d(col, 1, ny, t);
        for (int r = 0; r < ny; r++)
            ws[r * 8 + c] = (t[r] + (1 << (CB - PB - 1))) >> (CB - PB);
    }
    for (int r = 0; r < ny; r++, o += os) {
        k1d(ws + r * 8, 1, nx, t);
        for (int c = 0; c < nx; c++)
            o[c] = CL((t[c] + (1 << (CB + PB + 2))) >> (CB + PB + 3));
    }
}

/* ================================================================ the markers */
static u32 be16(const u8 *p) { return (u32)p[0] << 8 | p[1]; }

static const char *dht(struct jd *j, const u8 *s, u32 n)
{
    while (n) {
        if (n < 17)
            return "damaged (a Huffman table)";
        int tc = s[0] >> 4, th = s[0] & 15;
        if (tc > 1 || th > 3)
            return "damaged (a Huffman table's number)";
        u32 tot = 0;
        for (int i = 1; i <= 16; i++)
            tot += s[i];
        if (tot > 256 || 17 + tot > n)
            return "damaged (a Huffman table)";
        struct huff *h = tc ? &j->ac[th] : &j->dc[th];
        zero(h, sizeof *h);
        for (u32 i = 0; i < tot; i++)
            h->vals[i] = s[17 + i];
        s32 code = 0, k = 0;
        for (int l = 1; l <= 16; l++) {
            int cnt = s[l];
            if (code + cnt > (1 << l))
                return "damaged (a Huffman table's codes)";
            h->valptr[l] = k;
            h->mincode[l] = code;
            for (int i = 0; i < cnt; i++, code++, k++)
                if (l <= 9)
                    for (u32 f = (u32)code << (9 - l), e = f + (1u << (9 - l)); f < e; f++)
                        h->fast[f] = (u16)(l << 8 | h->vals[k]);
            h->maxcode[l] = cnt ? code - 1 : -1;
            code <<= 1;
        }
        h->maxcode[17] = 0x7FFFFFFF;
        h->have = 1;
        for (u32 i = 0; tc && i < (1u << FAC_BITS); i++) {  /* (a coefficient decoded in one look-up: most of a photo's) */
            u32 f = h->fast[i >> (FAC_BITS - 9)], l = f >> 8, rs = f & 0xFF, r = rs >> 4, z = rs & 15;
            if (!f) {                   /* (a code of 10 or 11 bits: the slow table's) */
                s32 code = (s32)i;
                for (u32 ll = 10; ll <= FAC_BITS && !l; ll++) {
                    s32 cc = code >> (FAC_BITS - ll);
                    if (cc <= h->maxcode[ll]) {
                        s32 k = h->valptr[ll] + cc - h->mincode[ll];
                        if (k >= 0 && k < 256)
                            l = ll, rs = h->vals[k], r = rs >> 4, z = rs & 15;
                        else
                            break;
                    }
                }
            }
            h->fac[i] = 0;
            if (l && z && l + z <= FAC_BITS) {
                u32 v = (i >> (FAC_BITS - l - z)) & ((1u << z) - 1);
                h->fac[i] = (s32)((u32)ext(v, (int)z) << 16 | r << 8 | (l + z));
            } else if (l && !z)
                h->fac[i] = (s32)(r == 15 ? FAC_ZRL | l : r == 0 ? FAC_EOB | l : 0);   /* (an EOB run: the slow way) */
        }
        s += 17 + tot;
        n -= 17 + tot;
    }
    return 0;
}
static const char *dqt(struct jd *j, const u8 *s, u32 n)
{
    while (n) {
        int pq = s[0] >> 4, tq = s[0] & 15;
        u32 need = pq ? 129 : 65;
        if (pq > 1 || tq > 3 || n < need)
            return "damaged (a quantisation table)";
        for (int i = 0; i < 64; i++)
        {
            u32 v = pq ? be16(s + 1 + 2 * i) : s[1 + i];
            j->q[tq][i] = (u16)(v > 32767 ? 32767 : v);     /* (so a coefficient times it is a 16 x 16 multiply) */
        }
        j->qhave[tq] = 1;
        s += need;
        n -= need;
    }
    return 0;
}
static const char *sof(struct jd *j, const u8 *s, u32 n)
{
    if (n < 6)
        return "damaged (its frame header)";
    if (s[0] != 8)
        return "not shown: 12-bit samples";
    j->h = (int)be16(s + 1);
    j->w = (int)be16(s + 3);
    j->ncomp = s[5];
    if (!j->h)
        return "not shown: its height comes later (DNL)";
    if (!j->w)
        return "damaged (no width)";
    if (j->w > IMG_MAXW || j->h > IMG_MAXH)
        return "too big (8192 x 8192 at most)";
    if (j->ncomp != 1 && j->ncomp != 3 && j->ncomp != 4)
        return "not shown: its components (1, 3 or 4)";
    if (n < 6 + 3u * (u32)j->ncomp)
        return "damaged (its frame header)";
    j->hmax = j->vmax = 1;
    for (int i = 0; i < j->ncomp; i++) {
        struct comp *c = &j->c[i];
        c->id = s[6 + i * 3];
        c->h = s[7 + i * 3] >> 4;
        c->v = s[7 + i * 3] & 15;
        c->tq = s[8 + i * 3];
        if (c->h < 1 || c->h > 4 || c->v < 1 || c->v > 4 || c->tq > 3)
            return "damaged (a component's sampling)";
        if (j->ncomp == 1)              /* one component: its scan is one block an MCU whatever its factors say */
            c->h = c->v = 1;
        if (c->h > j->hmax) j->hmax = c->h;
        if (c->v > j->vmax) j->vmax = c->v;
    }
    j->mcux = (j->w + 8 * j->hmax - 1) / (8 * j->hmax);
    j->mcuy = (j->h + 8 * j->vmax - 1) / (8 * j->vmax);
    for (int i = 0; i < j->ncomp; i++) {
        struct comp *c = &j->c[i];
        c->bw = j->mcux * c->h;
        c->bh = j->mcuy * c->v;
        c->ow = ((j->w * c->h + j->hmax - 1) / j->hmax + 7) / 8;
        c->oh = ((j->h * c->v + j->vmax - 1) / j->vmax + 7) / 8;
    }
    return 0;
}

/* ================================================================ decoding a block */
/* the sequential path: the block's coefficients dequantised into b (natural order); -> the last zigzag index set */
#ifndef JASM
HOT static int block_seq(struct jd *j, struct comp *c, s16 *b)
{
    const u16 *q = j->q[c->tq];
    int t = hdec(j, &j->dc[c->td]);
    if (t > 15)
        t = 15;
    int d = t ? ext(bits(j, t), t) : 0;
    c->pred += d;
    s32 v = M(c->pred, q[0]);
    b[0] = (s16)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    int last = 0, lim = c->lim, k = 1;
    const struct huff *ac = &j->ac[c->ta];
    const s32 *fac = ac->fac;

    /* the bits in registers while the block's coefficients come (j's copy is written back for the slow ways) */
    u32 acc = j->acc;
    int nb = j->nb;
    while (k < 64) {
        if (nb < 16) {
            j->acc = acc, j->nb = nb;
            fill(j);
            acc = j->acc, nb = j->nb;
        }
        s32 f = fac[acc >> (32 - FAC_BITS)];
        if (f) {                        /* the code and its value in the next 9 bits: one look-up */
            int l = f & 15;
            acc <<= l;
            nb -= l;
            if (f & (FAC_EOB | FAC_ZRL)) {
                if (f & FAC_EOB)
                    break;
                k += 16;
                continue;
            }
            k += (f >> 8) & 15;
            if (k > 63)
                break;
            if (k < lim) {
                v = M(f >> 16, q[k]);
                if ((u32)(v + 32768) > 65535u)  /* (a damaged table's value held to 16 bits) */
                    v = v < 0 ? -32768 : 32767;
                b[zz[k]] = (s16)v;
                last = k;
            }
            k++;
            continue;
        }
        j->acc = acc, j->nb = nb;
        int rs = hdec(j, ac), r = rs >> 4, s = rs & 15;
        if (!s) {
            acc = j->acc, nb = j->nb;
            if (r != 15)
                break;
            k += 16;
            continue;
        }
        k += r;
        if (k > 63) {
            acc = j->acc, nb = j->nb;
            break;
        }
        u32 bv = bits(j, s);
        acc = j->acc, nb = j->nb;
        if (k < lim) {                  /* (a smaller transform's coefficients only) */
            v = M(ext(bv, s), q[k]);
            b[zz[k]] = (s16)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            last = k;
        }
        k++;
    }
    j->acc = acc, j->nb = nb;
    return last;
}
#endif
#ifdef JASM
/* jpeg68k.S's slow way for the DC: block_seq's own (its code longer than the table's 9 bits) */
int jpeg_dcslow(struct jd *j, const struct jblk *x)
{
    int t = hdec(j, x->dc);
    if (t > 15)
        t = 15;
    *x->pred += t ? ext(bits(j, t), t) : 0;
    s32 v = M(*x->pred, x->q[0]);
    x->b[0] = (s16)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    return 0;
}
/* jpeg68k.S's slow way for one coefficient: block_seq's own (a code longer than the table's bits, or a code and value
 * that do not fit them) -> the next k (64: the block ends) */
int jpeg_acslow(struct jd *j, const struct huff *ac, s16 *b, const u16 *q, int k, int lim, int *last)
{
    int rs = hdec(j, ac), r = rs >> 4, s = rs & 15;
    if (!s)
        return r != 15 ? 64 : k + 16;
    k += r;
    if (k > 63)
        return 64;
    u32 bv = bits(j, s);
    if (k < lim) {
        s32 v = M(ext(bv, s), q[k]);
        b[zz[k]] = (s16)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        *last = k;
    }
    return k + 1;
}
#endif
/* the kept coefficients of block (bx, by) of component c */
static s16 *kept(struct jd *j, struct comp *c, int bx, int by, u32 **nz)
{
    u32 i = (u32)by * (u32)c->bw + (u32)bx;
    *nz = c->nz + i * 2;
    return c->co + i * (u32)j->ncoef;
}
static void setc(struct jd *j, s16 *co, u32 *nz, int z, int v)
{
    int n = zz[z];
    if (v)
        nz[n >> 5] |= 1u << (n & 31);
    int s = j->slot[n];
    if (s >= 0)
        co[s] = (s16)v;
}
static int getnz(u32 *nz, int z) { int n = zz[z]; return (int)(nz[n >> 5] >> (n & 31) & 1); }
/* a refining scan's correction bit for a coefficient already not zero (kept or not) */
static void refine(struct jd *j, s16 *co, int z)
{
    if (bits(j, 1)) {
        int s = j->slot[zz[z]];
        if (s >= 0) {
            int p1 = 1 << j->al, v = co[s];
            if (!(v & p1))
                co[s] = (s16)(v >= 0 ? v + p1 : v - p1);
        }
    }
}
/* one block of a progressive (or several-scan sequential) scan */
HOT static void block_prog(struct jd *j, struct comp *c, int bx, int by)
{
    u32 *nz;
    s16 *co = kept(j, c, bx, by, &nz);
    if (!j->prog) {                     /* a sequential scan of one component of several: every coefficient */
        int t = hdec(j, &j->dc[c->td]);
        if (t > 15) t = 15;
        c->pred += t ? ext(bits(j, t), t) : 0;
        setc(j, co, nz, 0, c->pred);
        for (int k = 1; k < 64;) {
            int rs = hdec(j, &j->ac[c->ta]), r = rs >> 4, s = rs & 15;
            if (!s) {
                if (r != 15) break;
                k += 16;
                continue;
            }
            k += r;
            if (k > 63) break;
            setc(j, co, nz, k, ext(bits(j, s), s));
            k++;
        }
        return;
    }
    if (j->ss == 0) {                   /* DC */
        if (!j->ah) {
            int t = hdec(j, &j->dc[c->td]);
            if (t > 15) t = 15;
            c->pred += t ? ext(bits(j, t), t) : 0;
            setc(j, co, nz, 0, (int)((u32)c->pred << j->al));
        } else if (bits(j, 1)) {
            co[0] = (s16)(co[0] | (1 << j->al));
            nz[0] |= 1;
        }
        return;
    }
    const struct huff *ac = &j->ac[c->ta];
    int k = j->ss, se = j->se;
    if (!j->ah) {                       /* the first pass of a band */
        if (j->eobrun) {
            j->eobrun--;
            return;
        }
        for (; k <= se; k++) {
            int rs = hdec(j, ac), r = rs >> 4, s = rs & 15;
            if (!s) {
                if (r < 15) {
                    j->eobrun = (1 << r) - 1;
                    if (r)
                        j->eobrun += (int)bits(j, r);
                    break;
                }
                k += 15;
                continue;
            }
            k += r;
            if (k > se)
                break;
            setc(j, co, nz, k, (int)((u32)ext(bits(j, s), s) << j->al));
        }
        return;
    }
    /* a refining pass: each zero coefficient on the way to the next new one counts against its run; each one not
     * zero takes a correction bit */
    int p1 = 1 << j->al;
    if (!j->eobrun) {
        for (; k <= se; k++) {
            int rs = hdec(j, ac), r = rs >> 4, s = rs & 15, nv = 0;
            if (s) {
                nv = bits(j, 1) ? p1 : -p1;
            } else if (r != 15) {
                j->eobrun = 1 << r;
                if (r)
                    j->eobrun += (int)bits(j, r);
                break;
            }
            for (; k <= se; k++) {
                if (getnz(nz, k))
                    refine(j, co, k);
                else if (r-- == 0)
                    break;
            }
            if (nv && k <= se)
                setc(j, co, nz, k, nv);
        }
    }
    if (j->eobrun) {
        for (; k <= se; k++)
            if (getnz(nz, k))
                refine(j, co, k);
        j->eobrun--;
    }
}

/* ================================================================ output */
struct outbuf {
    u8 *rgba;                   /* a row of w pixels */
    int w, h, y;
};
/* the colours of one output line ly (0 .. bs * vmax - 1) of the MCU row in the components' rows */
HOT static void convert(struct jd *j, int ly, u8 *o, int ow)
{
    int x0 = j->nx0 & ~1;               /* (only the columns the sink reads; pairs start even) */
    if (j->nx1 && j->nx1 < ow)
        ow = j->nx1;
    o += x0 * 4;
    const u8 *p[4];
    int sh[4], slow = 0;
    for (int i = 0; i < j->ncomp; i++) {
        struct comp *c = &j->c[i];
        /* (box: each sample covers its whole area; a chroma made at the luma's size: one a pixel) */
        int cy = ly * c->v * c->bsy / (j->vmax * j->bs);
        p[i] = c->rows + (u32)cy * c->rstride;
        int num = j->hmax * j->bs, den = c->h * c->bsx, r = num / den;   /* output pixels a sample: 1, 2, 4 a shift */
        sh[i] = num % den ? -1 : r == 1 ? 0 : r == 2 ? 1 : r == 4 ? 2 : -1;
        if (sh[i] < 0)
            slow = 1;
    }
    static s32 crr[256], cbb[256], crg[256], cbg[256];
    if (!crr[0]) {
        for (int i = 0; i < 256; i++) {
            int x = i - 128;
            crr[i] = (91881 * x + 32768) >> 16;     /* 1.402 */
            cbb[i] = (116130 * x + 32768) >> 16;    /* 1.772 */
            crg[i] = -46802 * x;                    /* 0.714136 */
            cbg[i] = -22554 * x + 32768;            /* 0.344136 */
        }
    }
    int yc = (j->ncomp == 3 && j->transform) || (j->ncomp == 4 && j->transform == 2);
    if (!slow && j->ncomp == 3 && yc) {     /* YCbCr (nearly every photo): the loop without the general cases */
        const u8 *Y = p[0], *Cb = p[1], *Cr = p[2];
        int s0 = sh[0], s1 = sh[1], s2 = sh[2];
        if (!s0 && s1 == 1 && s2 == 1) {        /* half-width chroma (4:2:0, 4:2:2): its terms once a pair */
            int x = x0;
            for (; x + 1 < ow; x += 2, o += 8) {
                u32 cb = Cb[x >> 1], cr = Cr[x >> 1];
                int r = crr[cr], g = (cbg[cb] + crg[cr]) >> 16, bb = cbb[cb], y0 = Y[x] - 128, y1 = Y[x + 1] - 128;
                o[0] = CL(y0 + r); o[1] = CL(y0 + g); o[2] = CL(y0 + bb); o[3] = 255;
                o[4] = CL(y1 + r); o[5] = CL(y1 + g); o[6] = CL(y1 + bb); o[7] = 255;
            }
            if (x < ow) {
                u32 cb = Cb[x >> 1], cr = Cr[x >> 1];
                int y0 = Y[x] - 128;
                o[0] = CL(y0 + crr[cr]); o[1] = CL(y0 + ((cbg[cb] + crg[cr]) >> 16)); o[2] = CL(y0 + cbb[cb]);
                o[3] = 255;
            }
            return;
        }
        for (int x = x0; x < ow; x++, o += 4) {
            int y = Y[x >> s0] - 128;
            u32 cb = Cb[x >> s1], cr = Cr[x >> s2];
            o[0] = CL(y + crr[cr]);
            o[1] = CL(y + ((cbg[cb] + crg[cr]) >> 16));
            o[2] = CL(y + cbb[cb]);
            o[3] = 255;
        }
        return;
    }
    if (!slow && j->ncomp == 1) {
        const u8 *Y = p[0];
        for (int x = x0; x < ow; x++, o += 4) {
            o[0] = o[1] = o[2] = Y[x];
            o[3] = 255;
        }
        return;
    }
    for (int x = x0; x < ow; x++, o += 4) {
        u32 s[4];
        for (int i = 0; i < j->ncomp; i++) {
            const struct comp *c = &j->c[i];
            s[i] = p[i][slow ? x * c->h * c->bsx / (j->hmax * j->bs) : x >> sh[i]];
        }
        if (j->ncomp == 1) {
            o[0] = o[1] = o[2] = (u8)s[0];
        } else if (yc) {
            int Y = (int)s[0];
            o[0] = CL(Y - 128 + crr[s[2]]);
            o[1] = CL(Y - 128 + ((cbg[s[1]] + crg[s[2]]) >> 16));
            o[2] = CL(Y - 128 + cbb[s[1]]);
        } else {
            o[0] = (u8)s[0]; o[1] = (u8)s[1]; o[2] = (u8)s[2];
        }
        if (j->ncomp == 4) {            /* Adobe's CMYK is stored inverted: the value is how much light is left */
            u32 k = s[3];
            for (int g = 0; g < 3; g++) {
                if (yc)                 /* (YCCK: the colours come out as ink, turned to light first) */
                    o[g] = (u8)(255 - o[g]);
                u32 t = o[g] * k + 128;
                o[g] = (u8)((t + (t >> 8)) >> 8);
            }
        }
        o[3] = 255;
    }
}
/* an MCU row's lines given out */
static void out_rows(struct jd *j, int my, struct imgout *io, struct outbuf *ob)
{
    int lines = j->bs * j->vmax;
    for (int ly = 0; ly < lines && ob->y < ob->h; ly++) {
        convert(j, ly, ob->rgba, ob->w);
        io->row(io, ob->y++, ob->rgba, ob->w);
    }
    (void)my;
}
/* a block's samples from its dequantised coefficients */
static void put_block(const struct comp *c, const s16 *b, int last, u8 *o, u32 os)
{
    if (c->bsx != c->bsy) {
        idctnm(b, o, os, c->bsx, c->bsy);
        return;
    }
    if (c->bsx == 8) {
        if (!last) {                    /* DC only: one value */
            u8 v = CL(((s32)b[0] + 4) >> 3);
            for (int y = 0; y < 8; y++, o += os)
                for (int x = 0; x < 8; x++) o[x] = v;
        } else
#ifdef JASM
            jpeg_idct8_68k(b, o, os, clampt);
#else
            idct8(b, o, os);
#endif
    } else if (c->bsx == 4)
#ifdef JASM
        jpeg_idct4_68k(b, o, os, clampt);
#else
        idct4(b, o, os);
#endif
    else if (c->bsx == 2)
        idct2(b, o, os);
    else
        o[0] = CL(((s32)b[0] + 4) >> 3);
}

/* ================================================================ the scans */
static int restart(struct jd *j)
{
    j->acc = 0;
    j->nb = 0;
    if (!j->marker || j->marker == 0x100) {     /* find the marker the bits stopped short of */
        while (j->p + 1 < j->e && !(j->p[0] == 0xFF && j->p[1] != 0 && j->p[1] != 0xFF))
            j->p++;
        j->marker = j->p + 1 < j->e ? j->p[1] : 0xD9;
    }
    for (int i = 0; i < j->ncomp; i++)
        j->c[i].pred = 0;
    j->eobrun = 0;
    if (j->marker >= 0xD0 && j->marker <= 0xD7) {
        j->p += 2;
        j->marker = 0;
        j->bad = 0;
        return 0;
    }
    return -1;                          /* another marker: the rest reads as zeros */
}

static const char *scan_seq(struct jd *j, struct imgout *io, struct outbuf *ob, s16 *b)
{
    int todo = j->ri;
#ifdef JASM
    struct jblk xb[4];
    for (int k = 0; k < j->ns; k++) {
        struct comp *c = &j->c[j->cs[k]];
        xb[k] = (struct jblk){ j->dc[c->td].fast, j->ac[c->ta].fac, j->q[c->tq], b, &c->pred, c->lim, &j->ac[c->ta],
                               &j->dc[c->td] };
    }
#endif
    for (int my = 0; my < j->mcuy; my++) {
#ifdef ZT_PROFILE
        unsigned tb = jclock ? jclock() : 0;
#endif
        for (int mx = 0; mx < j->mcux; mx++) {
            if (j->ri && !todo) {
                restart(j);
                todo = j->ri;
            }
            int px = mx * j->hmax * j->bs, skip = j->nx1 && (px + j->hmax * j->bs <= j->nx0 || px >= j->nx1);
            for (int k = 0; k < j->ns; k++) {   /* (in the order the scan names them, T.81 B.2.3) */
                struct comp *c = &j->c[j->cs[k]];
                u8 *ov = c->rows + (u32)(mx * c->h) * (u32)c->bsx;
                for (int v = 0; v < c->v; v++, ov += (u32)c->bsy * c->rstride) {
                    u8 *o = ov;
                    for (int h = 0; h < c->h; h++, o += c->bsx) {
                        if (c->lim > 1)
                            zblk(b);    /* (given 1/8: only b[0] is read, and always written) */
#ifdef JASM
                        int last = jpeg_block68k(j, &xb[k]);
#else
                        int last = block_seq(j, c, b);
#endif
                        if (!skip)      /* (a column the sink does not read: its transform left undone) */
                            put_block(c, b, last, o, c->rstride);
                    }
                }
            }
            todo--;
        }
#ifdef ZT_PROFILE
        if (jclock)
            jprof[0] += jclock() - tb;
#endif
        JT(2, out_rows(j, my, io, ob));
        if (j->ny1 && ob->y >= j->ny1)
            break;                      /* (the rows the sink reads are done: the rest is not decoded) */
    }
    return 0;
}
static void scan_prog(struct jd *j)
{
    int todo = j->ri;
    if (j->ns == 1) {                   /* one component: its own blocks, one an MCU */
        struct comp *c = &j->c[j->cs[0]];
        for (int by = 0; by < c->oh; by++)
            for (int bx = 0; bx < c->ow; bx++) {
                if (j->ri && !todo) {
                    restart(j);
                    todo = j->ri;
                }
                block_prog(j, c, bx, by);
                todo--;
            }
        return;
    }
    for (int my = 0; my < j->mcuy; my++)
        for (int mx = 0; mx < j->mcux; mx++) {
            if (j->ri && !todo) {
                restart(j);
                todo = j->ri;
            }
            for (int k = 0; k < j->ns; k++) {
                struct comp *c = &j->c[j->cs[k]];
                for (int v = 0; v < c->v; v++)
                    for (int h = 0; h < c->h; h++)
                        block_prog(j, c, mx * c->h + h, my * c->v + v);
            }
            todo--;
        }
}
/* the kept coefficients made into rows of samples and given out */
static void out_prog(struct jd *j, struct imgout *io, struct outbuf *ob, s16 *b)
{
    for (int my = 0; my < j->mcuy; my++) {
        for (int i = 0; i < j->ncomp; i++) {
            struct comp *c = &j->c[i];
            const u16 *q = j->q[c->tq];
            for (int v = 0; v < c->v; v++)
                for (int bx = 0; bx < c->bw; bx++) {
                    int px = bx / c->h * j->hmax * j->bs;
                    if (j->nx1 && (px + j->hmax * j->bs <= j->nx0 || px >= j->nx1))
                        continue;       /* (a column the sink does not read) */
                    u32 *nz;
                    s16 *co = kept(j, c, bx, my * c->v + v, &nz);
                    zblk(b);
                    int last = 0;
                    for (int z = 0; z < 64; z++) {
                        int s = j->slot[zz[z]];
                        if (s >= 0 && co[s]) {
                            s32 x = M(co[s], q[z]);
                            b[zz[z]] = (s16)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
                            last = z;
                        }
                    }
                    u8 *o = c->rows + (u32)v * (u32)c->bsy * c->rstride + (u32)bx * (u32)c->bsx;
                    put_block(c, b, last, o, c->rstride);
                }
        }
        out_rows(j, my, io, ob);
        if (j->ny1 && ob->y >= j->ny1)
            break;
    }
}

/* the coefficients a side a block keeps at 1 / 2^shrink: the largest transform any component uses (a subsampled
 * chroma made at the luma's size takes a larger one; the kept arrays are one size for all) */
static int kk_at(const struct jd *j, int shrink)
{
    int bs = 8 >> shrink, kk = 1;
    for (int i = 0; i < j->ncomp; i++) {
        const struct comp *c = &j->c[i];
        int rx = j->hmax / c->h, ry = j->vmax / c->v;
        int bx = j->hmax % c->h || rx == 3 || bs * rx > 8 ? bs : bs * rx;
        int by = j->vmax % c->v || ry == 3 || bs * ry > 8 ? bs : bs * ry;
        if (bx > kk) kk = bx;
        if (by > kk) kk = by;
    }
    return kk;
}

/* ================================================================ the file */
static const char *sos(struct jd *j, const u8 *s, u32 n)
{
    if (n < 1 || n < 1 + 2u * s[0] + 3)
        return "damaged (a scan header)";
    j->ns = s[0];
    if (j->ns < 1 || j->ns > j->ncomp)
        return "damaged (a scan's components)";
    for (int k = 0; k < j->ns; k++) {
        int id = s[1 + k * 2], f = -1;
        for (int i = 0; i < j->ncomp; i++)
            if (j->c[i].id == id) f = i;
        if (f < 0)
            return "damaged (a scan names no component)";
        j->cs[k] = f;
        j->c[f].td = s[2 + k * 2] >> 4;
        j->c[f].ta = s[2 + k * 2] & 15;
        if (j->c[f].td > 3 || j->c[f].ta > 3)
            return "damaged (a scan's tables)";
    }
    const u8 *t = s + 1 + 2 * j->ns;
    j->ss = t[0];
    j->se = t[1];
    j->ah = t[2] >> 4;
    j->al = t[2] & 15;
    if (j->prog) {
        if (j->ss > 63 || j->se > 63 || j->se < j->ss || (j->ss == 0 && j->se != 0) || (j->ss && j->ns != 1) ||
            j->al > 13 || j->ah > 13)
            return "damaged (a progressive scan's band)";
    } else {
        j->ss = 0;
        j->se = 63;
        j->ah = j->al = 0;
    }
    int bsum = 0;
    for (int k = 0; k < j->ns; k++)
        bsum += j->c[j->cs[k]].h * j->c[j->cs[k]].v;
    if (j->ns > 1 && bsum > 10)
        return "damaged (more than 10 blocks an MCU)";
    for (int k = 0; k < j->ns; k++) {
        struct comp *c = &j->c[j->cs[k]];
        if (!j->qhave[c->tq])
            return "damaged (a quantisation table is missing)";
        if ((j->ss == 0 && !j->ah && !j->dc[c->td].have) || (j->se > 0 && !j->ac[c->ta].have))
            return "damaged (a Huffman table is missing)";
    }
    for (int i = 0; i < j->ncomp; i++)
        j->c[i].pred = 0;
    j->eobrun = 0;
    j->acc = 0;
    j->nb = 0;
    j->marker = 0;
    j->bad = 0;
    return 0;
}

const char *jpeg_rows(const unsigned char *f, unsigned n, struct imgout *io, img_alloc al, img_release rl)
{
    struct jd *j = al(sizeof *j);
    if (!j)
        return "out of memory";
    zero(j, sizeof *j);
    clamp_init();
    const char *why = 0;
    s16 *blk = 0;
    u8 *rgba = 0;
    int begun = 0, frame = 0, done = 0, multi = 0;
    struct outbuf ob = { 0, 0, 0, 0 };
    j->f = f;
    j->e = f + n;
    j->p = f;
    j->transform = -1;
    if (n < 4 || f[0] != 0xFF || f[1] != 0xD8) {
        why = "not a JPEG";
        goto out;
    }
    j->p += 2;
    for (;;) {
        /* the next marker (bytes between segments skipped, as decoders do for junk after a scan) */
        while (j->p + 1 < j->e && !(j->p[0] == 0xFF && j->p[1] != 0 && j->p[1] != 0xFF))
            j->p++;
        while (j->p + 1 < j->e && j->p[1] == 0xFF)
            j->p++;
        if (j->p + 1 >= j->e)
            break;                      /* the end without EOI: what was decoded is given */
        int m = j->p[1];
        j->p += 2;
        if (m == 0xD9)
            break;
        if (m >= 0xD0 && m <= 0xD7)
            continue;                   /* a stray restart */
        if (j->p + 2 > j->e) {
            why = "damaged (cut short)";
            goto out;
        }
        u32 len = be16(j->p);
        if (len < 2 || len > (u32)(j->e - j->p)) {
            why = "damaged (a segment's length)";
            goto out;
        }
        const u8 *s = j->p + 2;
        u32 sl = len - 2;
        j->p += len;
        if (m == 0xC4) {
            if ((why = dht(j, s, sl))) goto out;
        } else if (m == 0xDB) {
            if ((why = dqt(j, s, sl))) goto out;
        } else if (m == 0xDD) {
            if (sl < 2) { why = "damaged (its restart interval)"; goto out; }
            j->ri = (int)be16(s);
        } else if (m == 0xEE && sl >= 12 && s[0] == 'A' && s[1] == 'd' && s[2] == 'o' && s[3] == 'b' && s[4] == 'e') {
            j->adobe = 1;
            j->transform = s[11];
        } else if (m == 0xE0 && sl >= 5 && s[0] == 'J' && s[1] == 'F' && s[2] == 'I' && s[3] == 'F' && !s[4]) {
            j->jfif = 1;
        } else if (m == 0xC0 || m == 0xC1 || m == 0xC2) {
            if (frame) { why = "damaged (two frames)"; goto out; }
            frame = 1;
            j->prog = m == 0xC2;
            if ((why = sof(j, s, sl))) goto out;
        } else if ((m >= 0xC3 && m <= 0xCF) && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            why = m == 0xC3 || m == 0xC7 || m == 0xCB || m == 0xCF ? "not shown: a lossless JPEG" :
                  m >= 0xC9 ? "not shown: arithmetic coding" : "not shown: a hierarchical JPEG";
            goto out;
        } else if (m == 0xDA) {
            if (!frame) { why = "damaged (a scan before its frame)"; goto out; }
            if ((why = sos(j, s, sl))) goto out;
            if (!begun) {
                /* the colours: JFIF and Adobe say; else three components are YCbCr unless named R G B */
                if (j->transform < 0)
                    j->transform = j->ncomp == 3 ? !(j->c[0].id == 'R' && j->c[1].id == 'G' && j->c[2].id == 'B') :
                                   j->ncomp == 4 ? 0 : 1;
                if (j->jfif && j->ncomp == 3)
                    j->transform = 1;
                multi = j->prog || j->ns != j->ncomp;
                struct imginfo in;
                zero(&in, sizeof in);
                in.fw = in.aw = j->w;
                in.fh = in.ah = j->h;
                in.flags = (j->prog ? IMGF_LACE : 0) | (j->ncomp == 1 ? IMGF_GREY : 0);
                in.shrinks = 3;
                in.fmt = "JPEG";
                /* the memory the kept coefficients take at each size: the smallest affordable */
                u32 blocks = 0;
                for (int i = 0; i < j->ncomp; i++)
                    blocks += (u32)j->c[i].bw * (u32)j->c[i].bh;
                if (multi)
                    while (in.minshrink < 3 && blocks * (8u + 2u * (u32)(kk_at(j, in.minshrink) * kk_at(j, in.minshrink))) >
                                               (6u << 20))
                        in.minshrink++;
                const char *sub = "";
                if (j->ncomp >= 3) {
                    int h0 = j->c[0].h, v0 = j->c[0].v, h1 = j->c[1].h, v1 = j->c[1].v;
                    sub = h0 == h1 && v0 == v1 ? "4:4:4" : h0 == 2 * h1 && v0 == v1 ? "4:2:2" :
                          h0 == 2 * h1 && v0 == 2 * v1 ? "4:2:0" : h0 == h1 && v0 == 2 * v1 ? "4:4:0" :
                          h0 == 4 * h1 && v0 == v1 ? "4:1:1" : "sampled";
                }
                const char *cs = j->ncomp == 1 ? "grey" : j->ncomp == 4 ? "CMYK" : j->transform ? sub : "RGB";
                int k = 0;
                for (const char *q = cs; *q && k < 40; ) in.mode[k++] = *q++;
                const char *pr = j->prog ? ", progressive" : "";
                for (const char *q = pr; *q && k < 47; ) in.mode[k++] = *q++;
                in.mode[k] = 0;
                int shrink = in.minshrink;
                if (io->begin(io, &in, &shrink) < 0) {
                    why = "stopped";
                    goto out;
                }
                if (shrink < in.minshrink) shrink = in.minshrink;
                if (shrink > 3) shrink = 3;
                if (shrink < 0) shrink = 0;
                j->nx0 = io->nx0 > 0 ? io->nx0 : 0;
                j->nx1 = io->nx1 > j->nx0 ? io->nx1 : 0;
                j->ny1 = io->ny1 > 0 ? io->ny1 : 0;
                j->shrink = shrink;
                j->bs = 8 >> shrink;
                j->kk = 1;
                for (int i = 0; i < j->ncomp; i++) {
                    struct comp *c = &j->c[i];
                    int rx = j->hmax / c->h, ry = j->vmax / c->v;   /* its own transform at the luma's size? */
                    c->bsx = j->hmax % c->h || rx == 3 || j->bs * rx > 8 ? j->bs : j->bs * rx;  /* (1, 2, 4 points) */
                    c->bsy = j->vmax % c->v || ry == 3 || j->bs * ry > 8 ? j->bs : j->bs * ry;
                    int k = c->bsx > c->bsy ? c->bsx : c->bsy;
                    if (k > j->kk) j->kk = k;
                    /* the zigzag coefficients its transform reads: every one with row < bsy and column < bsx */
                    c->lim = 0;
                    for (int z = 0; z < 64; z++)
                        if ((zz[z] >> 3) < c->bsy && (zz[z] & 7) < c->bsx) c->lim = z + 1;
                }
                ob.w = (j->w + (1 << shrink) - 1) >> shrink;
                ob.h = (j->h + (1 << shrink) - 1) >> shrink;
                for (int i = 0; i < 64; i++) {
                    int r = i >> 3, c = i & 7;
                    j->slot[i] = (s16)(r < j->kk && c < j->kk ? r * j->kk + c : -1);
                }
                j->ncoef = j->kk * j->kk;
                blk = al(64 * sizeof *blk);
                rgba = al((u32)ob.w * 4 + 64);
                if (!blk || !rgba) { why = "out of memory"; goto out; }
                ob.rgba = rgba;
                for (int i = 0; i < j->ncomp; i++) {
                    struct comp *c = &j->c[i];
                    c->rstride = (u32)c->bw * (u32)c->bsx;
                    c->rows = al(c->rstride * (u32)c->v * (u32)c->bsy + 16);
                    if (!c->rows) { why = "out of memory"; goto out; }
                    zero(c->rows, c->rstride * (u32)c->v * (u32)c->bsy);
                    if (multi) {
                        u32 nb = (u32)c->bw * (u32)c->bh;
                        c->co = al(nb * (u32)j->ncoef * 2);
                        c->nz = al(nb * 8);
                        if (!c->co || !c->nz) { why = "not enough memory for this progressive JPEG"; goto out; }
                        zero(c->co, nb * (u32)j->ncoef * 2);
                        zero(c->nz, nb * 8);
                    }
                }
                begun = 1;
            }
            if (++j->scans > 1000) {
                why = "damaged (more than 1,000 scans)";
                goto out;
            }
            if (!multi) {
                if ((why = scan_seq(j, io, &ob, blk))) goto out;
                done = 1;
            } else
                scan_prog(j);
            /* the scan's data ends at a marker: carry on from it */
            if (j->marker && j->marker != 0x100 && j->p < j->e && j->p[0] == 0xFF)
                ;
            else
                while (j->p + 1 < j->e && !(j->p[0] == 0xFF && j->p[1] != 0 && !(j->p[1] >= 0xD0 && j->p[1] <= 0xD7)))
                    j->p++;
            if (done)
                break;
        }
        /* any other segment (APPn, COM, DHP, EXP): skipped */
    }
    if (!begun) {
        why = frame ? "damaged (no picture data)" : "damaged (no frame)";
        goto out;
    }
    if (multi)
        out_prog(j, io, &ob, blk);
    while (ob.y < ob.h && !(j->ny1 && ob.y >= j->ny1)) {     /* rows the data did not reach (a cut file): grey */
        for (int x = 0; x < ob.w; x++) {
            rgba[x * 4] = rgba[x * 4 + 1] = rgba[x * 4 + 2] = 128;
            rgba[x * 4 + 3] = 255;
        }
        io->row(io, ob.y++, rgba, ob.w);
    }
out:
    for (int i = 0; i < 4; i++) {
        if (j->c[i].rows) rl(j->c[i].rows);
        if (j->c[i].co) rl(j->c[i].co);
        if (j->c[i].nz) rl(j->c[i].nz);
    }
    if (blk) rl(blk);
    if (rgba) rl(rgba);
    rl(j);
    return why;
}
