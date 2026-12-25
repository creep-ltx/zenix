/* SPDX-License-Identifier: GPL-2.0-only */
#include "libz.h"
/* mv [-f] [-v] source... dest : rename. Only when the rename cannot be done because the target is on another
 * filesystem (EXDEV: another mount, or ext2 moving a directory to another parent) is the source copied and removed;
 * any other refusal (permission, a busy target) is reported and nothing is copied. */
static int o_v, same;                  /* same: the copy was refused as "the same file" (said once, D49 8) */
/* a file's copy buffer lives here, not in copy_tree(), which recurses once per directory level: 32 KB from the heap
 * (cp's reason: a write request costs 20 ms whatever its size), 1 KB of stack without memory */
static char *cbuf;
/* the copy keeps the owner when root may set it, and the set-id bits only then (audit 2026-12-24, the userland-15
 * review: root's mv of a user's tree to another disk made every file root's, a set-user-id one too) */
static void keep(const char *dst, const struct ustat *st)
{
    int own = (u32)sys_geteuid() == st->uid && (u32)sys_getgid() == st->gid ? 0 : sys_chown(dst, st->uid, st->gid);
    sys_chmod(dst, st->mode & (own < 0 ? 0777 : 07777)); sys_utimes(dst, st->mtime);
}
static int __attribute__((noinline)) copy_file(const char *src, const char *dst, const struct ustat *st)
{
    char small[1024];
    int in = sys_open(src, O_RDONLY);
    if (in >= 0 && same_file(in, dst)) { dprintf(2, "mv: '%s' and '%s' are the same file\n", src, dst); sys_close(in); same = 1; return -1; }   /* D49 8 */
    int out = in < 0 ? -1 : sys_open(dst, O_WRONLY | O_CREAT | O_TRUNC), bad = in < 0 || out < 0;
    if (!cbuf) cbuf = malloc(32768);
    char *b = cbuf ? cbuf : small; u32 bn = cbuf ? 32768 : sizeof small;
    int n; while (!bad && (n = sys_read(in, b, bn)) > 0) if (sys_write(out, b, (u32)n) != n) bad = 1;
    if (in >= 0) sys_close(in);
    if (out >= 0) sys_close(out);
    if (bad) { dprintf(2, "mv: %s: %s\n", src, zwhy("cannot copy")); return -1; }
    keep(dst, st); return 0;
}
/* a link is moved as a link, never followed: the old copy used stat, so a link became a copy of what it pointed at
 * (root moving a user's tree copied /etc/passwd's bytes for a planted link), and a link to a folder above never ended */
static int __attribute__((noinline)) copy_link(const char *src, const char *dst)
{
    char t[ZPATH_MAX]; int n = sys_readlink(src, t, sizeof t - 1);
    if (n < 0) return -1;
    t[n] = 0;
    return sys_symlink(t, dst) < 0 ? -1 : 0;
}
static int copy_tree(const char *src, const char *dst)
{
    struct ustat st; if (sys_lstat(src, &st) < 0) return -1;
    u32 t = st.mode & S_IFMT;
    if (t == S_IFLNK) return copy_link(src, dst);
    if (t == S_IFREG) return copy_file(src, dst, &st);
    if (t != S_IFDIR) { dprintf(2, "mv: %s: not a file, a directory or a link: it cannot go to another disk\n", src); return -1; }
    if (sys_mkdir(dst) < 0) return -1;
    char **names; int n = dir_list(src, &names);              /* heap, not stack: one level per directory */
    if (n < 0) { dprintf(2, "mv: %s: %s\n", src, zwhy("cannot read")); return -1; }
    int r = 0;
    for (int i = 0; i < n && !r; i++) {
        char *s2 = path_join(src, names[i]), *d2 = s2 ? path_join(dst, names[i]) : 0;
        if (!d2) { dprintf(2, "mv: %s/%s: %s\n", s2 ? dst : src, names[i], zwhy("cannot copy")); r = -1; }
        else r = copy_tree(s2, d2);
        free(s2); free(d2);
    }
    dir_free(names, n);
    if (!r) keep(dst, &st);
    return r;
}
static int remove_tree(const char *p)
{
    struct ustat st; if (sys_lstat(p, &st) < 0) return -1;
    if ((st.mode & S_IFMT) != S_IFDIR) return sys_unlink(p);
    char **names; int n = dir_list(p, &names);                /* heap, not stack: one level per directory */
    if (n < 0) { dprintf(2, "mv: %s: %s\n", p, zwhy("cannot read")); return -1; }   /* the copy is made; this stays too */
    for (int i = 0; i < n; i++) {
        char *c = path_join(p, names[i]);
        if (c) remove_tree(c); else dprintf(2, "mv: %s/%s: %s\n", p, names[i], zwhy("cannot remove"));
        free(c);
    }
    dir_free(names, n);
    return sys_rmdir(p);
}
static const char USAGE[] = "usage: mv [-fv] source... dest\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int i = 1, rc = 0;
    for (; zisopt(argc, argv, &i, USAGE); i++) for (const char *p = argv[i] + 1; *p; p++) { if (*p == 'v') o_v = 1; else if (*p != 'f') { zbadch(*p, USAGE); } }
    int n = argc - i;
    if (n < 2) zusage(USAGE);
    const char *dest = argv[argc - 1]; struct ustat dt;
    int todir = sys_stat(dest, &dt) == 0 && (dt.mode & S_IFMT) == S_IFDIR;
    if (n > 2 && !todir) { dprintf(2, "mv: %s: not a directory\n", dest); return 2; }
    for (; i < argc - 1; i++) {
        char *target;
        if (todir) { const char *b = strrchr(argv[i], '/'); b = b && b[1] ? b + 1 : argv[i]; target = path_join(dest, b); }
        else target = strdup(dest);
        if (!target) { dprintf(2, "mv: %s: %s\n", argv[i], zwhy("cannot move")); rc = 1; continue; }
        int r = sys_rename(argv[i], target);
        if (r == -EXDEV) {
            same = 0;
            if (copy_tree(argv[i], target) < 0 || remove_tree(argv[i]) < 0) { if (!same) dprintf(2, "mv: cannot move %s to %s: %s\n", argv[i], target, zwhy("copy failed")); rc = 1; free(target); continue; }
        } else if (r < 0) {
            dprintf(2, "mv: cannot move %s to %s: %s\n", argv[i], target, zwhy("failed")); rc = 1; free(target); continue;
        }
        if (o_v) dprintf(1, "'%s' -> '%s'\n", argv[i], target);
        free(target);
    }
    return rc;
}
