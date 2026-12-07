/* SPDX-License-Identifier: GPL-2.0-only */
/* commodities.library's start and vectors (DESIGN D57, docs/d57-zine-guest.md 16.5; commodities_lib.fd's order) */
#include "zlib.i"
    LIBRARY commodities.library, 40, 1, "commodities 40.1 (7.12.2026) Zenix guest"
    VEC cx_CreateCxObj              /* -30 */
    VEC cx_CxBroker                 /* -36 */
    VEC cx_ActivateCxObj            /* -42 */
    VEC cx_DeleteCxObj              /* -48 */
    VEC cx_DeleteCxObjAll           /* -54 */
    VEC cx_CxObjType                /* -60 */
    VEC cx_CxObjError               /* -66 */
    VEC cx_ClearCxObjError          /* -72 */
    VEC cx_SetCxObjPri              /* -78 */
    VEC cx_AttachCxObj              /* -84 */
    VEC cx_EnqueueCxObj             /* -90 */
    VEC cx_InsertCxObj              /* -96 */
    VEC cx_RemoveCxObj              /* -102 */
    VEC cx_Zero                     /* -108 private */
    VEC cx_Zero                     /* -114 SetTranslate */
    VEC cx_Zero                     /* -120 SetFilter */
    VEC cx_Zero                     /* -126 SetFilterIX */
    VEC cx_ParseIX                  /* -132 */
    VEC cx_Zero                     /* -138 CxMsgType */
    VEC cx_Zero                     /* -144 CxMsgData */
    VEC cx_Zero                     /* -150 CxMsgID */
    VEC cx_Zero                     /* -156 DivertCxMsg */
    VEC cx_Zero                     /* -162 RouteCxMsg */
    VEC cx_Zero                     /* -168 DisposeCxMsg */
    VEC cx_Zero                     /* -174 InvertKeyMap */
    VEC cx_Zero                     /* -180 AddIEvents */
    VEC cx_Zero                     /* -186 private */
    VEC cx_Zero                     /* -192 private */
    VEC cx_Zero                     /* -198 private */
    VEC cx_MatchIX                  /* -204 */
    ENDLIB
    CF  cx_CreateCxObj, c_CreateCxObj, 3, %d0, %a0, %a1
    CF  cx_CxBroker, c_CxBroker, 2, %a0, %d0
    CF  cx_ActivateCxObj, c_ActivateCxObj, 2, %a0, %d0
    CF  cx_DeleteCxObj, c_DeleteCxObj, 1, %a0
    CF  cx_DeleteCxObjAll, c_DeleteCxObjAll, 1, %a0
    CF  cx_CxObjType, c_CxObjType, 1, %a0
    CF  cx_CxObjError, c_CxObjError, 1, %a0
    CF  cx_ClearCxObjError, c_ClearCxObjError, 1, %a0
    CF  cx_SetCxObjPri, c_SetCxObjPri, 2, %a0, %d0
    CF  cx_AttachCxObj, c_AttachCxObj, 2, %a0, %a1
    CF  cx_InsertCxObj, c_InsertCxObj, 3, %a0, %a1, %a2
    CF  cx_EnqueueCxObj, c_EnqueueCxObj, 2, %a0, %a1
    CF  cx_RemoveCxObj, c_RemoveCxObj, 1, %a0
    CF  cx_Zero, c_CxZero, 0
    CF  cx_ParseIX, c_ParseIX, 2, %a0, %a1
    CF  cx_MatchIX, c_MatchIX, 2, %a0, %a1
