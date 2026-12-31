/* SPDX-License-Identifier: GPL-2.0-only */
/* /lib/zine/guest PROGRAM [ARGS...]: an AmigaOS program run as a guest inside this Zenix process (DESIGN D57,
 * docs/d57-zine-guest.md 12; started by `zine -g`). The bases with their jump tables, the kernel's part (SYS_guest:
 * address 4, faults as SIGILL, the FPU), the program loaded by ZINE's hunk loader, its main Process with a CLI, and
 * the stop line for a library call guest mode does not have yet. */
#include "guest.h"
#include "../zhost.h"
#include "../fpupart.h"
#include "hunk.h"
#include "lvo.h"
#include "zscreen.h"
#include "zgels.h"
#include "../../display/display.h"
const char *zl_name40(const char *lib, unsigned offset);     /* lvo40.c */

struct gstate G;
volatile u32 gx_brk;

void gx_say(const char *fmt, ...)
{
    char b[200];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b - 1, fmt, ap);
    va_end(ap);
    if (n < 0)
        return;
    if (n > (int)sizeof b - 2)
        n = sizeof b - 2;
    dprintf(2, "zine: %s: %.*s\n", G.name ? G.name : "guest", n, b);
}

void gx_die(const char *what, const char *why)
{
    dprintf(2, "zine: %s: %s: %s\n", G.name ? G.name : "guest", what, why);
    sys_exit(1);
    __builtin_unreachable();
}

u32 gx_now(void) { return sys_ticks(); }

/* ---- a vector guest mode lacks (12.2): the library and the function named, the guest ends with status 3 ---- */
static const char *libname[G_NMAX] = { "exec.library", "dos.library", "graphics.library", "intuition.library",
    "utility.library", "gadtools.library", "mathffp.library", "mathtrans.library", "mathieeedoubbas.library",
    "mathieeedoubtrans.library", "mathieeesingbas.library", "mathieeesingtrans.library", "timer.device" };
/* $ZINE_GPROBE (a test aid): a missing call is said and answers 0, so one run lists every call a program makes that
 * guest mode lacks (the program may then go wrong: what it says after the first line is not to be trusted) */
static int probe = -1;
void gx_missing_c(u32 slot);
const struct bs_ops *gx_bs;
void gx_missing_c(u32 slot)
{
    if (gx_bs)
        slot = gx_bs->home(slot);
    for (int i = 0; i < G.nlib; i++)    /* every library's fourth vector is reserved and answers 0 */
        if (G.lib[i] && slot == (u32)G.lib[i] - 24)
            return;
    if (probe < 0)
        probe = getenv("ZINE_GPROBE") != 0;
    for (int i = 0; i < G.nlib; i++) {
        u8 *b = G.lib[i];
        if (!b || slot >= (u32)b || slot < (u32)b - P16(b, ZO_Library_lib_NegSize))
            continue;
        u32 off = (u32)b - slot;
        const char *fn = zl_name(libname[i], off);
        if (!fn)
            fn = zl_name40(libname[i], off);
        dprintf(2, "zine: %s called %s %s (offset -%u), which guest mode does not have yet\n", G.name, libname[i],
                fn && *fn ? fn : "(no name)", off);
        if (probe)
            return;
        sys_exit(3);
    }
    dprintf(2, "zine: %s called a library vector at %x, which guest mode does not have yet\n", G.name, slot);
    if (probe)
        return;
    sys_exit(3);
}

static u8 *on_screen(const u8 *vp)      /* the screen this ViewPort is of */
{
    u8 *s = (u8 *)P32(G.intui, IB_FirstScreen);
    while (s && vp != s + SC_ViewPort)
        s = (u8 *)P32(s, 0);
    return s;
}
/* LoadView(view a1) (-222, 23.27): Intuition's own View loaded again after MakeVPort and MrgCop: it is what is shown. A
 * picture of the program's own Copper list (AMOS): no window can show it */
void g_LoadView(u8 *v)
{
    if (!v || (v != G.intui + 34 && !on_screen((const u8 *)P32(v, 0))))
        gx_need("its own display: LoadView", (u32)v);
}
/* MakeVPort(view a0, viewport a1) (-216, 23.27): a screen's own ViewPort as MakeScreen does it (what MrgCop and LoadView do
 * after it is done then); any other is a display of the program's own */
s32 g_MakeVPort(u8 *v, u8 *vp)
{
    u8 *s = on_screen(vp);
    (void)v;
    if (!s)
        gx_need("its own display: MakeVPort", (u32)vp);
    return (s32)gx_libcall((u32)G.intui - 378, (u32)G.intui, 0, (u32)s, 0, 0);
}

/* GfxNew(type d0) (-660, 23.29): a ViewExtra is asked for by a program that builds a View of its own; the others: none */
u32 g_GfxNew(u32 type)
{
    if (type == 1)                      /* VIEW_EXTRA_TYPE */
        gx_need("its own display: GfxNew", type);
    return 0;
}

/* $ZINE_GTRACE (a debugging aid, 18): "graphics,intuition,...": every call through those libraries' jmp slots said
 * with d0, d1, a0, a1 on the error output before it runs. Each slot of a library named there becomes "jsr gx_trace"
 * when the library is first opened, its target kept in a table of the library's own; nothing is paid without it */
static struct gtr { u8 *base; u32 *to; } gtr[G_NMAX];
u32 gx_trace_c(u32 ret, const u32 *r);
u32 gx_trace_c(u32 ret, const u32 *r)
{
    u32 slot = gx_bs ? gx_bs->home(ret - 6) : ret - 6;
    for (int i = 0; i < G_NMAX; i++) {
        u8 *b = gtr[i].base;
        if (!b || slot >= (u32)b || slot < (u32)b - P16(b, ZO_Library_lib_NegSize))
            continue;
        u32 off = (u32)b - slot;
        const char *fn = zl_name(libname[i], off);
        if (!fn)
            fn = zl_name40(libname[i], off);
        static u8 said4;
        u32 b4;
        __asm__ volatile("move.l 4.w,%0" : "=d"(b4));
        if (b4 != (u32)G.exec && !said4)        /* (a list's end written through a null pointer, most often) */
            said4 = 1, dprintf(2, "zine: address 4 holds %x since the call before this one\n", b4);
        dprintf(2, "zine: trace %s %s(-%u) d0=%x d1=%x a0=%x a1=%x d2=%x d3=%x from %x\n", libname[i], fn && *fn ? fn : "?", off, r[0],
                r[1], r[8], r[9], r[2], r[3], r[16]);     /* (r[15] the slot, r[16] the caller) */
        /* the name asked for: a file's or a library's (Open, Lock, LoadSeg: d1; OpenLibrary, OpenResource: a1) */
        const char *nm = i == 1 && (off == 30 || off == 84 || off == 150) ? (const char *)r[1] :
                         i == 0 && (off == 408 || off == 552 || off == 498) ? (const char *)r[9] :
                         i == 0 && off == 444 ? (const char *)r[8] :
                         b == G.intui && off == 636 && !r[8] ? (const char *)r[9] : 0;     /* NewObjectA's class name */
        if (nm && c_TypeOfMem((u32)nm))
            dprintf(2, "zine: trace   \"%.80s\"\n", nm);
        return gtr[i].to[off / 6];
    }
    gx_die("ZINE_GTRACE", "a traced call from a slot not in the table (a SetFunction answer?)");
}
extern void gx_trace(void);
/* a traced library's slots that are a jmp made "jsr gx_trace" (again after an on-demand library filled some in) */
static void trace_slots(const u8 *b)
{
    for (int i = 0; b && i < G_NMAX; i++)
        if (gtr[i].base == b)
            for (u32 o = 6; o <= P16(b, ZO_Library_lib_NegSize); o += 6)
                if (P16(b, -(s32)o) == 0x4EF9) {
                    gtr[i].to[o / 6] = P32(b, -(s32)o + 2);
                    P16(b, -(s32)o) = 0x4EB9, P32(b, -(s32)o + 2) = (u32)gx_trace;
                }
}
static void trace_lib(int i)
{
    const char *t = getenv("ZINE_GTRACE"), *n = libname[i];
    if (!t || gtr[i].base == G.lib[i])
        return;
    u32 k = 0;
    while (n[k] && n[k] != '.')
        k++;
    int named = 0;
    for (const char *q = t; *q && !named; ) {   /* the comma-separated names: one equal to the library's */
        const char *e = q;
        while (*e && *e != ',')
            e++;
        named = (u32)(e - q) == k && k && !strncmp(q, n, k);
        q = *e ? e + 1 : e;
    }
    if (!named)
        return;
    u8 *b = G.lib[i];
    u32 neg = P16(b, ZO_Library_lib_NegSize);
    u32 *to = (u32 *)gx_alloc(neg / 6 * 4 + 4, MEMF_PUBLIC | MEMF_CLEAR);
    if (!to)
        return;
    gtr[i].base = b, gtr[i].to = to;
    trace_slots(b);
    sys3(103, GUEST_CACHE_OP, 0, 0);
}

/* ---- the bases (12.2) ---- */
extern void gs_Supervisor(void), gs_Alert(void), gs_Disable(void), gs_Enable(void), gs_Forbid(void), gs_Permit(void),
    gs_SetSR(void), gs_Allocate(void), gs_Deallocate(void), gs_AllocMem(void), gs_FreeMem(void), gs_AvailMem(void),
    gs_Insert(void), gs_AddHead(void), gs_AddTail(void), gs_Remove(void), gs_RemHead(void), gs_RemTail(void),
    gs_Enqueue(void), gs_FindName(void), gs_AddTask(void), gs_RemTask(void), gs_FindTask(void), gs_SetTaskPri(void),
    gs_SetSignal(void), gs_SetExcept(void), gs_Wait(void), gs_Signal(void), gs_AllocSignal(void), gs_FreeSignal(void), gs_AddPort(void),
    gs_RemPort(void), gs_PutMsg(void), gs_GetMsg(void), gs_ReplyMsg(void), gs_WaitPort(void), gs_FindPort(void),
    gs_OldOpenLibrary(void), gs_CloseLibrary(void), gs_OpenLibrary(void), gs_RawDoFmt(void), gs_TypeOfMem(void),
    gs_InitSemaphore(void), gs_ObtainSemaphore(void), gs_ReleaseSemaphore(void), gs_AttemptSemaphore(void),
    gs_CopyMem(void), gs_CacheClearU(void), gs_CacheClearE(void), gs_CacheControl(void), gs_CreateMsgPort(void),
    gs_DeleteMsgPort(void), gs_AllocVec(void), gs_FreeVec(void), gs_CreatePool(void), gs_DeletePool(void),
    gs_AllocPooled(void), gs_FreePooled(void),
    gs_OpenDevice(void), gs_CloseDevice(void), gs_DoIO(void), gs_SendIO(void), gs_CheckIO(void), gs_WaitIO(void),
    gs_AbortIO(void), gs_CreateIORequest(void), gs_DeleteIORequest(void), gs_AllocEntry(void), gs_FreeEntry(void), gs_MakeLibrary(void), gs_AllocAbs(void), gs_AddLibrary(void), gs_RemLibrary(void), gs_SetFunction(void), gs_StackSwap(void),
    gs_AddIntServer(void), gs_RemIntServer(void), gs_Cause(void), gs_OpenResource(void);
static const u16 exec_lvo[] = {
    ZL_exec_Supervisor, ZL_exec_Alert, ZL_exec_Disable, ZL_exec_Enable, ZL_exec_Forbid, ZL_exec_Permit, ZL_exec_SetSR,
    ZL_exec_Allocate, ZL_exec_Deallocate, ZL_exec_AllocMem, ZL_exec_FreeMem, ZL_exec_AvailMem, ZL_exec_Insert,
    ZL_exec_AddHead, ZL_exec_AddTail, ZL_exec_Remove, ZL_exec_RemHead, ZL_exec_RemTail, ZL_exec_Enqueue,
    ZL_exec_FindName, ZL_exec_AddTask, ZL_exec_RemTask, ZL_exec_FindTask, ZL_exec_SetTaskPri, ZL_exec_SetSignal,
    ZL_exec_Wait, ZL_exec_Signal, ZL_exec_AllocSignal, ZL_exec_FreeSignal, ZL_exec_AddPort, ZL_exec_RemPort,
    ZL_exec_PutMsg, ZL_exec_GetMsg, ZL_exec_ReplyMsg, ZL_exec_WaitPort, ZL_exec_FindPort, ZL_exec_OldOpenLibrary,
    ZL_exec_CloseLibrary, ZL_exec_OpenLibrary, ZL_exec_RawDoFmt, ZL_exec_TypeOfMem, ZL_exec_InitSemaphore,
    ZL_exec_ObtainSemaphore, ZL_exec_ReleaseSemaphore, ZL_exec_AttemptSemaphore, ZL_exec_CopyMem,
    ZL_exec_CopyMemQuick, ZL_exec_CacheClearU, ZL_exec_CacheClearE, ZL_exec_CacheControl, ZL_exec_CreateMsgPort,
    ZL_exec_DeleteMsgPort, ZL_exec_AllocVec, ZL_exec_FreeVec, 696, 702, 708, 714,
    444, 450, 456, 462, 468, 474, 480, 654, 660, 222, 228, 84, 204, 396, 402, 678, 720, 420, 732,    /* the pools: V39 */
    ZL_exec_AddIntServer, ZL_exec_RemIntServer, ZL_exec_Cause, ZL_exec_OpenResource, ZL_exec_SetExcept };     /* 22 */
static void (*const exec_fn[])(void) = {
    gs_Supervisor, gs_Alert, gs_Disable, gs_Enable, gs_Forbid, gs_Permit, gs_SetSR, gs_Allocate, gs_Deallocate,
    gs_AllocMem, gs_FreeMem, gs_AvailMem, gs_Insert, gs_AddHead, gs_AddTail, gs_Remove, gs_RemHead, gs_RemTail,
    gs_Enqueue, gs_FindName, gs_AddTask, gs_RemTask, gs_FindTask, gs_SetTaskPri, gs_SetSignal, gs_Wait, gs_Signal,
    gs_AllocSignal, gs_FreeSignal, gs_AddPort, gs_RemPort, gs_PutMsg, gs_GetMsg, gs_ReplyMsg, gs_WaitPort,
    gs_FindPort, gs_OldOpenLibrary, gs_CloseLibrary, gs_OpenLibrary, gs_RawDoFmt, gs_TypeOfMem, gs_InitSemaphore,
    gs_ObtainSemaphore, gs_ReleaseSemaphore, gs_AttemptSemaphore, gs_CopyMem, gs_CopyMem, gs_CacheClearU,
    gs_CacheClearE, gs_CacheControl, gs_CreateMsgPort, gs_DeleteMsgPort, gs_AllocVec, gs_FreeVec, gs_CreatePool,
    gs_DeletePool, gs_AllocPooled, gs_FreePooled,
    gs_OpenDevice, gs_CloseDevice, gs_DoIO, gs_SendIO, gs_CheckIO, gs_WaitIO, gs_AbortIO, gs_CreateIORequest,
    gs_DeleteIORequest, gs_AllocEntry, gs_FreeEntry, gs_MakeLibrary, gs_AllocAbs, gs_AddLibrary, gs_RemLibrary,
    gs_ObtainSemaphore, gs_AttemptSemaphore, gs_SetFunction, gs_StackSwap,
    gs_AddIntServer, gs_RemIntServer, gs_Cause, gs_OpenResource, gs_SetExcept };    /* the shared forms: the exclusive ones (one task runs at a time) */
extern void gs_Open(void), gs_Close(void), gs_Read(void), gs_Write(void), gs_Input(void), gs_Output(void),
    gs_Seek(void), gs_DeleteFile(void), gs_Lock(void), gs_UnLock(void), gs_DupLock(void), gs_Examine(void),
    gs_CurrentDir(void), gs_IoErr(void), gs_SetIoErr(void), gs_Delay(void), gs_DateStamp(void),
    gs_IsInteractive(void), gs_CreateNewProc(void), gs_Cli(void), gs_GetArgStr(void), gs_PutStr(void),
    gs_VPrintf(void), gs_VFPrintf(void), gs_FPuts(void), gs_FPutC(void), gs_FGetC(void), gs_Flush(void),
    gs_FilePart(void), gs_PathPart(void), gs_AddPart(void), gs_Exit(void),
    gs_ExNext(void), gs_ExamineFH(void), gs_ParentDir(void), gs_NameFromLock(void), gs_CreateDir(void), gs_Rename(void),
    gs_SetProtection(void), gs_SetComment(void), gs_Info(void), gs_FRead(void), gs_FWrite(void), gs_FGets(void),
    gs_UnGetC(void), gs_GetVar(void), gs_SetVar(void), gs_DeleteVar(void), gs_MatchPattern(void),
    gs_MatchPatternNoCase(void), gs_ParsePattern(void), gs_ParsePatternNoCase(void), gs_IsFileSystem(void),
    gs_GetProgramDir(void), gs_GetCurrentDirName(void), gs_SetCurrentDirName(void), gs_FindArg(void),
    gs_StrToLong(void), gs_ReadArgs(void), gs_FreeArgs(void), gs_Fault(void), gs_PrintFault(void),
    gs_LoadSeg(void), gs_UnLoadSeg(void), gs_CreateProc(void), gs_AssignLock(void), gs_AssignPath(void),
    gs_AssignAdd(void), gs_RemAssignList(void), gs_LockDosList(void), gs_UnLockDosList(void),
    gs_NextDosEntry(void), gs_FindDosEntry(void), gs_GetProgramName(void), gs_StartNotify(void), gs_EndNotify(void),
    gs_AllocDosObject(void), gs_FreeDosObject(void), gs_CompareDates(void), gs_SameLock(void), gs_GetDeviceProc(void),
    gs_FreeDeviceProc(void), gs_TextFit(void), gs_MatchFirst(void), gs_MatchNext(void), gs_MatchEnd(void),
    gs_WaitForChar(void), gs_SetMode(void),
    gs_Execute(void), gs_SystemTagList(void), gs_FindCliProc(void), gs_MaxCli(void);
static const u16 dos_lvo[] = {
    ZL_dos_Open, ZL_dos_Close, ZL_dos_Read, ZL_dos_Write, ZL_dos_Input, ZL_dos_Output, ZL_dos_Seek, ZL_dos_DeleteFile,
    ZL_dos_Lock, ZL_dos_UnLock, ZL_dos_DupLock, ZL_dos_Examine, ZL_dos_CurrentDir, ZL_dos_IoErr, ZL_dos_SetIoErr,
    ZL_dos_Delay, ZL_dos_DateStamp, ZL_dos_IsInteractive, ZL_dos_CreateNewProc, ZL_dos_Cli, ZL_dos_GetArgStr,
    ZL_dos_PutStr, ZL_dos_VPrintf, ZL_dos_VFPrintf, ZL_dos_FPuts, ZL_dos_FPutC, ZL_dos_FGetC, ZL_dos_Flush,
    ZL_dos_FilePart, ZL_dos_PathPart, ZL_dos_AddPart, ZL_dos_Exit,
    108, 390, 210, 402, 120, 78, 186, 180, 114, 324, 330, 336, 318, 906, 900, 912, 846, 972, 840, 966, 708, 600, 564,
    558, 804, 816, 798, 858, 468, 474, 150, 156, 138, 612, 618, 624, 630, 636, 654, 660, 690, 684, 576, 888, 894, 228, 234, 738, 420,
    642, 648, 822, 828, 834,     /* 17.3: GetDeviceProc, FreeDeviceProc, MatchFirst, MatchNext, MatchEnd */
    ZL_dos_WaitForChar, ZL_dos_SetMode,       /* 19.4 */
    ZL_dos_Execute, ZL_dos_SystemTagList, ZL_dos_FindCliProc, ZL_dos_MaxCli };     /* 22.5 */
static void (*const dos_fn[])(void) = {
    gs_Open, gs_Close, gs_Read, gs_Write, gs_Input, gs_Output, gs_Seek, gs_DeleteFile, gs_Lock, gs_UnLock, gs_DupLock,
    gs_Examine, gs_CurrentDir, gs_IoErr, gs_SetIoErr, gs_Delay, gs_DateStamp, gs_IsInteractive, gs_CreateNewProc,
    gs_Cli, gs_GetArgStr, gs_PutStr, gs_VPrintf, gs_VFPrintf, gs_FPuts, gs_FPutC, gs_FGetC, gs_Flush, gs_FilePart,
    gs_PathPart, gs_AddPart, gs_Exit,
    gs_ExNext, gs_ExamineFH, gs_ParentDir, gs_NameFromLock, gs_CreateDir, gs_Rename, gs_SetProtection, gs_SetComment,
    gs_Info, gs_FRead, gs_FWrite, gs_FGets, gs_UnGetC, gs_GetVar, gs_SetVar, gs_DeleteVar, gs_MatchPattern,
    gs_MatchPatternNoCase, gs_ParsePattern, gs_ParsePatternNoCase, gs_IsFileSystem, gs_GetProgramDir,
    gs_GetCurrentDirName, gs_SetCurrentDirName, gs_FindArg, gs_StrToLong, gs_ReadArgs, gs_FreeArgs, gs_Fault,
    gs_PrintFault, gs_LoadSeg, gs_UnLoadSeg, gs_CreateProc, gs_AssignLock, gs_AssignPath, gs_AssignPath, gs_AssignAdd,
    gs_RemAssignList, gs_LockDosList, gs_UnLockDosList, gs_NextDosEntry, gs_FindDosEntry, gs_GetProgramName, gs_StartNotify, gs_EndNotify, gs_AllocDosObject,
    gs_FreeDosObject, gs_CompareDates, gs_SameLock, gs_GetDeviceProc, gs_FreeDeviceProc, gs_MatchFirst, gs_MatchNext,
    gs_MatchEnd, gs_WaitForChar, gs_SetMode,
    gs_Execute, gs_SystemTagList, gs_FindCliProc, gs_MaxCli };
extern void gs_TextLength(void), gs_Text(void), gs_SetFont(void), gs_OpenFont(void), gs_CloseFont(void),
    gs_AskFont(void), gs_InitRastPort(void), gs_InitBitMap(void), gs_SetRast(void), gs_Move(void), gs_Draw(void),
    gs_PolyDraw(void), gs_RectFill(void), gs_ReadPixel(void), gs_WritePixel(void), gs_SetAPen(void), gs_SetBPen(void),
    gs_SetDrMd(void), gs_WaitTOF(void), gs_SetABPenDrMd(void),
    gs_EraseRect(void), gs_SetWriteMask(void), gs_SetRGB4(void), gs_LoadRGB4(void), gs_GetRGB4(void),
    gs_ObtainBestPenA(void), gs_FindColor(void), gs_ReleasePen(void), gs_TextExtent(void), gs_GetBitMapAttr(void),
    gs_InitArea(void), gs_AreaMove(void), gs_AreaDraw(void), gs_AreaEnd(void), gs_AreaEllipse(void),
    gs_DrawEllipse(void), gs_InitTmpRas(void), gs_AllocRaster(void), gs_FreeRaster(void), gs_SetOutlinePen(void),
    gs_GetOutlinePen(void), gs_BltClear(void), gs_BltBitMap(void), gs_BltBitMapRastPort(void), gs_ClipBlit(void),
    gs_BltTemplate(void), gs_ScrollRaster(void), gs_NewRegion(void), gs_DisposeRegion(void), gs_ClearRegion(void),
    gs_OrRectRegion(void), gs_AndRectRegion(void), gs_XorRectRegion(void), gs_ClearRectRegion(void),
    gs_OrRegionRegion(void), gs_AndRegionRegion(void), gs_XorRegionRegion(void), gs_lnop(void), gs_ltrue(void),
    gs_GetScreenData(void), gs_InstallClipRegion(void), gs_AddFont(void), gs_RemFont(void), gs_ObtainPen(void),
    gs_GetRGB32(void), gs_SetRGB32(void), gs_GetAPen(void), gs_GetBPen(void), gs_GetDrMd(void), gs_SetSoftStyle(void),
    gs_AskSoftStyle(void), gs_AllocBitMap(void), gs_FreeBitMap(void), gs_SetRPAttrsA(void), gs_GetRPAttrsA(void),
    gs_LoadRGB32(void), gs_SetRGB4CM(void), gs_VideoControl(void),
    gs_ClearEOL(void), gs_ScalerDiv(void), gs_BitMapScale(void), gs_OwnBlitter(void), gs_MakeVPort(void), gs_LoadView(void);
static const u16 gfx_lvo[] = {
    ZL_graphics_TextLength, ZL_graphics_Text, ZL_graphics_SetFont, ZL_graphics_OpenFont, ZL_graphics_CloseFont,
    ZL_graphics_AskFont, ZL_graphics_InitRastPort, ZL_graphics_InitBitMap, ZL_graphics_SetRast, ZL_graphics_Move,
    ZL_graphics_Draw, ZL_graphics_PolyDraw, ZL_graphics_RectFill, ZL_graphics_ReadPixel, ZL_graphics_WritePixel,
    ZL_graphics_SetAPen, ZL_graphics_SetBPen, ZL_graphics_SetDrMd, ZL_graphics_WaitTOF, 894,
    810, 984, 288, 192, 582, 840, 1008, 948, 690, 960,
    282, 252, 258, 264, 186, 180, 468, 492, 498, 978, 876, 300, 30, 606, 552, 36, 396, 1002, 516, 534, 528, 510, 504,
    558, 522, 612, 624, 618, 432, 438, 654, 480, 486,
    954, 900, 852, 882, 996, 858, 864, 870, 90, 84, 918, 924, 1038, 1044, 228, 696, 630,
    402, 708, 42, 678, 684, 456, 462, 216, 210, 222 };    /* 21.1: WaitBOVP; 22: VideoControl .. */    /* step (e) (16.5) */  /* SetABPenDrMd: V39; step (c): 14.5 */
static void (*const gfx_fn[])(void) = {
    gs_TextLength, gs_Text, gs_SetFont, gs_OpenFont, gs_CloseFont, gs_AskFont, gs_InitRastPort, gs_InitBitMap,
    gs_SetRast, gs_Move, gs_Draw, gs_PolyDraw, gs_RectFill, gs_ReadPixel, gs_WritePixel, gs_SetAPen, gs_SetBPen,
    gs_SetDrMd, gs_WaitTOF, gs_SetABPenDrMd,
    gs_EraseRect, gs_SetWriteMask, gs_SetRGB4, gs_LoadRGB4, gs_GetRGB4, gs_ObtainBestPenA, gs_FindColor, gs_ReleasePen,
    gs_TextExtent, gs_GetBitMapAttr,
    gs_InitArea, gs_AreaMove, gs_AreaDraw, gs_AreaEnd, gs_AreaEllipse, gs_DrawEllipse, gs_InitTmpRas, gs_AllocRaster,
    gs_FreeRaster, gs_SetOutlinePen, gs_GetOutlinePen, gs_BltClear, gs_BltBitMap, gs_BltBitMapRastPort, gs_ClipBlit,
    gs_BltTemplate, gs_ScrollRaster, gs_ScrollRaster, gs_NewRegion, gs_DisposeRegion, gs_ClearRegion, gs_OrRectRegion,
    gs_AndRectRegion, gs_XorRectRegion, gs_ClearRectRegion, gs_OrRegionRegion, gs_AndRegionRegion, gs_XorRegionRegion,
    gs_lnop, gs_lnop, gs_ltrue, gs_AddFont, gs_RemFont,
    gs_ObtainPen, gs_GetRGB32, gs_SetRGB32, gs_LoadRGB32, gs_SetRGB32, gs_GetAPen, gs_GetBPen, gs_GetDrMd,
    gs_SetSoftStyle, gs_AskSoftStyle, gs_AllocBitMap, gs_FreeBitMap, gs_SetRPAttrsA, gs_GetRPAttrsA, gs_lnop, gs_TextFit,
    gs_SetRGB4CM, gs_WaitTOF, gs_VideoControl, gs_ClearEOL,
    gs_BitMapScale, gs_ScalerDiv, gs_OwnBlitter, gs_lnop, gs_MakeVPort, gs_lnop, gs_LoadView };   /* WaitBlit: nothing */
extern void gs_CloseWindow(void), gs_CurrentTime(void), gs_DisplayBeep(void), gs_ModifyIDCMP(void),
    gs_OpenWindow(void), gs_SetWindowTitles(void), gs_SizeWindow(void), gs_WindowLimits(void), gs_BeginRefresh(void),
    gs_EndRefresh(void), gs_ActivateWindow(void), gs_RefreshWindowFrame(void), gs_ChangeWindowBox(void),
    gs_LockPubScreen(void), gs_UnlockPubScreen(void), gs_OpenWindowTagList(void), gs_GetScreenDrawInfo(void),
    gs_FreeScreenDrawInfo(void),
    gs_AddGadget(void), gs_AddGList(void), gs_RemoveGadget(void), gs_RemoveGList(void), gs_RefreshGadgets(void),
    gs_RefreshGList(void), gs_OnGadget(void), gs_OffGadget(void), gs_ActivateGadget(void), gs_NewModifyProp(void),
    gs_DrawBorder(void), gs_DrawImage(void), gs_PrintIText(void), gs_IntuiTextLength(void), gs_SetMenuStrip(void),
    gs_ResetMenuStrip(void), gs_ClearMenuStrip(void), gs_OnMenu(void), gs_OffMenu(void), gs_ItemAddress(void),
    gs_EasyRequestArgs(void), gs_BuildEasyRequestArgs(void), gs_SysReqHandler(void), gs_FreeSysRequest(void),
    gs_AutoRequest(void), gs_ReportMouse(void), gs_MoveWindow(void), gs_WindowToFront(void), gs_WindowToBack(void),
    gs_SetPointer(void), gs_ClearPointer(void), gs_AllocRemember(void), gs_FreeRemember(void), gs_ModifyProp(void),
    gs_GetScreenData(void), gs_MoveWindowInFrontOf(void), gs_ZipWindow(void), gs_ScrollWindowRaster(void),
    gs_DoubleClick(void), gs_LockPubScreenList(void), gs_LockIBase(void), gs_ScreenToFront(void), gs_ScreenToBack(void),
    gs_ScreenDepth(void), gs_WBenchToFront(void), gs_WBenchToBack(void), gs_GetDefaultPubScreen(void),
    gs_SetDefaultPubScreen(void), gs_NextPubScreen(void), gs_SetWindowPointerA(void),
    gs_InitRequester(void), gs_Request(void), gs_EndRequest(void), gs_DisplayAlert(void);
static const u16 int_lvo[] = {
    ZL_intuition_CloseWindow, ZL_intuition_CurrentTime, ZL_intuition_DisplayBeep, ZL_intuition_ModifyIDCMP,
    ZL_intuition_OpenWindow, ZL_intuition_SetWindowTitles, ZL_intuition_SizeWindow, ZL_intuition_WindowLimits,
    ZL_intuition_BeginRefresh, ZL_intuition_EndRefresh, ZL_intuition_ActivateWindow, ZL_intuition_RefreshWindowFrame,
    ZL_intuition_ChangeWindowBox, ZL_intuition_LockPubScreen, ZL_intuition_UnlockPubScreen,
    ZL_intuition_OpenWindowTagList, ZL_intuition_GetScreenDrawInfo, ZL_intuition_FreeScreenDrawInfo,
    42, 438, 228, 444, 222, 432, 186, 174, 462, 468, 108, 114, 216, 330, 264, 702, 54, 192, 180, 144, 588, 594, 600,
    372, 348, 234, 168, 312, 306, 270, 60, 396, 408, 156, 426, 480, 504,
    798, 816, 102, 522, 528, 414, 420, 246, 252,     /* step (e) (16.5) */
    786, 342, 336, 582, 540, 534, 546,               /* step (f) (20.5) */
    138, 240, 120, ZL_intuition_DisplayAlert,        /* 22 */
    30 };                       /* OpenIntuition: Intuition is open, as AmigaOS has it (MemMon) */
static void (*const int_fn[])(void) = {
    gs_CloseWindow, gs_CurrentTime, gs_DisplayBeep, gs_ModifyIDCMP, gs_OpenWindow, gs_SetWindowTitles, gs_SizeWindow,
    gs_WindowLimits, gs_BeginRefresh, gs_EndRefresh, gs_ActivateWindow, gs_RefreshWindowFrame, gs_ChangeWindowBox,
    gs_LockPubScreen, gs_UnlockPubScreen, gs_OpenWindowTagList, gs_GetScreenDrawInfo, gs_FreeScreenDrawInfo,
    gs_AddGadget, gs_AddGList, gs_RemoveGadget, gs_RemoveGList, gs_RefreshGadgets, gs_RefreshGList, gs_OnGadget,
    gs_OffGadget, gs_ActivateGadget, gs_NewModifyProp, gs_DrawBorder, gs_DrawImage, gs_PrintIText, gs_IntuiTextLength,
    gs_SetMenuStrip, gs_ResetMenuStrip, gs_ClearMenuStrip, gs_OnMenu, gs_OffMenu, gs_ItemAddress, gs_EasyRequestArgs,
    gs_BuildEasyRequestArgs, gs_SysReqHandler, gs_FreeSysRequest, gs_AutoRequest, gs_ReportMouse, gs_MoveWindow,
    gs_WindowToFront, gs_WindowToBack, gs_SetPointer, gs_ClearPointer, gs_AllocRemember, gs_FreeRemember, gs_ModifyProp,
    gs_GetScreenData, gs_MoveWindowInFrontOf, gs_ZipWindow,
    gs_ScrollWindowRaster, gs_SetWindowPointerA, gs_DoubleClick, gs_LockPubScreenList, gs_lnop, gs_LockIBase, gs_lnop,
    gs_ScreenToBack, gs_ScreenToFront,
    gs_ScreenDepth, gs_WBenchToFront, gs_WBenchToBack, gs_GetDefaultPubScreen, gs_SetDefaultPubScreen, gs_NextPubScreen,
    gs_lnop, gs_InitRequester, gs_Request, gs_EndRequest, gs_DisplayAlert, gs_lnop };
extern void gs_SetDesignFontA(void), gs_ScaleGadgetRectA(void);
extern void gs_CreateGadgetA(void), gs_FreeGadgets(void), gs_GT_SetGadgetAttrsA(void), gs_CreateMenusA(void),
    gs_FreeMenus(void), gs_LayoutMenuItemsA(void), gs_LayoutMenusA(void), gs_GT_GetIMsg(void),
    gs_GT_ReplyIMsg(void), gs_GT_RefreshWindow(void), gs_GT_BeginRefresh(void), gs_GT_EndRefresh(void),
    gs_GT_FilterIMsg(void), gs_GT_PostFilterIMsg(void), gs_CreateContext(void), gs_DrawBevelBoxA(void),
    gs_GetVisualInfoA(void), gs_FreeVisualInfo(void), gs_GT_GetGadgetAttrsA(void);
static const u16 gt_lvo[] = { 30, 36, 42, 48, 54, 60, 66, 72, 78, 84, 90, 96, 102, 108, 114, 120, 126, 132, 174, 138, 144 };
static void (*const gt_fn[])(void) = { gs_CreateGadgetA, gs_FreeGadgets, gs_GT_SetGadgetAttrsA, gs_CreateMenusA,
    gs_FreeMenus, gs_LayoutMenuItemsA, gs_LayoutMenusA, gs_GT_GetIMsg,
    gs_GT_ReplyIMsg, gs_GT_RefreshWindow, gs_GT_BeginRefresh, gs_GT_EndRefresh,
    gs_GT_FilterIMsg, gs_GT_PostFilterIMsg, gs_CreateContext, gs_DrawBevelBoxA,
    gs_GetVisualInfoA, gs_FreeVisualInfo, gs_GT_GetGadgetAttrsA, gs_SetDesignFontA, gs_ScaleGadgetRectA };
extern void gs_TBeginIO(void), gs_TAbortIO(void), gs_TAddTime(void), gs_TSubTime(void), gs_TCmpTime(void),
    gs_TReadEClock(void), gs_TGetSysTime(void);
static const u16 tim_lvo[] = { 30, 36, 42, 48, 54, 60, 66 };
static void (*const tim_fn[])(void) = { gs_TBeginIO, gs_TAbortIO, gs_TAddTime, gs_TSubTime, gs_TCmpTime,
    gs_TReadEClock, gs_TGetSysTime };
_Static_assert(sizeof exec_lvo / 2 == sizeof exec_fn / sizeof exec_fn[0], "exec's table");
_Static_assert(sizeof gt_lvo / 2 == sizeof gt_fn / sizeof gt_fn[0], "gadtools' table");
_Static_assert(sizeof tim_lvo / 2 == sizeof tim_fn / sizeof tim_fn[0], "timer's table");
_Static_assert(sizeof dos_lvo / 2 == sizeof dos_fn / sizeof dos_fn[0], "dos's table");
_Static_assert(sizeof gfx_lvo / 2 == sizeof gfx_fn / sizeof gfx_fn[0], "graphics' table");
_Static_assert(sizeof int_lvo / 2 == sizeof int_fn / sizeof int_fn[0], "intuition's table");

/* a library base: slots x 6 bytes of jump table, then possize bytes of the base, from the arenas */
static u8 *base_new(const char *name, u32 slots, u32 possize, const u16 *lvo, void (*const *fn)(void), u32 n)
{
    u32 neg = slots * 6;
    u8 *m = (u8 *)gx_alloc(neg + possize, MEMF_PUBLIC | MEMF_CLEAR);
    if (!m)
        gx_die("starting", zwhy("out of memory"));
    u8 *b = m + neg;
    for (u32 i = 0; i < n; i++)
        if (lvo[i] > neg || lvo[i] % 6)
            gx_die(name, "a vector outside its jump table (the runtime's own table is wrong)");
    gx_jumptable(b, slots, lvo, fn, n);
    P8(b, ZO_Node_ln_Type) = NT_LIBRARY;
    P32(b, ZO_Node_ln_Name) = (u32)name;
    P16(b, ZO_Library_lib_NegSize) = (u16)neg;
    P16(b, ZO_Library_lib_PosSize) = (u16)possize;
    P16(b, ZO_Library_lib_Version) = 40;
    P16(b, ZO_Library_lib_Revision) = 1;
    P32(b, ZO_Library_lib_IdString) = (u32)"Zenix guest 40.1 (7.12.2026)";
    return b;
}

/* a device's or a resource's base on exec's list, where programs look for one by its name */
static u8 *listed(u8 *b, u8 type)
{
    P8(b, ZO_Node_ln_Type) = type;
    c_Enqueue((struct zlist *)(G.exec + (type == NT_DEVICE ? ZO_ExecBase_DeviceList : ZO_ExecBase_ResourceList)), (struct znode *)b);
    return b;
}
/* type: NT_DEVICE or NT_RESOURCE */
u8 *gx_base_new(const char *name, u8 type, u32 slots, u32 possize, const u16 *lvo, void (*const *fn)(void), u32 n)
{
    u8 *b = listed(base_new(name, slots, possize, lvo, fn, n), type);
    sys3(103, GUEST_CACHE_OP, 0, 0);    /* (made while the program runs: its jump table is new code) */
    return b;
}

static int name_is(const char *n, const char *lib)
{
    const char *p = n;
    for (const char *q = n; *q; q++)
        if (*q == ':' || *q == '/')
            p = q + 1;
    return !strcmp(p, lib);
}

/* a library the runtime knows by name from now on (its missing calls named; OpenLibrary finds it) */
int gx_lib_add(const char *name, u8 *base)
{
    if (G.nlib >= G_NMAX)
        return -1;
    libname[G.nlib] = name;
    G.lib[G.nlib++] = base;
    return 0;
}

/* ---- libraries from files (14.4): the runtime's own in /lib/zine/libs (loaded on demand), then the prefix's
 * LIBS: (native); InitResident makes them as exec does, their Open and Close vectors are called ---- */
static int nbuilt;                      /* G.lib[0 .. nbuilt-1] are built in; the rest came from files */
u32 gx_loadseg(const char *path, char *msg, u32 cap);
void gx_unloadseg(u32 seg);
extern void gx_missing(void);           /* gstub.S: "jsr gx_missing" in a slot stops with the slot's name */
static u32 ovl_node(u32 tab, u32 fh);
u32 g_LoadSeg(const char *name, u32 tab, u32 fh)
{
    char p[300], msg[200];
    if (!name)                          /* an overlay supervisor's node load (15.10) */
        return ovl_node(tab, fh);
    if (gx_path(name, p, sizeof p) < 0)
        return 0;
    u32 seg = gx_loadseg(p, msg, sizeof msg);
    if (!seg && !strstr(msg, "no such file"))
        gx_say("%s", msg);
    return seg;
}

void gx_boopsi_need(int fatal);
/* libraries of a real Workbench that drive hardware or need AmigaOS's own insides (23): not taken from there, the
 * program hears that it is not installed, as on a machine without the card */
static int wb_not(const char *bn)
{
    static const char *const no[] = { "68040.library", "68060.library", "680x0.library", "mmu.library", "bsdsocket.library",
                                      "Picasso96API.library", "cybergraphics.library", "cgxsystem.library", "poseidon.library",
                                      "openpci.library", "bcmpcie.library", "gic400.library", "ahi.library", "ixemul.library",
                                      "ixnet.library", "warp3d.library", "minigl.library", "setpatch.library" };
    for (u32 i = 0; i < sizeof no / sizeof no[0]; i++)
        if (name_is(bn, no[i]))
            return 1;
    return 0;
}
/* is a library of version v older than the program asks for? (said with ZINE_GDEBUG) */
static u32 old_want;                     /* ... the version then */
static int too_old(u32 v, const char *name, u32 ver)
{
    s16 want = (s16)ver;                /* (AmigaOS compares the low words, signed: LogicSim asks with an address in d0) */
    if (want > (s16)v && getenv("ZINE_GDEBUG"))
        gx_say("%s %u was asked for, this one is %u", name, (u32)(u16)want, v);
    if (want > (s16)v)
        old_want = (u16)want;
    return want > (s16)v;
}
/* the Workbench's datatypes.library finds a file's type in a list that AmigaOS's startup makes with C:AddDataTypes from
 * DEVS:DataTypes. The list is the guest's own, so it is made here, at the first call that needs it: a program that only
 * opens the library (ReAction's windows do) does not wait for it */
extern void gx_dtslot(void);            /* gstub.S */
static const u8 dt_lvo[] = { 36, 48 };  /* ObtainDataTypeA, NewDTObjectA */
static u32 dt_old[sizeof dt_lvo];
static u8 *dt_lib;
static void dt_slots(int first)
{
    for (u32 i = 0; i < sizeof dt_lvo; i++) {
        u8 *s = dt_lib - dt_lvo[i];
        if (first)
            dt_old[i] = P32(s, 2);
        P16(s, 0) = first ? 0x4EB9 : 0x4EF9, P32(s, 2) = first ? (u32)gx_dtslot : dt_old[i];
    }
    sys3(103, GUEST_CACHE_OP, 0, 0);
}
void gx_dtlist(void);
void gx_dtlist(void)
{
    extern s32 g_RunCommand(u32 seg, u32 stack, const char *args, u32 len);
    void g_UnLoadSeg(u32 seg);
    if (!dt_lib)
        return;
    dt_slots(0);
    dt_lib = 0;
    u32 seg = g_LoadSeg("C:AddDataTypes", 0, 0);
    if (!seg) {
        gx_say("no C:AddDataTypes in the Workbench folder: no data type is known");
        return;
    }
    static const char args[] = "REFRESH QUIET\n";
    /* it runs in the caller's process; one started from the desktop has no CLI, and the command would wait for a
     * Workbench's message: it is lent the guest's CLI and output */
    u8 *pr = ((u8 *)EXEC(ZO_ExecBase_ThisTask));
    u32 cli = P32(pr, ZO_Process_pr_CLI), cos = P32(pr, ZO_Process_pr_COS);
    if (!cli) {
        P32(pr, ZO_Process_pr_CLI) = (u32)G.cli >> 2;
        if (!cos)
            P32(pr, ZO_Process_pr_COS) = G.out_fh;
    }
    s32 r = g_RunCommand(seg, 8192, args, sizeof args - 1);
    P32(pr, ZO_Process_pr_CLI) = cli, P32(pr, ZO_Process_pr_COS) = cos;
    if (r)
        gx_say("C:AddDataTypes answered %d", r);
    g_UnLoadSeg(seg);
}
static u32 libseg[G_NMAX];              /* the libraries from files: their segments, for gx_in_lib */
static int nlibseg;
int gx_in_lib(u32 pc)
{
    for (int i = 0; i < nlibseg; i++)
        for (u32 s = libseg[i] << 2; s; s = P32(s, 0) << 2)
            if (pc >= s && pc < s - 4 + P32(s - 4, 0))
                return 1;
    return 0;
}
/* a library from a file: the runtime's own (/lib/zine/libs) first; when that is older than ver, or there is none, the
 * prefix's LIBS:, the user's Workbench last (23): a second one of the same name beside ours is fine */
/* the network's library gets the runtime's half (25) */
#define BS_ABI 1                        /* (as bsdsocket.c's: they ship together) */
static void bs_sleep(u8 *t, u32 at) { if (at) gx_sleeper(t, at); else gx_no_sleeper(t); }
static void bs_log(const char *s) { if (getenv("ZINE_GDEBUG")) gx_say("syslog: %s", s); }
static const struct { u32 abi; u32 (*now)(void); void (*sleeper)(u8 *, u32); void (*wake)(u8 *, u32); int (*alive)(u8 *);
                      const char *(*host)(char *); void (*log)(const char *); }
    bs_rt = { BS_ABI, gx_now, bs_sleep, gx_wake, gx_alive, zhostname, bs_log };
static void zs_say(const char *s) { gx_say("%s", s); }
int gx_desk(u16 *wh, u16 *pal);
void gx_uncover(u8 *ly);
static void bs_give(u8 *lib)
{
    gx_bs = (const struct bs_ops *)gx_libcall((u32)lib - 360, (u32)lib, 0, (u32)&bs_rt, 0, 0);
    if (gx_bs && gx_bs->abi != BS_ABI)
        gx_bs = 0;
    if (!gx_bs)
        gx_say("bsdsocket.library is not this runtime's: no network");
}
/* cybergraphics.library's drawing on BitMaps of a graphics card's kind (D137), where the display can show them */
const struct cx_ops *gx_cx;
static void cx_whole(void) { if (gx_covered) gx_uncover(0); }
static void cx_give(u8 *lib)
{
    static struct cx_rt cx_rt;
    struct dpycaps c;
    u16 wh[2], pal[16];
    memset(&c, 0, sizeof c);
    c.size = sizeof c;
    if (gx_desk(wh, pal) < 1 || dpy_call(DPY_CAPS, (u32)&c, 0, 0, 0) < 0 || !(c.flags & DPYCAP_PIXFMT))
        return;                         /* (no display, the chips' own, or an older one: as before, no modes) */
    cx_rt = (struct cx_rt){ CX_ABI, G.gfx, G.intui, zs_say, gx_drew_bm, cx_whole, gx_win_bm };
    gx_cx = (const struct cx_ops *)gx_libcall((u32)lib - 30, (u32)lib, 0, (u32)&cx_rt, 0, 0);
    if (gx_cx && gx_cx->abi != CX_ABI)
        gx_cx = 0;
    if (gx_cx)
        gx_desk_card();
}
static u8 lib_dead;                     /* lib_file: the file is there, but would not start (said) */
/* ours_only: 1 the runtime's own only, 2 a device of the program's or the prefix's (25.1) */
static u32 lib_file(const char *name, int ours_only, u32 ver)
{
    char p[300], msg[200];
    int own = 1, path = 0;
    const char *bn = name;
    for (const char *q = name; *q; q++)
        if (*q == ':' || *q == '/')
            bn = q + 1, path = 1;
    u32 seg = 0;
    msg[0] = 0;
    /* the Workbench's datatypes.library is the whole one (its classes, every format): before ours, which shows ILBM only */
    int whole = !path && !ours_only && name_is(bn, "datatypes.library") && gx_path("LIBS:datatypes.library", p, sizeof p) >= 0 &&
                gx_in_wb(p);
    if (!path && !whole && ours_only != 2) {      /* a plain name: the runtime's own first */
        snprintf(p, sizeof p, "/lib/zine/libs/%s", bn);
        seg = gx_loadseg(p, msg, sizeof msg);
        const u8 *ort = seg && !ours_only ? zr_romtag(seg) : 0;
        if (ort && too_old(ort[11], bn, ver))
            gx_unloadseg(seg), seg = 0, snprintf(msg, sizeof msg, "no such file");
    }
    if (!seg && (path || whole || ours_only == 2 || strstr(msg, "no such file")) && ours_only != 1) {   /* the prefix's LIBS: (a path: as given, a
                                                                          * relative one in LIBS:, as ramlib looks) */
        char an[160];
        own = 0;
        if (strchr(name, ':'))
            snprintf(an, sizeof an, "%s", name);
        else
            snprintf(an, sizeof an, "%s:%s", ours_only == 2 ? "DEVS" : "LIBS", name);
        int in = gx_path(an, p, sizeof p) >= 0 && !(gx_in_wb(p) && (ours_only == 2 || wb_not(bn)));
        if (in)
            seg = gx_loadseg(p, msg, sizeof msg);
        if (!seg && (!in || strstr(msg, "no such file")) && !strchr(name, ':') && gx_path(name, p, sizeof p) >= 0)
            in = 1, seg = gx_loadseg(p, msg, sizeof msg);       /* then the current folder's (23.23, as AmigaOS 3.2) */
        if (!in)
            return 0;
        if (!seg && strstr(msg, "no such file"))
            return 0;
    }
    if (!seg) {
        gx_say("%s", msg);
        return 0;
    }
    if (!own && (!strcmp(bn, "muimaster.library") || !strcmp(bn, "reqtools.library")))
        gx_boopsi_need(0);              /* MUI and reqtools use BOOPSI: loaded now, on the opening task's stack, not later
                                         * on some small task's (16.12); a failure here is said at the first BOOPSI call */
    const u8 *rt = zr_romtag(seg);
    if (nlibseg < G_NMAX)
        libseg[nlibseg++] = seg;
    u8 *lib = rt ? (u8 *)zr_init_file(rt, seg) : 0;
    if (!lib) {
        gx_say("%s: %s", p, rt ? "its initialisation failed" : "holds no RomTag: not a library");
        lib_dead = 1;
        gx_unloadseg(seg);
        return 0;
    }
    if (whole)
        dt_lib = lib, dt_slots(1);
    if (own) {                          /* our own tables: a vector 0 is a call not written yet (the stop line) */
        u32 neg = P16(lib, ZO_Library_lib_NegSize);
        for (u32 o = 6; o <= neg; o += 6)
            if (P16(lib, -(s32)o) == 0x4EF9 && P32(lib, -(s32)o + 2) == 0)
                P16(lib, -(s32)o) = 0x4EB9, P32(lib, -(s32)o + 2) = (u32)gx_missing;   /* (its slot + 6 back) */
        sys3(103, GUEST_CACHE_OP, 0, 0);
    }
    u32 n = strlen(bn) + 1;
    char *cp = (char *)gx_alloc(n, MEMF_PUBLIC);
    if (!cp || gx_lib_add(cp, lib) < 0) {
        gx_say("%s: more than %d libraries", bn, G_NMAX);
        return 0;
    }
    memcpy(cp, bn, n);
    if (own && name_is(bn, "bsdsocket.library"))
        bs_give(lib);
    if (own && !gx_cx && name_is(bn, "cybergraphics.library"))
        cx_give(lib);
    if (getenv("ZINE_GDEBUG"))
        gx_say("%s %u.%u loaded from %s", bn, P16(lib, ZO_Library_lib_Version), P16(lib, ZO_Library_lib_Revision), p);
    return (u32)lib;
}

/* a device of the runtime's own from a file (17.6), loaded once: OpenDevice's (gtimer.c) */
u32 gx_dev_file(const char *name)
{
    static const char *const ours[] = { "clipboard.device", "console.device", "gameport.device" };
    for (u32 k = 0; k < sizeof ours / sizeof ours[0]; k++) {
        if (!name_is(name, ours[k]))
            continue;                   /* (only our devices: a library's name is never taken for one) */
        for (int i = 0; i < G.nlib; i++)
            if (name_is(ours[k], libname[i]))
                return (u32)G.lib[i];
        return lib_file(ours[k], 1, 0);
    }
    /* a device in a file (25.1: DCTelnet's ibmcon.device): from DEVS: or the path given, never a real Workbench's (those
     * drive the chips) */
    const char *b = name;
    for (const char *q = name; *q; q++)
        if (*q == ':' || *q == '/')
            b = q + 1;
    u32 n = strlen(b);
    if (n < 8 || strcmp(b + n - 7, ".device"))
        return 0;
    for (int i = 0; i < G.nlib; i++)
        if (name_is(b, libname[i]))
            return i == G_TIMER ? 0 : (u32)G.lib[i];
    return lib_file(name, 2, 0);
}

static u8 said_lib[8];
int gx_zine_pid;
char gx_gone[64];                       /* the last library, class or font (gdos.c) that was not found */
static char gone_before[64];            /* the one before it, of another name */
static const char *base_name(const char *p)
{
    for (const char *q = p; *q; q++)
        if (*q == ':' || *q == '/')
            p = q + 1;
    return p;
}
/* a program that ends by a fault cannot say what it missed: zine, which waits for it, finds the name in a file of T:'s, there
 * from the first miss until a window or a screen comes (as gexec.c's detach.PID) */
static u8 gone_file;
static u8 had_scr;                      /* a screen was asked for (zscreen.library alone may be there for its layers) */
static u8 seen;                         /* the first window or screen came */
static u32 miss_at;                     /* when gx_gone was missed */
u8 gx_used;                             /* gintui.c: a key, a button, a menu or a close came for the program */
void gx_gone_tell(void)
{
    char f[300];
    int put = gx_gone[0] && !gx_had_win && !had_scr;
    if (gx_zine_pid <= 0 || (!put && !gone_file))
        return;
    snprintf(f, sizeof f, "%s/gone.%d", gx_tdir(), gx_zine_pid);
    sys_unlink(f);
    gone_file = 0;
    int fd = put ? sys_open(f, O_WRONLY | O_CREAT | O_EXCL) : -1;
    if (fd >= 0)
        gone_file = 1, sys_write(fd, gx_gone, strlen(gx_gone)), sys_close(fd);
}
/* the first window or screen: what was missed before it the program did without; only what it misses from here on can be
 * why it gives up again at once */
void gx_seen(void)
{
    if (!seen)
        seen = 1, gx_gone[0] = gone_before[0] = 0;
    gx_gone_tell();
}
/* the same library or file: without the version wanted ("NAME.library 9", one too old was there) */
static int same_gone(const char *a, const char *b)
{
    for (; *a && *a == *b; a++, b++)
        ;
    return (!*a || *a == ' ') && (!*b || *b == ' ');
}
/* what zine add takes (prefix.c's list): some look for a key or a module of their own through OpenLibrary (Triton's
 * s:triton.key), and nobody can be asked for that */
static int addable(const char *b)
{
    static const char ends[][12] = { ".library", ".class", ".device", ".gadget", ".image", ".datatype", ".mcc", ".mcp",
                                      ".mui", ".font" };
    u32 n = strlen(b);
    for (u32 i = 0; i < sizeof ends / sizeof ends[0]; i++)
        if (n > strlen(ends[i]) && name_is(b + n - strlen(ends[i]), ends[i]))
            return 1;
    return 0;
}
static void miss(const char *name, u32 ver)
{
    if (lib_dead || !addable(base_name(name)))
        return;
    if (!same_gone(base_name(name), base_name(gx_gone)))
        memcpy(gone_before, gx_gone, sizeof gx_gone);
    snprintf(gx_gone, sizeof gx_gone, ver ? "%.56s %u" : "%s", name, ver);
    miss_at = gx_now();
    gx_gone_tell();
}
void gx_miss(const char *name) { miss(name, 0); }
/* found after all, in another folder (MUI looks for a class in three): the one missed before it counts again (24) */
static void gone_not(const char *name)
{
    const char *b = base_name(name);
    if (same_gone(b, base_name(gone_before)))
        gone_before[0] = 0;
    if (same_gone(b, base_name(gx_gone)))
        memcpy(gx_gone, gone_before, sizeof gx_gone), gone_before[0] = 0, gx_gone_tell();
}
static u32 open_lib(const char *name, u32 ver);
u32 g_OpenLibrary(const char *name, u32 ver)
{
    u32 lib = name ? open_lib(name, ver) : 0;
    if (lib && gx_gone[0])
        gone_not(name);
    return lib;
}
static u32 open_lib(const char *name, u32 ver)
{
    old_want = 0, lib_dead = 0;
    for (int i = 0; i < G.nlib; i++)
        if (i != G_TIMER && name_is(name, libname[i])) {   /* (timer.device: OpenDevice's) */
            if (too_old(P16(G.lib[i], ZO_Library_lib_Version), libname[i], ver)) {
                if (i < nbuilt)         /* (exec, dos, intuition...: there is no other) */
                    return 0;
                continue;
            }
            trace_lib(i);
            if (i == 3)
                gx_intui_opened();
            if (i >= nbuilt)            /* from a file: its own Open vector */
                return gx_libcall((u32)G.lib[i] - 6, (u32)G.lib[i], ver, 0, 0, 0);
            P16(G.lib[i], ZO_Library_lib_OpenCnt)++;
            return (u32)G.lib[i];
        }
    /* a library a program made and added itself (MakeLibrary, AddLibrary: OpenMUI's graphics helpers, 16.5) */
    for (struct znode *n = ((struct zlist *)(G.exec + ZO_ExecBase_LibList))->head; n && n->succ; n = n->succ) {
        const char *ln = (const char *)P32(n, ZO_Node_ln_Name);
        int known = 0;
        for (int i = 0; i < G.nlib; i++)
            known |= (u8 *)n == G.lib[i];
        if (!known && ln && name_is(name, ln) && ver <= P16(n, ZO_Library_lib_Version))
            return gx_libcall((u32)n - 6, (u32)n, ver, 0, 0, 0);
    }
    {
        u32 lib = lib_file(name, 0, ver);
        if (!lib && base_name(name) != name) {  /* "libs/diskfont.library", no such file: AmigaOS gives the one in memory */
            char p[300];
            struct ustat st;
            snprintf(p, sizeof p, "/lib/zine/libs/%s", base_name(name));
            if (sys_stat(p, &st) >= 0)          /* (none of ours by that name: nothing to say, d57 29.29) */
                lib = lib_file(base_name(name), 1, ver);
        }
        if (lib && G.lib[G.nlib - 1] == (u8 *)lib)
            trace_lib(G.nlib - 1);
        if (lib && too_old(P16(lib, ZO_Library_lib_Version), name, ver)) {
            miss(name, old_want);
            return 0;
        }
        if (lib)
            return gx_libcall(lib - 6, lib, ver, 0, 0, 0);
    }
    if (probe < 0)
        probe = getenv("ZINE_GPROBE") != 0;
    if (probe) {                        /* every call into it said */
        const char *b = name;
        for (const char *q = name; *q; q++)
            if (*q == ':' || *q == '/')
                b = q + 1;
        u32 n = strlen(b) + 1;
        char *cp = (char *)gx_alloc(n, MEMF_PUBLIC);
        u8 *base = cp ? base_new(cp, 200, 64, 0, 0, 0) : 0;
        if (base && gx_lib_add(cp, base) == 0) {
            memcpy(cp, b, n);
            gx_say("%s opened as a probe (ZINE_GPROBE)", cp);
            return (u32)base;
        }
    }
    miss(name, old_want);
    static const char *const later[] = { "asl.library", "diskfont.library", "locale.library",
                                         "reqtools.library" };
    for (u32 i = 0; i < sizeof later / sizeof later[0]; i++)
        if (name_is(name, later[i]) && !said_lib[i]++)
            gx_say("%s is not in guest mode yet (opened as missing)", later[i]);
    if (name_is(name, "muimaster.library") && !said_lib[7]++)    /* neither the prefix's nor the package's (17.2) */
        gx_say("muimaster.library: not found (zpkg -S openmui installs OpenMUI)");
    return 0;
}
u32 g_OldOpenLibrary(const char *name) { return g_OpenLibrary(name, 0); }
void g_CloseLibrary(u8 *b)
{
    for (int i = 0; b && i < G.nlib; i++)
        if (b == G.lib[i] && i >= nbuilt)       /* its own Close (a delayed expunge's answer kept: it stays) */
            gx_libcall((u32)b - 12, (u32)b, 0, 0, 0, 0);
        else if (b == G.lib[i] && P16(b, ZO_Library_lib_OpenCnt))
            P16(b, ZO_Library_lib_OpenCnt)--;
    if (b && gx_bs)
        gx_bs->close(b);                /* (an opener's own base: 25) */
}

/* ---- BOOPSI on demand (16.4): intuition's object functions start as "jsr gx_boopsi"; the first call loads the runtime's
 * own boopsi.library, gives it the runtime's half (zb_setup) and copies its vectors into these slots ---- */
extern void gx_boopsi(void);
static const u16 bo_lvo[] = { 636, 642, 648, 654, 660, 666, 678, 684, 708, 714, 810, 558, 564, 570, 618, 624, 630 };
void gx_post_tags(u8 *w, const u32 *tags, u32 code, u32 qual);   /* gintui.c: IDCMP_IDCMPUPDATE, a copy of tags */
int gx_ginfo(u8 *w, u8 *req, u8 *gad, u8 *gi);          /* ggad.c: a GadgetInfo for a gadget in a window */
u8 *gx_dri(void);                                       /* gintui.c: the public screen's DrawInfo */
static struct { u32 abi; void (*post)(u8 *, const u32 *, u32, u32); int (*ginfo)(u8 *, u8 *, u8 *, u8 *); u8 *(*dri)(void); } bo_rt;
#define BO_ABI 2                        /* the runtime's half as boopsi.library expects it (they ship together) */
void gx_boopsi_need(int fatal)
{
    static int done, busy;
    if (done || busy)
        return;
    busy = 1;                           /* (its own start never comes back through these slots) */
    u32 lib = lib_file("boopsi.library", 1, 0);
    if (lib)
        lib = gx_libcall(lib - 6, lib, 0, 0, 0, 0);             /* its Open */
    bo_rt.abi = BO_ABI, bo_rt.post = gx_post_tags, bo_rt.ginfo = gx_ginfo, bo_rt.dri = gx_dri;
    static int setup;                   /* (a library that loaded but refused zb_setup is not loaded twice) */
    if (!lib || (!setup && !gx_libcall(lib - 132, lib, 0, (u32)&bo_rt, 0, 0))) {
        busy = 0;
        if (!fatal)
            return;
        dprintf(2, "zine: %s uses BOOPSI, and /lib/zine/libs/boopsi.library could not be loaded (or is not this "
                "runtime's)\n", G.name);
        sys_exit(3);
    }
    setup = 1;
    for (u32 i = 0; i < sizeof bo_lvo / 2; i++)
        memcpy(G.intui - bo_lvo[i], (u8 *)lib - 30 - 6 * i, 6);
    trace_slots(G.intui);
    sys3(103, GUEST_CACHE_OP, 0, 0);
    done = 1;
}
/* ---- console windows on demand (19.4): zcon.library loaded at the first CON:/RAW:, given the runtime's half ---- */
#define ZC_ABI 4                        /* (as zcon.c's: they ship together) */
static void zc_brk(u32 m) { gx_brk |= m; }
static void zc_say(const char *s) { gx_say("%s", s); }
void g_CloseWindow(u8 *w);
static int zc_win(u32 w, int close)     /* (29.27) */
{
    if (!gx_gw_of((u8 *)w))
        return 0;
    if (close)
        g_CloseWindow((u8 *)w);
    return 1;
}
static const struct { u32 abi; void (*pump)(void); int (*dpy_port)(void); void (*brk)(u32); void (*say)(const char *);
                      int (*win)(u32, int); }
    zc_rt = { ZC_ABI, gx_pump_now, gx_dpy_port, zc_brk, zc_say, zc_win };
const struct zc_ops *gx_zc;
const struct zc_ops *gx_zcon(void)
{
    static int tried;
    if (gx_zc || tried++)
        return gx_zc;
    u32 lib = lib_file("zcon.library", 1, 0);
    if (lib)
        lib = gx_libcall(lib - 6, lib, 0, 0, 0, 0);             /* its Open */
    const struct zc_ops *o = lib ? (const struct zc_ops *)gx_libcall(lib - 30, lib, 0, (u32)&zc_rt, 0, 0) : 0;
    if (!o || o->abi != ZC_ABI)
        gx_say("/lib/zine/libs/zcon.library could not be loaded (or is not this runtime's): CON: is the terminal");
    else
        gx_zc = o;
    return gx_zc;
}

/* ---- custom screens on demand (20.4): their intuition and graphics slots start as "jsr gx_zscreen"; the first call
 * loads zscreen.library, gives it the runtime's half and copies its vectors (-36 on) into those slots ---- */
extern void gx_zscreen(void);
static const u16 zs_ilvo[] = { 198, 66, 612, 282, 552, 378, 384, 390, 474, 162, 792, 768, 774, 780 };
static const u16 zs_glvo[] = { 792, 798, 726, 732, 756, 1050, 588, 966, 972, 942, 594, 372, 378, 366, 546, 540, 408, 414, 420, 426 };
#define ZS_NI (sizeof zs_ilvo / 2)
#define ZS_NG (sizeof zs_glvo / 2)
const struct zs_ops *gx_zs;
void gx_event(const struct dpyev *e);   /* gintui.c */
int gx_desk(u16 *wh, u16 *pal);
u8 *gx_wb(void);
static int zs_dpy(int t, u32 a0, u32 a1, u32 a2, u32 a3)
{
    if (!had_scr && (t == DPY_SCREEN || t == DPY_WIN_NEW))
        had_scr = 1, gx_seen();
    return dpy_call(t, a0, a1, a2, a3);
}
static void zs_free(u32 p, u32 n) { zx_FreeMem(p, n); }
static struct zs_rt zs_rt;
void gx_way_read(struct zs_rt *r);      /* gscreen.c (22.8) */
void gx_way_keep(int way);
static void zs_need(void)
{
    static int tried;
    if (gx_zs || tried++)
        return;
    u32 lib = lib_file("zscreen.library", 1, 0);
    if (lib)
        lib = gx_libcall(lib - 6, lib, 0, 0, 0, 0);             /* its Open */
    zs_rt = (struct zs_rt){ ZS_ABI, G.gfx, G.intui, zs_dpy, gx_event, gx_chip_region, zs_free, zs_say, gx_desk, gx_wb,
                            gx_now, getenv("ZINE_GDEBUG") != 0, 0, 0xFFFF, 0, 0, 0, gx_way_keep, G.name,
                            gx_canvas_at, gx_cover, &gx_cx };
    gx_way_read(&zs_rt);
    const struct zs_ops *o = lib ? (const struct zs_ops *)gx_libcall(lib - 30, lib, 0, (u32)&zs_rt, 0, 0) : 0;
    if (!o || o->abi != ZS_ABI) {
        dprintf(2, "zine: %s called a screen or display function, and /lib/zine/libs/zscreen.library could not be "
                "loaded (or is not this runtime's)\n", G.name);
        sys_exit(3);
    }
    for (u32 i = 0; i < ZS_NI; i++)
        memcpy(G.intui - zs_ilvo[i], (u8 *)lib - 36 - 6 * i, 6);
    for (u32 i = 0; i < ZS_NG; i++)
        memcpy(G.gfx - zs_glvo[i], (u8 *)lib - 36 - 6 * (ZS_NI + i), 6);
    sys3(103, GUEST_CACHE_OP, 0, 0);
    gx_zs = o;
    gx_watch();
}
/* graphics' GELs on demand (23.24): zgels.library's vectors, their slots loaded as the screens' are */
static const u16 gl_glvo[] = { 96, 102, 108, 114, 120, 126, 132, 138, 144, 150, 156, 162, 168, 174, 600 };
#define GL_N (sizeof gl_glvo / 2)
static int gl_slot(const u8 *base, u32 off)
{
    for (u32 i = 0; base == G.gfx && i < GL_N; i++)
        if (off == gl_glvo[i])
            return 1;
    return 0;
}
static void gl_vsprites(u8 *vp, u8 **v, u32 n)
{
    if (gx_zs)                          /* (without a screen of its own there is nothing they could be shown on) */
        gx_zs->vsprites(vp, v, n);
}
static void gl_need(void)
{
    static struct zgels_rt rt;
    static int tried;
    if (tried++)
        return;
    rt = (struct zgels_rt){ ZGELS_ABI, G.gfx, gl_vsprites };
    u32 lib = lib_file("zgels.library", 1, 0);
    if (lib)
        lib = gx_libcall(lib - 6, lib, 0, 0, 0, 0);             /* its Open */
    if (!lib || !gx_libcall(lib - 30, lib, 0, (u32)&rt, 0, 0)) {
        dprintf(2, "zine: %s called a GELs function, and /lib/zine/libs/zgels.library could not be loaded (or is not this "
                "runtime's)\n", G.name);
        sys_exit(3);
    }
    for (u32 i = 0; i < GL_N; i++)
        memcpy(G.gfx - gl_glvo[i], (u8 *)lib - 36 - 6 * i, 6);
    sys3(103, GUEST_CACHE_OP, 0, 0);
}
/* gstub.S's gx_zscreen: ret is the slot + 6 (in intuition's or graphics' table) */
static int zs_slot(u8 *base, u32 off)
{
    const u16 *l = base == G.intui ? zs_ilvo : zs_glvo;
    u32 n = base == G.intui ? ZS_NI : ZS_NG;
    for (u32 i = 0; i < n; i++)
        if (off == l[i])
            return 1;
    return 0;
}
void gx_zscreen_load(u32 ret);
void gx_zscreen_load(u32 ret)
{
    u32 slot = ret - 6;
    if (slot < (u32)G.gfx && gl_slot(G.gfx, (u32)G.gfx - slot)) {
        gl_need();
        return;
    }
    u32 ni = P16(G.intui, ZO_Library_lib_NegSize), ng = P16(G.gfx, ZO_Library_lib_NegSize);
    if (!((slot < (u32)G.intui && slot >= (u32)G.intui - ni && zs_slot(G.intui, (u32)G.intui - slot)) ||
          (slot < (u32)G.gfx && slot >= (u32)G.gfx - ng && zs_slot(G.gfx, (u32)G.gfx - slot)))) {
        dprintf(2, "zine: %s called a screen function through an old vector (from %x)\n", G.name, ret);
        sys_exit(3);
    }
    zs_need();
}

/* SetFunction(library a1, offset a0, new d0) (-420, 17.7): the slot made a jmp to the new code, the old target given
 * back; a BOOPSI slot of intuition's patched before its first call loads boopsi.library first, so the answer is its
 * real vector and not the loader's stub */
u32 g_SetFunction(u8 *lib, s32 off, u32 fn)
{
    if (!lib || (s16)off >= 0 || -(s16)off > P16(lib, ZO_Library_lib_NegSize) || (s16)off % 6)
        return 0;
    if (lib == G.intui)
        for (u32 i = 0; i < sizeof bo_lvo / 2; i++)
            if ((s16)off == -(s32)bo_lvo[i])
                gx_boopsi_need(1);
    if ((lib == G.intui || lib == G.gfx) && zs_slot(lib, (u32)-(s16)off))
        zs_need();
    if (gl_slot(lib, (u32)-(s16)off))
        gl_need();                      /* (a slot patched before its first call: its real vector first) */
    u8 *slot = lib + (s16)off;
    u32 old = P32(slot, 2);
    if (old == (u32)gx_trace) {         /* (a traced call's own target; the new one is not traced) */
        for (int i = 0; i < G_NMAX; i++)
            if (gtr[i].base == lib)
                old = gtr[i].to[-(s16)off / 6];
    } else if (P16(slot, 0) != 0x4EF9 && old != (u32)gx_missing)
        old = (u32)slot;                /* (a loader's "jsr": the slot itself) */
    else if (P16(slot, 0) != 0x4EF9) {       /* a call guest mode lacks: a stub that stops as the call it is (the slot itself
                                         * would be the new function: AMOS's LoadView then called itself for ever) */
        extern void gx_missing_old(void);
        u32 t = gx_alloc(10, MEMF_PUBLIC);
        if (t)
            P16(t, 0) = 0x4EB9, P32(t, 2) = (u32)gx_missing_old, P32(t, 6) = (u32)slot, old = t;
    }
    P16(slot, 0) = 0x4EF9, P32(slot, 2) = fn;
    P8(lib, ZO_Library_lib_Flags) |= 2;  /* LIBF_CHANGED */
    sys3(103, GUEST_CACHE_OP, 0, 0);
    return old;
}
/* gstub.S's gx_boopsi: ret is the slot + 6; a slot's old contents called through a pointer kept from before (a
 * SetFunction's answer) would come from elsewhere: said and stopped instead of jumping into nothing */
void gx_boopsi_load(u32 ret);
void gx_boopsi_load(u32 ret)
{
    u32 off = (u32)G.intui - (ret - 6), ok = 0;
    for (u32 i = 0; i < sizeof bo_lvo / 2; i++)
        ok |= off == bo_lvo[i];
    if (!ok) {
        dprintf(2, "zine: %s called intuition's BOOPSI through an old vector (from %x)\n", G.name, ret);
        sys_exit(3);
    }
    gx_boopsi_need(1);
}

/* graphics' public fields and its monitor (d57 23.15): what programs read of GfxBase to know PAL from NTSC and the screen's
 * size, and the machine's own MonitorSpec on its MonitorList (GetDisplayInfoData's Mspc too), measured on AmigaOS 3.2.1 */
#define GB_CURRENT_MONITOR 380
#define GB_MONITORLIST 384
#define GB_DEFAULT_MONITOR 398
#define GB_MONITORLISTSEM 402
static void gfx_facts(void)
{
    extern void gs_lzero(void), g_InitSemaphore(u8 *s);
    static u8 ms[160], sem[46];
    u8 *g = G.gfx;
    long i = sys_console(CON_MODE, CONM_INFO);
    int ntsc = i > 0 && (i & CONM_NTSC) && !(i & CONM_PAL), rows = ntsc ? 262 : 312, first = ntsc ? 21 : 29;
    P16(g, ZO_GfxBase_DisplayFlags) = ntsc ? 1 : 0x14;                  /* NTSC, or PAL and REALLY_PAL */
    if (i > 0 && (i & CONMI_AGA))
        P8(g, ZO_GfxBase_ChipRevBits0) = 0x1F;                          /* (what SetChipRev answers) */
    P16(g, ZO_GfxBase_MaxDisplayRow) = (u16)(rows - 1), P16(g, ZO_GfxBase_MaxDisplayColumn) = 455;
    P16(g, ZO_GfxBase_NormalDisplayRows) = ntsc ? 200 : 256, P16(g, ZO_GfxBase_NormalDisplayColumns) = 640;
    P16(g, ZO_GfxBase_NormalDPMX) = 1226, P16(g, ZO_GfxBase_NormalDPMY) = ntsc ? 1015 : 1299;
    P16(g, ZO_GfxBase_MicrosPerLine) = 16285, P16(g, ZO_GfxBase_MinDisplayColumn) = 93;
    P8(ms, 8) = 18, P32(ms, 10) = (u32)(ntsc ? "ntsc.monitor" : "pal.monitor"), P8(ms, 14) = 2, P8(ms, 15) = 4;
    P16(ms, 24) = 2, P32(ms, 26) = P32(ms, 30) = 16;                    /* ms_Flags, ratioh, ratiov */
    P16(ms, 34) = (u16)rows, P16(ms, 36) = 226, P16(ms, 38) = 455, P16(ms, 40) = ntsc ? 0 : 0x20;
    P16(ms, 42) = (u16)first, P16(ms, 48) = 1, P16(ms, 62) = 9;         /* min_row, ms_OpenCount, ms_xoffset */
    P16(ms, 66) = 93, P16(ms, 68) = (u16)first, P16(ms, 70) = 135, P16(ms, 72) = ntsc ? 62 : 56;    /* ms_LegalView */
    P16(ms, 82) = 93;                   /* DeniseMinDisplayColumn */
    static const u8 fn[] = { 50, 54, 58, 74, 78, 148, 152, 156 };       /* its functions: they answer 0 */
    for (u32 k = 0; k < sizeof fn; k++)
        P32(ms, fn[k]) = (u32)gs_lzero;
    zl_new((struct zlist *)(ms + 88), 0);
    g_InitSemaphore(ms + 102), g_InitSemaphore(sem);
    zl_new((struct zlist *)(g + GB_MONITORLIST), 0);
    c_AddTail((struct zlist *)(g + GB_MONITORLIST), (struct znode *)ms);
    P32(g, GB_CURRENT_MONITOR) = P32(g, GB_DEFAULT_MONITOR) = (u32)ms, P32(g, GB_MONITORLISTSEM) = (u32)sem;
}

static void bases(void)
{
    /* ExecBase: 152 slots (up to -912, the NDK 3.2's exec_lib.fd), its lists, the attributes the kernel reported */
    static struct zlist boot;           /* the first arena's header, before ExecBase exists */
    G.exec = base_new(libname[0], 152, ZO_ExecBase_SIZEOF, exec_lvo, exec_fn, sizeof exec_lvo / 2);
    static const u16 lists[] = { ZO_ExecBase_MemList, ZO_ExecBase_ResourceList, ZO_ExecBase_DeviceList,
                                 ZO_ExecBase_IntrList, ZO_ExecBase_LibList, ZO_ExecBase_PortList,
                                 ZO_ExecBase_TaskReady, ZO_ExecBase_TaskWait, ZO_ExecBase_SemaphoreList };
    static const u8 ltype[] = { NT_MEMORY, NT_RESOURCE, NT_DEVICE, NT_INTERRUPT, NT_LIBRARY, NT_MSGPORT, NT_TASK,
                                NT_TASK, 15 };
    for (u32 i = 0; i < sizeof lists / 2; i++)
        zl_new((struct zlist *)(G.exec + lists[i]), ltype[i]);
    (void)boot;
    struct zlist *ml = (struct zlist *)(G.exec + ZO_ExecBase_MemList);
    for (struct znode *n; (n = (struct znode *)c_RemHead(zm_list));)
        c_Enqueue(ml, n);
    zm_list = ml;
    gx_mem_show();
    P16(G.exec, ZO_ExecBase_SoftVer) = 40;
    P8(G.exec, ZO_ExecBase_IDNestCnt) = 0xFF;
    P8(G.exec, ZO_ExecBase_TDNestCnt) = 0xFF;
    P16(G.exec, ZO_ExecBase_Quantum) = 4;
    P8(G.exec, ZO_ExecBase_VBlankFrequency) = 50;
    P8(G.exec, ZO_ExecBase_PowerSupplyFrequency) = 50;
    P32(G.exec, ZO_ExecBase_ex_EClockFrequency) = 709379;
    P32(G.exec, ZO_ExecBase_ChkBase) = ~(u32)G.exec ^ 1;   /* deliberately wrong: no reset believes it (3.4) */
    G.dos = base_new(libname[1], 170, ZO_DosLibrary_SIZEOF, dos_lvo, dos_fn, sizeof dos_lvo / 2);
    G.gfx = base_new(libname[2], 180, ZO_GfxBase_SIZEOF, gfx_lvo, gfx_fn, sizeof gfx_lvo / 2);
    G.intui = base_new(libname[3], 202, 112, int_lvo, int_fn, sizeof int_lvo / 2);
    /* the end of 1.3's IntuitionBase, its own copies of the bases: programs of 1990 take graphics from there (23.47) */
    P32(G.intui, 96) = (u32)G.exec, P32(G.intui, 100) = (u32)G.gfx;
    for (u32 i = 0; i < sizeof bo_lvo / 2; i++)
        P16(G.intui, -(s32)bo_lvo[i]) = 0x4EB9, P32(G.intui, -(s32)bo_lvo[i] + 2) = (u32)gx_boopsi;
    for (u32 i = 0; i < ZS_NI; i++)     /* custom screens on demand (20.4) */
        P16(G.intui, -(s32)zs_ilvo[i]) = 0x4EB9, P32(G.intui, -(s32)zs_ilvo[i] + 2) = (u32)gx_zscreen;
    for (u32 i = 0; i < ZS_NG; i++)
        P16(G.gfx, -(s32)zs_glvo[i]) = 0x4EB9, P32(G.gfx, -(s32)zs_glvo[i] + 2) = (u32)gx_zscreen;
    for (u32 i = 0; i < GL_N; i++)      /* the GELs (23.24) */
        P16(G.gfx, -(s32)gl_glvo[i]) = 0x4EB9, P32(G.gfx, -(s32)gl_glvo[i] + 2) = (u32)gx_zscreen;
    G.lib[0] = G.exec, G.lib[1] = G.dos, G.lib[2] = G.gfx, G.lib[3] = G.intui;
    extern const struct { s16 lib; u16 lvo; u32 fn; } gx_more[];       /* 22.7: the further calls (gmore.S) */
    for (u32 i = 0; gx_more[i].lib >= 0; i++)
        P16(G.lib[gx_more[i].lib], -(s32)gx_more[i].lvo) = 0x4EF9,
        P32(G.lib[gx_more[i].lib], -(s32)gx_more[i].lvo + 2) = gx_more[i].fn;
    /* step (b) (13.3): utility, gadtools, the six math libraries (shared with take-over: butil.c, bmath.c, zlibx.i),
     * timer.device */
    extern const u16 zu_ut_lvo[], zu_ut_n;
    extern void (*const zu_ut_fn[])(void);
    struct zb_mlib { const char *name; u16 slots; const u16 *lvo; void (*const *fn)(void); u16 n; };
    extern const struct zb_mlib zb_mlibs[6];
    extern u8 *gx_timer;
    G.lib[4] = base_new(libname[4], 76, 64, zu_ut_lvo, zu_ut_fn, zu_ut_n);
    {                                   /* the guest's own tag calls beside the shared ones (gutil.c, 16.5) */
        extern void gs_FilterTagChanges(void), gs_MapTags(void), gs_RefreshTagItemClones(void), gs_FilterTagItems(void),
            gs_ApplyTagChanges(void), gs_AddNamedObject(void), gs_AllocNamedObjectA(void), gs_AttemptRemNamedObject(void),
            gs_FindNamedObject(void), gs_FreeNamedObject(void), gs_NamedObjectName(void), gs_ReleaseNamedObject(void),
            gs_RemNamedObject(void), gs_VSNPrintf(void), gs_Strncpy(void), gs_Strncat(void), gs_SDivMod64(void),
            gs_UDivMod64(void), gs_PackStructureTags(void), gs_UnpackStructureTags(void);
        static const u16 ul[] = { 54, 60, 84, 96, 186, 222, 228, 234, 240, 246, 252, 258, 264, 312, 438, 444, 450, 456, 210, 216 };
        void (*const uf[])(void) = { gs_FilterTagChanges, gs_MapTags, gs_RefreshTagItemClones, gs_FilterTagItems,
                                     gs_ApplyTagChanges, gs_AddNamedObject, gs_AllocNamedObjectA,
                                     gs_AttemptRemNamedObject, gs_FindNamedObject, gs_FreeNamedObject,
                                     gs_NamedObjectName, gs_ReleaseNamedObject, gs_RemNamedObject, gs_VSNPrintf,
                                     gs_Strncpy, gs_Strncat, gs_SDivMod64, gs_UDivMod64,
                                     gs_PackStructureTags, gs_UnpackStructureTags };
        P16(G.lib[4], ZO_Library_lib_Version) = 47;     /* all of AmigaOS 3.2's calls are there (gname.c, 23.1) */
        for (u32 i = 0; i < sizeof ul / sizeof ul[0]; i++)
            P16(G.lib[4], -(s32)ul[i]) = 0x4EF9, P32(G.lib[4], -(s32)ul[i] + 2) = (u32)uf[i];
    }
    G.lib[5] = base_new(libname[5], 29, 64, gt_lvo, gt_fn, sizeof gt_lvo / 2);
    for (int i = 0; i < 6; i++)
        G.lib[6 + i] = base_new(libname[6 + i], zb_mlibs[i].slots, 64, zb_mlibs[i].lvo, zb_mlibs[i].fn, zb_mlibs[i].n);
    G.lib[12] = gx_timer = base_new(libname[12], 11, 64, tim_lvo, tim_fn, sizeof tim_lvo / 2);
    listed(gx_timer, NT_DEVICE);
    G.nlib = G_NLIB;
    /* step (c) (14.3): layers.library, small: the clip region and the locks as counters */
    extern void gs_NewLayerInfo(void), gs_DisposeLayerInfo(void), gs_InitLayers(void), gs_CreateUpfront(void),
        gs_CreateBehind(void), gs_DeleteLayer(void), gs_WhichLayer(void), gs_InstallLayerHook(void),
        gs_DoHookClipRects(void), gs_UpfrontHook(void), gs_BehindHook(void), gs_ScrollLayer(void), gs_InstallLayerInfoHook(void), gs_LockAll(void);       /* (the program's own layers, 22.18) */
    static const u16 ly_lvo[] = { 174, 96, 102, 120, 138, 108, 114, 78, 84, 144, 150, 30, 36, 42, 90, 132, 156, 162, 222, 228, 234, 240, 198, 216,
                                  186, 192, 72, 204 };
    static void (*const ly_fn[])(void) = { gs_InstallClipRegion, gs_LockAll, gs_lnop, gs_LockAll, gs_lnop, gs_LockAll, gs_lnop,
                                           gs_ltrue, gs_lnop, gs_NewLayerInfo, gs_DisposeLayerInfo, gs_InitLayers,
                                           gs_CreateUpfront, gs_CreateBehind, gs_DeleteLayer, gs_WhichLayer, gs_ltrue,
                                           gs_lnop, gs_lnop, gs_ltrue, gs_ltrue, gs_ltrue,    /* (V45: 23.2) */
                                           gs_InstallLayerHook, gs_DoHookClipRects, gs_UpfrontHook, gs_BehindHook, gs_ScrollLayer,
                                           gs_InstallLayerInfoHook };
    gx_lib_add("layers.library", base_new("layers.library", 40, 64, ly_lvo, ly_fn, sizeof ly_lvo / 2));
    /* console.device for RawKeyConvert, keymap.library (14.5, bkeys.c) */
    extern void gs_RawKeyConvert(void), gs_MapANSI(void), gs_AskKeyMapDefault(void);
    static const u16 cd_lvo[] = { 48 }, km_lvo[] = { 30, 36, 42, 48 };
    static void (*const cd_fn[])(void) = { gs_RawKeyConvert }, (*const km_fn[])(void) = {
        gs_lnop, gs_AskKeyMapDefault, gs_RawKeyConvert, gs_MapANSI };     /* (SetKeyMapDefault: the desktop's stays) */
    extern u8 *gx_console;
    extern void gs_KbdBeginIO(void), gs_KbdAbortIO(void);
    gx_console = base_new("console.device", 10, 64, cd_lvo, cd_fn, 1);
    listed(gx_console, NT_DEVICE);
    /* keyboard.device (ginput.c). A game maker's runtime of 1993 walks the list for its name with no end check, then
     * writes in its base at 61 and 112 to hold the keyboard (23.26) and reads the keys there (ginput.c's KRING) */
    static const u16 kb_lvo[] = { 30, 36 };
    static void (*const kb_fn[])(void) = { gs_KbdBeginIO, gs_KbdAbortIO };
    gx_kbddev = base_new("keyboard.device", 7, 328, kb_lvo, kb_fn, 2);
    P16(gx_kbddev, 112) = 124;          /* its ring empty */
    listed(gx_kbddev, NT_DEVICE);
    gx_lib_add("keymap.library", base_new("keymap.library", 10, 64, km_lvo, km_fn, 4));
    /* expansion.library (23.6): the boards are the kernel's, a program finds none; its MountList is an empty list */
    extern void gs_lzero(void);
    static const u16 ex_lvo[] = { 48, 72, 84, 120, 126, 132, 138 };
    static void (*const ex_fn[])(void) = { gs_lzero, gs_lzero, gs_lnop, gs_lnop, gs_lnop, gs_lnop, gs_lzero };
    u8 *ex = base_new("expansion.library", 25, 88, ex_lvo, ex_fn, sizeof ex_lvo / 2);
    zl_new((struct zlist *)(ex + 74), 0);
    gx_lib_add("expansion.library", ex);
    nbuilt = G.nlib;
    for (int i = 0; i < G_NLIB - 1; i++)
        c_AddTail((struct zlist *)(G.exec + ZO_ExecBase_LibList), (struct znode *)G.lib[i]);
    /* graphics: topaz 8 its default font, on its font list */
    u8 *tf = zd_topaz_make((u8 *)gx_alloc(ZD_TOPAZ_BYTES + 12, MEMF_PUBLIC | MEMF_CLEAR));
    memcpy(tf + ZD_TOPAZ_BYTES, "topaz.font", 11);     /* its name in the program's memory: OpenDiskFont looks (23.47) */
    P32(tf, ZO_Node_ln_Name) = (u32)tf + ZD_TOPAZ_BYTES;
    P32(G.gfx, ZO_GfxBase_DefaultFont) = (u32)tf;
    zl_new((struct zlist *)(G.gfx + ZO_GfxBase_TextFonts), NT_FONT);
    c_AddTail((struct zlist *)(G.gfx + ZO_GfxBase_TextFonts), (struct znode *)tf);
    gfx_facts();
}

/* ---- the kernel's faults (K2) and Unix signals ---- */
void gx_need(const char *what, u32 pc)
{
    const char *set = getenv("ZINE_SET");       /* (d138 8.7) a set of disks starts as one */
    int once = set && strstr(set, "/Work/.inst-") != 0;
    dprintf(2, "zine: %s needs the whole machine (%s at %x): zine %s%s\n", G.name, what, pc,
            once ? "without -g" : "-t ", once ? "" : set ? set : G.name);
    sys_exit(3);
    __builtin_unreachable();
}

/* 22.14: the size in words of an operand's extension at x, a memory operand's (An)+ and -(An) carried out in r */
static u32 ea_words(u32 *r, u32 ea, u32 size, const u16 *x)
{
    u32 mode = (ea >> 3) & 7, reg = ea & 7, step = size == 1 && reg == 7 ? 2 : size;
    if (mode == 3)
        r[8 + reg] += step;
    else if (mode == 4)
        r[8 + reg] -= step;
    else if (mode == 5 || (mode == 7 && (reg == 0 || reg == 2)))
        return 1;
    else if (mode == 7 && reg == 1)
        return 2;
    else if (mode == 7 && reg == 4)
        return size == 4 ? 2 : 1;
    else if (mode == 6 || mode == 7) {
        static const u8 disp[4] = { 0, 0, 1, 2 };
        return *x & 0x100 ? 1u + disp[(*x >> 4) & 3] + disp[*x & 3] : 1;
    }
    return 0;
}

/* 22.14: the instruction at pc, whose write to the chips is dropped, stepped over: -> the next one's address, 0 for
 * one that is not known (MOVEM, MOVES) */
static u32 skip_write(u32 *r, u32 pc)
{
    static const u8 msize[4] = { 0, 1, 4, 2 }, size[4] = { 1, 2, 4, 2 };
    const u16 *p = (const u16 *)pc;
    u32 op = *p++, top = op >> 12, n = size[(op >> 6) & 3];
    if (top >= 1 && top <= 3) {         /* move */
        n = msize[top];
        p += ea_words(r, op, n, p);
        p += ea_words(r, ((op >> 9) & 7) | ((op >> 3) & 0x38), n, p);
        return (u32)p;
    }
    if (top == 0) {
        if ((op & 0x138) == 0x108)      /* movep */
            return pc + 4;
        if ((op & 0xF00) == 0xE00)
            return 0;
        if (op & 0x100)
            n = 1;                      /* a bit, its number in Dn */
        else if ((op & 0xF00) == 0x800) {
            n = 1;                      /* a bit, its number in the next word */
            p++;
        } else
            p += n == 4 ? 2 : 1;
    } else if (top == 4 && (op & 0xF80) == 0x880)
        return 0;
    else if (top == 5 && (op & 0xC0) == 0xC0)
        n = 1;                          /* scc */
    return (u32)(p + ea_words(r, op, n, p));
}

static u32 tsp;                         /* the program's stack while a trap handler of a task's runs (tc_TrapCode) */
struct { u16 ccr; u32 pc; } __attribute__((packed)) gx_cut;     /* where gx_preempt goes back to */
static u32 trap0;                       /* page 0's vector of trap #0 when the program began */
/* d1: the kernel's tick. The frame: size, d0-d7/a0-a7 (regs[0..15]), pc, ccr, sig, blocked, vec (struct sigframe, SIGFRAME_GUEST) */
void gx_signal(int sig, u32 d1, u32 *f)
{
    if (sig == SIGINT) {
        gx_brk |= SIGBREAKF_CTRL_C;
        return;
    }
    if (sig == SIGTERM)
        sys_exit(143);
    if (sig == SIGALRM || sig == SIGVTALRM) {   /* (22: the pretend interrupts, gres.c) */
        if (gx_alarm(sig == SIGVTALRM, d1, f[17], f[16]) && !tsp) {     /* (the kernel's tick in d1) */
            gx_cut.ccr = (u16)(f[18] & 0x1F), gx_cut.pc = f[17];    /* (the frame lies right under the program's stack) */
            f[17] = (u32)gx_preempt;    /* the program goes on as if it had called that here (23.46) */
        }
        return;
    }
    if (sig != SIGILL || f[0] < SIGFRAME_GUEST)
        return;
    u32 *r = f + 1, pc = f[17], vec = f[21];
    u16 op = *(const u16 *)pc;
    if (vec == 2 && (gx_blits.n || gx_blits.fa - 0xDFF040u < 0x40)) {     /* the blitter's registers (23.21) */
        if (!gx_blit(r, &f[17], &f[18]))
            gx_need("a write to the blitter", pc);
        return;
    }
    if (vec == 2 && gx_chip == 2 && gx_blit(r, &f[17], &f[18]))         /* Paula's (23.33) */
        return;
    if (vec == 2) {                     /* a write to DMACON, a sprite or a colour: dropped (22.14) */
        u32 next = skip_write(r, pc);
        if (!next)
            gx_need("a write to the custom chips", pc);
        f[17] = next;
        return;
    }
    if (vec == 61) {                    /* an integer instruction the 68060 lacks (29.16) */
        int e = gx_int060(r, &f[17], &f[18]);
        if (!e)
            return;
        if (e > 0)
            vec = (u32)e, pc = f[17];   /* (it takes an exception itself: as the CPU's) */
        else
            vec = 4;
    }
    u32 h = vec - 32 < 16 ? *(volatile u32 *)(vec * 4) : 0;
    if (vec == 32 && h == trap0)
        h = 0;                          /* (Zenix's own) */
    if (h && !(h & 1) && h >> 19 != 31) {   /* trap #0 to #15 with a handler of the program's in page 0, not the ROM's (23.19) */
        const u16 *q = (const u16 *)h;
        u16 *t = (u16 *)(pc - 2);
        if (q[0] == 0x4A79 && q[3] == 0x6600 && !*(const u16 *)*(const u32 *)(q + 1))
            q += 5;                     /* (tst.w its flag, bne.w) */
        if ((q[0] == 0x50AF || q[0] == 0x5CAF) && q[1] == 2 && q[2] == 0x4E73) {
            u32 n = q[0] == 0x50AF ? 8 : 6;     /* Blitz Basic's, at every statement: step over n bytes and return. The
                                                 * trap becomes a bra over them, so that each costs its signal once */
            *t = (u16)(0x6000 | n);
            sys3(103, GUEST_CACHE_OP, 0, 0);
            f[17] = pc + n;
            return;
        }
        u32 usp = r[15] -= 8;           /* the frame its rte takes, as Supervisor()'s (the 8 bytes between
                                         * the signal's frame and the program's stack, guest_fault) */
        *(u16 *)usp = f[18] & 0x1F;
        *(u32 *)(usp + 2) = pc;
        *(u16 *)(usp + 6) = (u16)(vec * 4);
        f[17] = h;
        return;
    }
    /* a trap, or an instruction this CPU lacks (GrafX2 looks for a 68080 so), with the task's own handler (tc_TrapCode,
     * 23.23, 25.11): exec gives it the vector's number, then the frame, on a
     * supervisor stack; its rte comes back to the program's stack, which it may have moved (move An,usp) */
    static u32 *tstk;
    h = (vec - 32 < 16 || vec - 4 < 4 || vec - 10 < 2) && !tsp ? P32(EXEC(ZO_ExecBase_ThisTask), ZO_Task_tc_TrapCode) : 0;
    if (h && !(h & 1) && (tstk || (tstk = (u32 *)gx_alloc(4096, MEMF_PUBLIC)))) {
        tsp = r[15];
        u32 sp = r[15] = (u32)tstk + 4096 - 12;
        *(u32 *)sp = vec;
        *(u16 *)(sp + 4) = f[18] & 0x1F;
        *(u32 *)(sp + 6) = pc;
        *(u16 *)(sp + 10) = (u16)(vec * 4);
        f[17] = h;
        return;
    }
    if (vec == 7)                       /* TRAPV without a handler: on (MemoMile's per cent of more than 21 MB) */
        return;
    if (vec - 5 < 2) {
        gx_say("%s at %x", vec == 5 ? "a division by zero" : "a value out of its range (CHK)", pc);
        sys_exit(139);
    }
    if (vec == 8) {                     /* the privilege violation: what Supervisor()'s functions and old programs do */
        if ((op & 0xFFF8) == 0x40C0) {  /* move sr,Dn: the user byte */
            r[op & 7] = (r[op & 7] & 0xFFFF0000u) | (f[18] & 0x1F);
            f[17] = pc + 2;
            return;
        }
        if (op == 0x4E7A || op == 0x4E7B) {     /* movec: VBR 0, CACR and DTT1 as with the caches on
                                                 * (22.14); to CACR: the caches flushed */
            u16 ext = *(const u16 *)(pc + 2);
            if (op == 0x4E7A)
                r[(ext >> 12) & 15] = (ext & 0xFFF) == 0x002 ? (G.attn & 0x88 ? 0x80008000u : 1) :
                                      (ext & 0xFFF) == 0x007 && (G.attn & 0x88) ? 0x00FFC020u : 0;
            else if ((ext & 0xFFF) == 0x002)
                sys3(103, GUEST_CACHE_OP, 0, 0);
            f[17] = pc + 4;
            return;
        }
        u32 *an = &r[8 + (op & 7)];
        if ((op & 0xFFF8) == 0xF358 && *(const u8 *)*an == 0) {    /* frestore (An)+ of a null frame: Aztec C's start (23.30) */
            *an += 4;
            f[17] = pc + 2;
            return;
        }
        if ((op & 0xFFF8) == 0xF320) {  /* fsave -(An): a null frame */
            *(u32 *)(*an -= 4) = 0;
            f[17] = pc + 2;
            return;
        }
        if (op == 0x4E73) {             /* rte: the end of a Supervisor() function (its 68010-style frame) */
            u32 usp = r[15];
            f[18] = *(const u16 *)usp & 0x1F;
            f[17] = *(const u32 *)(usp + 2);
            r[15] = tsp ? tsp : usp + 8;
            tsp = 0;
            return;
        }
        if (tsp && (op & 0xFFF0) == 0x4E60) {   /* move An,usp; move usp,An */
            if (op & 8)
                r[8 + (op & 7)] = tsp;
            else
                tsp = r[8 + (op & 7)];
            f[17] = pc + 2;
            return;
        }
        if (op == 0x007C || op == 0x027C || op == 0x46FC) {     /* ori, andi, move #imm to sr: the condition codes */
            u16 v = *(const u16 *)(pc + 2);
            f[18] = op == 0x007C ? (f[18] | v) & 0x1F : op == 0x027C ? f[18] & v & 0x1F : v & 0x1F;
            f[17] = pc + 4;
            return;
        }
        if ((op & 0xFFF8) == 0x46C0) {  /* move Dn,sr */
            f[18] = r[op & 7] & 0x1F;
            f[17] = pc + 2;
            return;
        }
        gx_need("a privileged instruction", pc);
    }
    if (gx_nowhere(pc) && getenv("ZINE_GDEBUG"))
        gx_say("a jump to %x (from %x or %x, a6 %x)", pc, P32(r[15], 0), P32(r[15], 4), r[14]);
    if (gx_nowhere(pc))                 /* it jumped to where nothing is (a library that did not come, say): a fault, as the kernel's */
        sys_exit(139);
    if (getenv("ZINE_GDEBUG") && !gx_nowhere(pc & ~1u)) {       /* what is there, and who came */
        const u32 *i = (const u32 *)(pc & ~1u), *sp = (const u32 *)r[15];
        gx_say("vector %d at %x: %08x %08x %08x; a0 %x a1 %x a2 %x a3 %x a4 %x a5 %x a6 %x", vec, pc, i[0], i[1], i[2], r[8], r[9],
               r[10], r[11], r[12], r[13], r[14]);
        gx_say("the stack at %x: %x %x %x %x %x %x %x %x", r[15], sp[0], sp[1], sp[2], sp[3], sp[4], sp[5], sp[6], sp[7]);
    }
    if (vec == 32 && !gx_nowhere(r[0])) {       /* Blitz Basic's run-time error: its text at d0 (d29 16.31) */
        const u8 *q = (const u8 *)r[0];
        int n = 0;
        while (n < 80 && q[n] >= ' ' && q[n] < 127)
            n++;
        if (n > 2 && (n == 80 || !q[n])) {
            gx_say("stopped with its own error: %.*s", n, (const char *)q);
            sys_exit(20);
        }
    }
    if (vec >= 32 && gx_gone[0] && !gx_had_win && !had_scr)     /* (StormC's way out without its library) */
        sys_exit(139);                  /* a fault: zine says what was missing */
    gx_need(vec == 11 ? "a line-F instruction (an FPU or MMU instruction this CPU lacks)" :
             vec == 10 ? "a line-A instruction" : vec >= 32 ? "a trap instruction without a handler" : "an illegal instruction", pc);
}

static void signals(void)
{
    /* (no pretend interrupt in the middle of one: the program's own code in it may trap, and the kernel gives no second
     * SIGILL inside the first: AS-Quadrille's vertical blank server during a blit, 23.21) */
    struct usigaction a = { sizeof a, 2, 1u << SIGALRM | 1u << SIGVTALRM, 0, (u32)gx_sigentry };
    sys_sigaction(SIGILL, &a);
    a.mask = 1u << SIGINT;
    sys_sigaction(SIGINT, &a);
    sys_sigaction(SIGTERM, &a);
}

/* ---- the program ---- */
/* a file read whole for the hunk loader: a region of its own for the moment (the 16th, which the arenas' pool leaves
 * free, 17.4), else the guest's own memory; file_free gives it back the same way */
static u8 *file_buf(u32 n)
{
    u8 *f = sys_memalloc(n);
    return f ? f : (u8 *)gx_alloc(n, MEMF_PUBLIC);
}
static void file_free(u8 *f, u32 n)
{
    if (f && sys_memfree(f) < 0)        /* not a region: the guest's memory */
        zx_FreeMem((u32)f, n);
}
static int h_alloc(void *u, zu32 size, zu32 memf, struct zh_seg *out)
{
    (void)u;
    u32 m = gx_alloc(size, (memf & (ZMEMF_CHIP | ZMEMF_FAST)) | MEMF_PUBLIC | MEMF_CLEAR);
    if (!m)
        return -ZE_NOMEM;
    out->p = (zu8 *)m;
    out->addr = m;
    out->size = size;
    return 0;
}
static void h_free(void *u, const struct zh_seg *s) { (void)u; zx_FreeMem(s->addr, s->size); }

/* ---- overlaid programs (15.10; d29 16.6, the Guru Book 19.3.2.2 and 22.2.10, as take-over mode loads them): the
 * root's hunks, a hunk table (the header's table size + 1 longwords), a copy of the overlay block, the file open at the
 * byte after the block; with the overlay mark $0000ABCD at the first hunk's offset 4, offsets 8-20 get the handle,
 * the block's copy, the table (a BPTR) and the global vector (0). LoadSeg(NULL, table, handle) loads the node at the
 * handle's place (hunk.c's zh_node and zh_load_node, take-over's calls) and leaves the handle after it. ---- */
#define NOVL 4
u32 g_Close(u32 fh);
static struct { u32 root, tab, tabn, ovl, osz, fh; } ovls[NOVL];
static int ovl_root(const char *path, const struct zh_info *inf, const u8 *f, const struct zh_seg *work, u32 seg)
{
    int k = 0;
    while (k < NOVL && ovls[k].root)
        k++;
    u32 tabn = inf->tabsize + 1, osz = inf->ovl_words * 4;
    u32 tab = k < NOVL ? gx_alloc(tabn * 4, MEMF_PUBLIC | MEMF_CLEAR) : 0, ov = tab ? gx_alloc(osz ? osz : 4, MEMF_PUBLIC) : 0;
    int fd = ov ? sys_open(path, O_RDONLY) : -1;
    u32 fh = fd >= 0 ? gx_fh_new(fd, 1) : 0;
    if (!fh) {
        if (fd >= 0) sys_close(fd);
        if (ov) zx_FreeMem(ov, osz ? osz : 4);
        if (tab) zx_FreeMem(tab, tabn * 4);
        return -1;
    }
    zh_table(inf, work, (zu8 *)tab, tabn);
    memcpy((void *)ov, f + inf->ovl, osz);
    sys_lseek(fd, (int)inf->end, 0);
    ovls[k].root = seg, ovls[k].tab = tab, ovls[k].tabn = tabn, ovls[k].ovl = ov, ovls[k].osz = osz ? osz : 4;
    ovls[k].fh = fh;
    u32 code = work[0].addr + 8;
    if (work[0].size >= 8 + 24 && P32(code, 4) == 0xABCDu) {
        P32(code, 8) = fh, P32(code, 12) = ov, P32(code, 16) = tab >> 2, P32(code, 20) = 0;
    } else
        gx_say("%s has overlays but no overlay header ($0000ABCD at its start + 4)", path);
    return 0;
}
static u32 ovl_node(u32 tab, u32 fh)
{
    int k = 0;
    while (k < NOVL && !(ovls[k].root && tab - (ovls[k].tab >> 2) < ovls[k].tabn))
        k++;                            /* (a packer's extra hunk first: the program gives the table from the next entry on, 29.35) */
    if (k == NOVL || !fh) {
        gx_say("an overlay part loaded with a hunk table or file guest mode did not give");
        return 0;
    }
    u32 off = tab - (ovls[k].tab >> 2);
    int fd = gx_fh_fd(fh), pos = sys_lseek(fd, 0, 1);
    struct ustat st;
    u8 *f = 0;
    if (pos < 0 || sys_fstat(fd, &st) < 0 || !st.size || !(f = file_buf(st.size)) || sys_lseek(fd, 0, 0) < 0 ||
        sys_read(fd, f, st.size) != (int)st.size) {
        file_free(f, st.size);
        gx_say("an overlay part could not be read");
        return 0;
    }
    struct zh_info inf;
    char msg[160];
    zu32 seg = 0;
    if (zh_node(f, st.size, (u32)pos, G.name, &inf, msg, sizeof msg) < 0)
        gx_say("%s (the overlay part at byte %d)", msg, pos);
    else {
        struct zh_seg *work = (struct zh_seg *)gx_alloc(inf.nhunks * sizeof *work + 8, MEMF_PUBLIC);
        struct zh_ops ops = { h_alloc, h_free, 0 };
        if (!work || zh_load_node(f, st.size, &inf, &ops, work, (zu8 *)(tab << 2), ovls[k].tabn - off, &seg) < 0)
            seg = 0;
        if (work)
            zx_FreeMem((u32)work, inf.nhunks * sizeof *work + 8);
        sys_lseek(fd, seg ? (int)inf.end : pos, 0);
        if (seg)
            sys3(103, GUEST_CACHE_OP, 0, 0);
    }
    file_free(f, st.size);
    return seg;
}
void g_UnLoadSeg(u32 seg)
{
    for (int k = 0; k < NOVL; k++)
        if (seg && ovls[k].root == seg) {
            g_Close(ovls[k].fh);
            zx_FreeMem(ovls[k].tab, ovls[k].tabn * 4);
            zx_FreeMem(ovls[k].ovl, ovls[k].osz);
            ovls[k].root = 0;
        }
    gx_unloadseg(seg);
}

/* a hunk file loaded (LoadSeg's work): its segment list, or 0 with why in msg */
u32 gx_loadseg(const char *path, char *msg, u32 cap)
{
    int fd = sys_open(path, O_RDONLY);
    if (fd < 0) {
        snprintf(msg, cap, "%s: %s", path, zwhy(zerrno == ENOENT ? "no such file" : "cannot be read"));
        return 0;
    }
    struct ustat st;
    u8 *f = 0;
    if (sys_fstat(fd, &st) < 0 || (st.mode & S_IFMT) != S_IFREG || !st.size || !(f = file_buf(st.size)) ||
        sys_read(fd, f, st.size) != (int)st.size) {
        snprintf(msg, cap, "%s: %s", path, zwhy(!f ? "out of memory" : "cannot be read"));
        sys_close(fd);
        file_free(f, st.size);
        return 0;
    }
    sys_close(fd);
    struct zh_info inf;
    const char *nm = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
    zu32 seg = 0;
    if (zh_check(f, st.size, nm, &inf, msg, cap) < 0)
        seg = 0;
    else {
        struct zh_seg *work = (struct zh_seg *)gx_alloc(inf.nhunks * sizeof *work + 8, MEMF_PUBLIC);
        struct zh_ops ops = { h_alloc, h_free, 0 };
        if (!work || zh_load(f, st.size, &inf, &ops, work, &seg) < 0)
            snprintf(msg, cap, "%s: %s", path, zwhy("out of memory")), seg = 0;
        if (seg && inf.ovl && ovl_root(path, &inf, f, work, seg) < 0) {
            snprintf(msg, cap, "%s: its overlay tables: %s", nm, zwhy("out of memory"));
            gx_unloadseg(seg), seg = 0;
        }
        if (work)
            zx_FreeMem((u32)work, inf.nhunks * sizeof *work + 8);
        if (seg)
            sys3(103, GUEST_CACHE_OP, 0, 0);    /* code written (CLAUDE.md) */
    }
    file_free(f, st.size);
    const char *dbg = seg ? getenv("ZINE_GDEBUG") : 0;
    if (dbg && *dbg != 'q') {           /* (where its hunks are: a fault's address, "PC in process" of the dump) */
        dprintf(2, "zine: %s at", nm);
        int k = 0;
        for (u32 h = seg; h && k < 12; h = *(u32 *)(h << 2), k++)
            dprintf(2, " %x", (h << 2) + 4);
        dprintf(2, "\n");
    }
    return seg;
}
void gx_unloadseg(u32 seg)
{
    for (int i = 0; seg && i < nlibseg; i++)
        if (libseg[i] == seg)
            libseg[i--] = libseg[--nlibseg];
    for (u32 n = 0; seg && n < 4096; n++) {
        u32 a = (seg << 2) - 4, next = P32(a, 4);
        zx_FreeMem(a, P32(a, 0));
        seg = next;
    }
}
/* InternalLoadSeg(fh d0, table a0, functions a1, stack a2) (-756): a hunk file read by the program's own function (0 of the
 * array: d1 handle, a0 buffer, d0 length), which may be anything: a datatype's code is a chunk of its descriptor (23.2).
 * Read until it gives no more. The memory is exec's, not the array's allocator's; overlays only by LoadSeg.
 * InternalUnLoadSeg(seglist d1, free function a1) (-762) */
#define ILS_MAX 0x400000u
s32 gx_readfn(u32 fn, u8 *dos, u32 fh, u8 *buf, u32 n);        /* gmore.S */
u32 g_SetIoErr(u32 e);
u32 g_InternalLoadSeg(u32 fh, u32 table, const u32 *fn, u32 *stack)
{
    (void)stack;
    if (table)
        return ovl_node(table, fh);
    if (!fn || !fn[0])
        return 0;
    u32 cap = 16384, n = 0, seg = 0;
    u8 *b = (u8 *)gx_alloc(cap, MEMF_PUBLIC);
    while (b) {
        s32 r = (s32)gx_readfn(fn[0], G.dos, fh, b + n, cap - n);
        if (r <= 0 || (u32)r > cap - n)
            break;
        n += (u32)r;
        if (n < cap)
            continue;
        u8 *q = cap < ILS_MAX ? (u8 *)gx_alloc(cap * 2, MEMF_PUBLIC) : 0;
        if (q)
            memcpy(q, b, n);
        zx_FreeMem((u32)b, cap);
        b = q, cap *= 2;
    }
    if (!b) {
        g_SetIoErr(103);                /* ERROR_NO_FREE_STORE */
        return 0;
    }
    struct zh_info inf;
    char msg[160];
    if (n < 8 || zh_check(b, n, "a program's part", &inf, msg, sizeof msg) < 0)
        g_SetIoErr(121);                /* ERROR_FILE_NOT_OBJECT */
    else {
        u32 wn = inf.nhunks * sizeof(struct zh_seg) + 8;
        struct zh_seg *work = (struct zh_seg *)gx_alloc(wn, MEMF_PUBLIC);
        struct zh_ops ops = { h_alloc, h_free, 0 };
        if (inf.ovl || !work || zh_load(b, n, &inf, &ops, work, (zu32 *)&seg) < 0)
            seg = 0, g_SetIoErr(103);
        if (work)
            zx_FreeMem((u32)work, wn);
        if (seg)
            sys3(103, GUEST_CACHE_OP, 0, 0);
    }
    zx_FreeMem((u32)b, cap);
    return seg;
}
u32 g_InternalUnLoadSeg(u32 seg) { g_UnLoadSeg(seg); return seg != 0; }
static u32 load(const char *path)
{
    char msg[200];
    u32 seg = gx_loadseg(path, msg, sizeof msg);
    if (!seg) {
        dprintf(2, "zine: %s\n", msg);
        sys_exit(strstr(msg, "overlays") ? 3 : 1);
    }
    return seg;
}

/* ---- the Workbench start (14.2, 14.5): a WBStartup message instead of a CLI ---- */
#define SM_Process 20                   /* struct WBStartup: the Message, then these (NDK workbench/startup.h) */
#define SM_Segment 24
#define SM_NumArgs 28
#define SM_ToolWindow 32
#define SM_ArgList 36
#define SM_SIZEOF 40
#define WA_SIZEOF 8                     /* struct WBArg: wa_Lock (a BPTR), wa_Name */
u32 g_Lock(const char *name, s32 mode);
void g_UnLock(u32 lk);
/* a Zenix path as an Amiga name through Zenix: (12.4's assign of /), absolute */
static char *amiga_name(const char *zp)
{
    char cwd[256];
    int rel = zp[0] != '/';
    if (rel && sys_getcwd(cwd, sizeof cwd) < 0)
        return 0;
    u32 n = 6 + (rel ? strlen(cwd) + 1 : 0) + strlen(zp) + 1;
    char *a = (char *)gx_alloc(n, MEMF_PUBLIC);
    if (a)
        snprintf(a, n, "Zenix:%s%s%s", rel ? cwd + 1 : "", rel && cwd[1] ? "/" : "", rel ? zp : zp + 1);
    for (char *d = a; d && *d; ) {      /* ("./" says nothing on an Amiga: a folder of that name) */
        if (d[0] == '.' && d[1] == '/' && (d == a + 6 || d[-1] == '/'))
            memmove(d, d + 2, strlen(d + 2) + 1);
        else
            d++;
    }
    return a;
}
/* a WBArg for path: a lock on its folder and its last part (14.5) */
static int wbarg(u8 *wa, const char *path)
{
    char *a = amiga_name(path);
    if (!a)
        return -1;
    char *slash = strrchr(a, '/'), *colon = strchr(a, ':');
    char *name = slash ? slash + 1 : colon + 1;
    char keep = *name;
    *name = 0;                          /* "Zenix:dir/" -> the folder's lock */
    if (slash && slash > colon + 1)
        *slash = 0;
    u32 lk = g_Lock(a, -2);
    if (slash && slash > colon + 1)
        *slash = '/';
    *name = keep;
    if (!lk)
        return -1;
    P32(wa, 0) = lk;
    P32(wa, 4) = (u32)name;
    return 0;
}
/* the stack its icon asks for (do_StackSize at 74 of a DiskObject, WB_DISKMAGIC 0xE310 first), 0 for none */
static u32 icon_stack(const char *path)
{
    char ip[256];
    u8 d[78];
    snprintf(ip, sizeof ip, "%s.info", path);
    int fd = sys_open(ip, O_RDONLY);
    if (fd < 0)
        return 0;
    int n = sys_read(fd, d, sizeof d);
    sys_close(fd);
    return n == (int)sizeof d && P16(d, 0) == 0xE310 ? P32(d, 74) : 0;
}
/* a program whose icon is a project's with the program itself as its default tool (Elements): the Workbench starts it with
 * that project, so its own name is its first file too, and the icon's tool types are read from there (28) */
int ieq(const char *a, const char *b, u32 n);     /* gdos.c */
static int icon_self(const char *path)
{
    char ip[256];
    struct ustat st;
    snprintf(ip, sizeof ip, "%s.info", path);
    int fd = sys_open(ip, O_RDONLY), yes = 0;
    if (fd < 0)
        return 0;
    u32 l = strlen(G.name), n = sys_fstat(fd, &st) == 0 && st.size < 65536 ? st.size : 0;
    u8 *d = n > 78 + l ? (u8 *)gx_alloc(n, MEMF_PUBLIC) : 0;
    if (d && sys_read(fd, d, n) == (int)n && P16(d, 0) == 0xE310 && d[48] == 4)    /* WBPROJECT */
        for (u32 i = 78; i + l < n && !yes; i++)        /* the string: after its length, a drawer or a volume */
            yes = !d[i + l] && (d[i - 1] == '/' || d[i - 1] == ':' || d[i - 1] == l + 1) && ieq((char *)d + i, G.name, l);
    if (d)
        zx_FreeMem((u32)d, n);
    sys_close(fd);
    return yes;
}

/* (24) the window that asks for the file that was not found, /lib/zine/need (user/zine/need.c): it takes this process's
 * place (zine waits on for it) and starts the program again when it has the file. Not there, or no memory: as before */
static void ask_file(int rc, int argc, char **argv)
{
    char code[8], *av[64] = { "need", code, gx_gone };
    int n = 3;
    if (argc > 60)
        return;
    snprintf(code, sizeof code, "%d", rc);
    for (int i = 0; i < argc; i++)
        av[n++] = argv[i];
    av[n] = 0;
    int pid = sys_spawn("/lib/zine/need", av, 0);
    if (pid > 0)
        sys_exit_handing(ST_HANDED | pid, pid);
}

#define DISKSTART "/lib/zine/diskstart"
static const char USAGE[] = "usage: /lib/zine/guest [--zine PID] [-w] PROGRAM [ARGS...] (run by zine -g and zine -w)\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    if (argc > 2 && !strcmp(argv[1], "--zine"))     /* zine's pid: told when the program detaches (14.5) */
        gx_zine_pid = atoi(argv[2]), argc -= 2, argv += 2;
    int wb = argc > 1 && !strcmp(argv[1], "-w");
    if (wb)
        argc--, argv++;
    if (argc < 2)
        zusage(USAGE);
    const char *path = argv[1];
    G.name = path;
    for (const char *q = path; *q; q++)
        if (*q == '/')
            G.name = q + 1;
    static struct zlist boot;
    zl_new(&boot, NT_MEMORY);
    zm_list = &boot;
    if (gx_mem_init() < 0)
        gx_die("starting", zwhy("out of memory"));
    bases();
    fpu_part_load();                    /* D105 step 2: FSIN and its kind on a real 68040 or 68060 */
    long attn = sys3(103, GUEST_ON_OP, (u32)G.exec, 0);    /* K1-K3 (12.3) */
    if (attn < 0)
        gx_die("guest mode", zwhy(attn == -ENOSYS ? "not supported by this kernel" : "refused by the kernel"));
    if (attn & 0x40)                    /* a 68040's FPU: the 68881's bits too, as 68040.library sets them (23.28) */
        attn |= 0x30;
    G.attn = (u32)attn;
    P16(G.exec, ZO_ExecBase_AttnFlags) = (u16)attn;
    G.fpu = (attn & 0x70) != 0;
    extern u8 zm_fpu;                   /* bfpu.S: the math libraries on the FPU when there is one (13.3) */
    zm_fpu = (u8)G.fpu;
    if (zm_fpu && getenv("ZINE_GDEBUG"))
        gx_say("the math libraries on the FPU");   /* (the tests: the FPU's path, not only its answers) */
    signals();
    gx_dos_init();
    gx_intui_init();
    static char root[256];
    const char *what = path;
    if (gx_set(path, root, sizeof root) == 2) {         /* (d138 8.7) its first disk's script, by the starter; as from a Shell */
        static char nm[256];
        if (zrealpath(path, nm, sizeof nm) < 0)
            gx_die(path, zwhy("name too long"));
        what = nm, path = DISKSTART, wb = 0;
        G.name = strrchr(nm, '/') + 1;
        if (sys_chdir(root) < 0)
            gx_die(root, zwhy("cannot be read"));
    }
    G.seglist = load(path);
    char dir[256];
    u32 dl = what == path ? (u32)(G.name - path) : strlen(strcpy(dir, root));
    if (dl >= sizeof dir)
        gx_die(path, zwhy("name too long"));
    if (what == path)
        memcpy(dir, path, dl);
    dir[dl] = 0;
    gx_own_settings(what);
    gx_progdir(dl ? dir : ".");
    gx_user_startup();
    /* the main Process with its CLI (12.4, review B 6), or started as from the Workbench (14.5): the icon's stack,
     * at least 32 KB, at most 1 MB */
    u32 stack = 32768;
    if (wb) {
        u32 is = icon_stack(path);
        if (is > (1u << 20))
            gx_say("the icon asks for a stack of %u bytes: 1 MB given", is), is = 1u << 20;
        if (is > stack)
            stack = (is + 3) & ~3u;
    }
    if (gx_own_stack >= 32768 && gx_own_stack <= 1u << 20)      /* (27: the user's word) */
        stack = (gx_own_stack + 3) & ~3u;
    if (getenv("ZINE_GDEBUG"))
        gx_say("a stack of %u bytes", stack);
    /* (23.27) some programs compare the stack that is left when they begin with what their icon asks for: a little more */
    u8 *pr = gx_task_new(ZO_Process_SIZEOF + PROC_SEGS, G.name, 0, stack + (wb ? 512 : 0), 0, 0, NT_PROCESS);
    if (!pr)
        gx_die("starting", zwhy("out of memory"));
    G.main = pr;
    gx_port_init(pr + ZO_Process_pr_MsgPort, pr, 8);          /* SIGB_DOS */
    P32(pr, ZO_Task_tc_SigAlloc) = 0xFFFF;
    z_segarray(pr, G.seglist);
    P32(pr, ZO_Process_pr_StackSize) = stack;
    P32(pr, ZO_Process_pr_WindowPtr) = 0xFFFFFFFFu;
    if (!wb)
        gx_con_std();                   /* (19.4) ZINE_CONSOLE=window: Input() and Output() a console window */
    P32(pr, ZO_Process_pr_CIS) = G.in_fh;
    P32(pr, ZO_Process_pr_COS) = G.out_fh;
    P32(pr, ZO_Process_pr_ConsoleTask) = P32(G.in_fh << 2, ZO_FileHandle_fh_Type);
    u8 *cli = (u8 *)gx_alloc(64 + 256 + 4, MEMF_PUBLIC | MEMF_CLEAR);      /* the CLI, then its command name BSTR */
    u32 alen = 0;
    for (int i = 2; i < argc; i++)
        alen += strlen(argv[i]) + 1 + 6 + 2;    /* ("Zenix:" and quotes, below) */
    char *args = (char *)gx_alloc(alen + 2, MEMF_PUBLIC | MEMF_CLEAR);
    if (!cli || !args)
        gx_die("starting", zwhy("out of memory"));
    G.cli = cli;
    u8 *cn = cli + 64;
    u32 nl = strlen(G.name) < 255 ? strlen(G.name) : 255;
    cn[0] = (u8)nl;
    memcpy(cn + 1, G.name, nl);
    gx_latin1((char *)cn + 1);          /* (0-ended: the block was cleared) */
    cn[0] = (u8)strlen((char *)cn + 1);
    P32(cli, ZO_CommandLineInterface_cli_CommandName) = (u32)cn >> 2;
    P32(cli, ZO_CommandLineInterface_cli_DefaultStack) = stack / 4;
    P32(cli, ZO_CommandLineInterface_cli_Module) = G.seglist;
    P32(cli, ZO_CommandLineInterface_cli_Interactive) = sys_isatty(0) || (P32(G.in_fh << 2, ZO_FileHandle_fh_Arg2) & 2) ? 0xFFFFFFFFu : 0;  /* (2: FH_CON) */
    P32(cli, ZO_CommandLineInterface_cli_StandardInput) = G.in_fh;
    P32(cli, ZO_CommandLineInterface_cli_CurrentInput) = G.in_fh;
    P32(cli, ZO_CommandLineInterface_cli_StandardOutput) = G.out_fh;
    P32(cli, ZO_CommandLineInterface_cli_CurrentOutput) = G.out_fh;
    P32(cli, ZO_CommandLineInterface_cli_FailLevel) = 10;
    gx_dos_root(pr + ZO_Process_pr_MsgPort);
    P32(pr, ZO_Process_pr_CLI) = (u32)cli >> 2;
    u8 *wbmsg = 0, *wbport = 0;
    if (wb) {                           /* no CLI, no streams: the WBStartup message on the process's port */
        P32(pr, ZO_Process_pr_CLI) = 0;
        P32(pr, ZO_Process_pr_CIS) = P32(pr, ZO_Process_pr_COS) = 0;
        u32 nargs = argc == 2 && icon_self(path) ? 2 : (u32)argc - 1;
        wbmsg = (u8 *)gx_alloc(SM_SIZEOF + nargs * WA_SIZEOF, MEMF_PUBLIC | MEMF_CLEAR);
        wbport = (u8 *)gx_alloc(ZO_MsgPort_SIZEOF, MEMF_PUBLIC | MEMF_CLEAR);
        if (!wbmsg || !wbport)
            gx_die("starting", zwhy("out of memory"));
        gx_port_init(wbport, 0, 0);     /* the Workbench's, so no signal of the program's: DCTelnet asks for number 31 */
        P8(wbport, ZO_MsgPort_mp_Flags) = 2;            /* PA_IGNORE */
        u8 *wa = wbmsg + SM_SIZEOF;
        for (u32 i = 0; i < nargs; i++) {
            const char *f = argv[(int)i + 1 < argc ? 1 + i : 1];
            if (wbarg(wa + i * WA_SIZEOF, f) < 0)
                gx_die(f, zwhy("no such file"));
        }
        P8(wbmsg, ZO_Node_ln_Type) = 5;                 /* NT_MESSAGE */
        P32(wbmsg, ZO_Message_mn_ReplyPort) = (u32)wbport;
        P16(wbmsg, ZO_Message_mn_Length) = SM_SIZEOF;
        P32(wbmsg, SM_Process) = (u32)(pr + ZO_Process_pr_MsgPort);
        P32(wbmsg, SM_Segment) = G.seglist;
        P32(wbmsg, SM_NumArgs) = nargs;
        P32(wbmsg, SM_ArgList) = (u32)wa;
        P32(pr, ZO_Process_pr_CurrentDir) = P32(wa, 0);   /* (the startup code sets it again from the first WBArg) */
        c_PutMsg(pr + ZO_Process_pr_MsgPort, wbmsg);
    }
    u32 k = 0;
    for (int i = 2; i < argc; i++) {
        const char *s = argv[i];
        struct ustat st;
        /* a file of Zenix's by its whole path: AmigaDOS's '/' at the start is the folder above, so it gets its volume,
         * and one with a space its quotes (22.6). Anything else is the program's own text, as typed */
        int file = !strchr(s, '"') && sys_stat(s, &st) >= 0, abs = file && s[0] == '/', q = file && strchr(s, ' ');
        if (q)
            args[k++] = '"';
        if (abs)
            memcpy(args + k, "Zenix:", 6), k += 6, s++;
        u32 l = strlen(s);
        memcpy(args + k, s, l);
        k += l;
        if (q)
            args[k++] = '"';
        if (i + 1 < argc)
            args[k++] = ' ';
    }
    args[k] = 0;
    gx_latin1((char *)args);
    k = strlen((char *)args);
    args[k++] = '\n';
    P32(pr, ZO_Process_pr_Arguments) = (u32)args;
    sys3(103, GUEST_CACHE_OP, 0, 0);    /* the program's code and the jump tables written: the caches flushed */
    u32 top = P32(pr, ZO_Task_tc_SPUpper) - 4;
    P32(top, 0) = stack;                /* 4(sp) at the entry: the stack's size, as the CLI gives it */
    P32(pr, ZO_Process_pr_ReturnAddr) = top;        /* ("just above the return address") */
    trace_lib(0);                       /* (exec is never opened: programs take it from address 4) */
    gx_vecs();
    trap0 = *(volatile u32 *)0x80u;
    sys3(103, GUEST_BLIT_OP, (u32)&gx_blits, 0);
    static u8 none[8];                  /* from the Workbench: no arguments, but a0 at memory: a startup code that ends "them"
                                         * with a 0 before it looks (UltimateSPY) writes here */
    u32 rc = gx_run((G.seglist << 2) + 4, top, wb ? (u32)none + 4 : (u32)args, wb ? 0 : k);
    gx_flush_all();
    if (getenv("ZINE_GDEBUG")) {
        extern void gx_mem_report(void);
        gx_mem_report();
    }
    if (wb && !c_GetMsg(wbport))        /* the startup code replies its message at its end (after Forbid) */
        gx_say("the program ended without replying its Workbench message");
    gx_inst_rc((int)rc);
    int quiet = !gx_had_win && !had_scr, brief = !quiet && !gx_used && gx_now() - miss_at < 300;
    if (wb)                             /* (what d0 happened to hold: Workbench never looks at it) */
        rc = 0;
    if (wb && gx_gone[0] && (quiet || brief)) { /* closed at once, nothing seen or done: why, most likely (23.26) */
        gx_say("closed %s; not found: %s (if you have it: zine add FILE)", quiet ? "without a window" : "its window at once", gx_gone);
        if (!sys_isatty(2))             /* started from the desktop: ask for it (24) */
            ask_file((int)(rc & 0xFF), argc - 1, argv + 1);
    } else if (!wb && gx_gone[0] && quiet && (rc & 0xFF) >= 10)     /* (AmigaDOS: 10 an error, 20 a failure) */
        gx_say("ended with an error; not found: %s (if you have it: zine add FILE)", gx_gone);
    else if (wb && gx_vol_gone[0] && quiet) {   /* (23.28) */
        gx_say("closed without a window; not found: the volume or assign %s: (zine assign %s: FOLDER makes it)", gx_vol_gone, gx_vol_gone);
        if (!sys_isatty(2)) {           /* (26.3) */
            strcat(strcpy(gx_gone, gx_vol_gone), ":");
            ask_file((int)(rc & 0xFF), argc - 1, argv + 1);
        }
    }
    sys_exit((int)(rc & 0xFF));
}
