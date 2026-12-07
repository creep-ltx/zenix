/* SPDX-License-Identifier: GPL-2.0-only */
/* diskfont.library's start and vectors (DESIGN D57 15.5; diskfont_lib.fd's order: -30 .. -60): 0, not written yet */
#include "zlib.i"
    LIBRARY diskfont.library, 40, 1, "diskfont 40.1 (7.12.2026) Zenix guest"
    VEC df_OpenDiskFont             /* -30 */
    VEC df_AvailFonts               /* -36 */
    VEC 0                           /* -42 NewFontContents */
    VEC 0                           /* -48 DisposeFontContents */
    VEC 0                           /* -54 NewScaledDiskFont */
    VEC 0                           /* -60 GetDiskFontCtrl (V45) */
    VEC 0                           /* -66 SetDiskFontCtrlA (V45) */
    ENDLIB
    CF  df_OpenDiskFont, c_OpenDiskFont, 1, %a0
    CF  df_AvailFonts, c_AvailFonts, 3, %a0, %d0, %d1
