/* SPDX-License-Identifier: GPL-2.0-only */
/* cybergraphics.library's start and vectors (DESIGN D57, docs/d57-zine-guest.md 23.34; cybergraphics_lib.fd's order) */
#include "zlib.i"
    LIBRARY cybergraphics.library, 41, 2, "cybergraphics 41.2 (30.12.2026) Zenix guest"
    VEC cg_cx_setup                 /* -30 private: the runtime's half (D137) */
    VEC cg_Zero
    VEC cg_Zero
    VEC cg_Zero
    VEC cg_IsCyberModeID            /* -54 */
    VEC cg_BestCModeID              /* -60 */
    VEC cg_CModeRequest             /* -66 */
    VEC cg_AllocCModeList           /* -72 */
    VEC cg_FreeCModeList            /* -78 */
    VEC cg_Zero                     /* -84 private */
    VEC cg_ScalePixelArray          /* -90 */
    VEC cg_GetCyberMapAttr          /* -96 */
    VEC cg_GetCyberIDAttr           /* -102 */
    VEC cg_ReadRGBPixel             /* -108 */
    VEC cg_WriteRGBPixel            /* -114 */
    VEC cg_ReadPixelArray           /* -120 */
    VEC cg_WritePixelArray          /* -126 */
    VEC cg_MovePixelArray           /* -132 */
    VEC cg_Zero                     /* -138 private */
    VEC cg_InvertPixelArray         /* -144 */
    VEC cg_FillPixelArray           /* -150 */
    VEC cg_DoCDrawMethod            /* -156 */
    VEC cg_Zero                     /* -162 CVideoCtrlTagList */
    VEC cg_LockBitMap               /* -168 */
    VEC cg_UnLockBitMap             /* -174 */
    VEC cg_UnLockBitMapTags         /* -180 */
    VEC cg_ExtractColor             /* -186 */
    VEC cg_Zero                     /* -192 private */
    VEC cg_WriteLUTPixelArray       /* -198 */
    ENDLIB
    CF  cg_Zero, c_CgZero, 0
    CF  cg_cx_setup, c_cx_setup, 1, %a0
    CF  cg_IsCyberModeID, c_IsCyberModeID, 1, %d0
    CF  cg_BestCModeID, c_BestCModeID, 1, %a0
    CF  cg_CModeRequest, c_CModeRequest, 2, %a0, %a1
    CF  cg_AllocCModeList, c_AllocCModeList, 1, %a1
    CF  cg_FreeCModeList, c_FreeCModeList, 1, %a0
    CF  cg_GetCyberIDAttr, c_GetCyberIDAttr, 2, %d0, %d1
    CF  cg_DoCDrawMethod, c_DoCDrawMethod, 3, %a0, %a1, %a2
    CF  cg_LockBitMap, c_LockBitMap, 2, %a0, %a1
    CF  cg_UnLockBitMap, c_UnLockBitMap, 1, %a0
    CF  cg_UnLockBitMapTags, c_UnLockBitMapTags, 2, %a0, %a1
    CF  cg_ExtractColor, c_ExtractColor, 7, %a0, %a1, %d0, %d1, %d2, %d3, %d4
    CF  cg_ScalePixelArray, c_ScalePixelArray, 10, %a0, %d0, %d1, %d2, %a1, %d3, %d4, %d5, %d6, %d7
    CF  cg_GetCyberMapAttr, c_GetCyberMapAttr, 2, %a0, %d0
    CF  cg_ReadRGBPixel, c_ReadRGBPixel, 3, %a1, %d0, %d1
    CF  cg_WriteRGBPixel, c_WriteRGBPixel, 4, %a1, %d0, %d1, %d2
    CF  cg_ReadPixelArray, c_ReadPixelArray, 10, %a0, %d0, %d1, %d2, %a1, %d3, %d4, %d5, %d6, %d7
    CF  cg_WritePixelArray, c_WritePixelArray, 10, %a0, %d0, %d1, %d2, %a1, %d3, %d4, %d5, %d6, %d7
    CF  cg_MovePixelArray, c_MovePixelArray, 7, %d0, %d1, %a1, %d2, %d3, %d4, %d5
    CF  cg_InvertPixelArray, c_InvertPixelArray, 5, %a1, %d0, %d1, %d2, %d3
    CF  cg_FillPixelArray, c_FillPixelArray, 6, %a1, %d0, %d1, %d2, %d3, %d4
    CF  cg_WriteLUTPixelArray, c_WriteLUTPixelArray, 11, %a0, %d0, %d1, %d2, %a1, %a2, %d3, %d4, %d5, %d6, %d7
