/* SPDX-License-Identifier: GPL-2.0-only */
#include "libz.h"
/* rm [-f] [-r] [-v] file... : remove files; -r removes directories and what is in them */
static int o_f, o_r, o_v, rc;
/* an operand rm never removes: `.` and `..` as the last name (POSIX; `rm -r ..` in /tmp/d emptied /tmp, audit 2026-12-24
 * userland-16), and a directory that is the root (GNU's --preserve-root); -f does not silence it */
static int refused(const char *path, int isdir)
{
    u32 n = strlen(path);
    while (n > 1 && path[n - 1] == '/') n--;
    const char *b = path + n;
    while (b > path && b[-1] != '/') b--;
    u32 bl = (u32)(path + n - b);
    if (b[0] == '.' && (bl == 1 || (bl == 2 && b[1] == '.'))) { dprintf(2, "rm: %s: . and .. are never removed\n", path); return 1; }
    char real[ZPATH_MAX];
    if (isdir && zrealpath(path, real, sizeof real) == 0 && !strcmp(real, "/")) { dprintf(2, "rm: %s: the root directory is never removed\n", path); return 1; }
    return 0;
}
static void rmtree(const char *path, int top)
{
    struct ustat st;
    if (top && refused(path, 0)) { rc = 1; return; }
    int le = sys_lstat(path, &st);
    if (le == -ENOENT) { if (!o_f) { dprintf(2, "rm: %s: %s\n", path, zstrerror(le)); rc = 1; } return; }
    if (le < 0) { dprintf(2, "rm: %s: %s\n", path, zstrerror(le)); rc = 1; return; }  /* there but out of reach: -f hides only "not there" */
    if ((st.mode & S_IFMT) == S_IFDIR) {
        if (!o_r) { dprintf(2, "rm: %s: is a directory (use -r)\n", path); rc = 1; return; }
        if (top && refused(path, 1)) { rc = 1; return; }
        char **names; int n = dir_list(path, &names);         /* heap, not stack: one level per directory */
        if (n < 0) { dprintf(2, "rm: %s: %s\n", path, zwhy("cannot read")); rc = 1; return; }   /* not all its names known: it stays, and says why */
        for (int i = 0; i < n; i++) {
            char *c = path_join(path, names[i]);
            if (c) rmtree(c, 0); else { dprintf(2, "rm: %s/%s: %s\n", path, names[i], zwhy("cannot remove")); rc = 1; }
            free(c);
        }
        dir_free(names, n);
        if (sys_rmdir(path) < 0) { dprintf(2, "rm: %s: %s\n", path, zwhy("cannot remove")); rc = 1; } else if (o_v) dprintf(1, "removed directory '%s'\n", path);
    } else {
        if (sys_unlink(path) < 0) { dprintf(2, "rm: %s: %s\n", path, zwhy("cannot remove")); rc = 1; } else if (o_v) dprintf(1, "removed '%s'\n", path);
    }
}
static const char USAGE[] = "usage: rm [-frv] file...\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int i = 1;
    for (; zisopt(argc, argv, &i, USAGE); i++) {
        for (const char *p = argv[i] + 1; *p; p++) { if (*p == 'f') o_f = 1; else if (*p == 'r' || *p == 'R') o_r = 1; else if (*p == 'v') o_v = 1; else zbadch(*p, USAGE); }
    }
    if (i >= argc) { if (!o_f) zusage(USAGE); return 0; }
    for (; i < argc; i++) rmtree(argv[i], 1);
    return rc;
}
