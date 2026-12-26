/* SPDX-License-Identifier: GPL-2.0-only */
/* tools/base-host-test.sh's program (DESIGN D127 19): Base's record store and its tables on the PC.
 *   base-host-test store SEED ROUNDS     random puts, deletes and looks on several trees against a plain list
 *   base-host-test crash SEED STEPS MODE the same work cut off at every write (MODE 0: the writes up to there reach
 *                                        the disk; 1: any of the ones not synced yet may be lost), opened again
 *   base-host-test fail SEED STEPS MODE  the same work with one write or sync refused (a full disk, a bad sector; the
 *                                        program lives on): MODE 0 that one only, 1 that one and all after it
 *   base-host-test damage SEED N         N damaged copies of a store opened, read and written
 *   base-host-test base                  commands from the input: tables, records, queries, CSV (see cmd())
 * The store's files are memory that stops taking writes when told. */
#include "../display/office/zdb.c"
#include "../display/office/zbase.c"
#include <fcntl.h>
#include <unistd.h>
#include <stdint.h>

/* ---- the files ---- */
struct mfile { u8 *d; unsigned n, cap; };
struct pend { int file; unsigned off, n; u8 *d; };
struct mio { struct mfile cur[2], dur[2]; struct pend *p; int np, cp; long budget, nw; int dead; unsigned rnd; long op, failat, failend; };   /* failat..failend: the writes and syncs refused */
static unsigned rnd(unsigned *s) { *s = *s * 1664525u + 1013904223u; return *s >> 8; }
static void mf_write(struct mfile *f, unsigned off, const void *p, unsigned n)
{
    if (off + n > f->cap) { f->cap = (off + n) * 2 + 65536; f->d = realloc(f->d, f->cap); }
    if (off > f->n) memset(f->d + f->n, 0, off - f->n);
    memcpy(f->d + off, p, n);
    if (off + n > f->n) f->n = off + n;
}
static int m_read(void *ctx, int file, unsigned off, void *p, unsigned n)
{
    struct mio *m = ctx;
    struct mfile *f = &m->cur[file];
    if (m->dead) return -EIO;
    if (off >= f->n) return 0;
    if (n > f->n - off) n = f->n - off;
    memcpy(p, f->d + off, n);
    return (int)n;
}
static int m_write(void *ctx, int file, unsigned off, const void *p, unsigned n)
{
    struct mio *m = ctx;
    if (m->dead) return -EIO;
    if (m->failat && ++m->op >= m->failat && m->op < m->failend) { mf_write(&m->cur[file], off, p, rnd(&m->rnd) % (n + 1)); return -ENOSPC; }
    if (++m->nw > m->budget && m->budget >= 0) { m->dead = 1; n = rnd(&m->rnd) % (n + 1); }     /* the power goes: a part of it */
    mf_write(&m->cur[file], off, p, n);
    if (m->np == m->cp) m->p = realloc(m->p, (size_t)(m->cp = m->cp * 2 + 64) * sizeof *m->p);
    m->p[m->np] = (struct pend){ file, off, n, malloc(n + 1) };
    memcpy(m->p[m->np++].d, p, n);
    return m->dead ? -EIO : 0;
}
static int m_sync(void *ctx)
{
    struct mio *m = ctx;
    if (m->dead) return -EIO;
    if (m->failat && ++m->op >= m->failat && m->op < m->failend) return -EIO;
    for (int i = 0; i < m->np; i++) { mf_write(&m->dur[m->p[i].file], m->p[i].off, m->p[i].d, m->p[i].n); free(m->p[i].d); }
    m->np = 0;
    return 0;
}
/* what the disk has after the power went: mode 0 every write made, 1 any of the ones not synced */
static void m_crash(struct mio *m, int mode)
{
    for (int i = 0; i < m->np; i++) {
        if (!mode || rnd(&m->rnd) & 1) mf_write(&m->dur[m->p[i].file], m->p[i].off, m->p[i].d, m->p[i].n);
        free(m->p[i].d);
    }
    m->np = 0;
    for (int f = 0; f < 2; f++) { m->cur[f].n = 0; mf_write(&m->cur[f], 0, m->dur[f].d ? m->dur[f].d : (u8 *)"", m->dur[f].n); }
    m->dead = 0;
    m->budget = -1;
}
static void m_free(struct mio *m)
{
    for (int i = 0; i < m->np; i++) free(m->p[i].d);
    for (int f = 0; f < 2; f++) { free(m->cur[f].d); free(m->dur[f].d); }
    free(m->p);
    memset(m, 0, sizeof *m);
}
static struct zdb_io m_io(struct mio *m) { return (struct zdb_io){ m_read, m_write, m_sync, m }; }

/* ---- a plain list beside each tree ---- */
struct ent { int kn, vn; u8 k[ZDB_KEY]; u8 *v; };
struct model { struct ent *e; int n, cap; unsigned user; };
static int mfind(struct model *m, const u8 *k, int kn, int *hit)
{
    int lo = 0, hi = m->n;
    *hit = 0;
    while (lo < hi) { int mid = (lo + hi) / 2, r = kcmp(m->e[mid].k, m->e[mid].kn, k, kn); if (r < 0) lo = mid + 1; else { hi = mid; if (!r) *hit = 1; } }
    return lo;
}
static void mput(struct model *m, const u8 *k, int kn, const u8 *v, int vn)
{
    int hit, i = mfind(m, k, kn, &hit);
    if (!hit) {
        if (m->n == m->cap) m->e = realloc(m->e, (size_t)(m->cap = m->cap * 2 + 64) * sizeof *m->e);
        memmove(m->e + i + 1, m->e + i, (size_t)(m->n++ - i) * sizeof *m->e);
        m->e[i].kn = kn;
        memcpy(m->e[i].k, k, (size_t)kn);
    } else free(m->e[i].v);
    m->e[i].vn = vn;
    m->e[i].v = malloc((size_t)vn + 1);
    memcpy(m->e[i].v, v, (size_t)vn);
}
static int mdel(struct model *m, const u8 *k, int kn)
{
    int hit, i = mfind(m, k, kn, &hit);
    if (!hit) return 0;
    free(m->e[i].v);
    memmove(m->e + i, m->e + i + 1, (size_t)(--m->n - i) * sizeof *m->e);
    return 1;
}
static void mcopy(struct model *to, const struct model *from)
{
    for (int i = 0; i < to->n; i++) free(to->e[i].v);
    to->n = 0;
    to->user = from->user;
    for (int i = 0; i < from->n; i++) mput(to, from->e[i].k, from->e[i].kn, from->e[i].v, from->e[i].vn);
}
static unsigned fnv(unsigned h, const void *p, int n) { for (int i = 0; i < n; i++) h = (h ^ ((const u8 *)p)[i]) * 16777619u; return h; }
static unsigned mhash(const struct model *m)
{
    unsigned h = fnv(2166136261u, &m->user, 4);
    for (int i = 0; i < m->n; i++) { h = fnv(h, &m->e[i].kn, 4); h = fnv(h, m->e[i].k, m->e[i].kn); h = fnv(h, &m->e[i].vn, 4); h = fnv(h, m->e[i].v, m->e[i].vn); }
    return h;
}
static u8 big[ZDB_VAL + 8], big2[ZDB_VAL + 8];
static unsigned thash(struct zdb *db, unsigned root, int *bad)
{
    struct btcur c;
    u8 k[ZDB_KEY];
    unsigned u = bt_user(db, root), h = fnv(2166136261u, &u, 4);
    int r = bt_seek(db, &c, root, "", 0), n = 0;
    for (; r > 0; r = bt_next(db, &c), n++) {
        int kn = bt_key(db, &c, k), vn = bt_val(db, &c, big, sizeof big);
        if (kn < 0 || vn < 0) { *bad = 1; break; }
        h = fnv(h, &kn, 4); h = fnv(h, k, kn); h = fnv(h, &vn, 4); h = fnv(h, big, vn);
    }
    if (r < 0 || n != bt_count(db, root)) *bad = 1;
    return h;
}
#define TREES 4
static int fails;
#define FAIL(...) do { printf("FAIL " __VA_ARGS__); printf("\n"); fails++; } while (0)
static int rkey(unsigned *s, u8 *k, int wide)
{
    int n = 1 + (int)(rnd(s) % (wide ? ZDB_KEY : 6));
    for (int i = 0; i < n; i++) k[i] = (u8)('a' + rnd(s) % (wide ? 26 : 4));
    return n;
}
static int rval(unsigned *s, u8 *v)
{
    unsigned t = rnd(s) % 100;
    int n = t < 70 ? (int)(rnd(s) % 60) : t < 92 ? (int)(rnd(s) % 1100) : t < 99 ? (int)(rnd(s) % 9000) : (int)(rnd(s) % ZDB_VAL);
    unsigned x = rnd(s);
    for (int i = 0; i < n; i++) v[i] = (u8)(x + (unsigned)i * 7);
    return n;
}
static unsigned seqno;
/* one random change to tree t, the same to its list -> 0, or the store's failure */
static int change(struct zdb *db, unsigned root, struct model *m, unsigned *s, int seqkeys)
{
    u8 k[ZDB_KEY];
    unsigned op = rnd(s) % 100;
    int kn, r;
    if (seqkeys) { kn = 4; p32(k, op < 60 ? 1000000u + seqno++ : rnd(s) % 1000); }
    else kn = rkey(s, k, rnd(s) & 1);
    if (op < 60) {
        int vn = rval(s, big2);
        if ((r = bt_put(db, root, k, kn, big2, vn)) < 0) return r;
        mput(m, k, kn, big2, vn);
    } else if (op < 95) {
        if (m->n && (rnd(s) & 1)) { int i = (int)(rnd(s) % (unsigned)m->n); kn = m->e[i].kn; memcpy(k, m->e[i].k, (size_t)kn); }
        r = bt_del(db, root, k, kn);
        if (r < 0 && r != -ENOENT) return r;
        if ((r == 0) != mdel(m, k, kn)) { FAIL("a delete's answer %d", r); return -1; }
    } else {
        unsigned u = rnd(s);
        if ((r = bt_setuser(db, root, u)) < 0) return r;
        m->user = u;
    }
    return 0;
}
/* the tree against its list: every key both ways, by number, by key */
static void same(struct zdb *db, unsigned root, struct model *m, unsigned *s, int deep)
{
    struct btcur c;
    u8 k[ZDB_KEY];
    int bad = 0, r;
    if (bt_count(db, root) != m->n) { FAIL("count %d, the list has %d", bt_count(db, root), m->n); return; }
    if (thash(db, root, &bad) != mhash(m) || bad) { FAIL("the tree is not its list"); return; }
    for (int j = 0; j < (deep ? 40 : 4); j++) {
        int hit, kn = rkey(s, k, rnd(s) & 1), i = mfind(m, k, kn, &hit);
        if (m->n && (rnd(s) & 1)) { i = (int)(rnd(s) % (unsigned)m->n); kn = m->e[i].kn; memcpy(k, m->e[i].k, (size_t)kn); hit = 1; }
        r = bt_get(db, root, k, kn, big, sizeof big);
        if (hit ? r != m->e[i].vn || memcmp(big, m->e[i].v, (size_t)r) : r != -ENOENT) FAIL("get %d", r);
        if (bt_rank(db, root, k, kn) != i) FAIL("rank %d, the list says %d", bt_rank(db, root, k, kn), i);
        r = bt_seek(db, &c, root, k, kn);
        if (r != (i < m->n)) FAIL("seek %d", r);
        int at = i, dir = rnd(s) & 1 ? 1 : -1;
        for (int n = 0; n < 5 && r > 0; n++) {
            int n2 = bt_key(db, &c, big);
            if (n2 != m->e[at].kn || memcmp(big, m->e[at].k, (size_t)n2)) { FAIL("a step from a key"); break; }
            r = dir > 0 ? bt_next(db, &c) : bt_prev(db, &c);
            at += dir;
            if (r != (at >= 0 && at < m->n)) { FAIL("a step's answer %d at %d of %d", r, at, m->n); break; }
        }
        int want = (int)(rnd(s) % (unsigned)(m->n + 2));
        r = bt_seek_rank(db, &c, root, want);
        if (r != (want < m->n)) FAIL("seek by number %d: %d", want, r);
        else if (r > 0) { int n2 = bt_key(db, &c, big); if (n2 != m->e[want].kn || memcmp(big, m->e[want].k, (size_t)n2)) FAIL("key number %d", want); }
    }
}
static int t_store(unsigned seed, int rounds)
{
    struct mio io = { .budget = -1 };
    struct zdb_io zi = m_io(&io);
    struct model m[TREES] = { 0 }, snap[TREES] = { 0 };
    unsigned root[TREES], s = seed;
    int err, cache = 16 + (int)(rnd(&s) % 40);
    struct zdb *db = zdb_open(&zi, cache, 1, seed, &err);
    if (!db) { FAIL("open %d", err); return 1; }
    zdb_begin(db);
    for (int i = 0; i < TREES; i++) root[i] = bt_create(db);
    if (zdb_commit(db)) FAIL("the trees");
    for (int n = 0; n < rounds && !fails; n++) {
        int ops = 1 + (int)(rnd(&s) % 40), undo = rnd(&s) % 6 == 0, phase = n * 4 / rounds;
        for (int i = 0; i < TREES; i++) mcopy(&snap[i], &m[i]);
        zdb_begin(db);
        for (int j = 0; j < ops; j++) {
            int t = (int)(rnd(&s) % TREES);
            if (phase == 2 && rnd(&s) % 3) {            /* a time of mostly deletes: pages given back */
                if (m[t].n) { int i = (int)(rnd(&s) % (unsigned)m[t].n), kn = m[t].e[i].kn; u8 k[ZDB_KEY]; memcpy(k, m[t].e[i].k, (size_t)kn); if (bt_del(db, root[t], k, kn)) FAIL("delete"); mdel(&m[t], k, kn); }
            } else if (change(db, root[t], &m[t], &s, t == 3) < 0) FAIL("a change: %d", db->err);
        }
        if (undo) { zdb_rollback(db); for (int i = 0; i < TREES; i++) mcopy(&m[i], &snap[i]); }
        else if ((err = zdb_commit(db))) FAIL("commit %d", err);
        int t = (int)(rnd(&s) % TREES);
        same(db, root[t], &m[t], &s, 0);
        if (n % 50 == 49 || n == rounds - 1) {
            for (int i = 0; i < TREES; i++) same(db, root[i], &m[i], &s, 1);
            if (zdb_check(db, root, TREES)) FAIL("the file's check in round %d", n);
            zdb_close(db);
            if (!(db = zdb_open(&zi, cache, 0, seed + (unsigned)n, &err))) { FAIL("opened again: %d", err); break; }
        }
    }
    if (db) printf("store: %d rounds, %u pages (%u free), %d + %d + %d + %d keys, cache %d: %u read, %u written, %u syncs\n", rounds, db->npages, db->nfree, m[0].n, m[1].n, m[2].n, m[3].n, cache, db->reads, db->writes, db->syncs);
    zdb_close(db);
    for (int i = 0; i < TREES; i++) { mcopy(&m[i], &(struct model){ 0 }); mcopy(&snap[i], &(struct model){ 0 }); free(m[i].e); free(snap[i].e); }
    m_free(&io);
    return fails;
}
/* the work of the crash test: steps of changes, each saved; h[c]: what the trees hold after c steps. -> the steps saved */
static int crash_work(struct zdb *db, unsigned *root, unsigned seed, int steps, unsigned *h, struct mio *io, long budget)
{
    struct model m[TREES] = { 0 };
    unsigned s = seed;
    int c = 0;
    if (h) { h[0] = 0; for (int i = 0; i < TREES; i++) h[0] = h[0] * 31 + mhash(&m[i]); }
    io->nw = 0;
    io->budget = budget;
    seqno = 0;
    for (; c < steps; c++) {
        int ops = 1 + (int)(rnd(&s) % 25), bad = 0;
        if (zdb_begin(db)) break;
        for (int j = 0; j < ops && !bad; j++) { int t = (int)(rnd(&s) % TREES); bad = change(db, root[t], &m[t], &s, t == 3) < 0; }
        if (bad || zdb_commit(db)) break;
        if (h) { h[c + 1] = 0; for (int i = 0; i < TREES; i++) h[c + 1] = h[c + 1] * 31 + mhash(&m[i]); }
    }
    for (int i = 0; i < TREES; i++) { mcopy(&m[i], &(struct model){ 0 }); free(m[i].e); }
    return c;
}
static struct zdb *crash_new(struct mio *io, struct zdb_io *zi, unsigned *root, unsigned seed)
{
    int err;
    memset(io, 0, sizeof *io);
    io->budget = -1;
    io->rnd = seed * 7919u;
    *zi = m_io(io);
    struct zdb *db = zdb_open(zi, 16, 1, seed, &err);
    zdb_begin(db);
    for (int i = 0; i < TREES; i++) { u8 k[2] = { 'r', (u8)i }, v[4]; root[i] = bt_create(db); p32(v, root[i]); bt_put(db, db->cat, k, 2, v, 4); }
    zdb_commit(db);
    return db;
}
static int t_crash(unsigned seed, int steps, int mode)
{
    struct mio io;
    struct zdb_io zi;
    unsigned root[TREES], *h = calloc((size_t)steps + 2, sizeof *h);
    struct zdb *db = crash_new(&io, &zi, root, seed);
    int err, old = 0, new = 0;
    crash_work(db, root, seed, steps, h, &io, -1);
    long total = io.nw;
    zdb_close(db);
    m_free(&io);
    for (long cut = 0; cut < total && !fails; cut++) {
        db = crash_new(&io, &zi, root, seed);
        io.rnd = seed + (unsigned)cut * 2654435761u;
        int c = crash_work(db, root, seed, steps, 0, &io, cut);
        zdb_close(db);                  /* (its files are dead: nothing more reaches them) */
        m_crash(&io, mode);
        if (!(db = zdb_open(&zi, 16, 0, seed + 1, &err))) { FAIL("after the power went at write %ld of %ld (step %d): not opened, %d", cut, total, c, err); break; }
        unsigned r2[TREES], x = 0;
        int bad = 0;
        for (int i = 0; i < TREES; i++) { u8 k[2] = { 'r', (u8)i }, v[4]; if (bt_get(db, db->cat, k, 2, v, 4) != 4) bad = 1; r2[i] = g32(v); }
        if (bad || (err = zdb_check(db, r2, TREES))) { FAIL("after the power went at write %ld (step %d): the file is not sound (%d %d; %u pages, %u free from %u)", cut, c, bad, err, db->npages, db->nfree, db->freehead); break; }
        for (int i = 0; i < TREES; i++) x = x * 31 + thash(db, r2[i], &bad);
        if (x == h[c]) old++; else if (x == h[c + 1]) new++; else FAIL("after the power went at write %ld (step %d): neither the step before nor the one being saved", cut, c);
        /* and it works on: a step more, saved */
        zdb_begin(db);
        if (bt_put(db, r2[0], "zz", 2, "after", 5) || zdb_commit(db) || zdb_check(db, r2, TREES)) FAIL("a step after the power came back (write %ld)", cut);
        zdb_close(db);
        m_free(&io);
    }
    printf("crash: %d steps, the power cut at each of %ld writes (%s): %d times the step before, %d times the one being saved\n", steps, total, mode ? "any unsynced write lost" : "in order", old, new);
    free(h);
    return fails;
}
/* a write or a sync refused while the program lives on: what the store says it holds is the step before; when it could not be put
 * back the store is left alone, its journal still says how, and opening it again gives the step before or the one being saved */
static int t_fail(unsigned seed, int steps, int mode)
{
    struct mio io;
    struct zdb_io zi;
    unsigned root[TREES], *h = calloc((size_t)steps + 2, sizeof *h);
    struct zdb *db = crash_new(&io, &zi, root, seed);
    int err, back = 0, left = 0;
    io.failat = 1L << 40;               /* (counted only) */
    crash_work(db, root, seed, steps, h, &io, -1);
    long total = io.op;
    zdb_close(db);
    m_free(&io);
    for (long at = 1; at <= total && !fails; at++) {
        db = crash_new(&io, &zi, root, seed);
        io.rnd = seed + (unsigned)at * 2654435761u;
        io.failat = at;
        io.failend = mode ? 1L << 40 : at + 1;
        int c = crash_work(db, root, seed, steps, 0, &io, -1), bad = 0;
        unsigned x = 0;
        io.failat = 0;                  /* the disk takes writes again */
        if (db->tx) zdb_rollback(db);
        if (!db->dead) {                /* put back: the step before, to the letter, and it works on */
            back++;
            for (int i = 0; i < TREES; i++) x = x * 31 + thash(db, root[i], &bad);
            if (bad || x != h[c]) FAIL("write %ld refused (step %d): the store said undone and holds something else", at, c);
            if (zdb_check(db, root, TREES)) FAIL("write %ld refused (step %d): the store is not sound", at, c);
            zdb_begin(db);
            if (bt_put(db, root[0], "zz", 2, "after", 5) || zdb_commit(db)) FAIL("write %ld refused: no step after it", at);
            zdb_begin(db);
            if (bt_del(db, root[0], "zz", 2) || zdb_commit(db)) FAIL("write %ld refused: no second step after it", at);
        } else {
            left++;
            zdb_begin(db);
            if (!bt_put(db, root[0], "zz", 2, "after", 5) || !zdb_commit(db)) FAIL("write %ld refused: a store left alone took a step", at);
        }
        zdb_close(db);
        if (!(db = zdb_open(&zi, 16, 0, seed + 1, &err))) { FAIL("write %ld refused (step %d): not opened again, %d", at, c, err); break; }
        x = bad = 0;
        for (int i = 0; i < TREES; i++) x = x * 31 + thash(db, root[i], &bad);
        if (bad || (x != h[c] && x != h[c + 1])) FAIL("write %ld refused (step %d): opened again, neither the step before nor the one being saved", at, c);
        if (zdb_check(db, root, TREES)) FAIL("write %ld refused (step %d): opened again, not sound", at, c);
        zdb_close(db);
        m_free(&io);
    }
    printf("fail: %d steps, each of %ld writes and syncs refused (%s): %d times put back at once, %d times left for the next opening\n", steps, total, mode ? "and all after it" : "once", back, left);
    free(h);
    return fails;
}
/* damaged copies: a byte, some bytes, a page of noise, a page of another, cut short; half of them with the page's checksum put right, so that
 * what lies behind it is reached */
static int t_damage(unsigned seed, int n)
{
    struct mio io;
    struct zdb_io zi;
    unsigned root[TREES], s = seed;
    struct zdb *db = crash_new(&io, &zi, root, seed);
    int err, opened = 0, sound = 0;
    crash_work(db, root, seed, 60, 0, &io, -1);
    zdb_close(db);
    m_crash(&io, 0);
    unsigned len = io.dur[0].n, np = len / ZDB_PAGE;
    u8 *orig = malloc(len);
    memcpy(orig, io.dur[0].d, len);
    for (int i = 0; i < n; i++) {
        struct mio c = { .budget = -1 };
        struct zdb_io ci = m_io(&c);
        u8 *d = malloc(len);
        unsigned l2 = len, kind = rnd(&s) % 10, pg = rnd(&s) % np;
        memcpy(d, orig, len);
        if (kind < 5) for (unsigned k = 0, m = 1 + rnd(&s) % (kind + 1); k < m; k++) d[pg * ZDB_PAGE + (rnd(&s) % 64 < 40 ? rnd(&s) % 64 : rnd(&s) % ZDB_PAGE)] = (u8)rnd(&s);
        else if (kind < 7) for (unsigned k = 0; k < 16; k++) d[pg * ZDB_PAGE + rnd(&s) % ZDB_PAGE] ^= (u8)(1 << rnd(&s) % 8);
        else if (kind == 7) memcpy(d + pg * ZDB_PAGE, orig + (rnd(&s) % np) * ZDB_PAGE, ZDB_PAGE);
        else if (kind == 8) for (unsigned k = 0; k < ZDB_PAGE; k++) d[pg * ZDB_PAGE + k] = (u8)rnd(&s);
        else l2 = rnd(&s) % len;
        if (rnd(&s) & 1 && pg * ZDB_PAGE + ZDB_PAGE <= l2) p32(d + pg * ZDB_PAGE + END, sum(d + pg * ZDB_PAGE, pg));
        mf_write(&c.cur[0], 0, d, l2);
        mf_write(&c.dur[0], 0, d, l2);
        free(d);
        if ((db = zdb_open(&ci, 16, 0, seed, &err))) {
            u8 k[ZDB_KEY];
            int bad = 0;
            opened++;
            for (int t = 0; t < TREES; t++) {
                u8 rk[2] = { 'r', (u8)t }, v[4] = { 0 };
                bt_get(db, db->cat, rk, 2, v, 4);
                unsigned r = g32(v);
                if (!r || r >= db->npages) { bad = 1; continue; }
                thash(db, r, &bad);
                for (int j = 0; j < 6; j++) { int kn = rkey(&s, k, j & 1); bt_get(db, r, k, kn, big, sizeof big); bt_rank(db, r, k, kn); }
                zdb_begin(db);
                for (int j = 0; j < 12; j++) { int kn = rkey(&s, k, j & 1); if (j % 3) bt_put(db, r, k, kn, big2, rval(&s, big2)); else bt_del(db, r, k, kn); }
                if (zdb_commit(db)) bad = 1;
                if (t == 3 && !bad) { zdb_begin(db); bt_drop(db, r); if (zdb_commit(db)) bad = 1; }
            }
            sound += !bad && !zdb_check(db, root, TREES - 1);
            zdb_close(db);
        }
        m_free(&c);
    }
    printf("damage: %d copies of a file of %u pages: %d opened, %d of them worked like a sound one, none crashed\n", n, np, opened, sound);
    free(orig);
    m_free(&io);
    return 0;
}

/* ================================================================ tables and records */
static const char *const words[] = { "amiga", "Amiga", "blitter", "Copper", "ångström", "Äpple", "öl", "Zorro", "zenith", "base", "Älg", "Åker", "paula", "Denise",
    "agnus", "gary", "kickstart", "Workbench", "workbench 3.1", "a", "B", "", "10", "9", "É", "éa" };
struct mrec { unsigned id; char name[60]; int hasn, hasd, hasok, link; struct dec n; int day, ok; char c[12]; };
static struct mrec *M;
static int nm, cm;
static struct zbase *B;
static int tb;                          /* the table of the test, its fields: name, n, d, ok, c, to */
static u8 recb[ZB_REC];
static const char *const choices[] = { "LP", "CD", "Single", "" };
static int mrec_pack(const struct mrec *m, u8 *rec)
{
    struct ztable *T = B->t[tb];
    struct zval v;
    int len = 0;
    v = (struct zval){ ZV_TEXT, m->name, (int)strlen(m->name), { 0 }, 0 }; len = zr_set(rec, len, ZB_REC, T->f[0].id, &v);
    if (m->hasn) { v = (struct zval){ ZV_NUM, 0, 0, m->n, 0 }; len = zr_set(rec, len, ZB_REC, zb_field(T, 2)->id, &v); }
    if (m->hasd) { v = (struct zval){ ZV_DATE, 0, 0, { 0 }, m->day }; len = zr_set(rec, len, ZB_REC, 3, &v); }
    if (m->hasok) { v = (struct zval){ ZV_BOOL, 0, 0, { 0 }, m->ok }; len = zr_set(rec, len, ZB_REC, 4, &v); }
    v = (struct zval){ ZV_TEXT, m->c, (int)strlen(m->c), { 0 }, 0 }; len = zr_set(rec, len, ZB_REC, 5, &v);
    if (m->link) { v = (struct zval){ ZV_LINK, 0, 0, { 0 }, m->link }; len = zr_set(rec, len, ZB_REC, 6, &v); }
    return len;
}
static void mrec_rand(struct mrec *m, unsigned *s, int nlinks)
{
    snprintf(m->name, sizeof m->name, "%s%s%s", words[rnd(s) % 26], rnd(s) % 3 ? "" : " ", rnd(s) % 3 ? "" : words[rnd(s) % 26]);
    m->hasn = rnd(s) % 5 != 0;
    m->n = dec_of((int)(rnd(s) % 2000) - 600);
    if (rnd(s) & 1) m->n.e = (short)-(int)(rnd(s) % 3);
    dec_strip(&m->n);
    m->hasd = rnd(s) % 4 != 0;
    m->day = 30000 + (int)(rnd(s) % 20000);
    m->hasok = rnd(s) % 3 != 0;
    m->ok = rnd(s) & 1;
    strcpy(m->c, choices[rnd(s) % 4]);
    m->link = rnd(s) % 3 ? 1 + (int)(rnd(s) % (unsigned)nlinks) : 0;
}
static const char *linkname(int id) { static char t[24]; snprintf(t, sizeof t, "%s %d", words[(id * 7) % 18], id); return id ? t : ""; }
/* a's value in field f against b's, as the view should order them (empty last) */
static int mcmp(const struct mrec *a, const struct mrec *b, int f)
{
    const char *x, *y;
    switch (f) {
    case 1: if (!a->hasn || !b->hasn) return a->hasn ? -1 : b->hasn ? 1 : 0; return dec_cmp(&a->n, &b->n);
    case 2: if (!a->hasd || !b->hasd) return a->hasd ? -1 : b->hasd ? 1 : 0; return a->day < b->day ? -1 : a->day > b->day;
    case 3: if (!a->hasok || !b->hasok) return a->hasok ? -1 : b->hasok ? 1 : 0; return a->ok - b->ok;
    }
    x = f == 0 ? a->name : f == 4 ? a->c : linkname(a->link);
    y = f == 0 ? b->name : f == 4 ? b->c : linkname(b->link);
    if (!*x || !*y) return *x ? -1 : *y ? 1 : 0;
    return tcmp(x, (int)strlen(x) > KTEXT ? KTEXT : (int)strlen(x), y, (int)strlen(y) > KTEXT ? KTEXT : (int)strlen(y));
}
static struct mrec *mof(unsigned id) { for (int i = 0; i < nm; i++) if (M[i].id == id) return &M[i]; return 0; }
static int mempty(const struct mrec *m, int f) { return f == 0 ? !m->name[0] : f == 1 ? !m->hasn : f == 2 ? !m->hasd : f == 3 ? !m->hasok : f == 4 ? !m->c[0] : !m->link; }
static void view_check(struct zview *v, int f, int desc, const u8 *want, const char *what)
{
    int n = zv_count(v), full = 0;
    unsigned id, last = 0;
    u8 *seen = calloc(1, 70000);
    for (int i = 0; i < nm; i++) full += !want || want[M[i].id];
    if (n != full) FAIL("%s: %d rows, %d expected", what, n, full);
    for (int r = 0; r < n && !fails; r++) {
        if (zv_id(v, r, &id) != 1) { FAIL("%s: row %d of %d not there", what, r, n); break; }
        struct mrec *m = mof(id), *p = r ? mof(last) : 0;
        if (!m || seen[id]++ || (want && !want[id])) { FAIL("%s: row %d is record %u: not one of them, or twice", what, r, id); break; }
        if (p && f >= 0) {
            int c = mcmp(p, m, f), pe = mempty(p, f), me = mempty(m, f);
            if (pe && !me) FAIL("%s: an empty one before a filled one at row %d", what, r);
            else if (!pe && !me && (desc ? c < 0 : c > 0)) FAIL("%s: rows %d and %d in the wrong order (%s, %s)", what, r - 1, r, p->name, m->name);
        } else if (p && f < 0 && (desc ? id > last : id < last)) FAIL("%s: not as entered at row %d", what, r);
        last = id;
    }
    free(seen);
}
static int t_records(unsigned seed, int rounds)
{
    struct mio io = { .budget = -1 };
    struct zdb_io zi = m_io(&io);
    unsigned s = seed, id;
    int err, nlinks = 12, tu;
    zb_sortmem = 16384;                 /* (so that big answers go the index's way) */
    B = zb_open(&zi, 24, 1, seed, &err);
    tu = zb_table_add(B, "U");
    zb_field_add(B, tu, "name", ZFK_TEXT, 0, 0, 0, 0);
    for (int i = 1; i <= nlinks; i++) {
        struct zval v = { ZV_TEXT, linkname(i), (int)strlen(linkname(i)), { 0 }, 0 };
        id = 0;
        zb_write(B, tu, &id, recb, zr_set(recb, 0, ZB_REC, 1, &v));
    }
    tb = zb_table_add(B, "T");
    zb_field_add(B, tb, "name", ZFK_TEXT, 0, 0, 0, 0);
    zb_field_add(B, tb, "n", ZFK_NUM, 0, 0, 0, 0);
    zb_field_add(B, tb, "d", ZFK_DATE, 0, 0, 0, 0);
    zb_field_add(B, tb, "ok", ZFK_BOOL, 0, 0, 0, 0);
    zb_field_add(B, tb, "c", ZFK_CHOICE, "LP,CD,Single", 12, 0, 0);
    if (zb_field_add(B, tb, "to", ZFK_LINK, 0, 0, (int)B->t[tu]->id, 1) != 5) FAIL("the fields");
    for (int n = 0; n < rounds && !fails; n++) {
        unsigned op = rnd(&s) % 100;
        if (op < 55 || !nm) {
            if (nm == cm) M = realloc(M, (size_t)(cm = cm * 2 + 64) * sizeof *M);
            mrec_rand(&M[nm], &s, nlinks);
            M[nm].id = 0;
            if ((err = zb_write(B, tb, &M[nm].id, recb, mrec_pack(&M[nm], recb))) < 0) FAIL("write %d", err);
            nm++;
        } else if (op < 80) {
            struct mrec *m = &M[rnd(&s) % (unsigned)nm];
            id = m->id;
            mrec_rand(m, &s, nlinks);
            m->id = id;
            if ((err = zb_write(B, tb, &id, recb, mrec_pack(m, recb))) < 0) FAIL("write again %d", err);
        } else if (op < 94) {
            int i = (int)(rnd(&s) % (unsigned)nm);
            if ((err = zb_delete(B, tb, M[i].id)) < 0) FAIL("delete %d", err);
            M[i] = M[--nm];
        } else if (op < 97) zb_index(B, tb, (int)(rnd(&s) % 6), rnd(&s) & 1);
        else {                          /* a record of the other table renamed back to its own name: the links' order is made again */
            struct zval v = { ZV_TEXT, linkname(3), (int)strlen(linkname(3)), { 0 }, 0 };
            id = 3;
            zb_write(B, tu, &id, recb, zr_set(recb, 0, ZB_REC, 1, &v));
        }
        if (n % 97 == 96 || n == rounds - 1) {
            struct zview v;
            char what[80];
            int f = (int)(rnd(&s) % 7) - 1, desc = rnd(&s) & 1;
            snprintf(what, sizeof what, "round %d, all rows by field %d%s", n, f, desc ? " down" : "");
            if ((err = zv_open(&v, B, tb, f, desc)) < 0) FAIL("%s: %d", what, err);
            view_check(&v, f, desc, 0, what);
            if (nm && !fails) {
                struct mrec *m = &M[rnd(&s) % (unsigned)nm];
                int len = zb_read(B, tb, m->id, recb, ZB_REC), row = zv_row(&v, m->id, recb, len);
                if (row < 0 || zv_id(&v, row, &id) != 1 || id != m->id) FAIL("%s: record %u is not at the row told (%d)", what, m->id, row);
            }
            zv_free(&v);
            /* a query: the rows it gives against every record asked one by one */
            struct zquery q = { 0 };
            static const char *const vals[] = { "amiga", "a", "100", "0", "45000", "yes", "no", "CD", "LP", "z", "3", "paula 5" };
            u8 *want = calloc(1, 70000);
            q.table = (u8)B->t[tb]->id;
            q.any = rnd(&s) & 1;
            q.ncond = (u8)(rnd(&s) % 4);
            q.sort = (u8)(rnd(&s) % 7);
            q.desc = rnd(&s) & 1;
            for (int i = 0; i < q.ncond; i++) { q.c[i].fid = (u8)(1 + rnd(&s) % 6); q.c[i].op = (u8)(1 + rnd(&s) % (ZO_N - 1)); strcpy(q.c[i].text, vals[rnd(&s) % 12]); }
            for (int i = 0; i < nm; i++) { int len = zb_read(B, tb, M[i].id, recb, ZB_REC); want[M[i].id] = (u8)(zq_match(B, B->t[tb], &q, recb, len) == 1); }
            zq_words(B, &q, what, sizeof what);
            if ((err = zv_run(&v, B, &q)) < 0) FAIL("query %s: %d", what, err);
            else view_check(&v, q.sort ? q.sort - 1 : -1, q.desc, want, what);
            /* totals by the choice: the counts and the sums of n */
            struct ztotals tot;
            if (!fails && (err = zq_totals(B, &v, 5, &tot)) < 0) FAIL("totals %d", err);
            for (int g = 0; g < tot.nrow && !fails; g++) {
                struct dec sum = dec_of(0);
                char t1[60], t2[60];
                int cnt = 0;
                for (int i = 0; i < nm; i++) if (want[M[i].id] && !strcmp(M[i].c, tot.row[g].key)) { cnt++; if (M[i].hasn) dec_add(&sum, &M[i].n); }
                zq_total_text(B, B->t[tb], &tot, g, 2, t1, sizeof t1);
                dec_text(&sum, 18, '.', t2);
                if (cnt != tot.row[g].n || (strcmp(t1, t2) && !(t1[0] == 0 && !strcmp(t2, "0")))) FAIL("totals of %s: %d records, sum %s; the list has %d, %s", tot.row[g].key, tot.row[g].n, t1, cnt, t2);
            }
            if (!fails) zq_totals_free(&tot);
            zv_free(&v);
            free(want);
            /* find */
            u8 *bits;
            unsigned nbits;
            const char *w = vals[rnd(&s) % 12];
            int hits = 0, got = zb_find(B, tb, w, &bits, &nbits);
            for (int i = 0; i < nm; i++) {
                char t[400], num[48], day[16];
                numtext(B, &M[i].n, 255, num);
                datetext(M[i].day, day);
                snprintf(t, sizeof t, "%s\n%s\n%s\n%s\n%s\n%s", M[i].name, M[i].hasn ? num : "", M[i].hasd ? day : "", M[i].hasok ? M[i].ok ? "Yes" : "No" : "", M[i].c, linkname(M[i].link));
                hits += thas(t, (int)strlen(t), w, (int)strlen(w), 0);
            }
            if (got != hits) FAIL("find %s: %d records, the list has %d", w, got, hits);
            if (got >= 0) free(bits);
            unsigned roots[16];
            int nr = 0;
            for (int t = 0; t < B->nt; t++) { roots[nr++] = B->t[t]->root; for (int i = 0; i < B->t[t]->nf; i++) if (B->t[t]->f[i].index) roots[nr++] = B->t[t]->f[i].index; }
            if (zdb_check(B->db, roots, nr)) FAIL("round %d: the file's check", n);
        }
    }
    printf("records: %d rounds, %d records at the end, %u pages\n", rounds, nm, B->db->npages);
    zb_close(B);
    m_free(&io);
    free(M);
    return fails;
}

static int wr_null(void *ctx, const char *p, int n) { (void)ctx; (void)p; (void)n; return 0; }
/* damaged copies of a database with tables, indexes and a query: opened, shown in every order, searched, written */
static int t_basedamage(unsigned seed, int n)
{
    struct mio io = { .budget = -1 };
    struct zdb_io zi = m_io(&io);
    unsigned s = seed, id;
    int err, opened = 0;
    static char text[40000];
    B = zb_open(&zi, 24, 1, seed, &err);
    zb_template(B, 1);
    for (int i = 0; i < 20; i++) { struct zval v = { ZV_TEXT, linkname(i + 1), (int)strlen(linkname(i + 1)), { 0 }, 0 }; id = 0; zb_write(B, 0, &id, recb, zr_set(recb, 0, ZB_REC, 1, &v)); }
    for (int i = 0; i < 400; i++) {
        struct ztable *T = B->t[1];
        int len = 0;
        for (int f = 0; f < T->nf; f++) {
            struct zval v = { ZV_TEXT, words[rnd(&s) % 21], 0, { 0 }, 0 };
            v.n = (int)strlen(v.s);
            if (T->f[f].kind == ZFK_NUM) { v.kind = ZV_NUM; v.d = dec_of((int)(rnd(&s) % 3000)); }
            if (T->f[f].kind == ZFK_DATE) { v.kind = ZV_DATE; v.i = 30000 + (int)(rnd(&s) % 9000); }
            if (T->f[f].kind == ZFK_BOOL) { v.kind = ZV_BOOL; v.i = rnd(&s) & 1; }
            if (T->f[f].kind == ZFK_LINK) { v.kind = ZV_LINK; v.i = 1 + (int)(rnd(&s) % 22); }
            if (T->f[f].kind == ZFK_LONG) { memset(text, 'x', sizeof text); v.s = text; v.n = rnd(&s) % 9 ? 0 : (int)(rnd(&s) % 6000); }
            len = zr_set(recb, len, ZB_REC, T->f[f].id, &v);
        }
        id = 0;
        zb_write(B, 1, &id, recb, len);
    }
    for (int f = 0; f < 4; f++) zb_index(B, 1, f, 1);
    struct zquery q = { 0, "Old ones", (u8)B->t[1]->id, 0, 2, 3, 0, 4, 0, { { 3, ZO_LT, "1500" }, { 2, ZO_HAS, "a" } } };
    zq_save(B, &q);
    zb_close(B);
    m_crash(&io, 0);
    unsigned len = io.dur[0].n, np = len / ZDB_PAGE;
    u8 *orig = malloc(len);
    memcpy(orig, io.dur[0].d, len);
    for (int i = 0; i < n; i++) {
        struct mio c = { .budget = -1 };
        struct zdb_io ci = m_io(&c);
        u8 *d = malloc(len);
        unsigned l2 = len, kind = rnd(&s) % 10, pg = rnd(&s) % (rnd(&s) & 1 ? np : 12);
        memcpy(d, orig, len);
        if (kind < 6) for (unsigned k = 0, m = 1 + rnd(&s) % (kind + 1); k < m; k++) d[pg * ZDB_PAGE + (rnd(&s) % 64 < 20 ? rnd(&s) % 64 : rnd(&s) % ZDB_PAGE)] = (u8)rnd(&s);
        else if (kind < 8) for (unsigned k = 0; k < 16; k++) d[pg * ZDB_PAGE + rnd(&s) % ZDB_PAGE] ^= (u8)(1 << rnd(&s) % 8);
        else if (kind == 8) memcpy(d + pg * ZDB_PAGE, orig + (rnd(&s) % np) * ZDB_PAGE, ZDB_PAGE);
        else l2 = rnd(&s) % len;
        if (rnd(&s) % 4 && pg * ZDB_PAGE + ZDB_PAGE <= l2) p32(d + pg * ZDB_PAGE + END, sum(d + pg * ZDB_PAGE, pg));
        mf_write(&c.cur[0], 0, d, l2);
        mf_write(&c.dur[0], 0, d, l2);
        free(d);
        if ((B = zb_open(&ci, 16, 0, seed, &err))) {
            opened++;
            for (int t = 0; t < B->nt; t++) {
#define T (B->t[t])                     /* (a step that fails reads the catalog again: no pointer into it is kept) */
                struct zview v;
                struct ztotals tot;
                u8 *bits;
                unsigned nb;
                for (int f = -1; t < B->nt && f < T->nf && f < 5; f++) {
                    if (zv_open(&v, B, t, f, f & 1) < 0) continue;
                    for (int r = 0, m = zv_count(&v); t < B->nt && r < m && r < 600 && zv_id(&v, r, &id) == 1; r++) {
                        int l = zb_read(B, t, id, recb, ZB_REC);
                        for (int k = 0; l >= 0 && k < T->nf; k++) zb_text(B, T, &T->f[k], recb, l > ZB_REC ? ZB_REC : l, text, sizeof text);
                    }
                    if (t >= B->nt) break;
                    if (f == 0) { zb_csv_out(B, &v, ',', wr_null, 0); if (zq_totals(B, &v, T->nf > 3 ? T->f[3].id : 0, &tot) >= 0) { for (int r = 0; r < tot.nrow; r++) for (int k = 0; k < 2 + 4 * tot.nnum; k++) zq_total_text(B, T, &tot, r, k, text, 200); zq_totals_free(&tot); } }
                    zv_free(&v);
                }
                if (t >= B->nt) break;
                if (zb_find(B, t, "am", &bits, &nb) >= 0) free(bits);
                for (int k = 0; k < B->nq; k++) if (zv_run(&v, B, B->q[k]) >= 0) { zq_words(B, B->q[k], text, 300); zv_free(&v); }
                struct zval val = { ZV_TEXT, "new", 3, { 0 }, 0 };
                id = 0;
                if (t < B->nt && T->nf) zb_write(B, t, &id, recb, zr_set(recb, 0, ZB_REC, T->f[0].id, &val));
                if (t < B->nt) zb_delete(B, t, 1 + rnd(&s) % 400);
                if (t < B->nt && T->nf > 1 && !(i & 7)) { zb_field_set(B, t, 1, 0, ZFK_NUM); if (t < B->nt && T->nf) zb_field_del(B, t, 0); }
#undef T
            }
            if (B->nt && !(i & 15)) zb_table_del(B, B->nt - 1);
            zb_close(B);
        }
        m_free(&c);
    }
    printf("damage: %d copies of a database of %u pages: %d opened; shown, searched and written, none crashed\n", n, np, opened);
    free(orig);
    m_free(&io);
    return 0;
}

/* ---- commands (tools/base-host-test.py, tools/base-check.py): a store in a real file ---- */
struct fio { int fd[2]; char path[2][300]; };
static int f_read(void *ctx, int file, unsigned off, void *p, unsigned n)
{
    struct fio *f = ctx;
    if (f->fd[file] < 0) return 0;
    return (int)pread(f->fd[file], p, n, off);
}
static int f_write(void *ctx, int file, unsigned off, const void *p, unsigned n)
{
    struct fio *f = ctx;
    if (f->fd[file] < 0 && (f->fd[file] = open(f->path[file], O_RDWR | O_CREAT, 0644)) < 0) return -EIO;
    return pwrite(f->fd[file], p, n, off) == (ssize_t)n ? 0 : -EIO;
}
static int f_sync(void *ctx) { (void)ctx; return 0; }
static int rd_file(void *ctx, char *p, int cap) { return (int)fread(p, 1, (size_t)cap, ctx); }
static int wr_file(void *ctx, const char *p, int n) { return fwrite(p, 1, (size_t)n, ctx) == (size_t)n ? 0 : -EIO; }
static int tfind(const char *n) { for (int i = 0; i < B->nt; i++) if (!strcmp(B->t[i]->name, n)) return i; printf("no table %s\n", n); return -1; }
static int ffind(int t, const char *n) { for (int i = 0; t >= 0 && i < B->t[t]->nf; i++) if (!strcmp(B->t[t]->f[i].name, n)) return i; if (strcmp(n, "-")) printf("no field %s\n", n); return -1; }
static void rows(struct zview *v)
{
    struct ztable *T = B->t[v->t];
    static char t[40000];
    unsigned id;
    int n = zv_count(v);
    printf("rows %d\n", n);
    for (int r = 0; r < n && zv_id(v, r, &id) == 1; r++) {
        int len = zb_read(B, v->t, id, recb, ZB_REC);
        printf("%u", id);
        for (int i = 0; i < T->nf; i++) { zb_text(B, T, &T->f[i], recb, len, t, sizeof t); printf("|%s", t); }
        printf("\n");
    }
}
static int t_base(void)
{
    static char line[70000];
    static struct fio fio = { { -1, -1 }, { "", "" } };
    struct zdb_io zi = { f_read, f_write, f_sync, &fio };
    struct zview v = { 0 };
    int err;
    while (fgets(line, sizeof line, stdin)) {
        char *a[8] = { 0 }, *p = line;
        int na = 0;
        line[strcspn(line, "\n")] = 0;
        while (na < 8 && p) { a[na++] = p; p = strchr(p, '\t'); if (p) *p++ = 0; }
        for (int i = na; i < 8; i++) a[i] = "";
        if (!strcmp(a[0], "open") || !strcmp(a[0], "new")) {
            if (B) { zb_close(B); close(fio.fd[0]); if (fio.fd[1] >= 0) close(fio.fd[1]); }
            snprintf(fio.path[0], 300, "%s", a[1]);
            snprintf(fio.path[1], 300, "%s-j", a[1]);
            if (a[0][0] == 'n') { unlink(a[1]); unlink(fio.path[1]); }
            fio.fd[0] = open(a[1], O_RDWR | (a[0][0] == 'n' ? O_CREAT : 0), 0644);
            fio.fd[1] = open(fio.path[1], O_RDWR);
            B = fio.fd[0] < 0 ? 0 : zb_open(&zi, atoi(a[2]) ? atoi(a[2]) : 32, a[0][0] == 'n', 12345, &err);
            if (!B) printf("not opened: %s\n", fio.fd[0] < 0 ? "no file" : zb_why(err)); else printf("opened %d tables, %d queries, %u pages\n", B->nt, B->nq, B->db->npages);
            continue;
        }
        if (!B) { printf("nothing open\n"); continue; }
        int t = na > 1 && strcmp(a[0], "template") && strcmp(a[0], "csvin") && strcmp(a[0], "table") && strcmp(a[0], "sortmem") ? tfind(a[1]) : -1, r = 0;
        if (!strcmp(a[0], "template")) r = zb_template(B, atoi(a[1]));
        else if (!strcmp(a[0], "sortmem")) zb_sortmem = atoi(a[1]);
        else if (!strcmp(a[0], "csvin")) { FILE *f = fopen(a[1], "rb"); int n = 0; if (!f) { printf("no file\n"); continue; } r = zb_csv_in(B, a[2], rd_file, f, &n); fclose(f); if (r >= 0) printf("read %d rows into %s\n", n, B->t[r]->name); }
        else if (!strcmp(a[0], "table")) r = zb_table_add(B, a[1]);
        else if (!strcmp(a[0], "tables")) { for (int i = 0; i < B->nt; i++) { printf("%s:", B->t[i]->name); for (int j = 0; j < B->t[i]->nf; j++) printf(" %s(%s%s)", B->t[i]->f[j].name, zb_kindname[B->t[i]->f[j].kind], B->t[i]->f[j].index ? ", index" : ""); printf(" [%d]\n", zb_count(B, i)); } }
        else if (!strcmp(a[0], "check")) {
            unsigned roots[ZB_TABLES * 8];
            int nr = 0;
            for (int i = 0; i < B->nt; i++) { roots[nr++] = B->t[i]->root; for (int j = 0; j < B->t[i]->nf && nr < ZB_TABLES * 8 - 1; j++) if (B->t[i]->f[j].index) roots[nr++] = B->t[i]->f[j].index; }
            printf("check %s\n", zdb_check(B->db, roots, nr) ? "bad" : "sound");
        }
        else if (t < 0) continue;
        else if (!strcmp(a[0], "field")) {      /* field TABLE NAME KIND [CHOICES | TABLE] */
            int k = 1, lt = -1;
            while (k < ZFK_N && strcmp(zb_kindname[k], a[3])) k++;
            if (k == ZFK_LINK) lt = tfind(a[4]);
            r = zb_field_add(B, t, a[2], k, k == ZFK_LINK ? 0 : a[4], (int)strlen(a[4]), lt >= 0 ? (int)B->t[lt]->id : 0, lt >= 0 ? B->t[lt]->f[0].id : 0);
        } else if (!strcmp(a[0], "add") || !strcmp(a[0], "set")) {      /* add TABLE V|V|...; set TABLE ID FIELD TEXT */
            struct ztable *T = B->t[t];
            struct zval val;
            unsigned id = a[0][0] == 's' ? (unsigned)atoi(a[2]) : 0;
            int len = id ? zb_read(B, t, id, recb, ZB_REC) : 0, f = id ? ffind(t, a[3]) : 0;
            char *c = id ? a[4] : a[2];
            if (len < 0 || f < 0) { printf("no such record or field\n"); continue; }
            for (; c && f < T->nf && r >= 0; f++) {
                char *e = id ? 0 : strchr(c, '|');
                if (e) *e++ = 0;
                if (zb_parse(B, T, &T->f[f], c, (int)strlen(c), &val, 0, 0) < 0) { printf("refused: %s\n", B->why); r = 1; break; }
                if (T->f[f].kind == ZFK_CHOICE && val.kind) zb_choice_add(B, t, f, val.s, val.n);
                len = zr_set(recb, len, ZB_REC, T->f[f].id, &val);
                c = e;
            }
            if (r == 0 && (r = zb_write(B, t, &id, recb, len)) >= 0) printf("record %u\n", id);
        } else if (!strcmp(a[0], "del")) r = zb_delete(B, t, (unsigned)atoi(a[2]));
        else if (!strcmp(a[0], "show")) { zv_free(&v); if ((r = zv_open(&v, B, t, ffind(t, a[2][0] ? a[2] : "-"), atoi(a[3]))) >= 0) rows(&v); }
        else if (!strcmp(a[0], "query") || !strcmp(a[0], "savequery")) {     /* query TABLE SORT DESC ANY CONDS: FIELD,OP,TEXT;... */
            struct zquery q = { 0 };
            int sf = ffind(t, a[2][0] ? a[2] : "-");
            q.table = (u8)B->t[t]->id;
            q.sort = sf < 0 ? 0 : B->t[t]->f[sf].id;
            q.desc = (u8)atoi(a[3]);
            q.any = (u8)atoi(a[4]);
            for (char *c = a[5]; c && *c && q.ncond < ZB_CONDS; q.ncond++) {
                char *e = strchr(c, ';'), *o, *x;
                if (e) *e++ = 0;
                if (!(o = strchr(c, ',')) || !(x = strchr(o + 1, ','))) break;
                *o++ = *x++ = 0;
                int f = ffind(t, c), op = 1;
                while (op < ZO_N && strcmp(zb_opname[op], o)) op++;
                q.c[q.ncond] = (struct zcond){ f < 0 ? 0 : B->t[t]->f[f].id, (u8)op, "" };
                snprintf(q.c[q.ncond].text, sizeof q.c[0].text, "%s", x);
                c = e;
            }
            char w[300];
            zq_words(B, &q, w, sizeof w);
            printf("query: %s\n", w);
            if (a[0][0] == 's') { snprintf(q.name, ZB_NAME, "%s", a[6]); r = zq_save(B, &q); }
            else { zv_free(&v); if ((r = zv_run(&v, B, &q)) >= 0) rows(&v); }
        } else if (!strcmp(a[0], "runquery")) {
            int i = 0;
            while (i < B->nq && strcmp(B->q[i]->name, a[2])) i++;
            zv_free(&v);
            if (i == B->nq) printf("no query %s\n", a[2]); else if ((r = zv_run(&v, B, B->q[i])) >= 0) rows(&v);
        } else if (!strcmp(a[0], "totals")) {   /* of the rows last shown */
            struct ztotals tot;
            int g = ffind(t, a[2][0] ? a[2] : "-");
            char o[200];
            if ((r = zq_totals(B, &v, g < 0 ? 0 : B->t[t]->f[g].id, &tot)) >= 0) {
                for (int i = 0; i < tot.nrow; i++) { for (int c = 0; c < 2 + 4 * tot.nnum; c++) { zq_total_text(B, B->t[t], &tot, i, c, o, sizeof o); printf("%s%s", c ? "|" : "", o); } printf("\n"); }
                zq_totals_free(&tot);
            }
        } else if (!strcmp(a[0], "find")) {
            u8 *bits;
            unsigned nb;
            if ((r = zb_find(B, t, a[2], &bits, &nb)) >= 0) { printf("found %d:", r); for (int row = -1; (row = zv_next(&v, row, 1, bits, nb)) >= 0;) printf(" %d", row); printf("\n"); free(bits); }
        } else if (!strcmp(a[0], "index")) r = zb_index(B, t, ffind(t, a[2]), atoi(a[3]));
        else if (!strcmp(a[0], "kind")) { int k = 1; while (k < ZFK_N && strcmp(zb_kindname[k], a[3])) k++; r = zb_field_set(B, t, ffind(t, a[2]), 0, k); }
        else if (!strcmp(a[0], "rename")) r = zb_field_set(B, t, ffind(t, a[2]), a[3], 0);
        else if (!strcmp(a[0], "places")) { B->t[t]->f[ffind(t, a[2])].dec = (u8)atoi(a[3]); r = zb_table_save(B, t); }
        else if (!strcmp(a[0], "delfield")) r = zb_field_del(B, t, ffind(t, a[2]));
        else if (!strcmp(a[0], "move")) r = zb_field_move(B, t, ffind(t, a[2]), atoi(a[3]));
        else if (!strcmp(a[0], "deltable")) { zv_free(&v); memset(&v, 0, sizeof v); r = zb_table_del(B, t); }
        else if (!strcmp(a[0], "csvout")) { FILE *f = fopen(a[2], "wb"); r = zb_csv_out(B, &v, a[3][0] ? a[3][0] == 't' ? '\t' : a[3][0] : ',', wr_file, f); fclose(f); }
        else if (!strcmp(a[0], "fill")) {       /* fill TABLE N SEED: records of words and numbers, 200 a step */
            struct ztable *T = B->t[t];
            unsigned s = (unsigned)atoi(a[3]), id;
            for (int i = 0, n = atoi(a[2]); i < n && r >= 0; i++) {
                int len = 0;
                char tx[80];
                if (!(i % 200)) { if (i) zdb_commit(B->db); zdb_begin(B->db); }
                for (int f = 0; f < T->nf; f++) {
                    struct zval val = { 0 };
                    switch (T->f[f].kind) {
                    case ZFK_NUM: val.kind = ZV_NUM; val.d = dec_of((int)(rnd(&s) % 100000)); if (T->f[f].dec == 2) val.d.e = -2; break;
                    case ZFK_DATE: val.kind = ZV_DATE; val.i = 25569 + (int)(rnd(&s) % 20000); break;
                    case ZFK_BOOL: val.kind = ZV_BOOL; val.i = rnd(&s) & 1; break;
                    case ZFK_LINK: val.kind = ZV_LINK; val.i = 1 + (int)(rnd(&s) % 20); break;
                    case ZFK_CHOICE: { const char *c = T->f[f].choices; int k = (int)(rnd(&s) % 4); while (c && k-- && c[strlen(c) + 1]) c += strlen(c) + 1; val.kind = ZV_TEXT; val.s = c ? c : ""; val.n = (int)strlen(val.s); break; }
                    default: val.kind = ZV_TEXT; val.s = tx; val.n = snprintf(tx, sizeof tx, "%s %s %u", words[rnd(&s) % 21], words[rnd(&s) % 21], rnd(&s) % 100000); if (T->f[f].kind == ZFK_LONG && rnd(&s) % 4) val.n = 0;
                    }
                    len = zr_set(recb, len, ZB_REC, T->f[f].id, &val);
                }
                id = 0;
                r = zb_write(B, t, &id, recb, len);
            }
            if (atoi(a[2])) { int e = zdb_commit(B->db); if (r >= 0) r = e; }
        } else printf("what is %s\n", a[0]);
        if (r < 0) printf("failed: %s\n", zb_why(r));
        continue;
    }
    zv_free(&v);
    if (B) zb_close(B);
    return 0;
}
int main(int argc, char **argv)
{
    setvbuf(stdout, 0, _IONBF, 0);
    if (argc >= 4 && !strcmp(argv[1], "store")) return t_store((unsigned)atoi(argv[2]), atoi(argv[3])) != 0;
    if (argc >= 5 && !strcmp(argv[1], "crash")) return t_crash((unsigned)atoi(argv[2]), atoi(argv[3]), atoi(argv[4])) != 0;
    if (argc >= 5 && !strcmp(argv[1], "fail")) return t_fail((unsigned)atoi(argv[2]), atoi(argv[3]), atoi(argv[4])) != 0;
    if (argc >= 4 && !strcmp(argv[1], "damage")) return t_damage((unsigned)atoi(argv[2]), atoi(argv[3])) != 0;
    if (argc >= 4 && !strcmp(argv[1], "records")) return t_records((unsigned)atoi(argv[2]), atoi(argv[3])) != 0;
    if (argc >= 4 && !strcmp(argv[1], "basedamage")) return t_basedamage((unsigned)atoi(argv[2]), atoi(argv[3])) != 0;
    if (argc >= 2 && !strcmp(argv[1], "base")) return t_base();
    return 2;
}
