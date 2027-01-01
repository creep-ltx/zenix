/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* Numbers of a disk format read and written at any address. be: the high byte first (Amiga formats, ISO 9660's second
 * copies), le: the low byte first (FAT, exFAT). On a 68020 and up a word is one load at any address, and turned round
 * by rol.w, swap, rol.w; byte by byte gcc makes 15 to 20 instructions of each, called from every loop over a table
 * (measured with ZenixFS: half the time of every lookup). Any other CPU (the tests on the PC) takes the bytes. */
#ifdef __mc68020__
typedef unsigned short __attribute__((may_alias, aligned(2))) by_u16;   /* (2: with 1 gcc reads single bytes) */
typedef unsigned int __attribute__((may_alias, aligned(2))) by_u32;
static inline __attribute__((always_inline, unused)) unsigned int by_turn16(unsigned int v)
{ __asm__("rol.w #8,%0" : "+d"(v) : : "cc"); return v; }
static inline __attribute__((always_inline, unused)) unsigned int by_turn32(unsigned int v)
{ __asm__("rol.w #8,%0\n\tswap %0\n\trol.w #8,%0" : "+d"(v) : : "cc"); return v; }
static inline __attribute__((always_inline, unused)) unsigned int be16(const void *p) { return *(const by_u16 *)p; }
static inline __attribute__((always_inline, unused)) unsigned int be32(const void *p) { return *(const by_u32 *)p; }
static inline __attribute__((always_inline, unused)) void be32_put(void *p, unsigned int v) { *(by_u32 *)p = v; }
static inline __attribute__((always_inline, unused)) unsigned int le16(const void *p) { return by_turn16(*(const by_u16 *)p); }
static inline __attribute__((always_inline, unused)) unsigned int le32(const void *p) { return by_turn32(*(const by_u32 *)p); }
static inline __attribute__((always_inline, unused)) void le16_put(void *p, unsigned int v) { *(by_u16 *)p = (unsigned short)by_turn16(v); }
static inline __attribute__((always_inline, unused)) void le32_put(void *p, unsigned int v) { *(by_u32 *)p = by_turn32(v); }
#else
#define BY(p, i) (((const unsigned char *)(p))[i])
static inline __attribute__((unused)) unsigned int be16(const void *p) { return (unsigned int)BY(p, 0) << 8 | BY(p, 1); }
static inline __attribute__((unused)) unsigned int be32(const void *p) { return be16(p) << 16 | (unsigned int)BY(p, 2) << 8 | BY(p, 3); }
static inline __attribute__((unused)) void be32_put(void *p, unsigned int v)
{ unsigned char *b = p; b[0] = (unsigned char)(v >> 24); b[1] = (unsigned char)(v >> 16); b[2] = (unsigned char)(v >> 8); b[3] = (unsigned char)v; }
static inline __attribute__((unused)) unsigned int le16(const void *p) { return BY(p, 0) | (unsigned int)BY(p, 1) << 8; }
static inline __attribute__((unused)) unsigned int le32(const void *p) { return le16(p) | (unsigned int)BY(p, 2) << 16 | (unsigned int)BY(p, 3) << 24; }
static inline __attribute__((unused)) void le16_put(void *p, unsigned int v)
{ unsigned char *b = p; b[0] = (unsigned char)v; b[1] = (unsigned char)(v >> 8); }
static inline __attribute__((unused)) void le32_put(void *p, unsigned int v)
{ le16_put(p, v); le16_put((unsigned char *)p + 2, v >> 16); }
#undef BY
#endif
