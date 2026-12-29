/* SPDX-License-Identifier: GPL-2.0-only */
/* gameport.device's start and vectors (docs/d57-zine-guest.md 23.55) */
#include "zlib.i"
    LIBRARY gameport.device, 40, 1, "gameport 40.1 (29.12.2026) Zenix guest"
    VEC gp_BeginIO                  /* -30 */
    VEC gp_AbortIO                  /* -36 */
    ENDLIB
    CF  gp_BeginIO, c_GpBeginIO, 1, %a1
    CF  gp_AbortIO, c_GpAbortIO, 1, %a1
    CF  gp_vblank, c_gp_vblank, 0
