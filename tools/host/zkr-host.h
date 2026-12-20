/* SPDX-License-Identifier: GPL-2.0-only */
/* user/zkr.c's file part on the PC (tools/host/keyring-test.sh): Zenix's system calls as POSIX calls, the request part
 * answered "no keyring service". Errors are -errno (Linux's numbers are Zenix's: kernel/errno.h). */
#pragma once
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

typedef unsigned int u32;
#define ZPATH_MAX 256
struct ustat { u32 ino, mode, size, mtime, uid, gid, links; };
struct ustat2 { u32 ino, mode, size, mtime, uid, gid, links, dev; };
static inline int h_r(int r) { return r < 0 ? -errno : r; }
static inline void h_st(const struct stat *s, struct ustat2 *u)
{
    u->ino = (u32)s->st_ino; u->mode = s->st_mode; u->size = (u32)s->st_size; u->mtime = (u32)s->st_mtime;
    u->uid = s->st_uid; u->gid = s->st_gid; u->links = (u32)s->st_nlink; u->dev = (u32)s->st_dev;
}
static inline int sys_lstat2(const char *p, struct ustat2 *u) { struct stat s; int r = h_r(lstat(p, &s)); if (!r) h_st(&s, u); return r; }
static inline int sys_fstat2(int fd, struct ustat2 *u) { struct stat s; int r = h_r(fstat(fd, &s)); if (!r) h_st(&s, u); return r; }
static inline int sys_lstat(const char *p, struct ustat *u) { struct ustat2 v; int r = sys_lstat2(p, &v); if (!r) memcpy(u, &v, sizeof *u); return r; }
/* the flags zkr.c uses are POSIX's names here: the same meaning */
static inline int sys_open(const char *p, int fl) { return h_r(open(p, fl, 0644)); }
static inline int sys_read(int fd, void *b, u32 n) { return h_r((int)read(fd, b, n)); }
static inline int sys_write(int fd, const void *b, u32 n) { return h_r((int)write(fd, b, n)); }
static inline int sys_close(int fd) { return h_r(close(fd)); }
static inline int sys_unlink(const char *p) { return h_r(unlink(p)); }
static inline int sys_rename(const char *a, const char *b) { return h_r(rename(a, b)); }
static inline int sys_mkdir(const char *p) { return h_r(mkdir(p, 0755)); }
static inline int sys_chmod(const char *p, u32 m) { return h_r(chmod(p, m)); }
static inline int sys_getpid(void) { return (int)getpid(); }
static inline int sys_geteuid(void) { return (int)geteuid(); }
static inline u32 sys_time(void) { return (u32)time(0); }
static inline void sys_sleep(u32 ticks) { usleep(ticks * 10000u); }
static inline const char *zstrerror(int e) { return strerror(-e); }
/* the requests: no keyring service on the PC */
struct umsg { int result; u32 type; u32 a[4]; };
struct ucallbuf { u32 addr, len, flags; };
struct ucalldecl { u32 n; struct ucallbuf b[4]; };
#define CALLB_RD 1
#define CALLB_WR 2
static inline int sys_port_find(const char *n) { (void)n; return -ENOENT; }
static inline int sys_callv(int port, struct umsg *m, struct ucalldecl *d) { (void)port; (void)m; (void)d; return -ENOENT; }
/* the store's file part, not static here (zkr.c's ZKR_FILE) */
unsigned char *zkr_store_read(const char *home, int uid, u32 *len, int *err);
int zkr_lock_take(void);
void zkr_lock_drop(void);
int zkr_store_write(const unsigned char *b, u32 n);
int zkr_keep_old(char *old, int room);
int zkr_keep_v1(const unsigned char *b, u32 n);
