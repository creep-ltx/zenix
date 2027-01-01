/* SPDX-License-Identifier: GPL-2.0-only */
/* ZINE's register-to-C stub (DESIGN D29 5, D57 12.2), shared by the take-over blob (blobs.S) and the guest runtime
 * (gstub.S). CF name, cfunc, n, r1..r5: the arguments pushed as C wants them (r1 first), the C function called;
 * d2-d7/a2-a6 are kept by C as exec's functions must keep them, d0 is the answer. */
.macro CFB name, fn, n, r1=%d0, r2=%d0, r3=%d0, r4=%d0, r5=%d0, r6=%d0, r7=%d0, r8=%d0, r9=%d0, r10=%d0, r11=%d0
    .globl  \name
\name:
    .if \n >= 11
    move.l  \r11,-(%sp)
    .endif
    .if \n >= 10
    move.l  \r10,-(%sp)
    .endif
    .if \n >= 9
    move.l  \r9,-(%sp)
    .endif
    .if \n >= 8
    move.l  \r8,-(%sp)
    .endif
    .if \n >= 7
    move.l  \r7,-(%sp)
    .endif
    .if \n >= 6
    move.l  \r6,-(%sp)
    .endif
    .if \n >= 5
    move.l  \r5,-(%sp)
    .endif
    .if \n >= 4
    move.l  \r4,-(%sp)
    .endif
    .if \n >= 3
    move.l  \r3,-(%sp)
    .endif
    .if \n >= 2
    move.l  \r2,-(%sp)
    .endif
    .if \n >= 1
    move.l  \r1,-(%sp)
    .endif
    jsr     \fn
    .if \n
    lea     4*\n(%sp),%sp
    .endif
    tst.l   %d0                     /* the flags say what d0 does: programs branch on them (Sorksemmelvostek, d57 29.8) */
.endm
.macro CF name, fn, n, r:vararg
    CFB     \name, \fn, \n, \r
    rts
.endm
/* the same with registers kept that the rules let a function change and AmigaOS does not (measured on 3.1 and 3.2.1, d57 29.5):
 * programs count on them. keep: a register or a movem list */
.macro CFK name, keep, fn, n, r:vararg
    .globl  \name
\name:
    movem.l \keep,-(%sp)
    CFB     \name\()_k, \fn, \n, \r
    movem.l (%sp)+,\keep
    rts
.endm
/* the same with d1 as d0: most of dos.library's old calls answer in both (measured on 3.1 and 3.2.1), and MeetBall reads
 * with the handle Open left in d1 */
.macro CFDD name, fn, n, r:vararg
    CFB     \name, \fn, \n, \r
    move.l  %d0,%d1
    rts
.endm
/* CFDD with a1 kept too, as Output and IoErr do (measured on 3.1 and 3.2.1, d29 16.69) */
.macro CFDDK name, fn, n, r:vararg
    .globl  \name
\name:
    move.l  %a1,-(%sp)
    CFB     \name\()_k, \fn, \n, \r
    move.l  (%sp)+,%a1
    move.l  %d0,%d1
    rts
.endm
/* the same with d1 0 on return: dos.library's Close and UnLock leave 0 there (measured on 3.1), and
 * a program that sets only the low word of its next argument (Delay's ticks) lives on it */
.macro CFZ name, fn, n, r:vararg
    CFB     \name, \fn, \n, \r
    moveq   #0,%d1
    rts
.endm
