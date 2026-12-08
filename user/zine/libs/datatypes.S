/* SPDX-License-Identifier: GPL-2.0-only */
/* datatypes.library's start and vectors (DESIGN D57, docs/d57-zine-guest.md 17.6; datatypes_lib.fd's order: the V44
 * calls after -138 and PrintDTObjectA stop as missing calls) */
#include "zlib.i"
    LIBRARY datatypes.library, 40, 1, "datatypes 40.1 (8.12.2026) Zenix guest"
    VEC 0                        /* -30 private */
    VEC dt_ObtainDataTypeA       /* -36 ObtainDataTypeA */
    VEC dt_ReleaseDataType       /* -42 ReleaseDataType */
    VEC dt_NewDTObjectA          /* -48 NewDTObjectA */
    VEC dt_DisposeDTObject       /* -54 DisposeDTObject */
    VEC dt_SetDTAttrsA           /* -60 SetDTAttrsA */
    VEC dt_GetDTAttrsA           /* -66 GetDTAttrsA */
    VEC dt_AddDTObject           /* -72 AddDTObject */
    VEC dt_RefreshDTObjectA      /* -78 RefreshDTObjectA */
    VEC dt_DoAsyncLayout         /* -84 DoAsyncLayout */
    VEC dt_DoDTMethodA           /* -90 DoDTMethodA */
    VEC dt_RemoveDTObject        /* -96 RemoveDTObject */
    VEC dt_GetDTMethods          /* -102 GetDTMethods */
    VEC dt_GetDTTriggerMethods   /* -108 GetDTTriggerMethods */
    VEC 0                        /* -114 PrintDTObjectA */
    VEC 0                        /* -120 private */
    VEC 0                        /* -126 private */
    VEC 0                        /* -132 private */
    VEC dt_GetDTString           /* -138 GetDTString */
    ENDLIB
    CF  dt_ObtainDataTypeA, c_ObtainDataTypeA, 3, %d0, %a0, %a1
    CF  dt_ReleaseDataType, c_ReleaseDataType, 1, %a0
    CF  dt_NewDTObjectA, c_NewDTObjectA, 2, %d0, %a0
    CF  dt_DisposeDTObject, c_DisposeDTObject, 1, %a0
    CF  dt_SetDTAttrsA, c_SetDTAttrsA, 4, %a0, %a1, %a2, %a3
    CF  dt_GetDTAttrsA, c_GetDTAttrsA, 2, %a0, %a2
    CF  dt_AddDTObject, c_AddDTObject, 4, %a0, %a1, %a2, %d0
    CF  dt_RefreshDTObjectA, c_RefreshDTObjectA, 4, %a0, %a1, %a2, %a3
    CF  dt_DoAsyncLayout, c_DoAsyncLayout, 2, %a0, %a1
    CF  dt_DoDTMethodA, c_DoDTMethodA, 4, %a0, %a1, %a2, %a3
    CF  dt_RemoveDTObject, c_RemoveDTObject, 2, %a0, %a1
    CF  dt_GetDTMethods, c_GetDTMethods, 1, %a0
    CF  dt_GetDTTriggerMethods, c_GetDTTriggerMethods, 1, %a0
    CF  dt_GetDTString, c_GetDTString, 1, %d0
    CF  dt_disp, c_dt_disp, 3, %a0, %a2, %a1        /* the picture class's dispatcher (h_Entry) */
