/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenix's helpers, one source for libz and the C library's libzenix (user/zshare.h, zenix.h): paths and directories
 * (every directory walker uses these, so that no walker keeps a name array or a path buffer on its 16 KB stack: a
 * recursive walk takes one level per directory, and there is no guard below the stack), the resolver of realpath, the
 * colour rule (DESIGN D14) and the translation of basic regular expressions. */
#include "zshare.h"

/* realpath's resolver (realpath(1), wasabid): one pass at a time, no recursion; no printf (wasabid has none) */
int zrealpath(const char *in, char *out, zs_size cap)
{
    char path[512], acc[ZPATH_MAX], tgt[ZPATH_MAX + 1], next[512];  /* a target of 255 bytes plus a path of 255 */
    int links = 0;
    acc[0] = 0;
    if (in[0] != '/' && sys_getcwd(acc, sizeof acc) < 0) strcpy(acc, "/");
    if (!strcmp(acc, "/")) acc[0] = 0;
    u32 il = strlen(in);
    if (il >= sizeof path) return -1;
    memcpy(path, in, il + 1);
    char *p = path;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        char *e = p; while (*e && *e != '/') e++;
        char save = *e; *e = 0;
        if (!strcmp(p, ".")) { }
        else if (!strcmp(p, "..")) { char *sl = strrchr(acc, '/'); if (sl) *sl = 0; }
        else {
            u32 l = strlen(acc); if (l + strlen(p) + 2 >= sizeof acc) return -1;
            acc[l] = '/'; strcpy(acc + l + 1, p);
            struct ustat st;
            if (sys_lstat(acc[0] ? acc : "/", &st) == 0 && (st.mode & S_IFMT) == S_IFLNK) {
                if (++links > 40) return -1;
                int n = sys_readlink(acc, tgt, sizeof tgt - 1); if (n < 0) return -1;
                if (n == (int)sizeof tgt - 1) return -1;    /* a longer target (F15): "cannot resolve", never a prefix */
                tgt[n] = 0;
                *strrchr(acc, '/') = 0;                     /* the directory part, then the link text relative to it */
                *e = save;
                u32 el = strlen(e);
                if ((u32)n + el >= sizeof next) return -1;
                memcpy(next, tgt, (u32)n);
                memcpy(next + n, e, el + 1);
                strcpy(path, next);
                if (tgt[0] == '/') acc[0] = 0;              /* an absolute target starts again from / */
                p = path;
                continue;
            }
        }
        *e = save; p = e;
    }
    const char *r = acc[0] ? acc : "/";
    if (strlen(r) >= cap) return -1;
    strcpy(out, r);
    return 0;
}

/* "dir/name" in a new malloc'd string (no double slash). NULL when it would be longer than a system call takes
 * (zerrno 36, "path too long") or there is no memory (zerrno 12): the caller reports it, nothing is cut. */
char *path_join(const char *dir, const char *name)
{
    u32 dl = strlen(dir), nl = strlen(name);
    u32 slash = dl && dir[dl - 1] != '/';
    if (dl + slash + nl > ZPATH_MAX - 1) { zerrno = ENAMETOOLONG; return 0; }
    char *p = malloc(dl + slash + nl + 1);
    if (!p) { zerrno = ENOMEM; return 0; }
    memcpy(p, dir, dl);
    if (slash) p[dl] = '/';
    memcpy(p + dl + slash, name, nl + 1);
    return p;
}

/* DESIGN D49 8: is PATH the file open on FD (the same device and inode, links followed as an open follows them)?
 * Opening it with O_TRUNC would empty that file (cp a a, mv across a link onto its own mount). One lookup: the open
 * file is asked by its descriptor. A kernel before D49 gives no device (0 in both): then the inode, size, time and
 * mode together (two empty files of two new volumes may look alike: refused, nothing lost) */
int same_file(int fd, const char *path)
{
    struct ustat2 x, y;
    if (sys_fstat2(fd, &x) < 0 || sys_stat2(path, &y) < 0 || x.ino != y.ino || x.dev != y.dev) return 0;
    return x.dev || (x.size == y.size && x.mtime == y.mtime && x.mode == y.mode);
}

#pragma GCC push_options
#pragma GCC optimize("Os")              /* (cold enough: about 40 records a call) */
/* DESIGN D49: a directory read in batches. One malloc: the descriptor, the state, a 2 KB buffer of records (about 42
 * short names a call). The first SYS_readdirs answering -ENOSYS (an older kernel, a server without FS_READDIRS) puts the
 * directory in the old mode for good: one SYS_readdir a record, made into a udirx (no UDX_STAT, next 0) */
#define ZDIR_BUF 2048
#define ZDIR_MOUNTS 7                   /* NMOUNT 8 (kernel/kernel.h) less the root */
struct zdir { int fd; unsigned char old, end, mnts, nmn; unsigned short len, pos; int err; char mn[ZDIR_MOUNTS][48]; char buf[ZDIR_BUF]; };
/* D49 4.2: the last names of the mount points (read once a listing, when a record first has a stat): such a name's
 * record keeps the stat of the directory underneath, its lstat is the mounted root's. By text, as the kernel picks
 * mounts; a name that only looks like one loses its stat too, which costs that name one lstat */
static __attribute__((noinline)) void zdir_unmount(struct zdir *d, struct udirx *x)
{
    if (!d->mnts) {
        struct umountinfo u;
        d->mnts = 1;
        for (u32 i = 1; d->nmn < ZDIR_MOUNTS && sys_mountinfo(i, &u) >= 0; i++) {
            u.path[sizeof u.path - 1] = 0;
            const char *l = strrchr(u.path, '/');
            strcpy(d->mn[d->nmn++], l ? l + 1 : u.path);
        }
    }
    for (int i = 0; i < d->nmn; i++)
        if (!strcmp(d->mn[i], x->name)) { x->flags = 0; memset(&x->st, 0, sizeof x->st); }
}
struct zdir *zdir_open(const char *path)
{
    int fd = sys_open(path, O_RDONLY);
    if (fd < 0) return 0;
    struct zdir *d = malloc(sizeof *d);
    if (!d) { sys_close(fd); zerrno = ENOMEM; return 0; }
    d->fd = fd; d->old = d->end = d->mnts = d->nmn = 0; d->len = d->pos = 0; d->err = 0;
    return d;
}
static __attribute__((noinline)) int zdir_fill(struct zdir *d)
{
    int r = -ENOSYS;
    d->pos = d->len = 0;
    if (!d->old && (r = sys_readdirs(d->fd, d->buf, sizeof d->buf)) == -ENOSYS) d->old = 1;
    if (d->old) {
        struct udirent u;
        if ((r = sys_readdir(d->fd, &u)) > 0) {
            u.name[sizeof u.name - 1] = 0;
            u32 used = 0;
            udirx_put(d->buf, sizeof d->buf, &used, u.name, u.ino, u.type, 0);   /* (an empty name: skipped by zdir_next) */
            r = (int)used;
        }
    }
    if (r > (int)sizeof d->buf) r = -EIO;
    if (r <= 0) { d->end = 1; d->err = r < 0 ? -r : 0; return 0; }
    d->len = (unsigned short)r;
    return 1;
}
/* the next record, NULL at the end or on an error (zdir_err); a record the server got wrong ends the reading, -EIO */
const struct udirx *zdir_next(struct zdir *d)
{
    for (;;) {
        if (d->end || (d->pos >= d->len && !zdir_fill(d))) return 0;
        struct udirx *x = (struct udirx *)(d->buf + d->pos);
        u32 st = udirx_step(x, (u32)(d->len - d->pos));
        if (!st) { d->end = 1; d->err = EIO; return 0; }   /* cannot step over it: the rest of this answer is lost */
        d->pos = (unsigned short)(d->pos + st);
        if (!udirx_named(x)) continue;                  /* a name no program can use: skipped, the rest still listed */
        if (x->flags & UDX_STAT) zdir_unmount(d, x);
        return x;
    }
}
int zdir_err(const struct zdir *d) { return d->err; }
int zdir_fd(const struct zdir *d) { return d->fd; }
void zdir_rewind(struct zdir *d) { d->end = 0; d->len = d->pos = 0; d->err = 0; }   /* after the descriptor is back at 0 */
void zdir_close(struct zdir *d) { if (d) { sys_close(d->fd); free(d); } }

/* The names in a directory, without "." and "..", in the order the filesystem gives them: *names is a malloc'd
 * array (as long as needed, NULL-terminated) of malloc'd strings, given back with dir_free. Returns the count, or
 * -1 when the directory cannot be opened (zerrno from the system call) or memory runs out (zerrno 12); *names is
 * then NULL and nothing is left allocated. If reading fails part way (a damaged disk), *err is that error and the
 * names read so far are returned: what can be seen is seen. Without a failure *err is 0. */
static int dir_list_x(const char *path, char ***names, struct ustat **stats, int *err)
{
    *names = 0;
    *err = 0;
    if (stats) *stats = 0;
    struct zdir *d = zdir_open(path);
    if (!d) return -1;
    char **v = 0; struct ustat *sv = 0; int n = 0, cap = 0; const struct udirx *x;
    while ((x = zdir_next(d))) {
        if (x->name[0] == '.' && (!x->name[1] || (x->name[1] == '.' && !x->name[2]))) continue;
        if (n + 1 >= cap) {
            int nc = cap ? cap * 2 : 32;
            char **nv = realloc(v, (u32)nc * sizeof *nv);
            if (!nv) goto oom;
            v = nv;
            if (stats) {
                struct ustat *ns = realloc(sv, (u32)nc * sizeof *ns);
                if (!ns) goto oom;
                sv = ns;
            }
            cap = nc;
        }
        if (!(v[n] = strdup(x->name))) goto oom;
        if (stats) {
            if (x->flags & UDX_STAT) memcpy(&sv[n], &x->st, sizeof sv[n]);
            else memset(&sv[n], 0, sizeof sv[n]);         /* mode 0: not given (a real file's mode never is 0) */
        }
        n++;
    }
    int e = zdir_err(d);
    if (e && e != ENOTDIR) *err = e;                  /* (not a directory: no names, as it always was) */
    zdir_close(d);
    if (!v && !(v = malloc(sizeof *v))) { free(sv); zerrno = ENOMEM; return -1; }
    v[n] = 0;
    *names = v;
    if (stats) *stats = sv;
    return n;
oom:
    zdir_close(d);
    dir_free(v, n);
    free(sv);
    zerrno = ENOMEM;
    return -1;
}
int dir_list_some(const char *path, char ***names, int *err) { return dir_list_x(path, names, 0, err); }
/* DESIGN D49: dir_list_some and each name's lstat where the directory's server gave it (*stats malloc'd, one a name,
 * NULL when there are none; freed by the caller; mode 0 where it was not given: ask lstat) */
int dir_list_stat(const char *path, char ***names, struct ustat **stats, int *err) { return dir_list_x(path, names, stats, err); }
#pragma GCC pop_options
/* dir_list_some for those who go on to act on the names (copy, remove, archive): all of them, or -1 */
int dir_list(const char *path, char ***names)
{
    int e, n = dir_list_some(path, names, &e);
    if (n >= 0 && e) {
        dir_free(*names, n);
        *names = 0;
        zerrno = e;
        return -1;
    }
    return n;
}
void dir_free(char **names, int n)
{
    if (!names) return;
    for (int i = 0; i < n; i++) free(names[i]);
    free(names);
}

/* A program by name, as the shell finds it: a name with a slash as it is, else the first PATH directory (default /bin)
 * that has a regular file of that name. 1 and the path in out, or 0 (not found, or longer than max). */
int path_find(const char *name, char *out, zs_size max)
{
    struct ustat st;
    if (strchr(name, '/')) {
        if (strlen(name) >= max) return 0;
        strcpy(out, name);
        return sys_stat(out, &st) == 0 && (st.mode & S_IFMT) == S_IFREG;
    }
    const char *p = getenv("PATH");
    if (!p) p = "/bin";
    u32 nl = strlen(name);
    while (*p) {
        const char *e = p; while (*e && *e != ':') e++;
        u32 l = (u32)(e - p);
        if (l + nl + 2 <= max) {
            memcpy(out, p, l);
            if (!l) out[l++] = '.';
            if (out[l - 1] != '/') out[l++] = '/';
            memcpy(out + l, name, nl + 1);
            if (sys_stat(out, &st) == 0 && (st.mode & S_IFMT) == S_IFREG) return 1;
        }
        p = *e ? e + 1 : e;
    }
    return 0;
}

/* Colours (DESIGN D14): `auto` means colour when fd is a terminal, TERM is set and not "dumb", and NO_COLOR is not set
 * to something (no-color.org) - one rule for every program */
int color_rule(int fd, const char *term, const char *no_color)
{
    return sys_isatty(fd) == 1 && term && *term && strcmp(term, "dumb") && !(no_color && *no_color);
}
int color_auto(int fd) { return color_rule(fd, getenv("TERM"), getenv("NO_COLOR")); }
int color_arg(const char *arg, int bare)
{
    const char *w;
    if (!strncmp(arg, "--colour", 8)) w = arg + 8;
    else if (!strncmp(arg, "--color", 7)) w = arg + 7;
    else return -1;
    if (!*w) return bare;
    if (*w++ != '=') return -1;
    if (!strcmp(w, "always") || !strcmp(w, "yes") || !strcmp(w, "force")) return 1;
    if (!strcmp(w, "never") || !strcmp(w, "no") || !strcmp(w, "none")) return 0;
    if (!strcmp(w, "auto") || !strcmp(w, "tty") || !strcmp(w, "if-tty")) return 2;
    return -2;
}

/* DESIGN D64: the one table of colours. NAME's value from ZENIX_COLORS (NAME=VALUE items, ':' between them), else
 * /etc/colors (NAME VALUE lines, '#' comments; its first 1 KB, read at each call), else def; a value is digits and ';', at most
 * 15 (anything else is passed over: no other escape can come from outside). The bytes that turn it on, ESC [ VALUE m,
 * go to out (ZC_MAX bytes); returns their length, 0 for an empty value (no colour). Cold code: once per name. */
static __attribute__((optimize("Os"))) int zc_look(const char *s, const char *name, const char **val)
{
    u32 nl = strlen(name);
    while (s && *s) {
        while (*s == ' ' || *s == '\t') s++;                   /* an item's start */
        if (!strncmp(s, name, nl) && (s[nl] == '=' || s[nl] == ' ' || s[nl] == '\t')) {
            const char *v = s + nl + 1;
            while (*v == ' ' || *v == '\t') v++;
            int n = 0;
            while ((v[n] >= '0' && v[n] <= '9') || v[n] == ';') n++;
            char e = v[n];
            if (n <= 15 && (!e || e == ':' || e == '\n' || e == '\r' || e == ' ' || e == '\t' || e == '#')) { *val = v; return n; }
        } else if (!strncmp(s, name, nl) && (!s[nl] || s[nl] == ':' || s[nl] == '\n' || s[nl] == '\r')) return 0;
        for (int c = *s == '#'; *s && *s != '\n' && (c || *s != ':'); s++) c |= *s == '#';   /* to the item's end */
        if (*s) s++;
    }
    return -1;
}
__attribute__((optimize("Os"), noinline)) int zcolor_from(const char *zc, const char *name, const char *def, char *out)
{
    const char *v = def;
    int n = zc_look(zc, name, &v);
    if (n < 0) {
        char etc[1025];                                 /* (on the stack: no static memory in every shell) */
        int fd = sys_open("/etc/colors", O_RDONLY), r = fd >= 0 ? sys_read(fd, etc, 1024) : 0;
        if (fd >= 0) sys_close(fd);
        if (r == 1024) while (r > 0 && etc[r - 1] != '\n') r--;   /* a line cut by the 1 KB is not read */
        etc[r > 0 ? r : 0] = 0;
        n = zc_look(etc, name, &v);
        if (n > 0) { memcpy(out + 2, v, (u32)n); v = out + 2; }   /* (the value outlives etc: kept in out) */
    }
    if (n < 0) n = (int)strlen(v = def);
    out[0] = 0;
    if (!n) return 0;
    out[0] = 27; out[1] = '['; memmove(out + 2, v, (u32)n); out[n + 2] = 'm'; out[n + 3] = 0;
    return n + 3;
}
int zcolor(const char *name, const char *def, char *out) { return zcolor_from(getenv("ZENIX_COLORS"), name, def, out); }

/* a basic regular expression (sed, expr :, the C library's regcomp without REG_EXTENDED) in the extended syntax
 * regex.c speaks: malloc'd, 0 when out of memory */
char *zs_bre_to_ere(const char *s)
{
    char *out = malloc(strlen(s) * 2 + 2), *o = out; int in_br = 0;
    if (!out) return 0;
    while (*s) {
        if (in_br) { *o++ = *s; if (*s == ']') in_br = 0; s++; continue; }
        if (*s == '[') { in_br = 1; *o++ = *s++; if (*s == '^') *o++ = *s++; if (*s == ']') *o++ = *s++; continue; }
        if (*s == '\\' && s[1]) {
            char c = s[1];
            if (c == '(' || c == ')' || c == '{' || c == '}' || c == '|' || c == '+' || c == '?') { *o++ = c; s += 2; continue; }
            *o++ = '\\'; *o++ = c; s += 2; continue;
        }
        if (*s == '(' || *s == ')' || *s == '{' || *s == '}' || *s == '|' || *s == '+' || *s == '?') { *o++ = '\\'; *o++ = *s++; continue; }
        *o++ = *s++;
    }
    *o = 0; return out;
}

/* ---- the one-system helpers (docs/audit-2026-11-23-one-system.md section 3; OS-20, OS-35, OS-36) ---- */
#include "../kernel/version.h"

/* the command line: every program calls zopt first in main. --help (as the first argument) writes the usage to the
 * output and ends with 0; --version writes "NAME VERSION" (the system's version) and ends with 0. zusage writes the
 * usage to the error stream and ends with 2; zbadopt writes "NAME: unknown option OPT" before it. Cold code, -Os and
 * no formatter: about 0.5 KB in a program that takes all of them. */
#define ZCOLD __attribute__((optimize("Os"), noinline))
#ifdef ZENIX_LIBC
#define zo_exit exit                    /* the C library's: its streams flushed */
#else
#define zo_exit _zexit                  /* libz's: the buffered output flushed */
#endif
static char **zo_argv;
static ZCOLD void zo_put(int fd, const char *s) { sys_write(fd, s, strlen(s)); }
ZCOLD const char *zprogname(void)
{
    const char *n = zo_argv && zo_argv[0] ? zo_argv[0] : "", *p = n;
    for (; *p; p++)
        if (*p == '/') n = p + 1;
    return n;
}
ZCOLD void zopt(int argc, char **argv, const char *usage)
{
    zo_argv = argv;
    if (argc < 2) return;
    if (!strcmp(argv[1], "--help")) { zo_put(1, usage); zo_exit(0); }
    if (!strcmp(argv[1], "--version")) { zo_put(1, zprogname()); zo_put(1, " " ZENIX_SERIES "\n"); zo_exit(0); }
}
/* DESIGN D64: argv's --color[=WHEN] (color_arg; bare: what --color alone means) into *mode (0 never, 1 always, 2 auto):
 * 1 when it was that option, 0 when not; an unknown WHEN ends the program (status 2) with "NAME: invalid argument for
 * --color: ARG (always, never or auto)". zcolor_on(mode): colour now (auto: color_auto on the output). */
ZCOLD int zcoloropt(const char *arg, int bare, int *mode)
{
    int m = color_arg(arg, bare);
    if (m == -2) {
        zo_put(2, zprogname()); zo_put(2, ": invalid argument for --color: "); zo_put(2, arg);
        zo_put(2, " (always, never or auto)\n"); zo_exit(2);
    }
    if (m < 0) return 0;
    *mode = m;
    return 1;
}
ZCOLD int zcolor_on(int mode) { return mode == 2 ? color_auto(1) : mode; }
ZCOLD void zusage(const char *usage)
{
    zo_put(2, usage);
    zo_exit(2);
}
ZCOLD void zbadopt(const char *opt, const char *usage)
{
    zo_put(2, zprogname());
    zo_put(2, ": unknown option ");
    zo_put(2, opt);
    zo_put(2, "\n");
    zusage(usage);
}
ZCOLD void zbadch(int c, const char *usage)
{
    char o[3] = { '-', (char)c, 0 };
    zbadopt(o, usage);
}

/* a program that takes no arguments at all: zopt, then any argument refused (an option: unknown; a word: the usage) */
ZCOLD void znoargs(int argc, char **argv, const char *usage)
{
    zopt(argc, argv, usage);
    if (argc > 1) {
        if (argv[1][0] == '-' && argv[1][1]) zbadopt(argv[1], usage);
        zusage(usage);
    }
}

/* a program without options: zopt, then an option refused and "--" skipped; *argv and *argc moved so that (*argv)[1]
 * is the first operand */
ZCOLD void zoperands(int *argc, char ***argv, const char *usage)
{
    zopt(*argc, *argv, usage);
    int i = 1;
    while (zisopt(*argc, *argv, &i, usage)) zbadopt((*argv)[i], usage);
    *argc -= i - 1;
    *argv += i - 1;
}

/* a hand-written option loop's test, "for (; zisopt(argc, argv, &i, USAGE); i++)": 1 when argv[*i] is an option word;
 * 0 at the first operand, or after "--" (skipped). With a usage, a long option ("--word") is refused through zbadopt;
 * with none it is the caller's (--color) */
ZCOLD int zisopt(int argc, char **argv, int *i, const char *usage)
{
    if (*i >= argc) return 0;
    const char *a = argv[*i];
    if (a[0] != '-' || !a[1]) return 0;
    if (a[1] == '-') {
        if (!a[2]) { (*i)++; return 0; }
        if (usage) zbadopt(a, usage);
    }
    return 1;
}

/* the options' letters, one at a time, as POSIX's getopt (opts: the letters, a ':' after one that takes a value):
 * the letter, or -1 at the first operand (zoptnext) or after "--". An unknown letter or long option ends the program
 * through zbadopt, a missing value through "NAME: option -x needs a value" and the usage: the caller never sees them. */
int zoptnext = 1;
char *zoptval;
static int zo_pos;
ZCOLD int zoptget(int argc, char **argv, const char *opts, const char *usage)
{
    zoptval = 0;
    if (!zo_pos) {
        if (!zisopt(argc, argv, &zoptnext, usage)) return -1;
        zo_pos = 1;
    }
    char *a = argv[zoptnext];
    int c = (unsigned char)a[zo_pos++];
    const char *o = c == ':' ? 0 : strchr(opts, c);
    if (!o) zbadch(c, usage);
    if (o[1] == ':') {
        if (a[zo_pos]) zoptval = a + zo_pos;
        else if (zoptnext + 1 < argc) zoptval = argv[++zoptnext];
        else {
            char m[3] = { '-', (char)c, 0 };
            zo_put(2, zprogname());
            zo_put(2, ": option ");
            zo_put(2, m);
            zo_put(2, " needs a value\n");
            zusage(usage);
        }
        zoptnext++;
        zo_pos = 0;
    } else if (!a[zo_pos]) {
        zoptnext++;
        zo_pos = 0;
    }
    return c;
}

/* dates: one source with the PC tests (user/zdate.h) */
#include "zdate.h"

/* a whole file into memory, NUL-terminated (the length without it in *len): malloc'd, or 0 and zerrno (the open's
 * error, EISDIR, EFBIG when it holds more than max bytes: refused, never cut, ENOMEM). A file of unknown size (a
 * pipe, a device) is read to its end. zslurpfd reads an open descriptor (left open: a caller that checks its owner
 * with fstat reads the same file it checked) */
ZCOLD char *zslurpfd(int fd, u32 max, u32 *len)
{
    struct ustat st;
    u32 n = 0, cap = 0;
    int r;
    if (sys_fstat(fd, &st) == 0) {
        if ((st.mode & S_IFMT) == S_IFDIR) { zerrno = EISDIR; return 0; }
        if ((st.mode & S_IFMT) == S_IFREG) cap = st.size + 1;
    }
    if (cap > max + 1) { zerrno = EFBIG; return 0; }
    if (!cap) cap = 1024;
    char *b = malloc(cap);
    if (!b) zerrno = ENOMEM;
    while (b) {
        if (n + 1 >= cap) {                 /* full: is there more? (a file of the size fstat gave is read once) */
            char c;
            if ((r = sys_read(fd, &c, 1)) <= 0) {
                if (r < 0) { int e = zerrno; free(b); b = 0; zerrno = e; }
                break;
            }
            if (n >= max) { free(b); b = 0; zerrno = EFBIG; break; }
            u32 nc = cap * 2 > max + 1 ? max + 1 : cap * 2;
            char *nb = malloc(nc);      /* (not realloc: a program reading only regular files links none of it) */
            if (!nb) { free(b); b = 0; zerrno = ENOMEM; break; }
            memcpy(nb, b, n);
            free(b);
            b = nb; cap = nc;
            b[n++] = c;
            continue;
        }
        r = sys_read(fd, b + n, cap - 1 - n);
        if (r < 0) { int e = zerrno; free(b); b = 0; zerrno = e; break; }
        if (r == 0) break;
        n += (u32)r;
    }
    if (!b) return 0;
    b[n] = 0;
    if (len) *len = n;
    return b;
}
ZCOLD char *zslurp(const char *path, u32 max, u32 *len)
{
    int fd = sys_open(path, O_RDONLY);
    if (fd < 0) return 0;
    char *b = zslurpfd(fd, max, len);
    int e = zerrno;
    sys_close(fd);
    zerrno = e;
    return b;
}

/* DESIGN D68: the debugger's kernel part handed to the kernel (SYS_debug's DBG_LOAD; 0 also when it already was):
 * 0, 1 the file could not be read, 2 the kernel refused it (zerrno set: ENOEXEC not built with the running kernel,
 * ENOSYS a kernel without a part, ENOMEM). zdb and dbgcheck call it when an operation answered -ENOSYS. */
ZCOLD int zdbgload(void)
{
    int fd = sys_open(DBG_KPART, O_RDONLY);
    if (fd < 0) {
        zerrno = -fd;
        return 1;
    }
    u32 n = 0;
    char *b = zslurpfd(fd, 65536, &n);
    int e = zerrno;
    sys_close(fd);
    if (!b) {
        zerrno = e;
        return 1;
    }
    int r = sys_debug(DBG_LOAD, (int)n, (u32)b);
    free(b);
    if (r < 0) {
        zerrno = -r;
        return 2;
    }
    return 0;
}
