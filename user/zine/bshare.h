/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* The parts of ZINE's small AmigaOS built twice (DESIGN D57, docs/d57-zine-guest.md 12.2): into the take-over blob
 * (supervisor mode, the machine taken over) and into the guest runtime /lib/zine/guest (an ordinary user process).
 * Plain C over exec's own structures, no hardware and no session: bcore.c (lists, RawDoFmt), bmem.c (MemHeaders,
 * pools), bdraw.c (RastPort drawing by the CPU, topaz 8). Types are zcore.h's, so the guest's files may include libz
 * (whose u32 is another type of the same size) beside this header. Each build provides the few calls listed at the
 * end. Written from the public interface documents only (the RKRM, the NDK 3.2's names and numbers). */
#include "zcore.h"
#include "amigaofs.h"

/* exec's structures (exec/nodes.h, lists.h, memory.h, libraries.h, interrupts.h) as the Amiga's compilers lay them out */
struct znode { struct znode *succ, *pred; zu8 type; int8_t pri; char *name; };
struct zlist { struct znode *head, *tail, *tailpred; zu8 type, pad; };
struct zchunk { struct zchunk *next; zu32 bytes; };
struct zmh { struct znode node; zu16 attrs; struct zchunk *first; zu32 lower, upper, free; };
struct zlib { struct znode node; zu8 flags, pad; zu16 negsize, possize, version, revision; char *idstring; zu32 sum;
              zu16 opencnt; };
struct zint { struct znode node; zu32 data, code; };

/* exec/memory.h */
#define MEMF_PUBLIC   (1u << 0)
#define MEMF_CHIP     (1u << 1)
#define MEMF_FAST     (1u << 2)
#define MEMF_LOCAL    (1u << 8)
#define MEMF_24BITDMA (1u << 9)
#define ZM_SHOWN (-127)                 /* a MemHeader's priority: it only tells the machine's memory (guest mode, 23.46) */
#define MEMF_KICK     (1u << 10)
#define MEMF_CLEAR    (1u << 16)
#define MEMF_LARGEST  (1u << 17)
#define MEMF_REVERSE  (1u << 18)
#define MEMF_TOTAL    (1u << 19)
#define MEMF_REQ      (MEMF_PUBLIC | MEMF_CHIP | MEMF_FAST | MEMF_LOCAL | MEMF_24BITDMA | MEMF_KICK)
#define AT_DeadEnd    0x80000000u
#define AN_FreeTwice  0x01000009u
#define AN_BadFreeAddr 0x0100000Fu
/* exec/nodes.h */
#define NT_TASK      1
#define NT_INTERRUPT 2
#define NT_DEVICE    3
#define NT_MSGPORT   4
#define NT_MESSAGE   5
#define NT_FREEMSG   6
#define NT_REPLYMSG  7
#define NT_RESOURCE  8
#define NT_LIBRARY   9
#define NT_MEMORY    10
#define NT_FONT      12
#define NT_PROCESS   13

/* a process's pr_SegList: a BPTR to an array, its size, two for resident code (none here), then the program's segment
 * list (AmigaDOS Manual, 3rd edition); it lies right behind the Process, PROC_SEGS bytes (23.50) */
#define PROC_SEGS 20
static inline void z_segarray(void *pr, zu32 seg)
{
    zu32 *a = (zu32 *)((zu8 *)pr + ZO_Process_SIZEOF);
    a[0] = 2, a[1] = a[2] = 0, a[3] = seg, a[4] = 0;
    *(zu32 *)((zu8 *)pr + ZO_Process_pr_SegList) = (zu32)a >> 2;
}

/* bcore.c: exec's lists, RawDoFmt */
void zl_new(struct zlist *l, zu8 type);
void c_AddHead(struct zlist *l, struct znode *n);
void c_AddTail(struct zlist *l, struct znode *n);
void c_Insert(struct zlist *l, struct znode *n, struct znode *after);
void c_Remove(struct znode *n);
zu32 c_RemHead(struct zlist *l);
zu32 c_RemTail(struct zlist *l);
void c_Enqueue(struct zlist *l, struct znode *n);
zu32 c_FindName(struct zlist *l, const char *name);
zu32 c_RawDoFmt(const char *f, const zu8 *data, zu32 proc, zu32 a3);
/* RawDoFmt's formatting alone: each character to put(u, c); the data after the last argument used */
typedef void (*zput)(void *u, zu32 c);
const zu8 *zl_fmt(const char *f, const zu8 *d, zput put, void *u);

/* bmem.c: exec's memory over the MemHeaders on zm_list (the build sets it: ExecBase's MemList) */
extern struct zlist *zm_list;
zu32 zm_alloc(zu32 size, zu32 attrs);           /* first fit in the headers whose attributes match; 0 if none */
int zm_free(zu32 p, zu32 size);                 /* 0, or -1: in no header (the caller says so); AN_FreeTwice alerts */
int zm_free_in(struct zmh *h, zu32 p, zu32 size);      /* ... in the header that holds p (0: none) */
struct zmh *zm_header_of(zu32 p, zu32 n);
zu32 c_Allocate(struct zmh *h, zu32 size);
void c_Deallocate(struct zmh *h, zu32 p, zu32 size);
zu32 c_TypeOfMem(zu32 a);
zu32 c_AllocVec(zu32 size, zu32 attrs);
void c_FreeVec(zu32 p);
void c_CopyMem(zu32 s, zu32 d, zu32 n);
zu32 c_CreatePool(zu32 req, zu32 puddle, zu32 thresh);
zu32 c_AllocPooled(zu32 pool, zu32 size);
void c_FreePooled(zu32 pool, zu32 mem, zu32 size);
void c_DeletePool(zu32 pool);

/* bdraw.c: graphics' drawing by the CPU into a RastPort's BitMap (the RastPort's Mask, FgPen, BgPen, DrawMode),
 * clipped to the BitMap */
extern zu8 *zd_topaz;                           /* topaz 8, the TextFont zd_topaz_make built */
#define ZD_TOPAZ_BYTES (ZO_TextFont_SIZEOF + 225 * 4 + 8 * 192)
zu8 *zd_topaz_make(zu8 *mem);                   /* topaz 8 into ZD_TOPAZ_BYTES at mem (Zenix's console glyphs, zfont.h) */
zu32 c_TextLength(zu8 *rp, const char *s, zu16 n);
void c_Move(zu8 *rp, zu16 x, zu16 y);
void c_SetAPen(zu8 *rp, zu8 p);
void c_SetBPen(zu8 *rp, zu8 p);
void c_SetDrMd(zu8 *rp, zu8 m);
zu32 c_Text(zu8 *rp, const zu8 *s, zu16 n);
void c_RectFill(zu8 *rp, int16_t x0, int16_t y0, int16_t x1, int16_t y1);
void c_RectFillPat(zu8 *rp, int32_t x0, int32_t y0, int32_t x1, int32_t y1);   /* (guest only: through the area pattern, D57 18) */
void c_SetRast(zu8 *rp, zu8 pen);
void c_SetFont(zu8 *rp, zu8 *tf);
void c_AskFont(zu8 *rp, zu8 *ta);
void c_CloseFont(zu8 *tf);
void c_Draw(zu8 *rp, int16_t x, int16_t y);
void c_PolyDraw(zu8 *rp, int16_t n, const int16_t *xy);
int32_t c_WritePixel(zu8 *rp, int16_t x, int16_t y);
int32_t c_ReadPixel(zu8 *rp, int16_t x, int16_t y);
void zd_line(zu8 *rp, int32_t x0, int32_t y0, int32_t x1, int32_t y1, zu8 pen, zu8 mode);
void c_DrawBorder(zu8 *rp, const zu8 *b, int16_t left, int16_t top);
void zd_dot(zu8 *bm, int32_t x, int32_t y, zu8 pen, zu8 mode, zu8 mask);
#ifndef ZINE_BLOB
/* D57 14.3, the guest build only: the drawing primitives move every coordinate by (dx, dy), the RastPort's layer's
 * place in the canvas, and clip to the rectangle x0..x1, y0..y1 (inclusive, the canvas's) besides the BitMap;
 * zd_enter(rp) sets both from the RastPort's layer unless a caller fixed them (a clip region's rectangles one by one,
 * glayer.c). The take-over build has neither: its code is today's. */
struct zdclip { int16_t dx, dy, x0, y0, x1, y1; zu8 fixed; };
extern struct zdclip zd_clip;
void zd_enter(zu8 *rp);
#include "zcx.h"
#endif
/* a BitMap's width, and whether it is a graphics card's (D137: its format + 1), which the guest build alone has (not
 * whole-machine mode's blob and tlayers.library): CX hands the drawing over then */
#if defined ZINE_BLOB || defined ZINE_NOCX
#define zbm_cx(bm) 0
#define CX(bm, ...)
#else
static inline int zbm_cx(const zu8 *bm) { return gx_cx ? cx_fmt(bm) : 0; }
#define CX(bm, ...) do { if (zbm_cx(bm)) { gx_cx->__VA_ARGS__; return; } } while (0)
#endif
/* an interleaved BitMap (BMF_INTERLEAVED, SA_Interleaved): a row of each plane in turn, BytesPerRow counting them all.
 * zbm_row: the bytes of one plane's row */
static inline int zbm_il(const zu8 *bm)
{
    zu32 bpr = *(const zu16 *)(bm + ZO_BitMap_BytesPerRow), d = bm[ZO_BitMap_Depth];
    zu32 apart = d > 1 ? *(const zu32 *)(bm + ZO_BitMap_Planes + 4) - *(const zu32 *)(bm + ZO_BitMap_Planes) : 0;
    return apart && apart < bpr && apart * d == bpr;
}
static inline zu32 zbm_row(const zu8 *bm)
{
    zu32 bpr = *(const zu16 *)(bm + ZO_BitMap_BytesPerRow);
    return zbm_il(bm) ? bpr / bm[ZO_BitMap_Depth] : bpr;
}
static inline zu32 zbm_width(const zu8 *bm)
{
    int f = zbm_cx(bm);
    return f ? (zu32)*(const zu16 *)(bm + ZO_BitMap_BytesPerRow) >> (f - 1) : zbm_row(bm) * 8;
}

/* butil.c: utility.library's C half; the Latin-1 letters as AmigaDOS compares them */
zu32 zu_up1(zu32 c);
zu32 zu_low1(zu32 c);
zu32 c_NextTagItem(zu32 **pp);
zu32 c_FindTagItem(zu32 tag, zu32 *list);
zu32 c_GetTagData(zu32 tag, zu32 def, zu32 *list);

/* bargs.c: ReadArgs, FreeArgs, Fault, PrintFault */
zu32 c_ReadArgs(const char *tmpl, zu32 *array, zu8 *rda);
void c_FreeArgs(zu8 *rda);
zu32 c_Fault(zu32 code, const char *hdr, char *buf, int32_t len);
zu32 c_PrintFault(zu32 code, const char *hdr);

/* what each build provides */
#ifndef ZINE_BLOB                       /* (the take-over build of bargs.c sets its session's fields at once) */
void zs_ioerr(zu32 e);                          /* IoErr set (bargs.c) */
const zu8 *zs_args(void);                       /* the running process's argument line (bargs.c) */
#endif

zu32 zb_putch(zu32 proc, zu32 *a3, zu32 c);     /* RawDoFmt's PutChProc called with d0 = c, a3 */
void c_Alert(zu32 code);
zu32 zx_AllocMem(zu32 size, zu32 attrs);
void zx_FreeMem(zu32 p, zu32 size);
void *zmemset(void *d, int c, zu32 n);
void *zmemcpy(void *d, const void *s, zu32 n);
