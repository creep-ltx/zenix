// SPDX-License-Identifier: GPL-2.0-only
/* healtest: a program that writes just outside one of its memory blocks is named and ended; the system goes on
 * (audit 2026-12-24 K-02: it was "mem: heap corrupt" and a panic for everybody). A machine without memory protection
 * only (with it the header is not the program's to reach). tools/kern-test.sh part heal.
 *   healtest            the checks ("healtest NAME: PASS/FAIL (...)")
 *   healtest _over      writes 8 bytes past the end of a region, then asks for memory (must be ended: status 139)
 *   healtest _end       writes 16 bytes past a region's end and ends: found when its memory is freed (named, no panic)
 *   healtest _under     writes 8 bytes below the start of a region, then frees it (139) */
#include "libz.h"

static int fails;
static void result(const char *name, int ok, const char *fmt, ...)
{
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    dprintf(1, "healtest %s: %s (%s)\n", name, ok ? "PASS" : "FAIL", buf);
    if (!ok)
        fails++;
}

static int run(char *self, const char *mode)
{
    char *av[] = { self, (char *)mode, 0 };
    int pid = sys_spawn(self, av, 0);
    return pid > 0 ? sys_wait(pid) : pid;
}

int main(int argc, char **argv)
{
    if (argc > 1 && argv[1][0] == '_') {
        /* two regions in a row (small blocks are cut from the low end of a free piece): b's header follows a's end */
        char *a = 0, *b = 0;
        for (int i = 0; i < 8 && (!a || b != a + 4096 + 16); i++) {
            a = sys_memalloc(4096);
            b = sys_memalloc(4096);
        }
        if (!a || b != a + 4096 + 16)
            return 77;                          /* (no two in a row: nothing tried) */
        if (!strcmp(argv[1], "_over")) {
            memset(a + 4096, 0xEE, 8);
            sys_memalloc(4096);                 /* (no hole below b takes it, or b would lie there: the walk meets b) */
        } else if (!strcmp(argv[1], "_end")) {
            memset(a + 4096, 0xEE, 16);         /* (its whole header; found while the memory is freed at the end) */
        } else if (!strcmp(argv[1], "_under")) {
            memset(b - 8, 0xDD, 8);
            sys_memfree(b);
        }
        return 0;                               /* never reached when the kernel ended it */
    }
    u32 m0[4], m1[4];
    sys_meminfo(m0);
    int st = run(argv[0], "_over");
    result("past the end", st == 139, "a program that wrote 8 bytes past a region's end: status %d (wanted 139)", st);
    st = run(argv[0], "_under");
    result("below the start", st == 139, "a program that wrote 8 bytes below a region's start: status %d (wanted 139)", st);
    st = run(argv[0], "_end");
    result("at its end", st == 0, "a program that wrote 16 bytes past a region's end and ended: status %d (wanted 0)", st);
    st = run(argv[0], "_none");
    void *p = sys_memalloc(100000);
    result("the system goes on", st == 0 && p && sys_memfree(p) == 0, "a program after them runs (%d), memory is given and taken", st);
    sys_meminfo(m1);
    /* (more may be free: a boot daemon that ended meanwhile) */
    result("nothing lost", m1[0] >= m0[0] && m1[1] >= m0[1], "free memory before %u + %u, after %u + %u", m0[0], m0[1], m1[0], m1[1]);
    dprintf(1, "healtest: done, %d failed\n", fails);
    return fails;
}
