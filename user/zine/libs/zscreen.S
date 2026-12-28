/* SPDX-License-Identifier: GPL-2.0-only */
/* zscreen.library's start and vectors (DESIGN D57, docs/d57-zine-guest.md 20.4): a private library of the guest
 * runtime: zs_setup (-30: the runtime's half in a0, the answer its struct zs_ops); from -36 on, the calls the runtime
 * copies into intuition's and graphics' slots at the first one (guest.c zs_ilvo, zs_glvo: the same order) */
#include "zlib.i"
    LIBRARY zscreen.library, 40, 1, "zscreen 40.1 (8.12.2026) Zenix guest"
    VEC zs_setup                    /* -30 private */
    VEC zs_OpenScreen               /* intuition -198 */
    VEC zs_CloseScreen              /* -66 */
    VEC zs_OpenScreenTagList        /* -612 */
    VEC zs_ShowTitle                /* -282 */
    VEC zs_PubScreenStatus          /* -552 */
    VEC zs_MakeScreen               /* -378 */
    VEC zs_RethinkDisplay           /* -384 RemakeDisplay */
    VEC zs_RethinkDisplay           /* -390 */
    VEC zs_QueryOverscan            /* -474 */
    VEC zs_MoveScreen               /* -162 */
    VEC zs_ScreenPosition           /* -792 */
    VEC zs_AllocScreenBuffer        /* intuition -768 (21.1) */
    VEC zs_FreeScreenBuffer         /* -774 */
    VEC zs_ChangeScreenBuffer       /* -780 */
    VEC zs_GetVPModeID              /* graphics -792 */
    VEC zs_ModeNotAvailable         /* -798 */
    VEC zs_FindDisplayInfo          /* -726 */
    VEC zs_NextDisplayInfo          /* -732 */
    VEC zs_GetDisplayInfoData       /* -756 */
    VEC zs_BestModeIDA              /* -1050 */
    VEC zs_ScrollVPort              /* -588 */
    VEC zs_AllocDBufInfo            /* graphics -966 */
    VEC zs_FreeDBufInfo             /* -972 */
    VEC zs_ChangeVPBitMap           /* -942 */
    VEC zs_UCopperListInit          /* graphics -594 (23.23) */
    VEC zs_CMove                    /* -372 */
    VEC zs_CWait                    /* -378 */
    VEC zs_CBump                    /* -366 */
    VEC zs_FreeCopList              /* -546 */
    VEC zs_FreeVPortCopLists        /* -540 */
    VEC zs_GetSprite                /* -408 */
    VEC zs_FreeSprite               /* -414 */
    VEC zs_ChangeSprite             /* -420 */
    VEC zs_MoveSprite               /* -426 */
    ENDLIB
    CF  zs_setup, c_zs_setup, 1, %a0
    CF  zs_OpenScreen, c_OpenScreen, 1, %a0
    CF  zs_CloseScreen, c_CloseScreen, 1, %a0
    CF  zs_OpenScreenTagList, c_OpenScreenTagList, 2, %a0, %a1
    CF  zs_ShowTitle, c_ShowTitle, 2, %a0, %d0
    CF  zs_PubScreenStatus, c_PubScreenStatus, 2, %a0, %d0
    CF  zs_MakeScreen, c_MakeScreen, 1, %a0
    CF  zs_RethinkDisplay, c_RethinkDisplay, 0
    CF  zs_QueryOverscan, c_QueryOverscan, 3, %a0, %a1, %d0
    CF  zs_MoveScreen, c_MoveScreen, 3, %a0, %d0, %d1
    CF  zs_ScreenPosition, c_ScreenPosition, 6, %a0, %d0, %d1, %d2, %d3, %d4
    CF  zs_GetVPModeID, c_GetVPModeID, 1, %a0
    CF  zs_ModeNotAvailable, c_ModeNotAvailable, 1, %d0
    CF  zs_FindDisplayInfo, c_FindDisplayInfo, 1, %d0
    CF  zs_NextDisplayInfo, c_NextDisplayInfo, 1, %d0
    CF  zs_GetDisplayInfoData, c_GetDisplayInfoData, 5, %a0, %a1, %d0, %d1, %d2
    CF  zs_BestModeIDA, c_BestModeIDA, 1, %a0
    CF  zs_ScrollVPort, c_ScrollVPort, 1, %a0
    CF  zs_AllocScreenBuffer, c_AllocScreenBuffer, 3, %a0, %a1, %d0
    CF  zs_FreeScreenBuffer, c_FreeScreenBuffer, 2, %a0, %a1
    CF  zs_ChangeScreenBuffer, c_ChangeScreenBuffer, 2, %a0, %a1
    CF  zs_AllocDBufInfo, c_AllocDBufInfo, 1, %a0
    CF  zs_FreeDBufInfo, c_FreeDBufInfo, 1, %a1
    CF  zs_ChangeVPBitMap, c_ChangeVPBitMap, 3, %a0, %a1, %a2
    CF  zs_UCopperListInit, c_UCopperListInit, 2, %a0, %d0
    CF  zs_CMove, c_CMove, 3, %a1, %d0, %d1
    CF  zs_CWait, c_CWait, 3, %a1, %d0, %d1
    CF  zs_CBump, c_CBump, 1, %a1
    CF  zs_FreeCopList, c_FreeCopList, 1, %a0
    CF  zs_FreeVPortCopLists, c_FreeVPortCopLists, 1, %a0
    CF  zs_GetSprite, c_GetSprite, 2, %a0, %d0
    CF  zs_FreeSprite, c_FreeSprite, 1, %d0
    CF  zs_ChangeSprite, c_ChangeSprite, 3, %a0, %a1, %a2
    CF  zs_MoveSprite, c_MoveSprite, 4, %a0, %a1, %d0, %d1
