/* SPDX-License-Identifier: GPL-2.0-only */
/* boopsi.library's start and vectors (DESIGN D57, docs/d57-zine-guest.md 16.4): a private library of the guest runtime,
 * its vectors in this order (the runtime copies -30 .. -126 into intuition's slots of the same functions):
 * NewObjectA, DisposeObject, SetAttrsA, GetAttr, SetGadgetAttrsA, NextObject, MakeClass, AddClass, RemoveClass,
 * FreeClass, DoGadgetMethodA, ObtainGIRPort, ReleaseGIRPort, GadgetMouse, DrawImageState, PointInImage, EraseImage;
 * then zb_setup (-132). The registers are intuition_lib.fd's. */
#include "zlib.i"
    LIBRARY boopsi.library, 40, 1, "boopsi 40.1 (7.12.2026) Zenix guest"
    VEC zb_NewObjectA               /* -30 */
    VEC zb_DisposeObject            /* -36 */
    VEC zb_SetAttrsA                /* -42 */
    VEC zb_GetAttr                  /* -48 */
    VEC zb_SetGadgetAttrsA          /* -54 */
    VEC zb_NextObject               /* -60 */
    VEC zb_MakeClass                /* -66 */
    VEC zb_AddClass                 /* -72 */
    VEC zb_RemoveClass              /* -78 */
    VEC zb_FreeClass                /* -84 */
    VEC zb_DoGadgetMethodA          /* -90 */
    VEC zb_ObtainGIRPort            /* -96 */
    VEC zb_ReleaseGIRPort           /* -102 */
    VEC zb_GadgetMouse              /* -108 */
    VEC zb_DrawImageState           /* -114 */
    VEC zb_PointInImage             /* -120 */
    VEC zb_EraseImage               /* -126 */
    VEC zb_setup                    /* -132 private */
    ENDLIB
    CF  zb_NewObjectA, c_NewObjectA, 3, %a0, %a1, %a2
    CF  zb_DisposeObject, c_DisposeObject, 1, %a0
    CF  zb_SetAttrsA, c_SetAttrsA, 2, %a0, %a1
    CF  zb_GetAttr, c_GetAttr, 3, %d0, %a0, %a1
    CF  zb_SetGadgetAttrsA, c_SetGadgetAttrsA, 4, %a0, %a1, %a2, %a3
    CF  zb_NextObject, c_NextObject, 1, %a0
    CF  zb_MakeClass, c_MakeClass, 5, %a0, %a1, %a2, %d0, %d1
    CF  zb_AddClass, c_AddClass, 1, %a0
    CF  zb_RemoveClass, c_RemoveClass, 1, %a0
    CF  zb_FreeClass, c_FreeClass, 1, %a0
    CF  zb_DoGadgetMethodA, c_DoGadgetMethodA, 4, %a0, %a1, %a2, %a3
    CF  zb_ObtainGIRPort, c_ObtainGIRPort, 1, %a0
    CF  zb_ReleaseGIRPort, c_ReleaseGIRPort, 1, %a0
    CF  zb_GadgetMouse, c_GadgetMouse, 3, %a0, %a1, %a2
    CF  zb_DrawImageState, c_DrawImageState, 6, %a0, %a1, %d0, %d1, %d2, %a2
    CF  zb_PointInImage, c_PointInImage, 2, %d0, %a0
    CF  zb_EraseImage, c_EraseImage, 4, %a0, %a1, %d0, %d1
    CF  zb_setup, c_zb_setup, 1, %a0
/* the public classes' dispatchers: (class a0, object a2, message a1) onto the C stack */
    CF  zb_root_e, zb_root, 3, %a0, %a2, %a1
    CF  zb_ic_e, zb_ic, 3, %a0, %a2, %a1
    CF  zb_model_e, zb_model, 3, %a0, %a2, %a1
    CF  zb_image_e, zb_image, 3, %a0, %a2, %a1
    CF  zb_frame_e, zb_frame, 3, %a0, %a2, %a1
    CF  zb_sysi_e, zb_sysi, 3, %a0, %a2, %a1
    CF  zb_fillrect_e, zb_fillrect, 3, %a0, %a2, %a1
    CF  zb_pointer_e, zb_pointer, 3, %a0, %a2, %a1
    CF  zb_itext_e, zb_itext, 3, %a0, %a2, %a1
    CF  zb_gadget_e, zb_gadget, 3, %a0, %a2, %a1
    CF  zb_button_e, zb_button, 3, %a0, %a2, %a1
    CF  zb_frbutton_e, zb_frbutton, 3, %a0, %a2, %a1
    CF  zb_prop_e, zb_prop, 3, %a0, %a2, %a1
    CF  zb_group_e, zb_group, 3, %a0, %a2, %a1
    CF  zb_strg_e, zb_strg, 3, %a0, %a2, %a1
/* u32 zb_hook(hook, object, message): the hook's h_Entry (offset 8) with a0 the hook, a2 the object, a1 the message,
 * as amiga.lib's DoMethod calls a class; d2-d7/a2-a6 kept for C */
    .globl  zb_hook
zb_hook:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  48(%sp),%a0
    move.l  52(%sp),%a2
    move.l  56(%sp),%a1
    moveq   #0,%d0
    move.l  %a0,%d1
    beq.s   1f                      /* no class (a root's super): 0 */
    move.l  8(%a0),%d1
    beq.s   1f                      /* a class without a dispatcher yet */
    move.l  %d1,%a3
    jsr     (%a3)
1:  movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
