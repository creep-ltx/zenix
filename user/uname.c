/* SPDX-License-Identifier: GPL-2.0-only */
#include "libz.h"
/* the running kernel's version (SYS_update INFO, DESIGN D15; a kernel without it is older than 2026-10-26), the
 * processor (SYS_zine INFO) and what the MMU guards (SYS_meminfo's fifth word, D41, D60) */
int main(int argc, char **argv)
{
    znoargs(argc, argv, "usage: uname\n");
    struct uupdate u;
    u32 zi[8], mi[5];
    memset(zi, 0, sizeof zi);
    if (sys_update(UPD_INFO, (u32)&u, sizeof u) < 0) { dprintf(1, "Zenix 0.2 m68k\n"); return 0; }
    u.kver[15] = 0;
    dprintf(1, "Zenix %s (%u) m68k", u.kver, u.kvnum);
    if (sys_machine(zi, 8) >= 0) {
        u32 a = zi[UZI_ATTN];
        int p = sys_meminfo5(mi) == 0 ? (int)mi[4] : 0;
        dprintf(1, " (%s%s, %s)", uzi_emu68(zi) ? "Emu68 " : "", a & UZA_68060 ? "68060" : a & UZA_68040 ? "68040" : a & UZA_68030 ? "68030" : "68020",
                p == 2 ? "memory protection" : p == 1 ? "kernel protection" : "no memory protection");
    }
    dprintf(1, "\n");
    return 0;
}
