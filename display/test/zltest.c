/* SPDX-License-Identifier: GPL-2.0-only */
/* zltest: a program bound to the kit's shared library (ZEXL, DESIGN D72) for tools/zlib-test.sh; not a command of the
 * system (only the test images' /tests). Each mode says what it saw on its output:
 *   zltest run       calls into the library (snprintf, strlen) and reads its data (zerrno after a failed open)
 *   zltest sleep N   the same, then sleeps N seconds (others start meanwhile: one copy of the library)
 *   zltest crash     an illegal instruction in its own code (the kernel's line names image+N)
 *   zltest signal    a handler that calls into the library (a5 set by the kernel's signal frame)
 *   zltest cpu       (D72 5) busy for 1 s, then its own CPU count and the idle count (struct uproc's cpu)
 *   zltest top N     asleep for N seconds, then the 100 Hz ticks each process ran meanwhile, the idle count first
 *                    ("top: idle I of T": tools/idle-test.sh, an idle machine is idle) */
#include "libz.h"
#include "usys.h"

static void say_(const char *what)
{
    char b[96];
    int n = snprintf(b, sizeof b, "zltest: %s\n", what);
    sys_write(1, b, (u32)n);
}
static volatile int got;
static void handler(int sig)
{
    char b[48];
    snprintf(b, sizeof b, "signal %d handled in the library's way", sig);
    say_(b);
    got = 1;
}
int main(int argc, char **argv)
{
    if (argc < 2) {
        dprintf(2, "usage: zltest run|sleep N|crash|signal|cpu|top N\n");
        return 2;
    }
    if (!strcmp(argv[1], "crash")) {
        say_("crashing");
        __asm__ volatile("illegal");
    }
    if (!strcmp(argv[1], "signal")) {
        signal(SIGUSR1, handler);
        raise(SIGUSR1);
        say_(got ? "back from the handler" : "the handler did not run");
        return !got;
    }
    if (!strcmp(argv[1], "cpu")) {
        struct uproc u;
        u32 idle0 = 0, idle1 = 0, me = 0;
        if (sys_procinfo(0, &u) == 0) idle0 = u.cpu;
        for (u32 t0 = sys_ticks(); sys_ticks() - t0 < 100; )
            ;                           /* (busy: the ticks fall on this process) */
        if (sys_procinfo(0, &u) == 0) idle1 = u.cpu;
        for (u32 i = 1; i < 64; i++)
            if (sys_procinfo(i, &u) == 0 && (int)u.pid == sys_getpid())
                me = u.cpu;
        char c[80];
        snprintf(c, sizeof c, "cpu %u idle while busy %u", me, idle1 - idle0);
        say_(c);
        sys_sleep(100);
        if (sys_procinfo(0, &u) == 0)
            snprintf(c, sizeof c, "idle while asleep %u", u.cpu - idle1);
        say_(c);
        return 0;
    }
    if (!strcmp(argv[1], "top") && argc > 2) {
        static struct uproc u0[64];
        struct uproc u;
        u32 n = 0, t0 = sys_ticks();
        for (u32 i = 0; i < 64 && sys_procinfo(i, &u0[i]) == 0; i++)
            n = i + 1;
        sys_sleep((u32)atoi(argv[2]) * 100);
        u32 t = sys_ticks() - t0;
        char c[96];
        for (u32 i = 0; i < n; i++) {
            if (sys_procinfo(i, &u) < 0 || !u.state || u.pid != u0[i].pid || (u.cpu == u0[i].cpu && i))
                continue;
            if (!i)
                snprintf(c, sizeof c, "top: idle %u of %u", u.cpu - u0[i].cpu, t);
            else
                snprintf(c, sizeof c, "top: %u %.15s %u", u.pid, u.name, u.cpu - u0[i].cpu);
            say_(c);
        }
        return 0;
    }
    char b[64];
    int r = sys_open("/no/such/file", O_RDONLY);
    snprintf(b, sizeof b, "open said %d, zerrno %d (%s), strlen %d", r, zerrno, zstrerror(zerrno), (int)strlen(argv[1]));
    say_(b);
    if (!strcmp(argv[1], "sleep") && argc > 2) {
        sys_sleep((u32)atoi(argv[2]) * 100);
        say_("slept");
    }
    return 0;
}
