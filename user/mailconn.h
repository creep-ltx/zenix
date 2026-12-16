/* SPDX-License-Identifier: GPL-2.0-only */
/* The e-mail programs' connection (DESIGN D59 4, D77 2; user/mailconn.c): a socket through the one connect helper,
 * or the TLS helper /lib/tls/tlspipe over it (from the start, or after STARTTLS), as a struct mconn for net/mail's
 * core; a password from a command's first line. Shared by mail (mailconn.uo) and zenith-mail (mailconn.no). */
#pragma once
#include "../net/mail/mail.h"

struct mlink {
    int sock, rfd, wfd, pid;            /* the socket; the TLS helper's pipes and its pid (-1: plain) */
    const char *host;
    int port;
    void (*say)(const char *msg);       /* "connecting to...", the helper's info lines (may be 0) */
    /* wait until fd can be read (out 0) or written (out 1) for at most ms: 1 ready, 0 not in time, < 0 cancelled
     * (0: poll; zenith-mail draws its window meanwhile) */
    int (*wait)(int fd, int out, int ms);
};
#define MLINK_INIT { -1, -1, -1, -1, 0, 0, 0, 0 }
/* connected (tls TLS_ON: the helper started at once; STARTTLS through m->starttls later) -> 0, -1 with err */
int ml_open(struct mlink *c, struct mconn *m, const char *host, int port, int tls, char *err, int errn);
void ml_close(struct mlink *c);
/* the first line a command prints (sh -c) -> 0, -1 (it failed or printed nothing) */
int ml_passcmd(const char *cmd, char *out, int cap);
