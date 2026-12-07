/* SPDX-License-Identifier: GPL-2.0-only */
/* /lib/zine/guest PROGRAM [ARGS...]: an AmigaOS program run as a guest inside this Zenix process (DESIGN D57,
 * docs/d57-zine-guest.md 12; started by `zine -g`). The bases with their jump tables, the kernel's part (SYS_guest:
 * address 4, faults as SIGILL, the FPU), the program loaded by ZINE's hunk loader, its main Process with a CLI, and
 * the stop line for a library call guest mode does not have yet. */
#include "guest.h"
#include "hunk.h"
#include "lvo.h"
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
static const char *const libname[G_NLIB] = { "exec.library", "dos.library", "graphics.library", "intuition.library",
    "utility.library", "gadtools.library", "mathffp.library", "mathtrans.library", "mathieeedoubbas.library",
    "mathieeedoubtrans.library", "mathieeesingbas.library", "mathieeesingtrans.library", "timer.device" };
void gx_missing_c(u32 slot) __attribute__((noreturn));
void gx_missing_c(u32 slot)
{
    for (int i = 0; i < G_NLIB; i++) {
        u8 *b = G.lib[i];
        if (!b || slot >= (u32)b || slot < (u32)b - P16(b, ZO_Library_lib_NegSize))
            continue;
        u32 off = (u32)b - slot;
        const char *fn = zl_name(libname[i], off);
        if (!fn)
            fn = zl_name40(libname[i], off);
        dprintf(2, "zine: %s called %s %s (offset -%u), which guest mode does not have yet\n", G.name, libname[i],
                fn && *fn ? fn : "(no name)", off);
        sys_exit(3);
    }
    dprintf(2, "zine: %s called a library vector at %x, which guest mode does not have yet\n", G.name, slot);
    sys_exit(3);
    __builtin_unreachable();
}

/* ---- the bases (12.2) ---- */
extern void gs_Supervisor(void), gs_Alert(void), gs_Disable(void), gs_Enable(void), gs_Forbid(void), gs_Permit(void),
    gs_SetSR(void), gs_Allocate(void), gs_Deallocate(void), gs_AllocMem(void), gs_FreeMem(void), gs_AvailMem(void),
    gs_Insert(void), gs_AddHead(void), gs_AddTail(void), gs_Remove(void), gs_RemHead(void), gs_RemTail(void),
    gs_Enqueue(void), gs_FindName(void), gs_AddTask(void), gs_RemTask(void), gs_FindTask(void), gs_SetTaskPri(void),
    gs_SetSignal(void), gs_Wait(void), gs_Signal(void), gs_AllocSignal(void), gs_FreeSignal(void), gs_AddPort(void),
    gs_RemPort(void), gs_PutMsg(void), gs_GetMsg(void), gs_ReplyMsg(void), gs_WaitPort(void), gs_FindPort(void),
    gs_OldOpenLibrary(void), gs_CloseLibrary(void), gs_OpenLibrary(void), gs_RawDoFmt(void), gs_TypeOfMem(void),
    gs_InitSemaphore(void), gs_ObtainSemaphore(void), gs_ReleaseSemaphore(void), gs_AttemptSemaphore(void),
    gs_CopyMem(void), gs_CacheClearU(void), gs_CacheClearE(void), gs_CacheControl(void), gs_CreateMsgPort(void),
    gs_DeleteMsgPort(void), gs_AllocVec(void), gs_FreeVec(void), gs_CreatePool(void), gs_DeletePool(void),
    gs_AllocPooled(void), gs_FreePooled(void),
    gs_OpenDevice(void), gs_CloseDevice(void), gs_DoIO(void), gs_SendIO(void), gs_CheckIO(void), gs_WaitIO(void),
    gs_AbortIO(void), gs_CreateIORequest(void), gs_DeleteIORequest(void);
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
    444, 450, 456, 462, 468, 474, 480, 654, 660 };    /* the pools: V39 */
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
    gs_DeleteIORequest };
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
    gs_StrToLong(void), gs_ReadArgs(void), gs_FreeArgs(void), gs_Fault(void), gs_PrintFault(void);
static const u16 dos_lvo[] = {
    ZL_dos_Open, ZL_dos_Close, ZL_dos_Read, ZL_dos_Write, ZL_dos_Input, ZL_dos_Output, ZL_dos_Seek, ZL_dos_DeleteFile,
    ZL_dos_Lock, ZL_dos_UnLock, ZL_dos_DupLock, ZL_dos_Examine, ZL_dos_CurrentDir, ZL_dos_IoErr, ZL_dos_SetIoErr,
    ZL_dos_Delay, ZL_dos_DateStamp, ZL_dos_IsInteractive, ZL_dos_CreateNewProc, ZL_dos_Cli, ZL_dos_GetArgStr,
    ZL_dos_PutStr, ZL_dos_VPrintf, ZL_dos_VFPrintf, ZL_dos_FPuts, ZL_dos_FPutC, ZL_dos_FGetC, ZL_dos_Flush,
    ZL_dos_FilePart, ZL_dos_PathPart, ZL_dos_AddPart, ZL_dos_Exit,
    108, 390, 210, 402, 120, 78, 186, 180, 114, 324, 330, 336, 318, 906, 900, 912, 846, 972, 840, 966, 708, 600, 564,
    558, 804, 816, 798, 858, 468, 474 };
static void (*const dos_fn[])(void) = {
    gs_Open, gs_Close, gs_Read, gs_Write, gs_Input, gs_Output, gs_Seek, gs_DeleteFile, gs_Lock, gs_UnLock, gs_DupLock,
    gs_Examine, gs_CurrentDir, gs_IoErr, gs_SetIoErr, gs_Delay, gs_DateStamp, gs_IsInteractive, gs_CreateNewProc,
    gs_Cli, gs_GetArgStr, gs_PutStr, gs_VPrintf, gs_VFPrintf, gs_FPuts, gs_FPutC, gs_FGetC, gs_Flush, gs_FilePart,
    gs_PathPart, gs_AddPart, gs_Exit,
    gs_ExNext, gs_ExamineFH, gs_ParentDir, gs_NameFromLock, gs_CreateDir, gs_Rename, gs_SetProtection, gs_SetComment,
    gs_Info, gs_FRead, gs_FWrite, gs_FGets, gs_UnGetC, gs_GetVar, gs_SetVar, gs_DeleteVar, gs_MatchPattern,
    gs_MatchPatternNoCase, gs_ParsePattern, gs_ParsePatternNoCase, gs_IsFileSystem, gs_GetProgramDir,
    gs_GetCurrentDirName, gs_SetCurrentDirName, gs_FindArg, gs_StrToLong, gs_ReadArgs, gs_FreeArgs, gs_Fault,
    gs_PrintFault };
extern void gs_TextLength(void), gs_Text(void), gs_SetFont(void), gs_OpenFont(void), gs_CloseFont(void),
    gs_AskFont(void), gs_InitRastPort(void), gs_InitBitMap(void), gs_SetRast(void), gs_Move(void), gs_Draw(void),
    gs_PolyDraw(void), gs_RectFill(void), gs_ReadPixel(void), gs_WritePixel(void), gs_SetAPen(void), gs_SetBPen(void),
    gs_SetDrMd(void), gs_WaitTOF(void), gs_SetABPenDrMd(void),
    gs_EraseRect(void), gs_SetWriteMask(void), gs_SetRGB4(void), gs_LoadRGB4(void), gs_GetRGB4(void),
    gs_ObtainBestPenA(void), gs_FindColor(void), gs_ReleasePen(void), gs_TextExtent(void), gs_GetBitMapAttr(void);
static const u16 gfx_lvo[] = {
    ZL_graphics_TextLength, ZL_graphics_Text, ZL_graphics_SetFont, ZL_graphics_OpenFont, ZL_graphics_CloseFont,
    ZL_graphics_AskFont, ZL_graphics_InitRastPort, ZL_graphics_InitBitMap, ZL_graphics_SetRast, ZL_graphics_Move,
    ZL_graphics_Draw, ZL_graphics_PolyDraw, ZL_graphics_RectFill, ZL_graphics_ReadPixel, ZL_graphics_WritePixel,
    ZL_graphics_SetAPen, ZL_graphics_SetBPen, ZL_graphics_SetDrMd, ZL_graphics_WaitTOF, 894,
    810, 984, 288, 192, 582, 840, 1008, 948, 690, 960 };  /* SetABPenDrMd: V39 */
static void (*const gfx_fn[])(void) = {
    gs_TextLength, gs_Text, gs_SetFont, gs_OpenFont, gs_CloseFont, gs_AskFont, gs_InitRastPort, gs_InitBitMap,
    gs_SetRast, gs_Move, gs_Draw, gs_PolyDraw, gs_RectFill, gs_ReadPixel, gs_WritePixel, gs_SetAPen, gs_SetBPen,
    gs_SetDrMd, gs_WaitTOF, gs_SetABPenDrMd,
    gs_EraseRect, gs_SetWriteMask, gs_SetRGB4, gs_LoadRGB4, gs_GetRGB4, gs_ObtainBestPenA, gs_FindColor, gs_ReleasePen,
    gs_TextExtent, gs_GetBitMapAttr };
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
    gs_SetPointer(void), gs_ClearPointer(void), gs_AllocRemember(void), gs_FreeRemember(void), gs_ModifyProp(void);
static const u16 int_lvo[] = {
    ZL_intuition_CloseWindow, ZL_intuition_CurrentTime, ZL_intuition_DisplayBeep, ZL_intuition_ModifyIDCMP,
    ZL_intuition_OpenWindow, ZL_intuition_SetWindowTitles, ZL_intuition_SizeWindow, ZL_intuition_WindowLimits,
    ZL_intuition_BeginRefresh, ZL_intuition_EndRefresh, ZL_intuition_ActivateWindow, ZL_intuition_RefreshWindowFrame,
    ZL_intuition_ChangeWindowBox, ZL_intuition_LockPubScreen, ZL_intuition_UnlockPubScreen,
    ZL_intuition_OpenWindowTagList, ZL_intuition_GetScreenDrawInfo, ZL_intuition_FreeScreenDrawInfo,
    42, 438, 228, 444, 222, 432, 186, 174, 462, 468, 108, 114, 216, 330, 264, 702, 54, 192, 180, 144, 588, 594, 600,
    372, 348, 234, 168, 312, 306, 270, 60, 396, 408, 156 };
static void (*const int_fn[])(void) = {
    gs_CloseWindow, gs_CurrentTime, gs_DisplayBeep, gs_ModifyIDCMP, gs_OpenWindow, gs_SetWindowTitles, gs_SizeWindow,
    gs_WindowLimits, gs_BeginRefresh, gs_EndRefresh, gs_ActivateWindow, gs_RefreshWindowFrame, gs_ChangeWindowBox,
    gs_LockPubScreen, gs_UnlockPubScreen, gs_OpenWindowTagList, gs_GetScreenDrawInfo, gs_FreeScreenDrawInfo,
    gs_AddGadget, gs_AddGList, gs_RemoveGadget, gs_RemoveGList, gs_RefreshGadgets, gs_RefreshGList, gs_OnGadget,
    gs_OffGadget, gs_ActivateGadget, gs_NewModifyProp, gs_DrawBorder, gs_DrawImage, gs_PrintIText, gs_IntuiTextLength,
    gs_SetMenuStrip, gs_ResetMenuStrip, gs_ClearMenuStrip, gs_OnMenu, gs_OffMenu, gs_ItemAddress, gs_EasyRequestArgs,
    gs_BuildEasyRequestArgs, gs_SysReqHandler, gs_FreeSysRequest, gs_AutoRequest, gs_ReportMouse, gs_MoveWindow,
    gs_WindowToFront, gs_WindowToBack, gs_SetPointer, gs_ClearPointer, gs_AllocRemember, gs_FreeRemember, gs_ModifyProp
    };
extern void gs_CreateGadgetA(void), gs_FreeGadgets(void), gs_GT_SetGadgetAttrsA(void), gs_CreateMenusA(void),
    gs_FreeMenus(void), gs_LayoutMenuItemsA(void), gs_LayoutMenusA(void), gs_GT_GetIMsg(void),
    gs_GT_ReplyIMsg(void), gs_GT_RefreshWindow(void), gs_GT_BeginRefresh(void), gs_GT_EndRefresh(void),
    gs_GT_FilterIMsg(void), gs_GT_PostFilterIMsg(void), gs_CreateContext(void), gs_DrawBevelBoxA(void),
    gs_GetVisualInfoA(void), gs_FreeVisualInfo(void), gs_GT_GetGadgetAttrsA(void);
static const u16 gt_lvo[] = { 30, 36, 42, 48, 54, 60, 66, 72, 78, 84, 90, 96, 102, 108, 114, 120, 126, 132, 174 };
static void (*const gt_fn[])(void) = { gs_CreateGadgetA, gs_FreeGadgets, gs_GT_SetGadgetAttrsA, gs_CreateMenusA,
    gs_FreeMenus, gs_LayoutMenuItemsA, gs_LayoutMenusA, gs_GT_GetIMsg,
    gs_GT_ReplyIMsg, gs_GT_RefreshWindow, gs_GT_BeginRefresh, gs_GT_EndRefresh,
    gs_GT_FilterIMsg, gs_GT_PostFilterIMsg, gs_CreateContext, gs_DrawBevelBoxA,
    gs_GetVisualInfoA, gs_FreeVisualInfo, gs_GT_GetGadgetAttrsA };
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

static int name_is(const char *n, const char *lib)
{
    const char *p = n;
    for (const char *q = n; *q; q++)
        if (*q == ':' || *q == '/')
            p = q + 1;
    return !strcmp(p, lib);
}

static u8 said_lib[8];
u32 g_OpenLibrary(const char *name, u32 ver)
{
    if (!name)
        return 0;
    for (int i = 0; i < G_NLIB - 1; i++)        /* (the last is timer.device: OpenDevice's) */
        if (name_is(name, libname[i])) {
            if (ver > 40)
                return 0;
            P16(G.lib[i], ZO_Library_lib_OpenCnt)++;
            return (u32)G.lib[i];
        }
    static const char *const later[] = { "asl.library", "diskfont.library", "layers.library", "icon.library",
                                         "workbench.library", "locale.library", "keymap.library", "iffparse.library" };
    for (u32 i = 0; i < sizeof later / sizeof later[0]; i++)
        if (name_is(name, later[i]) && !said_lib[i]++)
            gx_say("%s is not in guest mode yet (opened as missing)", later[i]);
    return 0;
}
u32 g_OldOpenLibrary(const char *name) { return g_OpenLibrary(name, 0); }
void g_CloseLibrary(u8 *b)
{
    for (int i = 0; b && i < G_NLIB; i++)
        if (b == G.lib[i] && P16(b, ZO_Library_lib_OpenCnt))
            P16(b, ZO_Library_lib_OpenCnt)--;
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
    G.intui = base_new(libname[3], 140, ZO_IntuitionBase_SIZEOF, int_lvo, int_fn, sizeof int_lvo / 2);
    G.lib[0] = G.exec, G.lib[1] = G.dos, G.lib[2] = G.gfx, G.lib[3] = G.intui;
    /* step (b) (13.3): utility, gadtools, the six math libraries (shared with take-over: butil.c, bmath.c, zlibx.i),
     * timer.device */
    extern const u16 zu_ut_lvo[], zu_ut_n;
    extern void (*const zu_ut_fn[])(void);
    struct zb_mlib { const char *name; u16 slots; const u16 *lvo; void (*const *fn)(void); u16 n; };
    extern const struct zb_mlib zb_mlibs[6];
    extern u8 *gx_timer;
    G.lib[4] = base_new(libname[4], 45, 64, zu_ut_lvo, zu_ut_fn, zu_ut_n);
    G.lib[5] = base_new(libname[5], 29, 64, gt_lvo, gt_fn, sizeof gt_lvo / 2);
    for (int i = 0; i < 6; i++)
        G.lib[6 + i] = base_new(libname[6 + i], zb_mlibs[i].slots, 64, zb_mlibs[i].lvo, zb_mlibs[i].fn, zb_mlibs[i].n);
    G.lib[12] = gx_timer = base_new(libname[12], 11, 64, tim_lvo, tim_fn, sizeof tim_lvo / 2);
    P8(gx_timer, ZO_Node_ln_Type) = NT_DEVICE;
    for (int i = 0; i < G_NLIB - 1; i++)
        c_AddTail((struct zlist *)(G.exec + ZO_ExecBase_LibList), (struct znode *)G.lib[i]);
    /* graphics: topaz 8 its default font, on its font list */
    u8 *tf = zd_topaz_make((u8 *)gx_alloc(ZD_TOPAZ_BYTES, MEMF_PUBLIC | MEMF_CLEAR));
    P32(G.gfx, ZO_GfxBase_DefaultFont) = (u32)tf;
    zl_new((struct zlist *)(G.gfx + ZO_GfxBase_TextFonts), NT_FONT);
    c_AddTail((struct zlist *)(G.gfx + ZO_GfxBase_TextFonts), (struct znode *)tf);
}

/* ---- the kernel's faults (K2) and Unix signals ---- */
static void say_need(const char *what, u32 pc) __attribute__((noreturn));
static void say_need(const char *what, u32 pc)
{
    dprintf(2, "zine: %s needs the whole machine (%s at %x): zine -t %s\n", G.name, what, pc, G.name);
    sys_exit(3);
    __builtin_unreachable();
}

/* the frame: size, d0-d7/a0-a7 (regs[0..15]), pc, ccr, sig, blocked, vec (struct sigframe, SIGFRAME_GUEST) */
void gx_signal(int sig, u32 d1, u32 *f)
{
    (void)d1;
    if (sig == SIGINT) {
        gx_brk |= SIGBREAKF_CTRL_C;
        return;
    }
    if (sig == SIGTERM)
        sys_exit(143);
    if (sig != SIGILL || f[0] < SIGFRAME_GUEST)
        return;
    u32 *r = f + 1, pc = f[17], vec = f[21];
    u16 op = *(const u16 *)pc;
    if (vec == 8) {                     /* the privilege violation: what Supervisor()'s functions and old programs do */
        if ((op & 0xFFF8) == 0x40C0) {  /* move sr,Dn: the user byte */
            r[op & 7] = (r[op & 7] & 0xFFFF0000u) | (f[18] & 0x1F);
            f[17] = pc + 2;
            return;
        }
        if (op == 0x4E7A || op == 0x4E7B) {     /* movec: VBR 0, CACR 0; to CACR: the caches flushed */
            u16 ext = *(const u16 *)(pc + 2);
            if (op == 0x4E7A)
                r[(ext >> 12) & 15] = 0;
            else if ((ext & 0xFFF) == 0x002)
                sys3(103, GUEST_CACHE_OP, 0, 0);
            f[17] = pc + 4;
            return;
        }
        if (op == 0x4E73) {             /* rte: the end of a Supervisor() function (its 68010-style frame) */
            u32 usp = r[15];
            f[18] = *(const u16 *)usp & 0x1F;
            f[17] = *(const u32 *)(usp + 2);
            r[15] = usp + 8;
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
        say_need("a privileged instruction", pc);
    }
    say_need(vec == 11 ? "a line-F instruction (an FPU or MMU instruction this CPU lacks)" :
             vec == 10 ? "a line-A instruction" : "an illegal instruction", pc);
}

static void signals(void)
{
    struct usigaction a = { sizeof a, 2, 0, 0, (u32)gx_sigentry };
    sys_sigaction(SIGILL, &a);
    a.mask = 1u << SIGINT;
    sys_sigaction(SIGINT, &a);
    sys_sigaction(SIGTERM, &a);
}

/* ---- the program ---- */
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

static u32 load(const char *path)
{
    int fd = sys_open(path, O_RDONLY);
    if (fd < 0)
        gx_die(path, zwhy(zerrno == ENOENT ? "no such file" : "cannot be read"));
    struct ustat st;
    if (sys_fstat(fd, &st) < 0 || (st.mode & S_IFMT) != S_IFREG)
        gx_die(path, zwhy("not a file"));
    u8 *f = st.size ? sys_memalloc(st.size) : 0;
    if (!f)
        gx_die(path, zwhy("out of memory"));
    if (sys_read(fd, f, st.size) != (int)st.size)
        gx_die(path, zwhy("cannot be read"));
    sys_close(fd);
    struct zh_info inf;
    char msg[160];
    if (zh_check(f, st.size, G.name, &inf, msg, sizeof msg) < 0) {
        dprintf(2, "zine: %s\n", msg);
        sys_exit(1);
    }
    if (inf.ovl) {
        dprintf(2, "zine: %s uses overlays, which guest mode does not have yet: zine -t %s\n", G.name, G.name);
        sys_exit(3);
    }
    struct zh_seg *work = (struct zh_seg *)gx_alloc(inf.nhunks * sizeof *work + 8, MEMF_PUBLIC);
    struct zh_ops ops = { h_alloc, h_free, 0 };
    zu32 seg = 0;
    if (!work || zh_load(f, st.size, &inf, &ops, work, &seg) < 0)
        gx_die(path, zwhy("out of memory"));
    zx_FreeMem((u32)work, inf.nhunks * sizeof *work + 8);
    sys_memfree(f);
    return seg;
}

static const char USAGE[] = "usage: /lib/zine/guest PROGRAM [ARGS...] (run by zine -g)\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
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
    long attn = sys3(103, GUEST_ON_OP, (u32)G.exec, 0);    /* K1-K3 (12.3) */
    if (attn < 0)
        gx_die("guest mode", zwhy(attn == -ENOSYS ? "not supported by this kernel" : "refused by the kernel"));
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
    G.seglist = load(path);
    char dir[256];
    u32 dl = (u32)(G.name - path);
    if (dl >= sizeof dir)
        gx_die(path, zwhy("name too long"));
    memcpy(dir, path, dl);
    dir[dl] = 0;
    gx_progdir(dl ? dir : ".");
    /* the main Process with its CLI (12.4, review B 6) */
    const u32 stack = 32768;
    u8 *pr = gx_task_new(ZO_Process_SIZEOF, G.name, 0, stack, 0, 0, NT_PROCESS);
    if (!pr)
        gx_die("starting", zwhy("out of memory"));
    G.main = pr;
    gx_port_init(pr + ZO_Process_pr_MsgPort, pr, 8);          /* SIGB_DOS */
    P32(pr, ZO_Task_tc_SigAlloc) = 0xFFFF;
    P32(pr, ZO_Process_pr_SegList) = 0;
    P32(pr, ZO_Process_pr_StackSize) = stack;
    P32(pr, ZO_Process_pr_WindowPtr) = 0xFFFFFFFFu;
    P32(pr, ZO_Process_pr_CIS) = G.in_fh;
    P32(pr, ZO_Process_pr_COS) = G.out_fh;
    u8 *cli = (u8 *)gx_alloc(64 + 256 + 4, MEMF_PUBLIC | MEMF_CLEAR);      /* the CLI, then its command name BSTR */
    u32 alen = 0;
    for (int i = 2; i < argc; i++)
        alen += strlen(argv[i]) + 1;
    char *args = (char *)gx_alloc(alen + 2, MEMF_PUBLIC | MEMF_CLEAR);
    if (!cli || !args)
        gx_die("starting", zwhy("out of memory"));
    G.cli = cli;
    u8 *cn = cli + 64;
    u32 nl = strlen(G.name) < 255 ? strlen(G.name) : 255;
    cn[0] = (u8)nl;
    memcpy(cn + 1, G.name, nl);
    P32(cli, ZO_CommandLineInterface_cli_CommandName) = (u32)cn >> 2;
    P32(cli, ZO_CommandLineInterface_cli_DefaultStack) = stack / 4;
    P32(cli, ZO_CommandLineInterface_cli_Module) = G.seglist;
    P32(cli, ZO_CommandLineInterface_cli_Interactive) = sys_isatty(0) ? 0xFFFFFFFFu : 0;
    P32(cli, ZO_CommandLineInterface_cli_StandardInput) = G.in_fh;
    P32(cli, ZO_CommandLineInterface_cli_CurrentInput) = G.in_fh;
    P32(cli, ZO_CommandLineInterface_cli_StandardOutput) = G.out_fh;
    P32(cli, ZO_CommandLineInterface_cli_CurrentOutput) = G.out_fh;
    P32(cli, ZO_CommandLineInterface_cli_FailLevel) = 10;
    P32(pr, ZO_Process_pr_CLI) = (u32)cli >> 2;
    u32 k = 0;
    for (int i = 2; i < argc; i++) {
        u32 l = strlen(argv[i]);
        memcpy(args + k, argv[i], l);
        k += l;
        if (i + 1 < argc)
            args[k++] = ' ';
    }
    args[k++] = '\n';
    P32(pr, ZO_Process_pr_Arguments) = (u32)args;
    sys3(103, GUEST_CACHE_OP, 0, 0);    /* the program's code and the jump tables written: the caches flushed */
    u32 top = P32(pr, ZO_Task_tc_SPUpper) - 4;
    P32(top, 0) = stack;                /* 4(sp) at the entry: the stack's size, as the CLI gives it */
    u32 rc = gx_run((G.seglist << 2) + 4, top, (u32)args, k);
    gx_flush_all();
    sys_exit((int)(rc & 0xFF));
}
