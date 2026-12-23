/* SPDX-License-Identifier: GPL-2.0-only */
/* /lib/tls/tlspipe HOST PORT [ALPN]: TLS for a program that does not carry the crypto library itself (DESIGN D58
 * section 5, D59 section 4; irc and mail start it for a TLS server, mail also after STARTTLS, wget for an https: URL
 * with ALPN "http/1.1": the system's one TLS path, docs/audit-2026-11-23-one-system.md OS-12; the package tls). The
 * socket,
 * already connected to HOST, is descriptor 2; the plain text comes in on 0 and goes out on 1. The handshake is the
 * crypto library's (crypto/zc/zc_tls.h, as wget's: TLS 1.2, the chain checked against /etc/ssl/anchors and the
 * owner's roots in /etc/ssl/local/, the name HOST, the dates by zc_clock's rules: user/tlstrust.h). The first line on
 * 1 says how it went: "ok\n", "ok clock YYYY-MM-DD\n" (the clock is not trusted: dates checked only against that
 * floor) or "error KIND: TEXT\n" (KIND certificate: the server's chain or name refused; network: the connection
 * failed or went silent; TLS: any other failure; then the end, status 3), after "info TEXT\n" lines while it waits (the random pool); after "ok" the stream both ways until either side ends it: an
 * end of 0 sends close_notify (status 0); the server's end: status 0 with its close_notify, 1 without or on a
 * network error, 3 on a TLS error. Not a command: no page; docs/man/irc.txt and mail.txt name it.
 * (round 14, docs/d94-render.md section 25) tlspipe -r HOST PORT [ALPN]: session resumption across helpers (the
 * browser starts one helper per connection; a full handshake costs a 68020 a minute). The first line on 0 is
 * "session HEX\n" (a session the caller kept for this host and port) or "none\n", then "ca HEX\n" lines (up to 16:
 * the SHA-256 of intermediate certificates an earlier helper saw verified up to an anchor: taken as anchors, so a
 * chain through one costs only the signatures below it) and an empty line; before "ok" comes "ca HEX\n" when this
 * chain's leaf was verified through an intermediate (the second certificate) that is no anchor itself, then
 * "session new|resumed HEX\n" (the session to keep: never in the arguments, which ps shows) or "session none\n".
 * HEX: the version and cipher suite (2 bytes each), the session ID's length and its 32 bytes, the 48-byte master
 * secret: 85 bytes, 170 hex digits. */
#include "socket.h"
#include "tlstrust.h"
#include "builddate.h"

#define IDLE_MS 240000                  /* a record that has begun must end within this (the handshake's arithmetic is
                                         * ours, not the server's silence) */

/* the connection's 56 KB in three blocks of 16-23 KB, not one: on a full machine (zenith-mail's IMAP helper running
 * while it sends through SMTP, in a Zenith session) the free memory is in pieces, where one block of 56 KB is the
 * first thing to fail (zmail-test, 2026-12-20) */
static struct {
    struct zc_tls t;
    unsigned char store[16384];
} *T;
static unsigned char *iobuf, *chain;
static int sock = 2;

#define SESS_BYTES 85
static int hexval(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
/* -r: the intermediates the caller saw verified (SHA-256 of their DER), from "ca HEX" lines */
#define CAMAX 16
static unsigned char known[CAMAX][32];
static int nknown;

static int sess_parse(struct zc_tls_cache *c, const char *host, unsigned port, char *l, int n);
/* one line from 0 (at most 10 s for each byte): its length, or -1 */
static int line0(char *l, int cap)
{
    int n = 0;
    for (;;) {
        struct pollfd q;
        char ch;
        q.fd = 0; q.events = POLLIN; q.revents = 0;
        if (poll(&q, 1, 10000) != 1 || sys_read(0, &ch, 1) != 1)
            return -1;
        if (ch == '\n')
            break;
        if (n < cap - 1)
            l[n++] = ch;
    }
    l[n] = 0;
    return n;
}

/* the caller's lines on 0: "session HEX" or "none", then "ca HEX" lines, then an empty line (the session into c's
 * one slot for host:port); 0, or -1 for no session or a bad line */
static int sess_read(struct zc_tls_cache *c, const char *host, unsigned port)
{
    char l[2 * SESS_BYTES + 16];
    int n = line0(l, sizeof l), r = sess_parse(c, host, port, l, n);
    while ((n = line0(l, sizeof l)) > 0)
        if (n == 3 + 64 && !strncmp(l, "ca ", 3) && nknown < CAMAX) {
            int ok = 1;
            for (int i = 0; i < 32 && ok; i++) {
                int hi = hexval(l[3 + 2 * i]), lo = hexval(l[4 + 2 * i]);
                ok = hi >= 0 && lo >= 0;
                known[nknown][i] = (unsigned char)(hi << 4 | lo);
            }
            nknown += ok;
        }
    zc_wipe(l, sizeof l);
    return r;
}

static int sess_parse(struct zc_tls_cache *c, const char *host, unsigned port, char *l, int n)
{
    if (n != 8 + 2 * SESS_BYTES || strncmp(l, "session ", 8) || strlen(host) > ZC_TLS_HOSTMAX)
        return -1;
    unsigned char b[SESS_BYTES];
    for (int i = 0; i < SESS_BYTES; i++) {
        int hi = hexval(l[8 + 2 * i]), lo = hexval(l[9 + 2 * i]);
        if (hi < 0 || lo < 0)
            return -1;
        b[i] = (unsigned char)(hi << 4 | lo);
    }
    br_ssl_session_parameters *p = &c->s[0].p;
    p->version = (uint16_t)(b[0] << 8 | b[1]);
    p->cipher_suite = (uint16_t)(b[2] << 8 | b[3]);
    p->session_id_len = b[4] <= 32 ? b[4] : 0;
    memcpy(p->session_id, b + 5, 32);
    memcpy(p->master_secret, b + 37, 48);
    zc_wipe(b, sizeof b);
    if (!p->session_id_len || p->version != BR_TLS12)
        return -1;
    strcpy(c->s[0].host, host);
    c->s[0].port = port;
    return 0;
}
/* "session new|resumed HEX" or "session none" on 1, from the cache's slot after the handshake */
static void sess_say(const struct zc_tls_cache *c, const char *host, unsigned port, int resumed)
{
    char l[2 * SESS_BYTES + 32];
    const struct zc_tls_session *e = 0;
    for (int i = 0; i < ZC_TLS_SESSIONS; i++)
        if (c->s[i].host[0] && c->s[i].port == port && !strcmp(c->s[i].host, host))
            e = &c->s[i];
    if (!e) {
        sys_write(1, "session none\n", 13);
        return;
    }
    unsigned char b[SESS_BYTES];
    const br_ssl_session_parameters *p = &e->p;
    b[0] = (unsigned char)(p->version >> 8); b[1] = (unsigned char)p->version;
    b[2] = (unsigned char)(p->cipher_suite >> 8); b[3] = (unsigned char)p->cipher_suite;
    b[4] = p->session_id_len;
    memcpy(b + 5, p->session_id, 32);
    memcpy(b + 37, p->master_secret, 48);
    int n = snprintf(l, sizeof l, "session %s ", resumed ? "resumed" : "new");
    for (int i = 0; i < SESS_BYTES; i++)
        n += snprintf(l + n, sizeof l - (size_t)n, "%02x", b[i]);
    l[n++] = '\n';
    sys_write(1, l, (u32)n);
    zc_wipe(b, sizeof b);
    zc_wipe(l, sizeof l);
}

static void put(const char *s)
{
    sys_write(1, s, (u32)strlen(s));
}

/* tlstrust's words before the handshake ends (the random pool): "info TEXT" lines, which irc shows */
static void info(const char *fmt, ...)
{
    char b[160];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b + 5, sizeof b - 6, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    memcpy(b, "info ", 5);
    n = (int)strlen(b);
    if (n && b[n - 1] != '\n') b[n++] = '\n';
    sys_write(1, b, (u32)n);
}

static int wait_fd(int fd, int ev, int ms)
{
    struct pollfd q;
    q.fd = fd;
    q.events = (short)ev;
    q.revents = 0;
    int r = poll(&q, 1, ms);
    return r < 0 ? -zerrno : r;
}

static long sock_send(void *u, const unsigned char *p, size_t n)
{
    (void)u;
    for (;;) {
        int k = send(sock, p, (u32)n, MSG_NOSIGNAL);
        if (k > 0)
            return k;
        if (k < 0 && zerrno == EAGAIN) {
            if (wait_fd(sock, POLLOUT, IDLE_MS) != 1)
                return -ETIMEDOUT;
            continue;
        }
        return k < 0 ? -zerrno : -EPIPE;
    }
}

static long sock_recv(void *u, unsigned char *p, size_t n)
{
    (void)u;
    for (;;) {
        int k = recv(sock, p, (u32)n, 0);
        if (k >= 0)
            return k;
        if (zerrno != EAGAIN)
            return -zerrno;
        if (wait_fd(sock, POLLIN, IDLE_MS) != 1)
            return -ETIMEDOUT;
    }
}

static int writeall(int fd, const unsigned char *b, long n)
{
    while (n > 0) {
        int w = sys_write(fd, b, (u32)n);
        if (w <= 0)
            return -1;
        b += w;
        n -= w;
    }
    return 0;
}

/* the server's decrypted bytes to 1 while the engine holds some: 0, 1 the server closed, < 0 an error */
static int drain(void)
{
    static unsigned char b[1024];
    do {
        long k = zc_tls_read(&T->t, b, sizeof b);
        if (k == 0)
            return 1;
        if (k < 0)
            return (int)k;
        if (writeall(1, b, k) < 0)
            return -EPIPE;
    } while (br_ssl_engine_current_state(&T->t.cc.eng) & BR_SSL_RECVAPP);
    return 0;
}

static int status(int r)
{
    if (r == ZC_TLS_EENGINE || r == ZC_TLS_ESTATE)
        return 3;
    return r < 0 ? 1 : 0;
}

int main(int argc, char **argv)
{
    static struct zc_clock clk;
    static struct zc_tls_cache sc;      /* (-r: the caller's session, and the new one) */
    unsigned char seed[32];
    char line[160];
    int r, port, resume = argc > 1 && !strcmp(argv[1], "-r");
    if (resume) {
        argv++;
        argc--;
    }
    if (argc < 3 || argc > 4 || (port = atoi(argv[2])) <= 0 || port > 65535) {
        put("error usage: tlspipe [-r] HOST PORT [ALPN] (the socket on descriptor 2)\n");
        return 2;
    }
    signal(SIGPIPE, SIG_IGN);
    if (!(T = calloc(1, sizeof *T)) || !(iobuf = malloc(ZC_TLS_BUFSIZE)) || !(chain = malloc(ZC_X509_CHAINMAX))) {
        put("error out of memory for TLS\n");
        return 3;
    }
    tt_say = info;
    if (resume)                         /* (before the seed: the caller writes it at once) */
        sess_read(&sc, argv[1], (unsigned)port);
    clk.trusted = tt_clock_trusted();
    clk.floor = tt_clock_floor(ZENIX_BUILD_DATE);
    clk.now = sys_time();
    tt_anchors_open();
    if ((r = tt_seed32(seed)) < 0) {
        snprintf(line, sizeof line, "error no random numbers: %s\n", zstrerror(r) ? zstrerror(r) : "failed");
        put(line);
        return 3;
    }
    int pr = getpriority(PRIO_PROCESS, 0);      /* as wget: the handshake's arithmetic one level lower */
    if (pr < 19)
        setpriority(PRIO_PROCESS, 0, pr + 1);
    struct zc_tls_io io = { 0, sock_send, sock_recv };
    zc_tls_init(&T->t, iobuf, chain, T->store, sizeof T->store, tt_find, 0, resume ? &sc : 0);
    if (nknown)
        zc_x509_set_known(&T->t.x, (const unsigned char (*)[32])known, nknown);
    r = zc_tls_connect(&T->t, &io, argv[1], (unsigned)port, &clk, seed, argc > 3 ? argv[3] : 0);
    zc_wipe(seed, sizeof seed);
    if (pr < 19)
        setpriority(PRIO_PROCESS, 0, pr);
    if (r < 0) {
        int e = r == ZC_TLS_EENGINE ? zc_tls_error(&T->t) : r;
        int x509 = r == ZC_TLS_EENGINE && ((e >= BR_ERR_X509_OK && e < BR_ERR_RECV_FATAL_ALERT) ||
                                           e == ZC_X509_ERR_EKU || e == ZC_X509_ERR_CHAIN);
        snprintf(line, sizeof line, "error %s: %s\n", x509 ? "certificate" : r == ZC_TLS_EENGINE || r == ZC_TLS_ETRUNC ?
                 "TLS" : "network", r == ZC_TLS_EENGINE || r == ZC_TLS_ETRUNC ? zc_tls_strerror(e)
                 : r == -ETIMEDOUT ? "the server stopped answering" : zstrerror(r) ? zstrerror(r) : "failed");
        put(line);
        return 3;
    }
    if (resume) {
        unsigned char h[32];
        if (!T->t.resumed && zc_x509_verified_issuer(&T->t.x, h)) {
            char l[3 + 64 + 2];
            memcpy(l, "ca ", 3);
            for (int i = 0; i < 32; i++)
                snprintf(l + 3 + 2 * i, 3, "%02x", h[i]);
            l[67] = '\n';
            sys_write(1, l, 68);
        }
        sess_say(&sc, argv[1], (unsigned)port, T->t.resumed);
        zc_tls_cache_wipe(&sc);
    }
    if (T->t.clock.used_floor) {
        int y, m, d;
        tt_civil(clk.floor, &y, &m, &d);
        snprintf(line, sizeof line, "ok clock %d-%02d-%02d\n", y, m, d);
        put(line);
    } else
        put("ok\n");
    static unsigned char b[1024];
    for (;;) {
        struct pollfd p[2];
        p[0].fd = 0; p[0].events = POLLIN; p[0].revents = 0;
        p[1].fd = sock; p[1].events = POLLIN; p[1].revents = 0;
        if (poll(p, 2, -1) < 0)
            continue;
        if (p[1].revents) {
            if ((r = drain()) != 0)
                break;
        }
        if (p[0].revents) {
            int k = sys_read(0, b, sizeof b);
            if (k == -EAGAIN)           /* irc's end of the pipe is non-blocking, and so is ours */
                continue;
            if (k <= 0) {               /* the program is done: close_notify */
                zc_tls_close(&T->t);
                r = 0;
                break;
            }
            for (;;) {
                r = zc_tls_write(&T->t, b, (size_t)k);
                /* the server's data came in while ours waited (one buffer for both ways): out first, then again */
                if (r == ZC_TLS_ESTATE && (br_ssl_engine_current_state(&T->t.cc.eng) & BR_SSL_RECVAPP)) {
                    if ((r = drain()) != 0)
                        break;
                    continue;
                }
                break;
            }
            if (r)
                break;
        }
    }
    r = r == 1 ? 0 : r == ZC_TLS_ETRUNC ? 1 : status(r);
    zc_wipe(T, sizeof *T);
    zc_wipe(iobuf, ZC_TLS_BUFSIZE);     /* (the records' plain text) */
    zc_wipe(chain, ZC_X509_CHAINMAX);
    return r;
}
