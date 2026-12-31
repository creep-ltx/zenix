/* SPDX-License-Identifier: GPL-2.0-only */
/* The assembler half of utility.library and the math libraries (DESIGN D29 16.12, D57 13.3), included by the take-over
 * blob (blobs.S) and the guest runtime (gstub.S), after zcf.i: the stubs from the libraries' registers to bmath.c's and
 * butil.c's C functions, CallHookPkt and the 32-bit multiplies and divides. */
    /* utility.library */
    CF  zs_FindTagItem, c_FindTagItem, 2, %d0, %a0
    CF  zs_GetTagData, c_GetTagData, 3, %d0, %d1, %a0
    CF  zs_PackBoolTags, c_PackBoolTags, 3, %d0, %a0, %a1
    CF  zs_NextTagItem, c_NextTagItem, 1, %a0
    CF  zs_AllocateTagItems, c_AllocateTagItems, 1, %d0
    CF  zs_CloneTagItems, c_CloneTagItems, 1, %a0
    CF  zs_FreeTagItems, c_FreeTagItems, 1, %a0
    CF  zs_TagInArray, c_TagInArray, 2, %d0, %a0
    CF  zs_Amiga2Date, c_Amiga2Date, 2, %d0, %a0
    CF  zs_Date2Amiga, c_Date2Amiga, 1, %a0
    CF  zs_CheckDate, c_CheckDate, 1, %a0
    CF  zs_Stricmp, c_Stricmp, 2, %a0, %a1
    CF  zs_Strnicmp, c_Strnicmp, 3, %a0, %a1, %d0
    CFK zs_ToUpper, %a1, c_ToUpper, 1, %d0
    CFK zs_ToLower, %a1, c_ToLower, 1, %d0
    CF  zs_SMult64, c_SMult64, 2, %d0, %d1  /* the 64-bit answer in d0 (high) and d1 (low), as gcc returns it */
    CF  zs_UMult64, c_UMult64, 2, %d0, %d1
    CF  zs_GetUniqueID, c_GetUniqueID, 0
    .globl  zs_CallHookPkt, zs_SMult32, zs_UMult32, zs_SDivMod32, zs_UDivMod32
zs_CallHookPkt:                         /* hook a0, object a2, message a1: on to h_Entry (offset 8) as they are */
    move.l  %a4,-(%sp)              /* a hook that sets its small data's a4 and does not put it back (ACSE; not kept on */
    pea     1f(%pc)                 /* AmigaOS, where its old window.class lives with it and 3.2.3's crashes) */
    move.l  8(%a0),-(%sp)
    rts
1:  move.l  (%sp)+,%a4
    rts
zs_SMult32:
zs_UMult32:                             /* the low 32 bits are the same either way (32-bit mulu.l: on every CPU) */
    mulu.l  %d1,%d0
    rts
zs_SDivMod32:                           /* d0 the quotient, d1 the remainder (32-bit divsl.l: on every CPU) */
    move.l  %d2,-(%sp)
    move.l  %d1,%d2
    divsl.l %d2,%d1:%d0
    move.l  (%sp)+,%d2
    rts
zs_UDivMod32:
    move.l  %d2,-(%sp)
    move.l  %d1,%d2
    divul.l %d2,%d1:%d0
    move.l  (%sp)+,%d2
    rts
/* the math libraries (bmath.c): CFM sets the condition codes from zm_cc (N, Z of the answer), CFT from d0's sign
 * (the compares and tests: GT, EQ, LT as the autodocs say). All keep a0/a1, and d1 where it is not half of a double:
 * programs count on it (mCAD keeps pointers in a0/a1 across SPSub and SPMul). movem leaves the condition codes alone. */
.set MDBL, 0
.macro MSAVE
    .if MDBL
    movem.l %a0-%a1,-(%sp)
    .else
    movem.l %d1/%a0-%a1,-(%sp)
    .endif
.endm
.macro MREST
    .if MDBL
    movem.l (%sp)+,%a0-%a1
    .else
    movem.l (%sp)+,%d1/%a0-%a1
    .endif
.endm
.macro CFM name, fn, n, r1=%d0, r2=%d0, r3=%d0, r4=%d0
    CF  \name\()_c, \fn, \n, \r1, \r2, \r3, \r4
    .globl  \name
\name:
    MSAVE
    bsr.s   \name\()_c
    MREST
    move.w  zm_cc+2,%ccr
    rts
.endm
.macro CFT name, fn, n, r1=%d0, r2=%d0, r3=%d0, r4=%d0
    CF  \name\()_c, \fn, \n, \r1, \r2, \r3, \r4
    .globl  \name
\name:
    MSAVE
    bsr.s   \name\()_c
    MREST
    tst.l   %d0
    rts
.endm
/* SPCmp: the answer's sign is the opposite of the condition codes' (measured, bmath.c): the codes from c_SPCmp's, then d0
 * negated under them */
.macro CFN name, fn, n, r1=%d0, r2=%d0
    CF  \name\()_c, \fn, \n, \r1, \r2
    .globl  \name
\name:
    MSAVE
    bsr.s   \name\()_c
    MREST
    neg.l   %d0
    beq.s   1f
    eori.b  #0x19,%ccr          /* N back to what it was before, X and C (set by neg) off; Z and V are 0 */
1:  rts
.endm
    /* mathffp, mathtrans */
    CFM zs_SPFix, c_SPFix, 1, %d0
    CFM zs_SPFlt, c_SPFlt, 1, %d0
    CFN zs_SPCmp, c_SPCmp, 2, %d1, %d0
    CFT zs_SPTst, c_SPTst, 1, %d1
    CFM zs_SPAbs, c_SPAbs, 1, %d0
    CFM zs_SPNeg, c_SPNeg, 1, %d0
    CFM zs_SPAdd, c_SPAdd, 2, %d1, %d0
    CFM zs_SPSub, c_SPSub, 2, %d1, %d0
    CFM zs_SPMul, c_SPMul, 2, %d1, %d0
    CFM zs_SPDiv, c_SPDiv, 2, %d1, %d0
    CFM zs_SPFloor, c_SPFloor, 1, %d0
    CFM zs_SPCeil, c_SPCeil, 1, %d0
    CFM zs_SPAtan, c_SPAtan, 1, %d0
    CFM zs_SPSin, c_SPSin, 1, %d0
    CFM zs_SPCos, c_SPCos, 1, %d0
    CFM zs_SPTan, c_SPTan, 1, %d0
    CFM zs_SPSincos, c_SPSincos, 2, %d1, %d0
    CFM zs_SPSinh, c_SPSinh, 1, %d0
    CFM zs_SPCosh, c_SPCosh, 1, %d0
    CFM zs_SPTanh, c_SPTanh, 1, %d0
    CFM zs_SPExp, c_SPExp, 1, %d0
    CFM zs_SPLog, c_SPLog, 1, %d0
    CFM zs_SPPow, c_SPPow, 2, %d1, %d0
    CFM zs_SPSqrt, c_SPSqrt, 1, %d0
    CFM zs_SPTieee, c_SPTieee, 1, %d0
    CFM zs_SPFieee, c_SPFieee, 1, %d0
    CFM zs_SPAsin, c_SPAsin, 1, %d0
    CFM zs_SPAcos, c_SPAcos, 1, %d0
    CFM zs_SPLog10, c_SPLog10, 1, %d0
    /* mathieeesingbas, mathieeesingtrans */
    CFT zs_SFix, c_SFix, 1, %d0
    CFM zs_SFlt, c_SFlt, 1, %d0
    CFT zs_SCmp, c_SCmp, 2, %d0, %d1
    CFT zs_STst, c_STst, 1, %d0
    CFM zs_SAbs, c_SAbs, 1, %d0
    CFM zs_SNeg, c_SNeg, 1, %d0
    CFM zs_SAdd, c_SAdd, 2, %d0, %d1
    CFM zs_SSub, c_SSub, 2, %d0, %d1
    CFM zs_SMul, c_SMul, 2, %d0, %d1
    CFM zs_SDiv, c_SDiv, 2, %d0, %d1
    CFM zs_SFloor, c_SFloor, 1, %d0
    CFM zs_SCeil, c_SCeil, 1, %d0
    CFM zs_SAtan, c_SAtan, 1, %d0
    CFM zs_SSin, c_SSin, 1, %d0
    CFM zs_SCos, c_SCos, 1, %d0
    CFM zs_STan, c_STan, 1, %d0
    CFM zs_SSincos, c_SSincos, 2, %a0, %d0
    CFM zs_SSinh, c_SSinh, 1, %d0
    CFM zs_SCosh, c_SCosh, 1, %d0
    CFM zs_STanh, c_STanh, 1, %d0
    CFM zs_SExp, c_SExp, 1, %d0
    CFM zs_SLog, c_SLog, 1, %d0
    CFM zs_SPow, c_SPow, 2, %d1, %d0
    CFM zs_SSqrt, c_SSqrt, 1, %d0
    CFM zs_STieee, c_STieee, 1, %d0
    CFM zs_SFieee, c_SFieee, 1, %d0
    CFM zs_SAsin, c_SAsin, 1, %d0
    CFM zs_SAcos, c_SAcos, 1, %d0
    CFM zs_SLog10, c_SLog10, 1, %d0
    /* mathieeedoubbas, mathieeedoubtrans: a double in d0 (high) and d1 (low), the second in d2/d3 */
    .set MDBL, 1
    CFT zs_DFix, c_DFix, 2, %d0, %d1
    CFM zs_DFlt, c_DFlt, 1, %d0
    CFT zs_DCmp, c_DCmp, 4, %d0, %d1, %d2, %d3
    CFT zs_DTst, c_DTst, 2, %d0, %d1
    CFM zs_DAbs, c_DAbs, 2, %d0, %d1
    CFM zs_DNeg, c_DNeg, 2, %d0, %d1
    CFM zs_DAdd, c_DAdd, 4, %d0, %d1, %d2, %d3
    CFM zs_DSub, c_DSub, 4, %d0, %d1, %d2, %d3
    CFM zs_DMul, c_DMul, 4, %d0, %d1, %d2, %d3
    CFM zs_DDiv, c_DDiv, 4, %d0, %d1, %d2, %d3
    CFM zs_DFloor, c_DFloor, 2, %d0, %d1
    CFM zs_DCeil, c_DCeil, 2, %d0, %d1
    CFM zs_DAtan, c_DAtan, 2, %d0, %d1
    CFM zs_DSin, c_DSin, 2, %d0, %d1
    CFM zs_DCos, c_DCos, 2, %d0, %d1
    CFM zs_DTan, c_DTan, 2, %d0, %d1
    CFM zs_DSincos, c_DSincos, 3, %a0, %d0, %d1
    CFM zs_DSinh, c_DSinh, 2, %d0, %d1
    CFM zs_DCosh, c_DCosh, 2, %d0, %d1
    CFM zs_DTanh, c_DTanh, 2, %d0, %d1
    CFM zs_DExp, c_DExp, 2, %d0, %d1
    CFM zs_DLog, c_DLog, 2, %d0, %d1
    CFM zs_DPow, c_DPow, 4, %d2, %d3, %d0, %d1
    CFM zs_DSqrt, c_DSqrt, 2, %d0, %d1
    CFM zs_DTieee, c_DTieee, 2, %d0, %d1
    CFM zs_DFieee, c_DFieee, 1, %d0
    CFM zs_DAsin, c_DAsin, 2, %d0, %d1
    CFM zs_DAcos, c_DAcos, 2, %d0, %d1
    CFM zs_DLog10, c_DLog10, 2, %d0, %d1
    .set MDBL, 0
