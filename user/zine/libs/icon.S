/* SPDX-License-Identifier: GPL-2.0-only */
/* icon.library's start and vectors (DESIGN D57 14.4; icon_lib.fd's order: -30 .. -138); 0: not written yet */
#include "zlib.i"
    LIBRARY icon.library, 37, 1, "icon 37.1 (7.12.2026) Zenix guest"
    VEC 0                           /* -30 .. -48 private */
    VEC 0
    VEC 0
    VEC 0
    VEC 0                           /* -54 FreeFreeList */
    VEC 0
    VEC 0
    VEC 0                           /* -72 AddFreeList */
    VEC is_GetDiskObject            /* -78 */
    VEC is_PutDiskObject            /* -84 */
    VEC is_FreeDiskObject           /* -90 */
    VEC is_FindToolType             /* -96 */
    VEC is_MatchToolValue           /* -102 */
    VEC is_BumpRevision             /* -108 */
    VEC 0                           /* -114 FreeAlloc */
    VEC is_GetDefDiskObject         /* -120 */
    VEC is_PutDefDiskObject         /* -126 */
    VEC is_GetDiskObjectNew         /* -132 */
    VEC is_DeleteDiskObject         /* -138 */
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
