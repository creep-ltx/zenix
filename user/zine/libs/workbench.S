/* SPDX-License-Identifier: GPL-2.0-only */
/* workbench.library's start and vectors (DESIGN D57, docs/d57-zine-guest.md 17.5; wb_lib.fd's order) */
#include "zlib.i"
    LIBRARY workbench.library, 47, 2, "workbench 47.2 (28.12.2026) Zenix guest"
    VEC wb_Zero                     /* -30 UpdateWorkbench */
    VEC wb_Zero                     /* -36 private */
    VEC wb_Zero                     /* -42 private */
    VEC wb_AddAppWindowA            /* -48 */
    VEC wb_RemoveAppThing           /* -54 RemoveAppWindow */
    VEC wb_AddAppIconA              /* -60 */
    VEC wb_RemoveAppIcon            /* -66 */
    VEC wb_AddAppMenuItemA          /* -72 */
    VEC wb_RemoveAppThing           /* -78 RemoveAppMenuItem */
    VEC wb_Zero                     /* -84 private */
    VEC wb_Zero                     /* -90 WBInfo */
    VEC wb_OpenObject               /* -96 OpenWorkbenchObjectA */
    VEC wb_Zero                     /* -102 CloseWorkbenchObjectA */
    VEC wb_Zero                     /* -108 WorkbenchControlA */
    VEC wb_AddDropZone              /* -114 AddAppWindowDropZoneA */
    VEC wb_RemoveDropZone           /* -120 RemoveAppWindowDropZone */
    VEC wb_Zero                     /* -126 ChangeWorkbenchSelectionA */
    VEC wb_Zero                     /* -132 MakeWorkbenchObjectVisibleA */
    VEC wb_Zero                     /* -138 WhichWorkbenchObjectA (V47: WBO_NONE) */
    ENDLIB
    CF  wb_Zero, c_WbZero, 0
    CF  wb_AddAppWindowA, c_AddAppWindowA, 5, %d0, %d1, %a0, %a1, %a2
    CF  wb_RemoveAppThing, c_RemoveAppThing, 1, %a0
    CF  wb_AddAppIconA, c_AddAppIconA, 7, %d0, %d1, %a0, %a1, %a2, %a3, %a4
    CF  wb_RemoveAppIcon, c_RemoveAppIcon, 1, %a0
    CF  wb_AddAppMenuItemA, c_AddAppMenuItemA, 5, %d0, %d1, %a0, %a1, %a2
    CF  wb_OpenObject, c_OpenWorkbenchObjectA, 2, %a0, %a1
    CF  wb_AddDropZone, c_AddDropZone, 4, %a0, %d0, %d1, %a1
    CF  wb_RemoveDropZone, c_RemoveDropZone, 2, %a0, %a1
    CF  wb_SoftInt, c_WbSoftInt, 1, %a1     /* the icon windows' port's soft interrupt (is_Code) */
