/* SPDX-License-Identifier: GPL-2.0-only */
/* An IRC client's connection (net/irc/ircnet.h; DESIGN D58 5, D77 3): moved here from user/irc.c so that irc and
 * zenith-irc share one copy. The queue's part first (no system calls: the PC's tests build it with IRC_HOST). */
#ifndef IRC_HOST
#include "../../user/socket.h"
#endif
#include "ircnet.h"

#define TLSPIPE "/lib/tls/tlspipe"
#define PING_IDLE 120                   /* seconds of silence before our PING */
#define DEAD_IDLE 300                   /* ... and before the connection is taken for lost */
#define TLS_SECS 150                    /* the TLS handshake after the connection (up to a minute on a 68020) */
#define BURST 5                         /* lines sent at once; then one every 2 s */

static char *nl_in(char *p, int c, int n)
{
    for (; n > 0; n--, p++)
        if (*p == c)
            return p;
    return 0;
}

void ircnet_init(struct ircnet *n, struct irc *s)
{
    memset(n, 0, sizeof *n);
    n->s = s;
    n->sockfd = n->rfd = n->wfd = n->tlspid = -1;
    n->pr = n->pw = n->pc = -1;
    n->tokens = BURST;
    s->send = ircnet_send;
    s->u = n;
}

void ircnet_send(void *u, const char *l, int len)
{
    struct ircnet *n = u;
    if (len <= 0)
        return;
    if (n->qn + len > (int)sizeof n->q) {
        irc_print(n->s, 0, IRC_K_ERR, "-!- the send queue is full: a line was not sent");
        return;
    }
    /* PONG and QUIT go ahead of the paced lines (a server's PING is not answered after a pasted text), at the
     * first line not yet begun */
    if ((!strncmp(l, "PONG ", 5) || !strncmp(l, "QUIT ", 5)) && n->qn > n->qsent) {
        char *e = n->qsent && n->q[n->qsent - 1] != '\n' ? nl_in(n->q + n->qsent, '\n', n->qn - n->qsent) : 0;
        int at = e ? (int)(e - n->q) + 1 : n->qsent;
        memmove(n->q + at + len, n->q + at, (size_t)(n->qn - at));
        memcpy(n->q + at, l, (size_t)len);
        n->qn += len;
        if (n->tokens < 1)
            n->tokens = 1;
        return;
    }
    memcpy(n->q + n->qn, l, (size_t)len);
    n->qn += len;
}

int ircnet_take(struct ircnet *n, unsigned t)
{
    if (t - n->token_at >= 200) {       /* a line's allowance back every 2 s */
        int k = (int)((t - n->token_at) / 200);
        n->tokens = n->tokens + k > BURST ? BURST : n->tokens + k;
        n->token_at = t;
    }
    if (n->qsent >= n->qn || n->tokens <= 0)
        return 0;
    char *e = nl_in(n->q + n->qsent, '\n', n->qn - n->qsent);
    return e ? (int)(e - (n->q + n->qsent)) + 1 : n->qn - n->qsent;
}

void ircnet_sent(struct ircnet *n, int k, int len)
{
    n->qsent += k;
    if (k == len)
        n->tokens--;
    if (n->qsent >= n->qn)
        n->qn = n->qsent = 0;
}

#ifndef IRC_HOST
void ircnet_close(struct ircnet *n, const char *reason)
{
    if (n->sockfd >= 0) sys_close(n->sockfd);
    if (n->rfd >= 0 && n->rfd != n->sockfd) sys_close(n->rfd);
    if (n->wfd >= 0 && n->wfd != n->sockfd && n->wfd != n->rfd) sys_close(n->wfd);
    n->sockfd = n->rfd = n->wfd = -1;
    if (n->tlspid > 0) {                /* its input closed: it sends close_notify and ends; in a handshake it is
                                         * ended after 2 s */
        int st = -2;
        for (u32 t0 = sys_ticks(); (st = sys_waitnb(n->tlspid)) == -2 && sys_ticks() - t0 < 200;)
            sys_sleep(5);
        if (st == -2) {
            sys_kill(n->tlspid);
            st = sys_wait(n->tlspid);
        }
        if (reason && !n->why[0] && st == 3)
            snprintf(n->why, sizeof n->why, "TLS error");
    }
    n->tlspid = -1;
    n->qn = n->qsent = 0;
    if (n->state != IRCN_OFF && n->state != IRCN_WAIT && reason) {
        irc_lost(n->s, n->why[0] ? n->why : reason);
        n->why[0] = 0;
    }
    n->state = IRCN_OFF;
}

void ircnet_retry(struct ircnet *n)
{
    static const unsigned char delay[] = { 5, 10, 30, 60 };
    if (!n->s->c.reconnect || n->stop || !n->host[0]) {
        n->state = IRCN_OFF;
        return;
    }
    int d = delay[n->retries < 3 ? n->retries : 3];
    n->retries++;
    n->retry_at = sys_uptime() + (u32)d;
    n->state = IRCN_WAIT;
    irc_print(n->s, 0, IRC_K_INFO, "-!- connecting again in %d s (/connect now, /quit to stop)", d);
}

void ircnet_open(struct ircnet *n)
{
    const char *w;
    n->why[0] = 0;
    n->stop = 0;
    irc_print(n->s, 0, IRC_K_INFO, "-!- connecting to %s port %d%s", n->host, n->port, n->tls ? " (TLS)" : "");
    n->s->now = sys_time();
    if ((n->sockfd = zconnect_begin(n->host, n->port, 0, &w)) < 0) {     /* the one connection helper (socket.h) */
        irc_print(n->s, 0, IRC_K_ERR, "-!- %s port %d: %s", n->host, n->port, w);
        n->sockfd = -1;
        ircnet_retry(n);
        return;
    }
    n->state = IRCN_CONNECTING;
    n->since = sys_uptime();
}

void ircnet_to(struct ircnet *n, const char *host, int port, int tls)
{
    if (n->state != IRCN_OFF && n->state != IRCN_WAIT) {
        if (n->state == IRCN_ON) {
            irc_command(n->s, "/quote QUIT :changing servers");
            n->tokens = BURST;
            ircnet_flush(n, 100);
        }
        ircnet_close(n, "changing servers");
    }
    snprintf(n->host, sizeof n->host, "%s", host);
    n->port = port;
    n->tls = tls;
    n->retries = 0;
    ircnet_open(n);
}

/* the TCP connection is made: plain, the login; TLS, the helper with the socket as its descriptor 2 */
static void net_up(struct ircnet *n)
{
    if (!n->tls) {
        n->rfd = n->wfd = n->sockfd;
        n->state = IRCN_ON;
        n->last_rx = sys_uptime();
        irc_login(n->s);
        return;
    }
    int in[2] = { -1, -1 }, out[2];
    /* the pipe to the helper never blocks the client: a stalled server fills it, the keys go on */
    if (sys_pipe2(in, O_NONBLOCK) < 0 || sys_pipe(out) < 0) {
        snprintf(n->why, sizeof n->why, "no pipes for TLS: %s", zwhy("failed"));
        if (in[0] >= 0) { sys_close(in[0]); sys_close(in[1]); }
        ircnet_close(n, "");
        ircnet_retry(n);
        return;
    }
    char ps[8], *argv[4];
    snprintf(ps, sizeof ps, "%d", n->port);
    argv[0] = "tlspipe"; argv[1] = n->host; argv[2] = ps; argv[3] = 0;
    int io[3] = { in[0], out[1], n->sockfd };
    n->tlspid = sys_spawn(TLSPIPE, argv, io);
    sys_close(in[0]);
    sys_close(out[1]);
    sys_close(n->sockfd);               /* the helper has it now */
    n->sockfd = -1;
    n->wfd = in[1];
    n->rfd = out[0];
    if (n->tlspid < 0) {
        irc_print(n->s, 0, IRC_K_ERR, "-!- cannot start %s: %s (the package tls)", TLSPIPE,
                  zstrerror(n->tlspid) ? zstrerror(n->tlspid) : "failed");
        n->tlspid = -1;
        ircnet_close(n, 0);
        return;
    }
    n->tlsn = 0;
    n->state = IRCN_TLS;
    irc_print(n->s, 0, IRC_K_INFO, "-!- TLS handshake (on a 68020 this takes up to a minute)");
}

/* the helper's first line */
static void tls_line(struct ircnet *n)
{
    const char *l = n->tlsl;
    if (!strncmp(l, "info ", 5)) {      /* a word on the way (the random pool), the handshake goes on */
        irc_print(n->s, 0, IRC_K_INFO, "-!- %s", l + 5);
        n->tlsn = 0;
        return;
    }
    if (!strncmp(l, "ok", 2)) {
        if (!strncmp(l, "ok clock ", 9))
            irc_print(n->s, 0, IRC_K_INFO, "-!- the clock is not set: certificate dates checked only against %s", l + 9);
        irc_print(n->s, 0, IRC_K_INFO, "-!- TLS: the certificate of %s is good", n->host);
        n->state = IRCN_ON;
        n->last_rx = sys_uptime();
        irc_login(n->s);
        return;
    }
    snprintf(n->why, sizeof n->why, "%s", !strncmp(l, "error ", 6) ? l + 6 : "the TLS helper failed");
    int trust = strstr(l, "TLS:") && !strstr(l, "stopped answering");
    ircnet_close(n, "");
    /* a certificate that is not trusted stays so: no retry for that, a lost network gets one */
    if (trust)
        n->state = IRCN_OFF;
    else
        ircnet_retry(n);
}

static void net_read(struct ircnet *n)
{
    static char b[1024];
    int k = sys_read(n->rfd, b, sizeof b);
    if (k <= 0 && n->rfd == n->sockfd && k < 0 && zerrno == EAGAIN)
        return;
    if (k <= 0) {
        ircnet_close(n, k < 0 ? zwhy("read error") : "the server closed the connection");
        ircnet_retry(n);
        return;
    }
    n->last_rx = sys_uptime();
    n->s->now = sys_time();
    if (n->state == IRCN_TLS) {         /* the helper's line, then the stream */
        int i = 0;
        while (i < k && n->state == IRCN_TLS) {
            char c = b[i++];
            if (c == '\n') {
                n->tlsl[n->tlsn] = 0;
                tls_line(n);
            } else if (n->tlsn < (int)sizeof n->tlsl - 1)
                n->tlsl[n->tlsn++] = c;
        }
        if (n->state == IRCN_ON && i < k)
            irc_input(n->s, b + i, k - i);
        return;
    }
    irc_input(n->s, b, k);
    if (n->retries && n->s->registered)
        n->retries = 0;
}

static void net_write(struct ircnet *n)
{
    int len;
    while (n->state == IRCN_ON && (len = ircnet_take(n, sys_ticks())) > 0) {
        const char *l = n->q + n->qsent;
        int k = n->rfd == n->sockfd ? send(n->wfd, l, (u32)len, MSG_NOSIGNAL) : sys_write(n->wfd, l, (u32)len);
        if (k == -EAGAIN || (k < 0 && n->rfd == n->sockfd && zerrno == EAGAIN))
            return;
        if (k <= 0) {
            ircnet_close(n, zwhy("write error"));
            ircnet_retry(n);
            return;
        }
        ircnet_sent(n, k, len);
    }
}

void ircnet_flush(struct ircnet *n, int ticks)
{
    u32 t0 = sys_ticks();
    while (n->qn && n->state == IRCN_ON && sys_ticks() - t0 < (u32)ticks) {
        n->tokens = BURST;
        net_write(n);
        if (n->qn)
            sys_sleep(2);
    }
}

void ircnet_tick(struct ircnet *n)
{
    u32 up = sys_uptime();
    n->s->now = sys_time();
    if (n->state == IRCN_WAIT && (int)(up - n->retry_at) >= 0)
        ircnet_open(n);
    if ((n->state == IRCN_CONNECTING || n->state == IRCN_TLS) &&
        (int)(up - n->since) > ZCONNECT_MS / 1000 + (n->state == IRCN_TLS ? TLS_SECS : 0)) {
        snprintf(n->why, sizeof n->why, "no answer in time");
        ircnet_close(n, "no answer in time");
        ircnet_retry(n);
    }
    if (n->state == IRCN_ON && (int)(up - n->last_rx) > DEAD_IDLE) {
        ircnet_close(n, "the server stopped answering");
        ircnet_retry(n);
    } else if (n->state == IRCN_ON && (int)(up - n->last_rx) > PING_IDLE && !n->s->ping_sent)
        irc_keepalive(n->s);
}

int ircnet_poll(struct ircnet *n, struct pollfd *p, int *k)
{
    n->pr = n->pw = n->pc = -1;
    if (n->state == IRCN_CONNECTING && n->sockfd >= 0) {
        n->pc = *k;
        p[(*k)++] = (struct pollfd){ n->sockfd, POLLOUT, 0 };
    }
    if ((n->state == IRCN_ON || n->state == IRCN_TLS) && n->rfd >= 0) {
        n->pr = *k;
        p[(*k)++] = (struct pollfd){ n->rfd, POLLIN, 0 };
    }
    int waiting = n->state == IRCN_ON && n->qn > n->qsent;
    if (waiting && n->tokens > 0) {     /* room to write: the socket, or the helper's pipe */
        if (n->wfd == n->rfd)
            p[n->pr].events |= POLLOUT;
        else {
            n->pw = *k;
            p[(*k)++] = (struct pollfd){ n->wfd, POLLOUT, 0 };
        }
    }
    return waiting && n->tokens <= 0 ? 20 : 100;
}

void ircnet_ready(struct ircnet *n, const struct pollfd *p)
{
    if (n->pc >= 0 && p[n->pc].revents && n->state == IRCN_CONNECTING) {
        const char *w;
        int e = zconnect_end(n->sockfd, 0, &w);
        if (e < 0) {
            n->sockfd = -1;             /* closed by zconnect_end */
            irc_print(n->s, 0, IRC_K_ERR, "-!- %s port %d: %s", n->host, n->port, w);
            n->state = IRCN_OFF;
            ircnet_close(n, 0);
            ircnet_retry(n);
        } else if (e > 0)
            net_up(n);
    }
    if (n->pr >= 0 && (p[n->pr].revents & (POLLIN | POLLHUP | POLLERR)) && n->rfd >= 0 &&
        (n->state == IRCN_ON || n->state == IRCN_TLS))
        net_read(n);
    if (n->state == IRCN_ON && n->qn > n->qsent && (n->pw < 0 || p[n->pw].revents || n->tokens <= 0))
        net_write(n);
    n->pr = n->pw = n->pc = -1;
}
#endif
