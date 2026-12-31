// SPDX-License-Identifier: GPL-2.0-only
/* trackdisk.device for a set of disk images (docs/d138-adf.md 9.4, 9.6; devices/trackdisk.h and the autodocs, the
 * RKRM's Devices manual): reads and writes the images `zine` put into its volume, at once, no drive touched. Its
 * commands are done inside BeginIO; only TD_ADDCHANGEINT's request (and nothing else) stays with the device. */
#include "blob.h"
#include "zvol.h"

#define HDR ((struct zv_hdr *)Z.a.vol)
#define CMD(io)  (*(u16 *)((io) + 28))
#define ACT(io)  (*(u32 *)((io) + 32))
#define LEN(io)  (*(u32 *)((io) + 36))
#define DATA(io) (*(u8 **)((io) + 40))
#define OFFS(io) (*(u32 *)((io) + 44))
#define COUNT(io) (*(u32 *)((io) + 48))         /* the ETD_ commands' longer request */
#define LABEL(io) (*(u8 **)((io) + 52))
enum { BADLENGTH = -4, BADADDRESS = -5, NOCMD = -3, ABORTED = -2, WRITEPROT = 28, NODISK = 29, BADUNIT = 32 };
#define NDRV 4
#define EMPTY 25                        /* frames a drive is empty while its disk is changed */
#define WAITING 150                     /* frames a program waits before the next disk goes in by itself */

u32 zb_td_base;
static struct drv {
    s8 disk;                            /* the image in it, -1 none */
    u8 motor;
    u32 count;                          /* the change counter */
    struct zint *remove;                /* TD_REMOVE's interrupt */
    s8 next;                            /* a change under way: this disk goes in at frame `at`; -1 none */
    u32 at;
} drv[NDRV];
static struct zlist chg;                /* the TD_ADDCHANGEINT requests held: a real list, since before V36 a program took
                                         * its request off with Remove() (the autodoc of TD_REMCHANGEINT) */
static struct {                         /* 9.6: does the program wait for another disk in DF0:? */
    u32 since, polls, off, len;
    u8 armed, wrote, others;            /* a disk was read since the last change; written to; it uses DF1: and on */
} w;
static u8 unit_mem[NDRV][64];           /* struct TDU_PublicUnit, mostly zeros: io_Unit points here */

static const struct zv_img *image(int d)
{
    return d >= 0 && HDR->img[d].size ? &HDR->img[d] : 0;
}
static int drive_of(const u8 *io)
{
    u32 k = (*(const u32 *)(io + 24) - (u32)unit_mem) / 64;
    return k < NDRV ? (int)k : 0;
}

void zb_td_init(u32 base)
{
    zb_td_base = base;
    for (int k = 0; k < NDRV; k++) {
        drv[k].disk = image(k) ? (s8)k : -1;
        drv[k].count = 1;
        drv[k].motor = !k;              /* (the ROM read the boot block just now) */
        drv[k].next = -1;
        struct zlist *l = (struct zlist *)(unit_mem[k] + 20);   /* its message port's list, empty */
        l->head = (struct znode *)&l->tail;
        l->tail = 0;
        l->tailpred = (struct znode *)&l->head;
    }
    chg.head = (struct znode *)&chg.tail;
    chg.tail = 0;
    chg.tailpred = (struct znode *)&chg.head;
    w.off = ~0u;
    w.armed = HDR->boot == 2;           /* (the program was read from disk 1 by its file) */
}
/* FindResident (-96): ZINE has no resident modules but, for a boot block, dos.library's: AmigaDOS's own boot block looks
 * it up and gives its rt_Init back to say "go on with AmigaDOS" (diskstart.c compares it) */
u32 zb_FindResident(const char *name)
{
    static u32 tag[7];                  /* struct Resident, 26 bytes */
    extern const u8 zs_dosgo[];
    /* intuition's too: boot blocks that hide the first Shell window look for the Workbench screen's name in the ROM from
     * there on (Electric Lifeforms), without an end to the search */
    static const struct { u16 match; u8 rest[24]; char names[28]; } itag = { 0x4AFC, { 0 }, "Workbench Screen\0Workbench" };
    if (HDR->boot == 1 && name && zv_same(name, 17, "intuition.library") && !name[17])
        return (u32)&itag;
    if (HDR->boot != 1 || !name || !zv_same(name, 11, "dos.library") || name[11])
        return c_FindResident(name);
    u8 *t = (u8 *)tag;
    *(u16 *)t = 0x4AFC;
    *(u32 *)(t + 2) = *(u32 *)(t + 6) = (u32)t;
    t[11] = 40, t[12] = 9;              /* rt_Version, NT_LIBRARY */
    *(const char **)(t + 14) = *(const char **)(t + 18) = "dos.library";
    *(const u8 **)(t + 22) = zs_dosgo;
    return (u32)t;
}
u32 zb_td_open(u8 *io, u32 unit)
{
    if (!io)
        return (u32)-1;
    if (unit >= NDRV || (unit && !image((int)unit))) {
        *(u32 *)(io + 20) = 0;
        io[31] = BADUNIT;
        return BADUNIT;
    }
    w.others |= unit != 0;
    *(u32 *)(io + 20) = zb_td_base;
    *(u32 *)(io + 24) = (u32)unit_mem[unit];
    io[31] = 0;
    return 0;
}
int zb_td_pending(const u8 *io)
{
    if (zb_td_base)
        for (struct znode *n = chg.head; n->succ; n = n->succ)
            if ((u8 *)n == io)
                return 1;
    return 0;
}
static void release(u8 *io, s8 err)
{
    u16 s = zt_dis();
    int was = zb_td_pending(io);
    if (was)
        c_Remove((struct znode *)io);
    zt_en(s);
    if (was) {
        io[31] = (u8)err;
        zb_io_done(io);
    }
}
void zb_td_abort(u8 *io) { release(io, ABORTED); }
void zb_td_close(u8 *io)
{
    release(io, ABORTED);
    *(u32 *)(io + 20) = 0;
}

static void refused(u32 b)              /* a buffer that is not the program's: said once */
{
    static const char hx[] = "0123456789abcdef";
    static u8 said;
    char m[] = "ZINE: trackdisk.device: no memory of the program's at 00000000\n";
    for (int i = 0; i < 8; i++)
        m[sizeof m - 10 + i] = hx[b >> (28 - 4 * i) & 15];
    if (!said++)
        zb_out(m, sizeof m - 1);
}
static s8 transfer(const u8 *io, int d, int write)
{
    const struct zv_img *e = image(d);
    u32 at = OFFS(io), n = LEN(io);
    u8 *b = DATA(io);
    if (!e)
        return NODISK;
    if (at & 511 || n & 511)
        return BADLENGTH;
    if (at > e->size || n > e->size - at)
        return BADADDRESS;
    if (!n)
        return 0;
    if ((u32)b & 1 || !zb_mine((u32)b, n)) {
        refused((u32)b);
        return BADADDRESS;
    }
    if (write) {
        if (e->nx || HDR->ro & 1u << d)
            return WRITEPROT;           /* it stayed on the disk (d29 16.23), or its files are what is kept (9.9) */
        zmemcpy((u8 *)HDR + e->off + at, b, n);
        HDR->dirty |= 1u << d;
        return 0;
    }
    if (e->nx) {
        if (zb_img_read(e->off, e->nx, at, b, n))
            return 21;                  /* TDERR_NoSecHdr */
    } else
        zmemcpy(b, (const u8 *)HDR + e->off + at, n);
    zx_CacheClearU();                      /* (what was read is often code) */
    return 0;
}

/* ---- disks changed (9.6) ---- */
static void changed(int u)              /* drive u's disk came or went: counted, its watchers told */
{
    drv[u].count++;
    if (drv[u].remove)
        c_Cause(drv[u].remove);
    for (struct znode *n = chg.head; n->succ; n = n->succ)
        if (drive_of((u8 *)n) == u && DATA((u8 *)n))
            c_Cause((struct zint *)DATA((u8 *)n));
}
static void swap(int d)                 /* disk d into DF0:, after a moment without one */
{
    if (!image(d) || drv[0].next >= 0 || drv[0].disk == d)
        return;
    drv[0].next = (s8)d;
    drv[0].at = zb_frames() + EMPTY;
    drv[0].disk = -1;
    drv[0].motor = 0;
    w.polls = w.armed = w.wrote = 0;
    w.off = ~0u;
    changed(0);
}
static void settle(void)
{
    u16 s = zt_dis();
    if (drv[0].next >= 0 && (s32)(zb_frames() - drv[0].at) >= 0) {
        drv[0].disk = drv[0].next;
        drv[0].next = -1;
        w.since = zb_frames();
        changed(0);
    }
    zt_en(s);
}
void zb_td_frame(void) { settle(); }
void zb_td_key(int d)
{
    w.others = 1;                       /* (a hand that changes disks: never by itself after that) */
    if (d < (int)ZV_MAXDISK)
        swap(d);
}
/* A command to DF0: seen. The program waits for another disk when it has read this one, then for three seconds only asks
 * for the drive's state or reads one place over and over; not when it wrote to the disk or uses other drives too */
static void watch(u16 cmd, const u8 *io)
{
    u32 now = zb_frames();
    int again = cmd == 13 || cmd == 14 || (cmd == 2 && OFFS(io) == w.off && LEN(io) == w.len);
    if (cmd == 9 || cmd == 5 || cmd == 15 || cmd == 4)
        return;                         /* (the motor and the buffers: they come with either) */
    if (!again) {
        w.since = now, w.polls = 0;
        if (cmd == 2)
            w.armed = 1, w.off = OFFS(io), w.len = LEN(io);
        w.wrote |= (cmd == 3 || cmd == 11) && !(drv[0].disk >= 0 && HDR->ro & 1u << drv[0].disk);     /* (refused: not written) */
        return;
    }
    if (++w.polls < 5 || now - w.since < WAITING || !w.armed || w.wrote || w.others || drv[0].disk < 0)
        return;
    for (int k = 1; k < (int)ZV_MAXDISK; k++) {
        int d = (drv[0].disk + k) % (int)ZV_MAXDISK;
        if (image(d)) {
            swap(d);
            return;
        }
    }
}

void zb_td_beginio(u8 *io)
{
    int u = drive_of(io);
    struct drv *v = &drv[u];
    u16 cmd = CMD(io);
    s8 err = 0;
    io[8] = 5;                          /* NT_MESSAGE: not done */
    io[31] = 0;
    settle();
    if (!u)
        watch(cmd & 0x7FFF, io);
    const struct zv_img *e = image(v->disk);
    if (cmd & 0x8000) {                 /* the ETD_ commands: refused when the disk was changed since */
        cmd &= 0x7FFF;
        if (cmd != 2 && cmd != 3 && cmd != 4 && cmd != 5 && cmd != 9 && cmd != 10 && cmd != 11)
            err = NOCMD;
        else if (v->count > COUNT(io))
            err = NODISK;
        if (err) {
            io[31] = (u8)err;
            zb_io_done(io);
            return;
        }
    }
    switch (cmd) {
    case 2:                             /* CMD_READ */
    case 3:                             /* CMD_WRITE */
    case 11:                            /* TD_FORMAT: whole tracks, written as they are */
        if (!(err = transfer(io, v->disk, cmd != 2))) {
            ACT(io) = LEN(io);
            u32 lab = (LEN(io) >> 9) * 16;
            if (cmd == 2 && CMD(io) & 0x8000 && LABEL(io) && zb_mine((u32)LABEL(io), lab))
                zmemset(LABEL(io), 0, lab);
        }
        break;
    case 1: case 4: case 5: case 6: case 7: case 8:
        break;                          /* RESET, UPDATE, CLEAR, STOP, START, FLUSH: nothing waits anywhere */
    case 9:                             /* TD_MOTOR: what it was */
        ACT(io) = v->motor;
        v->motor = LEN(io) != 0;
        break;
    case 10:                            /* TD_SEEK */
        if (!e)
            err = NODISK;
        else if (OFFS(io) >= e->size)
            err = 30;                   /* TDERR_SeekError */
        break;
    case 12:                            /* TD_REMOVE */
        v->remove = (struct zint *)DATA(io);
        break;
    case 13:                            /* TD_CHANGENUM */
        ACT(io) = v->count;
        break;
    case 14:                            /* TD_CHANGESTATE: 0 a disk is in */
        ACT(io) = !e;
        break;
    case 15:                            /* TD_PROTSTATUS */
        if (!e)
            err = NODISK;
        else
            ACT(io) = e->nx || HDR->ro & 1u << v->disk;
        break;
    case 18:                            /* TD_GETDRIVETYPE: DRIVE3_5, or the high density one */
        ACT(io) = e && e->size > 901120 ? 3 : 1;
        break;
    case 19:                            /* TD_GETNUMTRACKS */
        ACT(io) = 160;
        break;
    case 20:                            /* TD_ADDCHANGEINT: kept until TD_REMCHANGEINT with the same request */
        if (!DATA(io) || (u32)DATA(io) & 1 || !zb_mine((u32)DATA(io), 22))
            err = BADADDRESS;
        else {
            u16 s = zt_dis();
            if (!zb_td_pending(io)) {
                io[30] &= (u8)~1;
                c_AddTail(&chg, (struct znode *)io);
            }
            zt_en(s);
            return;
        }
        break;
    case 21: {                          /* TD_REMCHANGEINT: the same request, now done */
        u16 s = zt_dis();
        if (zb_td_pending(io))
            c_Remove((struct znode *)io);
        zt_en(s);
        break;
    }
    case 22: {                          /* TD_GETGEOMETRY */
        u32 *g = (u32 *)DATA(io), sec = e && e->size > 901120 ? 22 : 11;
        if (!e)
            err = NODISK;
        else if (LEN(io) < 32)
            err = BADLENGTH;
        else if (!g || (u32)g & 1 || !zb_mine((u32)g, 32))
            err = BADADDRESS;
        else {
            g[0] = 512, g[1] = sec * 160, g[2] = 80, g[3] = sec * 2, g[4] = 2, g[5] = sec, g[6] = 1;
            g[7] = 0x00010000;          /* DG_DIRECT_ACCESS, DGF_REMOVABLE */
            ACT(io) = 32;
        }
        break;
    }
    default:                            /* TD_EJECT, the raw reads and writes among them: an image holds no tracks */
        err = NOCMD;
    }
    io[31] = (u8)err;
    zb_io_done(io);
}
