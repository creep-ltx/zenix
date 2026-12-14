/* SPDX-License-Identifier: GPL-2.0-only */
/* A command and its output (zrun.h; DESIGN D71 3). */
#include "zrun.h"

static int spawn(char *const *argv, int *out, int *in)
{
    int po[2], pi[2] = { -1, -1 };
    if (sys_pipe(po) < 0)
        return -EMFILE;
    if (in && sys_pipe(pi) < 0) {
        sys_close(po[0]);
        sys_close(po[1]);
        return -EMFILE;
    }
    int nul = in ? -1 : sys_open("/dev/null", O_RDONLY);
    int stdio[3] = { in ? pi[0] : nul, po[1], po[1] };
    int pid = sys_spawn(argv[0], argv, stdio);
    sys_close(po[1]);
    if (in) sys_close(pi[0]);
    if (nul >= 0) sys_close(nul);
    if (pid < 0) {
        sys_close(po[0]);
        if (in) sys_close(pi[1]);
        return pid;
    }
    *out = po[0];
    if (in) *in = pi[1];
    return pid;
}
char *zrun_read(char *const *argv, u32 max, u32 *len, int *status)
{
    int out, pid = spawn(argv, &out, 0);
    *len = 0;
    if (pid < 0) {
        *status = pid;
        return 0;
    }
    u32 cap = 4096, n = 0;
    char *b = malloc(cap + 1);
    int r;
    while (b && (r = sys_read(out, b + n, cap - n)) > 0) {
        n += (u32)r;
        if (n == cap) {
            if (cap >= max) break;      /* (the rest read and dropped below: the child never blocks) */
            u32 nc = cap * 2 > max ? max : cap * 2;
            char *nb = realloc(b, nc + 1);
            if (!nb) break;
            b = nb;
            cap = nc;
        }
    }
    char sink[256];
    while (sys_read(out, sink, sizeof sink) > 0)
        ;
    sys_close(out);
    *status = sys_wait(pid);
    if (b) b[n] = 0;
    *len = n;
    return b;
}

int zrun_open(char *const *argv, int *fd) { return spawn(argv, fd, 0); }
int zrun_close(int pid, int fd)
{
    char sink[256];
    while (sys_read(fd, sink, sizeof sink) > 0)
        ;
    sys_close(fd);
    return sys_wait(pid);
}
int zrun_full(int fd, void *buf, u32 n)  /* exactly n bytes -> 0, -1 (the end came first) */
{
    char *b = buf;
    while (n) {
        int r = sys_read(fd, b, n);
        if (r <= 0) return -1;
        b += r;
        n -= (u32)r;
    }
    return 0;
}
int zrun_readinto(char *const *argv, void *buf, u32 cap, u32 *len, int *status)
{
    int out, pid = spawn(argv, &out, 0), r;
    *len = 0;
    if (pid < 0) return *status = pid;
    char *b = buf, sink[256];
    while (*len < cap && (r = sys_read(out, b + *len, cap - *len)) > 0) *len += (u32)r;
    while (sys_read(out, sink, sizeof sink) > 0)
        ;
    sys_close(out);
    *status = sys_wait(pid);
    return 0;
}
int zrun_start(struct zrun *r, char *const *argv)
{
    void (*cb)(struct zrun *, const char *) = r->on_line;
    memset(r, 0, sizeof *r);
    r->on_line = cb;
    r->out = r->in = -1;
    int pid = spawn(argv, &r->out, &r->in);
    if (pid < 0) {
        r->done = 1;
        r->status = pid;
        return pid;
    }
    r->pid = pid;
    return 0;
}
static void line_end(struct zrun *r)
{
    r->line[r->n] = 0;
    if (r->on_line) r->on_line(r, r->line);
    r->n = 0;
    r->asked = 0;
}
int zrun_poll(struct zrun *r)
{
    if (r->done || r->out < 0)
        return 0;
    int any = 0;
    for (int k = 0; k < 16; k++) {
        struct pollfd pf = { r->out, POLLIN, 0 };
        if (sys_evwait(&pf, 1, 0) <= 0)
            break;
        char b[256];
        int got = sys_read(r->out, b, sizeof b);
        if (got <= 0) {                 /* the end: the last line, its status */
            if (r->n) line_end(r);
            sys_close(r->out);
            r->out = -1;
            if (r->in >= 0) { sys_close(r->in); r->in = -1; }
            r->status = sys_wait(r->pid);
            r->done = 1;
            return 1;
        }
        any = 1;
        for (int i = 0; i < got; i++) {
            if (b[i] == '\n') { line_end(r); continue; }
            if (b[i] == '\r') continue;
            if (r->n < (int)sizeof r->line - 1) r->line[r->n++] = b[i];
        }
        r->line[r->n] = 0;
        if (r->n && !strncmp(r->line, "[sudo] password for ", 20) && r->line[r->n - 1] == ' ' && r->line[r->n - 2] == ':')
            r->asked = 1;               /* (sudo's question: no newline after it) */
    }
    return any;
}
void zrun_answer(struct zrun *r, const char *secret)
{
    if (r->in < 0) return;
    sys_write(r->in, secret, (u32)strlen(secret));
    sys_write(r->in, "\n", 1);
    r->asked = 0;
    r->n = 0;
}
void zrun_stop(struct zrun *r)
{
    if (r->done || r->pid <= 0) return;
    sys_killsig(r->pid, SIGTERM);
    if (r->out >= 0) sys_close(r->out);
    if (r->in >= 0) sys_close(r->in);
    r->out = r->in = -1;
    r->status = sys_wait(r->pid);
    r->done = 1;
}
char *const *zrun_root(char *const *argv)
{
    static char *av[24];
    int k = 0;
    if (sys_getuid() != 0) av[k++] = "/bin/sudo";
    for (int i = 0; argv[i] && k < 23; i++) av[k++] = argv[i];
    av[k] = 0;
    return av;
}
