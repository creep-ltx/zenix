/* SPDX-License-Identifier: GPL-2.0-only */
/* An IRC client's connection (DESIGN D58 5, D77 3; docs/d77-zenith-irc.md): the socket through the one connect helper,
 * TLS through the shared helper /lib/tls/tlspipe (its first line: ok, ok clock DATE, info TEXT, error TEXT), the
 * paced send queue (a burst of five lines, then one every 2 s: the servers' flood rule; PONG and QUIT go ahead of
 * the paced lines), the time limits, the keepalive PING after 120 s of silence, a lost connection after 300 s, and
 * the reconnect after 5, 10, 30, then every 60 s. One per network: the terminal irc has one, zenith-irc one a
 * network. The queue's part (ircnet_send, ircnet_take, ircnet_sent) has no system calls and is built on the PC too
 * (IRC_HOST, tools/host/irc-core-test.c); the rest is Zenix's. */
#ifndef IRCNET_H
#define IRCNET_H
#include "irc.h"

#define IRCNET_QMAX 8192
enum { IRCN_OFF, IRCN_WAIT, IRCN_CONNECTING, IRCN_TLS, IRCN_ON };

struct ircnet {
    struct irc *s;                      /* the core it feeds (s->send = ircnet_send, s->u = this) */
    int state;                          /* IRCN_* */
    int sockfd, rfd, wfd, tlspid;       /* -1: none */
    int retries, tls, port, stop;       /* stop: no reconnect (quitting) */
    char host[IRC_NAMEMAX], why[120];
    unsigned retry_at, since, last_rx;  /* sys_uptime's seconds */
    char tlsl[160];
    int tlsn;
    char q[IRCNET_QMAX];
    int qn, qsent, tokens;
    unsigned token_at;                  /* sys_ticks of the last allowance */
    int pr, pw, pc;                     /* (ircnet_poll's places in the caller's array: read, write, connect; -1) */
};

void ircnet_init(struct ircnet *n, struct irc *s);     /* -1s, five tokens, s->send and s->u set */
void ircnet_send(void *u, const char *line, int len);  /* the core's send callback: queued */
/* the queue: the next line allowed now (its bytes from q + qsent), 0 when none (empty, or no allowance: wait) */
int ircnet_take(struct ircnet *n, unsigned ticks);
void ircnet_sent(struct ircnet *n, int k, int len);    /* k bytes of it written (len: the whole line's) */

#ifndef IRC_HOST
struct pollfd;
void ircnet_open(struct ircnet *n);                    /* connect to n->host, n->port, n->tls (said in the status window) */
void ircnet_to(struct ircnet *n, const char *host, int port, int tls);  /* another server (the old one left with QUIT) */
void ircnet_close(struct ircnet *n, const char *reason);   /* reason 0: quietly; else the core is told the connection is lost */
void ircnet_retry(struct ircnet *n);                   /* a reconnect planned (unless stop, or reconnect off) */
void ircnet_tick(struct ircnet *n);                    /* the timers: retry, time limits, keepalive, the dead connection */
/* its descriptors added to p[*k..] (at most 3) -> the ticks to wait at most (100, or 20 while lines wait to go) */
int ircnet_poll(struct ircnet *n, struct pollfd *p, int *k);
void ircnet_ready(struct ircnet *n, const struct pollfd *p);   /* after the wait: what p's entries say, done */
void ircnet_flush(struct ircnet *n, int ticks);        /* the queue written, for at most ticks (a QUIT before the end) */
#endif

#endif
