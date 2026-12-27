/* SPDX-License-Identifier: GPL-2.0-only */
#include "zhost.h"
static const char USAGE[] = "usage: uname [-asnrvmp]\n";
/* the running kernel's version (SYS_update INFO, DESIGN D15; a kernel without it is older than 2026-10-26), the
 * processor (SYS_zine INFO) and what the MMU guards (SYS_meminfo's fifth word, D41, D60): in one line without an
 * option, or the parts POSIX's letters ask for, in its order */
int main(int argc, char **argv)
{
    static const char order[] = "snrvmp";
    struct uupdate u;
    u32 zi[8], mi[5];
    char host[64];
    int c, want = 0;
    zopt(argc, argv, USAGE);
    while ((c = zoptget(argc, argv, "asnrvmp", USAGE)) >= 0)
        want |= c == 'a' ? 63 : 1 << (strchr(order, c) - order);
    if (zoptnext < argc) zusage(USAGE);
    memset(zi, 0, sizeof zi);
    memset(&u, 0, sizeof u);
    if (sys_update(UPD_INFO, (u32)&u, sizeof u) < 0) strcpy(u.kver, "0.2");
    u.kver[15] = 0;
    int m = sys_machine(zi, 8) >= 0;
    u32 a = zi[UZI_ATTN];
    const char *cpu = !m ? "unknown" : a & UZA_68060 ? "68060" : a & UZA_68040 ? "68040" : a & UZA_68030 ? "68030" : "68020";
    if (want) {
        const char *part[6] = { "Zenix", zhostname(host), u.kver, 0, "m68k", cpu };
        for (int i = 0; i < 6; i++) {
            if (!(want >> i & 1)) continue;
            want &= ~(1 << i);
            if (part[i]) dprintf(1, "%s", part[i]);
            else dprintf(1, "%u", u.kvnum);
            dprintf(1, want ? " " : "\n");
        }
        return 0;
    }
    dprintf(1, "Zenix %s (%u) m68k", u.kver, u.kvnum);
    if (m) {
        int p = sys_meminfo5(mi) == 0 ? (int)mi[4] : 0;
        dprintf(1, " (%s%s, %s)", uzi_emu68(zi) ? "Emu68 " : "", cpu,
                 p == 2 ? "memory protection" : p == 1 ? "kernel protection" : "no memory protection");
    }
    dprintf(1, "\n");
    return 0;
}
