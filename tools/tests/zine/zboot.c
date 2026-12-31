/* SPDX-License-Identifier: GPL-2.0-only */
/* zboot (docs/d138-adf.md 9.8): what the boot block of zine-disks-test's set of three disks loads, at a fixed place in chip
 * RAM. trackdisk.device tried from the inside: every command, what it refuses, the disk changed while the program waits,
 * and sectors written. Every sector from 64 on holds its disk and its number in each long. One line a check. */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef unsigned char u8;
u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
void tick(void);
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1 };
static void *Sys, *Dos;
void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
#define REG(o) (*(volatile u16 *)(0xDFF000 + (o)))
static void put(const char *s)
{
    u32 n = 0;
    while (s[n])
        n++;
    C(Dos, -48, _r[D1] = C(Dos, -60), _r[D2] = (u32)s, _r[D3] = n);
}
static void ok(const char *w, int good, u32 a, u32 b)
{
    u32 v[3] = { (u32)w, a, b };
    C(Dos, -954, _r[D1] = (u32)(good ? "zboot: %s ok\n" : "zboot: %s BAD %lx %lx\n"), _r[D2] = (u32)v);
}
struct req { u8 node[18]; u16 mlen; u32 dev, unit; u16 cmd; u8 flags, err; u32 act, len; void *data; u32 off, count; void *label; };
static struct req two, chg;
static u32 buf[1024], lab[8];
static struct { u8 node[14]; void *data; void (*code)(void); } in, rem;
static u32 count, removed;
static u32 io(struct req *r, u32 cmd, void *data, u32 off, u32 len)
{
    r->cmd = (u16)cmd, r->data = data, r->off = off, r->len = len, r->act = 0x5555;
    return (u32)(s32)(signed char)C(Sys, -456, _r[A1] = (u32)r);
}
static int sector(const u32 *b, u32 disk, u32 n)
{
    for (int i = 0; i < 128; i++)
        if (b[i] != (disk << 16 | n))
            return 0;
    return 1;
}
void bmain(struct req *r)
{
    Sys = *(void **)4;
    Dos = (void *)C(Sys, -552, _r[A1] = (u32)"dos.library", _r[D0] = 0);
    u32 e = io(r, 9, 0, 0, 0);
    ok("the motor was on", !e && r->act == 1, e, r->act);
    e = io(r, 2, buf, 512 * 100, 1024);
    ok("two sectors", !e && r->act == 1024 && sector(buf, 1, 100) && sector(buf + 128, 1, 101), e, r->act);
    e = io(r, 2, buf, 901120 - 512, 512);
    ok("the last sector", !e && sector(buf, 1, 1759), e, buf[0]);
    e = io(r, 2, buf, 0, 0);
    ok("no bytes", !e, e, r->act);
    e = io(r, 2, buf, 512, 100);
    ok("half a sector", e == (u32)-4, e, 0);
    e = io(r, 2, buf, 100, 512);
    ok("between sectors", e == (u32)-4, e, 0);
    e = io(r, 2, buf, 901120 - 512, 1024);
    ok("past the end", e == (u32)-5, e, 0);
    e = io(r, 2, buf, 0xFFFFFE00, 1024);
    ok("past the end of all numbers", e == (u32)-5, e, 0);
    e = io(r, 2, (u8 *)buf + 1, 0, 512);
    ok("an odd buffer", e == (u32)-5, e, 0);
    e = io(r, 2, (void *)0xF80000, 0, 512);
    ok("a buffer that is no memory", e == (u32)-5, e, 0);
    e = io(r, 16, buf, 0, 512);
    ok("a raw track", e == (u32)-3, e, 0);
    e = io(r, 14, 0, 0, 0);
    ok("a disk is in", !e && !r->act, e, r->act);
    e = io(r, 15, 0, 0, 0);
    ok("it can be written on", !e && !r->act, e, r->act);
    e = io(r, 18, 0, 0, 0);
    ok("a 3.5 inch drive", !e && r->act == 1, e, r->act);
    e = io(r, 19, 0, 0, 0);
    ok("160 tracks", !e && r->act == 160, e, r->act);
    e = io(r, 22, buf, 0, 32);
    ok("the geometry", !e && buf[0] == 512 && buf[1] == 1760 && buf[2] == 80 && buf[4] == 2 && buf[5] == 11, e, buf[1]);
    e = io(r, 13, 0, 0, 0);
    u32 was = r->act;
    ok("the change count", !e && was, e, was);
    r->count = was, r->label = lab;
    lab[0] = 7;
    e = io(r, 0x8002, buf, 512 * 70, 512);
    ok("ETD_READ", !e && sector(buf, 1, 70) && !lab[0], e, lab[0]);
    r->count = was - 1;
    e = io(r, 0x8002, buf, 512 * 70, 512);
    ok("ETD_READ of a disk that was there before", e == 29, e, 0);
    two.node[8] = 5, two.mlen = 56, *(void **)(two.node + 14) = *(void **)(r->node + 14);
    chg = two;
    e = (u32)(s32)(signed char)C(Sys, -444, _r[A0] = (u32)"trackdisk.device", _r[D0] = 3, _r[A1] = (u32)&two);
    ok("a drive without a disk of the set", e == 32, e, 0);
    ok("dos.library is resident", C(Sys, -96, _r[A1] = (u32)"dos.library") != 0, 0, 0);

    /* the disk changed by itself while the program asks; told by both interrupts */
    in.node[8] = 2, in.data = &count, in.code = tick;
    rem.node[8] = 2, rem.data = &removed, rem.code = tick;
    chg.dev = r->dev, chg.unit = r->unit, chg.cmd = 20, chg.data = &in, chg.len = 22;
    C(Sys, -462, _r[A1] = (u32)&chg);                   /* SendIO: it stays there */
    ok("TD_ADDCHANGEINT waits", !C(Sys, -468, _r[A1] = (u32)&chg), 0, 0);
    e = io(r, 12, &rem, 0, 22);
    int gone = 0, k;
    for (k = 0; k < 500; k++) {
        io(r, 14, 0, 0, 0);
        gone |= r->act != 0;
        if (gone && !r->act)
            break;
        C(Dos, -198, _r[D1] = 1);                       /* Delay */
    }
    ok("the disk went and another came", gone && k < 500, (u32)gone, (u32)k);
    e = io(r, 13, 0, 0, 0);
    ok("counted twice, interrupts twice", r->act == was + 2 && count == 2 && removed == 2, r->act, count << 16 | removed);
    e = io(r, 2, buf, 512 * 80, 512);
    ok("the second disk in the first drive", !e && sector(buf, 2, 80), e, buf[0]);
    chg.cmd = 21;
    C(Sys, -456, _r[A1] = (u32)&chg);
    io(r, 12, 0, 0, 0);
    for (k = 0; k < 500; k++) {                         /* the other way of waiting: one sector over and over */
        e = io(r, 2, buf, 512 * 80, 512);
        if (!e && buf[0] >> 16 == 3)
            break;
        C(Dos, -198, _r[D1] = 1);
    }
    ok("the third disk when one sector is read again and again", k < 500 && sector(buf, 3, 80), e, buf[0]);
    for (k = 0; k < 500; k++) {                         /* and after the last one the first */
        e = io(r, 2, buf, 512 * 80, 512);
        if (!e && buf[0] >> 16 == 1)
            break;
        C(Dos, -198, _r[D1] = 1);
    }
    ok("the first disk again", k < 500 && sector(buf, 1, 80), e, buf[0]);
    ok("no interrupt after TD_REMCHANGEINT and TD_REMOVE", count == 2 && removed == 2, count, removed);

    /* another drive; writing */
    e = (u32)(s32)(signed char)C(Sys, -444, _r[A0] = (u32)"trackdisk.device", _r[D0] = 1, _r[A1] = (u32)&two);
    ok("the second drive", !e, e, 0);
    e = io(&two, 2, buf, 512 * 90, 512);
    ok("the second disk in it", !e && sector(buf, 2, 90), e, buf[0]);
    for (int i = 0; i < 128; i++)
        buf[i] = 0x57524F54;
    e = io(r, 3, buf, 512 * 200, 512);
    e |= io(r, 4, 0, 0, 0);
    memset(buf, 0, 512);
    e |= io(r, 2, buf, 512 * 200, 512);
    ok("written and read back", !e && buf[0] == 0x57524F54 && buf[127] == buf[0], e, buf[0]);
    e = io(&two, 15, 0, 0, 0);                          /* (the machine's memory holds one image: the others are read from */
    k = (int)two.act;                                   /* the hard disk, and nothing is written there) */
    u32 e2 = io(&two, 3, buf, 512 * 200, 512);
    ok("the disk that stayed on the hard disk is write-protected", !e && k && e2 == 28, (u32)k, e2);
    C(Sys, -450, _r[A1] = (u32)&two);

    /* a chain's first server switches its interrupt on, the last one gone switches it off (the copper's) */
    memset(&in, 0, sizeof in);
    count = 0;
    in.node[8] = 2, in.data = &count, in.code = tick;
    REG(0x09A) = 0x0010;
    C(Sys, -168, _r[D0] = 4, _r[A1] = (u32)&in);
    int on = REG(0x01C) & 0x10;
    REG(0x09C) = 0x8010;
    C(Dos, -198, _r[D1] = 2);
    C(Sys, -174, _r[D0] = 4, _r[A1] = (u32)&in);
    ok("a copper interrupt server", on && count == 1 && !(REG(0x01C) & 0x10), (u32)on, count);
}
void bnext(void *sys)
{
    put(sys == Sys ? "zboot: its next part ok\n" : "zboot: its next part BAD\n");
}
