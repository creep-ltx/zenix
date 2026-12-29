/* SPDX-License-Identifier: GPL-2.0-only */
/* The file-transfer programs' connection (DESIGN D79 2-3, docs/d79-transfer.md; fxconn.h). SFTP: /bin/ssh -Z -s HOST
 * sftp on two pipes (ssh's lines before the session: info, hostkey, password, passphrase, kbd, then ok or error),
 * net/fx/sftp.c over them. FTP: mailconn's links (the one connect helper, the TLS helper for FTPS's control and data
 * connections), net/fx/ftp.c over them. Waiting goes through the caller's wait hook (zenith-transfer keeps drawing;
 * Esc cancels), writes into a pipe go in pieces of 1 KB so that the wait sees the window between them. */
#include "socket.h"
#include "fxconn.h"
#include "zkr.h"

/* the terminal programs carry one protocol each (fxconn-s.uo: -DFXC_FTP=0, fxconn-f.uo: -DFXC_SFTP=0): the other's
 * calls are dead code the compiler drops, and with them the other core */
#ifndef FXC_SFTP
#define FXC_SFTP 1
#endif
#ifndef FXC_FTP
#define FXC_FTP 1
#endif
#define IS_SFTP(c) (FXC_SFTP && (!FXC_FTP || (c)->proto == FXP_SFTP))

#define SSH "/bin/ssh"
#define SSH_SECS 300                    /* ssh's next line before the session (a key exchange on a 68020) */
#define DATA_SECS 120                   /* a server's next bytes */
#define PIECE 1024

static void sayf(struct fxc *c, const char *fmt, ...)
{
    if (!c->say) return;
    char m[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m, sizeof m, fmt, ap);
    va_end(ap);
    c->say(m);
}
static int waitfd(struct fxc *c, int fd, int out, int ms)
{
    if (c->wait) return c->wait(fd, out, ms);
    struct pollfd p = { fd, out ? POLLOUT : POLLIN, 0 };
    return poll(&p, 1, ms) > 0;
}
static void wipe(void *p, u32 n) { volatile char *v = p; while (n--) *v++ = 0; }
static int err(struct fxc *c, int e, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c->err, sizeof c->err, fmt, ap);
    va_end(ap);
    return e;
}

void fxc_init(struct fxc *c)
{
    memset(c, 0, sizeof *c);
    c->pid = c->rfd = c->wfd = c->lfd = -1;
    struct mlink z = MLINK_INIT;
    c->ctl = c->dat = z;
}
const char *fxc_svc(const struct fxc *c) { return c->proto == FXP_SFTP ? "sftp" : "ftp"; }

int fxc_parse(struct fxc *c, const char *a, char *dir, int cap)
{
    if (!strncmp(a, "sftp://", 7)) { c->proto = FXP_SFTP; a += 7; }
    else if (!strncmp(a, "ftps://", 7)) { c->proto = FXP_FTPS; a += 7; }
    else if (!strncmp(a, "ftp://", 6)) { c->proto = FXP_FTP; a += 6; }
    else if (strstr(a, "://")) return -1;
    const char *at = strrchr(a, '@');
    if (at) {
        if ((u32)(at - a) >= sizeof c->user || at == a) return -1;
        memcpy(c->user, a, (u32)(at - a));
        c->user[at - a] = 0;
        a = at + 1;
    }
    const char *e = a;
    while (*e && *e != ':' && *e != '/') e++;
    if (e == a || (u32)(e - a) >= sizeof c->host) return -1;
    memcpy(c->host, a, (u32)(e - a));
    c->host[e - a] = 0;
    dir[0] = 0;
    if (*e == ':') {                    /* a port (digits) or, as scp's USER@HOST:DIR, a folder */
        const char *p = e + 1;
        int port = 0;
        while (*p >= '0' && *p <= '9' && port < 70000) port = port * 10 + (*p++ - '0');
        if (p > e + 1 && (!*p || *p == '/')) {
            if (port < 1 || port > 65535) return -1;
            c->port = port;
            e = p;
        } else e++;
    }
    if (*e) {
        if ((int)strlen(e) >= cap) return -1;
        snprintf(dir, (u32)cap, "%s", e[0] == '/' && e[1] == '~' ? e + 1 : e);  /* "/~/x": the home's x */
    }
    for (const char *p = c->host; *p; p++)
        if (*p <= ' ' || *p == '\'' || *p == '"') return -1;
    return 0;
}

/* ---- passwords: the keyring, then asked ---- */
static const char *kuser(struct fxc *c)
{
    if (c->user[0]) return c->user;
    const char *u = getenv("USER");
    return u && *u ? u : "root";
}
/* the n-th password question of this login (n 0: the first) into pw -> 0, -1 not answered */
static int password(struct fxc *c, int n, const char *prompt)
{
    if (n == 0 && !c->typed) {
        int r = zkr_get(fxc_svc(c), kuser(c), c->host, c->pw, sizeof c->pw);
        if (r > 0) { c->pw_src = 1; sayf(c, "the password from the keyring"); return 0; }
    }
    const char *note = n == 0 ? 0 : c->pw_src == 1 ? "The saved password was refused." : "The password was refused.";
    wipe(c->pw, sizeof c->pw);
    c->pw_src = 0;
    if (!c->ask || c->ask(FXQ_PASSWORD, prompt, note, c->pw, sizeof c->pw) < 0) return -1;
    c->pw_src = 2;
    return 0;
}
static void logged_in(struct fxc *c)
{
    if (c->pw_src == 2 && c->remember) {
        int r = zkr_put(fxc_svc(c), kuser(c), c->host, c->pw);
        sayf(c, r < 0 ? "the password could not be kept in the keyring: %s" : "the password is kept in the keyring",
             r < 0 ? zkr_why(r) : "");
    }
    wipe(c->pw, sizeof c->pw);
    c->pw_src = 0;
}

/* ---- SFTP through ssh ---- */
static int p_rd(void *u, char *b, int n)
{
    struct fxc *c = u;
    int r = waitfd(c, c->rfd, 0, DATA_SECS * 1000);
    if (r < 0) return -EINTR;
    if (r == 0) return -ETIMEDOUT;
    return sys_read(c->rfd, b, (u32)n);
}
static int p_wr(void *u, const char *b, int n)
{
    struct fxc *c = u;
    while (n > 0) {
        int r = waitfd(c, c->wfd, 1, DATA_SECS * 1000);
        if (r <= 0) return r < 0 ? -EINTR : -ETIMEDOUT;
        int k = sys_write(c->wfd, b, (u32)(n > PIECE ? PIECE : n));
        if (k <= 0) return -EPIPE;
        b += k;
        n -= k;
    }
    return 0;
}
/* one of ssh's lines before the session -> its length, < 0 */
static int ssh_line(struct fxc *c, char *l, int cap)
{
    int n = 0;
    for (;;) {
        int r = waitfd(c, c->rfd, 0, SSH_SECS * 1000);
        if (r < 0) return err(c, -EINTR, "cancelled");
        char ch;
        if (r == 0) return err(c, -ETIMEDOUT, "ssh did not answer");
        if (sys_read(c->rfd, &ch, 1) != 1) return err(c, -EPIPE, n ? "ssh ended" : "ssh ended without a word (is the package ssh there?)");
        if (ch == '\n') break;
        if (n < cap - 1) l[n++] = ch;
    }
    l[n] = 0;
    return n;
}
static int answer(struct fxc *c, const char *a)
{
    int n = (int)strlen(a);
    if (n > 200) n = 200;
    char b[202];
    memcpy(b, a, (u32)n);
    b[n] = '\n';
    int r = p_wr(c, b, n + 1);
    wipe(b, sizeof b);
    return r;
}
static int sftp_open(struct fxc *c)
{
    int in[2] = { -1, -1 }, out[2] = { -1, -1 };
    if (sys_pipe(in) < 0 || sys_pipe(out) < 0) {
        if (in[0] >= 0) { sys_close(in[0]); sys_close(in[1]); }
        return err(c, -EMFILE, "no pipes for ssh: %s", zwhy("failed"));
    }
    char ps[8], *argv[14];
    int a = 0;
    argv[a++] = "ssh"; argv[a++] = "-Z"; argv[a++] = "-s";
    if (c->port) { snprintf(ps, sizeof ps, "%d", c->port); argv[a++] = "-p"; argv[a++] = ps; }
    if (c->user[0]) { argv[a++] = "-l"; argv[a++] = c->user; }
    if (c->keyfile) { argv[a++] = "-i"; argv[a++] = (char *)c->keyfile; }
    if (c->verbose) argv[a++] = "-v";
    argv[a++] = c->host; argv[a++] = "sftp"; argv[a] = 0;
    int io[3] = { in[0], out[1], 2 };
    int pid = sys_spawn(SSH, argv, io);
    sys_close(in[0]);
    sys_close(out[1]);
    c->wfd = in[1];
    c->rfd = out[0];
    if (pid < 0) return err(c, pid, "cannot start %s: %s (the package ssh)", SSH, zstrerror(pid) ? zstrerror(pid) : "failed");
    c->pid = pid;
    int npw = 0;
    char l[400], buf[160];
    for (;;) {
        int n = ssh_line(c, l, sizeof l);
        if (n < 0) return n;
        if (!strncmp(l, "info ", 5)) { sayf(c, "%s", l + 5); continue; }
        if (!strcmp(l, "ok")) break;
        if (!strncmp(l, "error ", 6)) return err(c, -EACCES, "%s", l + 6);
        int e = 0;
        if (!strncmp(l, "hostkey ", 8)) {
            e = c->ask && c->ask(FXQ_HOSTKEY, l + 8, 0, buf, sizeof buf) == 0 && !strcmp(buf, "yes") ? answer(c, "yes") : answer(c, "no");
        } else if (!strncmp(l, "password ", 9) || !strncmp(l, "kbd 0 ", 6)) {
            const char *pr = l[0] == 'p' ? l + 9 : l + 6;
            e = password(c, npw++, pr) < 0 ? answer(c, "") : answer(c, c->pw);
        } else if (!strncmp(l, "passphrase ", 11)) {
            e = c->ask && c->ask(FXQ_PASSPHRASE, l + 11, 0, buf, sizeof buf) == 0 ? answer(c, buf) : answer(c, "");
        } else if (!strncmp(l, "kbd 1 ", 6)) {
            e = c->ask && c->ask(FXQ_TEXT, l + 6, 0, buf, sizeof buf) == 0 ? answer(c, buf) : answer(c, "");
        } else
            return err(c, -EIO, "ssh said: %.100s", l);
        wipe(buf, sizeof buf);
        if (e < 0) return err(c, e, e == -EINTR ? "cancelled" : "ssh ended");
    }
    sayf(c, "starting SFTP");
    memset(&c->s, 0, sizeof c->s);
    c->s.u = c;
    c->s.rd = p_rd;
    c->s.wr = p_wr;
    int e = sftp_init(&c->s);
    if (e < 0) return err(c, e, "%s", c->s.err);
    if ((e = sftp_realpath(&c->s, ".", c->cwd, sizeof c->cwd)) < 0) return err(c, e, "%s", c->s.err);
    return 0;
}

/* ---- FTP through mailconn's links ---- */
static int c_rd(void *u, char *b, int n) { struct fxc *c = u; return c->mc->rd(c->mc->u, b, n); }
static int c_wr(void *u, const char *b, int n) { struct fxc *c = u; return c->mc->wr(c->mc->u, b, n); }
static int c_tls(void *u, char *e, int en) { struct fxc *c = u; return c->mc->starttls(c->mc->u, e, en); }
static int d_open(void *u, int port, char *e, int en)
{
    struct fxc *c = u;
    ml_close(&c->dat);
    c->dat.say = 0;
    c->dat.wait = c->wait;
    if (!c->md && !(c->md = malloc(sizeof *c->md))) { snprintf(e, (u32)en, "out of memory"); return -1; }
    return ml_open(&c->dat, c->md, c->host, port, 0, e, en);
}
static int d_tls(void *u, char *e, int en) { struct fxc *c = u; return c->md->starttls(c->md->u, e, en); }
static int d_rd(void *u, char *b, int n) { struct fxc *c = u; return c->md->rd(c->md->u, b, n); }
static int d_wr(void *u, const char *b, int n)
{
    struct fxc *c = u;
    while (n > 0) {                     /* (pieces: the TLS helper's pipe blocks a whole write) */
        int k = n > PIECE ? PIECE : n;
        if (c->dat.pid > 0) {
            int r = waitfd(c, c->dat.wfd, 1, DATA_SECS * 1000);
            if (r <= 0) return -1;
        }
        if (c->md->wr(c->md->u, b, k) < 0) return -1;
        b += k;
        n -= k;
    }
    return 0;
}
static void d_close(void *u, int abort) { struct fxc *c = u; (void)abort; ml_close(&c->dat); }
static void trace(void *u, int out, const char *l) { (void)u; dprintf(2, "ftp: %s %s\n", out ? ">" : "<", l); }

static int ftp_open(struct fxc *c)
{
    char e[200];
    if (!c->mc && !(c->mc = malloc(sizeof *c->mc))) return err(c, -ENOMEM, "out of memory");
    c->ctl.say = c->say;
    c->ctl.wait = c->wait;
    if (ml_open(&c->ctl, c->mc, c->host, c->port ? c->port : 21, 0, e, sizeof e) < 0) return err(c, -ECONNREFUSED, "%s", e);
    memset(&c->f, 0, sizeof c->f);
    c->f.u = c;
    c->f.rd = c_rd; c->f.wr = c_wr; c->f.starttls = c_tls;
    c->f.dopen = d_open; c->f.dtls = d_tls; c->f.drd = d_rd; c->f.dwr = d_wr; c->f.dclose = d_close;
    if (c->verbose) c->f.trace = trace;
    c->f.now = (u32)sys_time();
    int r = ftp_greet(&c->f);
    if (r < 0) return err(c, r, "%s", c->f.err);
    int anon = !c->user[0] || !strcmp(c->user, "anonymous") || !strcmp(c->user, "ftp");
    for (int n = 0;; n++) {
        if (anon) snprintf(c->pw, sizeof c->pw, "guest@");
        else {
            char q[200];
            snprintf(q, sizeof q, "%s@%s's password: ", c->user, c->host);
            if (password(c, n, q) < 0) return err(c, -EACCES, "no password: not logged in");
        }
        if (c->proto == FXP_FTPS) sayf(c, "TLS with %s (on a 68020 this takes up to a minute)", c->host);
        else sayf(c, "logging in to %s", c->host);
        r = ftp_login(&c->f, anon ? "anonymous" : c->user, c->pw, c->proto == FXP_FTPS);
        if (r != FX_ELOGIN || anon || n >= 2) break;
        /* refused: the server may end the connection after a wrong password; made again */
        ml_close(&c->ctl);
        if (ml_open(&c->ctl, c->mc, c->host, c->port ? c->port : 21, 0, e, sizeof e) < 0) return err(c, -ECONNREFUSED, "%s", e);
        memset(c->f.b, 0, sizeof c->f.b);
        c->f.bp = c->f.bn = c->f.dead = 0;
        if ((r = ftp_greet(&c->f)) < 0) return err(c, r, "%s", c->f.err);
    }
    if (r < 0) { wipe(c->pw, sizeof c->pw); return err(c, r, "%s", c->f.err); }
    if ((r = ftp_pwd(&c->f, c->cwd, sizeof c->cwd)) < 0) return err(c, r, "%s", c->f.err);
    return 0;
}

int fxc_open(struct fxc *c)
{
    char keep[FX_PATHMAX];
    snprintf(keep, sizeof keep, "%s", c->up ? c->cwd : "");
    fxc_close(c, 1);
    c->err[0] = 0;
    int r = IS_SFTP(c) ? sftp_open(c) : ftp_open(c);
    if (r < 0) {
        wipe(c->pw, sizeof c->pw);
        fxc_close(c, 1);
        return r;
    }
    logged_in(c);
    c->up = 1;
    if (keep[0] && strcmp(keep, c->cwd)) fxc_cd(c, keep);    /* (made again: back to where it was) */
    return 0;
}

void fxc_close(struct fxc *c, int hard)
{
    if (IS_SFTP(c)) {
        sftp_free(&c->s);
        if (c->wfd >= 0) sys_close(c->wfd);
        if (c->rfd >= 0) sys_close(c->rfd);
        c->wfd = c->rfd = -1;
        if (c->pid > 0) {               /* its input closed: ssh ends the session; else ended after 2 s */
            int st = -2;
            for (u32 t0 = sys_ticks(); !hard && (st = sys_waitnb(c->pid)) == -2 && sys_ticks() - t0 < 200;)
                sys_sleep(5);
            if (st == -2) { sys_kill(c->pid); sys_wait(c->pid); }
        }
        c->pid = -1;
    } else {
        if (!hard && c->up && !c->f.dead) ftp_quit(&c->f);
        ml_close(&c->dat);
        ml_close(&c->ctl);
    }
    c->up = 0;
}

/* a dead connection after a failure: closed (made again at the next fxc_open) */
static int done(struct fxc *c, int r, const char *what)
{
    if (r >= 0) return r;
    int dead = IS_SFTP(c) ? c->s.dead : c->f.dead;
    const char *e = IS_SFTP(c) ? c->s.err : c->f.err;
    if (r == -EINTR || (dead && (!strcmp(e, "the connection is gone")))) e = "the connection was lost";
    err(c, r, "%s%s%s", what ? what : "", what ? ": " : "", e);
    if (dead) fxc_close(c, 1);
    return r;
}

static int rpath(struct fxc *c, const char *name, char *out)
{
    if (fx_join(out, FX_PATHMAX, c->cwd, name) < 0) return err(c, FX_ESRV, "%s: the path is too long", name);
    return 0;
}

int fxc_cd(struct fxc *c, const char *dir)
{
    if (!c->up) return err(c, FX_ENET, "not connected");
    if (IS_SFTP(c)) {
        char p[FX_PATHMAX], np[FX_PATHMAX];
        if (rpath(c, dir, p) < 0) return FX_ESRV;
        int r = sftp_realpath(&c->s, p, np, sizeof np);
        if (r < 0) return done(c, r, dir);
        struct fxent e;
        if ((r = sftp_stat(&c->s, np, &e)) < 0) return done(c, r, dir);
        if (e.kind != FXK_DIR) return err(c, FX_ESRV, "%s: not a folder", dir);
        memcpy(c->cwd, np, sizeof np);
        return 0;
    }
    int r = ftp_cwd(&c->f, dir);
    if (r < 0) return done(c, r, 0);
    r = ftp_pwd(&c->f, c->cwd, sizeof c->cwd);
    return done(c, r, 0);
}

int fxc_list(struct fxc *c, struct fxlist *l)
{
    if (!c->up) return err(c, FX_ENET, "not connected");
    int r = IS_SFTP(c) ? sftp_list(&c->s, c->cwd, l) : ftp_list(&c->f, l);
    if (r >= 0) fx_sort(l, FXS_NAME, 0);
    return done(c, r, 0);
}

int fxc_size(struct fxc *c, const char *name, u32 *size, int *isdir)
{
    if (!c->up) return err(c, FX_ENET, "not connected");
    *isdir = 0;
    *size = 0;
    if (IS_SFTP(c)) {
        char p[FX_PATHMAX];
        struct fxent e;
        if (rpath(c, name, p) < 0) return FX_ESRV;
        int r = sftp_stat(&c->s, p, &e);
        if (r < 0) return done(c, r, name);
        if (e.big) return err(c, FX_EBIG, "%s: a file of 4 GB or more", name);
        *size = e.size;
        *isdir = e.kind == FXK_DIR;
        return 0;
    }
    int r = ftp_size(&c->f, name, size);
    if (r == FX_ENOENT || r == FX_ESRV) {      /* a folder has no SIZE: CWD tells */
        char keep[FX_ERRMAX];
        memcpy(keep, c->f.err, sizeof keep);
        if (ftp_cwd(&c->f, name) == 0) { *isdir = 1; ftp_cwd(&c->f, c->cwd); return 0; }
        memcpy(c->f.err, keep, sizeof keep);
        r = r == FX_ENOENT ? r : 0;     /* (a server without SIZE: the size unknown) */
    }
    return done(c, r, 0);
}

/* ---- the local file ---- */
static int l_sink(void *u, u32 off, const char *b, u32 n)
{
    struct fxc *c = u;
    if (off != c->lpos && sys_lseek(c->lfd, (int)off, 0) < 0) return -1;
    int k = sys_write(c->lfd, b, n);
    if (k != (int)n) return -1;
    c->lpos = off + n;
    return 0;
}
static int l_src(void *u, u32 off, char *b, u32 n)
{
    struct fxc *c = u;
    if (off != c->lpos && sys_lseek(c->lfd, (int)off, 0) < 0) return -1;
    int k = sys_read(c->lfd, b, n);
    if (k > 0) c->lpos = off + (u32)k;
    return k;
}
static void l_prog(void *u, u32 done, u32 total) { struct fxc *c = u; if (c->prog) c->prog(done, total); }

long fxc_get(struct fxc *c, const char *name, const char *local, u32 size)
{
    if (!c->up) return err(c, FX_ENET, "not connected");
    c->lfd = sys_open(local, O_WRONLY | O_CREAT | O_TRUNC);
    if (c->lfd < 0) return err(c, FX_ELOCAL, "%s: %s", local, zwhy("cannot write"));
    c->lpos = 0;
    long r;
    if (IS_SFTP(c)) {
        char p[FX_PATHMAX];
        if (rpath(c, name, p) < 0) { sys_close(c->lfd); c->lfd = -1; sys_unlink(local); return FX_ESRV; }
        r = sftp_get(&c->s, p, size, l_sink, l_prog, c);
    } else
        r = ftp_get(&c->f, name, size, l_sink, l_prog, c);
    int ce = sys_close(c->lfd);
    c->lfd = -1;
    if (r >= 0 && ce < 0) r = err(c, FX_ELOCAL, "%s: %s", local, zwhy("cannot write"));
    if (r < 0) {
        sys_unlink(local);              /* (half a file is worse than none) */
        if (ce < 0) return r;
        return done(c, (int)r, name);
    }
    return r;
}

long fxc_put(struct fxc *c, const char *local, const char *name)
{
    if (!c->up) return err(c, FX_ENET, "not connected");
    struct ustat st;
    c->lfd = sys_open(local, O_RDONLY);
    if (c->lfd < 0) return err(c, FX_ELOCAL, "%s: %s", local, zwhy("cannot read"));
    if (sys_fstat(c->lfd, &st) < 0 || (st.mode & 0170000) != 0100000) {
        sys_close(c->lfd);
        c->lfd = -1;
        return err(c, FX_ELOCAL, "%s: not a plain file", local);
    }
    c->lpos = 0;
    long r;
    char p[FX_PATHMAX];
    if (IS_SFTP(c)) {
        if (rpath(c, name, p) < 0) { sys_close(c->lfd); c->lfd = -1; return FX_ESRV; }
        r = sftp_put(&c->s, p, st.size, l_src, l_prog, c);
    } else
        r = ftp_put(&c->f, name, st.size, l_src, l_prog, c);
    sys_close(c->lfd);
    c->lfd = -1;
    if (r < 0 && r != FX_ESRV && r != FX_ENOENT) {      /* cut off: the half-made remote file goes (if it can) */
        int was = c->up;
        done(c, (int)r, name);
        char keep[sizeof c->err];
        memcpy(keep, c->err, sizeof keep);
        if (was && c->up) { if (IS_SFTP(c)) sftp_remove(&c->s, p); else ftp_remove(&c->f, name); }
        memcpy(c->err, keep, sizeof keep);
        return r;
    }
    return done(c, (int)r, name);
}

int fxc_mkdir(struct fxc *c, const char *name)
{
    char p[FX_PATHMAX];
    if (!c->up) return err(c, FX_ENET, "not connected");
    if (!IS_SFTP(c)) return done(c, ftp_mkdir(&c->f, name), 0);
    return rpath(c, name, p) < 0 ? FX_ESRV : done(c, sftp_mkdir(&c->s, p), name);
}
int fxc_rmdir(struct fxc *c, const char *name)
{
    char p[FX_PATHMAX];
    if (!c->up) return err(c, FX_ENET, "not connected");
    if (!IS_SFTP(c)) return done(c, ftp_rmdir(&c->f, name), 0);
    return rpath(c, name, p) < 0 ? FX_ESRV : done(c, sftp_rmdir(&c->s, p), name);
}
int fxc_rm(struct fxc *c, const char *name)
{
    char p[FX_PATHMAX];
    if (!c->up) return err(c, FX_ENET, "not connected");
    if (!IS_SFTP(c)) return done(c, ftp_remove(&c->f, name), 0);
    return rpath(c, name, p) < 0 ? FX_ESRV : done(c, sftp_remove(&c->s, p), name);
}
int fxc_rename(struct fxc *c, const char *from, const char *to)
{
    char p[FX_PATHMAX], q[FX_PATHMAX];
    if (!c->up) return err(c, FX_ENET, "not connected");
    if (!IS_SFTP(c)) return done(c, ftp_rename(&c->f, from, to), 0);
    if (rpath(c, from, p) < 0 || rpath(c, to, q) < 0) return FX_ESRV;
    return done(c, sftp_rename(&c->s, p, q), from);
}
