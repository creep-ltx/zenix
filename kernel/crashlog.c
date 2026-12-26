/* SPDX-License-Identifier: GPL-2.0-only */
/* D132: /dev/crashlog0 .. /dev/crashlog7: the flight recorder of the partner's Emu68 (how the last runs ended: the way
 * the program went and the registers at each serious exception), read through two of Emu68's own control registers.
 * 0 is the run before this one. A file is the recording as it is, longs in the 68k's order: what CrashDump writes under
 * AmigaOS. Nothing here is Zenix's to change: the recorder can only be read. */
#ifndef CRASHLOG_HOST                    /* tools/crashlog-host-test.c gives them its own */
#include "kernel.h"
#include "hwinfo.h"
#endif

#define REC_BIT   (1u << 17)            /* JITCTRL2 (MOVEC 0x1E0): reads 1 when the recorder's registers are there */
#define REC_MAGIC 0x45363842u           /* "E68B", a recording's first long (0: none, or its sum is wrong) */

/* the caller has the interrupts masked (the first also moves a vector for its few instructions) */
u32 e68_jitctrl2(void);                 /* 0 where the register is missing */
u32 e68_rec(u32 at);                    /* long AT (bits 0-23) of the recording 24-27 runs back */
#ifndef CRASHLOG_HOST
__asm__(
    "    .pushsection .text.e68rec,\"ax\",@progbits\n"
    "    .even\n"
    "e68_jitctrl2:\n"
    "    movec   %vbr,%a0\n"
    "    move.l  0x10(%a0),-(%sp)\n"
    "    lea     1f(%pc),%a1\n"
    "    move.l  %a1,0x10(%a0)\n"
    "    move.l  %sp,%a1\n"
    "    moveq   #0,%d0\n"
    "    .long   0x4E7A01E0\n"           /* movec jitctrl2,d0 */
    "1:  move.l  %a1,%sp\n"              /* (an illegal instruction: its frame dropped) */
    "    move.l  (%sp)+,0x10(%a0)\n"
    "    rts\n"
    "e68_rec:\n"
    "    move.l  4(%sp),%d0\n"
    "    .long   0x4E7B01F0\n"           /* movec d0,$1f0: which long */
    "    .long   0x4E7A01F1\n"           /* movec $1f1,d0: the long */
    "    rts\n"
    "    .popsection\n");
#endif

/* the bytes of the recording RUN runs back, 0: no recorder, or no such run */
KCOLD u32 crash_size(u32 run)
{
    const struct hwinfo *hw = HWINFO_K;
    u32 size = 0;
    if (hw->magic != HWINFO_MAGIC || !(hw->flags & HW_DT))      /* not Emu68: the register is not even asked for */
        return 0;
    u16 s = irq_save();
    if ((e68_jitctrl2() & REC_BIT) && e68_rec(run << 24) == REC_MAGIC)
        size = e68_rec(run << 24 | 2);
    irq_restore(s);
    return size < 48 || size > 65536 || (size & 3) ? 0 : size;
}

/* AT: the place in bits 0-23, the run in 24-27 (struct file's off) -> bytes read, 0 at the end */
KCOLD long crash_read(u32 at, u8 *b, u32 n)
{
    u32 size = crash_size(at >> 24), off = at & 0xFFFFFF, got = 0, v = 0;
    if (off >= size)
        return 0;
    if (n > size - off)
        n = size - off;
    for (; got < n; got++, off++) {
        if (!got || !(off & 3)) {
            u16 s = irq_save();
            v = e68_rec((at & 0x0F000000) | off >> 2);
            irq_restore(s);
        }
        b[got] = (u8)(v >> (24 - 8 * (off & 3)));
    }
    return (long)n;
}
