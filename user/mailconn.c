/* SPDX-License-Identifier: GPL-2.0-only */
/* The e-mail programs' connection (DESIGN D59 4, D77 2; mailconn.h): moved out of mail.c so that mail and zenith-mail
 * share one copy. A socket from zconnect (the one connect helper and its time limit), or the TLS helper over it: mail
 * starts /lib/tls/tlspipe HOST PORT with the socket as its descriptor 2, reads its first line ("ok", "ok clock DATE",
 * "info TEXT"..., "error TEXT") and talks through two pipes. Waiting goes through the caller's wait hook (zenith-mail
 * keeps drawing its window meanwhile; Esc there cancels). */
#include "socket.h"
#include "mailconn.h"

#define TLSPIPE "/lib/tls/tlspipe"
#define TLS_SECS 240                    /* the helper's first line (a handshake on a 68020 takes up to a minute) */
#define READ_SECS 120                   /* a server's answer */

static void sayf(struct mlink *c, const char *fmt, ...)
{
    if (!c->say) return;
    char m[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m, sizeof m, fmt, ap);
    va_end(ap);
    c->say(m);
}

static int waitfd(struct mlink *c, int fd, int out, int ms)
{
    if (c->wait) return c->wait(fd, out, ms);
    struct pollfd p = { fd, out ? POLLOUT : POLLIN, 0 };
    return poll(&p, 1, ms) > 0;
}

static int c_rd(void *u, char *b, int n)
{
    struct mlink *c = u;
    for (;;) {
        int r = waitfd(c, c->rfd, 0, READ_SECS * 1000);
        if (r < 0) return -EINTR;
        if (r == 0) return -ETIMEDOUT;
        int k = c->pid > 0 ? sys_read(c->rfd, b, (u32)n) : recv(c->rfd, b, (u32)n, 0);
        if (k < 0 && c->pid <= 0 && zerrno == EAGAIN) continue;
        return k < 0 ? -1 : k;
    }
}

static int c_wr(void *u, const char *b, int n)
{
    struct mlink *c = u;
    while (n > 0) {
        int k = c->pid > 0 ? sys_write(c->wfd, b, (u32)n) : send(c->wfd, b, (u32)n, MSG_NOSIGNAL);
        if (k < 0 && c->pid <= 0 && zerrno == EAGAIN) {
            int r = waitfd(c, c->wfd, 1, READ_SECS * 1000);
            if (r < 0) return -EINTR;
            if (r == 0) return -ETIMEDOUT;
            continue;
        }
        if (k <= 0) return -1;
        b += k;
        n -= k;
    }
    return 0;
}

void ml_close(struct mlink *c)
{
    if (c->sock >= 0) sys_close(c->sock);
    if (c->rfd >= 0 && c->rfd != c->sock) sys_close(c->rfd);
    if (c->wfd >= 0 && c->wfd != c->sock && c->wfd != c->rfd) sys_close(c->wfd);
    c->sock = c->rfd = c->wfd = -1;
    if (c->pid > 0) {                   /* its input closed: close_notify, the end; else ended after 2 s */
        int st = -2;
        for (u32 t0 = sys_ticks(); (st = sys_waitnb(c->pid)) == -2 && sys_ticks() - t0 < 200;)
            sys_sleep(5);
        if (st == -2) {
            sys_kill(c->pid);
            sys_wait(c->pid);
        }
    }
    c->pid = -1;
}

/* the TLS helper over the connected socket */
static int c_tls(void *u, char *err, int errn)
{
    struct mlink *c = u;
    int in[2] = { -1, -1 }, out[2] = { -1, -1 };
    if (sys_pipe(in) < 0 || sys_pipe(out) < 0) {
        snprintf(err, (u32)errn, "no pipes for TLS: %s", zwhy("failed"));
        if (in[0] >= 0) { sys_close(in[0]); sys_close(in[1]); }
        return -1;
    }
    char ps[8], *argv[4];
    snprintf(ps, sizeof ps, "%d", c->port);
    argv[0] = "tlspipe"; argv[1] = (char *)c->host; argv[2] = ps; argv[3] = 0;
    int io[3] = { in[0], out[1], c->sock };
    int pid = sys_spawn(TLSPIPE, argv, io);
    sys_close(in[0]);
    sys_close(out[1]);
    sys_close(c->sock);                 /* the helper has it now */
    c->sock = -1;
    c->wfd = in[1];
    c->rfd = out[0];
    if (pid < 0) {
        snprintf(err, (u32)errn, "cannot start %s: %s (the package tls)", TLSPIPE, zstrerror(pid) ? zstrerror(pid) : "failed");
        return -1;
    }
    c->pid = pid;
    sayf(c, "TLS with %s (on a 68020 this takes up to a minute)", c->host);
    char l[160];
    for (;;) {
        int n = 0;
        for (;;) {
            unsigned char ch;
            int r = waitfd(c, c->rfd, 0, TLS_SECS * 1000);
            if (r < 0) { snprintf(err, (u32)errn, "cancelled"); return -1; }
            if (r == 0 || sys_read(c->rfd, &ch, 1) != 1) {
                snprintf(err, (u32)errn, "TLS: no answer from %s", c->host);
                return -1;
            }
            if (ch == '\n') break;
            if (n < (int)sizeof l - 1) l[n++] = (char)ch;
        }
        l[n] = 0;
        if (!strncmp(l, "info ", 5)) { sayf(c, "%s", l + 5); continue; }
        if (!strncmp(l, "ok", 2)) {
            if (!strncmp(l, "ok clock ", 9))
                sayf(c, "the clock is not set: certificate dates checked only against %s", l + 9);
            return 0;
        }
        snprintf(err, (u32)errn, "%s", !strncmp(l, "error ", 6) ? l + 6 : "the TLS helper failed");
        return -1;
    }
}

int ml_open(struct mlink *c, struct mconn *m, const char *host, int port, int tls, char *err, int errn)
{
    const char *w;
    memset(m, 0, sizeof *m);
    m->u = c;
    m->rd = c_rd;
    m->wr = c_wr;
    m->starttls = c_tls;
    c->host = host;
    c->port = port;
    sayf(c, "connecting to %s port %d", host, port);
    if (c->wait) {                      /* the caller's loop meanwhile (the name is still looked up at once) */
        int fd = zconnect_begin(host, port, ZC_NONBLOCK, &w), r = 0;
        for (u32 t0 = sys_ticks(); fd >= 0 && (r = zconnect_end(fd, 0, &w)) == 0;) {
            int left = ZCONNECT_MS - (int)(sys_ticks() - t0) * 10;
            int k = left > 0 ? c->wait(fd, 1, left) : 0;
            if (k < 0) { sys_close(fd); fd = -EINTR; w = "cancelled"; break; }
            if (k == 0) { r = zconnect_end(fd, 0, &w); if (r == 0) { sys_close(fd); fd = -ETIMEDOUT; w = "connection timed out"; } break; }
        }
        c->sock = fd < 0 ? fd : r < 0 ? r : fd;
    } else
        c->sock = zconnect(host, port, ZC_NONBLOCK, &w);
    if (c->sock < 0) {                  /* the one connection helper (socket.h) */
        snprintf(err, (u32)errn, "%s port %d: %s", host, port, w);
        c->sock = -1;
        ml_close(c);
        return -1;
    }
    c->rfd = c->wfd = c->sock;
    c->pid = -1;
    if (tls == TLS_ON && c_tls(c, err, errn) < 0) {
        ml_close(c);
        return -1;
    }
    return 0;
}

int ml_passcmd(const char *cmd, char *out, int cap)
{
    int p[2];
    if (sys_pipe(p) < 0) return -1;
    char *argv[4] = { "sh", "-c", (char *)cmd, 0 };
    int io[3] = { 0, p[1], 2 };
    int pid = sys_spawn("/bin/sh", argv, io);
    sys_close(p[1]);
    if (pid < 0) { sys_close(p[0]); return -1; }
    int n = 0, k;
    while (n < cap - 1 && (k = sys_read(p[0], out + n, (u32)(cap - 1 - n))) > 0) n += k;
    char sink[64];
    while (sys_read(p[0], sink, sizeof sink) > 0) {}
    sys_close(p[0]);
    int st = sys_wait(pid);
    out[n] = 0;
    char *e = strchr(out, '\n');
    if (e) *e = 0;
    return st == 0 && out[0] ? 0 : -1;
}
