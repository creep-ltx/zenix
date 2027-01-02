/* SPDX-License-Identifier: GPL-2.0-only */
/* The whole-machine mode's layers.library with the rest of graphics' drawing (docs/d29-zine.md 16.25): its start, layers'
 * vectors in layers_lib.fd's order (0: a call no program has asked for) and graphics' and Intuition's calls (TG: the offset, the C
 * function, its registers), which tl_setup puts into their slots when the library is loaded. */
#include "zlib.i"
    LIBRARY layers.library, 40, 2, "layers 40.2 (30.12.2026) Zenix", tl_setup
    VEC tl_InitLayers               /* -30 */
    VEC tl_CreateUpfront            /* -36 */
    VEC tl_CreateBehind             /* -42 */
    VEC 0                           /* UpfrontLayer */
    VEC 0                           /* BehindLayer */
    VEC 0                           /* MoveLayer */
    VEC 0                           /* SizeLayer */
    VEC tl_ScrollLayer              /* -72 */
    VEC tl_true                     /* -78 BeginUpdate */
    VEC tl_nop                      /* -84 EndUpdate */
    VEC tl_DeleteLayer              /* -90 */
    VEC tl_nop                      /* -96 LockLayer */
    VEC tl_nop                      /* -102 UnlockLayer */
    VEC tl_nop                      /* -108 LockLayers */
    VEC tl_nop                      /* -114 UnlockLayers */
    VEC tl_nop                      /* -120 LockLayerInfo */
    VEC 0                           /* SwapBitsRastPortClipRect */
    VEC tl_WhichLayer               /* -132 */
    VEC tl_nop                      /* -138 UnlockLayerInfo */
    VEC tl_NewLayerInfo             /* -144 */
    VEC tl_DisposeLayerInfo         /* -150 */
    VEC tl_true                     /* -156 FattenLayerInfo */
    VEC tl_nop                      /* -162 ThinLayerInfo */
    VEC 0                           /* MoveLayerInFrontOf */
    VEC tl_InstallClipRegion        /* -174 */
    VEC 0                           /* MoveSizeLayer */
    VEC tl_UpfrontHook              /* -186 */
    VEC tl_BehindHook               /* -192 */
    VEC tl_InstallLayerHook         /* -198 */
    VEC 0                           /* InstallLayerInfoHook */
    VEC 0                           /* SortLayerCR */
    VEC tl_DoHookClipRects          /* -216 */
    ENDLIB
tl_nop:
    rts
tl_true:
    moveq   #1,%d0
    rts
    CF  tl_InitLayers, l_InitLayers, 1, %a0
    CF  tl_CreateUpfront, l_CreateUpfront, 8, %a0, %a1, %d0, %d1, %d2, %d3, %d4, %a2
    CF  tl_CreateBehind, l_CreateBehind, 8, %a0, %a1, %d0, %d1, %d2, %d3, %d4, %a2
    CF  tl_ScrollLayer, l_ScrollLayer, 3, %a1, %d0, %d1
    CF  tl_DeleteLayer, l_DeleteLayer, 1, %a1
    CF  tl_WhichLayer, l_WhichLayer, 3, %a0, %d0, %d1
    CF  tl_NewLayerInfo, l_NewLayerInfo, 0
    CF  tl_DisposeLayerInfo, l_DisposeLayerInfo, 1, %a0
    CF  tl_InstallClipRegion, l_InstallClipRegion, 2, %a0, %a1
    CF  tl_UpfrontHook, l_UpfrontHook, 9, %a0, %a1, %d0, %d1, %d2, %d3, %d4, %a3, %a2
    CF  tl_BehindHook, l_BehindHook, 9, %a0, %a1, %d0, %d1, %d2, %d3, %d4, %a3, %a2
    CF  tl_InstallLayerHook, l_InstallLayerHook, 2, %a0, %a1
    CF  tl_DoHookClipRects, l_DoHookClipRects, 3, %a0, %a1, %a2

/* graphics' calls: tl_table's entries (the offset, 0, the stub), its end 0 */
.macro TGE lvo, stub
    .section .rodata.tltable,"a"
    .long   -\lvo, \stub
    .text
.endm
.macro TG lvo, fn, n, r1=%d0, r2=%d0, r3=%d0, r4=%d0, r5=%d0, r6=%d0, r7=%d0, r8=%d0, r9=%d0, r10=%d0, r11=%d0
    CF  tg_\lvo, \fn, \n, \r1, \r2, \r3, \r4, \r5, \r6, \r7, \r8, \r9, \r10, \r11
    TGE \lvo, tg_\lvo
.endm
.macro TGK lvo, keep, fn, n, r:vararg     /* with registers kept (CFK) */
    CFK tg_\lvo, \keep, \fn, \n, \r
    TGE \lvo, tg_\lvo
.endm
    .section .rodata.tltable,"a"
    .balign 4
    .globl  tl_table
tl_table:
    .text
    TG  30, t_BltBitMap, 11, %a0, %d0, %d1, %a1, %d2, %d3, %d4, %d5, %d6, %d7, %a2
    TG  36, g_BltTemplate, 8, %a0, %d0, %d1, %a1, %d2, %d3, %d4, %d5
    TGK 42, %a1, g_ClearEOL, 1, %a1
    TGK 48, %a1, g_ClearScreen, 1, %a1
    TG  60, g_Text, 3, %a1, %a0, %d0
    TG  84, g_AskSoftStyle, 1, %a1
    TG  90, g_SetSoftStyle, 3, %a1, %d0, %d1
    TG  96, c_AddBob, 2, %a0, %a1               /* the GELs (zgels.c, as window mode's) */
    TG  102, c_AddVSprite, 2, %a0, %a1
    TG  108, c_DoCollision, 1, %a1
    TG  114, c_DrawGList, 2, %a1, %a0
    TG  120, c_InitGels, 3, %a0, %a1, %a2
    TG  126, c_InitMasks, 1, %a0
    TG  132, c_RemIBob, 3, %a0, %a1, %a2
    TG  138, c_RemVSprite, 1, %a0
    TG  144, c_SetCollision, 3, %d0, %a0, %a1
    TG  150, c_SortGList, 1, %a1
    TG  156, c_AddAnimOb, 3, %a0, %a1, %a2
    TG  162, c_Animate, 2, %a0, %a1
    TG  168, c_GetGBuffers, 3, %a0, %a1, %d0
    TG  174, c_InitGMasks, 1, %a0
    TG  180, g_DrawEllipse, 5, %a1, %d0, %d1, %d2, %d3
    TG  186, g_AreaEllipse, 5, %a1, %d0, %d1, %d2, %d3
    TGK 234, %d0/%a0, g_SetRast, 2, %a1, %d0
    TGK 246, %a1, g_Draw, 3, %a1, %d0, %d1
    TG  252, g_AreaMove, 3, %a1, %d0, %d1
    TG  258, g_AreaDraw, 3, %a1, %d0, %d1
    TG  264, g_AreaEnd, 1, %a1
    TG  282, g_InitArea, 3, %a0, %a1, %d0
    TGK 306, %a1, g_RectFill, 5, %a1, %d0, %d1, %d2, %d3
    TG  312, g_BltPattern, 7, %a1, %a0, %d0, %d1, %d2, %d3, %d4
    TG  318, c_ReadPixel, 3, %a1, %d0, %d1
    TGK 324, %a1, g_WritePixel, 3, %a1, %d0, %d1
    TG  330, g_Flood, 4, %a1, %d2, %d0, %d1
    TG  336, g_PolyDraw, 3, %a1, %d0, %a0
    TG  396, g_ScrollRaster, 7, %a1, %d0, %d1, %d2, %d3, %d4, %d5
    TGE 432, tl_nop                     /* LockLayerRom, UnlockLayerRom, AttemptLockLayerRom */
    TGE 438, tl_nop
    TGE 654, tl_true
    TG  468, g_InitTmpRas, 3, %a0, %a1, %d0
    TG  480, t_AddFont, 1, %a1
    TG  486, t_RemFont, 1, %a1
    TG  504, g_AndRectRegion, 2, %a0, %a1
    TG  510, g_OrRectRegion, 2, %a0, %a1
    TG  516, g_NewRegion, 0
    TG  522, g_ClearRectRegion, 2, %a0, %a1
    TG  528, g_ClearRegion, 1, %a0
    TG  534, g_DisposeRegion, 1, %a0
    TG  552, g_ClipBlit, 9, %a0, %d0, %d1, %a1, %d2, %d3, %d4, %d5, %d6
    TG  558, g_XorRectRegion, 2, %a0, %a1
    TG  600, c_FreeGBuffers, 3, %a0, %a1, %d0
    TG  606, g_BltBitMapRastPort, 9, %a0, %d0, %d1, %a1, %d2, %d3, %d4, %d5, %d6
    TG  612, g_OrRegionRegion, 2, %a0, %a1
    TG  618, g_XorRegionRegion, 2, %a0, %a1
    TG  624, g_AndRegionRegion, 2, %a0, %a1
    TG  636, g_BltMaskBitMapRastPort, 10, %a0, %d0, %d1, %a1, %d2, %d3, %d4, %d5, %d6, %a2
    TG  678, g_BitMapScale, 1, %a0
    TG  684, g_ScalerDiv, 3, %d0, %d1, %d2
    TG  690, g_TextExtent, 4, %a1, %a0, %d0, %a2
    TG  696, g_TextFit, 8, %a1, %a0, %d0, %a2, %a3, %d1, %d2, %d3
    TG  762, g_FontExtent, 2, %a0, %a1
    TG  768, g_ReadPixelLine8, 5, %a0, %d0, %d1, %d2, %a2
    TG  774, g_WritePixelLine8, 5, %a0, %d0, %d1, %d2, %a2
    TG  780, g_ReadPixelArray8, 6, %a0, %d0, %d1, %d2, %d3, %a2
    TG  786, g_WritePixelArray8, 6, %a0, %d0, %d1, %d2, %d3, %a2
    TG  804, g_WeighTAMatch, 2, %a0, %a1
    TG  810, g_EraseRect, 5, %a1, %d0, %d1, %d2, %d3
    TG  858, g_GetAPen, 1, %a0
    TG  864, g_GetBPen, 1, %a0
    TG  870, g_GetDrMd, 1, %a0
    TG  876, g_GetOutlinePen, 1, %a0
    TG  894, g_SetABPenDrMd, 4, %a1, %d0, %d1, %d2
    TG  978, g_SetOutlinePen, 2, %a0, %d0
    TG  984, g_SetWriteMask, 2, %a0, %d0
    TG  990, g_SetMaxPen, 2, %a0, %d0
    TG  1002, g_ScrollRaster, 7, %a1, %d0, %d1, %d2, %d3, %d4, %d5
    TG  1038, g_SetRPAttrsA, 2, %a0, %a1
    TG  1044, g_GetRPAttrsA, 2, %a0, %a1
    TG  1056, g_WriteChunkyPixels, 7, %a0, %d0, %d1, %d2, %d3, %a2, %d4
    .section .rodata.tltable,"a"
    .long   0, 0
/* Intuition's calls the blob has not */
    .globl  tl_itable
tl_itable:
    .text
    CF  ti_108, c_DrawBorder, 4, %a0, %a1, %d0, %d1
    TGE 108, ti_108
    CF  ti_114, g_DrawImage, 4, %a0, %a1, %d0, %d1
    TGE 114, ti_114
    CF  ti_216, g_PrintIText, 4, %a0, %a1, %d0, %d1
    TGE 216, ti_216
    CF  ti_168, t_MoveWindow, 3, %a0, %d0, %d1  /* a window here is its place and its messages: nothing to redraw */
    TGE 168, ti_168
    CF  ti_276, t_SetWindowTitles, 3, %a0, %a1, %a2
    TGE 276, ti_276
    CFK ti_234, %d0-%d1/%a0-%a1, t_ReportMouse, 2, %d0, %a0
    TGE 234, ti_234
    TGE 306, tl_nop                     /* WindowToBack, WindowToFront, RefreshWindowFrame */
    TGE 312, tl_nop
    TGE 318, tl_true                    /* WindowLimits */
    TGE 456, tl_nop
    .section .rodata.tltable,"a"
    .long   0, 0
    .text
#include "../zhook.i"
