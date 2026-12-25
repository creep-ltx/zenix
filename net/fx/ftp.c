/* SPDX-License-Identifier: GPL-2.0-only */
/* FTP, the client side (DESIGN D79 3; RFC 959, RFC 2228 and RFC 4217 for AUTH TLS, RFC 2389 FEAT, RFC 3659 MLSD and
 * SIZE, RFC 2428 EPSV), over the caller's control connection; the data connection through the caller's callbacks.
 * Passive mode only, and only the port a server names is used: the data connection goes to the control connection's
 * host (RFC 2577: no bounce). Written from the RFCs; no client's code. Every reply is untrusted: a line over
 * FTP_LINEMAX is cut (its end read and dropped), numbers are checked, listings go through fx_add's cleaning. */
#include "fx.h"

#define ISDIG(c) ((c) >= '0' && (c) <= '9')
static int lc(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int ncase(const char *a, const char *b, u32 n)
{
    for (; n; n--, a++, b++)
        if (lc((unsigned char)*a) != lc((unsigned char)*b)) return 1;
    return 0;
}

static int fail(struct ftp *f, int e, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(f->err, sizeof f->err, fmt, ap);
    va_end(ap);
    if (e == FX_ENET || e == FX_EPROTO) f->dead = 1;
    return e;
}

/* a control line (without CR LF; cut at cap - 1) -> its length, < 0 */
static int line(struct ftp *f, char *out, int cap)
{
    int n = 0;
    for (;;) {
        if (f->bp >= f->bn) {
            if (f->dead) return FX_ENET;
            int k = f->rd(f->u, f->b, sizeof f->b);
            if (k <= 0) return fail(f, FX_ENET, k == 0 ? "the server closed the connection" : "the connection is gone");
            f->bp = 0;
            f->bn = k;
        }
        char c = f->b[f->bp++];
        if (c == '\n') break;
        if (n < cap - 1) out[n++] = c;
    }
    if (n && out[n - 1] == '\r') n--;
    out[n] = 0;
    return n;
}

/* a whole reply (multi-line: "ddd-" ... "ddd ") -> its code (f->code; the first line's text in f->msg), < 0 */
static int reply(struct ftp *f)
{
    char l[FTP_LINEMAX];
    int n = line(f, l, sizeof l);
    if (n < 0) return n;
    if (f->trace) f->trace(f->u, 0, l);
    if (n < 3 || !ISDIG(l[0]) || !ISDIG(l[1]) || !ISDIG(l[2]) || (n > 3 && l[3] != ' ' && l[3] != '-'))
        return fail(f, FX_EPROTO, "the server's answer is not FTP");
    int code = (l[0] - '0') * 100 + (l[1] - '0') * 10 + (l[2] - '0');
    fx_clean(f->msg, sizeof f->msg, n > 4 ? l + 4 : "", n > 4 ? (u32)(n - 4) : 0);
    if (n > 3 && l[3] == '-') {
        char end[4] = { l[0], l[1], l[2], ' ' };
        for (int k = 0;; k++) {
            if (k > 10000) return fail(f, FX_EPROTO, "an endless answer");
            if ((n = line(f, l, sizeof l)) < 0) return n;
            if (f->trace) f->trace(f->u, 0, l);
            if (code == 211 && n > 1) {   /* FEAT's lines: " MLSD", " SIZE", ... */
                const char *p = l;
                while (*p == ' ') p++;
                if (!ncase(p, "MLSD", 4) || !ncase(p, "MLST", 4)) f->feat |= FTPF_MLSD;
                else if (!ncase(p, "SIZE", 4)) f->feat |= FTPF_SIZE;
                else if (!ncase(p, "EPSV", 4)) f->feat |= FTPF_EPSV;
                else if (!ncase(p, "UTF8", 4)) f->feat |= FTPF_UTF8;
                else if (!ncase(p, "AUTH TLS", 8)) f->feat |= FTPF_AUTH;
            }
            if (n >= 4 && !memcmp(l, end, 4)) break;
            if (n == 3 && !memcmp(l, end, 3)) break;
        }
    }
    f->code = code;
    return code;
}

static int sendl1(struct ftp *f, const char *line)
{
    char l[FX_PATHMAX + 32];
    int n = (int)strlen(line);
    if (n >= (int)sizeof l - 2) return fail(f, FX_ESRV, "a command too long");
    memcpy(l, line, (u32)n + 1);
    for (int i = 0; i < n; i++)
        if (l[i] == '\r' || l[i] == '\n') return fail(f, FX_ESRV, "a name with a line break cannot be sent");
    if (f->trace) f->trace(f->u, 1, !strncmp(l, "PASS ", 5) ? "PASS ****" : l);
    l[n++] = '\r';
    l[n++] = '\n';
    if (f->dead) return FX_ENET;
    if (f->wr(f->u, l, n) < 0) return fail(f, FX_ENET, "the connection is gone");
    return 0;
}
int ftp_cmd(struct ftp *f, const char *fmt, ...)
{
    char l[FX_PATHMAX + 32];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(l, sizeof l, fmt, ap);
    va_end(ap);
    if (n < 0 || n >= (int)sizeof l) return fail(f, FX_ESRV, "a command too long");
    int e = sendl1(f, l);
    if (e < 0) return e;
    int c;
    while ((c = reply(f)) >= 100 && c < 200) {}     /* (a preliminary reply to a command without data: ignored) */
    return c;
}
/* the reply's code as an answer: 2xx 0, else the server's words */
static int ok(struct ftp *f, int c, const char *what)
{
    if (c < 0) return c;
    if (c >= 200 && c < 300) return 0;
    snprintf(f->err, sizeof f->err, "%.50s: %d %.80s", what, c, f->msg);
    return c == 550 || c == 450 ? FX_ENOENT : c == 530 ? FX_ELOGIN : FX_ESRV;
}

int ftp_greet(struct ftp *f)
{
    f->dead = 0;
    f->bp = f->bn = 0;
    int c;
    while ((c = reply(f)) >= 100 && c < 200) {}
    if (c < 0) return c;
    if (c != 220) return fail(f, FX_ESRV, "the server is not ready: %d %s", c, f->msg);
    return 0;
}

int ftp_login(struct ftp *f, const char *user, const char *pass, int tls)
{
    int c;
    f->tls = 0;
    if (tls) {
        c = ftp_cmd(f, "AUTH TLS");
        if (c < 0) return c;
        if (c != 234) return fail(f, FX_ESRV, "the server has no TLS (AUTH TLS: %d %s)", c, f->msg);
        char e[FX_ERRMAX];
        if (f->starttls(f->u, e, sizeof e) < 0) return fail(f, FX_ENET, "%s", e);
        f->bp = f->bn = 0;
        f->tls = 1;
    }
    c = ftp_cmd(f, "USER %s", user);
    if (c == 331 || c == 332) c = ftp_cmd(f, "PASS %s", pass);
    if (c == 530 || c == 430) return fail(f, FX_ELOGIN, "%d %s", c, f->msg);
    if ((c = ok(f, c, "login")) < 0) return c;
    if (tls) {
        if ((c = ok(f, ftp_cmd(f, "PBSZ 0"), "PBSZ")) < 0) return c;
        if ((c = ok(f, ftp_cmd(f, "PROT P"), "PROT P")) < 0) return c;
        f->prot = 1;
    }
    f->feat = 0;
    c = ftp_cmd(f, "FEAT");
    if (c < 0) return c;
    if (c != 211) f->feat = 0;
    if (f->feat & FTPF_UTF8) ftp_cmd(f, "OPTS UTF8 ON");
    return ok(f, ftp_cmd(f, "TYPE I"), "TYPE I");
}

int ftp_pwd(struct ftp *f, char *out, u32 cap)
{
    int c = ftp_cmd(f, "PWD");
    if ((c = ok(f, c, "PWD")) < 0) return c;
    /* 257 "PATH" text: quotes inside doubled (RFC 959 appendix II) */
    const char *p = strchr(f->msg, '"');
    u32 n = 0;
    if (!p) return fail(f, FX_EPROTO, "PWD gave no folder");
    for (p++; *p; p++) {
        if (*p == '"') { if (p[1] == '"') p++; else break; }
        if (n + 1 >= cap) return fail(f, FX_EPROTO, "PWD's folder is too long");
        out[n++] = *p;
    }
    out[n] = 0;
    return 0;
}

int ftp_cwd(struct ftp *f, const char *dir)
{
    int c = !strcmp(dir, "..") ? ftp_cmd(f, "CDUP") : ftp_cmd(f, "CWD %s", dir);
    return ok(f, c, dir);
}
int ftp_mkdir(struct ftp *f, const char *n) { return ok(f, ftp_cmd(f, "MKD %s", n), n); }
int ftp_rmdir(struct ftp *f, const char *n) { return ok(f, ftp_cmd(f, "RMD %s", n), n); }
int ftp_remove(struct ftp *f, const char *n) { return ok(f, ftp_cmd(f, "DELE %s", n), n); }
int ftp_rename(struct ftp *f, const char *a, const char *b)
{
    int c = ftp_cmd(f, "RNFR %s", a);
    if (c < 0) return c;
    if (c != 350) return ok(f, c >= 200 && c < 300 ? 500 : c, a);
    return ok(f, ftp_cmd(f, "RNTO %s", b), b);
}
int ftp_size(struct ftp *f, const char *name, u32 *size)
{
    int c = ftp_cmd(f, "SIZE %s", name);
    if (c != 213) return ok(f, c < 0 ? c : c == 213 ? 200 : c >= 200 && c < 300 ? 500 : c, name);
    u32 v = 0;
    const char *p = f->msg;
    if (!ISDIG(*p)) return fail(f, FX_EPROTO, "SIZE gave no number");
    for (; ISDIG(*p); p++) {
        if (v > (0xFFFFFFFFu - 9) / 10) return fail(f, FX_EBIG, "a file of 4 GB or more");
        v = v * 10 + (u32)(*p - '0');
    }
    *size = v;
    return 0;
}

void ftp_quit(struct ftp *f)
{
    if (!f->dead) ftp_cmd(f, "QUIT");
    f->dead = 1;
}

/* ---- the data connection ---- */
static int num(const char **p, u32 max, u32 *v)
{
    u32 x = 0;
    if (!ISDIG(**p)) return -1;
    for (; ISDIG(**p); (*p)++) {
        x = x * 10 + (u32)(**p - '0');
        if (x > max) return -1;
    }
    *v = x;
    return 0;
}
static int passive(struct ftp *f)
{
    int c;
    u32 port = 0;
    if (!f->noepsv) {
        c = ftp_cmd(f, "EPSV");
        if (c < 0) return c;
        if (c == 229) {                 /* "... (|||PORT|)" */
            const char *p = strchr(f->msg, '(');
            if (!p || p[1] == 0 || p[2] != p[1] || p[3] != p[1]) return fail(f, FX_EPROTO, "EPSV's answer is damaged");
            char d = p[1];
            p += 4;
            if (num(&p, 65535, &port) < 0 || *p != d || !port) return fail(f, FX_EPROTO, "EPSV's answer is damaged");
            return (int)port;
        }
        f->noepsv = 1;                  /* (500, 502: an old server) */
    }
    c = ftp_cmd(f, "PASV");
    if (c < 0) return c;
    if (c != 227) return fail(f, FX_ESRV, "the server has no passive mode: %d %s", c, f->msg);
    /* "Entering Passive Mode (h1,h2,h3,h4,p1,p2)": the six numbers after the first digit run */
    const char *p = f->msg;
    while (*p && !ISDIG(*p)) p++;
    u32 v[6];
    for (int i = 0; i < 6; i++) {
        if (num(&p, 255, &v[i]) < 0) return fail(f, FX_EPROTO, "PASV's answer is damaged");
        if (i < 5) { if (*p != ',') return fail(f, FX_EPROTO, "PASV's answer is damaged"); p++; }
    }
    port = v[4] * 256 + v[5];
    if (!port) return fail(f, FX_EPROTO, "PASV gave port 0");
    return (int)port;
}

static int ftp_cmd_nowait(struct ftp *f, const char *l) { return sendl1(f, l); }

static int dcmd(struct ftp *f, const char *cmd, const char *arg)
{
    int port = passive(f);
    if (port < 0) return port;
    char e[FX_ERRMAX];
    if (f->dopen(f->u, port, e, sizeof e) < 0) return fail(f, FX_ENET, "the data connection: %s", e);
    char l[FX_PATHMAX + 16];
    if (arg) snprintf(l, sizeof l, "%s %s", cmd, arg);
    else snprintf(l, sizeof l, "%s", cmd);
    /* the command, then TLS on the data connection (the server may answer 150 before or after its handshake), then
     * the preliminary reply */
    int c = ftp_cmd_nowait(f, l);
    if (c < 0) { f->dclose(f->u, 1); return c; }
    if (f->prot && f->dtls(f->u, e, sizeof e) < 0) {
        f->dclose(f->u, 1);
        c = reply(f);                   /* (the reason, when the server refused the command) */
        if (c >= 400) return ok(f, c, arg ? arg : cmd);
        return fail(f, FX_ENET, "TLS on the data connection: %s", e);
    }
    c = reply(f);
    if (c < 0) { f->dclose(f->u, 1); return c; }
    if (c >= 100 && c < 200) return 0;
    f->dclose(f->u, 1);
    if (c >= 200 && c < 300) return fail(f, FX_EPROTO, "%s: the server ended before the data", cmd);
    return ok(f, c, arg ? arg : cmd);
}
/* after the data: the closing reply (226 or 250) */
static int dend(struct ftp *f, const char *what)
{
    int c = reply(f);
    return ok(f, c, what);
}

/* LIST or MLSD into l */
int ftp_list(struct ftp *f, struct fxlist *l)
{
    int mlsd = (f->feat & FTPF_MLSD) != 0;
    int e = dcmd(f, mlsd ? "MLSD" : "LIST", 0);
    if (e < 0) return e;
    char *b = malloc(FTP_LINEMAX + FTP_BLOCK);
    if (!b) { f->dclose(f->u, 1); reply(f); return fail(f, FX_ENOMEM, "out of memory"); }
    int n = 0, cut = 0;
    for (;;) {
        int k = f->drd(f->u, b + FTP_LINEMAX, FTP_BLOCK);
        if (k < 0) { free(b); f->dclose(f->u, 1); f->dead = 1; return fail(f, FX_ENET, "the listing was cut off"); }
        if (k == 0) break;
        for (int i = 0; i < k; i++) {
            char c = b[FTP_LINEMAX + i];
            if (c == '\n') {
                if (n && b[n - 1] == '\r') n--;
                b[n] = 0;
                if (n && !cut) {
                    int r = mlsd ? ftp_parse_mlsd(l, b) : ftp_parse_list(l, b, f->now);
                    if (r == FX_ENOMEM) { free(b); f->dclose(f->u, 1); reply(f); return fail(f, FX_ENOMEM, "out of memory"); }
                }
                n = cut = 0;
            } else if (n < FTP_LINEMAX - 1) b[n++] = c;
            else cut = 1;
        }
    }
    free(b);
    f->dclose(f->u, 0);
    return dend(f, "the listing");
}

long ftp_get(struct ftp *f, const char *name, u32 size, fx_sink sink, fx_prog prog, void *u)
{
    int e = dcmd(f, "RETR", name);
    if (e < 0) return e;
    char *b = malloc(FTP_BLOCK);
    if (!b) { f->dclose(f->u, 1); f->dead = 1; return fail(f, FX_ENOMEM, "out of memory"); }
    u32 done = 0;
    for (;;) {
        int k = f->drd(f->u, b, FTP_BLOCK);
        if (k < 0) { free(b); f->dclose(f->u, 1); f->dead = 1; return fail(f, FX_ENET, "the copy was cut off"); }
        if (k == 0) break;
        if (done > 0xFFFFFFFFu - (u32)k) { free(b); f->dclose(f->u, 1); f->dead = 1; return fail(f, FX_EBIG, "a file of 4 GB or more"); }
        if (sink(u, done, b, (u32)k) < 0) {
            free(b);
            f->dclose(f->u, 1);
            f->dead = 1;                /* (the server goes on sending: the connection is made again) */
            return fail(f, FX_ELOCAL, "the file could not be written");
        }
        done += (u32)k;
        if (prog) prog(u, done, size);
    }
    free(b);
    f->dclose(f->u, 0);
    e = dend(f, name);
    return e < 0 ? e : (long)done;
}

long ftp_put(struct ftp *f, const char *name, u32 size, fx_source src, fx_prog prog, void *u)
{
    int e = dcmd(f, "STOR", name);
    if (e < 0) return e;
    char *b = malloc(FTP_BLOCK);
    if (!b) { f->dclose(f->u, 1); f->dead = 1; return fail(f, FX_ENOMEM, "out of memory"); }
    u32 done = 0;
    for (;;) {
        int k = src(u, done, b, FTP_BLOCK);
        if (k < 0) { free(b); f->dclose(f->u, 1); f->dead = 1; return fail(f, FX_ELOCAL, "the file could not be read"); }
        if (k == 0) break;
        if (f->dwr(f->u, b, k) < 0) { free(b); f->dclose(f->u, 1); f->dead = 1; return fail(f, FX_ENET, "the copy was cut off"); }
        done += (u32)k;
        if (prog) prog(u, done, size);
    }
    free(b);
    f->dclose(f->u, 0);
    e = dend(f, name);
    return e < 0 ? e : (long)done;
}

/* ---- listings ---- */
static int month(const char *s)
{
    static const char m[] = "janfebmaraprmayjunjulaugsepoctnovdec";
    for (int i = 0; i < 12; i++)
        if (!ncase(s, m + i * 3, 3)) return i + 1;
    return 0;
}

/* "drwxr-xr-x 2 user group 4096 Dec 16 10:00 name" (owner or group may be missing; "-> target" cut from links) */
int ftp_parse_list(struct fxlist *l, const char *s, u32 now)
{
    const char *tok[12];
    int len[12], nt = 0;
    const char *p = s;
    if (!strchr("-dlcbps", s[0]) || strlen(s) < 10) return 1;   /* "total 12" and the like */
    while (*p && nt < 12) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        tok[nt] = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        len[nt] = (int)(p - tok[nt]);
        nt++;
        /* the date found: month, day, time or year; the name is the rest of the line */
        if (nt >= 4 && len[nt - 3] == 3 && month(tok[nt - 3]) && len[nt - 2] <= 2 && ISDIG(tok[nt - 2][0]) &&
            (len[nt - 1] == 4 || len[nt - 1] == 5) && ISDIG(tok[nt - 1][0]) && nt - 4 >= 1 && ISDIG(tok[nt - 4][0])) {
            while (*p == ' ') p++;
            const char *name = p;
            u32 nl = (u32)strlen(name);
            if (!nl) return 1;
            int kind = s[0] == 'd' ? FXK_DIR : s[0] == 'l' ? FXK_LINK : s[0] == '-' ? FXK_FILE : FXK_OTHER;
            if (kind == FXK_LINK) {
                const char *a = strstr(name, " -> ");
                if (a) nl = (u32)(a - name);
            }
            /* the size: the number before the month */
            const char *z = tok[nt - 4];
            u32 size = 0;
            int big = 0;
            for (int i = 0; i < len[nt - 4]; i++) {
                if (!ISDIG(z[i])) return 1;
                if (size > (0xFFFFFFFFu - 9) / 10) big = 1;
                size = size * 10 + (u32)(z[i] - '0');
            }
            int mo = month(tok[nt - 3]), day = atoi(tok[nt - 2]), year, hh = 0, mm = 0;
            const char *t = tok[nt - 1];
            u32 ny = 1970 + (u32)((now / 86400 + 0) * 400 / 146097);     /* about the year now */
            if (len[nt - 1] == 5 && t[2] == ':') {
                hh = atoi(t);
                mm = atoi(t + 3);
                year = (int)ny;
                if (fx_days(year, mo, day) * 86400u > now + 86400u * 2) year--;     /* (no year: within a year) */
            } else
                year = atoi(t);
            u32 mt = 0;
            if (year >= 1970 && year < 2106 && day >= 1 && day <= 31 && hh < 24 && mm < 60)
                mt = fx_days(year, mo, day) * 86400u + (u32)hh * 3600u + (u32)mm * 60u;
            int mode = 0;
            static const char rw[] = "rwxrwxrwx";
            for (int i = 0; i < 9 && s[1 + i]; i++)
                if (s[1 + i] == rw[i] || ((i == 2 || i == 5 || i == 8) && (s[1 + i] == 's' || s[1 + i] == 't'))) mode |= 0400 >> i;
            return fx_add(l, name, nl, size, big, mt, mode, kind);
        }
    }
    return 1;
}

/* "type=file;size=123;modify=20261216100000;perm=r; name" (facts in any case; cdir and pdir left out) */
int ftp_parse_mlsd(struct fxlist *l, const char *s)
{
    const char *sp = strchr(s, ' ');
    if (!sp || !sp[1]) return 1;
    int kind = -1, big = 0, mode = 0;
    u32 size = 0, mt = 0;
    for (const char *p = s; p < sp;) {
        const char *e = p;
        while (e < sp && *e != ';') e++;
        const char *eq = p;
        while (eq < e && *eq != '=') eq++;
        if (eq < e) {
            u32 kl = (u32)(eq - p), vl = (u32)(e - eq - 1);
            const char *v = eq + 1;
            if (kl == 4 && !ncase(p, "type", 4)) {
                if (vl == 4 && !ncase(v, "file", 4)) kind = FXK_FILE;
                else if (vl == 3 && !ncase(v, "dir", 3)) kind = FXK_DIR;
                else if ((vl == 4 && !ncase(v, "cdir", 4)) || (vl == 4 && !ncase(v, "pdir", 4))) return 1;
                else if (vl > 7 && !ncase(v, "os.unix=slink", vl < 13 ? vl : 13)) kind = FXK_LINK;
                else kind = FXK_OTHER;
            } else if (kl == 4 && !ncase(p, "size", 4)) {
                for (u32 i = 0; i < vl && ISDIG(v[i]); i++) {
                    if (size > (0xFFFFFFFFu - 9) / 10) big = 1;
                    size = size * 10 + (u32)(v[i] - '0');
                }
            } else if (kl == 6 && !ncase(p, "modify", 6) && vl >= 14) {
                int d[6] = { 0 }, ok = 1;
                static const int w[6] = { 4, 2, 2, 2, 2, 2 };
                const char *q = v;
                for (int i = 0; i < 6; i++)
                    for (int j = 0; j < w[i]; j++, q++) {
                        if (!ISDIG(*q)) ok = 0;
                        d[i] = d[i] * 10 + (*q - '0');
                    }
                if (ok && d[0] >= 1970 && d[0] < 2106 && d[1] >= 1 && d[1] <= 12 && d[2] >= 1 && d[2] <= 31 && d[3] < 24 && d[4] < 60 && d[5] < 61)
                    mt = fx_days(d[0], d[1], d[2]) * 86400u + (u32)d[3] * 3600u + (u32)d[4] * 60u + (u32)d[5];
            } else if (kl == 9 && !ncase(p, "unix.mode", 9)) {
                /* (the low 16 bits, however many digits a server sends: mode * 8 overflowed, audit 2026-12-24
                 * userland-06, found by the fuzzer) */
                for (u32 i = 0; i < vl && v[i] >= '0' && v[i] <= '7'; i++) mode = (mode * 8 + (v[i] - '0')) & 0xFFFF;
            }
        }
        p = e + 1;
    }
    if (kind < 0) kind = FXK_FILE;
    return fx_add(l, sp + 1, (u32)strlen(sp + 1), size, big, mt, mode, kind);
}
