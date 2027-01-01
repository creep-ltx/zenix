/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* graphics' user Copper lists (d29 16.18, d57 23.23), take-over's (blibs.c) and the guest's (libs/zscreen.c):
 * graphics/copper.h of the NDK 3.2 for the structures, the RKRM Libraries' graphics chapter for their use.
 * UCopperListInit(ucl a0, n d0) (-594) a CopList block of n CopIns, CMove(ucl a1, reg d0, value d1) (-372) and
 * CWait(ucl a1, v d0, h d1) (-378) write the instruction at CopPtr, CBump(ucl a1) (-366) moves on (a full block: another
 * of the same size chained by Next), FreeCopList(cl a0) (-546), FreeVPortCopLists(vp a0) (-540). UCopList: Next 0,
 * FirstCopList 4, CopList 8; CopList: Next 0, CopIns 12, CopPtr 16, Count 28, MaxCount 30; CopIns 6 bytes: OpCode, then
 * DestAddr/VWaitPos and DestData/HWaitPos. The includer has zx_AllocMem, zx_FreeMem and c_TypeOfMem. */
#define ZUCL 0x5A55434Cu                /* "ZUCL" after a CopList block of ZINE's: FreeCopList frees only those */
#define CL_HDR 40
static u8 *cl_new(u32 n)
{
    if (!n || n > 16384)
        return 0;
    u8 *cl = (u8 *)zx_AllocMem(CL_HDR + 6 * n + 8, MEMF_PUBLIC | MEMF_CLEAR);
    if (!cl)
        return 0;
    *(u32 *)(cl + 12) = *(u32 *)(cl + 16) = (u32)(cl + CL_HDR);
    *(u16 *)(cl + 30) = (u16)n;
    *(u32 *)(cl + CL_HDR + 6 * n) = ZUCL;
    *(u32 *)(cl + CL_HDR + 6 * n + 4) = n;
    return cl;
}
static int cl_mine(const u8 *cl)
{
    if (!cl || ((u32)cl & 1) || !c_TypeOfMem((u32)cl))
        return 0;
    u32 n = *(const u16 *)(cl + 30);
    return n && c_TypeOfMem((u32)cl + CL_HDR + 6 * n + 7) && *(const u32 *)(cl + CL_HDR + 6 * n) == ZUCL &&
           *(const u32 *)(cl + CL_HDR + 6 * n + 4) == n;
}
u32 c_UCopperListInit(u8 *ucl, u16 n)
{
    u8 *cl = ucl ? cl_new(n & 0xFFFF) : 0;
    if (cl)
        *(u32 *)(ucl + 4) = *(u32 *)(ucl + 8) = (u32)cl;
    return (u32)cl;
}
static u8 *ucl_ins(u8 *ucl)             /* the instruction at the block's CopPtr, or 0 */
{
    u8 *cl = ucl && c_TypeOfMem((u32)ucl) ? *(u8 **)(ucl + 8) : 0;
    if (!cl_mine(cl) || *(u16 *)(cl + 28) >= *(u16 *)(cl + 30))
        return 0;
    return *(u8 **)(cl + 16);
}
void c_CMove(u8 *ucl, u32 reg, u16 val)
{
    u8 *i = ucl_ins(ucl);
    if (i)
        *(u16 *)i = 0, *(u16 *)(i + 2) = (u16)reg, *(u16 *)(i + 4) = (u16)val;
}
void c_CWait(u8 *ucl, u16 v, u16 h)
{
    u8 *i = ucl_ins(ucl);
    if (i)
        *(u16 *)i = 1, *(u16 *)(i + 2) = (u16)v, *(u16 *)(i + 4) = (u16)h;
}
void c_CBump(u8 *ucl)
{
    u8 *cl = ucl && c_TypeOfMem((u32)ucl) ? *(u8 **)(ucl + 8) : 0;
    if (!cl_mine(cl))
        return;
    u16 *cnt = (u16 *)(cl + 28), max = *(u16 *)(cl + 30);
    if (*cnt < max) {
        (*cnt)++;
        *(u32 *)(cl + 16) += 6;
    }
    if (*cnt == max) {                  /* full: the next block, as big */
        u8 *nx = cl_new(max);
        if (nx) {
            *(u32 *)cl = (u32)nx;
            *(u32 *)(ucl + 8) = (u32)nx;
        }
    }
}
void c_FreeCopList(u8 *cl)
{
    while (cl_mine(cl)) {
        u8 *nx = *(u8 **)cl;
        u32 n = *(u16 *)(cl + 30);
        *(u32 *)(cl + CL_HDR + 6 * n) = 0;
        zx_FreeMem((u32)cl, CL_HDR + 6 * n + 8);
        cl = nx;
    }
}
void c_FreeVPortCopLists(u8 *vp)
{
    u8 *ucl = vp && c_TypeOfMem((u32)vp) ? *(u8 **)(vp + 20) : 0;
    if (ucl && c_TypeOfMem((u32)ucl)) {
        c_FreeCopList(*(u8 **)(ucl + 4));
        *(u32 *)(ucl + 4) = *(u32 *)(ucl + 8) = 0;
    }
    for (int i = 8; vp && i <= 20; i += 4)      /* DspIns, SprIns, ClrIns, UCopIns */
        *(u32 *)(vp + i) = 0;
}
