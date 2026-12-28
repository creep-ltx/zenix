/* SPDX-License-Identifier: GPL-2.0-only */
/* locale.library's start and vectors (DESIGN D57 14.4; locale_lib.fd's order: -30 .. -180); 0: not written yet */
#include "zlib.i"
    LIBRARY locale.library, 47, 1, "locale 47.1 (27.12.2026) Zenix guest", c_setup
    VEC 0                           /* -30 private */
    VEC ls_CloseCatalog             /* -36 */
    VEC ls_CloseLocale              /* -42 */
    VEC ls_ConvToLower              /* -48 */
    VEC ls_ConvToUpper              /* -54 */
    VEC ls_FormatDate               /* -60 */
    VEC ls_FormatString             /* -66 */
    VEC ls_GetCatalogStr            /* -72 */
    VEC ls_GetLocaleStr             /* -78 */
    VEC ls_IsAlNum                  /* -84 */
    VEC ls_IsAlpha
    VEC ls_IsCntrl
    VEC ls_IsDigit
    VEC ls_IsGraph
    VEC ls_IsLower
    VEC ls_IsPrint
    VEC ls_IsPunct
    VEC ls_IsSpace
    VEC ls_IsUpper
    VEC ls_IsXDigit                 /* -144 */
    VEC ls_OpenCatalogA             /* -150 */
    VEC ls_OpenLocale               /* -156 */
    VEC ls_ParseDate                /* -162 */
    VEC 0                           /* -168 private */
    VEC ls_StrConvert               /* -174 */
    VEC ls_StrnCmp                  /* -180 */
    ENDLIB
    CF  ls_CloseCatalog, c_CloseCatalog, 1, %a0
    CF  ls_CloseLocale, c_CloseLocale, 1, %a0
    CF  ls_ConvToLower, c_ConvToLower, 2, %a0, %d0
    CF  ls_ConvToUpper, c_ConvToUpper, 2, %a0, %d0
    CF  ls_FormatDate, c_FormatDate0, 4, %a0, %a1, %a2, %a3
    CF  ls_FormatString, c_FormatString, 4, %a0, %a1, %a2, %a3
    CF  ls_GetCatalogStr, c_GetCatalogStr, 3, %a0, %d0, %a1
    CF  ls_GetLocaleStr, c_GetLocaleStr, 2, %a0, %d0
    CF  ls_IsAlNum, c_IsAlNum, 2, %a0, %d0
    CF  ls_IsAlpha, c_IsAlpha, 2, %a0, %d0
    CF  ls_IsCntrl, c_IsCntrl, 2, %a0, %d0
    CF  ls_IsDigit, c_IsDigit, 2, %a0, %d0
    CF  ls_IsGraph, c_IsGraph, 2, %a0, %d0
    CF  ls_IsLower, c_IsLower, 2, %a0, %d0
    CF  ls_IsPrint, c_IsPrint, 2, %a0, %d0
    CF  ls_IsPunct, c_IsPunct, 2, %a0, %d0
    CF  ls_IsSpace, c_IsSpace, 2, %a0, %d0
    CF  ls_IsUpper, c_IsUpper, 2, %a0, %d0
    CF  ls_IsXDigit, c_IsXDigit, 2, %a0, %d0
    CF  ls_OpenCatalogA, c_OpenCatalogA, 3, %a0, %a1, %a2
    CF  ls_OpenLocale, c_OpenLocale, 1, %a0
    CF  ls_StrnCmp, c_StrnCmp, 5, %a0, %a1, %a2, %d0, %d1
    CF  ls_ParseDate, c_ParseDate, 4, %a0, %a1, %a2, %a3
    CF  ls_StrConvert, c_StrConvert, 5, %a0, %a1, %a2, %d0, %d1
/* RawDoFmt's PutChProc for FormatString: d0 the character, a3 {hook, locale}; the hook called with a0 the hook, a1 the
 * character, a2 the locale */
    .globl  zl_puthook
zl_puthook:
    movem.l %d0-%d1/%a0-%a2/%a6,-(%sp)
    move.l  (%a3),%a0
    move.l  4(%a3),%a2
    moveq   #0,%d1
    move.b  %d0,%d1
    move.l  %d1,%a1
    move.l  8(%a0),%a6
    jsr     (%a6)
    movem.l (%sp)+,%d0-%d1/%a0-%a2/%a6
    rts
