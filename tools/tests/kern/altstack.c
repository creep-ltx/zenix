// SPDX-License-Identifier: GPL-2.0-only
/* altstack: a program may run on a stack it allocated itself (audit 2026-12-24 K-03: a coroutine or thread library
 * does; the kernel ended such a program as "overflowed its user stack" at its next system call or tick). From the
 * audit's test program. tools/kern-test.sh part altstack.
 *   altstack        system calls and two ticks from a stack in a malloc block, a signal handler run there; then,
 *                   in a child, the main stack really overflowed: that one must still be ended (139) */
#include "libz.h"
u32 saved, top;
static volatile int handled;
static void on_usr1(int s) { (void)s; handled++; }
/* down the stack in small frames with a system call in each: the kernel looks at the guard every time, so the child is
 * ended at the bottom. (Until 2026-12-31 it ran on in frames of 1 KB until the next tick: over a megabyte of other
 * programs' memory written on a machine without memory protection, and one run in two ended in a panic.) */
static void deep(volatile int n) { volatile char pad[8]; pad[0] = (char)n; sys_getpid(); if (n >= 0) deep(n + 1); pad[1] = pad[0]; }

static int fails;
static void result(const char *name, int ok, const char *text)
{
    dprintf(1, "altstack %s: %s (%s)\n", name, ok ? "PASS" : "FAIL", text);
    if (!ok)
        fails++;
}
static void on_other_stack(void)
{
    int pid = sys_getpid();
    u32 t0 = sys_ticks();
    while (sys_ticks() - t0 < 3)                /* (ticks cut into it here: the tick's stack check) */
        ;
    signal(SIGUSR1, on_usr1);
    sys_killsig(pid, SIGUSR1);                  /* a handler's frame on this stack */
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        deep(0);                                /* the main stack overflowed: the guard's business, as ever */
        return 0;
    }
    char *blk = malloc(65536);
    if (!blk)
        return 1;
    top = ((u32)blk + 65000) & ~3u;
    register void (*fn)(void) __asm__("a2") = on_other_stack;
    __asm__ volatile("move.l %%sp,saved\n move.l top,%%sp\n jsr (%0)\n move.l saved,%%sp" : : "r"(fn)
                     : "d0", "d1", "a0", "a1", "memory", "cc");
    result("own stack", 1, "system calls and ticks on a stack in a malloc block: the program lives");
    result("a handler there", handled == 1, "a signal handler ran on that stack");
    char *av[] = { argv[0], "deep", 0 };
    int pid = sys_spawn(argv[0], av, 0), st = pid > 0 ? sys_wait(pid) : -1;
    result("the main stack's guard", st == 139, "a child that overflowed its main stack is still ended (139)");
    dprintf(1, "altstack: done, %d failed\n", fails);
    return fails;
}
