/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D105 step 2 (docs/d105-fpu.md 5.5, 5.6, 6): the C half of the two FPSP parts, /lib/fpu/fpsp040.kmod and
 * fpsp060.kmod: Motorola's floating-point software packages for the FPU instructions, operands and data types a real
 * 68040 or 68060 lacks, as kernel code loaded by the first program that needs it (SYS_fpu's FPU_LOAD). The entries and
 * the packages' call-outs are fpsp040.S and fpsp060.S. Built and pinned as the debugger's part is (tools/mkkmod.py). */
#include "kernel.h"
#include "mmu.h"

extern u32 fsp_count;
int fsp_copy(u8 *k, u32 a, u32 n, int wr);
void fsp_ret(u32 *rb);
int fsp_said(void);

u32 fsp_count;                          /* exceptions the package took (FPU_INFO with a = 1: the tests) */

/* where the kernel finds the byte at a that the program's own instruction would read (write): with protection on, the
 * page its own tree shows it there (a request's copy page, a guest's page 0: not always the page a names), 0 if none;
 * without, a itself */
static u32 at(u32 a, int wr)
{
    return mmu_on ? mmu_ops->phys(a, wr) : a;
}

/* a package's memory call-out: n bytes (at most a page) between the kernel's k and the program's a. 0, or 1: the
 * program could not have reached them, and nothing was copied (5.6: "exactly what the process's own instruction could
 * reach"; without protection that is everything, and the process's own memory is what it may name) */
int fsp_copy(u8 *k, u32 a, u32 n, int wr)
{
    u32 end = a + n, p = at(a, wr), q = at(end - 1, wr) - (n - 1);
    if (!n)
        return 0;
    if (end < a || (mmu_on ? !p || q == 0u - (n - 1) :
                             !(wr ? user_ok_call_wr(current, a, n) : user_ok_call_rd(current, a, n))))
        return 1;
    u32 edge = (a | (MMU_PG - 1)) + 1;  /* (the next page may lie elsewhere) */
    for (u32 i = 0; i < n; i++) {
        volatile u8 *m = (volatile u8 *)((a + i < edge || !edge ? p : q) + i);
        if (wr)
            *m = k[i];
        else
            k[i] = *m;
    }
    return 0;
}

/* the package is done, rb: the program's registers and the CPU's frame: what the end of an interrupt does (main.c
 * irq2_c), so a loop that spends its time in the package still shares the CPU, takes its signals and leaves the
 * keyboard's work done */
void fsp_ret(u32 *rb)
{
    if (kwork_pending)
        kwork();
    if (need_resched)
        resched();
    if (SIG_WORK(current))
        sig_deliver(rb, 0);
}

/* an operand outside: said before the fault's own lines (not for a guest, whose handler may take it: 1) */
int fsp_said(void)
{
    if (current->g4)
        return 1;
    kprintf("\n[kernel] pid %d (%s): an FPU operand outside its memory", current->pid, current->name);
    return 0;
}
