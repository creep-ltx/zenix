/* SPDX-License-Identifier: GPL-2.0-only */
/* The disk server's messages (kernel/diskproto.h) answered from an image file, for host builds of the Zenix
 * filesystem code. One device: the whole image (or the part given by HOSTDISK_START/HOSTDISK_SECTORS, in sectors).
 * The image comes from the environment variable HOSTDISK or from hostdisk_use(). Counts every write so a test can
 * check that a read-only mount wrote nothing. HOSTDISK_CUT=N: a power cut after N sectors written (exit 99);
 * HOSTDISK_REORDER=SEED (DESIGN D67): a disk that keeps its writes in a cache until DISK_FLUSH (reads see them); at a power
 * cut a random part of what was not flushed lands (each sector by the seed's dice), so a missing or misplaced flush shows;
 * at a normal end everything lands. HOSTDISK_NOFLUSH: the disk says it cannot flush (no DISKCAP_FLUSH).
 * HOSTDISK_RDONLY: the image is opened read-only, for an image that must not change. HOSTDISK_COUNT: the sectors written (and, on a second line, read) are said at the end. HOSTDISK_NOFAST: sys_meminfo
 * says there is no fast RAM (fsd's small block cache, DESIGN D18). */
#include "zhost.h"
#include "../../kernel/diskproto.h"
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

static int fd = -1;
static int be;                                  /* HOSTDISK_BE: swap every long, so code written for the 68k's big-endian longs reads
                                                 * an RDB right (fdisk's host test) */
static unsigned long long start_sec;
static u32 nsec;
unsigned long hostdisk_writes;                  /* sectors written so far */
unsigned long hostdisk_limit = ~0ul;            /* fail writes after this many sectors (a disk that dies) */
int hostdisk_die;                               /* ... or, set, end the program there (exit 99: a power cut) */

int hostdisk_use(const char *path, u32 start, u32 sectors)
{
    if (fd >= 0) close(fd);
    fd = open(path, getenv("HOSTDISK_RDONLY") ? O_RDONLY : O_RDWR);
    if (fd < 0) return -1;
    struct stat st;
    fstat(fd, &st);
    start_sec = start;
    be = getenv("HOSTDISK_BE") != 0;
    nsec = sectors ? sectors : (u32)(st.st_size / 512 - start);
    return 0;
}

unsigned long hostdisk_attempts;               /* DISK_WRITEs a read-only device (HOSTDISK_CAPRO) refused */
unsigned long hostdisk_reads;                   /* sectors read so far */
unsigned long hostdisk_calls;                   /* DISK_READ requests so far (D47: a contiguous read is one request) */
static void say_writes(void) { fprintf(stderr, "hostdisk-writes %lu\nhostdisk-reads %lu\nhostdisk-write-attempts %lu\n", hostdisk_writes, hostdisk_reads, hostdisk_attempts); }
static void lazy_open(void)
{
    if (fd >= 0) return;
    const char *p = getenv("HOSTDISK");
    const char *s = getenv("HOSTDISK_START"), *n = getenv("HOSTDISK_SECTORS");
    if (!p || hostdisk_use(p, s ? (u32)atoi(s) : 0, n ? (u32)atoi(n) : 0)) {
        fprintf(stderr, "hostdisk: set HOSTDISK to an image file\n");
        exit(9);
    }
    const char *c = getenv("HOSTDISK_CUT");             /* a power cut after this many sectors written (exit 99) */
    if (c && *c) { hostdisk_limit = (unsigned long)atol(c); hostdisk_die = 1; }
    if (getenv("HOSTDISK_COUNT")) atexit(say_writes);   /* "hostdisk-writes N", "hostdisk-reads N" on stderr at the end */
}

/* HOSTDISK_REORDER: the sectors written since the last flush, oldest first */
static int reorder = -1;
static unsigned long long rseed;
static struct held { u32 lba; unsigned char d[512]; } *held;
static u32 nheld, capheld;
static unsigned rnd(void) { rseed = rseed * 6364136223846793005ull + 1442695040888963407ull; return (unsigned)(rseed >> 33); }
static void land(int all)
{
    for (u32 i = 0; i < nheld; i++)
        if (all || (rnd() & 1)) { if (pwrite(fd, held[i].d, 512, (off_t)(start_sec + held[i].lba) * 512) != 512) _exit(98); }
    nheld = 0;
}
static void land_all(void) { land(1); }
static void hold(u32 lba, const unsigned char *d)
{
    for (u32 i = 0; i < nheld; i++) if (held[i].lba == lba) { memmove(&held[i], &held[i + 1], (nheld - i - 1) * sizeof *held); nheld--; break; }
    if (nheld == capheld) { capheld = capheld ? capheld * 2 : 256; held = realloc(held, capheld * sizeof *held); if (!held) _exit(97); }
    held[nheld].lba = lba; memcpy(held[nheld].d, d, 512); nheld++;
}
static void overlay(u32 lba, u32 n, unsigned char *buf)
{
    for (u32 i = 0; i < nheld; i++)
        if (held[i].lba >= lba && held[i].lba - lba < n) memcpy(buf + (held[i].lba - lba) * 512, held[i].d, 512);
}

int sys_call(int port, struct umsg *m)
{
    (void)port;
    lazy_open();
    if (reorder < 0) {
        const char *ro = getenv("HOSTDISK_REORDER");
        reorder = ro && *ro;
        if (reorder) { rseed = strtoull(ro, 0, 10) * 2654435761u + 1; atexit(land_all); }
    }
    switch (m->type) {
    case DISK_OPEN: return 0;
    case DISK_FLUSH: if (reorder) land(1); return 0;
    case DISK_UNMOUNT: case DISK_RESCAN: return 0;
    case DISK_INFO: case DISK_LIST: case DISK_INFOSZ: case DISK_LISTSZ: {   /* at most the caller's size, as diskd */
        if ((m->type == DISK_LIST || m->type == DISK_LISTSZ) && m->a[0] != 0) return -1;
        u32 n = m->type == DISK_INFOSZ || m->type == DISK_LISTSZ ? m->a[2] : DISKINFO_FIRST;
        if (n < DISKINFO_FIRST) return -1;
        struct diskinfo d;
        memset(&d, 0, sizeof d);
        strcpy(d.name, "ide0");
        d.sectors = nsec;
        d.maxsect = 256;
        d.caps = getenv("HOSTDISK_NOFLUSH") ? 0 : DISKCAP_FLUSH;  /* (D67) a disk whose flush works, unless told */
        if (getenv("HOSTDISK_CAPRO")) d.caps = DISKCAP_RO;     /* a read-only device (D46): DISK_WRITE answers -EROFS */
        memcpy((void *)m->a[1], &d, n < sizeof d ? n : sizeof d);
        return 0;
    }
    case DISK_READ: case DISK_WRITE: {
        u32 lba = m->a[1], n = m->a[2];
        if (n == 0 || lba + n < lba || lba + n > nsec) return -1;
        off_t off = (off_t)(start_sec + lba) * 512;
        u32 *w = (u32 *)m->a[3];
        if (m->type == DISK_READ) {
            hostdisk_reads += n;
            hostdisk_calls++;
            if (pread(fd, (void *)m->a[3], (size_t)n * 512, off) != (ssize_t)n * 512) return -1;
            if (reorder) overlay(lba, n, (unsigned char *)m->a[3]);
            if (be) for (u32 i = 0; i < n * 128; i++) w[i] = __builtin_bswap32(w[i]);
            return 0;
        }
        if (hostdisk_writes + n > hostdisk_limit) {
            if (hostdisk_die && reorder) {      /* a part of the unflushed writes lands, and a part of this request (torn) */
                for (u32 i = 0; i < n; i++) if (rnd() & 1) hold(lba + i, (const unsigned char *)m->a[3] + 512 * i);
                land(0);
                _exit(99);
            }
            if (hostdisk_die) _exit(99);        /* a whole request is written or none of it */
            return -1;
        }
        if (getenv("HOSTDISK_CAPRO")) { hostdisk_attempts++; return -30; }
        hostdisk_writes += n;
        if (reorder) { for (u32 i = 0; i < n; i++) hold(lba + i, (const unsigned char *)m->a[3] + 512 * i); return 0; }
        if (be) for (u32 i = 0; i < n * 128; i++) w[i] = __builtin_bswap32(w[i]);
        int r = pwrite(fd, (const void *)m->a[3], (size_t)n * 512, off) == (ssize_t)n * 512 ? 0 : -1;
        if (be) for (u32 i = 0; i < n * 128; i++) w[i] = __builtin_bswap32(w[i]);
        return r;
    }
    }
    return -1;
}

int sys_port_find(const char *name) { (void)name; return 1; }
int sys_port_create(const char *name) { (void)name; return 2; }
struct umsg *sys_recv(int port, int wait) { (void)port; (void)wait; return (struct umsg *)-1; }
struct umsg *sys_replyrecv(struct umsg *m, int r, int port) { (void)m; (void)r; (void)port; return (struct umsg *)-1; }
int sys_reply(struct umsg *m, int r) { (void)m; (void)r; return 0; }
void sys_sleep(u32 t) { (void)t; }
static u32 host_ticks;
u32 sys_ticks(void) { return host_ticks += 1; }
int sys_meminfo(u32 out[4])
{
    out[0] = 1u << 20; out[1] = getenv("HOSTDISK_NOFAST") ? 0 : 4u << 20; out[2] = out[3] = 0;
    return 0;
}
long sys_time(void) { return 1761190000; }
void *xmalloc(u32 n) { void *p = malloc(n); if (!p) { fprintf(stderr, "out of memory\n"); exit(1); } return p; }
