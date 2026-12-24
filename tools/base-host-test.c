/* SPDX-License-Identifier: GPL-2.0-only */
/* tools/base-host-test.sh's program (DESIGN D127 17): Base's record store and its tables on the PC.
 *   base-host-test store SEED ROUNDS     random puts, deletes and looks on several trees against a plain list
 *   base-host-test crash SEED STEPS MODE the same work cut off at every write (MODE 0: the writes up to there reach
 *                                        the disk; 1: any of the ones not synced yet may be lost), opened again
 *   base-host-test damage SEED N         N damaged copies of a store opened, read and written
 *   base-host-test base                  commands from the input: tables, records, queries, CSV (see cmd())
 * The store's files are memory that stops taking writes when told. */
#include "../display/office/zdb.c"
#include <stdint.h>

/* ---- the files ---- */
struct mfile { u8 *d; unsigned n, cap; };
struct pend { int file; unsigned off, n; u8 *d; };
struct mio { struct mfile cur[2], dur[2]; struct pend *p; int np, cp; long budget, nw; int dead; unsigned rnd; };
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
#ifndef BASE_CMDS
int main(int argc, char **argv)
{
    setvbuf(stdout, 0, _IONBF, 0);
    if (argc >= 4 && !strcmp(argv[1], "store")) return t_store((unsigned)atoi(argv[2]), atoi(argv[3])) != 0;
    if (argc >= 5 && !strcmp(argv[1], "crash")) return t_crash((unsigned)atoi(argv[2]), atoi(argv[3]), atoi(argv[4])) != 0;
    if (argc >= 4 && !strcmp(argv[1], "damage")) return t_damage((unsigned)atoi(argv[2]), atoi(argv[3])) != 0;
    return 2;
}
#endif
