/* SPDX-License-Identifier: GPL-2.0-only */
/* displayd's drawing (DESIGN D38 3.2, 6.3): bitmaps of interleaved planes in chip RAM, filled, inverted and copied by
 * the blitter while the console is shown (use_blit) and by the CPU while it is not (the kernel has the blitter then:
 * GEV_RELEASE), text by the CPU a byte per plane as the console draws it. Rectangles and regions for the clipping.
 * Every rectangle is clipped to its bitmap here, so no order can write outside the screen or a kept copy. */
#include "dpyd.h"
#ifdef ZENITH
#include "deep.h"
#endif
#include "fb.h"
#include "../../kernel/chipsproto.h"

#define FBR(r) (&(struct fbr){ (r).x0, (r).y0, (r).x1, (r).y1 })   /* displayd's rectangle as fb.c's */

#define CUST(o) (*(volatile u16 *)(0xDFF000 + (o)))
#define DMACONR CUST(0x002)
#define VPOSR   CUST(0x004)
#define VHPOSR  CUST(0x006)
#define BLTCON0 CUST(0x040)
#define BLTCON1 CUST(0x042)
#define BLTAFWM CUST(0x044)
#define BLTALWM CUST(0x046)
#define BLTCPTH CUST(0x048)
#define BLTBPTH CUST(0x04C)
#define BLTDPTH CUST(0x054)
#define BLTSIZE CUST(0x058)
#define BLTCMOD CUST(0x060)
#define BLTBMOD CUST(0x062)
#define BLTDMOD CUST(0x066)
#define BLTADAT CUST(0x074)

struct bm scr;
int use_blit;
u32 nblits, npix, nglyphs, ncopies;              /* DPY_STAT's counters: blits started, pixels drawn (a rectangle once, every
                                         * plane), glyphs drawn */
u32 chip_used, chip_budget = 256u << 10;
u32 nshows, tshows, twaits, nlate;
#ifdef ZENITH
u32 npush, npushr;                      /* (D70 29) pixels and rectangles pushed onto the card */
#endif

/* DESIGN D69 (docs/d69-checked-chips.md 6): with full memory protection the kernel's checked grab: no register page,
 * each blit a record handed to the kernel (CON_BLIT), queued and sent UBLIT_MAX at a time or at blit_idle, which every
 * drawing by the CPU and every wait for the beam calls first; the beam read through the kernel too */
int chk_chips;
volatile u32 blit_busy;                 /* D139 3: named to the kernel at the grab */
u32 ncopw;
static void bptr(u32 reg, const void *p)
{
    CUST(reg) = (u16)((u32)p >> 16);
    CUST(reg + 2) = (u16)(u32)p;
}
static struct ublit bq[UBLIT_MAX];
static int nbq;
static int bq_out;                      /* records sent since the last wait: the blitter may still run them */
static void bq_send(int wait)
{
    if (!nbq && (!wait || !bq_out))
        return;                         /* (nothing queued, nothing out: no call) */
    bq_out = !wait;
#ifdef DPY_DEBUG_BLIT
    static u32 ncalls, nrec, nwait, tw, tn;
    ncalls++; nrec += (u32)nbq; nwait += wait != 0;
    if (!(ncalls % 500)) dprintf(2, "blitdbg calls %u recs %u waits %u copw %u tw %u tn %u\n", ncalls, nrec, nwait, ncopw, tw, tn);
    u32 t0 = sys_hrtime();
#endif
    int r = sys_conblit(gfd, bq, (u32)nbq | (wait ? CONB_WAIT : 0));
#ifdef DPY_DEBUG_BLIT
    if (wait) tw += sys_hrtime() - t0; else tn += sys_hrtime() - t0;
#endif
    static int said;
    if (r < 0 && !said++) {
        dprintf(2, "displayd: the kernel refused a blit (%s): drawing goes on\n", zwhy("refused"));
#ifdef DPY_DEBUG_BLIT
        for (int i = 0; i < nbq; i++)
            dprintf(2, "  con %x %x a %x b %x c %x d %x mod %d %d %d %d size %x\n", bq[i].con0, bq[i].con1, bq[i].apt,
                    bq[i].bpt, bq[i].cpt, bq[i].dpt, bq[i].amod, bq[i].bmod, bq[i].cmod, bq[i].dmod, bq[i].size);
#endif
    }
    nbq = 0;
}
static void blit_wait_direct(void);
/* a blit for the kernel's queue (a checked grab): taller than UBLIT_AREA words in pieces */
static __attribute__((noinline)) void blit_q(const struct ublit *b)
{
    u32 w = (b->size & 63) ? (u32)(b->size & 63) : 64, h = (b->size >> 6) ? (u32)(b->size >> 6) : 1024;
    if (w * h <= UBLIT_AREA) {          /* (most: one record, no division) */
        bq[nbq++] = *b;
        if (nbq == UBLIT_MAX)
            bq_send(0);
        return;
    }
    u32 hp = UBLIT_AREA / w;
    struct ublit q = *b;
    while (h) {
        u32 k = h < hp ? h : hp;
        q.size = (u16)((k & 1023) << 6 | (w & 63));
        bq[nbq++] = q;
        if (nbq == UBLIT_MAX)
            bq_send(0);
        s32 st[4] = { (s32)k * (s32)(2 * w + q.amod), (s32)k * (s32)(2 * w + q.bmod),
                      (s32)k * (s32)(2 * w + q.cmod), (s32)k * (s32)(2 * w + q.dmod) };
        int up = (q.con1 & 2) ? -1 : 1;
        q.apt += (u32)(up * st[0]);
        q.bpt += (u32)(up * st[1]);
        q.cpt += (u32)(up * st[2]);
        q.dpt += (u32)(up * st[3]);
        h -= k;
    }
}
/* a blit: queued for the kernel (a checked grab) or written to the registers once the last one ended (inlined: the
 * record's fields are the callers' constants, so the stock A1200's path writes the registers as before) */
static inline __attribute__((always_inline)) void blit_go(const struct ublit *b)
{
    nblits++;
    if (chk_chips) {
        blit_q(b);
        return;
    }
    blit_busy = 1;                      /* D139 3: no program's blit starts from here to the start of ours */
    blit_wait_direct();
    BLTCON0 = b->con0;
    BLTCON1 = b->con1;
    BLTAFWM = b->afwm;
    BLTALWM = b->alwm;
    BLTADAT = b->adat;
    BLTCMOD = (u16)b->cmod;
    BLTDMOD = (u16)b->dmod;
    if (b->con0 & 0x0400) {
        BLTBMOD = (u16)b->bmod;
        bptr(0x04C, (const void *)b->bpt);
    }
    bptr(0x048, (const void *)b->cpt);
    bptr(0x054, (const void *)b->dpt);
    BLTSIZE = b->size;
    blit_busy = 0;
}
/* D69: what is gathered for the kernel sent now, not waited for (the main loop, before it sleeps: a request's last
 * blits never wait in our own memory for the next request) */
void blit_flush(void)
{
    if (chk_chips && nbq)
        bq_send(0);
}
/* the blitter's last blit ended (the queue sent first) */
void blit_idle(void)
{
    if (chk_chips) {
        bq_send(1);
        return;
    }
    blit_wait_direct();
}
/* D114 (docs/d111-canvas-frames.md 3.2, docs/d94-render.md section 22): the blitter's two merge passes of a
 * chunky-to-planar for 4 planes. x holds, in each of its 4 planes' lines, words the CPU packed: line s, word g holds
 * the pixels 16g + 4s .. 16g + 4s + 3, its nibble k (from the top) their bits of plane k (the pixel's own bit from the
 * nibble's top). Pass one (into y, a bitmap of the same size) swaps bytes between lines s and s + 2, pass two (back
 * into x) nibbles between lines s and s + 1: then x's line k is plane k. Each step one blit over all lines: D = A C +
 * ~A B, A a constant mask (BLTADAT), C the half kept, B the other line shifted 8 or 4 (to the left: descending); the
 * bits shifted in from a neighbouring word fall where A takes C. Eight blits a frame, queued: the blitter works while
 * the server goes on (the next frame's writes wait in blit_idle) */
void blit_c2p4(struct bm *x, struct bm *y)
{
    u32 bpr = x->bpr, st = x->stride, last = (u32)(x->h - 1) * st + bpr - 2;
    struct ublit q = { 0 };
    q.con0 = 0x07AC;                    /* B, C, D on; A from BLTADAT; D = AC + ~AB */
    q.afwm = q.alwm = 0xFFFF;
    q.bmod = q.cmod = q.dmod = (short)(st - bpr);
    q.size = (u16)((x->h & 1023) << 6 | ((bpr / 2) & 63));
    for (int pass = 0; pass < 2; pass++) {
        struct bm *s = pass ? y : x, *d = pass ? x : y;
        int sh = pass ? 4 : 8, pair = pass ? 1 : 2;
        u16 hi = pass ? 0xF0F0 : 0xFF00;
        for (int k = 0; k < 4; k++) {
            int lo = pass ? (k & 2) : (k & 1), up = lo + pair;      /* (the pair of lines this one is made from) */
            if (k == lo) {              /* the line's own upper half kept, the other's moved down */
                q.con1 = (u16)(sh << 12);
                q.adat = hi;
                q.cpt = (u32)(s->p + (u32)lo * bpr);
                q.bpt = (u32)(s->p + (u32)up * bpr);
                q.dpt = (u32)(d->p + (u32)lo * bpr);
            } else if (k == up) {       /* the other's upper half moved up, the line's own lower half kept */
                q.con1 = (u16)(sh << 12 | 2);
                q.adat = (u16)~hi;
                q.cpt = (u32)(s->p + (u32)up * bpr + last);
                q.bpt = (u32)(s->p + (u32)lo * bpr + last);
                q.dpt = (u32)(d->p + (u32)up * bpr + last);
            } else
                continue;
            blit_go(&q);
        }
    }
}

/* the blitter's busy bit, read twice (the first read may come before the blit starts); a blit of a screen takes tens
 * of milliseconds: past half a second (the E-clock) it is stuck, and drawing goes on (a rule of the project: every wait
 * on hardware has an end) */
static void blit_wait_direct(void)
{
    (void)DMACONR;
    if (!(DMACONR & 0x4000))
        return;
    u32 t0 = sys_hrtime();
    while (DMACONR & 0x4000)
        if (sys_hrtime() - t0 > 360000u) {
            dprintf(2, "displayd: the blitter did not finish in 500 ms\n");
            return;
        }
}

/* ---- rectangles and regions ---- */
int r_and(struct rect *o, const struct rect *a, const struct rect *b)
{
    o->x0 = a->x0 > b->x0 ? a->x0 : b->x0;
    o->y0 = a->y0 > b->y0 ? a->y0 : b->y0;
    o->x1 = a->x1 < b->x1 ? a->x1 : b->x1;
    o->y1 = a->y1 < b->y1 ? a->y1 : b->y1;
    return o->x0 < o->x1 && o->y0 < o->y1;
}
static int r_empty(const struct rect *r) { return r->x0 >= r->x1 || r->y0 >= r->y1; }
void rg_set(struct region *g, const struct rect *r)
{
    g->n = 0;
    g->over = 0;
    if (!r_empty(r))
        g->r[g->n++] = *r;
}
static int lost_said;
static void put(struct region *g, s16 x0, s16 y0, s16 x1, s16 y1)
{
    if (x0 >= x1 || y0 >= y1)
        return;
    if (g->n >= RMAX) {                 /* too many pieces: this one is not drawn (never more than is visible) */
        g->over = 1;                    /* and the region says so: whole() is false, a paint draws all again */
        if (!lost_said++)
            dprintf(2, "displayd: a window's visible region has more than %d pieces: some are not drawn\n", RMAX);
        return;
    }
    struct rect *o = &g->r[g->n++];
    o->x0 = x0; o->y0 = y0; o->x1 = x1; o->y1 = y1;
}
/* g minus r: each piece that meets r is cut into up to four (above, below, left, right) */
void rg_sub(struct region *g, const struct rect *r)
{
    struct region o;
    o.n = 0;
    o.over = g->over;
    for (int i = 0; i < g->n; i++) {
        struct rect a = g->r[i], c;
        if (!r_and(&c, &a, r)) {
            put(&o, a.x0, a.y0, a.x1, a.y1);
            continue;
        }
        put(&o, a.x0, a.y0, a.x1, c.y0);
        put(&o, a.x0, c.y1, a.x1, a.y1);
        put(&o, a.x0, c.y0, c.x0, c.y1);
        put(&o, c.x1, c.y0, a.x1, c.y1);
    }
    *g = o;
}
void rg_and(struct region *g, const struct rect *r)
{
    u16 k = 0;
    for (int i = 0; i < g->n; i++) {
        struct rect c;
        if (r_and(&c, &g->r[i], r))
            g->r[k++] = c;
    }
    g->n = k;
}
void rg_add(struct region *g, const struct rect *r)
{
    struct region o = { 0, 0, { { 0, 0, 0, 0 } } };
    rg_set(&o, r);
    for (int i = 0; i < g->n; i++)      /* the new rectangle's own pieces, so no pixel is in two */
        rg_sub(&o, &g->r[i]);
    for (int i = 0; i < o.n; i++)
        put(g, o.r[i].x0, o.r[i].y0, o.r[i].x1, o.r[i].y1);
    g->over |= o.over;
}

/* ---- bitmaps ---- */
static int bm_alloc2(struct bm *b, int w, int h, int depth, int clear)
{
    b->w = (u16)w;
    b->h = (u16)h;
#ifdef ZENITH
    if (depth == DEEP) {                /* D70: 4 bytes a pixel, the CPU's, fast RAM (chip_used: the kept copies' budget) */
        b->bpr = 0;
        b->depth = DEEP;
        b->stride = (u32)w * 4;
        u32 n = b->stride * (u32)h;
        if (!n || !(b->p = malloc(n + 12)))     /* (malloc's: a process has 16 regions, and Zenith keeps many pictures) */
            return b->p = 0, -ENOMEM;
        b->lead = (u8)(-(unsigned long)b->p & 12);      /* (on a cache line's boundary, as a card is: deep.c's copy32) */
        b->p += b->lead;
        memset(b->p, 0, n);
        b->kept = 1;
        chip_used += n;
        return 0;
    }
#endif
    b->bpr = (u16)(depth == CHUNKY ? w : (w + 15) / 16 * 2);
    b->depth = (u16)depth;
    b->stride = depth == CHUNKY ? (u32)w : (u32)b->bpr * depth;
    u32 n = b->stride * (u32)h;
    /* D69: with a checked grab 8 bytes before (the drag's playfield 1 names p - 8) and 8 after (a shifted copy reads
     * one word past a line's end: past the last plane's last line too) the bitmap, all displayd's own memory */
    b->lead = depth != CHUNKY && chk_chips ? 8 : 0;
    b->p = !n ? 0 : depth == CHUNKY ? sys_memalloc(n) : sys_memalloc_chip(n + 2u * b->lead);  /* D43: CPU's, fast RAM */
    if (!b->p)
        return -ENOMEM;
    memset(b->p, 0, b->lead);
    memset(b->p + b->lead + n, 0, b->lead);
    b->p += b->lead;
    if (clear)
        memset(b->p, 0, n);
    b->kept = 1;
    chip_used += n;
    return 0;
}
int bm_alloc(struct bm *b, int w, int h, int depth) { return bm_alloc2(b, w, h, depth, 1); }
/* (D125: a planar bitmap all of whose pixels are copied in at once, the copy's padding never read: not cleared first,
 * chip RAM's writes are slow) */
int bm_alloc_nz(struct bm *b, int w, int h, int depth) { return bm_alloc2(b, w, h, depth, 0); }
void bm_free(struct bm *b)
{
    if (!b->p)
        return;
#ifdef ZENITH
    if (DEEP_BM(b)) {                   /* (malloc's, bm_alloc) */
        if (b->kept)
            chip_used -= b->stride * b->h;
        free(b->p - b->lead);
        b->p = 0;
        return;
    }
#endif
    blit_idle();
    if (b->kept)
        chip_used -= b->stride * b->h;
    sys_memfree(b->p - b->lead);
    b->p = 0;
}
static int clip_bm(const struct bm *b, struct rect *r)
{
    struct rect all = { 0, 0, (s16)b->w, (s16)b->h };
    return r_and(r, r, &all);
}
static u16 fmask(int x) { return (u16)(0xFFFF >> (x & 15)); }
static u16 lmask(int x1) { return (u16)(0xFFFF << (15 - ((x1 - 1) & 15))); }

static void dirty_add(const struct rect *r);
/* minterms: A the mask (BLTADAT with the edge masks), C and D the bitmap */
#define MT_SET 0xFA
#define MT_CLR 0x0A
#define MT_INV 0x5A
/* plane `plane` of r, or with np = depth every plane at once (D69 17: an interleaved bitmap's rectangle over all its
 * planes is one block of h x depth plane lines, a plane's line bpr apart: one record instead of one a plane) */
static void blit_rect(struct bm *b, const struct rect *r, int plane, u8 mt, int np)
{
    int w0 = r->x0 >> 4, w1 = (r->x1 - 1) >> 4, W = w1 - w0 + 1, h = r->y1 - r->y0;
    if (W > 64) {                       /* BLTSIZE's width is 6 bits (0: 64 words); wider (a lifted window's bitmap with
                                         * its zero padding, D38 "Dragging with the chips") in pieces of 64 words. A
                                         * wider width spilled into the height: the owner's A1200 of 2026-11-06 showed
                                         * the uncleared padding as garbage beside a dragged window */
        struct rect a = *r;
        a.x1 = (s16)((w0 + 64) << 4);
        blit_rect(b, &a, plane, mt, np);
        a.x0 = a.x1;
        a.x1 = r->x1;
        blit_rect(b, &a, plane, mt, np);
        return;
    }
    u8 *p = b->p + (u32)r->y0 * b->stride + (u32)plane * b->bpr + (u32)w0 * 2;
    u32 step = np > 1 ? b->bpr : b->stride;     /* (a blit line: the next plane's line, or the next line's) */
    int most = 1024 / np;                       /* (BLTSIZE's 10 bits of height: whole lines a blit) */
    while (h > 0) {
        int k = h > most ? most : h;
        struct ublit q = { 0 };
        q.con0 = (u16)(0x0300 | mt);    /* C and D on, A from BLTADAT */
        q.afwm = W == 1 ? (u16)(fmask(r->x0) & lmask(r->x1)) : fmask(r->x0);
        q.alwm = W == 1 ? (u16)(fmask(r->x0) & lmask(r->x1)) : lmask(r->x1);
        q.adat = 0xFFFF;
        q.cmod = q.dmod = (short)(step - (u32)W * 2);
        q.cpt = q.dpt = (u32)p;
        q.size = (u16)(((k * np) & 1023) << 6 | (W & 63));
        blit_go(&q);
        p += (u32)k * b->stride;
        h -= k;
    }
}
/* the CPU's way: one byte at a time, its edge bits masked */
static void cpu_rect(struct bm *b, const struct rect *r, int plane, int how)  /* how: 0 clear, 1 set, 2 invert */
{
    int bx0 = r->x0 >> 3, bx1 = (r->x1 - 1) >> 3;
    u8 m0 = (u8)(0xFF >> (r->x0 & 7)), m1 = (u8)(0xFF << (7 - ((r->x1 - 1) & 7)));
    if (bx0 == bx1)
        m0 &= m1;
    for (int y = r->y0; y < r->y1; y++) {
        u8 *l = b->p + (u32)y * b->stride + (u32)plane * b->bpr;
        /* (dpy-speed: the edge bytes masked, the ones between written whole without a read - chip RAM is slow to
         * read - not each byte's mask and operation chosen again) */
        if (how != 2) {                 /* (an edge byte covered whole is written whole with the rest) */
            int a = bx0 + (m0 != 0xFF), e = bx1 + (m1 == 0xFF && bx0 != bx1);
            if (m0 != 0xFF)
                l[bx0] = how ? (u8)(l[bx0] | m0) : (u8)(l[bx0] & ~m0);
            else if (bx0 == bx1)
                l[bx0] = how ? 0xFF : 0;
            if (bx0 == bx1)
                continue;
            if (e > a)
                memset(l + a, how ? 0xFF : 0, (u32)(e - a));
            if (m1 != 0xFF)
                l[bx1] = how ? (u8)(l[bx1] | m1) : (u8)(l[bx1] & ~m1);
            continue;
        }
        l[bx0] ^= m0;
        if (bx0 == bx1)
            continue;
        for (int x = bx0 + 1; x < bx1; x++)
            l[x] = (u8)~l[x];
        l[bx1] ^= m1;
    }
}
/* who fills, the CPU or the blitter: a fast CPU writes chip RAM 32 bits at a time and is done when the text wants the
 * same pixels, where the blitter's 16 are waited for; a slow one leaves it to the blitter. Not guessed from the CPU's
 * name: both fill 4 KB here once, the best of three, and the CPU has to be clearly faster (docs/d136-bench.md 9) */
static int cpu_fills;
void fill_measure(void)
{
    static u8 done;
    struct bm t = { 0 };
    if (done || !use_blit || bm_alloc(&t, 512, 16, 4) < 0)
        return;
    done = 1;
    u32 best[2] = { ~0u, ~0u };
    struct rect r = { 0, 0, 512, 16 };
    for (int i = 0; i < 6; i++) {
        blit_idle();
        u32 t0 = sys_hrtime();
        if (i & 1)
            for (int k = 0; k < 4; k++)
                cpu_rect(&t, &r, k, 1);
        else {
            blit_rect(&t, &r, 0, MT_SET, 4);
            blit_idle();
        }
        t0 = sys_hrtime() - t0;
        if (t0 < best[i & 1])
            best[i & 1] = t0;
    }
    bm_free(&t);
    cpu_fills = best[1] * 3 < best[0] * 2;
}
void bm_fill(struct bm *b, const struct rect *rr, int pen)
{
    struct rect r = *rr;
    if (!b->p || !clip_bm(b, &r))
        return;
    if (b == &scr)
        dirty_add(&r);
    npix += (u32)(r.x1 - r.x0) * (u32)(r.y1 - r.y0);
#ifdef ZENITH
    if (DEEP_BM(b)) {
        dp_fill(DPM(b), FBR(r), pen_rgb[pen & 15]);
        return;
    }
#endif
    if (CHUNKY_BM(b)) {
        fb_fill(&(struct fbmap){ b->p, b->stride }, FBR(r), pen);
        return;
    }
    int all = (1 << b->depth) - 1, bl = use_blit && !cpu_fills;
    if (use_blit && !bl)
        blit_idle();
    if (bl && ((pen & all) == 0 || (pen & all) == all)) {
        blit_rect(b, &r, 0, pen & 1 ? MT_SET : MT_CLR, b->depth);  /* (every plane the same: one record) */
        return;
    }
    for (int k = 0; k < b->depth; k++) {
        int on = pen >> k & 1;
        if (bl)
            blit_rect(b, &r, k, on ? MT_SET : MT_CLR, 1);
        else
            cpu_rect(b, &r, k, on);
    }
}
void bm_xor(struct bm *b, const struct rect *rr, int pen)
{
    struct rect r = *rr;
    if (!b->p || !clip_bm(b, &r))
        return;
    if (b == &scr)
        dirty_add(&r);
#ifdef ZENITH
    if (DEEP_BM(b)) {                   /* D70 4.4: pen 0's colour turned into the pen's and back (white if the same) */
        dpx v = (pen_rgb[0] ^ pen_rgb[pen & 15]) & 0xFFFFFFu;
        dp_xor(DPM(b), FBR(r), v ? v : 0xFFFFFFu);
        return;
    }
#endif
    if (CHUNKY_BM(b)) {
        fb_xor(&(struct fbmap){ b->p, b->stride }, FBR(r), pen);
        return;
    }
    int all = (1 << b->depth) - 1;
    if (use_blit && (pen & all) == all) {
        blit_rect(b, &r, 0, MT_INV, b->depth);         /* (every plane: one record) */
        return;
    }
    for (int k = 0; k < b->depth; k++)
        if (pen >> k & 1) {
            if (use_blit)
                blit_rect(b, &r, k, MT_INV, 1);
            else
                cpu_rect(b, &r, k, 2);
        }
}

/* the CPU's copy of one plane's rectangle: whole bytes when both sides lie on 8-pixel columns, else pixel by pixel
 * (frames and images only: window insides lie on 8-pixel columns, D38 3.2); rows in the order an overlap needs */
static void cpu_copy(struct bm *s, int sx, int sy, struct bm *d, const struct rect *r, int plane)
{
    int w = r->x1 - r->x0, h = r->y1 - r->y0, up = d == s && r->y0 > sy;
    for (int j = 0; j < h; j++) {
        int yy = up ? h - 1 - j : j;
        const u8 *sl = s->p + (u32)(sy + yy) * s->stride + (u32)plane * s->bpr;
        u8 *dl = d->p + (u32)(r->y0 + yy) * d->stride + (u32)plane * d->bpr;
        if (!(sx & 7) && !(r->x0 & 7) && !(w & 7)) {
            memmove(dl + (r->x0 >> 3), sl + (sx >> 3), (u32)w >> 3);
            continue;
        }
        int back = d == s && r->y0 == sy && r->x0 > sx;
        /* dpy-speed: a destination byte at a time, its eight bits from the source's two bytes around them (only
         * the source's own bytes read), not a bit at a time; right to left when the row moves right onto itself */
        int q0 = r->x0 >> 3, q1 = (r->x0 + w - 1) >> 3, lo = sx >> 3, hi = (sx + w - 1) >> 3, sh = sx - r->x0;
        u8 m0 = (u8)(0xFF >> (r->x0 & 7)), m1 = (u8)(0xFF << (7 - ((r->x0 + w - 1) & 7)));
        for (int n = 0; n <= q1 - q0; n++) {
            int q = back ? q1 - n : q0 + n, sb = q * 8 + sh, i = sb >> 3;     /* (>> 3 of a negative: its floor) */
            u32 v = (u32)(i >= lo && i <= hi ? sl[i] : 0) << 8 | (i + 1 >= lo && i + 1 <= hi ? sl[i + 1] : 0);
            u8 m = (u8)((q == q0 ? m0 : 0xFF) & (q == q1 ? m1 : 0xFF)), b = (u8)(v >> (8 - (sb & 7)));
            dl[q] = (u8)((dl[q] & ~m) | (b & m));
        }
    }
}
/* the blitter's copy, ascending (shift right by s >= 0) or, for an overlap that needs it, descending with no shift:
 * A the edge masks, B the source, C and D the destination, D = AB + ~AC. Plane `plane`, or with np = depth (both
 * bitmaps that deep) every plane at once (D69 17): h x depth plane lines, B and D stepping a plane's line; the masks
 * act on each plane's line as on each line, and the bits shifted in at a line's start lie outside the first word's
 * mask, so the pixels are the same as plane by plane */
static void blit_copy(struct bm *s, int sx, int sy, struct bm *d, const struct rect *r, int plane, int desc, int np)
{
    int dw0 = r->x0 >> 4, dw1 = (r->x1 - 1) >> 4, W = dw1 - dw0 + 1, h = r->y1 - r->y0, n = h * np;
    int sh = (r->x0 & 15) - (sx & 15), sw0 = sx >> 4;
    u16 fw = W == 1 ? (u16)(fmask(r->x0) & lmask(r->x1)) : fmask(r->x0);
    u16 lw = W == 1 ? fw : lmask(r->x1);
    u32 ss = np > 1 ? s->bpr : s->stride, ds = np > 1 ? d->bpr : d->stride;     /* (a blit line's step) */
    struct ublit q = { 0 };
    q.con0 = 0x07CA;                    /* B, C, D on; A (the masks) from BLTADAT, never shifted */
    q.con1 = (u16)((sh & 15) << 12 | (desc ? 2 : 0));
    q.afwm = desc ? lw : fw;
    q.alwm = desc ? fw : lw;
    q.adat = 0xFFFF;
    q.bmod = (short)(ss - (u32)W * 2);
    q.cmod = q.dmod = (short)(ds - (u32)W * 2);
    const u8 *sp = s->p + (u32)sy * s->stride + (u32)plane * s->bpr + (u32)sw0 * 2;
    u8 *dp = d->p + (u32)r->y0 * d->stride + (u32)plane * d->bpr + (u32)dw0 * 2;
    if (desc) {
        sp += (u32)(n - 1) * ss + (u32)(W - 1) * 2;
        dp += (u32)(n - 1) * ds + (u32)(W - 1) * 2;
    }
    q.bpt = (u32)sp;
    q.cpt = q.dpt = (u32)dp;
    q.size = (u16)((n & 1023) << 6 | (W & 63));
    blit_go(&q);
}
/* every plane at once, unshifted: an interleaved bitmap's lines of all planes follow each other bpr apart, so the
 * rectangle is one block of h x depth lines. On whole words B to D only (half the bus slots of A, B, C, D); with
 * edges inside a word the edges masked (A from BLTADAT through the first and last word masks) and C kept there */
static void blit_block(struct bm *s, int sx, int sy, struct bm *d, const struct rect *r, int desc);
static void blit_whole(struct bm *s, int sx, int sy, struct bm *d, const struct rect *r, int desc)
{
    int m0 = (r->x0 + 15) & ~15, m1 = r->x1 & ~15;
    if (((r->x0 & 15) || (r->x1 & 15)) && m1 - m0 >= 32 && (s != d || sx == r->x0)) {
        /* the whole words B to D, the two edge words masked (three blits: only where none reads what another wrote -
         * another bitmap, or a move straight up or down) */
        struct rect mid = { (s16)m0, r->y0, (s16)m1, r->y1 }, le = { r->x0, r->y0, (s16)m0, r->y1 },
                    re = { (s16)m1, r->y0, r->x1, r->y1 };
        blit_block(s, sx + (m0 - r->x0), sy, d, &mid, desc);
        if (le.x1 > le.x0) blit_block(s, sx, sy, d, &le, desc);
        if (re.x1 > re.x0) blit_block(s, sx + (m1 - r->x0), sy, d, &re, desc);
        return;
    }
    blit_block(s, sx, sy, d, r, desc);
}
static void blit_block1(struct bm *s, int sx, int sy, struct bm *d, const struct rect *r, int desc);
/* BLTSIZE has 10 bits of height: a block of more than 1,024 plane lines (an interlaced screen's 512 lines at 4 planes
 * are 2,048) in pieces of whole lines, from the bottom when it copies descending */
static void blit_block(struct bm *s, int sx, int sy, struct bm *d, const struct rect *r, int desc)
{
    int k = 1024 / d->depth, h = r->y1 - r->y0;
    if (h <= k) {
        blit_block1(s, sx, sy, d, r, desc);
        return;
    }
    for (int i = 0; i < h; i += k) {
        int o = desc ? (h - i - k > 0 ? h - i - k : 0) : i, n = desc ? h - i - o : (h - i < k ? h - i : k);
        struct rect p = { r->x0, (s16)(r->y0 + o), r->x1, (s16)(r->y0 + o + n) };
        blit_block1(s, sx, sy + o, d, &p, desc);
    }
}
static void blit_block1(struct bm *s, int sx, int sy, struct bm *d, const struct rect *r, int desc)
{
    int w0 = r->x0 >> 4, w1 = (r->x1 - 1) >> 4, W = w1 - w0 + 1, n = (r->y1 - r->y0) * d->depth;
    int edges = (r->x0 & 15) || (r->x1 & 15);
    u16 fw = W == 1 ? (u16)(fmask(r->x0) & lmask(r->x1)) : fmask(r->x0), lw = W == 1 ? fw : lmask(r->x1);
    const u8 *sp = s->p + (u32)sy * s->stride + (u32)(sx >> 4) * 2;
    u8 *dp = d->p + (u32)r->y0 * d->stride + (u32)w0 * 2;
    if (desc) {
        sp += (u32)(n - 1) * s->bpr + (u32)(W - 1) * 2;
        dp += (u32)(n - 1) * d->bpr + (u32)(W - 1) * 2;
    }
    struct ublit q = { 0 };
    q.con0 = edges ? 0x07CA : 0x05CC;   /* D = AB + ~AC, or D = B */
    q.con1 = (u16)(desc ? 2 : 0);
    q.afwm = edges ? (desc ? lw : fw) : 0xFFFF;
    q.alwm = edges ? (desc ? fw : lw) : 0xFFFF;
    q.adat = 0xFFFF;
    q.bmod = (short)(s->bpr - (u32)W * 2);
    q.cmod = q.dmod = (short)(d->bpr - (u32)W * 2);
    q.bpt = (u32)sp;
    q.cpt = q.dpt = (u32)dp;
    q.size = (u16)((n & 1023) << 6 | (W & 63));
    blit_go(&q);
}
/* ---- a drawn screen and the one on view (a whole window's drag; D38 6.3, the owner's A1200 of 2026-11-05) ----
 * Moving a window paints the damage back to front: the background, the frames, the insides from their copies, each
 * pixel once, but in several passes and not top to bottom. Painted on the screen on view, the raster shows whatever
 * is half done when it passes: the window's top at the new place and its bottom at the old (a torn frame), on any
 * CPU, as the blitter's speed sets the time. So while a whole window is dragged, the server draws into a second
 * screen in chip RAM (shadow_begin: a copy of the screen, its pointer swapped into scr, so every drawing call is
 * the same) and notes what it drew (dirty); once a pass of the main loop (one move at most, the mouse's moves since
 * merged) shadow_show copies what changed onto the screen on view: one blit of whole words, B to D, top to bottom,
 * started where the beam cannot overtake it nor come round to meet it before it ends (beam_rule), so every frame
 * shows the area all as it was or all as it is. The screen's first line is the kernel's DIW_V (the same make
 * variable); a frame is 312 lines on PAL, 262 on NTSC (by the console's height, as the kernel chose it). In
 * interlace screen line y is on frame line y / 2 (D38 "Screen modes"): a band's frame lines hold two screen lines
 * each, so the beam's rule is reckoned in frame lines with twice the words a line. */
#ifndef DIW_V
#define DIW_V 0x2C
#endif
#define NDIRTY 16                      /* 4 on the chipset (a wait for the beam each), 16 on a card (D43) */
int shadowing;                          /* scr is the drawn screen; shown is the one on view */
static struct bm shown;
static struct rect dirty[NDIRTY];
static int ndirty;
static u32 area(const struct rect *r) { return (u32)(r->x1 - r->x0) * (u32)(r->y1 - r->y0); }
static void unite(struct rect *a, const struct rect *b)
{
    if (b->x0 < a->x0) a->x0 = b->x0;
    if (b->y0 < a->y0) a->y0 = b->y0;
    if (b->x1 > a->x1) a->x1 = b->x1;
    if (b->y1 > a->y1) a->y1 = b->y1;
}
/* r (clipped to the screen) joins the rectangle that grows least by it; an overlap always joins */
#ifdef ZENITH
static int ptr_only;                    /* (the pointer's damage: the screen's pixels did not change) */
#endif
static void dirty_add(const struct rect *r)
{
    if (!shadowing && !rtg)
        return;
#ifdef ZENITH
    if (!ptr_only)
        pix_damage(r);                  /* (D78 12.5: the kept picture is no longer what the screen shows there) */
#endif
    int best = -1;
    u32 grow = ~0u;
    for (int i = 0; i < ndirty; i++) {
        struct rect u = dirty[i], k;
        unite(&u, r);
#ifdef ZENITH
        /* D70 stage 6: the box's area beyond the two (a rectangle that continues another exactly joins it: nothing
         * pushed that did not change; a deep screen's push and its blends cost by the pixel) */
        u32 g = area(&u) - area(&dirty[i]);
        g = g > area(r) ? g - area(r) : 0;
#else
        u32 g = area(&u) - area(&dirty[i]);
#endif
        if (r_and(&k, &dirty[i], r))
            g = 0;
        if (g < grow) { grow = g; best = i; }
    }
    if (best >= 0 && (grow == 0 || ndirty == (rtg ? NDIRTY : 4)))
        unite(&dirty[best], r);
    else
        dirty[ndirty++] = *r;
}
static int frame_lines(void) { return frame_l; }
/* the display line the beam is on (0 the screen's first; negative above it, in the border and the vertical blank) */
int dpy_beam(void)
{
    u16 a, b, c;
    if (chk_chips) {                    /* D69: the kernel reads it (no register page is ours) */
        u32 v = (u32)sys_concopper(gfd, COPA_BEAM, 0);
        a = (u16)(v >> 16);
        b = (u16)v;
        return ((a & 1) << 8 | b >> 8) - DIW_V;
    }
    do {
        a = VPOSR;
        b = VHPOSR;
        c = VPOSR;
    } while ((a ^ c) & 1);              /* line 255 to 256 (or to 0) between the reads: again */
    return ((a & 1) << 8 | b >> 8) - DIW_V;
}
/* when a copy of lines y0..y1-1, W words wide, may start: a span of the beam's lines [*lo, *lo + *len). The copy goes
 * top to bottom at r microseconds a line, the beam at 64 (L lines a frame, H in the band). Two ways:
 *  - started after the beam left the band (lo = y1): the frame on show is untouched whatever the copy's speed; it
 *    must end each line before the beam is back at it: at most d lines late, d < L - H (at y0) and
 *    H r < (L - d) 64 (at y1);
 *  - started after the beam passed y0 (lo = y0), when the copy is surely slower than the beam: the beam stays ahead
 *    of it, and each line must end before the beam comes round: (y - y0) (r - 64) < (L - d) 64 up to y1.
 * The one that allows the later start is taken (the shorter wait); the second only if r is at least a third over 64.
 * r is W x depth x k, k the nanoseconds a word of one plane takes: the HRM's 564 (4 ticks a word, B to D) without
 * contention; with the display's 4 planes, the Copper and the CPU's reads of the blitter's busy bit it was about
 * 1,040 in FS-UAE's A1200 (emulator figures), so k starts at 1,000 and follows what the big shows take (show_k: up
 * at once, down slowly). The allowances are reckoned with r a quarter more, less 8 lines for the start and the
 * scheduler; at least 4 lines (the wait's loop must see the beam in it). */
static u32 show_k = 1000;
static void beam_rule(int y0, int y1, int words, int *lo, int *len)
{
    int L = frame_lines(), H = y1 - y0;
    s32 rl = (s32)((u32)words * scr.depth * show_k), bl = 64000, rh = rl + rl / 4;  /* ns a line */
    s32 fast = L - H * rh / bl, slow = rl * 3 >= bl * 4 ? L - H * (rh - bl) / bl : -1;
    if (fast > L - H)
        fast = L - H;
    if (slow > fast) {
        *lo = y0;
        *len = slow;
    } else {
        *lo = y1;
        *len = fast;
    }
    *len -= 8;
    if (*len < 4)
        *len = 4;
}
/* until the beam is in [lo, lo + len) of the frame's lines; 0 if not within 60 ms (3 frames: the beam stopped?) */
static int beam_wait(int lo, int len)
{
    int L = frame_lines();
    u32 t0 = sys_hrtime();
    for (int n = 0;; n++) {
        int d = ((dpy_beam() - lo) % L + L) % L;
        if (d < len)
            return 1;
        if (!(n & 15) && sys_hrtime() - t0 > 42000u)    /* (the clock's call is slower than a line now and then) */
            return 0;
    }
}
/* the server's own check of a show (DPY_STAT's late): the copy of y0..y1 started with the beam on b0 and took us
 * microseconds; taken as even, line y was written by (y - y0 + 1) / H of it. Every frame must show the band all as it
 * was or all as it is. With the beam inside the band at the start, the frame on show has shown the lines above it as
 * they were, so the lines below it must still be so when the beam gets there, and the next frame shows all new; with
 * the beam outside, the band's next showing is all old or all new, and if old the one after all new. */
static int show_torn(int b0, u32 us, int y0, int y1)
{
    int L = frame_lines(), H = y1 - y0, early = 0, later = 0, bad = 0, in = b0 >= y0 && b0 < y1;
    u32 fr = (u32)L * 64;
    for (int y = y0; y < y1; y++) {
        u32 w = (u32)(y - y0 + 1) * us / (u32)H;
        int d = ((y - b0) % L + L) % L;
        if (!d)
            d = L;                      /* the beam on the line itself: it shows the old one now */
        u32 p1 = (u32)d * 64;           /* the beam's next pass over line y */
        if (in && y > b0)
            bad |= w < p1 || w >= p1 + fr;      /* still old in this frame, new in the next */
        else if (in)
            bad |= w >= p1;                     /* new in the next frame */
        else if (w < p1)
            early++;
        else {
            later++;
            bad |= w >= p1 + fr;
        }
    }
    return bad || (early && later);
}
/* ---- D43: the screen on a graphics card (docs/d43-rtg.md 4): scr holds the pens, the card gets what changed ---- */
#ifndef NO_RTG
int rtg;
struct fbcard card;
static int ptr_x = -100, ptr_y;         /* the pointer's picture's top left on the card */
static int ptr_ox = -100, ptr_oy;       /* (D61) where the card shows it */
void (*fb_band_hook)(void);
static const u16 *ptr_a, *ptr_b;
static void dirty_clip(int x0, int y0, int x1, int y1)
{
    struct rect r = { (s16)x0, (s16)y0, (s16)x1, (s16)y1 };
    if (clip_bm(&scr, &r))
        dirty_add(&r);
}
#ifdef ZENITH
static const u16 *ptr_ma;               /* (the deep pointer's cache, below: made again after a new picture) */
void fb_pointer_image(const u16 *a, const u16 *b) { ptr_a = a; ptr_b = b; ptr_ma = 0; }
#else
void fb_pointer_image(const u16 *a, const u16 *b) { ptr_a = a; ptr_b = b; }
#endif
#ifdef ZENITH
/* ---- D70 (docs/d70-zenith.md 4.3): the deep screen in RGB, its damage pushed into the card's format by deep.c ---- */
dpx pen_rgb[16];
static dpx ptr_col[3], ptr_rgb[FB_PTRW * FB_PTRW];      /* the pointer's colours (opaque) and its picture as ARGB */
static const u16 *ptr_mb;               /* the planes ptr_rgb was made from (ptr_ma 0: make it again) */
static dpx rgb12(u16 v) { return (dpx)((v >> 8 & 15) * 17) << 16 | (dpx)((v >> 4 & 15) * 17) << 8 | (dpx)((v & 15) * 17); }
void deep_pens(const u16 *pal, const u16 pc[3])
{
    for (int i = 0; i < 16; i++)
        pen_rgb[i] = rgb12(pal[i]);
    for (int i = 0; i < 3; i++)
        ptr_col[i] = rgb12(pc[i]) | 0xFF000000u;
    ptr_ma = 0;
}
static void deep_put_band(const struct dpcard *c, const struct rect *r, const struct dpptr *p);
static void ptr_cache(void);
/* D70 stage 4: the manager's pointer as an ARGB picture (DPY_POINTER2), and its size for the damage */
static const dpx *ptr2;
static int ptr2w, ptr2h, ptr_sz = FB_PTRW;
void fb_pointer_argb(const unsigned *img, int w, int h)
{
    ptr_only = 1;
    dirty_clip(ptr_x, ptr_y, ptr_x + DP_PTRMAX, ptr_y + DP_PTRMAX);    /* the old picture's place, and where the card */
    dirty_clip(ptr_ox, ptr_oy, ptr_ox + DP_PTRMAX, ptr_oy + DP_PTRMAX);  /* still shows it, at the largest size */
    ptr2 = img;
    ptr2w = w;
    ptr2h = h;
    ptr_sz = !img ? FB_PTRW : w > h ? (w > FB_PTRW ? w : FB_PTRW) : (h > FB_PTRW ? h : FB_PTRW);   /* (its own size:
                                         * a drag's 48 x 48 picture pushes more than a 32 x 32 pointer) */
    dirty_clip(ptr_x, ptr_y, ptr_x + ptr_sz, ptr_y + ptr_sz);
    ptr_only = 0;
}
void fb_damage(const struct rect *r) { dirty_clip(r->x0, r->y0, r->x1, r->y1); }
void bm_nine(struct bm *d, const struct bm *img, int l, int t, int rr, int bb, const struct rect *dst,
             const struct rect *clip, int alpha, int mode)
{
    struct rect c = *clip;
    if (!d->p || !img->p || !DEEP_BM(d) || !DEEP_BM(img) || !clip_bm(d, &c))
        return;
    if (d == &scr)
        dirty_add(&c);
    npix += (u32)(c.x1 - c.x0) * (u32)(c.y1 - c.y0);
    dp_nine2(DPM(img), img->w, img->h, l, t, rr, bb, DPM(d), FBR(*dst), FBR(c), alpha, mode);
}
/* D113 (DPY_PIXELS' PIXF_ARGB32): a client's picture, premultiplied, w x h with rows stride pixels apart, read where
 * it is and stretched (nearest pixel, dp_nine2's middle: an opaque row written, a row with alpha blended) onto dst,
 * only inside dr */
void bm_argb(struct bm *d, const struct rect *dr, const u32 *src, u32 stride, int w, int h, const struct rect *dst)
{
    struct rect c = *dr;
    if (!d->p || !DEEP_BM(d) || !clip_bm(d, &c))
        return;
    if (d == &scr)
        dirty_add(&c);
    npix += (u32)(c.x1 - c.x0) * (u32)(c.y1 - c.y0);
    struct dpmap s = { (dpx *)(u32)src, stride };
    dp_nine2(&s, w, h, 0, 0, 0, 0, DPM(d), FBR(*dst), FBR(c), 255, 0);
}
/* D137: the same for a card screen's picture (dp_rgb), nothing blended */
void bm_rgb(struct bm *d, const struct rect *dr, const void *src, u32 bpr, int fmt, const u32 *pal, int w, int h,
            const struct rect *dst)
{
    struct rect c;
    if (!d->p || !DEEP_BM(d) || !r_and(&c, dr, dst) || !clip_bm(d, &c))
        return;
    if (d == &scr)
        dirty_add(&c);
    npix += (u32)(c.x1 - c.x0) * (u32)(c.y1 - c.y0);
    dp_rgb(src, bpr, fmt, pal, w, h, DPM(d), FBR(*dst), FBR(c));
}
/* the overlay band (win.c's ovls, back to front) blended over the rectangle r of m (the screen's pixels of r, copied):
 * each window's shadow, then its frame's see-through corners, where no higher window covers them */
static void ovl_draw(const struct dpmap *m, const struct rect *r)
{
    for (int i = 0; i < novl; i++) {
        const struct ovl *v = &ovls[i];
        const struct win *w = &wins[v->slot];
        struct rect k, kf;
        if (!w->id || !r_and(&k, &v->sh, r))
            continue;
        int act = v->slot == focus;
        struct bm *si = 0, *fi = 0;
        if (st2.shadow[act])
            dpy_image(st2.shadow[act], -1, &si);
        if (st2.frame[act])
            dpy_image(st2.frame[act], -1, &fi);
        for (int j = 0; j < v->rg.n; j++) {
            if (!r_and(&k, &v->rg.r[j], r))
                continue;
            if (si && DEEP_BM(si))
                dp_nine2(DPM(si), si->w, si->h, st2.sins[0], st2.sins[1], st2.sins[2], st2.sins[3], m, FBR(v->sh),
                         FBR(k), 255, 0);
            if (!r_and(&kf, &k, &v->fr))
                continue;
            if (fi && DEEP_BM(fi))
                dp_nine2(DPM(fi), fi->w, fi->h, st2.fins[0], st2.fins[1], st2.fins[2], st2.fins[3], m, FBR(v->fr),
                         FBR(kf), 255, 0);
            else
                dp_fill(m, FBR(kf), st2.frame_rgb[act]);
            npix += (u32)(k.x1 - k.x0) * (u32)(k.y1 - k.y0);
        }
    }
}
/* D24 parity (RM_PIXELS): r of the deep screen as the card shows it, without the pointer: its pixels, then the overlay
 * band (shadows, see-through corners) blended over them, into out (rows of r's width) */
void deep_read(const struct rect *r, unsigned *out)
{
    u32 ow = (u32)(r->x1 - r->x0);
    struct dpmap m = { (dpx *)((unsigned long)out - ((u32)r->y0 * ow + (u32)r->x0) * 4), ow };
    dp_copy(DPM(&scr), r->x0, r->y0, &m, FBR(*r));
    if (novl)
        ovl_draw(&m, r);
}
/* r meets a piece of some window's overlay band (not only its rectangle: a window's inside needs no blending) */
static int ovl_hit(const struct rect *r)
{
    struct rect k;
    for (int i = 0; i < novl; i++)
        if (wins[ovls[i].slot].id && r_and(&k, &ovls[i].sh, r))
            for (int j = 0; j < ovls[i].rg.n; j++)
                if (r_and(&k, &ovls[i].rg.r[j], r))
                    return 1;
    return 0;
}
/* the columns of the band b that meet some window's overlay pieces: at most OVSEG runs x0, x1 in cx, rising, apart
 * (runs closer than OVGAP joined: a short straight push costs more than it saves) -> how many */
#define OVSEG 8
#define OVGAP 16
static int ovl_cols(const struct rect *b, s16 *cx)
{
    s16 xs[2 * 48];
    int n = 0;
    struct rect k;
    for (int i = 0; i < novl; i++) {
        if (!wins[ovls[i].slot].id || !r_and(&k, &ovls[i].sh, b))
            continue;
        for (int j = 0; j < ovls[i].rg.n; j++) {
            if (!r_and(&k, &ovls[i].rg.r[j], b))
                continue;
            if (n == 48) {              /* (too many pieces: the band's whole width, as before stage 8) */
                cx[0] = b->x0;
                cx[1] = b->x1;
                return 1;
            }
            int t = n++;                /* kept in order of x0 */
            while (t > 0 && xs[2 * t - 2] > k.x0) {
                xs[2 * t] = xs[2 * t - 2];
                xs[2 * t + 1] = xs[2 * t - 1];
                t--;
            }
            xs[2 * t] = k.x0;
            xs[2 * t + 1] = k.x1;
        }
    }
    int m = 0;
    for (int i = 0; i < n; i++) {
        if (m && (xs[2 * i] <= cx[2 * m - 1] + OVGAP || m == OVSEG)) {
            if (xs[2 * i + 1] > cx[2 * m - 1])
                cx[2 * m - 1] = xs[2 * i + 1];
            continue;
        }
        cx[2 * m] = xs[2 * i];
        cx[2 * m + 1] = xs[2 * i + 1];
        m++;
    }
    return m;
}
static dpx *ovbuf;                      /* a band's pixels with the overlays blended in (at most OVBAND lines) */
static u32 ovcap;
#define OVBAND 32
/* r of the deep screen onto the card with the pointer (its two planes made ARGB when they or its colours changed),
 * the overlay band blended in on the way */
#ifdef ZT_PROFILE
u32 pput[6];                            /* ticks: the columns found, copied aside, pushed from there; pixels so; the rest pushed straight; its pixels */
#endif
static void deep_put(const struct rect *r)
{
    struct dpcard c = { card.base, card.bpr, card.w, card.h, card.format, card.bpp, card.q, 0, card.pw, card.ph,
                        (dpx *)card.row };
    struct dpptr p = { ptr_rgb, FB_PTRW, FB_PTRW, ptr_x, ptr_y };
    ptr_cache();
    if (ptr2)
        p = (struct dpptr){ ptr2, ptr2w, ptr2h, ptr_x, ptr_y };
    if (novl && ovl_hit(r)) {
        for (int y = r->y0; y < r->y1; y += OVBAND) {
            struct rect b = *r;
            b.y0 = (s16)y;
            if (b.y1 > y + OVBAND)
                b.y1 = (s16)(y + OVBAND);
            if ((u32)(b.x1 - b.x0) * (u32)(b.y1 - b.y0) > ovcap) {     /* (a wider screen than the last) */
                free(ovbuf);
                ovbuf = malloc(((u32)scr.w + 8) * OVBAND * 4 + 12);
                ovcap = ovbuf ? (u32)scr.w * OVBAND : 0;
            }
            if (!ovbuf) {               /* (no memory: the band without its overlays) */
                deep_put_band(&c, &b, &p);
                continue;
            }
            /* D70 stage 8: only the band's columns that meet an overlay piece go through the scratch copy and the
             * blend; the columns between them (a window's inside beside its shadow's sides) are pushed straight */
            s16 cx[2 * OVSEG];
#ifdef OVL_WHOLE                        /* (make UDIAG=-DOVL_WHOLE: stage 7's way, the band's whole width, to compare) */
            int ns = 1, x = b.x0;
            cx[0] = b.x0;
            cx[1] = b.x1;
#else
#ifdef ZT_PROFILE
            u32 tc = sys_hrtime();
#endif
            int ns = ovl_cols(&b, cx), x = b.x0;
#ifdef ZT_PROFILE
            pput[0] += sys_hrtime() - tc;
#endif
#endif
            for (int k = 0; k < ns; k++) {
                struct rect g = b, o = b;
                g.x0 = (s16)x;
                g.x1 = cx[2 * k];
                if (g.x0 < g.x1)
                    deep_put_band(&c, &g, &p);
                o.x0 = cx[2 * k];
                o.x1 = cx[2 * k + 1];
                x = o.x1;
                /* the piece's own map: pixel (x, y) of the screen at [(y - o.y0) * ow + x - o.x0], x in a cache line
                 * where the screen has it (copy32) */
                u32 in = (u32)o.x0 & 3, ow = ((u32)(o.x1 - o.x0) + in + 3) & ~3u;
                struct dpmap m = { (dpx *)((((unsigned long)ovbuf + 12) & ~15ul) + in * 4 - ((u32)o.y0 * ow + (u32)o.x0) * 4), ow };
#ifdef ZT_PROFILE
                u32 t0 = sys_hrtime();
                pput[1] -= t0;
                dp_copy(DPM(&scr), o.x0, o.y0, &m, FBR(o));
                pput[1] += t0 = sys_hrtime();
                ovl_draw(&m, &o);
                prof[1] += sys_hrtime() - t0;
                pput[2] -= sys_hrtime();
                dp_put(&c, &m, FBR(o), &p, pen_rgb);
                pput[2] += sys_hrtime();
                pput[3] += (u32)(o.x1 - o.x0) * (u32)(o.y1 - o.y0);
                continue;
#else
                dp_copy(DPM(&scr), o.x0, o.y0, &m, FBR(o));
                ovl_draw(&m, &o);
#endif
                dp_put(&c, &m, FBR(o), &p, pen_rgb);
            }
            if (x < b.x1) {
                struct rect g = b;
                g.x0 = (s16)x;
                deep_put_band(&c, &g, &p);
            }
        }
        return;
    }
    deep_put_band(&c, r, &p);
}
static void deep_put_band(const struct dpcard *c, const struct rect *r, const struct dpptr *p)
{
#ifdef ZT_PROFILE
    pput[4] -= sys_hrtime();
    pput[5] += (u32)(r->x1 - r->x0) * (u32)(r->y1 - r->y0);
#endif
    dp_put(c, DPM(&scr), FBR(*r), p, pen_rgb);
#ifdef ZT_PROFILE
    pput[4] += sys_hrtime();
#endif
}
static void ptr_cache(void)
{
    if (ptr_ma != ptr_a || ptr_mb != ptr_b) {
        for (int y = 0; y < FB_PTRW; y++)
            for (int x = 0; x < FB_PTRW; x++) {
                int k = (ptr_a[y] << x & 0x8000 ? 1 : 0) | (ptr_b[y] << x & 0x8000 ? 2 : 0);
                ptr_rgb[y * FB_PTRW + x] = k ? ptr_col[k - 1] : 0;
            }
        ptr_ma = ptr_a;
        ptr_mb = ptr_b;
    }
}
#define PTRSZ ptr_sz
#define SHOW(r) (DEEP_BM(&scr) ? deep_put(&(r)) : fb_put(&card, &(struct fbmap){ scr.p, scr.stride }, FBR(r), ptr_x, \
                 ptr_y, ptr_a, ptr_b))
void bm_rfill(struct bm *b, const struct rect *rr, u32 argb)
{
    struct rect r = *rr;
    if (!b->p || !DEEP_BM(b) || !(argb >> 24) || !clip_bm(b, &r))
        return;
    if (b == &scr)
        dirty_add(&r);
    npix += (u32)(r.x1 - r.x0) * (u32)(r.y1 - r.y0);
    if (argb >> 24 == 255)
        dp_fill(DPM(b), FBR(r), argb);
    else
        dp_blend(DPM(b), FBR(r), argb);
}
void bm_rimage(const struct bm *img, const u8 *mask, int sx, int sy, struct bm *d, const struct rect *dr, int alpha)
{
    struct rect r = *dr;
    if (!d->p || !img->p || !DEEP_BM(d) || alpha <= 0 || !clip_bm(d, &r))
        return;
    sx += r.x0 - dr->x0;
    sy += r.y0 - dr->y0;
    if (sx < 0 || sy < 0 || sx + (r.x1 - r.x0) > img->w || sy + (r.y1 - r.y0) > img->h)
        return;                         /* never read outside the image */
    if (d == &scr)
        dirty_add(&r);
    npix += (u32)(r.x1 - r.x0) * (u32)(r.y1 - r.y0);
    if (DEEP_BM(img))
        dp_image(DPM(img), sx, sy, DPM(d), FBR(r), alpha);
    else if (alpha >= 255)
        dp_planar(img->p, img->stride, img->bpr, img->depth, mask, sx, sy, DPM(d), FBR(r), pen_rgb);
    else                                /* a planar image faded (rare): its pens blended a pixel at a time */
        for (int y = r.y0; y < r.y1; y++)
            for (int x = r.x0; x < r.x1; x++) {
                int ix = sx + x - r.x0, iy = sy + y - r.y0, sh = 7 - (ix & 7), v = 0;
                const u8 *l = img->p + (u32)iy * img->stride;
                if (mask && !(mask[(u32)iy * img->bpr + (u32)(ix >> 3)] >> sh & 1))
                    continue;
                for (int k = 0; k < img->depth && k < 4; k++)
                    v |= (l[(u32)k * img->bpr + (u32)(ix >> 3)] >> sh & 1) << k;
                dp_blend(DPM(d), &(struct fbr){ (s16)x, (s16)y, (s16)(x + 1), (s16)(y + 1) },
                         pen_rgb[v] | (u32)alpha << 24);
            }
}
/* D78 12.5: r of the screen may be written onto the card at once, in the same pass as the screen (pix_direct: displayd
 * says a show now would not be held back): a 32-bit card in the deep bitmap's own order, unscaled, no overlay piece and
 * no pointer over r (those are blended on the way by the push) */
int pix_direct;
static int deep_direct(const struct rect *r)
{
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    if (!pix_direct || !rtg || card.format != RGBFB_A8R8G8B8 || card.bpp != 4 || card.q > 2 || !card.base ||
        ((u32)card.base & 3) || (card.bpr & 3) || r->x1 > card.w || r->y1 > card.h)
        return 0;
    if (novl && ovl_hit(r))
        return 0;
    struct rect k, p1 = { (s16)ptr_x, (s16)ptr_y, (s16)(ptr_x + DP_PTRMAX), (s16)(ptr_y + DP_PTRMAX) },
                p2 = { (s16)ptr_ox, (s16)ptr_oy, (s16)(ptr_ox + DP_PTRMAX), (s16)(ptr_oy + DP_PTRMAX) };
    return !r_and(&k, &p1, r) && !r_and(&k, &p2, r);
#else
    (void)r;
    return 0;
#endif
}
/* D78 (docs/d78-media.md 5): a client's 8-bit picture through its palette, the pixel (0, 0) at (ox, oy) of d, each
 * scale x scale, into the part dr of d (dr inside the scaled picture); on the screen straight onto the card too when
 * it may be (then not damaged: nothing left for the push) */
void bm_chunky8(struct bm *d, const struct rect *dr, const u8 *src, u32 bpr, int ox, int oy, int scale, const u32 *pal)
{
    struct rect r = *dr;
    if (!d->p || !DEEP_BM(d) || !clip_bm(d, &r))
        return;
    u32 n = (u32)(r.x1 - r.x0) * (u32)(r.y1 - r.y0);
    npix += n;
    if (d == &scr && deep_direct(&r)) {
        npush += n;
        npushr++;
        dp_chunky8c(src, bpr, ox, oy, scale, pal, DPM(d), FBR(r), card.base, card.bpr);
        return;
    }
    if (d == &scr)
        dirty_add(&r);
    dp_chunky8(src, bpr, ox, oy, scale, pal, DPM(d), FBR(r));
}
void bm_rmask(struct bm *b, int bx0, int y0, int rows, const u8 *mask, int ms, int x0, int x1, u32 fg, u32 bg)
{
    struct rect c = { (s16)x0, (s16)y0, (s16)x1, (s16)(y0 + rows) };
    if (!b->p || !DEEP_BM(b) || !clip_bm(b, &c) || c.x0 < bx0 * 8 || c.x1 > (bx0 + ms) * 8)
        return;
    if (b == &scr)
        dirty_add(&c);
    npix += (u32)(c.x1 - c.x0) * (u32)(c.y1 - c.y0);
    dp_mask(DPM(b), bx0, y0, mask, ms, FBR(c), fg, bg);
}
void bm_cov(struct bm *b, int x, int y, const u8 *cov, int cs, const struct rect *cr, struct dpmix *m, u32 fg, u32 bg)
{
    struct rect c = *cr;
    if (!b->p || !DEEP_BM(b) || !clip_bm(b, &c))
        return;
    if (b == &scr)
        dirty_add(&c);
    npix += (u32)(c.x1 - c.x0) * (u32)(c.y1 - c.y0);
    dp_cov(DPM(b), x, y, cov, cs, FBR(c), m, fg, bg);
}
/* D107: a turned glyph's coverage (deep.h dp_covturn), the part inside c */
void bm_covturn(struct bm *b, const u8 *cov, int cs, int w, int h, int ox, int oy, int gx, int gy, int cs14, int sn14,
                const struct rect *cr, struct dpmix *m, u32 fg)
{
    struct rect c = *cr;
    if (!b->p || !DEEP_BM(b) || !clip_bm(b, &c))
        return;
    if (b == &scr)
        dirty_add(&c);
    npix += (u32)(c.x1 - c.x0) * (u32)(c.y1 - c.y0);
    dp_covturn(DPM(b), cov, cs, w, h, ox, oy, gx, gy, cs14, sn14, FBR(c), m, fg);
}
void bm_spans(struct bm *b, int y, int h, const struct dpglyph *g, int n, const struct rect *cr, struct dpmix *m)
{
    struct rect c = *cr;
    if (!b->p || !DEEP_BM(b) || !clip_bm(b, &c))
        return;
    if (b == &scr)
        dirty_add(&c);
    dp_spanrun(DPM(b), y, h, g, n, FBR(c), m);
}
#else
#define PTRSZ FB_PTRW
#define SHOW(r) fb_put(&card, &(struct fbmap){ scr.p, scr.stride }, FBR(r), ptr_x, ptr_y, ptr_a, ptr_b)
#endif
void fb_pointer(int x, int y)
{
#ifdef ZENITH
    ptr_only = 1;
#endif
    dirty_clip(ptr_x, ptr_y, ptr_x + PTRSZ, ptr_y + PTRSZ);    /* where it was: the pens again */
    ptr_x = x;
    ptr_y = y;
    dirty_clip(x, y, x + PTRSZ, y + PTRSZ);
#ifdef ZENITH
    ptr_only = 0;
#endif
}
void fb_all(void) { dirty_clip(0, 0, scr.w, scr.h); }
#ifdef ZENITH
void fb_ptr_damage(void) { ptr_only = 1; dirty_clip(ptr_x, ptr_y, ptr_x + PTRSZ, ptr_y + PTRSZ); ptr_only = 0; }    /* (D70 29) */
#endif
void clear_damage(void) { ndirty = 0; }   /* D63: the Pi's picture's size changed: rectangles of the old one go */
void fb_ptr_show(void)
{
    if (!rtg || !ptr_a)
        return;
    for (int i = 0; i < 2; i++) {       /* its old place (the pens again) and its new one; both stay damaged for the
                                         * pass's show, which puts what was drawn under them since */
        struct rect r = { (s16)(i ? ptr_x : ptr_ox), (s16)(i ? ptr_y : ptr_oy), 0, 0 };
        r.x1 = (s16)(r.x0 + PTRSZ);
        r.y1 = (s16)(r.y0 + PTRSZ);
        if (clip_bm(&scr, &r))
            SHOW(r);
    }
    ptr_ox = ptr_x;
    ptr_oy = ptr_y;
}
#ifdef ZT_PROFILE
static void fb_show1(void);
void fb_show(void)
{
    u32 t0 = sys_hrtime();
    fb_show1();
    prof[0] += sys_hrtime() - t0;
}
static void fb_show1(void)
#else
void fb_show(void)
#endif
{
    if (!rtg || !ptr_a)
        return;
    /* D61: in bands of 32 lines, the mouse looked at between them (fb_band_hook: the pointer onto the card at once):
     * a big change takes a 68020 a second, and the pointer must not wait for it. The list is taken first, so what
     * the hook draws goes into the next show */
    struct rect d[NDIRTY];
    int n = ndirty;
    memcpy(d, dirty, sizeof d);
    ndirty = 0;
#ifdef PUSH_TRACE                       /* (make UDIAG=-DPUSH_TRACE: every show's rectangles, in dmesg) */
    for (int i = 0; i < n; i++)
        dprintf(1, "displayd: push %u %d,%d %dx%d\n", sys_hrtime() / 709u % 100000u, d[i].x0, d[i].y0, d[i].x1 - d[i].x0, d[i].y1 - d[i].y0);
#endif
    ptr_ox = ptr_x;
    ptr_oy = ptr_y;
    int band = card.q > 2 ? 64 / card.q : 32;  /* D66: 32 of the card's lines, whatever the scale */
    for (int i = 0; i < n; i++)
        for (int y = d[i].y0; y < d[i].y1; y += band) {
            struct rect b = d[i];
            b.y0 = (s16)y;
            if (b.y1 > y + band)
                b.y1 = (s16)(y + band);
            SHOW(b);
#ifdef ZENITH
            npush += (u32)(b.x1 - b.x0) * (u32)(b.y1 - b.y0);  /* (D70 29: DPY_STAT's pixels onto the card) */
            npushr += b.y0 == d[i].y0;
#endif
#ifdef ZT_PROFILE
            prof[5] += (u32)(b.x1 - b.x0) * (u32)(b.y1 - b.y0);
            prof[7]++;
            u32 th = sys_hrtime();
            if (fb_band_hook)
                fb_band_hook();
            prof[6] += sys_hrtime() - th;
#else
            if (fb_band_hook)
                fb_band_hook();
#endif
        }
}
#endif

/* the drawn screen from now on: a copy of the one on view (1 if so; 0 no chip RAM, or the blitter is not ours) */
int shadow_begin(void)
{
    if (shadowing)
        return 1;
    if (rtg)                            /* D43: a card's screen is always drawn off the card and shown by fb_show */
        return shadowing = 1;
    if (!use_blit || !scr.p)
        return 0;
    u8 *p = sys_memalloc_chip(scr.stride * scr.h + 2u * scr.lead);    /* (D69: the screen's pads) */
    if (!p)
        return 0;
    memset(p, 0, scr.lead);
    memset(p + scr.lead + scr.stride * scr.h, 0, scr.lead);
    p += scr.lead;
    shown = scr;
    struct bm d = scr;
    d.p = p;
    struct rect all = { 0, 0, (s16)scr.w, (s16)scr.h };
    blit_block(&shown, 0, 0, &d, &all, 0);
    blit_idle();
    scr.p = p;
    shadowing = 1;
    ndirty = 0;
    return 1;
}
/* what was drawn since the last show onto the screen on view, each rectangle (whole words) timed to the beam */
void shadow_show(void)
{
    if (!shadowing)
        return;
    if (rtg) {
        fb_show();
        return;
    }
    if (ndirty > 1) {                   /* one show for all when their box is not much more (a wait for the beam each) */
        struct rect u = dirty[0];
        u32 sum = area(&dirty[0]);
        for (int i = 1; i < ndirty; i++) {
            unite(&u, &dirty[i]);
            sum += area(&dirty[i]);
        }
        if (area(&u) <= sum + sum / 2) {
            dirty[0] = u;
            ndirty = 1;
        }
    }
    for (int i = 0; i < ndirty; i++) {
        struct rect r = dirty[i];
        r.x0 = (s16)(r.x0 & ~15);
        r.x1 = (s16)((r.x1 + 15) & ~15);
        if (r.x1 > scr.w)
            r.x1 = (s16)scr.w;
        int words = (r.x1 - r.x0) >> 4, lo, len;
        if (words <= 0 || r.y1 <= r.y0)
            continue;
        int fy0 = r.y0 >> lace, fy1 = (r.y1 + lace) >> lace;     /* the band's frame lines */
        beam_rule(fy0, fy1, words << lace, &lo, &len);
        blit_idle();                    /* the drawing finished first */
        u32 t0 = sys_hrtime();
        int ok = beam_wait(lo, len);
        u32 t1 = sys_hrtime();
        int b0 = dpy_beam();
        blit_block(&scr, r.x0, r.y0, &shown, &r, 0);
        blit_idle();
        u32 t2 = sys_hrtime();
        twaits += t1 - t0;
        tshows += t2 - t1;
        nshows++;
        u32 us = (t2 - t1) * 141u / 100u, k = us * 1000u / ((u32)(r.y1 - r.y0) * (u32)words * scr.depth);
        if ((r.y1 - r.y0) * words >= 512) {     /* a big one (a small one is mostly the call's own time) */
            show_k = k > show_k ? k : (7 * show_k + k) / 8;    /* what the copies take on this machine */
            if (show_k < 564)
                show_k = 564;
        }
        if (!ok || show_torn(b0, us, fy0, fy1)) {
            if (nlate++ < 4 || !(nlate & 255))      /* (the serial line: the first few, then one in 256) */
                dprintf(2, "displayd: a show late for the beam: lines %d..%d, %d words, the beam at %d (wanted %d "
                        "+%d), %u us%s\n", r.y0, r.y1, words, b0, lo, len, us, ok ? "" : ", the beam not seen");
        }
    }
    ndirty = 0;
}
/* back to drawing on the screen on view: what is left shown, the drawn screen freed */
void shadow_end(void)
{
    if (!shadowing)
        return;
    shadow_show();
    if (rtg) {
        shadowing = 0;
        return;
    }
    blit_idle();
    u8 *p = scr.p;
    scr.p = shown.p;
    shadowing = 0;
    sys_memfree(p - scr.lead);
}

void bm_copy(struct bm *s, int sx, int sy, struct bm *d, const struct rect *dr)
{
    struct rect r = *dr;
    if (!s->p || !d->p)
        return;
    if (!clip_bm(d, &r))
        return;
    sx += r.x0 - dr->x0;
    sy += r.y0 - dr->y0;
    if (sx < 0 || sy < 0 || sx + (r.x1 - r.x0) > s->w || sy + (r.y1 - r.y0) > s->h)
        return;                         /* never read outside the source */
    npix += (u32)(r.x1 - r.x0) * (u32)(r.y1 - r.y0);
    if (d == &scr) {
        ncopies++;
        dirty_add(&r);
    }
#ifdef ZENITH
    if (DEEP_BM(d) || DEEP_BM(s)) {     /* D70: deep from deep (an ARGB image is drawn by bm_rimage), or planar */
        if (DEEP_BM(d) && DEEP_BM(s))
            dp_copy(DPM(s), sx, sy, DPM(d), FBR(r));
        else if (DEEP_BM(d) && !CHUNKY_BM(s))
            dp_planar(s->p, s->stride, s->bpr, s->depth, 0, sx, sy, DPM(d), FBR(r), pen_rgb);
        return;
    }
#endif
    if (CHUNKY_BM(d)) {        /* D43: from a chunky bitmap, or from a client's planar image */
        if (CHUNKY_BM(s))
            fb_copy(&(struct fbmap){ s->p, s->stride }, sx, sy, &(struct fbmap){ d->p, d->stride },
                    FBR(r));
        else
            fb_planar(s->p, s->stride, s->bpr, s->depth, 0, sx, sy, &(struct fbmap){ d->p, d->stride },
                      FBR(r));
        return;
    }
    if (CHUNKY_BM(s))
        return;                         /* (never asked: nothing planar is made from a card's screen) */
    int depth = s->depth < d->depth ? s->depth : d->depth;
    int same = s == d, after = same && (r.y0 > sy || (r.y0 == sy && r.x0 > sx));
    int sh = (r.x0 & 15) - (sx & 15);
    int bl = use_blit && r.y1 - r.y0 <= 1024 && ((!after && sh >= 0) || (after && sh == 0));
    if (bl && sh == 0 && depth == s->depth && depth == d->depth && s->bpr == d->bpr && s->stride == d->stride) {
        blit_whole(s, sx, sy, d, &r, after);    /* every plane in one blit (more than 1,024 plane lines in pieces) */
        return;
    }
    if (bl && depth == s->depth && depth == d->depth && (r.y1 - r.y0) * depth <= 1024) {
        blit_copy(s, sx, sy, d, &r, 0, after, depth);  /* (every plane in one record, D69 17) */
        return;
    }
    for (int k = 0; k < depth; k++) {
        if (bl)
            blit_copy(s, sx, sy, d, &r, k, after, 1);
        else {
            blit_idle();
            cpu_copy(s, sx, sy, d, &r, k);
        }
    }
    for (int k = depth; k < d->depth; k++)              /* a shallower image: the planes it lacks are 0 */
        if (use_blit) blit_rect(d, &r, k, MT_CLR, 1); else cpu_rect(d, &r, k, 0);
}

typedef u32 __attribute__((aligned(1), may_alias)) long_any;    /* (at any address: a 68020 reads it so) */
/* an image with a mask (one plane of the image's size, 1 where drawn): pixel by pixel through the mask (icons and
 * gadgets, a few hundred pixels); without one a plain copy */
void bm_image(const struct bm *img, const u8 *mask, int sx, int sy, struct bm *d, const struct rect *dr)
{
#ifdef ZENITH
    if (DEEP_BM(img)) {                 /* D70: an ARGB image is blended */
        bm_rimage(img, 0, sx, sy, d, dr, 255);
        return;
    }
#endif
    if (!mask) {
        bm_copy((struct bm *)img, sx, sy, d, dr);
        return;
    }
    struct rect r = *dr;
    if (!d->p || !clip_bm(d, &r))
        return;
    sx += r.x0 - dr->x0;
    sy += r.y0 - dr->y0;
    if (sx < 0 || sy < 0 || sx + (r.x1 - r.x0) > img->w || sy + (r.y1 - r.y0) > img->h)
        return;
    if (d == &scr)
        dirty_add(&r);
#ifdef ZENITH
    if (DEEP_BM(d)) {
        dp_planar(img->p, img->stride, img->bpr, img->depth, mask, sx, sy, DPM(d), FBR(r), pen_rgb);
        return;
    }
#endif
    if (CHUNKY_BM(d)) {
        fb_planar(img->p, img->stride, img->bpr, img->depth, mask, sx, sy, &(struct fbmap){ d->p, d->stride },
                  FBR(r));
        return;
    }
    blit_idle();
    /* a row at a time, 32 pixels of a plane at once: the row's mask and the image's (chip RAM) fetched once into fast
     * RAM, then only the destination's longs the mask touches, read only where it covers a part of one */
    static u8 rowb[2][640 / 8 + 24];     /* (an image of planes is at most 640 wide: displayd.c, DPY_IMAGE) */
    int b0 = sx >> 3, nb = ((sx + (r.x1 - r.x0) + 7) >> 3) - b0, x0 = r.x0 & ~31;
    if (nb > 640 / 8 + 1)
        return;
    memset(rowb, 0, sizeof rowb);
#define AT32(row, bit) ((u32)((*(const long_any *)((row) + ((bit) >> 3)) << ((bit) & 7)) | ((row)[((bit) >> 3) + 4] >> (8 - ((bit) & 7)))))
    int off = 8 * 8 + (sx & 7) - (r.x0 - x0);   /* x0's pixel in rowb: the row itself starts at byte 8 */
    for (int y = r.y0; y < r.y1; y++) {
        u32 iy = (u32)(sy + y - r.y0);
        memcpy(rowb[0] + 8, mask + iy * img->bpr + b0, (u32)nb);
        for (int k = 0; k < d->depth; k++) {
            int have = k < img->depth;
            if (have)
                memcpy(rowb[1] + 8, img->p + iy * img->stride + (u32)k * img->bpr + b0, (u32)nb);
            u32 *dl = (u32 *)(void *)(d->p + (u32)y * d->stride + (u32)k * d->bpr + (x0 >> 3));
            for (int x = x0, bit = off; x < r.x1; x += 32, bit += 32, dl++) {
                u32 m = AT32(rowb[0], bit);
                if (x < r.x0)
                    m &= ~0u >> (r.x0 - x);
                if (r.x1 - x < 32)
                    m &= ~(~0u >> (r.x1 - x));
                if (!m)
                    continue;
                u32 v = have ? AT32(rowb[1], bit) & m : 0;
                if ((x >> 3) + 4 > d->bpr) {    /* (a line of an odd number of words: its last one alone) */
                    u16 *w = (u16 *)(void *)dl;
                    *w = (u16)((*w & ~(m >> 16)) | v >> 16);
                } else
                    *dl = m == ~0u ? v : (*dl & ~m) | v;
            }
        }
    }
#undef AT32
}

/* one 8 x 8 glyph at (x, y) in pens fg on bg, clipped to clip (and the bitmap): a byte per plane per line, as the
 * console: (g & m1) ^ m2 with m1 where fg and bg differ, m2 where bg is set; bold smears one pixel, underline is the
 * last line, inverse swaps the pens. On an 8-pixel column a byte; else two, masked. */
void bm_text(struct bm *b, int x, int y, const u8 *glyph, int fg, int bg, int attr, const struct rect *clipr)
{
    struct rect c = *clipr, cell = { (s16)x, (s16)y, (s16)(x + 8), (s16)(y + 8) };
    if (!b->p || !clip_bm(b, &c) || !r_and(&c, &c, &cell))
        return;
    if (attr & TA_INV) { int t = fg; fg = bg; bg = t; }
    if (b == &scr)
        dirty_add(&c);
    if (use_blit)
        blit_idle();
    nglyphs++;
    npix += (u32)(c.x1 - c.x0) * (u32)(c.y1 - c.y0);
#ifdef ZENITH
    if (DEEP_BM(b)) {
        dp_glyph(DPM(b), x, y, glyph, pen_rgb[fg & 15], pen_rgb[bg & 15],
                 (attr & TA_BOLD ? FBA_BOLD : 0) | (attr & TA_UNDER ? FBA_UNDER : 0), FBR(c));
        return;
    }
#endif
    if (CHUNKY_BM(b)) {
        fb_glyph(&(struct fbmap){ b->p, b->stride }, x, y, glyph, fg, bg,
                 (attr & TA_BOLD ? FBA_BOLD : 0) | (attr & TA_UNDER ? FBA_UNDER : 0), FBR(c));
        return;
    }
    int sh = x & 7, bx = x >> 3;
    if (!sh && c.x0 == x && c.x1 == x + 8) {    /* a whole cell on an 8-pixel column (a terminal's): a byte a plane */
        u8 m1[4], m2[4];
        for (int k = 0; k < b->depth && k < 4; k++) {
            int f = fg >> k & 1, bk = bg >> k & 1;
            m1[k] = f != bk ? 0xFF : 0;
            m2[k] = bk ? 0xFF : 0;
        }
        u8 *l = b->p + (u32)c.y0 * b->stride + (u32)bx;
        for (int row = c.y0 - y; row < c.y1 - y; row++, l += b->stride) {
            u8 g = glyph[row];
            if (attr & TA_BOLD)
                g = (u8)(g | g >> 1);
            if ((attr & TA_UNDER) && row == 7)
                g = 0xFF;
            u8 *q = l;
            for (int k = 0; k < b->depth; k++, q += b->bpr)
                *q = (u8)((g & m1[k]) ^ m2[k]);
        }
        return;
    }
    u16 cm = 0;                         /* the bits of the cell inside the clip, over the two bytes: the same each row */
    for (int px = c.x0; px < c.x1; px++)
        cm |= (u16)(0x8000 >> (px - (bx << 3)));
    for (int row = c.y0 - y; row < c.y1 - y; row++) {
        u8 g = glyph[row];
        if (attr & TA_BOLD)
            g = (u8)(g | g >> 1);
        if ((attr & TA_UNDER) && row == 7)
            g = 0xFF;
        u16 gw = (u16)(g << (8 - sh));
        u8 *l = b->p + (u32)(y + row) * b->stride;
        for (int k = 0; k < b->depth; k++, l += b->bpr) {
            int f = fg >> k & 1, bk = bg >> k & 1;
            u16 v = (u16)(f == bk ? (f ? 0xFFFF : 0) : f ? gw : (u16)~gw);
            u8 hi = (u8)(cm >> 8), lo = (u8)cm;
            if (hi)
                l[bx] = (u8)((l[bx] & ~hi) | ((v >> 8) & hi));
            if (lo && bx + 1 < b->bpr)
                l[bx + 1] = (u8)((l[bx + 1] & ~lo) | (v & lo));
        }
    }
}

/* a text run of the desktop's font (font.c builds it in fast RAM): rows of mask bytes, mask[0] at the bitmap's byte
 * column bx0, line y0, ms bytes a row; pixels x0..x1-1 written in pens fg (mask 1) on bg (mask 0). One write a byte
 * a plane, as bm_text's whole cell: only the two edge bytes of a row are read (chip RAM is slow to read). Clipped to
 * the bitmap here. */
void bm_mask(struct bm *b, int bx0, int y0, int rows, const u8 *mask, int ms, int x0, int x1, int fg, int bg)
{
    struct rect c = { (s16)x0, (s16)y0, (s16)x1, (s16)(y0 + rows) };
    if (!b->p || !clip_bm(b, &c) || c.x0 < bx0 * 8 || c.x1 > (bx0 + ms) * 8)
        return;
    if (b == &scr)
        dirty_add(&c);
    if (use_blit)
        blit_idle();
    npix += (u32)(c.x1 - c.x0) * (u32)(c.y1 - c.y0);
#ifdef ZENITH
    if (DEEP_BM(b)) {
        dp_mask(DPM(b), bx0, y0, mask, ms, FBR(c), pen_rgb[fg & 15], pen_rgb[bg & 15]);
        return;
    }
#endif
    if (CHUNKY_BM(b)) {
        fb_mask(&(struct fbmap){ b->p, b->stride }, bx0, y0, mask, ms, FBR(c), fg, bg);
        return;
    }
    u8 m1[8], m2[8];
    for (int k = 0; k < b->depth && k < 8; k++) {
        int f = fg >> k & 1, bk = bg >> k & 1;
        m1[k] = f != bk ? 0xFF : 0;
        m2[k] = bk ? 0xFF : 0;
    }
    int q0 = c.x0 >> 3, q1 = (c.x1 - 1) >> 3;
    u8 lm = (u8)(0xFF >> (c.x0 & 7)), rm = (u8)(0xFF << (7 - ((c.x1 - 1) & 7)));
    if (q0 == q1)
        lm &= rm;
    for (int y = c.y0; y < c.y1; y++) {
        const u8 *g = mask + (u32)(y - y0) * (u32)ms;   /* g[q - bx0]: the mask's byte for the column byte q */
        u8 *l = b->p + (u32)y * b->stride;
        for (int k = 0; k < b->depth; k++, l += b->bpr) {
            u8 a = m1[k], z = m2[k];
            int q = q0;
            if (lm != 0xFF)
                l[q] = (u8)((l[q] & ~lm) | (((g[q - bx0] & a) ^ z) & lm)), q++;
            if (lm != 0xFF && q0 == q1)
                continue;
            int e = rm != 0xFF ? q1 : q1 + 1;
            for (; q < e && ((unsigned long)(l + q) & 3); q++)
                l[q] = (u8)((g[q - bx0] & a) ^ z);
            if (q + 4 <= e) {           /* (chip RAM takes four bytes in the time of one) */
                u32 a4 = a ? ~0u : 0, z4 = z ? ~0u : 0;
                for (; q + 4 <= e; q += 4)
                    *(u32 *)(void *)(l + q) = (*(const long_any *)(g + q - bx0) & a4) ^ z4;
            }
            for (; q < e; q++)
                l[q] = (u8)((g[q - bx0] & a) ^ z);
            if (rm != 0xFF && q1 >= q)
                l[q1] = (u8)((l[q1] & ~rm) | (((g[q1 - bx0] & a) ^ z) & rm));
        }
    }
}
