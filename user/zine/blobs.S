/* SPDX-License-Identifier: GPL-2.0-only */
/* ZINE's blob, the assembly part (DESIGN D29; blob.h): the header, the entry from the kernel, the CPU's vectors, the
 * way into the program and the ways out of it, and the exec functions that must keep every register (5.2).
 *
 * The blob is a ZEXE image (tools/mkzexe.py) that /bin/zine relocates into a block of its own; the kernel checks the
 * "ZINB" header at offset 32 (kernel/zine.h ZINB_OFF) and calls offset 0 in supervisor mode, interrupts masked, with
 * the struct zine_args on the stack. */
#define ZEXEC 0x0800
#define IDNEST (ZEXEC + 294)
#define TDNEST (ZEXEC + 295)

    .section .text.start,"ax"
    .globl  _start
_start:
    bra.w   zb_entry
    .ascii  "ZEXE"                  /* filled in by tools/mkzexe.py */
    .long   0, 0, 0, 0, 0, 0
    .ascii  "ZINB"                  /* +32: kernel/zine.h ZINB_MAGIC, the layout, the file's CRC32 (tools/mkzblob.py) */
    .long   2                       /* ZINE_LAYOUT (2 since d29 16.23) */
    .long   0

/* long entry(struct zine_args *): the plan first, on the kernel's stack (nothing is touched yet: a refusal returns
 * here and the kernel resumes as if nothing happened); then the ZINE block's own stack and the session */
zb_entry:
    move.l  4(%sp),-(%sp)
    jsr     zb_prepare
    addq.l  #4,%sp
    tst.l   %d0
    bne.s   1f
    move.l  zb_stack_top,%sp
    jsr     zb_run                  /* never returns */
1:  moveq   #0,%d1
    rts

    .text
/* ---- the CPU's vectors (8.2): one entry for every exception, one for the interrupts ---- */

/* every exception without its own meaning: the program crashed (9.1). The registers and the frame go to C. */
    .globl  zv_crash
zv_crash:
    move.w  #0x2700,%sr
    movem.l %d0-%d7/%a0-%a6,-(%sp)
    move.l  %sp,-(%sp)
    jsr     zb_crash                /* never returns */

/* the line-F vector (11): a 68030 MMU instruction (PMOVE, PFLUSH, PLOAD, PTEST) on a CPU without that MMU is taken
 * as the no-op it is with the MMU off (zb_linef, blob.c); anything else is a crash as above */
    .globl  zv_linef
zv_linef:
    movem.l %d0-%d7/%a0-%a6,-(%sp)
    move.l  %sp,-(%sp)
    jsr     zb_linef
    tst.l   %d0
    bne.s   1f
    addq.l  #4,%sp
    movem.l (%sp)+,%d0-%d7/%a0-%a6
    rte
1:  jsr     zb_crash                /* never returns; its argument is still on the stack */
/* the illegal-instruction vector (4): the 68020/030's MOVEC to or from CAAR on a 68040/060, which has no CAAR, is
 * taken as a no-op (zb_illegal, blob.c, d29 16.15); anything else is a crash as above */
    .globl  zv_illegal
zv_illegal:
    movem.l %d0-%d7/%a0-%a6,-(%sp)
    move.l  %sp,-(%sp)
    jsr     zb_illegal
    tst.l   %d0
    bne.s   1f
    addq.l  #4,%sp
    movem.l (%sp)+,%d0-%d7/%a0-%a6
    rte
1:  jsr     zb_crash                /* never returns; its argument is still on the stack */
    .globl  zb_getusp, zb_setusp
zb_getusp:
    move.l  %usp,%a0
    move.l  %a0,%d0
    rts
zb_setusp:
    move.l  4(%sp),%a0
    move.l  %a0,%usp
    rts

/* the spurious interrupt (vector 24) */
    .globl  zv_spurious
zv_spurious:
    rte

/* the autovectors 25-31: exec's dispatch (8.3), in C; d0/d1/a0/a1/a5/a6 saved (handlers may destroy them) */
    .globl  zv_irq
zv_irq:
    movem.l %d0-%d1/%a0-%a1/%a5-%a6,-(%sp)
    move.l  26(%sp),zb_irq_pc       /* the interrupted PC (the trace build samples it, 16.13) */
    moveq   #0,%d0
    move.w  30(%sp),%d0             /* the format/vector word: 24 bytes of registers, SR, PC */
    and.w   #0x0FFF,%d0
    lsr.w   #2,%d0
    move.l  %d0,-(%sp)
    jsr     zb_irq
    addq.l  #4,%sp
    tst.b   zt_need                 /* a task switch waiting (d29 16.16; never set with one task) */
    bne.s   2f
1:  movem.l (%sp)+,%d0-%d1/%a0-%a1/%a5-%a6
    rte
2:  btst    #5,24(%sp)              /* only a task interrupted in user mode, */
    bne.s   1b
    move.w  30(%sp),%d0             /* in a format 0 frame, */
    and.w   #0xF000,%d0
    bne.s   1b
    tst.b   TDNEST                  /* neither Forbid nor Disable, */
    bpl.s   1b
    tst.b   IDNEST
    bpl.s   1b
    move.l  26(%sp),%d0             /* and in its own code, not inside a ZINE call */
    cmp.l   #_start,%d0
    bcs.s   3f
    cmp.l   #zb_text_end,%d0
    bcs.s   1b
3:  movem.l (%sp)+,%d0-%d1/%a0-%a1/%a5-%a6
    bra.w   zt_swout

/* ---- the stop watch (d29 16.38): the CPU's vector table is ZINE's own (zb_vt, blob.c); its entries go on through the
 * low page's vector, where programs put theirs. The interrupts look first for Ctrl+Esc and for both mouse buttons:
 * the right one up, no new byte from the keyboard and nothing counted is the way nearly always. ---- */
    .globl  zw_fwd, zw_irq1, zw_irq2, zw_irq3, zw_irq4, zw_irq5, zw_irq6
.macro ZWATCH n
zw_irq\n:
    move.l  %d0,-(%sp)
    move.b  0xBFEC01,%d0            /* CIA-A's SDR: reading it changes nothing (the ICR is never read here) */
    cmp.b   zw_sdr,%d0
    bne.w   zw_slow
    btst.b  #2,0xDFF016             /* POTGOR: the right button (1: up) */
    bne.s   1f
    tst.b   zw_up                   /* down, and seen up before: a button (else a line the program holds down) */
    bne.w   zw_slow
    bra.s   2f
1:  st      zw_up
2:  tst.b   zw_busy
    bne.w   zw_slow
    move.l  (4*(24+\n)).w,%d0
    cmp.l   #zw_irq\n,%d0           /* this very entry, copied into the low page (zw_heal) */
    beq.w   zw_irqh
    move.l  (%sp),-(%sp)
    move.l  %d0,4(%sp)
    move.l  (%sp)+,%d0
    rts
.endm
    ZWATCH  1
    ZWATCH  2
    ZWATCH  3
    ZWATCH  4
    ZWATCH  5
    ZWATCH  6
zw_slow:
    movem.l %d1/%a0-%a1,-(%sp)
    moveq   #0,%d0                  /* (16 bytes of registers, then SR, PC, format/vector) */
    move.w  16(%sp),%d0
    move.l  %d0,-(%sp)              /* the interrupted SR and PC */
    move.l  22(%sp),-(%sp)
    move.w  30(%sp),%d0
    and.w   #0x0FFF,%d0
    move.l  %d0,-(%sp)
    jsr     zw_look
    lea     12(%sp),%sp
    movem.l (%sp)+,%d1/%a0-%a1
    move.l  (%sp)+,%d0
zw_fwd:                             /* any exception: on through the low page's vector, every register kept */
    cmp.l   #zw_fwd,0x10.w          /* (the table copied into the low page: its vectors first) */
    beq.s   1f
    cmp.l   #zw_fwd,0x20.w
    bne.s   2f
1:  bsr.s   zw_healr
2:  subq.l  #4,%sp
    movem.l %d0/%a0,-(%sp)
    moveq   #0,%d0
    move.w  18(%sp),%d0
    and.w   #0x0FFF,%d0
    move.l  %d0,%a0
    move.l  (%a0),8(%sp)
    movem.l (%sp)+,%d0/%a0
    rts

zw_irqh:                            /* an interrupt's entry found itself in the low page */
    move.l  (%sp)+,%d0
    bsr.s   zw_healr
    bra.s   zw_fwd
zw_healr:
    movem.l %d0-%d1/%a0-%a1,-(%sp)
    jsr     zw_heal
    movem.l (%sp)+,%d0-%d1/%a0-%a1
    rts

/* the privilege violation (vector 8): ZINE's own privileged steps taken from user mode (Supervisor, SetSR, the cache
 * flush, the way out); any other is a crash */
    .globl  zv_priv
zv_priv:
    cmp.l   #zs_sv,2(%sp)
    beq.w   1f
    cmp.l   #zs_catch,2(%sp)
    beq.w   zb_goback
    cmp.l   #zs_setsr,2(%sp)
    beq.w   3f
    cmp.l   #zs_flush,2(%sp)
    beq.w   4f
    cmp.l   #zs_cc,2(%sp)
    beq.w   5f
    cmp.l   #zs_super,2(%sp)
    beq.w   6f
    cmp.l   #zs_user,2(%sp)
    beq.w   7f
    cmp.l   #zs_switch,2(%sp)
    beq.w   8f
    bra.w   zv_crash
8:  move.l  #zs_switch_ret,2(%sp)   /* a task switch (zt_yield): the task goes on there when it runs again */
    bra.w   zt_swout
1:  move.l  #zs_rts,2(%sp)          /* Supervisor: the function runs in supervisor mode, its rte returns through an rts, */
                                    /* and the caller's return address stays on the user stack meanwhile, as AmigaOS has */
                                    /* it: Floppy's demos drop to user mode in the function and go on (16.65) */
    cmp.w   #0x4E7A,(%a5)           /* "movec vbr,Rn; rte": 0, where the program's vectors are (the stop watch has the */
    beq.s   2f                      /* CPU's own table in ZINE's memory, 16.38) */
    cmp.w   #0x4E7B,(%a5)           /* "movec Rn,vbr; rte" with 0: that table again */
    beq.s   2f
9:  jmp     (%a5)
2:  cmp.w   #0x4E73,4(%a5)
    bne.s   9b
    move.l  %d0,-(%sp)
    move.w  2(%a5),%d0
    and.w   #0x0FFF,%d0
    cmp.w   #0x0801,%d0
    bne.s   2f
    moveq   #0,%d0
    move.w  2(%a5),%d0
    rol.w   #4,%d0
    and.w   #15,%d0
    cmp.w   #15,%d0
    bne.s   zw_vbr0
2:  move.l  (%sp)+,%d0
    jmp     (%a5)
zw_vbr0:
    btst    #0,1(%a5)
    bne.s   zw_vbrw
    jmp     zw_vbrr0(%pc,%d0.w*8)
zw_vbrw:
    jmp     zw_vbrw0(%pc,%d0.w*8)
zw_vbrr0:
    .irp    n,0,1,2,3,4,5,6,7
    move.l  (%sp)+,%d0
    moveq   #0,%d\n
    rte
    nop
    .endr
    .irp    n,0,1,2,3,4,5,6
    move.l  (%sp)+,%d0
    suba.l  %a\n,%a\n
    rte
    nop
    .endr
zw_vbrw0:
    .irp    n,0,1,2,3,4,5,6,7
    move.l  (%sp)+,%d0
    tst.l   %d\n
    bra.w   zw_vbrset
    .endr
    .irp    n,0,1,2,3,4,5,6
    move.l  (%sp)+,%d0
    tst.l   %a\n
    bra.w   zw_vbrset
    .endr
zw_vbrset:
    bne.s   zw_vbrgo
    move.l  %d0,-(%sp)
    move.l  #zb_vt,%d0
    movec   %d0,%vbr
    move.l  (%sp)+,%d0
    rte
zw_vbrgo:
    jmp     (%a5)
3:  move.l  %d0,%a0                 /* SetSR(new d0, mask d1) from user mode: the frame's SR is changed */
    moveq   #0,%d0
    move.w  (%sp),%d0
    move.l  %d0,-(%sp)              /* the old SR, the answer */
    move.l  %a0,%d0
    and.w   %d1,%d0
    not.w   %d1
    and.w   %d1,4(%sp)
    not.w   %d1
    or.w    %d0,4(%sp)
    move.l  (%sp)+,%d0
    move.l  #zs_rts,2(%sp)          /* back to the caller through an rts */
    rte
4:  move.l  %d0,-(%sp)              /* the cache flush */
    jsr     zb_flush
    move.l  (%sp)+,%d0
    move.l  #zs_rts,2(%sp)
    rte
5:  bsr.w   zs_cck                  /* CacheControl(d0 bits, d1 mask) -> d0 the old bits */
    move.l  #zs_rts,2(%sp)
    rte
6:  movem.l %d1/%a0,-(%sp)          /* SuperState from user mode: supervisor mode with the caller's SR otherwise, on */
    move.l  %usp,%a0                /* the caller's own stack, d0 the system stack without this frame (the RKRM */
    move.l  4(%sp),-(%a0)           /* autodoc: "oldSysStack ... save this"). Every other register is kept: boot */
    move.l  (%sp),-(%a0)            /* blocks go on with A1 after it (d138 9). */
    move.w  8(%sp),%d1
    or.w    #0x2000,%d1
    lea     16(%sp),%sp             /* (d1, a0 and the format 0 frame, 020-060: SR, PC, format/vector) */
    move.l  %sp,%d0
    move.l  %a0,%sp
    move.w  %d1,%sr
    movem.l (%sp)+,%d1/%a0
    rts
7:  move.l  #zs_rts,2(%sp)          /* UserState from user mode: already there, nothing to do */
    rte

/* ---- exec functions that keep every register (5.2) ---- */
    .globl  zx_Disable, zx_Enable, zx_Forbid, zx_Permit, zx_GetCC, zx_Supervisor, zx_SetSR, zx_CacheClearU
zx_Disable:
    move.w  #0x4000,0xDFF09A
    addq.b  #1,IDNEST
    rts
zx_Enable:
    subq.b  #1,IDNEST
    bge.s   1f
    move.w  #0xC000,0xDFF09A
    tst.b   zt_need                 /* a switch held while disabled (16.16) */
    beq.s   1f
    tst.b   TDNEST
    bmi.s   zt_late
1:  rts
zx_Forbid:
    addq.b  #1,TDNEST
    rts
zx_Permit:
    subq.b  #1,TDNEST
    bge.s   1f
    tst.b   zt_need                 /* a switch held while forbidden (16.16) */
    beq.s   1f
    tst.b   IDNEST
    bmi.s   zt_late
1:  rts
/* zt_late: a switch that waited, now (every register kept): from Permit, Enable and the calls that may ready a task
 * of higher priority (CFS below) */
    .globl  zt_late
zt_late:
    tst.b   TDNEST
    bpl.s   1f
    tst.b   IDNEST
    bpl.s   1f
    movem.l %d0-%d1/%a0-%a1,-(%sp)
    clr.l   -(%sp)
    jsr     zt_yield
    addq.l  #4,%sp
    movem.l (%sp)+,%d0-%d1/%a0-%a1
1:  rts

/* ---- task switching (d29 16.16; btask.c has the lists and the choice) ----
 * zt_yield(why): from a task in user mode its privileged instruction traps (zv_priv: zt_swout with the task going
 * on at zs_switch_ret, answering 1); in supervisor mode it does nothing and answers 0. why is in d0 for zt_pick. */
    .globl  zt_yield, zs_switch, zs_switch_ret, zt_swout, zt_idle, zt_ret
zt_yield:
    move.l  4(%sp),%d0
zs_switch:
    ori.w   #0,%sr
    moveq   #0,%d0
    rts
zs_switch_ret:
    moveq   #1,%d0
    rts
/* the running task saved (the system stack holds its format 0 frame; every register is the task's) into its record
 * (struct zt: d0-d7/a0-a6 0, USP 60, PC 64, SR 68, the FPU from 70), the next one chosen and run by rte */
zt_swout:
    move.w  #0x2700,%sr
    move.l  %a0,-(%sp)
    move.l  zt_cur,%a0
    movem.l %d0-%d7,(%a0)
    movem.l %a1-%a6,36(%a0)
    move.l  (%sp)+,32(%a0)
    move.l  %usp,%a1
    move.l  %a1,60(%a0)
    move.w  (%sp),68(%a0)
    move.l  2(%sp),64(%a0)
    tst.b   zt_fpu
    beq.s   1f
    jsr     zt_fpsave               /* bfpu.S */
1:  move.l  zb_stack_top,%sp        /* the frame dropped: nothing else is on the system stack */
    jsr     zt_pick                 /* btask.c: zt_cur the one to run */
    move.l  zt_cur,%a0
    tst.b   zt_fpu
    beq.s   2f
    jsr     zt_fprest
2:  move.l  60(%a0),%a1
    move.l  %a1,%usp
    clr.w   -(%sp)                  /* format 0 */
    move.l  64(%a0),-(%sp)
    move.w  68(%a0),-(%sp)
    movem.l (%a0),%d0-%d7
    movem.l 36(%a0),%a1-%a6
    move.l  32(%a0),%a0
    rte
/* nobody ready (zt_pick): the CPU stopped until an interrupt, then masked again */
zt_idle:
    stop    #0x2000
    move.w  #0x2700,%sr
    rts
/* a task's entry returned (its return address): d0 its code (btask.c zt_exit, never returns) */
zt_ret:
    move.l  %d0,-(%sp)
    jsr     zt_exit
zx_GetCC:
    move.w  %ccr,-(%sp)
    moveq   #0,%d0
    move.w  (%sp)+,%d0
    rts
/* Supervisor(a5 = function): from user mode by the privilege violation (above); called in supervisor mode, the
 * frame is built here: SR, the return address, format 0 */
zx_Supervisor:
zs_sv:
    ori.w   #0,%sr                  /* privileged: traps in user mode, does nothing in supervisor mode */
    subq.l  #4,%sp
    move.l  4(%sp),2(%sp)
    move.w  #0,6(%sp)
    move.w  %sr,(%sp)
    jmp     (%a5)
/* SetSR(newSR d0, mask d1) -> the old SR */
zx_SetSR:
zs_setsr:
    ori.w   #0,%sr
    move.l  %d2,-(%sp)              /* supervisor mode: done here */
    move.w  %sr,%d2
    and.w   %d1,%d0
    not.w   %d1
    and.w   %d2,%d1
    or.w    %d1,%d0
    move.w  %d0,%sr
    moveq   #0,%d0
    move.w  %d2,%d0
    move.l  (%sp)+,%d2
    .globl  zs_rts, zx_chain, zs_catch, zs_goon
zs_rts:
zx_chain:                               /* the server chains' handler in IntVects (blob.c runs the chain itself) */
    rts
    .globl  zs_one
zs_one:                                 /* yes, nothing to do (ExtendFont) */
    moveq   #1,%d0
    rts
zs_goon:                                /* a server that leaves the interrupt to the next one (Z set): the CIA
                                         * resources' own nodes in the PORTS and EXTER chains (round 10) */
    moveq   #0,%d0
    rts
/* SuperState() (-150): from user mode by the privilege violation (above); in supervisor mode it does nothing and
 * answers 0 (the RKRM autodoc) */
    .globl  zx_SuperState, zx_UserState
zx_SuperState:
zs_super:
    ori.w   #0,%sr
    moveq   #0,%d0
    rts
/* UserState(d0 the system stack SuperState gave) (-156): back to user mode on the same stack, the system stack d0
 * again; from user mode nothing (above) */
zx_UserState:
zs_user:
    ori.w   #0,%sr
    move.l  %a0,-(%sp)              /* (every register is kept) */
    move.l  %sp,%a0
    move.l  %a0,%usp                /* this stack becomes the user stack */
    move.l  %d0,%sp
    andi.w  #0xDFFF,%sr             /* user mode: the stack is the user stack from here */
    move.l  (%sp)+,%a0
    rts
/* CacheClearU(), CacheClearE() */
zx_CacheClearU:
zs_flush:
    ori.w   #0,%sr
    movem.l %d0-%d1/%a0-%a1,-(%sp)
    jsr     zb_flush
    movem.l (%sp)+,%d0-%d1/%a0-%a1
    rts

/* CacheControl(d0 bits, d1 mask) (exec, -648): from user mode by the privilege violation, in supervisor mode here */
    .globl  zs_CacheControl
zs_CacheControl:
zs_cc:
    ori.w   #0,%sr
zs_cck:                                 /* a0 and a1 kept, d1 the mask's complement, as AmigaOS has it (measured on 3.1,
                                         * 16.65: CSL's Quicktro calls it from its interrupt and goes on with a0) */
    movem.l %d1/%a0-%a1,-(%sp)
    move.l  %d1,-(%sp)
    move.l  %d0,-(%sp)
    jsr     zb_cachectl
    addq.l  #8,%sp
    movem.l (%sp)+,%d1/%a0-%a1
    not.l   %d1
    rts

/* ---- the ways out (9.1) ----
 * The program's return address (its rts), dos Exit, exec ColdReboot and every vector ZINE does not have reach
 * zs_catch with zr_how set: from user mode its privileged instruction traps (zv_priv sends it to zb_goback), in
 * supervisor mode it falls through. */
    .globl  zx_rts, zx_Exit, zx_ColdReboot, zx_unsup
zx_rts:
    tst.b   zt_on                   /* a program that detached goes on in its other process (16.16) */
    beq.s   1f
    move.l  %d0,-(%sp)
    jsr     zt_leave                /* back when the session ends here */
    move.l  (%sp)+,%d0
1:  move.l  %d0,zr_code
    move.l  #1,zr_how               /* ZH_RETURN */
    bra.w   zs_catch
zx_Exit:
    tst.b   zt_on                   /* in a task that is not the first: that task ends (16.16) */
    beq.s   2f
    move.l  %d1,-(%sp)
    jsr     zt_exit_child           /* back only in the first process */
    addq.l  #4,%sp
2:  tst.l   zb_depth                /* inside a command dos Execute runs (16.11): the command ends, its caller goes on */
    beq.s   1f
    move.l  %d1,%d0
    bra.w   zb_segret
1:  tst.b   zt_on
    beq.s   3f
    move.l  %d1,-(%sp)
    jsr     zt_leave
    move.l  (%sp)+,%d1
3:  move.l  %d1,zr_code
    move.l  #2,zr_how               /* ZH_EXIT */
    bra.w   zs_catch
zx_ColdReboot:
    move.l  #3,zr_how               /* ZH_REBOOT */
    bra.s   zs_catch
/* a vector ZINE does not have: its slot is "jsr zx_unsup", so the return address is the slot + 6. One of graphics' or
 * Intuition's may be in the drawing library read beside the program (blob.c zb_late, d29 16.25): then the call goes on through its slot */
zx_unsup:
    movem.l %d0-%d1/%a0-%a1,-(%sp)
    move.l  16(%sp),-(%sp)
    jsr     zb_late
    addq.l  #4,%sp
    tst.l   %d0
    movem.l (%sp)+,%d0-%d1/%a0-%a1
    beq.s   1f
    subq.l  #6,(%sp)                /* the slot again */
    rts
1:
    move.l  %d1,zr_d1               /* dos's first argument: a text, often (zb_back shows it) */
    move.l  (%sp),zr_ret6
    move.l  4(%sp),zr_callpc
    move.l  #4,zr_how               /* ZH_UNSUP */
zs_catch:
    ori.w   #0,%sr
    .globl  zb_goback
zb_goback:
    move.w  #0x2700,%sr
    move.l  zb_stack_top,%sp
    jsr     zb_back                 /* never returns */

/* ---- helpers for C ---- */
    .globl  zb_setvbr, zb_flush, zb_go, zb_leave, zb_call, zb_putch
zb_setvbr:
    move.l  4(%sp),%d0
    movec   %d0,%vbr
    rts
/* zb_mmu_save(m): 040/060 only (AttnFlags bit 3 or 7). TC, ITT0, ITT1, DTT0, DTT1, URP, SRP into m[1..7] and bit 0
 * of m[0]; the 060's PCR into m[8] and bit 1; bit 2 when an FPU answers (16.14). Probed as zenixboot does, with the
 * illegal-instruction and line-F vectors caught (an EC/LC part may lack the MMU's registers; only a 68060 has PCR,
 * Emu68 reports a 68040). Supervisor mode, interrupts masked. */
    .globl  zb_mmu_save, zb_mmu_back
zb_mmu_save:
    move.l  4(%sp),%a0
    movem.l %a2-%a4,-(%sp)
    movec   %vbr,%a1
    move.l  0x10(%a1),-(%sp)
    move.l  0x2C(%a1),-(%sp)
    lea     9f(%pc),%a2
    move.l  %a2,0x10(%a1)
    move.l  %a2,0x2C(%a1)
    move.l  %sp,%a3
    clr.l   (%a0)
    lea     1f(%pc),%a4             /* a trap goes on at 1: (the PCR) */
    .long   0x4E7A0003              /* movec tc,d0 */
    move.l  %d0,4(%a0)
    .long   0x4E7A0004              /* movec itt0,d0 */
    move.l  %d0,8(%a0)
    .long   0x4E7A0005              /* itt1 */
    move.l  %d0,12(%a0)
    .long   0x4E7A0006              /* dtt0 */
    move.l  %d0,16(%a0)
    .long   0x4E7A0007              /* dtt1 */
    move.l  %d0,20(%a0)
    .long   0x4E7A0806              /* urp */
    move.l  %d0,24(%a0)
    .long   0x4E7A0807              /* srp */
    move.l  %d0,28(%a0)
    or.b    #1,3(%a0)
1:  lea     2f(%pc),%a4
    .long   0x4E7A0808              /* movec pcr,d0 (68060 only) */
    move.l  %d0,32(%a0)
    or.b    #2,3(%a0)
2:  lea     3f(%pc),%a4             /* bit 2: an FPU that answers (16.14; not an EC/LC part, not switched off) */
    .long   0xF200B000              /* fmove.l fpcr,d0 */
    or.b    #4,3(%a0)
3:  move.l  (%sp)+,0x2C(%a1)
    move.l  (%sp)+,0x10(%a1)
    movem.l (%sp)+,%a2-%a4
    rts
9:  move.l  %a3,%sp                 /* the instruction does not exist here: its frame dropped */
    jmp     (%a4)
/* zb_mmu030_off(): a program's 68030 translation off: 0 to TC, TT0 and TT1, the ATC flushed. A part without these
 * instructions traps: the vectors for it stand in page 0 with VBR 0 (the program's low memory: Zenix's comes back over
 * it right after, and the kernel's resume sets Zenix's VBR). Interrupts are masked. */
    .globl  zb_mmu030_off
zb_mmu030_off:
    lea     1f(%pc),%a0
    move.l  %a0,0x10
    move.l  %a0,0x2C
    move.l  %a0,0xE0
    moveq   #0,%d0
    movec   %d0,%vbr
    move.l  %sp,%a1
    move.l  %d0,-(%sp)
    move.l  %sp,%a0
    .long   0xF0104000              /* pmove (a0),tc */
    .long   0xF0100800              /* pmove (a0),tt0 */
    .long   0xF0100C00              /* pmove (a0),tt1 */
    .long   0xF0002400              /* pflusha */
1:  move.l  %a1,%sp
    rts
/* zb_mmu_back(m): what zb_mmu_save read, written back (the data cache pushed before the mapping changes, the
 * translation cache flushed after) */
zb_mmu_back:
    move.l  4(%sp),%a0
    btst    #0,3(%a0)
    beq.s   1f
    .word   0xF4F8                  /* cpusha bc */
    moveq   #0,%d0
    .long   0x4E7B0003              /* movec d0,tc: translation off while the rest is written */
    .word   0xF518                  /* pflusha */
    move.l  8(%a0),%d0
    .long   0x4E7B0004
    move.l  12(%a0),%d0
    .long   0x4E7B0005
    move.l  16(%a0),%d0
    .long   0x4E7B0006
    move.l  20(%a0),%d0
    .long   0x4E7B0007
    move.l  24(%a0),%d0
    .long   0x4E7B0806
    move.l  28(%a0),%d0
    .long   0x4E7B0807
    move.l  4(%a0),%d0
    .long   0x4E7B0003              /* then Zenix's TC */
    .word   0xF518
1:  btst    #1,3(%a0)
    beq.s   2f
    move.l  32(%a0),%d0
    .long   0x4E7B0808              /* movec d0,pcr */
2:  rts

/* the caches flushed after writing code (CLAUDE.md): CACR's clear bit on 020/030, cpusha bc on 040/060 and Emu68
 * (never cinva); the CPU from ExecBase's AttnFlags as AmigaOS reported them (bootinfo). Supervisor mode only. */
zb_flush:
    move.w  zb_attn+2,%d0          /* the CPU flags zb_prepare kept: the low page may be Zenix's again (review 2026-10-31) */
    and.w   #0x0088,%d0
    bne.s   1f
    movec   %cacr,%d0
    or.w    #0x0008,%d0
    movec   %d0,%cacr
    rts
1:  .word   0xF4F8                  /* cpusha bc */
    rts
/* what a program finds 124 bytes from its first a6: AmigaOS 3.1 starts programs with a6 in the Kickstart's own code, where
 * this word is (measured). Paradisio reads the chips' version there, before it sets a6 to the chips, and takes an 8 in
 * the last digit as AGA (docs/d29-zine.md 16.58) */
    .balign 2
zb_a6:
    .word   0x6118
/* zb_go(pc, usp, d0, a0, -, a3): into the program in user mode, interrupts on (6); a3 the address of its first
 * segment's link longword (seglist << 2), as programs started from a Shell find it: some decrunchers' first
 * instructions walk the segment list from there */
zb_go:
    move.l  4(%sp),%a1
    move.l  8(%sp),%a2
    move.l  %a2,%usp
    move.l  12(%sp),%d0
    move.l  16(%sp),%a0
    lea     zb_a6-124(%pc),%a6
    move.l  24(%sp),%a3
    move.l  zb_stack_top,%sp
    clr.w   -(%sp)                  /* format 0 */
    move.l  %a1,-(%sp)
    clr.w   -(%sp)                  /* SR: user mode, no interrupt mask */
    moveq   #0,%d1
    moveq   #0,%d2
    moveq   #0,%d3
    moveq   #0,%d4
    moveq   #0,%d5
    moveq   #0,%d6
    moveq   #0,%d7
    sub.l   %a1,%a1
    sub.l   %a2,%a2
    sub.l   %a4,%a4
    sub.l   %a5,%a5
    rte
/* zb_runseg(pc, usp, d0, a0, a3): a command dos Execute runs (blibs.c run_file; d29 16.11), on the same task as a
 * Shell runs one: its own stack (usp, the return address zb_segret on it and the stack's size at 4(sp)), d0 and a0
 * its argument line, a3 its segment list's first link and a6 as zb_go gives; every other register clear. The
 * caller's stack in zb_segsp (blibs.c keeps the one before, for a command inside a command). Back with d0 the
 * command's return code, from its rts or dos Exit (zx_Exit); d2-d7/a2-a6 kept */
    .globl  zb_runseg, zb_segret
zb_runseg:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  %sp,zb_segsp
    move.l  48(%sp),%a5
    move.l  52(%sp),%a1
    move.l  56(%sp),%d0
    move.l  60(%sp),%a0
    move.l  64(%sp),%a3
    move.l  %a1,%sp
    lea     zb_a6-124(%pc),%a6
    moveq   #0,%d1
    moveq   #0,%d2
    moveq   #0,%d3
    moveq   #0,%d4
    moveq   #0,%d5
    moveq   #0,%d6
    moveq   #0,%d7
    sub.l   %a1,%a1
    sub.l   %a2,%a2
    sub.l   %a4,%a4
    jmp     (%a5)
zb_segret:
    move.l  zb_segsp,%sp
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
/* zb_leave(resume, d0, d1): to the kernel's resume routine */
zb_leave:
    move.l  4(%sp),%a0
    move.l  8(%sp),%d0
    move.l  12(%sp),%d1
    jmp     (%a0)
/* zb_call(code, data, d1): an interrupt handler or server as exec calls it (8.3) -> 1 when it returned Z clear */
zb_call:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  48(%sp),%a5
    move.l  52(%sp),%a1
    move.l  56(%sp),%d1
    lea     0xDFF000,%a0
    move.l  #ZEXEC,%a6
    jsr     (%a5)
    sne     %d0
    and.l   #1,%d0
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
/* zb_putch(proc, &a3, c): RawDoFmt's PutChProc with d0 the character and a3 its data (which it may move on) */
zb_putch:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  48(%sp),%a0
    move.l  52(%sp),%a1
    move.l  (%a1),%a3
    move.l  56(%sp),%d0
    move.l  %a1,-(%sp)
    jsr     (%a0)
    move.l  (%sp)+,%a1
    move.l  %a3,(%a1)
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts

/* ---- the register-to-C stubs of the other functions (CF: zcf.i) ---- */
#include "zcf.i"
/* CFS: as CF, then a task switch the call made due (it readied a task of higher priority) taken at once (16.16) */
.macro CFS name, fn, n, r1=%d0, r2=%d0, r3=%d0, r4=%d0
    CF  \name\()_c, \fn, \n, \r1, \r2, \r3, \r4
    .globl  \name
\name:
    bsr.s   \name\()_c
    tst.b   zt_need
    bne.w   zt_late
    rts
.endm
.macro CFSK name, keep, fn, n, r1=%d0, r2=%d0
    CFK \name\()_c, \keep, \fn, \n, \r1, \r2
    .globl  \name
\name:
    bsr.s   \name\()_c
    tst.b   zt_need
    bne.w   zt_late
    rts
.endm
/* MSW name: the call whose stub is name_m, then the interrupts' master switch on unless the program is inside a Disable: AmigaOS
 * ends these with exec's own Enable (measured with zintsrv, 16.65), and a program that cleared it in INTENA itself lives on it.
 * With a second argument a task switch the call made due is taken next (as CFS). The flags are d0's */
.macro MSW name, late
    .globl  \name
\name:
    bsr.w   \name\()_m
    tst.b   IDNEST
    bpl.s   1f
    move.w  #0xC000,0xDFF09A
1:
    .ifnb \late
    tst.b   zt_need
    bne.w   zt_late
    .endif
    tst.l   %d0
    rts
.endm
    /* exec */
    CF  zs_Alert, c_Alert, 1, %d7
    CF  zs_SetIntVector, c_SetIntVector, 2, %d0, %a1
    CF  zs_AddIntServer, c_AddIntServer, 2, %d0, %a1
    CF  zs_RemIntServer, c_RemIntServer, 2, %d0, %a1
/* AllocMem leaves the block's address in a1 too, as the ROM's does (measured on 3.1 and 3.2.1, with and without MEMF_CLEAR):
 * Phoenix fills its block through a1 (d29 16.73) */
    CF  zs_AllocMem_c, zx_AllocMem, 2, %d0, %d1
    .globl  zs_AllocMem
zs_AllocMem:
    bsr.s   zs_AllocMem_c
    move.l  %d0,%a1
    rts
    CF  zs_AllocAbs, c_AllocAbs, 2, %d0, %a1
    CFK zs_FreeMem, %d0/%a1, zx_FreeMem, 2, %a1, %d0
    CFK zs_AvailMem, %d1/%a0, c_AvailMem, 1, %d1
    CF  zs_AllocEntry, c_AllocEntry, 1, %a0
    CF  zs_FreeEntry, c_FreeEntry, 1, %a0
    CFK zs_Insert, %a0, c_Insert, 3, %a0, %a1, %a2
    CFK zs_AddHead, %a0, c_AddHead, 2, %a0, %a1
    CF  zs_AddTail, c_AddTail, 2, %a0, %a1
    CF  zs_Remove, c_Remove, 1, %a1
    CFK zs_RemHead, %a0, c_RemHead, 1, %a0
    CFK zs_RemTail, %a0, c_RemTail, 1, %a0
    CFK zs_Enqueue, %a0-%a1, c_Enqueue, 2, %a0, %a1
    CFK zs_FindName, %a1, c_FindName, 2, %a0, %a1
    CFK zs_FindTask, %a0, c_FindTask, 1, %a1
    CFS zs_SetTaskPri, c_SetTaskPri, 2, %a1, %d0
    CFK zs_SetSignal_m, %d1, c_SetSignal, 2, %d0, %d1
    MSW zs_SetSignal
    CF  zs_SetExcept, c_SetExcept, 2, %d0, %d1
    CFK zs_Wait_m, %d1/%a0, c_Wait, 1, %d0
    MSW zs_Wait
    CF  zs_Signal_m, c_Signal, 2, %a1, %d0
    MSW zs_Signal, late
    CFS zs_AddTask, c_AddTask, 3, %a1, %a2, %a3
    CF  zs_RemTask, c_RemTask, 1, %a1
    CFK zs_AllocSignal, %a0, c_AllocSignal, 1, %d0
    CFK zs_FreeSignal, %d0/%a0, c_FreeSignal, 1, %d0
    CFK zs_OldOpenLibrary, %a1, c_OldOpenLibrary, 1, %a1
    CFK zs_OpenLibrary, %a1, c_OpenLibrary, 2, %a1, %d0
    CF  zs_TaggedOpenLibrary, c_TaggedOpenLibrary, 1, %d0
    CF  zs_CloseLibrary, c_CloseLibrary, 1, %a1
    CF  zs_OpenResource, c_OpenResource, 1, %a1
    CF  zs_OpenDevice, c_OpenDevice, 4, %a0, %d0, %a1, %d1
    CF  zs_CloseDevice, c_CloseDevice, 1, %a1
    CF  zs_SetFunction, c_SetFunction, 3, %a1, %a0, %d0
    CF  zs_RawDoFmt, c_RawDoFmt, 4, %a0, %a1, %a2, %a3
    CFK zs_TypeOfMem, %d1/%a1, c_TypeOfMem, 1, %a1
    CF  zs_CopyMem, c_CopyMem, 3, %a0, %a1, %d0
/* the block in a0, 4 bytes before it in a1, as the ROM leaves them (zalloc step 23) */
    CF  zs_AllocVec_c, c_AllocVec, 2, %d0, %d1
    .globl  zs_AllocVec
zs_AllocVec:
    bsr.s   zs_AllocVec_c
    move.l  %d0,%a0
    move.l  %d0,%a1
    subq.l  #4,%a1
    rts
    CF  zs_FreeVec, c_FreeVec, 1, %a1
    CF  zs_AslAlloc, c_AslAlloc, 2, %d0, %a0
    CF  zs_AslAllocFile, c_AslAllocFile, 0
    CF  zs_AslFree, c_FreeVec, 1, %a0
    CF  zs_AslAsk, c_AslAsk, 2, %a0, %a1
    CF  zs_AslAskFile, c_AslAsk, 1, %a0
    CF  zs_CreatePool, c_CreatePool, 3, %d0, %d1, %d2
    CF  zs_DeletePool, c_DeletePool, 1, %a0
    CF  zs_AllocPooled, c_AllocPooled, 2, %a0, %d0
    CF  zs_FreePooled, c_FreePooled, 3, %a0, %a1, %d0
    /* graphics */
    CF  zs_LoadView, c_LoadView, 1, %a1
    CF  zs_WaitTOF, c_WaitTOF, 0
/* the blitter's three keep every register, as Kickstart 3.2.1's do (measured 2026-12-28): AMOS keeps a picture's size in d1
 * over its WaitBlit, and copied its mouse pointer over its own memory (d29 16.25) */
.macro CFKEEP name, fn
    .globl  \name
\name:
    movem.l %d0-%d1/%a0-%a1,-(%sp)
    jsr     \fn
    movem.l (%sp)+,%d0-%d1/%a0-%a1
    rts
.endm
    CFKEEP  zs_WaitBlit, c_WaitBlit
    CFKEEP  zs_OwnBlitter, c_OwnBlitter
    CFKEEP  zs_DisownBlitter, c_DisownBlitter
    CFK zs_VBeamPos, %d1/%a0-%a1, c_VBeamPos, 0       /* (d29 16.69: ScreaM's scroller keeps its place in d1) */
    CF  zs_SetRGB4, c_SetRGB4, 5, %a0, %d0, %d1, %d2, %d3
    CF  zs_LoadRGB4, c_LoadRGB4, 3, %a0, %a1, %d0
    CFK zs_InitBitMap, %d0/%a0-%a1, c_InitBitMap, 4, %a0, %d0, %d1, %d2
    CFK zs_AllocRaster_c, %d1, c_AllocRaster, 2, %d0, %d1
    .globl  zs_AllocRaster
zs_AllocRaster:                         /* (the block in a1, as AllocMem) */
    bsr.s   zs_AllocRaster_c
    move.l  %d0,%a1
    rts
    CFK zs_FreeRaster, %d0, c_FreeRaster, 3, %a0, %d0, %d1
    CF  zs_FreeBitMap, c_FreeBitMap, 1, %a0
    CF  zs_InitRastPort, c_InitRastPort, 1, %a1
    CF  zs_LoadRGB32, c_LoadRGB32, 2, %a0, %a1
    CF  zs_OpenScreenTagList, c_OpenScreenTagList, 2, %a0, %a1
    CF  zs_OpenScreen, c_OpenScreen, 1, %a0
    CF  zs_CloseScreen, c_CloseScreen, 1, %a0
    CF  zs_ScreenToFront, c_ScreenToFront, 1, %a0
    CF  zs_ScreenToBack, c_ScreenToBack, 1, %a0
    CF  zs_ShowTitle, c_ShowTitle, 2, %a0, %d0
    CF  zs_FreeCprList, c_FreeCprList, 1, %a0
    CF  zs_GetMsg_m, c_GetMsg, 1, %a0
    MSW zs_GetMsg
    CFDD zs_Open_m, c_Open, 2, %d1, %d2
    MSW zs_Open
    CFZ zs_Close_m, c_Close, 1, %d1
    MSW zs_Close
    CFDD zs_Seek_m, c_Seek, 3, %d1, %d2, %d3
    MSW zs_Seek
    CF  zs_Execute_m, c_Execute, 3, %d1, %d2, %d3
    MSW zs_Execute
    CF  zs_RunCommand_m, c_RunCommand, 4, %d1, %d2, %d3, %d4
    MSW zs_RunCommand
    CF  zs_SystemTagList_m, c_SystemTagList, 2, %d1, %d2
    MSW zs_SystemTagList
    CF  zs_UnLoadSeg, c_UnLoadSeg, 1, %d1
/* dos LoadSeg (-150): d1 the name; for an overlay node d1 0, d2 the hunk table, d3 the file (the Guru Book
 * 22.2.10.6). The answer in d0 and in d1, which the original overlay supervisor reads (17.1.76) */
    MSW zs_LoadSeg
zs_LoadSeg_m:
    move.l  %d3,-(%sp)
    move.l  %d2,-(%sp)
    move.l  %d1,-(%sp)
    jsr     c_LoadSeg
    lea     12(%sp),%sp
    move.l  %d0,%d1
    rts
    CF  zs_Cause, c_Cause, 1, %a1
    CF  zs_AddICRVector, c_AddICRVector, 3, %a6, %d0, %a1
    CF  zs_AllocMisc, c_AllocMisc, 2, %d0, %a1
    CF  zs_FreeMisc, c_FreeMisc, 1, %d0
    CF  zs_AllocPotBits, c_AllocPotBits, 1, %d0
    CF  zs_FreePotBits, c_FreePotBits, 1, %d0
    CF  zs_WritePotgo, c_WritePotgo, 2, %d0, %d1
    CF  zs_RemICRVector, c_RemICRVector, 3, %a6, %d0, %a1
    CF  zs_AbleICR, c_AbleICR, 2, %a6, %d0
    CF  zs_SetICR, c_SetICR, 2, %a6, %d0
    /* (a1 is kept: boot blocks send the same request again without loading it, d138 9) */
    CFK zs_DoIO, %a1, c_DoIO, 1, %a1
    CFSK zs_SendIO, %a1, c_SendIO, 1, %a1
    CF  zs_CheckIO, c_CheckIO, 1, %a1
    CFK zs_WaitIO, %a1, c_WaitIO, 1, %a1
    CFS zs_AbortIO, c_AbortIO, 1, %a1
    CF  zs_TimerBeginIO, c_TimerBeginIO, 1, %a1
    CF  zs_TimerAbortIO, c_TimerAbortIO, 1, %a1
    CF  zs_AddTime, c_AddTime, 2, %a0, %a1
    CF  zs_SubTime, c_SubTime, 2, %a0, %a1
    CF  zs_CmpTime, c_CmpTime, 2, %a0, %a1
    CF  zs_ReadEClock, c_ReadEClock, 1, %a0
    CF  zs_GetSysTime, c_GetSysTime, 1, %a0
    CF  zs_PutMsg_m, c_PutMsg, 2, %a0, %a1
    MSW zs_PutMsg, late
    CF  zs_ReplyMsg_m, c_ReplyMsg, 1, %a1
    MSW zs_ReplyMsg, late
    .globl  zs_WaitPort            /* a0 and d1 kept, the message in a1 too: "WaitPort, GetMsg" with a0 set once is common (d57 29.5) */
zs_WaitPort:
    movem.l %d1/%a0,-(%sp)
    CFB     zs_WaitPort_k, c_WaitPort, 1, %a0
    move.l  %d0,%a1
    movem.l (%sp)+,%d1/%a0
    rts
    CF  zs_CreateMsgPort, c_CreateMsgPort, 0
    CF  zs_DeleteMsgPort, c_DeleteMsgPort, 1, %a0
    CF  zs_OpenWindowTagList, c_OpenWindowTagList, 2, %a0, %a1
    CF  zs_OpenWindow, c_OpenWindow, 1, %a0
    CF  zs_CloseWindow, c_CloseWindow, 1, %a0
    CF  zs_ModifyIDCMP, c_ModifyIDCMP, 2, %a0, %d0
    CF  zs_SetMenuStrip, c_SetMenuStrip, 2, %a0, %a1
    CF  zs_ClearMenuStrip, c_ClearMenuStrip, 1, %a0
    CF  zs_SetPointer, c_SetPointer, 6, %a0, %a1, %d0, %d1, %d2, %d3
    CF  zs_ClearPointer, c_ClearPointer, 1, %a0
    CF  zs_ViewPortAddress, c_ViewPortAddress, 1, %a0
    .globl  zs_SetRGB32             /* a0 the ViewPort, d0 the pen, d1-d3 red, green, blue */
zs_SetRGB32:
    move.l  %d3,-(%sp)
    move.l  %d2,-(%sp)
    move.l  %d1,-(%sp)
    move.l  %d0,-(%sp)
    move.l  %a0,-(%sp)
    jsr     c_SetRGB32
    lea     20(%sp),%sp
    rts
    .globl  zs_AllocBitMap          /* five arguments: d0 width, d1 height, d2 depth, d3 flags, a0 friend */
zs_AllocBitMap:
    move.l  %a0,-(%sp)
    move.l  %d3,-(%sp)
    move.l  %d2,-(%sp)
    move.l  %d1,-(%sp)
    move.l  %d0,-(%sp)
    jsr     c_AllocBitMap
    lea     20(%sp),%sp
    rts
    /* dos */
    CFDDK zs_Output, c_Output, 0
    CFDD zs_Input, c_Input, 0
    CFDD zs_Write_m, c_Write, 3, %d1, %d2, %d3
    MSW zs_Write
    CFDD zs_Read_m, c_Read, 3, %d1, %d2, %d3
    MSW zs_Read
    CF  zs_PutStr, c_PutStr, 1, %d1
    CF  zs_VPrintf, c_VPrintf, 2, %d1, %d2
    CF  zs_VFPrintf, c_VFPrintf, 3, %d1, %d2, %d3
    CF  zs_FPuts, c_FPuts, 2, %d1, %d2
    CF  zs_FPutC, c_FPutC, 2, %d1, %d2
    CF  zs_Flush, c_Flush, 1, %d1
    CFDD zs_SelectInput, c_SelectInput, 1, %d1
    CFDD zs_SelectOutput, c_SelectOutput, 1, %d1
    CF  zs_SetVBuf, c_SetVBuf, 0
    CF  zs_WriteChars, c_WriteChars, 2, %d1, %d2
    CF  zs_GetVar, c_GetVar, 4, %d1, %d2, %d3, %d4
    CF  zs_SetVar, c_SetVar, 4, %d1, %d2, %d3, %d4
    CF  zs_DeleteVar, c_DeleteVar, 2, %d1, %d2
    CF  zs_FindVar, c_FindVar, 2, %d1, %d2
    CF  zs_StrToLong, c_StrToLong, 2, %d1, %d2
    CF  zs_Cli, c_Cli, 0
    CFK zs_QBlit, %d0-%d1/%a0-%a1, c_QBlit, 1, %a1
    CFK zs_QBSBlit, %d0-%d1/%a0-%a1, c_QBSBlit, 1, %a1
    CF  zs_CurrentTime, c_CurrentTime, 2, %a0, %a1
    CF  zs_DoubleClick, c_DoubleClick, 4, %d0, %d1, %d2, %d3
    CFDDK zs_IoErr, c_IoErr, 0
    CFDD zs_SetIoErr, c_SetIoErr, 1, %d1
    CF  zs_Delay_m, c_Delay, 1, %d1
    MSW zs_Delay
    CFDD zs_WaitForChar, c_WaitForChar, 2, %d1, %d2
    /* libraries from files and what builds them (blibload.c, d29 16.8) */
    CF  zs_InitStruct, c_InitStruct, 3, %a1, %a2, %d0
    CF  zs_MakeLibrary, c_MakeLibrary, 5, %a0, %a1, %a2, %d0, %d1
    CF  zs_MakeFunctions, c_MakeFunctions, 3, %a0, %a1, %a2
    CF  zs_FindResident, zb_FindResident, 1, %a1
    CF  zs_InitResident, c_InitResident, 2, %a1, %d1
    CF  zs_AddLibrary, c_AddLibrary, 1, %a1
    CF  zs_RemLibrary, c_RemLibrary, 1, %a1
    CF  zs_SumLibrary, c_SumLibrary, 1, %a1
    CF  zs_AddResource, c_AddResource, 1, %a1
    CF  zs_InitSemaphore, c_InitSemaphore, 1, %a0
    CF  zs_AttemptSemaphore, c_AttemptSemaphore, 1, %a0
    CFDD zs_DeleteFile_m, c_DeleteFile, 1, %d1
    MSW zs_DeleteFile
    CFDD zs_Rename_m, c_Rename, 2, %d1, %d2
    MSW zs_Rename
    CF  zs_FGetC, c_FGetC, 1, %d1
    CF  zs_UnGetC, c_UnGetC, 2, %d1, %d2
    CF  zs_FGets, c_FGets, 3, %d1, %d2, %d3
    CF  zs_SetAttr, c_SetAttr, 1, %d1          /* SetProtection, SetComment, SetFileDate (16.24) */
    CFS zs_AudioBeginIO, zb_audio_beginio, 1, %a1
    CF  zs_AudioAbortIO, zb_audio_abort, 1, %a1
    CF  zs_ConBeginIO, zb_con_beginio, 1, %a1
    CF  zs_ConAbortIO, zb_con_abort, 1, %a1
    CF  zs_ViewAddress, c_ViewAddress, 0
    /* user Copper lists (blibs.c, 16.18) */
    CF  zs_UCopperListInit, c_UCopperListInit, 2, %a0, %d0
    CF  zs_CMove, c_CMove, 3, %a1, %d0, %d1
    CF  zs_CWait, c_CWait, 3, %a1, %d0, %d1
    CF  zs_CBump, c_CBump, 1, %a1
    CF  zs_FreeCopList, c_FreeCopList, 1, %a0
    CF  zs_FreeVPortCopLists, c_FreeVPortCopLists, 1, %a0
    /* the input for programs (binput.c, 16.17) */
    CFS zs_InpBeginIO, zb_inp_beginio, 1, %a1
    CFS zs_ZiBeginIO, zi_beginio, 1, %a1
    CF  zs_ZiAbortIO, zi_abort, 1, %a1
    CFS zs_TdBeginIO, zb_td_beginio, 1, %a1
    CF  zs_TdAbortIO, zb_td_abort, 1, %a1
    .globl  zs_dosgo
zs_dosgo:                               /* dos.library's rt_Init (btrack.c): "go on with AmigaDOS", said in a0 */
    lea     zs_dosgo(%pc),%a0
    moveq   #0,%d0
    rts
    CF  zs_RawKeyConvert, c_RawKeyConvert, 3, %a0, %a1, %d1
    CF  zs_PeekQualifier, c_PeekQualifier, 0
    CF  zs_MapANSI, c_MapANSI, 4, %a0, %d0, %a1, %d1
    .globl  zs_RetA0
zs_RetA0:                               /* console.device's CDInputHandler: the events passed on */
    move.l  %a0,%d0
    rts
    /* gadtools.library and keymap.library (bgad.c, 16.17) */
    CF  zs_CreateGadgetA, c_CreateGadgetA, 4, %d0, %a0, %a1, %a2
    CF  zs_FreeGadgets, c_FreeGadgets, 1, %a0
    CF  zs_CreateMenusA, c_CreateMenusA, 2, %a0, %a1
    CF  zs_FreeMenus, c_FreeMenus, 1, %a0
    CF  zs_GT_GetIMsg, c_GT_GetIMsg, 1, %a0
    CFS zs_GT_ReplyIMsg, c_GT_ReplyIMsg, 1, %a1
    CF  zs_CreateContext, c_CreateContext, 1, %a0
    CF  zs_GetVisualInfoA, c_GetVisualInfoA, 1, %a0
    CF  zs_FreeVisualInfo, c_FreeVisualInfo, 1, %a0
    CF  zs_AskKeyMapDefault, c_AskKeyMapDefault, 0
    /* lowlevel.library (binput.c, 16.18) */
    CF  zs_ReadJoyPort, c_ReadJoyPort, 1, %d0
    CF  zs_GetLanguageSelection, c_GetLanguageSelection, 0
    CF  zs_GetKey, c_GetKey, 0
    CF  zs_QueryKeys, c_QueryKeys, 2, %a0, %d1
    CF  zs_AddKBInt, c_AddKBInt, 2, %a0, %a1
    CF  zs_RemKBInt, c_RemKBInt, 1, %a1
    CF  zs_SystemControlA, c_SystemControlA, 1, %a1
    CF  zs_AddTimerInt, c_AddTimerInt, 2, %a0, %a1
    CF  zs_RemTimerInt, c_RemTimerInt, 1, %a1
    CF  zs_StopTimerInt, c_StopTimerInt, 1, %a1
    CF  zs_StartTimerInt, c_StartTimerInt, 3, %a1, %d0, %d1
    CF  zs_ElapsedTime, c_ElapsedTime, 1, %a0
    CF  zs_AddVBlankInt, c_AddVBlankInt, 2, %a0, %a1
    CF  zs_RemVBlankInt, c_RemVBlankInt, 1, %a1
    CF  zs_SetJoyPortAttrsA, c_SetJoyPortAttrsA, 2, %d0, %a1
    .globl  zs_RetA1, zs_Ret0, zs_Ret1
zs_RetA1:                               /* GT_FilterIMsg, GT_PostFilterIMsg: the message itself */
    move.l  %a1,%d0
    rts
zs_Ret0:
    moveq   #0,%d0
    rts
zs_Ret1:
    moveq   #1,%d0
    rts
/* ObtainSemaphore, ReleaseSemaphore and ObtainSemaphoreShared keep every register (the autodocs) */
.macro CFALL name, fn, r1
    .globl  \name
\name:
    movem.l %d0-%d1/%a0-%a1,-(%sp)
    move.l  \r1,-(%sp)
    jsr     \fn
    addq.l  #4,%sp
    movem.l (%sp)+,%d0-%d1/%a0-%a1
    rts
.endm
    CFALL   zs_ObtainSemaphore, c_ObtainSemaphore, %a0
    .globl  zs_ReleaseSemaphore     /* as CFALL, then a switch it made due (a waiter of higher priority) */
zs_ReleaseSemaphore:
    movem.l %d0-%d1/%a0-%a1,-(%sp)
    move.l  %a0,-(%sp)
    jsr     c_ReleaseSemaphore
    addq.l  #4,%sp
    movem.l (%sp)+,%d0-%d1/%a0-%a1
    tst.b   zt_need
    bne.w   zt_late
    rts
/* ---- docs/d29-zine.md 16.12: the calls the Top 100 asked for (bmore.c, bmath.c, blibs.c) ---- */
    /* exec */
    CF  zs_RawIOInit, c_RawIOInit, 0
    CF  zs_RawMayGetChar, c_RawMayGetChar, 0
    CF  zs_RawPutChar, c_RawPutChar, 1, %d0
    CF  zs_CreateIORequest, c_CreateIORequest, 2, %a0, %d0
    CF  zs_DeleteIORequest, c_DeleteIORequest, 1, %a0
    CF  zs_AddPort, c_AddPort, 1, %a1
    CF  zs_RemPort, c_RemPort, 1, %a1
    CF  zs_FindPort, c_FindPort, 1, %a1
    /* dos */
    CF  zs_IsInteractive, c_IsInteractive, 1, %d1
    CF  zs_FRead, c_FRead, 4, %d1, %d2, %d3, %d4
    CF  zs_FWrite, c_FWrite, 4, %d1, %d2, %d3, %d4
    CF  zs_GetProgramName, c_GetProgramName, 2, %d1, %d2
    CF  zs_GetCurrentDirName, c_GetCurrentDirName, 2, %d1, %d2
    CF  zs_SetCurrentDirName, c_SetCurrentDirName, 0
    CFDD zs_GetProgramDir, c_GetProgramDir, 0
    CFDD zs_SetProgramDir, c_SetProgramDir, 1, %d1
    CFDD zs_CreateDir_m, c_CreateDir, 1, %d1
    MSW zs_CreateDir
    CF  zs_GetArgStr, c_GetArgStr, 0
    CF  zs_ReadArgs, c_ReadArgs, 3, %d1, %d2, %d3
    CF  zs_FreeArgs, c_FreeArgs, 1, %d1
    CF  zs_AllocDosObject, c_AllocDosObject, 2, %d1, %d2
    CF  zs_FreeDosObject, c_FreeDosObject, 2, %d1, %d2
    /* graphics */
    CF  zs_OpenFont, c_OpenFont, 1, %a0
    CFK zs_CloseFont, %d0-%d1/%a0-%a1, c_CloseFont, 1, %a1
    CFK zs_SetFont, %a0, c_SetFont, 2, %a1, %a0
    CF  zs_AskFont, c_AskFont, 2, %a1, %a0
    CFK zs_TextLength, %a0, c_TextLength, 3, %a1, %a0, %d0
    CF  zs_Text, c_Text, 3, %a1, %a0, %d0
    CFK zs_Move, %a0, c_Move, 3, %a1, %d0, %d1
    CFK zs_SetAPen, %a1, c_SetAPen, 2, %a1, %d0
    CFK zs_SetBPen, %a1, c_SetBPen, 2, %a1, %d0
    CFK zs_SetDrMd, %a1, c_SetDrMd, 2, %a1, %d0
    CFK zs_RectFill, %a1, c_RectFill, 5, %a1, %d0, %d1, %d2, %d3
    CFK zs_SetRast, %d0/%a0, c_SetRast, 2, %a1, %d0
    CF  zs_SetChipRev, c_SetChipRev, 1, %d0
    CF  zs_GetBitMapAttr, c_GetBitMapAttr, 2, %a0, %d1
    CF  zs_BestModeIDA, c_BestModeIDA, 1, %a0
    /* intuition */
    CF  zs_LockPubScreen, c_LockPubScreen, 1, %a0
    CF  zs_UnlockPubScreen, c_UnlockPubScreen, 2, %a0, %a1
    CF  zs_GetScreenData, c_GetScreenData, 4, %a0, %d0, %d1, %a1
    CF  zs_AllocScreenBuffer, c_AllocScreenBuffer, 3, %a0, %a1, %d0
    CF  zs_FreeScreenBuffer, c_FreeScreenBuffer, 2, %a0, %a1
    CF  zs_ChangeScreenBuffer, c_ChangeScreenBuffer, 2, %a0, %a1
/* ---- docs/d29-zine.md 16.13: the next calls (bnext.c, blibs.c) ---- */
    CF  zs_Allocate, c_Allocate, 2, %a0, %d0
    CF  zs_Deallocate, c_Deallocate, 3, %a0, %a1, %d0
    CF  zs_FindSemaphore, c_FindSemaphore, 1, %a1
    CF  zs_AddSemaphore, c_AddSemaphore, 1, %a1
    CF  zs_GetVPModeID, c_GetVPModeID, 1, %a0
    CF  zs_ModeNotAvailable, c_ModeNotAvailable, 1, %d0
    CF  zs_FindDisplayInfo, c_FindDisplayInfo, 1, %d0
    CF  zs_GfxNew, c_GfxNew, 1, %d0
    CF  zs_GfxFree, c_GfxFree, 1, %a0
    CF  zs_GfxAssociate, c_GfxAssociate, 2, %a0, %a1
    CF  zs_GfxLookUp, c_GfxLookUp, 1, %a0
    CF  zs_OpenMonitor, c_OpenMonitor, 2, %a1, %d0
    CF  zs_CloseMonitor, c_CloseMonitor, 1, %a0
    CF  zs_NextDisplayInfo, c_NextDisplayInfo, 1, %d0
    CF  zs_GetDisplayInfoData, c_GetDisplayInfoData, 5, %a0, %a1, %d0, %d1, %d2
    CFK zs_BltClear, %d1/%a1, c_BltClear, 3, %a1, %d0, %d1
    CF  zs_GetSprite, c_GetSprite, 2, %a0, %d0
    CF  zs_FreeSprite, c_FreeSprite, 1, %d0
    .globl  zs_DoPkt                /* dos DoPkt (16.19): its seven registers d1-d7 as an array */
zs_DoPkt:
    movem.l %d1-%d7,-(%sp)
    move.l  %sp,-(%sp)
    jsr     c_DoPkt
    addq.l  #4,%sp
    movem.l (%sp)+,%d1-%d7
    rts
    CF  zs_ChangeSprite, c_ChangeSprite, 3, %a0, %a1, %a2
    CF  zs_MoveSprite, c_MoveSprite, 4, %a0, %a1, %d0, %d1
    CF  zs_GetExtSpriteA, c_GetExtSpriteA, 2, %a2, %a1
    CF  zs_AllocSpriteDataA, c_AllocSpriteDataA, 2, %a2, %a1
    CF  zs_ChangeExtSpriteA, c_ChangeExtSpriteA, 4, %a0, %a1, %a2, %a3
    CF  zs_FreeSpriteData, c_FreeSpriteData, 1, %a2
    CFK zs_Draw, %a1, c_Draw, 3, %a1, %d0, %d1
    CFK zs_PolyDraw, %a1, c_PolyDraw, 3, %a1, %d0, %a0
    CF  zs_VideoControl, c_VideoControl, 2, %a0, %a1
    CF  zs_ScrollVPort, c_ScrollVPort, 1, %a0
    CF  zs_MakeVPort, c_MakeVPort, 2, %a0, %a1
    CF  zs_MrgCop, c_MrgCop, 1, %a1
    CF  zs_GetColorMap, c_GetColorMap, 1, %d0
    CF  zs_FreeColorMap, c_FreeColorMap, 1, %a0
    CFK zs_GetRGB4, %d1/%a1, c_GetRGB4, 2, %a0, %d0
    CFK zs_SetRGB4CM, %a0, c_SetRGB4CM, 5, %a0, %d0, %d1, %d2, %d3
    CF  zs_SetRGB32CM, c_SetRGB32CM, 5, %a0, %d0, %d1, %d2, %d3
    CF  zs_GetRGB32, c_GetRGB32, 4, %a0, %d0, %d1, %a1
    CF  zs_InitVPort, c_InitVPort, 1, %a0
    CFK zs_InitView, %a1, c_InitView, 1, %a1
    CF  zs_SumKickData, c_SumKickData, 0
    CF  zs_Fault, c_Fault, 4, %d1, %d2, %d3, %d4
    CF  zs_PrintFault, c_PrintFault, 2, %d1, %d2
    CF  zs_WaitBOVP, c_WaitBOVP, 1, %a0
    CFK zs_WritePixel, %a1, c_WritePixel, 3, %a1, %d0, %d1
    CF  zs_ReadPixel, c_ReadPixel, 3, %a1, %d0, %d1
    CF  zs_QueryOverscan, c_QueryOverscan, 3, %a0, %a1, %d0
    CF  zs_WBenchTo, c_WBenchTo, 0
    CF  zs_ActivateWindow, c_ActivateWindow, 1, %a0
    CF  zs_DisplayAlert, c_DisplayAlert, 3, %d0, %a0, %d1
    CF  zs_AllocRemember, c_AllocRemember, 3, %a0, %d0, %d1
    CF  zs_FreeRemember, c_FreeRemember, 2, %a0, %d0
    CF  zs_DrawBorder, c_DrawBorder, 4, %a0, %a1, %d0, %d1
    CF  zs_EasyRequestArgs, c_EasyRequestArgs, 4, %a0, %a1, %a2, %a3
    CF  zs_AutoRequest, c_AutoRequest, 6, %a0, %a1, %a2, %a3, %d0, %d1
    CF  zs_IntuiTextLength, c_IntuiTextLength, 1, %a0
    CF  zs_GetPrefs, c_GetPrefs, 2, %a0, %d0
    CF  zs_RethinkDisplay, c_RethinkDisplay, 0
    CF  zs_MakeScreen, c_MakeScreen, 1, %a0
    CF  zs_MoveScreen, c_MoveScreen, 3, %a0, %d0, %d1
    CFDD zs_Lock_m, c_Lock, 2, %d1, %d2
    MSW zs_Lock
    CFZ zs_UnLock_m, c_UnLock, 1, %d1
    MSW zs_UnLock
    CF  zs_DupLock_m, c_DupLock, 1, %d1
    MSW zs_DupLock
    CF  zs_Examine_m, c_Examine, 2, %d1, %d2
    MSW zs_Examine
    CF  zs_ExNext_m, c_ExNext, 2, %d1, %d2
    MSW zs_ExNext
    CF  zs_Info_m, c_Info, 2, %d1, %d2
    MSW zs_Info
    CFDD zs_CurrentDir, c_CurrentDir, 1, %d1
    CF  zs_ParentDir_m, c_ParentDir, 1, %d1
    MSW zs_ParentDir
    CFDD zs_DateStamp, c_DateStamp, 1, %d1
    CF  zs_CompareDates, c_CompareDates, 2, %d1, %d2
    CF  zs_LockDosList, c_LockDosList, 1, %d1
    CF  zs_UnLockDosList, c_UnLockDosList, 1, %d1
    CF  zs_NextDosEntry, c_NextDosEntry, 2, %d1, %d2
    CF  zs_FindDosEntry, c_FindDosEntry, 3, %d1, %d2, %d3
    CF  zs_GetDeviceProc, c_GetDeviceProc, 2, %d1, %d2
    CF  zs_FreeDeviceProc, c_FreeDeviceProc, 1, %d1
    CF  zs_DeviceProc, c_DeviceProc, 1, %d1
    CF  zs_DupLockFromFH, c_DupLockFromFH, 1, %d1
    CF  zs_OpenFromLock, c_OpenFromLock, 1, %d1
    CF  zs_ParentOfFH, c_ParentOfFH, 1, %d1
    CF  zs_ExamineFH, c_ExamineFH, 2, %d1, %d2
    CF  zs_NameFromLock, c_NameFromLock, 3, %d1, %d2, %d3
    CF  zs_SameLock, c_SameLock, 2, %d1, %d2
    CF  zs_AssignLock, c_AssignLock, 2, %d1, %d2
    CF  zs_AssignPath, c_AssignPath, 2, %d1, %d2
    CF  zs_AssignAdd, c_AssignAdd, 2, %d1, %d2
    CF  zs_RemAssignList, c_RemAssignList, 2, %d1, %d2
    CF  zs_AllocDBufInfo, c_AllocDBufInfo, 1, %a0
    CF  zs_FreeDBufInfo, c_FreeDBufInfo, 1, %a1
    CF  zs_ChangeVPBitMap, c_ChangeVPBitMap, 3, %a0, %a1, %a2
    CF  zs_FilePart, c_FilePart, 1, %d1
    CFS zs_CreateNewProc, c_CreateNewProc, 1, %d1
    CFS zs_CreateProc, c_CreateProc, 4, %d1, %d2, %d3, %d4
    CF  zs_PathPart, c_PathPart, 1, %d1
    CF  zs_AddPart, c_AddPart, 3, %d1, %d2, %d3
    CF  zs_OpenDiskFont, c_OpenDiskFont, 1, %a0
    CF  zs_AvailFonts, c_AvailFonts, 3, %a0, %d0, %d1
#include "zlibx.i"                      /* utility and the math libraries (shared with the guest, D57 13.3) */
/* zb_libcall(fn, a6, d0, a0, d1, a1): a library's vector or init code called as exec calls it; d2-d7/a2-a6 kept */
    .globl  zb_libcall
zb_libcall:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  48(%sp),%a5
    move.l  52(%sp),%a6
    move.l  56(%sp),%d0
    move.l  60(%sp),%a0
    move.l  64(%sp),%d1
    move.l  68(%sp),%a1
    jsr     (%a5)
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
    /* intuition */
    CF  zs_CloseWorkBench, c_CloseWorkBench, 0
    CF  zs_OpenWorkBench, c_OpenWorkBench, 0

/* exec's StackSwap (V37, -732): a0 the StackSwapStruct {stk_Lower, stk_Upper, stk_Pointer}: the task's stack bounds
 * and the stack pointer exchanged with the struct's; the caller returns on the new stack (amigaofs.h: ThisTask 276,
 * tc_SPLower 58, tc_SPUpper 62). Every register but a1 and d1 kept (d0 too) */
    .globl  zs_StackSwap
zs_StackSwap:
    move.l  (%sp)+,%a1              /* the return address, from the old stack */
    move.l  %a2,-(%sp)
    move.l  ZEXEC+276,%a2           /* ThisTask */
    move.l  58(%a2),%d1
    move.l  (%a0),58(%a2)
    move.l  %d1,(%a0)
    move.l  62(%a2),%d1
    move.l  4(%a0),62(%a2)
    move.l  %d1,4(%a0)
    move.l  (%sp)+,%a2
    move.l  %sp,%d1
    move.l  8(%a0),%sp
    move.l  %d1,8(%a0)
    jmp     (%a1)

/* zb_jumptable(base, slots, lvo[], fn[], n): every slot "jsr zx_unsup", then each of the n functions "jmp fn" at
 * base - lvo */
    .globl  zb_jumptable
zb_jumptable:
    movem.l %d2-%d3/%a2-%a3,-(%sp)
    move.l  20(%sp),%a0             /* base */
    move.l  24(%sp),%d0             /* slots */
    move.l  %a0,%a1
    bra.s   2f
1:  move.l  #zx_unsup,-(%a1)
    move.w  #0x4EB9,-(%a1)          /* jsr abs.l */
2:  dbra    %d0,1b
    move.l  28(%sp),%a2             /* lvo[] (words) */
    move.l  32(%sp),%a3             /* fn[] */
    move.l  36(%sp),%d0
    bra.s   4f
3:  moveq   #0,%d1
    move.w  (%a2)+,%d1
    move.l  %a0,%a1
    sub.l   %d1,%a1
#define ZTR_MAX 512                     /* the trace build: traced slots (every library's, about 360 in 16.13) */
#ifdef ZINE_TRACE
    move.l  ztr_n,%d1               /* the trace build: the slot calls zx_trace, which names it and goes on */
    cmp.l   #ZTR_MAX,%d1
    bcc.s   5f                      /* the table full (16.13: it held 256, fewer than the slots): not traced */
    lsl.l   #3,%d1
    lea     ztr_tab,%a3
    add.l   %d1,%a3
    move.l  %a1,(%a3)+              /* the slot */
    move.l  32(%sp),%d1
    move.l  36(%sp),%d2
    sub.l   %d0,%d2                 /* this function's index */
    subq.l  #1,%d2
    lsl.l   #2,%d2
    move.l  %d1,%a3
    move.l  0(%a3,%d2.l),%d1
    lea     ztr_tab,%a3
    move.l  ztr_n,%d2
    lsl.l   #3,%d2
    move.l  %d1,4(%a3,%d2.l)        /* its function */
    addq.l  #1,ztr_n
    move.w  #0x4EB9,(%a1)+          /* jsr abs.l */
    move.l  #zx_trace,(%a1)
    bra.s   4f
5:  move.w  #0x4EF9,(%a1)+
    move.l  32(%sp),%d1
    move.l  36(%sp),%d2
    sub.l   %d0,%d2
    subq.l  #1,%d2
    lsl.l   #2,%d2
    move.l  %d1,%a3
    move.l  0(%a3,%d2.l),(%a1)
#else
    move.w  #0x4EF9,(%a1)+          /* jmp abs.l */
    move.l  (%a3)+,(%a1)
#endif
4:  dbra    %d0,3b
    movem.l (%sp)+,%d2-%d3/%a2-%a3
    rts

/* the end of the blob's code: .rodata comes right after .text, and this file's is the first (d29 16.16: no task
 * switch inside ZINE's own code) */
    .section .rodata
    .globl  zb_text_end
zb_text_end:
    .long   0
    .data
    .globl  zb_attn                 /* AttnFlags (a long, the low word used), set by zb_prepare */
zb_attn:
    .long   0
    .globl  zb_irq_pc
zb_irq_pc:
    .long   0
#ifndef ZINE_TRACE
    .globl  ztr_ring, ztr_ri        /* the trace build's ring of calls (below); read only when zb_tracing is 1 */
    .globl  ztr_n, ztr_tab          /* its slots' functions, for c_SetFunction */
ztr_n:
ztr_tab:
    .globl  ztr_fn, ztr_fstub, ztr_fvec, ztr_ftgt, ztr_fcnt, ztr_fring, ztr_fri    /* and its FPSP counts (below) */
ztr_ring:
ztr_ri:
ztr_fn:
ztr_fstub:
ztr_fvec:
ztr_ftgt:
ztr_fcnt:
ztr_fring:
ztr_fri:
    .long   0
#endif
    .globl  zb_tracing              /* 1 in the trace build: zb_back also writes the code before a bad call */
zb_tracing:
#ifdef ZINE_TRACE
    .long   1
#else
    .long   0
#endif
    .text
#ifdef ZINE_TRACE
/* the trace build (tests only, /tests/zine/trace.blob): every supported library call is written to the serial port
 * as "Z" and the slot's address in hex, then the function runs with every register as the caller left it */
    .bss
    .even
    .globl  ztr_n, ztr_tab
ztr_n:   .space 4
ztr_tab: .space 8 * ZTR_MAX
    .globl  ztr_ring, ztr_ri
ztr_ri:  .space 4                   /* round 10: the last 16 calls (slot, the caller's return address), for the dump */
ztr_ring: .space 8 * 16
    .text
zx_trace:
    movem.l %d0-%d3/%a0-%a1,-(%sp)
    move.l  24(%sp),%d1             /* our return address: the slot + 6 */
    subq.l  #6,%d1
    move.l  %d1,%a1                 /* the slot */
    move.l  ztr_ri,%d0              /* round 10: into the ring of the last calls */
    and.w   #15,%d0
    lsl.w   #3,%d0
    lea     ztr_ring,%a0
    move.l  %a1,0(%a0,%d0.w)
    move.l  28(%sp),4(%a0,%d0.w)    /* the program's return address (its jsr to the slot) */
    addq.l  #1,ztr_ri
    moveq   #'Z',%d0
    bsr.s   ztr_put
    moveq   #7,%d2
1:  rol.l   #4,%d1
    move.l  %d1,%d0
    and.w   #15,%d0
    move.b  ztr_hex(%pc,%d0.w),%d0
    bsr.s   ztr_put
    dbra    %d2,1b
    moveq   #10,%d0
    bsr.s   ztr_put
    lea     ztr_tab,%a0             /* find the slot's function */
    move.l  ztr_n,%d2
2:  subq.l  #1,%d2
    bmi.s   3f
    cmp.l   (%a0),%a1
    beq.s   4f
    addq.l  #8,%a0
    bra.s   2b
3:  move.l  #zx_unsup,%a0
    bra.s   5f
4:  move.l  4(%a0),%a0
5:  move.l  %a0,24(%sp)             /* our return address becomes the function: rts below jumps there */
    movem.l (%sp)+,%d0-%d3/%a0-%a1
    rts
ztr_put:                            /* d0: a byte to the serial port, waiting for the transmit buffer (d3 used) */
    move.w  0xdff018,%d3
    btst    #13,%d3
    beq.s   ztr_put
    and.w   #0xff,%d0
    or.w    #0x100,%d0
    move.w  %d0,0xdff030
    rts
ztr_hex: .ascii "0123456789abcdef"
    .even

/* round 11: the trace build counts each entry into the CPU support package (sp_install puts these stubs in its
 * vectors, the package's entries in ztr_ftgt) and keeps the last 32 (the stub's number << 16 | the stacked SR, the
 * stacked PC) in ztr_fring; then it goes on into the package with every register and the stack as the CPU left them
 * (a slot under the frame takes the entry, rts jumps there) */
    .data
    .globl  ztr_fn, ztr_fvec, ztr_ftgt, ztr_fcnt, ztr_fring, ztr_fri
ztr_fn:    .long 16
    .bss
ztr_fvec:  .space 4 * 16
ztr_ftgt:  .space 4 * 16
ztr_fcnt:  .space 4 * 16
ztr_fri:   .space 4
ztr_fring: .space 8 * 32
    .text
    .globl  ztr_fstub
    .balign 16
ztr_fstub:
    .irp    i, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15
    .balign 16
    subq.l  #4,%sp                  /* the slot for the entry */
    move.l  %d0,-(%sp)
    moveq   #\i,%d0
    bra.w   ztr_fcom
    .endr
ztr_fcom:                           /* (sp) d1, a0, d0, the slot, then the frame: SR at 16, PC at 18 */
    movem.l %d1/%a0,-(%sp)
    lsl.w   #2,%d0
    lea     ztr_fcnt,%a0
    addq.l  #1,0(%a0,%d0.w)
    lea     ztr_ftgt,%a0
    move.l  0(%a0,%d0.w),12(%sp)
    move.l  ztr_fri,%d1
    and.w   #31,%d1
    lsl.w   #3,%d1
    lea     ztr_fring,%a0
    lsr.w   #2,%d0
    swap    %d0
    move.w  16(%sp),%d0
    move.l  %d0,0(%a0,%d1.w)
    move.l  18(%sp),4(%a0,%d1.w)
    addq.l  #1,ztr_fri
    movem.l (%sp)+,%d1/%a0
    move.l  (%sp)+,%d0
    rts
#endif
