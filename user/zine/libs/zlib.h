/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's own Amiga libraries (DESIGN D57, docs/d57-zine-guest.md 14.4): freestanding C, calling only exec
 * and dos through their bases (zl_call: registers d0-d7/a0-a5 from an array), with the NDK 3.2's offsets. */
#pragma once
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;
typedef short s16;
typedef signed char s8;
extern u8 *zl_sys, *zl_dos, *zl_base;
u32 zl_call(void *base, s32 lvo, u32 *r);
#define D(n) (n)
#define A(n) (8 + (n))
#define MEMF_PUBLIC 1u
#define MEMF_CLEAR 0x10000u
static inline u32 AllocVec(u32 n, u32 f) { u32 r[14] = { [D(0)] = n, [D(1)] = f }; return zl_call(zl_sys, -684, r); }
static inline void FreeVec(void *p) { u32 r[14] = { [A(1)] = (u32)p }; zl_call(zl_sys, -690, r); }
static inline u32 Open(const char *n, s32 m) { u32 r[14] = { [D(1)] = (u32)n, [D(2)] = (u32)m }; return zl_call(zl_dos, -30, r); }
static inline void Close(u32 fh) { u32 r[14] = { [D(1)] = fh }; zl_call(zl_dos, -36, r); }
static inline s32 Read(u32 fh, void *b, s32 n) { u32 r[14] = { [D(1)] = fh, [D(2)] = (u32)b, [D(3)] = (u32)n }; return (s32)zl_call(zl_dos, -42, r); }
static inline s32 Write(u32 fh, const void *b, s32 n) { u32 r[14] = { [D(1)] = fh, [D(2)] = (u32)b, [D(3)] = (u32)n }; return (s32)zl_call(zl_dos, -48, r); }
static inline u32 DeleteFile(const char *n) { u32 r[14] = { [D(1)] = (u32)n }; return zl_call(zl_dos, -72, r); }
static inline s32 Seek(u32 fh, s32 p, s32 m) { u32 r[14] = { [D(1)] = fh, [D(2)] = (u32)p, [D(3)] = (u32)m }; return (s32)zl_call(zl_dos, -66, r); }
static inline u32 IoErr(void) { u32 r[14] = { 0 }; return zl_call(zl_dos, -132, r); }
static inline void SetIoErr(u32 e) { u32 r[14] = { [D(1)] = e }; zl_call(zl_dos, -462, r); }
#define MODE_OLDFILE 1005
#define MODE_NEWFILE 1006
#define OFFSET_BEGINNING (-1)
#define OFFSET_END 1
/* the runtime's own tags between its libraries (23.11), in no NDK: IconControlA's (a long: in, the largest side wanted; out, 0
 * or a block for FreeVec: width, height, then the icon's colour picture, 0xAARRGGBB premultiplied), and OpenWindowTagList's
 * (longs: x, y, then such a block: drawn over the window where the desktop's display can, true colour) */
#define ICON_PICTURE 0x80009F00u
#define WA_ZPICTURE 0x80005A00u
#define P8(p, o)  (*(u8 *)((u8 *)(p) + (o)))
#define P16(p, o) (*(u16 *)((u8 *)(p) + (o)))
#define P32(p, o) (*(u32 *)((u8 *)(p) + (o)))
static inline u32 zl_strlen(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
static inline void zl_copy(void *d, const void *s, u32 n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; }
