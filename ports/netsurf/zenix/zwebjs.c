/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-js (DESIGN D120, docs/d120-js-module.md 8; docs/man/zenith-web-js.txt): the old name of the browser
 * with JavaScript, kept for a while. JavaScript is zenith-web's own part now; this starts /bin/zenith-web -j (scripts
 * on every site for this run) with the same arguments, streams and terminal, and hands its end to it (D18), so a
 * shell sees the job end when the browser does. */
#include "libz.h"

#define WEB "/bin/zenith-web"

int main(int argc, char **argv)
{
    zopt(argc, argv, "usage: zenith-web-js [-v] [-K] [-H] [-t N] [-at X Y] [URL...] (zenith-web -j)\n");
    char **av = xmalloc((u32)(argc + 2) * sizeof *av);
    av[0] = (char *)WEB;
    av[1] = (char *)"-j";
    for (int i = 1; i < argc; i++)
        av[i + 1] = argv[i];
    av[argc + 1] = 0;
    int pid = sys_spawn(WEB, av, 0);
    if (pid < 0) {
        dprintf(2, "zenith-web-js: %s: %s\n", WEB, zstrerror(-pid));
        return 127;
    }
    sys_exit_handing(0, pid);
}
