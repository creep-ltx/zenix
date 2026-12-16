/* SPDX-License-Identifier: GPL-2.0-only */
/* ZMV, Zenix's video format (DESIGN D78, docs/d78-media.md 4): see zmv.h. */
#include "zmv.h"

static unsigned be32(const unsigned char *p) { return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]; }
static unsigned be16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }

int zmv_header(struct zmv_hdr *h, const unsigned char *p, unsigned n, const char **why)
{
    const char *w = 0;
    if (n < ZMV_HDR || be32(p) != ZMV_MAGIC)
        w = "not a ZMV file";
    else if (be16(p + 4) < ZMV_HDR || be16(p + 6) != 1)
        w = "a ZMV version this player does not know";
    else {
        h->w = be16(p + 8);
        h->h = be16(p + 10);
        h->fnum = be16(p + 12);
        h->fden = be16(p + 14);
        h->frames = be32(p + 16);
        h->rate = be32(p + 20);
        h->chans = p[24];
        h->codec = p[25];
        h->keyint = be32(p + 28);
        h->nidx = be32(p + 32);
        h->idxoff = be32(p + 36);
        h->dataoff = be32(p + 40);
        h->fsize = be32(p + 44);
        h->pktmax = be32(p + 48);
        h->bps = be32(p + 52);
        h->bw = (h->w + 3) / 4;
        h->bh = (h->h + 3) / 4;
        if (h->w < 4 || h->w > 1024 || h->h < 4 || h->h > 768)
            w = "the picture's size is out of range";
        else if (!h->fnum || !h->fden || h->fnum > 60u * h->fden || h->fnum < h->fden)
            w = "the frame rate is out of range";
        else if (h->frames > ZMV_FRMAX)
            w = "too many frames";
        else if (h->codec > ZMVA_ADPCM || (h->codec && (h->rate < 4000 || h->rate > 48000 || h->chans < 1 ||
                                                        h->chans > 2)))
            w = "the sound's format is out of range";
        else if (h->nidx > ZMV_IDXMAX || (h->nidx && h->idxoff < ZMV_HDR) ||
                 (h->nidx && h->idxoff + h->nidx * 8u > h->dataoff))
            w = "the index does not fit";
        else if (h->dataoff < ZMV_HDR || h->dataoff > ZMV_HDR + ZMV_IDXMAX * 8u + 65536u ||
                 (h->fsize && h->dataoff > h->fsize))
            w = "the first packet is out of place";
        else if (h->pktmax < 8 || h->pktmax > ZMV_PKTMAX)
            w = "the largest packet is out of range";
        if (!h->codec)
            h->rate = h->chans = 0;
    }
    if (why)
        *why = w;
    return w ? ZMV_EBAD : 0;
}

int zmv_index(const struct zmv_hdr *h, const unsigned char *p, struct zmv_idx *x)
{
    for (unsigned i = 0; i < h->nidx; i++) {
        x[i].frame = be32(p + i * 8);
        x[i].off = be32(p + i * 8 + 4);
        if (x[i].frame >= h->frames || x[i].off < h->dataoff || (h->fsize && x[i].off >= h->fsize))
            return ZMV_EBAD;
        if (i && (x[i].frame <= x[i - 1].frame || x[i].off <= x[i - 1].off))
            return ZMV_EBAD;
    }
    return 0;
}

int zmv_packet(const struct zmv_hdr *h, const unsigned char *p, unsigned *tag, unsigned *len)
{
    *tag = be32(p);
    *len = be32(p + 4);
    if (*len > h->pktmax)
        return ZMV_EBAD;
    return (int)(8 + *len + (*len & 1));
}

int zmv_palette(unsigned *pal, const unsigned char *d, unsigned n, int reset)
{
    if (n < 4)
        return ZMV_EBAD;
    unsigned first = be16(d), cnt = be16(d + 2);
    if (!cnt || first + cnt > 256 || n < 4 + cnt * 3)
        return ZMV_EBAD;
    if (reset)
        for (int i = 0; i < 256; i++)
            pal[i] = 0;
    d += 4;
    for (unsigned i = 0; i < cnt; i++, d += 3)
        pal[first + i] = (unsigned)d[0] << 16 | (unsigned)d[1] << 8 | d[2];
    return 0;
}

/* the bytes an AUD packet's samples take after its 8-byte head */
static unsigned aud_bytes(const struct zmv_hdr *h, unsigned frames)
{
    if (h->codec == ZMVA_PCM8)
        return frames * h->chans;
    return 4 * h->chans + (frames * h->chans + 1) / 2;
}
int zmv_audio_info(const struct zmv_hdr *h, const unsigned char *d, unsigned n, unsigned *first, unsigned *frames)
{
    if (!h->codec || n < 8)
        return ZMV_EBAD;
    *first = be32(d);
    *frames = be32(d + 4);
    if (*frames > ZMV_PKTMAX || n - 8 < aud_bytes(h, *frames))
        return ZMV_EBAD;
    return 0;
}

/* IMA ADPCM's tables (the IMA's 1992 recommendation, as every WAV decoder has them) */
const short zmv_step[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
    107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
    5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
    27086, 29794, 32767 };
static const signed char istep[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

int zmv_audio(const struct zmv_hdr *h, const unsigned char *d, unsigned n, signed char *out, unsigned room)
{
    unsigned first, frames;
    if (zmv_audio_info(h, d, n, &first, &frames) < 0 || frames * h->chans > room)
        return ZMV_EBAD;
    d += 8;
    unsigned ns = frames * h->chans;
    if (h->codec == ZMVA_PCM8) {
        for (unsigned i = 0; i < ns; i++)
            out[i] = (signed char)d[i];
        return (int)frames;
    }
    int pred[2] = { 0, 0 }, idx[2] = { 0, 0 };
    for (unsigned c = 0; c < h->chans; c++, d += 4) {
        pred[c] = (short)be16(d);
        idx[c] = d[2] > 88 ? 88 : d[2];
    }
#ifdef ZMV_ASM
    int stt[4] = { pred[0], idx[0], h->chans == 2 ? pred[1] : 0, h->chans == 2 ? idx[1] : 0 };
    zmv_adpcm68k(d, out, ns, (int)h->chans, stt);
    return (int)frames;
#endif
    for (unsigned i = 0; i < ns; i++) {
        unsigned c = h->chans == 2 ? i & 1 : 0;
        unsigned nib = i & 1 ? d[i >> 1] & 15 : d[i >> 1] >> 4;
        int s = zmv_step[idx[c]], diff = s >> 3;
        if (nib & 4) diff += s;
        if (nib & 2) diff += s >> 1;
        if (nib & 1) diff += s >> 2;
        int p = nib & 8 ? pred[c] - diff : pred[c] + diff;
        pred[c] = p < -32768 ? -32768 : p > 32767 ? 32767 : p;
        int k = idx[c] + istep[nib & 7];
        idx[c] = k < 0 ? 0 : k > 88 ? 88 : k;
        out[i] = (signed char)(pred[c] >> 8);
    }
    return (int)frames;
}

int zmv_video_info(const unsigned char *d, unsigned n, unsigned *frame, unsigned *flags)
{
    if (n < 8)
        return ZMV_EBAD;
    *frame = be32(d);
    *flags = be16(d + 4);
    return 8;
}

/* the decoder's reference: as zmv68k.S does it, a byte at a time (the PC is little-endian) */
static void row4(unsigned char *o, unsigned m, unsigned a0, unsigned a1, unsigned b0, unsigned b1)
{
    o[0] = (unsigned char)(m & 8 ? a1 : a0);
    o[1] = (unsigned char)(m & 4 ? a1 : a0);
    o[2] = (unsigned char)(m & 2 ? b1 : b0);
    o[3] = (unsigned char)(m & 1 ? b1 : b0);
}
int zmv_frame_c(unsigned char *dst, unsigned bw, unsigned bh, const unsigned char *p, unsigned n, int key)
{
    static const unsigned char per[4] = { 4, 10, 16, 1 };     /* TWO, QUAD, RAW, SOLO: bytes a block */
    const unsigned char *e = p + n;
    unsigned stride = bw * 4, left = bw * bh, bx = 0;
    unsigned char *o = dst;
    while (left) {
        if (p >= e)
            return ZMV_EBAD;
        unsigned c = *p++, k, sz;
        if (c < 0x80) {
            k = (c & 63) + 1;
            sz = c < 0x40 ? 0 : 1;
            if ((c < 0x40 && key) || k > left || (unsigned)(e - p) < sz)
                return ZMV_EBAD;
        } else {
            k = (c & 31) + 1;
            sz = per[(c >> 5) - 4] * k;
            if (k > left || (unsigned)(e - p) < sz)
                return ZMV_EBAD;
        }
        left -= k;
        unsigned fill = c >= 0x40 && c < 0x80 ? *p++ : 0;
        while (k--) {
            if (c >= 0x40) {
                unsigned char *r = o;
                if (c < 0x80 || c >= 0xE0) {
                    unsigned v = c < 0x80 ? fill : *p++;
                    for (int y = 0; y < 4; y++, r += stride)
                        r[0] = r[1] = r[2] = r[3] = (unsigned char)v;
                } else if (c < 0xA0) {
                    unsigned m = be16(p);
                    for (int y = 0; y < 4; y++, r += stride)
                        row4(r, m >> (12 - 4 * y), p[2], p[3], p[2], p[3]);
                    p += 4;
                } else if (c < 0xC0) {
                    unsigned m = be16(p);
                    for (int y = 0; y < 4; y++, r += stride) {
                        const unsigned char *q = p + 2 + (y >> 1) * 4;
                        row4(r, m >> (12 - 4 * y), q[0], q[1], q[2], q[3]);
                    }
                    p += 10;
                } else {
                    for (int y = 0; y < 4; y++, r += stride, p += 4) {
                        r[0] = p[0]; r[1] = p[1]; r[2] = p[2]; r[3] = p[3];
                    }
                }
            }
            o += 4;
            if (++bx == bw) {
                bx = 0;
                o += 3 * stride;
            }
        }
    }
    return p == e ? 0 : ZMV_EBAD;
}
#ifndef ZMV_ASM
int zmv_frame(unsigned char *dst, unsigned bw, unsigned bh, const unsigned char *codes, unsigned n, int key)
{
    return zmv_frame_c(dst, bw, bh, codes, n, key);
}
#endif

unsigned zmv_crc(unsigned c, const unsigned char *p, unsigned n)
{
    c = ~c;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++)
            c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return ~c;
}
