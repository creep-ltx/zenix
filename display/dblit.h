/* SPDX-License-Identifier: GPL-2.0-only */
/* The blitter for a program (DESIGN D139; display/lib/dblit.c, linked by the programs that use it). The memory is the
 * program's own chip RAM (sys_memalloc_chip), a screen's planes (dpy_screen) included; a window's program blits in a picture
 * of its own and sends that. struct ublit holds the blitter's own registers (the Hardware Reference Manual's), with
 * four limits: no line mode; the shift of a constant B (its channel off) is 0; a fill reads at least one of A, B and C
 * (with none the chip's own timing gets in the way); and a record of more than UBLIT_USER
 * words is done in pieces of whole lines, so with a shift the last word's mask should leave nothing to carry into the
 * next line, as it does in every ordinary copy. Small records cost least many at a time.
 * On a machine whose CPU is much faster than its chip RAM a copy by the CPU can be the quicker one. */
#pragma once
#include "../kernel/chipsproto.h"

/* n records, in order; it returns when the last has started, or with wait when it has ended. The program's next system
 * call waits for it too: only the CPU's own reading or writing of that memory needs the wait. -> 0, or -EINVAL (line mode,
 * an odd pointer or modulo), -EFAULT (a channel reaching outside one block of the program's own chip RAM), -ETIMEDOUT,
 * -EINTR (killed): the records before that one are done, those after it not */
int dpy_blit(const struct ublit *b, int n, int wait);
void dpy_blit_cpu(const struct ublit *b);       /* one record by the CPU, nothing checked: any memory */
