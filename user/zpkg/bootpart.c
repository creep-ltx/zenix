/* SPDX-License-Identifier: GPL-2.0-only */
/* DESIGN D22 4.5: see bootpart.h */
#include "../libz.h"
#include "../ztz.h"
#include "../rdb.h"
#include "../../kernel/diskproto.h"
#include "builddate.h"
#include "bootpart.h"

static int dport = -1;
static int dmsg(u32 type, u32 a0, u32 a1, u32 a2, u32 a3)
{
    struct umsg m;
    m.type = type; m.a[0] = a0; m.a[1] = a1; m.a[2] = a2; m.a[3] = a3;
    int r = sys_call(dport, &m);
    return r == -ECONNRESET ? sys_call(dport, &m) : r;     /* a restarted diskd kept every handle (diskcall.h) */
}
static int dk_read(void *u, zp_u32 b, unsigned char *buf) { return dmsg(DISK_READ, (u32)((struct zp_dpart *)u)->h, b, 1, (u32)buf) < 0 ? -EIO : 0; }
static int dk_write(void *u, zp_u32 b, unsigned char *buf) { return dmsg(DISK_WRITE, (u32)((struct zp_dpart *)u)->h, b, 1, (u32)buf) < 0 ? -EIO : 0; }
static int dk_flush(void *u) { return dmsg(DISK_FLUSH, (u32)((struct zp_dpart *)u)->h, 0, 0, 0) < 0 ? -EIO : 0; }
static int rdb_h;
static u32 rdb_base;
static int rdb_rd(unsigned lba, void *buf) { return dmsg(DISK_READ, (u32)rdb_h, rdb_base + lba, 1, (u32)buf) < 0 ? -1 : 0; }

#define DT_RDB_IN_MBR 0x52444200u       /* diskd: MBR type 0x76, an Amiga RDB inside (Emu68's convention) */
#define NDISK 20

static int find(struct zp_bootpart *bp, struct diskinfo *di, struct rdb *r, char *why, zp_u32 whysz)
{
    struct zp_bootpart c;
    int n = 0, found = 0, hd = -1;
    dport = sys_port_find("disk");
    if (dport < 0) return -ENODEV;
    while (n < NDISK && dmsg(DISK_LISTSZ, (u32)n, (u32)&di[n], sizeof di[n], 0) >= 0) n++;
    for (int i = 0; i < n; i++) if (!strcmp(di[i].name, "ide0")) hd = dmsg(DISK_OPEN, (u32)di[i].name, 0, 0, 0);
    for (int i = 0; hd >= 0 && i < n; i++) {
        if (strcmp(di[i].name, "ide0") && di[i].dostype != DT_RDB_IN_MBR) continue;
        rdb_h = hd; rdb_base = strcmp(di[i].name, "ide0") ? di[i].start : 0;
        if (rdb_read(rdb_rd, r) != 1) continue;
        for (int k = 0; k < r->nparts; k++) {
            const struct rdb_part *rp = &r->part[k];
            if ((rp->dostype != ZP_DOS1 && rp->dostype != ZP_DOS3) || !rp->sectors) continue;
            for (int j = 0; j < n; j++) {
                if (di[j].start != rdb_base + rp->start || di[j].sectors != rp->sectors || di[j].dostype != rp->dostype) continue;
                struct zp_bootvol v;
                memset(&c, 0, sizeof c);
                strcpy(c.name, di[j].name);
                c.d.h = dmsg(DISK_OPEN, (u32)di[j].name, 0, 0, 0);
                if (c.d.h < 0) continue;
                c.f.blocksize = rp->blksize; c.f.reserved = rp->reserved; c.f.dostype = rp->dostype;
                c.f.nblocks = di[j].sectors; c.f.canflush = (di[j].caps & DISKCAP_FLUSH) != 0;
                c.f.read = dk_read; c.f.flush = dk_flush; c.f.u = &c.d;
                const char *w = 0;
                if (zp_boot_open(&c.f, "Zenix", &v, &w) == 0) {
                    struct zp_bootfile bf;
                    int kern = 0;
                    static const char *const kn[3] = { "zenix", "zenix.new", "zenix.old" };   /* zenixboot's own rule */
                    for (int q = 0; q < 3 && !kern; q++) { kern = zp_boot_find(&v, kn[q], &bf, 0) == 0; zp_boot_file_free(&bf); }
                    zp_boot_close(&v);
                    if (!kern) continue;
                    if (found++) { snprintf(why, whysz, "%s, %s", bp->name, c.name); return -EEXIST; }
                    *bp = c;
                    bp->f.u = &bp->d;
                } else {                            /* (every partition it could not check: said if none is found) */
                    u32 l = (u32)strlen(why);
                    snprintf(why + l, whysz - l, "%s%s (%s): %s", l ? "; " : "", di[j].name, di[j].label, w ? w : "refused");
                }
            }
        }
    }
    return found ? 0 : why[0] ? -EINVAL : -ENOENT;
}
int zp_bootpart_find(struct zp_bootpart *bp, char *why, zp_u32 whysz)
{
    struct diskinfo *di = malloc(sizeof *di * NDISK);       /* (on the heap: zpkg must still load on 1 MB machines) */
    struct rdb *r = malloc(sizeof *r);
    why[0] = 0;
    int rc = di && r ? find(bp, di, r, why, whysz) : -ENOMEM;
    free(di);
    free(r);
    return rc;
}

int zp_bootpart_rw(struct zp_bootpart *bp)
{
    int h = dmsg(DISK_OPEN, (u32)bp->name, DISK_RAW, 0, 0);
    if (h < 0) return h;
    bp->d.h = h;
    bp->f.write = dk_write;
    bp->f.u = &bp->d;
    return 0;
}

int zp_mem_src(void *u, zp_u32 off, unsigned char *buf, zp_u32 n) { memcpy(buf, (const char *)u + off, n); return 0; }

void zp_boot_date(zp_u32 date[3])
{
    u32 t = sys_clockbits() > 0 && (sys_clockbits() & (CLOCK_RTC | CLOCK_NET)) ? sys_time() : ZENIX_BUILD_DATE;
    ztz_who(ZTZ_CLOCK);                 /* AmigaOS's datestamps: local time, the machine's zone (D128) */
    t = zlocal(t);
    u32 secs = t > 252460800u ? t - 252460800u : 0;
    date[0] = secs / 86400; date[1] = secs % 86400 / 60; date[2] = secs % 60 * 50;
}
