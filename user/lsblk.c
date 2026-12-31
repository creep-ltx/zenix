/* SPDX-License-Identifier: GPL-2.0-only */
/* lsblk [DEVICE...]: the disks and their partitions as a tree, with size, filesystem, label and where each is mounted. What the
 * disk server lists (DISK_LISTSZ) and the kernel's mounts (SYS_mountinfo), nothing is opened: anyone may run it.
 * docs/man/lsblk.txt */
#include "libz.h"
#include "../kernel/diskproto.h"
#include "ptype.h"

static const char USAGE[] = "usage: lsblk [DEVICE...]\n";
static struct diskinfo *d;
static int n;

/* is p a partition of the disk (a name and "p" and a number)? */
static int part_of(const char *p, const char *disk)
{
    u32 l = strlen(disk);
    return !strncmp(p, disk, l) && p[l] == 'p' && p[l + 1] >= '0' && p[l + 1] <= '9';
}
/* the disk that entry i is a partition of, or -1 */
static int parent(int i)
{
    for (int k = 0; k < n; k++)
        if (part_of(d[i].name, d[k].name))
            return k;
    return -1;
}

static const char *size(u32 sec)
{
    static char b[16];
    if (sec < 2048)
        snprintf(b, sizeof b, "%u KB", sec / 2);
    else if (sec < 2048u * 1024)
        snprintf(b, sizeof b, "%u MB", sec / 2048);
    else        /* tenths of a GB (2^21 sectors), cut off */
        snprintf(b, sizeof b, "%u.%u GB", sec >> 21, (sec & 0x1FFFFF) * 10 >> 21);
    return b;
}

/* a type no filesystem of ours goes with: an Amiga's as HDToolBox writes it (SFS\0), a PC's by its name or number */
static const char *other(u32 t)
{
    static char b[12];
    if (!t)
        return "";
    if (t == 0x52444200u)       /* (diskd: an RDB inside a PC partition of type 76, Emu68's way) */
        return "rdb";
    if (t >> 8 == 0x4D4252) {
        t &= 0xFF;
        if (t == 7 || t == 0x82 || t == 0x83)
            return t == 7 ? "exfat/ntfs" : t == 0x82 ? "linux-swap" : "linux";
        snprintf(b, sizeof b, "0x%02x", t);
        return b;
    }
    for (int i = 0; i < 3; i++) {
        u32 c = t >> (24 - 8 * i) & 0xFF;
        b[i] = c > 32 && c < 127 ? (char)c : '?';
    }
    snprintf(b + 3, sizeof b - 3, "\\%u", t & 0xFF);
    return b;
}

/* one line; tree: what stands before the name, two columns wide, "" for a disk */
static void row(const struct diskinfo *p, const char *tree)
{
    struct umountinfo mi;
    int on = 0;
    for (u32 i = 0; !on && sys_mountinfo(i, &mi) == 0; i++)
        on = !strcmp(mi.dev, p->name);
    const char *t = on && mi.type[0] ? mi.type : ptype_fs(p->dostype);
    dprintf(1, "%s%-*s %8s  %-10s %-12s %s\n", tree, *tree ? 10 : 12, p->name, size(p->sectors), t ? t : other(p->dostype), p->label,
            on ? mi.path : p->mounted ? "(in use)" : "");
}

static void disk(int k)
{
    int left = 0, tty = sys_isatty(1) > 0;
    row(&d[k], "");
    for (int i = 0; i < n; i++)
        left += parent(i) == k;
    for (int i = 0; i < n; i++)
        if (parent(i) == k)
            row(&d[i], --left ? (tty ? "\u251c\u2500" : "|-") : tty ? "\u2514\u2500" : "`-");
}

int main(int argc, char **argv)
{
    zoperands(&argc, &argv, USAGE);
    int port = sys_port_find("disk"), room = 0, bad = 0;
    for (;; n++) {
        struct umsg m;
        if (n == room) {
            struct diskinfo *q = realloc(d, (u32)(room += 16) * sizeof *d);
            if (!q) {
                dprintf(2, "lsblk: no memory\n");
                return 1;
            }
            d = q;
        }
        memset(&d[n], 0, sizeof *d);
        m.type = DISK_LISTSZ; m.a[0] = (u32)n; m.a[1] = (u32)&d[n]; m.a[2] = sizeof *d;
        if (sys_call(port, &m) != 0)
            break;
    }
    if (!n) {
        dprintf(2, "lsblk: the disk server lists nothing\n");
        return 1;
    }
    dprintf(1, "%-12s %8s  %-10s %-12s %s\n", "NAME", "SIZE", "TYPE", "LABEL", "MOUNTED ON");
    if (argc < 2) {
        for (int i = 0; i < n; i++)
            if (parent(i) < 0)
                disk(i);
        return 0;
    }
    for (int a = 1; a < argc; a++) {
        const char *w = strncmp(argv[a], "/dev/", 5) ? argv[a] : argv[a] + 5;
        int i = 0;
        while (i < n && strcmp(d[i].name, w))
            i++;
        if (i == n)
            dprintf(2, "lsblk: %s: no such device\n", argv[a]), bad = 1;
        else if (parent(i) < 0)
            disk(i);
        else
            row(&d[i], "");
    }
    return bad;
}
