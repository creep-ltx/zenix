/* SPDX-License-Identifier: GPL-2.0-only */
/* icon.library's start and vectors (DESIGN D57 14.4; icon_lib.fd's order: -30 .. -204); 0: not written yet */
#include "zlib.i"
    LIBRARY icon.library, 47, 2, "icon 47.2 (28.12.2026) Zenix guest"
    VEC 0                           /* -30 .. -48 private */
    VEC 0
    VEC 0
    VEC 0
    VEC is_FreeFreeList             /* -54 */
    VEC 0
    VEC 0
    VEC is_AddFreeList              /* -72 */
    VEC is_GetDiskObject            /* -78 */
    VEC is_PutDiskObject            /* -84 */
    VEC is_FreeDiskObject           /* -90 */
    VEC is_FindToolType             /* -96 */
    VEC is_MatchToolValue           /* -102 */
    VEC is_BumpRevision             /* -108 */
    VEC is_FreeAlloc                /* -114 */
    VEC is_GetDefDiskObject         /* -120 */
    VEC is_PutDefDiskObject         /* -126 */
    VEC is_GetDiskObjectNew         /* -132 */
    VEC is_DeleteDiskObject         /* -138 */
    VEC is_FreeFree                 /* -144 (V44) */
    VEC is_DupDiskObjectA           /* -150 */
    VEC is_IconControlA             /* -156 */
    VEC is_DrawIconStateA           /* -162 */
    VEC is_GetIconRectangleA        /* -168 */
    VEC is_NewDiskObject            /* -174 */
    VEC is_GetIconTagList           /* -180 */
    VEC is_PutIconTagList           /* -186 */
    VEC is_LayoutIconA              /* -192 */
    VEC is_ChangeToSelectedIconColor/* -198 */
    VEC is_BumpRevisionLength       /* -204 */
    ENDLIB
    CF  is_GetDiskObject, c_GetDiskObject, 1, %a0
    CF  is_FreeDiskObject, c_FreeDiskObject, 1, %a0
    CF  is_FindToolType, c_FindToolType, 2, %a0, %a1
    CF  is_MatchToolValue, c_MatchToolValue, 2, %a0, %a1
    CF  is_BumpRevision, c_BumpRevision, 2, %a0, %a1
    CF  is_GetDefDiskObject, c_GetDefDiskObject, 1, %d0
    CF  is_GetDiskObjectNew, c_GetDiskObjectNew, 1, %a0
    CF  is_PutDiskObject, c_PutDiskObject, 2, %a0, %a1
    CF  is_PutDefDiskObject, c_PutDefDiskObject, 1, %a0
    CF  is_DeleteDiskObject, c_DeleteDiskObject, 1, %a0
    CF  is_FreeFreeList, c_FreeFreeList, 1, %a0
    CF  is_AddFreeList, c_AddFreeList, 3, %a0, %a1, %a2
    CF  is_FreeAlloc, c_FreeAlloc, 3, %a0, %a1, %a2
    CF  is_FreeFree, c_FreeFree, 2, %a0, %a1
    CF  is_DupDiskObjectA, c_DupDiskObjectA, 2, %a0, %a1
    CF  is_IconControlA, c_IconControlA, 2, %a0, %a1
    CF  is_DrawIconStateA, c_DrawIconStateA, 7, %a0, %a1, %a2, %d0, %d1, %d2, %a3
    CF  is_GetIconRectangleA, c_GetIconRectangleA, 5, %a0, %a1, %a2, %a3, %a4
    CF  is_NewDiskObject, c_NewDiskObject, 1, %d0
    CF  is_GetIconTagList, c_GetIconTagList, 2, %a0, %a1
    CF  is_PutIconTagList, c_PutIconTagList, 3, %a0, %a1, %a2
    CF  is_LayoutIconA, c_LayoutIconA, 1, %a0
    CF  is_ChangeToSelectedIconColor, c_ChangeToSelectedIconColor, 1, %a0
    CF  is_BumpRevisionLength, c_BumpRevisionLength, 3, %a0, %a1, %d0
