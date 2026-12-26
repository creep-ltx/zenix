/* SPDX-License-Identifier: GPL-2.0-only */
/* Base's record store: pages, their cache, the rollback journal and counted B+trees (zdb.h; DESIGN D127 19,
 * docs/d127-office.md).
 *
 * A page: u8 kind, u8 0, u16 n, u16 top, u16 frag, u32 extra, then n u16 places of cells (sorted by key), the cells
 * themselves from `top` up to the checksum in the last 4 bytes. A leaf's cell: u8 key length, u16 value length (bit
 * 15: the value lies in pages of its own, and here are u32 its length and u32 its first page), the key, the value. An
 * inner page's cell: u32 child, u32 how many keys lie under it, u8 key length, the smallest key that may lie under it
 * (the first cell's key counts as less than everything). A tree's first page never moves: when it splits, its halves
 * go to two new pages. A page that empties is given back and taken out of its parent; half-empty pages are not joined.
 *
 * The journal (file 1) is groups, each 32 bytes ("ZBJ1", the store's id, a nonce, the pages the file had, its count
 * of commits, the group's pages, a checksum) and then for each page its number, its bytes as they were and a checksum
 * over both and the nonce. The order that makes a power cut harmless, whichever of the writes not yet synced reach
 * the disk: a page's old bytes are in a group, and that group whole on the disk, before the page is written; a step
 * ends by writing the changed pages, syncing, spoiling the first group's header and syncing again. */
#include "zdb.h"

enum { PK_LEAF = 1, PK_INNER, PK_OVF, PK_FREE };
#define HDR 12
#define END (ZDB_PAGE - 4)
#define OVF_DATA (END - HDR)
#define JHDR 32
#define JENT (ZDB_PAGE + 8)
#define VERSION 1

static inline unsigned g16(const u8 *p) { return (unsigned)p[0] << 8 | p[1]; }
static inline void p16(u8 *p, unsigned v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }
static inline unsigned g32(const u8 *p) { return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]; }
static inline void p32(u8 *p, unsigned v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
#define ZDB_INLINES
#ifdef __mc68000__
#define W32(p) (*(const unsigned *)(p))         /* (the pages are malloc's: even) */
#else
#define W32(p) g32(p)
#endif
static unsigned sum(const u8 *p, unsigned seed)
{
    unsigned a = seed + 0x5A42u, b = 0;
    for (int i = 0; i < END; i += 4) { a += W32(p + i); b += a; }
    return a ^ (b << 7 | b >> 25);
}

/* ================================================================ a page's cells */
#define KIND(d) ((d)[0])
#define N(d) ((int)g16((d) + 2))
#define TOP(d) ((int)g16((d) + 4))
#define SLOT(d, i) ((int)g16((d) + HDR + 2 * (i)))
static int csize(const u8 *d, int off)
{
    if (KIND(d) == PK_INNER) return 9 + d[off + 8];
    unsigned v = g16(d + off + 1);
    return 3 + d[off] + (v & 0x8000 ? 8 : (int)v);
}
/* a page as read: everything a later look relies on */
static int pcheck(const u8 *d)
{
    int k = KIND(d), n = N(d), top = TOP(d);
    if (k == PK_FREE) return 0;
    if (k == PK_OVF) return n <= OVF_DATA ? 0 : -EIO;
    if (k != PK_LEAF && k != PK_INNER) return -EIO;
    if (HDR + 2 * n > top || top > END) return -EIO;
    for (int i = 0; i < n; i++) {
        int o = SLOT(d, i);
        if (o < top || o + (k == PK_INNER ? 9 : 3) > END) return -EIO;
        if (d[o + (k == PK_INNER ? 8 : 0)] > ZDB_KEY || o + csize(d, o) > END) return -EIO;
        if (k == PK_LEAF && !(g16(d + o + 1) & 0x8000) && g16(d + o + 1) > ZDB_INLINE) return -EIO;
    }
    return 0;
}
static void pinit(u8 *d, int kind) { unsigned x = g32(d + 8); memset(d, 0, HDR); d[0] = (u8)kind; p16(d + 4, END); p32(d + 8, x); }
static const u8 *ckey(const u8 *d, int i, int *klen)
{
    int o = SLOT(d, i);
    if (KIND(d) == PK_INNER) { *klen = d[o + 8]; return d + o + 9; }
    *klen = d[o];
    return d + o + 3;
}
static int kcmp(const u8 *a, int an, const u8 *b, int bn)
{
    int r = memcmp(a, b, (size_t)(an < bn ? an : bn));
    return r ? r : an - bn;
}
/* a leaf: the first cell whose key is not below key (*hit: it is the key). An inner page: the cell to go down by */
static int find(const u8 *d, const u8 *key, int klen, int *hit)
{
    int lo = KIND(d) == PK_INNER, hi = N(d), same = 0;
    while (lo < hi) {
        int m = (lo + hi) / 2, n, r;
        const u8 *k = ckey(d, m, &n);
        r = kcmp(k, n, key, klen);
        if (r < 0) lo = m + 1;
        else { hi = m; same = !r; }
    }
    if (hit) *hit = same;
    if (KIND(d) != PK_INNER) return lo;
    return same ? lo : lo - 1;          /* (the key is a cell's smallest: under it) */
}
static int pcount(const u8 *d)
{
    if (KIND(d) != PK_INNER) return N(d);
    int c = 0;
    for (int i = 0; i < N(d); i++) c += (int)g32(d + SLOT(d, i) + 4);
    return c;
}
/* the cells put close again (tmp: a page of room) -> 0, -EIO: they are more than a page holds (a damaged one) */
static int compact(u8 *d, u8 *tmp)
{
    int n = N(d), top = END;
    memcpy(tmp, d, ZDB_PAGE);
    for (int i = 0; i < n; i++) {
        int o = SLOT(tmp, i), s = csize(tmp, o);
        if (top - s < HDR + 2 * n) { memcpy(d, tmp, ZDB_PAGE); return -EIO; }
        top -= s;
        memcpy(d + top, tmp + o, (size_t)s);
        p16(d + HDR + 2 * i, (unsigned)top);
    }
    p16(d + 4, (unsigned)top);
    p16(d + 6, 0);
    return 0;
}
static int room(const u8 *d) { return TOP(d) - HDR - 2 * N(d); }
/* a cell put in at place i -> 0, 1: no room (the page as it was) */
static int cins(u8 *d, int i, const u8 *cell, int s, u8 *tmp)
{
    int n = N(d);
    if (room(d) < s + 2) {
        if (room(d) + (int)g16(d + 6) < s + 2 || compact(d, tmp) || room(d) < s + 2) return 1;
    }
    int top = TOP(d) - s;
    memcpy(d + top, cell, (size_t)s);
    memmove(d + HDR + 2 * i + 2, d + HDR + 2 * i, (size_t)(2 * (n - i)));
    p16(d + HDR + 2 * i, (unsigned)top);
    p16(d + 2, (unsigned)(n + 1));
    p16(d + 4, (unsigned)top);
    return 0;
}
static void cdel(u8 *d, int i)
{
    int n = N(d), s = csize(d, SLOT(d, i));
    memmove(d + HDR + 2 * i, d + HDR + 2 * i + 2, (size_t)(2 * (n - 1 - i)));
    p16(d + 2, (unsigned)(n - 1));
    p16(d + 6, g16(d + 6) + (unsigned)s);
    if (n == 1) { p16(d + 4, END); p16(d + 6, 0); }
}
/* p's cells and one more at place i shared between p and r (an empty page of p's kind): the upper half to r; a cell
 * put at the very end goes there alone, so that keys coming in order fill their pages -> 0, -EIO */
static int csplit(u8 *p, u8 *r, int i, const u8 *cell, int s, u8 *tmp)
{
    int n = N(p), all = s, at, half = 0;
    memcpy(tmp, p, ZDB_PAGE);
    for (int j = 0; j < n; j++) all += csize(tmp, SLOT(tmp, j));
    if (i == n && n > 1) at = n;
    else {
        for (at = 0; at < n; at++) {
            int j = at < i ? at : at - 1;
            half += at == i ? s : csize(tmp, SLOT(tmp, j));
            if (2 * half >= all) { at++; break; }
        }
        if (at > n) at = n;
        if (at < 1) at = 1;
    }
    pinit(p, KIND(tmp));
    for (int j = 0; j <= n; j++) {
        u8 *to = j < at ? p : r;
        const u8 *c = j == i ? cell : tmp + SLOT(tmp, j < i ? j : j - 1);
        if (cins(to, j < at ? j : j - at, c, j == i ? s : csize(tmp, SLOT(tmp, j < i ? j : j - 1)), 0)) return -EIO;   /* (no room in an empty page: damaged) */
    }
    return 0;
}

/* ================================================================ the cache and the journal */
static void unhash(struct zdb *db, struct zpg *p)
{
    short *at = &db->hhead[p->no & (unsigned)(db->nh - 1)], me = (short)(p - db->pg);
    while (*at >= 0 && *at != me) at = &db->pg[*at].hnext;
    if (*at == me) *at = p->hnext;
    p->used = 0;
}
static unsigned jsum(const unsigned w[6]) { unsigned a = 0x4A5A; for (int i = 0; i < 6; i++) a = (a << 5 | a >> 27) ^ (w[i] + 0x9E3779B9u * (unsigned)(i + 1)); return a; }
/* the group of pages journaled since the last one gets its header, and all of it is on the disk: from now on the
 * pages themselves may be written */
static int jflush(struct zdb *db)
{
    u8 h[JHDR];
    unsigned w[6] = { 0x5A424A31u, db->id, db->nonce, db->tx_npages, db->tx_commits, db->jgn };
    int r;
    if (!db->jgn) return 0;
    memset(h, 0, sizeof h);
    for (int i = 0; i < 6; i++) p32(h + 4 * i, w[i]);
    p32(h + 24, jsum(w));
    if ((r = db->io.write(db->io.ctx, 1, db->jgrp, h, JHDR)) < 0 || (r = db->io.sync(db->io.ctx)) < 0) return db->err = r;
    db->syncs++;
    db->jopen = 1;
    db->jgrp = db->jpos;
    db->jpos += JHDR;
    db->jgn = 0;
    return 0;
}
/* every changed page to the file, the journal on the disk first */
static int spill(struct zdb *db)
{
    int r;
    if (jflush(db)) return db->err;
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < db->ncache; i++) {         /* (page 0, the header, last) */
        struct zpg *p = &db->pg[i];
        if (!p->used || !p->dirty || (p->no == 0) != pass) continue;
        p32(p->d + END, sum(p->d, p->no));
        if ((r = db->io.write(db->io.ctx, 0, p->no * ZDB_PAGE, p->d, ZDB_PAGE)) < 0) return db->err = r;
        db->writes++;
        if (!p->pin) p->dirty = 0;      /* (one in use may change again without a word) */
    }
    return 0;
}
static struct zpg *pget(struct zdb *db, unsigned no, int fresh)
{
    struct zpg *p;
    if (db->err) return 0;
    if (no >= db->npages) { db->err = -EIO; return 0; }
    for (int i = db->hhead[no & (unsigned)(db->nh - 1)]; i >= 0; i = db->pg[i].hnext)
        if (db->pg[i].no == no) { p = &db->pg[i]; p->pin++; p->tick = ++db->tick; return p; }
    int best = -1;
    for (int i = 0; i < db->ncache; i++) {
        p = &db->pg[i];
        if (!p->used) { best = i; break; }
        if (!p->pin && (best < 0 || p->tick < db->pg[best].tick)) best = i;
    }
    if (best < 0) { db->err = -ENOMEM; return 0; }
    p = &db->pg[best];
    if (p->used) {
        if (p->dirty && spill(db) < 0) return 0;
        unhash(db, p);
    }
    if (fresh) memset(p->d, 0, ZDB_PAGE);
    else {
        int r = db->io.read(db->io.ctx, 0, no * ZDB_PAGE, p->d, ZDB_PAGE);
        if (r != ZDB_PAGE || g32(p->d + END) != sum(p->d, no) || (no && pcheck(p->d))) { db->err = r < 0 ? r : -EIO; return 0; }
        db->reads++;
    }
    p->no = no;
    p->dirty = 0;
    p->used = 1;
    p->pin = 1;
    p->tick = ++db->tick;
    p->hnext = db->hhead[no & (unsigned)(db->nh - 1)];
    db->hhead[no & (unsigned)(db->nh - 1)] = (short)best;
    return p;
}
static void pput(struct zpg *p) { if (p) p->pin--; }
/* p is about to change: its bytes as the file has them go to the journal first */
static int pdirty(struct zdb *db, struct zpg *p)
{
    if (db->err) return db->err;
    if (!db->tx) return db->err = -EINVAL;
    if (!p->dirty && p->no < db->tx_npages && !(db->jmap[p->no >> 3] >> (p->no & 7) & 1)) {
        int r;
        p32(db->jbuf, p->no);
        memcpy(db->jbuf + 4, p->d, ZDB_PAGE);
        p32(db->jbuf + 4 + ZDB_PAGE, sum(db->jbuf + 4, p->no ^ db->nonce) ^ g32(p->d + END));
        if ((r = db->io.write(db->io.ctx, 1, db->jpos, db->jbuf, JENT)) < 0) return db->err = r;
        db->jpos += JENT;
        db->jgn++;
        db->jmap[p->no >> 3] |= (u8)(1 << (p->no & 7));
    }
    p->dirty = 1;
    db->changed = 1;
    return 0;
}
static int hdr_read(struct zdb *db, const u8 *d)
{
    if (memcmp(d, "FORM", 4) || memcmp(d + 8, "ZBASHEAD", 8) || g32(d + END) != sum(d, 0)) return -EINVAL;
    if (g16(d + 16) != VERSION || g16(d + 18) != 12) return -ENOTSUP;
    db->npages = g32(d + 20);
    db->freehead = g32(d + 24);
    db->nfree = g32(d + 28);
    db->cat = g32(d + 32);
    db->id = g32(d + 36);
    db->commits = g32(d + 40);
    if (!db->npages || db->npages > ZDB_MAXPAGES || db->cat >= db->npages || db->freehead >= db->npages) return -EINVAL;
    return 0;
}
static int hdr_write(struct zdb *db)
{
    struct zpg *p = pget(db, 0, db->tx_npages == 0);
    if (!p || pdirty(db, p)) { pput(p); return db->err; }
    u8 *d = p->d;
    memcpy(d, "FORM", 4);
    p32(d + 4, ZDB_PAGE - 8);
    memcpy(d + 8, "ZBASHEAD", 8);
    p16(d + 16, VERSION);
    p16(d + 18, 12);
    p32(d + 20, db->npages);
    p32(d + 24, db->freehead);
    p32(d + 28, db->nfree);
    p32(d + 32, db->cat);
    p32(d + 36, db->id);
    p32(d + 40, db->commits);
    pput(p);
    return 0;
}
static void cache_drop(struct zdb *db)
{
    for (int i = 0; i < db->ncache; i++) db->pg[i].used = db->pg[i].dirty = db->pg[i].pin = 0;
    for (int i = 0; i < db->nh; i++) db->hhead[i] = -1;
}
static int jspoil(struct zdb *db)
{
    u8 z[JHDR];
    int r;
    memset(z, 0, sizeof z);
    if ((r = db->io.write(db->io.ctx, 1, 0, z, JHDR)) < 0) return r;
    db->syncs++;
    if ((r = db->io.sync(db->io.ctx)) < 0) return r;
    db->jopen = 0;                      /* (only now: while it may still be played back, a failure is undone by it) */
    return 0;
}
/* a group's header at off, sound -> 1, its words in w */
static int jhead(struct zdb *db, unsigned off, unsigned w[6])
{
    u8 h[JHDR];
    if (db->io.read(db->io.ctx, 1, off, h, JHDR) != JHDR) return 0;
    for (int i = 0; i < 6; i++) w[i] = g32(h + 4 * i);
    return w[0] == 0x5A424A31u && g32(h + 24) == jsum(w) && w[3] <= ZDB_MAXPAGES && w[5] && w[5] <= ZDB_MAXPAGES;
}
/* the pages of the journal back where they were: group by group, a group only when every page of it is sound (one
 * that is not was never on the disk whole, and then no page of it had been written over) */
static int jreplay(struct zdb *db)
{
    unsigned w[6], off = 0, nonce = 0, np = 0;
    int r;
    while (jhead(db, off, w) && (!off || w[2] == nonce)) {
        nonce = w[2];
        np = w[3];
        for (int pass = 0; pass < 2; pass++) for (unsigned k = 0; k < w[5]; k++) {
            if (db->io.read(db->io.ctx, 1, off + JHDR + k * JENT, db->jbuf, JENT) != JENT) goto done;
            unsigned no = g32(db->jbuf);
            if (no >= np || g32(db->jbuf + 4 + ZDB_PAGE) != (sum(db->jbuf + 4, no ^ nonce) ^ g32(db->jbuf + 4 + END))) goto done;
            if (pass && (r = db->io.write(db->io.ctx, 0, no * ZDB_PAGE, db->jbuf + 4, ZDB_PAGE)) < 0) return r;
        }
        off += JHDR + w[5] * JENT;
    }
done:
    if ((r = db->io.sync(db->io.ctx)) < 0) return r;
    return jspoil(db);
}
int zdb_begin(struct zdb *db)
{
    if (db->tx++) return db->err;
    db->err = db->dead ? -EIO : 0;
    db->tx_npages = db->npages;
    db->tx_commits = db->commits;
    db->nonce = db->nonce * 1103515245u + 12345u + db->commits;
    db->changed = 0;
    db->jgrp = 0;
    db->jpos = JHDR;
    db->jgn = db->jopen = 0;
    free(db->jmap);
    if (!(db->jmap = calloc(1, db->npages / 8 + 1))) db->err = -ENOMEM;
    return db->err;
}
int zdb_rollback(struct zdb *db)
{
    u8 *d = db->tmp;
    int r = 0, e = db->err;
    db->tx = 0;
    db->seq++;
    cache_drop(db);
    if (db->jopen) r = jreplay(db);
    db->err = 0;
    if (!r && (db->io.read(db->io.ctx, 0, 0, d, ZDB_PAGE) != ZDB_PAGE || hdr_read(db, d))) r = -EIO;
    if (!r && db->commits != db->tx_commits) r = -EIO;  /* (the journal was spoiled but not surely on the disk: the step
                                                         * is neither saved nor undone until the file is opened again) */
    if (r) { db->err = r; db->dead = 1; }       /* (the file cannot be put right now: nothing more is done to it) */
    return e ? e : r;
}
int zdb_commit(struct zdb *db)
{
    int r;
    if (db->tx > 1) { db->tx--; return db->err; }
    if (!db->tx) return -EINVAL;
    if (!db->err && db->changed) {
        db->commits++;
        hdr_write(db);
        if (!db->err) spill(db);
        if (!db->err && (r = db->io.sync(db->io.ctx)) < 0) db->err = r;
        db->syncs++;
        if (!db->err && db->jopen && (r = jspoil(db)) < 0) db->err = r;
    }
    if (db->err) return zdb_rollback(db);
    db->tx = 0;
    return 0;
}
void zdb_close(struct zdb *db)
{
    if (!db) return;
    if (db->tx) zdb_rollback(db);
    for (int i = 0; db->pg && i < db->ncache; i++) free(db->pg[i].d);
    free(db->pg); free(db->hhead); free(db->tmp); free(db->cell); free(db->jbuf); free(db->jmap);
    free(db);
}
struct zdb *zdb_open(const struct zdb_io *io, int cache, int create, unsigned seed, int *err)
{
    struct zdb *db = calloc(1, sizeof *db);
    unsigned w[6];
    int r = -ENOMEM, hot;
    if (cache < ZDB_MINCACHE) cache = ZDB_MINCACHE;
    if (cache > 16384) cache = 16384;
    if (!db) goto bad;
    db->io = *io;
    db->ncache = cache;
    for (db->nh = 16; db->nh < 2 * cache; db->nh *= 2) ;
    db->pg = calloc((size_t)cache, sizeof *db->pg);
    db->hhead = malloc((size_t)db->nh * sizeof *db->hhead);
    db->tmp = malloc(ZDB_PAGE);
    db->cell = malloc(16 + ZDB_KEY + ZDB_INLINE);
    db->jbuf = malloc(JENT);
    if (!db->pg || !db->hhead || !db->tmp || !db->cell || !db->jbuf) goto bad;
    for (int i = 0; i < cache; i++) if (!(db->pg[i].d = malloc(ZDB_PAGE))) goto bad;
    cache_drop(db);
    db->nonce = db->seed = seed;
    hot = jhead(db, 0, w);
    r = db->io.read(db->io.ctx, 0, 0, db->tmp, ZDB_PAGE);
    if (r < 0) goto bad;
    if (r == 0 && !hot) {               /* an empty file */
        if (!create) { r = -ENOENT; goto bad; }
        db->npages = 1;
        db->id = seed | 1;
        zdb_begin(db);
        db->tx_npages = 0;
        db->changed = 1;
        db->cat = bt_create(db);
        if ((r = zdb_commit(db)) < 0) goto bad;
        *err = 0;
        return db;
    }
    int ok = r == ZDB_PAGE && !hdr_read(db, db->tmp);
    if (hot && (!ok || (db->id == w[1] && (db->commits == w[4] || db->commits == w[4] + 1)))) {
        if ((r = jreplay(db)) < 0) goto bad;
        r = db->io.read(db->io.ctx, 0, 0, db->tmp, ZDB_PAGE);
    } else if (hot) jspoil(db);         /* (another file's, or an older one's: never played back) */
    r = r < 0 ? r : r != ZDB_PAGE ? -EINVAL : hdr_read(db, db->tmp);
    if (r) goto bad;
    *err = 0;
    return db;
bad:
    *err = r;
    zdb_close(db);
    return 0;
}

/* ================================================================ pages given and taken back */
static struct zpg *palloc(struct zdb *db, int kind)
{
    struct zpg *p;
    if (db->freehead) {
        unsigned no = db->freehead;
        if (!(p = pget(db, no, 0))) return 0;
        if (KIND(p->d) != PK_FREE || g32(p->d + 8) >= db->npages || g32(p->d + 8) == no) { pput(p); db->err = -EIO; return 0; }
        db->freehead = g32(p->d + 8);
        if (db->nfree) db->nfree--;
    } else {
        if (db->npages >= ZDB_MAXPAGES) { db->err = -EFBIG; return 0; }
        db->npages++;
        if (!(p = pget(db, db->npages - 1, 1))) { db->npages--; return 0; }
    }
    if (pdirty(db, p)) { pput(p); return 0; }
    memset(p->d, 0, ZDB_PAGE);
    pinit(p->d, kind);
    return p;
}
static int pfree(struct zdb *db, struct zpg *p)         /* (p is given back too) */
{
    if (!pdirty(db, p)) {
        memset(p->d, 0, HDR);
        p->d[0] = PK_FREE;
        p32(p->d + 8, db->freehead);
        db->freehead = p->no;
        db->nfree++;
    }
    pput(p);
    return db->err;
}
static int ovf_free(struct zdb *db, unsigned no, unsigned len)
{
    for (unsigned left = len / OVF_DATA + 2; no && left; left--) {
        struct zpg *p = pget(db, no, 0);
        if (!p) return db->err;
        if (KIND(p->d) != PK_OVF) { pput(p); return db->err = -EIO; }
        no = g32(p->d + 8);
        if (pfree(db, p)) return db->err;
    }
    return 0;
}
static unsigned ovf_write(struct zdb *db, const u8 *v, int len)
{
    unsigned first = 0;
    struct zpg *prev = 0;
    while (len > 0 && !db->err) {
        struct zpg *p = palloc(db, PK_OVF);
        int n = len < OVF_DATA ? len : OVF_DATA;
        if (!p) break;
        p16(p->d + 2, (unsigned)n);
        memcpy(p->d + HDR, v, (size_t)n);
        if (prev) { p32(prev->d + 8, p->no); pput(prev); } else first = p->no;
        prev = p;
        v += n;
        len -= n;
    }
    pput(prev);
    return db->err ? 0 : first;
}
static int ovf_read(struct zdb *db, unsigned no, unsigned len, u8 *out, int cap)
{
    unsigned got = 0;
    while (got < len) {
        struct zpg *p = pget(db, no, 0);
        if (!p) return db->err;
        unsigned n = (unsigned)N(p->d);
        if (KIND(p->d) != PK_OVF || !n || n > len - got) { pput(p); return -EIO; }
        if ((int)got < cap) memcpy(out + got, p->d + HDR, (int)(got + n) > cap ? (size_t)cap - got : n);
        got += n;
        no = g32(p->d + 8);
        pput(p);
        if (!no && got < len) return -EIO;
    }
    return (int)len;
}

static void fresh(struct zdb *db) { if (!db->tx && !db->dead) db->err = 0; }      /* (a failed look is not a failed step) */

/* ================================================================ trees */
unsigned bt_create(struct zdb *db)
{
    struct zpg *p = palloc(db, PK_LEAF);
    if (!p) return 0;
    unsigned no = p->no;
    pput(p);
    return no;
}
/* down to the leaf where key lies or would lie: the pages and the cells gone by in c; the leaf's page is given, held */
static struct zpg *descend(struct zdb *db, struct btcur *c, unsigned root, const u8 *key, int klen, int rank, int *before)
{
    unsigned no = root;
    c->root = root;
    c->seq = db->seq;
    c->steps = 0;
    if (before) *before = key ? 0 : rank;
    for (int d = 0; d < ZDB_DEPTH; d++) {
        struct zpg *p = pget(db, no, 0);
        if (!p) return 0;
        c->pg[d] = no;
        c->depth = d + 1;
        if (KIND(p->d) == PK_LEAF) return p;
        if (KIND(p->d) != PK_INNER || !N(p->d)) { pput(p); db->err = -EIO; return 0; }
        int i;
        if (key) {
            i = find(p->d, key, klen, 0);
            if (before) for (int j = 0; j < i; j++) *before += (int)g32(p->d + SLOT(p->d, j) + 4);
        } else {
            for (i = 0; i < N(p->d) - 1; i++) {
                int n = (int)g32(p->d + SLOT(p->d, i) + 4);
                if (rank < n) break;
                rank -= n;
            }
            *before = rank;
        }
        c->at[d] = (u16)i;
        no = g32(p->d + SLOT(p->d, i));
        pput(p);
        if (!no || no == root) break;
    }
    db->err = -EIO;
    return 0;
}
int bt_count(struct zdb *db, unsigned root)
{
    fresh(db);
    struct zpg *p = pget(db, root, 0);
    if (!p) return db->err;
    int n = KIND(p->d) == PK_LEAF || KIND(p->d) == PK_INNER ? pcount(p->d) : -EIO;
    pput(p);
    return n < 0 ? -EIO : n;
}
unsigned bt_user(struct zdb *db, unsigned root)
{
    fresh(db);
    struct zpg *p = pget(db, root, 0);
    if (!p) return 0;
    unsigned v = g32(p->d + 8);
    pput(p);
    return v;
}
int bt_setuser(struct zdb *db, unsigned root, unsigned v)
{
    struct zpg *p = pget(db, root, 0);
    if (!p) return db->err;
    if (!pdirty(db, p)) p32(p->d + 8, v);
    pput(p);
    return db->err;
}
static int leaf_val(struct zdb *db, const u8 *d, int i, u8 *val, int cap)
{
    int o = SLOT(d, i), k = d[o];
    unsigned v = g16(d + o + 1);
    if (!(v & 0x8000)) { if (val) memcpy(val, d + o + 3 + k, (int)v < cap ? v : (size_t)cap); return (int)v; }
    unsigned len = g32(d + o + 3 + k), first = g32(d + o + 7 + k);
    if (len > ZDB_VAL) return -EIO;
    return val ? ovf_read(db, first, len, val, cap) : (int)len;
}
int bt_get(struct zdb *db, unsigned root, const void *key, int klen, void *val, int cap)
{
    fresh(db);
    struct btcur c;
    int hit, r = -ENOENT;
    struct zpg *p = descend(db, &c, root, key, klen, 0, 0);
    if (!p) return db->err;
    int i = find(p->d, key, klen, &hit);
    if (hit) r = leaf_val(db, p->d, i, val, cap);
    pput(p);
    return db->err ? db->err : r;
}
int bt_rank(struct zdb *db, unsigned root, const void *key, int klen)
{
    fresh(db);
    struct btcur c;
    int before;
    struct zpg *p = descend(db, &c, root, key, klen, 0, &before);
    if (!p) return db->err;
    before += find(p->d, key, klen, 0);
    pput(p);
    return before;
}
/* the counts along the way down changed by k */
static int recount(struct zdb *db, const struct btcur *c, int k)
{
    for (int d = 0; d < c->depth - 1; d++) {
        struct zpg *p = pget(db, c->pg[d], 0);
        if (!p) return db->err;
        if (!pdirty(db, p)) { u8 *e = p->d + SLOT(p->d, c->at[d]) + 4; p32(e, g32(e) + (unsigned)k); }
        pput(p);
    }
    return db->err;
}
/* a cell put into the page at level d of the way down, at place i; a page that is full splits, and its parent gets
 * the new half's cell the same way */
static int insert(struct zdb *db, struct btcur *c, int d, int i, const u8 *cell, int s)
{
    u8 up[16 + ZDB_KEY];
    for (;;) {
        struct zpg *p = pget(db, c->pg[d], 0), *r, *l = 0;
        if (!p || pdirty(db, p)) { pput(p); return db->err; }
        if (!cins(p->d, i, cell, s, db->tmp)) { pput(p); return 0; }
        if (!(r = palloc(db, KIND(p->d)))) { pput(p); return db->err; }
        if (d == 0) {                   /* the first page stays: its cells go to two new ones */
            if (!(l = palloc(db, KIND(p->d)))) { pput(p); pput(r); return db->err; }
            memcpy(l->d, p->d, END);
            p32(l->d + 8, 0);
        }
        u8 *from = l ? l->d : p->d;
        /* (cell may lie in db->tmp's user: copy first when it is `up`) */
        if (csplit(from, r->d, i, cell, s, db->tmp)) { pput(p); pput(r); pput(l); return db->err = -EIO; }
        int kn;
        const u8 *k = ckey(r->d, 0, &kn);
        p32(up, r->no);
        p32(up + 4, (unsigned)pcount(r->d));
        up[8] = (u8)kn;
        memcpy(up + 9, k, (size_t)kn);
        unsigned lc = (unsigned)pcount(from);
        if (l) {
            u8 first[9];
            pinit(p->d, PK_INNER);
            p32(first, l->no);
            p32(first + 4, lc);
            first[8] = 0;
            cins(p->d, 0, first, 9, 0);
            cins(p->d, 1, up, 9 + kn, 0);
            pput(p); pput(r); pput(l);
            return 0;
        }
        pput(p); pput(r);
        d--;                            /* the parent: the left half's count, the right half's cell after it */
        if (!(p = pget(db, c->pg[d], 0)) || pdirty(db, p)) { pput(p); return db->err; }
        p32(p->d + SLOT(p->d, c->at[d]) + 4, lc);
        pput(p);
        i = c->at[d] + 1;
        memcpy(db->cell, up, (size_t)(9 + kn));
        cell = db->cell;
        s = 9 + kn;
    }
}
int bt_put(struct zdb *db, unsigned root, const void *key, int klen, const void *val, int vlen)
{
    struct btcur c;
    int hit, s, had = 0;
    if (db->err) return db->err;
    if (!db->tx) return -EINVAL;
    if (klen < 0 || klen > ZDB_KEY || vlen < 0 || vlen > ZDB_VAL) return -E2BIG;
    struct zpg *p = descend(db, &c, root, key, klen, 0, 0);
    if (!p) return db->err;
    int i = find(p->d, key, klen, &hit);
    db->seq++;
    if (hit) {
        int o = SLOT(p->d, i);
        unsigned v = g16(p->d + o + 1);
        if (pdirty(db, p)) { pput(p); return db->err; }
        if (!(v & 0x8000) && (int)v == vlen) { memcpy(p->d + o + 3 + klen, val, (size_t)vlen); pput(p); return 0; }
        if (v & 0x8000) ovf_free(db, g32(p->d + o + 7 + klen), g32(p->d + o + 3 + klen));
        cdel(p->d, i);
        had = 1;
    }
    pput(p);
    if (db->err) return db->err;
    u8 *cell = db->cell;
    cell[0] = (u8)klen;
    memcpy(cell + 3, key, (size_t)klen);
    if (vlen > ZDB_INLINE) {
        unsigned first = ovf_write(db, val, vlen);
        if (!first) return db->err;
        p16(cell + 1, 0x8000);
        p32(cell + 3 + klen, (unsigned)vlen);
        p32(cell + 7 + klen, first);
        s = 11 + klen;
    } else {
        p16(cell + 1, (unsigned)vlen);
        memcpy(cell + 3 + klen, val, (size_t)vlen);
        s = 3 + klen + vlen;
    }
    if (!had && recount(db, &c, 1)) return db->err;
    /* (insert may use db->cell for the cells it hands up: this one is copied into its page before that) */
    return insert(db, &c, c.depth - 1, i, cell, s);
}
int bt_del(struct zdb *db, unsigned root, const void *key, int klen)
{
    struct btcur c;
    int hit;
    if (db->err) return db->err;
    if (!db->tx) return -EINVAL;
    struct zpg *p = descend(db, &c, root, key, klen, 0, 0);
    if (!p) return db->err;
    int i = find(p->d, key, klen, &hit);
    if (!hit) { pput(p); return -ENOENT; }
    db->seq++;
    if (pdirty(db, p)) { pput(p); return db->err; }
    int o = SLOT(p->d, i);
    if (g16(p->d + o + 1) & 0x8000) ovf_free(db, g32(p->d + o + 7 + klen), g32(p->d + o + 3 + klen));
    cdel(p->d, i);
    int empty = !N(p->d);
    pput(p);
    if (recount(db, &c, -1)) return db->err;
    for (int d = c.depth - 1; d > 0 && empty; d--) {    /* an empty page goes, and its cell above it */
        if (!(p = pget(db, c.pg[d], 0)) || pfree(db, p)) return db->err;
        if (!(p = pget(db, c.pg[d - 1], 0)) || pdirty(db, p)) { pput(p); return db->err; }
        cdel(p->d, c.at[d - 1]);
        empty = !N(p->d);
        pput(p);
    }
    for (int k = 0; k < ZDB_DEPTH; k++) {               /* a first page with one child takes its place */
        if (!(p = pget(db, root, 0))) return db->err;
        if (KIND(p->d) != PK_INNER || N(p->d) > 1) { pput(p); break; }
        if (pdirty(db, p)) { pput(p); return db->err; }
        if (!N(p->d)) { pinit(p->d, PK_LEAF); pput(p); break; }
        struct zpg *q = pget(db, g32(p->d + SLOT(p->d, 0)), 0);
        if (!q || q == p) { pput(p); if (q) pput(q); return db->err = db->err ? db->err : -EIO; }
        unsigned x = g32(p->d + 8);
        memcpy(p->d, q->d, END);
        p32(p->d + 8, x);
        pput(p);
        if (pfree(db, q)) return db->err;
    }
    return db->err;
}
/* the leaf at the cursor's end, held; the cursor moved on to the next leaf (dir 1) or the one before (-1) when it
 * stands past this one's cells */
static struct zpg *settle(struct zdb *db, struct btcur *c, int dir)
{
    for (int guard = 0; guard < 1 << 20; guard++) {
        int d = c->depth - 1;
        struct zpg *p = pget(db, c->pg[d], 0);
        if (!p) return 0;
        if (KIND(p->d) != PK_LEAF) { pput(p); db->err = -EIO; return 0; }
        if (c->at[d] < N(p->d)) return p;       /* (at 0xFFFF: before the first) */
        pput(p);
        for (d--; d >= 0; d--) {                /* up to a page with a cell on that side, then down its edge */
            if (!(p = pget(db, c->pg[d], 0))) return 0;
            int n = N(p->d), at = c->at[d] + dir;
            if (KIND(p->d) != PK_INNER || c->at[d] >= n) { pput(p); db->err = -EIO; return 0; }
            if (at < 0 || at >= n) { pput(p); continue; }
            c->at[d] = (u16)at;
            unsigned no = g32(p->d + SLOT(p->d, at));
            pput(p);
            for (d++; d < ZDB_DEPTH; d++) {
                if (!(p = pget(db, no, 0))) return 0;
                c->pg[d] = no;
                c->depth = d + 1;
                int k = KIND(p->d), m = N(p->d);
                if (k == PK_LEAF) { c->at[d] = dir > 0 ? 0 : (u16)(m ? m - 1 : 0xFFFF); pput(p); break; }
                if (k != PK_INNER || !m) { pput(p); db->err = -EIO; return 0; }
                c->at[d] = dir > 0 ? 0 : (u16)(m - 1);
                no = g32(p->d + SLOT(p->d, c->at[d]));
                pput(p);
            }
            if (d >= ZDB_DEPTH) { db->err = -EIO; return 0; }
            break;
        }
        if (d < 0) { c->ok = 0; return 0; }
    }
    db->err = -EIO;
    return 0;
}
static int placed(struct zdb *db, struct btcur *c, struct zpg *p, int i, int dir)
{
    if (!p) return db->err;
    pput(p);
    c->at[c->depth - 1] = (u16)i;
    c->ok = 1;
    p = settle(db, c, dir);
    if (!p) return db->err ? db->err : 0;
    pput(p);
    return 1;
}
int bt_seek(struct zdb *db, struct btcur *c, unsigned root, const void *key, int klen)
{
    fresh(db);
    struct zpg *p = descend(db, c, root, key, klen, 0, 0);
    return placed(db, c, p, p ? find(p->d, key, klen, 0) : 0, 1);
}
int bt_seek_rank(struct zdb *db, struct btcur *c, unsigned root, int n)
{
    fresh(db);
    int at = 0;
    struct zpg *p = descend(db, c, root, 0, 0, n < 0 ? 0 : n, &at);
    if (p && at > N(p->d)) at = N(p->d);
    return placed(db, c, p, at, 1);
}
static int step(struct zdb *db, struct btcur *c, int dir)
{
    fresh(db);
    if (db->err) return db->err;
    if (c->seq != db->seq) return -ESTALE;
    if (!c->ok) return 0;
    if (c->steps++ > db->npages * 1400u) return db->err = -EIO;        /* (more keys than the file can hold: pages that point in a ring) */
    u16 *at = &c->at[c->depth - 1];
    if (dir < 0 && *at == 0) *at = 0xFFFF; else *at = (u16)(*at + dir);
    struct zpg *p = settle(db, c, dir);
    if (!p) return db->err ? db->err : 0;
    pput(p);
    return 1;
}
int bt_next(struct zdb *db, struct btcur *c) { return step(db, c, 1); }
int bt_prev(struct zdb *db, struct btcur *c) { return step(db, c, -1); }
int bt_key(struct zdb *db, const struct btcur *c, void *key)
{
    fresh(db);
    if (db->err) return db->err;
    if (c->seq != db->seq || !c->ok) return -ESTALE;
    struct zpg *p = pget(db, c->pg[c->depth - 1], 0);
    if (!p) return db->err;
    int n = -EIO;
    if (KIND(p->d) == PK_LEAF && c->at[c->depth - 1] < N(p->d)) { const u8 *k = ckey(p->d, c->at[c->depth - 1], &n); memcpy(key, k, (size_t)n); }
    pput(p);
    return n;
}
int bt_val(struct zdb *db, const struct btcur *c, void *val, int cap)
{
    fresh(db);
    if (db->err) return db->err;
    if (c->seq != db->seq || !c->ok) return -ESTALE;
    struct zpg *p = pget(db, c->pg[c->depth - 1], 0);
    if (!p) return db->err;
    int n = -EIO;
    if (KIND(p->d) == PK_LEAF && c->at[c->depth - 1] < N(p->d)) n = leaf_val(db, p->d, c->at[c->depth - 1], val, cap);
    pput(p);
    return db->err ? db->err : n;
}
/* every page of a tree: fn(db, page, arg) for each, leaves' long values first (fn may free the page) */
static int walk(struct zdb *db, unsigned root, int (*fn)(struct zdb *, struct zpg *, void *), void *arg)
{
    unsigned pg[ZDB_DEPTH];
    int at[ZDB_DEPTH], d = 0;
    pg[0] = root;
    at[0] = 0;
    for (unsigned guard = 0; d >= 0; guard++) {
        struct zpg *p = pget(db, pg[d], 0);
        if (!p) return db->err;
        if (guard > 2 * ZDB_MAXPAGES || (KIND(p->d) != PK_LEAF && KIND(p->d) != PK_INNER)) { pput(p); return db->err = -EIO; }
        if (KIND(p->d) == PK_INNER && at[d] < N(p->d)) {
            unsigned no = g32(p->d + SLOT(p->d, at[d]++));
            pput(p);
            if (d + 1 >= ZDB_DEPTH || !no) return db->err = -EIO;
            pg[++d] = no;
            at[d] = 0;
            continue;
        }
        int r = fn(db, p, arg);
        if (r) return r;
        d--;
    }
    return db->err;
}
static int drop_page(struct zdb *db, struct zpg *p, void *arg)
{
    (void)arg;
    for (int i = 0; KIND(p->d) == PK_LEAF && i < N(p->d); i++) {
        int o = SLOT(p->d, i), k = p->d[o];
        if (g16(p->d + o + 1) & 0x8000 && ovf_free(db, g32(p->d + o + 7 + k), g32(p->d + o + 3 + k))) { pput(p); return db->err; }
    }
    return pfree(db, p);
}
int bt_drop(struct zdb *db, unsigned root)
{
    if (!db->tx) return -EINVAL;
    db->seq++;
    return walk(db, root, drop_page, 0);
}

/* ---- the whole file looked through (the tests', and "Check the file") ---- */
struct chk { u8 *seen; int bad; unsigned root; };
static int mark(struct zdb *db, struct chk *k, unsigned no)
{
    if (no >= db->npages || k->seen[no >> 3] >> (no & 7) & 1) { k->bad = 1; return 1; }
    k->seen[no >> 3] |= (u8)(1 << (no & 7));
    return 0;
}
static int check_page(struct zdb *db, struct zpg *p, void *arg)
{
    struct chk *k = arg;
    const u8 *d = p->d;
    int n = N(d), an, bn, used = 0;
    if (mark(db, k, p->no) || (!n && KIND(d) == PK_INNER)) k->bad = 1;
    for (int i = 0; i < n && !k->bad; i++) {
        const u8 *a = ckey(d, i, &an);
        int o = SLOT(d, i);
        used += csize(d, o);
        if (i + 1 < n && (i || KIND(d) == PK_LEAF)) { const u8 *b = ckey(d, i + 1, &bn); if (kcmp(a, an, b, bn) >= 0) k->bad = 1; }
        if (KIND(d) == PK_INNER) {
            struct zpg *c = pget(db, g32(d + o), 0);
            if (!c) { pput(p); return db->err; }
            if (pcount(c->d) != (int)g32(d + o + 4) || !N(c->d)) k->bad = 1;
            pput(c);
        } else if (g16(d + o + 1) & 0x8000) {
            unsigned len = g32(d + o + 3 + an), no = g32(d + o + 7 + an), got = 0;
            while (no && got < len && !k->bad) {
                struct zpg *c;
                if (mark(db, k, no)) break;
                if (!(c = pget(db, no, 0))) { pput(p); return db->err; }
                if (KIND(c->d) != PK_OVF) k->bad = 1;
                got += (unsigned)N(c->d);
                no = g32(c->d + 8);
                pput(c);
            }
            if (got != len || no) k->bad = 1;
        }
    }
    if (used + (int)g16(d + 6) != END - TOP(d)) k->bad = 1;
    pput(p);
    return k->bad ? -EIO : 0;
}
int zdb_check(struct zdb *db, unsigned *roots, int nroots)
{
    struct chk k = { calloc(1, db->npages / 8 + 1), 0, 0 };
    fresh(db);
    unsigned n = 1;
    if (!k.seen) return -ENOMEM;
    k.seen[0] = 1;
    for (int i = -1; i < nroots && !k.bad && !db->err; i++) walk(db, i < 0 ? db->cat : roots[i], check_page, &k);
    for (unsigned no = db->freehead, c = 0; no && !k.bad && !db->err; c++) {
        struct zpg *p;
        if (mark(db, &k, no) || !(p = pget(db, no, 0))) { k.bad = 1; break; }
        if (KIND(p->d) != PK_FREE || c >= db->nfree) k.bad = 1;
        no = g32(p->d + 8);
        pput(p);
    }
    for (unsigned i = 1; i < db->npages; i++) n += k.seen[i >> 3] >> (i & 7) & 1;
    free(k.seen);
    if (db->err) { int e = db->err; if (!db->tx) db->err = 0; return e; }
    return k.bad || n != db->npages ? -EIO : 0;
}
