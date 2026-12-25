/* SPDX-License-Identifier: GPL-2.0-only */
#ifdef ZHOST
#include "../tools/host/zhost.h"           /* the host tests (tools/host/fsd-host.c built with -DEXFATD) */
#else
#include "libz.h"
#include "ztz.h"
typedef unsigned char u8;
typedef unsigned short u16;
#endif
#include "../kernel/fsproto.h"
#include "../kernel/diskproto.h"
#include "../kernel/fsperm.h"
#include "diskcall.h"
#include "volid.h"
#include "utf16name.h"
#include "fattime.h"

/* exfatd DEVICE -id START,SIZE [-o OPTIONS]: exFAT volumes (USB sticks, SD cards), a file service started by mount(8) as
 * fs.DEVICE. Reading: docs/d47-exfat.md; writing: docs/d67-usb-writes.md; the format from Microsoft's exFAT specification
 * (2019). In short:
 * - Small: nothing of the FAT or the allocation bitmap is kept whole; 24 sectors of bitmap, FAT, directories and partial
 *   data are cached, 16 of a file's read ahead for small reads; whole sectors go straight between the caller and the disk.
 * - Every entry set's checksum is checked before it is used: a bad one is never followed. Everything read from the disk is
 *   untrusted: a damaged volume answers EIO, never crashes or hangs (tools/exfat-host-test.py, ASAN + UBSAN).
 * - Programs see 32-bit sizes: a file of 4 GB or more is listed with the size 4294967295 and its open answers EFBIG.
 * - Writes keep an order a power cut cannot turn into another file's data: data, the bitmap, the FAT, the directory
 *   entries, a disk flush between them; frees after the entry that named the clusters is on the disk. VolumeDirty is set
 *   while changes may be on the way and cleared at the clean moment (d67 5.1). */

typedef unsigned long long u64;

#define SECT       512u                /* the disk server's sector */
#define NCACHE     24                  /* sectors of bitmap, FAT, directories and partial data kept */
#define NWIN       16                  /* a file's sectors read ahead together for small reads */
#define NOPEN      64                  /* NFILE: every object the kernel holds open has a slot */
#define NPEND      16                  /* streams waiting to be freed at the commit */
#define SETMAX     32                  /* entries of a set this server changes (d67 5.3) */
#define COMMIT_TICKS 300               /* 3 s after the first change (fatd's) */
#define QUIET_TICKS  500               /* the clean moment: 5 s after the last commit */
#define DIR_MAX    (256u << 20)        /* the format's largest directory */
#define ROOT       1u
#define NAMEMAX    255                 /* UTF-16 units */
#define UTF8MAX    (NAMEMAX * 3 + 1)   /* a name as UTF-8 (a surrogate pair's 4 bytes are 2 units: never more) */
#define FAT_EOC    0xFFFFFFFFu
#define FAT_BAD    0xFFFFFFF7u
#define T_EOD      0x00                /* entry types (spec 6.2.1, 7) */
#define T_BITMAP   0x81
#define T_UPCASE   0x82
#define T_LABEL    0x83
#define T_FILE     0x85
#define T_STREAM   0xC0
#define T_NAME     0xC1
#define A_RO       0x01                /* FileAttributes (spec 7.4.4) */
#define A_DIR      0x10
#define A_ARC      0x20

enum { K_FILE, K_DIR, K_ODD };         /* K_ODD: an entry set with a critical secondary entry this server does not know:
                                        * listed, not opened (spec 8.2) */

/* the volume, from the boot sector (all checked in check_boot); in the disk server's 512-byte sectors */
static u32 dsh;                        /* the volume's sector is 512 << dsh bytes */
static u32 cb;                         /* a cluster is 1 << cb bytes (9 .. 25) */
static u32 fat_lba, heap_lba, nclus, root_clus, nsect, nfats;
/* the mount */
static int dport = -1, dh = -1;
static u32 maxsect = 1;
static u32 m_uid, m_gid, m_fmode = 0644, m_dmode = 0755;
static char devname[16];
static unsigned cuid, cgid, cng;
static unsigned short cgs[NGROUPS];
static int quitting, stale;
static u32 free_cnt = 0xFFFFFFFFu;     /* counted from the bitmap at the first statfs, then kept */
static u32 next_free = 2;              /* where the next search for a free cluster starts */
static u32 bm_first, bm_len;           /* the active allocation bitmap */
static u32 up_first, up_len;           /* the up-case table (read for a new name's hash, never written) */
static u8 up_nofat;                    /* its clusters are contiguous (no FAT chain) */
static u32 vflags;                     /* the boot sector's VolumeFlags (spec 3.1.13) */
/* writing (d67) */
static int readonly, force, want_ro, want_rw;
static int health;                     /* FS_HEALTH's FSH_DIRTY, FSH_WPROT: why it is read-only (mount says it) */
static int marked;                     /* VolumeDirty is set on the disk by us */
static int keep_mark;                  /* -o force over someone else's VolumeDirty: never cleared (d67 2.7) */
static int broken;                     /* a write failed: no change is made any more (d67 2.7) */
static int dirty;                      /* changes wait in the cache or as frees */
static u32 dirty_since;
static int need_flush;                 /* something was written since the last disk flush */
static int boot_write;                 /* the one moment the boot sector may be written: the dirty mark */

static u32 g16(const u8 *p) { return p[0] | (u32)p[1] << 8; }
static u32 g32(const u8 *p) { return p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
static u64 g64(const u8 *p) { return g32(p) | (u64)g32(p + 4) << 32; }
static void p16(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static void p32(u8 *p, u32 v) { p16(p, v); p16(p + 2, v >> 16); }
static void p64(u8 *p, u64 v) { p32(p, (u32)v); p32(p + 4, (u32)(v >> 32)); }

/* ---- the disk ---- */
static int dread(u32 lba, u32 n, void *buf)
{
    u8 *p = buf;
    if (stale) return -ESTALE;
    if (lba >= nsect || n > nsect - lba) return -EIO;
    while (n) {
        struct umsg m;
        u32 k = n < maxsect ? n : maxsect;
        m.type = DISK_READ; m.a[0] = (u32)dh; m.a[1] = lba; m.a[2] = k; m.a[3] = (u32)p;
        int r = disk_call(dport, &m);
        if (r < 0) {
            if (r == -ESTALE) stale = 1;   /* the stick was pulled or changed under the mount: nothing more is read */
            return r == -ESTALE ? r : -EIO;
        }
        lba += k; n -= k; p += k * SECT;
    }
    return 0;
}
static int err(void) { return stale ? -ESTALE : -EIO; }
/* a write failed: from now on nothing is changed (the dirty mark stays for the PC's check), said once */
static int fail_writes(int r)
{
    if (!broken) dprintf(1, "exfatd: %s: a write failed (%d): no more changes are made; the volume stays marked for a check\n", devname, r);
    broken = 1;
    return -EIO;
}
static int dwrite(u32 lba, u32 n, const void *buf)
{
    const u8 *p = buf;
    if (readonly) return -EROFS;          /* belt and braces: a read-only mount never writes the disk */
    if (broken) return -EIO;
    if (stale) return fail_writes(-ESTALE);
    if (lba >= nsect || n > nsect - lba || (lba < 24u << dsh && !boot_write)) return fail_writes(-EIO);  /* never the boot
                                                                                  * region, but the dirty mark's sector */
    need_flush = 1;
    while (n) {
        struct umsg m;
        u32 k = n < maxsect ? n : maxsect;
        m.type = DISK_WRITE; m.a[0] = (u32)dh; m.a[1] = lba; m.a[2] = k; m.a[3] = (u32)p;
        int r = disk_call(dport, &m);
        if (r < 0) { if (r == -ESTALE) stale = 1; return fail_writes(r); }
        lba += k; n -= k; p += k * SECT;
    }
    return 0;
}
static int dflush(void)
{
    struct umsg m;
    if (!need_flush) return 0;
    need_flush = 0;
    m.type = DISK_FLUSH; m.a[0] = (u32)dh;
    int r = disk_call(dport, &m);
    return r < 0 && r != -95 ? fail_writes(r) : 0;     /* -95: the disk cannot flush (said at the mount) */
}

/* ---- the sector cache: bitmap, FAT, directory and partial data sectors; the order of d67 2.5 when they go out ---- */
enum { C_DATA, C_BMP, C_FAT, C_DIR };
struct cblk { u32 lba, stamp; u8 kind, dirty, valid, pad; };
static struct cblk cache[NCACHE];
static u8 *cmem, *win;
static u32 cstamp, win_lba, win_n;
static u8 *cdata(struct cblk *c) { return cmem + (u32)(c - cache) * SECT; }
/* every dirty sector of a kind on the disk (two neighbours of a directory as one request), then a flush */
static int flush_kind(int kind)
{
    static u8 two[2 * SECT];
    for (u32 i = 0; i < NCACHE; i++) {
        struct cblk *c = &cache[i];
        if (!c->valid || !c->dirty || c->kind != kind) continue;
        struct cblk *nb = 0;
        if (kind == C_DIR)
            for (u32 j = 0; j < NCACHE; j++)
                if (cache[j].valid && cache[j].dirty && cache[j].kind == C_DIR && cache[j].lba == c->lba + 1) nb = &cache[j];
        int r;
        if (nb) {
            memcpy(two, cdata(c), SECT); memcpy(two + SECT, cdata(nb), SECT);
            r = dwrite(c->lba, 2, two);
            nb->dirty = 0;
        } else r = dwrite(c->lba, 1, cdata(c));
        if (r) return r;
        c->dirty = 0;
    }
    return dflush();
}
static int flush_upto(int kind)
{
    int r;
    for (int k = C_DATA; k <= kind; k++) if ((r = flush_kind(k))) return r;
    return 0;
}
/* LBA in the cache as KIND (a clean sector takes the kind asked); NOREAD: the caller overwrites all of it. 0 on an error */
static struct cblk *cget(u32 lba, int kind, int noread)
{
    struct cblk *c, *pick = 0;
    for (u32 i = 0; i < NCACHE; i++) {
        c = &cache[i];
        if (c->valid && c->lba == lba) { c->stamp = ++cstamp; if (!c->dirty) c->kind = (u8)kind; return c; }
    }
    for (u32 i = 0; i < NCACHE; i++) {     /* free or the oldest clean one, else the oldest dirty one */
        c = &cache[i];
        if (!c->valid) { pick = c; break; }
        if (!pick || (pick->dirty && !c->dirty) || (pick->dirty == c->dirty && c->stamp < pick->stamp)) pick = c;
    }
    if (pick->valid && pick->dirty && flush_upto(pick->kind)) return 0;   /* what must come before it goes first */
    pick->valid = 0;
    if (!noread && dread(lba, 1, cdata(pick))) return 0;
    if (noread) memset(cdata(pick), 0, SECT);
    pick->lba = lba; pick->kind = (u8)kind; pick->dirty = 0; pick->valid = 1; pick->stamp = ++cstamp;
    return pick;
}
/* FAT and directory sectors for reading; a pointer lasts until the next call */
static const u8 *sect(u32 lba)
{
    struct cblk *c = cget(lba, C_DIR, 0);
    return c ? cdata(c) : 0;
}
/* writable: LBA's bytes, marked dirty as KIND */
static u8 *sect_w(u32 lba, int kind)
{
    struct cblk *c = cget(lba, kind, 0);
    if (!c) return 0;
    c->dirty = 1; c->kind = (u8)kind;
    return cdata(c);
}
/* before a transfer past the cache: WRITING drops the cached copies it overwrites (and the window's), reading writes the
 * changed ones first */
static int cache_range(u32 lba, u32 n, int writing)
{
    if (writing && win_n && lba < win_lba + win_n && win_lba < lba + n) win_n = 0;
    for (u32 i = 0; i < NCACHE; i++) {
        struct cblk *c = &cache[i];
        if (!c->valid || c->lba < lba || c->lba - lba >= n) continue;
        if (writing) c->valid = 0;
        else if (c->dirty) {
            int r = dwrite(c->lba, 1, cdata(c));
            if (r) return r;
            c->dirty = 0;
        }
    }
    return 0;
}

/* ---- clusters ---- */
static int clus_ok(u32 c) { return c >= 2 && c - 2 < nclus; }
/* Audit 2026-12-24 FS-05: the volume's own clusters - the allocation bitmap's run, the up-case table's run, the root
 * directory's first cluster - are no file's. A damaged entry or chain that names one would, when the file is removed,
 * free the bitmap's own clusters (the next file's data then lands on the bitmap), or, when it is written, write
 * over them. A stream that reaches one is damage: EIO, and no more changes are made to the volume. Both tables must
 * be in one piece for this (they are, as every formatter writes them): a volume where they are not is read-only */
static u32 sys_first[2], sys_n[2], sys_root;
static int sys_clus(u32 c) { return c - sys_first[0] < sys_n[0] || c - sys_first[1] < sys_n[1] || c == sys_root; }
static int sys_run(u32 first, u32 n)   /* does [first, first + n) hold one? */
{
    for (int i = 0; i < 2; i++)
        if (sys_n[i] && (sys_first[i] - first < n || first - sys_first[i] < sys_n[i])) return 1;
    return sys_root - first < n;
}
static int sys_damage(u32 c)
{
    if (!broken) dprintf(1, "exfatd: %s: damaged: cluster %u of the volume's own tables is named as a file's: no more changes are made. Check the volume on a PC\n", devname, c);
    broken = 1;
    return -EIO;
}
static u32 clus_lba(u32 c) { return heap_lba + ((c - 2) << (cb - 9)); }
/* the cluster after C in its chain into *NX. 0, or -EIO: free, bad, out of range or the end (a chain shorter than its
 * length) */
static int fat_next(u32 c, u32 *nx)
{
    const u8 *s = sect(fat_lba + (c >> 7));
    if (!s) return err();
    u32 v = g32(s + (c & 127) * 4);
    if (!clus_ok(v)) return -EIO;      /* FAT_EOC, FAT_BAD, 0, 1, past the heap: none of them goes on */
    *nx = v;
    return 0;
}
static int fat_set(u32 c, u32 v)
{
    u8 *s = sect_w(fat_lba + (c >> 7), C_FAT);
    if (!s) return err();
    p32(s + (c & 127) * 4, v);
    return 0;
}

/* a stream: a file's or a directory's clusters, contiguous (NoFatChain) or a FAT chain, with a cursor so that reading in
 * order costs one FAT entry per cluster */
struct stream {
    u32 first, nclu, size, vdl;        /* first cluster (0: none), clusters, bytes, valid data length (bytes) */
    u8 nofat, sys, pad[2];             /* sys: the bitmap's, the up-case table's or the root's own stream (FS-05) */
    u32 cidx, ccl;                     /* the cursor: the cluster of index cidx is ccl */
};
/* the cluster of index IDX into *CL. With RUN: how many clusters from it lie one after the other on the disk, at most
 * *RUN (and the cursor is left at the run's last). 0, or -EIO */
static int stream_clus(struct stream *s, u32 idx, u32 *cl, u32 *run)
{
    if (idx >= s->nclu || !s->first) return -EIO;
    if (s->nofat) {
        *cl = s->first + idx;
        if (run && *run > s->nclu - idx) *run = s->nclu - idx;
        return 0;
    }
    if (idx < s->cidx || !s->ccl) { s->cidx = 0; s->ccl = s->first; }
    while (s->cidx < idx) {
        u32 nx;
        int r = fat_next(s->ccl, &nx);
        if (!r && !s->sys && sys_clus(nx)) r = sys_damage(nx);
        if (r) { s->ccl = 0; return r; }
        s->ccl = nx; s->cidx++;
    }
    *cl = s->ccl;
    if (run) {
        u32 want = *run, n = 1;
        if (want > s->nclu - idx) want = s->nclu - idx;
        while (n < want) {
            u32 nx;
            int r = fat_next(s->ccl, &nx);
            if (!r && !s->sys && sys_clus(nx)) r = sys_damage(nx);
            if (r) { s->ccl = 0; return r; }
            if (nx != s->ccl + 1) break;
            s->ccl = nx; s->cidx++; n++;
        }
        *run = n;
    }
    return 0;
}
/* the 32 bytes at byte OFF of directory D (OFF a multiple of 32, below its size), their sector into *LBA; 0 with *E set
 * on an error: -ESTALE, -EIO (the sector), 1 (the chain broke before it: nothing after it can be reached either) */
static const u8 *dent(struct stream *d, u32 off, int *e, u32 *lba)
{
    u32 cl;
    int r = stream_clus(d, off >> cb, &cl, 0);
    if (r) { *e = r == -ESTALE ? r : 1; return 0; }
    *lba = clus_lba(cl) + ((off & ((1u << cb) - 1)) >> 9);
    const u8 *s = sect(*lba);
    if (!s) { *e = err(); return 0; }
    return s + (off & 511);
}
/* the same, writable (marked dirty) */
static u8 *dent_w(struct stream *d, u32 off)
{
    u32 cl;
    if (stream_clus(d, off >> cb, &cl, 0)) return 0;
    u8 *s = sect_w(clus_lba(cl) + ((off & ((1u << cb) - 1)) >> 9), C_DIR);
    return s ? s + (off & 511) : 0;
}

/* ---- the allocation bitmap (spec 7.1): a sector at a time through the cache, its clusters a FAT chain ---- */
static struct stream bmst;
/* the bitmap's byte for cluster C: its sector's bytes (WRITE: marked dirty) and the byte's place in it */
static u8 *bm_byte(u32 c, int write, u32 *at)
{
    u32 b = (c - 2) >> 3, cl;
    if (stream_clus(&bmst, b >> cb, &cl, 0)) return 0;
    u32 lba = clus_lba(cl) + ((b & ((1u << cb) - 1)) >> 9);
    *at = b & 511;
    if (write) return sect_w(lba, C_BMP);
    struct cblk *k = cget(lba, C_BMP, 0);
    return k ? cdata(k) : 0;
}
static int bm_get(u32 c)
{
    u32 at;
    u8 *p = bm_byte(c, 0, &at);
    return p ? (p[at] >> ((c - 2) & 7)) & 1 : -EIO;
}
static int bm_put(u32 c, int used)
{
    u32 at;
    if (sys_clus(c)) return sys_damage(c);     /* (FS-05) neither given out nor given back, whatever named it */
    u8 *p = bm_byte(c, 1, &at);
    if (!p) return err();
    u8 bit = (u8)(1u << ((c - 2) & 7));
    p[at] = used ? p[at] | bit : p[at] & (u8)~bit;
    return 0;
}

/* ---- names and times ---- */
static u16 q[NAMEMAX + 1];             /* the name asked for (UTF-16) */
static u32 q_len;
static char u8name[UTF8MAX];

/* an exFAT timestamp (spec 7.4.8), its 10 ms count and its UTC offset (7.4.10) as Unix time; 0 for one that cannot be */
static u32 ex_time(u32 ts, u32 ms10, u32 utc)
{
    u32 y = 1980 + (ts >> 25), mo = (ts >> 21) & 15, d = (ts >> 16) & 31, h = (ts >> 11) & 31, mi = (ts >> 5) & 63, s2 = ts & 31;
    static const u8 mdays[12] = { 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (mo < 1 || mo > 12 || !d || d > mdays[mo - 1] || (mo == 2 && d == 29 && (y & 3)) || h > 23 || mi > 59 || s2 > 29 ||
        ms10 > 199 || y > 2105) return 0;   /* (2100 is not a leap year: no stick says 2100-02-29; past 2105 u32 wraps) */
    u32 days = (u32)zdays((int)y, (int)mo, (int)d);
    u32 v = days * 86400 + h * 3600 + mi * 60 + s2 * 2 + ms10 / 100;
    if (utc & 0x80) {                  /* valid: the local time was UTC + offset x 15 minutes (a 7-bit signed number) */
        int off = (int)(utc & 0x7F) - (utc & 0x40 ? 128 : 0);
        return v - (u32)(off * 900);
    }
    return zutc(v);                     /* none: local time, the machine's zone (/etc/clock; DESIGN D128) */
}
/* Unix time T as a timestamp at TS, its 10 ms count at MS (0: none) and its UTC offset at UTC: local time, as every
 * other system writes it and shows it, with the offset that makes it exact (D128) */
static void put_time(u8 *ts, u8 *ms, u8 *utc, u32 t)
{
    u32 d, tm, l = zlocal(t);
    int off = (int)(l - t);
    if (off % 900 || off < -57600 || off > 56700) l = t, off = 0;      /* (not in the field's 15 minutes: UTC) */
    unix_to_fat(l, &d, &tm);
    p32(ts, d << 16 | tm);
    if (ms) *ms = (u8)((t & 1) * 100);  /* the odd second (DoubleSeconds counts two) */
    *utc = (u8)(0x80 | ((off / 900) & 0x7F));
}

/* ---- entry sets ---- */
typedef struct {
    u32 off, next;                     /* the File entry's place in its directory; the place after the set */
    u32 lba, idx;                      /* the File entry's sector and its index there (the inode number's source) */
    u8 kind, big, ro, xalloc;          /* big: a file of 4 GB or more; xalloc: a benign secondary that allocates (d67 5.3) */
    u32 mtime;
    u32 sc;                            /* its secondary entries */
    u32 alloc;                         /* the clusters its stream holds (also for a big file: what a delete frees) */
    struct stream s;
    struct stream dir;                 /* its directory's stream (a copy: right for the set, d67 5.3) */
    u32 nlen;
    u16 name[NAMEMAX];
} ent_t;

/* the entry set at byte OFF of directory D into E, OFF's entry known to be a File entry; with NAMES its name too. NLEN, HASH:
 * when given (a lookup), a set whose stream entry's name length or hash differs is passed over without its checksum (1).
 * 0: a good set; 1: passed over; -EIO: damage (*NEXT then OFF + 32); -ESTALE */
static int set_read(struct stream *d, u32 off, ent_t *e, u32 want_len, int want_hash)
{
    int r = 0;
    u32 lba;
    const u8 *p = dent(d, off, &r, &lba);
    if (!p) return r == -ESTALE ? r : -EIO;
    u32 sc = p[1], stored = g16(p + 2), attr = g16(p + 4), sum = 0;
    u32 ts = g32(p + 12), ms = p[21], utc = p[23];
    e->off = off; e->next = off + 32;
    if (sc < 2 || (u64)off + 32 + sc * 32u > d->size) return -EIO;
    for (u32 i = 0; i < 32; i++) if (i != 2 && i != 3) sum = (((sum & 1) ? 0x8000 : 0) + (sum >> 1) + p[i]) & 0xFFFF;
    e->lba = lba; e->idx = (off & 511) >> 5;              /* (p is not used after the next dent) */
    u32 nn = 0, nl = 0, flags = 0, first = 0;
    u64 vdl = 0, len = 0;
    int odd = 0;
    e->xalloc = 0;
    for (u32 i = 1; i <= sc; i++) {
        const u8 *s = dent(d, off + i * 32, &r, &lba);
        if (!s) return r == -ESTALE ? r : -EIO;
        u32 t = s[0];
        if (i == 1) {
            if (t != T_STREAM) return -EIO;
            flags = s[1]; nl = s[3];
            if (want_len && (nl != want_len || (want_hash >= 0 && g16(s + 4) != (u32)want_hash))) {
                e->next = off + 32 + sc * 32;
                return 1;
            }
            vdl = g64(s + 8); first = g32(s + 20); len = g64(s + 24);
            if (!nl || (nl + 14) / 15 > sc - 1) return -EIO;
        } else if (i <= 1 + (nl + 14) / 15) {
            if (t != T_NAME) return -EIO;
            for (u32 k = 0; k < 15 && nn < nl; k++) e->name[nn++] = (u16)g16(s + 2 + k * 2);
        } else if (!(t & 0x80) || !(t & 0x40)) return -EIO;   /* not in use, or a primary: the set was cut */
        else if (!(t & 0x20)) odd = 1;                        /* an unknown critical secondary (spec 8.2) */
        else if (s[1] & 1) e->xalloc = 1;                     /* a benign secondary holding clusters (7.9) */
        /* benign secondaries (vendor extension and allocation, 7.8, 7.9): counted in the checksum, else ignored */
        for (u32 k = 0; k < 32; k++) sum = (((sum & 1) ? 0x8000 : 0) + (sum >> 1) + s[k]) & 0xFFFF;
    }
    if (sum != stored) return -EIO;              /* the set is not what was written: never followed */
    e->next = off + 32 + sc * 32;
    e->sc = sc;
    e->dir = *d;
    /* the stream (spec 6.3.5, 6.3.6, 7.6): every number checked before use */
    if (!(flags & 1) || vdl > len || (!first && len) || (first && !clus_ok(first))) return -EIO;
    e->kind = odd ? K_ODD : attr & A_DIR ? K_DIR : K_FILE;
    e->ro = (attr & A_RO) != 0;
    e->big = 0;
    if (e->kind == K_DIR && (len > DIR_MAX || (len & 31))) return -EIO;
    u64 al = (len + (1u << cb) - 1) >> cb;
    if (al > nclus) return -EIO;
    e->alloc = (u32)al;
    if (len > 0xFFFFFFFFull) { e->big = 1; len = 0xFFFFFFFFull; vdl = vdl < len ? vdl : len; }
    struct stream *st = &e->s;
    st->first = first; st->nofat = (flags & 2) && first; st->size = (u32)len; st->vdl = (u32)vdl;
    st->nclu = len ? (u32)((len + (1u << cb) - 1) >> cb) : 0;
    st->cidx = 0; st->ccl = 0; st->sys = 0;
    if (e->big) st->nclu = 0;                               /* never read: nothing past 4 GB can be asked for */
    if ((flags & 2) && first && (u64)first - 2 + e->alloc > nclus) return -EIO;   /* a contiguous run past the heap */
    if (first && ((flags & 2) ? sys_run(first, e->alloc ? e->alloc : 1) : sys_clus(first))) return sys_damage(first);   /* FS-05 */
    e->mtime = ex_time(ts, ms, utc);
    e->nlen = nl;
    return 0;
}

/* the next entry set of directory D from byte *OFF (passing over unused entries and the others); *OFF moves past it.
 * 1: one in E, 0: the end, -EIO: damage met (*OFF then past the one entry), -ESTALE */
static int dir_next(struct stream *d, u32 *off, ent_t *e, int root, u32 want_len, int want_hash)
{
    for (;;) {
        if (*off >= d->size) return 0;
        int r = 0;
        u32 lba;
        const u8 *p = dent(d, *off, &r, &lba);
        if (!p) {
            if (r == -ESTALE) return r;
            *off = r == 1 ? d->size : (*off | 511) + 1;    /* a broken chain ends the directory; a bad sector is passed */
            return -EIO;
        }
        u32 t = p[0];
        if (t == T_EOD) return 0;
        if (t == T_FILE) {
            r = set_read(d, *off, e, want_len, want_hash);
            if (r == -ESTALE) return r;
            *off = r == -EIO ? *off + 32 : e->next;
            if (r == 1) continue;
            return r ? -EIO : 1;
        }
        if (t < 0x80) { *off += 32; continue; }              /* an unused entry (a deleted set's) */
        if (t >= 0xA0 && t < 0xC0) {                         /* a benign primary (the volume GUID, TexFAT's padding): passed
                                                              * over with its secondaries */
            *off += 32 + p[1] * 32u;
            continue;
        }
        *off += 32;
        if (root && (t == T_BITMAP || t == T_UPCASE || t == T_LABEL)) continue;
        if (t >= 0xC0) continue;                             /* an in-use secondary: a listing resumed inside a set a rename
                                                              * put over its place (d67 5.3); its File entry is checked */
        return -EIO;                                         /* 0x80, another critical primary */
    }
}

/* the root directory's stream (its length is its chain's, spec 3.1.10) */
static struct stream rootst;

/* ---- open objects ---- */
struct ofile {
    u32 ino, count;
    u32 lba, idx;                      /* its File entry's place */
    u8 kind, ro, orphan, stale;        /* orphan: its name is gone, its clusters go at the last close; stale: from before
                                        * a restart of this server */
    u32 mtime;
    struct stream s;
    struct stream dir;                 /* its directory's stream and its set's place there (for updates) */
    u32 off;
};
static struct ofile opens[NOPEN];
static struct ofile *slot_ino(u32 ino)
{
    for (u32 i = 0; i < NOPEN; i++) if (opens[i].count && opens[i].ino == ino) return &opens[i];
    return 0;
}
static struct ofile *slot_at(u32 lba, u32 idx)
{
    for (u32 i = 0; i < NOPEN; i++)
        if (opens[i].count && !opens[i].orphan && !opens[i].stale && opens[i].lba == lba && opens[i].idx == idx) return &opens[i];
    return 0;
}
/* an object's number: an open one keeps what it has; else its place (the File entry's sector x 16 + its index: 30 bits,
 * wrapping on a volume over 32 GB), unless a slot holds that number for another object (as fatd's, d30): then the first
 * of a fixed sequence of numbers from 0x40000000 up that no slot holds, so the same object gets the same number for as
 * long as the open objects stay the same (a listing's ~ name opens it) */
static u32 ent_ino(const ent_t *e)
{
    struct ofile *o = slot_at(e->lba, e->idx);
    if (o) return o->ino;
    u32 v = ((e->lba << 4) | e->idx) & 0x3FFFFFFFu, w = v;
    if (v < 16) v += 16;
    for (u32 k = 1; slot_ino(v); k++) v = 0x40000000u | ((w + k * 0x9E3779Bu + (e->lba >> 26)) & 0x0FFFFFFF);
    return v;
}
/* a directory's stream changed (it grew, or became a chain): every slot holding it, and the root's, follow */
static void stream_changed(int root, u32 lba, u32 idx, const struct stream *s)
{
    if (root) { rootst = *s; rootst.cidx = 0; rootst.ccl = 0; return; }    /* (the root has no slot: ROOT) */
    for (u32 i = 0; i < NOPEN; i++) {
        struct ofile *o = &opens[i];
        if (o->count && !o->orphan && !o->stale && o->lba == lba && o->idx == idx) { o->s = *s; o->s.cidx = 0; o->s.ccl = 0; }
    }
    /* a set's copy of its directory's stream stays right for the set (its clusters never move): only its length may be
     * short, and nothing past it is asked through that copy */
}

/* ---- modes ---- */
static u32 mode_of(int kind, int ro)
{
    return kind == K_DIR ? S_IFDIR | m_dmode : S_IFREG | (ro ? m_fmode & ~0222u : m_fmode);
}
static int may(int kind, int ro, int want)
{
    return fsp_access(cuid, cgid, cng, cgs, mode_of(kind, ro), m_uid, m_gid, want);
}

/* ---- paths ---- */
/* a name as programs see it (UTF-8; a character a Unix name cannot hold is '_'); one over a udirent's 63 bytes is its
 * start, ~ and its inode number in hex, which opens it (as iso9660d, ffsd and pfs3d) */
static void list_name(const ent_t *e, u32 ino, char *out)
{
    int n = u16_to_utf8(e->name, e->nlen, u8name, sizeof u8name, '_');
    u32 k = n < 0 ? 0 : (u32)n, all = k;
    if (k > 63) {
        k = 52;
        while (k && ((u8)u8name[k] & 0xC0) == 0x80) k--;     /* not inside a character */
    }
    memcpy(out, u8name, k);
    if (k < all) {
        out[k++] = '~';
        int s = 28;
        while (s > 0 && !(ino >> s)) s -= 4;
        for (; s >= 0; s -= 4) out[k++] = "0123456789abcdef"[(ino >> s) & 15];
    }
    out[k] = 0;
}
/* is E's name the one in q (folded case; a character listed as '_' is found as '_')? */
static int same_name(const ent_t *e)
{
    if (e->nlen != q_len) return 0;
    for (u32 i = 0; i < q_len; i++) {
        u32 a = e->name[i], b = q[i];
        if (a != b && u16_fold(a) != u16_fold(b) && !(b == '_' && u16_bad(e->name, e->nlen, i))) return 0;
    }
    return 1;
}
/* the name asked for in q as the spec's NameHash would be (spec 7.6.4) when it is ASCII, whose up-casing the spec fixes;
 * -1 otherwise (then only the length is compared before the name) */
static int q_hash(void)
{
    u32 h = 0;
    for (u32 i = 0; i < q_len; i++) {
        u32 c = q[i];
        if (c >= 0x80 || c == '_') return -1;                /* '_' may stand for a character listed so */
        if (c >= 'a' && c <= 'z') c -= 32;
        h = (((h & 1) ? 0x8000 : 0) + (h >> 1) + c) & 0xFFFF;   /* the unit's low byte, then its high one (0) */
        h = ((h & 1) ? 0x8000 : 0) + (h >> 1);
    }
    return (int)h;
}
/* NAME (QL bytes) in directory D into E. 0, -ENOENT, -EIO (damage met on the way, and not found), -ESTALE, -ENAMETOOLONG */
static int lookup(struct stream *d, int root, const char *name, u32 ql, ent_t *e)
{
    char ln[64];
    int bad = 0, r, n = u16_from_utf8(name, ql, q, NAMEMAX + 1);
    if (n == -ENAMETOOLONG) return n;
    q_len = n < 0 ? 0 : (u32)n;
    if (n > 0) {                                         /* the name itself: only sets of its length (and ASCII's hash) */
        int h = q_hash();
        u32 off = 0;
        while ((r = dir_next(d, &off, e, root, q_len, h)) != 0) {
            if (r == -ESTALE) return r;
            if (r < 0) bad = 1;
            else if (same_name(e)) return 0;
        }
    }
    u32 tilde = 0;
    for (u32 i = 0; i < ql; i++) tilde |= name[i] == '~';
    if (ql <= 63 && tilde) {                             /* the short form of a long name, as a listing shows it */
        u32 off = 0;
        while ((r = dir_next(d, &off, e, root, 0, -1)) != 0) {
            if (r == -ESTALE) return r;
            if (r < 0) { bad = 1; continue; }
            if (e->nlen < 22) continue;                  /* (a name of fewer units fits 63 bytes) */
            list_name(e, ent_ino(e), ln);
            if (strlen(ln) == ql && !memcmp(ln, name, ql) && strchr(ln, '~')) return 0;
        }
    }
    return bad ? -EIO : -ENOENT;
}

/* the node a walk ends at: the root, or an entry set */
typedef struct { int root; ent_t e; } node_t;
static void node_stream(node_t *n, struct stream *s)
{
    *s = n->root ? rootst : n->e.s;
}
static int node_kind(const node_t *n) { return n->root ? K_DIR : n->e.kind; }

static int watch_on, watch_hit;         /* (d67) a rename: does the walk pass through the directory moved (its place)? */
static u32 watch_lba, watch_idx;
/* walk PATH's first LEN bytes from directory CWD (ROOT, or an open directory's number); the end in N. exFAT has no links
 * and no ".." entries, so "." and ".." are taken out of the text first, as the kernel does with every path it sends; a
 * relative ".." above an open directory answers -ENOENT (only a raw request can ask it: the kernel's paths are absolute) */
static int walk(u32 cwd, const char *path, u32 len, node_t *n)
{
    static char t[FS_PATHMAX];
    u32 tl = 0, i = 0;
    struct stream cur;
    if (len >= FS_PATHMAX) return -ENAMETOOLONG;
    while (i < len) {
        while (i < len && path[i] == '/') i++;
        if (i >= len) break;
        u32 s = i;
        while (i < len && path[i] != '/') i++;
        if (i - s == 1 && path[s] == '.') continue;
        if (i - s == 2 && path[s] == '.' && path[s + 1] == '.') {
            if (!tl) { if (path[0] != '/' && cwd != ROOT) return -ENOENT; continue; }
            while (tl && t[tl - 1] != '/') tl--;
            if (tl) tl--;
            continue;
        }
        if (tl) t[tl++] = '/';
        memcpy(t + tl, path + s, i - s);
        tl += i - s;
    }
    n->root = 1;
    cur = rootst;
    if (path[0] != '/' && cwd != ROOT) {
        struct ofile *o = slot_ino(cwd);
        if (!o || o->kind != K_DIR || o->orphan) return o ? o->orphan ? -ENOENT : -ENOTDIR : -ESTALE;
        cur = o->s; n->root = 0;
        n->e.kind = K_DIR; n->e.ro = 0; n->e.big = 0; n->e.s = o->s; n->e.lba = o->lba; n->e.idx = o->idx;
        n->e.mtime = o->mtime; n->e.nlen = 0; n->e.dir = o->dir; n->e.off = o->off; n->e.xalloc = 0; n->e.alloc = o->s.nclu;
    }
    for (i = 0; i < tl; ) {
        u32 s = i;
        while (i < tl && t[i] != '/') i++;
        if (node_kind(n) != K_DIR) return -ENOTDIR;
        if (!may(K_DIR, 0, FSP_X)) return -EACCES;
        int r = lookup(&cur, n->root, t + s, i - s, &n->e);
        if (r) return r;
        if (watch_on && n->e.lba == watch_lba && n->e.idx == watch_idx) watch_hit = 1;
        n->root = 0;
        cur = n->e.s;
        i++;
    }
    return 0;
}

/* the directory that holds PATH's last name, which must exist (WANT 1), must not (0), or either (-1): the answer a
 * writable volume would give, then -EROFS (as iso9660d) */
static int refuse_at(u32 cwd, const char *path, int want)
{
    static node_t d, t;
    u32 n = strlen(path);
    while (n > 1 && path[n - 1] == '/') n--;
    u32 s = n;
    while (s > 0 && path[s - 1] != '/') s--;
    if (n == s || (n - s == 1 && path[s] == '.') || (n - s == 2 && path[s] == '.' && path[s + 1] == '.')) return -EINVAL;
    int r = walk(cwd, path, s, &d);
    if (r) return r;
    if (node_kind(&d) != K_DIR) return -ENOTDIR;
    if (!may(K_DIR, 0, FSP_X)) return -EACCES;
    if (want < 0) return -EROFS;
    struct stream ds;
    node_stream(&d, &ds);
    r = lookup(&ds, d.root, path + s, n - s, &t.e);
    if (r && r != -ENOENT) return r;
    if (want && r) return r;
    if (!want && !r) return -EEXIST;
    return -EROFS;
}

/* ---- file data ---- */
/* a chain's cursor moved back to the cluster of the last byte used (USED bytes from P, whose cluster is CL, inside the
 * run stream_clus measured): the next piece starts there, never from the chain's start */
static void at_used(struct stream *s, u32 p, u32 cl, u32 used)
{
    if (s->nofat) return;
    u32 j = (p + used - 1) >> cb;
    s->ccl = cl + (j - (p >> cb)); s->cidx = j;
}
/* N bytes of stream S from OFF into BUF: whole sectors straight into BUF, a contiguous run as one request (in pieces of
 * the device's largest); the rest through a window of up to NWIN sectors; past the valid data length zeros (spec 7.6.5) */
static int stream_read(struct stream *s, u32 off, u8 *buf, u32 n)
{
    if (off >= s->size) return 0;
    if (n > s->size - off) n = s->size - off;
    u32 done = 0, cmask = (1u << cb) - 1;
    while (done < n) {
        u32 p = off + done, k = n - done;
        if (p >= s->vdl) { memset(buf + done, 0, k); break; }
        if (k > s->vdl - p) k = s->vdl - p;
        u64 want = (((u64)k + (p & cmask) + cmask) >> cb);   /* the clusters K bytes from P touch */
        u32 cl, run = want < s->nclu - (p >> cb) ? (u32)want : s->nclu - (p >> cb);
        int e = stream_clus(s, p >> cb, &cl, &run);
        if (e) return e == -ESTALE ? e : err();
        u32 lba = clus_lba(cl) + ((p & cmask) >> 9);
        u32 avail = (u32)(((u64)run << (cb - 9)) - ((p & cmask) >> 9));   /* sectors from LBA in the run */
        if (!(p & 511) && k >= SECT) {
            u32 ns = k >> 9;
            if (ns > avail) ns = avail;
            if ((e = cache_range(lba, ns, 0)) || (e = dread(lba, ns, buf + done))) return e == -ESTALE ? e : -EIO;
            done += ns * SECT;
            at_used(s, p, cl, ns * SECT);
            continue;
        }
        if (!win_n || lba < win_lba || lba >= win_lba + win_n) {
            u32 rem = s->vdl - (p & ~511u), left = (rem >> 9) + ((rem & 511) != 0);   /* (no wrap near 4 GB) */
            u32 m = avail < NWIN ? avail : NWIN;
            if (m > left) m = left;
            win_n = 0;
            if ((e = cache_range(lba, m, 0)) || (e = dread(lba, m, win))) return e == -ESTALE ? e : -EIO;
            win_lba = lba; win_n = m;
        }
        u32 o = p & 511, c = SECT - o < k ? SECT - o : k;
        memcpy(buf + done, win + (lba - win_lba) * SECT + o, c);
        done += c;
        at_used(s, p, cl, c);
    }
    return (int)n;
}


/* ---- writing (d67 5): the commit, the dirty mark, allocation ---- */
struct pend { u32 first, n; u8 nofat, pad[3]; };
static struct pend pend[NPEND];
static u32 npend;
static int sync_all(void);
/* the bitmap bits of the streams whose entries are on the disk now: cleared (in the cache; written by the caller) */
static int apply_frees(void)
{
    for (u32 i = 0; i < npend; i++) {
        u32 c = pend[i].first;
        for (u32 k = 0; k < pend[i].n && clus_ok(c); k++) {      /* at most its count: freed FAT entries stay as they
                                                                  * were, so nothing else would end a loop */
            int r = bm_put(c, 0);
            if (r) return r;
            if (free_cnt != 0xFFFFFFFFu) free_cnt++;
            if (c < next_free) next_free = c;
            if (k + 1 == pend[i].n) break;
            if (pend[i].nofat) c++;
            else if (fat_next(c, &c)) break;                     /* a damaged chain: the rest stays used (lost space) */
        }
    }
    npend = 0;
    return 0;
}
/* the commit: data, the bitmap, the FAT, the directories, a flush after each (skipped when nothing was written); then
 * the frees, whose entries are on the disk now */
static int sync_all(void)
{
    int r;
    if (readonly) return 0;
    if (broken) return -EIO;
    if ((r = flush_upto(C_DIR))) return r;
    if (npend && ((r = apply_frees()) || (r = flush_kind(C_BMP)))) return r;
    dirty = 0;
    return 0;
}
/* a commit in the middle of a request: what the request changes after it still waits for the next one */
static int inner_commit(void)
{
    int r = sync_all();
    if (!r) { dirty = 1; dirty_since = sys_ticks(); }
    return r;
}
/* VolumeDirty (spec 3.1.13.2) set or cleared in the main boot sector, with PercentInUse (3.1.16); bytes 106, 107 and 112
 * are outside the boot checksum (3.4). A -o force mount over someone else's mark never clears it (d67 2.7) */
static int mark_set(int on)
{
    static u8 b[SECT];
    int r = dread(0, 1, b);
    if (r) return r;
    if (memcmp(b + 3, "EXFAT   ", 8)) return fail_writes(-EIO);
    u32 f = g16(b + 106) & ~2u;
    if (on || keep_mark) f |= 2;
    p16(b + 106, f);
    b[112] = free_cnt == 0xFFFFFFFFu || !nclus ? 0xFF : (u8)((u64)(nclus - free_cnt) * 100 / nclus);
    boot_write = 1;
    r = dwrite(0, 1, b);
    boot_write = 0;
    if (r || (r = dflush())) return r;
    marked = on;
    return 0;
}
/* about to change something */
static int touch(void)
{
    if (readonly) return -EROFS;
    if (broken) return -EIO;
    if (!marked) {
        int r = mark_set(1);
        if (r) return r;
    }
    if (!dirty) { dirty = 1; dirty_since = sys_ticks(); }
    return 0;
}
/* the volume is whole on the disk: say so */
static int go_clean(void)
{
    if (readonly) return 0;
    int r = sync_all();
    if (r) return r;
    if (!marked) return dflush();
    return mark_set(0);
}
/* a free cluster from HINT on, marked used in the bitmap into *OUT; -ENOSPC when none (after the waiting frees came free) */
static int alloc_clus(u32 hint, u32 *out)
{
    for (int again = 0; again < 2; again++) {
        u32 c = clus_ok(hint) ? hint : 2;
        for (u32 i = 0; i < nclus; ) {
            u32 at;
            u8 *p = bm_byte(c, 0, &at);
            if (!p) return err();
            u32 bit = (c - 2) & 7;
            if (!(p[at] >> bit & 1)) {
                int r = bm_put(c, 1);
                if (r) return r;
                if (free_cnt != 0xFFFFFFFFu && free_cnt) free_cnt--;
                next_free = c + 1;
                *out = c;
                return 0;
            }
            u32 step = !bit && p[at] == 0xFF ? 8 : 1;               /* a full byte at once */
            c += step; i += step;
            if (c - 2 >= nclus) c = 2;                               /* the last byte's spare bits are no clusters */
        }
        if (!npend) break;                        /* what is waiting to be freed comes free now */
        int r = inner_commit();
        if (r) return r;
        hint = 2;
    }
    return -ENOSPC;
}
/* stream S one cluster longer into *NEWC: the cluster after its last when free (a NoFatChain stream stays one), else any
 * free one, a NoFatChain stream turned into a chain first (its FAT entries written; d67 2.8) */
static int stream_grow(struct stream *s, u32 *newc)
{
    u32 c, last;
    int r;
    if (!s->first || !s->nclu) {
        if ((r = alloc_clus(next_free, &c))) return r;
        s->first = c; s->nofat = 1; s->nclu = 1; s->cidx = 0; s->ccl = 0;
        *newc = c;
        return 0;
    }
    if (s->nofat) last = s->first + s->nclu - 1;
    else if ((r = stream_clus(s, s->nclu - 1, &last, 0))) return r == -ESTALE ? r : -EIO;
    if (clus_ok(last + 1) && bm_get(last + 1) == 0) {
        c = last + 1;
        if ((r = bm_put(c, 1))) return r;
        if (free_cnt != 0xFFFFFFFFu && free_cnt) free_cnt--;
        if (!s->nofat && ((r = fat_set(last, c)) || (r = fat_set(c, FAT_EOC)))) return r;
    } else {
        if ((r = alloc_clus(next_free, &c))) return r;
        if (s->nofat) {                               /* its clusters as a chain, the last one pointing to the new one */
            for (u32 i = 0; i < s->nclu; i++)
                if ((r = fat_set(s->first + i, i + 1 < s->nclu ? s->first + i + 1 : c))) return r;
            s->nofat = 0;
            s->cidx = 0; s->ccl = 0;
        } else if ((r = fat_set(last, c))) return r;
        if ((r = fat_set(c, FAT_EOC))) return r;
    }
    s->nclu++;
    *newc = c;
    return 0;
}
/* N sectors of zeros at LBA, straight to the disk (the window as the zeros) */
static int put_zeros(u32 lba, u32 n)
{
    int r = cache_range(lba, n, 1);
    if (r) return r;
    memset(win, 0, NWIN * SECT);
    win_n = 0;
    while (n) {
        u32 k = n < NWIN ? n : NWIN;
        if ((r = dwrite(lba, k, win))) return r;
        lba += k; n -= k;
    }
    return 0;
}
/* N bytes of BUF (0: zeros) into stream S at OFF, its clusters grown to reach; the bytes written (fewer when the volume
 * is full), or -errno. Whole sectors straight from BUF, a contiguous run as one request; the rest through the cache */
static int stream_put(struct stream *s, u32 off, const u8 *buf, u32 n)
{
    u32 cmask = (1u << cb) - 1, c;
    u64 need = ((u64)off + n + cmask) >> cb;
    int r = 0;
    while (s->nclu < need && !(r = stream_grow(s, &c))) ;
    if (r) {
        u64 room = (u64)s->nclu << cb;
        if (room <= off) return r;
        n = (u32)(room - off);
    }
    u32 done = 0;
    while (done < n) {
        u32 p = off + done, k = n - done, cl;
        u32 run = (u32)((((u64)k + (p & cmask) + cmask) >> cb) < s->nclu - (p >> cb) ? (((u64)k + (p & cmask) + cmask) >> cb) : s->nclu - (p >> cb));
        int e = stream_clus(s, p >> cb, &cl, &run);
        if (e) return done ? (int)done : e == -ESTALE ? e : -EIO;
        u32 lba = clus_lba(cl) + ((p & cmask) >> 9);
        u32 avail = (u32)(((u64)run << (cb - 9)) - ((p & cmask) >> 9));
        if (!(p & 511) && k >= SECT) {
            u32 ns = k >> 9;
            if (ns > avail) ns = avail;
            e = buf ? cache_range(lba, ns, 1) : 0;
            if (!e) e = buf ? dwrite(lba, ns, buf + done) : put_zeros(lba, ns);
            if (e) return done ? (int)done : e;
            done += ns * SECT;
            at_used(s, p, cl, ns * SECT);
            continue;
        }
        u32 o = p & 511, m = SECT - o < k ? SECT - o : k;
        struct cblk *b = cget(lba, C_DATA, !o && m == SECT);
        if (!b) return done ? (int)done : err();
        if (buf) memcpy(cdata(b) + o, buf + done, m);
        else memset(cdata(b) + o, 0, m);
        b->dirty = 1; b->kind = C_DATA;
        if (win_n && lba >= win_lba && lba < win_lba + win_n) win_n = 0;
        done += m;
        at_used(s, p, cl, m);
    }
    return (int)done;
}
/* a stream's clusters wait to be freed until the entry that named them is on the disk (d67 2.5) */
static int stream_release(u32 first, u32 n, int nofat)
{
    if (!first || !n) return 0;
    if (npend == NPEND) { int r = inner_commit(); if (r) return r; }
    pend[npend].first = first; pend[npend].n = n; pend[npend].nofat = (u8)(nofat != 0);
    npend++;
    return 0;
}

/* ---- names for new entries ---- */
/* is q (q_len units) a name a PC can open (d67 2.10)? 0, or -EINVAL */
static int name_ok(void)
{
    if (!q_len || q_len > NAMEMAX) return -EINVAL;
    for (u32 i = 0; i < q_len; i++) {
        u32 c = q[i];
        if (c < 0x20 || c == '"' || c == '*' || c == '/' || c == ':' || c == '<' || c == '>' || c == '?' || c == '\\' || c == '|')
            return -EINVAL;
    }
    if (q[q_len - 1] == '.' || q[q_len - 1] == ' ') return -EINVAL;
    u32 b = 0;                                       /* Windows' device names, alone or before a dot */
    while (b < q_len && q[b] != '.') b++;
    if (b == 3 || b == 4) {
        char w[5];
        for (u32 i = 0; i < b; i++) w[i] = q[i] < 0x80 ? (char)(q[i] >= 'a' && q[i] <= 'z' ? q[i] - 32 : q[i]) : '?';
        w[b] = 0;
        if (b == 3 && (!memcmp(w, "CON", 3) || !memcmp(w, "PRN", 3) || !memcmp(w, "AUX", 3) || !memcmp(w, "NUL", 3))) return -EINVAL;
        if (b == 4 && (!memcmp(w, "COM", 3) || !memcmp(w, "LPT", 3)) && w[3] >= '1' && w[3] <= '9') return -EINVAL;
    }
    return 0;
}
/* the NameHash (spec 7.6.4) of N units at NM, up-cased by the volume's own table (7.2: ASCII by its fixed first 128
 * entries; other characters by walking the table as stored, FFFFh and a count standing for that many characters that
 * map to themselves). The hash, or -errno */
static int name_hash(const u16 *nm, u32 n)
{
    static u16 up[NAMEMAX];
    u32 maxc = 0, h = 0;
    for (u32 i = 0; i < n; i++) {
        u32 c = nm[i];
        up[i] = (u16)(c >= 'a' && c <= 'z' ? c - 32 : c);
        if (c >= 0x80 && c > maxc) maxc = c;
    }
    if (maxc && up_first) {
        struct stream us;
        memset(&us, 0, sizeof us);
        us.first = up_first; us.size = us.vdl = up_len; us.nclu = (up_len + (1u << cb) - 1) >> cb; us.nofat = up_nofat;
        us.sys = 1;
        u32 pos = 0, ch = 0;
        int count = 0;
        while (pos + 2 <= up_len && ch <= maxc) {
            u32 cl;
            if (stream_clus(&us, pos >> cb, &cl, 0)) return err();
            const u8 *sp = sect(clus_lba(cl) + ((pos & ((1u << cb) - 1)) >> 9));
            if (!sp) return err();
            u32 v = g16(sp + (pos & 511));
            pos += 2;
            if (count) { ch += v; count = 0; continue; }
            if (v == 0xFFFF) { count = 1; continue; }
            for (u32 i = 0; i < n; i++) if (nm[i] == ch && ch >= 0x80) up[i] = (u16)v;
            ch++;
        }
    }
    for (u32 i = 0; i < n; i++) {
        h = (((h & 1) ? 0x8000 : 0) + (h >> 1) + (up[i] & 0xFF)) & 0xFFFF;
        h = (((h & 1) ? 0x8000 : 0) + (h >> 1) + (up[i] >> 8)) & 0xFFFF;
    }
    return (int)h;
}

/* ---- entry sets as bytes (d67 5.3) ---- */
static u8 setA[SETMAX * 32], setB[SETMAX * 32];
static void set_sum(u8 *b, u32 n)
{
    u32 sum = 0;
    for (u32 i = 0; i < n * 32; i++) if (i != 2 && i != 3) sum = (((sum & 1) ? 0x8000 : 0) + (sum >> 1) + b[i]) & 0xFFFF;
    p16(b + 2, sum);
}
/* the set at OFF of directory D into B, its entries into *N: 0, -EIO (not a good set), -EOPNOTSUPP (too many entries) */
static int set_load(struct stream *d, u32 off, u8 *b, u32 *n)
{
    int e = 0;
    u32 lba;
    const u8 *p = dent(d, off, &e, &lba);
    if (!p) return e == -ESTALE ? e : -EIO;
    if (p[0] != T_FILE) return -EIO;
    u32 cnt = 1 + p[1];
    if (cnt > SETMAX) return -EOPNOTSUPP;
    for (u32 i = 0; i < cnt; i++) {
        if (!(p = dent(d, off + i * 32, &e, &lba))) return e == -ESTALE ? e : -EIO;
        memcpy(b + i * 32, p, 32);
    }
    u32 keep = g16(b + 2);
    set_sum(b, cnt);
    if (g16(b + 2) != keep) return -EIO;
    *n = cnt;
    return 0;
}
/* entries FROM .. TO - 1 of B back at OFF of directory D */
static int set_store(struct stream *d, u32 off, const u8 *b, u32 from, u32 to)
{
    for (u32 i = from; i < to; i++) {
        u8 *p = dent_w(d, off + i * 32);
        if (!p) return err();
        memcpy(p, b + i * 32, 32);
    }
    return 0;
}
/* the stream's fields in a set's Stream entry (B + 32) */
static void set_stream(u8 *b, const struct stream *s, u64 len)
{
    b[32 + 1] = (u8)(1 | (s->nofat && s->first ? 2 : 0));
    p64(b + 32 + 8, s->vdl);
    p32(b + 32 + 20, s->first);
    p64(b + 32 + 24, len);
}
/* a new set in B: File (ATTR, the times now), Stream (S), the names of q -> its entries */
static u32 set_make(u8 *b, u32 attr, const struct stream *s, int hash)
{
    u32 nn = (q_len + 14) / 15, cnt = 2 + nn, now = (u32)sys_time();
    memset(b, 0, cnt * 32);
    b[0] = T_FILE; b[1] = (u8)(cnt - 1); p16(b + 4, attr);
    put_time(b + 8, b + 20, b + 22, now);
    put_time(b + 12, b + 21, b + 23, now);
    put_time(b + 16, 0, b + 24, now);
    b[32] = T_STREAM; b[32 + 3] = (u8)q_len; p16(b + 32 + 4, (u32)hash);
    set_stream(b, s, s->size);
    for (u32 i = 0; i < nn; i++) {
        u8 *e = b + 64 + i * 32;
        e[0] = T_NAME;
        for (u32 k = 0; k < 15 && i * 15 + k < q_len; k++) p16(e + 2 + k * 2, q[i * 15 + k]);
    }
    set_sum(b, cnt);
    return cnt;
}

/* a directory a change is made in: the root, or a directory's set (its place, its directory, its stream) */
typedef struct { int root; u32 lba, idx, off; struct stream dir, s; } pdir_t;
static void pdir_of(const node_t *n, pdir_t *p)
{
    p->root = n->root;
    if (n->root) { p->s = rootst; p->lba = p->idx = p->off = 0; return; }
    p->s = n->e.s; p->lba = n->e.lba; p->idx = n->e.idx; p->off = n->e.off; p->dir = n->e.dir;
}
/* directory P one zeroed cluster longer: its length in its own set (the root has none: its chain is its length) */
static int dir_grow(pdir_t *p)
{
    u32 c, cs = 1u << cb, n;
    if ((u64)p->s.size + cs > DIR_MAX) return -ENOSPC;
    int r = stream_grow(&p->s, &c);
    if (r || (r = put_zeros(clus_lba(c), cs >> 9))) return r;      /* data first: no old bytes read as entries */
    p->s.size += cs; p->s.vdl = p->s.size;
    if (!p->root) {
        if ((r = set_load(&p->dir, p->off, setB, &n))) return r;
        set_stream(setB, &p->s, p->s.size);
        set_sum(setB, n);
        if ((r = set_store(&p->dir, p->off, setB, 0, 2))) return r;
    }
    stream_changed(p->root, p->lba, p->idx, &p->s);
    return 0;
}
/* room for N entries in directory P (a run of unused entries, or the end of the directory), the directory grown when it
 * has none -> the place. A set of up to 16 entries never crosses a sector (d67 5.3): every write of it is one sector, so
 * a power cut cannot tear it; a longer one at least has its File and Stream entries in one sector. Entries skipped past
 * the end marker are written as unused ones (05h), so no end marker lies before the set */
static int dir_room(pdir_t *p, u32 n, u32 *where)
{
    for (int grown = 0; grown < 2; grown++) {
        u32 start = 0, run = 0;
        for (u32 off = 0; off < p->s.size; off += 32) {
            int e = 0;
            u32 lba;
            const u8 *d = dent(&p->s, off, &e, &lba);
            if (!d) return e == -ESTALE ? e : -EIO;
            if (d[0] >= 0x80) { run = 0; continue; }
            if (!run) start = off;
            run++;
            u32 es = start, slot = (start & 511) >> 5;
            if (n <= 16 ? slot + n > 16 : slot == 15) es = n <= 16 ? (start | 511) + 1 : start + 32;
            int end = !d[0];
            if (end ? es + n * 32 <= p->s.size : off + 32 >= es + n * 32) {
                for (u32 k = start; k < es; k += 32) {           /* the skipped entries past the end marker: unused */
                    const u8 *c = dent(&p->s, k, &e, &lba);
                    if (!c) return e == -ESTALE ? e : -EIO;
                    if (c[0]) continue;
                    u8 *w = dent_w(&p->s, k);
                    if (!w) return err();
                    memset(w, 0, 32); w[0] = 0x05;
                }
                *where = es;
                return 0;
            }
            if (end) break;
        }
        int r = dir_grow(p);
        if (r) return r;
    }
    return -EIO;
}
/* the set in B (N entries) into directory P; its entry read back into E */
static int set_add(pdir_t *p, const u8 *b, u32 n, ent_t *e)
{
    u32 off;
    int r = dir_room(p, n, &off);
    if (r) return r;
    if ((off & 511) + n * 32 > SECT) {           /* across two sectors: written with its File entry unused (05h), the
                                                  * whole set made durable, then the File entry put in use: one sector,
                                                  * so a power cut leaves no set whose checksum is wrong */
        u8 *f;
        if ((r = set_store(&p->s, off, b, 1, n))) return r;
        if (!(f = dent_w(&p->s, off))) return err();
        memcpy(f, b, 32); f[0] = 0x05;
        if ((r = flush_upto(C_DIR))) return r;
        if (!(f = dent_w(&p->s, off))) return err();
        f[0] = T_FILE;
    } else if ((r = set_store(&p->s, off, b, 0, n))) return r;
    r = set_read(&p->s, off, e, 0, -1);
    return r ? (r == -ESTALE ? r : -EIO) : 0;
}
/* every entry of the set at OFF of D no longer in use (spec 6.2.1.4): the directory keeps its shape */
static int set_drop(struct stream *d, u32 off)
{
    u32 n;
    int r = set_load(d, off, setB, &n);
    if (r) return r;
    for (u32 i = 0; i < n; i++) setB[i * 32] &= 0x7F;
    return set_store(d, off, setB, 0, n);
}
/* an open file's set from its slot: sizes, its first cluster, NoFatChain, the attributes and the modified time */
static int ofile_update(struct ofile *o, int stamp_mtime)
{
    u32 n;
    if (o->orphan || o->stale) return 0;
    int r = set_load(&o->dir, o->off, setB, &n);
    if (r) return r;
    set_stream(setB, &o->s, o->s.size);
    u32 attr = g16(setB + 4);
    attr = o->ro ? attr | A_RO : attr & ~A_RO;
    if (stamp_mtime) { attr |= A_ARC; put_time(setB + 12, setB + 21, setB + 23, o->mtime); }
    p16(setB + 4, attr);
    set_sum(setB, n);
    return set_store(&o->dir, o->off, setB, 0, 2);
}

/* ---- requests ---- */
static void fill_ent(const ent_t *e, u32 ino, struct ustat *st)
{
    st->ino = ino;
    st->mode = mode_of(e->kind, e->ro);
    st->uid = m_uid; st->gid = m_gid;
    st->mtime = e->mtime;
    st->size = e->s.size;
    st->links = e->kind == K_DIR ? 2 : 1;
}
static void fill_root(struct ustat *st)
{
    st->ino = ROOT; st->mode = S_IFDIR | m_dmode; st->uid = m_uid; st->gid = m_gid; st->mtime = 0;
    st->size = rootst.size; st->links = 2;
}
/* PATH's directory (which must be one, and searchable) into D, its last name into *NM (*NL bytes). -EINVAL: no last
 * name ("/", ".", "..") */
static int parent_of(u32 cwd, const char *path, node_t *d, const char **nm, u32 *nl)
{
    u32 n = strlen(path);
    while (n > 1 && path[n - 1] == '/') n--;
    u32 s = n;
    while (s > 0 && path[s - 1] != '/') s--;
    if (n == s || (n - s == 1 && path[s] == '.') || (n - s == 2 && path[s] == '.' && path[s + 1] == '.')) return -EINVAL;
    int r = walk(cwd, path, s, d);
    if (r) return r;
    if (node_kind(d) != K_DIR) return -ENOTDIR;
    if (!may(K_DIR, 0, FSP_X)) return -EACCES;
    *nm = path + s; *nl = n - s;
    return 0;
}
static int dir_may(void) { return fsp_dir_modify(cuid, cgid, cng, cgs, m_dmode, m_uid, m_gid); }
/* is directory S empty (no file set in use)? 0, -ENOTEMPTY, -EIO */
static int dir_empty(const struct stream *s)
{
    static ent_t t;
    struct stream c = *s;
    u32 off = 0;
    int r = dir_next(&c, &off, &t, 0, 0, -1);
    return r > 0 ? -ENOTEMPTY : r;
}
/* a new file or directory NM (NL bytes) in D: the set made, its entry in E (q holds the name after the lookup) */
static int create_in(node_t *d, const char *nm, u32 nl, int isdir, ent_t *e)
{
    static ent_t t;
    struct stream ds, s0;
    pdir_t p;
    node_stream(d, &ds);
    int r = lookup(&ds, d->root, nm, nl, &t);
    if (!r) return -EEXIST;
    if (r != -ENOENT) return r;
    if (!dir_may()) return -EACCES;
    if (readonly) return -EROFS;
    if ((r = name_ok()) || (r = touch())) return r;
    memset(&s0, 0, sizeof s0);
    if (isdir) {                                      /* one zeroed cluster, written before the set that names it */
        u32 c;
        if ((r = stream_grow(&s0, &c))) return r;
        if ((r = put_zeros(clus_lba(c), 1u << (cb - 9)))) return r;
        s0.size = s0.vdl = 1u << cb;
    }
    int h = name_hash(q, q_len);
    if (h < 0) r = h;
    else {
        u32 cnt = set_make(setA, isdir ? A_DIR : A_ARC, &s0, h);
        pdir_of(d, &p);
        r = set_add(&p, setA, cnt, e);
    }
    if (r && s0.first) stream_release(s0.first, 1, 1);
    return r;
}
/* the slot of the object E names (a new one, or its own), counted */
static int slot_open(const ent_t *e, struct ofile **out)
{
    struct ofile *o = slot_at(e->lba, e->idx);
    if (!o) {
        u32 ino = ent_ino(e);
        for (u32 i = 0; i < NOPEN && !o; i++) if (!opens[i].count) o = &opens[i];
        if (!o) return -ENFILE;
        memset(o, 0, sizeof *o);
        o->ino = ino; o->lba = e->lba; o->idx = e->idx; o->kind = e->kind; o->ro = e->ro; o->mtime = e->mtime;
        o->s = e->s; o->dir = e->dir; o->off = e->off;
    }
    o->count++;
    *out = o;
    return 0;
}
static int do_open(struct umsg *m)
{
    static node_t n, d;
    const char *path = (const char *)m->a[0], *nm;
    u32 flags = m->a[2], nl;
    struct ustat *st = (struct ustat *)m->a[3];
    int writing = (flags & (O_WRONLY | O_RDWR)) != 0;
    int r = walk(m->a[1], path, strlen(path), &n);
    if (r == -ENOENT && (flags & O_CREAT)) {
        if ((r = parent_of(m->a[1], path, &d, &nm, &nl))) return r;
        if ((r = create_in(&d, nm, nl, 0, &n.e))) return r;
        n.root = 0;
    } else {
        if (r) return r;
        if ((flags & (O_CREAT | O_EXCL)) == (O_CREAT | O_EXCL)) return -EEXIST;
        int kind = node_kind(&n);
        if (kind == K_DIR && writing) return -EISDIR;
        if (!may(kind, n.root ? 0 : n.e.ro, fsp_open_want(flags))) return -EACCES;
        if ((writing || (flags & O_TRUNC)) && readonly) return -EROFS;
        if (n.root) { fill_root(st); return ROOT; }
        if (kind == K_ODD) return -EOPNOTSUPP;
        if (n.e.big) return -EFBIG;
    }
    struct ofile *o;
    if ((r = slot_open(&n.e, &o))) return r;
    if (writing && (flags & O_TRUNC) && (o->s.size || o->s.first) && o->kind == K_FILE) {   /* the entry first, its
                                                                                         * clusters after it (d67 5.4) */
        struct stream old = o->s;
        if ((r = touch())) { o->count--; return r; }
        memset(&o->s, 0, sizeof o->s);
        o->mtime = (u32)sys_time();
        if ((r = ofile_update(o, 1)) || (r = stream_release(old.first, old.nclu, old.nofat))) { o->s = old; o->count--; return r; }
    }
    fill_ent(&n.e, o->ino, st);
    st->size = o->s.size; st->mtime = o->mtime;
    return (int)o->ino;
}
static void fill_slot(const struct ofile *o, struct ustat *st)
{
    st->ino = o->ino; st->mode = mode_of(o->kind, o->ro); st->uid = m_uid; st->gid = m_gid; st->mtime = o->mtime;
    st->size = o->s.size; st->links = o->orphan ? 0 : o->kind == K_DIR ? 2 : 1;
}
/* FS_WRITE: past the valid data length the gap first as zeros (spec 7.6.5), then the data; the set follows */
static int file_write(struct ofile *o, u32 off, const u8 *buf, u32 n)
{
    int r;
    if (!n) return 0;
    if (n > 0xFFFFFFFFu - off) return -EFBIG;
    if ((r = touch())) return r;
    if (off > o->s.vdl) {
        r = stream_put(&o->s, o->s.vdl, 0, off - o->s.vdl);
        if (r > 0) { o->s.vdl += (u32)r; if (o->s.size < o->s.vdl) o->s.size = o->s.vdl; }
        if (r < 0 || o->s.vdl != off) { o->mtime = (u32)sys_time(); ofile_update(o, 1); return r < 0 ? r : -ENOSPC; }
    }
    r = stream_put(&o->s, off, buf, n);
    if (r > 0) {
        u32 end = off + (u32)r;
        if (end > o->s.vdl) o->s.vdl = end;
        if (end > o->s.size) o->s.size = end;
    }
    o->mtime = (u32)sys_time();
    int e = ofile_update(o, 1);
    return e ? e : r;
}
/* a listing's place: the byte in the directory where the next entry starts; bit 31: damage was met (answered -EIO at the
 * end, so what can be read is listed) */
static int do_readdir(struct umsg *m)
{
    static ent_t e;
    struct udirent *ud = (struct udirent *)m->a[2];
    u32 bad = m->a[1] >> 31, off = m->a[1] & 0x7FFFFFFF;
    if (off & 31) return -EINVAL;                    /* a place no listing gave (lseek on a directory): never inside an entry */
    u32 *newc = (u32 *)m->a[3];
    struct stream *d;
    int root = m->a[0] == ROOT;
    if (root) d = &rootst;
    else {
        struct ofile *o = slot_ino(m->a[0]);
        if (!o || o->stale) return -ESTALE;
        if (o->kind != K_DIR) return -ENOTDIR;
        d = &o->s;
    }
    for (;;) {
        int r = dir_next(d, &off, &e, root, 0, -1);
        if (r == 0) { *newc = bad << 31 | off; return bad ? -EIO : 0; }
        if (r == -ESTALE) return r;
        if (r < 0) { bad = 1; continue; }
        u32 ino = ent_ino(&e);
        list_name(&e, ino, ud->name);
        ud->type = e.kind == K_DIR ? 2 : 1;
        ud->ino = ino;
        *newc = bad << 31 | off;
        return 1;
    }
}
/* DESIGN D49: FS_READDIRS, the same records in a batch, each with FS_LSTAT's answer (fill_ent of the entry set) when the
 * caller may search directories; the damage rule of do_readdir (go on, -EIO at the end) kept in the position's bit 31 */
static int do_readdirs(struct umsg *m)
{
    static ent_t e;
    static char nm[64];
    struct fsrdx *q1 = (struct fsrdx *)m->a[3];
    u32 bad = m->a[1] >> 31, off = m->a[1] & 0x7FFFFFFF, at;
    unsigned used = 0;
    if (off & 31) return -EINVAL;
    struct stream *d;
    int root = m->a[0] == ROOT, r;
    if (root) d = &rootst;
    else {
        struct ofile *o = slot_ino(m->a[0]);
        if (!o || o->stale) return -ESTALE;
        if (o->kind != K_DIR) return -ENOTDIR;
        d = &o->s;
    }
    int x = may(K_DIR, 0, FSP_X);
    for (;;) {
        at = off;
        r = dir_next(d, &off, &e, root, 0, -1);
        if (r == 0) { r = bad ? -EIO : 0; break; }
        if (r == -ESTALE) break;
        if (r < 0) { bad = 1; continue; }
        u32 ino = ent_ino(&e);
        list_name(&e, ino, nm);
        if (!nm[0]) continue;                       /* an empty name (damage) is never listed */
        if (used && (m->kflags & UMSG_CANCEL)) { off = at; break; }   /* a killed client: what is written */
        struct udirx *x1 = udirx_put((char *)m->a[2], q1->size, &used, nm, ino, e.kind == K_DIR ? 2 : 1, bad << 31 | off);
        if (!x1) { off = at; break; }               /* full: this record comes first next time */
        if (x) { fill_ent(&e, ino, (struct ustat *)&x1->st); x1->flags = UDX_STAT; }
    }
    q1->next = bad << 31 | off;
    return used ? (int)used : r;
}
/* the bitmap's zero bits for clusters 2 .. nclus + 1 (spec 7.1.5), a sector at a time through the cache (it may hold
 * changes not yet written); 0, or -errno */
static int count_free(void)
{
    static const u8 zeros[16] = { 4, 3, 3, 2, 3, 2, 2, 1, 3, 2, 2, 1, 2, 1, 1, 0 };
    u32 cnt = 0;
    for (u32 c = 2; c - 2 < nclus; ) {
        u32 at;
        u8 *p = bm_byte(c, 0, &at);
        if (!p) return err();
        for (; at < SECT && c - 2 < nclus; at++) {
            u32 b = p[at], left = nclus - (c - 2);
            if (left >= 8) { cnt += zeros[b & 15] + zeros[b >> 4]; c += 8; }
            else { for (u32 j = 0; j < left; j++) cnt += !(b >> j & 1); c += left; }
        }
    }
    free_cnt = cnt;
    return 0;
}
/* the set of E rewritten: the same entries, ATTR (or ~0: kept) and the modified time T (0: kept) */
static int set_touch(ent_t *e, u32 attr, u32 t)
{
    u32 n;
    int r = set_load(&e->dir, e->off, setB, &n);
    if (r) return r;
    if (attr != ~0u) p16(setB + 4, attr);
    if (t) put_time(setB + 12, setB + 21, setB + 23, t);
    set_sum(setB, n);
    return set_store(&e->dir, e->off, setB, 0, 1);
}
/* FS_RENAME (d67 5.3): a new name first, then the old one goes */
static int do_rename(struct umsg *m)
{
    static node_t a, pd, b;
    static u16 tq[NAMEMAX + 1];
    static u8 setC[SETMAX * 32];
    const char *from = (const char *)m->a[0], *to = (const char *)m->a[1], *nm;
    u32 cwd = m->a[2], nl, tl, na, nb;
    int r = walk(cwd, from, strlen(from), &a);
    if (r) return r;
    if (a.root) return -EBUSY;
    if ((r = parent_of(cwd, to, &pd, &nm, &nl))) return r == -EINVAL ? -EBUSY : r;
    if (!dir_may()) return -EACCES;
    struct stream pds;
    node_stream(&pd, &pds);
    r = lookup(&pds, pd.root, nm, nl, &b.e);
    if (r && r != -ENOENT) return r;
    int exists = !r;
    tl = q_len;
    memcpy(tq, q, tl * 2);
    if (a.e.kind == K_DIR) {                          /* never into itself: the target's directory reached through it */
        u32 pl = (u32)(nm - to);
        watch_on = 1; watch_hit = 0; watch_lba = a.e.lba; watch_idx = a.e.idx;
        r = walk(cwd, to, pl, &pd);
        watch_on = 0;
        if (r) return r;
        if (watch_hit) return -EINVAL;
        node_stream(&pd, &pds);
        if (exists && (r = lookup(&pds, pd.root, nm, nl, &b.e))) return r;
    }
    memcpy(q, tq, tl * 2); q_len = tl;
    if (readonly) return -EROFS;
    if (a.e.kind == K_ODD || a.e.xalloc) return -EOPNOTSUPP;
    if ((r = name_ok())) return r;
    if (exists && b.e.lba == a.e.lba && b.e.idx == a.e.idx) {      /* the same file */
        if (b.e.nlen == tl && !memcmp(b.e.name, tq, tl * 2)) return 0;
        if ((r = touch()) || (r = set_load(&a.e.dir, a.e.off, setC, &na))) return r;   /* only the case: in place */
        int h = name_hash(q, q_len);
        if (h < 0) return h;
        p16(setC + 32 + 4, (u32)h);
        for (u32 i = 0; i < tl; i++) p16(setC + 64 + (i / 15) * 32 + 2 + (i % 15) * 2, tq[i]);
        set_sum(setC, na);
        return set_store(&a.e.dir, a.e.off, setC, 0, na);
    }
    if (exists) {
        if (b.e.kind == K_DIR && a.e.kind != K_DIR) return -EISDIR;
        if (b.e.kind != K_DIR && a.e.kind == K_DIR) return -ENOTDIR;
        if (b.e.kind == K_ODD || b.e.xalloc) return -EOPNOTSUPP;
        if (b.e.kind == K_DIR && (r = dir_empty(&b.e.s))) return r;
    }
    if ((r = touch())) return r;
    int h = name_hash(q, q_len);
    if (h < 0) return h;
    if ((r = set_load(&a.e.dir, a.e.off, setA, &na))) return r;
    struct ofile *so = slot_at(a.e.lba, a.e.idx);
    if (so && so->kind == K_FILE) set_stream(setA, &so->s, so->s.size);    /* an open file's own sizes are the truth */
    u32 srcn = 2 + (setA[32 + 3] + 14u) / 15, extra = na > srcn ? na - srcn : 0, newn = 2 + (q_len + 14) / 15;
    if (exists) {                                     /* in place: the target's set takes the source's stream */
        if ((r = set_load(&b.e.dir, b.e.off, setC, &nb))) return r;
        if (nb != newn + extra || extra) return -EOPNOTSUPP;
        memcpy(setC + 4, setA + 4, 28);               /* attributes and times */
        setC[32 + 1] = setA[32 + 1];
        memcpy(setC + 32 + 8, setA + 32 + 8, 24);     /* the lengths and the first cluster */
        p16(setC + 32 + 4, (u32)h);
        for (u32 i = 0; i < q_len; i++) p16(setC + 64 + (i / 15) * 32 + 2 + (i % 15) * 2, q[i]);
        set_sum(setC, nb);
        if ((r = set_store(&b.e.dir, b.e.off, setC, 0, nb))) return r;
        struct ofile *tgt = slot_at(b.e.lba, b.e.idx);
        if (tgt) tgt->orphan = 1;                     /* readable through its handle; its clusters at the last close */
        else if ((r = stream_release(b.e.s.first, b.e.alloc, b.e.s.nofat))) return r;
    } else {
        if (newn + extra > SETMAX) return -EOPNOTSUPP;
        memset(setC, 0, (newn + extra) * 32);
        memcpy(setC, setA, 64);
        setC[1] = (u8)(newn + extra - 1);
        setC[32 + 3] = (u8)q_len;
        p16(setC + 32 + 4, (u32)h);
        for (u32 i = 0; i < (q_len + 14) / 15; i++) setC[64 + i * 32] = T_NAME;
        for (u32 i = 0; i < q_len; i++) p16(setC + 64 + (i / 15) * 32 + 2 + (i % 15) * 2, q[i]);
        memcpy(setC + newn * 32, setA + srcn * 32, extra * 32);   /* vendor entries go along (d67 5.3) */
        set_sum(setC, newn + extra);
        pdir_t p;
        pdir_of(&pd, &p);
        if ((r = set_add(&p, setC, newn + extra, &b.e))) return r;
    }
    if ((r = flush_upto(C_DIR))) return r;            /* the new name is on the disk */
    if ((r = set_drop(&a.e.dir, a.e.off))) return r;
    if (so) { so->lba = b.e.lba; so->idx = b.e.idx; so->off = b.e.off; so->dir = b.e.dir; }
    return flush_kind(C_DIR);                         /* and the old one gone: the time with two names is short */
}
static int handle1(struct umsg *m)
{
    static node_t n, d;
    int r;
    struct ofile *o;
    const char *p = (const char *)m->a[0], *nm;
    u32 nl;
    switch (m->type) {
    case FS_OPEN: return do_open(m);
    case FS_CLOSE:
        if ((o = slot_ino(m->a[0])) && !--o->count && o->orphan && !o->stale && !readonly && !touch())
            stream_release(o->s.first, o->s.nclu, o->s.nofat);       /* an unlinked file's clusters at its last close */
        return 0;
    case FS_READ:
        if (!(o = slot_ino(m->a[0])) || o->stale) return m->a[0] == ROOT ? -EISDIR : -ESTALE;
        if (o->kind == K_DIR) return -EISDIR;
        return stream_read(&o->s, m->a[1], (u8 *)m->a[2], m->a[3]);
    case FS_STAT: case FS_LSTAT:
        if ((r = walk(m->a[1], p, strlen(p), &n))) return r;
        if (n.root) { fill_root((struct ustat *)m->a[2]); return 0; }
        fill_ent(&n.e, ent_ino(&n.e), (struct ustat *)m->a[2]);
        if ((o = slot_at(n.e.lba, n.e.idx)) && o->kind == K_FILE) { ((struct ustat *)m->a[2])->size = o->s.size; ((struct ustat *)m->a[2])->mtime = o->mtime; }
        return 0;
    case FS_FSTAT:
        if (m->a[0] == ROOT) { fill_root((struct ustat *)m->a[1]); return 0; }
        if (!(o = slot_ino(m->a[0])) || o->stale) return -ESTALE;
        fill_slot(o, (struct ustat *)m->a[1]);
        return 0;
    case FS_READDIR: return do_readdir(m);
    case FS_READDIRS: return do_readdirs(m);
    case FS_CHDIR:
        if ((r = walk(m->a[1], p, strlen(p), &n))) return r;
        if (node_kind(&n) != K_DIR) return -ENOTDIR;
        if (!may(K_DIR, 0, FSP_X)) return -EACCES;
        return n.root ? (int)ROOT : (int)ent_ino(&n.e);
    case FS_WRITE:
        if (m->a[0] == ROOT) return -EISDIR;
        if (!(o = slot_ino(m->a[0])) || o->stale) return -ESTALE;
        if (o->kind == K_DIR) return -EISDIR;
        if (readonly) return -EROFS;
        return file_write(o, m->a[1], (const u8 *)m->a[2], m->a[3]);
    case FS_MKDIR:
        if ((r = parent_of(m->a[1], p, &d, &nm, &nl))) return r == -EINVAL ? -EEXIST : r;
        return create_in(&d, nm, nl, 1, &n.e);
    case FS_UNLINK: case FS_RMDIR: {
        if ((r = parent_of(m->a[1], p, &d, &nm, &nl))) return r == -EINVAL && m->type == FS_UNLINK ? -EISDIR : r;
        struct stream ds;
        node_stream(&d, &ds);
        if ((r = lookup(&ds, d.root, nm, nl, &n.e))) return r;
        n.root = 0;
        if (m->type == FS_UNLINK && n.e.kind == K_DIR) return -EISDIR;
        if (m->type == FS_RMDIR && n.e.kind != K_DIR) return -ENOTDIR;
        if (!dir_may()) return -EACCES;
        if (readonly) return -EROFS;
        if (n.e.kind == K_ODD || n.e.xalloc) return -EOPNOTSUPP;
        if (n.e.kind == K_DIR && (r = dir_empty(&n.e.s))) return r;
        if ((r = touch()) || (r = set_drop(&n.e.dir, n.e.off))) return r;
        if ((o = slot_at(n.e.lba, n.e.idx))) {
            o->orphan = 1;                            /* readable through its handle; its clusters at the last close */
            if (o->kind == K_DIR) o->s.size = 0;      /* a removed directory lists nothing */
            if (o->kind == K_DIR || n.e.big) o->s.nclu = n.e.alloc;
            return 0;
        }
        return stream_release(n.e.s.first, n.e.alloc, n.e.s.nofat);
    }
    case FS_RENAME: return do_rename(m);
    case FS_LINK:
        if ((r = walk(m->a[2], p, strlen(p), &n))) return r;
        return readonly ? refuse_at(m->a[2], (const char *)m->a[1], 0) : -EPERM;   /* exFAT has no links */
    case FS_SYMLINK:
        return readonly ? refuse_at(m->a[2], (const char *)m->a[1], 0) : -EPERM;
    case FS_CHMOD: {
        if ((r = walk(m->a[1], p, strlen(p), &n))) return r;
        if (!fsp_owner_or_root(cuid, m_uid)) return -EPERM;
        if (readonly) return -EROFS;
        u32 w = m->a[2] & 07777;
        if (node_kind(&n) == K_DIR) return w == m_dmode ? 0 : -EPERM;
        if (w != m_fmode && w != (m_fmode & ~0222u)) return -EPERM;
        u32 ro = w == m_fmode ? 0 : 1;
        if (m_fmode == (m_fmode & ~0222u) || (u32)n.e.ro == ro) return 0;   /* nothing on the disk to change */
        if (n.e.kind == K_ODD) return -EOPNOTSUPP;
        if ((r = touch())) return r;
        u32 cnt;
        if ((r = set_load(&n.e.dir, n.e.off, setB, &cnt))) return r;
        if ((r = set_touch(&n.e, ro ? g16(setB + 4) | A_RO : g16(setB + 4) & ~A_RO, 0))) return r;
        if ((o = slot_at(n.e.lba, n.e.idx))) o->ro = (u8)ro;
        return 0;
    }
    case FS_CHOWN:
        if ((r = walk(m->a[1], p, strlen(p), &n))) return r;
        if (readonly) return -EROFS;
        if (!fsp_is_root(cuid)) return -EACCES;
        if ((m->a[2] != 0xFFFFFFFFu && m->a[2] != m_uid) || (m->a[3] != 0xFFFFFFFFu && m->a[3] != m_gid)) return -EPERM;
        return 0;
    case FS_UTIMES: {
        if ((r = walk(m->a[1], p, strlen(p), &n))) return r;
        int given = m->a[2] != FS_UTIME_NOW;
        if (!fsp_utimes_ok(cuid, m_uid, given, may(node_kind(&n), n.root ? 0 : n.e.ro, FSP_W))) return -EACCES;
        if (readonly) return -EROFS;
        if (n.root) return 0;                         /* the root has no entry */
        if (n.e.kind == K_ODD) return -EOPNOTSUPP;
        u32 t = given ? m->a[2] : (u32)sys_time();
        if ((r = touch()) || (r = set_touch(&n.e, ~0u, t ? t : 1))) return r;
        if ((o = slot_at(n.e.lba, n.e.idx))) o->mtime = t;
        return 0;
    }
    case FS_READLINK:
        return (r = walk(m->a[1], p, strlen(p), &n)) ? r : -EINVAL;
    case FS_STATFS: {
        struct ustatfs *f = (struct ustatfs *)m->a[0];
        if (npend && !readonly && (r = sync_all())) return r;
        if (free_cnt == 0xFFFFFFFFu && (r = count_free())) return r;
        f->bsize = 1u << cb; f->blocks = nclus; f->bfree = free_cnt; f->files = 0; f->ffree = 0;
        return 0;
    }
    case FS_SYNC:
        return go_clean();
    case FS_ROOT: {
        struct fsinfo *fi = (struct fsinfo *)m->a[0];
        strncpy(fi->dev, devname, sizeof fi->dev - 1);
        strcpy(fi->type, "exfat");
        return (int)ROOT;
    }
    case FS_HEALTH:                                   /* read-only, and why (d67 7) */
        return (readonly ? 1 : 0) | health;
    case FS_QUIT:
        quitting = 1;
        return 0;
    }
    return -ENOSYS;
}
static int handle(struct umsg *m)
{
    if (!(m->kflags & UMSG_KERNEL) && m->uid != 0) return -EACCES;   /* raw IPC: inode numbers would bypass every check */
    cuid = m->uid; cgid = m->gid;
    cng = 0;
    if (m->kflags & UMSG_GROUPS) {
        const struct umsg_groups *g = UMSG_GROUPS_AT(m);
        cng = g->n < NGROUPS ? g->n : NGROUPS;
        for (unsigned i = 0; i < cng; i++) cgs[i] = g->g[i];
    }
    if (readonly) {                                   /* D47's answers: the one a writable volume would give, then EROFS */
        const char *p = (const char *)m->a[0];
        int r;
        static node_t n;
        switch (m->type) {
        case FS_OPEN:
            if ((m->a[2] & O_CREAT) && walk(m->a[1], p, strlen(p), &n) == -ENOENT)
                return (r = refuse_at(m->a[1], p, 0)) == -EEXIST ? -EROFS : r;
            break;
        case FS_MKDIR:
            return refuse_at(m->a[1], p, 0);
        case FS_UNLINK: case FS_RMDIR:
            r = refuse_at(m->a[1], p, 1);
            return r == -EINVAL && m->type == FS_UNLINK ? -EISDIR : r;
        case FS_RENAME:
            if ((r = refuse_at(m->a[2], p, 1)) != -EROFS) return r;
            return refuse_at(m->a[2], (const char *)m->a[1], -1);
        case FS_CHMOD: case FS_CHOWN: case FS_UTIMES:
            return (r = walk(m->a[1], p, strlen(p), &n)) ? r : -EROFS;
        }
    }
    return handle1(m);
}

/* ---- the mount ---- */
static int why(const char *t)
{
    dprintf(1, "exfatd: %s: %s\n", devname, t);
    return -1;
}
/* the boot region from the volume's sector BASE (0 the main one, 12 its backup, whose place depends on the sector size:
 * SS, which its boot sector must then say): the boot sector checked (spec 3.1) and the region's checksum over its first
 * 11 sectors (3.4). 0, or the reason */
static const char *check_boot(u32 base, u32 try_ss)
{
    u8 *b = win;                                       /* the boot sector (512 bytes of it are all that is read there) */
    if (dread(base << (try_ss - 9), 1, b)) return "cannot read its boot sector";
    if (memcmp(b + 3, "EXFAT   ", 8)) return "not an exFAT volume (no EXFAT in its boot sector)";
    if (b[510] != 0x55 || b[511] != 0xAA || b[0] != 0xEB || b[1] != 0x76 || b[2] != 0x90) return "its boot sector's signature is wrong";
    for (u32 i = 11; i < 64; i++) if (b[i]) return "its boot sector's must-be-zero bytes are not";
    u32 ss = b[108], cs = b[109], nf = b[110], flags = g16(b + 106);
    if (ss < 9 || ss > 12 || cs > 25 - ss || (base && ss != try_ss)) return "its sector or cluster size is out of range";
    if (b[105] != 1) return "an exFAT revision other than 1.x: refused";
    if (nf != 1 && nf != 2) return "its number of FATs is out of range";
    u64 vlen = g64(b + 72);
    u32 fo = g32(b + 80), fl = g32(b + 84), ho = g32(b + 88), cc = g32(b + 92), rc = g32(b + 96);
    dsh = ss - 9; cb = ss + cs;
    if (vlen < (1u << (20 - ss)) || (vlen << dsh) >> dsh != vlen || vlen << dsh > nsect) return "its length is out of range or past the device";
    if (fo < 24 || !cc || cc > 0xFFFFFFF5u) return "its FAT offset or cluster count is out of range";
    if ((u64)fl << ss < ((u64)cc + 2) * 4 || (u64)fo + (nf == 2 ? (u64)fl << 1 : fl) > ho) return "its FAT is too short or overlaps the clusters";
    if ((u64)ho + ((u64)cc << cs) > vlen) return "its clusters run past its end";
    if (rc < 2 || rc - 2 >= cc) return "its root directory cluster is out of range";
    if ((flags & 1) && nf == 1) return "its active FAT is the second of one";
    /* the checksum of sectors base .. base + 10, all but VolumeFlags and PercentInUse, against sector base + 11 */
    u32 sum = 0, bps = 1u << ss;
    for (u32 sec = 0; sec < 11; sec++)
        for (u32 piece = 0; piece < (bps >> 9); piece++) {
            if (dread(((base + sec) << dsh) + piece, 1, b)) return "cannot read its boot region";
            for (u32 i = 0; i < SECT; i++) {
                u32 at = sec * bps + piece * SECT + i;
                if (at == 106 || at == 107 || at == 112) continue;
                sum = ((sum & 1) ? 0x80000000u : 0) + (sum >> 1) + b[i];
            }
        }
    for (u32 piece = 0; piece < (bps >> 9); piece++) {
        if (dread(((base + 11) << dsh) + piece, 1, b)) return "cannot read its boot checksum";
        for (u32 i = 0; i < SECT; i += 4) if (g32(b + i) != sum) return "its boot region's checksum is wrong";
    }
    vflags = flags; nfats = nf;
    fat_lba = (fo + ((flags & 1) ? fl : 0)) << dsh;
    heap_lba = ho << dsh;
    nclus = cc; root_clus = rc;
    return 0;
}
static int try_mount(const char *name, int restart)
{
    struct umsg m;
    struct diskinfo di;
    (void)restart;
    strncpy(devname, name, sizeof devname - 1);
    if (dport < 0 && (dport = sys_port_find("disk")) < 0) return -1;
    m.type = DISK_OPEN; m.a[0] = (u32)name; m.a[1] = DISK_MOUNT;
    if ((dh = disk_call(dport, &m)) < 0) return why("in use, or no such device");
    m.type = DISK_INFOSZ; m.a[0] = (u32)dh; m.a[1] = (u32)&di; m.a[2] = sizeof di;
    if (disk_call(dport, &m) < 0) { why("cannot read the device"); goto no; }
    maxsect = di.maxsect ? di.maxsect : 1;
    nsect = di.sectors;
    if ((di.caps & DISKCAP_RO) && want_rw) { why("is on a read-only device (write-protected?): -o rw is refused"); goto no; }
    if (di.caps & DISKCAP_RO) readonly = 1, health |= FSH_WPROT;   /* a write-protected stick, a CD: nothing is ever written */
    if (want_ro) readonly = 1;
    if (!cmem) { cmem = malloc(NCACHE * SECT); win = malloc(NWIN * SECT); }
    memset(cache, 0, sizeof cache);
    if (!cmem || !win) { why("out of memory"); goto no; }
    if (nsect < 2048) { why("too small for an exFAT volume"); goto no; }
    const char *e = check_boot(0, 9);
    if (e) {                                           /* the main boot region is damaged: its backup (spec 3), at sector
                                                        * 12 of whichever sector size it says */
        u32 ss = 9;
        while (ss <= 12 && check_boot(12, ss)) ss++;
        if (ss > 12) { why(e); goto no; }
        dprintf(1, "exfatd: %s: %s: its backup boot region is used%s\n", name, e, force ? "" : "; mounted read-only");
        if (!force && !readonly) readonly = 1, health |= FSH_DIRTY;
    }
    if ((vflags & 6) && !readonly) {                  /* d67 2.7: left dirty, or media failures recorded */
        if (!force) {
            dprintf(1, "exfatd: %s: %s: mounted read-only. Check it on a PC (Windows: the drive's Properties, Tools, Check; Linux: fsck.exfat), or mount with -o force\n",
                    name, vflags & 2 ? "was not removed safely" : "has had media failures");
            readonly = 1;
            health |= FSH_DIRTY;
        } else {
            dprintf(1, "exfatd: %s: %s: mounted writable (-o force); it stays marked for a check\n", name,
                    vflags & 2 ? "was not removed safely" : "has had media failures");
            keep_mark = (vflags & 2) != 0;     /* only a mark that was there: media failures alone set none */
            marked = keep_mark;
        }
    } else if (vflags & 2) dprintf(1, "exfatd: %s: marked dirty (not removed cleanly?): read as it is\n", name);
    else if (vflags & 4) dprintf(1, "exfatd: %s: marked as having had media failures: read as it is\n", name);
    if (nfats == 2 && !readonly) {
        dprintf(1, "exfatd: %s: has two FATs (TexFAT): read-only on Zenix\n", name);
        readonly = 1;
    }
    if (!readonly && !(di.caps & (DISKCAP_FLUSH | DISKCAP_RAM)))
        why("the disk cannot flush its write cache: a power cut may damage the volume if the disk reorders writes");
    /* the root directory: its chain's length (spec 3.1.10), at most 256 MB */
    rootst.first = root_clus; rootst.nofat = 0; rootst.cidx = 0; rootst.ccl = 0; rootst.sys = 1;
    sys_n[0] = sys_n[1] = 0; sys_root = 0;
    {
        u32 c = root_clus, n = 1, maxn = (DIR_MAX >> cb) ? DIR_MAX >> cb : 1;
        for (;;) {
            const u8 *s = sect(fat_lba + (c >> 7));
            if (!s) { why("cannot read its FAT"); goto no; }
            u32 v = g32(s + (c & 127) * 4);
            if (v == FAT_EOC) break;
            if (!clus_ok(v) || n >= maxn) { why("its root directory's chain is damaged"); goto no; }
            c = v; n++;
        }
        rootst.nclu = n;
        rootst.size = rootst.vdl = (u32)(((u64)n << cb) > DIR_MAX ? DIR_MAX : (u64)n << cb);
    }
    /* the root's critical entries (spec 7.1-7.3, 8.2): the bitmap and the up-case table must be there, nothing unknown */
    {
        u32 off = 0, nup = 0, lba;
        int r = 0;
        while (off < rootst.size) {
            const u8 *p = dent(&rootst, off, &r, &lba);
            if (!p) { why("cannot read its root directory"); goto no; }
            u32 t = p[0];
            if (t == T_EOD) break;
            if (t == T_BITMAP) {
                u32 first = g32(p + 20);
                u64 len = g64(p + 24);
                if ((p[1] & 1) == (vflags & 1)) {                    /* the active FAT's bitmap */
                    if (!clus_ok(first) || len < (nclus + 7) / 8 || len > 0x20000000u) { why("its allocation bitmap's entry is damaged"); goto no; }
                    bm_first = first; bm_len = (u32)len;
                }
            } else if (t == T_UPCASE) {
                if (!clus_ok(g32(p + 20)) || !g64(p + 24) || g64(p + 24) > 0x20000) { why("its up-case table's entry is damaged"); goto no; }
                up_first = g32(p + 20); up_len = (u32)g64(p + 24);
                nup++;
            } else if (t > 0x80 && t < 0xA0 && t != T_LABEL && t != T_FILE) { why("an entry of a kind unknown to exFAT 1.00 in its root: refused"); goto no; }
            off += 32;
        }
        if (!bm_first || nup != 1) { why(!bm_first ? "no allocation bitmap" : "no up-case table, or two"); goto no; }
    }
    memset(&bmst, 0, sizeof bmst);
    bmst.first = bm_first; bmst.size = bmst.vdl = bm_len; bmst.nclu = (u32)(((u64)bm_len + (1u << cb) - 1) >> cb);
    {                                                 /* their clusters: a FAT chain, or contiguous when the first one's
                                                       * FAT entry is free (a writer that gave them none) */
        const u8 *fs = sect(fat_lba + (bm_first >> 7));
        if (fs && !g32(fs + (bm_first & 127) * 4)) bmst.nofat = 1;
        fs = sect(fat_lba + (up_first >> 7));
        if (fs && !g32(fs + (up_first & 127) * 4)) up_nofat = 1;
    }
    bmst.sys = 1;
    {                                                 /* FS-05: the two tables' runs and the root's first cluster */
        u32 f[2] = { bm_first, up_first }, n[2] = { bmst.nclu, (u32)(((u64)up_len + (1u << cb) - 1) >> cb) };
        int nf[2] = { bmst.nofat, up_nofat }, split = 0;
        for (int i = 0; i < 2; i++) {
            if (n[i] > nclus || f[i] - 2 > nclus - n[i]) { why(i ? "its up-case table runs past the volume" : "its allocation bitmap runs past the volume"); goto no; }
            u32 c = f[i];
            for (u32 k = 1; k < n[i] && !nf[i] && !split; k++) {
                u32 nx;
                if (fat_next(c, &nx) || nx != c + 1) split = 1;
                c = nx;
            }
        }
        if (f[0] - f[1] < n[1] || f[1] - f[0] < n[0] || root_clus - f[0] < n[0] || root_clus - f[1] < n[1]) {
            why("its allocation bitmap, up-case table and root directory share clusters"); goto no;
        }
        sys_first[0] = f[0]; sys_n[0] = n[0]; sys_first[1] = f[1]; sys_n[1] = n[1]; sys_root = root_clus;
        if (split && !readonly) {
            dprintf(1, "exfatd: %s: its allocation bitmap or up-case table is not in one piece: mounted read-only\n", name);
            readonly = 1; health |= FSH_DIRTY;
        }
    }
    return 0;
no:
    m.type = DISK_UNMOUNT; m.a[0] = (u32)dh;
    disk_call(dport, &m);
    dh = -1;
    return -1;
}

/* -o uid=N,gid=N,fmode=OCT,dmode=OCT,ro,rw,force,defaults,noauto */
static u32 optnum(const char *s, u32 base, int *bad)
{
    u32 v = 0;
    if (!*s || *s == ',') *bad = 1;
    for (; *s && *s != ','; s++) {
        if (*s < '0' || *s >= (char)('0' + base)) { *bad = 1; return 0; }
        v = v * base + (u32)(*s - '0');
    }
    return v;
}
static int word_is(const char *o, const char *w)
{
    u32 l = strlen(w);
    return !strncmp(o, w, l) && (o[l] == ',' || !o[l]);
}
static int options(const char *o)
{
    while (*o) {
        int bad = 0;
        if (!strncmp(o, "uid=", 4)) m_uid = optnum(o + 4, 10, &bad);
        else if (!strncmp(o, "gid=", 4)) m_gid = optnum(o + 4, 10, &bad);
        else if (!strncmp(o, "fmode=", 6)) m_fmode = optnum(o + 6, 8, &bad) & 0777;
        else if (!strncmp(o, "dmode=", 6)) m_dmode = optnum(o + 6, 8, &bad) & 0777;
        else if (word_is(o, "rw")) want_rw = 1;
        else if (word_is(o, "ro")) want_ro = 1;
        else if (word_is(o, "force")) force = 1;
        else if (!(word_is(o, "defaults") || word_is(o, "noauto"))) bad = 1;
        if (bad) { dprintf(1, "exfatd: bad option at: %s (uid=, gid=, fmode=, dmode=, ro, rw, force)\n", o); return -1; }
        while (*o && *o != ',') o++;
        if (*o) o++;
    }
    return 0;
}

#ifndef ZHOST
int main(int argc, char **argv)
{
    ztz_who(ZTZ_CLOCK);                 /* the dates on the volume: the zone of the machine's clock (D128) */
    if (argc < 2) { dprintf(1, "usage: exfatd DEVICE [-id START,SIZE] [-o OPTIONS]\n"); return 2; }
    const char *dev = argv[1], *id = 0;
    for (int i = 2; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "-id")) id = argv[i + 1];
        else if (!strcmp(argv[i], "-o")) { if (options(argv[i + 1])) return 1; }
    }
    char pname[16], who[16], name[16], full[64];
    strcpy(pname, "fs."); strncpy(pname + 3, dev, 12); pname[15] = 0;
    strcpy(who, pname);
    int restart = (sys_svc_self() & 0xFFFF) > 1;
    if (id) {                                     /* the place only (volid.h): an all-zero uuid confirms nothing */
        u32 l = strlen(id);
        if (l > 17) l = 17;
        memcpy(full, id, l);
        full[l] = ',';
        memset(full + l + 1, '0', 32);
        full[l + 33] = 0;
        if (vol_find(sys_port_find("disk"), dev, full, name, who, restart)) return 1;
        dev = name;
    }
    if (try_mount(dev, restart)) return 1;
    int port = sys_port_create(pname);
    if (port < 0) { dprintf(1, "exfatd: cannot create the port %s\n", pname); return 1; }
    if (restart) {                                /* the kernel's open files from before: stale until closed (fatd's) */
        static u32 ino[NOPEN];
        int n = sys_svc_opens(ino, sizeof ino);
        for (int i = 0, j = 0; i < n && i < NOPEN; i++)
            if (ino[i] != ROOT) { opens[j].ino = ino[i]; opens[j].count = 1; opens[j].stale = 1; j++; }
    }
    struct umsg *m = 0;
    u32 saved_at = sys_ticks();                   /* the last commit: the clean moment QUIET_TICKS after it */
    int warned = 0;
    for (;;) {
        if (!m) {
            u32 age, now = sys_ticks();
            if (dirty && !broken) {               /* changes wait: the next request, or the commit time */
                age = now - dirty_since;
                if (age < COMMIT_TICKS) m = (struct umsg *)sys3(32, (u32)port, 1 + COMMIT_TICKS - age, 0);
                if (!m) {                         /* on time, also under a steady stream of requests */
                    if (sync_all()) dirty_since = sys_ticks();
                    else saved_at = sys_ticks();
                    continue;
                }
            } else if (marked && !broken) {       /* all saved: counted from the commit, not from the last request */
                age = now - saved_at;
                if (age < QUIET_TICKS) m = (struct umsg *)sys3(32, (u32)port, 1 + QUIET_TICKS - age, 0);
                if (!m) {
                    if (go_clean() && !warned++) dprintf(1, "exfatd: %s: a write failed: the volume stays marked\n", devname);
                    saved_at = sys_ticks();
                    continue;
                }
            } else m = sys_recv(port, 1);
            if ((int)m == -1) break;
        }
        int r = handle(m);
        if (quitting) {
            int e = readonly ? 0 : go_clean();
            if (e || broken) dprintf(1, "exfatd: %s: could not save everything at umount\n", devname);
            sys_reply(m, (e || broken) && !r ? -EIO : r);
            struct umsg u;
            u.type = DISK_UNMOUNT; u.a[0] = (u32)dh;
            disk_call(dport, &u);
            return 0;
        }
        if ((!dirty && !marked) || broken) {
            m = sys_replyrecv(m, r, port);
            if ((int)m == -1) break;
            continue;
        }
        sys_reply(m, r);
        m = 0;
    }
    return 1;
}
#endif
