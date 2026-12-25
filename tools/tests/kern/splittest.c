// SPDX-License-Identifier: GPL-2.0-only
/* splittest: a program in several blocks, and more than 16 regions (DESIGN D129, docs/d129-process-memory.md).
 * Built and put on the test's disk by tools/kern-test.sh (part split); not part of the system.
 *   splittest           its own image checked (every kind of relocation across the split), 200 regions taken and
 *                       given back, then memory cut up so that no free piece holds the whole program but each of its
 *                       parts fits somewhere: a copy of itself must be refused before the pieces are free and must
 *                       start afterwards
 *   splittest _self     only the checks of its own image (the child; also run from the damaged copies)
 * Each check prints "splittest NAME: PASS (...)" or "... FAIL (...)"; the exit status is the number of failures. */
#include "libz.h"

#define RO_WORDS 25000                  /* 100 KB of constants: the code part */
#define BSS_BYTES 150000                /* the data part */
static const u32 big_ro[RO_WORDS] = { [0] = 0x11111111u, [12345] = 0x22222222u, [RO_WORDS - 1] = 0x33333333u };
static char big_bss[BSS_BYTES];
static int datavar = 0x12345678;
static int dataarr[4] = { 10, 20, 30, 40 };

static int f_one(int x) { return x + 1; }
static int f_two(int x) { return x * 2; }
static int (*const fns_ro[])(int) = { f_one, f_two };          /* in the code part, pointing into it */
static int (*fns_rw[])(int) = { f_two, f_one };                /* in the data part, pointing into the code part */
static int *ptrs_rw[] = { &datavar, &dataarr[3], (int *)&big_bss[BSS_BYTES - 4] };    /* data part -> data part */
static int *const ptrs_ro[] = { &datavar, &dataarr[0] - 1 };   /* code part -> data part; one before its symbol */
static const u32 *ro_rw = &big_ro[12345];                      /* data part -> the constants */
static const char *const names_ro[] = { "alpha", "beta" };     /* code part -> code part (strings) */

static int fails;
static void result(const char *name, int ok, const char *fmt, ...)
{
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    dprintf(1, "splittest %s: %s (%s)\n", name, ok ? "PASS" : "FAIL", buf);
    if (!ok)
        fails++;
}

static void self_checks(void)
{
    volatile int sv = 7;
    int ok = big_ro[0] == 0x11111111u && big_ro[12345] == 0x22222222u && big_ro[RO_WORDS - 1] == 0x33333333u &&
             big_ro[1] == 0 && *ro_rw == 0x22222222u;
    result("constants", ok, "100 KB of constants read back");
    ok = fns_ro[0](4) == 5 && fns_ro[1](4) == 8 && fns_rw[0](5) == 10 && fns_rw[1](5) == 6;
    result("code pointers", ok, "tables of functions in the code part and in the data part");
    ok = *ptrs_rw[0] == 0x12345678 && *ptrs_rw[1] == 40 && ptrs_ro[0] == &datavar && ptrs_ro[1][1] == 10 &&
         ptrs_rw[2] == (int *)&big_bss[BSS_BYTES - 4] && !strcmp(names_ro[0], "alpha") && !strcmp(names_ro[1], "beta");
    result("data pointers", ok, "pointers into the data part from both parts, one below its symbol");
    ok = 1;
    for (u32 i = 0; i < BSS_BYTES; i++)
        if (big_bss[i])
            ok = 0;
    result("bss", ok, "%u bytes of zeroed memory", (unsigned)BSS_BYTES);
    datavar++;
    big_bss[BSS_BYTES - 1] = 1;
    result("write", datavar == 0x12345679 && big_bss[BSS_BYTES - 1] == 1, "the data part is written");
    dprintf(1, "splittest: code %x constants %x data %x bss %x stack %x\n", (u32)f_one, (u32)big_ro, (u32)&datavar,
            (u32)big_bss, (u32)&sv);
}

#define NHOLD 64
static void *held[NHOLD];
static int nheld;

static u32 fill(u32 least)              /* every free piece of at least LEAST bytes taken; the bytes taken */
{
    u32 total = 0, sz = 64u << 20;
    while (sz >= least && nheld < NHOLD) {
        void *p = sys_memalloc(sz);
        if (p) {
            held[nheld++] = p;
            total += sz;
        } else
            sz -= sz / 8 < 4096 ? 4096 : sz / 8;
    }
    return total;
}

int main(int argc, char **argv)
{
    self_checks();
    if (argc > 1 && !strcmp(argv[1], "_self")) {
        dprintf(1, "splittest: self done, %d failed\n", fails);
        return fails;
    }
    /* more than 16 regions at a time (the limit until D129) */
    static void *r[200];
    int n = 0;
    while (n < 200 && (r[n] = sys_memalloc(4096)))
        n++;
    for (int i = 0; i < n; i++)
        *(volatile u32 *)r[i] = (u32)i;         /* (every one is the process's own memory) */
    int ok = n == 200;
    for (int i = 0; i < n; i++)
        if (*(volatile u32 *)r[i] != (u32)i || sys_memfree(r[i]))
            ok = 0;
    result("regions", ok, "%d regions of 4 KB taken, written and given back", n);
    result("region limit asked", (long)sys3(18, 0, 0x100, 0) >= 200, "SYS_memalloc(0, MEMA_NREG) says %ld",
           (long)sys3(18, 0, 0x100, 0));

    /* three holes of 200 KB with a kept block between each two (blocks of 16 KB and more are cut from the top of a
     * free piece, so these six lie in a row), then everything else of 48 KB or more taken */
    void *hole[3], *sep[3];
    for (int i = 0; i < 3; i++) {
        hole[i] = sys_memalloc(200 * 1024);
        sep[i] = sys_memalloc(16 * 1024);
    }
    u32 took = fill(48 * 1024);
    u32 mi[4];
    sys_meminfo(mi);
    dprintf(1, "splittest: memory cut up: %u KB held in %d pieces, %u KB free in crumbs\n", took >> 10, nheld,
            (mi[0] + mi[1]) >> 10);
    char *av[] = { argv[0], "_self", 0 };
    int pid = sys_spawn(argv[0], av, 0);
    result("no room", pid == -ENOMEM, "a copy started with no piece of 100 KB free: %d (wanted %d)", pid, -ENOMEM);
    if (pid > 0)
        sys_wait(pid);
    for (int i = 0; i < 3; i++)
        if (!hole[i] || sys_memfree(hole[i]))
            fails++;
    pid = sys_spawn(argv[0], av, 0);
    int st = pid > 0 ? sys_wait(pid) : -1;
    result("three pieces", pid > 0 && st == 0,
           "a copy (378 KB in all) started with three free pieces of 200 KB: pid %d, status %d", pid, st);
    for (int i = 0; i < nheld; i++)
        sys_memfree(held[i]);
    for (int i = 0; i < 3; i++)
        sys_memfree(sep[i]);
    pid = sys_spawn(argv[0], av, 0);
    st = pid > 0 ? sys_wait(pid) : -1;
    result("afterwards", pid > 0 && st == 0, "a copy started with the memory free again: status %d", st);
    dprintf(1, "splittest: done, %d failed\n", fails);
    return fails;
}
