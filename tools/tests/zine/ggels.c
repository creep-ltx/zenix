/* SPDX-License-Identifier: GPL-2.0-only */
/* ggels (DESIGN D57, docs/d57-zine-guest.md 23.24): graphics.library's GELs (Bobs, collisions, AnimObs) in a RastPort of the
 * program's own: after each call the lists, the flags and a checksum of the planes: "ggels: STEP ...". Run on AmigaOS 3.2.1
 * it gives the lines the test compares with (tools/tests/zine/ggels.txt). Built like gblit. */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef short s16;
typedef unsigned char u8;
u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos, *Gfx;
void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
/* the NDK's graphics/gels.h, the names shortened */
struct bob;
struct comp;
struct vs { struct vs *next, *prev, *draw, *clear; s16 oy, ox; u16 fl; s16 y, x, h, w, d; u16 me, hit; u16 *img, *bline, *mask, *col;
            struct bob *bob; u8 pick, onoff; u16 user; };
struct dbuf { s16 y, x; struct vs *path; u16 *buf; };
struct bob { u16 fl; u16 *save, *shadow; struct bob *before, *after; struct vs *vs; struct comp *comp; struct dbuf *db; u16 user; };
struct ob { struct ob *next, *prev; s32 clock; s16 oy, ox, y, x, yv, xv, ya, xa, ry, rx; void (*fn)(struct ob *); struct comp *head; u16 user; };
struct comp { u16 fl; s16 timer, set; struct comp *next, *prev, *nseq, *pseq; void (*fn)(struct comp *); s16 yt, xt; struct ob *ob; struct bob *bob; };
struct gi { u8 rsrvd, fl; struct vs *head, *tail; s16 *nextline; u16 **lastcol; void **coll; s16 l, r, t, b; void *x0, *x1; };
struct bm { u16 bpr, rows; u8 fl, depth; u16 pad; u8 *pl[8]; };
#define W 96
#define H 64
#define DEPTH 3
#define NG 6
static struct gi G;
static struct vs hd, tl, V[NG];
static struct bob B[NG];
static struct dbuf Db[NG];
static struct bm M[2];
static u32 rp[25];                      /* a RastPort */
static u8 *chip;
static u32 used, seed;
static void *coll[16];
static u32 rnd(void) { seed = seed * 1103515245u + 12345u; return seed >> 8; }
static void *get(u32 n) { void *p = chip + used; used += (n + 7) & ~7u; return p; }
static u32 summing, fnv = 2166136261u;  /* "sum": the lines' FNV-1a instead of the lines (the whole machine keeps the first 16 KB) */
static void pr(const char *f, u32 a, u32 b, u32 c, u32 d)
{
    static const u16 putch[] = { 0x16C0, 0x4E75 };      /* move.b d0,(a3)+; rts */
    static char o[256];
    u32 v[4] = { a, b, c, d };
    if (summing) {
        C(Sys, -522, _r[A0] = (u32)f, _r[A1] = (u32)v, _r[A2] = (u32)putch, _r[A3] = (u32)o);   /* RawDoFmt */
        for (char *p = o; *p; p++)
            fnv = (fnv ^ (u8)*p) * 16777619u;
        return;
    }
    C(Dos, -954, _r[D1] = (u32)f, _r[D2] = (u32)v);
}
static u32 sum(const void *p, u32 n)
{
    u32 h = 0;
    C(Gfx, -228);
    for (const u16 *q = p; n; n -= 2)
        h = (h << 5 | h >> 27) + *q++;
    return h;
}
static s32 vn(const struct vs *v) { return !v ? -1 : v == &hd ? 100 : v == &tl ? 101 : v >= V && v < V + NG ? v - V : 999; }
static s32 ng = NG;
static u16 *sv[NG];
static void list(const char *what)
{
    pr("ggels: %s", (u32)what, 0, 0, 0);
    int n = 0;
    for (const struct vs *v = &hd; v && n < 12; v = v->next, n++)
        pr(" %ld", (u32)vn(v), 0, 0, 0);
    pr(" back", 0, 0, 0, 0), n = 0;
    for (const struct vs *v = &tl; v && n < 12; v = v->prev, n++)
        pr(" %ld", (u32)vn(v), 0, 0, 0);
    pr("\n", 0, 0, 0, 0);
}
static void state(const char *what)
{
    pr("ggels: %s: %08lx %08lx\n", (u32)what, sum(M[0].pl[0], W / 8 * H * DEPTH), sum(M[1].pl[0], W / 8 * H * DEPTH), 0);
    for (int i = 0; i < ng; i++) {
        pr("ggels:  %ld fl %04lx bob %04lx", (u32)i, V[i].fl, B[i].fl, 0);
        pr(" old %ld,%ld draw %ld clear %ld", (u32)V[i].ox, (u32)V[i].oy, (u32)vn(V[i].draw), (u32)vn(V[i].clear));
        if (B[i].db)
            pr(" db %ld,%ld %ld save %ld", (u32)Db[i].x, (u32)Db[i].y, (u32)vn(Db[i].path), B[i].save == sv[i]);
        pr("\n", 0, 0, 0, 0);
    }
}
static void paint(int m)                /* a picture of its own in the planes */
{
    C(Gfx, -228);
    u16 *p = (u16 *)M[m].pl[0];
    for (u32 i = 0; i < W / 16 * H * DEPTH; i++)
        p[i] = (u16)rnd();
}
static void bob(int i, int x, int y, int w, int h, int d, u32 fl, int pick, int onoff, int db)
{
    struct vs *v = &V[i];
    memset(v, 0, sizeof *v), memset(&B[i], 0, sizeof B[i]), memset(&Db[i], 0, sizeof Db[i]);
    v->x = (s16)x, v->y = (s16)y, v->w = (s16)w, v->h = (s16)h, v->d = (s16)d, v->fl = (u16)fl;
    v->pick = (u8)pick, v->onoff = (u8)onoff, v->bob = &B[i];
    v->img = get((u32)(w * h * d * 2)), v->bline = get((u32)w * 2), v->mask = get((u32)(w * h * 2));
    for (int k = 0; k < w * h * d; k++)
        v->img[k] = (u16)(rnd() & rnd());
    B[i].vs = v, B[i].shadow = v->mask, B[i].save = sv[i] = get((u32)((w + 1) * h * DEPTH * 2));
    if (db)
        B[i].db = &Db[i], Db[i].buf = get((u32)((w + 1) * h * DEPTH * 2));
    C(Gfx, -126, _r[A0] = (u32)v);
    pr("ggels: masks %ld: %08lx %08lx\n", (u32)i, sum(v->mask, (u32)(w * h * 2)), sum(v->bline, (u32)w * 2), 0);
}
static void begin(void)
{
    used = W / 8 * H * DEPTH * 2;
    memset(&G, 0, sizeof G), memset(&hd, 0x11, sizeof hd), memset(&tl, 0x11, sizeof tl), memset(coll, 0, sizeof coll);
    G.coll = coll, coll[0] = (void *)1;
    C(Gfx, -120, _r[A0] = (u32)&hd, _r[A1] = (u32)&tl, _r[A2] = (u32)&G);
    rp[5] = (u32)&G;                    /* rp_GelsInfo */
    rp[1] = (u32)&M[0];
    ((u8 *)rp)[24] = 0xFF;
    paint(0), paint(1);
    ng = 0;
}
static void sort(void) { C(Gfx, -150, _r[A1] = (u32)rp); }
static u8 vp[40];
static void draw(void) { C(Gfx, -114, _r[A1] = (u32)rp, _r[A0] = (u32)vp); }
static void add(int i) { C(Gfx, -96, _r[A0] = (u32)&B[i], _r[A1] = (u32)rp); }
static void onhit(int n, u32 a, u32 b) { pr("ggels: hit %ld: %ld %ld\n", (u32)n, (u32)vn((void *)a), n ? (u32)vn((void *)b) : b & 0xFFFF, 0); }
static s32 hit0(u32 a, u32 b) { return onhit(0, a, b), 0; }
static s32 hit1(u32 a, u32 b) { return onhit(1, a, b), 0; }
static s32 hit3(u32 a, u32 b) { return onhit(3, a, b), 0; }
static void anob(struct ob *o) { pr("ggels: ob at %ld,%ld clock %ld\n", (u32)o->x, (u32)o->y, (u32)o->clock, 0); }
static struct comp K[4];
static void ancomp(struct comp *c) { pr("ggels: comp %ld timer %ld\n", (u32)(c - K), (u32)c->timer, 0, 0); }

static void t_lists(void)
{
    begin();
    pr("ggels: init %ld %ld %04lx %04lx", (u32)hd.y, (u32)hd.x, hd.fl, tl.fl);
    pr(" %ld %ld coll %ld\n", (u32)tl.y, (u32)tl.x, (u32)coll[0], 0);
    static const s16 at[NG][2] = { { 30, 20 }, { 10, 40 }, { 30, 20 }, { 50, 5 }, { 10, 20 }, { 30, 20 } };
    ng = NG;
    for (int i = 0; i < NG; i++) {
        bob(i, at[i][0], at[i][1], 1, 4, DEPTH, 6 | (i == 1 ? 0xFF00 : 0), 7, 0, 0);
        if (i == 1)
            B[i].fl = 0xFF00;
        add(i), list("add");
    }
    state("added");
    V[3].y = 50, V[1].y = -5, V[5].x = 29;
    sort(), list("sort");
    C(Gfx, -138, _r[A0] = (u32)&V[2]), list("RemVSprite");
}
/* one bob of each kind, moved, over the edges */
static void t_kinds(void)
{
    static const u8 fl[] = { 0, 2, 4, 6 };
    for (int k = 0; k < 10; k++) {      /* (8, 9: more planes picked than the picture has; fewer than it has. From 4 on with
                                         * OVERLAY: without, 3.2.1 puts an unpicked plane's shadow at the word before its place) */
        begin();
        ng = 1;
        bob(0, 20, 10, 2, 9, k < 4 ? DEPTH : 2, fl[k & 3] | (k < 4 ? 0u : 4u), k < 4 || k == 8 ? 7 : k == 9 ? 4 : 5, k < 4 ? 0 : k == 9 ? 3 : 2, 0);
        add(0), sort(), draw(), state("kind");
        V[0].x = 27, V[0].y = 14, sort(), draw(), state("moved");
        V[0].x = -9, V[0].y = -3, sort(), draw(), state("corner");
        V[0].x = 85, V[0].y = 60, sort(), draw(), state("corner 2");
        V[0].x = 200, sort(), draw(), state("outside");
        V[0].x = 40, V[0].y = 30, B[0].fl |= 1, sort(), draw(), state("SAVEBOB");
        V[0].x = 45, sort(), draw(), state("SAVEBOB 2");
        B[0].fl |= 0x400, sort(), draw(), state("BOBSAWAY"), list("gone");
    }
}
/* overlapping ones, their order, Before and After, removed at once */
static void t_order(int db, int once)
{
    begin();
    ng = 4;
    for (int i = 0; i < 4; i++)
        bob(i, 20 + 5 * i, 10 + 3 * (i ^ 1), 1 + (i & 1), 12, DEPTH, 6, 7, 0, db), add(i);
    for (int f = 0; f < 6; f++) {
        if (f == 2)
            B[0].before = &B[2], B[2].after = &B[0], B[2].before = &B[1], B[1].after = &B[2];
        for (int i = 0; i < 4; i++)
            V[i].x += (s16)(i + 1), V[i].y += (s16)(2 - i);
        if (db)
            rp[1] = (u32)&M[f & 1];
        sort(), draw(), state("frame");
    }
    if (db)
        rp[1] = (u32)&M[0];
    C(Gfx, -132, _r[A0] = (u32)&B[1], _r[A1] = (u32)rp, _r[A2] = (u32)vp);
    state("RemIBob"), list("RemIBob");
    if (once) {                         /* one with others drawn over it */
        C(Gfx, -132, _r[A0] = (u32)&B[0], _r[A1] = (u32)rp, _r[A2] = (u32)vp);
        state("RemIBob 0"), list("RemIBob 0");
    }
    B[0].before = B[2].after = B[2].before = B[1].after = 0;
    B[3].fl |= 0x400;
    for (int f = 0; f < 3; f++) {
        if (db)
            rp[1] = (u32)&M[f & 1];
        sort(), draw(), state("frame"), list("frame");
    }
}
static void t_hits(void)
{
    begin();
    ng = 4;
    C(Gfx, -144, _r[D0] = 0, _r[A0] = (u32)hit0, _r[A1] = (u32)&G);
    C(Gfx, -144, _r[D0] = 1, _r[A0] = (u32)hit1, _r[A1] = (u32)&G);
    C(Gfx, -144, _r[D0] = 3, _r[A0] = (u32)hit3, _r[A1] = (u32)&G);
    pr("ggels: coll %ld %ld %ld %ld\n", coll[0] == (void *)hit0, coll[1] == (void *)hit1, coll[3] == (void *)hit3, (u32)coll[2]);
    G.l = 5, G.r = 80, G.t = 4, G.b = 50;
    for (int i = 0; i < 4; i++) {
        bob(i, 20 + 9 * i, 20 + 2 * i, 1 + (i == 2), 8, DEPTH, 6, 7, 0, 0);
        V[i].me = (u16)(i & 1 ? 0xA : 2), V[i].hit = (u16)(i & 1 ? 0xB : 9), add(i);
    }
    for (int f = 0; f < 24; f++) {
        for (int i = 0; i < 4; i++)
            V[i].x = (s16)((s32)(rnd() % 90) - 4), V[i].y = (s16)((s32)(rnd() % 56) - 4);
        sort();
        for (int i = 0; i < 4; i++)
            pr("ggels: %ld at %ld,%ld\n", (u32)i, (u32)V[i].x, (u32)V[i].y, 0);
        C(Gfx, -108, _r[A1] = (u32)rp);
    }
}
static struct ob O;
static struct ob *key;
static void obstate(void)
{
    pr("ggels: ob %ld,%ld old %ld,%ld", (u32)O.x, (u32)O.y, (u32)O.ox, (u32)O.oy);
    pr(" vel %ld,%ld clock %ld head %ld\n", (u32)O.xv, (u32)O.yv, (u32)O.clock, (u32)(O.head - K));
    for (int i = 0; i < 4; i++) {
        pr("ggels:  comp %ld timer %ld next %ld prev %ld", (u32)i, (u32)K[i].timer, K[i].next ? (u32)(K[i].next - K) : -1u, K[i].prev ? (u32)(K[i].prev - K) : -1u);
        pr(" before %ld after %ld", B[i].before ? (u32)(B[i].before - B) : -1u, B[i].after ? (u32)(B[i].after - B) : -1u, 0, 0);
        pr(" at %ld,%ld\n", (u32)V[i].x, (u32)V[i].y, 0, 0);
    }
}
/* an AnimOb: a sequence of three and one of one */
static void t_anim(int db)
{
    begin();
    ng = 4;
    memset(&O, 0, sizeof O), memset(K, 0, sizeof K);
    key = 0;
    for (int i = 0; i < 4; i++) {
        bob(i, 0, 0, 1, 7, DEPTH, 6, 7, 0, db);
        B[i].fl = 2, B[i].comp = &K[i], K[i].bob = &B[i], K[i].ob = &O, K[i].set = (s16)(i == 3 ? 0 : i + 1);
        K[i].xt = (s16)((i * 3) << 6), K[i].yt = (s16)((i * 2) << 6 | 32), K[i].fn = ancomp;
        if (i < 3)
            K[i].nseq = &K[(i + 1) % 3], K[i].pseq = &K[(i + 2) % 3];
    }
    K[2].fl = 1;                        /* RINGTRIGGER */
    K[0].next = &K[3], K[3].prev = &K[0], B[0].before = &B[3], B[3].after = &B[0];
    O.head = &K[0], O.x = 20 << 6, O.y = 15 << 6, O.xv = 40, O.yv = -20, O.xa = 5, O.ya = 7, O.rx = 3 << 6, O.ry = 1 << 6, O.fn = anob;
    O.clock = 77, O.ox = 3;
    C(Gfx, -156, _r[A0] = (u32)&O, _r[A1] = (u32)&key, _r[A2] = (u32)rp);
    pr("ggels: key %ld %ld %ld\n", key == &O, (u32)O.next, (u32)O.prev, 0);
    list("AddAnimOb"), obstate();
    for (int f = 0; f < 9; f++) {
        if (db)
            rp[1] = (u32)&M[f & 1];
        C(Gfx, -162, _r[A0] = (u32)&key, _r[A1] = (u32)rp);
        list("Animate"), obstate(), sort(), draw(), state("frame"), list("drawn");
    }
}
static void t_buffers(void)
{
    begin();
    memset(&O, 0, sizeof O), memset(K, 0, sizeof K);
    for (int i = 0; i < 2; i++) {
        bob(i, 0, 0, 2, 5, DEPTH, 6, 7, 0, 0);
        V[i].bline = V[i].mask = B[i].save = B[i].shadow = 0;
        K[i].bob = &B[i], K[i].ob = &O, K[i].nseq = K[i].pseq = &K[!i];
    }
    O.head = &K[0];
    for (int db = 0; db < 2; db++) {
        u32 r = C(Gfx, -168, _r[A0] = (u32)&O, _r[A1] = (u32)rp, _r[D0] = (u32)db);
        int all = 1;
        for (int i = 0; i < 2; i++)
            all &= V[i].bline && V[i].mask && B[i].save && B[i].shadow == V[i].mask && (db ? B[i].db && B[i].db->buf : !B[i].db);
        pr("ggels: buffers %ld %ld\n", r & 0xFFFF ? 1 : 0, (u32)all, 0, 0);
        C(Gfx, -174, _r[A0] = (u32)&O);
        if (!db) {                      /* a VSprite: its two words of a line together */
            V[0].fl = 1, V[0].w = 1, V[0].d = 2;
            C(Gfx, -126, _r[A0] = (u32)&V[0]);
            pr("ggels: VSprite's masks %08lx %08lx\n", sum(V[0].mask, 10), sum(V[0].bline, 2), 0, 0);
            V[0].fl = 6, V[0].w = 2, V[0].d = DEPTH;
            C(Gfx, -126, _r[A0] = (u32)&V[0]);
        }
        pr("ggels: InitGMasks %08lx %08lx\n", sum(V[0].mask, 20), sum(V[1].bline, 4), 0, 0);
        C(Gfx, -600, _r[A0] = (u32)&O, _r[A1] = (u32)rp, _r[D0] = (u32)db);
        for (int i = 0; i < 2; i++)
            V[i].bline = V[i].mask = B[i].save = B[i].shadow = 0, B[i].db = 0;
    }
}
int gmain(void)
{
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));
    Dos = (void *)C(Sys, -552, _r[A1] = (u32)"dos.library");
    Gfx = (void *)C(Sys, -552, _r[A1] = (u32)"graphics.library");
    chip = (u8 *)C(Sys, -198, _r[D0] = 32768, _r[D1] = 0x10002);
    if (!Dos || !Gfx || !chip)
        return 20;
    C(Gfx, -198, _r[A1] = (u32)rp);     /* InitRastPort */
    for (int m = 0; m < 2; m++) {
        C(Gfx, -390, _r[A0] = (u32)&M[m], _r[D0] = DEPTH, _r[D1] = W, _r[D2] = H);
        for (int p = 0; p < DEPTH; p++)
            M[m].pl[p] = chip + (m * DEPTH + p) * W / 8 * H;
    }
    const char *arg = (const char *)C(Dos, -534);       /* GetArgStr */
    summing = arg && arg[0] == 's';
    seed = 1985;
    t_lists();
    t_kinds();
    t_order(0, 0);
    t_order(1, 0);
    t_order(0, 1);
    t_order(1, 1);
    t_hits();
    t_anim(0);
    t_anim(1);
    t_buffers();
    C(Gfx, -228);
    C(Sys, -210, _r[A1] = (u32)chip, _r[D0] = 32768);
    pr("ggels: end\n", 0, 0, 0, 0);
    if (summing)
        summing = 0, pr("ggels-sum: %08lx\n", fnv, 0, 0, 0);
    return 0;
}
