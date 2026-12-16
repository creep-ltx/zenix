/* SPDX-License-Identifier: GPL-2.0-only */
/* ZMV, Zenix's video format (DESIGN D78, docs/d78-media.md 4): the header, the keyframe index, the packets, the 4 x 4
 * block codes of an 8-bit picture and the sound (PCM8 or IMA ADPCM). No system calls and no libz: the player
 * (display/zplayer/) and the PC's test (tools/zmv-host-test.sh, with AddressSanitizer) build the same file. Every
 * number is read from untrusted bytes: each call checks before it reads or writes. */
#ifndef ZMV_H
#define ZMV_H

#define ZMV_MAGIC   0x5A4D5631u         /* "ZMV1" */
#define ZMV_HDR     64                  /* the header's bytes */
#define ZMV_PKTMAX  (1u << 20)          /* a packet's data at most */
#define ZMV_IDXMAX  65536               /* index entries at most */
#define ZMV_FRMAX   (1u << 24)          /* frames at most */
#define ZMV_TAG(a, b, c, d) ((unsigned)(a) << 24 | (unsigned)(b) << 16 | (unsigned)(c) << 8 | (unsigned)(d))
#define ZMV_PAL     ZMV_TAG('P', 'A', 'L', ' ')
#define ZMV_AUD     ZMV_TAG('A', 'U', 'D', ' ')
#define ZMV_VID     ZMV_TAG('V', 'I', 'D', ' ')
#define ZMV_END     ZMV_TAG('E', 'N', 'D', ' ')
enum { ZMVA_NONE, ZMVA_PCM8, ZMVA_ADPCM };
#define ZMV_EBAD    (-22)               /* -EINVAL: not a ZMV file, or damaged */

struct zmv_hdr {
    unsigned w, h;                      /* the picture shown */
    unsigned bw, bh;                    /* blocks across and down (the decoded frame: bw * 4 bytes a row, bh * 4 rows) */
    unsigned fnum, fden;                /* frames a second = fnum / fden */
    unsigned frames;
    unsigned rate;                      /* sound frames a second (0: none) */
    unsigned chans, codec;              /* 1-2, ZMVA_* */
    unsigned keyint, nidx, idxoff, dataoff, fsize, pktmax, bps;
};
struct zmv_idx { unsigned frame, off; };

/* the header from its 64 bytes -> 0, ZMV_EBAD (why says it) */
int zmv_header(struct zmv_hdr *h, const unsigned char *p, unsigned n, const char **why);
/* the index's entries (h->nidx x 8 bytes at p) into x -> 0, ZMV_EBAD: frames ascending and below h->frames, offsets
 * ascending, at or after the first packet and inside the file when its size is known */
int zmv_index(const struct zmv_hdr *h, const unsigned char *p, struct zmv_idx *x);
/* a packet's head (8 bytes): its tag and length -> the bytes it takes with its pad, ZMV_EBAD (longer than pktmax) */
int zmv_packet(const struct zmv_hdr *h, const unsigned char *p, unsigned *tag, unsigned *len);
/* a PAL packet into pal (256 longs 0x00RRGGBB; reset: the rest black first) -> 0, ZMV_EBAD */
int zmv_palette(unsigned *pal, const unsigned char *d, unsigned n, int reset);
/* an AUD packet's first sample frame and frames -> 0, ZMV_EBAD (its length does not fit them) */
int zmv_audio_info(const struct zmv_hdr *h, const unsigned char *d, unsigned n, unsigned *first, unsigned *frames);
/* its samples as 8-bit signed (channels interleaved) into out (room for frames x chans) -> the frames, ZMV_EBAD */
int zmv_audio(const struct zmv_hdr *h, const unsigned char *d, unsigned n, signed char *out, unsigned room);
/* a VID packet's frame number and flags (bit 0 a keyframe) -> the codes' offset in d (8), ZMV_EBAD */
int zmv_video_info(const unsigned char *d, unsigned n, unsigned *frame, unsigned *flags);
/* a frame's block codes (4.4) drawn into dst (bw * 4 bytes a row, bh * 4 rows) over the last frame -> 0, ZMV_EBAD
 * (the blocks drawn before the fault stay) */
int zmv_frame(unsigned char *dst, unsigned bw, unsigned bh, const unsigned char *codes, unsigned n, int key);
int zmv_frame_c(unsigned char *dst, unsigned bw, unsigned bh, const unsigned char *codes, unsigned n, int key);
/* (the player's 68k build has zmv_frame in user/zmv68k.S; the C is the reference and the PC's) */
/* (zmv68k.S) the ADPCM samples' loop: ns samples from codes into out; st: pred, idx of each channel, kept */
void zmv_adpcm68k(const unsigned char *codes, signed char *out, unsigned ns, int chans, int *st);
extern const short zmv_step[89];        /* IMA's step table */
/* CRC-32 (IEEE), as the converter's frame sums: crc of n bytes continuing from c (start with 0) */
unsigned zmv_crc(unsigned c, const unsigned char *p, unsigned n);
#endif
