/* SPDX-License-Identifier: GPL-2.0-only */
/* cybergraphics.library's start and vectors (DESIGN D57, docs/d57-zine-guest.md 23.34; cybergraphics_lib.fd's order) */
#include "zlib.i"
    LIBRARY cybergraphics.library, 41, 1, "cybergraphics 41.1 (28.12.2026) Zenix guest"
    VEC cg_Zero                     /* -30 to -48 private */
    VEC cg_Zero
    VEC cg_Zero
    VEC cg_Zero
    VEC cg_Zero                     /* -54 IsCyberModeID: none is */
    VEC cg_None                     /* -60 BestCModeIDTagList: INVALID_ID */
    VEC cg_Zero                     /* -66 CModeRequestTagList: as cancelled */
    VEC cg_Zero                     /* -72 AllocCModeListTagList: no modes */
    VEC cg_Zero                     /* -78 FreeCModeList */
    VEC cg_Zero                     /* -84 private */
    VEC cg_ScalePixelArray          /* -90 */
    VEC cg_GetCyberMapAttr          /* -96 */
    VEC cg_None                     /* -102 GetCyberIDAttr: unknown */
    VEC cg_ReadRGBPixel             /* -108 */
    VEC cg_WriteRGBPixel            /* -114 */
    VEC cg_ReadPixelArray           /* -120 */
    VEC cg_WritePixelArray          /* -126 */
    VEC cg_MovePixelArray           /* -132 */
    VEC cg_Zero                     /* -138 private */
    VEC cg_InvertPixelArray         /* -144 */
    VEC cg_FillPixelArray           /* -150 */
    VEC cg_Zero                     /* -156 DoCDrawMethodTagList: no picture memory to hand out */
    VEC cg_Zero                     /* -162 CVideoCtrlTagList */
    VEC cg_Zero                     /* -168 LockBitMapTagList: none can be locked */
    VEC cg_Zero                     /* -174 UnLockBitMap */
    VEC cg_Zero                     /* -180 UnLockBitMapTagList */
    VEC cg_Zero                     /* -186 ExtractColor: not found */
    VEC cg_Zero                     /* -192 private */
    VEC cg_WriteLUTPixelArray       /* -198 */
    ENDLIB
    CF  cg_Zero, c_CgZero, 0
    CF  cg_None, c_CgNone, 0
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
