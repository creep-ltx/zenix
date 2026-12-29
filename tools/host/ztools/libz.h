/* SPDX-License-Identifier: GPL-2.0-only */
/* tools/ztools-host-test.sh: the little of libz.h that display/ztools/{calcnum,pngw,mdr}.c use, from the PC's C library */
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
typedef unsigned int u32;
#define ZPATH_MAX 256
u32 zlocal(u32 t);                      /* user/ztz.c (HOST) */
u32 zutc(u32 l);
static inline const char *zstrerror(int e) { (void)e; return "error"; }
struct zled { char *b; int n, pos, max; };
enum { ZLED_MORE, ZLED_DONE, ZLED_CANCEL, ZLED_EOF, ZLED_OTHER, ZLED_FULL };
#define ZK_UP 300
#define ZK_DOWN 301
#define ZK_LEFT 302
#define ZK_RIGHT 303
#define ZK_SUP 304
#define ZK_SDOWN 305
#define ZK_SLEFT 306
#define ZK_SRIGHT 307
#define ZK_HELP 308
#define ZK_F1 310
#define ZK_CUP 320
#define ZK_CDOWN 321
#define ZK_CLEFT 322
#define ZK_CRIGHT 323
/* D71 12 (arcz.c, the archives): the system calls as the PC's POSIX calls */
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/time.h>
struct ustat { u32 ino, mode, size, mtime, uid, gid, links; };
static int zerrno;
static inline int zneg(int r) { if (r < 0) zerrno = errno; return r < 0 ? -errno : r; }
static inline int zstatc(int r, const struct stat *s, struct ustat *u)
{ if (r == 0) { memset(u, 0, sizeof *u); u->mode = s->st_mode; u->size = (u32)s->st_size; u->mtime = (u32)s->st_mtime; u->uid = s->st_uid; u->gid = s->st_gid; } return zneg(r); }
static inline int sys_open(const char *p, int f) { return zneg(open(p, f, 0644)); }
static inline int sys_close(int fd) { return zneg(close(fd)); }
static inline int sys_read(int fd, void *b, u32 n) { return zneg((int)read(fd, b, n)); }
static inline int sys_write(int fd, const void *b, u32 n) { return zneg((int)write(fd, b, n)); }
static inline int sys_lseek(int fd, int o, int w) { return zneg((int)lseek(fd, o, w)); }
static inline int sys_unlink(const char *p) { return zneg(unlink(p)); }
static inline int sys_rename(const char *a, const char *b) { return zneg(rename(a, b)); }
static inline int sys_mkdir(const char *p) { return zneg(mkdir(p, 0755)); }
static inline int sys_rmdir(const char *p) { return zneg(rmdir(p)); }
static inline int sys_chmod(const char *p, u32 m) { return zneg(chmod(p, m)); }
static inline int sys_chown(const char *p, u32 u, u32 g) { return zneg(chown(p, u, g)); }
static inline int zrealpath(const char *in, char *out, size_t cap) { char *r = realpath(in, 0); int ok = r && strlen(r) < cap; if (ok) strcpy(out, r); free(r); return ok ? 0 : -1; }
static inline int sys_utimes(const char *p, u32 t) { struct timeval v[2] = { { t, 0 }, { t, 0 } }; return zneg(utimes(p, v)); }
static inline int sys_fstat(int fd, struct ustat *u) { struct stat s; int r = fstat(fd, &s); return zstatc(r, &s, u); }
static inline int sys_stat(const char *p, struct ustat *u) { struct stat s; int r = stat(p, &s); return zstatc(r, &s, u); }
static inline int sys_lstat(const char *p, struct ustat *u) { struct stat s; int r = lstat(p, &s); return zstatc(r, &s, u); }
static inline int sys_getcwd(char *b, u32 n) { return getcwd(b, n) ? 0 : -errno; }
static inline const char *zwhy(const char *d) { (void)d; return strerror(zerrno); }
static inline char *path_join(const char *d, const char *n) { char *s = malloc(strlen(d) + strlen(n) + 2); if (s) sprintf(s, "%s/%s", d, n); return s; }
static inline void dir_free(char **v, int n) { for (int i = 0; i < n; i++) free(v[i]); free(v); }
static inline int dir_list(const char *p, char ***out)
{
    DIR *d = opendir(p);
    if (!d) { zerrno = errno; return -1; }
    char **v = 0; int n = 0; struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        v = realloc(v, (size_t)(n + 2) * sizeof *v);
        v[n++] = strdup(e->d_name);
    }
    closedir(d);
    if (!v) v = calloc(1, sizeof *v);
    *out = v;
    return n;
}
/* D127 (display/office/print.c) */
static inline char *zslurp(const char *p, u32 max, u32 *len)
{
    int fd = open(p, O_RDONLY);
    struct stat st;
    char *b = 0;
    if (fd < 0) { zerrno = errno; return 0; }
    if (!fstat(fd, &st) && (u32)st.st_size <= max && (b = (char *)malloc((size_t)st.st_size + 1))) {
        ssize_t k = read(fd, b, (size_t)st.st_size);
        b[k > 0 ? k : 0] = 0;
        if (len) *len = k > 0 ? (u32)k : 0;
    }
    close(fd);
    return b;
}
static inline int zext(const char *p, const char *e)     /* does the name end so (".jpg", in small letters)? capitals are the same */
{
    unsigned n = strlen(p), m = strlen(e);
    if (n <= m) return 0;
    for (p += n - m; *p; p++, e++)
        if ((*p >= 'A' && *p <= 'Z' ? *p + 32 : *p) != *e) return 0;
    return 1;
}
