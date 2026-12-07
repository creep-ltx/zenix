/* SPDX-License-Identifier: GPL-2.0-only */
/* iffparse.library's start and vectors (DESIGN D57, docs/d57-zine-guest.md 16.5; iffparse_lib.fd's order) */
#include "zlib.i"
    LIBRARY iffparse.library, 40, 1, "iffparse 40.1 (7.12.2026) Zenix guest"
    VEC if_AllocIFF                 /* -30 */
    VEC if_OpenIFF                  /* -36 */
    VEC if_ParseIFF                 /* -42 */
    VEC if_CloseIFF                 /* -48 */
    VEC if_FreeIFF                  /* -54 */
    VEC if_ReadChunkBytes           /* -60 */
    VEC if_WriteChunkBytes          /* -66 */
    VEC if_ReadChunkRecords         /* -72 */
    VEC if_WriteChunkRecords        /* -78 */
    VEC if_PushChunk                /* -84 */
    VEC if_PopChunk                 /* -90 */
    VEC if_Zero                     /* -96 reserved */
    VEC 0                           /* -102 EntryHandler: not yet (the stop line names it) */
    VEC 0                           /* -108 ExitHandler */
    VEC if_PropChunk                /* -114 */
    VEC if_PropChunks               /* -120 */
    VEC if_StopChunk                /* -126 */
    VEC if_StopChunks               /* -132 */
    VEC 0                           /* -138 CollectionChunk */
    VEC 0                           /* -144 CollectionChunks */
    VEC if_StopOnExit               /* -150 */
    VEC if_FindProp                 /* -156 */
    VEC 0                           /* -162 FindCollection */
    VEC 0                           /* -168 FindPropContext */
    VEC if_CurrentChunk             /* -174 */
    VEC if_ParentChunk              /* -180 */
    VEC 0                           /* -186 AllocLocalItem */
    VEC 0                           /* -192 LocalItemData */
    VEC 0                           /* -198 SetLocalItemPurge */
    VEC 0                           /* -204 FreeLocalItem */
    VEC 0                           /* -210 FindLocalItem */
    VEC 0                           /* -216 StoreLocalItem */
    VEC 0                           /* -222 StoreItemInContext */
    VEC if_InitIFF                  /* -228 */
    VEC if_InitIFFasDOS             /* -234 */
    VEC if_InitIFFasClip            /* -240 */
    VEC if_Zero                     /* -246 OpenClipboard: no clipboard yet (0) */
    VEC if_Zero                     /* -252 CloseClipboard */
    VEC if_GoodID                   /* -258 */
    VEC if_GoodType                 /* -264 */
    VEC if_IDtoStr                  /* -270 */
    ENDLIB
    CF  if_AllocIFF, c_AllocIFF, 0
    CF  if_OpenIFF, c_OpenIFF, 2, %a0, %d0
    CF  if_ParseIFF, c_ParseIFF, 2, %a0, %d0
    CF  if_CloseIFF, c_CloseIFF, 1, %a0
    CF  if_FreeIFF, c_FreeIFF, 1, %a0
    CF  if_ReadChunkBytes, c_ReadChunkBytes, 3, %a0, %a1, %d0
    CF  if_WriteChunkBytes, c_WriteChunkBytes, 3, %a0, %a1, %d0
    CF  if_ReadChunkRecords, c_ReadChunkRecords, 4, %a0, %a1, %d0, %d1
    CF  if_WriteChunkRecords, c_WriteChunkRecords, 4, %a0, %a1, %d0, %d1
    CF  if_PushChunk, c_PushChunk, 4, %a0, %d0, %d1, %d2
    CF  if_PopChunk, c_PopChunk, 1, %a0
    CF  if_PropChunk, c_PropChunk, 3, %a0, %d0, %d1
    CF  if_PropChunks, c_PropChunks, 3, %a0, %a1, %d0
    CF  if_StopChunk, c_StopChunk, 3, %a0, %d0, %d1
    CF  if_StopChunks, c_StopChunks, 3, %a0, %a1, %d0
    CF  if_StopOnExit, c_StopOnExit, 3, %a0, %d0, %d1
    CF  if_FindProp, c_FindProp, 3, %a0, %d0, %d1
    CF  if_CurrentChunk, c_CurrentChunk, 1, %a0
    CF  if_ParentChunk, c_ParentChunk, 1, %a0
    CF  if_InitIFF, c_InitIFF, 3, %a0, %d0, %a1
    CF  if_InitIFFasDOS, c_InitIFFasDOS, 1, %a0
    CF  if_InitIFFasClip, c_InitIFFasClip, 1, %a0
    CF  if_Zero, c_IffZero, 0
    CF  if_GoodID, c_GoodID, 1, %d0
    CF  if_GoodType, c_GoodType, 1, %d0
    CF  if_IDtoStr, c_IDtoStr, 2, %d0, %a0
/* u32 zb_hookcall(hook, object, message): a stream hook (h_Entry at 8) with a0 the hook, a2 the IFFHandle, a1 the
 * IFFStreamCmd */
    .globl  zb_hookcall
zb_hookcall:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  48(%sp),%a0
    move.l  52(%sp),%a2
    move.l  56(%sp),%a1
    move.l  8(%a0),%a3
    jsr     (%a3)
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
