/* SPDX-License-Identifier: GPL-2.0-only */
/* Sets of disk images: a floppy's files unpacked into a folder (disks.h; docs/d138-adf.md 8.3). The reader is Ahiru's
 * (ports/ahiru/upstream/core/adf.c). A disk is somebody else's data: its names, links, depth, number of entries and bytes
 * are bounded here, and nothing is made outside dir. Built into the prefix tool, and on the PC for its test. */
#ifdef DKHOST
#include "../../tools/host/dkhost.h"
#else
#include "libz.h"
typedef unsigned char u8;
#endif
#include "disks.h"
#include "adf.h"

#define EPOCH78 252460800u              /* 1978-01-01 in Unix seconds */

void *arc_alloc(unsigned long n)
{
    void *p = malloc(n ? n : 1);
    if (p)
        memset(p, 0, n);
    return p;
}
void arc_free(void *p) { free(p); }

static u32 image_size(int fd)
{
    struct ustat st;
    return !sys_fstat(fd, &st) && (st.mode & S_IFMT) == S_IFREG && (st.size == 901120 || st.size == 1802240) ? st.size : 0;
}
int dk_image(const char *path)
{
    int fd = sys_open(path, O_RDONLY), r = fd >= 0 && image_size(fd) != 0;
    if (fd >= 0)
        sys_close(fd);
    return r;
}

static long rd(void *ctx, unsigned long off, void *buf, long n)
{
    int fd = *(int *)ctx;
    long got = 0, k;
    if (sys_lseek(fd, (int)off, 0) != (int)off)
        return -1;
    while (got < n && (k = sys_read(fd, (char *)buf + got, (u32)(n - got))) > 0)
        got += k;
    return got;
}

/* one unpacking. path: where on Zenix's disk, apath: where on the image */
struct up {
    struct adfvol v;
    const char *image;
    u32 left, ents;                     /* bytes and entries that may still come */
    int fd, err;                        /* the file being written; Zenix's error (0: the image's own) */
    int hurt;                           /* damaged: something was left out for it */
    char path[1024], apath[DK_DEPTH * 256];
};
struct ent { struct ent *next; u32 prot, time; u8 dir; char name[]; };
struct dirlist { struct up *u; struct ent *first, **last; int nomem; };

static void skip(struct up *u, const char *name, const char *why)
{
    dprintf(2, "zine: %s: %s%s%s left out: %s\n", u->image, u->apath, u->apath[0] ? "/" : "", name, why);
}
/* a Latin-1 name in UTF-8: its length, or 0 when it is no name for a file here */
static u32 name8(const char *s, char *o)
{
    char *b = o;
    if (!*s || (s[0] == '.' && (!s[1] || (s[1] == '.' && !s[2]))))
        return 0;
    for (; *s; s++) {
        u8 c = (u8)*s;
        if (c < 32 || (c >= 127 && c < 160) || c == '/' || c == ':')
            return 0;
        if (c < 128)
            *o++ = (char)c;
        else
            *o++ = (char)(0xC0 | c >> 6), *o++ = (char)(0x80 | (c & 0x3F));
    }
    *o = 0;
    return (u32)(o - b);
}
static int addent(void *ctx, const struct arcent *e)
{
    struct dirlist *l = ctx;
    struct up *u = l->u;
    char n8[520];
    if (e->method == ADF_SLINK || (e->method == ADF_HLINK && e->isdir))
        return skip(u, e->name, "a link"), 1;
    if (!name8(e->name, n8))
        return skip(u, "a file", "its name cannot be used"), 1;
    if (!u->ents) {
        l->nomem = 2;
        return 0;
    }
    u->ents--;
    struct ent *n = malloc(sizeof *n + strlen(e->name) + 1);
    if (!n) {
        l->nomem = 1;
        return 0;
    }
    n->next = 0, n->dir = e->isdir, n->prot = (u32)e->prot;
    n->time = e->days >= 0 && e->days < 40000 && e->mins >= 0 && e->mins < 1440 && e->ticks >= 0 && e->ticks < 3000 ?
        EPOCH78 + (u32)e->days * 86400 + (u32)e->mins * 60 + (u32)e->ticks / 50 : 0;
    strcpy(n->name, e->name);
    *l->last = n;
    l->last = &n->next;
    return 1;
}
static int put(void *ctx, const void *buf, long n)
{
    struct up *u = ctx;
    if ((u32)n > u->left)               /* (many files may name the same blocks: 880 KB would make gigabytes) */
        return 0;
    u->left -= (u32)n;
    for (long at = 0, w; at < n; at += w)
        if ((w = sys_write(u->fd, (const char *)buf + at, (u32)(n - at))) <= 0) {
            u->err = w ? (int)w : -ENOSPC;
            return 0;
        }
    return 1;
}
/* the folder u->apath into u->path (both there): 0, or an ARC_ code (u->err: Zenix's own) */
static int folder(struct up *u, int depth)
{
    struct dirlist l = { u, 0, &l.first, 0 };
    int r = adf_list(&u->v, u->apath, addent, &l);
    if (l.nomem)
        r = l.nomem == 1 ? ARC_ENOMEM : ARC_ESTOP;
    int bad = r == ARC_ECORRUPT && depth ? (r = 0, ARC_ECORRUPT) : 0;      /* (a folder's good half is taken) */
    u32 pl = strlen(u->path), al = strlen(u->apath);
    for (struct ent *e = l.first, *nx; e; e = nx) {
        nx = e->next;
        char n8[520];
        u32 k = name8(e->name, n8);
        if (r)
            ;
        else if (pl + 1 + k >= sizeof u->path || al + 1 + strlen(e->name) >= sizeof u->apath || k > 255)
            skip(u, n8, "its path is too long");
        else if (e->dir && depth + 1 >= DK_DEPTH)
            skip(u, n8, "too many folders inside one another");
        else {
            u->path[pl] = '/';
            memcpy(u->path + pl + 1, n8, k + 1);
            if (e->dir) {
                if ((u->err = sys_mkdir(u->path)) >= 0) {
                    u->err = 0;
                    if (al)
                        u->apath[al] = '/';
                    strcpy(u->apath + al + (al != 0), e->name);
                    r = folder(u, depth + 1);
                    u->apath[al] = 0;
                    if (r == ARC_ECORRUPT)
                        skip(u, n8, "some of it, damaged"), u->hurt = 1, r = 0;
                } else if (u->err == -EEXIST)
                    u->err = 0, skip(u, n8, "one of this name is there already");
                else
                    r = ARC_ESTOP;
            } else if ((u->fd = sys_open(u->path, O_WRONLY | O_CREAT | O_EXCL)) == -EEXIST)
                skip(u, n8, "one of this name is there already");       /* (a damaged disk) */
            else if (u->fd < 0) {
                u->err = u->fd;
                r = ARC_ESTOP;
            } else {
                struct arcsink s = { put, u };
                if (al)
                    u->apath[al] = '/';
                strcpy(u->apath + al + (al != 0), e->name);
                r = adf_extract(&u->v, u->apath, &s);
                u->apath[al] = 0;
                sys_close(u->fd);
                if (r == ARC_ECORRUPT || r == ARC_EREAD) {      /* one bad file costs that file */
                    skip(u, n8, "damaged");
                    sys_unlink(u->path);
                    u->hurt = 1, r = 0;
                    u->path[pl] = 0;
                    free(e);
                    continue;
                }
                sys_chmod(u->path, 0644 | (e->prot & 2 ? 0 : 0111));    /* (FIBF_EXECUTE set forbids) */
                if (e->time)
                    sys_utimes(u->path, zutc(e->time));     /* (AmigaOS's dates are local time: D128) */
            }
            u->path[pl] = 0;
        }
        free(e);
    }
    return r ? r : bad;
}

/* the boot block: 0 none (its sum is wrong or it holds no code), 1 AmigaDOS's own (Kickstart 1.x's and 2.0's), 2 another's */
static int boot_kind(const u8 *b)
{
    static const u8 v1[] = { 0x43,0xFA,0x00,0x18, 0x4E,0xAE,0xFF,0xA0, 0x4A,0x80, 0x67,0x0A, 0x20,0x40, 0x20,0x68,0x00,0x16, 0x70,0x00, 0x4E,0x75 },
        v2[] = { 0x43,0xFA,0x00,0x3E, 0x70,0x25, 0x4E,0xAE,0xFD,0xD8, 0x4A,0x80, 0x67,0x0C, 0x22,0x40, 0x08,0xE9,0x00,0x06,0x00,0x22,
                 0x4E,0xAE,0xFE,0x62, 0x43,0xFA,0x00,0x18, 0x4E,0xAE,0xFF,0xA0 };
    u32 s = 0, any = 0;
    for (u32 i = 0; i < 1024; i += 4) {
        u32 w = (u32)b[i] << 24 | (u32)b[i + 1] << 16 | (u32)b[i + 2] << 8 | b[i + 3];
        s += w;
        s += s < w;                     /* (the carry comes round) */
        if (i >= 12)
            any |= w;
    }
    if (memcmp(b, "DOS", 3) || s != 0xFFFFFFFFu || !any)
        return 0;
    return !memcmp(b + 12, v1, sizeof v1) || !memcmp(b + 12, v2, sizeof v2) ? 1 : 2;
}

static int has_startup(struct up *u)
{
    struct arcsink s = { put, u };
    u32 l = u->left;
    u->fd = sys_open("/dev/null", O_WRONLY);
    int r = u->fd >= 0 && adf_extract(&u->v, "s/startup-sequence", &s) == ARC_OK;
    if (u->fd >= 0)
        sys_close(u->fd);
    u->left = l, u->err = 0;
    return r;
}

static void rm_tree(const char *p, int top)
{
    struct ustat st;
    char **nm;
    if (sys_lstat(p, &st) < 0)
        return;
    if ((st.mode & S_IFMT) != S_IFDIR) {
        sys_unlink(p);
        return;
    }
    int n = dir_list(p, &nm);
    for (int i = 0; i < n; i++) {
        char *q = path_join(p, nm[i]);
        if (q)
            rm_tree(q, 0);
        free(q);
    }
    if (n >= 0)
        dir_free(nm, n);
    if (!top)
        sys_rmdir(p);
}

int dk_unpack(const char *image, const char *dir, int first, struct dk_disk *d)
{
    u8 boot[1024];
    struct up *u = malloc(sizeof *u);
    int fd = sys_open(image, O_RDONLY), r = -ENOMEM;
    u32 size = fd >= 0 ? image_size(fd) : 0;
    memset(d, 0, sizeof *d);
    if (fd < 0 || !size || rd(&fd, 0, boot, 1024) != 1024) {
        dprintf(2, "zine: %s: %s\n", image, fd < 0 ? zwhy("cannot be read") : "not a floppy disk's image");
        r = fd < 0 ? fd : -EINVAL;
        goto out;
    }
    if (!u || strlen(dir) >= sizeof u->path)
        goto nomem;
    memset(u, 0, sizeof *u);
    u->image = image, u->left = 2 * size, u->ents = DK_ENTS;
    strcpy(u->path, dir);
    if ((r = sys_mkdir(dir)) < 0) {
        dprintf(2, "zine: %s: %s\n", dir, zwhy("cannot be made"));
        goto out;
    }
    struct arcsrc src = { rd, &fd, size };
    r = adf_open(&src, &u->v);
    if (r == ARC_ENOMEM)
        goto nomem;
    d->kind = DK_FILES;
    d->own = boot_kind(boot) == 2;
    if (d->own)
        d->kind |= DK_ADF;
    if (!r) {
        if (!name8(adf_volname(&u->v), d->vol))
            d->vol[0] = 0;
        if (first && !has_startup(u))
            d->kind |= DK_ADF;
        r = folder(u, 0);
        adf_close(&u->v);
        if (r == ARC_ENOMEM)
            goto nomem;
        if (r && u->err) {
            dprintf(2, "zine: %s: %s\n", u->path, zstrerror(u->err));
            r = u->err;
            goto out;
        }
        if (u->hurt)
            d->kind |= DK_ADF;
        if (r)
            dprintf(2, "zine: %s: the disk is damaged, or no plain AmigaDOS disk: kept as an image only\n", image);
    }
    if (r)                              /* no file system, or a broken one: whatever came of it goes */
        rm_tree(dir, 1), d->kind = DK_ADF, d->vol[0] = 0;
    r = 0;
    goto out;
nomem:
    dprintf(2, "zine: %s: %s\n", image, zstrerror(-ENOMEM));
    r = -ENOMEM;
out:
    if (fd >= 0)
        sys_close(fd);
    free(u);
    return r;
}
