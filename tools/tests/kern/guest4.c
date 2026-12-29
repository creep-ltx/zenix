// SPDX-License-Identifier: GPL-2.0-only
/* guest4: a ZINE guest's ExecBase and the machine's address 4 (audit 2026-12-24 ZINE-03: a keyboard reset without a
 * warning found it there, whatever the guest had written into it since). Needs the test kernel (DIAG_IRQSTORM: the
 * guest call's op 0x570004 answers what is at the real address 4). tools/kern-test.sh part guest4.
 *   guest4 prot    memory protection is on: the real address 4 stays 0
 *   guest4         it is off: the pointer stands there while the guest runs, and never while another process does */
#include "libz.h"
static u32 base[160];
static int fails;
static void result(const char *name, int ok, const char *text, u32 v)
{
    dprintf(1, "guest4 %s: %s (%s: %x)\n", name, ok ? "PASS" : "FAIL", text, v);
    if (!ok)
        fails++;
}
static u32 real4(void) { return (u32)sys3(103, 0x570004, 0, 0); }
static u32 low(u32 a) { __asm__("" : "+a"(a)); return *(volatile u32 *)a; }

int main(int argc, char **argv)
{
    int prot = argc > 1 && !strcmp(argv[1], "prot");
    if (argc > 1 && !strcmp(argv[1], "guest")) {        /* the child: a guest */
        prot = argc > 2;
        long r = sys3(103, 1, (u32)base, 0);
        result("on", r >= 0, "GUEST_ON", (u32)r);
        result("its own view", low(4) == (u32)base, "address 4 as the guest reads it", low(4));
        u32 want = prot ? 0 : (u32)base, v = real4();
        for (int i = 0; i < 20 && v == want; i++) {     /* (switched away and back) */
            sys_sleep(2);
            v = real4();
        }
        static volatile u32 tick;
        long e = sys3(103, 8, (u32)&tick, 0);           /* GUEST_TICKS (D57 23.38) */
        u32 t0 = sys_ticks(), far = 0, seen = 0, last = tick;
        while (sys_ticks() - t0 < 20) {
            u32 k = tick;
            if ((int)(sys_ticks() - k) < 0)
                far++;                                  /* (ahead of the clock: never) */
            else if (k != last)
                last = k, seen++;
        }
        result("ticks", !e && !far && seen >= 10, "the kernel's clock in its memory: seen to change in 20 ticks", seen);
        e = sys3(103, 8, (u32)&tick + 1, 0) == -EINVAL && sys3(103, 8, 0x1000, 0) == -EINVAL && sys3(103, 8, 0, 0) == 0;
        t0 = tick;
        sys_sleep(3);
        for (u32 t = sys_ticks(); sys_ticks() - t < 3;)
            ;
        result("ticks off", e && tick == t0, "a bad address refused, then none", tick - t0);
        result("the machine's", v == want, "the real address 4 while it runs", v);
        if (prot) {
            result("nothing else there", !low(0) && !low(0x1000 - 4), "the rest of its page 0", low(0));
            __asm__("nop");
        }
        return fails;
    }
    char *av[] = { argv[0], "guest", prot ? "prot" : 0, 0 };
    int pid = sys_spawn(argv[0], av, 0), n = 0;
    for (int i = 0; i < 10; i++) {
        sys_sleep(3);
        n += real4() != 0;
    }
    int st = pid > 0 ? sys_wait(pid) : -1;
    result("others", !n && !st, "times it was not 0 while another process ran", (u32)n);
    dprintf(1, "guest4: done, %d failed\n", fails);
    return fails || st;
}
