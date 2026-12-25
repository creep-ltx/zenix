// SPDX-License-Identifier: GPL-2.0-only
/* hangtest: a console hangs up when its session is over (audit 2026-12-24 CON-01: a program a user left running kept
 * the console and read the next login's keys). Run as root by tools/kern-test.sh (part hangup), on console 5, which
 * nobody is on.
 *   hangtest           the checks ("hangtest NAME: PASS/FAIL (...)")
 *   hangtest _stay     (user 1000, console 5 its terminal) ignores SIGHUP, reads the console: must get the end, then
 *                      -EIO for a write and no way to open the console again; says so in /tmp/hang.out
 *   hangtest _go       the same without ignoring SIGHUP: must be ended by it (status 129) */
#include "libz.h"

static int fails;
static void result(const char *name, int ok, const char *fmt, ...)
{
    char buf[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    dprintf(1, "hangtest %s: %s (%s)\n", name, ok ? "PASS" : "FAIL", buf);
    if (!ok)
        fails++;
}

int main(int argc, char **argv)
{
    if (argc > 1 && argv[1][0] == '_') {
        char c;
        if (sys_setuid(1000))
            return 99;
        if (!strcmp(argv[1], "_stay"))
            signal(SIGHUP, SIG_IGN);
        int r = sys_read(0, &c, 1);             /* waits for a key of console 5 ... until the console hangs up */
        int w = sys_write(1, "x", 1), o = sys_open("/dev/tty5", O_RDWR), t = sys_open("/dev/tty", O_RDWR);
        int tr = t >= 0 ? sys_read(t, &c, 1) : -1;
        int fd = sys_open("/tmp/hang.out", O_WRONLY | O_CREAT | O_TRUNC);
        dprintf(fd, "read %d write %d open-tty5 %d dev-tty-read %d\n", r, w, o, tr);
        sys_close(fd);
        return 0;
    }
    int con = sys_open("/dev/tty5", O_RDWR);
    int io[3] = { con, con, con };
    char *stay[] = { argv[0], "_stay", 0 }, *go[] = { argv[0], "_go", 0 };
    int a = sys_spawn(argv[0], stay, io), b = sys_spawn(argv[0], go, io);
    sys_sleep(100);                             /* both are in their read */
    sys_unlink("/tmp/hang.out");
    int mine = sys_open("/dev/tty5", O_RDWR);
    int r = sys_ttyctl(mine, TTYC_HANGUP, 0);
    result("the call", con >= 0 && a > 0 && b > 0 && r == 0, "root hangs console 5 up: %d", r);
    int sb = sys_wait(b);
    result("SIGHUP", sb == 129, "a program left on the console is ended by SIGHUP: status %d (wanted 129)", sb);
    int sa = sys_wait(a);
    char line[100] = "";
    int fd = sys_open("/tmp/hang.out", O_RDONLY);
    if (fd >= 0) {
        int n = sys_read(fd, line, sizeof line - 1);
        line[n > 0 ? n - 1 : 0] = 0;
        sys_close(fd);
    }
    result("one that ignores it", sa == 0 && !strcmp(line, "read 0 write -5 open-tty5 -13 dev-tty-read 0"),
           "its read ended, its write failed, it cannot open the console again: \"%s\" (wanted \"read 0 write -5 "
           "open-tty5 -13 dev-tty-read 0\")", line);
    int w = sys_write(mine, "\r", 1);
    result("the console lives", w == 1 && sys_write(con, "\r", 1) == 1, "root's own descriptors of it still work (%d)", w);
    dprintf(1, "hangtest: done, %d failed\n", fails);
    return fails;
}
