/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* ZINE's blob (DESIGN D29 sections 3, 5, 7.3, 8, 9.1, 9.2; step 3): Zenix's own small AmigaOS. Built from this tree
 * with the kernel and /bin/zine (kernel/zine.h's interface), run by the kernel in supervisor mode with interrupts
 * masked. Freestanding C and assembly (blobs.S); the plain cores (hunk.c, zvol.c, zplan.c) are shared with /bin/zine
 * and the host tests. Written from the public interface documents only (the RKRM, the HRM, the AmigaDOS Manual; the
 * NDK 3.2's include and .fd files for names and numbers): never from AmigaOS code. */
#include "zcore.h"

typedef zu8 u8;
typedef zu16 u16;
typedef zu32 u32;
typedef int32_t s32;
typedef int8_t s8;
typedef int16_t s16;
#include "../../kernel/zine.h"
#include "amigaofs.h"
#include "zplan.h"

/* the custom chips and the CIAs (the HRM's register map) */
#define CUSTOM(o)   (*(volatile u16 *)(0xDFF000 + (o)))
#define CUSTOML(o)  (*(volatile u32 *)(0xDFF000 + (o)))
#define DMACONR     CUSTOM(0x002)
#define VPOSR       CUSTOM(0x004)
#define VHPOSR      CUSTOM(0x006)
#define ADKCONR     CUSTOM(0x010)
#define INTENAR     CUSTOM(0x01C)
#define INTREQR     CUSTOM(0x01E)
#define SERPER      CUSTOM(0x032)
#define POTGO       CUSTOM(0x034)
#define BLTAFWM     CUSTOM(0x044)
#define BLTALWM     CUSTOM(0x046)
#define DENISEID    CUSTOM(0x07C)
#define COP1LC      CUSTOML(0x080)
#define COP2LC      CUSTOML(0x084)
#define COPJMP1     CUSTOM(0x088)
#define DIWSTRT     CUSTOM(0x08E)
#define DIWSTOP     CUSTOM(0x090)
#define DMACON      CUSTOM(0x096)
#define INTENA      CUSTOM(0x09A)
#define INTREQ      CUSTOM(0x09C)
#define ADKCON      CUSTOM(0x09E)
#define DSKLEN      CUSTOM(0x024)
#define COPCON      CUSTOM(0x02E)
#define BPLCON0     CUSTOM(0x100)
#define BPLCON2     CUSTOM(0x104)
#define BPLCON3     CUSTOM(0x106)
#define BPLCON4     CUSTOM(0x10C)
#define BEAMCON0    CUSTOM(0x1DC)
#define FMODE       CUSTOM(0x1FC)
#define COLOR(n)    CUSTOM(0x180 + 2 * (n))
#define SPRCTL(n)   CUSTOM(0x142 + 8 * (n))
#define AUDVOL(n)   CUSTOM(0x0A8 + 0x10 * (n))
#define CIAA(r)     (*(volatile u8 *)(0xBFE001 + ((u32)(r) << 8)))
#define CIAB(r)     (*(volatile u8 *)(0xBFD000 + ((u32)(r) << 8)))
enum { CIA_PRA, CIA_PRB, CIA_DDRA, CIA_DDRB, CIA_TALO, CIA_TAHI, CIA_TBLO, CIA_TBHI, CIA_TODLO, CIA_TODMID, CIA_TODHI,
       CIA_UNUSED, CIA_SDR, CIA_ICR, CIA_CRA, CIA_CRB };

#include "bshare.h"               /* exec's structures and the shared parts (D57 12.2) */
struct ziv { u32 data, code; struct znode *node; };

/* where things are: ExecBase in the low page (chip RAM: 0x400-0xFFF is ZINE's; 9.3's capture code is not built, the
 * owner dropped path B), its jump table below it; the blank Copper list and the null sprite above it */
#define ZEXEC      0x0800u
#define ZEXEC_SLOTS 152u                /* exec's vectors up to -912 (the NDK 3.2's exec_lib.fd) */
#define ZBLANK     0x0B00u              /* the blank Copper list */
#define ZCOP1      0x0B60u              /* list 1, as AmigaOS's copinit: "go on with list 2" */
#define ZNULLSPR   0x0B80u              /* 16 zero bytes */
#define ZUSERVEC   0x0BA0u              /* round 13: "jmp zv_crash", where the user vectors 64-255 point */
#define EB(o, t)   (*(volatile t *)(ZEXEC + (o)))

/* the session's state (blob.c); everything else is in the ZINE block */
struct zstate {
    struct zine_args a;
    struct zine_blk *blk;
    u8 *save;                           /* the saved pieces' bytes, in the ZINE block */
    struct zp_piece *piece;
    u32 npiece;
    const struct zp_chunk *chunk;       /* the program's free memory (the plan) */
    u32 nchunk;
    const struct zp_region *reg;        /* bootinfo's regions, as the plan numbers them */
    u32 stack_top;                      /* the supervisor stack's top */
    u8 cia[2][4];                       /* the CIAs' PRA, PRB, DDRA, DDRB at the hand-over */
    u32 tod0;                           /* CIA-A's TOD at the hand-over */
    u16 attn;
    u8 aga, ecs, pal;
    u32 shown;                          /* the screen ZINE shows (OpenScreen), 0: none */
    u32 lib[4];                         /* exec, graphics, dos, intuition bases (ZINE_LIB_*) */
    u32 proc, seglist;
    u32 out_fh, in_fh;                  /* the file handles (BPTRs) */
    u32 hport;                          /* every file handle's fh_Type: the handler port that answers packets */
    u32 ioerr;
    u32 cur_in, cur_out;                /* a command dos Execute runs (16.11): its Input(), Output(); 0 the console's */
    u8 blitter;
    u32 mmu[9];                         /* 040/060 (zb_mmu_save): which were read (bit 0 TC, ITT0/1, DTT0/1, URP, SRP;
                                         * bit 1 the 060's PCR), then their values in that order */
};
extern struct zstate Z;
extern u32 zr_how, zr_code, zr_ret6, zr_callpc, zr_d1;   /* set by the stubs in blobs.S on the way out */

/* blobs.S */
void zb_setvbr(u32 v);
void zb_mmu_save(u32 *m);               /* 040/060: the MMU's registers and the 060's PCR as Zenix has them */
void zb_mmu030_off(void);               /* 68030: translation off (TC, TT0, TT1 0), the ATC flushed */
void zb_mmu_back(const u32 *m);         /* and back, after the program (it may have switched the MMU or PCR) */
void zb_flush(void);
void zb_go(u32 pc, u32 usp, u32 d0, u32 a0, u32 a6, u32 a3) __attribute__((noreturn));
void zb_leave(u32 resume, u32 d0, u32 d1) __attribute__((noreturn));
void zb_goback(void) __attribute__((noreturn));
u32 zb_call(u32 code, u32 data, u32 d1);   /* a handler or server: a0 custom, a1 data, a5 code, a6 ExecBase */
u32 zb_putch(u32 proc, u32 *a3, u32 c);    /* RawDoFmt's PutChProc */
void zx_unsup(void);
extern const u8 zx_rts[];             /* the program's return address */
void zb_jumptable(u32 base, u32 slots, const u16 *lvo, void (*const *fn)(void), u32 n);

/* blob.c, blibs.c */
void zb_back(void) __attribute__((noreturn));
void zb_stop(u32 how, u32 why) __attribute__((noreturn));
void zb_libs_init(void);
u32 zb_out(const char *s, u32 n);
void zb_ide_rest(void);                 /* blibs.c: an IDE read that was cut: the drive reset */
void zb_saves(void);                    /* blibs.c: d138 8.6 */
int zb_say_text(const char *pre, u32 p, const char *post);
void zb_say(const char *s);             /* a line of ZINE's own into the program's output */
u32 zb_ticks50(void);                   /* 1/50 s since the program started */
u32 zb_mode_id(u32 modes);              /* bnext.c: the display ID of a ViewPort's mode bits */
u16 zb_vp_modes(const u8 *vp);          /* bnext.c: the mode bits a ViewPort is shown in (16.63) */
extern u32 zg_spr[8];                   /* bnext.c (16.19): each hardware sprite's data, 0 the null sprite */
extern u16 zg_sprfm;                    /* bnext.c: FMODE's sprite width bits */
void zg_spr_ptrs(u16 *l);               /* blibs.c: the eight SPRxPT MOVEs (32 words) at l */
#include "ztui.h"
extern struct ztui zb_tt;               /* binput.c: shared with tintui.library (16.73) */
u32 zb_tui(u32 what, const u32 *a);     /* blob.c: a question to that library, loaded for the first one; its answer or TT_NO */
u32 zg_spr0(u32 data);                  /* bnext.c: the pointer's sprite */
void zg_spr_show(void);                 /* blibs.c: zg_spr into the shown Copper lists */
void zg_spr_mode(void);                 /* blibs.c: zg_sprfm changed: the display again */
u32 c_DateStamp(u32 *ds);
u32 c_GetVPModeID(const u8 *vp);
u32 c_Output(void);
int zb_file_bytes(const char *name, const u8 **f, u32 *size);
int zb_dir_ent(const char *name, u32 *ent);
u32 c_OpenFont(const u8 *ta);
void c_CloseFont(u8 *tf);
void zb_font_add(u8 *tf);               /* bmore.c: a TextFont onto graphics' list (OpenFont finds it) */
u32 c_NextTagItem(u32 **pp);
extern u8 zb_font_quiet;                /* bfont.c */
u32 c_TypeOfMem(u32 a);                 /* blob.c: the memory attributes of a, 0 outside the program's memory */
u32 zb_cia_irq(int c, u32 icr);
void zb_screen_frame(void);
void zb_screen_tick(void);
void zb_lof_frame(void);
void zb_screen_report(void);
u32 zb_line(void);
void zb_wait_lines(u32 n);
void zb_waitblit(void);
void zb_blank_view(void);
u32 zb_text(const char *t, u32 n);      /* btext.c: the program's text, on the display while it shows nothing (16.55) */
void zb_text_show(void);
int zb_text_drop(void);
u32 zb_text_mem(u32 *n);                /* the page's memory, or 0 */
u32 zx_AllocMem(u32 size, u32 attrs);
/* the loader's memory (struct zh_ops of hunk.h): AllocMem and FreeMem from the program's lists */
struct zh_seg;
int zb_hunk_alloc(void *u, u32 size, u32 memf, struct zh_seg *out);
void zb_hunk_free(void *u, const struct zh_seg *s);
struct zh_info;
/* an overlaid program's root was loaded (d29 16.6): its hunk table, the overlay table's copy, the open file handle,
 * the first hunk's overlay fields; 0, or -ZE_NOMEM with nothing kept */
int zb_ovl_root(u32 ent, const u8 *f, const struct zh_info *inf, const struct zh_seg *work, u32 seg,
                const char *name);
void zx_FreeMem(u32 p, u32 size);
/* libraries from files, the exec calls that build them, semaphores, audio.device (blibload.c; d29 16.8) */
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

u32 zk_convert(u16 code, u16 q, u8 *b);   /* bkeys.c: a key-down as the console gives it */
u32 zb_libcall(u32 fn, u32 a6, u32 d0, u32 a0, u32 d1, u32 a1);    /* blobs.S: d2-d7/a2-a6 kept */
u32 zb_lib_open(const char *name, u32 version);
void zb_lib_close(u32 lib);
int zb_lib_flush(void);                 /* AllocMem short of memory: unused libraries expunged; 1 when one went */
/* blibs.c: 1 when name is a file (of the volume or RAM:), assigns followed; where gets the path it was found as */
int zb_file_exists(const char *name, char *where, u32 max);
u32 c_LoadSeg(const char *name, u32 tab, u32 fh);
u32 c_UnLoadSeg(u32 seg);
u32 c_FindName(struct zlist *l, const char *name);
void c_Enqueue(struct zlist *l, struct znode *n);
void c_Remove(struct znode *n);
u32 c_RemHead(struct zlist *l);
void zb_io_done(u8 *io);
extern u32 zb_audio_base;
u32 zb_audio_open(u8 *io, u32 unit, u32 flags);
void zb_audio_close(u8 *io);
void zb_audio_beginio(u8 *io);
void zb_audio_abort(u8 *io);
int zb_audio_pending(u8 *io);
void zb_audio_init(u32 base);
extern u32 zb_con_base;                 /* console.device (blibload.c, 16.14) */
void zb_con_init(u32 base);
u32 zb_con_open(u8 *io, u32 unit, u32 flags);
void zb_con_close(u8 *io);
void zb_con_beginio(u8 *io);
void zb_con_abort(u8 *io);
int zb_con_pending(u8 *io);
extern u32 zb_inp_base;                 /* input.device (blibload.c, 16.14) */
void zb_inp_init(u32 base);
u32 zb_inp_open(u8 *io);
void zb_inp_beginio(u8 *io);            /* binput.c (16.17) */
/* binput.c (d29 16.17): the keys and the mouse for programs */
extern u8 zi_live;                      /* someone listens: zb_irq gives the vertical blank to zi_frame */
void zi_init(void);
void zi_key(u8 sdr);                    /* the keyboard interrupt's byte */
void zi_frame(void);
void zi_win_open(u8 *w);
void zi_win_close(u8 *w);
int zi_win_on(u32 scr);                 /* binput.c: a window is open on the screen */
void zb_wb_for(u32 seg);                /* blibs.c: a Workbench screen in the list for a program that looks for it (16.31) */
void zi_activate(u8 *w);
void zi_con_units(int d);
void zb_con_input(const u8 *s, u32 n);  /* blibload.c: characters for console.device's reads */
extern u32 zb_kbd_base, zb_gp_base;     /* keyboard.device, gameport.device */
u32 zi_open(u8 *io, u32 base, u32 unit);
void zi_close(u8 *io);
void zi_beginio(u8 *io);
void zi_abort(u8 *io);
int zi_pending(u8 *io);
void c_GetSysTime(u32 *tv);
u32 c_VBeamPos(void);
/* btrack.c (d138 9.4): trackdisk.device on the images of a set of disks that starts from its boot block */
extern u32 zb_td_base;                  /* 0: there is none */
void zb_td_init(u32 base);
u32 zb_td_open(u8 *io, u32 unit);
void zb_td_close(u8 *io);
void zb_td_beginio(u8 *io);
void zb_td_abort(u8 *io);
int zb_td_pending(const u8 *io);
void zb_td_key(int disk);               /* Amiga+F1 to F10, Shift: 11 to 20: that disk of the set into DF0: */
void zb_td_frame(void);                 /* the vertical blank: a change under way */
int zb_mine(u32 p, u32 n);              /* blob.c: n bytes at p all in the program's memory */
int zb_img_read(u32 off, u32 nx, u32 pos, u8 *buf, u32 n);     /* blibs.c */
/* bmore.c, bmath.c (d29 16.12): the libraries beyond the four (utility and the math ones), the ROM font */
#define ZB_NXLIB 13                     /* utility, mathffp, mathtrans, mathieeedoubbas/-doubtrans, -singbas/-singtrans,
                                         * diskfont (16.13), keymap, gadtools (16.17), lowlevel (16.18), icon (16.39), asl (16.41) */
extern u32 zb_xlib[ZB_NXLIB];           /* their bases: zine_blk lib numbers 4 and on (kernel/zine.h) */
void zb_more_init(u32 (*take)(u32));
u32 zb_more_open(const char *name, u32 version);
int zb_more_close(u32 lib);
void zb_rp_font(u8 *rp);                /* a RastPort's font the default one (topaz 8) */
u32 c_AllocVec(u32 size, u32 attrs);
void c_FreeVec(u32 p);
u32 c_Write(u32 fh, const char *buf, s32 n);
u32 c_Read(u32 fh, char *buf, s32 n);
void c_AddTail(struct zlist *l, struct znode *n);
#define IB_VIEWLORD(ib) ((ib) + ZO_IntuitionBase_ViewLord)      /* Intuition's own View */
void *zmemset(void *d, int c, u32 n);
void *zmemcpy(void *d, const void *s, u32 n);
/* btask.c (d29 16.16): more than one task. Until the program makes a second task (zt_on 0) every call works as for
 * one; zt_need is a switch waiting for a moment it may happen (blobs.S tests it at an interrupt's return) */
extern u8 zt_on, zt_need;
u32 zb_frames(void);                    /* blibs.c: frames since the start (CIA-A's time-of-day counter) */
int zb_timer_poll(void);                /* blibs.c: the timer requests that are due completed; how many */
int zb_timer_busy(void);                /* blibs.c: 1 while a timer request waits */
u16 zt_dis(void);                       /* interrupts held off (INTENA's master bit); the old state for zt_en */
void zt_en(u16 s);
void zt_check(void);                    /* at a moment a switch may happen: a waiting one done */
int zt_sleep(u32 frames);               /* the task sleeps that many frames: 1, or 0 when it could not (one task) */
void zt_tick(void);                     /* the vertical blank (zb_irq): sleepers and timers woken, the quantum */
u32 zt_exit_child(u32 code);            /* dos Exit in a task that is not the first: it ends; else back */
u32 c_Wait(u32 sigs);
void c_Signal(u32 task, u32 sigs);
u32 c_SetSignal(u32 sigs, u32 mask);
u32 c_SetExcept(u32 sigs, u32 mask);
void c_Cause(struct zint *iv);
void zb_port_put(u8 *mp, struct znode *m, u8 type);   /* blibs.c: a message onto a port, its task told */
int zb_audio_busy(void);                /* blibload.c: 1 while audio.device has writes queued or playing */
u32 zb_audio_irq(u32 pend);             /* blibload.c: the audio interrupts that are audio.device's; their bits */
extern u32 zb_aud_done, zb_aud_irqs, zt_switches;   /* counters for the trace build's line */
