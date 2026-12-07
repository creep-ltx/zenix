/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* The guest runtime, /lib/zine/guest (DESIGN D57, docs/d57-zine-guest.md section 12): an AmigaOS program run inside
 * this ordinary Zenix process, its library calls answered by our own exec, dos, graphics and intuition in user mode.
 * guest.c (the start, the bases, the stop line), gexec.c (memory, tasks, signals, ports), gdos.c (files),
 * gintui.c (the public screen, windows, the canvas, IDCMP), gstub.S (the stubs, the switch, the fault entry); the
 * shared parts of ZINE (bshare.h) and its loader (hunk.h) and assigns (zpath.h). */
#include "../libz.h"
#include "bshare.h"

#define GUEST_ON_OP    1                /* SYS_guest (103)'s ops (kernel/kernel.h GUEST_ON, GUEST_CACHE) */
#define GUEST_CACHE_OP 2
#define SIGFRAME_GUEST 88               /* a guest's SIGILL frame: struct sigframe and the vector (K2) */
typedef unsigned char u8;
typedef unsigned short u16;
typedef int s32;
typedef short s16;
typedef signed char s8;

#define P8(p, o)  (*(u8 *)((u8 *)(p) + (o)))
#define P16(p, o) (*(unsigned short *)((u8 *)(p) + (o)))
#define S16(p, o) (*(short *)((u8 *)(p) + (o)))
#define P32(p, o) (*(u32 *)((u8 *)(p) + (o)))
#define EXEC(o)   P32(G.exec, o)

/* the Amiga structures this milestone uses beyond amigaofs.h (the RKRM's Structure Reference, the NDK's numbers) */
#define WD_LeftEdge 4
#define WD_TopEdge 6
#define WD_Width 8
#define WD_Height 10
#define WD_MouseY 12
#define WD_MouseX 14
#define WD_MinWidth 16
#define WD_MinHeight 18
#define WD_MaxWidth 20
#define WD_MaxHeight 22
#define WD_Flags 24
#define WD_Title 32
#define WD_WScreen 46
#define WD_RPort 50
#define WD_BorderLeft 54
#define WD_BorderTop 55
#define WD_BorderRight 56
#define WD_BorderBottom 57
#define WD_IDCMPFlags 82
#define WD_UserPort 86
#define WD_DetailPen 98
#define WD_BlockPen 99
#define WD_GZZMouseX 108
#define WD_GZZMouseY 110
#define WD_GZZWidth 112
#define WD_GZZHeight 114
#define WD_WLayer 124
#define WD_IFont 128
#define WD_SIZEOF 136
#define SC_Width 12
#define SC_Height 14
#define SC_Flags 20
#define SC_Title 22
#define SC_DefaultTitle 26
#define SC_BarHeight 30
#define SC_WBorTop 35
#define SC_WBorLeft 36
#define SC_WBorRight 37
#define SC_WBorBottom 38
#define SC_Font 40
#define SC_RastPort 84
#define SC_BitMap 184
#define SC_SIZEOF 346
#define IM_Class 20
#define IM_Code 24
#define IM_Qualifier 26
#define IM_IAddress 28
#define IM_MouseX 32
#define IM_MouseY 34
#define IM_Seconds 36
#define IM_Micros 40
#define IM_IDCMPWindow 44
#define IM_SIZEOF 52
#define RP_Layer 0
#define RP_BitMap 4
#define RP_Mask 24
#define RP_FgPen 25
#define RP_BgPen 26
#define RP_DrawMode 28
#define RP_cp_x 36
#define RP_cp_y 38
#define RP_Font 52
#define RP_SIZEOF 100
#define LY_MinX 16                      /* a Layer's bounds (Rectangle at 16) */
#define LY_SIZEOF 160
#define DRI_SIZEOF 50                   /* dri_Version 0, NumPens 2, Pens 4, Font 8, Depth 12, Resolution 14, Flags 18 */

#define IDCMP_NEWSIZE        0x00000002u
#define IDCMP_REFRESHWINDOW  0x00000004u
#define IDCMP_MOUSEBUTTONS   0x00000008u
#define IDCMP_CLOSEWINDOW    0x00000200u
#define IDCMP_RAWKEY         0x00000400u
#define IDCMP_ACTIVEWINDOW   0x00040000u
#define IDCMP_INACTIVEWINDOW 0x00080000u
#define IDCMP_VANILLAKEY     0x00200000u
#define WFLG_SIZEGADGET   0x0001u
#define WFLG_DRAGBAR      0x0002u
#define WFLG_DEPTHGADGET  0x0004u
#define WFLG_CLOSEGADGET  0x0008u
#define WFLG_GIMMEZEROZERO 0x0400u
#define WFLG_BORDERLESS   0x0800u
#define WFLG_ACTIVATE     0x1000u
#define WFLG_WINDOWACTIVE 0x2000u
#define SIGBREAKF_CTRL_C  0x1000u
#define SIGF_SINGLE       0x0010u
#define TS_RUN    2
#define TS_READY  3
#define TS_WAIT   4
#define TS_REMOVED 6

/* the runtime's state */
#define G_NLIB 4                        /* exec, dos, graphics, intuition */
struct gstate {
    u8 *exec, *dos, *gfx, *intui;       /* the bases */
    u8 *lib[G_NLIB];
    const char *name;                   /* the program's name (its file's last part) */
    u8 *main;                           /* the main task (a Process) */
    u32 seglist;                        /* its BPTR */
    u32 attn;                           /* AttnFlags from the kernel */
    int fpu;                            /* an FPU */
    u8 *cli;                            /* the CommandLineInterface */
    u32 in_fh, out_fh;                  /* the FileHandles (BPTRs) of descriptors 0 and 1 */
    int dpy;                            /* the desktop is open (gintui.c) */
};
extern struct gstate G;
extern volatile u32 gx_brk;             /* SIGBREAKF_* set by a Unix signal, folded in at the next switch point */

void gx_die(const char *what, const char *why) __attribute__((noreturn));      /* "zine: NAME: what: why", status 1 */
void gx_say(const char *fmt, ...);      /* a line to the guest's error output */
u32 gx_alloc(u32 size, u32 attrs);      /* AllocMem's (gexec.c) */
u32 gx_now(void);                       /* the 100 Hz ticks since the boot */

/* gexec.c */
int gx_mem_init(void);
u8 *gx_task_new(u32 size, const char *name, s32 pri, u32 stack, u32 pc, u32 finalpc, u8 type);
void gx_task_start_main(u8 *t);
void gx_idle(void);                     /* nothing ready: pump events and wait */
void gx_wake(u8 *task, u32 sigs);       /* Signal without the switch (the pump) */
void gx_sleeper(u8 *task, u32 at);      /* SIGF_SINGLE to task at the tick at */
u32 c_FindTask(const char *name);
u32 c_AllocSignal(u32 n);
void c_FreeSignal(u32 n);
void c_Signal(u8 *task, u32 sigs);
u32 c_Wait(u32 mask);
u32 c_SetSignal(u32 nw, u32 mask);
void c_PutMsg(u8 *port, u8 *msg);
u32 c_GetMsg(u8 *port);
void c_ReplyMsg(u8 *msg);
u32 c_WaitPort(u8 *port);
u32 c_CreateMsgPort(void);
void c_DeleteMsgPort(u8 *port);
void gx_port_init(u8 *port, u8 *task, u32 sig);

/* gdos.c */
void gx_dos_init(void);
u32 gx_fh_new(int fd, int own);         /* a FileHandle on descriptor fd (a BPTR) */
int gx_path(const char *amiga, char *out, u32 max);    /* an Amiga name as a Zenix path: 0, or -errno */
void gx_progdir(const char *dir);
void c_Delay(u32 ticks);
u32 c_Write(u32 fh, const char *buf, s32 n);
u32 c_Output(void);

/* gintui.c */
void gx_intui_init(void);
void gx_pump(void);                     /* the display's events into IDCMP messages; changed canvases shown */
int gx_dpy_port(void);                  /* the display's port, or -1 */
void gx_flush_all(void);
int gx_imsg_reply(u8 *msg);             /* 1 when msg was an IntuiMessage (freed) */

/* gstub.S */
void gx_swap(u32 *save, u32 sp);        /* the task switch: d2-d7/a2-a6 and sp saved at *save, sp loaded */
u32 gx_run(u32 pc, u32 sp, u32 args, u32 arglen);    /* into the program; its return code */
void gx_exit(u32 rc) __attribute__((noreturn));      /* back out of gx_run with rc */
extern const u16 gx_missing_slot[3];    /* "jsr gx_missing" */
void gx_task_entry(void);               /* a new task's first return address (its pc and finalpc on its stack) */
void gx_sigentry(void);                 /* the Unix signals' entry */
void gx_jumptable(u8 *base, u32 slots, const u16 *lvo, void (*const *fn)(void), u32 n);
