// SPDX-License-Identifier: GPL-2.0-only
/* exittest: no tick is lost while a process ends (audit 2026-12-24 K-01, DRV-04: proc_exit ran with every interrupt
 * masked, and the walk of a big process's memory blocks took longer than a tick). tools/kern-test.sh part exit; a
 * machine without memory protection only (it reads CIA-B's timers, the kernel's own E-clock counter, itself).
 *   exittest [ROUNDS [REGIONS]]   ROUNDS children (20) take REGIONS regions (600) each and end; the ticks counted
 *                                 meanwhile against the E-clock: more than 2 missing is a FAIL
 *   exittest _child REGIONS */
#include "libz.h"

#define CIAB(r) (*(volatile unsigned char *)(0xBFD000u + (r) * 0x100u))
static u32 eclock(void)                 /* timer A counts the E-clock down, timer B its underflows (kernel/main.c) */
{
    u32 bhi, blo, ahi, alo, ahi2, bhi2, blo2;
    do {
        bhi = CIAB(7); blo = CIAB(6); ahi = CIAB(5); alo = CIAB(4);
        ahi2 = CIAB(5); bhi2 = CIAB(7); blo2 = CIAB(6);
    } while (ahi != ahi2 || bhi != bhi2 || blo != blo2);
    return ~(((bhi << 8 | blo) << 16) | (ahi << 8 | alo));
}

int main(int argc, char **argv)
{
    if (argc > 2 && !strcmp(argv[1], "_child")) {
        int n = atoi(argv[2]), got = 0;
        for (int i = 0; i < n; i++)
            if (sys_memalloc(256))
                got++;
        return got == n ? 0 : 3;
    }
    int rounds = argc > 1 ? atoi(argv[1]) : 20;
    char *regs = argc > 2 ? argv[2] : "600";
    char *av[] = { argv[0], "_child", regs, 0 };
    int bad = 0;
    u32 t0, e0, t1, e1;
    do {                                /* start just after a tick, so the two clocks are read at the same phase */
        t0 = (u32)sys_ticks();
    } while ((u32)sys_ticks() == t0);
    t0 = (u32)sys_ticks();
    e0 = eclock();
    for (int i = 0; i < rounds; i++) {
        int pid = sys_spawn(argv[0], av, 0);
        if (pid < 0 || sys_wait(pid) != 0)
            bad++;
    }
    do {
        t1 = (u32)sys_ticks();
    } while ((u32)sys_ticks() == t1);
    t1 = (u32)sys_ticks();
    e1 = eclock();
    /* a tick is the latch + 1 E-clock counts: 7094 PAL, 7159 NTSC (kernel/main.c timer_init); taken from the two
     * clocks themselves would hide a loss, so both are tried and the nearer one counts */
    u32 de = e1 - e0, dt = t1 - t0, want = (de + 3547) / 7094, want2 = (de + 3579) / 7159;
    int lost = (int)(want - dt), lost2 = (int)(want2 - dt);
    if ((lost2 < 0 ? -lost2 : lost2) < (lost < 0 ? -lost : lost))
        lost = lost2;
    dprintf(1, "exittest: %d children of %s regions ended: %u ticks counted, %u by the E-clock\n", rounds, regs, dt,
            dt + (u32)lost);
    dprintf(1, "exittest ticks: %s (%d lost while processes ended, %d children failed)\n",
            lost <= 2 && lost >= -2 && !bad ? "PASS" : "FAIL", lost, bad);
    return lost > 2 || bad;
}
