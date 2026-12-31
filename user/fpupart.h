/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include "usys.h"
/* DESIGN D105 step 2 (docs/d105-fpu.md 5.3, 6): a real 68040 or 68060 lacks FPU instructions, operands and data types a
 * 68881 has; Motorola's packages do them, kernel parts loaded once a boot by the first program that uses the FPU.
 * Nothing on any other machine. The answer: 0, or why not (the FPU then does what it has in hardware) */
static inline int fpu_part_load(void)
{
    int info = sys3(104, 0, 0, 0);      /* FPU_INFO */
    if (info < 0 || !(info & 0x200))    /* FPUI_NEEDSP */
        return 0;
    int fd = sys_open((info & 0xFF) == 3 ? "/lib/fpu/fpsp040.kmod" : "/lib/fpu/fpsp060.kmod", 0), r = fd;
    if (fd >= 0) {
        int len = sys_lseek(fd, 0, 2);
        void *b = len > 0 ? sys_memalloc((u32)len) : 0;
        sys_lseek(fd, 0, 0);
        r = b && sys_read(fd, b, (u32)len) == len ? sys3(104, 2, (u32)b, (u32)len) : -1;    /* FPU_LOAD */
        if (b)
            sys_memfree(b);
        sys_close(fd);
    }
    return r;
}
