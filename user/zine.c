/* SPDX-License-Identifier: GPL-2.0-only */
/* zine PROGRAM [ARGS...]: run an AmigaOS program under ZINE, Zenix's own small AmigaOS (DESIGN D29,
 * docs/d29-zine.md section 7.1; docs/man/zine.txt). Checks the file, puts it into the in-memory volume, loads and
 * relocates /lib/zine/zine.blob, hands the machine over through SYS_zine and says how the program ended. */
#include "pw.h"
typedef unsigned short u16;
typedef unsigned char u8;
typedef int s32;
#include "../kernel/zine.h"
#include "zine/hunk.h"
#include "zine/zvol.h"
#include "zine/disks.h"
#include "zine/lvo.h"
#include "../kernel/diskproto.h"

#define BLOB "/lib/zine/zine.blob"
static const char *name, *blobpath = BLOB;
static const char USAGE_G[] = "usage: zine -g PROGRAM [ARGS...] | zine -w PROGRAM [FILE...]\n";
static u32 memmode = ZV_MEM_ALL;        /* d29 16.23: -c chip RAM only, -l no fast RAM above 16 MB */
static int inmem;                       /* d29 16.23: -m, every file in memory (no file read from the disk) */

static int zine_sys(u32 op, void *a, u32 b) { return sys3(93, op, (u32)a, b); }

/* zine is set-user-id root (owner answer 1, 2026-10-30: root and the group zine). The membership is the caller's
 * groups as the kernel holds them (its gid and supplementary groups, kept across set-user-id), as sudo checks wheel.
 * What it reads for the program, it reads only where the user who ran it may (root may all), with the same groups, so
 * it shows nobody a file through a program's output */
static u32 ruid;
static int may_read(const struct ustat *st)
{
    if (ruid == 0)
        return 1;
    if (st->uid == ruid)
        return (st->mode & 0400) != 0;
    if (in_group(st->gid))
        return (st->mode & 0040) != 0;
    return (st->mode & 0004) != 0;
}

static int in_zine_group(void) { return in_group_named("zine"); }

static void die(const char *fmt, const char *arg)
{
    dprintf(2, fmt, arg);
    dprintf(2, "\n");
    _zexit(1);
}

/* the whole file into memory (malloc'd; zslurpfd, libz), its size and status */
static u8 *slurp(const char *path, u32 *len, struct ustat *st)
{
    int fd = sys_open(path, 0);
    if (fd < 0)
        return 0;
    u8 *b = 0;
    if (sys_fstat(fd, st) == 0 && may_read(st))
        b = (u8 *)zslurpfd(fd, 16u << 20, len);
    sys_close(fd);
    return b;
}


static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }

/* /lib/zine/zine.blob: a ZEXE image with the "ZINB" header, checked by its CRC, loaded and relocated */
static u32 load_blob(u32 *size)
{
    struct ustat st;
    u32 len;
    u8 *f = slurp(blobpath, &len, &st);
    if (!f)
        die("zine: the blob %s (ZINE is not installed)", zwhy("cannot be read"));
    if (len < 48 || memcmp(f + 4, "ZEXE", 4) || be32(f + ZINB_OFF) != ZINB_MAGIC)
        die("zine: " BLOB " is damaged (%s)", "not ZINE's blob");
    u32 want = be32(f + ZINB_OFF + 8);
    f[ZINB_OFF + 8] = f[ZINB_OFF + 9] = f[ZINB_OFF + 10] = f[ZINB_OFF + 11] = 0;
    if (zcrc32s(0, f, len) != want)
        die("zine: " BLOB " is damaged (%s)", "its checksum is wrong");
    if (be32(f + ZINB_OFF + 4) != ZINE_LAYOUT)
        die("zine: ZINE's files and %s are from different versions: finish the update first", "/bin/zine");
    u32 image = be32(f + 8), mem = be32(f + 12), nrel = be32(f + 16), roff = be32(f + 20);
    if (image > len || mem < image || roff > len || nrel > (len - roff) / 4)
        die("zine: " BLOB " is damaged (%s)", "its header");
    u8 *b = sys_memalloc(mem);
    if (!b)
        die("zine: not enough memory for %s", "ZINE");
    memcpy(b, f, image);
    memset(b + image, 0, mem - image);
    for (u32 i = 0; i < nrel; i++) {
        u32 o = be32(f + roff + 4 * i);
        if (o > image - 4 || (o & 1))
            die("zine: " BLOB " is damaged (%s)", "a relocation");
        *(u32 *)(b + o) += (u32)b;
    }
    free(f);
    *size = mem;
    return (u32)b;
}

/* the CPU support packages (d29 16.14): /lib/zine/sp060 and sp040, ZEXE images (user/zine/zsp060.S, zsp040.S) with
 * the "ZSPK" header at offset 32, loaded and relocated as the blob is; 0 when the file is not there or not right
 * (said: the programs then crash on the instructions the CPU lacks, as before) */
#define ZSPK_MAGIC 0x5A53504Bu
static u32 load_sp(const char *path, u32 cpu, zu32 *size)
{
    struct ustat st;
    u32 len;
    *size = 0;
    u8 *f = slurp(path, &len, &st);
    const char *why = 0;
    if (!f)
        why = "cannot be read";
    else if (len < 48 || memcmp(f + 4, "ZEXE", 4) || be32(f + 32) != ZSPK_MAGIC || be32(f + 36) != cpu)
        why = "is not ZINE's support package";
    u32 image = f ? be32(f + 8) : 0, mem = f ? be32(f + 12) : 0, nrel = f ? be32(f + 16) : 0,
        roff = f ? be32(f + 20) : 0;
    if (!why && (image > len || mem < image || image < 48 || roff > len || nrel > (len - roff) / 4))
        why = "is damaged (its header)";
    u8 *b = why ? 0 : sys_memalloc(mem);
    if (!why && !b)
        why = "does not fit in memory";
    if (!why) {
        memcpy(b, f, image);
        memset(b + image, 0, mem - image);
        for (u32 i = 0; i < nrel && !why; i++) {
            u32 o = be32(f + roff + 4 * i);
            if (o > image - 4 || (o & 1))
                why = "is damaged (a relocation)";
            else
                *(u32 *)(b + o) += (u32)b;
        }
    }
    free(f);
    if (why) {
        if (b)
            sys_memfree(b);
        dprintf(2, "zine: %s %s: the %u's missing instructions are not emulated\n", path, why, 68000 + cpu);
        return 0;
    }
    *size = mem;
    return (u32)b;
}

/* ZINE's own libraries by their number in the block's lib (kernel/zine.h): the four, then those of d29 16.12 */
#define NLIBS 17
static const char *const libs[NLIBS] = { "exec.library", "graphics.library", "dos.library", "intuition.library",
    "utility.library", "mathffp.library", "mathtrans.library", "mathieeedoubbas.library",
    "mathieeedoubtrans.library", "mathieeesingbas.library", "mathieeesingtrans.library", "diskfont.library",
    "keymap.library", "gadtools.library", "lowlevel.library", "icon.library",
    "asl.library" };
/* the ones an Amiga has as files in LIBS: (Workbench 1.3 to 3.x): there as empty files, for a program that looks for its
 * library there before it opens it (The Home Accountant; d29 16.25) */
static const char *const libfile[] = { "mathtrans.library", "mathieeedoubbas.library", "mathieeedoubtrans.library",
    "mathieeesingtrans.library", "diskfont.library" };
/* the libraries the user added (zine add, d57 24: the prefix's Installed/added), which the program finds in LIBS: as it
 * does in a window (d29 16.44). By their names alone, in the folder zine add puts them in; not one that ZINE has itself */
static struct { char *path; const char *name; u32 size; } mine[16];
static int nmine;
static int same(const char *a, const char *b)       /* AmigaDOS tells no case apart */
{
    for (; *a && (*a == *b || ((*a | 32) == (*b | 32) && (*a | 32) >= 'a' && (*a | 32) <= 'z')); a++, b++)
        ;
    return !*a && !*b;
}
static void mine_find(void)
{
    const char *pf = getenv("ZINE_PREFIX"), *home = getenv("HOME");
    char d[256], f[400];
    u32 n;
    if (pf && *pf ? (u32)snprintf(d, sizeof d, "%s", pf) >= sizeof d :
        (u32)snprintf(d, sizeof d, "%s/.zine/default", home && strcmp(home, "/") ? home : "") >= sizeof d)
        return;
    snprintf(f, sizeof f, "%s/Installed/added", d);
    char *t = zslurp(f, 65536, &n);
    for (char *l = t, *e; l && *l; l = e ? e + 1 : 0) {
        if ((e = strchr(l, '\n')))
            *e = 0;
        const char *b = strrchr(l, '/');
        u32 k = b ? strlen(++b) : 0;
        struct ustat st;
        int ours = 0;
        if (l[0] != 'l' || k < 9 || !same(b + k - 8, ".library") ||
            (u32)snprintf(f, sizeof f, "%s/SYS/Libs/%s", d, b) >= sizeof f || sys_lstat(f, &st) < 0 || (st.mode & S_IFMT) != S_IFREG)
            continue;
        for (u32 i = 0; i < NLIBS; i++)
            ours |= same(b, libs[i]);
        for (u32 i = 0; i < sizeof libfile / sizeof libfile[0]; i++)
            ours |= same(b, libfile[i]);
        for (int i = 0; i < nmine; i++)         /* (added twice: listed twice) */
            ours |= same(b, mine[i].name);
        if (ours)
            continue;
        if (nmine == (int)(sizeof mine / sizeof mine[0])) {
            dprintf(2, "zine: more than %d libraries added by you: %s and any later ones are left out\n", nmine, b);
            break;
        }
        if (!(mine[nmine].path = strdup(f)))
            break;
        mine[nmine].name = strrchr(mine[nmine].path, '/') + 1;
        mine[nmine++].size = st.size;
    }
    free(t);
}
const char *zl_name40(const char *lib, unsigned offset);    /* user/zine/lvo40.c: the NDK 3.2's names */

static const char *vecname(u32 v)
{
    static const char *const n[] = { 0, 0, "bus error", "address error", "illegal instruction", "zero divide",
                                     "CHK instruction", "TRAPV instruction", "privilege violation", "trace",
                                     "line A instruction", "line F instruction" };
    static const char *const f[] = { "FPU branch or set on unordered", "FPU inexact result", "FPU divide by zero",
                                     "FPU underflow", "FPU operand error", "FPU overflow", "FPU signalling NaN",
                                     "FPU unimplemented data type", 0, 0, 0, 0,
                                     "unimplemented effective address (68060)",
                                     "unimplemented integer instruction (68060: 64-bit MULU.L/DIVU.L, MOVEP, CAS2, "
                                     "CHK2, CMP2)" };
    return v < 12 ? n[v] : v >= 48 && v <= 61 ? f[v - 48] : 0;
}

/* a line-F crash: the FPU instructions a 68040 or 68060 does not have in hardware (AmigaOS's 68040.library and
 * 68060.library emulate them; ZINE does not), by the general form's opmode (coprocessor 1, ext 0x0000/0x4000 forms) */
static const char *fpu_missing(u32 w)
{
    static const struct { u8 op; char n[8]; } t[] = {
        { 0x01, "FINT" }, { 0x02, "FSINH" }, { 0x03, "FINTRZ" }, { 0x06, "FLOGNP1" }, { 0x08, "FETOXM1" },
        { 0x09, "FTANH" }, { 0x0A, "FATAN" }, { 0x0C, "FASIN" }, { 0x0D, "FATANH" }, { 0x0E, "FSIN" },
        { 0x0F, "FTAN" }, { 0x10, "FETOX" }, { 0x11, "FTWOTOX" }, { 0x12, "FTENTOX" }, { 0x14, "FLOGN" },
        { 0x15, "FLOG10" }, { 0x16, "FLOG2" }, { 0x19, "FCOSH" }, { 0x1C, "FACOS" }, { 0x1D, "FCOS" },
        { 0x1E, "FGETEXP" }, { 0x1F, "FGETMAN" }, { 0x21, "FMOD" }, { 0x25, "FREM" }, { 0x26, "FSCALE" },
    };
    if ((w >> 16 & 0xFFC0) != 0xF200 || (w & 0xA000))
        return 0;
    u32 op = w & 0x7F;
    if (op >= 0x30 && op <= 0x37)
        return "FSINCOS";
    for (u32 i = 0; i < sizeof t / sizeof t[0]; i++)
        if (t[i].op == op)
            return t[i].n;
    return 0;
}

/* d29 16.23, 16.24: a data file of ZV_DISKMIN bytes or more stays on the disk, and ZINE's dos reads it from there during the
 * session, when the kernel has a reader for the session (the IDE drive) and the file's filesystem says where it lies
 * (FS_BMAP, the built-in ext2 server). Not a program file (hunks: LoadSeg, Execute and the overlays read those from
 * memory) unless the volume has no room for it (16.62: read when it is loaded), not a font. The runs are sectors of the whole drive: the partition's start (diskd) added here. */
#define ZV_DISKMIN (64u << 10)        /* 256 KB until round 15 (d29 16.24) */
static struct { u32 dev, start; int ok; } DV[4];        /* the devices seen: ok 1 on the IDE drive, -1 not */
static int dv_n, dv_off;                                /* devices known; 1: reading from the disk is not possible */
static struct uzine_ext dx[128];
static u32 dmin = ZV_DISKMIN;           /* the smallest file that stays on the disk (1 for a file the budget leaves out) */

/* the partition start of the mount whose files have stat device dev, when it is on the IDE drive ("ide0..."); -1 not */
static int dev_start(u32 dev, u32 *start)
{
    for (int i = 0; i < dv_n; i++)
        if (DV[i].dev == dev) {
            *start = DV[i].start;
            return DV[i].ok > 0 ? 0 : -1;
        }
    int ok = -1;
    u32 st0 = 0;
    struct umountinfo mi;
    struct ustat2 s2;
    for (u32 i = 0; ok < 0 && sys_mountinfo(i, &mi) == 0; i++) {
        if (strncmp(mi.dev, "ide0", 4) || sys_stat2(mi.path, &s2) || s2.dev != dev)
            continue;
        int port = sys_port_find("disk");
        struct diskinfo di;
        for (u32 k = 0; port >= 0 && ok < 0; k++) {
            struct umsg m;
            memset(&m, 0, sizeof m);
            m.type = DISK_LISTSZ, m.a[0] = k, m.a[1] = (u32)&di, m.a[2] = sizeof di;
            if (sys_call(port, &m) < 0)
                break;
            if (!strncmp(di.name, mi.dev, sizeof di.name))
                ok = 1, st0 = di.start;
        }
    }
    if (dv_n < 4)
        DV[dv_n].dev = dev, DV[dv_n].start = st0, DV[dv_n++].ok = ok;
    *start = st0;
    return ok > 0 ? 0 : -1;
}

/* the runs of the file at path on the IDE drive into out (room of them; out 0: only counted): their number, or 0 when
 * it stays in memory (a program file, too short, not on that drive, its server cannot say, more than room runs) */
static u32 disk_runs(const char *path, u32 size, struct zv_run *out, u32 room)
{
    if (inmem || dv_off || size < dmin || size > 0x7FFFFFFFu)
        return 0;
    int fd = sys_open(path, 0);
    struct ustat2 s2;
    u32 start, n = 0, first = 0, magic = 0;
    if (fd < 0 || sys_fstat2(fd, &s2) || sys_read(fd, &magic, 4) != 4 || (magic == 0x3F3 && dmin > 1) || dev_start(s2.dev, &start)) {
        if (fd >= 0)
            sys_close(fd);
        return 0;
    }
    for (;;) {
        struct uzine_map m = { sizeof m, fd, first, sizeof dx / sizeof dx[0], dx };
        int r = zine_sys(ZINE_MAP, &m, 0);
        if (r == -ENODEV)
            dv_off = 1;                 /* no reader for the session (not the IDE drive): never again */
        if (r <= 0) {
            if (r < 0)
                n = 0;
            break;
        }
        for (int i = 0; i < r; i++) {
            if (n >= ZV_MAXRUNS || (out && n >= room) || !dx[i].count || dx[i].count > 0x800000u) {
                sys_close(fd);
                return 0;
            }
            if (out)
                out[n].lba = dx[i].lba == UZINE_HOLE ? ZV_HOLE : dx[i].lba + start, out[n].count = dx[i].count;
            n++;
            first += dx[i].count;
        }
    }
    sys_close(fd);
    return first == (size + 511) >> 9 ? n : 0;
}

/* The volume's walk (5.6, 16.10): the program's directory and its subdirectories, to ZV_DEPTH levels. Pass 1 (W.vol
 * 0) counts the entries and the files' bytes, stopping once past 5.6's limits; pass 2 adds them to W.vol. Recursive,
 * a small frame a level (no path on the stack: W.path is the one being read). */
#define ZV_DEPTH 8
static struct {
    char path[400];                     /* the Zenix path being read */
    u32 top;                            /* bytes of the program's directory with its '/' (names shown from there) */
    u32 n, bytes;                       /* pass 1: entries (files and directories) and bytes found (saturated) */
    int over;                           /* pass 1: more than ZV_MAXFILES entries, stopped */
    u32 *sz, nsz;                       /* pass 1: every file's size, ZA_ARCH set for an archive or a disk image */
    u8 *vol;                            /* pass 2: the volume being filled */
    int noarch;                         /* pass 2: archives and disk images left out */
    u32 thr;                            /* pass 2: files larger than this left out (16.12) */
    u32 left, leftbytes;                /* pass 2: files left out by the two rules above */
    u32 dn, druns, dbytes;              /* 16.23: files read from the disk (pass 1: planned, pass 2: done), their runs
                                         * (pass 1) and bytes */
    u32 pn, pruns;                      /* 16.62, pass 1: files of ZV_DISKMIN or more that go into memory but could stay on
                                         * the disk (program files), their runs */
    int solid;                          /* pass 1: such a file that could not */
    int fonts;                          /* the walk of Zenix's Amiga fonts (16.13): at the top only NAME.font files and
                                         * folders; merged into the volume's FONTS, the program's own files first */
} W;
#define DISKSTART "/lib/zine/diskstart"  /* d138: starts a set of disks */
#define FONTDIR "/usr/share/fonts/amiga"
#define TAKELIB "/lib/zine/libs/tlayers.library"   /* layers.library for the whole-machine mode (d29 16.25) */
#define ASKLIB "/lib/zine/libs/tintui.library"     /* and its questions on the screen (16.73) */
#define ZA_ARCH 0x80000000u

/* an archive or a disk image by its name's end: what a production's folder carries as it was downloaded, never a
 * file the program reads (16.12) */
static int is_archive(const char *n)
{
    static const char *const ext[] = { ".lha", ".lzh", ".lzx", ".zip", ".dms", ".adf", ".adz", ".hdf", ".7z", ".rar",
                                       ".tar", ".gz", ".tgz", ".bz2", ".xz", ".iso" };
    u32 l = strlen(n);
    for (u32 i = 0; i < sizeof ext / sizeof ext[0]; i++) {
        u32 k = strlen(ext[i]);
        if (l > k) {
            u32 j = 0;
            while (j < k && (n[l - k + j] | 0x20) == ext[i][j])
                j++;
            if (j == k)
                return 1;
        }
    }
    return 0;
}

/* a volume name (Latin-1) as UTF-8 into o (room for 2 * 107 + 1) */
/* what the Amiga program reads (its own name, its arguments): UTF-8 to Latin-1, in place; other bytes stay (the rule of
 * zvol.c's names, so the name finds its file in the volume) */
static void latin1_of(char *s)
{
    char *o = s;
    for (; *s; s++)
        if (((u8)*s == 0xC2 || (u8)*s == 0xC3) && ((u8)s[1] & 0xC0) == 0x80)
            *o++ = (char)(((u8)*s & 3) << 6 | ((u8)s[1] & 0x3F)), s++;
        else
            *o++ = *s;
    *o = 0;
}

static void utf8_of(char *o, const char *s)
{
    for (const u8 *p = (const u8 *)s; *p; p++)
        if (*p < 0x80)
            *o++ = (char)*p;
        else
            *o++ = (char)(0xC0 | *p >> 6), *o++ = (char)(0x80 | (*p & 0x3F));
    *o = 0;
}

/* A set of disks (docs/d138-adf.md 8.5): its folder without a '/' at the end, what its file says; prog: for the memory, the
 * bytes of disk 1's largest program. setdir 0: an ordinary program */
static struct dk_set dset;
static char *setdir;
static u32 setprog;
/* d138 9: started from disk 1's boot block: the images its trackdisk.device reads. mem: bytes of an image in memory (else it
 * has nx runs on the disk) */
static int setboot, setimg;             /* setimg: images, whichever way it starts (9.9) */
static struct { u32 size, mem, nx; } simg[DK_MAX];
static u32 simgn;                       /* the bytes they take in the volume, runs included */
static int img_open(int k, struct ustat *st)    /* disk k's image: a descriptor, or -1 */
{
    char p[420];
    snprintf(p, sizeof p, "%s/%d.adf", setdir, k + 1);
    int fd = dset.d[k].kind & DK_ADF ? sys_open(p, 0) : -1;
    if (fd >= 0 && !sys_fstat(fd, st) && may_read(st) && (st->mode & S_IFMT) == S_IFREG && (st->size == 901120 || st->size == 1802240))
        return fd;
    if (fd >= 0)
        sys_close(fd);
    return -1;
}
/* which images go into memory, budget bytes for them; the others stay on the disk where it can be read in the session */
static u32 img_plan(u32 budget)
{
    u32 sum = 0;
    for (int i = 0; i < 2 * dset.n; i++) {  /* (d138 9.9) started from a file: the disks that are only images first */
        struct ustat st;
        char p[420];
        int k = i % dset.n, late = !setboot && dset.d[k].kind & DK_FILES ? 1 : 0;
        int fd = late == i / dset.n ? img_open(k, &st) : -1;
        if (fd < 0)
            continue;
        sys_close(fd);
        snprintf(p, sizeof p, "%s/%d.adf", setdir, k + 1);
        if (st.size <= budget - sum)
            simg[k].mem = st.size, sum += st.size, simgn += st.size;
        else if ((simg[k].nx = disk_runs(p, st.size, 0, 0)))
            simg[k].nx += 4, simgn += simg[k].nx * sizeof(struct zv_run);
        else {
            if (!k && setboot && dset.d[0].kind & DK_FILES)
                return setboot = setimg = simgn = 0;     /* (by its files instead: they are smaller) */
            dprintf(2, "zine: %s's disk %d (%u KB) does not fit in memory on this machine now%s\n", name, k + 1, st.size >> 10,
                    k || !setboot ? ": left out" : ": not started");
            if (!k && setboot)
                sys_exit(1);
            continue;
        }
        simg[k].size = st.size;
    }
    if (setboot && !simg[0].size)
        die("zine: %s's first disk has no image to start from (uninstall the set and add its disks again)", name);
    return sum;
}
static void img_fill(void)
{
    u32 ro = 0, n = 0;
    for (int k = 0; k < dset.n; k++) {
        struct ustat st;
        u8 *to;
        if (!simg[k].size)
            continue;
        int fd = img_open(k, &st), bad = fd < 0 || st.size != simg[k].size;
        if (!bad && simg[k].mem) {
            bad = zv_add_image(W.vol, (u32)k, st.size, 0, &to) < 0;
            for (u32 at = 0; !bad && at < st.size;) {
                int r = sys_read(fd, to + at, st.size - at);
                bad = r <= 0;
                at += bad ? 0 : (u32)r;
            }
        } else if (!bad) {
            char p[420];
            static struct zv_run *t;
            snprintf(p, sizeof p, "%s/%d.adf", setdir, k + 1);
            t = malloc(simg[k].nx * sizeof *t);
            u32 nx = t ? disk_runs(p, st.size, t, simg[k].nx) : 0;
            if (!(bad = !nx || zv_add_image(W.vol, (u32)k, st.size, nx, &to) < 0))
                memcpy(to, t, nx * sizeof *t);
            free(t);
            ro |= 1u << k;
        }
        if (fd >= 0)
            sys_close(fd);
        if (bad)
            die("zine: a disk's image cannot be read: %s", zwhy("it changed"));
        n++;
    }
    if (setboot)
        dprintf(1, "ZINE: %s: %u disk%s, started as an Amiga starts them\n", name, n, n == 1 ? "" : "s");
    if (ro)
        dprintf(1, "ZINE: %s its disks stays on the hard disk: nothing can be written on it\n", ro & (ro - 1) ? "some of" : "one of");
}

/* 1 when path is a set's folder, or a program inside one of its disks: setdir, dset; *in then the program as the set's
 * programs know it ("SYS:DIR/PROGRAM", "DF1:PROGRAM"), else "" */
#define SAVEROOM 65536u
static int find_set(const char *path, char *in, u32 max)
{
    static char p[400];
    u32 n = strlen(path);
    in[0] = 0;
    while (n > 1 && path[n - 1] == '/')
        n--;
    if (n >= sizeof p)
        return 0;
    memcpy(p, path, n);
    p[n] = 0;
    if (dk_read(p, &dset)) {
        setdir = p;
        return 1;
    }
    for (u32 i = n; i-- > 1;) {         /* ".../2/x": the folder before the number */
        if (p[i] != '/' || p[i - 1] < '0' || p[i - 1] > '9')
            continue;
        u32 s = i;
        while (s && p[s - 1] >= '0' && p[s - 1] <= '9')
            s--;
        if (s && p[s - 1] != '/')
            continue;
        u32 k = (u32)atoi(p + s);
        char was = p[s];
        if (s > 1)
            p[s - 1] = 0;
        else if (!s)
            strcpy(p, ".");
        int yes = dk_read(p, &dset) && k >= 1 && k <= (u32)dset.n;
        if (yes) {
            const char *rest = path + i + 1;
            if (strlen(rest) + 6 > max)
                break;
            if (k == 1)
                strcpy(in, "SYS:");
            else
                snprintf(in, max, "DF%u:", k - 1);
            strcat(in, rest);
            setdir = p;
            return 1;
        }
        if (s > 1)
            p[s - 1] = '/';
        p[s] = was;
        if (!s && n > 1)
            p[1] = path[1];
    }
    dset.n = 0;
    return 0;
}

/* the size of W.path when it is a program (a hunk file) larger than the largest so far */
static void set_prog(u32 size)
{
    u32 w = 0;
    int fd;
    if (size <= setprog || (fd = sys_open(W.path, 0)) < 0)
        return;
    if (sys_read(fd, &w, 4) == 4 && w == 0x3F3)
        setprog = size;
    sys_close(fd);
}

static void walk(u32 plen, u32 parent, int depth);
/* the program's folder, or every disk of the set, each under its own root */
static void walk_all(void)
{
    if (!setdir) {
        walk(W.top - 1, 0, 0);
        return;
    }
    for (int k = 0; k < dset.n; k++) {
        int root = W.vol ? zv_add_disk(W.vol, dset.d[k].vol) : 0;
        if (root < 0)
            die("zine: the disks do not fit into %s", "ZINE's volume");
        W.top = strlen(setdir) + 1;
        snprintf(W.path, sizeof W.path, "%s/%d", setdir, k + 1);
        if (dset.d[k].kind & DK_FILES)
            walk(strlen(W.path), (u32)root, 0);
        else if (!W.vol && !setimg)
            dprintf(2, "zine: disk %d has no files AmigaDOS can read: a program that asks for it will not find it\n", k + 1);
    }
}

static void walk(u32 plen, u32 parent, int depth)
{
    struct ustat st;
    struct udirent de;
    int dfd;
    if (sys_stat(W.path[0] ? W.path : "/", &st) || !may_read(&st) || (dfd = sys_open(W.path[0] ? W.path : "/", 0)) < 0)
        return;
    while (!W.over && sys_readdir(dfd, &de) > 0) {
        if (!strcmp(de.name, ".") || !strcmp(de.name, "..") || (!depth && !W.fonts && !setdir && !strcmp(de.name, name)))
            continue;
        u32 l = strlen(de.name);
        if (plen + 1 + l >= sizeof W.path) {
            if (W.vol)
                dprintf(2, "zine: %s/%s left out: its path is longer than %u bytes\n", W.path + W.top, de.name,
                        (u32)sizeof W.path - 1);
            continue;
        }
        W.path[plen] = '/';
        memcpy(W.path + plen + 1, de.name, l + 1);
        if (sys_stat(W.path, &st) || !may_read(&st))
            continue;
        int dir = (st.mode & S_IFMT) == S_IFDIR;
        if (!dir && (st.mode & S_IFMT) != S_IFREG)
            continue;
        if (dir && de.name[0] == '.')
            continue;                   /* a hidden folder is Zenix's (.cache); AmigaDOS knows no hidden names, so a
                                         * hidden file may be the program's own (".dcs" of the demo Klone) */
        if (W.fonts && !depth && !dir && (l < 6 || strcmp(de.name + l - 5, ".font")))
            continue;                   /* the fonts' folder: NAME.font and NAME/ only (not its README) */
        zu32 have;
        if (W.fonts && W.vol && !zv_find(W.vol, parent, de.name, &have)) {
            if (dir && zv_ent(W.vol, have)->dir)
                walk(plen + 1 + l, have, depth + 1);    /* the program's own folder of that font: merged */
            continue;                   /* a file the program brings itself comes first */
        }
        if (dir && depth + 1 >= ZV_DEPTH) {
            if (W.vol)
                dprintf(2, "zine: %s left out: deeper than %u directories\n", W.path + W.top, ZV_DEPTH);
            continue;
        }
        u32 nx = dir || W.fonts ? 0 : W.vol ? !inmem && !dv_off && st.size >= ZV_DISKMIN :
                                           disk_runs(W.path, st.size, 0, 0);
        if (!W.vol) {
            W.n++;
            if (setdir && !dir && !W.fonts && !strncmp(W.path + W.top, "1/", 2))
                set_prog(st.size);
            if (nx) {                   /* 16.23: on the disk, not in the budget */
                W.dn++, W.druns += nx, W.dbytes += st.size;
            } else if (!dir) {
                if (!W.fonts && st.size >= ZV_DISKMIN && !W.solid && !is_archive(de.name)) {
                    dmin = 1;
                    u32 pr = disk_runs(W.path, st.size, 0, 0);
                    dmin = ZV_DISKMIN;
                    if (pr)
                        W.pn++, W.pruns += pr;
                    else
                        W.solid = 1;
                }
                W.bytes = st.size > 0xFFFFFFFFu - W.bytes ? 0xFFFFFFFFu : W.bytes + st.size;
                if (W.sz && W.nsz < ZV_MAXFILES)
                    W.sz[W.nsz++] = (st.size < ZA_ARCH ? st.size : ZA_ARCH - 1) | (is_archive(de.name) ? ZA_ARCH : 0);
            }
            if (W.n > ZV_MAXFILES)
                W.over = 1;
            if (dir && !W.over)
                walk(plen + 1 + l, 0, depth + 1);
            continue;
        }
        if (nx) {                       /* 16.23: its runs straight into the volume, then the entry */
            zu32 room;
            struct zv_run *t = (struct zv_run *)zv_tail(W.vol, &room);
            nx = disk_runs(W.path, st.size, t, room / sizeof *t);
            int e = nx ? zv_add_runs(W.vol, parent, de.name, st.mode, zlocal(st.mtime), st.size, nx) : ZV_E_SPACE;
            if (e >= 0) {
                W.dn++, W.dbytes += st.size;
                continue;
            }                           /* else as any file (in memory, or left out) */
        }
        if (!dir && !(W.noarch && is_archive(de.name)) && st.size > W.thr && !inmem && !dv_off) {
            zu32 room;                  /* 16.23: a file the budget leaves out stays on the disk instead, any size */
            struct zv_run *t = (struct zv_run *)zv_tail(W.vol, &room);
            dmin = 1;
            nx = disk_runs(W.path, st.size, t, room / sizeof *t);
            dmin = ZV_DISKMIN;
            if (nx && zv_add_runs(W.vol, parent, de.name, st.mode, zlocal(st.mtime), st.size, nx) >= 0) {
                W.dn++, W.dbytes += st.size;
                continue;
            }
        }
        if (!dir && ((W.noarch && is_archive(de.name)) || st.size > W.thr)) {
            if (W.left < 5)
                dprintf(2, "zine: %s left out (%u KB)%s\n", W.path + W.top, (st.size + 1023) >> 10,
                        W.noarch && is_archive(de.name) ? ": an archive or a disk image" : "");
            W.left++;
            W.leftbytes += st.size;
            continue;
        }
        u8 *data;
        int e = zv_add(W.vol, parent, de.name, dir, st.mode, zlocal(st.mtime), dir ? 0 : st.size, &data);
        if (e < 0) {
            dprintf(2, "zine: %s left out: %s\n", W.path + W.top, zv_reason(e));
            continue;
        }
        u32 t = zv_twin(W.vol, (u32)e);
        if (t) {                        /* AmigaDOS has no two names that differ only in case: said once, here */
            static char tw[2 * ZV_NAMEMAX + 2];
            utf8_of(tw, zv_ent(W.vol, t)->name);
            W.path[plen] = 0;
            const char *in = plen >= W.top ? W.path + W.top : "";
            const char *sl = *in ? "/" : "";
            dprintf(1, "ZINE: %s%s%s and %s%s%s differ only in case, which AmigaDOS does not tell apart: a name the "
                    "program uses finds the one spelt exactly so, else %s%s%s\n", in, sl, tw, in, sl, de.name, in, sl, tw);
            W.path[plen] = '/';
        }
        if (dir) {
            walk(plen + 1 + l, (u32)e, depth + 1);
            continue;
        }
        int ffd = sys_open(W.path, 0);
        u32 got = 0;
        int n;
        while (ffd >= 0 && got < st.size && (n = sys_read(ffd, data + got, st.size - got)) > 0)
            got += (u32)n;
        if (ffd >= 0)
            sys_close(ffd);
    }
    sys_close(dfd);
    W.path[plen] = 0;
}

/* the program's file, read where the check and the loader ask (zh_rd, 16.12) */
#define ZHEAD (16u << 10)               /* the header in memory: any header ZH_MAXHUNKS allows */
static int pfd = -1;
static u8 rdwin[4096];
static int rd_file(void *u, zu32 off, zu8 *buf, zu32 n)
{
    (void)u;
    if (sys_lseek(pfd, (int)off, 0) != (int)off)
        return -1;
    while (n) {
        int k = sys_read(pfd, buf, n > 0x100000u ? 0x100000u : n);
        if (k <= 0)
            return -1;
        buf += k, n -= (u32)k;
    }
    return 0;
}

/* path B's memory (16.12): at most ZV_NKEEP regions of zine's own (SYS_memalloc), planned before the load, the
 * largest hunks first: chip hunks in chip RAM, fast and any hunks in fast RAM; each region as large as what is left to
 * place of its kind when that can be had, else halved down to the largest hunk left, and filled largest first. The
 * loader then takes each hunk's planned place in turn. The volume names the regions to the blob, for which they are
 * the program's memory. */
static struct {
    struct { u32 base, size; } r[ZV_NKEEP];
    u32 n, *at, *sz, next, nh, chip_end;
} P;
static void *fast_region(u32 want, int low)
{
    void *m = low ? sys_memalloc_low(want) : sys_memalloc(want);
    if (m && ((u32)m < P.chip_end || (low && (u32)m + want > (16u << 20)))) {
        sys_memfree(m);                 /* chip given (the allocator's fall-back), or an old kernel's high block */
        m = 0;
    }
    return m;
}
/* 16.19: fast hunks below 16 MB when they fit there (an old program may keep flags in an address's top byte, and
 * path A's AllocMem starts low too), else anywhere */
static void *region(u32 want, int chip)
{
    if (chip || memmode == ZV_MEM_CHIP)
        return sys_memalloc_chip(want);
    void *m = fast_region(want, 1);
    if (memmode == ZV_MEM_LOW)          /* 16.23: below 16 MB or in chip RAM, never above */
        return m ? m : sys_memalloc_chip(want);
    return m ? m : fast_region(want, 0);
}
static int pre_plan(const u8 *head, const struct zh_info *inf)
{
    u32 n = inf->nhunks;
    P.nh = n;
    P.at = malloc(n * 4 + 4), P.sz = malloc(n * 4 + 4);
    u8 *kind = malloc(n + 1);
    if (!P.at || !P.sz || !kind)
        return -ENOMEM;
    for (u32 i = 0; i < n; i++) {
        zu32 memf;
        P.sz[i] = (zh_hunk_size(head, inf, i, &memf) + 8 + 15) & ~15u;
        kind[i] = (memf & ZMEMF_CHIP) ? 1 : 0;
        P.at[i] = 0;
    }
    for (int k = 1; k >= 0; k--)
        for (;;) {
            u32 big = n, rem = 0;       /* the largest hunk of this kind not placed, and all of them */
            for (u32 i = 0; i < n; i++)
                if (kind[i] == k && !P.at[i]) {
                    rem += P.sz[i];
                    if (big == n || P.sz[i] > P.sz[big])
                        big = i;
                }
            if (big == n)
                break;
            if (P.n == ZV_NKEEP)
                return -ENOMEM;
            u32 want = rem;
            void *m;
            while (!(m = region(want, k)) && want > P.sz[big])
                want = want / 2 > P.sz[big] ? (want / 2 + 15) & ~15u : P.sz[big];
            if (!m)
                return -ENOMEM;
            P.r[P.n].base = (u32)m, P.r[P.n].size = want;
            P.n++;
            u32 used = 0;
            for (;;) {                  /* the largest that still fit, in turn */
                u32 b = n;
                for (u32 i = 0; i < n; i++)
                    if (kind[i] == k && !P.at[i] && P.sz[i] <= want - used && (b == n || P.sz[i] > P.sz[b]))
                        b = i;
                if (b == n)
                    break;
                P.at[b] = (u32)m + used;
                used += P.sz[b];
            }
        }
    free(kind);
    return 0;
}
static int pre_alloc(void *u, zu32 size, zu32 memf, struct zh_seg *out)
{
    (void)u, (void)memf;
    if (P.next >= P.nh || ((size + 15) & ~15u) != P.sz[P.next])
        return -ENOEXEC;                /* not the walk the plan was made from */
    out->p = (zu8 *)P.at[P.next];
    out->addr = P.at[P.next++];
    return 0;
}
static void pre_free(void *u, const struct zh_seg *s) { (void)u, (void)s; }   /* the regions go with zine */

/* zine -g (DESIGN D57, docs/d57-zine-guest.md 12.2): the program as a guest, an ordinary process (/lib/zine/guest)
 * running as the user who started zine (the set-user-id given up first); zine waits for it and passes its status on */
/* what the guest left in its T: folder for this zine (KIND.PID), taken away: how many bytes, 0 for nothing */
static int take_note(const char *kind, void *b, int n)
{
    char f[320];
    const char *home = getenv("HOME");
    u32 uid = (u32)sys_getuid();
    snprintf(f, sizeof f, "/tmp/zine-%u/%s.%d", uid, kind, sys_getpid());
    struct ustat st;                    /* only the user's own plain file (no link) */
    if (sys_lstat(f, &st) < 0 && home)  /* (T: elsewhere: zprefix.c zp_tmp) */
        snprintf(f, sizeof f, "%s/.zine/tmp/%s.%d", home, kind, sys_getpid());
    int fd = sys_lstat(f, &st) == 0 && (st.mode & S_IFMT) == S_IFREG && st.uid == uid ? sys_open(f, O_RDONLY) : -1;
    if (fd < 0)
        return 0;
    int k = sys_read(fd, b, (u32)n);
    sys_close(fd);
    sys_unlink(f);
    return k > 0 ? k : 0;
}
/* the guest's main task ended, its others live on: zine ends with the main task's return code, which the guest wrote
 * into its T: folder before the signal (15.2) */
static void detached(int sig)
{
    (void)sig;
    u8 b[64];
    take_note("gone", b, sizeof b);
    sys_exit(take_note("detach", b, 1) ? b[0] : 0);
}
/* zine ended by kill or by its terminal going away: the guest with it, else its windows stayed with nobody to end them */
static int guestpid;
static void end_guest(int sig)
{
    if (guestpid > 0)
        sys_killsig(guestpid, SIGTERM);
    else
        sys_exit(128 + sig);
}
/* zine install, uninstall, list (15.3): the prefix tool, as the user */
static int prefix_tool(char **argv)
{
    if (sys_setuid((u32)sys_getuid()) < 0)
        die("zine: %s", zwhy("permission denied"));
    argv[0] = "prefix";
    int pid = sys_spawn("/lib/zine/prefix", argv, 0);
    if (pid < 0)
        die("zine: /lib/zine/prefix: %s", zwhy(pid == -ENOENT ? "no such file" : "cannot be run"));
    int st = sys_wait(pid);
    return st < 0 ? 1 : st;
}
/* (d138 8.10) disks not installed: the prefix tool unpacks them as the user, runs zine on the folder (opt: how) and removes it */
static int is_adf(const char *p)
{
    u32 n = strlen(p);
    return n > 4 && p[n - 4] == '.' && (p[n - 3] | 32) == 'a' && (p[n - 2] | 32) == 'd' && (p[n - 1] | 32) == 'f';
}
static int run_adf(int argc, char **argv, char *opt)
{
    char *av[64] = { "prefix", "run", opt };
    if (argc > 60)
        die("zine: %s", zwhy("argument list too long"));
    for (int i = 1; i < argc; i++)
        av[i + 2] = argv[i];
    return prefix_tool(av);
}
static int guest(int argc, char **argv, int wb)
{
    if (argc < 2)
        zusage(USAGE_G);
    if (is_adf(argv[1]))
        return run_adf(argc, argv, "-g");
    if (sys_getuid() == 0 || in_zine_group())
        sys3(103, 3, 0, 0);     /* SYS_guest GUEST_ALLOW (D57 22): a player may have the sound chip, memory protection or not */
    if (sys_setuid((u32)sys_getuid()) < 0)
        die("zine: %s", zwhy("permission denied"));
    char *av[64];
    int n = 0;
    char me[16];
    snprintf(me, sizeof me, "%d", sys_getpid());
    av[n++] = "guest";
    av[n++] = "--zine";                 /* (14.5) a program that detaches gives the shell back: SIGUSR1 to zine */
    av[n++] = me;
    if (wb)                             /* (14.2) started as the Workbench starts a tool */
        av[n++] = "-w";
    for (int i = 1; i < argc && n < 63; i++)
        av[n++] = argv[i];
    if (argc >= 60)
        die("zine: %s", zwhy("argument list too long"));
    av[n] = 0;
    signal(SIGUSR1, detached);          /* (before the spawn: a guest may detach at once) */
    signal(SIGTERM, end_guest);
    signal(SIGHUP, end_guest);
    int pid = guestpid = sys_spawn("/lib/zine/guest", av, 0);
    if (pid < 0)
        die("zine: /lib/zine/guest: %s", zwhy(pid == -ENOENT ? "no such file" : "cannot be run"));
    signal(SIGINT, SIG_IGN);            /* Ctrl-C is the guest's (its SIGBREAKF_CTRL_C); zine waits on */
    int st, asked = 0;
again:
    do {
        st = sys_wait(pid);
        if (st >= 0 && (st & ST_HANDED))    /* (24) the window that asks for a missing file, then the program again */
            guestpid = pid = st & ~ST_HANDED, st = -EINTR;
    } while (st == -EINTR);
    char lost[64] = "";
    take_note("gone", lost, sizeof lost - 1);       /* (d57 24) the last file it did not find, kept there by the guest */
    if (st == 139 && !asked) {
        const char *nm = strrchr(argv[1], '/') ? strrchr(argv[1], '/') + 1 : argv[1];
        if (lost[0]) {
            dprintf(2, "zine: %s ended by a fault; not found: %s (if you have it: zine add FILE)\n", nm, lost);
            if (!wb || sys_isatty(2))
                return st;
            char *nv[64] = { "need", "139", lost };     /* started from the desktop: the window that asks for it */
            for (int i = 1; i < argc && i < 60; i++)
                nv[i + 2] = argv[i];
            pid = sys_spawn("/lib/zine/need", nv, 0);
            if (pid <= 0)
                return st;
            guestpid = pid;
            asked = 1;
            goto again;
        }
        int once = strstr(argv[1], "/Work/.inst-") != 0;        /* (d138 8.10) disks not installed */
        char ic[300];
        struct ustat ist;
        int shell = wb && !once && (u32)snprintf(ic, sizeof ic, "%s.info", argv[1]) < sizeof ic && sys_stat(ic, &ist) < 0;
        dprintf(2, "zine: %s ended by a fault (%s%s%sa program that touches the hardware may need the whole machine: zine %s%s)\n",
                once ? "the disks' program" : nm, shell ? "it has no icon: one for the shell is started with zine -g " : "",
                shell ? argv[1] : "", shell ? "; " : "", once ? "without -g" : "-t ", once ? "" : argv[1]);
    }
    return st < 0 ? 1 : st;
}

static const char USAGE[] = "usage: zine [-g | -w | -t] [--blob FILE] [-c | -l] [-m] PROGRAM [ARGS...]\n"
                            "       zine [-g | -c | -l] DISK.adf...\n"
                            "       zine install [-c] [-t] [-s SCRIPT] ARCHIVE [NAME] | zine uninstall NAME | zine list\n"
                            "       zine install [-g] DISK.adf... [NAME]\n"
                            "       zine add FILE... | zine workbench [FOLDER | none]\n"
                            "       zine assign [NAME: FOLDER... | NAME: none]\n"
                            "       zine set [-l] PROGRAM [SETTING VALUE...]\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    if (argc > 1 && (!strcmp(argv[1], "-g") || !strcmp(argv[1], "--guest")))
        return guest(argc - 1, argv + 1, 0);
    if (argc > 1 && (!strcmp(argv[1], "-w") || !strcmp(argv[1], "--workbench")))
        return guest(argc - 1, argv + 1, 1);
    if (argc > 1 && (!strcmp(argv[1], "install") || !strcmp(argv[1], "uninstall") || !strcmp(argv[1], "list") ||
                     !strcmp(argv[1], "workbench") || !strcmp(argv[1], "add") || !strcmp(argv[1], "assign") ||
                     !strcmp(argv[1], "set")))
        return prefix_tool(argv);
    if (argc > 1 && (!strcmp(argv[1], "-t") || !strcmp(argv[1], "--take-over")))
        argv++, argc--;                 /* the whole machine: as without an option */
    if (argc > 3 && !strcmp(argv[1], "--blob")) {     /* the tests' other blobs (/tests/zine/null.blob): root only */
        if (sys_getuid() != 0)
            die("zine: --blob is for root%s", "");
        blobpath = argv[2];
        argv += 2;
        argc -= 2;
    }
    for (; argc > 1 && argv[1][0] == '-'; argv++, argc--) {    /* 16.23: the memory the program sees */
        if (!strcmp(argv[1], "-c") || !strcmp(argv[1], "--chip-only"))
            memmode = ZV_MEM_CHIP;
        else if (!strcmp(argv[1], "-l") || !strcmp(argv[1], "--low"))
            memmode = ZV_MEM_LOW;
        else if (!strcmp(argv[1], "-m") || !strcmp(argv[1], "--in-memory"))
            inmem = 1;
        else if (!strcmp(argv[1], "--")) {
            argv++, argc--;
            break;
        } else
            zbadopt(argv[1], USAGE);
    }
    if (argc < 2) zusage(USAGE);
    ruid = (u32)sys_getuid();
    if (ruid != 0 && !in_zine_group())
        die("zine: not allowed: root and the members of the group zine may (root can add: gpasswd -a %s zine)",
            getenv("USER") ? getenv("USER") : "NAME");
    const char *path = argv[1];
    if (is_adf(path))
        return run_adf(argc, argv, memmode == ZV_MEM_CHIP ? "-c" : memmode == ZV_MEM_LOW ? "-l" : "-");
    static char setin[ZB_ARGMAX], sname[108];
    if (find_set(path, setin, sizeof setin)) {  /* (d138) the disks' own starter; what it starts is in its arguments */
        setboot = !setin[0] && (dset.way == DK_WAY_DISK || !(dset.d[0].kind & DK_FILES));
        setimg = setboot;               /* (d138 9.9) a disk without files is read by its sectors, by a program started from a file too */
        for (int k = 0; k < dset.n; k++)
            setimg |= !(dset.d[k].kind & DK_FILES) && dset.d[k].kind & DK_ADF;
        static char abs[400];           /* (a set is named by its folder, also as "." ) */
        if (!strrchr(setdir, '/') && setdir[0] == '.' && sys_getcwd(abs, sizeof abs) > 0)
            strncpy(sname, strrchr(abs, '/') ? strrchr(abs, '/') + 1 : abs, sizeof sname - 1);
        else
            strncpy(sname, strrchr(setdir, '/') ? strrchr(setdir, '/') + 1 : setdir, sizeof sname - 1);
        name = sname;
        path = DISKSTART;
    } else
        name = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
    /* the file is read as it is checked (16.12): only its first 16 KB (the header) are in zine's memory, the rest
     * through a window; the whole file goes into memory only when it is kept in the volume (path A below) */
    struct ustat st;
    pfd = sys_open(path, 0);
    if (pfd < 0 || sys_fstat(pfd, &st) || !may_read(&st) || (st.mode & S_IFMT) != S_IFREG)
        die("zine: %s", zwhy("cannot be read"));
    u32 len = st.size, hlen = len < ZHEAD ? len : ZHEAD;
    u8 *head = malloc(hlen ? hlen : 1);
    if (!head || rd_file(0, 0, head, hlen))
        die("zine: %s", zwhy("cannot be read"));
    struct zh_rd rd = { rd_file, 0, rdwin, sizeof rdwin };
    struct zh_info inf;
    char msg[128];
    if (zh_check_rd(head, hlen, len, &rd, name, &inf, msg, sizeof msg))
        die("zine: %s", msg);
    struct uzine_info info;
    int r = zine_sys(ZINE_INFO, &info, sizeof info);
    if (r < 0)
        die("zine: this Zenix kernel %s", "has no ZINE");
    if (!info.fast_total)
        die("ZINE needs fast RAM (this machine has only chip RAM)%s", "");
    if (info.layout != ZINE_LAYOUT)
        die("zine: ZINE's files and the kernel are from different versions: %s", "finish the update first");
    /* memory (d29 16.6, 16.12). Path A: the whole file in ZINE's volume (an overlaid program loads its later parts
     * from there, a program may read its own file) and its hunks loaded beside it in the session, when both fit in
     * all of Zenix's free memory. Path B, else: zine loads the hunks itself now, from the file, into memory of its
     * own that becomes the program's (fast and any hunks in fast RAM, chip ones in the chip RAM Zenix has free now),
     * and the file is not kept; an overlaid program cannot be loaded so. */
    u32 hunks = inf.bytes[0] + inf.bytes[1] + inf.bytes[2] + inf.node_max +
                (inf.ovl ? inf.ovl_words * 4 + (inf.tabsize + 1) * 4 : 0);
    u32 avail = info.chip_free + info.fast_free;
    int whole = !setdir && len <= avail && hunks <= avail - len;
    P.chip_end = info.chip_total;
    void *lo = memmode == ZV_MEM_LOW ? fast_region(1u << 16, 1) : 0;
    if (lo)
        sys_memfree(lo);
    if (memmode == ZV_MEM_CHIP || (memmode == ZV_MEM_LOW && !lo)) {
        avail = info.chip_free;         /* 16.23: the hunks in chip RAM (-c; -l with no fast RAM below 16 MB), the
                                         * file (path A) in fast RAM beside them */
        whole = !setdir && len <= info.fast_free && hunks <= avail;
    }
    /* 16.18: a big plain program's file is not kept either (zh_lean, hunk.h): its copy in the volume would only take
     * memory from the program (on the 68020 test machine 3-4 MB of 8, which three AGA demos then missed) */
    int lean = whole && memmode == ZV_MEM_ALL && zh_lean(&inf, len, info.chip_free, avail);
    if (lean) {                         /* the largest chip hunk must find a free piece of chip RAM now (path B puts it
                                         * there), and the other ones a piece of fast RAM: all together below 16 MB
                                         * (16.19, MEMA_LOW), or at least the largest one anywhere; path B then puts
                                         * them below 16 MB where they fit (region, above: path A's AllocMem starts low
                                         * too, and a 1992 demo, sumea, showed nothing on the 68030 machine with its
                                         * hunks in 32-bit RAM); else path A */
        u32 big[2] = { 0, 0 }, fast = 0;
        P.chip_end = info.chip_total;
        for (u32 i = 0; i < inf.nhunks; i++) {
            zu32 memf, sz = zh_hunk_size(head, &inf, i, &memf);
            int k = (memf & ZMEMF_CHIP) != 0;
            big[k] = sz > big[k] ? sz : big[k];
            if (!k)
                fast += (sz + 8 + 15) & ~15u;
        }
        void *m = big[1] ? sys_memalloc_chip((big[1] + 8 + 15) & ~15u) : 0;
        if (big[1] && !m)
            lean = 0;
        if (m)
            sys_memfree(m);
        m = lean && fast ? fast_region(fast, 1) : 0;
        if (!m && lean && fast)
            m = fast_region((big[0] + 8 + 15) & ~15u, 0);
        if (fast && !m)
            lean = 0;
        if (m)
            sys_memfree(m);
    }
    if (lean)                           /* 16.19: this line was lost in round 8's last commit, which left path B for a
                                         * big plain program unused */
        whole = 0;
    if (!whole && inf.ovl) {
        dprintf(2, "zine: %s does not fit in memory: its file (%u KB, all in memory during the session: it is "
                "overlaid) and its hunks (%u KB) need more than the %u KB free\n", name, len >> 10, hunks >> 10,
                avail >> 10);
        return 1;
    }
    if (!whole && hunks > avail) {
        dprintf(2, "zine: %s does not fit in memory: its hunks need %u KB, more than the %u KB free\n", name,
                hunks >> 10, avail >> 10);
        return 1;
    }
    if (!whole && inf.bytes[1] > info.chip_free) {
        dprintf(2, "zine: %s does not fit in memory: it is loaded from its file before the hand-over (its file and "
                "its hunks do not fit together), and its chip RAM hunks (%u KB) need more than the %u KB of chip RAM "
                "Zenix has free now\n", name, inf.bytes[1] >> 10, info.chip_free >> 10);
        return 1;
    }
    /* the volume (5.6, 16.12): the program's directory with its subdirectories (16.10), at most ZV_MAXFILES (2000) entries and
     * 48 MB, in half the fast RAM the program leaves free (its hunks, and its file in path A: a program reads its
     * data files into memory of its own, so as much again stays for that). Over that: archives and disk images left
     * out first, then the largest files until the rest fits; each left out file is named (the first 5). */
    u32 dl = setdir ? 0 : (u32)(name - path);
    if (dl >= sizeof W.path - 64)       /* audit 2026-12-24 ZINE-11: it silently took the current directory instead */
        die("zine: %s: the program's path is too long", path);
    memcpy(W.path, path, dl);
    W.path[dl] = 0;
    if (!dl)
        strcpy(W.path, "./");
    W.top = strlen(W.path);
    W.path[--W.top] = 0;                /* without its '/' (the walk puts one before each name) */
    W.sz = malloc(ZV_MAXFILES * sizeof *W.sz);
    W.top++;
    walk_all();                         /* pass 1: count */
    u32 nent = W.n, fneed = (memmode == ZV_MEM_CHIP ? 0 : inf.bytes[0] + inf.bytes[2]) + (whole ? len : 0);
    if (setdir)                         /* the set's program is loaded later, from the volume, and may unpack itself */
        fneed += 2 * setprog;
    u32 budget = info.fast_free > fneed ? (info.fast_free - fneed) / 2 : 0;
    if (setimg && !setboot) {           /* (d138 9.9) its files first: it starts from them */
        u32 f = zv_need(nent + (u32)dset.n + 1, W.bytes, nent + 1);
        budget -= img_plan(f < budget ? budget - f : 0);
    }
    if (setboot) {                      /* (d138 9.3) the images first; the disks' files only where they fit too */
        budget -= img_plan(budget);
        if (setboot && (W.over || !zv_fits(nent + (u32)dset.n + 1, W.bytes, budget))) {
            for (int k = 0; k < dset.n; k++)
                dset.d[k].kind &= ~DK_FILES;
            nent = W.n = W.bytes = W.over = W.nsz = W.dn = W.druns = W.dbytes = 0;
            dprintf(2, "zine: %s's files are left out, its disks' images need the memory: AmigaDOS finds nothing on them\n", name);
        }
    }
    W.thr = 0xFFFFFFFFu;
    u32 vbytes = W.bytes;
    if (setdir && (W.over || !zv_fits(nent + (u32)dset.n + 1, vbytes, budget))) {     /* never with files missing */
        if (W.over)
            dprintf(2, "zine: %s holds more than %u files and folders, more than ZINE's volume takes\n", name, ZV_MAXFILES);
        else
            dprintf(2, "zine: %s's disks hold %u KB; ZINE's volume takes %u KB on this machine now: not started\n", name,
                    (vbytes + 1023) >> 10, budget >> 10);
        return 1;
    }
    u32 small = 0;                      /* 16.62: the files that cannot fill the memory */
    for (u32 i = 0; !W.over && W.sz && i < W.nsz; i++)
        if ((W.sz[i] & ~ZA_ARCH) < ZV_DISKMIN)
            small += W.sz[i] & ~ZA_ARCH;
    if (!W.over && W.sz && W.pn && !W.solid && !zv_fits(nent + 1, vbytes, budget) && zv_fits(nent + 1, small, budget)) {
        W.thr = ZV_DISKMIN - 1;         /* every larger file stays on the disk, its programs too: the memory is the program's */
        vbytes = small;
        W.druns += W.pruns + 8 * W.pn;
    } else if (!W.over && W.sz && !zv_fits(nent + 1, vbytes, budget)) {
        u32 na = 0;                     /* without the archives and disk images */
        for (u32 i = 0; i < W.nsz; i++)
            if (!(W.sz[i] & ZA_ARCH))
                na += W.sz[i];
        W.noarch = 1;
        vbytes = na;
        if (!zv_fits(nent + 1, na, budget)) {   /* the smallest files first: the largest size that still fits */
            for (u32 i = 1; i < W.nsz; i++)     /* (a few hundred at most: insertion sort) */
                for (u32 j = i; j && W.sz[j - 1] > W.sz[j]; j--) {
                    u32 t = W.sz[j];
                    W.sz[j] = W.sz[j - 1], W.sz[j - 1] = t;
                }
            u32 sum = 0, i = 0;
            W.thr = 0;
            while (i < W.nsz && !(W.sz[i] & ZA_ARCH)) {
                u32 k = i, add = 0;     /* all files of this size, or none */
                while (k < W.nsz && W.sz[k] == W.sz[i])
                    add += W.sz[k++];
                if (add > ZV_MAXBYTES || sum + add > budget || sum + add > ZV_MAXBYTES)
                    break;
                sum += add;
                W.thr = W.sz[i];
                i = k;
            }
            vbytes = sum;
        }
        dprintf(2, "zine: %s's directory holds %u KB, more than ZINE's volume takes on this machine now (%u KB: "
                "half the fast RAM the program leaves free); %s are left out, a program that loads them will not "
                "find them\n", name, (W.bytes + 1023) >> 10, budget >> 10,
                W.thr == 0xFFFFFFFFu ? "its archives and disk images" : !inmem && !dv_off ?
                "its archives and disk images (and its largest files that cannot stay on the disk)" :
                "its archives, disk images and largest files");
    }
    if (W.over) {
        dprintf(2, "zine: only %s goes into ZINE's volume: its directory holds more than %u files and directories: "
                "a program that loads files may not find them; give it a directory of its own\n", name, ZV_MAXFILES);
        nent = 0, vbytes = 0;
    }
    /* Zenix's Amiga fonts (16.13): /usr/share/fonts/amiga goes into the volume's FONTS (diskfont's OpenDiskFont looks
     * there), when it fits in what the program's files leave of the budget and the ZV_MAXFILES entries; else left out, said */
    u32 fn = 0, fbytes = 0;
    static char wpath[sizeof W.path];
    {
        u32 n0 = W.n, b0 = W.bytes, *sz0 = W.sz, top0 = W.top;
        memcpy(wpath, W.path, sizeof wpath);
        int over0 = W.over;
        W.n = W.bytes = 0, W.over = 0, W.sz = 0, W.fonts = 1;
        strcpy(W.path, FONTDIR);
        W.top = sizeof FONTDIR;
        walk(sizeof FONTDIR - 1, 0, 0);
        fn = W.n, fbytes = W.bytes;
        if (fn && (W.over || !zv_fits(nent + fn + 2, vbytes + fbytes, budget))) {
            dprintf(2, "zine: the Amiga fonts in " FONTDIR " (%u KB) are left out: ZINE's volume has no room for them "
                    "on this machine now; a program that opens one of them will not find it\n", (fbytes + 1023) >> 10);
            fn = fbytes = 0;
        }
        W.n = n0, W.bytes = b0, W.sz = sz0, W.top = top0, W.over = over0, W.fonts = 0;
        memcpy(W.path, wpath, sizeof wpath);
    }
    static const char *const takelib[2][2] = { { TAKELIB, "layers.library" }, { ASKLIB, "tintui.library" } };
    struct ustat ls[2];                 /* 16.25: the libraries kept as files, read by the programs that ask */
    for (int i = 0; i < 2; i++) {
        if (sys_stat(takelib[i][0], &ls[i]) || !zv_fits(nent + fn + 10, vbytes + fbytes + ls[i].size, budget))
            ls[i].size = 0;
        fn++, fbytes += ls[i].size;
    }
    fn += 1 + sizeof libfile / sizeof libfile[0];
    mine_find();
    for (int i = 0; i < nmine; i++)
        if (zv_fits(nent + fn + 1, vbytes + fbytes + mine[i].size, budget))
            fn++, fbytes += mine[i].size;
        else {
            dprintf(2, "zine: %s, which you added, is left out: ZINE's volume has no room for it on this machine now\n", mine[i].name);
            mine[i].size = 0;
        }
    u32 pf = whole ? len : 0;           /* the program's file in the volume */
    u32 druns = W.druns + 8 * W.dn;     /* 16.23: the runs, and room for a few more each (the files may change) */
    if (W.thr != 0xFFFFFFFFu && W.sz && !inmem && !dv_off)
        for (u32 i = 0; i < W.nsz; i++) /* and 16 for each file the budget leaves out (it may stay on the disk) */
            if (!(W.sz[i] & ZA_ARCH) && W.sz[i] > W.thr)
                druns += 16;
    if (setdir)                         /* (d138 8.6) what the program writes on the disks comes back in here */
        druns += SAVEROOM / sizeof(struct zv_run);
    u32 vsize = zv_need(nent + fn + 3 + (u32)dset.n, vbytes + fbytes + pf + druns * sizeof(struct zv_run), nent + fn + 1) + simgn;
    u8 *data;
    W.vol = sys_memalloc(vsize);
    if (!W.vol || zv_init(W.vol, vsize, nent + fn + 3 + (u32)dset.n, setdir ? dset.d[0].vol[0] ? dset.d[0].vol : "DF0" : "ZINE"))
        die("zine: not enough memory for %s", name);
    if (whole) {                        /* path A: the file read straight into the volume */
        if (zv_add(W.vol, 0, name, 0, st.mode, zlocal(st.mtime), len, &data) < 0)
            die("zine: not enough memory for %s", name);
        if (rd_file(0, 0, data, len))
            die("zine: %s", zwhy("cannot be read"));
        if (inf.ovl) {                  /* checked again whole, its parts too (16.6) */
            if (zh_check(data, len, name, &inf, msg, sizeof msg))
                die("zine: %s", msg);
            hunks = inf.bytes[0] + inf.bytes[1] + inf.bytes[2] + inf.node_max + inf.ovl_words * 4 +
                    (inf.tabsize + 1) * 4;
            if (hunks > avail - len) {
                dprintf(2, "zine: %s does not fit in memory: its file (%u KB, all in memory during the session) and "
                        "its hunks (%u KB) need more than the %u KB free\n", name, len >> 10, hunks >> 10, avail >> 10);
                return 1;
            }
        }
    }
    if (inf.ovl && inf.nodes)
        dprintf(1, "ZINE: %s is overlaid: %u later parts (%u KB together, the largest %u KB), loaded from memory "
                "when it asks for them\n", name, inf.nodes, (inf.node_all + 1023) >> 10, (inf.node_max + 1023) >> 10);
    else if (inf.ovl)                   /* a cruncher's data container (Spaceballs' Peek): d29 16.7 */
        dprintf(1, "ZINE: %s keeps %u KB of data after its overlay table and reads it itself through its overlay "
                "file, from memory\n", name, (len - inf.end + 1023) >> 10);
    if (nent || setdir) {
        W.path[W.top - 1] = 0;
        W.dn = W.dbytes = 0;
        walk_all();                     /* pass 2: fill */
        if (W.dn)
            dprintf(1, "ZINE: %u of %s's files (%u KB) stay on the disk: ZINE reads them from there as it asks\n",
                    W.dn, name, (W.dbytes + 1023) >> 10);
        if (W.left > 5)
            dprintf(2, "zine: and %u more files left out (%u KB together)\n", W.left - 5, (W.leftbytes + 1023) >> 10);
    }
    if (fn) {                           /* the fonts into FONTS (the program's own, or one made for them) */
        zu32 fd;
        int e = zv_find(W.vol, 0, "FONTS:", &fd);
        if (e)
            e = zv_add(W.vol, 0, "Fonts", 1, S_IFDIR | 0755, zlocal(sys_time()), 0, 0);
        else
            e = (int)fd;
        if (e > 0) {
            W.fonts = 1, W.thr = 0xFFFFFFFFu, W.noarch = 0, W.left = 0;
            strcpy(W.path, FONTDIR);
            W.top = sizeof FONTDIR;
            walk(sizeof FONTDIR - 1, (u32)e, 0);
            W.fonts = 0;
        }
    }
    {                                   /* into LIBS (the program's own, or one made for it), what it does not bring itself */
        zu32 ld, have;
        int e = zv_find(W.vol, 0, "LIBS:", &ld), fd;
        e = e ? zv_add(W.vol, 0, "Libs", 1, S_IFDIR | 0755, zlocal(sys_time()), 0, 0) : (int)ld;
        for (int i = 0; e > 0 && i < 2; i++) {
            const char *const *t = takelib[i];
            if (!ls[i].size || !zv_find(W.vol, (u32)e, t[1], &have) || (fd = sys_open(t[0], 0)) < 0)
                continue;
            if (zv_add(W.vol, (u32)e, t[1], 0, ls[i].mode, zlocal(ls[i].mtime), ls[i].size, &data) > 0 &&
                sys_read(fd, data, ls[i].size) != (int)ls[i].size)
                dprintf(2, "zine: %s: %s\n", t[0], zwhy("cannot be read"));
            sys_close(fd);
        }
        for (u32 i = 0; e > 0 && i < sizeof libfile / sizeof libfile[0]; i++)
            if (zv_find(W.vol, (u32)e, libfile[i], &have))
                zv_add(W.vol, (u32)e, libfile[i], 0, S_IFREG | 0644, zlocal(sys_time()), 0, &data);
        for (int i = 0; e > 0 && i < nmine; i++) {      /* the user's own (16.44) */
            if (!mine[i].size || !zv_find(W.vol, (u32)e, mine[i].name, &have) || (fd = sys_open(mine[i].path, 0)) < 0)
                continue;
            if (zv_add(W.vol, (u32)e, mine[i].name, 0, S_IFREG | 0644, zlocal(sys_time()), mine[i].size, &data) > 0 &&
                sys_read(fd, data, mine[i].size) != (int)mine[i].size)
                dprintf(2, "zine: %s: %s\n", mine[i].path, zwhy("cannot be read"));
            sys_close(fd);
        }
    }
    u8 *vol = W.vol;
    static struct zv_img imgs[ZV_MAXDISK];      /* (the program can write over the volume's own) */
    if (setimg) {
        if (zv_images(vol, simgn) < 0)
            die("zine: not enough memory for %s", name);
        img_fill();
        ((struct zv_hdr *)vol)->boot = setboot ? 1 : 2;
        for (int k = 0; k < dset.n && !setboot; k++)
            if (dset.d[k].kind & DK_FILES)
                ((struct zv_hdr *)vol)->ro |= 1u << k;
        memcpy(imgs, ((struct zv_hdr *)vol)->img, sizeof imgs);
    }
    ((struct zv_hdr *)vol)->now = zlocal(sys_time());  /* dos DateStamp's clock (16.13): local time (D128) */
    ((struct zv_hdr *)vol)->mem = memmode;
    if (memmode != ZV_MEM_ALL)
        dprintf(1, "ZINE: %s sees %s (%s)\n", name, memmode == ZV_MEM_CHIP ? "chip RAM only" :
                "chip RAM and the fast RAM below 16 MB only", memmode == ZV_MEM_CHIP ? "-c" : "-l");
    /* a 68040 or 68060 (AttnFlags; a 68060 without 68060.library at boot says 68040, so then both): Motorola's
     * packages for what the CPU lacks (16.14); not on Emu68's 68040, which runs every instruction itself (its 68060
     * lacks what a real one does) */
    if ((info.attn & 0x80) || ((info.attn & 0x08) && !(info.size >= UZINE_INFO_MACHINE && (info.machine & UZI_EMU68)))) {
        struct zv_hdr *vh = (struct zv_hdr *)vol;
        vh->sp[0] = load_sp("/lib/zine/sp060", 60, &vh->sp_size[0]);
        if (!(info.attn & 0x80))
            vh->sp[1] = load_sp("/lib/zine/sp040", 40, &vh->sp_size[1]);
    }
    u32 bsize, blob = load_blob(&bsize);
    /* the ZINE block: the saved chip RAM (Zenix's used chip blocks, low memory), the plan, the stack, the libraries.
     * 16.18: 128 KB beside the saved chip RAM (it was 256 KB; the blob used about 75 KB of it on the test machines,
     * and the block's end borders the program's largest free chunk, so what it holds back is missed in one piece);
     * the blob gives the rest to the program (zp_give), and asks for more when it is short (b->need, below) */
    u32 ksize = info.chip_total - info.chip_free + (128u << 10);
    struct zine_blk *b = sys_memalloc(ksize);
    if (!b)
        die("zine: not enough memory for ZINE's own %s", "block");
    /* path B: the hunks loaded now, after the volume, the blob and the ZINE block have their fast RAM (else they
     * could only be had in chip RAM, which is the program's) */
    if (!whole) {
        zu32 preseg = 0;
        struct zh_seg *work = malloc(inf.nhunks * sizeof *work + 8);
        P.chip_end = info.chip_total;
        struct zh_ops ops = { pre_alloc, pre_free, 0 };
        int e = !work ? -ENOMEM : pre_plan(head, &inf);
        if (!e)
            e = zh_load_rd(head, hlen, len, &rd, &inf, &ops, work, &preseg);
        if (e) {
            dprintf(2, "zine: %s could not be loaded from its file: %s\n", name, e == -ENOMEM ?
                    "not enough memory in one piece for its hunks" : "its file changed, or a read failed");
            return 1;
        }
        free(work);
        if (setboot)
            ;
        else if (setdir)
            dprintf(1, "ZINE: %s: %d disk%s (%u KB)\n", name, dset.n, dset.n == 1 ? "" : "s", (vbytes + 1023) >> 10);
        else if (lean)
            dprintf(1, "ZINE: %s is loaded from its file now; its file (%u KB) is not kept during the session, which "
                    "leaves the program that much more memory\n", name, len >> 10);
        else
            dprintf(1, "ZINE: %s is loaded from its file now (its file, %u KB, and its hunks, %u KB, do not fit in "
                    "memory together); its file is not kept during the session\n", name, len >> 10, hunks >> 10);
        struct zv_hdr *vh = (struct zv_hdr *)vol;
        vh->pre_seg = preseg;
        vh->nkeep = P.n;
        for (u32 i = 0; i < P.n; i++)
            vh->keep[i].addr = P.r[i].base, vh->keep[i].size = P.r[i].size;
    }
    sys_close(pfd);
    free(head);
    for (int tries = 0; tries < 2; tries++) {
        if (tries && !(b = sys_memalloc(ksize)))
            die("zine: not enough memory for ZINE's own %s", "block");
        memset(b, 0, sizeof *b);
        b->magic = ZB_MAGIC;
        b->size = ksize;
        strncpy(b->name, name, sizeof b->name - 1);
        latin1_of(b->name);
        u32 n = 0;
        if (setin[0]) {                 /* (d138) the set's program, before its arguments */
            snprintf(b->args, ZB_ARGMAX, strchr(setin, ' ') ? "\"%s\"" : "%s", setin);
            n = strlen(b->args);
        }
        if (setboot) {                  /* (d138 9.5) diskstart's own word; the set takes no arguments */
            strcpy(b->args, "-b");
            n = 2;
        }
        for (int i = 2; i < argc && !setboot; i++) {
            u32 l = strlen(argv[i]);
            if (n + l + 2 > ZB_ARGMAX)
                die("zine: the arguments are longer than %s bytes", "255");
            if (n)
                b->args[n++] = ' ';
            memcpy(b->args + n, argv[i], l);
            n += l;
        }
        latin1_of(b->args);             /* (the block is cleared: a 0 ends them) */
        n = strlen(b->args);
        b->args[n++] = '\n';
        b->args[n] = 0;
        b->arglen = n;
        if (!tries)
            dprintf(1, "ZINE: handing the machine to %s (Ctrl+Esc, or both mouse buttons for 3 seconds, stops it)\n", name);
        struct uzine_go g = { sizeof g, blob, bsize, (u32)vol, vsize, (u32)b, ksize, 0 };
        r = zine_sys(ZINE_GO, &g, 0);
        if (r != -ENOMEM || !b->need || b->need <= ksize)
            break;
        ksize = b->need;                /* Zenix's memory changed since ZINE_INFO: once more with the size asked */
        sys_memfree(b);
    }
    switch (r) {
    case 0:
        break;
    case -EPERM:
        die("zine: not allowed here (only at the Amiga's own console, or from the desktop's %s)", "Amiga Programs");
        break;
    case -EBUSY:
        die("zine: not now (another ZINE session, an update not yet confirmed, or the display did not let go of %s)",
            "the screen");
        break;
    case -ENOEXEC:
        die("zine: ZINE's files and the kernel are from different versions: %s", "finish the update first");
        break;
    case -ENODEV:
        die("ZINE needs fast RAM (%s)", "this machine has only chip RAM, or ZINE's memory is not in fast RAM");
        break;
    case -ENOSPC:
        die("zine: Zenix holds more than half of the fast RAM at the moment: %s", "stop some programs first");
        break;
    case -EIO:
        die("zine: a filesystem did not answer the sync: %s", "not handing over");
        break;
    default:
        die("zine: the hand-over failed (%s)", zstrerror(r) ? zstrerror(r) : "unknown error");
    }
    if (b->outlen > ZB_OUTMAX)          /* audit 2026-12-24 ZINE-10: the block was in the program's reach: its count is
                                         * not trusted (it made zine print its own memory past the block) */
        b->outlen = ZB_OUTMAX;
    if (b->outlen)
        sys_write(1, b->out, b->outlen);
    if (b->outlen && b->out[b->outlen - 1] != '\n')
        dprintf(1, "\n");
    if (b->outlost)
        dprintf(1, "ZINE: %u more bytes of output were not kept\n", b->outlost);
    dprintf(1, "ZINE: %s had %u KB chip and %u KB fast RAM\n", name, b->chip_free >> 10, b->fast_free >> 10);
    if (b->how != ZH_RETURN && b->how != ZH_EXIT && b->how != ZH_REBOOT && b->how != ZH_STOPPED)
        ((struct zv_hdr *)vol)->dirty = 0;      /* (a program that crashed: its disks stay as they were) */
    if (setdir && ((struct zv_hdr *)vol)->nsave + ((struct zv_hdr *)vol)->lost + ((struct zv_hdr *)vol)->dirty) {
        if (sys_setuid(ruid) < 0)       /* (d138 8.6) as the user, before anything the program left is followed */
            die("zine: %s", zwhy("permission denied"));
        if (strstr(setdir, "/Work/.inst-"))     /* (8.10) not installed: the folder goes */
            dprintf(1, "ZINE: what %s wrote on its disks is not kept (zine install keeps a set and what is written on it)\n", name);
        else
            dk_keep(setdir, &dset, vol, vsize, imgs);
    }
    int rc = 1;
    switch (b->how) {
    case ZH_RETURN:
    case ZH_EXIT:
        dprintf(1, "ZINE: %s ended (return code %d) after %u s; Zenix is back\n", name, b->code, b->secs);
        rc = b->code & 255;
        break;
    case ZH_REBOOT:
        dprintf(1, "ZINE: %s asked to restart the machine; Zenix is back instead\n", name);
        break;
    case ZH_STOPPED:
        dprintf(1, "ZINE: %s was stopped by hand after %u s; Zenix is back\n", name, b->secs);
        rc = 0;
        break;
    case ZH_UNSUP: {
        const char *lib = b->lib < NLIBS ? libs[b->lib] : "a library";
        const char *fn = b->lib < NLIBS ? zl_name(lib, b->lvo) : 0;
        if (!fn && b->lib < NLIBS)
            fn = zl_name40(lib, b->lvo);
        dprintf(1, "ZINE: %s called %s %s%s(offset -%u, from %08x), which ZINE does not support yet: stopped\n",
                name, lib, fn ? fn : "", fn ? " " : "", b->lvo, b->pc);
        if (b->lib == 3 || b->lib == 13)                /* Intuition's and GadTools': gadgets, windows that change size: a program for the Workbench */
            dprintf(1, "ZINE: %s looks like a program for a window: in Zenith, \"zine -w\" runs it in one\n", name);
        break;
    }
    case ZH_CRASH:
        if (b->vec == 11 && fpu_missing(b->addr))
            dprintf(1, "ZINE: %s crashed: line F instruction at %08x (instruction %04x %04x: %s, which this CPU "
                    "does not have in hardware; AmigaOS's 68040/68060.library emulates it, ZINE only on a 68040 or 68060 with an "
                    "FPU)\n", name, b->pc,
                    b->addr >> 16, b->addr & 0xFFFF, fpu_missing(b->addr));
        else if (b->vec == 4 || b->vec == 10 || b->vec == 11 || b->vec == 61)
            dprintf(1, "ZINE: %s crashed: %s at %08x (instruction %04x %04x)\n", name, vecname(b->vec), b->pc,
                    b->addr >> 16, b->addr & 0xFFFF);
        else if (vecname(b->vec))
            dprintf(1, "ZINE: %s crashed: %s at %08x (access %08x)\n", name, vecname(b->vec), b->pc, b->addr);
        else if (b->vec >= 32 && b->vec < 48)
            dprintf(1, "ZINE: %s crashed: trap #%u at %08x\n", name, b->vec - 32, b->pc);
        else
            dprintf(1, "ZINE: %s crashed: exception %u at %08x\n", name, b->vec, b->pc);
        break;
    case ZH_ALERT:
        dprintf(1, "ZINE: %s crashed (alert %08x%s)\n", name, b->addr,
                (b->addr & 0x7FFFFFFFu) == 0x0700000Cu ? ": its overlay supervisor could not load a part" : "");
        break;
    case ZH_STOP:
        dprintf(1, b->why == ZS_WAIT ? "ZINE: %s waits for a signal nothing can send: stopped\n" :
                   "ZINE: %s uses graphics' own displays, which ZINE does not support yet: stopped\n", name);
        break;
    case ZH_LOAD:
        dprintf(1, "ZINE: %s could not be loaded (%s)\n", name, b->why == ZS_NOMEM ? "not enough memory" :
                b->why == ZS_NOFILE ? "not in ZINE's volume" : "a damaged file");
        break;
    default:
        dprintf(1, "ZINE: %s ended in an unknown way (%u)\n", name, b->how);
    }
    return rc;
}
