/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* ext2 definitions shared by the filesystem server (user mode) and the kernel.
 * Needs u8/u16/u32 from the including file. */

#include "fsperm.h"                 /* the permission rules shared by every filesystem server */

#define S_IFMT  0170000
#define S_IFDIR 0040000
#define S_IFREG 0100000
#define S_IFLNK 0120000
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)
#define S_ISREG(m) (((m) & S_IFMT) == S_IFREG)
#define S_ISLNK(m) (((m) & S_IFMT) == S_IFLNK)
struct inode {
    u32 ino, size, mtime, nblocks, block[15];
    u32 flags, acl, size_high;          /* i_flags, i_file_acl (extended-attribute block), i_size_high of a regular file */
    u16 mode, uid, gid, links;
};
#ifndef USYS_STRUCTS
struct udirent {                /* returned by SYS_readdir */
    u32 ino;
    u32 type;
    char name[64];
};
struct ustat {                  /* returned by SYS_stat / SYS_fstat */
    u32 ino, mode, size, mtime;
    u32 uid, gid, links;
};
#endif
int ext2_probe(void);        /* does the open device hold an ext2 filesystem? */
int ext2_mount(void);        /* needs fs_blk_read/fs_blk_write from the environment; = ext2_mount_as(EXT2_RW) */
#define EXT2_ANY 0           /* mount read-only when the volume needs it (journal, unknown read-only features, errors) */
#define EXT2_RW  1           /* the volume must be writable (the root, fsck): otherwise it is refused */
int ext2_mount_as(int mode); /* 0, or -1 (refused: ext2_why says why) */
extern int ext2_readonly;    /* the mounted volume is read-only: writes fail with -30 (EROFS) */
extern const char *ext2_why; /* why the last mount was refused or read-only */
extern int ext2_clean;       /* the superblock's state bit 0 ("cleanly unmounted") at the mount (DESIGN D17) */
extern u32 ext2_cache_bytes; /* the block cache's size (set before the mount; 0: 48 blocks): fsd, by memory (D18) */
extern u32 ext2_dev_sectors; /* the device's size in sectors (set before the mount; 0: not known): a superblock that
                              * claims more is refused (audit 2026-12-24 FS-01/FS-03) */
extern int ext2_lazy;        /* set by a server (audit 2026-12-24 FS-06): bitmaps and a file's blocks of block numbers are
                              * written once a request (ext2_end), the free counts at a quiet moment (ext2_sync) */
int ext2_end(void);          /* the end of a request: 0 or -EIO */
int ext2_sync(void);         /* everything the cache still holds back: 0 or -EIO */
extern int ext2_guard;       /* set by a server: once damage is met the volume is read-only (FS-01); fsck leaves it 0 */
extern u32 ext2_ndamage;     /* damage met since the mount ("ext2: damaged: ..."): fsd then keeps it marked (D17) */
extern int (*ext2_busy)(u32 ino);   /* set by the server: is the inode open? Its deletion then waits for ext2_release */
int ext2_mark_unclean(void); /* clear the "cleanly unmounted" state bit (a restart after a crash mid-request, D11) */
int ext2_set_clean(int clean); /* FS_MARK (D15): the clean bit set or cleared; the bit before (1 clean), or -EROFS/-EIO */
int ext2_release(u32 ino);   /* the last close of an inode that lost its last name while open: free it now */
int ext2_iget(u32 ino, struct inode *out);
u32 ext2_bmap(const struct inode *in, u32 n);
int ext2_runs(const struct inode *in, u32 first, u32 *r, u32 n);   /* D29 16.23: FS_BMAP's runs, device sectors */
int ext2_read(const struct inode *in, u32 off, void *dst, u32 n);
int ext2_readdir(const struct inode *dir, u32 *cookie, struct udirent *out);
int ext2_istat(u32 ino, struct inode *out);   /* D49: only the numbers a stat shows (ino .. links) */
extern int ext2_iget_ahead;             /* D49: set, ext2_iget reads an uncached inode table block with the next ones */
int ext2_lookup(const struct inode *dir, const char *name, u32 len, u32 *ino);
int ext2_namei(const char *path, u32 cwd, struct inode *out, int depth);
int ext2_iput(const struct inode *in);
int ext2_write(struct inode *in, u32 off, const void *src, u32 n);
int ext2_truncate(struct inode *in);
int ext2_namei_parent(const char *path, u32 cwd, struct inode *dir, char *name);
int ext2_create(struct inode *dir, const char *name, struct inode *out);
int ext2_mkdir(struct inode *dir, const char *name);
int ext2_unlink(struct inode *dir, const char *name);
int ext2_rmdir(struct inode *dir, const char *name);
int ext2_rename(struct inode *od, const char *on, struct inode *nd, const char *nn);

int ext2_link(struct inode *dir, const char *name, u32 ino);
int ext2_statfs(u32 *bs, u32 *blocks, u32 *bfree, u32 *files, u32 *ffree);
int ext2_namei_ex(const char *path, u32 cwd, struct inode *out, int depth, int follow_last);
int ext2_readlink(const struct inode *in, char *buf, u32 max);
extern int ext2_stoplinks;                  /* DESIGN D26: stop at the first link of an absolute path (-FS_LINKED) */
extern const char *ext2_lk_path;            /* ... and where: the path walked, the link's name [s, e), its inode */
extern u32 ext2_lk_s, ext2_lk_e, ext2_lk_ino;
int ext2_chmod(u32 ino, u32 mode);
int ext2_chown(u32 ino, u32 uid, u32 gid);
int ext2_access(const struct inode *in, int want);
extern u32 ext2_uid, ext2_gid, ext2_umask;
extern u32 ext2_ngroups;                /* the caller's supplementary groups (fsproto.h UMSG_GROUPS) */
extern u16 ext2_groups[];
extern int ext2_enforce, ext2_denied;
int ext2_utimes(u32 ino, u32 t);
int ext2_hardlink(struct inode *dir, const char *name, u32 ino);
int ext2_symlink(struct inode *dir, const char *name, const char *target);
