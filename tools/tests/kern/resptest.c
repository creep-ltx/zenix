// SPDX-License-Identifier: GPL-2.0-only
/* resptest TICKS: how long does an ordinary program wait for the CPU? It sleeps one tick at a time for TICKS ticks
 * and says the longest it was kept waiting (tools/floppy-test.sh runs it while a floppy is read: audit 2026-12-24
 * DRV-05, the floppy's waits were busy loops in the kernel and nothing else ran for a track's 200 ms). */
#include "libz.h"
int main(int argc, char **argv)
{
    u32 want = argc > 1 ? (u32)atoi(argv[1]) : 300, t0 = sys_ticks(), last = t0, worst = 0, n = 0, late = 0;
    while (last - t0 < want) {
        sys_sleep(1);
        u32 t = sys_ticks(), d = t - last;
        if (d > worst) worst = d;
        if (d > 5) late++;
        last = t;
        n++;
    }
    dprintf(1, "resptest: ran %u times in %u ticks, the longest wait %u ticks, %u waits over 5\n", n, last - t0, worst, late);
    return 0;
}
