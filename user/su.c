// SPDX-License-Identifier: GPL-2.0-only
#include "pw.h"
static const char USAGE[] = "usage: su [-] [user] [-c command]\n";
/* su [-] [user]: run a shell as another user (root by default). Set-user-id root. Root needs no password; others
 * give the target's password. The shell gets the target's USER, LOGNAME, HOME, SHELL and PATH=/bin, and no IFS;
 * with - it also starts in the target's home directory. */
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int login_env = 0, i = 1;
    const char *target = "root";
    if (i < argc && !strcmp(argv[i], "-")) { login_env = 1; i++; }
    const char *cmd = 0; int named = 0;
    for (; i < argc; i++) {
        if (!strcmp(argv[i], "-c") && i + 1 < argc && !cmd) cmd = argv[++i];
        else if (argv[i][0] == '-' && argv[i][1]) zbadopt(argv[i], USAGE);
        else if (!named) { target = argv[i]; named = 1; }
        else zusage(USAGE);             /* (words after the user were ignored: `su user -c ...` ran nothing and said nothing) */
    }
    struct pw p;
    if (pw_byname(target, &p)) { dprintf(2, "su: %s: no such user\n", target); return 1; }
    if (sys_getuid() != 0 && p.hash[0]) {
        char pass[100];
        if (read_secret("Password: ", pass, sizeof pass) || !pw_check(pass, p.hash)) { sys_sleep(100); dprintf(2, "su: wrong password\n"); return 1; }
    }
    /* the target's gid, groups (not the caller's) and uid: all three, or nothing is run (audit 2026-12-24 userland-09) */
    if (sys_setgid(p.gid) < 0 || pw_initgroups("su", &p) < 0 || sys_setuid(p.uid) < 0) { dprintf(2, "su: not permitted\n"); return 1; }
    /* the target's environment, not the caller's: a PATH, HOME or IFS the caller set must not steer a shell that runs
     * as someone else (as root: the caller's ~/.shrc or their own programs first in PATH) */
    setenv("USER", p.name, 1); setenv("LOGNAME", p.name, 1); setenv("HOME", p.home, 1); setenv("SHELL", p.shell, 1);
    setenv("PATH", "/bin", 1);
    unsetenv("IFS"); unsetenv("ENV"); unsetenv("CDPATH");
    if (login_env) sys_chdir(p.home);
    char *av[] = { p.shell, cmd ? "-c" : 0, (char *)cmd, 0 };
    int pid = sys_spawn(p.shell, av, 0);
    if (pid < 0) { dprintf(2, "su: cannot start %s\n", p.shell); return 1; }
    return sys_wait(pid);               /* the shell makes its own group the terminal's foreground (DESIGN D16) */
}
