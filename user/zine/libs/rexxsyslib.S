/* SPDX-License-Identifier: GPL-2.0-only */
/* rexxsyslib.library's start and vectors (DESIGN D57, docs/d57-zine-guest.md 17.6; rexxsyslib_lib.fd's order: the
 * private slots and the V45 ones after -456 stop as missing calls) */
#include "zlib.i"
    LIBRARY rexxsyslib.library, 36, 2, "rexxsyslib 36.2 (30.12.2026) Zenix guest", c_RxSetup, 256
    VEC 0                      /* -30 private */
    VEC 0                      /* -36 private */
    VEC 0                      /* -42 private */
    VEC 0                      /* -48 private */
    VEC 0                      /* -54 private */
    VEC 0                      /* -60 private */
    VEC 0                      /* -66 private */
    VEC 0                      /* -72 private */
    VEC 0                      /* -78 private */
    VEC 0                      /* -84 private */
    VEC 0                      /* -90 private */
    VEC 0                      /* -96 private */
    VEC 0                      /* -102 private */
    VEC 0                      /* -108 private */
    VEC 0                      /* -114 private */
    VEC 0                      /* -120 private */
    VEC rx_CreateArgstring     /* -126 CreateArgstring */
    VEC rx_DeleteArgstring     /* -132 DeleteArgstring */
    VEC rx_LengthArgstring     /* -138 LengthArgstring */
    VEC rx_CreateRexxMsg       /* -144 CreateRexxMsg */
    VEC rx_DeleteRexxMsg       /* -150 DeleteRexxMsg */
    VEC rx_ClearRexxMsg        /* -156 ClearRexxMsg */
    VEC rx_FillRexxMsg         /* -162 FillRexxMsg */
    VEC rx_IsRexxMsg           /* -168 IsRexxMsg */
    VEC 0                      /* -174 private */
    VEC 0                      /* -180 private */
    VEC 0                      /* -186 private */
    VEC 0                      /* -192 private */
    VEC 0                      /* -198 private */
    VEC 0                      /* -204 private */
    VEC 0                      /* -210 private */
    VEC 0                      /* -216 private */
    VEC 0                      /* -222 private */
    VEC rx_InitPort            /* -228 InitPort */
    VEC rx_FreePort            /* -234 FreePort */
    VEC 0                      /* -240 private */
    VEC 0                      /* -246 private */
    VEC 0                      /* -252 private */
    VEC 0                      /* -258 private */
    VEC 0                      /* -264 private */
    VEC 0                      /* -270 private */
    VEC 0                      /* -276 private */
    VEC 0                      /* -282 private */
    VEC 0                      /* -288 private */
    VEC 0                      /* -294 private */
    VEC 0                      /* -300 private */
    VEC 0                      /* -306 private */
    VEC 0                      /* -312 private */
    VEC 0                      /* -318 private */
    VEC 0                      /* -324 private */
    VEC 0                      /* -330 private */
    VEC 0                      /* -336 private */
    VEC 0                      /* -342 private */
    VEC 0                      /* -348 private */
    VEC 0                      /* -354 private */
    VEC 0                      /* -360 private */
    VEC 0                      /* -366 private */
    VEC 0                      /* -372 private */
    VEC 0                      /* -378 private */
    VEC 0                      /* -384 private */
    VEC 0                      /* -390 private */
    VEC 0                      /* -396 private */
    VEC 0                      /* -402 private */
    VEC 0                      /* -408 private */
    VEC 0                      /* -414 private */
    VEC 0                      /* -420 private */
    VEC 0                      /* -426 private */
    VEC 0                      /* -432 private */
    VEC 0                      /* -438 private */
    VEC 0                      /* -444 private */
    VEC rx_Lock                /* -450 LockRexxBase */
    VEC rx_Lock                /* -456 UnlockRexxBase */
    ENDLIB
    CF  rx_CreateArgstring, c_CreateArgstring, 2, %a0, %d0
    CF  rx_DeleteArgstring, c_DeleteArgstring, 1, %a0
    CF  rx_LengthArgstring, c_LengthArgstring, 1, %a0
    CF  rx_CreateRexxMsg, c_CreateRexxMsg, 3, %a0, %a1, %d0
    CF  rx_DeleteRexxMsg, c_DeleteRexxMsg, 1, %a0
    CF  rx_ClearRexxMsg, c_ClearRexxMsg, 2, %a0, %d0
    CF  rx_FillRexxMsg, c_FillRexxMsg, 3, %a0, %d0, %d1
    CF  rx_IsRexxMsg, c_IsRexxMsg, 1, %a0
    CF  rx_InitPort, c_RxInitPort, 2, %a0, %a1
    CF  rx_FreePort, c_RxFreePort, 1, %a0
    CF  rx_Lock, c_RxLock, 1, %d0
