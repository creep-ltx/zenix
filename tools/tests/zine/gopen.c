/* SPDX-License-Identifier: GPL-2.0-only */
/* gopen NAME... (DESIGN D57, docs/d57-zine-guest.md 23): opens each library and closes it: "gopen: NAME V.R" or
 * "gopen: NAME not opened"; +FILE (an Amiga path): opened to be read, then to be written, deleted:
 * "gopen: FILE reads N, write WERR, delete DERR" (0: it was done). NAME@VER: at least that version; "=47": 23.2's; "=tty": 23.7's; "=calls": the
 * calls of AmigaOS 3.x's later utility and icon libraries (23.1). Built like gexe. */
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

u32 lcall(void *base, int lvo, u32 *r);         /* ggadc.S */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos;
#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })

void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
static void pr(const char *f, u32 a, u32 b, u32 c, u32 d)
{
    u32 v[4] = { a, b, c, d };
    C(Dos, -954, _r[D1] = (u32)f, _r[D2] = (u32)v);     /* VPrintf */
}
static void file(const char *n)
{
    u8 b[64];
    u32 fh = C(Dos, -30, _r[D1] = (u32)n, _r[D2] = 1005), got = 0, w = 0, d = 0;
    if (fh) {
        got = C(Dos, -42, _r[D1] = fh, _r[D2] = (u32)b, _r[D3] = sizeof b);
        C(Dos, -36, _r[D1] = fh);
    }
    if ((fh = C(Dos, -30, _r[D1] = (u32)n, _r[D2] = 1006)))
        C(Dos, -36, _r[D1] = fh);
    else
        w = C(Dos, -132, (void)0);
    if (!C(Dos, -72, _r[D1] = (u32)n))
        d = C(Dos, -132, (void)0);
    pr("gopen: %s reads %ld, write %ld, delete %ld\n", (u32)n, got, w, d);
}
extern u32 lcall_d1;
#define DTAG(n) (0x80009000u + (n))
static void calls(void)
{
    u8 *u = (u8 *)C(Sys, -552, _r[A1] = (u32)"utility.library", _r[D0] = 47);
    u8 *ic = (u8 *)C(Sys, -552, _r[A1] = (u32)"icon.library", _r[D0] = 44);
    if (!u || !ic) {
        pr("gopen: no utility 47 or icon 44\n", 0, 0, 0, 0);
        return;
    }
    char b[12];
    u32 args[2] = { (u32)"Workbench", 42 };
    u32 n = C(u, -312, _r[A0] = (u32)b, _r[D0] = sizeof b, _r[A1] = (u32)"%s %ld", _r[A2] = (u32)args);
    pr("gopen: VSNPrintf %ld <%s>\n", n, (u32)b, 0, 0);
    u32 e = C(u, -438, _r[A1] = (u32)b, _r[A0] = (u32)"abc", _r[D0] = sizeof b);
    u32 e2 = C(u, -444, _r[A1] = (u32)b, _r[A0] = (u32)"defghijklmnop", _r[D0] = sizeof b);
    pr("gopen: Strncpy %ld Strncat %ld <%s>\n", e - (u32)b, e2, (u32)b, 0);
    u32 q = C(u, -456, _r[D1] = 1, _r[D0] = 5, _r[D2] = 10);            /* 4294967301 / 10 */
    pr("gopen: UDivMod64 %ld %ld\n", q, lcall_d1, 0, 0);
    q = C(u, -456, _r[D1] = 0xFFFFFFFE, _r[D0] = 7, _r[D2] = 0xFFFFFFFF);
    pr("gopen: UDivMod64 %lx %lx\n", q, lcall_d1, 0, 0);
    q = C(u, -450, _r[D1] = 0xFFFFFFFF, _r[D0] = (u32)-100, _r[D2] = 7);
    pr("gopen: SDivMod64 %ld %ld\n", q, lcall_d1, 0, 0);
    q = C(u, -450, _r[D1] = 9, _r[D0] = 8, _r[D2] = 3);                 /* too big: as they were */
    pr("gopen: SDivMod64 %ld %ld\n", q, lcall_d1, 0, 0);
    u8 *ex = (u8 *)C(Sys, -552, _r[A1] = (u32)"expansion.library", _r[D0] = 40);       /* no boards, an empty MountList (23.6) */
    pr("gopen: expansion %ld, board %ld, mounts empty %ld\n", ex != 0, ex ? C(ex, -72, _r[A0] = 0, _r[D0] = ~0u, _r[D1] = ~0u) : 9,
       ex && *(u32 *)(ex + 74) == (u32)(ex + 78), 0);
    if (ex)
        C(Sys, -414, _r[A1] = (u32)ex);
    /* named objects: a space of its own without duplicates, found without case, removed when the last user lets go */
    u32 st[] = { 4000, 1, 4003, 1, 0 }, ut[] = { 4001, 16, 4002, 5, 0 };
    u32 s = C(u, -228, _r[A0] = (u32)"space", _r[A1] = (u32)st), o = C(u, -228, _r[A0] = (u32)"One", _r[A1] = (u32)ut),
        o2 = C(u, -228, _r[A0] = (u32)"ONE", _r[A1] = 0);
    u32 a1 = C(u, -222, _r[A0] = s, _r[A1] = o), a2 = C(u, -222, _r[A0] = s, _r[A1] = o2);
    u32 f = C(u, -240, _r[A0] = s, _r[A1] = (u32)"one", _r[A2] = 0), f2 = C(u, -240, _r[A0] = s, _r[A1] = 0, _r[A2] = f);
    pr("gopen: named added %ld %ld, found %ld, next %ld\n", a1, a2, f && f == o && *(u32 *)f, f2);
    u32 r1 = C(u, -234, _r[A0] = o);
    C(u, -258, _r[A0] = o);
    u32 r2 = C(u, -234, _r[A0] = o), r3 = C(u, -240, _r[A0] = s, _r[A1] = (u32)"one", _r[A2] = 0);
    u32 port = C(Sys, -666, (void)0);
    u8 msg[20];
    memset(msg, 0, sizeof msg);
    *(u32 *)(msg + 14) = port, *(u16 *)(msg + 18) = sizeof msg;
    C(u, -222, _r[A0] = s, _r[A1] = o2);
    C(u, -240, _r[A0] = s, _r[A1] = (u32)"one", _r[A2] = 0);    /* two users: the message comes with the second's end */
    C(u, -264, _r[A0] = o2, _r[A1] = (u32)msg);
    u32 early = C(Sys, -372, _r[A0] = port);
    C(u, -258, _r[A0] = o2);
    u32 got = C(Sys, -372, _r[A0] = port);
    pr("gopen: named removed %ld %ld, gone %ld, message %ld\n", r1, r2, !r3, !early && got == (u32)msg && *(u32 *)(msg + 10) == o2);
    C(u, -246, _r[A0] = o), C(u, -246, _r[A0] = o2), C(u, -246, _r[A0] = s);
    C(Sys, -672, _r[A0] = port);
    /* icons: an empty one, a default one copied without its tool types, its rectangle, a question */
    u32 nw = C(ic, -174, _r[D0] = 2), df = C(ic, -120, _r[D0] = 3);
    u32 dt[] = { DTAG(64), 0, 0 }, err = 9, gt[] = { DTAG(47), 0, DTAG(1), (u32)&err, DTAG(45), 3, 0 };
    *(u32 *)(df + 50) = (u32)"C:Ed";
    u32 du = C(ic, -150, _r[A0] = df, _r[A1] = (u32)dt), g = C(ic, -180, _r[A0] = 0, _r[A1] = (u32)gt);
    short rc[4];
    u32 ok = C(ic, -168, _r[A0] = 0, _r[A1] = du, _r[A2] = 0, _r[A3] = (u32)rc, _r[A4] = 0);
    u32 pal = 9, len = 0, ct[] = { DTAG(42), (u32)&pal, DTAG(68), (u32)&len, 0 };
    u32 cn = C(ic, -156, _r[A0] = du, _r[A1] = (u32)ct);
    pr("gopen: icon type %ld, copy's tool %s, rect %ld", *(u8 *)(nw + 48), *(u32 *)(du + 50), ok ? rc[2] - rc[0] + 1 : 0, 0);
    pr(", default %ld error %ld, control %ld", g != 0, err, cn, 0);
    pr(" palette %ld name %ld\n", pal, len, 0, 0);
    C(ic, -90, _r[A0] = nw), C(ic, -90, _r[A0] = df), C(ic, -90, _r[A0] = du), C(ic, -90, _r[A0] = g);
    C(Sys, -414, _r[A1] = (u32)ic), C(Sys, -414, _r[A1] = (u32)u);
}
/* the calls of V36 to V47 in the built-in libraries (23.2): a layer's hook writes what it was called with */
u32 hook_seen[6];                       /* times, layer, bounds (two), offsets */
void hook_in(void);
__asm__(".text\nhook_in: move.l %a0,-(%sp)\n lea hook_seen,%a0\n addq.l #1,(%a0)+\n move.l (%a1),(%a0)+\n"
        " move.l 4(%a1),(%a0)+\n move.l 8(%a1),(%a0)+\n move.l 12(%a1),(%a0)+\n move.l 16(%a1),(%a0)+\n"
        " move.l (%sp)+,%a0\n rts\n");
void read_fn(void);                     /* InternalLoadSeg's read function by the autodoc's registers: d1, a0, d0 */
__asm__(".text\nread_fn: movem.l %d2-%d3,-(%sp)\n move.l %a0,%d2\n move.l %d0,%d3\n jsr -42(%a6)\n movem.l (%sp)+,%d2-%d3\n rts\n");
static void v47(void)
{
    u32 fh = C(Dos, -30, _r[D1] = (u32)"LIBS:zt.library", _r[D2] = 1005), fa[3] = { (u32)read_fn, 0, 0 }, stk = 4096;
    u32 seg = fh ? C(Dos, -756, _r[D0] = fh, _r[A0] = 0, _r[A1] = (u32)fa, _r[A2] = (u32)&stk) : 0, un = 0;
    if (seg)
        un = C(Dos, -762, _r[D1] = seg, _r[A1] = 0);
    C(Dos, -36, _r[D1] = fh);
    pr("gopen: InternalLoadSeg %ld, unloaded %ld\n", seg != 0, un, 0, 0);
    u8 *gt = (u8 *)C(Sys, -552, _r[A1] = (u32)"gadtools.library", _r[D0] = 47);
    u8 *la = (u8 *)C(Sys, -552, _r[A1] = (u32)"layers.library", _r[D0] = 47);
    u8 *gr = (u8 *)C(Sys, -552, _r[A1] = (u32)"graphics.library", _r[D0] = 47);
    if (!gt || !la || !gr) {
        pr("gopen: no 47 of gadtools, layers or graphics\n", 0, 0, 0, 0);
        return;
    }
    u32 l[3] = { 1, 1, 1 };
    C(Sys, -828, _r[A0] = (u32)l);
    pr("gopen: NewMinList %ld\n", l[0] == (u32)(l + 1) && !l[1] && l[2] == (u32)l, 0, 0, 0);
    u16 ng[15] = { 0x42, 0x4F, 0x80, 0x40 };    /* a cell and 2 pixels, a cell less one, 2 cells, 1 */
    ng[10] = 0x80;                      /* NG_GRIDLAYOUT */
    u32 ok = C(gt, -144, _r[A0] = (u32)ng, _r[A1] = 0);
    pr("gopen: ScaleGadgetRectA %ld,%ld %ld,%ld", ng[0], ng[1], ng[2], ng[3]);
    pr(" answer %ld flags %ld\n", ok, ng[10], 0, 0);
    static u32 h[5];
    h[2] = (u32)hook_in;
    static u16 r[4] = { 2, 2, 5, 50 };
    u32 bm = C(gr, -918, _r[D0] = 64, _r[D1] = 32, _r[D2] = 2, _r[D3] = 1), li = C(la, -144, (void)0);
    u32 ly = C(la, -186, _r[A0] = li, _r[A1] = bm, _r[D0] = 10, _r[D1] = 5, _r[D2] = 29, _r[D3] = 14, _r[D4] = 1,
               _r[A3] = 1, _r[A2] = 0), rp = *(u32 *)(ly + 12);
    u32 old = C(la, -198, _r[A0] = ly, _r[A1] = (u32)h);
    C(la, -216, _r[A0] = (u32)h, _r[A1] = rp, _r[A2] = (u32)r);
    pr("gopen: layer hook, before %ld, layer %ld", old, hook_seen[1] == ly, 0, 0);
    pr(" at %lx %lx offset %ld,%ld\n", hook_seen[2], hook_seen[3], hook_seen[4], hook_seen[5]);
    C(gr, -810, _r[A1] = rp, _r[D0] = 0, _r[D1] = 0, _r[D2] = 3, _r[D3] = 3);
    pr("gopen: EraseRect by the hook, called %ld at %lx %lx", hook_seen[0], hook_seen[2], hook_seen[3], 0);
    pr(" gone %ld\n", C(la, -198, _r[A0] = ly, _r[A1] = 0) == (u32)h, 0, 0, 0);
    C(la, -90, _r[A1] = ly), C(la, -150, _r[A0] = li), C(gr, -924, _r[A0] = bm);
    C(Sys, -414, _r[A1] = (u32)gr), C(Sys, -414, _r[A1] = (u32)la), C(Sys, -414, _r[A1] = (u32)gt);
}
/* the program's own terminal as an Amiga console (23.7): DISK_INFO put on pr_ConsoleTask by PutMsg, as More does by DoPkt;
 * the bounds report while raw */
static void tty(void)
{
    static u32 id[10], pk[12];
    static u8 msg[20];
    u8 *me = (u8 *)C(Sys, -294, _r[A1] = 0);
    u32 *con = *(u32 **)(me + 164), rp = C(Sys, -666, (void)0), a = ((u32)id + 3) & ~3u;
    *(u32 *)(msg + 10) = (u32)pk, *(u32 *)(msg + 14) = rp;
    pk[0] = (u32)msg, pk[1] = rp, pk[2] = 25, pk[5] = a >> 2;
    if (con)
        C(Sys, -366, _r[A0] = (u32)con, _r[A1] = (u32)msg);
    u32 got = C(Sys, -372, _r[A0] = rp), t = ((u32 *)a)[6];
    pr("gopen: console packet %ld answer %ld type %lx window %ld\n", got == (u32)msg, pk[3], t, ((u32 *)a)[7]);
    C(Sys, -672, _r[A0] = rp);
    u32 in = C(Dos, -54, (void)0), out = C(Dos, -60, (void)0), n = 0;
    static char b[40];
    u32 raw = C(Dos, -426, _r[D1] = in, _r[D2] = 1);
    C(Dos, -48, _r[D1] = out, _r[D2] = (u32)"\x9b" "0 q", _r[D3] = 4);
    if (C(Dos, -204, _r[D1] = in, _r[D2] = 200000))
        n = C(Dos, -42, _r[D1] = in, _r[D2] = (u32)b, _r[D3] = sizeof b - 1);
    C(Dos, -426, _r[D1] = in, _r[D2] = 0);
    pr("gopen: raw %ld, bounds %ld <%s>\n", raw, n && (u8)b[0] == 0x9B, (u32)b + 1, 0);
}
int gmain(void)
{
    static char a[512];
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));
    if (!(Dos = (void *)C(Sys, -552, _r[A1] = (u32)"dos.library")))
        return 20;
    const char *s = (const char *)C(Dos, -534, (void)0);        /* GetArgStr */
    u32 n = 0;
    while (s && s[n] && n < sizeof a - 1) a[n] = s[n], n++;
    for (char *p = a; *p;) {
        while (*p == ' ' || *p == '\n') p++;
        char *w = p;
        while (*p && *p != ' ' && *p != '\n') p++;
        if (*p) *p++ = 0;
        u32 ver = 0;
        for (char *v = w; *v; v++)
            if (*v == '@') {
                *v = 0;
                while (*++v >= '0' && *v <= '9')
                    ver = ver * 10 + (u32)(*v - '0');
                break;
            }
        if (*w == '=' && w[1] == '4')
            v47();
        else if (*w == '=' && w[1] == 't')
            tty();
        else if (*w == '=')
            calls();
        else if (*w == '+')
            file(w + 1);
        else if (*w) {
            u8 *l = (u8 *)C(Sys, -552, _r[A1] = (u32)w, _r[D0] = ver);
            if (l) {
                pr("gopen: %s %ld.%ld\n", (u32)w, *(u16 *)(l + 20), *(u16 *)(l + 22), 0);
                C(Sys, -414, _r[A1] = (u32)l);
            } else
                pr("gopen: %s not opened\n", (u32)w, 0, 0, 0);
        }
    }
    return 0;
}
