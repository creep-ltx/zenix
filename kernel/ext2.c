/* SPDX-License-Identifier: GPL-2.0-only */
/* the server is size-critical (it is embedded in the kernel image): optimise for size */
#pragma GCC optimize("Os")
#ifdef FSD
#include "../user/fsenv.h"      /* running as the filesystem server (user mode) */
#else
#include "kernel.h"
#endif
#include "errno.h"
#include "fsproto.h"            /* FS_PATHMAX */

/* ext2 (revision 0/1), written from the public format description. On-disk numbers are little-endian; every field
 * is swapped when read, file data never is.
 * What is mounted (ext2_mount_as, the rules are in docs/architecture.md "ext2: what is mounted"):
 *   - refused: a revision above 1, block size above 4 KB, a superblock or group table that does not add up, and
 *     every INCOMPAT feature except filetype (extents, 64bit, flex_bg, meta_bg, journal recovery, ...);
 *   - read only: unknown RO_COMPAT features (only sparse_super and large_file are known), an ext3 journal
 *     (has_journal: Zenix does not write journals), or a volume marked "has errors";
 *   - read and write otherwise. dir_index (htree) directories are read as plain lists, and a directory Zenix changes
 *     loses its index flag, as e2fsck would; the filetype byte is written when that feature is on; extended
 *     attribute blocks are released with their file.
 * Everything read from the disk is checked before use (block numbers against the volume and against the volume's own
 * tables - data_ok below: superblock and group table copies, bitmaps, inode tables -, inode numbers, directory entry
 * lengths): a damaged disk fails the request with -5 (EIO) and logs "ext2: damaged: ...", it never crashes the server,
 * makes it write outside the volume, or makes it write a file's data over the tables (audit 2026-12-24 FS-01). A
 * server (ext2_guard) serves a volume it met damage on read-only from then on: fsck.ext2 repairs it. */

#ifdef ZHOST                            /* host test build (little-endian PC): disk order is CPU order */
static inline u32 le32(u32 v) { return v; }
static inline u16 le16(u16 v) { return v; }
#else
static inline u32 le32(u32 v)
{
    __asm__("rol.w #8,%0\n\tswap %0\n\trol.w #8,%0" : "+d"(v));
    return v;
}
static inline u16 le16(u16 v) { return (u16)((v >> 8) | (v << 8)); }
#endif

#define EIO_ (-5)
#define EROFS_ (-30)

#define NBUF 48                         /* cache slots at most (one block each) */
static inline u32 strlen_(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
static inline int strcmp_(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}
static inline int memcmp_(const void *a, const void *b, u32 n)
{
    const u8 *p = a, *q = b;
    while (n--) { if (*p != *q) return *p - *q; p++; q++; }
    return 0;
}
static struct { u32 blk, stamp; u8 *data; } buf[NBUF];   /* blk 0xFFFFFFFF: an empty slot (stamp 0) */
static u8 *pool;                        /* the slots' blocks: one allocation, made at the first block read */
static u32 nbuf;                        /* slots in the pool */
u32 ext2_dev_sectors;                   /* the device's size in sectors, set by the caller before the mount; 0: not known */
u32 ext2_cache_bytes;                   /* the cache's size, set by the server before the mount (the 2 MB diet, DESIGN
                                         * D18: by the machine's memory); 0: NBUF blocks */
static u32 stamp;
/* Audit 2026-12-24 FS-06: a server (ext2_lazy) keeps three kinds of block changed in the cache only, for a while:
 *   D_BM   bitmap bits and a new inode's cleared bytes: written before anything that points at what they give out;
 *   D_IND  a file's blocks of block numbers: written after the bitmaps and after the data they name, before the inode;
 *   D_CNT  the free and directory counts of the superblock and the group table: written at the next quiet moment,
 *          sync or umount (ext2_sync). Nothing reads them but df; fsck recounts them after a power cut.
 * Everything else is written through as before, and the order on the disk is still: data, bitmap, block numbers,
 * inode (allocating), inode, then bitmap (freeing) - a cut leaves leaks, never a block in two files or a file with
 * blocks of another's bytes (D17, F5). Before this every data block cost six block writes: its bitmap, a zero-fill,
 * the group's count, the superblock's count, its number in the indirect block, and the data. */
#define D_BM 1
#define D_IND 2
#define D_CNT 3
static u8 dirty[NBUF];
static u8 npend;                        /* slots that are D_BM or D_IND */
int ext2_lazy;                          /* set by a server; 0 (fsck, mkfs): every change is written at once */
static int last_slot;
static u8 hashslot[64];                 /* blk & 63 -> slot that probably holds it */

static u32 part_lba, bsize, ninodes_per_group, inode_size;
static u32 first_data_block, blocks_per_group, ngroups, boot_time;
static u32 sectors_per_block, total_blocks, ninodes;
static u32 gd_blk;                      /* first block of the group descriptor table */
static u32 gd_blocks, itb;              /* the table's blocks; an inode table's blocks */
static u32 rev, f_compat, f_incompat, f_rocompat, first_ino, extra_isize;
static int mounted;
int ext2_readonly;                      /* mounted read-only: every write is refused (EROFS) */
int ext2_clean;                         /* the state's bit 0 ("cleanly unmounted") when it was mounted (D17) */
const char *ext2_why = "";              /* why the last mount was refused or made read-only */
int (*ext2_busy)(u32 ino);              /* set by the server: is this inode open? (its deletion then waits for the close) */

#define COMPAT_HAS_JOURNAL  0x0004
#define COMPAT_EXT_ATTR     0x0008
#define COMPAT_DIR_INDEX    0x0020
#define INCOMPAT_FILETYPE   0x0002
#define RO_SPARSE_SUPER     0x0001
#define RO_LARGE_FILE       0x0002
#define EXT2_INDEX_FL       0x1000      /* i_flags: an htree directory */
#define XATTR_MAGIC         0xEA020000u

/* a damaged disk: say what, at most 20 times (a badly damaged disk must not flood the screen) */
u32 ext2_ndamage;                       /* damage met since the mount (fsd: the volume needs a check, D17) */
int ext2_guard;                         /* set by a server: after damage the volume is read-only (FS-01). fsck leaves it 0 */
static int damaged(const char *what, u32 v)
{
    if (ext2_ndamage++ < 20)
        fs_log("ext2: damaged: %s %u\n", what, v);
    if (ext2_guard && !ext2_readonly) {
        ext2_readonly = 1;              /* as a power cut here: what is half done stays half done (leaks, D17) */
        ext2_why = "read-only: damage was met (run fsck.ext2 on it)";
        fs_log("ext2: this volume is damaged: nothing more is written to it. Check it with fsck.ext2\n");
    }
    return EIO_;
}

/* Names looked up lately, found or not (a server's only, ext2_guard): a directory is read entry by entry from its start,
 * and /bin has hundreds. One slot a hash value, 2 KB in all; names over 23 bytes are not kept. Every change of a
 * directory passes dir_add or dir_change, which forget the name's slot; a directory's number given back (free_inode) and
 * a mount forget everything */
#define NNAME 64
static struct { u32 dir, ino; u8 len; char name[23]; } nc[NNAME];   /* dir 0: empty; ino 0: no such name */
static int nc_slot(u32 dir, const char *name, u32 len)              /* -1: a name that is not kept */
{
    u32 h = dir;
    if (!ext2_guard || !len || len > sizeof nc[0].name)
        return -1;
    for (u32 i = 0; i < len; i++)
        h = (h << 5) + h + (u8)name[i];
    return (int)((h ^ h >> 7) % NNAME);
}
static void nc_forget(u32 dir, const char *name, u32 len)
{
    int i = nc_slot(dir, name, len);
    if (i >= 0)
        nc[i].dir = 0;
}
static void nc_drop(void) { for (int i = 0; i < NNAME; i++) nc[i].dir = 0; }

static void cache_drop(void)            /* forget every cached block (a new device, maybe another block size) */
{
    if (pool)
        fs_free(pool);
    pool = 0;
    nbuf = 0;
    for (int i = 0; i < NBUF; i++) {
        buf[i].blk = 0xFFFFFFFF;
        buf[i].stamp = 0;
        dirty[i] = 0;
    }
    npend = 0;
    last_slot = 0;
    nc_drop();
}

/* the cache's blocks in one piece (malloc's chunks, grown block by block, held a third more than the blocks): as
 * many as ext2_cache_bytes holds, at least 12 (with 8, `ls -l` on a 4 KB-block volume read 4.6 times as much as
 * with 48: the inode table, the directory and the program reading them evict each other; DESIGN D18), at most NBUF;
 * fewer while memory is short (at least 2: a request holds at most one block pointer at a time, so 2 serve, slowly) */
static int cache_setup(void)
{
    u32 n = ext2_cache_bytes ? ext2_cache_bytes / bsize : NBUF;
    if (n < 12)
        n = 12;
    if (n > NBUF)
        n = NBUF;
    while (!(pool = fs_alloc(n * bsize)) && n > 2)
        n /= 2;
    if (!pool)
        return -1;
    nbuf = n;
    for (u32 i = 0; i < n; i++)
        buf[i].data = pool + i * bsize;
    return 0;
}

/* FS-06: the cached blocks not on the disk yet, written in the order above: every kind up to UPTO, but not the slot
 * SKIP (its caller writes it next). A volume that went read-only meanwhile (damage) keeps what it has: as a power cut */
static int bsync(int upto, int skip)
{
    int r = 0;
    for (int kind = D_BM; kind <= upto; kind++)
        for (int i = 0; i < (int)nbuf; i++) {
            if (dirty[i] != kind || i == skip)
                continue;
            if (!ext2_readonly && fs_blk_write(part_lba + buf[i].blk * sectors_per_block, sectors_per_block, buf[i].data))
                r = EIO_;
            if (kind != D_CNT)
                npend--;
            dirty[i] = 0;
        }
    return r;
}
/* the end of a request (the server calls it): what points at blocks is on the disk; the counts may wait */
int ext2_end(void)
{
    return npend ? bsync(D_IND, -1) : 0;
}
/* a quiet moment, sync, umount: the counts too */
int ext2_sync(void)
{
    return bsync(D_CNT, -1);
}

/* returns the cache slot holding block blk (loading it, unless load is 0: the caller fills the whole block), or -1.
 * Fast paths first: the last slot used, then a small hash of block
 * numbers; only a miss scans the whole cache for a victim. */

static int bget(u32 blk, int load)
{
    int victim = 0;
    u32 oldest = 0xFFFFFFFF;
    if (blk >= total_blocks) {          /* every block number from the disk ends here: none outside the volume */
        damaged("block number out of range:", blk);
        return -1;
    }
    stamp++;
    if (buf[last_slot].blk == blk) {    /* an empty slot's 0xFFFFFFFF is never a block number (above) */
        buf[last_slot].stamp = stamp;
        return last_slot;
    }
    int h = hashslot[blk & 63];
    if (buf[h].blk == blk) {
        buf[h].stamp = stamp;
        return last_slot = h;
    }
    if (!pool && cache_setup())
        return -1;
    for (int i = 0; i < (int)nbuf; i++) {
        if (buf[i].blk == blk) {
            buf[i].stamp = stamp;
            hashslot[blk & 63] = (u8)i;
            return last_slot = i;
        }
        if (buf[i].stamp < oldest && !dirty[i]) {   /* the least recently used; an empty slot (0) first */
            oldest = buf[i].stamp;
            victim = i;
        }
    }
    if (dirty[victim]) {                /* (FS-06) every slot waits for the disk: all are written, in their order */
        bsync(D_CNT, -1);
        for (int i = 0; i < (int)nbuf; i++)
            if (buf[i].stamp < buf[victim].stamp)
                victim = i;
    }
    buf[victim].blk = 0xFFFFFFFF;
    buf[victim].stamp = 0;
    if (load && fs_blk_read(part_lba + blk * sectors_per_block, sectors_per_block,
                            buf[victim].data))
        return -1;
    buf[victim].blk = blk;
    buf[victim].stamp = stamp;
    hashslot[blk & 63] = (u8)victim;
    return last_slot = victim;
}

#define bfind(blk) bget(blk, 1)
static __attribute__((noinline)) void bfill_run(u32 blk, u32 k);

/* pointer to the cached block: valid only until the next bfind/bread/bwrite */
static const u8 *bptr(u32 blk)
{
    int i = bfind(blk);
    return i < 0 ? 0 : buf[i].data;
}

static int bread_copy(u32 blk, u32 off, void *dst, u32 len)
{
    int i = bfind(blk);
    if (i < 0)
        return -EIO;
    memcpy(dst, buf[i].data + off, len);
    return 0;
}

/* write-through: the cache and the disk are updated together. HOW: W_PTR (an inode, a directory block, anything that
 * may point at a block or an inode just given out: the waiting bitmaps and block numbers go to the disk first, FS-06),
 * W_DATA (a file's bytes: they point at nothing), W_NEW (a file's block that was just allocated: what the write does
 * not cover is zeros, never the bytes of the file that had the block before) */
#define W_PTR 0
#define W_DATA 1
#define W_NEW 2
static int bwrite_how(u32 blk, u32 off, const void *src, u32 len, int how)
{
    if (ext2_readonly)
        return EROFS_;
    int i = bget(blk, how != W_NEW && (off || len < bsize));    /* a whole block is not read first */
    if (i < 0)
        return -EIO;
    if (how == W_NEW && len < bsize)
        memset(buf[i].data, 0, bsize);
    memcpy(buf[i].data + off, src, len);
    if (how == W_PTR && npend && bsync(D_IND, i))
        return -EIO;
    if (dirty[i]) {                     /* it goes to the disk whole, now */
        if (dirty[i] != D_CNT)
            npend--;
        dirty[i] = 0;
    }
    return fs_blk_write(part_lba + blk * sectors_per_block, sectors_per_block,
                     buf[i].data);
}
static int bwrite_copy(u32 blk, u32 off, const void *src, u32 len)
{
    return bwrite_how(blk, off, src, len, W_PTR);
}
/* FS-06: a change of KIND (above) made in the cache; the disk gets it later (a server), or now */
static int bchange(u32 blk, u32 off, const void *src, u32 len, int kind)
{
    if (!ext2_lazy)
        return bwrite_copy(blk, off, src, len);
    if (ext2_readonly)
        return EROFS_;
    int i = bget(blk, 1);
    if (i < 0)
        return -EIO;
    memcpy(buf[i].data + off, src, len);
    if (!dirty[i]) {
        dirty[i] = (u8)kind;
        if (kind != D_CNT)
            npend++;
    }
    return 0;
}

static u32 rd32(const u8 *p) { return le32(*(const u32 *)p); }
static u32 rd16(const u8 *p) { return le16(*(const u16 *)p); }

/* Audit 2026-12-24 FS-01: may a file (or the allocator) have block blk? Not outside the volume, and not one of the
 * volume's own tables: the superblock and group table (and their copies in the groups that carry one), a group's two
 * bitmaps, its inode table. A damaged bitmap or block pointer names such a block as easily as any other, and writing
 * or freeing it destroys a part of the volume no file owns. The group's three numbers are kept from the last question
 * (a file's blocks are mostly in one group), so the usual answer costs a few compares. */
#define BADBLK 0xFFFFFFFFu              /* never a block number (bget refuses it): a pointer that failed data_ok */
static u32 zg = BADBLK, z_bb, z_ib, z_it;
static int has_super(u32 g)             /* does group g start with a copy of the superblock and the group table? */
{
    if (g < 2 || !(f_rocompat & RO_SPARSE_SUPER))
        return 1;
    for (u32 b = 3; b <= 7; b += 2) {
        u32 p = b;
        while (p < g)
            p *= b;                     /* (g < 2^32 / 1024 groups: no overflow before p >= g) */
        if (p == g)
            return 1;
    }
    return 0;
}
static int data_ok(u32 blk)
{
    if (blk <= first_data_block || blk >= total_blocks)
        return 0;
    u32 g = (blk - first_data_block) / blocks_per_group, o = (blk - first_data_block) % blocks_per_group;
    if (g != zg) {
        u8 d[12];
        u32 go = g * 32;
        if (bread_copy(gd_blk + go / bsize, go % bsize, d, 12))
            return 0;
        zg = g; z_bb = rd32(d); z_ib = rd32(d + 4); z_it = rd32(d + 8);
    }
    if (blk == z_bb || blk == z_ib || blk - z_it < itb)
        return 0;
    return !(o <= gd_blocks && has_super(g));
}
/* a block number read from an inode or an indirect block: itself, 0 (a hole), or BADBLK when no file may have it */
static u32 ptr(u32 blk)
{
    if (!blk || data_ok(blk))
        return blk;
    damaged("a file's block number is outside the data area:", blk);
    return BADBLK;
}

/* ---- the device is a partition (or a bare disk) opened through the disk
 * server: sector 0 of it is where the filesystem starts ---- */

int ext2_probe(void)
{
    u8 sec[512];
    if (fs_blk_read(2, 1, sec))         /* byte 1024: superblock */
        return 0;
    return le16(*(u16 *)(sec + 56)) == 0xEF53;
}

static void feature_names(char *out, u32 bits, const char *const *names)
{
    u32 n = 0;
    out[0] = 0;
    for (int i = 0; i < 32 && n < 90; i++) {
        if (!(bits & (1u << i)))
            continue;
        const char *s = names[i] ? names[i] : "?";
        if (n) out[n++] = ' ';
        while (*s && n < 98) out[n++] = *s++;
    }
    out[n] = 0;
}
static const char *const incompat_names[32] = { "compression", "filetype", "needs_recovery", "journal_dev", "meta_bg",
    0, "extent", "64bit", "mmp", "flex_bg", "ea_inode", 0, "dirdata", "metadata_csum_seed", "large_dir", "inline_data",
    "encrypt", "casefold" };
static const char *const rocompat_names[32] = { "sparse_super", "large_file", "btree_dir", "huge_file", "uninit_bg",
    "dir_nlink", "extra_isize", "has_snapshot", "quota", "bigalloc", "metadata_csum", "replica", "read-only", "project",
    "shared_blocks", "verity", "orphan_present" };
static char why_buf[160];

static int refuse(const char *why)
{
    ext2_why = why;
    fs_log("ext2: not mounted: %s\n", why);
    return -1;
}
static void readonly(const char *why)
{
    if (!ext2_readonly)
        ext2_why = why;
    ext2_readonly = 1;
}

/* mode EXT2_RW: the volume must be writable (the root, fsck), else it is refused; EXT2_ANY: read-only is allowed */
int ext2_mount_as(int mode)
{
    u8 sb[1024];
    part_lba = 0;
    mounted = 0;
    ext2_readonly = 0;
    ext2_why = "";
    ext2_ndamage = 0;
    cache_drop();
    total_blocks = 0;
    if (fs_blk_read(part_lba + 2, 2, sb))
        return refuse("cannot read the superblock");
    if (rd16(sb + 56) != 0xEF53)
        return refuse("no ext2 superblock");
    rev = rd32(sb + 76);
    u32 logbs = rd32(sb + 24);
    if (rev > 1)
        return refuse("unknown ext2 revision");
    if (logbs > 2)
        return refuse("block size above 4 KB");
    bsize = 1024u << logbs;
    sectors_per_block = bsize / 512;
    ninodes = rd32(sb + 0);
    total_blocks = rd32(sb + 4);
    first_data_block = rd32(sb + 20);
    blocks_per_group = rd32(sb + 32);
    ninodes_per_group = rd32(sb + 40);
    boot_time = rd32(sb + 48);          /* last write time: a clock of sorts */
    if (first_data_block != (bsize == 1024 ? 1u : 0u) || total_blocks <= first_data_block + 2 ||
        rd32(sb + 28) != logbs || blocks_per_group == 0 || blocks_per_group > 8 * bsize ||
        ninodes_per_group == 0 || ninodes_per_group > 8 * bsize) {
        total_blocks = 0;
        return refuse("damaged superblock (sizes)");
    }
    if (total_blocks > 0xFFFFFFFFu - blocks_per_group) {
        total_blocks = 0;
        return refuse("damaged superblock (sizes)");
    }
    ngroups = (total_blocks - first_data_block + blocks_per_group - 1) / blocks_per_group;
    if (ngroups > 0x03FFFFFFu || ninodes / ninodes_per_group != ngroups || ninodes % ninodes_per_group) {
        total_blocks = 0;
        return refuse("damaged superblock (inode count)");
    }
    inode_size = 128;
    first_ino = 11;
    f_compat = f_incompat = f_rocompat = 0;
    extra_isize = 0;
    if (rev == 1) {
        inode_size = rd16(sb + 88);
        first_ino = rd32(sb + 84);
        f_compat = rd32(sb + 92);
        f_incompat = rd32(sb + 96);
        f_rocompat = rd32(sb + 100);
        extra_isize = rd16(sb + 350);                   /* s_want_extra_isize */
        if (inode_size < 128 || inode_size > bsize || (inode_size & (inode_size - 1)) ||
            first_ino < 11 || first_ino > ninodes || extra_isize > inode_size - 128 || (extra_isize & 3)) {
            total_blocks = 0;
            return refuse("damaged superblock (inode size or first inode)");
        }
    }
    if (f_incompat & ~(u32)INCOMPAT_FILETYPE) {
        char names[100];
        feature_names(names, f_incompat & ~(u32)INCOMPAT_FILETYPE, incompat_names);
        snprintf(why_buf, sizeof why_buf, "features Zenix cannot read: %s (ext3/ext4?)", names);
        total_blocks = 0;
        return refuse(why_buf);
    }
    /* the group table and every group's bitmaps and inode table must lie inside their group */
    gd_blk = first_data_block + 1;
    gd_blocks = (ngroups * 32 + bsize - 1) / bsize;
    itb = (ninodes_per_group * inode_size + bsize - 1) / bsize;
    zg = BADBLK;
    /* a volume larger than its device, or than 2^32 sectors (a block's sector would wrap onto another block's) */
    if (total_blocks > 0xFFFFFFFFu / sectors_per_block ||
        (ext2_dev_sectors && total_blocks > ext2_dev_sectors / sectors_per_block)) {
        total_blocks = 0;
        return refuse("damaged superblock (the volume is larger than its partition)");
    }
    if (gd_blk + gd_blocks > total_blocks) {
        total_blocks = 0;
        return refuse("damaged superblock (group table)");
    }
    for (u32 g = 0; g < ngroups; g++) {
        u8 d[12];
        u32 o = g * 32;
        if (bread_copy(gd_blk + o / bsize, o % bsize, d, 12)) {
            total_blocks = 0;
            return refuse("cannot read the group table");
        }
        u32 gs = first_data_block + g * blocks_per_group;
        u32 ge = total_blocks - gs < blocks_per_group ? total_blocks : gs + blocks_per_group;
        u32 bb = rd32(d), ib = rd32(d + 4), it = rd32(d + 8);
        u32 hs = has_super(g) ? gs + 1 + gd_blocks : gs;        /* past the superblock and group table copy */
        if (bb < hs || bb >= ge || ib < hs || ib >= ge || it < hs || it >= ge || itb > ge - it ||
            bb == ib || bb - it < itb || ib - it < itb) {          /* (FS-01: nor one table inside another) */
            snprintf(why_buf, sizeof why_buf, "damaged group table (group %u)", g);
            total_blocks = 0;
            return refuse(why_buf);
        }
    }
    if (f_rocompat & ~(u32)(RO_SPARSE_SUPER | RO_LARGE_FILE)) {
        char names[100];
        feature_names(names, f_rocompat & ~(u32)(RO_SPARSE_SUPER | RO_LARGE_FILE), rocompat_names);
        snprintf(why_buf, sizeof why_buf, "read-only: features Zenix cannot write: %s", names);
        readonly(why_buf);
    }
    if (f_compat & COMPAT_HAS_JOURNAL)
        readonly("read-only: ext3 journal (Zenix does not write journals)");
    if (rd16(sb + 58) & 2)
        readonly("read-only: the filesystem has errors (run fsck.ext2 on it)");
    ext2_clean = rd16(sb + 58) & 1;
    if (ext2_readonly && mode == EXT2_RW) {
        ext2_readonly = 0;
        total_blocks = 0;
        return refuse(ext2_why + 11);                   /* without the "read-only: " */
    }
    mounted = 1;
    fs_log("ext2: %u KB blocks, %u blocks, %u inodes%s\n",
            bsize / 1024, total_blocks, ninodes, ext2_readonly ? ", read-only" : "");
    if (ext2_readonly)
        fs_log("ext2: %s\n", ext2_why);
    return 0;
}

int ext2_mount(void)
{
    return ext2_mount_as(EXT2_RW);
}

/* Errors are the negative errno numbers of kernel/errno.h (audit E): -ENOENT, -EEXIST, -ENOTDIR, -EISDIR, -ENOTEMPTY,
 * -ENOSPC, -EIO (a damaged volume or the disk), -EROFS ... */
/* DESIGN D49: while set (fsd's FS_READDIRS: a directory's inodes read in a row), an inode table block not cached comes
 * with the blocks after it in one read (as many as ext2_read takes ahead), not one disk request a block */
int ext2_iget_ahead;

/* the cached bytes of inode INO (valid until the next cache use), 0 on an error. With ext2_iget_ahead (D49) an inode
 * table block not cached comes with the blocks after it */
static const u8 *iraw(u32 ino)
{
    if (!mounted || ino == 0 || ino > ninodes)
        return 0;
    u32 grp = (ino - 1) / ninodes_per_group, idx = (ino - 1) % ninodes_per_group, gdoff = grp * 32;
    const u8 *g = bptr(gd_blk + gdoff / bsize);
    if (!g)
        return 0;
    u32 pos = idx * inode_size, b = rd32(g + gdoff % bsize + 8) + pos / bsize;
    if (ext2_iget_ahead && b < total_blocks && buf[hashslot[b & 63]].blk != b)
        bfill_run(b, total_blocks - b < nbuf / 4 ? total_blocks - b : nbuf / 4);
    const u8 *p = bptr(b);
    return p ? p + pos % bsize : 0;
}
/* D49: the inode's numbers a stat shows (ino, mode, uid, size, mtime, gid, links), as ext2_iget reads them, nothing else */
int ext2_istat(u32 ino, struct inode *out)
{
    const u8 *raw = iraw(ino);
    if (!raw)
        return -EIO;
    out->ino = ino;
    out->mode = (u16)rd16(raw + 0);
    out->uid = (u16)rd16(raw + 2);
    out->size = rd32(raw + 4);
    out->mtime = rd32(raw + 16);
    out->gid = (u16)rd16(raw + 24);
    out->links = (u16)rd16(raw + 26);
    return 0;
}
int ext2_iget(u32 ino, struct inode *out)
{
    const u8 *raw = iraw(ino);
    if (!raw)
        return -EIO;
    out->ino = ino;
    out->mode = (u16)rd16(raw + 0);
    out->uid = (u16)rd16(raw + 2);
    out->size = rd32(raw + 4);
    out->mtime = rd32(raw + 16);
    out->gid = (u16)rd16(raw + 24);
    out->links = (u16)rd16(raw + 26);
    out->nblocks = rd32(raw + 28);
    out->flags = rd32(raw + 32);
    out->acl = rd32(raw + 104);
    out->size_high = S_ISREG(out->mode) ? rd32(raw + 108) : 0;
    for (int i = 0; i < 15; i++)
        out->block[i] = rd32(raw + 40 + i * 4);
    return 0;
}

/* is this a fast symbolic link (the target text in the inode's block array, no data block)? As Linux decides it:
 * a symlink whose block count, without its extended-attribute block, is 0. */
static int fast_symlink(const struct inode *in)
{
    u32 ea = in->acl ? bsize / 512 : 0;
    return S_ISLNK(in->mode) && in->nblocks <= ea && in->size < 60;
}
/* does block[] hold block numbers? Not for fast symbolic links (text) or device inodes (device numbers). */
static int has_block_map(const struct inode *in)
{
    return S_ISREG(in->mode) || S_ISDIR(in->mode) || (S_ISLNK(in->mode) && !fast_symlink(in));
}

/* entry idx of the indirect block blk: a block number, 0 (a hole, or no indirect block), or BADBLK (blk is BADBLK or
 * cannot be read, or the entry is no block a file may have: the caller's read or write of it then fails, EIO) */
static u32 ind(u32 blk, u32 idx)
{
    u32 v;
    if (!blk)
        return 0;
    if (bread_copy(blk, idx * 4, &v, 4))
        return BADBLK;
    return ptr(le32(v));
}

__attribute__((noinline)) u32 ext2_bmap(const struct inode *in, u32 n)
{
    u32 per = bsize / 4;
    if (!has_block_map(in))
        return 0;
    if (n < 12)
        return ptr(in->block[n]);
    n -= 12;
    if (n < per)
        return ind(ptr(in->block[12]), n);
    n -= per;
    if (n < per * per)
        return ind(ind(ptr(in->block[13]), n / per), n % per);
    n -= per * per;
    return ind(ind(ind(ptr(in->block[14]), n / (per * per)), (n / per) % per), n % per);
}

/* D29 16.23 (FS_BMAP): from the file's 512-byte sector `first` on, at most n runs of sectors on the device into r
 * (pairs: the first sector, the count; 0xFFFFFFFF for a hole), each run following the one before in the file, the
 * last ending at the file's last sector: the runs filled (0 at or past the end) */
int ext2_runs(const struct inode *in, u32 first, u32 *r, u32 n)
{
    u32 spb = bsize >> 9, end = (in->size + 511) >> 9, k = 0;
    while (first < end) {
        u32 b = ext2_bmap(in, first / spb), c = spb - first % spb;
        if (b >= total_blocks)          /* a block number from the disk outside the volume: the runs so far (zine then
                                         * keeps the file in memory, whose read meets the same damage) */
            return k ? (int)k : damaged("block number out of range:", b);
        u32 s = b ? part_lba + b * spb + first % spb : 0xFFFFFFFFu;
        if (c > end - first)
            c = end - first;
        if (k && r[2 * k - 1] < 0x10000000u &&
            (s == 0xFFFFFFFFu ? r[2 * k - 2] == s : r[2 * k - 2] != 0xFFFFFFFFu && r[2 * k - 2] + r[2 * k - 1] == s))
            r[2 * k - 1] += c;
        else if (k == n)
            break;
        else
            r[2 * k] = s, r[2 * k + 1] = c, k++;
        first += c;
    }
    return (int)k;
}

/* Sequential reading (docs/d42-faster-ide.md): block lb of a file is blk, most likely not cached; it and the blocks
 * after it that are its neighbours on the disk and not cached either - at most a quarter of the cache - go into as many
 * neighbouring slots, the ones whose newest use is the oldest, with one disk request. (A block is never in two slots:
 * writes update one.) */
static __attribute__((noinline)) void bfill(const struct inode *in, u32 lb, u32 blk)
{
    u32 k;
    for (k = 1; k < nbuf / 4 && blk + k < total_blocks && ext2_bmap(in, lb + k) == blk + k; k++)
        ;                               /* (past the file's end: unmapped, 0) */
    bfill_run(blk, k);
}
/* blk and up to k - 1 blocks after it (all on the volume) into the cache in one read, the run ending at a cached one */
static __attribute__((noinline)) void bfill_run(u32 blk, u32 k)
{
    u32 i, j, w = 0, wmax = 0xFFFFFFFF;
    for (i = 0; i < nbuf; i++)
        if (buf[i].blk - blk < k)
            k = buf[i].blk - blk;       /* a cached one ends the run (blk itself: k 0) */
    if (k < 2)
        return;                         /* one block: bfind's own miss */
    for (i = 0; i + k <= nbuf; i++) {
        u32 m = 0;
        for (j = i; j < i + k; j++)
            if (dirty[j])
                m = 0xFFFFFFFF;         /* (FS-06) not over a block that is not on the disk yet */
            else if (buf[j].stamp > m)
                m = buf[j].stamp;
        if (m < wmax)
            wmax = m, w = i;
    }
    if (wmax == 0xFFFFFFFF)
        return;
    for (j = w; j < w + k; j++)
        buf[j].blk = 0xFFFFFFFF, buf[j].stamp = 0;
    if (fs_blk_read(part_lba + blk * sectors_per_block, k * sectors_per_block, buf[w].data))
        return;                         /* the slots stay empty; bfind reads blk alone and says what failed */
    stamp++;
    for (j = 0; j < k; j++, w++) {
        buf[w].blk = blk + j;
        buf[w].stamp = stamp;
        hashslot[(blk + j) & 63] = (u8)w;
    }
}

/* Reading a file (docs/d42-faster-ide.md): a read that goes on from where the last one ended, or starts the file, loads
 * a block that is not cached together with the ones after it (bfill), so neither small reads (cat, cp: 1 KB) nor big
 * ones ask the disk once per block. */
static u32 ra_ino, ra_next;             /* the last read's inode and where it ended */

int ext2_read(const struct inode *in, u32 off, void *dst, u32 n)
{
    u8 *d = dst;
    if (off >= in->size)
        return 0;
    if (n > in->size - off)
        n = in->size - off;
    int seq = off == 0 || (in->ino == ra_ino && off == ra_next);
    u32 done = 0;
    while (done < n) {
        u32 pos = off + done, lb = pos / bsize;
        u32 chunk = bsize - pos % bsize;
        if (chunk > n - done)
            chunk = n - done;
        u32 blk = ext2_bmap(in, lb);
        if (blk) {
            if (seq && blk < total_blocks && buf[hashslot[blk & 63]].blk != blk)
                bfill(in, lb, blk);             /* not at its hash slot: most likely not cached */
            if (bread_copy(blk, pos % bsize, d + done, chunk))
                return EIO_;
        } else {
            memset(d + done, 0, chunk);     /* hole */
        }
        done += chunk;
    }
    ra_ino = in->ino;
    ra_next = off + n;
    return (int)n;
}

/* is the directory entry at p (rl bytes left in the block from it) well formed? */
static int dirent_bad(const u8 *e, u32 left)
{
    u32 rl = rd16(e + 4), nl = e[6];
    u32 ino = rd32(e);                  /* (FS-01: no name is a reserved inode's - the bad-blocks list, the resize
                                         * inode, the journal -: removing it would free blocks no file owns) */
    return left < 8 || rl < 8 || (rl & 3) || rl > left || nl + 8 > rl || ino > ninodes ||
           (ino && ino < first_ino && ino != 2);
}

/* Audit 2026-12-24 FS-08: a name of more than 63 bytes (a volume written elsewhere) does not fit a listing's entry.
 * It was listed cut to 63 bytes, a name nothing could open or remove. It is listed as its start, '~' and its inode
 * number in hexadecimal (as the FFS, PFS3 and ISO 9660 servers do), and that name finds it: in a path, to remove it,
 * to rename it. The start ends at a whole UTF-8 character. OUT has 64 bytes; returns the length */
static u32 long_alias(const u8 *e, char *out)
{
    u32 ino = rd32(e), nh = 1, pre, i;
    while (nh < 8 && ino >> (4 * nh))
        nh++;
    pre = 62 - nh;
    while (pre && (e[8 + pre] & 0xC0) == 0x80)
        pre--;
    memcpy(out, e + 8, pre);
    out[pre++] = '~';
    for (i = nh; i-- > 0;)
        out[pre++] = "0123456789abcdef"[(ino >> (4 * i)) & 15];
    out[pre] = 0;
    return pre;
}
/* is the entry at e (checked, in use) called name? By its own name, or - a name over 63 bytes - as it is listed */
static int ent_is(const u8 *e, const char *name, u32 len)
{
    u32 nl = e[6];
    char a[64];
    if (nl > 63) {
        if (len != nl && (len > 63 || long_alias(e, a) != len || memcmp_(a, name, len)))
            return 0;
        if (len != nl)
            return 1;
    } else if (nl != len)
        return 0;
    return !memcmp_(e + 8, name, len);
}

/* next live directory entry at/after byte offset *cookie, parsed in place in
 * the cache (one block lookup per call, not per field); returns 1, 0 at the
 * end, -5 on a damaged directory */
int ext2_readdir(const struct inode *dir, u32 *cookie, struct udirent *out)
{
    u32 off = *cookie;
    if (off & 3)
        return EIO_;
    while (off < dir->size) {
        u32 blk = ext2_bmap(dir, off / bsize);
        const u8 *p = blk ? bptr(blk) : 0;
        if (!p)
            return damaged("directory block missing in inode", dir->ino);
        u32 end = bsize - off % bsize;          /* bytes left in this block */
        const u8 *e = p + off % bsize;
        if (off % bsize && off == *cookie) {    /* (audit 2026-12-24 FS-09) a place the caller gave, perhaps by lseek:
                                                 * it must be where an entry starts, or name bytes would be read as one */
            u32 o = 0;
            while (o < off % bsize && !dirent_bad(p + o, bsize - o))
                o += rd16(p + o + 4);
            if (o != off % bsize)
                return -EINVAL;
        }
        if (dirent_bad(e, end))
            return damaged("directory entry in inode", dir->ino);
        u32 rl = rd16(e + 4);
        off += rl;
        u32 ino = rd32(e);
        if (ino == 0)
            continue;
        u32 nl = e[6];
        if (nl > sizeof out->name - 1)
            long_alias(e, out->name);           /* (FS-08) */
        else {
            memcpy(out->name, e + 8, nl);
            out->name[nl] = 0;
        }
        out->ino = ino;
        out->type = (f_incompat & INCOMPAT_FILETYPE) ? e[7] : 0;
        *cookie = off;
        return 1;
    }
    *cookie = off;
    return 0;
}

int ext2_lookup(const struct inode *dir, const char *name, u32 len, u32 *ino)
{
    if (!S_ISDIR(dir->mode))
        return -ENOTDIR;
    int c = nc_slot(dir->ino, name, len);
    if (c >= 0) {
        if (nc[c].dir == dir->ino && nc[c].len == len && !memcmp_(nc[c].name, name, len)) {
            *ino = nc[c].ino;
            return nc[c].ino ? 0 : -ENOENT;
        }
        nc[c].dir = 0;
        nc[c].ino = 0;
        nc[c].len = (u8)len;
        memcpy(nc[c].name, name, len);
    }
    for (u32 b = 0; b < dir->size / bsize; b++) {
        u32 blk = ext2_bmap(dir, b);
        const u8 *p = blk ? bptr(blk) : 0;
        if (!p)
            return damaged("directory block missing in inode", dir->ino);
        for (u32 o = 0; o + 8 <= bsize;) {
            if (dirent_bad(p + o, bsize - o))
                return damaged("directory entry in inode", dir->ino);
            u32 rl = rd16(p + o + 4);
            u32 nl = p[o + 6];
            if ((nl == len || nl > 63) && rd32(p + o) != 0 && ent_is(p + o, name, len)) {
                *ino = rd32(p + o);
                if (c >= 0) {
                    nc[c].ino = *ino;
                    nc[c].dir = dir->ino;
                }
                return 0;
            }
            o += rl;
        }
    }
    if (c >= 0)
        nc[c].dir = dir->ino;           /* the whole directory read: the name is not there */
    return -ENOENT;
}

/* the bytes of a fast symbolic link (up to 59 characters stored in the inode's block array) */
static void fast_link_bytes(const struct inode *in, char *out, u32 n)
{
    for (u32 i = 0; i < n; i++)
        out[i] = (char)(in->block[i / 4] >> (8 * (i % 4)));    /* the on-disk bytes are little-endian words */
}

/* the target of a symbolic link inode into buf (max bytes, no NUL); returns its length */
int ext2_readlink(const struct inode *in, char *buf, u32 max)
{
    u32 n = in->size < max ? in->size : max;
    if (fast_symlink(in))
        fast_link_bytes(in, buf, n);
    else if (ext2_read(in, 0, buf, n) != (int)n)
        return EIO_;
    return (int)n;
}

/* resolve a path; cwd is the starting inode; follow_last: a final symbolic link is followed */
/* Who is asking. The filesystem server sets these for each request and turns enforcement on; mkfs and fsck leave
 * it off. Root passes every check except "execute" on a file that has no x bit at all. */
u32 ext2_uid, ext2_gid, ext2_umask = 022;
u32 ext2_ngroups;                       /* and its supplementary groups (UMSG_GROUPS, fsproto.h) */
u16 ext2_groups[NGROUPS];
int ext2_enforce, ext2_denied;          /* ext2_denied: the last failure was a permission failure */

int ext2_access(const struct inode *in, int want)       /* want: FSP_R, FSP_W, FSP_X; the rules are in fsperm.h */
{
    if (!ext2_enforce)
        return 1;
    int ok = fsp_access(ext2_uid, ext2_gid, ext2_ngroups, ext2_groups, in->mode, in->uid, in->gid, want);
    if (!ok)
        ext2_denied = 1;
    return ok;
}

/* DESIGN D26: with ext2_stoplinks set (fsd, for a request with UMSG_LINKS) a walk of an absolute path follows no
 * symbolic link: at the first one it would follow it answers -FS_LINKED and leaves where (the link's name at
 * [ext2_lk_s, ext2_lk_e) of the path walked, ext2_lk_path, and its inode) for the server,
 * which builds the continuation from the request's own path (kernel/fsproto.h) */
int ext2_stoplinks;
const char *ext2_lk_path;
u32 ext2_lk_s, ext2_lk_e, ext2_lk_ino;

int ext2_namei_ex(const char *path, u32 cwd, struct inode *out, int depth, int follow_last)
{
    const char *start = path;
    u32 cur = (path[0] == '/') ? 2 : cwd;
    struct inode in;
    int r;
    if (depth > 8)
        return -ELOOP;
    if ((r = ext2_iget(cur, &in)))
        return r;
    while (*path) {
        while (*path == '/')
            path++;
        if (!*path)
            break;
        const char *e = path;
        while (*e && *e != '/')
            e++;
        u32 next;
        if (!S_ISDIR(in.mode))
            return -ENOTDIR;
        if (!ext2_access(&in, 1))               /* searching a directory needs x */
            return -EACCES;
        if (e - path > 255)
            return -ENAMETOOLONG;
        if ((r = ext2_lookup(&in, path, (u32)(e - path), &next)))
            return r;
        struct inode nin;
        if ((r = ext2_iget(next, &nin)))
            return r;
        const char *rest = e;
        while (*rest == '/')
            rest++;
        if (S_ISLNK(nin.mode) && (*rest || follow_last)) {
            if (ext2_stoplinks && start[0] == '/') {
                ext2_lk_path = start; ext2_lk_s = (u32)(path - start); ext2_lk_e = (u32)(e - start);
                ext2_lk_ino = next;
                return -FS_LINKED;
            }
            char target[256];
            if (nin.size > 255)
                return -ENAMETOOLONG;           /* audit F15: never follow a prefix of a longer target */
            int n = ext2_readlink(&nin, target, 255);
            if (n < 0)
                return n;
            target[n] = 0;
            struct inode t;
            if ((r = ext2_namei_ex(target, in.ino, &t, depth + 1, 1)))
                return r;
            nin = t;
        }
        in = nin;
        path = e;
        if (*rest && !S_ISDIR(in.mode))
            return -ENOTDIR;
    }
    *out = in;
    return 0;
}

int ext2_namei(const char *path, u32 cwd, struct inode *out, int depth)
{
    return ext2_namei_ex(path, cwd, out, depth, 1);
}

/* ================= writing ================= */

static inline void wr32(u8 *p, u32 v) { *(u32 *)p = le32(v); }
static inline void wr16(u8 *p, u16 v) { *(u16 *)p = le16(v); }

static u32 fs_now(void)
{
    return fs_time();
}

/* group descriptor field helpers: field at byte `f` of descriptor g */
static int gd_get(u32 g, u32 f, u32 size, u32 *v)
{
    if (g >= ngroups)
        return -1;
    u32 o = g * 32 + f;
    u8 b[4];
    if (bread_copy(gd_blk + o / bsize, o % bsize, b, size))
        return -1;
    *v = size == 2 ? le16(*(u16 *)b) : le32(*(u32 *)b);
    return 0;
}

static int gd_add(u32 g, u32 f, int delta)      /* 16-bit counters */
{
    u32 v;
    if (gd_get(g, f, 2, &v))
        return -1;
    u8 b[2];
    wr16(b, (u16)(v + (u32)delta));
    u32 o = g * 32 + f;
    return bchange(gd_blk + o / bsize, o % bsize, b, 2, D_CNT);
}

static int sb_add(u32 f, int delta)             /* 32-bit counters in the superblock */
{
    u32 blk = bsize == 1024 ? 1 : 0, base = bsize == 1024 ? 0 : 1024;
    u8 b[4];
    if (bread_copy(blk, base + f, b, 4))
        return -1;
    wr32(b, rd32(b) + (u32)delta);
    return bchange(blk, base + f, b, 4, D_CNT);
}

/* clear the superblock's "cleanly unmounted" state (s_state bit 0, not bit 1 "has errors", which makes a read-only
 * mount): Linux and e2fsck then check the volume. A restarted fsd does it when its predecessor ended in the middle of a
 * request (DESIGN D11 5.4: ext2 has no journal, the change may be half done). */
int ext2_mark_unclean(void)                     /* 0, -EROFS, or -EIO (audit A14: was a bare -1) */
{
    int r = ext2_set_clean(0);
    return r < 0 ? r : 0;
}

/* the clean bit itself (FS_MARK, DESIGN D15: zup marks the root while it installs): the bit before (1 clean, 0 not),
 * or -EROFS / -EIO */
int ext2_set_clean(int clean)
{
    u32 blk = bsize == 1024 ? 1 : 0, base = bsize == 1024 ? 0 : 1024;
    u8 b[2];
    if (ext2_readonly)
        return -EROFS;
    if (bread_copy(blk, base + 58, b, 2))
        return -EIO;
    u16 st = rd16(b);
    wr16(b, (u16)(clean ? st | 1u : st & ~1u));
    return bwrite_copy(blk, base + 58, b, 2) ? -EIO : (int)(st & 1u);
}

/* the first clear bit from first_bit on, set; searched in the cached block itself (a 4 KB copy was kept for it before:
 * the 2 MB diet, DESIGN D18), the pointer used only before the write's own lookup */
static u8 zbuf[4096];                   /* zeros for a new block or inode (one buffer for both: D18) */

static int bitmap_alloc(u32 bm_blk, u32 nbits, u32 first_bit)
{
    const u8 *bm = bptr(bm_blk);
    if (!bm)
        return -1;
    if (nbits > 8 * bsize)
        nbits = 8 * bsize;
    for (u32 i = first_bit; i < nbits; i++)
        if (!(bm[i / 8] & (1u << (i % 8)))) {
            u8 v = (u8)(bm[i / 8] | (1u << (i % 8)));
            if (bchange(bm_blk, i / 8, &v, 1, D_BM))
                return -1;
            return (int)i;
        }
    return -2;                          /* full */
}

/* clear a bit: 0 done, 1 it was clear already (the disk is damaged: nothing is changed), -1 error */
static int bitmap_free(u32 bm_blk, u32 bit)
{
    u8 b;
    if (bit >= 8 * bsize || bread_copy(bm_blk, bit / 8, &b, 1))
        return -1;
    if (!(b & (1u << (bit % 8))))
        return 1;
    b &= (u8)~(1u << (bit % 8));
    return bchange(bm_blk, bit / 8, &b, 1, D_BM) ? -1 : 0;
}

/* a free block, marked used. ZERO: written as zeros before its number is (a block of block numbers, a directory's);
 * 0: the caller writes it whole (bwrite_how W_NEW) before its number goes anywhere (ext2_write, FS-06) */
static u32 alloc_block(u32 goal_group, int zero)
{
    for (u32 k = 0; k < ngroups; k++) {
        u32 g = (goal_group + k) % ngroups, bmb, nbits = blocks_per_group;
        if (gd_get(g, 0, 4, &bmb))
            return 0;
        if (g == ngroups - 1)
            nbits = total_blocks - first_data_block - g * blocks_per_group;
        int bit = bitmap_alloc(bmb, nbits, 0);
        if (bit == -1)
            return 0;
        if (bit < 0)
            continue;
        u32 blk = g * blocks_per_group + first_data_block + (u32)bit;
        if (!data_ok(blk)) {            /* FS-01: the bitmap offered one of the volume's own tables. Its bit stays set
                                         * (which is right), nothing is written to it, and this request ends */
            damaged("the block bitmap says a block of the volume's tables is free:", blk);
            return 0;
        }
        if (zero) {
            memset(zbuf, 0, bsize);
            if (bwrite_how(blk, 0, zbuf, bsize, W_DATA))
                return 0;
        }
        if (gd_add(g, 12, -1) || sb_add(12, -1))
            return 0;
        return blk;
    }
    return 0;
}

/* give a block back. Never trusts the number: outside the data area, or already free, it is reported and left alone */
static void free_block(u32 blk)
{
    if (!data_ok(blk)) {
        damaged("freeing a block number outside the data area:", blk);
        return;
    }
    u32 g = (blk - first_data_block) / blocks_per_group, bit = (blk - first_data_block) % blocks_per_group, bmb;
    if (gd_get(g, 0, 4, &bmb))
        return;
    int r = bitmap_free(bmb, bit);
    if (r == 1)
        damaged("freeing a block that is already free:", blk);
    if (r)
        return;
    gd_add(g, 12, 1);
    sb_add(12, 1);
}

static u32 alloc_inode(int is_dir)
{
    for (u32 g = 0; g < ngroups; g++) {
        u32 bmb;
        if (gd_get(g, 4, 4, &bmb))
            return 0;
        u32 skip = 0;                                   /* the reserved inodes 1 .. first_ino-1 */
        if (g * ninodes_per_group < first_ino - 1)
            skip = first_ino - 1 - g * ninodes_per_group;
        if (skip >= ninodes_per_group)
            continue;
        int bit = bitmap_alloc(bmb, ninodes_per_group, skip);
        if (bit == -1)
            return 0;
        if (bit < 0)
            continue;
        u32 ino = g * ninodes_per_group + (u32)bit + 1;
        const u8 *raw = iraw(ino);
        if (!raw || rd16(raw + 26)) {   /* FS-01: the bitmap offered an inode that still has names (its bit stays set) */
            damaged("the inode bitmap says an inode in use is free:", ino);
            return 0;
        }
        gd_add(g, 14, -1);
        if (is_dir)
            gd_add(g, 16, 1);
        sb_add(16, -1);
        return ino;
    }
    return 0;
}

static void free_inode(u32 ino, int is_dir)
{
    if (is_dir)
        nc_drop();                      /* its number may become another directory's */
    if (ino < first_ino || ino > ninodes) {
        damaged("freeing an inode number out of range:", ino);
        return;
    }
    u32 g = (ino - 1) / ninodes_per_group, bmb;
    if (gd_get(g, 4, 4, &bmb))
        return;
    int r = bitmap_free(bmb, (ino - 1) % ninodes_per_group);
    if (r == 1)
        damaged("freeing an inode that is already free:", ino);
    if (r)
        return;
    gd_add(g, 14, 1);
    if (is_dir)
        gd_add(g, 16, -1);
    sb_add(16, 1);
}

/* write the inode's fields back (other on-disk fields are kept) */
int ext2_iput(const struct inode *in)
{
    if (in->ino == 0 || in->ino > ninodes)
        return -EIO;
    u32 grp = (in->ino - 1) / ninodes_per_group, idx = (in->ino - 1) % ninodes_per_group;
    u32 itable;
    if (gd_get(grp, 8, 4, &itable))
        return -EIO;
    u32 pos = idx * inode_size, blk = itable + pos / bsize, off = pos % bsize;
    u8 raw[128];
    if (bread_copy(blk, off, raw, 128))
        return -EIO;
    wr16(raw + 0, in->mode);
    wr16(raw + 2, in->uid);
    wr32(raw + 4, in->size);
    wr32(raw + 8, in->mtime);           /* atime */
    wr32(raw + 12, in->mtime);          /* ctime */
    wr32(raw + 16, in->mtime);
    /* dtime of a deleted inode: e2fsck takes a dtime below the inode count for an orphan-list link, so a clock that
     * was never set (near 1970, a machine without a battery clock) must not write one (found by zpkg's FS-UAE test) */
    wr32(raw + 20, in->links ? 0 : in->mtime > ninodes ? in->mtime : ninodes + 1);
    wr16(raw + 24, in->gid);
    wr16(raw + 26, in->links);
    wr32(raw + 28, in->nblocks);
    wr32(raw + 32, S_ISDIR(in->mode) ? in->flags & ~(u32)EXT2_INDEX_FL : in->flags);  /* a changed directory is a plain list */
    for (int i = 0; i < 15; i++)
        wr32(raw + 40 + i * 4, in->block[i]);
    wr32(raw + 104, in->acl);
    if (S_ISREG(in->mode))
        wr32(raw + 108, in->size_high);
    return bwrite_copy(blk, off, raw, 128);
}

/* a directory whose entries were changed: its date is now (at most one inode write a second, and one that fails is not
 * the change's failure: the entry is there), and it is no longer indexed (the index blocks read as empty entries) */
static int dir_touch(struct inode *dir)
{
    u32 now = fs_now();
    int was = dir->flags & EXT2_INDEX_FL;
    if (!was && dir->mtime == now)
        return 0;
    dir->mtime = now;
    dir->flags &= ~(u32)EXT2_INDEX_FL;
    int r = ext2_iput(dir);
    return was ? r : 0;
}

/* block number for file block n, allocating it (and indirect blocks) if missing: 0 when there is no free block (or
 * the file's map is full), BADBLK when the map is damaged or cannot be read (FS-01: never a block of the tables).
 * FRESH 0: a new block is zeros on the disk and in the map when this returns. FRESH set (ext2_write, FS-06): a new
 * block is only marked used and *fresh is 1; the caller writes it, then bmap_set puts its number into the map (the
 * place is remembered here), or bmap_drop gives it back */
static u32 *new_direct, new_tblk, new_idx;
static u32 bmap_alloc(struct inode *in, u32 n, int *fresh)
{
    u32 per = bsize / 4, spb = bsize / 512;
    u32 goal = (in->ino - 1) / ninodes_per_group;
    if (!has_block_map(in))
        return 0;
    if (n < 12) {
        if (!in->block[n]) {
            u32 nb = alloc_block(goal, !fresh);
            if (nb && fresh) {
                *fresh = 1;
                new_direct = &in->block[n];
                return nb;
            }
            in->block[n] = nb;
            if (nb)
                in->nblocks += spb;
        }
        return ptr(in->block[n]);
    }
    n -= 12;
    u32 *top, idx1 = 0, idx2 = 0;
    int levels;
    if (n < per) {
        top = &in->block[12]; idx1 = n; levels = 1;
    } else if (n - per < per * per) {
        n -= per;
        top = &in->block[13]; idx1 = n / per; idx2 = n % per; levels = 2;
    } else {
        return 0;                       /* triple-indirect files are not supported */
    }
    if (!*top) {
        *top = alloc_block(goal, 1);
        if (!*top)
            return 0;
        in->nblocks += spb;
    }
    u32 tblk = ptr(*top);
    for (int lv = 0; lv < levels; lv++) {
        u32 idx = lv == 0 ? idx1 : idx2, ent;
        u8 b[4];
        if (bread_copy(tblk, idx * 4, b, 4))
            return BADBLK;
        ent = ptr(rd32(b));
        int last = (lv == levels - 1);
        if (!ent) {
            ent = alloc_block(goal, !(last && fresh));
            if (!ent)
                return 0;
            if (last && fresh) {
                *fresh = 1;
                new_direct = 0; new_tblk = tblk; new_idx = idx;
                return ent;
            }
            in->nblocks += spb;
            wr32(b, ent);
            if (bchange(tblk, idx * 4, b, 4, D_IND))
                return BADBLK;
        }
        if (last)
            return ent;
        tblk = ent;
    }
    return 0;
}
/* the block bmap_alloc called fresh is written: its number into the file's map */
static int bmap_set(struct inode *in, u32 blk)
{
    in->nblocks += bsize / 512;
    if (new_direct) {
        *new_direct = blk;
        return 0;
    }
    u8 b[4];
    wr32(b, blk);
    return bchange(new_tblk, new_idx * 4, b, 4, D_IND);
}

int ext2_write(struct inode *in, u32 off, const void *src, u32 n)
{
    const u8 *s = src;
    u32 done = 0;
    int err = -ENOSPC;
    if (ext2_readonly)
        return EROFS_;
    if (in->size_high)
        return -27;                     /* EFBIG: a file over 4 GB (large_file) is only read */
    while (done < n) {
        u32 pos = off + done, chunk = bsize - pos % bsize;
        if (chunk > n - done)
            chunk = n - done;
        int fresh = 0;
        u32 blk = bmap_alloc(in, pos / bsize, &fresh);
        if (!blk)
            break;                      /* disk full or file too large */
        if (bwrite_how(blk, pos % bsize, s + done, chunk, fresh ? W_NEW : W_DATA) || (fresh && bmap_set(in, blk))) {
            err = EIO_;                 /* the disk, or a damaged block map (BADBLK) */
            if (fresh)
                free_block(blk);        /* not in the map: given back (at worst a leak) */
            break;
        }
        done += chunk;
    }
    if (off + done > in->size)
        in->size = off + done;
    in->mtime = fs_now();
    if (ext2_iput(in))
        return -EIO;
    return done || !n ? (int)done : err;        /* nothing written: no free block (or the file's map is full) */
}

/* free a block tree; *budget limits the blocks a (damaged) inode can make us visit */
static void free_tree(u32 blk, int level, u32 *budget)
{
    if (!blk || !*budget)
        return;
    if (ptr(blk) != blk)                /* (said there) never read one of the tables as a block of block numbers */
        return;
    (*budget)--;
    if (level > 0) {
        u32 per = bsize / 4;
        for (u32 i = 0; i < per && *budget; i++) {
            u8 b[4];
            if (bread_copy(blk, i * 4, b, 4))
                break;
            u32 e = rd32(b);
            if (e)
                free_tree(e, level - 1, budget);
        }
    }
    free_block(blk);
}

/* The blocks of an inode are given back in two steps, in the order a power cut can survive (audit 2026-10-26 F5):
 * first the inode is written without them (forget_data and release_acl, then ext2_iput), then the blocks
 * are freed in the bitmaps from a copy of the old map (free_data, drop_acl). A cut in between leaves blocks marked in
 * use that no inode holds (a leak fsck gives back), never a block marked free that an inode still points at (the next
 * file would get it too). */

/* free the data blocks of a regular file, directory or slow symbolic link (never block[] of a fast symlink or a
 * device: that is text / device numbers), as OLD (a copy of the inode before forget_data) holds them */
static void free_data(const struct inode *old)
{
    if (has_block_map(old)) {
        u32 budget = old->nblocks / (bsize / 512) + 1;  /* no more blocks than the inode says it has */
        for (int i = 0; i < 12; i++)
            free_tree(old->block[i], 0, &budget);
        free_tree(old->block[12], 1, &budget);
        free_tree(old->block[13], 2, &budget);
        free_tree(old->block[14], 3, &budget);
    }
}

/* the inode without its data blocks (in memory; the caller writes it). The extended-attribute block, if any, stays:
 * see release_acl */
static void forget_data(struct inode *in)
{
    if (has_block_map(in)) {
        for (int i = 0; i < 15; i++)
            in->block[i] = 0;
        in->nblocks = in->acl ? bsize / 512 : 0;
        in->size = 0;
        in->size_high = 0;
    }
}

/* the inode without its extended-attribute block (in memory); the block itself goes in drop_acl */
static u32 release_acl(struct inode *in)
{
    u32 b = in->acl;
    if (!b)
        return 0;
    in->acl = 0;
    in->nblocks = in->nblocks >= bsize / 512 ? in->nblocks - bsize / 512 : 0;
    return b;
}

/* one reference less on an extended-attribute block, freed with the last one */
static void drop_acl(u32 b)
{
    if (!b)
        return;
    u8 h[8];
    if (!data_ok(b) || bread_copy(b, 0, h, 8) || rd32(h) != XATTR_MAGIC) {
        damaged("extended attribute block", b);
        return;
    }
    u32 refs = rd32(h + 4);
    if (refs > 1) {
        wr32(h + 4, refs - 1);
        bwrite_copy(b, 4, h + 4, 4);
    } else {
        free_block(b);
    }
}

int ext2_truncate(struct inode *in)
{
    if (ext2_readonly)
        return EROFS_;
    if (!S_ISREG(in->mode))
        return -EISDIR;
    struct inode old = *in;
    forget_data(in);
    in->mtime = fs_now();
    int r = ext2_iput(in);
    if (r)
        return r;                       /* the inode still holds its blocks: none is freed */
    free_data(&old);
    return 0;
}

/* an inode with no names left: give its blocks and number back (the inode is written empty first, see above; its
 * number is freed last, so a cut leaves at worst a leaked inode and leaked blocks) */
static void release(struct inode *in)
{
    int is_dir = S_ISDIR(in->mode);
    struct inode old = *in;
    forget_data(in);
    u32 acl = release_acl(in);
    in->links = 0;
    in->mtime = fs_now();
    if (ext2_iput(in))
        return;                         /* not written: everything stays allocated (a leak, never a block in two files) */
    free_data(&old);
    drop_acl(acl);
    free_inode(in->ino, is_dir);
}

/* the last close of an inode whose last name went while it was open: delete it now. Only an inode with no links */
int ext2_release(u32 ino)
{
    struct inode in;
    if (ext2_readonly)
        return EROFS_;
    if (ext2_iget(ino, &in) || in.links != 0 || in.mode == 0)
        return -EINVAL;
    release(&in);
    return 0;
}

/* the last name of an inode went: delete it now, or (open) at the last close */
static void unlinked(struct inode *in)
{
    if (ext2_busy && ext2_busy(in->ino)) {
        in->links = 0;
        in->mtime = fs_now();
        ext2_iput(in);                  /* kept, with its blocks, until ext2_release */
        return;
    }
    release(in);
}

/* ---- directories ---- */

static u8 dbuf[4096];

static u8 file_type(u32 mode)            /* the directory entry's file type byte (filetype feature) */
{
    if (!(f_incompat & INCOMPAT_FILETYPE))
        return 0;                       /* revision 0: that byte is the high byte of the name length */
    switch (mode & S_IFMT) {
    case S_IFREG: return 1;
    case S_IFDIR: return 2;
    case 0020000: return 3;
    case 0060000: return 4;
    case 0010000: return 5;
    case 0140000: return 6;
    case S_IFLNK: return 7;
    }
    return 0;
}

static int dir_add(struct inode *dir, const char *name, u32 len, u32 ino, u32 mode)
{
    u32 need = 8 + ((len + 3) & ~3u);
    u32 nblk = dir->size / bsize;
    if (len == 0)
        return -EINVAL;
    if (len > 255)
        return -ENAMETOOLONG;
    nc_forget(dir->ino, name, len);
    for (u32 i = 0; i < nblk; i++) {
        u32 blk = ext2_bmap(dir, i);
        if (!blk || bread_copy(blk, 0, dbuf, bsize))
            return damaged("directory block missing in inode", dir->ino);
        for (u32 o = 0; o + 8 <= bsize;) {
            if (dirent_bad(dbuf + o, bsize - o))
                return damaged("directory entry in inode", dir->ino);
            u32 eino = rd32(dbuf + o), rl = rd16(dbuf + o + 4);
            u32 elen = eino ? 8 + (((u32)dbuf[o + 6] + 3) & ~3u) : 0;
            if (rl >= elen && rl - elen >= need) {
                u32 at = o + elen;
                if (elen) {                     /* split the live entry */
                    wr16(dbuf + o + 4, (u16)elen);
                    wr16(dbuf + at + 4, (u16)(rl - elen));
                } else {
                    wr16(dbuf + at + 4, (u16)rl);
                }
                wr32(dbuf + at, ino);
                dbuf[at + 6] = (u8)len;
                dbuf[at + 7] = file_type(mode);
                memcpy(dbuf + at + 8, name, len);
                if (bwrite_copy(blk, 0, dbuf, bsize))
                    return -EIO;
                return dir_touch(dir);
            }
            o += rl;
        }
    }
    u32 blk = bmap_alloc(dir, nblk, 0);         /* no room: a new directory block */
    if (!blk)
        return -ENOSPC;
    memset(dbuf, 0, bsize);
    wr32(dbuf, ino);
    wr16(dbuf + 4, (u16)bsize);
    dbuf[6] = (u8)len;
    dbuf[7] = file_type(mode);
    memcpy(dbuf + 8, name, len);
    if (bwrite_copy(blk, 0, dbuf, bsize))
        return -EIO;
    dir->size += bsize;
    dir->mtime = fs_now();
    dir->flags &= ~(u32)EXT2_INDEX_FL;
    return ext2_iput(dir);
}

/* public: add an entry to a directory (used by fsck to attach orphans) */
int ext2_link(struct inode *dir, const char *name, u32 ino)
{
    struct inode in;
    int r = ext2_iget(ino, &in);
    if (r)
        return r;
    return dir_add(dir, name, strlen_(name), ino, in.mode);
}

/* remove the entry NAME (newino 0), or point it at newino with mode's file-type byte instead: one block write either
 * way. *ino_out gets the inode number it had */
static int dir_change(struct inode *dir, const char *name, u32 len, u32 *ino_out, u32 newino, u32 mode)
{
    u32 nblk = dir->size / bsize;
    nc_forget(dir->ino, name, len);
    for (u32 i = 0; i < nblk; i++) {
        u32 blk = ext2_bmap(dir, i);
        if (!blk || bread_copy(blk, 0, dbuf, bsize))
            return damaged("directory block missing in inode", dir->ino);
        u32 prev = 0xFFFFFFFF;
        for (u32 o = 0; o + 8 <= bsize;) {
            if (dirent_bad(dbuf + o, bsize - o))
                return damaged("directory entry in inode", dir->ino);
            u32 eino = rd32(dbuf + o), rl = rd16(dbuf + o + 4);
            if (eino && ent_is(dbuf + o, name, len)) {
                *ino_out = eino;
                if (newino) {
                    wr32(dbuf + o, newino);
                    dbuf[o + 7] = file_type(mode);
                } else if (prev != 0xFFFFFFFF)
                    wr16(dbuf + prev + 4, (u16)(rd16(dbuf + prev + 4) + rl));
                else
                    wr32(dbuf + o, 0);
                if (bwrite_copy(blk, 0, dbuf, bsize))
                    return -EIO;
                return dir_touch(dir);
            }
            prev = o;
            o += rl;
        }
    }
    return -ENOENT;
}

static int dir_remove(struct inode *dir, const char *name, u32 len, u32 *ino_out)
{
    return dir_change(dir, name, len, ino_out, 0, 0);
}

static int dir_is_empty(const struct inode *dir)
{
    u32 cookie = 0;
    struct udirent e;
    int r;
    while ((r = ext2_readdir(dir, &cookie, &e)) > 0)
        if (strcmp_(e.name, ".") && strcmp_(e.name, ".."))
            return 0;
    return r == 0;                      /* a damaged directory is not "empty" */
}

/* split a path into parent directory and last component */
int ext2_namei_parent(const char *path, u32 cwd, struct inode *dir, char *name)
{
    char p[FS_PATHMAX];                 /* the one path limit (fsproto.h): longer is refused, never cut */
    u32 n = 0;
    while (path[n]) {
        if (n == sizeof p - 1)
            return -ENAMETOOLONG;
        p[n] = path[n];
        n++;
    }
    p[n] = 0;
    while (n > 1 && p[n - 1] == '/')
        p[--n] = 0;
    u32 slash = n;
    while (slash > 0 && p[slash - 1] != '/')
        slash--;
    u32 len = n - slash;
    if (len > 63)
        return -ENAMETOOLONG;
    if (len == 0 || (len == 1 && p[slash] == '.') ||
        (len == 2 && p[slash] == '.' && p[slash + 1] == '.'))
        return -EINVAL;                 /* "", "." or ".." as the last part: not something to create or remove */
    memcpy(name, p + slash, len);
    name[len] = 0;
    int r;
    if (slash == 0) {
        if ((r = ext2_iget(cwd, dir)))
            return r;
    } else {
        p[slash] = 0;
        if (slash > 1 && p[slash - 1] == '/')
            p[slash - 1] = 0;
        if ((r = ext2_namei(p[0] ? p : "/", cwd, dir, 0))) {
            if (r == -FS_LINKED)
                ext2_lk_path = path;    /* p is a copy of PATH's start: the same offsets in the original */
            return r;
        }
    }
    return S_ISDIR(dir->mode) ? 0 : -ENOTDIR;
}

/* a new inode: the whole on-disk inode is cleared first (a reused inode keeps nothing of its old life:
 * flags, extended-attribute block, size_high), then the fields are filled in */
static int new_inode(struct inode *out, u32 mode, int is_dir)
{
    if (ext2_readonly)
        return EROFS_;
    u32 ino = alloc_inode(is_dir);
    if (!ino)
        return -ENOSPC;                 /* no free inode */
    u32 grp = (ino - 1) / ninodes_per_group, idx = (ino - 1) % ninodes_per_group, itable;
    if (gd_get(grp, 8, 4, &itable)) {
        free_inode(ino, is_dir);
        return -EIO;
    }
    u32 pos = idx * inode_size;
    memset(zbuf, 0, inode_size);
    if (inode_size > 128)
        wr16(zbuf + 128, (u16)extra_isize);     /* i_extra_isize as the superblock wants it */
    if (bchange(itable + pos / bsize, pos % bsize, zbuf, inode_size, D_BM)) {  /* (FS-06: with the inode's first write) */
        free_inode(ino, is_dir);
        return -EIO;
    }
    memset(out, 0, sizeof *out);
    out->ino = ino;
    out->mode = (u16)mode;
    out->links = is_dir ? 2 : 1;
    out->mtime = fs_now();
    out->uid = (u16)ext2_uid;                   /* the creator owns it (0 outside the server) */
    out->gid = (u16)ext2_gid;
    return 0;
}

/* a new entry in a set-group-id directory gets the directory's group, a new directory also the bit (fsperm.h rule 7) */
static void inherit_group(struct inode *in, const struct inode *dir)
{
    in->gid = (u16)fsp_new_gid(ext2_gid, dir->mode, dir->gid);
    if (S_ISDIR(in->mode))
        in->mode = (u16)(in->mode | fsp_new_dir_bits(dir->mode));
}

/* create an empty regular file in dir */
int ext2_create(struct inode *dir, const char *name, struct inode *out)
{
    int r = new_inode(out, S_IFREG | fsp_new_file_mode(ext2_umask), 0);
    if (r)
        return r;
    inherit_group(out, dir);
    if ((r = ext2_iput(out)) || (r = dir_add(dir, name, strlen_(name), out->ino, out->mode))) {
        out->links = 0;
        ext2_iput(out);
        free_inode(out->ino, 0);
        return r < 0 ? r : -EIO;
    }
    return 0;
}

int ext2_mkdir(struct inode *dir, const char *name)
{
    struct inode d;
    u32 len = strlen_(name);
    u32 tmp;
    if (ext2_lookup(dir, name, len, &tmp) == 0)
        return -EEXIST;
    if (dir->links >= 65000)
        return -EMLINK;
    /* the parent's count first (the new ".." counts there), before the new directory's ".." exists, then the entry: a
     * cut anywhere leaves the parent's count one too high and perhaps an unnamed directory (leaks fsck finds), never
     * a ".." the parent does not count, which a later rmdir of the parent would leave naming a free inode (F5; found
     * by D22's live transactions, whose rollback removes the directories they made) */
    dir->links++;
    dir->mtime = fs_now();
    int r = ext2_iput(dir);
    if (r)
        return r;
    if ((r = new_inode(&d, S_IFDIR | fsp_new_dir_mode(ext2_umask), 1)))
        goto undo;
    inherit_group(&d, dir);
    u32 blk = bmap_alloc(&d, 0, 0);
    if (!blk) {
        d.links = 0;
        ext2_iput(&d);
        free_inode(d.ino, 1);
        r = -ENOSPC;
        goto undo;
    }
    d.size = bsize;
    memset(dbuf, 0, bsize);
    wr32(dbuf, d.ino);
    wr16(dbuf + 4, 12);
    dbuf[6] = 1;
    dbuf[7] = file_type(S_IFDIR);
    dbuf[8] = '.';
    wr32(dbuf + 12, dir->ino);
    wr16(dbuf + 16, (u16)(bsize - 12));
    dbuf[18] = 2;
    dbuf[19] = file_type(S_IFDIR);
    dbuf[20] = '.';
    dbuf[21] = '.';
    if (bwrite_copy(blk, 0, dbuf, bsize) || ext2_iput(&d)) {
        release(&d);
        r = -EIO;
        goto undo;
    }
    if ((r = dir_add(dir, name, len, d.ino, d.mode))) {
        release(&d);                            /* the new directory has no name: its block and number go back, */
        goto undo;                              /* then the parent's count (never a ".." it does not count) */
    }
    return 0;
undo:
    if (ext2_iget(dir->ino, dir) == 0) {        /* no new directory: the parent's count back */
        dir->links--;
        ext2_iput(dir);
    }
    return r;
}

int ext2_unlink(struct inode *dir, const char *name)
{
    u32 len = strlen_(name), ino;
    if (ext2_readonly)
        return EROFS_;
    int r;
    if ((r = ext2_lookup(dir, name, len, &ino)))
        return r;
    struct inode in;
    if ((r = ext2_iget(ino, &in)))
        return r;
    if (S_ISDIR(in.mode))
        return -EISDIR;
    if ((r = dir_remove(dir, name, len, &ino)))
        return r;
    if (in.links > 1) {
        in.links--;
        return ext2_iput(&in);
    }
    unlinked(&in);
    return 0;
}

int ext2_rmdir(struct inode *dir, const char *name)
{
    u32 len = strlen_(name), ino;
    if (ext2_readonly)
        return EROFS_;
    int r;
    if ((r = ext2_lookup(dir, name, len, &ino)))
        return r;
    struct inode in;
    if ((r = ext2_iget(ino, &in)))
        return r;
    if (!S_ISDIR(in.mode))
        return -ENOTDIR;
    if (ino == 2)
        return -EBUSY;                  /* the root */
    if (!dir_is_empty(&in))
        return -ENOTEMPTY;
    if (in.links > 2)                   /* an unnamed subdirectory (a power cut in its mkdir or rmdir) still has its ".."
                                         * here: removing this one would leave that ".." naming a free inode (F5) */
        return -ENOTEMPTY;
    if ((r = dir_remove(dir, name, len, &ino)))
        return r;
    if ((r = ext2_iget(dir->ino, dir)))       /* dir_remove may have rewritten it (its date, the index flag) */
        return r;
    unlinked(&in);
    if (dir->links > 2)
        dir->links--;
    dir->mtime = fs_now();
    return ext2_iput(dir);
}

int ext2_chmod(u32 ino, u32 mode)
{
    struct inode in;
    int r = ext2_iget(ino, &in);
    if (r)
        return r;
    in.mode = (u16)((in.mode & S_IFMT) | (mode & 07777));
    return ext2_iput(&in);
}

int ext2_chown(u32 ino, u32 uid, u32 gid)
{
    struct inode in;
    int r = ext2_iget(ino, &in);
    if (r)
        return r;
    if (uid != 0xFFFFFFFFu) in.uid = (u16)uid;
    if (gid != 0xFFFFFFFFu) in.gid = (u16)gid;
    in.mode &= (u16)~06000;                     /* changing the owner clears set-user-id / set-group-id */
    return ext2_iput(&in);
}

int ext2_utimes(u32 ino, u32 t)
{
    struct inode in;
    int r = ext2_iget(ino, &in);
    if (r)
        return r;
    in.mtime = t;
    return ext2_iput(&in);
}

/* a hard link: another name for an existing (non-directory) inode */
int ext2_hardlink(struct inode *dir, const char *name, u32 ino)
{
    struct inode in;
    u32 tmp;
    if (ext2_lookup(dir, name, strlen_(name), &tmp) == 0)
        return -EEXIST;
    int r = ext2_iget(ino, &in);
    if (r)
        return r;
    if (S_ISDIR(in.mode))
        return -EPERM;                  /* no hard links to directories */
    if (in.links == 0)
        return -ENOENT;
    if (in.links >= 65000)
        return -EMLINK;
    in.links++;
    if (ext2_iput(&in))
        return -EIO;
    if ((r = dir_add(dir, name, strlen_(name), ino, in.mode))) {
        in.links--;
        ext2_iput(&in);
        return r;
    }
    return 0;
}

int ext2_symlink(struct inode *dir, const char *name, const char *target)
{
    struct inode in;
    u32 tmp, len = strlen_(target);
    if (ext2_lookup(dir, name, strlen_(name), &tmp) == 0)
        return -EEXIST;
    if (len == 0)
        return -ENOENT;                 /* as Linux: an empty target */
    if (len > bsize - 1)
        return -ENAMETOOLONG;
    int r = new_inode(&in, S_IFLNK | 0777, 0);
    if (r)
        return r;
    inherit_group(&in, dir);
    in.size = len;
    if (len < 60) {                                    /* fast symlink: the text lives in the inode */
        for (u32 i = 0; i < len; i++)
            in.block[i / 4] |= (u32)(u8)target[i] << (8 * (i % 4));
    } else {
        u32 blk = bmap_alloc(&in, 0, 0);
        if (!blk || bwrite_copy(blk, 0, target, len)) {
            release(&in);
            return blk ? -EIO : -ENOSPC;
        }
    }
    if ((r = ext2_iput(&in)) || (r = dir_add(dir, name, strlen_(name), in.ino, in.mode))) {
        release(&in);
        return r < 0 ? r : -EIO;
    }
    return 0;
}

/* Crash-safe in the Linux order, every step one write-through block write, so a power cut between any two leaves at
 * worst a link count one too high or an old target with no name (a leaked inode e2fsck reattaches), never a missing
 * name or two names on a count of 1: raise the moving inode's count; point the existing target entry at it in place
 * (inode number and file-type byte) or add the new entry; remove the old entry; lower the count; then drop the old
 * target's inode. Files move anywhere in the filesystem; directories only inside one parent, so no ".." and no parent
 * count changes */
int ext2_rename(struct inode *od, const char *on, struct inode *nd, const char *nn)
{
    u32 ol = strlen_(on), nl = strlen_(nn), ino, old = 0, tmp;
    if (ext2_readonly)
        return EROFS_;
    int r;
    if ((r = ext2_lookup(od, on, ol, &ino)))
        return r;
    struct inode in, tg;
    if ((r = ext2_iget(ino, &in)))
        return r;
    if (S_ISDIR(in.mode) && od->ino != nd->ino)
        return -EXDEV;                  /* moving directories between parents: not supported here; mv copies it */
    if (ext2_lookup(nd, nn, nl, &old) == 0) {
        if (old == ino)
            return 0;
        if ((r = ext2_iget(old, &tg)))
            return r;
        if (S_ISDIR(tg.mode))
            return -EISDIR;             /* a directory is never replaced */
    } else
        old = 0;
    if (in.links >= 65000)
        return -EMLINK;
    in.links++;
    if ((r = ext2_iput(&in)))
        return r;
    r = old ? dir_change(nd, nn, nl, &tmp, ino, in.mode) : dir_add(nd, nn, nl, ino, in.mode);
    if (r) {
        in.links--;
        ext2_iput(&in);
        return r;
    }
    if ((r = ext2_iget(od->ino, od)) || (r = dir_remove(od, on, ol, &tmp)))
        return r;
    in.links--;
    if ((r = ext2_iput(&in)) || !old)
        return r;
    if ((r = ext2_iget(old, &tg)))
        return r;
    if (tg.links > 1) {
        tg.links--;
        return ext2_iput(&tg);
    }
    unlinked(&tg);
    return 0;
}

/* usage numbers from the superblock (kept current by the allocator) */
int ext2_statfs(u32 *bs, u32 *blocks, u32 *bfree, u32 *files, u32 *ffree)
{
    u8 sbk[24];
    u32 blk = bsize == 1024 ? 1 : 0, base = bsize == 1024 ? 0 : 1024;
    if (bread_copy(blk, base, sbk, 24))
        return -EIO;
    *bs = bsize;
    *blocks = rd32(sbk + 4);
    *bfree = rd32(sbk + 12);
    *files = rd32(sbk + 0);
    *ffree = rd32(sbk + 16);
    return 0;
}
