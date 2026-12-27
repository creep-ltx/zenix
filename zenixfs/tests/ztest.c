/* SPDX-License-Identifier: GPL-2.0-only */
/* ZenixFS host tests: basics, random operations against a model, power-cut replay, bit flips.
 * Usage: ztest [seed] [only-test-name] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../zenixfs.h"
#include "../host/zdev.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; return 1; } } while (0)

static uint64_t rs = 88172645463325252ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 11); }
static uint32_t rn(uint32_t n) { return rnd() % n; }

static void logmsg(void *ctx, const char *m) { (void)ctx; printf("  fsck: %s\n", m); }
static void quiet(void *ctx, const char *m) { (void)ctx; (void)m; }

/* ---------- signature of the whole tree (path|type|size|nlink|content hash), sorted ---------- */
struct sigbuf { char *s; size_t n, cap; };
static void sig_add(struct sigbuf *b, const char *line)
{
    size_t l = strlen(line) + 1;
    if (b->n + l + 1 > b->cap) { b->cap = (b->cap + l + 1) * 2; b->s = realloc(b->s, b->cap); }
    memcpy(b->s + b->n, line, l - 1); b->s[b->n + l - 1] = '\n'; b->n += l; b->s[b->n] = 0;
}
static uint64_t fnv(uint64_t h, const uint8_t *p, size_t n) { for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ull; } return h; }
static int sig_walk(struct zenixfs *fs, uint32_t dir, const char *path, struct sigbuf *b)
{
    uint64_t cookie = 0; char name[300]; uint32_t ino; uint8_t type;
    for (;;) {
        int r = zenixfs_readdir(fs, dir, &cookie, name, &ino, &type);
        if (r < 0) return r;
        if (!r) break;
        if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
        char p[2000]; snprintf(p, sizeof p, "%s/%s", path, name);
        struct zenixfs_inode in;
        r = zenixfs_getattr(fs, ino, &in); if (r < 0) return r;
        uint64_t h = 1469598103934665603ull;
        if ((in.mode & ZENIXFS_S_IFMT) != ZENIXFS_S_IFDIR) {
            uint8_t buf[2048]; uint64_t off = 0;
            while (off < in.size) {
                int n = zenixfs_read(fs, ino, off, buf, sizeof buf);
                if (n < 0) return n;
                if (n == 0) return ZENIXFS_EIO;
                h = fnv(h, buf, n); off += n;
            }
        }
        char line[2200];
        snprintf(line, sizeof line, "%s|%o|%llu|%u|%016llx", p, in.mode, (unsigned long long)in.size,
                 (in.mode & ZENIXFS_S_IFMT) == ZENIXFS_S_IFDIR ? 0 : in.nlink, (unsigned long long)h);
        sig_add(b, line);
        if ((in.mode & ZENIXFS_S_IFMT) == ZENIXFS_S_IFDIR) { r = sig_walk(fs, ino, p, b); if (r < 0) return r; }
    }
    return 0;
}
static int linecmp(const void *a, const void *b) { return strcmp(*(char **)a, *(char **)b); }
static char *sig_sorted(struct sigbuf *b)
{
    size_t nl = 0; for (size_t i = 0; i < b->n; i++) if (b->s[i] == '\n') nl++;
    char **lines = malloc((nl + 1) * sizeof *lines); size_t k = 0;
    char *p = b->s;
    while (p && *p) { lines[k++] = p; char *e = strchr(p, '\n'); if (!e) break; *e = 0; p = e + 1; }
    qsort(lines, k, sizeof *lines, linecmp);
    size_t tot = 1; for (size_t i = 0; i < k; i++) tot += strlen(lines[i]) + 1;
    char *out = malloc(tot), *o = out;
    for (size_t i = 0; i < k; i++) { size_t l = strlen(lines[i]); memcpy(o, lines[i], l); o += l; *o++ = '\n'; }
    *o = 0; free(lines); free(b->s);
    return out;
}
static char *fs_sig(struct zenixfs *fs)
{
    struct sigbuf b = {0};
    if (sig_walk(fs, ZENIXFS_ROOT_INO, "", &b) < 0) { free(b.s); return NULL; }
    if (!b.s) { b.s = strdup(""); b.n = 0; }
    return sig_sorted(&b);
}

/* ---------- 1. basics ---------- */
static int test_basic(void)
{
    struct zmem *m = zmem_new(12, 2048, 0);
    struct zenixfs *fs;
    CHECK(zenixfs_mkfs(&m->dev, "test", 0, 1000) == 0);
    CHECK(zenixfs_mount(&fs, &m->dev, 64) == 0);
    zenixfs_set_readn(fs, zmem_readn);      /* d42: whole blocks straight in (here: the big file still in the cache, unsynced) */
    CHECK(zenixfs_charset(fs) == ZENIXFS_CHARSET_LATIN1);
    CHECK(zenixfs_set_charset(fs, ZENIXFS_CHARSET_UTF8) == 0);
    zenixfs_set_time(fs, 2000);
    {   /* both encodings are just bytes: Latin-1 a-diaeresis and UTF-8 a-diaeresis are different names and both work */
        uint32_t u1, u2, l;
        CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "\xe4", 1, 0644, 0, 0, &u1) == 0);
        CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "\xc3\xa4", 2, 0644, 0, 0, &u2) == 0 && u1 != u2);
        CHECK(zenixfs_lookup(fs, ZENIXFS_ROOT_INO, "\xe4", 1, &l) == 0 && l == u1);
        CHECK(zenixfs_lookup(fs, ZENIXFS_ROOT_INO, "\xc3\xa4", 2, &l) == 0 && l == u2);
        CHECK(zenixfs_unlink(fs, ZENIXFS_ROOT_INO, "\xe4", 1) == 0 && zenixfs_unlink(fs, ZENIXFS_ROOT_INO, "\xc3\xa4", 2) == 0);
    }
    uint32_t d, f, f2, x;
    CHECK(zenixfs_mkdir(fs, ZENIXFS_ROOT_INO, "etc", 3, 0755, 0, 0, &d) == 0);
    CHECK(zenixfs_create(fs, d, "passwd", 6, 0644, 0, 0, &f) == 0);
    CHECK(zenixfs_create(fs, d, "passwd", 6, 0644, 0, 0, &x) == ZENIXFS_EEXIST);
    CHECK(zenixfs_write(fs, f, 0, "root:x:0:0\n", 11) == 11);
    char buf[64];
    CHECK(zenixfs_read(fs, f, 0, buf, 64) == 11 && !memcmp(buf, "root:x:0:0\n", 11));
    /* big file crosses inline -> extents */
    CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "big", 3, 0644, 0, 0, &f2) == 0);
    uint8_t *data = malloc(300000); for (int i = 0; i < 300000; i++) data[i] = (uint8_t)(i * 7 + i / 251);
    CHECK(zenixfs_write(fs, f2, 0, data, 300000) == 300000);
    uint8_t *back = malloc(300000);
    CHECK(zenixfs_read(fs, f2, 0, back, 300000) == 300000 && !memcmp(back, data, 300000));
    CHECK(zenixfs_sync(fs) == 0);
    CHECK(zenixfs_fsck(fs, logmsg, NULL) == 0);
    CHECK(zenixfs_unmount(fs) == 0);
    CHECK(zenixfs_mount(&fs, &m->dev, 64) == 0);
    zenixfs_set_readn(fs, zmem_readn);
    CHECK(zenixfs_charset(fs) == ZENIXFS_CHARSET_UTF8);
    CHECK(zenixfs_lookup(fs, ZENIXFS_ROOT_INO, "big", 3, &f2) == 0);
    memset(back, 0, 300000);
    CHECK(zenixfs_read(fs, f2, 0, back, 300000) == 300000 && !memcmp(back, data, 300000));
    CHECK(zenixfs_lookup(fs, ZENIXFS_ROOT_INO, "etc", 3, &d) == 0 && zenixfs_lookup(fs, d, "passwd", 6, &f) == 0);
    CHECK(zenixfs_read(fs, f, 0, buf, 64) == 11);
    {   /* d42 review: the read scratch's remembered block must be forgotten when a cached block passes through it */
        uint32_t g; uint8_t one[4096], b2[16];
        memset(one, 0x5A, sizeof one);
        CHECK(zenixfs_read(fs, f2, 0, b2, 16) == 16 && !memcmp(b2, data, 16));             /* block 0 of big, from the disk */
        CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "dirty", 5, 0644, 0, 0, &g) == 0);
        CHECK(zenixfs_write(fs, g, 0, one, sizeof one) == (int)sizeof one);                 /* a new block, in the cache */
        CHECK(zenixfs_read(fs, g, 0, b2, 16) == 16 && b2[0] == 0x5A);
        CHECK(zenixfs_read(fs, f2, 0, b2, 16) == 16 && !memcmp(b2, data, 16));              /* big's block 0 again */
        CHECK(zenixfs_unlink(fs, ZENIXFS_ROOT_INO, "dirty", 5) == 0);
    }
    /* sparse + truncate */
    CHECK(zenixfs_write(fs, f2, 1000000, "Z", 1) == 1);
    CHECK(zenixfs_read(fs, f2, 500000, back, 10) == 10 && back[0] == 0);
    {   /* d42: one read over the data, the hole and the last byte, at an odd offset and at a block's start */
        uint8_t *all = malloc(1000001);
        unsigned r0 = m->readns;
        CHECK(zenixfs_read(fs, f2, 0, all, 1000001) == 1000001 && !memcmp(all, data, 300000) && all[1000000] == 'Z');
        int z = 1; for (int i = 300000; i < 1000000; i++) if (all[i]) z = 0;
        CHECK(z);
        CHECK(zenixfs_read(fs, f2, 1001, all, 250000) == 250000 && !memcmp(all, data + 1001, 250000));
        CHECK(zenixfs_read(fs, f2, 8192, all, 200000) == 200000 && !memcmp(all, data + 8192, 200000));
        CHECK(m->readns > r0);
        free(all);
    }
    CHECK(zenixfs_truncate(fs, f2, 5000) == 0);
    CHECK(zenixfs_read(fs, f2, 0, back, 5000) == 5000 && !memcmp(back, data, 5000));
    CHECK(zenixfs_truncate(fs, f2, 9000) == 0);
    CHECK(zenixfs_read(fs, f2, 4990, back, 20) == 20 && !memcmp(back, data + 4990, 10) && back[10] == 0);
    /* links, symlink, rename, rmdir */
    CHECK(zenixfs_link(fs, ZENIXFS_ROOT_INO, "big2", 4, f2) == 0);
    struct zenixfs_inode in; CHECK(zenixfs_getattr(fs, f2, &in) == 0 && in.nlink == 2);
    CHECK(zenixfs_symlink(fs, ZENIXFS_ROOT_INO, "sl", 2, "etc/passwd", 0, 0, &x) == 0);
    CHECK(zenixfs_readlink(fs, x, buf, 64) == 10 && !memcmp(buf, "etc/passwd", 10));
    CHECK(zenixfs_rmdir(fs, ZENIXFS_ROOT_INO, "etc", 3) == ZENIXFS_ENOTEMPTY);
    CHECK(zenixfs_rename(fs, d, "passwd", 6, ZENIXFS_ROOT_INO, "pw", 2) == 0);
    CHECK(zenixfs_rmdir(fs, ZENIXFS_ROOT_INO, "etc", 3) == 0);
    CHECK(zenixfs_unlink(fs, ZENIXFS_ROOT_INO, "big", 3) == 0);
    CHECK(zenixfs_unlink(fs, ZENIXFS_ROOT_INO, "big2", 4) == 0);
    CHECK(zenixfs_lookup(fs, ZENIXFS_ROOT_INO, "big", 3, &x) == ZENIXFS_ENOENT);
    CHECK(zenixfs_fsck(fs, logmsg, NULL) == 0);
    struct zenixfs_stats st; zenixfs_get_stats(fs, &st);
    printf("  basic: %u commits, %u writes, %u flushes, %u cache hits, %u misses\n", st.commits, st.writes, st.flushes, st.cache_hits, st.cache_misses);
    CHECK(zenixfs_unmount(fs) == 0);
    free(data); free(back); zmem_free(m);
    return 0;
}

/* ---------- model for the random test ---------- */
#define MAXN 4000
struct mnode { int used, type; uint8_t *data; size_t size; int nlink; int parent; };   /* type: 0 file 1 dir 2 symlink */
struct ment { int used, dir, node; char name[4]; };
static struct mnode mn[MAXN];
static struct ment me[MAXN * 2];
static void model_reset(void)
{
    for (int i = 0; i < MAXN; i++) free(mn[i].data);
    memset(mn, 0, sizeof mn); memset(me, 0, sizeof me);
    mn[0].used = 1; mn[0].type = 1; mn[0].nlink = 2; mn[0].parent = 0;
}
static int m_find(int dir, const char *name) { for (int i = 0; i < MAXN * 2; i++) if (me[i].used && me[i].dir == dir && !strcmp(me[i].name, name)) return i; return -1; }
static int m_newnode(int type) { for (int i = 1; i < MAXN; i++) if (!mn[i].used) { memset(&mn[i], 0, sizeof mn[i]); mn[i].used = 1; mn[i].type = type; mn[i].nlink = type == 1 ? 2 : 1; return i; } return -1; }
static int m_newent(int dir, const char *name, int node) { for (int i = 0; i < MAXN * 2; i++) if (!me[i].used) { me[i].used = 1; me[i].dir = dir; me[i].node = node; strcpy(me[i].name, name); return i; } return -1; }
static int m_dir_empty(int dir) { for (int i = 0; i < MAXN * 2; i++) if (me[i].used && me[i].dir == dir) return 0; return 1; }
static void m_unref(int node)
{
    if (--mn[node].nlink <= 0) { free(mn[node].data); mn[node].data = NULL; mn[node].used = 0; }
}
static void m_resize(int node, size_t sz)
{
    mn[node].data = realloc(mn[node].data, sz ? sz : 1);
    if (sz > mn[node].size) memset(mn[node].data + mn[node].size, 0, sz - mn[node].size);
    mn[node].size = sz;
}
static void model_sig_walk(int dir, const char *path, struct sigbuf *b)
{
    for (int i = 0; i < MAXN * 2; i++) {
        if (!me[i].used || me[i].dir != dir) continue;
        int n = me[i].node; char p[2000]; snprintf(p, sizeof p, "%s/%s", path, me[i].name);
        uint64_t h = 1469598103934665603ull;
        if (mn[n].type != 1) h = fnv(h, mn[n].data ? mn[n].data : (uint8_t *)"", mn[n].size);
        unsigned mode = mn[n].type == 1 ? 040755 : mn[n].type == 2 ? 0120777 : 0100644;
        char line[2200];
        snprintf(line, sizeof line, "%s|%o|%llu|%u|%016llx", p, mode, (unsigned long long)(mn[n].type == 1 ? 0 : mn[n].size),
                 mn[n].type == 1 ? 0 : mn[n].nlink, (unsigned long long)h);
        sig_add(b, line);
        if (mn[n].type == 1) model_sig_walk(n, p, b);
    }
}
static char *model_sig(void)
{
    struct sigbuf b = {0};
    model_sig_walk(0, "", &b);
    if (!b.s) b.s = strdup("");
    return sig_sorted(&b);
}
static int node_ino(struct zenixfs *fs, int node, uint32_t *ino)    /* resolve a model directory to an inode number */
{
    if (node == 0) { *ino = ZENIXFS_ROOT_INO; return 0; }
    uint32_t pi; int e = node_ino(fs, mn[node].parent, &pi);
    if (e) return e;
    for (int i = 0; i < MAXN * 2; i++) if (me[i].used && me[i].node == node && me[i].dir == mn[node].parent)
        return zenixfs_lookup(fs, pi, me[i].name, strlen(me[i].name), ino);
    return -1;
}

static const char *NAMES[] = { "a", "b", "c", "d", "e", "f", "g", "h", "i", "j" };
static int pick_dir(void) { int c[MAXN], n = 0; for (int i = 0; i < MAXN; i++) if (mn[i].used && mn[i].type == 1) c[n++] = i; return c[rn(n)]; }
static int pick_ent(int want_dir)   /* a random entry; want_dir: -1 any, 0 non-dir, 1 dir */
{
    int c[MAXN * 2], n = 0;
    for (int i = 0; i < MAXN * 2; i++) if (me[i].used && (want_dir < 0 || (mn[me[i].node].type == 1) == want_dir)) c[n++] = i;
    return n ? c[rn(n)] : -1;
}
static int is_under(int node, int anc) { while (1) { if (node == anc) return 1; if (node == 0) return 0; node = mn[node].parent; } }

/* one random operation on fs and model; returns 0, or 1 when fs and model disagree */
static int random_op(struct zenixfs *fs, int bounded_write)
{
    int op = rn(100); uint32_t di, ino;
    if (bounded_write == 3 && rn(3)) op = 30;                /* mostly writes: the volume's free blocks go round several times */
    if (op < 22) {                                           /* create */
        int d = pick_dir(); const char *nm = NAMES[rn(10)];
        if (node_ino(fs, d, &di)) { printf("  resolve failed\n"); return 1; }
        int exists = m_find(d, nm) >= 0;
        int r = zenixfs_create(fs, di, nm, strlen(nm), 0644, 1, 2, &ino);
        if (exists) { if (r != ZENIXFS_EEXIST) { printf("  create existing gave %d\n", r); return 1; } return 0; }
        if (r) { printf("  create failed %d\n", r); return 1; }
        int n = m_newnode(0); if (n < 0) return 0; m_newent(d, nm, n);
    } else if (op < 50) {                                    /* write */
        int e = pick_ent(0); if (e < 0) return 0;
        int n = me[e].node; if (mn[n].type != 0) return 0;
        if (node_ino(fs, me[e].dir, &di) || zenixfs_lookup(fs, di, me[e].name, strlen(me[e].name), &ino)) { printf("  lookup failed\n"); return 1; }
        size_t off, len;
        if (bounded_write == 2) { off = rn(30000); len = 1 + rn(30000); }                    /* fat: fills a big volume across several map pages */
        else if (bounded_write == 3) { off = rn(2) ? rn(12) * 1024 : rn(12000); len = 1 + rn(14000); }     /* several blocks in one operation */
        else if (bounded_write) { size_t blk = 1024; size_t b0 = rn(6) * blk; off = b0 + rn(blk); len = 1 + rn(blk - (off - b0)); }
        else { off = rn(7000); len = 1 + rn(900); }
        static uint8_t buf[32768]; for (size_t i = 0; i < len; i++) buf[i] = (uint8_t)rnd();
        int r = zenixfs_write(fs, ino, off, buf, len);
        if (r != (int)len) { printf("  write gave %d\n", r); return 1; }
        if (off + len > mn[n].size) m_resize(n, off + len);
        memcpy(mn[n].data + off, buf, len);
    } else if (op < 58) {                                    /* truncate */
        int e = pick_ent(0); if (e < 0) return 0;
        int n = me[e].node; if (mn[n].type != 0) return 0;
        if (node_ino(fs, me[e].dir, &di) || zenixfs_lookup(fs, di, me[e].name, strlen(me[e].name), &ino)) return 1;
        size_t sz = bounded_write == 2 ? rn(60000) : rn(7000);
        if (bounded_write == 1 || bounded_write == 3) sz = rn(2) ? 0 : mn[n].size;      /* a shrink to a block edge can be split by a commit; keep it atomic */
        int r = zenixfs_truncate(fs, ino, sz);
        if (r) { printf("  truncate gave %d\n", r); return 1; }
        m_resize(n, sz);
    } else if (op < 70) {                                    /* unlink */
        int e = pick_ent(0); if (e < 0) return 0;
        if (node_ino(fs, me[e].dir, &di)) return 1;
        int r = zenixfs_unlink(fs, di, me[e].name, strlen(me[e].name));
        if (r) { printf("  unlink gave %d\n", r); return 1; }
        int n = me[e].node; me[e].used = 0; m_unref(n);
    } else if (op < 78) {                                    /* mkdir */
        int d = pick_dir(); const char *nm = NAMES[rn(10)];
        if (node_ino(fs, d, &di)) return 1;
        int exists = m_find(d, nm) >= 0;
        int r = zenixfs_mkdir(fs, di, nm, strlen(nm), 0755, 0, 0, &ino);
        if (exists) return r == ZENIXFS_EEXIST ? 0 : 1;
        if (r) { printf("  mkdir gave %d\n", r); return 1; }
        int n = m_newnode(1); if (n < 0) return 0;
        mn[n].parent = d; m_newent(d, nm, n); mn[d].nlink++;
    } else if (op < 84) {                                    /* rmdir */
        int e = pick_ent(1); if (e < 0) return 0;
        int n = me[e].node;
        if (node_ino(fs, me[e].dir, &di)) return 1;
        int r = zenixfs_rmdir(fs, di, me[e].name, strlen(me[e].name));
        if (!m_dir_empty(n)) return r == ZENIXFS_ENOTEMPTY ? 0 : (printf("  rmdir nonempty gave %d\n", r), 1);
        if (r) { printf("  rmdir gave %d\n", r); return 1; }
        mn[me[e].dir].nlink--; me[e].used = 0; mn[n].used = 0;
    } else if (op < 92) {                                    /* rename */
        int e = pick_ent(-1); if (e < 0) return 0;
        int n = me[e].node, nd = pick_dir(); const char *nm = NAMES[rn(10)];
        if (mn[n].type == 1 && is_under(nd, n)) {
            uint32_t oi; if (node_ino(fs, me[e].dir, &oi) || node_ino(fs, nd, &di)) return 1;
            int r = zenixfs_rename(fs, oi, me[e].name, strlen(me[e].name), di, nm, strlen(nm));
            return r == ZENIXFS_EINVAL ? 0 : (printf("  rename into itself gave %d\n", r), 1);
        }
        int t = m_find(nd, nm);
        if (t >= 0 && (mn[me[t].node].type == 1 || mn[n].type == 1)) return 0;   /* skip the dir-replace cases */
        if (t >= 0 && me[t].node == n) return 0;
        uint32_t oi; if (node_ino(fs, me[e].dir, &oi) || node_ino(fs, nd, &di)) return 1;
        int r = zenixfs_rename(fs, oi, me[e].name, strlen(me[e].name), di, nm, strlen(nm));
        if (r) { printf("  rename gave %d\n", r); return 1; }
        if (t >= 0) { int tn = me[t].node; me[t].used = 0; m_unref(tn); }
        if (mn[n].type == 1) { mn[me[e].dir].nlink--; mn[nd].nlink++; mn[n].parent = nd; }
        me[e].dir = nd; strcpy(me[e].name, nm);
    } else if (op < 96) {                                    /* hard link */
        int e = pick_ent(0); if (e < 0) return 0;
        int nd = pick_dir(); const char *nm = NAMES[rn(10)];
        if (m_find(nd, nm) >= 0) return 0;
        uint32_t oi; if (node_ino(fs, me[e].dir, &oi) || node_ino(fs, nd, &di) || zenixfs_lookup(fs, oi, me[e].name, strlen(me[e].name), &ino)) return 1;
        int r = zenixfs_link(fs, di, nm, strlen(nm), ino);
        if (r) { printf("  link gave %d\n", r); return 1; }
        m_newent(nd, nm, me[e].node); mn[me[e].node].nlink++;
    } else {                                                 /* symlink */
        int d = pick_dir(); const char *nm = NAMES[rn(10)];
        if (m_find(d, nm) >= 0) return 0;
        if (node_ino(fs, d, &di)) return 1;
        char tgt[300]; int tl = 1 + rn(250); for (int i = 0; i < tl; i++) tgt[i] = 'a' + rn(26); tgt[tl] = 0;
        int r = zenixfs_symlink(fs, di, nm, strlen(nm), tgt, 0, 0, &ino);
        if (r) { printf("  symlink gave %d\n", r); return 1; }
        int n = m_newnode(2); if (n < 0) return 0;
        m_resize(n, tl); memcpy(mn[n].data, tgt, tl); m_newent(d, nm, n);
    }
    return 0;
}

static int compare_to_model(struct zenixfs *fs, const char *when)
{
    char *a = fs_sig(fs), *b = model_sig();
    int bad = !a || strcmp(a, b);
    if (bad) { printf("  MISMATCH %s\n--- fs ---\n%s\n--- model ---\n%s\n", when, a ? a : "(walk error)", b); }
    free(a); free(b);
    return bad;
}

static uint8_t gbuf[65536];                             /* zenixfs_set_gather's */
/* ---------- 2. random operations against the model ---------- */
static int test_random(void)
{
    for (int bs = 10; bs <= 12; bs += 2) {
        struct zmem *m = zmem_new(bs, bs == 10 ? 8192 : 2048, 0);
        struct zenixfs *fs;
        CHECK(zenixfs_mkfs(&m->dev, NULL, 0, 5) == 0);
        CHECK(zenixfs_mount(&fs, &m->dev, bs == 10 ? 40 : 256) == 0);  /* a small cache, and zfsd's with much fast RAM */
        zenixfs_set_writen(fs, zmem_writen); zenixfs_set_gather(fs, gbuf, bs == 10 ? 5000 : 65536);
        zenixfs_set_readn(fs, zmem_readn);                  /* reads of whole neighbouring blocks in one request (d42) */
        model_reset();
        int ops = 3000;
        for (int i = 0; i < ops; i++) {
            zenixfs_set_time(fs, 100 + i);
            if (random_op(fs, 0)) { printf("  op %d (bshift %d)\n", i, bs); failures++; return 1; }
            if (i % 250 == 249) {
                CHECK(!compare_to_model(fs, "periodic"));
                CHECK(zenixfs_fsck(fs, logmsg, NULL) == 0);
            }
            if (i % 700 == 699) { CHECK(zenixfs_unmount(fs) == 0); CHECK(zenixfs_mount(&fs, &m->dev, 40) == 0); CHECK(!compare_to_model(fs, "after remount")); }
            if (i % 700 == 350) zenixfs_set_readn(fs, zmem_readn);     /* the half after each remount without it, block by block */
        }
        struct zenixfs_stats st; zenixfs_get_stats(fs, &st);
        printf("  random bshift %d: %d ops, %u commits, %u writes, %u flushes, %u multi-block reads\n", bs, ops, st.commits, st.writes, st.flushes, m->readns);
        if (bs == 10) CHECK(m->readns > 0);
        CHECK(zenixfs_unmount(fs) == 0);
        zmem_free(m);
    }
    return 0;
}

/* ---------- 3. power cut: replay every prefix of the recorded writes ---------- */
static int powercut_run(int bshift, uint32_t nblocks, int mode, int ops, int stride, int bmpages, int cacheblk, int prefill)
{
    struct zmem *rec = zmem_new(bshift, nblocks, 1);
    struct zenixfs *fs;
    CHECK(zenixfs_mkfs(&rec->dev, NULL, 0, 5) == 0);
    if (prefill) {                                       /* fill the first map page so that the recorded workload runs on later pages */
        CHECK(zenixfs_mount_ex(&fs, &rec->dev, cacheblk, bmpages) == 0);
        uint32_t f; static uint8_t chunk[65536]; memset(chunk, 0x5A, sizeof chunk);
        CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "fill", 4, 0644, 0, 0, &f) == 0);
        for (int k = 0; k < prefill; k++) CHECK(zenixfs_write(fs, f, (uint64_t)k * sizeof chunk, chunk, sizeof chunk) == (int)sizeof chunk);
        CHECK(zenixfs_unmount(fs) == 0);
    }
    struct zmem *base = zmem_clone(rec);                 /* the image as mkfs (and the prefill) left it; the log starts after it */
    for (size_t i = 0; i < rec->nlog; i++) free(rec->log[i].data);
    rec->nlog = 0;
    CHECK(zenixfs_mount_ex(&fs, &rec->dev, cacheblk, bmpages) == 0);
    if (mode >= 2) { zenixfs_set_writen(fs, zmem_writen); zenixfs_set_gather(fs, gbuf, 16384); }  /* runs go to the disk before the commit that names them */
    model_reset();
    enum { MAXSIG = 400 };
    char *sigs[MAXSIG]; int nsig = 0; 
    int synced_sig[MAXSIG]; size_t synced_pos[MAXSIG]; int nsynced = 0;
    sigs[nsig] = fs_sig(fs); nsig++;
    for (int i = 0; i < ops && nsig < MAXSIG - 1; i++) {
        zenixfs_set_time(fs, 100 + i);
        CHECK(!random_op(fs, mode));
        sigs[nsig] = fs_sig(fs); nsig++;
        if (rn(12) == 0) {
            CHECK(zenixfs_sync(fs) == 0);
            synced_sig[nsynced] = nsig - 1; synced_pos[nsynced] = rec->nlog; nsynced++;
        }
    }
    CHECK(zenixfs_sync(fs) == 0);
    synced_sig[nsynced] = nsig - 1; synced_pos[nsynced] = rec->nlog; nsynced++;
    struct zenixfs_stats st; zenixfs_get_stats(fs, &st);
    int high = 0;
    for (uint32_t b = 8000; b < rec->dev.nblocks && (size_t)b << bshift < ((size_t)rec->dev.nblocks << bshift); b++) { const uint8_t *q = rec->img + ((size_t)b << bshift); for (int i = 0; i < (1 << bshift); i++) if (q[i]) { high++; break; } }
    printf("  power cut: %d states, %zu log entries, %u commits, %d blocks used beyond block 8000\n", nsig, rec->nlog, st.commits, high);
    if (mode >= 2) { printf("  power cut: %u runs of blocks written\n", rec->writens); CHECK(rec->writens > 20); }
    zenixfs_unmount(fs);
    size_t nlog = rec->nlog - 1;     /* the unmount's own (empty) activity is not part of the workload */
    (void)nlog;
    /* replay */
    struct zmem *work = zmem_clone(base);
    int tested = 0, reorder_tests = 0;
    size_t total = rec->nlog;
    for (size_t k = 0; k <= total; k++) {
        /* prefix of k log entries is applied in `work` */
        int sample = stride <= 1 || k % stride == 0 || k == total || (k > 0 && rec->log[k - 1].is_flush);
        if (!sample) { if (k < total) zmem_apply(work, &rec->log[k]); continue; }
        struct zmem *img = zmem_clone(work);
        struct zenixfs *f2; int e = zenixfs_mount_ex(&f2, &img->dev, cacheblk, bmpages);
        if (e) { printf("  prefix %zu: mount failed %d\n", k, e); failures++; return 1; }
        char *s = fs_sig(f2);
        int bad = zenixfs_fsck(f2, quiet, NULL) != 0;
        int match = -1;
        for (int j = 0; j < nsig && s; j++) if (!strcmp(s, sigs[j])) match = j;
        int need = 0;                                      /* newest state that was already durable */
        for (int j = 0; j < nsynced; j++) if (synced_pos[j] <= k) need = synced_sig[j];
        if (!s || bad || match < 0 || match < need) {
            printf("  prefix %zu/%zu: %s (match=%d need>=%d fsck_bad=%d)\n", k, total, !s ? "walk error" : match < 0 ? "state is not any committed state" : "older than a durable state", match, need, bad);
            failures++; zenixfs_unmount(f2); zmem_free(img); free(s); return 1;
        }
        free(s); zenixfs_unmount(f2); zmem_free(img); tested++;
        if (k < total) {
            /* reordering: before applying a whole epoch, try random subsets of it */
            if (k == 0 || rec->log[k - 1].is_flush) {
                size_t end = k; while (end < total && !rec->log[end].is_flush) end++;
                if (end > k + 1) for (int t = 0; t < 4; t++) {
                    struct zmem *im2 = zmem_clone(work);
                    for (size_t q = k; q < end; q++) if (rn(2)) zmem_apply(im2, &rec->log[q]);
                    struct zenixfs *f3; int e3 = zenixfs_mount_ex(&f3, &im2->dev, cacheblk, bmpages);
                    if (e3) { printf("  reorder at %zu: mount failed %d\n", k, e3); failures++; return 1; }
                    char *s3 = fs_sig(f3); int ok = s3 != NULL, bad3 = zenixfs_fsck(f3, quiet, NULL) != 0;
                    int m3 = -1; for (int j = 0; j < nsig && s3; j++) if (!strcmp(s3, sigs[j])) m3 = j;
                    if (!ok || bad3 || m3 < 0) { printf("  reorder at %zu..%zu: bad state (match=%d fsck_bad=%d)\n", k, end, m3, bad3); failures++; return 1; }
                    free(s3); zenixfs_unmount(f3); zmem_free(im2); reorder_tests++;
                }
            }
            zmem_apply(work, &rec->log[k]);
        }
    }
    printf("  power cut: %d prefixes and %d reordered epochs all mount, pass fsck and equal a committed state\n", tested, reorder_tests);
    for (int j = 0; j < nsig; j++) free(sigs[j]);
    zmem_free(work); zmem_free(base); zmem_free(rec);
    return 0;
}

static int test_powercut(void) { return powercut_run(10, 700, 1, 300, 1, 0, 32, 0); }
/* writes of several blocks straight to the disk (zenixfs_set_writen), every prefix */
static int test_runcut(void) { return powercut_run(10, 700, 3, 390, 1, 0, 400, 0); }
/* a volume of several map pages with only one page in RAM, large writes, and a sampled replay (slow: not in the default run) */
static int test_bigpower(void) { return powercut_run(10, 30000, 2, 380, 11, 1, 1000, 120); }     /* 120 x 64 KB = 7.5 MB of fill */

/* ---------- 4. bit flips in metadata must never read back as silently different content ---------- */
static int test_bitflip(void)
{
    struct zmem *m = zmem_new(10, 4096, 0);
    struct zenixfs *fs;
    CHECK(zenixfs_mkfs(&m->dev, NULL, 0, 5) == 0);
    CHECK(zenixfs_mount(&fs, &m->dev, 40) == 0);
    model_reset();
    for (int i = 0; i < 400; i++) { zenixfs_set_time(fs, i); CHECK(!random_op(fs, 0)); }
    CHECK(zenixfs_unmount(fs) == 0);
    CHECK(zenixfs_mount(&fs, &m->dev, 40) == 0);
    char *want = fs_sig(fs);
    zenixfs_unmount(fs);
    int detected = 0, harmless = 0, trials = 0;
    for (int t = 0; t < 600; t++) {
        uint32_t blk; int tries = 0;
        do { blk = rn(m->dev.nblocks); tries++; } while (tries < 5000 && !(m->img[(size_t)blk * 1024 + 4] == 0x5A && m->img[(size_t)blk * 1024 + 5] == 0x42));
        if (tries >= 5000) break;
        struct zmem *c = zmem_clone(m);
        size_t byte = (size_t)blk * 1024 + rn(1024);
        c->img[byte] ^= 1 << rn(8);
        trials++;
        struct zenixfs *f2; int e = zenixfs_mount(&f2, &c->dev, 40);
        if (e) { detected++; zmem_free(c); continue; }
        char *s = fs_sig(f2);
        int bad = zenixfs_fsck(f2, quiet, NULL) != 0;
        struct zenixfs_stats mst; zenixfs_get_stats(f2, &mst);
        if (!s || bad || mst.mount_damage) detected++;
        else if (!strcmp(s, want)) harmless++;
        else { printf("  SILENT CORRUPTION: flip in block %u byte %zu (type %d level %d) changed content with no error\n", blk, byte - (size_t)blk * 1024, m->img[(size_t)blk*1024+6], m->img[(size_t)blk*1024+7]); failures++; return 1; }
        free(s); zenixfs_unmount(f2); zmem_free(c);
    }
    printf("  bit flips: %d trials: %d detected, %d harmless (unused or old copy), 0 silent\n", trials, detected, harmless);
    free(want); zmem_free(m);
    return 0;
}

/* ---------- a volume of several free-space map pages (6) with ONE page in RAM, big random writes against the model ---------- */
static int test_bigvol(void)
{
    struct zmem *m = zmem_new(10, 40000, 0);
    struct zenixfs *fs;
    CHECK(zenixfs_mkfs(&m->dev, NULL, 0, 5) == 0);
    CHECK(zenixfs_mount_ex(&fs, &m->dev, 48, 1) == 0);
    zenixfs_set_writen(fs, zmem_writen); zenixfs_set_gather(fs, gbuf, sizeof gbuf);
    model_reset();
    for (int i = 0; i < 20000; i++) {
        zenixfs_set_time(fs, 100 + i);
        if (random_op(fs, 2)) { printf("  op %d\n", i); failures++; return 1; }
        if (i % 2000 == 1999) { CHECK(!compare_to_model(fs, "bigvol periodic")); CHECK(zenixfs_fsck(fs, logmsg, NULL) == 0); }
        if (i % 5000 == 4999) { CHECK(zenixfs_unmount(fs) == 0); CHECK(zenixfs_mount_ex(&fs, &m->dev, 48, 1) == 0); CHECK(!compare_to_model(fs, "bigvol remount")); if (i / 5000 & 1) { zenixfs_set_writen(fs, zmem_writen); zenixfs_set_gather(fs, gbuf, sizeof gbuf); } }
    }
    struct zenixfs_stats st; zenixfs_get_stats(fs, &st);
    struct zenixfs_statfs sf; zenixfs_statfs(fs, &sf);
    printf("  bigvol: 20000 ops, %u commits, %u writes, %u reads; %u of %u blocks free at the end\n", st.commits, st.writes, st.reads, sf.bfree, sf.blocks);
    CHECK(zenixfs_unmount(fs) == 0);
    int high = 0;                                   /* blocks used beyond the first map page (7936 blocks): proves the other pages were in play */
    for (uint32_t b = 8000; b < m->dev.nblocks; b++) { const uint8_t *q = m->img + ((size_t)b << 10); for (int i = 0; i < 1024; i++) if (q[i]) { high++; break; } }
    printf("  bigvol: %d blocks written beyond the first map page\n", high);
    printf("  bigvol: %u runs of blocks written\n", m->writens);
    CHECK(high > 100 && m->writens > 1000);
    zmem_free(m);
    return 0;
}

/* ---------- runs of blocks (zenixfs_set_writen): what goes to the disk, a failed request, a full volume ---------- */
static int free_after_sync(struct zenixfs *fs) { struct zenixfs_statfs s; return zenixfs_sync(fs) || zenixfs_statfs(fs, &s) ? -1 : (int)s.bfree; }
static int test_runs(void)
{
    enum { MB = 1 << 20 };
    static uint8_t a[MB], b[MB], r[MB];
    for (int i = 0; i < MB; i++) { a[i] = (uint8_t)(i * 7 + i / 251); b[i] = (uint8_t)(i * 5 + i / 127 + 1); }
    for (int bs = 10; bs <= 12; bs++) {
        uint32_t B = 1u << bs, f, g;
        struct zmem *m = zmem_new(bs, 6u << (20 - bs), 0);
        struct zenixfs *fs;
        CHECK(zenixfs_mkfs(&m->dev, NULL, 0, 5) == 0 && zenixfs_mount(&fs, &m->dev, 48) == 0);
        zenixfs_set_writen(fs, zmem_writen); zenixfs_set_readn(fs, zmem_readn);
        CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "f", 1, 0644, 0, 0, &f) == 0);
        /* a new file of 1 MB in 64 KB writes: 16 requests for the data, nothing else before the commit */
        unsigned w0 = m->writes;
        for (int o = 0; o < MB; o += 65536) CHECK(zenixfs_write(fs, f, o, a + o, 65536) == 65536);
        CHECK(m->writens == 16);
        unsigned few = m->writes - w0 - (MB >> bs);
        int f0 = free_after_sync(fs);
        printf("  runs %u: 1 MB in %u requests, %u other writes before the commit\n", B, m->writens, few);
        CHECK(few == 0);
        CHECK(zenixfs_read(fs, f, 0, r, MB) == MB && !memcmp(r, a, MB));
        /* a request that fails halfway, over old blocks and into a hole: the error is told, nothing changed, no block lost */
        m->failn = 1; CHECK(zenixfs_write(fs, f, 65536, b, 65536) == ZENIXFS_EIO);
        m->failn = 1; CHECK(zenixfs_write(fs, f, MB, b, 65536) == ZENIXFS_EIO);
        struct zenixfs_inode in; CHECK(zenixfs_getattr(fs, f, &in) == 0 && in.size == MB);
        CHECK(zenixfs_read(fs, f, 0, r, MB) == MB && !memcmp(r, a, MB));
        CHECK(free_after_sync(fs) == f0 && zenixfs_fsck(fs, logmsg, NULL) == 0);
        /* the same place again and again with no sync, part of a block, then whole ones: read back at once and later */
        for (int t = 0; t < 40; t++) {
            uint32_t off = rn(MB / 2), len = 1 + rn(200000);
            if (t & 1) off &= ~(B - 1);
            CHECK(zenixfs_write(fs, f, off, b + off, len) == (int)len); memcpy(a + off, b + off, len);
            off = rn(MB / 2); len = 1 + rn(5000);
            CHECK(zenixfs_write(fs, f, off, b + len, len) == (int)len); memcpy(a + off, b + len, len);
            CHECK(zenixfs_read(fs, f, 0, r, MB) == MB && !memcmp(r, a, MB));
        }
        int f1 = free_after_sync(fs);                            /* (the file is in more pieces now: a few tree blocks more) */
        printf("  runs %u: free blocks %d, after the rewrites %d\n", B, f0, f1);
        CHECK(f1 <= f0 && f1 >= f0 - 24 && zenixfs_fsck(fs, logmsg, NULL) == 0);
        /* fill the volume with runs: ENOSPC, the rest intact, and all of it back afterwards */
        CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "g", 1, 0644, 0, 0, &g) == 0);
        int e = 0; uint64_t o = 0;
        while ((e = zenixfs_write(fs, g, o, b, 65536)) == 65536) o += 65536;
        CHECK(e == ZENIXFS_ENOSPC && o > 2 * MB);
        CHECK(zenixfs_fsck(fs, logmsg, NULL) == 0);
        CHECK(zenixfs_read(fs, f, 0, r, MB) == MB && !memcmp(r, a, MB));
        CHECK(zenixfs_unlink(fs, ZENIXFS_ROOT_INO, "g", 1) == 0);
        CHECK(free_after_sync(fs) >= f1 - 24);
        CHECK(zenixfs_unmount(fs) == 0 && zenixfs_mount(&fs, &m->dev, 48) == 0);
        CHECK(zenixfs_read(fs, f, 0, r, MB) == MB && !memcmp(r, a, MB) && zenixfs_fsck(fs, logmsg, NULL) == 0);
        zenixfs_unmount(fs); zmem_free(m);
    }
    return 0;
}

/* a big write over a file on a nearly full volume: the replaced blocks come back by a commit in its middle, not ENOSPC */
/* a program that writes 1 KB at a time: a commit's neighbouring blocks in one request (zenixfs_set_gather); a request that
 * fails there gives the volume up, and the disk still holds the last commit */
static int test_gather(void)
{
    static uint8_t a[400000], r[400000];
    for (size_t i = 0; i < sizeof a; i++) a[i] = (uint8_t)(i * 7 + i / 251);
    for (int bs = 10; bs <= 12; bs++) {
        unsigned req[2];
        for (int g = 0; g < 2; g++) {
            struct zmem *m = zmem_new(bs, 6u << (20 - bs), 0);
            struct zenixfs *fs; uint32_t f;
            CHECK(zenixfs_mkfs(&m->dev, NULL, 0, 5) == 0 && zenixfs_mount(&fs, &m->dev, 48) == 0);
            zenixfs_set_writen(fs, zmem_writen);
            if (g) zenixfs_set_gather(fs, gbuf, 32768);
            CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "f", 1, 0644, 0, 0, &f) == 0 && zenixfs_sync(fs) == 0);
            struct zenixfs_stats s0, s1; zenixfs_get_stats(fs, &s0);
            for (size_t o = 0; o < sizeof a; o += 1000) CHECK(zenixfs_write(fs, f, o, a + o, 1000) == 1000);
            CHECK(zenixfs_sync(fs) == 0);
            zenixfs_get_stats(fs, &s1); req[g] = s1.writes - s0.writes;
            CHECK(zenixfs_read(fs, f, 0, r, sizeof r) == (int)sizeof r && !memcmp(r, a, sizeof r) && zenixfs_fsck(fs, logmsg, NULL) == 0);
            if (g) {                                         /* (this mount's next data blocks are neighbours) */
                for (size_t o = 0; o < 20000; o += 1000) CHECK(zenixfs_write(fs, f, o, a + 1000, 1000) == 1000);
                m->failn = 1;
                CHECK(zenixfs_sync(fs) == ZENIXFS_EIO && zenixfs_write(fs, f, 0, a, 10) == ZENIXFS_EIO);
                zenixfs_unmount(fs);
            } else CHECK(zenixfs_unmount(fs) == 0);
            CHECK(zenixfs_mount(&fs, &m->dev, 48) == 0 && zenixfs_fsck(fs, logmsg, NULL) == 0);
            CHECK(zenixfs_read(fs, f, 0, r, sizeof r) == (int)sizeof r && !memcmp(r, a, sizeof r));
            zenixfs_unmount(fs); zmem_free(m);
        }
        printf("  gather %d: 400 KB in 1000-byte writes: %u requests, gathered %u\n", 1 << bs, req[0], req[1]);
        CHECK(req[1] * 3 < req[0]);
    }
    return 0;
}
static int test_runs_full(void)
{
    enum { MB = 1 << 20 };
    static uint8_t a[MB], r[MB];
    for (int bs = 10; bs <= 12; bs++) for (int runs = 0; runs < 2; runs++) for (int call = 65536; call <= MB; call *= 16) {
        uint32_t B = 1u << bs, f, g;
        struct zmem *m = zmem_new(bs, 8u << (20 - bs), 0);
        struct zenixfs *fs; struct zenixfs_statfs st;
        CHECK(zenixfs_mkfs(&m->dev, NULL, 0, 5) == 0 && zenixfs_mount(&fs, &m->dev, 48) == 0);
        if (runs) { zenixfs_set_writen(fs, zmem_writen); zenixfs_set_gather(fs, gbuf, 32768); }
        memset(a, 1, MB);
        CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "f", 1, 0644, 0, 0, &f) == 0 && zenixfs_write(fs, f, 0, a, MB) == MB);
        CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "g", 1, 0644, 0, 0, &g) == 0 && zenixfs_sync(fs) == 0);
        for (uint64_t o = 0; ; o += B) {          /* the rest filled down to 300 KB */
            CHECK(zenixfs_statfs(fs, &st) == 0);
            if (st.bfree * B < 300000 + 8u * MB / 50) break;
            CHECK(zenixfs_write(fs, g, o, a, B) == (int)B);
        }
        CHECK(zenixfs_sync(fs) == 0);
        memset(a, 2, MB);
        for (int o = 0; o < MB; o += call) CHECK(zenixfs_write(fs, f, o, a + o, call) == call);
        CHECK(zenixfs_read(fs, f, 0, r, MB) == MB && !memcmp(r, a, MB) && zenixfs_sync(fs) == 0 && zenixfs_fsck(fs, logmsg, NULL) == 0);
        CHECK(zenixfs_unmount(fs) == 0);
        zmem_free(m);
    }
    return 0;
}
/* one read of the tree fails somewhere in a write, at every place where the next extent may be in another leaf: an error,
 * and what is committed after it is sound (no block both used and free: the next file would be written over this one) */
static int test_readfail(void)
{
    static uint8_t a[32768];
    memset(a, 1, sizeof a);
    int errs = 0, stopped = 0;
    for (int runs = 0; runs < 2; runs++) for (int over = 0; over < 2; over++)
        for (uint32_t gap = 0; gap < 60; gap++) for (unsigned k = 1; k < 9; k++) {
            struct zmem *m = zmem_new(10, 4096, 0);
            struct zenixfs *fs; uint32_t f;
            CHECK(zenixfs_mkfs(&m->dev, NULL, 0, 5) == 0 && zenixfs_mount(&fs, &m->dev, 48) == 0);
            CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "f", 1, 0644, 0, 0, &f) == 0);
            for (uint32_t q = 0; q < 120; q++)           /* many extents: a leaf holds about forty */
                for (uint32_t z = 0; z < (over ? 8u : 1u); z++) CHECK(zenixfs_write(fs, f, (uint64_t)(q * 16 + z * 2) * 1024, a, 1024) == 1024);
            CHECK(zenixfs_unmount(fs) == 0 && zenixfs_mount(&fs, &m->dev, 48) == 0);
            if (runs) { zenixfs_set_writen(fs, zmem_writen); zenixfs_set_gather(fs, gbuf, 32768); }
            m->failr = k;
            int len = over ? 16384 : 15360, e = zenixfs_write(fs, f, (uint64_t)(gap * 32 + !over) * 1024, a, len), hit = !m->failr;
            m->failr = 0;
            CHECK(e == len || (e < 0 && hit));
            errs += e < 0;
            if (zenixfs_sync(fs)) { stopped++; zenixfs_unmount(fs); CHECK(zenixfs_mount(&fs, &m->dev, 48) == 0); }
            CHECK(zenixfs_fsck(fs, logmsg, NULL) == 0);
            zenixfs_unmount(fs); zmem_free(m);
        }
    printf("  a failed read in a write: %d writes answered an error, %d volumes stopped being written, all sound\n", errs, stopped);
    CHECK(errs > 100);
    return 0;
}

/* ---------- 5. full volume: unlink must still work, and space comes back ---------- */
static int test_full(void)
{
    struct zmem *m = zmem_new(10, 1024, 0);
    struct zenixfs *fs; uint32_t f;
    CHECK(zenixfs_mkfs(&m->dev, NULL, 0, 5) == 0);
    CHECK(zenixfs_mount(&fs, &m->dev, 32) == 0);
    struct zenixfs_statfs a, b;
    CHECK(zenixfs_statfs(fs, &a) == 0);
    uint8_t buf[1024]; memset(buf, 7, sizeof buf);
    int n = 0, r = 0;
    for (; n < 100; n++) {
        char nm[16]; snprintf(nm, sizeof nm, "f%d", n);
        r = zenixfs_create(fs, ZENIXFS_ROOT_INO, nm, strlen(nm), 0644, 0, 0, &f);
        if (r) break;
        for (int k = 0; k < 40 && r >= 0; k++) r = zenixfs_write(fs, f, (uint64_t)k * 1024, buf, 1024);
        if (r < 0) break;
    }
    CHECK(r == ZENIXFS_ENOSPC);
    printf("  full: ENOSPC after %d files\n", n);
    for (int i = 0; i <= n; i++) { char nm[16]; snprintf(nm, sizeof nm, "f%d", i); int u = zenixfs_unlink(fs, ZENIXFS_ROOT_INO, nm, strlen(nm)); CHECK(u == 0 || u == ZENIXFS_ENOENT); }
    CHECK(zenixfs_sync(fs) == 0);
    CHECK(zenixfs_statfs(fs, &b) == 0);
    CHECK(b.bfree + 8 >= a.bfree);
    CHECK(zenixfs_fsck(fs, logmsg, NULL) == 0);
    CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "again", 5, 0644, 0, 0, &f) == 0);
    zenixfs_unmount(fs); zmem_free(m);
    return 0;
}

/* ---------- 6. orphans: unlinked while open, power cut, space is returned at mount ---------- */
static int test_orphan(void)
{
    struct zmem *m = zmem_new(10, 2048, 0);
    struct zenixfs *fs; uint32_t f;
    CHECK(zenixfs_mkfs(&m->dev, NULL, 0, 5) == 0);
    CHECK(zenixfs_mount(&fs, &m->dev, 32) == 0);
    struct zenixfs_statfs a, b; zenixfs_statfs(fs, &a);
    CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "tmp", 3, 0644, 0, 0, &f) == 0);
    uint8_t buf[4096]; memset(buf, 9, sizeof buf);
    CHECK(zenixfs_write(fs, f, 0, buf, 4096) == 4096);
    CHECK(zenixfs_orphan_add(fs, f) == 0);
    CHECK(zenixfs_unlink(fs, ZENIXFS_ROOT_INO, "tmp", 3) == 0);
    uint8_t r[16]; CHECK(zenixfs_read(fs, f, 0, r, 16) == 16 && r[0] == 9);   /* still readable */
    CHECK(zenixfs_sync(fs) == 0);                                              /* crash here: do not unmount */
    struct zmem *c = zmem_clone(m);
    struct zenixfs *f2; CHECK(zenixfs_mount(&f2, &c->dev, 32) == 0);               /* mount frees the orphan */
    CHECK(zenixfs_sync(f2) == 0);
    CHECK(zenixfs_fsck(f2, logmsg, NULL) == 0);
    zenixfs_statfs(f2, &b);
    CHECK(b.bfree + 4 >= a.bfree);
    zenixfs_unmount(f2); zmem_free(c);
    CHECK(zenixfs_orphan_done(fs, f) == 0);                                    /* the normal close path */
    CHECK(zenixfs_fsck(fs, logmsg, NULL) == 0);
    zenixfs_unmount(fs); zmem_free(m);
    return 0;
}


/* ---------- 7. names with the same directory hash form a chain: find, remove from the middle, list, check ---------- */
static uint32_t h24(const char *n)
{
    uint32_t h = 2166136261u;
    for (; *n; n++) { h ^= (uint8_t)*n; h *= 16777619u; }
    return ((h >> 8) ^ h) & 0xFFFFFF;
}
struct hp { uint32_t h, i; };
static int hpcmp(const void *a, const void *b)
{
    const struct hp *x = a, *y = b;
    return x->h != y->h ? (x->h < y->h ? -1 : 1) : (x->i < y->i ? -1 : x->i > y->i);
}
/* names that share one hash24 (a long collision chain), found once */
static uint32_t cgroup[16], cg;
static uint32_t collide_group(void)
{
    if (cg) return cg;
    enum { N = 9000000 };
    struct hp *v = malloc((size_t)N * sizeof *v);
    char nm[32];
    for (uint32_t i = 0; i < N; i++) { snprintf(nm, sizeof nm, "c%07u", i); v[i].h = h24(nm); v[i].i = i; }
    qsort(v, N, sizeof *v, hpcmp);
    uint32_t best = 0, bl = 0;
    for (uint32_t i = 0; i < N; ) { uint32_t j = i; while (j < N && v[j].h == v[i].h) j++; if (j - i > bl) { bl = j - i; best = i; } i = j; }
    printf("  longest chain found among %d names: %u names share one hash\n", (int)N, bl);
    cg = bl > 16 ? 16 : bl;
    for (uint32_t k = 0; k < cg; k++) cgroup[k] = v[best + k].i;
    free(v);
    return cg;
}
static int test_collide(void)
{
    char nm[32];
    uint32_t g = collide_group(), *group = cgroup;
    CHECK(g >= 5);
    struct zmem *m = zmem_new(11, 4096, 0);
    struct zenixfs *fs; uint32_t f, x;
    CHECK(zenixfs_mkfs(&m->dev, NULL, 0, 5) == 0);
    CHECK(zenixfs_mount(&fs, &m->dev, 64) == 0);
    for (uint32_t k = 0; k < g; k++) { snprintf(nm, sizeof nm, "c%07u", group[k]); CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, nm, strlen(nm), 0644, 0, 0, &f) == 0); CHECK(zenixfs_write(fs, f, 0, nm, strlen(nm)) > 0); }
    for (int round = 0; round < 3; round++) {
        for (uint32_t k = 0; k < g; k++) {
            snprintf(nm, sizeof nm, "c%07u", group[k]);
            if (zenixfs_lookup(fs, ZENIXFS_ROOT_INO, nm, strlen(nm), &x) != 0) continue;     /* removed earlier in this round */
            char back[32]; int n = zenixfs_read(fs, x, 0, back, sizeof back);
            CHECK(n == (int)strlen(nm) && !memcmp(back, nm, n));
        }
        /* remove the middle, then the first, then the last of what is left; each time all the rest must be found and listed */
        uint32_t order[3] = { g / 2, 0, g - 1 };
        snprintf(nm, sizeof nm, "c%07u", group[order[round]]);
        CHECK(zenixfs_unlink(fs, ZENIXFS_ROOT_INO, nm, strlen(nm)) == 0);
        CHECK(zenixfs_lookup(fs, ZENIXFS_ROOT_INO, nm, strlen(nm), &x) == ZENIXFS_ENOENT);
        uint64_t cookie = 0; char dn[300]; uint32_t di; uint8_t dt; int seen = 0;
        while (zenixfs_readdir(fs, ZENIXFS_ROOT_INO, &cookie, dn, &di, &dt) > 0) if (dn[0] == 'c') seen++;
        CHECK(seen == (int)g - 1 - round);
        CHECK(zenixfs_fsck(fs, logmsg, NULL) == 0);
    }
    /* put one back: it joins the end of the chain, everything still found */
    snprintf(nm, sizeof nm, "c%07u", group[0]);
    CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, nm, strlen(nm), 0644, 0, 0, &f) == 0);
    CHECK(zenixfs_lookup(fs, ZENIXFS_ROOT_INO, nm, strlen(nm), &x) == 0 && x == f);
    CHECK(zenixfs_unmount(fs) == 0);
    CHECK(zenixfs_mount(&fs, &m->dev, 64) == 0);
    CHECK(zenixfs_fsck(fs, logmsg, NULL) == 0);
    zenixfs_unmount(fs); zmem_free(m);
    return 0;
}

/* C9: removing names while a reader walks the directory: every name that stays is returned exactly once
 * (a removal used to move the last name of a hash chain into the hole, behind the reader) */
static int test_readdir_delete(void)
{
    char nm[32], dn[300]; uint32_t di, f; uint8_t dt;
    uint32_t g = collide_group();
    CHECK(g >= 5);
    struct zmem *m = zmem_new(11, 4096, 0);
    struct zenixfs *fs;
    CHECK(zenixfs_mkfs(&m->dev, NULL, 0, 5) == 0);
    CHECK(zenixfs_mount(&fs, &m->dev, 64) == 0);
    for (uint32_t k = 0; k < g; k++) { snprintf(nm, sizeof nm, "c%07u", cgroup[k]); CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, nm, strlen(nm), 0644, 0, 0, &f) == 0); }
    for (int i = 0; i < 40; i++) { snprintf(nm, sizeof nm, "other%d", i); CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, nm, strlen(nm), 0644, 0, 0, &f) == 0); }
    /* walk; after the third chain name, remove the first chain name (already returned) and every second "other" */
    uint64_t cookie = 0; int seen_c = 0, removed = 0;
    char gone[32]; snprintf(gone, sizeof gone, "c%07u", cgroup[0]);
    int count[64]; memset(count, 0, sizeof count);
    while (zenixfs_readdir(fs, ZENIXFS_ROOT_INO, &cookie, dn, &di, &dt) > 0) {
        if (dn[0] == 'c') {
            for (uint32_t k = 0; k < g; k++) { snprintf(nm, sizeof nm, "c%07u", cgroup[k]); if (!strcmp(nm, dn)) count[k]++; }
            if (++seen_c == 3 && !removed) {
                CHECK(zenixfs_unlink(fs, ZENIXFS_ROOT_INO, gone, strlen(gone)) == 0);
                for (int i = 0; i < 40; i += 2) { snprintf(nm, sizeof nm, "other%d", i); zenixfs_unlink(fs, ZENIXFS_ROOT_INO, nm, strlen(nm)); }
                removed = 1;
            }
        }
    }
    for (uint32_t k = 0; k < g; k++) CHECK(count[k] == 1);         /* every chain name once, the removed one before it went */
    CHECK(seen_c == (int)g);
    /* after the walk: lookups still find every name that stays, fsck agrees, a removed name can come back */
    for (uint32_t k = 1; k < g; k++) { snprintf(nm, sizeof nm, "c%07u", cgroup[k]); CHECK(zenixfs_lookup(fs, ZENIXFS_ROOT_INO, nm, strlen(nm), &f) == 0); }
    CHECK(zenixfs_lookup(fs, ZENIXFS_ROOT_INO, gone, strlen(gone), &f) == ZENIXFS_ENOENT);
    CHECK(zenixfs_fsck(fs, logmsg, NULL) == 0);
    CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, gone, strlen(gone), 0644, 0, 0, &f) == 0);
    CHECK(zenixfs_lookup(fs, ZENIXFS_ROOT_INO, gone, strlen(gone), &di) == 0 && di == f);
    CHECK(zenixfs_fsck(fs, logmsg, NULL) == 0);
    zenixfs_unmount(fs); zmem_free(m);
    return 0;
}

/* C9: a crafted image with GOOD checksums but impossible structure (item sizes, offsets, counts, levels, children):
 * every call returns an error, nothing reads or writes outside a buffer (run under AddressSanitizer: make asan) */
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void reseal(uint8_t *b, uint32_t n)        /* the library's checksum (zenixfs.c csum_of) */
{
    uint32_t s = 0x5A4E4653u;
    for (uint32_t i = 4; i < n; i += 4) { uint32_t w = be32(b + i); s = ((s << 1) | (s >> 31)) + w; }
    put32(b, s);
}
/* audit 2026-11-14 F1: an extent item with good checksums but a run outside the volume, over the system area, empty,
 * huge or wrapping: the read answers ZENIXFS_ECORRUPT (never another block's data), and freeing the file neither
 * frees blocks outside the volume nor loops for billions of blocks */
static int nsaid;
static void count_said(void *ctx, const char *m) { (void)ctx; (void)m; nsaid++; }
static int test_crafted_extent(void)
{
    const uint32_t B = 1024, NB = 2048;
    struct zmem *m = zmem_new(10, NB, 0);
    struct zenixfs *fs; uint32_t f, ino;
    static char data[3 * 1024];
    memset(data, 'x', sizeof data);
    CHECK(zenixfs_mkfs(&m->dev, NULL, 0, 5) == 0);
    CHECK(zenixfs_mount(&fs, &m->dev, 64) == 0);
    CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "f", 1, 0644, 0, 0, &f) == 0);
    CHECK(zenixfs_write(fs, f, 0, data, sizeof data) == (int)sizeof data);
    CHECK(zenixfs_unmount(fs) == 0);
    static const uint32_t bad[][2] = { { NB + 7, 1 }, { 100, 0x100000 }, { 100, 0xFFFFFFF0u }, { 3, 2 }, { 100, 0 },
                                       { 0xFFFFFFF0u, 0x20 } };
    int cases = 0, good = 0;
    for (unsigned v = 0; v < sizeof bad / sizeof bad[0]; v++) {
        struct zmem *c = zmem_clone(m);
        int patched = 0;
        for (uint32_t blk = 0; blk < NB; blk++) {   /* every leaf holding the file's extent (old copies too) */
            uint8_t *b = c->img + (size_t)blk * B;
            if (!(b[4] == 0x5A && b[5] == 0x42 && b[6] == 4 && be32(b + 8) == blk)) continue;
            uint32_t n = (uint32_t)b[24] << 8 | b[25];
            for (uint32_t i = 0; i < n && 32 + 16 * i + 16 <= B; i++) {
                uint8_t *ih = b + 32 + 16 * i;
                uint32_t off = (uint32_t)ih[12] << 8 | ih[13];
                if (be32(ih) != f || ih[4] != 3 || off + 8 > B) continue;
                put32(b + off, bad[v][0]); put32(b + off + 4, bad[v][1]);
                reseal(b, B);
                patched++;
            }
        }
        if (!patched) { zmem_free(c); continue; }
        cases++;
        struct zenixfs *x; char buf[64];
        if (zenixfs_mount(&x, &c->dev, 64) != 0) { good++; zmem_free(c); continue; }
        int r = zenixfs_read(x, f, 0, buf, sizeof buf), ok = r == ZENIXFS_ECORRUPT;
        /* audit 2026-12-24 round 2: the check says it in a few lines (it said one for each block of the run: 4 billion) */
        nsaid = 0;
        int fp = zenixfs_fsck(x, count_said, NULL);
        if (fp < 1 || fp > 20 || nsaid > 20) { printf("  extent %u+%u: fsck said %d problems in %d lines\n", bad[v][0], bad[v][1], fp, nsaid); ok = 0; }
        if (ok) {                                   /* the old code looped for 4 billion blocks here: only when refused */
            zenixfs_unlink(x, ZENIXFS_ROOT_INO, "f", 1);
            ok = zenixfs_lookup(x, ZENIXFS_ROOT_INO, "new", 3, &ino) == ZENIXFS_ENOENT &&
                 zenixfs_create(x, ZENIXFS_ROOT_INO, "new", 3, 0644, 0, 0, &ino) >= 0;
        }
        zenixfs_unmount(x);
        if (ok) good++;
        else printf("  extent %u+%u: read answered %d\n", bad[v][0], bad[v][1], r);
        zmem_free(c);
    }
    printf("  %d crafted extents (good checksums), %d answered ZENIXFS_ECORRUPT and freed nothing outside\n", cases, good);
    CHECK(cases == 6);
    CHECK(good == cases);
    zmem_free(m);
    return 0;
}

static int test_crafted(void)
{
    const uint32_t B = 1024, NB = 2048;
    struct zmem *m = zmem_new(10, NB, 0);
    struct zenixfs *fs; uint32_t f, d;
    char nm[32];
    CHECK(zenixfs_mkfs(&m->dev, NULL, 0, 5) == 0);
    CHECK(zenixfs_mount(&fs, &m->dev, 64) == 0);
    CHECK(zenixfs_mkdir(fs, ZENIXFS_ROOT_INO, "d", 1, 0755, 0, 0, &d) == 0);
    for (int i = 0; i < 120; i++) {               /* enough items for a tree of more than one level */
        snprintf(nm, sizeof nm, "file-%03d", i);
        CHECK(zenixfs_create(fs, i % 2 ? d : ZENIXFS_ROOT_INO, nm, strlen(nm), 0644, 0, 0, &f) == 0);
        CHECK(zenixfs_write(fs, f, 0, nm, strlen(nm)) > 0);
    }
    CHECK(zenixfs_unmount(fs) == 0);
    int variants = 0, refused = 0;
    for (uint32_t blk = 0; blk < NB; blk++) {
        const uint8_t *b0 = m->img + (size_t)blk * B;
        if (!(b0[4] == 0x5A && b0[5] == 0x42 && (b0[6] == 4 || b0[6] == 5) && be32(b0 + 8) == blk)) continue;
        { /* only blocks of the current tree count (copy-on-write leaves old copies that nothing reads) */
            struct zmem *c = zmem_clone(m);
            memset(c->img + (size_t)blk * B + 12, 0xA5, 64);
            struct zenixfs *x; int seen = 0;
            if (zenixfs_mount(&x, &c->dev, 64) != 0) seen = 1;
            else { seen = zenixfs_fsck(x, quiet, NULL) > 0; zenixfs_unmount(x); }
            zmem_free(c);
            if (!seen) continue;
        }
        for (int how = 0; how < 6; how++) {
            struct zmem *c = zmem_clone(m);
            uint8_t *b = c->img + (size_t)blk * B;
            uint32_t n = (uint32_t)b[24] << 8 | b[25];
            if (b[6] == 4) {                      /* leaf */
                if (how == 0 && n) put16(b + 32 + 14, 0xFFFF);              /* an item of 64 KB */
                else if (how == 1 && n) put16(b + 32 + 12, 0xFFF0);         /* an item far outside the block */
                else if (how == 2) put16(b + 24, 0xFFFF);                   /* 65535 items */
                else if (how == 3) b[7] = 3;                                /* a leaf that says it is a node level */
                else if (how == 4) put16(b + 26, 8);                        /* data area over the item headers */
                else { zmem_free(c); continue; }
            } else {                              /* node */
                if (how == 0 && n) put32(b + 32 + 12, NB + 7);             /* a child outside the volume */
                else if (how == 1) put16(b + 24, 0xFFFF);
                else if (how == 2) b[7] = 0;                                /* a node at leaf level */
                else if (how == 3) put16(b + 24, 0);                        /* a node without children */
                else if (how == 4 && n) put32(b + 32 + 12, 3);             /* a child in the system area */
                else if (how == 5) b[7] = 30;                               /* far too deep */
                else { zmem_free(c); continue; }
            }
            reseal(b, B);
            variants++;
            struct zenixfs *x;
            int bad = 0;
            if (zenixfs_mount(&x, &c->dev, 64) != 0) { refused++; zmem_free(c); continue; }
            uint64_t cookie = 0; char dn[300]; uint32_t di, ino; uint8_t dt; char buf[64];
            int r;
            while ((r = zenixfs_readdir(x, ZENIXFS_ROOT_INO, &cookie, dn, &di, &dt)) > 0) ;
            if (r < 0) bad = 1;
            for (int i = 0; i < 120; i++) {
                snprintf(nm, sizeof nm, "file-%03d", i);
                r = zenixfs_lookup(x, i % 2 ? d : ZENIXFS_ROOT_INO, nm, strlen(nm), &ino);
                if (r < 0 && r != ZENIXFS_ENOENT) bad = 1;
                if (r == 0 && zenixfs_read(x, ino, 0, buf, sizeof buf) < 0) bad = 1;
            }
            if (zenixfs_create(x, ZENIXFS_ROOT_INO, "new", 3, 0644, 0, 0, &ino) < 0) bad = 1;
            if (zenixfs_fsck(x, quiet, NULL) > 0) bad = 1;
            zenixfs_unmount(x);
            refused += bad;
            zmem_free(c);
        }
    }
    printf("  %d crafted blocks (good checksums), %d refused at mount or answered with errors\n", variants, refused);
    CHECK(variants >= 8);
    CHECK(refused == variants);                   /* every one is noticed: nothing reads damage as data */
    zmem_free(m);
    return 0;
}

/* C9: a read-only mount (fsck.zenixfs) writes nothing, not even the orphan cleanup of a normal mount */
static int test_readonly(void)
{
    struct zmem *m = zmem_new(10, 2048, 0);
    struct zenixfs *fs; uint32_t f;
    CHECK(zenixfs_mkfs(&m->dev, NULL, 0, 5) == 0);
    CHECK(zenixfs_mount(&fs, &m->dev, 64) == 0);
    CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "open", 4, 0644, 0, 0, &f) == 0);
    CHECK(zenixfs_write(fs, f, 0, "data", 4) == 4);
    CHECK(zenixfs_orphan_add(fs, f) == 0);                  /* unlinked while open, then the power went */
    CHECK(zenixfs_unlink(fs, ZENIXFS_ROOT_INO, "open", 4) == 0);
    CHECK(zenixfs_sync(fs) == 0);
    struct zmem *before = zmem_clone(m);
    zenixfs_unmount(fs);                                    /* (a crash would leave the same image: it was committed) */
    m->writes = 0;
    struct zenixfs_mount_opts mo = { 64, 0, ZENIXFS_MNT_READONLY, 0 };
    CHECK(zenixfs_mount_opts(&fs, &m->dev, &mo) == 0);
    CHECK(zenixfs_fsck(fs, logmsg, NULL) == 0);
    CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "x", 1, 0644, 0, 0, &f) == ZENIXFS_EROFS);
    CHECK(zenixfs_unmount(fs) == 0);
    CHECK(m->writes == 0 && !memcmp(m->img, before->img, 2048u * 1024));
    CHECK(zenixfs_mount(&fs, &m->dev, 64) == 0);            /* a normal mount frees the orphan */
    CHECK(zenixfs_getattr(fs, f, &(struct zenixfs_inode){0}) != 0);
    CHECK(zenixfs_fsck(fs, logmsg, NULL) == 0);
    zenixfs_unmount(fs); zmem_free(m); zmem_free(before);
    return 0;
}

/* ---------- 13. rename over a big fragmented file: destroying the old target commits on its way (f_map_clear_from), so
 * every prefix of the writes must still be "before" or "after" the rename, never "target gone, source still there" ---------- */
static int test_renamecut(void)
{
    struct zmem *rec = zmem_new(10, 6000, 1);
    struct zenixfs *fs; uint32_t a, b, s;
    CHECK(zenixfs_mkfs(&rec->dev, NULL, 0, 5) == 0);
    CHECK(zenixfs_mount(&fs, &rec->dev, 64) == 0);
    CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "target", 6, 0644, 0, 0, &a) == 0);
    CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "gaps", 4, 0644, 0, 0, &b) == 0);
    uint8_t blk[1024];
    for (int i = 0; i < 1300; i++) {                     /* interleaved: every block of "target" is its own extent */
        memset(blk, (uint8_t)i, sizeof blk);
        CHECK(zenixfs_write(fs, a, (uint64_t)i * 1024, blk, 1024) == 1024);
        CHECK(zenixfs_write(fs, b, (uint64_t)i * 1024, blk, 1024) == 1024);
    }
    CHECK(zenixfs_unlink(fs, ZENIXFS_ROOT_INO, "gaps", 4) == 0);
    CHECK(zenixfs_create(fs, ZENIXFS_ROOT_INO, "new", 3, 0644, 0, 0, &s) == 0);
    CHECK(zenixfs_write(fs, s, 0, "fresh", 5) == 5);
    CHECK(zenixfs_sync(fs) == 0);
    char *before = fs_sig(fs);
    struct zmem *work = zmem_clone(rec);
    for (size_t i = 0; i < rec->nlog; i++) free(rec->log[i].data);
    rec->nlog = 0;
    struct zenixfs_stats st0, st1; zenixfs_get_stats(fs, &st0);
    CHECK(zenixfs_rename(fs, ZENIXFS_ROOT_INO, "new", 3, ZENIXFS_ROOT_INO, "target", 6) == 0);
    CHECK(zenixfs_sync(fs) == 0);
    zenixfs_get_stats(fs, &st1);
    char *after = fs_sig(fs);
    CHECK(before && after && strcmp(before, after));
    zenixfs_unmount(fs);
    printf("  rename over a %d-extent file: %u commits, %zu writes to replay\n", 1300, st1.commits - st0.commits, rec->nlog);
    CHECK(st1.commits - st0.commits >= 2);               /* the test means something only if the destroy commits mid-way */
    int tested = 0;
    for (size_t k = 0; k <= rec->nlog; k++) {
        {
            struct zmem *img = zmem_clone(work);
            struct zenixfs *f2; CHECK(zenixfs_mount(&f2, &img->dev, 64) == 0);
            char *sg = fs_sig(f2);
            int bad = zenixfs_fsck(f2, quiet, NULL) != 0;
            if (!sg || bad || (strcmp(sg, before) && strcmp(sg, after))) {
                printf("  prefix %zu/%zu: %s\n", k, rec->nlog, bad ? "fsck finds damage" : "neither before nor after the rename");
                if (sg) printf("%s", sg);
                failures++; return 1;
            }
            free(sg); zenixfs_unmount(f2); zmem_free(img); tested++;
        }
        if (k < rec->nlog) zmem_apply(work, &rec->log[k]);
    }
    printf("  rename power cut: %d cut points, each before or after the rename\n", tested);
    free(before); free(after); zmem_free(work); zmem_free(rec);
    return 0;
}

/* audit 2026-12-24 round 2 (what the audit had not read: fsck, repair, the mount's numbers), each with good checksums:
 * a tree whose nodes all name one child (walked children^height times: for ever), a superblock with more map pages than
 * a commit record has bits for (the mount read past the record), a commit record whose next inode number is taken (the
 * next file was created over another's inode) */
static struct zmem *craft_base(uint32_t *f_out, uint32_t *commit_blk)
{
    const uint32_t B = 1024, NB = 2048;
    struct zmem *m = zmem_new(10, NB, 0);
    struct zenixfs *fs; uint32_t f;
    if (zenixfs_mkfs(&m->dev, NULL, 0, 5) || zenixfs_mount(&fs, &m->dev, 64)) return NULL;
    zenixfs_create(fs, ZENIXFS_ROOT_INO, "f", 1, 0644, 0, 0, &f);
    zenixfs_write(fs, f, 0, "kept-bytes", 10);
    zenixfs_unmount(fs);
    uint32_t best = 0; uint64_t bg = 0;                  /* the newest commit record */
    for (uint32_t s = 1; s <= 8; s++) {
        const uint8_t *r = m->img + (size_t)s * B;
        uint64_t g = (uint64_t)be32(r + 16) << 32 | be32(r + 20);
        if (r[4] == 0x5A && r[5] == 0x42 && r[6] == 2 && g > bg) { bg = g; best = s; }
    }
    *f_out = f; *commit_blk = best;
    return m;
}
static int test_round2(void)
{
    const uint32_t B = 1024, NB = 2048;
    uint32_t f, cs, ino;
    struct zenixfs *x;
    /* 1. the tree of one child: 5 levels of 60 entries over the real root leaf */
    struct zmem *m = craft_base(&f, &cs);
    CHECK(m != NULL && cs);
    uint8_t *rec = m->img + (size_t)cs * B;
    uint32_t leaf = be32(rec + 32), child = leaf;
    CHECK(be32(rec + 36) == 1);
    for (uint32_t lv = 1; lv <= 5; lv++) {
        uint32_t blk = NB - 10 + lv;
        uint8_t *b = m->img + (size_t)blk * B;
        memset(b, 0, B);
        put16(b + 4, 0x5A42); b[6] = 5; b[7] = (uint8_t)lv; put32(b + 8, blk);
        memcpy(b + 16, rec + 16, 8);                     /* the commit's generation */
        put16(b + 24, 60);
        for (uint32_t i = 0; i < 60; i++) { put32(b + 32 + 16 * i, i); put32(b + 32 + 16 * i + 12, child); }
        reseal(b, B);
        child = blk;
    }
    put32(rec + 32, child); put32(rec + 36, 6); reseal(rec, B);
    if (zenixfs_mount(&x, &m->dev, 64) == 0) {
        nsaid = 0;
        int p = zenixfs_fsck(x, count_said, NULL);
        printf("  a tree of 60^5 paths to one leaf: fsck said %d problems in %d lines\n", p, nsaid);
        CHECK(p > 0 && nsaid < 1000);
        zenixfs_unmount(x);
    }
    struct zenixfs_repair_report rr;
    int rp = zenixfs_repair(&m->dev, 64, ZENIXFS_REPAIR_AUTO, quiet, NULL, &rr);         /* and a repair ends: it refuses, or */
    if (rp == 0) {                                                                       /* goes back to the commit before */
        CHECK(rr.back == 1 && zenixfs_mount(&x, &m->dev, 64) == 0);
        CHECK(zenixfs_fsck(x, quiet, NULL) == 0);
        zenixfs_unmount(x);
    }
    zmem_free(m);
    /* 3. the next inode number is one that is taken */
    m = craft_base(&f, &cs);
    CHECK(m != NULL && cs);
    rec = m->img + (size_t)cs * B;
    put32(rec + 44, f); reseal(rec, B);
    CHECK(zenixfs_mount(&x, &m->dev, 64) == 0);
    char buf[16];
    int r = zenixfs_create(x, ZENIXFS_ROOT_INO, "new", 3, 0644, 0, 0, &ino);
    CHECK(r == ZENIXFS_ECORRUPT);
    CHECK(zenixfs_lookup(x, ZENIXFS_ROOT_INO, "f", 1, &ino) == 0 && ino == f);
    CHECK(zenixfs_read(x, f, 0, buf, 10) == 10 && !memcmp(buf, "kept-bytes", 10));
    zenixfs_unmount(x);
    zmem_free(m);
    return 0;
}
/* 2. a device that answers as a 62,000,000-block volume of 1 KB blocks would (7,813 map pages; a commit record has bits
 * for 7,712): the superblock, the newest commit record and the root leaf of a small volume, renumbered */
struct bigdev { struct zenixfs_dev dev; struct zmem *m; uint32_t cs, nb, dstart, small_root; };
static int big_read(void *ctx, uint32_t blk, void *out)
{
    struct bigdev *d = ctx;
    const uint32_t B = 1024;
    uint8_t *b = out;
    memset(b, 0, B);
    if (blk == 0) { memcpy(b, d->m->img, B); put32(b + 44, d->dev.nblocks); put32(b + 48, d->nb); reseal(b, B); }
    else if (blk == d->cs) { memcpy(b, d->m->img + (size_t)blk * B, B); put32(b + 32, d->dstart); put32(b + 56, d->nb); reseal(b, B); }
    else if (blk == d->dstart) { memcpy(b, d->m->img + (size_t)d->small_root * B, B); put32(b + 8, blk); reseal(b, B); }
    return 0;
}
static int big_write(void *ctx, uint32_t blk, const void *in) { (void)ctx; (void)blk; (void)in; return -1; }
static int big_flush(void *ctx) { (void)ctx; return 0; }
static int test_round2_geometry(void)
{
    struct bigdev d; uint32_t f;
    memset(&d, 0, sizeof d);
    d.m = craft_base(&f, &d.cs);
    CHECK(d.m != NULL && d.cs);
    d.small_root = be32(d.m->img + (size_t)d.cs * 1024 + 32);
    d.dev = d.m->dev;
    d.dev.ctx = &d; d.dev.read = big_read; d.dev.write = big_write; d.dev.flush = big_flush;
    d.dev.nblocks = 62000000u;
    d.nb = (d.dev.nblocks + 7936 - 1) / 7936;
    d.dstart = 9 + 2 * d.nb;
    struct zenixfs *x = NULL;
    int e = zenixfs_mount(&x, &d.dev, 32);
    printf("  a superblock with %u map pages (a commit record names %u): mount answered %d\n", d.nb, 8 * (1024 - 60), e);
    CHECK(e == ZENIXFS_ECORRUPT);
    if (!e) { struct zenixfs_stats st; zenixfs_get_stats(x, &st); }
    CHECK(zenixfs_rewrite_super(&d.dev, "x", 0, 0, 5) == ZENIXFS_EINVAL);
    zmem_free(d.m);
    return 0;
}

int main(int argc, char **argv)
{
    uint64_t seed = argc > 1 ? strtoull(argv[1], NULL, 10) : 1;
    const char *only = argc > 2 ? argv[2] : NULL;
    rs ^= seed * 0x9E3779B97F4A7C15ull; for (int i = 0; i < 10; i++) rnd();
    struct { const char *name; int (*fn)(void); } tests[] = {
        { "basic", test_basic }, { "random", test_random }, { "powercut", test_powercut }, { "runcut", test_runcut }, { "runs", test_runs }, { "gather", test_gather }, { "runs-full", test_runs_full }, { "readfail", test_readfail },
        { "bitflip", test_bitflip }, { "full", test_full }, { "orphan", test_orphan }, { "collide", test_collide }, { "readdir-delete", test_readdir_delete },
        { "crafted", test_crafted }, { "crafted-extent", test_crafted_extent }, { "readonly", test_readonly }, { "bigvol", test_bigvol }, { "bigpower", test_bigpower },
        { "renamecut", test_renamecut }, { "round2", test_round2 }, { "round2-geometry", test_round2_geometry },
    };
    int ran = 0;
    for (unsigned i = 0; i < sizeof tests / sizeof *tests; i++) {
        if (only && strcmp(only, tests[i].name)) continue;
        if (!only && !strcmp(tests[i].name, "bigpower")) continue;     /* slow: run it by name */
        printf("%s (seed %llu)\n", tests[i].name, (unsigned long long)seed);
        int before = failures;
        tests[i].fn();
        printf("%s: %s\n", tests[i].name, failures == before ? "ok" : "FAILED");
        ran++;
    }
    printf("%d tests, %d failures\n", ran, failures);
    return failures != 0;
}
