/* SPDX-License-Identifier: GPL-2.0-only */
/* SFTP version 3 (DESIGN D79 3; draft-ietf-secsh-filexfer-02, what OpenSSH's sftp-server speaks), the client side over
 * the caller's byte stream (an ssh subsystem channel: user/fxconn.c starts `ssh -Z -s HOST sftp`). Written from the
 * draft; no client's code. Every packet is untrusted: its length is checked against SFTP_PKTMAX, every field against
 * the packet, a reply's id against the requests in flight; a server that breaks the rules ends the session. */
#include "fx.h"

enum { INIT = 1, VERSION = 2, OPEN = 3, CLOSE = 4, READ = 5, WRITE = 6, LSTAT = 7, FSTAT = 8, SETSTAT = 9,
       OPENDIR = 11, READDIR = 12, REMOVE = 13, MKDIR = 14, RMDIR = 15, REALPATH = 16, STAT = 17, RENAME = 18,
       STATUS = 101, HANDLE = 102, DATA = 103, NAME = 104, ATTRS = 105 };
enum { FX_OK, FX_EOF, FX_NO_SUCH_FILE, FX_PERMISSION_DENIED, FX_FAILURE, FX_BAD_MESSAGE, FX_NO_CONNECTION,
       FX_CONNECTION_LOST, FX_OP_UNSUPPORTED };
#define A_SIZE 1
#define A_UIDGID 2
#define A_PERM 4
#define A_TIME 8
#define A_EXT 0x80000000u
#define SF_READ 1
#define SF_WRITE 2
#define SF_CREAT 8
#define SF_TRUNC 0x10
#define HANDLEMAX 256

/* ---- the wire ---- */
static void put32(unsigned char *p, u32 v) { p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v; }
static u32 get32(const unsigned char *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }

struct prd { const unsigned char *p; u32 n; int bad; };
static u32 r32(struct prd *r)
{
    if (r->bad || r->n < 4) { r->bad = 1; return 0; }
    u32 v = get32(r->p);
    r->p += 4; r->n -= 4;
    return v;
}
static const unsigned char *rstr(struct prd *r, u32 *len)
{
    u32 n = r32(r);
    if (r->bad || n > r->n) { r->bad = 1; *len = 0; return 0; }
    const unsigned char *p = r->p;
    r->p += n; r->n -= n;
    *len = n;
    return p;
}

static int fail(struct sftp *s, int e, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s->err, sizeof s->err, fmt, ap);
    va_end(ap);
    if (e == FX_EPROTO || e == FX_ENET) s->dead = 1;
    return e;
}

/* the packet being built: s->sb, its length in sl (the 4-byte length and the type first) */
static u32 sl;
static int begin(struct sftp *s, int type)
{
    if (s->dead) return fail(s, FX_ENET, "the connection is gone");
    sl = 4;
    s->sb[sl++] = (unsigned char)type;
    return 0;
}
static void w32(struct sftp *s, u32 v) { put32(s->sb + sl, v); sl += 4; }
static void wstr(struct sftp *s, const void *b, u32 n) { w32(s, n); memcpy(s->sb + sl, b, n); sl += n; }
static int wpath(struct sftp *s, const char *p)
{
    u32 n = (u32)strlen(p);
    if (n > FX_PATHMAX) return fail(s, FX_ESRV, "a path too long");
    wstr(s, p, n);
    return 0;
}
static int sendp(struct sftp *s)
{
    put32(s->sb, sl - 4);
    if (s->wr(s->u, (const char *)s->sb, (int)sl) < 0) return fail(s, FX_ENET, "the connection is gone");
    return 0;
}
static u32 newid(struct sftp *s) { return ++s->id; }

static int readn(struct sftp *s, unsigned char *p, u32 n)
{
    while (n) {
        int k = s->rd(s->u, (char *)p, (int)n);
        if (k <= 0) return fail(s, FX_ENET, k == 0 ? "the server closed the connection" : "the connection is gone");
        p += k;
        n -= (u32)k;
    }
    return 0;
}
/* a packet into s->pkt (s->plen bytes, the type first) */
static int recv_pkt(struct sftp *s)
{
    unsigned char h[4];
    if (s->dead) return fail(s, FX_ENET, "the connection is gone");
    int e = readn(s, h, 4);
    if (e < 0) return e;
    u32 n = get32(h);
    if (n < 1 || n > SFTP_PKTMAX) return fail(s, FX_EPROTO, "the server sent a packet of %u bytes", n);
    if ((e = readn(s, s->pkt, n)) < 0) return e;
    s->plen = n;
    return 0;
}

/* a STATUS reply's code and message (cleaned into err) */
static int status(struct sftp *s, struct prd *r)
{
    u32 code = r32(r), ml = 0;
    const unsigned char *m = rstr(r, &ml);
    if (r->bad) { code = FX_FAILURE; m = 0; }       /* (version 3 servers may leave the message out) */
    s->st = (int)code;
    if (code == FX_OK) return 0;
    if (code == FX_EOF) return 1;
    static const char *const why[] = { "", "end of file", "no such file", "permission denied", "failure",
                                       "bad message", "no connection", "connection lost", "not supported" };
    if (m && ml) fx_clean(s->err, sizeof s->err, (const char *)m, ml);
    else snprintf(s->err, sizeof s->err, "%s", code < 9 ? why[code] : "failure");
    if (code == FX_FAILURE && m && ml && !strcmp(s->err, "Failure")) snprintf(s->err, sizeof s->err, "failure");
    return code == FX_NO_SUCH_FILE ? FX_ENOENT : FX_ESRV;
}

/* the reply to request id: its type and a reader over the rest (an id we did not ask for ends the session) */
static int reply(struct sftp *s, u32 id, struct prd *r)
{
    int e = recv_pkt(s);
    if (e < 0) return e;
    r->p = s->pkt + 1; r->n = s->plen - 1; r->bad = 0;
    if (r32(r) != id || r->bad) return fail(s, FX_EPROTO, "a reply to a request not made");
    return s->pkt[0];
}
/* a request answered by STATUS only -> 0, < 0 */
static int simple(struct sftp *s, u32 id)
{
    struct prd r;
    int t = reply(s, id, &r);
    if (t < 0) return t;
    if (t != STATUS) return fail(s, FX_EPROTO, "an unexpected reply (%d)", t);
    int e = status(s, &r);
    return e == 1 ? fail(s, FX_ESRV, "end of file") : e;
}

/* attributes */
static void attrs(struct prd *r, u32 *size, int *big, u32 *mtime, int *perm, int *has_perm)
{
    u32 fl = r32(r);
    *size = 0; *big = 0; *mtime = 0; *perm = 0; *has_perm = 0;
    if (fl & A_SIZE) { u32 hi = r32(r), lo = r32(r); *big = hi != 0; *size = lo; }
    if (fl & A_UIDGID) { r32(r); r32(r); }
    if (fl & A_PERM) { *perm = (int)r32(r); *has_perm = 1; }
    if (fl & A_TIME) { r32(r); *mtime = r32(r); }
    if (fl & A_EXT) {
        u32 n = r32(r), l;
        for (u32 i = 0; i < n && !r->bad; i++) { rstr(r, &l); rstr(r, &l); }
    }
}
static int kind_of(int perm, int has, const unsigned char *longname, u32 ll)
{
    if (has) {
        int t = perm & 0170000;
        return t == 0040000 ? FXK_DIR : t == 0120000 ? FXK_LINK : t == 0100000 || !t ? FXK_FILE : FXK_OTHER;
    }
    if (ll) return longname[0] == 'd' ? FXK_DIR : longname[0] == 'l' ? FXK_LINK : longname[0] == '-' ? FXK_FILE : FXK_OTHER;
    return FXK_FILE;
}

int sftp_init(struct sftp *s)
{
    s->pkt = malloc(SFTP_PKTMAX);
    s->sb = malloc(SFTP_BLOCK + 1024 + FX_PATHMAX);
    s->dead = 0;
    s->id = 0;
    if (!s->pkt || !s->sb) { sftp_free(s); return fail(s, FX_ENOMEM, "out of memory"); }
    begin(s, INIT);
    w32(s, 3);
    int e = sendp(s);
    if (e < 0) return e;
    if ((e = recv_pkt(s)) < 0) return e;
    if (s->pkt[0] != VERSION || s->plen < 5) return fail(s, FX_EPROTO, "the server does not speak SFTP");
    s->version = (int)get32(s->pkt + 1);
    if (s->version < 3) return fail(s, FX_EPROTO, "the server speaks SFTP version %d (3 is needed)", s->version);
    return 0;
}

void sftp_free(struct sftp *s)
{
    free(s->pkt);
    free(s->sb);
    s->pkt = s->sb = 0;
}

/* a request with one path */
static int req_path(struct sftp *s, int type, const char *path, u32 *id)
{
    int e = begin(s, type);
    if (e < 0) return e;
    w32(s, *id = newid(s));
    if ((e = wpath(s, path)) < 0) return e;
    return 0;
}

int sftp_realpath(struct sftp *s, const char *path, char *out, u32 cap)
{
    u32 id;
    int e = req_path(s, REALPATH, path, &id);
    if (e < 0 || (e = sendp(s)) < 0) return e;
    struct prd r;
    int t = reply(s, id, &r);
    if (t < 0) return t;
    if (t == STATUS) { e = status(s, &r); return e == 1 ? fail(s, FX_ESRV, "no such folder") : e < 0 ? e : fail(s, FX_EPROTO, "no name"); }
    if (t != NAME || r32(&r) < 1) return fail(s, FX_EPROTO, "an unexpected reply (%d)", t);
    u32 n;
    const unsigned char *p = rstr(&r, &n);
    if (r.bad || n == 0 || n >= cap || n > FX_PATHMAX || p[0] != '/') return fail(s, FX_EPROTO, "a bad path from the server");
    for (u32 i = 0; i < n; i++) if (p[i] < 32 || p[i] == 127) return fail(s, FX_EPROTO, "a bad path from the server");
    memcpy(out, p, n);
    out[n] = 0;
    return 0;
}

int sftp_stat(struct sftp *s, const char *path, struct fxent *ent)
{
    u32 id;
    int e = req_path(s, STAT, path, &id);
    if (e < 0 || (e = sendp(s)) < 0) return e;
    struct prd r;
    int t = reply(s, id, &r);
    if (t < 0) return t;
    if (t == STATUS) { e = status(s, &r); return e == 1 ? FX_ESRV : e < 0 ? e : fail(s, FX_EPROTO, "no attributes"); }
    if (t != ATTRS) return fail(s, FX_EPROTO, "an unexpected reply (%d)", t);
    u32 size, mt;
    int big, perm, has;
    attrs(&r, &size, &big, &mt, &perm, &has);
    if (r.bad) return fail(s, FX_EPROTO, "damaged attributes");
    memset(ent, 0, sizeof *ent);
    ent->size = size; ent->big = (unsigned char)big; ent->mtime = mt; ent->mode = (unsigned short)(perm & 07777);
    ent->kind = (unsigned char)kind_of(perm, has, 0, 0);
    return 0;
}

/* OPEN or OPENDIR -> the handle into h (*hl bytes) */
static int open_h(struct sftp *s, int type, const char *path, u32 flags, unsigned char *h, u32 *hl)
{
    u32 id;
    int e = req_path(s, type, path, &id);
    if (e < 0) return e;
    if (type == OPEN) { w32(s, flags); w32(s, flags & SF_CREAT ? A_PERM : 0); if (flags & SF_CREAT) w32(s, 0644); }
    if ((e = sendp(s)) < 0) return e;
    struct prd r;
    int t = reply(s, id, &r);
    if (t < 0) return t;
    if (t == STATUS) { e = status(s, &r); return e == 1 ? fail(s, FX_ESRV, "end of file") : e < 0 ? e : fail(s, FX_EPROTO, "no handle"); }
    if (t != HANDLE) return fail(s, FX_EPROTO, "an unexpected reply (%d)", t);
    const unsigned char *p = rstr(&r, hl);
    if (r.bad || *hl == 0 || *hl > HANDLEMAX) return fail(s, FX_EPROTO, "a bad handle");
    memcpy(h, p, *hl);
    return 0;
}
static int close_h(struct sftp *s, const unsigned char *h, u32 hl)
{
    int e = begin(s, CLOSE);
    if (e < 0) return e;
    u32 id = newid(s);
    w32(s, id);
    wstr(s, h, hl);
    if ((e = sendp(s)) < 0) return e;
    return simple(s, id);
}

int sftp_list(struct sftp *s, const char *path, struct fxlist *l)
{
    unsigned char h[HANDLEMAX];
    u32 hl;
    int e = open_h(s, OPENDIR, path, 0, h, &hl);
    if (e < 0) return e;
    for (;;) {
        if ((e = begin(s, READDIR)) < 0) return e;
        u32 id = newid(s);
        w32(s, id);
        wstr(s, h, hl);
        if ((e = sendp(s)) < 0) return e;
        struct prd r;
        int t = reply(s, id, &r);
        if (t < 0) return t;
        if (t == STATUS) {
            e = status(s, &r);
            if (e == 1) break;
            close_h(s, h, hl);
            return e < 0 ? e : fail(s, FX_EPROTO, "no names");
        }
        if (t != NAME) return fail(s, FX_EPROTO, "an unexpected reply (%d)", t);
        u32 n = r32(&r);
        if (r.bad || n > r.n / 12) return fail(s, FX_EPROTO, "a bad count of names (%u)", n);    /* 12: the least an entry takes */
        for (u32 i = 0; i < n; i++) {
            u32 nl, ll, size, mt;
            int big, perm, has;
            const unsigned char *nm = rstr(&r, &nl), *lg = rstr(&r, &ll);
            attrs(&r, &size, &big, &mt, &perm, &has);
            if (r.bad) return fail(s, FX_EPROTO, "a damaged name");
            if (fx_add(l, (const char *)nm, nl, size, big, mt, perm, kind_of(perm, has, lg, ll)) == FX_ENOMEM) {
                close_h(s, h, hl);
                return fail(s, FX_ENOMEM, "out of memory");
            }
        }
    }
    return close_h(s, h, hl);
}

int sftp_mkdir(struct sftp *s, const char *path)
{
    u32 id;
    int e = req_path(s, MKDIR, path, &id);
    if (e < 0) return e;
    w32(s, A_PERM);
    w32(s, 0755);
    return (e = sendp(s)) < 0 ? e : simple(s, id);
}
static int one_path(struct sftp *s, int type, const char *path)
{
    u32 id;
    int e = req_path(s, type, path, &id);
    return e < 0 || (e = sendp(s)) < 0 ? e : simple(s, id);
}
int sftp_rmdir(struct sftp *s, const char *path) { return one_path(s, RMDIR, path); }
int sftp_remove(struct sftp *s, const char *path) { return one_path(s, REMOVE, path); }
int sftp_rename(struct sftp *s, const char *from, const char *to)
{
    u32 id;
    int e = req_path(s, RENAME, from, &id);
    if (e < 0 || (e = wpath(s, to)) < 0) return e;
    return (e = sendp(s)) < 0 ? e : simple(s, id);
}

/* ---- copies: up to SFTP_INFLIGHT requests in flight ---- */
struct fl { u32 id, off, len; int used; };

static int send_rw(struct sftp *s, int type, const unsigned char *h, u32 hl, u32 off, u32 len, const char *data, struct fl *f)
{
    int e = begin(s, type);
    if (e < 0) return e;
    f->id = newid(s);
    f->off = off;
    f->len = len;
    f->used = 1;
    w32(s, f->id);
    wstr(s, h, hl);
    w32(s, 0);
    w32(s, off);
    if (type == READ) w32(s, len);
    else wstr(s, data, len);
    return sendp(s);
}
/* the next reply, matched to one in flight */
static int next_reply(struct sftp *s, struct fl *fl, struct prd *r, int *slot)
{
    int e = recv_pkt(s);
    if (e < 0) return e;
    r->p = s->pkt + 1; r->n = s->plen - 1; r->bad = 0;
    u32 id = r32(r);
    for (int i = 0; i < SFTP_INFLIGHT; i++)
        if (fl[i].used && fl[i].id == id && !r->bad) { *slot = i; return s->pkt[0]; }
    return fail(s, FX_EPROTO, "a reply to a request not made");
}
/* the replies still owed read and dropped (after an error), the handle closed */
static void drain(struct sftp *s, struct fl *fl, const unsigned char *h, u32 hl)
{
    char keep[FX_ERRMAX];
    memcpy(keep, s->err, sizeof keep);
    for (int i = 0; i < SFTP_INFLIGHT && !s->dead; i++)
        if (fl[i].used) {
            struct prd r;
            int k;
            if (next_reply(s, fl, &r, &k) < 0) break;
            fl[k].used = 0;
            i = -1;
        }
    if (!s->dead) close_h(s, h, hl);
    memcpy(s->err, keep, sizeof keep);
}

long sftp_get(struct sftp *s, const char *path, u32 size, fx_sink sink, fx_prog prog, void *u)
{
    unsigned char h[HANDLEMAX];
    u32 hl, next = 0, done = 0, eof_at = 0xFFFFFFFFu;
    struct fl fl[SFTP_INFLIGHT];
    int e = open_h(s, OPEN, path, SF_READ, h, &hl), eof = 0;
    if (e < 0) return e;
    memset(fl, 0, sizeof fl);
    for (;;) {
        int busy = 0;
        for (int i = 0; i < SFTP_INFLIGHT; i++) {
            if (!fl[i].used && !eof) {
                if (next > 0xFFFFFFFFu - SFTP_BLOCK) { drain(s, fl, h, hl); return fail(s, FX_EBIG, "a file of 4 GB or more"); }
                if ((e = send_rw(s, READ, h, hl, next, SFTP_BLOCK, 0, &fl[i])) < 0) return e;
                next += SFTP_BLOCK;
            }
            busy += fl[i].used;
        }
        if (!busy) break;
        struct prd r;
        int k, t = next_reply(s, fl, &r, &k);
        if (t < 0) return t;
        struct fl f = fl[k];
        fl[k].used = 0;
        if (t == STATUS) {
            e = status(s, &r);
            if (e == 1) {                   /* (requests past the end answer EOF too) */
                eof = 1;
                if (f.off < eof_at) eof_at = f.off;
                continue;
            }
            if (e == 0) e = fail(s, FX_EPROTO, "a READ answered OK without data");
            drain(s, fl, h, hl);
            return e;
        }
        if (t != DATA) { fail(s, FX_EPROTO, "an unexpected reply (%d)", t); return FX_EPROTO; }
        u32 n;
        const unsigned char *d = rstr(&r, &n);
        if (r.bad || n > f.len) return fail(s, FX_EPROTO, "a READ answered with more than asked");
        if (n && (e = sink(u, f.off, (const char *)d, n)) < 0) {
            drain(s, fl, h, hl);
            return fail(s, FX_ELOCAL, "the file could not be written");
        }
        done += n;
        if (prog) prog(u, done, size);
        if (n < f.len && f.off + n < eof_at) {     /* a short read: the rest asked again (before an end seen) */
            if (!n) { drain(s, fl, h, hl); return fail(s, FX_EPROTO, "a READ answered with no data"); }
            if ((e = send_rw(s, READ, h, hl, f.off + n, f.len - n, 0, &fl[k])) < 0) return e;
        }
    }
    e = close_h(s, h, hl);
    return e < 0 ? e : (long)done;
}

long sftp_put(struct sftp *s, const char *path, u32 size, fx_source src, fx_prog prog, void *u)
{
    unsigned char h[HANDLEMAX];
    u32 hl, next = 0, done = 0;
    struct fl fl[SFTP_INFLIGHT];
    char *buf = malloc(SFTP_BLOCK);
    if (!buf) return fail(s, FX_ENOMEM, "out of memory");
    int e = open_h(s, OPEN, path, SF_WRITE | SF_CREAT | SF_TRUNC, h, &hl), end = 0;
    if (e < 0) { free(buf); return e; }
    memset(fl, 0, sizeof fl);
    for (;;) {
        int busy = 0;
        for (int i = 0; i < SFTP_INFLIGHT; i++) {
            if (!fl[i].used && !end) {
                int n = src(u, next, buf, SFTP_BLOCK);
                if (n < 0) { drain(s, fl, h, hl); free(buf); return fail(s, FX_ELOCAL, "the file could not be read"); }
                if (n == 0) end = 1;
                else {
                    if ((e = send_rw(s, WRITE, h, hl, next, (u32)n, buf, &fl[i])) < 0) { free(buf); return e; }
                    next += (u32)n;
                }
            }
            busy += fl[i].used;
        }
        if (!busy) break;
        struct prd r;
        int k, t = next_reply(s, fl, &r, &k);
        if (t < 0) { free(buf); return t; }
        u32 len = fl[k].len;
        fl[k].used = 0;
        if (t != STATUS) { free(buf); return fail(s, FX_EPROTO, "an unexpected reply (%d)", t); }
        e = status(s, &r);
        if (e) { drain(s, fl, h, hl); free(buf); return e == 1 ? fail(s, FX_ESRV, "end of file") : e; }
        done += len;
        if (prog) prog(u, done, size);
    }
    free(buf);
    e = close_h(s, h, hl);
    return e < 0 ? e : (long)done;
}
