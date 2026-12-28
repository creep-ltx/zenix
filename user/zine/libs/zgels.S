/* SPDX-License-Identifier: GPL-2.0-only */
/* zgels.library's start and vectors (docs/d57-zine-guest.md 23.24): zgels_setup (-30); from -36 on the calls the runtime
 * copies into graphics' slots at the first one (guest.c gl_glvo: the same order) */
#include "zlib.i"
    LIBRARY zgels.library, 40, 1, "zgels 40.1 (28.12.2026) Zenix guest"
    VEC gl_setup                    /* -30 private */
    VEC gl_AddBob                   /* graphics -96 */
    VEC gl_AddVSprite               /* graphics -102 */
    VEC gl_DoCollision              /* graphics -108 */
    VEC gl_DrawGList                /* graphics -114 */
    VEC gl_InitGels                 /* graphics -120 */
    VEC gl_InitMasks                /* graphics -126 */
    VEC gl_RemIBob                  /* graphics -132 */
    VEC gl_RemVSprite               /* graphics -138 */
    VEC gl_SetCollision             /* graphics -144 */
    VEC gl_SortGList                /* graphics -150 */
    VEC gl_AddAnimOb                /* graphics -156 */
    VEC gl_Animate                  /* graphics -162 */
    VEC gl_GetGBuffers              /* graphics -168 */
    VEC gl_InitGMasks               /* graphics -174 */
    VEC gl_FreeGBuffers             /* graphics -600 */
    ENDLIB
    CF  gl_setup, c_zgels_setup, 1, %a0
    CF  gl_AddBob, c_AddBob, 2, %a0, %a1
    CF  gl_AddVSprite, c_AddVSprite, 2, %a0, %a1
    CF  gl_DoCollision, c_DoCollision, 1, %a1
    CF  gl_DrawGList, c_DrawGList, 2, %a1, %a0
    CF  gl_InitGels, c_InitGels, 3, %a0, %a1, %a2
    CF  gl_InitMasks, c_InitMasks, 1, %a0
    CF  gl_RemIBob, c_RemIBob, 3, %a0, %a1, %a2
    CF  gl_RemVSprite, c_RemVSprite, 1, %a0
    CF  gl_SetCollision, c_SetCollision, 3, %d0, %a0, %a1
    CF  gl_SortGList, c_SortGList, 1, %a1
    CF  gl_AddAnimOb, c_AddAnimOb, 3, %a0, %a1, %a2
    CF  gl_Animate, c_Animate, 2, %a0, %a1
    CF  gl_GetGBuffers, c_GetGBuffers, 3, %a0, %a1, %d0
    CF  gl_InitGMasks, c_InitGMasks, 1, %a0
    CF  gl_FreeGBuffers, c_FreeGBuffers, 3, %a0, %a1, %d0
