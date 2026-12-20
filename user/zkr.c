/* SPDX-License-Identifier: GPL-2.0-only */
/* The keyring's client (DESIGN D75, docs/d75-keyring.md; user/zkr.h). The store's file is read and written here, as
 * the user: a read uses only a regular file owned by the user (lstat, then the opened file's device and inode must be
 * the same); a change holds the lock store.lock (O_EXCL; a lock older than 60 s is a dead writer's) from its read to
 * its rename, and writes through store.new.PID, its own. The PC test (tools/host/keyring-test.sh) builds the file
 * part with ZENIX_HOST over POSIX. */
#ifdef ZENIX_HOST
#include "../tools/host/zkr-host.h"
#define ZKR_FILE                        /* (the file part is the PC test's) */
#else
#include "libz.h"
#define ZKR_FILE static
#endif
#include "zkr.h"

#define HDR 104                         /* krstore.h's KR_HDR */
#define FILEMAX (132 + 32768 + 16)      /* KR_FILEMAX (version 2's, D110; a version 1 file is smaller) */
#define LOCK_STALE 60                   /* seconds: an older lock is a writer that died */
#define LOCK_WAIT 100                   /* tries, a tenth of a second apart */
#define OLD_MAX 99                      /* store.old.1 .. store.old.99 */

static void wipe(void *p, u32 n)
{
    volatile unsigned char *v = p;
    while (n--) *v++ = 0;
}
static void wfree(void *p, u32 n)
{
    if (p) { wipe(p, n); free(p); }
}

/* ---- the file ---- */
static int store_path(const char *home, char *out, int n, const char *leaf)
{
    if (!home) home = getenv("HOME");
    if (!home || home[0] != '/') return -ENOENT;
    int k = snprintf(out, (u32)n, "%s%s.local/share/keyring%s%s", home, home[1] ? "/" : "", leaf ? "/" : "", leaf ? leaf : "");
    return k > 0 && k < n ? 0 : -ENAMETOOLONG;
}
/* the store's bytes (malloc'd, FILEMAX) and their count; 0 bytes: no file (lstat said ENOENT, nothing else). Only a
 * regular file owned by uid: else -EPERM; any other failure, or fewer bytes than its size: that error, or -EIO */
ZKR_FILE unsigned char *zkr_store_read(const char *home, int uid, u32 *len, int *err)
{
    char path[ZPATH_MAX];
    *len = 0;
    if ((*err = store_path(home, path, sizeof path, "store"))) return 0;
    struct ustat2 ls, fs;
    int r = sys_lstat2(path, &ls);
    if (r == -ENOENT) {
        unsigned char *b = malloc(FILEMAX);
        if (!b) *err = -ENOMEM;
        return b;                       /* none yet */
    }
    if (r < 0) { *err = r; return 0; }
    if ((ls.mode & 0170000) != 0100000 || (int)ls.uid != uid) { *err = -EPERM; return 0; }
    if (ls.size > FILEMAX) { *err = -EFBIG; return 0; }
    int fd = sys_open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0) { *err = fd; return 0; }
    if ((r = sys_fstat2(fd, &fs)) < 0 || fs.dev != ls.dev || fs.ino != ls.ino || (fs.mode & 0170000) != 0100000 ||
        (int)fs.uid != uid || fs.size != ls.size) {
        sys_close(fd);
        *err = r < 0 ? r : -EPERM;      /* replaced between the two looks: not used */
        return 0;
    }
    unsigned char *b = malloc(FILEMAX);
    if (!b) { sys_close(fd); *err = -ENOMEM; return 0; }
    u32 n = 0;
    while (n < fs.size) {
        r = sys_read(fd, b + n, fs.size - n);
        if (r <= 0) break;
        n += (u32)r;
    }
    sys_close(fd);
    if (r < 0 || n != fs.size) { free(b); *err = r < 0 ? r : -EIO; return 0; }
    *len = n;
    return b;
}
/* the folders made (the last one 0700) */
static int store_dir(void)
{
    char t[ZPATH_MAX];
    const char *home = getenv("HOME");
    int e = store_path(home, t, sizeof t, 0);
    if (e) return e;
    snprintf(t, sizeof t, "%s/.local", home[1] ? home : "");
    sys_mkdir(t);
    snprintf(t, sizeof t, "%s/.local/share", home[1] ? home : "");
    sys_mkdir(t);
    store_path(home, t, sizeof t, 0);
    sys_mkdir(t);
    sys_chmod(t, 0700);
    return 0;
}
/* the change lock: taken (0), or -EBUSY after LOCK_WAIT tries, or the error */
ZKR_FILE int zkr_lock_take(void)
{
    char p[ZPATH_MAX];
    int e = store_dir();
    if (e || (e = store_path(0, p, sizeof p, "store.lock"))) return e;
    for (int i = 0; i < LOCK_WAIT; i++) {
        int fd = sys_open(p, O_WRONLY | O_CREAT | O_EXCL);
        if (fd >= 0) { sys_close(fd); return 0; }
        if (fd != -EEXIST) return fd;
        struct ustat2 st;
        if (sys_lstat2(p, &st) == 0 && st.mtime + LOCK_STALE < sys_time()) {
            sys_unlink(p);              /* a writer that died with it */
            continue;
        }
        sys_sleep(10);
    }
    return -EBUSY;
}
ZKR_FILE void zkr_lock_drop(void)
{
    char p[ZPATH_MAX];
    if (!store_path(0, p, sizeof p, "store.lock")) sys_unlink(p);
}
/* the new store written whole as store.new.PID (this process's own), then renamed over the store */
ZKR_FILE int zkr_store_write(const unsigned char *b, u32 n)
{
    char t[ZPATH_MAX], s[ZPATH_MAX], leaf[24];
    int e;
    snprintf(leaf, sizeof leaf, "store.new.%d", sys_getpid());
    if ((e = store_dir()) || (e = store_path(0, t, sizeof t, leaf)) || (e = store_path(0, s, sizeof s, "store")))
        return e;
    int fd = sys_open(t, O_WRONLY | O_CREAT | O_EXCL);
    if (fd == -EEXIST) {                /* ours (pids are never reused): an earlier write of this process */
        sys_unlink(t);
        fd = sys_open(t, O_WRONLY | O_CREAT | O_EXCL);
    }
    if (fd < 0) return fd;
    sys_chmod(t, 0600);
    int w = sys_write(fd, b, n);
    int c = sys_close(fd);
    if (w != (int)n || c < 0) { sys_unlink(t); return w < 0 ? w : c < 0 ? c : -ENOSPC; }
    e = sys_rename(t, s);
    if (e < 0) sys_unlink(t);
    return e;
}
/* (D110) the version 1 store kept as store.v1 when it is first written as version 2 (for a system rolled back to a
 * keyring that reads version 1 only); never over one -> 0, or the error (the change goes on without it) */
ZKR_FILE int zkr_keep_v1(const unsigned char *b, u32 n)
{
    char p[ZPATH_MAX];
    int e = store_path(0, p, sizeof p, "store.v1");
    if (e) return e;
    int fd = sys_open(p, O_WRONLY | O_CREAT | O_EXCL);
    if (fd == -EEXIST) return 0;
    if (fd < 0) return fd;
    sys_chmod(p, 0600);
    int w = sys_write(fd, b, n), c = sys_close(fd);
    if (w != (int)n || c < 0) { sys_unlink(p); return w < 0 ? w : c < 0 ? c : -ENOSPC; }
    return 0;
}
/* the store renamed to the first free store.old.N (never over one): 0 and its name in old, or the error */
ZKR_FILE int zkr_keep_old(char *old, int room)
{
    char s[ZPATH_MAX], leaf[16];
    int e = store_path(0, s, sizeof s, "store");
    if (e) return e;
    for (int i = 1; i <= OLD_MAX; i++) {
        struct ustat2 st;
        snprintf(leaf, sizeof leaf, "store.old.%d", i);
        if ((e = store_path(0, old, room, leaf))) return e;
        int r = sys_lstat2(old, &st);
        if (r == -ENOENT) return sys_rename(s, old);
        if (r < 0) return r;
    }
    return -EEXIST;                     /* 99 kept already: said, nothing renamed */
}
int zkr_exists(void)
{
    char p[ZPATH_MAX];
    struct ustat st;
    return !store_path(0, p, sizeof p, "store") && sys_lstat(p, &st) == 0;
}

/* ---- the requests ---- */
static int port = -1;
/* a request: a[0..3]; the input (in, inlen) and output (out, outlen) buffers declared when given */
static int callx(u32 type, u32 a0, u32 a1, u32 a2, u32 a3, const void *in, u32 inlen, void *out, u32 outlen)
{
    if (port < 0 && (port = sys_port_find(KR_PORT)) < 0) {
        port = -1;
        return -ENOENT;
    }
    struct umsg m;
    struct ucalldecl d;
    memset(&d, 0, sizeof d);
    if (in && inlen) { d.b[d.n].addr = (u32)in; d.b[d.n].len = inlen; d.b[d.n++].flags = CALLB_RD; }
    if (out && outlen) { d.b[d.n].addr = (u32)out; d.b[d.n].len = outlen; d.b[d.n++].flags = CALLB_WR; }
    for (int k = 0; k < 2; k++) {
        memset(&m, 0, sizeof m);
        m.type = type;
        m.a[0] = a0; m.a[1] = a1; m.a[2] = a2; m.a[3] = a3;
        int r = sys_callv(port, &m, &d);
        if (r == -ECONNRESET && !k) {   /* the service ended between two calls (it ends when idle): once more */
            if ((port = sys_port_find(KR_PORT)) < 0) { port = -1; return -ENOENT; }
            continue;
        }
        return r < 0 ? r : m.result;
    }
    return -ECONNRESET;
}
static int call(u32 type, const void *in, u32 inlen, void *out, u32 outlen)
{
    return callx(type, (u32)in, inlen, (u32)out, outlen, in, inlen, out, outlen);
}
static void put32(unsigned char *p, u32 v) { p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v; }
static u32 addstr(unsigned char *p, const char *s) { u32 n = (u32)strlen(s) + 1; memcpy(p, s, n); return n; }
static u32 addpw(unsigned char *p, const char *s) { u32 n = (u32)strlen(s); p[0] = (unsigned char)n; memcpy(p + 1, s, n); return n + 1; }
static int me(void) { return sys_geteuid(); }

int zkr_unlock(const char *home, int uid, const char *pw, int pid)
{
    u32 n, pl = (u32)strlen(pw), room = 1 + pl + 4 + HDR;
    int e;
    if (pl > 255) return -EINVAL;
    unsigned char *f = zkr_store_read(home, uid, &n, &e);
    if (!f) return e;
    unsigned char *in = malloc(room);
    if (!in) { free(f); return -ENOMEM; }
    if (n > HDR) n = HDR;               /* the header is all an unlock needs */
    u32 k = addpw(in, pw);
    put32(in + k, n);
    memcpy(in + k + 4, f, n);
    int r = callx(KR_UNLOCK, (u32)in, k + 4 + n, (u32)uid, (u32)pid, in, k + 4 + n, 0, 0);
    wfree(in, room);
    free(f);
    return r;
}
int zkr_lock(int uid, int pid) { return callx(KR_LOCK, (u32)uid, (u32)pid, 0, 0, 0, 0, 0, 0); }
int zkr_state(int uid) { return callx(KR_STATE, (u32)(uid < 0 ? me() : uid), 0, 0, 0, 0, 0, 0, 0); }

/* in = room for `pre` bytes, the file (u32 length, bytes) and `extra` bytes after it; *k the bytes so far */
static unsigned char *with_file(u32 pre, u32 extra, u32 *k, u32 *room, int *err)
{
    u32 n;
    unsigned char *f = zkr_store_read(0, me(), &n, err);
    if (!f) return 0;
    *room = pre + 4 + n + extra;
    unsigned char *in = malloc(*room);
    if (!in) { free(f); *err = -ENOMEM; return 0; }
    put32(in + pre, n);
    memcpy(in + pre + 4, f, n);
    free(f);
    *k = pre + 4 + n;
    return in;
}
static u32 names(unsigned char *p, const char *svc, const char *user, const char *host)
{
    u32 k = addstr(p, svc);
    k += addstr(p + k, user);
    return k + addstr(p + k, host);
}
static int names_fit(const char *svc, const char *user, const char *host)
{
    return strlen(svc) <= 31 && strlen(user) <= 63 && strlen(host) <= 63;
}
int zkr_get(const char *svc, const char *user, const char *host, char *pw, int room)
{
    u32 k, rm;
    int e;
    if (!names_fit(svc, user, host)) return -EINVAL;
    unsigned char *in = with_file(0, 31 + 63 + 63 + 3, &k, &rm, &e);
    if (!in) return e;
    if (k == 4) { wfree(in, rm); return zkr_state(-1) == KRS_OPEN ? -ENOENT : -EACCES; }
    k += names(in + k, svc, user, host);
    int r = call(KR_GET, in, k, pw, (u32)room);
    wfree(in, rm);
    if (r >= 0 && r < room) pw[r] = 0;
    else if (r >= 0) { wipe(pw, (u32)room); r = -E2BIG; }
    return r;
}
/* a change: the lock taken, the store read, the request (its input made by fill), the answer written as the new
 * store. fill puts its bytes before the file (pre) and after it (returns their count). keep: a new keyring, the old
 * store renamed to store.old.N first (back if the request fails) */
static int change(u32 type, u32 pre, u32 extra, u32 (*fill)(unsigned char *in, u32 at, const void *u), const void *u,
                  int keep)
{
    int e = zkr_lock_take();
    if (e) return e;
    u32 k, rm;
    unsigned char *in = with_file(pre, extra, &k, &rm, &e), *out = 0;
    int r = e;
    char old[ZPATH_MAX];
    old[0] = 0;
    if (!in) goto done;
    k += fill(in, k, u);
    if (!(out = malloc(FILEMAX))) { r = -ENOMEM; goto done; }
    if (keep && k > pre + 4 && (r = zkr_keep_old(old, sizeof old)) < 0) { old[0] = 0; goto done; }
    r = call(type, in, k, out, FILEMAX);
    if (r < 0 && old[0]) {              /* refused: the store back where it was */
        char s[ZPATH_MAX];
        if (!store_path(0, s, sizeof s, "store")) sys_rename(old, s);
    }
    if (r > 0) {
        const unsigned char *f = in + pre + 4;      /* the file sent: version 1 written as 2 for the first time */
        u32 fl = (u32)in[pre] << 24 | (u32)in[pre + 1] << 16 | (u32)in[pre + 2] << 8 | in[pre + 3];
        if (fl > HDR && f[4] == 1 && r > HDR && out[4] == 2 && !old[0])
            zkr_keep_v1(f, fl);
        r = zkr_store_write(out, (u32)r) < 0 ? -EIO : 0;
    }
done:
    wfree(in, rm);
    free(out);
    zkr_lock_drop();
    return r;
}
struct ent { const char *svc, *user, *host, *pw, *old, *nw; int mode; };
static u32 fill_put(unsigned char *in, u32 at, const void *u)
{
    const struct ent *x = u;
    u32 k = names(in + at, x->svc, x->user, x->host);
    return x->pw ? k + addstr(in + at + k, x->pw) : k;
}
int zkr_put(const char *svc, const char *user, const char *host, const char *pw)
{
    if (!names_fit(svc, user, host) || strlen(pw) > ZKR_PWMAX) return -EINVAL;
    struct ent x = { svc, user, host, pw, 0, 0, 0 };
    return change(KR_PUT, 0, 31 + 63 + 63 + ZKR_PWMAX + 4, fill_put, &x, 0);
}
int zkr_del(const char *svc, const char *user, const char *host)
{
    if (!names_fit(svc, user, host)) return -EINVAL;
    if (!zkr_exists()) return -ENOENT;
    struct ent x = { svc, user, host, 0, 0, 0, 0 };
    return change(KR_DEL, 0, 31 + 63 + 63 + 3, fill_put, &x, 0);
}
int zkr_list(char *out, int room)
{
    u32 k, rm;
    int e;
    if (room < 1) return -EINVAL;
    out[0] = 0;
    unsigned char *in = with_file(0, 0, &k, &rm, &e);
    if (!in) return e;
    if (k == 4) { wfree(in, rm); return zkr_state(-1) == KRS_OPEN ? 0 : -EACCES; }
    int r = call(KR_LIST, in, k, out, (u32)room - 1);
    wfree(in, rm);
    if (r >= 0) out[r] = 0;
    return r;
}
static u32 fill_pw(unsigned char *in, u32 at, const void *u)       /* the passwords before the file */
{
    const struct ent *x = u;
    (void)at;
    u32 k = 0;
    if (x->mode >= 0) in[k++] = (unsigned char)x->mode;
    k += addpw(in + k, x->old);
    if (x->nw) addpw(in + k, x->nw);
    return 0;
}
int zkr_change(const char *oldpw, const char *newpw)
{
    u32 a = (u32)strlen(oldpw), b = (u32)strlen(newpw);
    if (a > 255 || b > 255) return -EINVAL;
    struct ent x = { 0, 0, 0, 0, oldpw, newpw, -1 };
    return change(KR_CHANGE, a + b + 2, 0, fill_pw, &x, 0);    /* (no store yet: the open keyring rewrapped) */
}
int zkr_repair(int mode, const char *oldpw)
{
    u32 a = (u32)strlen(oldpw);
    if (a > 255) return -EINVAL;
    struct ent x = { 0, 0, 0, 0, oldpw, 0, mode };
    return change(KR_REPAIR, a + 2, 0, fill_pw, &x, mode == KRR_NEW);
}
const char *zkr_why(int e)
{
    switch (e) {
    case -EACCES: return "the keyring is locked";
    case -ENOENT: return "not in the keyring";
    case -ESTALE: return "the keyring file was changed meanwhile";
    case -ECONNRESET: return "the keyring service is not running";
    case -E2BIG: return "the keyring is full";
    case -EINVAL: return "too long for the keyring";
    case -EPERM: return "the keyring file is not your own plain file";
    case -EBUSY: return "another program is changing the keyring";
    case -EAGAIN: return "the system's random numbers are not ready yet (type a few lines, then again)";
    }
    return zstrerror(e) ? zstrerror(e) : "failed";
}
