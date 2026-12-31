/* SPDX-License-Identifier: GPL-2.0-only */
/* zdisks (docs/d138-adf.md 8.11): the program on the first disk of zine-disks-test's set, started by the disk's script
 * from the folder Game with the arguments "one two". The second disk by its volume's name, by DF1:, and as a program that
 * asks for it in DF0: does; its lists, names, locks and Info; then it writes, replaces and deletes on both. One line a
 * check, "zdisks: NAME ok" or "zdisks: NAME BAD a b". Return code 5 (the script's If WARN sees it). */
typedef unsigned int u32;
typedef int s32;
typedef unsigned char u8;
u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1 };
static void *Sys, *Dos;
void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
static int seq(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static void ok(const char *w, int good, u32 a, u32 b)
{
    u32 v[3] = { (u32)w, a, b };
    C(Dos, -954, _r[D1] = (u32)(good ? "zdisks: %s ok\n" : "zdisks: %s BAD %lx %lx\n"), _r[D2] = (u32)v);
}
static u32 ioerr(void) { return C(Dos, -132); }
static u32 lock(const char *n) { return C(Dos, -84, _r[D1] = (u32)n, _r[D2] = (u32)-2); }
static u32 parent(u32 l) { return C(Dos, -210, _r[D1] = l); }
static u32 fib[65];
static int exam(u32 l) { return (int)C(Dos, -102, _r[D1] = l, _r[D2] = (u32)fib); }
static int next(u32 l) { return (int)C(Dos, -108, _r[D1] = l, _r[D2] = (u32)fib); }
#define FN ((char *)fib + 8)
static char buf[256];
/* the file's text */
static const char *text(const char *n)
{
    u32 fh = C(Dos, -30, _r[D1] = (u32)n, _r[D2] = 1005);
    s32 k = fh ? (s32)C(Dos, -42, _r[D1] = fh, _r[D2] = (u32)buf, _r[D3] = 255) : 0;
    if (fh)
        C(Dos, -36, _r[D1] = fh);
    buf[k > 0 ? k : 0] = 0;
    return buf;
}
static int write(const char *n, const char *s)
{
    u32 l = 0, fh = C(Dos, -30, _r[D1] = (u32)n, _r[D2] = 1006);
    while (s[l])
        l++;
    int r = fh && C(Dos, -48, _r[D1] = fh, _r[D2] = (u32)s, _r[D3] = l) == l;
    if (fh)
        C(Dos, -36, _r[D1] = fh);
    return r;
}
static const char *nameof(u32 l)
{
    buf[0] = 0;
    C(Dos, -402, _r[D1] = l, _r[D2] = (u32)buf, _r[D3] = 255);
    return buf;
}
/* d138 9.9: started from a file, with disks of sectors in the set (zboot's: every long says its disk and sector) */
typedef unsigned short u16;
struct req { u8 node[18]; u16 mlen; u32 dev, unit; u16 cmd; u8 flags, err; u32 act, len; void *data; u32 off, count; void *label; };
static u32 sec[128];
static u32 io(struct req *r, u32 cmd, u32 off)
{
    r->cmd = (u16)cmd, r->data = sec, r->off = off, r->len = 512, r->act = 0x5555;
    return (u32)(s32)(signed char)C(Sys, -456, _r[A1] = (u32)r);
}
static u32 opendev(struct req *r, u32 unit)
{
    return C(Sys, -444, _r[A0] = (u32)"trackdisk.device", _r[D0] = unit, _r[A1] = (u32)r) & 255;
}
static int sectors(void)
{
    static struct req a, b;
    a.node[8] = b.node[8] = 5, a.mlen = b.mlen = sizeof a;
    *(u32 *)(a.node + 14) = *(u32 *)(b.node + 14) = C(Sys, -666);
    u32 e = opendev(&a, 0);
    ok("sectors: DF0: opens", !e, e, a.err);
    e = io(&a, 14, 0);
    ok("sectors: disk 1 is in it", !e && !a.act, e, a.act);
    e = io(&a, 15, 0);
    ok("sectors: disk 1 is write protected", !e && a.act, e, a.act);
    e = io(&a, 3, 0);
    ok("sectors: a write to it is refused", e == 28, e, 0);
    e = io(&a, 2, 0);
    ok("sectors: its boot block", !e && sec[0] >> 8 == 0x444F53, e, sec[0]);
    int i;
    for (i = 0; i < 1000; i++) {        /* waiting for disk 2, as a game does: it comes by itself */
        C(Dos, -198, _r[D1] = 5);
        io(&a, 13, 0);
        if (a.act >= 3)
            break;
    }
    e = io(&a, 2, 512 * 100);
    ok("sectors: disk 2 came into DF0:", !e && sec[0] == (2 << 16 | 100), a.act, sec[0]);
    e = opendev(&b, 1);
    ok("sectors: DF1: opens", !e, e, b.err);
    e = io(&b, 2, 512 * 200);
    ok("sectors: DF1: is disk 2", !e && sec[0] == (2 << 16 | 200), e, sec[0]);
    sec[0] = 0x57524F54;
    e = io(&b, 3, 512 * 200);
    sec[0] = 0;
    e |= io(&b, 2, 512 * 200);
    ok("sectors: disk 2 is written on", !e && sec[0] == 0x57524F54, e, sec[0]);
    C(Sys, -450, _r[A1] = (u32)&b);
    C(Sys, -450, _r[A1] = (u32)&a);
    return 0;
}
int gmain(void)
{
    Sys = *(void **)4;
    Dos = (void *)C(Sys, -552, _r[A1] = (u32)"dos.library", _r[D0] = 36);
    u32 l = lock("SYS:sectors");
    if (l) {
        C(Dos, -90, _r[D1] = l);
        return sectors();
    }
    const char *a = (const char *)C(Dos, -534);         /* GetArgStr */
    ok("the script's arguments", a && a[0] == 'o' && a[4] == 't' && a[7] == '\n', 0, 0);
    ok("a file beside the program", seq(text("here"), "disk one\n"), ioerr(), 0);
    ok("disk 2 by its volume's name", seq(text("Game2:data/pic"), "picture two\n"), ioerr(), 0);
    ok("disk 2 as DF1:", seq(text("df1:data/pic"), "picture two\n"), ioerr(), 0);
    ok("disk 2's file asked for in DF0:", seq(text("DF0:data/pic"), "picture two\n"), ioerr(), 0);
    ok("a volume no disk has", seq(text("Disk 2:data/pic"), "picture two\n"), ioerr(), 0);
    ok("both have it: disk 1's", seq(text("DF0:both"), "one\n") && seq(text("DF1:both"), "two\n"), 0, 0);
    u32 d = lock("DF1:data"), r = d ? parent(d) : 0, z = r ? parent(r) : 1;
    ok("the way up ends at the disk", d && r && !z, d, z);
    ok("the disk's name", r && exam(r) && seq(FN, "Game2") && fib[1] == 1, fib[1], 0);
    int n = 0, sub = 0;
    if (r)
        while (next(r)) {
            n++;
            sub += seq(FN, "data") && (s32)fib[1] == 2;
        }
    ok("its list", n == 4 && sub == 1 && ioerr() == 232, (u32)n, ioerr());
    ok("a lock's name", seq(nameof(r), "Game2:") && seq(nameof(d), "Game2:data"), 0, 0);
    u32 s = lock("SYS:"), s1 = lock("Game1:Game"), e = lock("Game2:data");
    ok("SameLock", C(Dos, -420, _r[D1] = s, _r[D2] = s1) == 1 && C(Dos, -420, _r[D1] = s, _r[D2] = r) == (u32)-1 &&
       C(Dos, -420, _r[D1] = d, _r[D2] = e) == 0, 0, 0);
    static u32 id[10];
    int i = (int)C(Dos, -114, _r[D1] = d, _r[D2] = (u32)id);
    ok("Info", i && id[1] == 1 && id[2] == 82 && id[7] && *(u8 *)((*(u32 *)((id[7] << 2) + 40)) << 2) == 5, id[1], id[2]);
    u32 dl = C(Dos, -654, _r[D1] = 1 | 4 | 8), v = C(Dos, -684, _r[D1] = dl, _r[D2] = (u32)"Game2", _r[D3] = 8 | 1);
    u32 dv = C(Dos, -684, _r[D1] = dl, _r[D2] = (u32)"DF1", _r[D3] = 4 | 1);
    C(Dos, -660, _r[D1] = 1 | 4 | 8);
    ok("the DOS list", v && dv && id[7] << 2 == v, v, dv);
    u32 was = C(Dos, -126, _r[D1] = d);
    ok("from a folder of disk 2", seq(text("pic"), "picture two\n") && seq(text(":both"), "two\n") && seq(text("/both"), "two\n"),
       ioerr(), 0);
    ok("written there", write("score", "new\n") && seq(text("Game2:data/score"), "new\n") && seq(text("df1:data/SCORE"), "new\n"),
       ioerr(), 0);
    C(Dos, -126, _r[D1] = was);
    ok("replaced", write("DF1:both", "two, changed\n") && write("Game1:Game/here", "changed\n") && seq(text("here"), "changed\n"), ioerr(), 0);
    ok("deleted", C(Dos, -72, _r[D1] = (u32)"Game2:gone") && !lock("DF1:gone"), ioerr(), 0);
    u32 m = C(Dos, -120, _r[D1] = (u32)"Game2:saves");
    ok("a new folder", m && write("Game2:saves/a", "saved\n"), ioerr(), 0);
    ok("renamed", write("DF1:new.tmp", "renamed\n") && C(Dos, -78, _r[D1] = (u32)"DF1:new.tmp", _r[D2] = (u32)"Game2:renamed") &&
       seq(text("DF1:renamed"), "renamed\n") && !lock("DF1:new.tmp"), ioerr(), 0);
    ok("a disk's own file renamed", C(Dos, -78, _r[D1] = (u32)"Game2:move", _r[D2] = (u32)"Game2:data/moved") &&
       seq(text("Game2:data/moved"), "moved\n") && !lock("Game2:move"), ioerr(), 0);
    ok("not over another", !C(Dos, -78, _r[D1] = (u32)"DF1:renamed", _r[D2] = (u32)"DF1:both") && ioerr() == 203, ioerr(), 0);
    u32 all[] = { m, d, r, s, s1, e };
    for (n = 0; n < 6; n++)
        if (all[n])
            C(Dos, -90, _r[D1] = all[n]);
    C(Sys, -414, _r[A1] = (u32)Dos);
    return 5;
}
