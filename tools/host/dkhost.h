/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* user/zine/disks.c on the PC (tools/adf-host-test.py): the libz and system-call pieces it uses */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/time.h>
typedef unsigned u32;
typedef unsigned char u8;
struct ustat { u32 mode, size; };
#define E(r) ({ int r_ = (int)(r); r_ < 0 ? -errno : r_; })
static inline int sys_open(const char *p, int f) { return E(open(p, f, 0600)); }
static inline int sys_close(int f) { return close(f); }
static inline int sys_read(int f, void *b, u32 n) { return E(read(f, b, n)); }
static inline int sys_write(int f, const void *b, u32 n) { return E(write(f, b, n)); }
static inline int sys_lseek(int f, int o, int w) { return E(lseek(f, o, w)); }
static inline int sys_mkdir(const char *p) { return E(mkdir(p, 0755)); }
static inline int sys_rmdir(const char *p) { return E(rmdir(p)); }
static inline int sys_rename(const char *a, const char *b) { return E(rename(a, b)); }
static inline int sys_unlink(const char *p) { return E(unlink(p)); }
static inline int sys_chmod(const char *p, u32 m) { return E(chmod(p, m)); }
static inline int dk_st(int r, struct stat *s, struct ustat *u) { u->mode = s->st_mode, u->size = (u32)s->st_size; return E(r); }
static inline int sys_fstat(int f, struct ustat *u) { struct stat s = { 0 }; return dk_st(fstat(f, &s), &s, u); }
static inline int sys_lstat(const char *p, struct ustat *u) { struct stat s = { 0 }; return dk_st(lstat(p, &s), &s, u); }
static inline int sys_utimes(const char *p, u32 t) { struct timeval v[2] = { { t, 0 }, { t, 0 } }; return E(utimes(p, v)); }
static inline u32 zutc(u32 l) { return l; }
static inline const char *zstrerror(int e) { return strerror(e < 0 ? -e : e); }
static inline const char *zwhy(const char *d) { (void)d; return strerror(errno); }
static inline char *path_join(const char *a, const char *b) { char *p; return asprintf(&p, "%s/%s", a, b) < 0 ? 0 : p; }
static inline int dir_list(const char *p, char ***nm)
{
    DIR *d = opendir(p);
    int n = 0;
    *nm = 0;
    for (struct dirent *e; d && (e = readdir(d)); )
        if (strcmp(e->d_name, ".") && strcmp(e->d_name, ".."))
            *nm = realloc(*nm, (n + 1) * sizeof **nm), (*nm)[n++] = strdup(e->d_name);
    if (d)
        closedir(d);
    return d ? n : -1;
}
static inline void dir_free(char **nm, int n) { while (n > 0) free(nm[--n]); free(nm); }
