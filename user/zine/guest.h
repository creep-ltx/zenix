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
#define GUEST_BLIT_OP 6                 /* the blitter's registers noted for gblit.c (23.21) */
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
#define WD_FirstRequest 36
#define WD_ReqCount 44
#define WD_WScreen 46
#define WD_RPort 50
#define WD_BorderRPort 58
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
#define WD_ScreenTitle 104
#define WD_SIZEOF 136
#define WD_NextWindow 0
#define SC_FirstWindow 4
#define IB_ActiveWindow 52                 /* IntuitionBase */
#define IB_ActiveScreen 56
#define IB_FirstScreen 60
#define SC_Width 12
#define SC_Height 14
#define SC_Flags 20
#define SC_Title 22
#define SC_DefaultTitle 26
#define SC_BarHeight 30
#define SC_DetailPen 330
#define SC_BlockPen 331
#define SC_WBorTop 35
#define SC_WBorLeft 36
#define SC_WBorRight 37
#define SC_WBorBottom 38
#define SC_Font 40
#define SC_ViewPort 44
#define SC_RastPort 84
#define CM_SIZEOF 52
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
#define RP_linpatcnt 30                 /* (and the Flags word with FRST_DOT after it) */
#define RP_LinePtrn 34
#define RP_cp_x 36
#define RP_cp_y 38
#define RP_Font 52
#define RP_TxBaseline 62
#define RP_SIZEOF 100
#define LY_MinX 16                      /* a Layer's bounds (Rectangle at 16) */
#define LY_BackFill 118
#define LY_ClipRegion 126
/* where a layer's (0,0) is in its BitMap: its bounds less Scroll_X, Scroll_Y (ScrollLayer, or set by the program; 23.15) */
#define LY_X0(l) (S16(l, LY_MinX) - S16(l, 44))
#define LY_Y0(l) (S16(l, LY_MinX + 2) - S16(l, 46))
#define LY_SIZEOF 160
/* (d57 29.1) the program's own BitMap a window shows a part of (WFLG_SUPER_BITMAP): its RastPort draws there, in the BitMap's own
 * coordinates, and the runtime copies what is seen into the canvas. Not in whole-machine mode's layers.library */
#if defined ZINE_BLOB || defined ZINE_NOCX
#define LY_SBM(l) ((u8 *)0)
#else
#define LY_SBM(l) ((u8 *)P32(l, 32))
#endif
void gx_sbm_take(u8 *ly);
void gx_sbm_show(u8 *ly, int x0, int y0, int x1, int y1);
#define NCR 64                          /* a clip region's rectangles that are drawn */
u32 l_InstallLayerHook(u8 *l, u32 hook);
u32 l_InstallLayerInfoHook(u8 *li, u32 hook);
void l_DoHookClipRects(u32 hook, u8 *rp, const s16 *r);     /* g47.c */
#define DRI_SIZEOF 50                   /* dri_Version 0, NumPens 2, Pens 4, Font 8, Depth 12, Resolution 14, Flags 18 */

#define WD_MenuStrip 28
#define WD_FirstGadget 62
#define WD_CheckMark 100
#define IDCMP_SIZEVERIFY     0x00000001u
#define IDCMP_NEWSIZE        0x00000002u
#define IDCMP_REFRESHWINDOW  0x00000004u
#define IDCMP_MOUSEBUTTONS   0x00000008u
#define IDCMP_MOUSEMOVE      0x00000010u
#define IDCMP_GADGETDOWN     0x00000020u
#define IDCMP_GADGETUP       0x00000040u
#define IDCMP_MENUPICK       0x00000100u
#define IDCMP_CLOSEWINDOW    0x00000200u
#define IDCMP_RAWKEY         0x00000400u
#define IDCMP_ACTIVEWINDOW   0x00040000u
#define IDCMP_INACTIVEWINDOW 0x00080000u
#define IDCMP_VANILLAKEY     0x00200000u
#define IDCMP_INTUITICKS     0x00400000u
#define IDCMP_CHANGEWINDOW   0x02000000u
#define WFLG_REPORTMOUSE  0x0200u
#define WFLG_SIMPLE_REFRESH 0x0040u
#define WFLG_RMBTRAP      0x10000u
#define WFLG_SIZEGADGET   0x0001u
#define WFLG_DRAGBAR      0x0002u
#define WFLG_DEPTHGADGET  0x0004u
#define WFLG_CLOSEGADGET  0x0008u
#define WFLG_GIMMEZEROZERO 0x0400u
#define WFLG_BORDERLESS   0x0800u
#define WFLG_ACTIVATE     0x1000u
#define WFLG_HASZOOM      0x20000000u   /* (WA_Zoom: the zoom gadget in the title bar, 18) */
#define WFLG_HASICONIFY   0x40000000u   /* (WA_IconifyGadget: AmigaOS 3.2's, 23.8) */
#define WFLG_WINDOWACTIVE 0x2000u
#define SIGBREAKF_CTRL_C  0x1000u
#define SIGF_SINGLE       0x0010u
#define TS_RUN    2
#define TS_READY  3
#define TS_WAIT   4
#define TS_REMOVED 6

/* Gadget, IntuiText, Image, Border, StringInfo, PropInfo, Menu, MenuItem (intuition/intuition.h's layouts) */
#define GG_Next 0
#define GG_Left 4
#define GG_Top 6
#define GG_Width 8
#define GG_Height 10
#define GG_Flags 12
#define GG_Activation 14
#define GG_Type 16
#define GG_Render 18
#define GG_Select 22
#define GG_Text 26
#define GG_Special 34
#define GG_ID 38
#define GG_UserData 40
#define GG_SIZEOF 44
#define GFLG_GADGHCOMP 0x0000
#define GFLG_GADGHBOX 0x0001
#define GFLG_GADGHIMAGE 0x0002
#define GFLG_GADGHNONE 0x0003
#define GFLG_GADGIMAGE 0x0004
#define GFLG_RELBOTTOM 0x0008
#define GFLG_RELRIGHT 0x0010
#define GFLG_RELWIDTH 0x0020
#define GFLG_RELHEIGHT 0x0040
#define GFLG_SELECTED 0x0080
#define GFLG_DISABLED 0x0100
#define GFLG_TABCYCLE 0x0200
#define GACT_RELVERIFY 0x0001
#define GACT_IMMEDIATE 0x0002
#define GACT_FOLLOWMOUSE 0x0008
#define GACT_TOGGLESELECT 0x0100
#define GACT_STRINGCENTER 0x0200
#define GACT_STRINGRIGHT 0x0400
#define GACT_LONGINT 0x0800
#define GACT_STRINGEXTEND 0x2000
#define GFLG_STRINGEXTEND 0x0400        /* (the V37 bit for the same) */
#define GTYP_BOOLGADGET 1
#define GTYP_PROPGADGET 3
#define GTYP_STRGADGET 4
#define GTYP_CUSTOMGADGET 5
#define GTYP_GTYPEMASK 7
#define GTYP_SYSGADGET 0x8000
#define GTYP_GADTOOLS 0x0100
#ifdef ZINE_TINTUI
#define GTYP_OUT (GTYP_SYSGADGET | GTYP_GADTOOLS)       /* ggad.c neither draws nor works these: the whole-machine mode's GadTools ones
                                         * have another text (docs/d29-zine.md 16.73) */
#else
#define GTYP_OUT GTYP_SYSGADGET
#endif
#define IT_FrontPen 0
#define IT_BackPen 1
#define IT_DrawMode 2
#define IT_Left 4
#define IT_Top 6
#define IT_Font 8
#define IT_Text 12
#define IT_Next 16
#define IT_SIZEOF 20
#define SI_Buffer 0
#define SI_Undo 4
#define SI_BufferPos 8
#define SI_MaxChars 10
#define SI_DispPos 12
#define SI_UndoPos 14
#define SI_NumChars 16
#define SI_DispCount 18
#define SI_Extension 24                 /* a StringExtend (GACT_STRINGEXTEND): font, pens and pens while active (2 bytes each) */
#define SI_LongInt 28
#define SEX_Pens 4
#define SEX_ActivePens 6
#define SEX_SIZEOF 36
#define SI_SIZEOF 36
#define PI_Flags 0
#define PI_HPot 2
#define PI_VPot 4
#define PI_HBody 6
#define PI_VBody 8
#define PI_CWidth 10            /* filled in by Intuition from here on */
#define PI_CHeight 12
#define PI_HPotRes 14
#define PI_VPotRes 16
#define PI_LeftBorder 18
#define PI_TopBorder 20
#define PI_SIZEOF 22
#define AUTOKNOB 0x0001
#define FREEHORIZ 0x0002
#define FREEVERT 0x0004
#define PROPBORDERLESS 0x0008
#define PROPNEWLOOK 0x0010
#define KNOBHIT 0x0100
#define MU_Next 0
#define MU_Left 4
#define MU_Width 8
#define MU_Flags 12
#define MU_Name 14
#define MU_First 18
#define MU_SIZEOF 30
#define MI_Next 0
#define MI_Left 4
#define MI_Top 6
#define MI_Width 8
#define MI_Height 10
#define MI_Flags 12
#define MI_Exclude 14
#define MI_Fill 18
#define MI_Select 22
#define MI_Command 26
#define MI_Sub 28
#define MI_NextSelect 32
#define MI_SIZEOF 34
#define MENUENABLED 0x0001
#define CHECKIT 0x0001
#define ITEMTEXT 0x0002
#define COMMSEQ 0x0004
#define MENUTOGGLE 0x0008
#define ITEMENABLED 0x0010
#define CHECKED 0x0100
#define MENUNULL 0xFFFF
#define TAG_DONE 0
#define TAG_USER 0x80000000u

/* a window of the guest's (gintui.c), for the parts beside it (ggad.c, ggt.c, gmenu.c, greq.c) */
#define GW_NRECT 4
struct gw {
    u8 *w;                              /* the Window (0: a free slot) */
    int id;                             /* the desktop's window */
    u8 *rp, *bm, *layer;                /* the window's RastPort (a GZZ window's border one), BitMap and layer */
    u8 *irp, *ilayer;                   /* a GimmeZeroZero window's inside (14.3), else 0 */
    u8 *planes;                         /* the canvas: depth planes of psize bytes, one after another */
    u32 bytes;                          /* planes' allocation */
    u16 cw, ch, bpr;                    /* its size; a plane's line */
    u32 psize;
    s16 r[GW_NRECT][4];                 /* the changed rectangles (x0, y0, x1, y1), nr of them (13.4) */
    u8 nr;
    u8 press;                           /* the frame's gadget the left button went down on (FG_*) */
    u8 swallow;                         /* the left button's release belongs to a press the runtime took */
    u8 ticked;                          /* an INTUITICKS not yet replied */
    u8 placed;                          /* shown for the first time, or asked to move: from then on EV_MOVED is a CHANGEWINDOW */
    u8 *port;                           /* the UserPort the runtime made (0: the program's own, or none) */
    u8 *agad;                           /* the gadget the left button holds, or the active string gadget */
    u8 amode;                           /* what agad is doing (ggad.c) */
#define AM_STR 3                        /* ... a string gadget */
    u8 inside;                          /* the pointer is over agad (a boolean's highlight) */
    s16 ax, ay;                         /* where the press was, and the knob's offset in it */
    u32 arep;                           /* the next repeat (a held arrow), in ticks */
    s16 zoom[4];                        /* ZipWindow's other box (WA_Zoom, 15.9), hasz when it has one */
    u8 hasz;
    u8 seen;                            /* shown once (ZINE_GDEBUG says it: the tests' mark) */
    u8 *menutext;                       /* the menus' text sent to the desktop (gmenu.c), its size */
    u32 menulen;
    u8 *scr;                            /* its screen: 0 the public one (the desktop), else a custom screen (20.4) */
    u8 *dri;                            /* its screen's DrawInfo, pens and depth (the public screen's: gx_dri(), */
    u16 *pens;                          /* gx_pens, gx_depth) */
    u8 depth;
    u8 np;                              /* ... the planes it is made of: depth, or 1 */
    u16 cx;                             /* (D137) a graphics card's canvas: its BitMap's mark, else 0 */
    struct dpyptr *ptr;                 /* its own pointer (SetPointer, WA_BusyPointer: 21.3), 0 the default */
    u16 top;                            /* (23.51) ... but for its first lines, under the title bar: in oplanes */
    u8 thru;                            /* (29.20) its RastPort had a buffer of the screen: the canvas is not what is seen */
    u8 *oplanes;                        /* (22.13) its own canvas while planes, psize and bpr are the screen's, else 0 */
    u32 opsize;
    u16 obpr;
    int pic;                            /* (23.11) an AppIcon's true-colour picture: its id at the display, 0 none */
    s16 picx, picy, picw, pich;
    struct gw *parent;                  /* (23.28) this is a program's Requester, shown over its window: the window, */
    u8 *req;                            /* the Requester, and where it is in the window */
    s16 rx, ry;
    u8 reqend;                          /* a GACT_ENDGADGET gadget was chosen: ended after the event */
    s16 tk[4];                          /* (29.1) drawn on the canvas over a super bitmap, not yet in it (tk[2] 0: nothing) */
    u8 foc;                             /* the desktop's focus is here (a window is active for its requesters too) */
};
struct gw *gx_req_gw(u8 *w, u8 *req, const u8 *gad);   /* gintui.c: where a gadget of w, or of a Requester on it, is drawn */
struct gw *gx_req_open(u8 *r, struct gw *p);
void gx_req_close(struct gw *c);
struct gw *gx_req_find(const struct gw *p, const u8 *r);
#define GACT_ENDGADGET 0x0004
#define GTYP_REQGADGET 0x1000
/* struct Requester (the RKRM's) */
#define RQ_LeftEdge 4
#define RQ_TopEdge 6
#define RQ_Width 8
#define RQ_Height 10
#define RQ_RelLeft 12
#define RQ_RelTop 14
#define RQ_ReqGadget 16
#define RQ_ReqBorder 20
#define RQ_ReqText 24
#define RQ_Flags 28
#define RQ_BackFill 30
#define RQ_ReqLayer 32
#define RQ_ImageBMap 68
#define RQ_RWindow 72
#define RQ_ReqImage 76
#define RQ_SIZE 112
#define POINTREL 0x0001
#define PREDRAWN 0x0002
#define NOISYREQ 0x0004
#define USEREQIMAGE 0x0020
#define REQACTIVE 0x2000
u16 gx_wpen(const struct gw *g, int i);    /* gintui.c: a pen of a window's screen (DrawInfo order; g 0: the public one) */
#define GWPEN(g, i) gx_wpen(g, i)
int gx_wreq(struct gw *g, int type, u32 a1, u32 a2, u32 a3);   /* a request about g: to displayd, or to the custom
                                         * screen's library (20.4) */
struct gw;
struct zs_ops;
extern const struct zs_ops *gx_zs;      /* zscreen.library's half once loaded (20.4), else 0 */
extern struct gw *gx_modal;            /* a requester's window: the others get no input meanwhile (greq.c) */
extern int gx_depth;                    /* the canvases' depth */
extern u16 gx_pens[12];                 /* the DrawInfo's pens */
struct gw *gx_gw_of(u8 *w);
u32 g_LockPubScreen(const char *name);   /* gintui.c */
void g_UnlockPubScreen(const char *name, u32 s);
u8 *gx_wb(void);
void gx_desk_card(void);                 /* (D137) cybergraphics.library is here: the desktop's windows are a graphics card's */
u8 *gx_win_bm(u8 *bm, int *x, int *y);
struct gw *gx_gw_of_layer(u8 *ly);      /* the window whose layer ly is (its own or a GZZ inside) */
int gx_layer_ok(u8 *ly);                /* a layer the runtime made: a window's 1, the program's own 2 (22.18), else 0 */
/* glayer.c: one drawing call once per rectangle of the RastPort's clip region (14.3) */
int gl_begin(u8 *rp);
void gl_rect(int i);
void gl_end(void);
extern int gl_seen;                     /* (23.51) of gl_begin's rectangles the ones on the screen; the rest are under its title bar */
#define GL_EACH(rp, call) do { int n_ = gl_begin(rp); s16 x_ = (rp) ? S16(rp, RP_cp_x) : 0, y_ = (rp) ? S16(rp, RP_cp_y) : 0; u32 l_ = (rp) ? P32(rp, RP_linpatcnt) : 0; \
        for (int i_ = 0; i_ < n_; i_++) { gl_rect(i_); if (rp) S16(rp, RP_cp_x) = x_, S16(rp, RP_cp_y) = y_, P32(rp, RP_linpatcnt) = l_; call; } \
        gl_end(); } while (0)
void gx_dirty(struct gw *g, int x0, int y0, int x1, int y1);
void gx_gdirty(struct gw *g, int x0, int y0, int x1, int y1);   /* the same, of what the runtime draws in a window's inside (29.1) */
void gx_post(struct gw *g, u32 cls, u32 code, u32 qual, u32 iaddr);
u8 *gx_rp(struct gw *g);                /* a RastPort of the runtime's own onto g's canvas (pens JAM2, topaz 8) */
void gx_flush_now(struct gw *g);
void gx_drew(u8 *rp, int x0, int y0, int x1, int y1);  /* a RastPort drew there: its window's rectangle */
int gx_dot(u8 *rp, int x, int y);       /* WritePixel's short way: 0 drawn and told, -1 outside, 1 not for it */
void gx_drew_bm(u8 *bm, int x0, int y0, int x1, int y1);   /* a BitMap written there: a window's canvas changed */
u32 gx_open_internal(int x, int y, int iw, int ih, const char *title, u32 idcmp, u32 flags, u8 *gads);
extern u8 *gx_req_scr;                  /* the screen gx_open_internal opens on (0: the public one) */

/* ggad.c */
void gx_gad_box(struct gw *g, const u8 *gad, int *x, int *y, int *w, int *h);
void gx_gad_draw(struct gw *g, u8 *gad);
void gx_gads_draw(struct gw *g, u8 *first, int n);
int gx_gad_button(struct gw *g, int down, int x, int y, u32 qual);   /* 1: a gadget took it */
int gx_cust_press(struct gw *g, int x, int y, u32 qual);
void gx_ints_poll(void);
s32 gx_ints(u32 now);                   /* gres.c: the pretend interrupts that are due (22) */
extern u8 gx_async;                     /* gres.c: inside an interrupt that cut the program (or the runtime) anywhere */
void gx_defer(u32 what, u8 *a, u32 b);  /* a Signal (0), PutMsg (1) or ReplyMsg (2) from there: done by gx_deferred */
void gx_deferred(void);
extern struct zlist gx_vbl;             /* gres.c: the vertical blank's servers */
extern volatile u8 gx_dn;               /* ... how many calls are deferred */
extern u8 gx_asked;                     /* ... gx_player was asked */
extern u8 gx_tblate;                     /* ... a timer interrupt held off is due */
int gx_alarm(int timer, u32 now, u32 pc, u32 sp); /* SIGALRM, or (1) SIGVTALRM: the interrupts due, wherever the program is */
void gx_need(const char *what, u32 pc) __attribute__((noreturn));    /* guest.c: the program needs zine -t */
extern u8 gx_watching;                  /* (23.19) what is drawn is shown though the program calls nothing: gx_watch */
void gx_watch(void);
int gx_in_lib(u32 pc);                  /* in a library loaded from a file (guest.c) */
extern u32 gx_rest;                     /* gintui.c: ticks until the next picture of a program that polls or calls nothing */
void gx_button(int up);                 /* gres.c: the left button, for CIA-A's port (23.21) */
void gx_vecs(void);
struct blits { u32 n, fa; struct { u32 a, d; } w[30]; };       /* gblit.c: the kernel's struct gblits */
extern struct blits gx_blits;
int gx_blit(u32 *r, u32 *pc, u32 *ccr);
u32 gx_ea(u32 *r, u32 mode, u32 reg, u32 n, const u16 **x);
int gx_int060(u32 *r, u32 *pc, u32 *ccr);      /* g060.c (29.16) */
void gx_blitted(u32 a, u32 b);          /* gintui.c: a blit wrote there: what of it is a picture is shown */
void gx_clock_go(void);               /* the pretend interrupts looked at at the next tick */
int gx_ints_hold(int d);                /* 1: none meanwhile (-> what was before, to be given back) */
s32 gx_input_tick(u32 now);             /* ginput.c: a timer event for the input handlers; the ticks to the next, -1 none */
extern u8 gx_tof;                       /* gexec.c: the next Wait is WaitTOF's */
extern u32 gx_shown;                    /* gintui.c: the tick of the last flush */
extern void gx_onstack(void (*fn)(void), u8 *top);
#define GUEST_TICKS_OP 8                /* ... the ticks written to gx_tick (23.38) */
extern volatile u32 gx_tick;            /* gres.c: the clock without a system call, right from the next tick on; ~0 on an older kernel */
#define GUEST_TIMER_OP 5                /* ... CIA-A's timer B as SIGVTALRM */
#define GUEST_CHIPS_OP 4                /* kernel.h: the custom chips' page for this guest (22) */
#define GUEST_PAULA_OP 7                /* ... one write to Paula's registers (23.33) */
extern u8 gx_chip;                      /* gaudio.c: 1 the program has the chips' page, 2 its writes to Paula are passed on */
void gx_player_off(void);
void gx_player_blits(void);             /* ... it took the blitter: not 1 any more (29.28) */
int gx_player(void);                    /* ... it writes Paula without audio.device: 2 from here on, when it can be had */
extern u8 *gx_audio;                    /* gaudio.c: audio.device's base, made when first opened */
extern u8 gx_audio_on;                  /* ... its CMD_WRITEs are playing */
s32 gx_audio_tick(u32 now);
void g_EndRequest(u8 *r, u8 *w);
void g_AudioAbortIO(u8 *io);
s32 gx_audio_open(u8 *io);
void gx_audio_close(u8 *io);
void g_AudioBeginIO(u8 *io);
u8 *gx_base_new(const char *name, u8 type, u32 slots, u32 possize, const u16 *lvo, void (*const *fn)(void), u32 n);
void gx_softint(u8 *port);              /* gexec.c: a PA_SOFTINT port's interrupt code run (17.5) */  /* 1: an active BOOPSI gadget took the press (17.7) */
void gx_gad_motion(struct gw *g, int x, int y, u32 qual);
int gx_gad_key(struct gw *g, u32 code, u32 ch, u32 qual);             /* 1: the active string gadget took it */
void gx_gad_tick(struct gw *g);
void gx_bevel(u8 *rp, int x, int y, int w, int h, int recessed);
void gx_itext(u8 *rp, const u8 *it, int x, int y);
void gx_image(u8 *rp, const u8 *im, int x, int y);
void gx_str_draw(struct gw *g, u8 *gad);
void gx_gad_end(struct gw *g);          /* an active string gadget ended without a message (a click elsewhere); an
                                         * active BOOPSI gadget aborted (GM_GOINACTIVE) */
void gx_border_gads(struct gw *g);      /* the gadgets in the window's borders drawn again (after the frame) */
void gx_cg_layout(struct gw *g, int initial);  /* GM_LAYOUT to the relative BOOPSI gadgets */
u32 gx_dometh(u8 *obj, const u32 *msg); /* gstub.S: a BOOPSI method (DoMethod) */
u8 *gx_dri(void);                       /* gintui.c: the public screen's DrawInfo */
struct gw *gx_gw_rp(u8 *rp);            /* gintui.c: the window a RastPort draws into, or 0 */
const char *gx_tdir(void);              /* gdos.c: T:'s folder, checked */
extern int gx_zine_pid;                 /* zine, which waits for this guest, or 0 */
void gx_seen(void);                     /* the first window or screen came */
extern u8 gx_used;                      /* a key, a button, a menu or a close came for the program */
void gx_gone_tell(void);                /* (24) ... told zine, which asks for it if the program ends by a fault */
int gx_nowhere(u32 pc);                 /* no code can be there: not memory of the program's, the runtime or a library */
extern char gx_gone[64];               /* guest.c: the last library, class or font that was not found */
void gx_miss(const char *name);         /* guest.c: remembers it */
extern char gx_vol_gone[32];           /* gdos.c: the last volume that was not found */
int gx_any_win(void);                   /* gintui.c: a window is open now */
extern u8 gx_had_win;                   /* gintui.c: the program has opened a window */
u8 *gx_dri_rp(u8 *rp);                  /* gintui.c: the DrawInfo of the screen a RastPort's window is on */

/* ggt.c */
int gt_is(const u8 *gad);
void gt_draw(struct gw *g, u8 *gad);
void gt_press(struct gw *g, u8 *gad, int x, int y, u32 qual);
void gt_move(struct gw *g, u8 *gad, int x, int y, u32 qual);
void gt_release(struct gw *g, u8 *gad, int x, int y, u32 qual);
void gt_tick(struct gw *g, u8 *gad);
void gt_strdone(struct gw *g, u8 *gad, u32 code, u32 qual);

/* gmenu.c */
void gx_menu_pick(struct gw *g, u32 menu, u32 arg, u32 qual);
int gx_menu_key(struct gw *g, u32 ch, u32 qual);    /* 1: a shortcut */

/* gtimer.c */
s32 gx_timer_soon(u32 now);
s32 gx_intui_soon(u32 now);              /* gintui.c: ticks to the next INTUITICKS or a held arrow's repeat, -1 */
u32 gx_keymap(void);                   /* the USA keymap as a struct KeyMap (bkeys.c), 0 no memory */
void gx_systime(u32 *tv);              /* seconds since 1978 and micros: the one clock (13.9 review 10) */             /* ticks to the earliest request (-1 none); due ones replied */

/* the runtime's state */
#define G_NLIB 13                       /* exec, dos, graphics, intuition, utility, gadtools, six math, timer */
#define G_TIMER 12
#define G_NMAX 96                       /* and those added later (gx_lib_add): built in, loaded on demand, native */
struct gstate {
    u8 *exec, *dos, *gfx, *intui;       /* the bases */
    u8 *lib[G_NMAX];
    int nlib;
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
u32 gx_chip_region(u32 size, u32 *base, u32 *rsize);  /* gexec.c: a chip RAM region of its own (20.4): its usable
                                         * start (8-aligned), the region's base and size; zx_FreeMem gives it back */
u32 gx_now(void);                       /* the 100 Hz ticks since the boot */
int gx_lib_add(const char *name, u8 *base);    /* guest.c: a library known by name from now on */

/* gexec.c */
int gx_mem_init(void);
void gx_task_args(u8 *t, u32 args, u32 len);
u8 *gx_task_new(u32 size, const char *name, s32 pri, u32 stack, u32 pc, u32 finalpc, u8 type);
void gx_task_start_main(u8 *t);
void gx_idle(void);                     /* nothing ready: pump events and wait */
void gx_wake(u8 *task, u32 sigs);       /* Signal without the switch (the pump) */
void gx_sleeper(u8 *task, u32 at);      /* SIGF_SINGLE to task at the tick at */
void gx_no_sleeper(u8 *task);
void gx_vsleeper(u8 *task, u32 vc);     /* ... when the vertical-blank count reaches vc (WaitTOF, 21.1) */
u32 c_FindTask(const char *name);
u32 c_AllocSignal(u32 n);
void c_FreeSignal(s8 n);
void c_Signal(u8 *task, u32 sigs);
u32 c_Wait(u32 mask);
u32 c_SetSignal(u32 nw, u32 mask);
u32 c_SetExcept(u32 nw, u32 mask);
void gx_latin1(char *s);                /* UTF-8 to Latin-1 in place (gdos.c) */
void c_PutMsg(u8 *port, u8 *msg);
u32 c_GetMsg(u8 *port);
void c_ReplyMsg(u8 *msg);
void gx_v47(void);                      /* g47.c: the built-in libraries say version 47 (a Workbench folder, 23.2) */
u32 c_WaitPort(u8 *port);
u32 c_CreateMsgPort(void);
void c_DeleteMsgPort(u8 *port);
void gx_port_init(u8 *port, u8 *task, u32 sig);

/* gdos.c */
void gx_canvas_at(int id, u32 planes, u32 psize, u32 bpr, int top);      /* gintui.c: a window on the screen's planes (22.13) */
extern int gx_barred;                   /* (23.51) such windows with the title bar of their screen over their first lines */
int gx_top(const u8 *ly, const u8 *bm); /* how many lines that is for this layer's window, or the one with this BitMap */
void gx_under(const u8 *bm, int on);    /* the BitMap is that window's own canvas for a moment (1), the screen's planes again (0) */
extern int gx_covered;                  /* (23.19) such windows with others over them in the planes now */
void gx_cover(int d);
void gx_uncover(u8 *ly);                /* layer ly's window (0: every one) whole in the planes before it is drawn on or read */
void l_LockAll(void);
void gx_dos_init(void);
void gx_dos_root(u8 *port);               /* gdos.c: DosBase's RootNode and the list from it (22.11) */
u32 gx_fh_new(int fd, int own);         /* a FileHandle on descriptor fd (a BPTR) */
int gx_path(const char *amiga, char *out, u32 max);    /* an Amiga name as a Zenix path: 0, or -errno */
int gx_wpath(const char *amiga, char *out, u32 max);   /* the same for writing: -EACCES in the user's Workbench (23) */
int gx_inst_out(const char *path, int whole);  /* ginst.c (26.2), while an installer script runs: < 0: not to be written */
int gx_inst_ro(const char *path);       /* ... the same, nothing said: opened for reading only */
int gx_inst_was(const char *path);      /* ... 1, 0: there or not, before the call; -1: no installer */
extern u32 gx_own_stack;
void gx_own_settings(const char *path);     /* the program's section of PREFIX/programs (27.2) */
void gx_inst_note(char kind, const char *path, const char *to);        /* ... what the call did, for its list */
void gx_inst_rc(int rc);
int gx_set(const char *path, char *root, u32 max);      /* gdos.c (d138 8.7): a set of disks: 2 its folder, 1 a program of it, 0 none */
void gx_set_assign(const char *name);
void gx_user_startup(void);             /* gdos.c (26.2): S:User-Startup's assigns */
int gx_in_wb(const char *path);         /* a Zenix path in the user's Workbench folder */
void gx_progdir(const char *dir);
void c_Delay(u32 ticks);
u32 c_Write(u32 fh, const char *buf, s32 n);
u32 c_Output(void);

/* console windows (19.4): zcon.library's functions, loaded at the first CON:/RAW: (guest.c gx_zcon); 0 until then */
struct pollfd;
struct zc_ops {
    u32 abi;
    int (*open)(const char *spec, const char *prog);
    void (*ref)(int id);
    void (*close)(int id);
    s32 (*read)(int id, char *buf, s32 n);
    s32 (*write)(int id, const char *buf, s32 n);
    s32 (*wait)(int id, u32 usec);
    s32 (*setmode)(int id, s32 mode);
    int (*fds)(struct pollfd *pf, int max);
    void (*drain)(void);
};
extern const struct zc_ops *gx_zc;
/* the network (25): bsdsocket.library's waiting sockets, 0 until a program opened it (libs/bsdsocket.c has the same) */
struct bs_ops {
    u32 abi;
    int (*fds)(struct pollfd *pf, int max);
    void (*after)(const struct pollfd *pf, int n);
    u32 (*home)(u32 slot);
    void (*close)(u8 *base);
};
extern const struct bs_ops *gx_bs;
void gx_net_look(void);                 /* gexec.c: its sockets looked at, once a tick */
int gx_alive(u8 *task);
const struct zc_ops *gx_zcon(void);
extern u8 gx_vport[];                  /* gdosm.c: the volume's (23.9) */
int gx_fh_fd(u32 fh);                   /* gdos.c: a handle's descriptor */
extern u8 gx_hport[], gx_cport[], gx_fport[];  /* gdosm.c: the terminal's port (23.7), the console windows' (23.44), the files' (25.3) */
u32 gx_con_h(u32 id);                   /* gdos.c: a handle on console window id (~0: the one opened last), or 0 */
int gx_con_poll(u32 fh);                /* ... a read of it now: 0 would wait, 1 has something, 2 the window is gone */
void gx_reads_due(void);                /* gdosm.c: console reads sent as packets that can be answered now */
void gx_reads_end(u32 id);              /* ... console window id closes: its reads answered with the end */
void gx_notify_due(u32 now);            /* gnotify.c: the files StartNotify watches (23.44) */
void gx_packet(u8 *port, u8 *msg);
u32 gx_con_open(const char *spec);      /* a FileHandle on a console window (gdos.c), 0 when there is none */
void gx_con_std(void);                  /* ZINE_CONSOLE=window: G.in_fh and G.out_fh on one console window */

/* gintui.c */
void gx_intui_init(void);
void gx_intui_opened(void);             /* the public screen made at the first OpenLibrary("intuition.library") */
void gx_pump(void);                     /* the display's events into IDCMP messages; changed canvases shown */
int gx_dpy_port(void);                  /* the display's port, or -1 */
void gx_pump_now(void);                 /* gintui.c: gx_pump without its limit of once a tick (the idle loop's) */
void gx_flush_all(void);
int gx_imsg_reply(u8 *msg);             /* 1 when msg was an IntuiMessage (freed) */

/* gstub.S */
void gx_fpsave(u32 *fp), gx_fprest(const u32 *fp);      /* fp2 to fp7, fpcr (23.46) */
void gx_mem_show(void);                 /* the machine's memory on the MemList (23.46) */
extern u8 gx_held;                      /* a switch due while Forbid or Disable held it */
void gx_resched(void);
int gx_wants(u32 sp), gx_better(void), gx_caller(u32 v);
void gx_wakes(void), gx_preempt(void);
void gx_swap(u32 *save, u32 sp);        /* the task switch: d2-d7/a2-a6 and sp saved at *save, sp loaded */
u32 gx_run(u32 pc, u32 sp, u32 args, u32 arglen);    /* into the program; its return code */
void gx_exit(u32 rc) __attribute__((noreturn));      /* back out of gx_run with rc */
extern const u16 gx_missing_slot[3];    /* "jsr gx_missing" */
void gx_task_entry(void);               /* a new task's first return address (its pc and finalpc on its stack) */
void gx_sigentry(void);                 /* the Unix signals' entry */
/* bres.c: exec's library building (D57 14.4: shared) */
void c_InitStruct(const u8 *t, u8 *mem, u32 size);
u32 c_MakeFunctions(u8 *target, const u8 *funcs, u32 disp);
u32 c_MakeLibrary(const u8 *vec, const u8 *st, u32 init, u32 dsize, u32 seg);
void c_AddLibrary(struct zlib *l);
u32 c_RemLibrary(u32 lib);
void c_SumLibrary(u32 lib);
void c_AddResource(struct znode *r);
u32 c_FindResident(const char *name);
u32 c_InitResident(const u8 *rt, u32 seg);
u32 zr_init_file(const u8 *rt, u32 seg);    /* a file's library initialised: its base, also when its init code answers another number */
const u8 *zr_romtag(u32 seg);                 /* the first RomTag in a segment list, or 0 */
void zx_CacheClearU(void);

u32 gx_key_seen(u32 code, u32 qual, u8 *b);   /* gintui.c: the desktop's characters for a key it sent */
struct dpyev;
int gx_input(struct dpyev *e);          /* ginput.c: the input handlers (22.10) */
u8 *gx_input_dev(void);
extern u8 *gx_inputdev, *gx_kbddev;     /* input.device's base, 0 until opened; keyboard.device's (23.28) */
void g_KbdBeginIO(u8 *io);
void g_KbdAbortIO(u8 *io);
void g_InputBeginIO(u8 *io);
void gx_event(const struct dpyev *e);
void gx_con_event(u8 *w, u32 cls, u32 code, u32 qual, s32 x, s32 y);      /* gtimer.c: console.device's units (22.9) */
u32 gx_stkcall(u32 fn, u32 a, u32 b);   /* a function of the program's with its arguments on the stack */
u32 gx_libcall(u32 fn, u32 a6, u32 d0, u32 a0, u32 d1, u32 a1);    /* a library's code called as exec calls it */
void gx_jumptable(u8 *base, u32 slots, const u16 *lvo, void (*const *fn)(void), u32 n);
