/* SPDX-License-Identifier: GPL-2.0-only */
/* /lib/zenith/grab: the screenshot's helper (DESIGN D71 6, docs/d71-zenith-tools.md). Installed set-user-id root: the
 * display server's DPY_REMOTE answers only root, and a user may take a picture of their own desktop. So it asks the
 * server's own question first: a copy of itself, run as the real user, says hello to the display server, and the
 * server's rule (a program of the desktop session's user, or root's) decides. Then, as root, one request:
 *     grab info          the screen and its windows, as text lines
 *     grab X Y W H       the rectangle's pixels on the output: rows of 0x00RRGGBB, big-endian (no pointer)
 * It reads nothing else, writes no file and ends. Started by zenith-shot through a pipe. */
#include "libz.h"
#include "../display.h"

static const char USAGE[] = "usage: grab info | X Y W H\n";

static int dport = -1;
static int rcall(u32 op, u32 a1, u32 a2, u32 a3)
{
    if (dport < 0 && (dport = sys_port_find(DPY_PORTNAME)) < 0)
        return -ENOENT;
    struct umsg m;
    memset(&m, 0, sizeof m);
    m.type = DPY_REMOTE;
    m.a[0] = op; m.a[1] = a1; m.a[2] = a2; m.a[3] = a3;
    return sys_call(dport, &m);
}
static int running(void)                /* a display server runs (its port would start one: D11) */
{
    struct uproc pr;
    for (u32 k = 0; k < 64; k++)
        if (sys_procinfo(k, &pr) == 0 && pr.state && pr.state != 5 && !strncmp(pr.name, "displayd", 8))
            return 1;
    return 0;
}
static int fail(const char *why)
{
    dprintf(2, "grab: %s\n", why);
    return 1;
}
static int put(const void *p, u32 n)
{
    const char *b = p;
    while (n) {
        int w = sys_write(1, b, n);
        if (w <= 0) return -1;
        b += w;
        n -= (u32)w;
    }
    return 0;
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    if (argc == 2 && !strcmp(argv[1], "-check")) {   /* the copy: the real user says hello to the desktop */
        sys_setuid((u32)sys_getuid());
        if (sys_geteuid() == 0 && sys_getuid() != 0)
            return 3;
        int r = dpy_open("grab");
        if (r < 0)
            return 1;
        dpy_close();
        return 0;
    }
    if (argc != 2 && argc != 5)
        zusage(USAGE);
    if (sys_geteuid() != 0)
        return fail("not installed set-user-id root (/lib/zenith/grab, mode 4755, root's)");
    if (!running())
        return fail("no desktop is running");
    struct dpyrinfo in;
    memset(&in, 0, sizeof in);
    in.size = sizeof in;
    int r = rcall(RM_INFO, (u32)&in, 0, 0);
    if (r < 0)
        return fail(r == -ENOTCONN ? "the display server is too old (no DPY_REMOTE)" : "the display server did not answer");
    if (!(in.flags & RMI_SHOWN) || !in.wm)
        return fail("the desktop is not shown");
    if (in.flags & RMI_SCREEN)
        return fail("a program's own screen is in front");
    if (sys_getuid() != 0) {            /* the server's own rule decides, asked as the real user */
        char *av[] = { "/lib/zenith/grab", "-check", 0 };
        int pid = sys_spawn(av[0], av, 0);
        if (pid < 0 || sys_wait(pid) != 0)
            return fail("not your desktop: only its user (or root) takes pictures of it");
    }
    if (!strcmp(argv[1], "info")) {
        static struct dpyrwin w[32];
        int n = rcall(RM_WINS, (u32)w, 32, 0);
        dprintf(1, "screen %u %u %u %u %u %d %d\n", in.w, in.h, in.depth, in.flags, in.focus, in.x, in.y);
        for (int i = 0; i < n; i++) {
            w[i].title[39] = 0;
            w[i].name[15] = 0;
            dprintf(1, "win %u %u %u %d %d %u %u %d %s\t%s\n", w[i].id, w[i].kind, w[i].state, w[i].fx, w[i].fy, w[i].fw,
                    w[i].fh, w[i].pid, w[i].name, w[i].title);
        }
        return 0;
    }
    int x = atoi(argv[1]), y = atoi(argv[2]), wd = atoi(argv[3]), ht = atoi(argv[4]);
    if (x < 0 || y < 0 || wd <= 0 || ht <= 0 || x + wd > in.w || y + ht > in.h)
        return fail("the rectangle is not inside the screen");
    int rows = DPYR_PIXMAX / 4 / wd;
    if (rows < 1)
        return fail("the rectangle is too wide");
    u32 *buf = malloc((u32)rows * (u32)wd * 4);
    if (!buf)
        return fail("out of memory");
    for (int yy = 0; yy < ht; yy += rows) {
        int n = ht - yy < rows ? ht - yy : rows;
        struct dpyrpix p = { sizeof p, 0, (short)x, (short)(y + yy), (unsigned short)wd, (unsigned short)n, (u32)buf,
                             (u32)rows * (u32)wd * 4 };
        r = rcall(RM_PIXELS, (u32)&p, 0, 0);
        if (r < 0) { free(buf); return fail("the display server refused the pixels"); }
        if (put(buf, (u32)n * (u32)wd * 4) < 0) { free(buf); return 1; }
    }
    free(buf);
    return 0;
}
