/* SPDX-License-Identifier: GPL-2.0-only */
/* serchk: an AmigaOS program for tools/zenixboot-test.sh's boot menu setups (DESIGN D131). It says on the serial port
 * who has the port: misc.resource's two units (0: free, taken and given back here; else "taken"), the RBF interrupt's
 * enable bit and exec's RBF vector (IntVects[11]: data, code, node), so a run can compare them before and after the
 * menu. Assembled with HOG defined it takes MR_SERIALPORT and keeps it: a port somebody else has. Position
 * independent; tools/zenixboot-test.sh assembles it and wraps it as a one-hunk executable. */
    .text
start:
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
