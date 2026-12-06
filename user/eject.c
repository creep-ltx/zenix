/* SPDX-License-Identifier: GPL-2.0-only */
#include "libz.h"
#include "zcolors.h"
#include "../kernel/diskproto.h"
#include "../kernel/fsproto.h"

/* eject [--color[=WHEN]] [DEVICE]   make a disk safe to remove (DESIGN D67, docs/d67-usb-writes.md 7; docs/man/eject.txt):
 * every mount on DEVICE (default usb0) and on its partitions is written out (its server's FS_SYNC: the commit and the
 * clean mark, whose failure is said) and unmounted, then the device's own cache is flushed (DISK_FLUSH). Only when every
 * step worked does it say that the device is safe to remove. */

static const char USAGE[] = "usage: eject [--color[=WHEN]] [DEVICE]     (DEVICE: usb0 when not given)\n";

/* does the device NAME lie on DEV (DEV itself, or DEV's partition DEVpN)? */
static int on(const char *name, const char *dev)
{
    u32 l = strlen(dev);
    return !strcmp(name, dev) || (!strncmp(name, dev, l) && name[l] == 'p' && name[l + 1] >= '0' && name[l + 1] <= '9');
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    const char *dev = 0;
    int cmode = 2;
    for (int i = 1; i < argc; i++) {
        if (zcoloropt(argv[i], 2, &cmode)) ;
        else if (!strcmp(argv[i], "--") && i + 1 < argc && !dev) dev = argv[++i];
        else if (argv[i][0] == '-') zbadopt(argv[i], USAGE);
        else if (!dev) dev = argv[i];
        else zusage(USAGE);
    }
    if (!dev) dev = "usb0";
    if (sys_getuid() != 0) { dprintf(2, "eject: %s: only root may unmount it (as umount)\n", dev); return 1; }
    int dp = sys_port_find("disk");
    struct diskinfo di;
    struct umsg m;
    int found = 0;
    for (u32 i = 0; dp >= 0 && i < 32; i++) {
        memset(&m, 0, sizeof m);
        m.type = DISK_LISTSZ; m.a[0] = i; m.a[1] = (u32)&di; m.a[2] = sizeof di;
        if (sys_call(dp, &m) < 0) break;
        if (!strcmp(di.name, dev)) { found = 1; break; }
    }
    if (!found) { dprintf(2, "eject: %s: %s\n", dev, !strcmp(dev, "usb0") ? "no USB stick (see lsusb)" : "no such device"); return 1; }
    struct umountinfo mi;
    for (u32 i = 0; sys_mountinfo(i, &mi) == 0; i++)
        if (!strcmp(mi.path, "/") && on(mi.dev, dev)) { dprintf(2, "eject: %s: it holds the system (/)\n", dev); return 1; }
    int bad = 0;
    for (int pass = 0; pass < 32; pass++) {        /* the table moves as mounts go: looked at again after each */
        int any = 0;
        for (u32 i = 0; sys_mountinfo(i, &mi) == 0; i++) {
            if (!mi.dev[0] || !on(mi.dev, dev)) continue;
            int pp = sys_port_find(mi.port), r = 0;
            if (pp >= 0) {                         /* its server writes everything out and clears its dirty mark */
                memset(&m, 0, sizeof m);
                m.type = FS_SYNC;
                r = sys_call(pp, &m);
            }
            if (r < 0 && r != -ENOSYS) {
                dprintf(2, "eject: %s: %s could not be written (%s): it is not safe to remove; see dmesg\n", mi.path, mi.dev, zstrerror(r) ? zstrerror(r) : "error");
                bad = 1;
            }
            r = sys_umount(mi.path);
            if (r < 0) {
                dprintf(2, "eject: %s: %s\n", mi.path, r == -EBUSY ? "is busy (a program has it as its working directory or a file open there)" : zwhy("cannot unmount"));
                return 1;
            }
            any = 1;
            break;
        }
        if (!any) break;
    }
    memset(&m, 0, sizeof m);
    m.type = DISK_OPEN; m.a[0] = (u32)dev; m.a[1] = 0;
    int h = sys_call(dp, &m), r = h;
    if (h >= 0) {
        memset(&m, 0, sizeof m);
        m.type = DISK_FLUSH; m.a[0] = (u32)h;
        r = sys_call(dp, &m);
        if (r == -EOPNOTSUPP) r = 0;               /* nothing it holds back: what it took is on it */
    }
    if (r < 0) {
        dprintf(2, "eject: %s: its cache could not be flushed (%s): it is not safe to remove\n", dev, zstrerror(r) ? zstrerror(r) : "error");
        return 1;
    }
    if (bad) return 1;
    char on_c[ZC_MAX] = "";
    int col = zcolor_on(cmode) && zcolor(ZC_OK, on_c);
    dprintf(1, "%s%s: everything is written; it is safe to remove%s\n", col ? on_c : "", dev, col ? "\033[m" : "");
    return 0;
}
