/* SPDX-License-Identifier: GPL-2.0-only */
/* The keyring's client (DESIGN D75, docs/d75-keyring.md; user/zkr.h). */
#include "libz.h"
#include "zkr.h"

#define HDR 104                         /* krstore.h's KR_HDR */
#define FILEMAX (132 + 16384 + 16)      /* KR_FILEMAX */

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
static char spath[ZPATH_MAX];
static int store_path(const char *home, char *out, int n, const char *leaf)
{
    if (!home) home = getenv("HOME");
    if (!home || home[0] != '/') return -ENOENT;
    int k = snprintf(out, (u32)n, "%s%s.local/share/keyring%s%s", home, home[1] ? "/" : "", leaf ? "/" : "", leaf ? leaf : "");
    return k > 0 && k < n ? 0 : -ENAMETOOLONG;
}
/* the store's bytes (malloc'd, FILEMAX) and their count; 0 bytes: no file. Only a regular file owned by uid. */
static unsigned char *store_read(const char *home, int uid, u32 *len, int *err)
{
    *len = 0;
    *err = 0;
    unsigned char *b = malloc(FILEMAX);
    if (!b) { *err = -ENOMEM; return 0; }
    if ((*err = store_path(home, spath, sizeof spath, "store"))) { free(b); return 0; }
    struct ustat st;
    if (sys_lstat(spath, &st) < 0)
        return b;                       /* none yet */
    int fd = sys_open(spath, O_RDONLY);
    if (fd < 0) return b;
    if (sys_fstat(fd, &st) < 0 || (st.mode & 0170000) != 0100000 || (int)st.uid != uid || st.size > FILEMAX) {
        sys_close(fd);
        free(b);
        *err = -EACCES;                 /* not the user's own regular file: not used */
        return 0;
    }
    u32 n = 0;
    for (int r; n < FILEMAX && (r = sys_read(fd, b + n, FILEMAX - n)) > 0;) n += (u32)r;
    sys_close(fd);
    *len = n;
    return b;
}
static int store_write(const unsigned char *b, u32 n)
{
    char d[ZPATH_MAX], t[ZPATH_MAX];
    const char *home = getenv("HOME");
    int e;
    if ((e = store_path(home, d, sizeof d, 0)) || (e = store_path(home, t, sizeof t, "store.new")) ||
        (e = store_path(home, spath, sizeof spath, "store")))
        return e;
    snprintf(t, sizeof t, "%s/.local", home[1] ? home : "");
    sys_mkdir(t);
    snprintf(t, sizeof t, "%s/.local/share", home[1] ? home : "");
    sys_mkdir(t);
    sys_mkdir(d);
    sys_chmod(d, 0700);
    store_path(home, t, sizeof t, "store.new");
    int fd = sys_open(t, O_WRONLY | O_CREAT | O_EXCL);
    if (fd == -EEXIST) {                /* left by a write that never ended */
        sys_unlink(t);
        fd = sys_open(t, O_WRONLY | O_CREAT | O_EXCL);
    }
    if (fd < 0) return fd;
    sys_chmod(t, 0600);
    int w = sys_write(fd, b, n);
    int c = sys_close(fd);
    if (w != (int)n || c < 0) { sys_unlink(t); return w < 0 ? w : c < 0 ? c : -ENOSPC; }
    return sys_rename(t, spath);
}
int zkr_exists(void)
{
    struct ustat st;
    return !store_path(0, spath, sizeof spath, "store") && sys_lstat(spath, &st) == 0;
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
    unsigned char *f = store_read(home, uid, &n, &e);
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

/* in = the file (u32 length, bytes) and room for extra bytes after it; *k the bytes so far */
static unsigned char *with_file(u32 extra, u32 *k, u32 *room, int *err)
{
    u32 n;
    unsigned char *f = store_read(0, me(), &n, err);
    if (!f) return 0;
    *room = 4 + n + extra;
    unsigned char *in = malloc(*room);
    if (!in) { free(f); *err = -ENOMEM; return 0; }
    put32(in, n);
    memcpy(in + 4, f, n);
    free(f);
    *k = 4 + n;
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
    unsigned char *in = with_file(31 + 63 + 63 + 3, &k, &rm, &e);
    if (!in) return e;
    if (k == 4) { wfree(in, rm); return zkr_state(-1) == KRS_OPEN ? -ENOENT : -EACCES; }
    k += names(in + k, svc, user, host);
    int r = call(KR_GET, in, k, pw, (u32)room);
    wfree(in, rm);
    if (r >= 0 && r < room) pw[r] = 0;
    else if (r >= 0) { wipe(pw, (u32)room); r = -E2BIG; }
    return r;
}
/* a request that answers with the new file, which is written */
static int rewrite(u32 type, unsigned char *in, u32 k, u32 rm)
{
    unsigned char *out = malloc(FILEMAX);
    if (!out) { wfree(in, rm); return -ENOMEM; }
    int r = call(type, in, k, out, FILEMAX);
    int keep_old = type == KR_REPAIR && in[0] == KRR_NEW && k > (u32)in[1] + 6;
    wfree(in, rm);
    if (r > 0 && keep_old) {            /* a new keyring: the old store kept beside it (never silently lost) */
        char o[ZPATH_MAX];
        if (!store_path(0, o, sizeof o, "store.old") && !store_path(0, spath, sizeof spath, "store")) {
            sys_unlink(o);
            sys_rename(spath, o);
        }
    }
    if (r > 0) r = store_write(out, (u32)r) < 0 ? -EIO : 0;
    free(out);
    return r;
}
int zkr_put(const char *svc, const char *user, const char *host, const char *pw)
{
    u32 k, rm;
    int e;
    if (!names_fit(svc, user, host) || strlen(pw) > ZKR_PWMAX) return -EINVAL;
    unsigned char *in = with_file(31 + 63 + 63 + ZKR_PWMAX + 4, &k, &rm, &e);
    if (!in) return e;
    k += names(in + k, svc, user, host);
    k += addstr(in + k, pw);
    return rewrite(KR_PUT, in, k, rm);
}
int zkr_del(const char *svc, const char *user, const char *host)
{
    u32 k, rm;
    int e;
    if (!names_fit(svc, user, host)) return -EINVAL;
    unsigned char *in = with_file(31 + 63 + 63 + 3, &k, &rm, &e);
    if (!in) return e;
    if (k == 4) { wfree(in, rm); return -ENOENT; }
    k += names(in + k, svc, user, host);
    return rewrite(KR_DEL, in, k, rm);
}
int zkr_list(char *out, int room)
{
    u32 k, rm;
    int e;
    if (room < 1) return -EINVAL;
    out[0] = 0;
    unsigned char *in = with_file(0, &k, &rm, &e);
    if (!in) return e;
    if (k == 4) { wfree(in, rm); return zkr_state(-1) == KRS_OPEN ? 0 : -EACCES; }
    int r = call(KR_LIST, in, k, out, (u32)room - 1);
    wfree(in, rm);
    if (r >= 0) out[r] = 0;
    return r;
}
int zkr_change(const char *oldpw, const char *newpw)
{
    u32 k, rm, a = (u32)strlen(oldpw), b = (u32)strlen(newpw);
    int e;
    if (a > 255 || b > 255) return -EINVAL;
    unsigned char *in = with_file(a + b + 2, &k, &rm, &e);
    if (!in) return e;
    if (k == 4) { wfree(in, rm); return -ENOENT; }      /* no store: nothing to change */
    memmove(in + a + b + 2, in, k);     /* the passwords first, then the file */
    addpw(in, oldpw);
    addpw(in + a + 1, newpw);
    return rewrite(KR_CHANGE, in, k + a + b + 2, rm);
}
int zkr_repair(int mode, const char *oldpw)
{
    u32 k, rm, a = (u32)strlen(oldpw);
    int e;
    if (a > 255) return -EINVAL;
    unsigned char *in = with_file(a + 2, &k, &rm, &e);
    if (!in) return e;
    memmove(in + a + 2, in, k);
    in[0] = (unsigned char)mode;
    addpw(in + 1, oldpw);
    return rewrite(KR_REPAIR, in, k + a + 2, rm);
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
    case -EAGAIN: return "the system's random numbers are not ready yet (type a few lines, then again)";
    }
    return zstrerror(e) ? zstrerror(e) : "failed";
}
