/* SPDX-License-Identifier: GPL-2.0-only */
/* The terminal file-transfer commands' loop (DESIGN D79 4, docs/d79-transfer.md; docs/man/sftp.txt, ftp.txt): shared
 * by sftp and ftp (user/sftp.c, user/ftp.c pick the protocol and their options). OpenSSH's sftp commands: ls, cd,
 * pwd, get, put, mkdir, rmdir, rm, rename, lcd, lls, lpwd, help, quit; a progress line on a terminal; commands from
 * a file or a pipe (batch: the first that fails ends it, status 1). Questions (an unknown host key, a password) are
 * asked on /dev/tty; the keyring is looked in first (fxconn). */
#include "socket.h"
#include "fxcli.h"

static struct fxc *C;
static const char *P;                   /* the program's name */
static int batch, tty_out;

/* ---- questions on the terminal ---- */
static int tty_line(const char *prompt, char *buf, int max, int echo)
{
    int t = sys_open("/dev/tty", O_RDWR), n = 0, rc = 0;
    if (t < 0) return -1;
    sys_write(t, prompt, strlen(prompt));
    sys_ttymode(TTY_RAW | TTY_NOSIG);
    for (;;) {
        char ch;
        if (sys_read(t, &ch, 1) != 1 || ch == 3 || ch == 4) { rc = -1; break; }
        if (ch == '\r' || ch == '\n') break;
        if (ch == 8 || ch == 127) { if (n) { n--; if (echo) sys_write(t, "\b \b", 3); } }
        else if (ch == 21) n = 0;
        else if ((unsigned char)ch >= 32 && n < max - 1) { buf[n++] = ch; if (echo) sys_write(t, &ch, 1); }
    }
    sys_ttymode(0);
    buf[n] = 0;
    sys_write(t, "\r\n", 2);
    sys_close(t);
    return rc;
}
static int ask(int kind, const char *text, const char *note, char *buf, int cap)
{
    if (note) dprintf(2, "%s\n", note);
    if (kind == FXQ_HOSTKEY) {
        const char *fp = strchr(text, ' ');
        dprintf(2, "The authenticity of host '%s' can't be established.\n%sED25519 key fingerprint is %s.\n", C->host,
                !strncmp(text, "other", 5) ? "(It is known with a key of another type.)\n" : "", fp ? fp + 1 : text);
        for (;;) {
            if (tty_line("Are you sure you want to continue connecting (yes/no)? ", buf, cap, 1) < 0) return -1;
            if (!strcmp(buf, "yes") || !strcmp(buf, "no")) return 0;
            dprintf(2, "Please type 'yes' or 'no'.\n");
        }
    }
    char q[300];
    snprintf(q, sizeof q, kind == FXQ_PASSPHRASE ? "Enter the passphrase for %s: " : "%s", text);
    return tty_line(q, buf, cap, kind == FXQ_TEXT);
}
static int verbose;
static void say(const char *m) { if (verbose) dprintf(2, "%s: %s\n", P, m); }

/* ---- the progress line ---- */
static const char *bytes(u32 n, char *b)
{
    if (n < 10240) snprintf(b, 16, "%u B", n);
    else if (n < 10u << 20) snprintf(b, 16, "%u KB", n >> 10);
    else snprintf(b, 16, "%u.%u MB", n >> 20, ((n >> 10) & 1023) * 10 / 1024);
    return b;
}
static char pname[40];
static u32 pt0, plast, pdone, ptotal;
static void show(int end)
{
    u32 dt = sys_ticks() - pt0;
    char a[16], b[16];
    u32 rate = dt ? pdone / dt * 100 + pdone % dt * 100 / dt : 0;     /* (no 64-bit division in the program) */
    char pc[8] = "";
    if (ptotal) snprintf(pc, sizeof pc, "%3u%%", ptotal >= 100 ? pdone / (ptotal / 100) : pdone * 100 / ptotal);
    dprintf(1, "\r%-30.30s %4s %9s %9s/s%s", pname, pc, bytes(pdone, a), bytes(rate, b), end ? "\n" : "");
}
static void prog(u32 done, u32 total)
{
    pdone = done;
    ptotal = total;
    if (tty_out && sys_ticks() - plast >= 50) { plast = sys_ticks(); show(0); }
}
static void prog_start(const char *name)
{
    snprintf(pname, sizeof pname, "%.*s", (int)zu8fit(name, (u32)strlen(name), 30), name);
    pt0 = plast = sys_ticks();
    pdone = ptotal = 0;
}

/* ---- commands ---- */
static int fail(const char *what)
{
    dprintf(2, "%s: %s%s%s\n", P, what ? what : "", what ? ": " : "", C->err);
    return 1;
}
static char lcwd[ZPATH_MAX];
static int connected(void)
{
    if (C->up) return 1;
    if (C->err[0]) dprintf(2, "%s: connecting to %s again\n", P, C->host);
    if (fxc_open(C) < 0) { fail(C->host); return 0; }
    return 1;
}
static const char *modestr(const struct fxent *e, char *b)
{
    static const char k[] = "-dl?";
    b[0] = k[e->kind & 3];
    for (int i = 0; i < 9; i++) b[1 + i] = e->mode & (0400 >> i) ? "rwxrwxrwx"[i] : '-';
    b[10] = 0;
    return b;
}
static void when(u32 t, char *b)
{
    if (!t) { snprintf(b, 20, "                "); return; }
    struct zdt d;
    zdate(t, &d);
    snprintf(b, 20, "%04d-%02d-%02d %02d:%02d", d.year, d.mon, d.day, d.hour, d.min);
}
static void listing(struct fxlist *l, int lng, int local)
{
    int cols = sys_ttyinfo() & 0xFFFF;
    if (cols < 20 || !tty_out) cols = 80;
    if (lng || !tty_out) {
        for (int i = 0; i < l->n; i++) {
            char m[12], d[20];
            when(l->e[i].mtime, d);
            if (lng) oprintf("%s %10u %s %s%s\n", modestr(&l->e[i], m), l->e[i].size, d, fx_name(l, i), l->e[i].kind == FXK_DIR ? "/" : "");
            else oprintf("%s%s\n", fx_name(l, i), l->e[i].kind == FXK_DIR ? "/" : "");
        }
    } else {
        int w = 1;
        for (int i = 0; i < l->n; i++) {
            int k = zu8cols(fx_name(l, i), (u32)strlen(fx_name(l, i))) + 2 + (l->e[i].kind == FXK_DIR);
            if (k > w) w = k;
        }
        int per = cols / w < 1 ? 1 : cols / w, rows = (l->n + per - 1) / per;
        for (int r = 0; r < rows; r++) {
            for (int k = 0; k < per; k++) {
                int i = k * rows + r;
                if (i >= l->n) break;
                char n[FX_NAMEMAX + 2];
                snprintf(n, sizeof n, "%s%s", fx_name(l, i), l->e[i].kind == FXK_DIR ? "/" : "");
                oputs(n);
                if (k + 1 < per && (k + 1) * rows + r < l->n)
                    for (int s = zu8cols(n, (u32)strlen(n)); s < w; s++) oputc(' ');
            }
            oputc('\n');
        }
    }
    if (l->dropped) oprintf("(%d name%s with unusual characters not shown)\n", l->dropped, l->dropped == 1 ? "" : "s");
    if (l->full) oprintf("(only the first %d entries)\n", l->n);
    (void)local;
    oflush();
}
static int c_ls(int argc, char **argv)
{
    int lng = 0, a = 1;
    if (a < argc && !strcmp(argv[a], "-l")) { lng = 1; a++; }
    if (!connected()) return 1;
    char keep[FX_PATHMAX];
    if (a < argc) {
        snprintf(keep, sizeof keep, "%s", C->cwd);
        if (fxc_cd(C, argv[a]) < 0) return fail(argv[a]);
    }
    struct fxlist l;
    memset(&l, 0, sizeof l);
    int r = fxc_list(C, &l);
    if (a < argc && C->up) {
        if (C->proto == FXP_SFTP) memcpy(C->cwd, keep, sizeof keep);
        else fxc_cd(C, keep);
    }
    if (r < 0) { fx_free(&l); return fail(0); }
    listing(&l, lng, 0);
    fx_free(&l);
    return 0;
}
static int c_lls(int argc, char **argv)
{
    int lng = 0, a = 1;
    if (a < argc && !strcmp(argv[a], "-l")) { lng = 1; a++; }
    const char *d = a < argc ? argv[a] : ".";
    char **names;
    struct ustat *st;
    int e = 0, n = dir_list_stat(d, &names, &st, &e);
    if (n < 0) { dprintf(2, "%s: %s: %s\n", P, d, zwhy("cannot read")); return 1; }
    struct fxlist l;
    memset(&l, 0, sizeof l);
    for (int i = 0; i < n; i++) {
        struct ustat s2;
        struct ustat *s = st && st[i].mode ? &st[i] : 0;
        if (!s) { char *p = path_join(d, names[i]); if (p && sys_stat(p, &s2) == 0) s = &s2; free(p); }
        int t = s ? (int)(s->mode & 0170000) : 0;
        fx_add(&l, names[i], (u32)strlen(names[i]), s ? s->size : 0, 0, s ? s->mtime : 0, s ? (int)s->mode : 0,
               t == 0040000 ? FXK_DIR : t == 0120000 ? FXK_LINK : FXK_FILE);
    }
    dir_free(names, n);
    free(st);
    fx_sort(&l, FXS_NAME, 0);
    listing(&l, lng, 1);
    fx_free(&l);
    return 0;
}
static int c_get(int argc, char **argv)
{
    if (argc < 2 || argc > 3) { dprintf(2, "usage: get REMOTE [LOCAL]\n"); return 1; }
    if (!connected()) return 1;
    const char *rn = argv[1], *base = fx_base(rn);
    u32 size;
    int dir;
    if (fxc_size(C, rn, &size, &dir) < 0) return fail(rn);
    if (dir) { dprintf(2, "%s: %s: a folder (get copies files)\n", P, rn); return 1; }
    char local[ZPATH_MAX];
    if (argc == 3) {
        struct ustat st;
        if (sys_stat(argv[2], &st) == 0 && (st.mode & 0170000) == 0040000) {
            if (fx_badname(base) || snprintf(local, sizeof local, "%s/%s", argv[2], base) >= (int)sizeof local) { dprintf(2, "%s: %s: not a plain name\n", P, rn); return 1; }
        } else snprintf(local, sizeof local, "%s", argv[2]);
    } else {
        if (fx_badname(base)) { dprintf(2, "%s: %s: not a plain name\n", P, rn); return 1; }
        snprintf(local, sizeof local, "%s", base);
    }
    if (!batch || tty_out) dprintf(1, "Fetching %s to %s\n", rn, local);
    prog_start(base);
    ptotal = size;
    long r = fxc_get(C, rn, local, size);
    if (r < 0) { if (tty_out) dprintf(1, "\n"); return fail(rn); }
    pdone = (u32)r;
    if (tty_out) show(1);
    return 0;
}
static int c_put(int argc, char **argv)
{
    if (argc < 2 || argc > 3) { dprintf(2, "usage: put LOCAL [REMOTE]\n"); return 1; }
    if (!connected()) return 1;
    const char *base = fx_base(argv[1]);
    char rn[FX_PATHMAX];
    if (argc == 3) snprintf(rn, sizeof rn, "%s", argv[2]);
    else snprintf(rn, sizeof rn, "%s", base);
    if (!rn[0]) { dprintf(2, "%s: %s: not a file name\n", P, argv[1]); return 1; }
    if (argc == 3) {                    /* put FILE DIR: into the folder */
        u32 sz;
        int dir = 0;
        if (fxc_size(C, rn, &sz, &dir) == 0 && dir) {
            char t[FX_PATHMAX];
            if (fx_join(t, sizeof t, rn, base) < 0) { dprintf(2, "%s: %s: too long\n", P, rn); return 1; }
            memcpy(rn, t, sizeof t);
        }
        C->err[0] = 0;
    }
    if (!batch || tty_out) dprintf(1, "Uploading %s to %s\n", argv[1], rn);
    prog_start(base);
    long r = fxc_put(C, argv[1], rn);
    if (r < 0) { if (tty_out) dprintf(1, "\n"); return fail(argv[1]); }
    pdone = (u32)r;
    if (tty_out) show(1);
    return 0;
}

static const char helptext[] =
    "Commands (names with spaces in double quotes):\n"
    "  ls [-l] [DIR]           the server's folder        lls [-l] [DIR]  a local folder\n"
    "  cd DIR                  the server's folder        lcd DIR         the local folder\n"
    "  pwd                     where on the server        lpwd            where here\n"
    "  get REMOTE [LOCAL]      fetch a file               put LOCAL [REMOTE]  send a file\n"
    "  mkdir DIR, rmdir DIR, rm FILE, rename OLD NEW      on the server\n"
    "  help, ?                 this                       quit, bye, exit\n";

static int run(int argc, char **argv)
{
    const char *c = argv[0];
    if (!strcmp(c, "quit") || !strcmp(c, "bye") || !strcmp(c, "exit")) return -1;
    if (!strcmp(c, "help") || !strcmp(c, "?")) { dprintf(1, "%s", helptext); return 0; }
    if (!strcmp(c, "ls") || !strcmp(c, "dir")) return c_ls(argc, argv);
    if (!strcmp(c, "lls")) return c_lls(argc, argv);
    if (!strcmp(c, "get")) return c_get(argc, argv);
    if (!strcmp(c, "put")) return c_put(argc, argv);
    if (!strcmp(c, "lpwd")) { if (!sys_getcwd(lcwd, sizeof lcwd)) oprintf("Local folder: %s\n", lcwd); oflush(); return 0; }
    if (!strcmp(c, "lcd")) {
        const char *d = argc > 1 ? argv[1] : getenv("HOME");
        if (!d || sys_chdir(d) < 0) { dprintf(2, "%s: %s: %s\n", P, d ? d : "", zwhy("cannot go there")); return 1; }
        return 0;
    }
    if (!connected()) return 1;
    if (!strcmp(c, "pwd")) { oprintf("Remote folder: %s\n", C->cwd); oflush(); return 0; }
    if (argc != (strcmp(c, "rename") ? 2 : 3) && strcmp(c, "cd")) { dprintf(2, "%s: %s: wrong number of names (help)\n", P, c); return 1; }
    if (!strcmp(c, "cd")) return fxc_cd(C, argc > 1 ? argv[1] : "/") < 0 ? fail(0) : 0;
    if (!strcmp(c, "mkdir")) return fxc_mkdir(C, argv[1]) < 0 ? fail(0) : 0;
    if (!strcmp(c, "rmdir")) return fxc_rmdir(C, argv[1]) < 0 ? fail(0) : 0;
    if (!strcmp(c, "rm") || !strcmp(c, "delete")) return fxc_rm(C, argv[1]) < 0 ? fail(0) : 0;
    if (!strcmp(c, "rename")) return fxc_rename(C, argv[1], argv[2]) < 0 ? fail(0) : 0;
    dprintf(2, "%s: %s: no such command (help lists them)\n", P, c);
    return 1;
}

/* a line into words: spaces apart, "double quotes" keep spaces, \" and \\ inside them -> the count */
static int words(char *l, char **w, int max)
{
    int n = 0;
    char *o = l;
    for (char *p = l; *p;) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        if (n == max) return -1;
        w[n++] = o;
        int q = 0;
        for (; *p && (q || (*p != ' ' && *p != '\t')); p++) {
            if (*p == '"') { q = !q; continue; }
            if (q && *p == '\\' && (p[1] == '"' || p[1] == '\\')) p++;
            *o++ = *p;
        }
        if (q) return -2;
        if (*p) p++;
        *o++ = 0;
    }
    return n;
}

int fxcli_run(struct fxc *c, const char *name, const char *dir, const char *bfile, int v)
{
    C = c;
    P = name;
    verbose = v;
    c->ask = ask;
    c->say = say;
    c->prog = prog;
    tty_out = sys_isatty(1);
    int in = 0;
    if (bfile) {
        batch = 1;
        if (strcmp(bfile, "-") && (in = sys_open(bfile, O_RDONLY)) < 0) {
            dprintf(2, "%s: %s: %s\n", P, bfile, zwhy("cannot read"));
            return 1;
        }
    } else batch = !sys_isatty(0);
    signal(SIGPIPE, SIG_IGN);
    dprintf(batch && !tty_out ? 2 : 1, "Connecting to %s...\n", c->host);
    if (fxc_open(c) < 0) { fail(c->host); return 1; }
    if (!batch || tty_out) dprintf(1, "Connected to %s.\n", c->host);
    if (dir && dir[0] && fxc_cd(c, dir[0] == '~' && dir[1] == '/' ? dir + 2 : dir) < 0) { fail(dir); fxc_close(c, 0); return 1; }
    struct rd r;
    rd_init(&r, in);
    char *line = 0;
    u32 cap = 0;
    int st = 0;
    for (;;) {
        if (!batch) dprintf(1, "%s> ", P);
        int n = rd_getline(&r, &line, &cap);
        if (n < 0) { if (!batch) dprintf(1, "\n"); break; }
        char *w[8];
        char *l = line;
        while (*l == ' ' || *l == '\t') l++;
        if (!*l || *l == '#') continue;
        int soft = *l == '-';           /* (OpenSSH's batch: a failure of "-cmd" does not stop it) */
        if (soft) l++;
        if (batch) dprintf(1, "%s> %s\n", P, line);
        int k = words(l, w, 8);
        if (k <= 0) { dprintf(2, "%s: %s\n", P, k == -2 ? "a quote is not closed" : "too many names"); if (batch && !soft) { st = 1; break; } continue; }
        int e = run(k, w);
        if (e < 0) break;
        if (e && batch && !soft) { st = 1; break; }
    }
    free(line);
    fxc_close(c, 0);
    return st;
}
