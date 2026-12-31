/* SPDX-License-Identifier: GPL-2.0-only */
/* zboot (docs/d138-adf.md 9.8): a disk that starts itself. Its boot block, at sector 0, position-independent: called with a1
 * the open trackdisk.device request and a6 ExecBase, it reads the rest (zboot.c, linked for $40000) and calls it. As boot
 * blocks found on real disks do, it goes on with a1 after SuperState() and DoIO(). It gives d0 0 and a0 its own next part. */
    .section .boot,"ax"
    .ascii  "DOS\0"
    .long   0, 880                      /* (the sum: zine-disks-test puts it in) */
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  4.w,%a6
    jsr     -150(%a6)                   /* SuperState */
    move.l  %d0,%d7
    move.w  #9,28(%a1)                  /* TD_MOTOR on */
    move.l  #1,36(%a1)
    jsr     -456(%a6)                   /* DoIO */
    move.w  #2,28(%a1)                  /* CMD_READ */
    move.l  #zboot_size,36(%a1)
    move.l  #0x40000,40(%a1)
    move.l  #1024,44(%a1)
    jsr     -456(%a6)
    move.l  %d0,%d6
    move.l  %d7,%d0
    jsr     -156(%a6)                   /* UserState */
    move.l  %d6,%d0
    bne.s   1f
    move.l  %a1,-(%sp)
    jsr     0x40000
    addq.l  #4,%sp
    lea     zb_next,%a0
    moveq   #0,%d0
1:  movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts

    .section .text.first,"ax"
    jmp     bmain
zb_next:                                /* the part the boot block gave: called as itself was */
    move.l  %a6,-(%sp)
    jsr     bnext
    addq.l  #4,%sp
    moveq   #0,%d0
    rts
    .globl  gmain
gmain:  rts                             /* (ggadc.S's own start wants one; it is not used) */
    .globl  tick                        /* an interrupt's code: counts at a1 */
tick:
    addq.l  #1,(%a1)
    moveq   #0,%d0
    rts
