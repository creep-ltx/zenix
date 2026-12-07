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
    VEC 0                           /* -84 PutDiskObject */
    VEC is_FreeDiskObject           /* -90 */
    VEC is_FindToolType             /* -96 */
    VEC is_MatchToolValue           /* -102 */
    VEC is_BumpRevision             /* -108 */
    VEC 0                           /* -114 FreeAlloc */
    VEC is_GetDefDiskObject         /* -120 */
    VEC 0                           /* -126 PutDefDiskObject */
    VEC is_GetDiskObjectNew         /* -132 */
    VEC 0                           /* -138 DeleteDiskObject */
    ENDLIB
    CF  is_GetDiskObject, c_GetDiskObject, 1, %a0
    CF  is_FreeDiskObject, c_FreeDiskObject, 1, %a0
    CF  is_FindToolType, c_FindToolType, 2, %a0, %a1
    CF  is_MatchToolValue, c_MatchToolValue, 2, %a0, %a1
    CF  is_BumpRevision, c_BumpRevision, 2, %a0, %a1
    CF  is_GetDefDiskObject, c_GetDefDiskObject, 1, %d0
    CF  is_GetDiskObjectNew, c_GetDiskObjectNew, 1, %a0
