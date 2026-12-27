/* SPDX-License-Identifier: GPL-2.0-only */
#include "libz.h"
static const char USAGE[] = "usage: stat file...\n";
/* stat file...: inode, mode, links, size, time (local, and the seconds since 1970) */
int main(int argc, char **argv)
{
    zoperands(&argc, &argv, USAGE);
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        struct ustat st;
        { int e = sys_stat(argv[i], &st); if (e < 0) { dprintf(2, "stat: %s: %s\n", argv[i], zstrerror(e) ? zstrerror(e) : "cannot stat"); rc = 1; continue; } }
        const char *t = (st.mode & S_IFMT) == S_IFDIR ? "directory" : (st.mode & S_IFMT) == S_IFLNK ? "symbolic link" :
            (st.mode & S_IFMT) == S_IFCHR ? "character device" : "regular file";
        struct zdt d;
        zldate(st.mtime, &d);
        dprintf(1, "  File: %s\n  Size: %u  Type: %s\n Inode: %u  Links: %u  Mode: %04o  Uid: %u  Gid: %u\nModify: %04d-%02d-%02d %02d:%02d:%02d %s (%u)\n",
               argv[i], st.size, t, st.ino, st.links, st.mode & 07777, st.uid, st.gid,
               d.year, d.mon, d.day, d.hour, d.min, d.sec, zlzone(st.mtime), st.mtime);
    }
    return rc;
}
