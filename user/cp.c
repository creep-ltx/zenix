/* SPDX-License-Identifier: GPL-2.0-only */
#include "libz.h"
/* cp [-r] [-f] [-p] [-v] source... dest   (dest a directory when there are several sources) */
static int o_r, o_f, o_p, o_v, rc;
/* the copy buffer: 32 KB from the heap, once (a write request to a file costs about 20 ms whatever its size: 1 KB at a
 * time made 100 KB take 7.1 s on a stock A1200, audit 2026-12-24 userland-12); 1 KB of stack when there is no memory */
static char *cbuf; static u32 cbufn;
/* -p for dst: the times, the owner when root may set it, and the mode: without the set-id bits unless the owner was
 * kept too (root's `cp -rp` of a user's tree must not make the user's set-user-id file root's; GNU does the same) */
static void keep(const char *dst, const struct ustat *st)
{
    int own = (u32)sys_geteuid() == st->uid && (u32)sys_getgid() == st->gid ? 0 : sys_chown(dst, st->uid, st->gid);
    sys_chmod(dst, st->mode & (own < 0 ? 0777 : 07777));
    sys_utimes(dst, st->mtime);
}
static int __attribute__((noinline)) copy_file(const char *src, const char *dst, const struct ustat *st)   /* not in the recursion */
{
    char small[1024];
    int in = sys_open(src, O_RDONLY); if (in < 0) { dprintf(2, "cp: %s: %s\n", src, zwhy("cannot open")); return 1; }
    if (same_file(in, dst)) { dprintf(2, "cp: '%s' and '%s' are the same file\n", src, dst); sys_close(in); return 1; }   /* D49 8 */
    int out = sys_open(dst, O_WRONLY | O_CREAT | O_TRUNC);
    if (out < 0) { dprintf(2, "cp: %s: %s\n", dst, zwhy("cannot write")); sys_close(in); return 1; }
    if (!cbuf && (cbuf = malloc(32768))) cbufn = 32768;
    char *b = cbuf ? cbuf : small; u32 bn = cbuf ? cbufn : sizeof small; int n, bad = 0;
    while ((n = sys_read(in, b, bn)) > 0) if (sys_write(out, b, (u32)n) != n) { dprintf(2, "cp: write failed (disk full?)\n"); bad = 1; break; }
    sys_close(in); sys_close(out);
    if (o_p) keep(dst, st);
    if (o_v && !bad) dprintf(1, "'%s' -> '%s'\n", src, dst);
    return bad;
}
/* a symbolic link in a tree copied with -r is copied as a link, never followed (GNU's -r; audit 2026-12-24, the
 * userland-15 review: the old walk used stat, so root's `cp -r` of a user's tree copied whatever the user's links
 * pointed at, and a link to a directory above was walked until the path was too long) */
static int __attribute__((noinline)) copy_link(const char *src, const char *dst)
{
    char t[ZPATH_MAX]; int n = sys_readlink(src, t, sizeof t - 1);
    if (n < 0) { dprintf(2, "cp: %s: %s\n", src, zwhy("cannot read the link")); return 1; }
    t[n] = 0;
    struct ustat dt;
    if (sys_lstat(dst, &dt) == 0 && (dt.mode & S_IFMT) != S_IFDIR) sys_unlink(dst);
    if (sys_symlink(t, dst) < 0) { dprintf(2, "cp: %s: %s\n", dst, zwhy("cannot link")); return 1; }
    if (o_v) dprintf(1, "'%s' -> '%s'\n", src, dst);
    return 0;
}
/* dst is src or lies inside it (`cp -r a a/b` would copy its own copy until the path is too long) */
static int __attribute__((noinline)) inside(const char *src, const char *dst)
{
    char a[ZPATH_MAX], b[ZPATH_MAX], d[ZPATH_MAX];
    u32 dl = strlen(dst);
    if (dl >= sizeof d || zrealpath(src, a, sizeof a) < 0) return 0;
    memcpy(d, dst, dl + 1);
    while (zrealpath(d, b, sizeof b) < 0) {              /* (dst may not exist yet: its nearest folder that does) */
        char *s = strrchr(d, '/');
        if (!s) { if (zrealpath(".", b, sizeof b) < 0) return 0; break; }
        if (s == d) { strcpy(b, "/"); break; }
        *s = 0;
    }
    u32 al = strlen(a);
    return !strncmp(a, b, al) && (b[al] == '/' || !b[al] || al == 1);
}
static void copy_path(const char *src, const char *dst, int top)
{
    struct ustat st;
    int e = o_r ? sys_lstat(src, &st) : sys_stat(src, &st);
    if (e < 0) { dprintf(2, "cp: %s: %s\n", src, zstrerror(e)); rc = 1; return; }
    u32 t = st.mode & S_IFMT;
    if (t == S_IFLNK) { if (copy_link(src, dst)) rc = 1; return; }
    if (t == S_IFDIR) {
        if (!o_r) { dprintf(2, "cp: %s: is a directory (use -r)\n", src); rc = 1; return; }
        if (top && inside(src, dst)) { dprintf(2, "cp: %s: cannot be copied into itself (%s)\n", src, dst); rc = 1; return; }
        struct ustat dt;
        if (sys_stat(dst, &dt) < 0 && sys_mkdir(dst) < 0) { dprintf(2, "cp: %s: %s\n", dst, zwhy("cannot create")); rc = 1; return; }
        char **names; int n = dir_list(src, &names);          /* heap, not stack: one level per directory */
        if (n < 0) { dprintf(2, "cp: %s: %s\n", src, zwhy("cannot read")); rc = 1; return; }
        for (int i = 0; i < n; i++) {
            char *s2 = path_join(src, names[i]), *d2 = s2 ? path_join(dst, names[i]) : 0;
            if (d2) copy_path(s2, d2, 0);
            else { dprintf(2, "cp: %s/%s: %s\n", s2 ? dst : src, names[i], zwhy("cannot copy")); rc = 1; }
            free(s2); free(d2);
        }
        dir_free(names, n);
        if (o_p) keep(dst, &st);        /* (after its names: a read-only directory can still be filled) */
        return;
    }
    if (o_r && t != S_IFREG) { dprintf(2, "cp: %s: not a file, a directory or a link: left out\n", src); rc = 1; return; }
    if (copy_file(src, dst, &st)) rc = 1;
}
static const char USAGE[] = "usage: cp [-rfpv] source... dest\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int i = 1;
    for (; zisopt(argc, argv, &i, USAGE); i++) for (const char *p = argv[i] + 1; *p; p++) { if (*p == 'r' || *p == 'R') o_r = 1; else if (*p == 'f') o_f = 1; else if (*p == 'p') o_p = 1; else if (*p == 'v') o_v = 1; else zbadch(*p, USAGE); }
    int n = argc - i;
    if (n < 2) zusage(USAGE);
    const char *dest = argv[argc - 1]; struct ustat dt;
    int todir = sys_stat(dest, &dt) == 0 && (dt.mode & S_IFMT) == S_IFDIR;
    if (n > 2 && !todir) { dprintf(2, "cp: %s: not a directory\n", dest); return 2; }
    for (; i < argc - 1; i++) {
        char *target;
        if (todir) { const char *b = strrchr(argv[i], '/'); b = b && b[1] ? b + 1 : argv[i]; target = path_join(dest, b); }
        else target = strdup(dest);
        if (!target) { dprintf(2, "cp: %s: %s\n", argv[i], zwhy("cannot copy")); rc = 1; continue; }
        copy_path(argv[i], target, 1);
        free(target);
    }
    return rc;
}
