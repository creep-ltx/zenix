/* SPDX-License-Identifier: GPL-2.0-only */
/* keyringd: the keyring's keys (DESIGN D75, docs/d75-keyring.md; docs/man/keyringd.txt). The D11 service of port
 * `keyring` (/etc/svctab), started by the first request and ending 30 s after the last keyring was locked. For each
 * user whose keyring is open it holds the 32-byte store key, nothing else; the user's store file is read and written
 * by the client (user/zkr.c) as the user, keyringd never opens a file of anyone's. Who asks is the kernel's word (the
 * message's uid). Each open keyring names up to 4 sessions (pids): when none of them runs any more, the key is wiped.
 * The protocol: user/krproto.h. Nothing secret is ever said: its lines name uids, pids, states and times. */
#include "libz.h"
#include "krproto.h"
#include "krstore.h"
#include "../crypto/zc/zc.h"
#include "../crypto/monocypher/monocypher.h"
typedef unsigned char u8;

#define NRING 8                         /* users with an open (or stale) keyring at once */
#define NSESS 4
#define IDLE_EXIT 30                    /* seconds with no keyring: the service ends (D11 starts it again) */
#define INMAX (4 + KR_FILEMAX + 2 * 256 + KR_SVCMAX + KR_USERMAX + KR_HOSTMAX + KR_PWMAX + 8)

struct ring {
    int used, uid, state;               /* KRS_OPEN or KRS_STALE */
    int fresh;                          /* open with no file written yet (hdr made at the unlock) */
    int nokey;                          /* fresh, made before the random pool was ready: kek and salt kept, the store
                                         * key and its header made at the first save */
    int pid[NSESS];
    u8 key[32], hdr[KR_HDR];            /* open: the store key and the header it is wrapped in; stale: the file's */
    u8 kek[32], salt[16];               /* stale (or nokey): the login password's key (over a new salt), never the
                                         * password */
    int hasup;                          /* (D110) up holds a version 2 header for a version 1 store, made at the */
    u8 up[KR_HDR];                      /* unlock: the next change is sealed with it (krstore.h KR_VERSION) */
};
static struct ring R[NRING];
static struct zc_rng rng;
static int verbose;

static void say(const char *fmt, ...)
{
    char b[160];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    sys_write(1, b, (u32)n);
}
/* the generator is seeded from /dev/random without waiting: on a fresh machine (no seed file yet) the pool fills only
 * with typing, and a login must never hang on it. Until then nothing that needs a key or a nonce is made (-EAGAIN) */
static int seed(void *u, unsigned char *b, size_t n)
{
    (void)u;
    int fd = sys_open("/dev/random", O_RDONLY | O_NONBLOCK);
    if (fd < 0) return fd;
    int r = sys_read(fd, b, (u32)n);
    sys_close(fd);
    return r == (int)n ? 0 : r < 0 ? r : -EIO;
}
static int ready(void)
{
    if (rng.ready) return 1;
    static int said;
    int e = zc_rng_seed(&rng, seed, 0);
    if (e && !said++) say("keyringd: the random pool is not seeded yet (%d): new keys wait for it\n", e);
    return e == 0;
}
static void rnd(void *p, u32 n) { zc_rng_bytes(&rng, p, n); }
static void salt_bytes(u8 s[16])        /* a salt need only be new: /dev/urandom when the generator is not ready */
{
    if (ready()) { rnd(s, 16); return; }
    int fd = sys_open("/dev/urandom", O_RDONLY);
    if (fd < 0 || sys_read(fd, s, 16) != 16) {          /* (never: urandom does not wait) the clock at least */
        u32 t[4] = { sys_hrtime(), sys_ticks(), sys_uptime(), (u32)sys_getpid() };
        memcpy(s, t, 16);
    }
    if (fd >= 0) sys_close(fd);
}

static struct ring *ring_of(int uid)
{
    for (int i = 0; i < NRING; i++)
        if (R[i].used && R[i].uid == uid) return &R[i];
    return 0;
}
static void ring_wipe(struct ring *r)
{
    if (verbose || r->used) say("keyringd: uid %d locked\n", r->uid);
    zc_wipe(r, sizeof *r);
}
static int alive(int pid)
{
    struct uproc p;
    for (u32 i = 1; sys_procinfo(i, &p) >= 0; i++)
        if (p.state && p.state != 5 && (int)p.pid == pid) return 1;     /* (5: P_ZOMBIE, ended) */
    return 0;
}
static void sess_add(struct ring *r, int pid)
{
    for (int i = 0; i < NSESS; i++) if (r->pid[i] == pid) return;
    for (int i = 0; i < NSESS; i++) if (!r->pid[i] || !alive(r->pid[i])) { r->pid[i] = pid; return; }
    r->pid[0] = pid;                    /* (more sessions than NSESS: the oldest's slot taken; the key lives on) */
}
static int reap(void)                   /* keyrings whose sessions all ended are locked -> keyrings left */
{
    int left = 0;
    for (int i = 0; i < NRING; i++) {
        if (!R[i].used) continue;
        int any = 0;
        for (int k = 0; k < NSESS; k++)
            if (R[i].pid[k] && !alive(R[i].pid[k])) R[i].pid[k] = 0;
            else if (R[i].pid[k]) any = 1;
        if (!any) ring_wipe(&R[i]);
        else left++;
    }
    return left;
}

/* ---- the request's bytes: a copy (the client may change its own while we read), parsed from the front ---- */
struct in { u8 *b; u32 n, at; };
static int take(struct in *q, u32 n, const u8 **p)
{
    if (n > q->n - q->at) return 0;
    *p = q->b + q->at;
    q->at += n;
    return 1;
}
static int take_pw(struct in *q, const char **pw, u32 *len)      /* u8 n, n bytes (no NUL inside) */
{
    const u8 *p, *s;
    if (!take(q, 1, &p) || !take(q, *p, &s)) return 0;
    for (u32 i = 0; i < *p; i++) if (!s[i]) return 0;
    *pw = (const char *)s;
    *len = *p;
    return 1;
}
static int take_file(struct in *q, const u8 **f, u32 *len)      /* u32 n, n bytes */
{
    const u8 *p;
    if (!take(q, 4, &p)) return 0;
    *len = (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
    return *len <= KR_FILEMAX && take(q, *len, f);
}
static int take_str(struct in *q, const char **s)
{
    const u8 *p = q->b + q->at;
    for (u32 i = 0; q->at + i < q->n; i++)
        if (!p[i]) { *s = (const char *)p; q->at += i + 1; return 1; }
    return 0;
}

/* Argon2i of pw with hdr's salt and parameters (the work area taken and wiped here) -> 0, -ENOMEM, -EINVAL */
static int kdf(u8 kek[32], const u8 *hdr, const char *pw, u32 len)
{
    if (!kr_hdr_ok(hdr, KR_HDR)) return -EINVAL;
    u32 sz = kr_kib(hdr) * 1024u;
    void *w = malloc(sz);
    if (!w) return -ENOMEM;
    u32 t0 = sys_hrtime();
    int r = kr_kdf(kek, hdr, pw, len, w, sz);
    zc_wipe(w, sz);
    free(w);
    if (verbose) say("keyringd: argon2i %u KiB x %u: %u ms\n", kr_kib(hdr), (u32)hdr[15], (sys_hrtime() - t0) / 709u);
    return r;
}
/* the login password's key over a new salt, in a header made for it (parameters of today) */
static int kdf_new(u8 kek[32], u8 salt[16], u8 *hdr, const char *pw, u32 len)
{
    salt_bytes(salt);
    memcpy(hdr, KR_MAGIC, 4);
    hdr[4] = KR_VERSION; hdr[5] = 1; hdr[6] = hdr[7] = 0;
    hdr[8] = 0; hdr[9] = 0; hdr[10] = KR_KIB >> 8; hdr[11] = KR_KIB & 255;
    hdr[12] = 0; hdr[13] = 0; hdr[14] = 0; hdr[15] = KR_PASSES;
    memcpy(hdr + 16, salt, 16);
    return kdf(kek, hdr, pw, len);
}
/* wrap key for kek (a new header of today's parameters with salt) */
static void hdr_make(u8 *hdr, const u8 kek[32], const u8 key[32], const u8 salt[16])
{
    u8 nonce[24];
    rnd(nonce, 24);
    kr_hdr_new(hdr, kek, key, salt, nonce, KR_KIB, KR_PASSES);
}
/* a file of hdr and body sealed into out (room) -> its length, or -E2BIG (also past the header's version's limits) */
static int seal(u8 *out, u32 room, const u8 *hdr, const u8 key[32], const u8 *body, u32 n)
{
    if (KR_BODYOFF + n + KR_TAG > room || !kr_fits(hdr, body, n)) return -E2BIG;
    u8 nonce[24];
    rnd(nonce, 24);
    return (int)kr_seal(out, hdr, key, nonce, body, n);
}

static u8 *body;                        /* KR_BODYMAX, taken for a request and wiped after */

/* the store's body for an open keyring: f (len) must be its file (or none) -> the body's length, or -errno */
static int open_body(struct ring *r, const u8 *f, u32 len)
{
    if (!len) return r->fresh ? 0 : -ESTALE;     /* no file yet: an empty list; a store that went: not guessed */
    if (len < KR_HDR || memcmp(f, r->hdr, KR_HDR)) return -ESTALE;
    int n = kr_open(body, r->key, f, len);
    return n < 0 ? -EIO : n;
}

static int request(struct umsg *m, struct in *q, u8 *out, u32 room)
{
    int me = m->uid;
    struct ring *r;
    const u8 *f;
    const char *pw, *pw2, *svc, *user, *host;
    u32 fl, pl, pl2;
    u8 kek[32], key[32];
    int n, res;
    switch (m->type) {
    case KR_UNLOCK: {
        int uid = (int)m->a[2], pid = (int)m->a[3];
        if (uid != me && me != 0) return -EPERM;
        if (uid < 0 || uid > 65535 || !take_pw(q, &pw, &pl) || !take_file(q, &f, &fl) || (fl && fl < KR_HDR))
            return -EINVAL;
        if (!alive(pid)) return -ESRCH;
        r = ring_of(uid);
        if (r && r->state == KRS_OPEN && (fl ? !memcmp(f, r->hdr, KR_HDR) : r->fresh)) {
            sess_add(r, pid);           /* another session of an open keyring */
            say("keyringd: uid %d: session %d added\n", uid, pid);
            return 0;
        }
        if (r && r->state == KRS_OPEN && uid != me) {
            say("keyringd: uid %d: open with another store: root's unlock leaves it\n", uid);
            return -EBUSY;              /* only the user may replace (or make stale) their own open keyring */
        }
        if (!r) {
            for (int i = 0; i < NRING && !r; i++) if (!R[i].used) r = &R[i];
            if (!r) { say("keyringd: %d keyrings open: uid %d refused\n", NRING, uid); return -ENFILE; }
        }
        int keep[NSESS];                /* (the sessions it had stay its sessions) */
        memcpy(keep, r->used ? r->pid : (int[NSESS]){ 0 }, sizeof keep);
        zc_wipe(r, sizeof *r);
        memcpy(r->pid, keep, sizeof keep);
        r->used = 1;
        r->uid = uid;
        u32 t0 = sys_hrtime();
        if (!fl) {                      /* no store yet: a new store key under this password */
            u8 salt[16];
            if ((res = kdf_new(kek, salt, r->hdr, pw, pl)) < 0) { zc_wipe(r, sizeof *r); return res; }
            if (ready()) {
                rnd(r->key, 32);
                hdr_make(r->hdr, kek, r->key, salt);
            } else {                    /* the store key at the first save */
                memcpy(r->kek, kek, 32);
                memcpy(r->salt, salt, 16);
                r->nokey = 1;
            }
            zc_wipe(kek, 32);
            zc_wipe(salt, 16);
            r->state = KRS_OPEN;
            r->fresh = 1;
            sess_add(r, pid);
            say("keyringd: uid %d: a new keyring open (%u ms)\n", uid, (sys_hrtime() - t0) / 709u);
            return 1;
        }
        memcpy(r->hdr, f, KR_HDR);
        if ((res = kdf(kek, f, pw, pl)) < 0) { zc_wipe(r, sizeof *r); return res; }
        if (kr_unwrap(r->key, f, kek) == 0) {
            if (kr_version(f) < KR_VERSION && ready()) {    /* (D110) written as version 2 at the next change */
                u8 nonce[24];
                rnd(nonce, 24);
                kr_hdr_upgrade(r->up, f, kek, r->key, nonce);
                r->hasup = 1;
            }
            zc_wipe(kek, 32);
            r->state = KRS_OPEN;
            sess_add(r, pid);
            say("keyringd: uid %d: open (%u ms)\n", uid, (sys_hrtime() - t0) / 709u);
            return 0;
        }
        zc_wipe(kek, 32);               /* stale: the login password's key kept for a repair, not the password */
        u8 h[KR_HDR];
        if ((res = kdf_new(r->kek, r->salt, h, pw, pl)) < 0) { zc_wipe(r, sizeof *r); return res; }
        r->state = KRS_STALE;
        sess_add(r, pid);
        say("keyringd: uid %d: stale (the password does not open it)\n", uid);
        return -EACCES;
    }
    case KR_LOCK: {
        int uid = (int)m->a[0], pid = (int)m->a[1];
        if (uid != me && me != 0) return -EPERM;
        if (!(r = ring_of(uid))) return 0;
        int any = 0;
        for (int k = 0; k < NSESS; k++) {
            if (!pid || r->pid[k] == pid) r->pid[k] = 0;
            any |= r->pid[k] != 0;
        }
        if (!any) ring_wipe(r);
        return 0;
    }
    case KR_STATE: {
        int uid = (int)m->a[0];
        if (uid != me && me != 0) return -EPERM;
        r = ring_of(uid);
        return r ? r->state : KRS_LOCKED;
    }
    case KR_GET: case KR_LIST: case KR_PUT: case KR_DEL:
        if (!(r = ring_of(me)) || r->state != KRS_OPEN) return -EACCES;
        if (!take_file(q, &f, &fl)) return -EINVAL;
        if ((n = open_body(r, f, fl)) < 0) return n;
        if (m->type == KR_LIST) {
            u32 o = 0;
            for (int at = 0; at < n; at += kr_entry_len(body, at)) {
                kr_entry(body, at, &svc, &user, &host, &pw);
                const char *part[3] = { svc, user, host };
                for (int k = 0; k < 3; k++) {
                    u32 l = (u32)strlen(part[k]);
                    if (o + l + 1 > room) return -E2BIG;
                    memcpy(out + o, part[k], l);
                    o += l;
                    out[o++] = k < 2 ? '\t' : '\n';
                }
            }
            return (int)o;
        }
        if (!take_str(q, &svc) || !take_str(q, &user) || !take_str(q, &host) || !kr_names_ok(svc, user, host))
            return -EINVAL;
        if (m->type == KR_GET) {
            int at = kr_find(body, (u32)n, svc, user, host);
            if (at < 0) return -ENOENT;
            kr_entry(body, at, &svc, &user, &host, &pw);
            u32 l = (u32)strlen(pw);
            if (l > room) return -E2BIG;
            memcpy(out, pw, l);
            return (int)l;
        }
        if (m->type == KR_PUT) {
            if (!take_str(q, &pw) || !kr_pw_ok(pw)) return -EINVAL;
            if (!ready()) return -EAGAIN;
            if (r->nokey) {             /* the first save of a keyring made before the pool was ready */
                rnd(r->key, 32);
                hdr_make(r->hdr, r->kek, r->key, r->salt);
                zc_wipe(r->kek, 32);
                zc_wipe(r->salt, 16);
                r->nokey = 0;
            }
            n = kr_put(body, (u32)n, svc, user, host, pw);
        } else {
            n = kr_del(body, (u32)n, svc, user, host);
            if (n >= 0 && !ready()) return -EAGAIN;
        }
        if (n < 0) return n == -7 ? -E2BIG : n == -2 ? -ENOENT : -EINVAL;
        if ((n = seal(out, room, r->hasup ? r->up : r->hdr, r->key, body, (u32)n)) > 0) {
            r->fresh = 0;
            if (r->hasup) {             /* the store is version 2 from this file on */
                memcpy(r->hdr, r->up, KR_HDR);
                r->hasup = 0;
            }
        }
        return n;
    case KR_CHANGE: {               /* the old password opens the store; its key wrapped for the new one */
        if (!(r = ring_of(me)) || r->state != KRS_OPEN) return -EACCES;     /* only from an open keyring */
        if (!take_pw(q, &pw, &pl) || !take_pw(q, &pw2, &pl2) || !pl2 || !take_file(q, &f, &fl)) return -EINVAL;
        u8 salt[16], h[KR_HDR];
        if (!fl) {                  /* no store yet: the open keyring's own header (or kept key) rewrapped */
            if (!r->fresh) return -ESTALE;
            if (r->nokey) {
                memcpy(h, KR_MAGIC, 4);             /* the header kdf_new made for its salt */
                h[4] = KR_VERSION; h[5] = 1; h[6] = h[7] = 0;
                h[8] = 0; h[9] = 0; h[10] = KR_KIB >> 8; h[11] = KR_KIB & 255;
                h[12] = 0; h[13] = 0; h[14] = 0; h[15] = KR_PASSES;
                memcpy(h + 16, r->salt, 16);
                if ((res = kdf(kek, h, pw, pl)) < 0) return res;
                res = crypto_verify32(kek, r->kek);
                zc_wipe(kek, 32);
                if (res) return -EACCES;
                if ((res = kdf_new(kek, salt, h, pw2, pl2)) < 0) return res;
                memcpy(r->kek, kek, 32);
                memcpy(r->salt, salt, 16);
            } else {
                if (!ready()) return -EAGAIN;
                if ((res = kdf(kek, r->hdr, pw, pl)) < 0) return res;
                res = kr_unwrap(key, r->hdr, kek);
                zc_wipe(kek, 32);
                if (res < 0 || crypto_verify32(key, r->key)) { zc_wipe(key, 32); return -EACCES; }
                zc_wipe(key, 32);
                if ((res = kdf_new(kek, salt, h, pw2, pl2)) < 0) return res;
                hdr_make(r->hdr, kek, r->key, salt);
            }
            zc_wipe(kek, 32);
            zc_wipe(salt, 16);
            say("keyringd: uid %d: password changed (no store yet)\n", me);
            return 0;
        }
        if (fl < KR_MINFILE) return -EINVAL;
        if (memcmp(f, r->hdr, KR_HDR)) return -ESTALE;
        if (!ready()) return -EAGAIN;
        if ((res = kdf(kek, f, pw, pl)) < 0) return res;
        res = kr_unwrap(key, f, kek);
        zc_wipe(kek, 32);
        if (res < 0) return -EACCES;
        if ((n = kr_open(body, key, f, fl)) < 0) { zc_wipe(key, 32); return -EIO; }
        if ((res = kdf_new(kek, salt, h, pw2, pl2)) < 0) { zc_wipe(key, 32); return res; }
        hdr_make(h, kek, key, salt);
        zc_wipe(kek, 32);
        res = seal(out, room, h, key, body, (u32)n);
        if (res > 0) { memcpy(r->hdr, h, KR_HDR); r->hasup = 0; }  /* the open keyring follows its store */
        zc_wipe(key, 32);
        say("keyringd: uid %d: password changed\n", me);
        return res;
    }
    case KR_REPAIR: {
        const u8 *mode;
        if (!(r = ring_of(me)) || r->state != KRS_STALE) return -EACCES;
        if (!take(q, 1, &mode) || *mode > KRR_NEW || !take_pw(q, &pw, &pl) || !take_file(q, &f, &fl)) return -EINVAL;
        if (!ready()) return -EAGAIN;
        if (*mode == KRR_OLD) {
            if (fl < KR_MINFILE || memcmp(f, r->hdr, KR_HDR)) return -ESTALE;
            if ((res = kdf(kek, f, pw, pl)) < 0) return res;
            res = kr_unwrap(key, f, kek);
            zc_wipe(kek, 32);
            if (res < 0) return -EACCES;
            if ((n = kr_open(body, key, f, fl)) < 0) { zc_wipe(key, 32); return -EIO; }
        } else {
            rnd(key, 32);
            n = 0;
        }
        u8 h[KR_HDR];
        hdr_make(h, r->kek, key, r->salt);
        res = seal(out, room, h, key, body, (u32)n);
        if (res > 0) {
            memcpy(r->hdr, h, KR_HDR);
            r->hasup = 0;
            memcpy(r->key, key, 32);
            zc_wipe(r->kek, 32);
            zc_wipe(r->salt, 16);
            r->state = KRS_OPEN;
            say("keyringd: uid %d: %s\n", me, *mode == KRR_OLD ? "opened with the old password" : "a new keyring");
        }
        zc_wipe(key, 32);
        return res;
    }
    }
    return -ENOSYS;
}

static void serve(struct umsg *m)
{
    int res;
    u32 inlen = 0, room = 0;
    u8 *in = 0, *out = 0;
    int bufs = m->type != KR_LOCK && m->type != KR_STATE;
    if (bufs) {
        inlen = m->a[1];
        room = m->type == KR_UNLOCK ? 0 : m->a[3];
        if (inlen > INMAX) { sys_reply(m, -E2BIG); return; }
        u32 cap = m->type == KR_LIST ? KR_LISTMAX : KR_FILEMAX;
        if (room > cap) room = cap;
        struct upeermem a = { m->a[0], inlen }, b = { m->a[2], room };
        if ((inlen && sys_peer(m, PEER_RD, &a)) || (room && sys_peer(m, PEER_WR, &b))) { sys_reply(m, -EFAULT); return; }
        in = malloc(inlen + 1);
        out = room ? malloc(room) : 0;
        body = malloc(KR_BODYMAX);
        if (!in || (room && !out) || !body) { free(in); free(out); free(body); body = 0; sys_reply(m, -ENOMEM); return; }
        memcpy(in, (const void *)m->a[0], inlen);
    }
    struct in q = { in, inlen, 0 };
    res = request(m, &q, out, room);
    if (res > 0 && out) memcpy((void *)m->a[2], out, (u32)res);
    if (in) { zc_wipe(in, inlen); free(in); }
    if (out) { zc_wipe(out, room); free(out); }
    if (body) { zc_wipe(body, KR_BODYMAX); free(body); body = 0; }
    if (verbose) say("keyringd: uid %u request %u: %d\n", m->uid, m->type, res);
    sys_reply(m, res);
}

int main(int argc, char **argv)
{
    verbose = argc > 1 && !strcmp(argv[1], "-v");
    int port = sys_port_create(KR_PORT);       /* first: the kernel knows the service's process by its port */
    if (port < 0) { say("keyringd: port keyring busy (%d)\n", port); return 1; }
    ready();                            /* (now if it can; else at the first request that needs it) */
    u32 idle = sys_uptime();
    for (;;) {
        struct pollfd pf = { port, POLLPORT | POLLIN, 0 };
        if (sys_evwait(&pf, 1, 200) < 0) break;         /* every 2 s at most: the sessions looked at */
        for (;;) {
            struct umsg *m = sys_recv(port, 0);
            if (!m) break;
            if ((int)m < 0) goto end;
            serve(m);
        }
        if (reap()) idle = sys_uptime();
        else if (sys_uptime() - idle > IDLE_EXIT) break;
    }
end:
    for (int i = 0; i < NRING; i++) zc_wipe(&R[i], sizeof R[i]);
    zc_rng_wipe(&rng);
    return 0;
}
