/* SPDX-License-Identifier: GPL-2.0-only */
/* bsdsocket.library, the guest runtime's network for Amiga programs (DESIGN D57, docs/d57-zine-guest.md 25): AmiTCP's
 * interface, version 4, over Zenix's sockets (SYS_sock, D19). Every Zenix socket here is non-blocking: a call that has to
 * wait puts its descriptors on a list (struct wt) and Waits, and the runtime's idle wait looks at them (bs_fds, bs_after),
 * so a guest's other tasks and its windows go on. Zenix speaks Linux's numbers, the programs BSD's: translated here, both
 * ways. Written from Roadshow's public autodoc and headers (names, numbers, documented behaviour), never from its code. */
#include "zlib.h"
#include "../../usys.h"
#include "../../../kernel/netproto.h"

#ifndef INADDR_LOOPBACK
#define INADDR_LOOPBACK 0x7F000001u
#endif
int zerrno;                             /* (usys.h's system calls set it) */

/* ---- the runtime's half and ours (they ship together; guest.h has the same) ---- */
#define BS_ABI 1
struct bs_rt {
    u32 abi;
    u32 (*now)(void);                   /* ticks, 100 a second */
    void (*sleeper)(u8 *task, u32 at);  /* SIGF_SINGLE to task at that tick; 0: not any more */
    void (*wake)(u8 *task, u32 sigs);
    int (*alive)(u8 *task);
    const char *(*host)(char *b64);     /* the machine's name */
    void (*log)(const char *s);         /* with ZINE_GDEBUG: a line */
};
struct bs_ops {
    u32 abi;
    int (*fds)(struct pollfd *pf, int max);
    void (*after)(const struct pollfd *pf, int n);
    u32 (*home)(u32 slot);              /* a slot of an opener's base as the library's own */
    void (*close)(u8 *base);            /* CloseLibrary of an opener's base (any other: nothing) */
};
static const struct bs_rt *rt;
void bs_open(void), bs_close(void);
s32 bs_cb(u32 fn, s32 fd, s32 action);

/* ---- AmiTCP's numbers ---- */
#define B_EINTR 4
#define B_EBADF 9
#define B_ENOMEM 12
#define B_EINVAL 22
#define B_EMFILE 24
#define B_ENOTTY 25
#define B_EAGAIN 35
#define B_EINPROGRESS 36
#define B_EMSGSIZE 40
#define B_ENOPROTOOPT 42
#define B_ETIMEDOUT 60
#define BSOL_SOCKET 0xFFFF
#define BMSG_OOB 0x01
#define BMSG_PEEK 0x02
#define BMSG_WAITALL 0x40
#define BMSG_DONTWAIT 0x80
#define BFIONREAD 0x4004667Fu
#define BFIONBIO 0x8004667Eu
#define BFIOASYNC 0x8004667Du
#define BSIOCATMARK 0x40047307u
enum { FD_ACCEPT = 1, FD_CONNECT = 2, FD_OOB = 4, FD_READ = 8, FD_WRITE = 16, FD_ERROR = 32, FD_CLOSE = 64 };
enum { HOST_NOT_FOUND = 1, TRY_AGAIN, NO_RECOVERY, NO_DATA };
#define SINGLE 0x10u                    /* SIGF_SINGLE */
#define CTRL_C 0x1000u

#define NSLOT 64                        /* an opener's numbers (getdtablesize) */
#define NSO 16                          /* sockets a guest: Zenix's files a process */

struct so {                             /* a socket: named by one slot or more (Dup2Socket), or by the released list */
    int fd;
    u8 refs, nb, conn, up, lst, dgram, async, in, out, eof;     /* conn: connecting; up: may be polled for events; in,
                                                                 * out: that side's event is told when it comes */
    s32 type, err;                      /* err: an error an event told, until SO_ERROR asks (BSD's number) */
    u32 mask, got;                      /* SO_EVENTMASK; the events not fetched yet */
    u32 rto, sto;                       /* SO_RCVTIMEO, SO_SNDTIMEO in ticks, 0 none */
    struct sb *own;
};
static struct so so[NSO];

struct hostent { char *name, **aliases; s32 type, len; char **addrs; };
struct ent { char *name, **aliases; s32 num; char *proto; };    /* servent; protoent without proto */
struct sb {                             /* an opener's base, behind its struct Library (at SB) */
    struct sb *next;
    u8 *base, *task;
    struct so *t[NSLOT];
    s32 err, herr;
    void *eptr; u32 esize; s32 *hptr;
    u32 brk, sigio, sigurg, sigev, sigaddr, fdcb, fdhook;
    u32 logstat, logtag, logfac, logmask;
    struct hostent he; struct ent se, pe;
    char *none[1], *al[5];
    u32 addr[4];
    char name[256], ntoa[16];
};
#define SB 36                           /* where it starts: zlib.i's positive size */
static struct sb *bases;
static struct sb *of(u8 *base) { return (struct sb *)(base + SB); }

struct wt { struct wt *next; u8 *task; u8 on, n; struct pollfd pf[NSO]; };      /* a call that waits */
static struct wt *wts;

static struct { struct so *s; s32 id, domain, type; } rel[NSO];         /* ReleaseSocket's */

/* ---- exec ---- */
static u32 xWait(u32 m) { u32 r[14] = { [D(0)] = m }; return zl_call(zl_sys, -318, r); }
static u32 xSetSignal(u32 n, u32 m) { u32 r[14] = { [D(0)] = n, [D(1)] = m }; return zl_call(zl_sys, -306, r); }
static u8 *xFindTask(void) { u32 r[14] = { 0 }; return (u8 *)zl_call(zl_sys, -294, r); }
static void xCacheClearU(void) { u32 r[14] = { 0 }; zl_call(zl_sys, -636, r); }

static void clr(void *p, u32 n) { u8 *d = p; while (n--) *d++ = 0; }
static u32 put_s(char *d, const char *s, u32 max)       /* cut at max - 1; its length */
{
    u32 n = 0;
    while (max > 1 && *s)
        *d++ = *s++, max--, n++;
    if (max)
        *d = 0;
    return n;
}
static int same(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }

/* ---- errors ---- */
static s32 bsd(s32 e)                   /* Zenix's (Linux's) number as BSD's */
{
    static const u8 t[][2] = { { 11, 35 }, { 36, 63 }, { 38, 78 }, { 39, 66 }, { 40, 62 }, { 112, 64 },
                               { 113, 65 }, { 114, 37 }, { 115, 36 }, { 116, 70 } };
    for (u32 i = 0; i < sizeof t / 2; i++)
        if (t[i][0] == e)
            return t[i][1];
    return e >= 88 && e <= 111 ? e - 50 : e > 34 ? B_EINVAL : e;
}
static s32 fail(struct sb *b, s32 e)
{
    b->err = e;
    if (b->eptr) {
        if (b->esize == 4) *(s32 *)b->eptr = e;
        else if (b->esize == 2) *(s16 *)b->eptr = (s16)e;
        else *(s8 *)b->eptr = (s8)e;
    }
    return -1;
}
static void herr(struct sb *b, s32 e) { b->herr = e; if (b->hptr) *b->hptr = e; }

/* ---- Zenix's call: the answer, or minus BSD's error ---- */
static s32 sk(u32 op, int fd, struct usockreq *r)
{
    int v = sys_sock(op | (u32)sizeof *r << 16, fd, r);
    return v < 0 ? -bsd(zerrno) : v;
}
#define REQ(r) struct usockreq r; clr(&r, sizeof r)
static int waits(struct pollfd *pf, u32 n) { int v = sys_evwait(pf, n, 0); return v < 0 ? 0 : v; }

/* ---- the wait. 1: a descriptor is ready (pf's revents), 0: the time is up, W_SIG: one of sigs is there, W_BRK: the
 * break signal; signals stay set. until: a tick, 0 none ---- */
enum { W_TIME, W_READY, W_SIG, W_BRK, W_MEM };
static struct wt *wt_new(u8 *me)
{
    struct wt *w = wts;
    while (w && w->on && rt->alive(w->task))
        w = w->next;
    if (!w) {
        w = (struct wt *)AllocVec(sizeof *w, MEMF_PUBLIC);
        if (!w)
            return 0;
        w->next = wts, wts = w;
    }
    w->task = me, w->on = 0;
    return w;
}
static int await(struct sb *b, struct pollfd *pf, u32 n, u32 until, u32 sigs)
{
    u32 brk = b->brk & ~sigs;
    for (;;) {
        u32 sg = xSetSignal(0, 0);      /* (the runtime looks at the desktop here too) */
        if (n && waits(pf, n) > 0)
            return W_READY;
        if (sg & sigs)
            return W_SIG;
        if (sg & brk)
            return W_BRK;
        if (until && (s32)(rt->now() - until) >= 0)
            return W_TIME;
        u8 *me = xFindTask();
        struct wt *w = wt_new(me);
        if (!w)
            return W_MEM;
        w->n = (u8)n;
        for (u32 i = 0; i < n; i++)
            w->pf[i] = pf[i];
        if (until)
            rt->sleeper(me, until);
        w->on = 1;
        u32 g = xWait(SINGLE | sigs | brk) & ~SINGLE;
        w->on = 0;
        if (until)
            rt->sleeper(me, 0);
        if (g)
            xSetSignal(g, g);
    }
}
static u32 later(u32 ticks) { u32 t = rt->now() + ticks; return !ticks ? 0 : t ? t : 1; }
/* wait for s's side ev: 0, or minus the error; to: ticks, 0 for ever; late: the error when the time is up */
static s32 wait_so(struct sb *b, struct so *s, u32 ev, u32 to, s32 late)
{
    struct pollfd pf = { s->fd, (short)ev, 0 };
    int fd = s->fd;
    int w = await(b, &pf, 1, later(to), 0);
    if (s->fd != fd || !s->refs)        /* (closed by another task meanwhile) */
        return -B_EBADF;
    return w == W_READY ? 0 : w == W_BRK ? -B_EINTR : w == W_MEM ? -B_ENOMEM : -late;
}

/* ---- the runtime's idle wait ---- */
static int add(struct pollfd *pf, int n, int max, int fd, u32 ev)
{
    for (int i = 0; i < n; i++)
        if (pf[i].fd == fd) {
            pf[i].events |= (short)ev;
            return n;
        }
    if (n < max)
        pf[n].fd = fd, pf[n].events = (short)ev, pf[n].revents = 0, n++;
    return n;
}
static int told(const struct so *s) { return s->refs && s->up && !s->eof && (s->mask || s->async); }
static int bs_fds(struct pollfd *pf, int max)
{
    int n = 0;
    for (struct wt *w = wts; w; w = w->next)
        if (w->on == 1)
            for (int i = 0; i < w->n; i++)
                n = add(pf, n, max, w->pf[i].fd, (u32)w->pf[i].events);
    for (struct so *s = so; s < so + NSO; s++)
        if (told(s) && (s->in || s->out || s->conn))
            n = add(pf, n, max, s->fd, s->conn ? POLLOUT : (s->in ? POLLIN : 0) | (s->out ? POLLOUT : 0));
    return n;
}
static s32 so_error(struct so *s)       /* the socket's error now, cleared; BSD's number */
{
    int e = 0;
    u32 l = sizeof e;
    REQ(r);
    r.level = SOL_SOCKET, r.option = SO_ERROR, r.val = (u32)&e, r.vlen = (u32)&l;
    s32 v = sk(SOCK_GETSOCKOPT, s->fd, &r);
    return v < 0 ? -v : e ? bsd(e) : 0;
}
static void event(struct so *s, u32 got)
{
    struct sb *b = s->own;
    got &= s->mask;
    if (got && b) {
        s->got |= got;
        if (b->sigev && rt->alive(b->task))
            rt->wake(b->task, b->sigev);
    }
    if (s->async && b && b->sigio && rt->alive(b->task))
        rt->wake(b->task, b->sigio);
}
static void look(struct so *s, u32 rev)
{
    if (s->conn) {
        s->conn = 0;
        s->err = so_error(s);
        if (s->err)
            s->eof = 1, event(s, FD_ERROR | FD_CLOSE);
        else
            s->in = 1, s->out = 0, event(s, FD_CONNECT | FD_WRITE);
        return;
    }
    if (rev & POLLOUT && s->out)
        s->out = 0, event(s, FD_WRITE);
    if (!(rev & ~POLLOUT))
        return;
    s->in = 0;
    if (rev & (POLLHUP | POLLERR))      /* (always reported, asked or not: never a loop) */
        s->out = 0;
    if (s->lst) {
        event(s, FD_ACCEPT);
        return;
    }
    u8 c;
    REQ(r);
    r.buf = (u32)&c, r.len = 1, r.flags = MSG_PEEK | MSG_DONTWAIT;
    s32 v = sk(SOCK_RECVFROM, s->fd, &r);
    if (v > 0 || (!v && s->dgram) || v == -B_EMSGSIZE)
        event(s, FD_READ);
    else if (v != -B_EAGAIN) {
        s->eof = 1;
        s->err = -v;
        event(s, FD_CLOSE | (v ? FD_ERROR : 0));
    } else
        s->in = !(rev & (POLLHUP | POLLERR));
}
static void bs_after(const struct pollfd *pf, int n)
{
    for (int i = 0; i < n; i++) {
        u32 rev = (u16)pf[i].revents;
        if (!rev)
            continue;
        for (struct wt *w = wts; w; w = w->next)
            for (int k = 0; w->on == 1 && k < w->n; k++)
                if (w->pf[k].fd == pf[i].fd && rev & ((u16)w->pf[k].events | POLLERR | POLLHUP | POLLNVAL)) {
                    w->on = 2;          /* (not looked at again until its task has run) */
                    if (rt->alive(w->task))
                        rt->wake(w->task, SINGLE);
                }
        for (struct so *s = so; s < so + NSO; s++)
            if (told(s) && s->fd == pf[i].fd)
                look(s, rev);
    }
}

/* ---- openers ---- */
static u32 bs_home(u32 slot)
{
    u32 neg = P16(zl_base, 16);         /* lib_NegSize */
    for (struct sb *b = bases; b; b = b->next)
        if (slot < (u32)b->base && slot >= (u32)b->base - neg)
            return (u32)zl_base - ((u32)b->base - slot);
    return slot;
}
void c_BsClose(u8 *base);
static void bs_shut(u8 *base)
{
    for (struct sb *b = bases; b; b = b->next)
        if (b->base == base) {
            c_BsClose(base);
            return;
        }
}
static const struct bs_ops ops = { BS_ABI, bs_fds, bs_after, bs_home, bs_shut };
const struct bs_ops *c_bs_setup(const struct bs_rt *r)
{
    if (r->abi != BS_ABI)
        return 0;
    rt = r;
    return &ops;
}
void c_bs_init(void)
{
    P32(zl_base, -6 + 2) = (u32)bs_open;
    P32(zl_base, -12 + 2) = (u32)bs_close;
    xCacheClearU();
}
u32 c_BsOpen(u8 *lib)
{
    if (!rt)
        return 0;
    if (lib != zl_base)                 /* (OpenLibrary finds the library, never an opener's base) */
        return 0;
    u32 neg = P16(lib, 16);
    u8 *m = (u8 *)AllocVec(neg + SB + sizeof(struct sb), MEMF_PUBLIC | MEMF_CLEAR);
    if (!m)
        return 0;
    u8 *base = m + neg;
    zl_copy(m, lib - neg, neg + SB);
    xCacheClearU();
    struct sb *b = of(base);
    b->base = base;
    b->task = xFindTask();
    b->brk = CTRL_C;
    b->logmask = 0xFF;
    P16(base, 32) = 1;                  /* lib_OpenCnt */
    P16(base, 18) = SB + sizeof(struct sb);
    P16(lib, 32)++;
    b->next = bases, bases = b;
    return (u32)base;
}

/* ---- sockets and their numbers ---- */
static struct so *get(struct sb *b, s32 n)
{
    struct so *s = (u32)n < NSLOT ? b->t[n] : 0;
    if (!s)
        fail(b, B_EBADF);
    return s;
}
#define GET(s, b, n) struct sb *b = of(base); struct so *s = get(b, n); if (!s) return -1
static s32 slot(struct sb *b, struct so *s, s32 want)   /* a number for s; want: this one (free), or -1 */
{
    for (s32 i = want < 0 ? 0 : want; i < (want < 0 ? NSLOT : want + 1); i++)
        if (!b->t[i] && !(b->fdcb && bs_cb(b->fdcb, i, 2))) {           /* FDCB_CHECK: the program's own file? */
            if (b->fdcb && bs_cb(b->fdcb, i, 1))        /* FDCB_ALLOC */
                break;
            b->t[i] = s, s->own = b;
            return i;
        }
    return fail(b, B_EMFILE);
}
static void drop(struct so *s)
{
    if (--s->refs == 0) {
        for (struct wt *w = wts; w; w = w->next)        /* a task that still waits for it hears at once */
            for (int k = 0; w->on == 1 && k < w->n; k++)
                if (w->pf[k].fd == s->fd) {
                    w->on = 2;
                    if (rt->alive(w->task))
                        rt->wake(w->task, SINGLE);
                }
        sys_close(s->fd);
        s->fd = -1;
    }
}
static struct so *so_new(int fd)
{
    for (struct so *s = so; s < so + NSO; s++)
        if (!s->refs) {
            clr(s, sizeof *s);
            s->fd = fd, s->refs = 1;
            return s;
        }
    sys_close(fd);
    return 0;
}
void c_BsClose(u8 *base)
{
    struct sb *b = of(base), **p = &bases;
    if (base == zl_base)
        return;
    b->fdcb = 0;
    for (int i = 0; i < NSLOT; i++)
        if (b->t[i]) {
            struct so *s = b->t[i];
            b->t[i] = 0;
            if (s->own == b)
                s->own = 0;
            drop(s);
        }
    while (*p && *p != b)
        p = &(*p)->next;
    if (*p)
        *p = b->next;
    P16(zl_base, 32)--;
    FreeVec(base - P16(zl_base, 16));
}
s32 c_socket(s32 domain, s32 type, s32 proto, u8 *base)
{
    struct sb *b = of(base);
    REQ(r);
    r.level = (u16)domain, r.flags = (u32)type | SOCK_NONBLOCK, r.option = (u16)proto;
    if ((u32)domain > 0xFFFF || (u32)type > 15 || (u32)proto > 0xFFFF)
        return fail(b, B_EINVAL);
    s32 fd = sk(SOCK_SOCKET, 0, &r);
    if (fd < 0)
        return fail(b, -fd);
    struct so *s = so_new(fd);
    if (!s)
        return fail(b, B_EMFILE);
    s->type = type;
    s->dgram = s->up = s->in = type != SOCK_STREAM;
    s32 n = slot(b, s, -1);
    if (n < 0)
        drop(s);
    return n;
}
s32 c_CloseSocket(s32 n, u8 *base)
{
    GET(s, b, n);
    b->t[n] = 0;
    if (b->fdcb)
        bs_cb(b->fdcb, n, 0);           /* FDCB_FREE */
    drop(s);
    return 0;
}
s32 c_Dup2Socket(s32 old, s32 nw, u8 *base)
{
    GET(s, b, old);
    if (nw == old)
        return nw;
    if (nw != -1 && (u32)nw >= NSLOT)
        return fail(b, B_EBADF);
    if (nw >= 0 && b->t[nw])
        c_CloseSocket(nw, base);
    s->refs++;
    s32 r = slot(b, s, nw);
    if (r < 0)
        drop(s);
    return r;
}
/* a socket handed to another task of this guest */
static s32 release(s32 n, s32 id, u8 *base, int copy)
{
    GET(s, b, n);
    static s32 uniq = 0x10000;
    int k = -1;
    if (id == -1)
        id = ++uniq;
    for (int i = 0; i < NSO; i++) {
        if (!rel[i].s)
            k = i;
        else if (rel[i].id == id && (u32)id > 65535)
            return fail(b, B_EINVAL);
    }
    if (k < 0)
        return fail(b, B_ENOMEM);
    rel[k].s = s, rel[k].id = id, rel[k].type = s->type;
    if (copy)
        s->refs++;
    else {
        b->t[n] = 0;
        s->own = 0;
        if (b->fdcb)
            bs_cb(b->fdcb, n, 0);
    }
    return id;
}
s32 c_ReleaseSocket(s32 n, s32 id, u8 *base) { return release(n, id, base, 0); }
s32 c_ReleaseCopyOfSocket(s32 n, s32 id, u8 *base) { return release(n, id, base, 1); }
s32 c_ObtainSocket(s32 id, s32 domain, s32 type, s32 proto, u8 *base)
{
    struct sb *b = of(base);
    (void)domain, (void)proto;
    for (int i = 0; i < NSO; i++)
        if (rel[i].s && rel[i].id == id && (!type || rel[i].type == type)) {
            s32 n = slot(b, rel[i].s, -1);
            if (n >= 0)
                rel[i].s = 0;
            return n;
        }
    return fail(b, B_EBADF);
}

/* ---- addresses: BSD's length byte before the family's ---- */
struct sa { u8 b[NET_ADDR_MAX]; };
static u32 sa_in(struct sa *a, const u8 *p, u32 n)
{
    if (n > sizeof *a)
        n = sizeof *a;
    clr(a, sizeof *a);
    zl_copy(a, p, n);
    a->b[0] = 0;
    return n;
}
static void sa_out(u8 *p, u32 *plen, const struct sa *a, u32 n)
{
    if (!p || !plen)
        return;
    u32 k = *plen < n ? *plen : n;
    if (k > sizeof *a)
        k = sizeof *a;
    zl_copy(p, a, k);
    if (k && n)
        p[0] = (u8)n;
    *plen = n;
}

s32 c_bind(s32 n, const u8 *name, u32 len, u8 *base)
{
    GET(s, b, n);
    struct sa a;
    if (!name)
        return fail(b, B_EINVAL);
    u32 l = sa_in(&a, name, len);
    if (!a.b[1])
        a.b[1] = AF_INET;               /* (BSD's bind never looked at it: some programs leave it out) */
    REQ(r);
    r.addr = (u32)&a, r.alen = (u32)&l;
    s32 v = sk(SOCK_BIND, s->fd, &r);
    return v < 0 ? fail(b, -v) : 0;
}
s32 c_listen(s32 n, s32 backlog, u8 *base)
{
    GET(s, b, n);
    REQ(r);
    r.len = backlog < 0 ? 0 : (u32)backlog;
    s32 v = sk(SOCK_LISTEN, s->fd, &r);
    if (v < 0)
        return fail(b, -v);
    s->lst = s->up = s->in = 1;
    return 0;
}
s32 c_accept(s32 n, u8 *addr, u32 *alen, u8 *base)
{
    GET(s, b, n);
    struct sa a;
    u32 l;
    s32 v;
    for (;;) {
        REQ(r);
        l = sizeof a;
        r.addr = (u32)&a, r.alen = (u32)&l, r.flags = SOCK_NONBLOCK;
        s->in = 1;
        v = sk(SOCK_ACCEPT, s->fd, &r);
        if (v != -B_EAGAIN)
            break;
        if (s->nb || (v = wait_so(b, s, POLLIN, s->rto, B_EAGAIN)) < 0)
            break;
    }
    if (v < 0)
        return fail(b, -v);
    struct so *c = so_new(v);
    if (!c)
        return fail(b, B_EMFILE);
    c->type = s->type, c->nb = s->nb, c->async = s->async, c->up = c->in = 1;
    s32 k = slot(b, c, -1);
    if (k < 0)
        drop(c);
    else
        sa_out(addr, alen, &a, l);
    return k;
}
/* with ZINE_GDEBUG: "connect 192.168.1.2:80: error 61", or length and family when it is no such address */
static void say_conn(const struct sa *a, u32 l, s32 err)
{
    char t[64], *p = t;
    const char *w = "connect ";
    u16 v[8] = { a->b[4], a->b[5], a->b[6], a->b[7], (u16)(a->b[2] << 8 | a->b[3]), (u16)err, a->b[1], (u16)l };
    static const char *const after[8] = { ".", ".", ".", ":", ": error ", ", family ", ", length ", "" };
    while (*w)
        *p++ = *w++;
    for (int i = 0; i < 8; i++) {
        char d[6];
        int k = 0;
        u32 x = v[i];
        do
            d[k++] = (char)('0' + x % 10);
        while (x /= 10);
        while (k)
            *p++ = d[--k];
        for (w = after[i]; *w;)
            *p++ = *w++;
    }
    *p = 0;
    rt->log(t);
}
s32 c_connect(s32 n, const u8 *name, u32 len, u8 *base)
{
    GET(s, b, n);
    struct sa a;
    if (!name)
        return fail(b, B_EINVAL);
    u32 l = sa_in(&a, name, len);
    REQ(r);
    r.addr = (u32)&a, r.alen = (u32)&l;
    s32 v = sk(SOCK_CONNECT, s->fd, &r);
    s->eof = 0;
    if (v == -B_EINPROGRESS) {
        s->conn = s->up = 1;
        if (!s->nb && !(v = wait_so(b, s, POLLOUT, s->sto, B_ETIMEDOUT))) {
            if (s->conn)                /* (an event has asked already, else) */
                s->conn = 0, s->err = so_error(s);
            v = -s->err, s->err = 0;
        }
    }
    if (v < 0) {
        if (v != -B_EINPROGRESS)
            say_conn(&a, l, -v);
        return fail(b, -v);
    }
    s->up = s->in = 1;
    return 0;
}
s32 c_shutdown(s32 n, s32 how, u8 *base)
{
    GET(s, b, n);
    REQ(r);
    r.flags = (u32)how;
    s32 v = sk(SOCK_SHUTDOWN, s->fd, &r);
    return v < 0 ? fail(b, -v) : 0;
}

/* ---- data ---- */
s32 c_sendto(s32 n, const u8 *buf, s32 len, u32 fl, const u8 *to, u32 tolen, u8 *base)
{
    GET(s, b, n);
    struct sa a;
    u32 l = to && tolen ? sa_in(&a, to, tolen) : 0;
    s32 done = 0, v;
    if (len < 0)
        return fail(b, B_EINVAL);
    do {
        REQ(r);
        r.buf = (u32)buf + (u32)done, r.len = (u32)(len - done), r.flags = MSG_NOSIGNAL | MSG_DONTWAIT;
        if (l)
            r.addr = (u32)&a, r.alen = (u32)&l;
        v = sk(SOCK_SENDTO, s->fd, &r);
        if (v == -B_EAGAIN) {
            s->out = 1;                 /* FD_WRITE when there is room again */
            if (s->nb || fl & BMSG_DONTWAIT)
                break;
            if ((v = wait_so(b, s, POLLOUT, s->sto, B_EAGAIN)) < 0)
                break;
        } else if (v < 0)
            break;
        else
            done += v;
    } while (done < len && !s->dgram);
    return done || !len ? (v < 0 && !done ? fail(b, -v) : done) : v < 0 ? fail(b, -v) : done;
}
s32 c_send(s32 n, const u8 *buf, s32 len, u32 fl, u8 *base) { return c_sendto(n, buf, len, fl, 0, 0, base); }
s32 c_recvfrom(s32 n, u8 *buf, s32 len, u32 fl, u8 *addr, u32 *alen, u8 *base)
{
    GET(s, b, n);
    struct sa a;
    u32 l = 0;
    s32 done = 0, v;
    if (len < 0 || fl & BMSG_OOB)       /* (no urgent data here: as BSD answers when there is none) */
        return fail(b, B_EINVAL);
    for (;;) {
        REQ(r);
        l = sizeof a;
        r.buf = (u32)buf + (u32)done, r.len = (u32)(len - done);
        r.flags = (fl & BMSG_PEEK ? MSG_PEEK : 0) | MSG_DONTWAIT;
        if (addr)
            r.addr = (u32)&a, r.alen = (u32)&l;
        v = sk(SOCK_RECVFROM, s->fd, &r);
        if (!(fl & BMSG_PEEK))
            s->in = 1;                  /* the next data are news again */
        if (v == -B_EAGAIN) {
            if (s->nb || fl & BMSG_DONTWAIT || (v = wait_so(b, s, POLLIN, s->rto, B_EAGAIN)) < 0)
                break;
            continue;
        }
        if (v <= 0)
            break;
        done += v;
        if (!(fl & BMSG_WAITALL) || fl & BMSG_PEEK || s->dgram || done >= len)
            break;
    }
    if (v < 0 && !done)
        return fail(b, -v);
    if (addr)
        sa_out(addr, alen, &a, s->dgram ? l : 0);
    return done;
}
s32 c_recv(s32 n, u8 *buf, s32 len, u32 fl, u8 *base) { return c_recvfrom(n, buf, len, fl, 0, 0, base); }
struct iov { u8 *p; u32 n; };
struct msg { u8 *name; u32 namelen; struct iov *iov; u32 niov; void *ctl; u32 ctllen, flags; };
/* one buffer for all the parts: a datagram must leave and come whole */
static u8 *gather(struct sb *b, const struct msg *m, u32 *len)
{
    u32 n = 0;
    for (u32 i = 0; i < m->niov; i++) {
        if (m->iov[i].n > NET_BUF_MAX || (n += m->iov[i].n) > NET_BUF_MAX) {
            fail(b, B_EMSGSIZE);
            return 0;
        }
    }
    u8 *t = (u8 *)AllocVec(n + 1, MEMF_PUBLIC);
    if (!t)
        fail(b, B_ENOMEM);
    *len = n;
    return t;
}
s32 c_sendmsg(s32 n, struct msg *m, u32 fl, u8 *base)
{
    u32 len, k = 0;
    if (m->niov == 1)
        return c_sendto(n, m->iov->p, (s32)m->iov->n, fl, m->name, m->namelen, base);
    u8 *t = gather(of(base), m, &len);
    if (!t)
        return -1;
    for (u32 i = 0; i < m->niov; i++)
        zl_copy(t + k, m->iov[i].p, m->iov[i].n), k += m->iov[i].n;
    s32 v = c_sendto(n, t, (s32)len, fl, m->name, m->namelen, base);
    FreeVec(t);
    return v;
}
s32 c_recvmsg(s32 n, struct msg *m, u32 fl, u8 *base)
{
    u32 len, k = 0;
    m->ctllen = 0, m->flags = 0;
    if (m->niov == 1)
        return c_recvfrom(n, m->iov->p, (s32)m->iov->n, fl, m->name, &m->namelen, base);
    u8 *t = gather(of(base), m, &len);
    if (!t)
        return -1;
    s32 v = c_recvfrom(n, t, (s32)len, fl, m->name, &m->namelen, base);
    for (u32 i = 0; v > 0 && i < m->niov && k < (u32)v; i++) {
        u32 c = (u32)v - k < m->iov[i].n ? (u32)v - k : m->iov[i].n;
        zl_copy(m->iov[i].p, t + k, c), k += c;
    }
    FreeVec(t);
    return v;
}

/* ---- options ---- */
static const u16 opt[][2] = { { 0x0004, SO_REUSEADDR }, { 0x0008, SO_KEEPALIVE }, { 0x0020, SO_BROADCAST }, { 0x0080, SO_LINGER },
                              { 0x1001, SO_SNDBUF }, { 0x1002, SO_RCVBUF }, { 0x1008, SO_TYPE } };
static int opt_of(s32 o)
{
    for (u32 i = 0; i < sizeof opt / sizeof opt[0]; i++)
        if (opt[i][0] == o)
            return opt[i][1];
    return -1;
}
/* options that ask for nothing Zenix has (DEBUG, DONTROUTE, USELOOPBACK, OOBINLINE, REUSEPORT, the low-water marks): taken,
 * without effect */
static int idle_opt(s32 o) { return o == 1 || o == 0x10 || o == 0x40 || o == 0x100 || o == 0x200 || o == 0x1003 || o == 0x1004; }
static u32 tv_ticks(const u32 *tv) { return tv[0] > 1000000 ? 100000000 : tv[0] * 100 + (tv[1] + 9999) / 10000; }
s32 c_setsockopt(s32 n, s32 level, s32 o, const u32 *val, u32 len, u8 *base)
{
    GET(s, b, n);
    if (!val || len < 4)
        return fail(b, B_EINVAL);
    REQ(r);
    r.val = (u32)val, r.vlen = (u32)&len;
    if (level == BSOL_SOCKET) {
        int z = opt_of(o);
        if (o == 0x1005 || o == 0x1006) {
            if (len < 8)
                return fail(b, B_EINVAL);
            *(o == 0x1005 ? &s->sto : &s->rto) = tv_ticks(val);
            return 0;
        }
        if (o == 0x2001) {              /* SO_EVENTMASK */
            s->mask = *val, s->own = b, s->in = 1, s->out = (s->mask & FD_WRITE) != 0 && !s->lst;
            return 0;
        }
        if (idle_opt(o))
            return 0;
        if (z < 0 || z == SO_TYPE)
            return fail(b, B_ENOPROTOOPT);
        r.level = SOL_SOCKET, r.option = (u16)z;
    } else if (level == IPPROTO_IP) {
        if (o == 3 || o == 4)           /* IP_TOS, IP_TTL: taken, without effect */
            return 0;
        return fail(b, B_ENOPROTOOPT);
    } else if (level == IPPROTO_TCP && o == 1)
        r.level = IPPROTO_TCP, r.option = TCP_NODELAY;
    else
        return fail(b, B_ENOPROTOOPT);
    s32 v = sk(SOCK_SETSOCKOPT, s->fd, &r);
    return v < 0 ? fail(b, -v) : 0;
}
s32 c_getsockopt(s32 n, s32 level, s32 o, u32 *val, u32 *len, u8 *base)
{
    GET(s, b, n);
    if (!val || !len || *len < 4)
        return fail(b, B_EINVAL);
    REQ(r);
    r.val = (u32)val, r.vlen = (u32)len;
    if (level == BSOL_SOCKET) {
        int z = opt_of(o);
        s32 v = -1;
        if (o == 0x1007) {              /* SO_ERROR */
            v = s->err ? s->err : so_error(s), s->err = 0;
            if (s->conn) {              /* (a program that waited for the connection with WaitSelect) */
                struct pollfd pf = { s->fd, POLLOUT, 0 };
                if (waits(&pf, 1) > 0)
                    s->conn = 0, s->in = 1;
            }
        } else if (o == 0x1005 || o == 0x1006) {
            u32 t = o == 0x1005 ? s->sto : s->rto;
            if (*len < 8)
                return fail(b, B_EINVAL);
            val[0] = t / 100, val[1] = t % 100 * 10000, *len = 8;
            return 0;
        } else if (o == 0x2001)
            v = (s32)s->mask;
        else if (o == 2)                /* SO_ACCEPTCONN */
            v = s->lst;
        else if (idle_opt(o))
            v = o == 0x1003 || o == 0x1004;
        else if (z < 0)
            return fail(b, B_ENOPROTOOPT);
        if (z < 0) {
            *val = (u32)v, *len = 4;
            return 0;
        }
        r.level = SOL_SOCKET, r.option = (u16)z;
    } else if (level == IPPROTO_TCP && o == 1)
        r.level = IPPROTO_TCP, r.option = TCP_NODELAY;
    else
        return fail(b, B_ENOPROTOOPT);
    s32 v = sk(SOCK_GETSOCKOPT, s->fd, &r);
    return v < 0 ? fail(b, -v) : 0;
}
static s32 names(u32 op, s32 n, u8 *name, u32 *len, u8 *base)
{
    GET(s, b, n);
    struct sa a;
    u32 l = sizeof a;
    REQ(r);
    r.addr = (u32)&a, r.alen = (u32)&l;
    s32 v = sk(op, s->fd, &r);
    if (v < 0)
        return fail(b, -v);
    sa_out(name, len, &a, l);
    return 0;
}
s32 c_getsockname(s32 n, u8 *name, u32 *len, u8 *base) { return names(SOCK_GETSOCKNAME, n, name, len, base); }
s32 c_getpeername(s32 n, u8 *name, u32 *len, u8 *base) { return names(SOCK_GETPEERNAME, n, name, len, base); }
s32 c_IoctlSocket(s32 n, u32 req, u32 *arg, u8 *base)
{
    GET(s, b, n);
    if (!arg)
        return fail(b, B_EINVAL);
    if (req == BFIONBIO)
        s->nb = *arg != 0;
    else if (req == BFIOASYNC)
        s->async = *arg != 0, s->own = b, s->in = 1;
    else if (req == BSIOCATMARK)
        *arg = 0;
    else if (req == BFIONREAD) {
        REQ(r);
        r.option = FIONREAD, r.val = (u32)arg;
        s32 v = sk(SOCK_IOCTL, s->fd, &r);
        if (v < 0)
            return fail(b, -v);
    } else
        return fail(b, B_ENOTTY);
    return 0;
}

/* ---- WaitSelect ---- */
#define BIT(p, i) ((p) && (p)[(i) >> 5] >> ((i) & 31) & 1)
s32 c_WaitSelect(s32 nfds, u32 *rd, u32 *wr, u32 *ex, const u32 *tv, u32 *sigs, u8 *base)
{
    struct sb *b = of(base);
    struct pollfd pf[NSO];
    u8 at[NSLOT];
    u32 n = 0, want = sigs ? *sigs : 0, until = 0;
    int zero = 0;
    if (nfds > NSLOT)
        nfds = NSLOT;
    for (s32 i = 0; i < nfds; i++) {
        u32 ev = (BIT(rd, i) ? POLLIN : 0) | (BIT(wr, i) ? POLLOUT : 0);
        at[i] = 0xFF;
        if (!ev && !BIT(ex, i))
            continue;
        struct so *s = get(b, i);
        if (!s)
            return -1;
        if (ev)                         /* (an exceptional condition is urgent data: never here) */
            n = (u32)add(pf, (int)n, NSO, s->fd, ev);
        for (u32 k = 0; ev && k < n; k++)
            if (pf[k].fd == s->fd)
                at[i] = (u8)k;
    }
    if (tv) {
        if (tv[0] > 100000000 || tv[1] >= 1000000)
            return fail(b, B_EINVAL);
        zero = !tv[0] && !tv[1];
        until = zero ? rt->now() : later(tv_ticks(tv));
        if (!until)
            until = 1;
    }
    int w = await(b, pf, n, until, want);
    if (w == W_BRK && !zero)
        return fail(b, B_EINTR);
    if (w == W_MEM)
        return fail(b, B_ENOMEM);
    s32 cnt = 0;
    for (s32 i = 0; i < nfds; i++) {
        u32 rev = w == W_READY && at[i] != 0xFF ? (u16)pf[at[i]].revents : 0, m = 1u << (i & 31);
        u32 bad = rev & (POLLERR | POLLHUP | POLLNVAL);
        if (BIT(rd, i)) {
            if (rev & POLLIN || bad) cnt++;
            else rd[i >> 5] &= ~m;
        }
        if (BIT(wr, i)) {
            if (rev & POLLOUT || bad) cnt++;
            else wr[i >> 5] &= ~m;
        }
        if (BIT(ex, i))
            ex[i >> 5] &= ~m;
    }
    if (sigs)
        *sigs = xSetSignal(0, want) & want;
    return cnt;
}

/* ---- the base's own state ---- */
void c_SetSocketSignals(u32 brk, u32 io, u32 urg, u8 *base) { struct sb *b = of(base); b->brk = brk, b->sigio = io, b->sigurg = urg; }
s32 c_getdtablesize(void) { return NSLOT; }
s32 c_Errno(u8 *base) { return of(base)->err; }
void c_SetErrnoPtr(void *p, u32 size, u8 *base)
{
    struct sb *b = of(base);
    if (size == 1 || size == 2 || size == 4)
        b->eptr = p, b->esize = size;
}
s32 c_GetSocketEvents(u32 *ev, u8 *base)
{
    struct sb *b = of(base);
    for (s32 i = 0; i < NSLOT; i++)
        if (b->t[i] && b->t[i]->got) {
            if (ev)
                *ev = b->t[i]->got;
            if (b->t[i]->got & FD_ERROR)
                fail(b, b->t[i]->err);
            b->t[i]->got = 0;
            return i;
        }
    return -1;
}
static const char *const estr[] = {
    "Undefined error: 0", "Operation not permitted", "No such file or directory", "No such process", "Interrupted system call",
    "Input/output error", "Device not configured", "Argument list too long", "Exec format error", "Bad file descriptor",
    "No child processes", "Resource deadlock avoided", "Cannot allocate memory", "Permission denied", "Bad address",
    "Block device required", "Device busy", "File exists", "Cross-device link", "Operation not supported by device",
    "Not a directory", "Is a directory", "Invalid argument", "Too many open files in system", "Too many open files",
    "Inappropriate ioctl for device", "Text file busy", "File too large", "No space left on device", "Illegal seek",
    "Read-only file system", "Too many links", "Broken pipe", "Numerical argument out of domain", "Result too large",
    "Resource temporarily unavailable", "Operation now in progress", "Operation already in progress",
    "Socket operation on non-socket", "Destination address required", "Message too long", "Protocol wrong type for socket",
    "Protocol not available", "Protocol not supported", "Socket type not supported", "Operation not supported",
    "Protocol family not supported", "Address family not supported by protocol family", "Address already in use",
    "Can't assign requested address", "Network is down", "Network is unreachable", "Network dropped connection on reset",
    "Software caused connection abort", "Connection reset by peer", "No buffer space available", "Socket is already connected",
    "Socket is not connected", "Can't send after socket shutdown", "Too many references: can't splice", "Connection timed out",
    "Connection refused", "Too many levels of symbolic links", "File name too long", "Host is down", "No route to host",
    "Directory not empty" };
static const char *const hstr[] = { "Resolver Error 0 (no error)", "Unknown host", "Host name lookup failure", "Unknown server error",
                                    "No address associated with name" };
static u32 iflist(struct unetif *f, u32 max)
{
    REQ(r);
    r.level = AF_INET, r.flags = SOCK_DGRAM | SOCK_NONBLOCK;
    int fd = sk(SOCK_SOCKET, 0, &r);
    if (fd < 0)
        return 0;
    clr(&r, sizeof r);
    r.buf = (u32)f, r.len = max * sizeof *f, r.flags = sizeof *f;
    s32 n = sk(SOCK_IFLIST, fd, &r);
    sys_close(fd);
    return n < 0 ? 0 : (u32)n;
}
s32 c_SocketBaseTagList(u32 *t, u8 *base)
{
    struct sb *b = of(base);
    for (s32 n = 1; t && *t; t += 2, n++) {
        if (*t == 1)                    /* TAG_IGNORE */
            continue;
        if (*t == 2) {                  /* TAG_MORE */
            t = (u32 *)t[1] - 2;
            continue;
        }
        if (*t == 3) {                  /* TAG_SKIP */
            t += 2 * t[1];
            continue;
        }
        u32 code = *t >> 1 & 0x3FFF, *v = *t & 0x8000 ? (u32 *)t[1] : &t[1], set = *t & 1, *f = 0;
        if (!(*t & 0x80000000u) || !v)
            return n;
        switch (code) {
        case 1: f = &b->brk; break;
        case 2: f = &b->sigio; break;
        case 3: f = &b->sigurg; break;
        case 4: f = &b->sigev; break;
        case 6: if (set) { fail(b, (s32)*v); continue; } f = (u32 *)&b->err; break;
        case 7: if (set) { herr(b, (s32)*v); continue; } f = (u32 *)&b->herr; break;
        case 8: if (!set) *v = NSLOT; else if (*v > NSLOT) return n; continue;
        case 9: f = &b->fdcb; break;
        case 10: f = &b->logstat; break;
        case 11: f = &b->logtag; break;
        case 12: f = &b->logfac; break;
        case 13: f = &b->logmask; break;
        case 14: if (set) return n; *v = (u32)(*v < sizeof estr / sizeof *estr ? estr[*v] : "Unknown error"); continue;
        case 15: if (set) return n; *v = (u32)(*v < 5 ? hstr[*v] : "Unknown resolver error"); continue;
        case 16: case 17: case 18: if (set) return n; *v = (u32)"Unknown error"; continue;
        case 21: case 22: case 24:
            if (set) b->eptr = (void *)*v, b->esize = code - 20;
            else *v = (u32)b->eptr;
            continue;
        case 25: f = (u32 *)&b->hptr; break;
        case 29: if (set) return n; *v = (u32)"Zenix guest bsdsocket.library 4.1"; continue;
        case 40: case 41: case 47: case 50: case 53: case 54: case 59: case 60: case 61: case 63: case 67: case 69:
            if (set) return n;
            *v = 0;                     /* Roadshow's extensions: not here */
            continue;
        case 51: if (!set) *v = 1; continue;                    /* a base may always be shared */
        case 56: {                      /* SBTC_SYSTEM_STATUS */
            struct unetif i[8];
            u32 k = iflist(i, 8), st = 0;
            if (set) return n;
            while (k--)
                if (i[k].flags & NETIF_UP && !(i[k].flags & NETIF_LOOPBACK))
                    st |= 1 | (i[k].flags & NETIF_ETHER ? 4 : 2) | (i[k].dns[0] ? 8 : 0) | 16 | (i[k].flags & NETIF_DEFAULT ? 32 : 0);
            *v = st;
            continue;
        }
        case 57: f = &b->sigaddr; break;                        /* (kept; an address never changes under a guest) */
        default: return n;
        }
        if (set) *f = *v;
        else *v = *f;
    }
    return 0;
}
void c_vsyslog(s32 pri, const char *msg) { (void)pri; if (msg) rt->log(msg); }

/* ---- addresses as text, and by class ---- */
static int parse(const char *s, u32 *out, u32 *parts)
{
    u32 p[4], n = 0;
    for (;;) {
        u32 v = 0, bs = 10, nd = 0;
        if (*s == '0') {
            s++, nd = 1, bs = 8;
            if (*s == 'x' || *s == 'X')
                s++, bs = 16, nd = 0;
        }
        for (;; s++, nd++) {
            u32 c = (u8)*s, d = c >= '0' && c <= '9' ? c - '0' : bs == 16 && (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : 99;
            if (d >= bs)
                break;
            v = v * bs + d;
        }
        if (!nd || n == 4)
            return 0;
        p[n++] = v;
        if (*s != '.')
            break;
        s++;
    }
    if (*s && *s != ' ' && *s != '\t' && *s != '\n' && *s != '\r')
        return 0;
    for (u32 i = 0; i < n; i++)
        out[i] = p[i];
    *parts = n;
    return 1;
}
static int addr_of(const char *s, u32 *a)
{
    u32 p[4], n;
    if (!s || !parse(s, p, &n))
        return 0;
    u32 v = p[n - 1];
    if (n > 1 && v >> (8 * (5 - n)))
        return 0;
    for (u32 i = 0; i + 1 < n; i++) {
        if (p[i] > 255)
            return 0;
        v |= p[i] << (24 - 8 * i);
    }
    *a = v;
    return 1;
}
u32 c_inet_addr(const char *s) { u32 a; return addr_of(s, &a) ? a : 0xFFFFFFFFu; }
u32 c_inet_network(const char *s)
{
    u32 p[4], n, v = 0;
    if (!s || !parse(s, p, &n))
        return 0xFFFFFFFFu;
    for (u32 i = 0; i < n; i++) {
        if (p[i] > 255)
            return 0xFFFFFFFFu;
        v = v << 8 | p[i];
    }
    return v;
}
static char *dec(char *d, u32 v)
{
    if (v >= 100) *d++ = (char)('0' + v / 100);
    if (v >= 10) *d++ = (char)('0' + v / 10 % 10);
    *d++ = (char)('0' + v % 10);
    return d;
}
static void ntoa(char *d, u32 a)
{
    for (int i = 24; i >= 0; i -= 8)
        d = dec(d, a >> i & 255), *d++ = i ? '.' : 0;
}
char *c_Inet_NtoA(u32 a, u8 *base) { char *d = of(base)->ntoa; ntoa(d, a); return d; }
static int hbits(u32 a) { return !(a >> 31) ? 24 : a >> 30 == 2 ? 16 : 8; }     /* a class's host part */
u32 c_Inet_LnaOf(u32 a) { return a & ((1u << hbits(a)) - 1); }
u32 c_Inet_NetOf(u32 a) { return a >> hbits(a); }
u32 c_Inet_MakeAddr(u32 net, u32 host)
{
    int h = net < 128 ? 24 : net < 65536 ? 16 : net < 16777216 ? 8 : 0;
    return h ? net << h | (host & ((1u << h) - 1)) : net | host;
}

/* ---- names ---- */
static struct hostent *host(struct sb *b, const char *name, u32 n)
{
    if (name != b->name)
        put_s(b->name, name, sizeof b->name);
    for (u32 i = 0; i < n; i++)
        b->al[i] = (char *)&b->addr[i];
    b->al[n] = 0;
    b->he = (struct hostent){ b->name, b->none, AF_INET, 4, b->al };
    return &b->he;
}
s32 c_gethostid(void)                   /* the machine's address */
{
    struct unetif i[8];
    u32 k = iflist(i, 8), a = INADDR_LOOPBACK;
    while (k--)
        if (i[k].flags & NETIF_UP && !(i[k].flags & NETIF_LOOPBACK) && i[k].addr)
            a = i[k].addr;
    return (s32)a;
}
s32 c_gethostname(char *d, s32 len, u8 *base)
{
    char t[64];
    if (!d || len <= 0)
        return fail(of(base), B_EINVAL);
    put_s(d, rt->host(t), (u32)len);
    return 0;
}
struct hostent *c_gethostbyname(const char *name, u8 *base)
{
    struct sb *b = of(base);
    char t[64];
    if (!name || !*name || zl_strlen(name) >= sizeof b->name) {
        herr(b, HOST_NOT_FOUND);
        return 0;
    }
    if (addr_of(name, b->addr))
        return host(b, name, 1);
    REQ(r);
    r.level = AF_INET, r.flags = SOCK_DGRAM | SOCK_NONBLOCK;
    s32 fd = sk(SOCK_SOCKET, 0, &r);
    s32 v = fd;
    if (fd >= 0) {
        clr(&r, sizeof r);
        r.buf = (u32)name, r.len = zl_strlen(name);
        v = sk(SOCK_RESOLVE, fd, &r);
        if (v >= 0) {
            struct pollfd pf = { fd, POLLIN, 0 };
            int w = await(b, &pf, 1, later(60 * 100), 0);
            clr(&r, sizeof r);
            r.buf = (u32)b->addr, r.len = sizeof b->addr, r.flags = MSG_DONTWAIT;
            v = w == W_READY ? sk(SOCK_RECVFROM, fd, &r) : w == W_BRK ? -B_EINTR : -B_ETIMEDOUT;
        }
        sys_close(fd);
    }
    if (v >= 4)
        return host(b, name, (u32)v / 4);
    if (same(name, rt->host(t))) {      /* this machine, in no hosts file */
        b->addr[0] = (u32)c_gethostid();
        return host(b, name, 1);
    }
    if (v < 0)
        fail(b, -v);
    herr(b, !v || v == -2 ? HOST_NOT_FOUND : v == -B_ETIMEDOUT || v == -B_EAGAIN || v == -B_EINTR ? TRY_AGAIN : NO_RECOVERY);
    return 0;
}
struct hostent *c_gethostbyaddr(const u8 *p, s32 len, s32 type, u8 *base)
{
    struct sb *b = of(base);
    char t[64];
    u32 a = 0;
    if (p && len == 4 && type == AF_INET)
        zl_copy(&a, p, 4);
    if (a && (a >> 24 == 127 || a == (u32)c_gethostid())) {
        b->addr[0] = a;
        return host(b, a >> 24 == 127 ? "localhost" : rt->host(t), 1);
    }
    herr(b, HOST_NOT_FOUND);
    return 0;
}
void *c_getnet(u8 *base) { herr(of(base), HOST_NOT_FOUND); return 0; }
static const struct { const char *name; u16 port; u8 udp; } serv[] = {   /* udp: 1 it alone, 2 both */
    { "echo", 7, 2 }, { "discard", 9, 2 }, { "daytime", 13, 2 }, { "chargen", 19, 2 }, { "ftp-data", 20, 0 }, { "ftp", 21, 0 },
    { "ssh", 22, 0 }, { "telnet", 23, 0 }, { "smtp", 25, 0 }, { "time", 37, 2 }, { "whois", 43, 0 }, { "domain", 53, 2 },
    { "tftp", 69, 1 }, { "gopher", 70, 0 }, { "finger", 79, 0 }, { "http", 80, 0 }, { "www", 80, 0 }, { "pop3", 110, 0 },
    { "pop", 110, 0 }, { "auth", 113, 0 }, { "nntp", 119, 0 }, { "ntp", 123, 1 }, { "imap", 143, 0 }, { "irc", 194, 0 },
    { "https", 443, 0 }, { "login", 513, 0 }, { "syslog", 514, 1 }, { "shell", 514, 0 }, { "printer", 515, 0 }, { "imaps", 993, 0 },
    { "pop3s", 995, 0 }, { "nfs", 2049, 2 } };
static struct ent *serv_of(struct sb *b, const char *name, s32 port, const char *proto)
{
    int udp = proto && same(proto, "udp");
    for (u32 i = 0; i < sizeof serv / sizeof serv[0]; i++)
        if ((name ? same(name, serv[i].name) : port == serv[i].port) && (!proto || serv[i].udp == 2 || serv[i].udp == udp)) {
            b->se = (struct ent){ (char *)serv[i].name, b->none, serv[i].port, udp || serv[i].udp == 1 ? "udp" : "tcp" };
            return &b->se;
        }
    return 0;
}
struct ent *c_getservbyname(const char *name, const char *proto, u8 *base) { return name ? serv_of(of(base), name, 0, proto) : 0; }
struct ent *c_getservbyport(s32 port, const char *proto, u8 *base) { return serv_of(of(base), 0, port, proto); }
static const struct { const char *name; u8 n; } prot[] = { { "ip", 0 }, { "icmp", 1 }, { "tcp", 6 }, { "udp", 17 } };
static struct ent *prot_of(struct sb *b, const char *name, s32 n)
{
    for (u32 i = 0; i < sizeof prot / sizeof prot[0]; i++)
        if (name ? same(name, prot[i].name) : n == prot[i].n) {
            b->pe = (struct ent){ (char *)prot[i].name, b->none, prot[i].n, 0 };
            return &b->pe;
        }
    return 0;
}
struct ent *c_getprotobyname(const char *name, u8 *base) { return name ? prot_of(of(base), name, 0) : 0; }
struct ent *c_getprotobynumber(s32 n, u8 *base) { return prot_of(of(base), 0, n); }
