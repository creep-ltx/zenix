/* SPDX-License-Identifier: GPL-2.0-only */
/* asl.library's start and vectors (DESIGN D57 15.4; asl_lib.fd's order: -30 .. -84) */
#include "zlib.i"
    LIBRARY asl.library, 47, 1, "asl 47.1 (27.12.2026) Zenix guest"
    VEC as_AllocFileRequest         /* -30 */
    VEC as_FreeFileRequest          /* -36 */
    VEC as_RequestFile              /* -42 */
    VEC as_AllocAslRequest          /* -48 */
    VEC as_FreeAslRequest           /* -54 */
    VEC as_AslRequest               /* -60 */
    VEC as_Nothing                  /* -66 private */
    VEC as_Nothing                  /* -72 private */
    VEC as_Nothing                  /* -78 AbortAslRequest: no other task reaches a modal requester here */
    VEC as_Nothing                  /* -84 ActivateAslRequest */
    ENDLIB
    CF  as_AllocFileRequest, c_AllocFileRequest, 0
    CF  as_FreeFileRequest, c_FreeFileRequest, 1, %a0
    CF  as_RequestFile, c_RequestFile, 1, %a0
    CF  as_AllocAslRequest, c_AllocAslRequest, 2, %d0, %a0
    CF  as_FreeAslRequest, c_FreeAslRequest, 1, %a0
    CF  as_AslRequest, c_AslRequest, 2, %a0, %a1
    CF  as_Nothing, c_AslNothing, 0
