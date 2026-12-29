/* SPDX-License-Identifier: GPL-2.0-only */
/* serchk: an AmigaOS program for tools/zenixboot-test.sh's boot menu setups (DESIGN D131). It says on the serial port
 * who has the port: misc.resource's two units (0: free, taken and given back here; else "taken"), the RBF interrupt's
 * enable bit and exec's RBF vector (IntVects[11]: data, code, node), so a run can compare them before and after the
 * menu. Assembled with HOG defined it takes MR_SERIALPORT and keeps it: a port somebody else has. With HOLD=1 or 2 it
 * holds the left or the right mouse button down instead. Position independent;
 * tools/zenixboot-test.sh assembles it and wraps it as a one-hunk executable. */
    .text
start:
.ifdef HOLD                         /* a mouse button "held" until the reset: its line driven low by the chip itself */
    .if HOLD == 1
    bset    #6,0xBFE201             /* left: CIA-A's port A, bit 6 an output, 0 */
    bclr    #6,0xBFE001
    .else
    movem.l %a2/%a6,-(%sp)          /* right: input.device's mouse driver drives the pin high in every frame, so it is */
    move.l  4.w,%a6                 /* driven to 0 again at the end of every vertical blank, by a server that stays */
    moveq   #HELDLEN,%d0
    moveq   #1,%d1                  /* MEMF_PUBLIC */
    jsr     -198(%a6)               /* AllocMem: never given back, the test ends in a reset */
    move.l  %d0,%a1
    move.l  %d0,%a2
    lea     heldint(%pc),%a0
    moveq   #HELDLEN/2-1,%d0
1:  move.w  (%a0)+,(%a2)+
    dbf     %d0,1b
    lea     heldcode-heldint(%a1),%a0
    move.l  %a0,18(%a1)             /* is_Code */
    move.l  %a0,10(%a1)             /* ln_Name: any readable address */
    move.l  %a1,-(%sp)
    jsr     -636(%a6)               /* CacheClearU */
    move.l  (%sp)+,%a1
    moveq   #5,%d0                  /* INTB_VERTB */
    jsr     -168(%a6)               /* AddIntServer */
    movem.l (%sp)+,%a2/%a6
    .endif
    moveq   #0,%d0
    rts
heldint:
    .long   0, 0
    .byte   2, -127                 /* NT_INTERRUPT, after every other server */
    .long   0, 0, 0
heldcode:
    move.w  #0xFB00,0xDFF034        /* POTGO: every pin an output, port 1's right button (DATLY) 0 */
    moveq   #0,%d0
    rts
    .equ    HELDLEN, . - heldint
.endif
    movem.l %d2-%d3/%a2-%a6,-(%sp)
    move.l  4.w,%a6
    lea     misc(%pc),%a1
    jsr     -498(%a6)               /* OpenResource */
    move.l  %d0,%a4
    exg     %a4,%a6                 /* a6 misc.resource, a4 exec */
    moveq   #0,%d0                  /* MR_SERIALPORT */
    lea     name(%pc),%a1
    jsr     -6(%a6)                 /* AllocMiscResource: 0, or the owner's name */
.ifdef HOG
    moveq   #0,%d0
    movem.l (%sp)+,%d2-%d3/%a2-%a6
    rts
.endif
    move.l  %d0,%d2
    bne.s   1f
    jsr     -12(%a6)                /* FreeMiscResource */
1:  moveq   #1,%d0                  /* MR_SERIALBITS */
    lea     name(%pc),%a1
    jsr     -6(%a6)
    move.l  %d0,%d3
    bne.s   2f
    moveq   #1,%d0
    jsr     -12(%a6)
2:  move.l  %a4,%a6
    move.l  0xE0(%a6),-(%sp)        /* IntVects (0x54) + 11 * 12: iv_Node, iv_Code, iv_Data */
    move.l  0xDC(%a6),-(%sp)
    move.l  0xD8(%a6),-(%sp)
    moveq   #0,%d0
    move.w  0xDFF01C,%d0            /* INTENAR */
    and.w   #0x0800,%d0
    move.l  %d0,-(%sp)
    pea     free(%pc)
    tst.l   %d3
    beq.s   3f
    lea     taken(%pc),%a0
    move.l  %a0,(%sp)
3:  pea     free(%pc)
    tst.l   %d2
    beq.s   4f
    lea     taken(%pc),%a0
    move.l  %a0,(%sp)
4:  jsr     -504(%a6)               /* RawIOInit */
    lea     fmt(%pc),%a0
    move.l  %sp,%a1
    lea     putc(%pc),%a2
    jsr     -522(%a6)               /* RawDoFmt */
    lea     24(%sp),%sp
    moveq   #0,%d0
    movem.l (%sp)+,%d2-%d3/%a2-%a6
    rts
putc:
    tst.b   %d0
    beq.s   5f
    move.l  %a6,-(%sp)
    move.l  4.w,%a6
    jsr     -516(%a6)               /* RawPutChar */
    move.l  (%sp)+,%a6
5:  rts
misc:   .asciz  "misc.resource"
name:   .asciz  "serchk"
free:   .asciz  "free"
taken:  .asciz  "taken"
fmt:    .asciz  "serchk: port %s bits %s rbf %lx vector %lx %lx %lx\n"
    .balign 2
