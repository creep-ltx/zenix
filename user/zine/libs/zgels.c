/* SPDX-License-Identifier: GPL-2.0-only */
/* zgels.library (DESIGN D57, docs/d57-zine-guest.md 23.24): graphics.library's GELs for guests: Bobs, VSprites, their
 * collisions, AnimObs. A private library of the guest runtime, loaded at the first such call (guest.c gl_glvo). How the calls
 * behave: the RKRM Libraries' chapter "Graphics Sprites, Bobs and Animation", and what the test program ggels saw on 3.2.1
 * (tools/tests/zine/ggels.txt). The structs are the NDK's graphics/gels.h, the names shortened. */
#include "zlib.h"
#include "../zgels.h"
struct bob;
struct comp;
struct vs { struct vs *next, *prev, *draw, *clear; s16 oy, ox; u16 fl; s16 y, x, h, w, d; u16 me, hit; u16 *img, *bline, *mask, *col;
            struct bob *bob; u8 pick, onoff; };
struct dbuf { s16 y, x; struct vs *path; u16 *buf; };
struct bob { u16 fl; u16 *save, *shadow; struct bob *before, *after; struct vs *vs; struct comp *comp; struct dbuf *db; };
struct ob { struct ob *next, *prev; s32 clock; s16 oy, ox, y, x, yv, xv, ya, xa, ry, rx; void (*fn)(struct ob *); struct comp *head; };
struct comp { u16 fl; s16 timer, set; struct comp *next, *prev, *nseq, *pseq; void (*fn)(struct comp *); s16 yt, xt; struct ob *ob; struct bob *bob; };
struct gi { u8 rsrvd, fl; struct vs *head, *tail; s16 *nextline; u16 **lastcol; void **coll; s16 l, r, t, b; };
struct bm { u16 bpr, rows; u8 fl, depth; u16 pad; const void *pl[8]; };
enum { VSPRITE = 1, SAVEBACK = 2, OVERLAY = 4, BACKSAVED = 0x100, GELGONE = 0x400 };
enum { SAVEBOB = 1, BWAITING = 0x100, BDRAWN = 0x200, BOBSAWAY = 0x400, BOBNIX = 0x800, SAVEPRESERVE = 0x1000, OUTSTEP = 0x2000 };
#define FAR (-32767)
static const struct zgels_rt *rt;
static u32 G(s32 lvo, u32 *r) { return zl_call(rt->gfx, lvo, r); }
void *memset(void *d, int c, unsigned long n);     /* zlibc.c */
static struct gi *info(const u8 *rp) { return rp ? (struct gi *)P32(rp, 20) : 0; }
static u32 rpdepth(const u8 *rp) { const u8 *b = (const u8 *)P32(rp, 4); return b ? P8(b, 5) : 0; }
static int before(const struct vs *a, const struct vs *b) { return a->y < b->y || (a->y == b->y && a->x < b->x); }

u32 c_zgels_setup(const struct zgels_rt *r)
{
    if (!r || r->abi != ZGELS_ABI)
        return 0;
    rt = r;
    return 1;
}
/* ---- the list, by y, then x, between two dummies ---- */
void c_InitGels(struct vs *h, struct vs *t, struct gi *g)
{
    h->next = t, h->prev = 0, h->y = h->x = FAR;
    t->prev = h, t->next = 0, t->y = t->x = 32767;
    g->head = h, g->tail = t;
    if (g->coll)
        g->coll[0] = 0;
}
static void insert(struct gi *g, struct vs *v)          /* before those at the same place */
{
    struct vs *p = g->head->next;
    while (p && p != g->tail && before(p, v))
        p = p->next;
    if (!p)
        return;
    v->next = p, v->prev = p->prev;
    p->prev->next = v, p->prev = v;
}
void c_AddVSprite(struct vs *v, const u8 *rp)
{
    struct gi *g = info(rp);
    if (!g || !g->head)
        return;
    v->fl &= 0xFF, v->oy = v->y, v->ox = v->x;
    insert(g, v);
}
void c_AddBob(struct bob *b, const u8 *rp) { b->fl &= 0xFF, c_AddVSprite(b->vs, rp); }
void c_RemVSprite(struct vs *v)
{
    if (v->prev)
        v->prev->next = v->next;
    if (v->next)
        v->next->prev = v->prev;
}
void c_SortGList(const u8 *rp)          /* (nearly sorted always: those at the same place keep their order) */
{
    struct gi *g = info(rp);
    if (!g || !g->head)
        return;
    for (struct vs *v = g->head->next, *n; v && v != g->tail; v = n) {
        struct vs *p = v->prev;
        n = v->next;
        if (p == g->head || !before(v, p))
            continue;
        while (p != g->head && before(v, p))
            p = p->prev;
        c_RemVSprite(v);
        v->prev = p, v->next = p->next, p->next->prev = v, p->next = v;
    }
}

/* ---- masks ---- */
void c_InitMasks(struct vs *v)
{
    u32 w = (u32)v->w, h = (u32)v->h, n = w * h;
    int spr = v->fl & VSPRITE, d = v->d;
    if (v->bline)
        memset(v->bline, 0, w * 2);
    for (u32 i = 0, x = 0; i < n; i++) {
        u16 m = 0;
        if (spr)
            for (int k = 0; k < d; k++)
                m |= v->img[i * (u32)d + (u32)k];
        else
            for (int k = 0; k < d; k++)
                m |= v->img[i + (u32)k * n];
        if (v->mask)
            v->mask[i] = m;
        if (v->bline)                   /* (3.2 takes the image's first Width * Height words, no more: a Bob's first plane) */
            v->bline[x] |= v->img[i];
        if (++x == w)
            x = 0;
    }
}
/* every component of every sequence of an AnimOb */
static int each(struct ob *o, int (*f)(struct comp *, u32, int), u32 depth, int db)
{
    int ok = 1;
    for (struct comp *c = o->head; c; c = c->next) {
        struct comp *q = c;
        do
            ok &= f(q, depth, db), q = q->nseq;
        while (q && q != c);
    }
    return ok;
}
static int gmask(struct comp *c, u32 depth, int db) { (void)depth, (void)db; c_InitMasks(c->bob->vs); return 1; }
void c_InitGMasks(struct ob *o) { each(o, gmask, 0, 0); }
static u32 chip(u32 n) { return AllocVec(n, 2 | MEMF_CLEAR); }
static int getbuf(struct comp *c, u32 depth, int db)
{
    struct bob *b = c->bob;
    struct vs *v = b->vs;
    u32 w = (u32)v->w * 2, n = w * (u32)v->h;
    b->save = (u16 *)chip(n * depth), v->bline = (u16 *)chip(w), v->mask = b->shadow = (u16 *)chip(n);
    if (!db)
        return b->save && v->bline && v->mask;
    if ((b->db = (struct dbuf *)AllocVec(sizeof *b->db, MEMF_PUBLIC | MEMF_CLEAR)))
        b->db->buf = (u16 *)chip(n * depth);
    return b->save && v->bline && v->mask && b->db && b->db->buf;
}
static int freebuf(struct comp *c, u32 depth, int db)
{
    struct bob *b = c->bob;
    struct vs *v = b->vs;
    (void)depth;
    if (db && b->db)
        FreeVec(b->db->buf), FreeVec(b->db), b->db = 0;
    FreeVec(b->save), FreeVec(v->bline), FreeVec(v->mask);
    b->save = v->bline = v->mask = b->shadow = 0;
    return 1;
}
u32 c_GetGBuffers(struct ob *o, const u8 *rp, u16 db) { return each(o, getbuf, rpdepth(rp), db != 0) ? 0xFFFFFFFFu : 0; }
void c_FreeGBuffers(struct ob *o, const u8 *rp, u16 db) { each(o, freebuf, rpdepth(rp), db != 0); }

/* ---- drawing ---- */
static void bitmap(struct bm *m, const struct vs *v, u32 depth, const u16 *p)
{
    memset(m, 0, sizeof *m);
    m->bpr = (u16)(v->w * 2), m->rows = (u16)v->h, m->depth = (u8)depth;
    for (u32 i = 0; i < depth && i < 8 && p; i++)
        m->pl[i] = p + i * (u32)v->w * (u32)v->h;
}
/* the picture under a bob kept (to 1) or put back, w x h whole words, its planes one after the other */
static void under(u8 *rp, const struct vs *v, const u16 *buf, int x, int y, int keep)
{
    static u8 srp[100];
    struct bm m;
    if (!buf)
        return;
    bitmap(&m, v, rpdepth(rp), buf);
    u32 r[14] = { [D(4)] = (u32)v->w * 16, [D(5)] = (u32)v->h, [D(6)] = 0xC0 };
    if (keep) {
        u32 q[14] = { [A(1)] = (u32)srp };
        G(-198, q);                     /* InitRastPort */
        P32(srp, 4) = (u32)&m;
        r[A(0)] = (u32)rp, r[D(0)] = (u32)x, r[D(1)] = (u32)y, r[A(1)] = (u32)srp;
        G(-552, r);                     /* ClipBlit */
    } else {
        r[A(0)] = (u32)&m, r[A(1)] = (u32)rp, r[D(2)] = (u32)x, r[D(3)] = (u32)y;
        G(-606, r);                     /* BltBitMapRastPort */
    }
}
static u32 bm_width(const u8 *b) { u32 r[14] = { [A(0)] = (u32)b, [D(1)] = 8 }; return G(-960, r); }    /* GetBitMapAttr(BMA_WIDTH) */
static int outside(const u8 *rp, const struct vs *v)
{
    const u8 *l = (const u8 *)P32(rp, 0), *b = (const u8 *)P32(rp, 4);
    int w = l ? (s16)P16(l, 20) - (s16)P16(l, 16) + 1 : (int)bm_width(b), h = l ? (s16)P16(l, 22) - (s16)P16(l, 18) + 1 : P16(b, 2);
    return v->x >= w || v->y >= h || v->x + v->w * 16 <= 0 || v->y + v->h <= 0;
}
/* a picked plane has the picture's next one; the others are set or cleared where the shadow is, with OVERLAY and without */
static void image(u8 *rp, const struct vs *v)
{
    struct bm m;
    u32 depth = rpdepth(rp), n = (u32)v->w * (u32)v->h, k = 0;
    const u16 *sh = v->bob->shadow;
    u8 all = (u8)((1u << depth) - 1), was = P8(rp, 24), whole = v->fl & OVERLAY ? 0 : v->pick & all;
    bitmap(&m, v, depth, 0);
    for (u32 i = 0; i < depth && i < 8; i++)
        m.pl[i] = v->pick >> i & 1 ? v->img + n * k++ : v->onoff >> i & 1 ? sh : 0;
    for (int pass = 0; pass < 2; pass++) {
        u8 to = pass ? (u8)(all & ~whole) : whole;      /* (rp_Mask: the planes this blit is for) */
        if (!(to & was) || (pass && !sh))
            continue;
        P8(rp, 24) = was & to;
        u32 r[14] = { [A(0)] = (u32)&m, [A(1)] = (u32)rp, [D(2)] = (u32)v->x, [D(3)] = (u32)v->y, [D(4)] = (u32)v->w * 16,
                      [D(5)] = (u32)v->h, [D(6)] = pass ? 0xE0 : 0xC0, [A(2)] = pass ? (u32)sh : 0 };
        G(pass ? -636 : -606, r);       /* BltMaskBitMapRastPort, BltBitMapRastPort */
    }
    P8(rp, 24) = was;
}
/* the pictures under them put back, the last drawn first, down to stop's (0: all). ClearPath says who was drawn after whom; a
 * gel taken off the list since leaves a gap in it: its own ClearPath leads over it */
static int isbob(const struct vs *v) { return v->bob && !(v->fl & VSPRITE); }
static int waits(const struct gi *g, const struct vs *p)        /* one drawn after p's drawer is not put back yet */
{
    for (int i = 0; i < 64; i++, p = p->clear) {
        u32 r[14] = { [A(1)] = (u32)p };
        if (!p || p == g->tail || ((u32)p & 1) || !zl_call(zl_sys, -534, r))    /* (TypeOfMem: freed since) */
            return 0;
        for (const struct vs *v = g->head->next; v && v != g->tail; v = v->next)
            if (v == p) {
                if (isbob(v) && (v->fl & BACKSAVED) && !(v->bob->fl & BDRAWN))
                    return 1;
                break;
            }
    }
    return 0;
}
static void unclear(u8 *rp, struct gi *g, const struct vs *stop)
{
    struct vs *v, *f = 0;
    for (const struct vs *cur = g->tail; ; cur = f) {
        f = 0;
        for (v = g->head->next; v && v != g->tail; v = v->next)
            if (v->clear == cur && isbob(v) && !(v->bob->fl & BDRAWN) && (!f || (v->fl & BACKSAVED))) {
                f = v;
                if (v->fl & BACKSAVED)
                    break;
            }
        for (v = g->head->next; !f && v && v != g->tail; v = v->next)
            if (isbob(v) && (v->fl & BACKSAVED) && !(v->bob->fl & BDRAWN) && !waits(g, v->clear))
                f = v;
        if (!f)
            break;
        f->bob->fl |= BDRAWN;
        if (f->fl & BACKSAVED) {
            f->fl &= (u16)~BACKSAVED;
            if (!(f->bob->fl & SAVEBOB))
                under(rp, f, f->bob->save, f->ox, f->oy, 0);
        }
        if (f == stop)
            break;
    }
    for (v = g->head->next; v && v != g->tail; v = v->next)
        if (isbob(v))
            v->bob->fl &= (u16)~BDRAWN;
}
static struct vs **path;                /* where the next one drawn is linked */
static void draw1(u8 *rp, struct vs *v)
{
    v->bob->fl |= BDRAWN;
    *path = v, path = &v->draw;
    v->fl &= (u16)~GELGONE;
    if (outside(rp, v)) {
        v->fl |= GELGONE;
        return;
    }
    if ((v->fl & SAVEBACK) && v->bob->save)
        under(rp, v, v->bob->save, v->x, v->y, 1), v->fl |= BACKSAVED;
    image(rp, v);
}
/* the end of a draw: where each is now. A double-buffered bob has all of it twice (its place, SaveBuffer, ClearPath and
 * BACKSAVED; the other buffer's in its DBufPacket and SAVEPRESERVE), and the two change places: the next draw is into the other */
static void keep(struct vs *v)
{
    struct bob *b = v->bob;
    struct dbuf *q = b->db;
    if (!q) {
        v->oy = v->y, v->ox = v->x, v->clear = v->draw;
        return;
    }
    u16 *s = b->save, f = v->fl & BACKSAVED;
    v->oy = q->y, v->ox = q->x, q->y = v->y, q->x = v->x;
    v->clear = q->path, q->path = v->draw;
    b->save = q->buf, q->buf = s;
    v->fl = (u16)((v->fl & ~BACKSAVED) | (b->fl & SAVEPRESERVE ? BACKSAVED : 0));
    b->fl = (u16)((b->fl & ~SAVEPRESERVE) | (f ? SAVEPRESERVE : 0));
}
void c_DrawGList(u8 *rp, u8 *vp)
{
    struct gi *g = info(rp);
    struct vs *v, *n, *spr[ZGELS_VS], *first = 0;
    u32 ns = 0;
    if (!g || !g->head || !P32(rp, 4))
        return;
    unclear(rp, g, 0);
    for (v = g->head->next; v && v != g->tail; v = n) {
        n = v->next;
        if (v->fl & VSPRITE) {
            if (ns < ZGELS_VS)
                spr[ns++] = v;
            v->oy = v->y, v->ox = v->x;
        } else if (v->bob && (v->bob->fl & BOBSAWAY)) {
            if (v->bob->db && !(v->bob->fl & OUTSTEP))
                v->bob->fl |= OUTSTEP;  /* (the other buffer still has it) */
            else
                v->bob->fl |= BOBNIX, c_RemVSprite(v);
        }
    }
    path = &first;
    for (int pass = 0; pass < 2; pass++)        /* (the second: those whose After never comes) */
        for (v = g->head->next; v && v != g->tail; v = v->next) {
            if (!isbob(v))
                continue;
            for (struct bob *b = v->bob; b && b->vs && !(b->fl & (BDRAWN | BOBSAWAY)); b = b->before) {
                if (!pass && b->after && !(b->after->fl & BDRAWN)) {
                    b->fl |= BWAITING;
                    break;
                }
                draw1(rp, b->vs);
            }
        }
    *path = g->tail, g->head->draw = first;
    for (v = g->head->next; v && v != g->tail; v = v->next)
        if (isbob(v))
            v->bob->fl &= (u16)~(BWAITING | BDRAWN), keep(v);
    if (rt->vsprites)
        rt->vsprites(vp, (unsigned char **)spr, ns);
}
void c_RemIBob(struct bob *b, u8 *rp, u8 *vp)
{
    struct gi *g = info(rp);
    (void)vp;
    if (g && g->head && P32(rp, 4) && (b->vs->fl & BACKSAVED)) {
        b->vs->fl &= (u16)~BACKSAVED;
        under(rp, b->vs, b->save, b->vs->ox, b->vs->oy, 0);
    }
    c_RemVSprite(b->vs);
    b->fl |= BOBNIX;
}

/* ---- collisions ---- */
void c_SetCollision(u32 n, void *fn, struct gi *g)
{
    if (g && g->coll && n < 16)
        g->coll[n] = fn;
}
static void hit(void *fn, const struct vs *a, u32 b)    /* (the arguments on the stack, as C has them) */
{
    if (fn)
        ((s32 (*)(const struct vs *, u32))fn)(a, b);
}
static u32 bits(const u16 *p, int w, int x)     /* 16 pixels of a line w words long, from its x on (outside: 0) */
{
    int i = x >> 4, s = x & 15;
    u32 a = i >= 0 && i < w ? p[i] : 0, b = i + 1 >= 0 && i + 1 < w ? p[i + 1] : 0;
    return ((a << 16 | b) << s) >> 16;
}
/* a not below b. One that comes in from the left with its last word only is not seen: so it is on 3.2.1, and the programs know
 * no other */
static int touch(const struct vs *a, const struct vs *b)
{
    int dx = a->x - b->x;
    if (b->y >= a->y + a->h || dx > (b->w - 1) * 16 || -dx >= a->w * 16 || !a->mask || !b->mask)
        return 0;
    for (int y = b->y; y < b->y + b->h && y < a->y + a->h; y++) {
        const u16 *p = a->mask + (y - a->y) * a->w, *q = b->mask + (y - b->y) * b->w;
        for (int i = 0; i < a->w; i++)
            if (p[i] & bits(q, b->w, dx + i * 16))
                return 1;
    }
    return 0;
}
static u32 edges(const struct gi *g, const struct vs *v)
{
    int l = v->w * 16, r = -1;
    for (int x = 0; v->bline && x < v->w * 16; x++)
        if (v->bline[x >> 4] >> (15 - (x & 15)) & 1)
            r = x, l = l > x ? x : l;
    u32 f = (v->y < g->t ? 1u : 0) | (v->y + v->h - 1 > g->b ? 2u : 0);
    if (r >= 0)
        f |= (v->x + l < g->l ? 4u : 0) | (v->x + r > g->r ? 8u : 0);
    return f;
}
void c_DoCollision(const u8 *rp)
{
    struct gi *g = info(rp);
    if (!g || !g->head || !g->coll)
        return;
    for (struct vs *a = g->head->next, *n; a && a != g->tail; a = n) {
        n = a->next;
        u32 f = a->hit & 1 ? edges(g, a) : 0;
        if (f)
            hit(g->coll[0], a, f);
        for (struct vs *b = a->next, *m; b && b != g->tail && b->y < a->y + a->h; b = m) {
            u32 k = (u32)(a->me & b->hit & 0xFFFE), i = 0;
            m = b->next;
            if (!k || !touch(a, b))
                continue;
            while (!(k >> i & 1))
                i++;
            hit(g->coll[i], a, (u32)b);
        }
    }
}

/* ---- AnimObs ---- */
void c_AddAnimOb(struct ob *o, struct ob **key, const u8 *rp)
{
    o->prev = 0, o->next = *key;
    if (*key)
        (*key)->prev = o;
    *key = o;
    for (struct comp *c = o->head; c; c = c->next)
        c->timer = c->set, c_AddBob(c->bob, rp);
}
/* the next of its sequence in c's place: in the object, in the drawing order and, until the draw, at its place on the screen */
static struct comp *turn(struct comp *c, const u8 *rp)
{
    struct comp *q = c->nseq;
    struct bob *b = c->bob, *t = q->bob;
    q->timer = q->set;
    q->next = c->next, q->prev = c->prev;
    if (q->next)
        q->next->prev = q;
    if (q->prev)
        q->prev->next = q;
    else
        q->ob->head = q;
    t->before = b->before, t->after = b->after;
    if (t->before)
        t->before->after = t;
    if (t->after)
        t->after->before = t;
    t->vs->y = b->vs->y, t->vs->x = b->vs->x;
    c_AddBob(t, rp);
    b->fl |= BOBSAWAY, b->vs->y = b->vs->x = FAR;
    if (q->fl & 1)                      /* RINGTRIGGER */
        q->ob->y += q->ob->ry, q->ob->x += q->ob->rx;
    return q;
}
void c_Animate(struct ob **key, const u8 *rp)
{
    for (struct ob *o = *key, *n; o; o = n) {
        n = o->next;
        o->clock++;
        o->oy = o->y, o->ox = o->x;
        o->y += o->yv, o->x += o->xv;
        o->yv += o->ya, o->xv += o->xa;
        if (o->fn)
            o->fn(o);
        for (struct comp *c = o->head; c; c = c->next) {
            if (c->timer && !--c->timer && c->nseq && c->nseq != c)
                c = turn(c, rp);
            else if (!c->timer && c->set && c->nseq == c)
                c->timer = c->set;
            if (c->fn)
                c->fn(c);
            c->bob->vs->y = (s16)((o->y + c->yt + 32) >> 6), c->bob->vs->x = (s16)((o->x + c->xt + 32) >> 6);
        }
    }
}
