// SPDX-License-Identifier: GPL-2.0-only
/* stormtest: the level-2 storm guard (audit 2026-12-24 DRV-02). Only on a test kernel built with
 * DIAG=-DDIAG_IRQSTORM (tools/kern-test.sh part storm), where limit(0x570000, 1) makes the level-2 interrupt request
 * itself again at every return, as a board does that holds the line and that nothing stops: without the guard no
 * program runs again (this one never comes back from the call). With it the line is looked at once a frame: this
 * program goes on, counts, and lets go of the line as a driver would stop its board. */
#include "libz.h"
int main(void)
{
    if (sys_limit(0x570000, 1) != 0) {
        dprintf(1, "stormtest: FAIL (not a DIAG_IRQSTORM kernel)\n");
        return 2;
    }
    u32 t0 = sys_ticks(), n = 0;
    volatile u32 x = 0;     /* (work the compiler keeps) */
    (void)x;
    while (sys_ticks() - t0 < 100) {            /* (ticks come at about half their rate while it lasts) */
        for (int i = 0; i < 1000; i++)
            x += (u32)i;
        n++;
    }
    sys_limit(0x570000, 0);
    sys_sleep(20);
    dprintf(1, "stormtest storm: %s (with level 2 held this program ran %u rounds in 100 ticks and stopped it)\n",
            n > 20 ? "PASS" : "FAIL", n);
    return n > 20 ? 0 : 1;
}
