/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest prefix tool, /lib/zine/prefix (DESIGN D57, docs/d57-zine-guest.md 15.3 and 15.14): `zine install`,
 * `zine uninstall` and `zine list`, run by zine after it gave up its set-user-id (always as the user). An archive is
 * untrusted: Zenix's own unlha/unlzx unpacks it (no name leads out of its folder, no link is made, the unpacked total
 * is limited), nothing in it is run, every name that reaches a menu command is quoted, and uninstall removes only
 * what the prefix's own list (Installed/NAME, never inside the archive's folder) names under the prefix. */
#include "../usys.h"
#include "../libz.h"
#include "zprefix.h"
#include "../cfgfile.h"
#include "../../display/ztools/amicat.h"
#include "disks.h"
#include "dkname.h"
typedef unsigned char u8;

#define MAXENT 4096                     /* entries an install */
#define LISTMAX (1u << 20)              /* bytes of an install's list read */
#define MAXTOOLS 8                      /* programs without tool icons that become menu entries */
#define MENUMAX 16384                   /* zdesk reads at most 16 KB of a menu file (zslurp) */
static char prefix[ZP_MAX], tmp[ZP_MAX], lockp[ZP_MAX], listp[ZP_MAX];
static int lockfd = -1, listfd = -1;
static const char *verb = "install";

static void say(const char *obj, const char *why) { dprintf(2, "zine: %s: %s: %s\n", verb, obj, why); }
static int rm_r(const char *p);
static void cleanup(void)
{
    if (tmp[0]) {
        rm_r(tmp);
        tmp[0] = 0;
    }
    if (listfd >= 0)
        sys_close(listfd), listfd = -1;
    if (lockfd >= 0) {
        sys_close(lockfd), lockfd = -1;
        sys_unlink(lockp);
    }
}
static const char *undo;                /* an install begun (its list written): undone on a failure */
static int uninstall(const char *name, int quiet);
static void leftover(void);
static __attribute__((noreturn)) void fail(const char *obj, const char *why)
{
    say(obj, why);
    if (undo) {
        const char *n = undo;
        undo = 0;
        if (listfd >= 0)
            sys_close(listfd), listfd = -1;
        uninstall(n, 1);
    }
    cleanup();
    sys_exit(1);
    __builtin_unreachable();
}
static void on_sig(int s) { (void)s; cleanup(); sys_exit(1); }

/* ---- names and paths ---- */
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int ieq(const char *a, const char *b)
{
    while (*a && lower((u8)*a) == lower((u8)*b))
        a++, b++;
    return !*a && !*b;
}
static int ends(const char *s, const char *e)
{
    u32 a = strlen(s), b = strlen(e);
    return a >= b && ieq(s + a - b, e);
}
/* NAME (15.14 review 3): letters, digits, ". _ - +" and spaces, not starting with "." or a space, at most 30 bytes */
static int good_name(const char *n)
{
    u32 l = strlen(n);
    if (!l || l > 30 || n[0] == '.' || n[0] == ' ')
        return 0;
    for (const u8 *p = (const u8 *)n; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '.' ||
              *p == '_' || *p == '-' || *p == '+' || *p == ' ' || *p >= 0xA0))
            return 0;
    return 1;
}
static char *pj(const char *a, const char *b)
{
    char *p = path_join(a, b);
    if (!p)
        fail(b, zwhy("name too long"));
    return p;
}
static int is_dir(const char *p) { struct ustat st; return sys_lstat(p, &st) == 0 && (st.mode & S_IFMT) == S_IFDIR; }
static int exists(const char *p) { struct ustat st; return sys_lstat(p, &st) == 0; }
static int rm_r(const char *p)          /* a link is removed as a link, never followed */
{
    struct ustat st;
    if (sys_lstat(p, &st) < 0)
        return 0;
    if ((st.mode & S_IFMT) != S_IFDIR)
        return sys_unlink(p);
    char **nm;
    int n = dir_list(p, &nm);
    for (int i = 0; i < n; i++) {
        char *q = path_join(p, nm[i]);
        if (q)
            rm_r(q);
        free(q);
    }
    if (n >= 0)
        dir_free(nm, n);
    return sys_rmdir(p);
}
/* the archive's entries counted (at most MAXENT), and every name checked for control bytes */
static int count(const char *p, int *n)
{
    char **nm;
    int k = dir_list(p, &nm);
    if (k < 0)
        return -1;
    int r = 0;
    for (int i = 0; i < k && !r; i++) {
        for (const u8 *c = (const u8 *)nm[i]; *c; c++)
            if (*c < 32 || *c == 127)
                r = -2;
        if (++*n > MAXENT)
            r = -3;
        char *q = path_join(p, nm[i]);
        if (!r && q && is_dir(q))
            r = count(q, n);
        free(q);
    }
    dir_free(nm, k);
    return r;
}

/* ---- the list, Installed/NAME: "KIND PATH" lines, written before each step (an interrupted install is undone by
 * uninstall) ---- */
static void note(char kind, const char *path)
{
    if (listfd >= 0 && kind)
        dprintf(listfd, "%c %s\n", kind, path);
}

/* ---- copies into SYS: (15.3): each file the install writes is listed; one already there is kept, said ---- */
static int ncopied, nkept, nlibs, nfonts, nfailed;
static int copy_file(const char *s, const char *d, char kind)
{
    if (exists(d)) {                    /* kept, and listed as kept ('k'): another install's uninstall leaves it */
        nkept++;
        note('k', d);
        dprintf(1, "zine: install: %s: kept (already there)\n", d);
        return 0;
    }
    int in = sys_open(s, O_RDONLY);
    if (in < 0) {
        nfailed++;
        return -1;
    }
    int out = sys_open(d, O_WRONLY | O_CREAT | O_EXCL);
    if (out < 0) {
        sys_close(in);
        say(d, zwhy("cannot be written"));
        nfailed++;
        return -1;
    }
    note(kind, d);                      /* (only a file this install made is listed as its own) */
    static char buf[4096];
    int r, ok = 0;
    while (!ok && (r = sys_read(in, buf, sizeof buf)) > 0)
        for (int at = 0, w; at < r && !ok; at += w)     /* (a disk just full takes a part: the next write says why) */
            if ((w = sys_write(out, buf + at, (u32)(r - at))) <= 0)
                ok = -1;
    sys_close(in);
    sys_close(out);
    if (r < 0 || ok < 0) {
        say(d, zwhy("cannot be written"));
        nfailed++;
        return -1;
    }
    ncopied++;
    return 0;
}
static void copy_tree(const char *s, const char *d, char kind, int *n)
{
    char **nm;
    int k = dir_list(s, &nm);
    if (k < 0)
        return;
    if (!is_dir(d)) {
        note('d', d);
        sys_mkdir(d);
    }
    for (int i = 0; i < k; i++) {
        char *a = pj(s, nm[i]), *b = pj(d, nm[i]);
        if (is_dir(a))
            copy_tree(a, b, kind, n);
        else if (copy_file(a, b, kind) == 0 && n)
            (*n)++;
        free(a), free(b);
    }
    dir_free(nm, k);
}
/* a file or folder moved: renamed, or (a folder into another parent, which the file system may refuse) copied and
 * the old one removed */
static int move(const char *s, const char *d)
{
    if (sys_rename(s, d) == 0)
        return 0;
    if (!is_dir(s))
        return -1;
    char **nm;
    int k = dir_list(s, &nm);
    if (k < 0 || (!is_dir(d) && sys_mkdir(d) < 0))
        return -1;
    int r = 0;
    for (int i = 0; i < k && !r; i++) {
        char *a = pj(s, nm[i]), *b = pj(d, nm[i]);
        r = move(a, b);
        if (r && !is_dir(a))
            r = copy_file(a, b, 0) < 0 ? -1 : (sys_unlink(a), 0);
        free(a), free(b);
    }
    dir_free(nm, k);
    if (!r)
        sys_rmdir(s);
    return r;
}
/* the folder (dir 1) or the file of name n (without regard to case) inside p, malloc'd, or 0 */
static char *sub_kind(const char *p, const char *n, int dir)
{
    char **nm;
    int k = dir_list(p, &nm);
    char *r = 0;
    for (int i = 0; i < k && !r; i++)
        if (ieq(nm[i], n)) {
            r = pj(p, nm[i]);
            if (is_dir(r) != dir)
                free(r), r = 0;
        }
    if (k >= 0)
        dir_free(nm, k);
    return r;
}
static char *sub(const char *p, const char *n) { return sub_kind(p, n, 1); }
/* loose files beside the program that belong in SYS: (an author's "copy these to LIBS: and S:"): every *.library, and
 * the files known by name here */
static void loose(const char *prog)
{
    static const char *const to_s[] = { "HippoPlayer.group" };      /* (HippoPlayer looks for its replayers in S: only) */
    char **nm;
    int k = dir_list(prog, &nm);
    for (int i = 0; i < k; i++) {
        const char *to = ends(nm[i], ".library") ? "SYS/Libs" : 0;
        for (u32 j = 0; !to && j < sizeof to_s / sizeof to_s[0]; j++)
            if (ieq(nm[i], to_s[j]))
                to = "SYS/S";
        char *s = to ? pj(prog, nm[i]) : 0;
        if (s && !is_dir(s)) {
            char *d = pj(prefix, to), *t = pj(d, nm[i]);
            int lib = to[4] == 'L';
            if (copy_file(s, t, lib ? 'l' : 'f') == 0 && lib)
                nlibs++;
            free(d), free(t);
        }
        free(s);
    }
    if (k >= 0)
        dir_free(nm, k);
}
static void to_sys(const char *prog)
{
    char *s, *d;
    loose(prog);
    if ((s = sub(prog, "S"))) {
        d = pj(prefix, "SYS/S");
        copy_tree(s, d, 'f', 0);
        free(s), free(d);
    }
    if ((s = sub(prog, "Libs"))) {      /* libraries: an absent one copied, one there kept (15.14 review 7) */
        d = pj(prefix, "SYS/Libs");
        copy_tree(s, d, 'l', &nlibs);
        free(s), free(d);
    }
    if ((s = sub(prog, "Fonts"))) {
        d = pj(prefix, "SYS/Fonts");
        copy_tree(s, d, 'f', &nfonts);
        free(s), free(d);
    }
    if ((s = sub(prog, "C"))) {
        d = pj(prefix, "SYS/C");
        copy_tree(s, d, 'f', 0);
        free(s), free(d);
    }
    char *loc = sub(prog, "Locale");
    s = loc ? sub(loc, "Catalogs") : sub(prog, "Catalogs");
    if (s) {
        d = pj(prefix, "SYS/Locale/Catalogs");
        copy_tree(s, d, 'f', 0);
        free(s), free(d);
    }
    free(loc);
    char *pr = sub(prog, "Prefs");
    if (pr && (s = sub(pr, "Env-Archive"))) {
        d = pj(prefix, "SYS/Envarc");
        copy_tree(s, d, 'f', 0);
        free(s), free(d);
    }
    free(pr);
}

/* ---- the Amiga menu file, ~/.config/zdesk/amiga (zdesk's "LABEL = COMMAND" lines, 15.2) ---- */
static char menup[ZP_MAX];
static char *menu_text(void)
{
    const char *h = getenv("HOME");
    if (!h || !*h || (u32)snprintf(menup, sizeof menup, "%s/.config/zdesk/amiga", h) >= sizeof menup)
        return 0;
    u32 n;
    char *t = zslurp(menup, MENUMAX, &n);
    if (!t && zerrno == ENOENT)         /* (the desktops read this one or the system's: the first of the user's own has both) */
        t = zslurp("/etc/zdesk/amiga", MENUMAX, &n);
    if (!t && zerrno != ENOENT) {       /* (only a missing file is an empty one: never write over what was not read) */
        say(menup, zerrno == EFBIG ? "more than 16 KB: zdesk would not read it (nothing changed)" : zwhy("cannot be read"));
        return 0;
    }
    return t ? t : strdup("");
}
/* the text written whole to a new file, then renamed over the old one: zdesk never reads half a file */
static int menu_write(const char *t)
{
    char np[ZP_MAX + 8], d[ZP_MAX];
    if (strlen(t) > MENUMAX) {
        say(menup, "more than 16 KB: zdesk would not read it (nothing changed)");
        return -1;
    }
    snprintf(d, sizeof d, "%s", menup);
    char *sl = strrchr(d, '/');
    *sl = 0;
    char *c = strrchr(d, '/');
    *c = 0;
    sys_mkdir(d);                       /* ~/.config */
    *c = '/';
    sys_mkdir(d);                       /* ~/.config/zdesk */
    snprintf(np, sizeof np, "%s.new", menup);
    sys_unlink(np);
    int fd = sys_open(np, O_WRONLY | O_CREAT | O_EXCL);
    if (fd < 0 || sys_write(fd, t, strlen(t)) != (int)strlen(t)) {
        if (fd >= 0) sys_close(fd);
        say(np, zwhy("cannot be written"));
        return -1;
    }
    sys_close(fd);
    if (sys_rename(np, menup) < 0) {
        say(menup, zwhy("cannot be written"));
        return -1;
    }
    return 0;
}
/* the program a menu line starts, "LABEL = zine -w 'PATH'" (or -g, -t, a program by itself): 1, its path in out */
static int hunk_file(const char *p);
static int starts(const char *p) { return hunk_file(p) || dk_read(p, 0); }      /* a program, or a set of disks (d138) */
static int line_path(const char *l, char *out)
{
    const char *e = strchr(l, '\n'), *q = strstr(l, " = "), *p = "";
    u32 n = e ? (u32)(e - l) : strlen(l);
    int r = 0;
    char *c = q && q < l + n ? malloc(2 * n + 2) : 0, **av = malloc((AK_MAXW + 4) * sizeof *av);
    if (c && av && *l != '#') {
        u32 m = n - (u32)(q + 3 - l);
        memcpy(c, q + 3, m);
        c[m] = 0;
        r = amicat_kind(c, c + m + 1, av, 0, starts, &p) != AK_CMD && *p && strlen(p) < ZP_MAX;
        if (r)
            strcpy(out, p);
    }
    free(c), free(av);
    return r;
}
/* the text without the lines that start the program at path (a "/" at its end: a program below it). They are kept for
 * menu_add: a line belongs to its program and stays as the user set it when an install or the Workbench comes again (27.3) */
static char *kept;
static void menu_drop(char *t, const char *path)
{
    char p1[ZP_MAX];
    u32 pl = strlen(path);
    for (char *p = t; *p;) {
        char *e = strchr(p, '\n');
        u32 n = e ? (u32)(e - p) + 1 : strlen(p);
        if (line_path(p, p1) && (pl && path[pl - 1] == '/' ? !strncmp(p1, path, pl) : !strcmp(p1, path))) {
            u32 k = kept ? strlen(kept) : 0;
            char *q = realloc(kept, k + n + 2);
            if (q) {
                memcpy(q + k, p, n);
                q[k + n] = 0;
                if (!e)
                    strcat(q, "\n");
                kept = q;
            }
            memmove(p, p + n, strlen(p + n) + 1);
        } else
            p += n;
    }
}
/* the menu line of a program at path: "LABEL = zine -w 'PATH'" (wb 0: -g, 2: -t) (15.14 review 1: the path quoted for sh -c; the label
 * printable, no "=", at most 40 bytes) */
static void menu_line(char *o, u32 cap, const char *label, const char *path, int wb)
{
    char lb[41], q[ZP_MAX * 4 + 4];
    u32 k = 0;
    for (const u8 *p = (const u8 *)label; *p && k < 40; p++)
        if (*p >= 32 && *p != 127 && *p != '=')
            lb[k++] = (char)*p;
    lb[k] = 0;
    u32 n = 0;
    q[n++] = '\'';
    for (const char *p = path; *p && n + 5 < sizeof q; p++)
        if (*p == '\'')
            memcpy(q + n, "'\\''", 4), n += 4;
        else
            q[n++] = *p;
    q[n++] = '\'';
    q[n] = 0;
    snprintf(o, cap, "%s = zine %s %s", k ? lb : "Amiga program", wb == 2 ? "-t" : wb ? "-w" : "-g", q);
}

/* ---- the program's entries: AmigaOS programs at its folder's top; with tool icons only those ---- */
static int hunk_file(const char *p)
{
    u8 b[4];
    int fd = sys_open(p, O_RDONLY), n = fd < 0 ? 0 : sys_read(fd, b, 4);
    if (fd >= 0)
        sys_close(fd);
    return n == 4 && b[0] == 0 && b[1] == 0 && b[2] == 3 && b[3] == 0xF3;
}
static int tool_icon(const char *dir, const char *name)    /* NAME.info (without regard to case), WBTOOL 3 */
{
    char **nm;
    int k = dir_list(dir, &nm), r = 0;
    for (int i = 0; i < k && !r; i++) {
        u32 l = strlen(nm[i]);
        if (l != strlen(name) + 5 || !ends(nm[i], ".info"))
            continue;
        char base[64];
        if (l - 5 >= sizeof base)
            continue;
        memcpy(base, nm[i], l - 5);
        base[l - 5] = 0;
        if (!ieq(base, name))
            continue;
        char *p = pj(dir, nm[i]);
        u8 d[78];
        int fd = sys_open(p, O_RDONLY), n = fd < 0 ? 0 : sys_read(fd, d, sizeof d);
        if (fd >= 0)
            sys_close(fd);
        free(p);
        r = n == (int)sizeof d && d[0] == 0xE3 && d[1] == 0x10 && d[48] == 3;   /* WB_DISKMAGIC, WBTOOL */
    }
    if (k >= 0)
        dir_free(nm, k);
    return r;
}
static int menu_add(const char *label, const char *p, int wb)      /* one program's line, listed: 1, or 0 */
{
    char *mt = menu_text(), *line = malloc(ZP_MAX * 5);
    int r = 0;
    if (mt && line) {
        char *old, q[ZP_MAX];           /* (there already, or before this install: as it is) */
        int there = 0;
        menu_line(line, ZP_MAX * 5, label, p, wb);
        for (old = mt; *old && !(there = line_path(old, q) && !strcmp(q, p)); )
            old = strchr(old, '\n') ? strchr(old, '\n') + 1 : old + strlen(old);
        for (old = there ? 0 : kept; old && *old && !(line_path(old, q) && !strcmp(q, p)); )
            old = strchr(old, '\n') + 1;
        u32 l = strlen(mt), ol = old && *old ? (u32)(strchr(old, '\n') - old) : 0;
        char *nt = malloc(l + strlen(line) + ol + 3);
        if (nt) {
            memcpy(nt, mt, l + 1);
            if (l && nt[l - 1] != '\n')
                strcat(nt, "\n");
            if (ol)
                snprintf(nt + strlen(nt), ol + 1, "%s", old);
            else if (!there)
                strcat(nt, line);
            if (!there)
                strcat(nt, "\n");
            char *had = zslurp(listp, LISTMAX, 0);      /* (a second install over the first lists it once) */
            if (!had || !strstr(had, line))
                note('m', line);
            free(had);
            r = there || menu_write(nt) == 0;
            free(nt);
        }
    }
    free(mt), free(line);
    return r;
}
static int entries(const char *prog, int icons)     /* icons: only programs with a tool icon; 2: of a set of disks (d138) */
{
    char **nm;
    int k = dir_list(prog, &nm), tools = 0, n = 0;
    if (k < 0)
        return 0;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < k; i++) {
            char *p = pj(prog, nm[i]);
            if (!is_dir(p) && hunk_file(p)) {
                int t = tool_icon(prog, nm[i]);
                if (pass == 0)
                    tools += t;
                else if (tools || icons ? t : n < MAXTOOLS)
                    n += menu_add(nm[i], p, t);
                else if (!tools && !icons)
                    dprintf(1, "zine: install: %s: not in the Amiga menu (at most %d programs without icons)\n", p,
                            MAXTOOLS);
            }
            free(p);
        }
    dir_free(nm, k);
    return n;
}

/* ---- install ---- */
static int unpacker(const char *arc, char *prog)  /* "LZX" at the start: unlzx; "-lh"/"-lz" at 2: unlha */
{
    u8 b[8];
    int fd = sys_open(arc, O_RDONLY), n = fd < 0 ? -1 : sys_read(fd, b, sizeof b);
    if (fd < 0)
        fail(arc, zwhy("cannot open"));
    sys_close(fd);
    if (n >= 3 && b[0] == 'L' && b[1] == 'Z' && b[2] == 'X')
        strcpy(prog, "/bin/unlzx");
    else if (n >= 5 && b[2] == '-' && b[3] == 'l' && (b[4] == 'h' || b[4] == 'z'))
        strcpy(prog, "/bin/unlha");
    else
        return -1;
    return 0;
}
static int exists_lines(const char *p)  /* a list with more than its comment */
{
    char *t = zslurp(p, LISTMAX, 0);
    int r = t && (strstr(t, "\nf ") || strstr(t, "\nl ") || strstr(t, "\nd ") || strstr(t, "\nm ") || strstr(t, "\ns "));
    free(t);
    return r;
}
static int alive(int pid) { return pid > 0 && pid != sys_getpid() && sys_killsig(pid, 0) >= 0; }

/* ---- an installer's script (26.2): the interpreter runs it, the guest runtime notes what it does (ginst.c), and the
 * install's list is made from that ---- */
#define INSTALLER "/lib/zine/installer/Installer"
static char logp[ZP_MAX];               /* Installed/.log-NAME: the notes, "# pid N" first */
/* what is known of a path: 1 this install's, 0 there before; walk: made whole by something else, looked through at
 * the end; now: this run did something to it. In the order first met */
struct mark { struct mark *next; int seq; u8 ours, walk, now; char path[]; };
#define NHASH 256
static struct mark *hash[NHASH], **order;
static int nmark, capmark;
static struct mark **slot(const char *p)
{
    u32 h = 0;
    for (const u8 *c = (const u8 *)p; *c; c++)
        h = h * 33 + *c;
    struct mark **m = &hash[(h ^ h >> 8) % NHASH];
    while (*m && strcmp((*m)->path, p))
        m = &(*m)->next;
    return m;
}
static struct mark *mark(const char *p, int ours)      /* the first word on a path stands */
{
    struct mark **m = slot(p);
    if (*m) {
        (*m)->now = 1;
        return *m;
    }
    if (nmark == capmark) {
        capmark = capmark ? capmark * 2 : 128;
        order = realloc(order, (u32)capmark * sizeof *order);
    }
    *m = order ? calloc(1, sizeof **m + strlen(p) + 1) : 0;
    if (!*m)
        fail(p, zwhy("out of memory"));
    strcpy((*m)->path, p);
    (*m)->ours = (u8)ours, (*m)->now = 1;
    order[(*m)->seq = nmark++] = *m;
    return *m;
}
static int below(const char *p, const char *top)
{
    u32 n = strlen(top);
    return !strncmp(p, top, n) && p[n] == '/';
}
static void renamed(const char *a, const char *b, const char *from)
{
    struct mark *o = *slot(a);
    int mine = below(a, from);          /* out of the unpacked archive */
    if (!mine && !o)
        o = mark(a, 0);
    struct mark *n = mark(b, mine || o->ours);
    if (mine)
        n->walk = 1;
    for (int i = 0, k = nmark; i < k; i++)      /* what is known below a folder moves with it */
        if (below(order[i]->path, a)) {
            char *q = malloc(strlen(b) + strlen(order[i]->path) + 1);
            if (!q)
                fail(b, zwhy("out of memory"));
            strcat(strcpy(q, b), order[i]->path + strlen(a));
            struct mark *c = mark(q, order[i]->ours);
            c->walk |= order[i]->walk;
            free(q);
        }
}
static void walk(const char *p)
{
    char **nm;
    int k = is_dir(p) ? dir_list(p, &nm) : -1;
    for (int i = 0; i < k; i++) {
        char *q = pj(p, nm[i]);
        mark(q, 1);
        walk(q);
        free(q);
    }
    if (k >= 0)
        dir_free(nm, k);
}
/* the ";BEGIN LABEL" ... ";END" entries of S:User-Startup: each with a sum of its text, f(label, sum) */
static char *us_path(void)
{
    char *d = pj(prefix, "SYS/S"), **nm, *r = 0;
    int k = dir_list(d, &nm);
    for (int i = 0; i < k && !r; i++)
        if (ieq(nm[i], "User-Startup"))
            r = pj(d, nm[i]);
    if (k >= 0)
        dir_free(nm, k);
    if (!r)
        r = pj(d, "User-Startup");
    free(d);
    return r;
}
static int line_is(const char *l, const char *word)     /* the line starts with it, any case */
{
    while (*word && lower((u8)*l) == lower((u8)*word))
        l++, word++;
    return !*word;
}
static void entries_us(void (*f)(const char *label, u32 sum, void *x), void *x)
{
    char *p = us_path(), *t = zslurp(p, 65536, 0), *label = 0;
    u32 sum = 0;
    for (char *l = t; l && *l;) {
        char *e = strchr(l, '\n');
        if (e) *e = 0;
        if (line_is(l, ";BEGIN "))
            label = l + 7, sum = 0;
        else if (label && line_is(l, ";END"))
            f(label, sum, x), label = 0;
        else
            for (const u8 *c = (const u8 *)l; *c; c++)
                sum = sum * 33 + *c;
        l = e ? e + 1 : 0;
    }
    free(t), free(p);
}
static void us_before(const char *label, u32 sum, void *x) { dprintf(*(int *)x, "u %x %s\n", sum, label); }
static void us_after(const char *label, u32 sum, void *x)
{
    char l[320];
    if ((u32)snprintf(l, sizeof l, "u %x %s\n", sum, label) < sizeof l && !strstr(x, l))
        note('s', label);
}
/* the notes made into Installed/NAME: what is there now and was made by the script; kept lines of an install before
 * stay. What is new in: programs in the menu when menu. How many files are the install's */
static int listed(const char *name, const char *notes, int menu, int *shown)
{
    char *t = zslurp(notes, 8u << 20, 0), *old = zslurp(listp, LISTMAX, 0), *raw = t ? strdup(t) : 0;
    int made = 0, us = 0, had = 0;
    if (!t || !raw)
        fail(notes, zwhy("cannot be read"));
    char from[ZP_MAX];
    snprintf(from, sizeof from, "%s/Work/.inst-%d", prefix, line_is(t, "# pid ") ? atoi(t + 6) : 0);
    for (char *l = old; l && *l;) {     /* an install before this one: its files are still its own */
        char *e = strchr(l, '\n');
        if (e) *e = 0;
        if (l[0] && strchr("fdlk", l[0]) && l[1] == ' ')
            mark(l + 2, l[0] != 'k');
        l = e ? (*e = '\n', e + 1) : 0;
    }
    had = nmark;
    for (int i = 0; i < had; i++)
        order[i]->now = 0;
    char *up = us_path();
    for (char *l = t; l && *l;) {
        char *e = strchr(l, '\n'), *tab;
        if (e) *e = 0;
        char *p = l + 2;
        if (strchr("+=*>", l[0]) && l[1] == ' ') {
            if (l[0] == '>' && (tab = strchr(p, '\t'))) {
                *tab++ = 0;
                if (!below(tab, from))
                    renamed(p, tab, from);
                p = tab;
            } else if (!below(p, from) && strcmp(p, from)) {
                struct mark *m = mark(p, l[0] != '=');
                if (l[0] == '*' && m->ours)
                    m->walk = 1;
            }
            us |= !strcmp(p, up);
        }
        l = e ? e + 1 : 0;
    }
    for (int i = 0, k = nmark; i < k; i++)
        if (order[i]->ours && order[i]->walk)
            walk(order[i]->path);
    listfd = sys_open(listp, O_WRONLY | O_CREAT | O_APPEND);
    if (listfd < 0)
        fail(listp, zwhy("cannot be written"));
    if (!old)
        dprintf(listfd, "# zine install %s, by its installer: what went where (zine uninstall %s undoes it)\n", name, name);
    char *libs = pj(prefix, "SYS/Libs");
    static const char *const nomenu[] = { "SYS/C", "SYS/Libs", "SYS/Devs", "SYS/L", "SYS/Fonts" };
    int tools = 0;
    for (int pass = 0; pass < 3; pass++)        /* the list; the programs with a tool icon; none: the others in Work: */
        for (int i = 0; i < nmark && (pass < 2 || !tools); i++) {
            struct mark *m = order[i];
            if (!pass) {
                if (i < had && m->now && m->ours && exists(m->path) && !is_dir(m->path))
                    made++;             /* (written over by a second install) */
                if (i < had || !exists(m->path) || !strcmp(m->path, up))
                    continue;           /* (User-Startup is nobody's: its entries are, below) */
                if (is_dir(m->path)) {
                    if (m->ours)
                        note('d', m->path);
                    continue;
                }
                made += m->ours;
                note(!m->ours ? 'k' : below(m->path, libs) ? 'l' : 'f', m->path);
                continue;
            }
            char *b = strrchr(m->path, '/');
            if (!menu || !m->ours || !b || (pass == 2 && *shown >= MAXTOOLS) || is_dir(m->path) || !hunk_file(m->path))
                continue;
            int no = 0;
            for (u32 j = 0; j < sizeof nomenu / sizeof nomenu[0]; j++) {
                char *d = pj(prefix, nomenu[j]);
                no |= below(m->path, d);
                free(d);
            }
            char *w = pj(prefix, "Work");
            *b = 0;
            int ic = tool_icon(m->path, b + 1);
            *b = '/';
            if (!no && (pass == 1 ? ic : below(m->path, w)))
                *shown += menu_add(b + 1, m->path, ic), tools += ic;
            free(w);
        }
    if (us)
        entries_us(us_after, raw);
    sys_close(listfd), listfd = -1;
    sys_unlink(notes);
    free(libs), free(up), free(t), free(old), free(raw);
    return made;
}
/* the notes an install that was killed left: made into its list, so that uninstall knows */
static void leftover(void)
{
    char *d = pj(prefix, "Installed"), **nm, keep[ZP_MAX];
    int k = dir_list(d, &nm);
    strcpy(keep, listp);
    for (int i = 0; i < k; i++)
        if (!strncmp(nm[i], ".log-", 5)) {
            char *p = pj(d, nm[i]), *t = zslurp(p, 8u << 20, 0);
            int shown = 0;
            if (t && line_is(t, "# pid ") && !alive(atoi(t + 6)) && good_name(nm[i] + 5) &&
                (u32)snprintf(listp, sizeof listp, "%s/%s", d, nm[i] + 5) < sizeof listp) {
                listed(nm[i] + 5, p, 0, &shown);
                dprintf(1, "zine: %s: its installer was stopped before: what it had put in place is listed now\n", nm[i] + 5);
                memset(hash, 0, sizeof hash);       /* (the marks are this one's: let go) */
                nmark = 0;
            }
            free(t), free(p);
        }
    if (k >= 0)
        dir_free(nm, k);
    strcpy(listp, keep);
    free(d);
}
/* is p a script in the Installer's language? A text that calls one of its own functions */
static int is_script(const char *p)
{
    static const char *const fn[] = { "complete", "copyfiles", "copylib", "welcome" };
    struct ustat st;
    if (sys_stat(p, &st) < 0 || (st.mode & S_IFMT) != S_IFREG || hunk_file(p))
        return 0;
    char *t = zslurp(p, 1u << 20, 0);
    int r = 0;
    for (char *c = t; c && !r && (c = strchr(c, '(')); ) {
        c++;
        while (*c == ' ' || *c == '\t' || *c == '\r' || *c == '\n')
            c++;
        for (u32 i = 0; i < 4; i++)
            r |= line_is(c, fn[i]) && !((c[strlen(fn[i])] | 32) >= 'a' && (c[strlen(fn[i])] | 32) <= 'z');
    }
    free(t);
    return r;
}
static int has(const char *s, const char *w)
{
    for (; *s; s++)
        if (line_is(s, w))
            return 1;
    return 0;
}
/* the script to run in dir (then in its one folder's parent, when dir is not the top): malloc'd, or 0. The others named */
static char *script_in(const char *dir, int *others)
{
    char **nm, *best = 0;
    int k = dir_list(dir, &nm), score = 0;
    for (int i = 0; i < k; i++) {
        if (ends(nm[i], ".info") || !has(nm[i], "install") || has(nm[i], "uninstall") || has(nm[i], "deinstall"))
            continue;
        char *p = pj(dir, nm[i]);
        int s = !is_script(p) ? 0 : ieq(nm[i], "Install") ? 3 : has(nm[i], "english") ? 2 : 1;
        *others += s > 0;
        if (s > score || (s && s == score && strcmp(p, best) < 0))
            free(best), best = p, score = s;
        else
            free(p);
    }
    if (k >= 0)
        dir_free(nm, k);
    return best;
}
static int child;
static void pass_on(int s) { (void)s; if (child > 0) sys_killsig(child, SIGTERM); }
static void lock(void);
static void unlock(void);
/* run it: the exit status. The lock is not held meanwhile (its window may stay open for long) */
static int run_script(const char *script, const char *name, int text)
{
    char notes[ZP_MAX];
    if ((u32)snprintf(logp, sizeof logp, "%s/Installed/.log-%s", prefix, name) >= sizeof logp)
        fail(name, zwhy("name too long"));
    int fd = sys_open(logp, O_WRONLY | O_CREAT | O_EXCL);
    if (fd < 0)
        fail(name, "its installer is running already");
    dprintf(fd, "# pid %d\n", sys_getpid());
    entries_us(us_before, &fd);
    sys_close(fd);
    strcpy(notes, logp);
    /* a window, but on a text console (it takes a font's rules; a terminal window or ssh does not) or without MUI */
    char *mui = pj(prefix, "SYS/Libs/muimaster.library");
    int con = sys_isatty(0) && sys_console(CON_RULES | 1 << 8, 0) >= 0;
    char *dir = strdup(script), *b = dir ? strrchr(dir, '/') : 0;
    int gui = !text && sys_port_find("display") >= 0 && !con &&
              (exists("/lib/zine/openmui/Libs/muimaster.library") || exists(mui));
    free(mui);
    if (!b)
        fail(name, zwhy("out of memory"));
    *b = 0;
    if (!gui && !sys_isatty(0))
        fail(name, "its installer has questions, and there is neither a desktop nor a terminal");
    char *av[] = { "zine", gui ? "-w" : "-g", INSTALLER, (char *)script, gui ? 0 : "NOGUI", "APPNAME", (char *)name, 0 };
    dprintf(1, "%s: its installer %s runs%s\n", name, b + 1, gui ? " in a window" : "");
    setenv("ZINE_INSTALL", notes, 1);
    if (!gui)
        setenv("ZINE_DISPLAY", "none", 1);
    signal(SIGINT, SIG_IGN);            /* (the installer's) */
    signal(SIGTERM, pass_on);
    signal(SIGHUP, pass_on);
    if (sys_chdir(dir) < 0)
        fail(dir, zwhy("cannot be read"));
    unlock();
    child = sys_spawn("/bin/zine", av, 0);
    int st = child < 0 ? child : 0;
    while (child > 0 && (st = sys_wait(child)) == -EINTR)
        ;
    child = 0;
    sys_chdir("/");
    unsetenv("ZINE_INSTALL"), unsetenv("ZINE_DISPLAY");
    lock();
    free(dir);
    if (st < 0)
        fail("/bin/zine", zwhy("cannot be run"));
    char *t = zslurp(notes, 8u << 20, 0);       /* (zine -w answers 0: the runtime's own word is in the notes) */
    for (char *l = t; l && (l = strstr(l, "\n# rc ")); l += 6)
        st = atoi(l + 6);
    free(t);
    return st;
}

/* an unpack folder an install that crashed left (18): every .inst-N whose process is gone (a script runs without the
 * lock, 26.2; a set of disks started without an install lies there while it runs, d138 8.10) */
static void stale(void)
{
    char **nm, *w = path_join(prefix, "Work");
    int k = w ? dir_list(w, &nm) : -1;
    for (int i = 0; i < k; i++)
        if (!strncmp(nm[i], ".inst-", 6) && !alive(atoi(nm[i] + 6))) {
            char *q = path_join(w, nm[i]);
            if (q && rm_r(q) == 0)
                dprintf(1, "zine: install: an unpack folder left by an earlier install removed (%s)\n", nm[i]);
            free(q);
        }
    if (k >= 0)
        dir_free(nm, k);
    free(w);
}
static int install(const char *arc, const char *want, const char *which, int copy, int text)
{
    char up[16];
    if (unpacker(arc, up) < 0)
        fail(arc, "not an LhA or LZX archive");
    if (want && !good_name(want))
        fail(want, "not a name for a program (letters, digits, . _ - + and spaces, at most 30)");
    if (!exists(up))
        fail(up, "not installed (zine install needs the package archive)");
    if ((u32)snprintf(tmp, sizeof tmp, "%s/Work/.inst-%d", prefix, sys_getpid()) >= sizeof tmp) {
        tmp[0] = 0;
        fail(prefix, zwhy("name too long"));
    }
    stale();
    rm_r(tmp);
    if (sys_mkdir(tmp) < 0)
        fail(tmp, zwhy("cannot be made"));
    char *av[] = { up + 5, "x", "-q", "-L", "16", "-d", tmp, (char *)arc, 0 };
    int pid = sys_spawn(up, av, 0), ust = pid < 0 ? -1 : sys_wait(pid);
    if (ust != 0)
        fail(arc, "could not be unpacked (unlha said why)");
    int n = 0, c = count(tmp, &n);
    if (c == -2)
        fail(arc, "holds a name with a control character");
    if (c == -3)
        fail(arc, "more than 4096 entries: more than zine install takes");
    /* the layout (15.14 review 19): one top-level folder (its icon and readmes beside it allowed) is the program's
     * folder; anything else: the whole top, in a folder named from the archive */
    char **nm;
    int k = dir_list(tmp, &nm), folders = 0, other = 0, fi = -1;
    for (int i = 0; i < k; i++) {
        char *p = pj(tmp, nm[i]);
        if (is_dir(p))
            folders++, fi = i;
        else if (!ends(nm[i], ".info") && !ends(nm[i], ".readme") && !ends(nm[i], ".doc") && !ends(nm[i], ".txt"))
            other++;
        free(p);
    }
    char name[40], *prog;
    if (folders == 1 && !other) {
        prog = pj(tmp, nm[fi]);
        snprintf(name, sizeof name, "%s", want ? want : nm[fi]);
    } else {
        prog = strdup(tmp);
        const char *b = strrchr(arc, '/') ? strrchr(arc, '/') + 1 : arc;
        snprintf(name, sizeof name, "%s", want ? want : b);
        if (!want) {
            char *dot = strrchr(name, '.');
            if (dot && dot != name)
                *dot = 0;
        }
    }
    if (!prog)
        fail(arc, zwhy("out of memory"));
    if (!good_name(name))
        fail(name, "not a name for a program (give one: zine install ARCHIVE NAME)");
    if (!strcmp(name, "added"))         /* (zine add's list) */
        fail(name, "a name zine keeps for itself (give another: zine install ARCHIVE NAME)");
    char *dest = pj(prefix, "Work"), *d2 = pj(dest, name);
    free(dest);
    dest = d2;
    if ((u32)snprintf(listp, sizeof listp, "%s/Installed/%s", prefix, name) >= sizeof listp)
        fail(prefix, zwhy("name too long"));
    leftover();
    /* an installer's script (26.2): in the program's folder, then beside it */
    int others = 0;
    char *script = 0;
    if (which) {
        script = pj(prog, which);
        if (!is_script(script))
            free(script), script = pj(tmp, which);
        if (!is_script(script))
            fail(which, "not an installer script of this archive");
    } else if (!(script = script_in(prog, &others)) && strcmp(prog, tmp))
        script = script_in(tmp, &others);
    if (script && !copy && !exists(INSTALLER)) {
        dprintf(1, "zine: install: %s: it has an installer script; the package installerlg runs it (zpkg -S installerlg). "
                "The files are copied instead\n", name);
        free(script), script = 0;
    } else if (copy)
        free(script), script = 0;
    if (script) {
        if (others > 1)
            dprintf(1, "zine: install: %d scripts in it: %s taken (-s SCRIPT takes another)\n", others, strrchr(script, '/') + 1);
        int rc = run_script(script, name, text), shown = 0, made = listed(name, logp, rc == 0, &shown);
        free(script), free(prog), free(dest);
        dir_free(nm, k);
        if (!made && !exists_lines(listp))
            sys_unlink(listp);
        if (!made)
            dprintf(rc ? 2 : 1, "%s: its installer put nothing in place (zine install -c copies the files without it)\n", name);
        else if (rc)
            dprintf(2, "%s: its installer stopped part way (%d); zine uninstall '%s' takes out what it put in place\n", name, rc, name);
        else
            dprintf(1, "%s: installed by its installer (%d files, %d in the Amiga menu)\n", name, made, shown);
        cleanup();
        return rc || !made;
    }
    if (dk_read(dest, 0))
        fail(name, "a set of disks has this name, with what its programs saved: zine uninstall it first, or give another name");
    if (exists(dest) || exists(listp)) {
        if (!exists(listp))
            fail(dest, "already there and not put there by zine install");
        dprintf(1, "zine: install: %s: installed before: the old one removed first\n", name);
        uninstall(name, 1);
    }
    listfd = sys_open(listp, O_WRONLY | O_CREAT | O_TRUNC);
    if (listfd < 0)
        fail(listp, zwhy("cannot be written"));
    dprintf(listfd, "# zine install %s: what went where (zine uninstall %s undoes it)\n", arc, name);
    static char uname[40];
    strcpy(uname, name);
    undo = uname;
    /* the program's folder into place (one rename: the same file system), the loose files beside it into it, its
     * drawer icon beside it as Work/NAME.info */
    note('d', dest);
    if (prog != tmp && strcmp(prog, tmp)) {
        if (move(prog, dest) < 0)
            fail(dest, zwhy("cannot be made"));
        for (int i = 0; i < k; i++) {
            if (i == fi)
                continue;
            char *s = pj(tmp, nm[i]), *t;
            u32 l = strlen(nm[i]);
            if (l == strlen(nm[fi]) + 5 && ends(nm[i], ".info") && !strncmp(nm[i], nm[fi], l - 5)) {
                char ic[48];
                snprintf(ic, sizeof ic, "%s.info", name);
                char *w = pj(prefix, "Work");
                t = pj(w, ic);
                free(w);
                if (!exists(t)) {
                    note('f', t);
                    move(s, t);
                }
            } else {
                t = pj(dest, nm[i]);
                if (!exists(t))
                    move(s, t);
            }
            free(s), free(t);
        }
    } else {
        if (sys_rename(tmp, dest) < 0)
            fail(dest, zwhy("cannot be made"));
        tmp[0] = 0;                     /* (it is the program's folder now) */
    }
    dir_free(nm, k);
    free(prog);
    to_sys(dest);
    if (nfailed)
        fail(name, "files could not be copied into the prefix (the install undone)");
    int menu = entries(dest, 0);
    if (!menu) {                        /* no program at the top (HippoPlayer and its support folder): one folder down */
        k = dir_list(dest, &nm);
        for (int i = 0; i < k; i++) {
            char *p = pj(dest, nm[i]);
            int m = is_dir(p) ? entries(p, 1) : 0;
            if (m) {
                to_sys(p);
                menu += m;
            }
            free(p);
        }
        if (k >= 0)
            dir_free(nm, k);
        if (nfailed)
            fail(name, "files could not be copied into the prefix (the install undone)");
    }
    dprintf(1, "%s: installed in Work:%s (%d in the Amiga menu, %d libraries, %d font files, %d files kept)\n", name,
            name, menu, nlibs, nfonts, nkept);
    free(dest);
    undo = 0;
    cleanup();
    return 0;
}

/* ---- a set of disk images (docs/d138-adf.md 8): Work/NAME with the disks' folders 1, 2, ..., the images that may be
 * needed again and the file `disks` ---- */
static int copy_image(const char *s, const char *d)
{
    static char buf[4096];
    int in = sys_open(s, O_RDONLY), out = in < 0 ? in : sys_open(d, O_WRONLY | O_CREAT | O_EXCL), n = out;
    if (out >= 0) {
        while ((n = sys_read(in, buf, sizeof buf)) > 0)
            for (int at = 0, w; at < n; at += w)
                if ((w = sys_write(out, buf + at, (u32)(n - at))) <= 0) {
                    n = w ? w : -ENOSPC;
                    goto end;
                }
    end:
        sys_close(out);
    }
    if (in >= 0)
        sys_close(in);
    return n;
}
/* the programs with a tool icon on a set's first disk (its top and the folders there) get lines of their own when its script
 * starts none that we can tell: there is no script, or it opens the Workbench (8.4) */
static void disk_tools(const char *one, int text)
{
    char **nm;
    if (text)
        return;
    entries(one, 2);
    int k = dir_list(one, &nm);
    for (int i = 0; i < k; i++) {
        char *p = pj(one, nm[i]);
        if (is_dir(p))
            entries(p, 2);
        free(p);
    }
    if (k >= 0)
        dir_free(nm, k);
}

/* the images unpacked into dir, a set's folder (there already), with its file: s filled. 1 when a script of its own starts it */
static int unpack_set(int n, char **img, const char *dir, const char *name, struct dk_set *s)
{
    char num[16], *q;
    int sect = 0;
    for (s->n = 0; s->n < n; s->n++) {
        snprintf(num, sizeof num, "%d", s->n + 1);
        q = pj(dir, num);
        if (dk_unpack(img[s->n], q, !s->n, &s->d[s->n]) < 0)
            fail(name, !strcmp(verb, "run") ? "not started" : "not installed");
        if (!(s->d[s->n].kind & DK_FILES))
            sys_rmdir(q);
        free(q);
        sect |= (!s->n && s->d[0].own) || !(s->d[s->n].kind & DK_FILES);
        dprintf(1, "disk %d: %s%s\n", s->n + 1, s->d[s->n].vol[0] ? s->d[s->n].vol : img[s->n], s->d[s->n].kind & DK_FILES ? "" : " (no files: an image only)");
    }
    for (int i = 0; i < n && sect; i++) {   /* (d138 9.2, 9.9) such a program reads its other disks by sectors too */
        s->d[i].kind |= DK_ADF;
        snprintf(num, sizeof num, "%d.adf", i + 1);
        q = pj(dir, num);
        int r = copy_image(img[i], q);
        if (r < 0)
            fail(q, zstrerror(r));
        free(q);
    }
    /* how it starts: by its script; from its boot block when there is none and the boot code is its own (step 2) */
    char *one = pj(dir, "1"), *sd = sub(one, "S"), *sf = sd ? sub_kind(sd, "Startup-Sequence", 0) : 0, *st = sf ? zslurp(sf, 32768, 0) : 0;
    int plain = st && !has(st, "loadwb");
    s->way = !(s->d[0].kind & DK_FILES) || s->d[0].own ? DK_WAY_DISK : 0;
    free(one), free(sd), free(sf), free(st);
    int r = dk_write(dir, s);
    if (r)
        fail(dir, zstrerror(r));
    return plain;
}
static void own_boot(const char *name, const struct dk_set *s)
{
    if (s->way)
        dprintf(1, "%s: its first disk starts itself, with boot code of its own. If the screen stays black, it drives the floppy drive's "
                   "hardware itself, which ZINE cannot give it\n", name);
}

/* win (-g): it starts as a guest, in the desktop's windows, where its first disk allows that */
static int install_disks(int n, char **img, const char *want, int win)
{
    struct dk_set s = { 0 };
    char name[40];
    if (n > DK_MAX)
        fail(img[DK_MAX], "a set has 20 disks at most");
    dk_name(img[0], name, sizeof name, n);
    if (want)
        snprintf(name, sizeof name, "%s", want);
    if (!good_name(want ? want : name) || !strcmp(name, "added"))
        fail(want ? want : img[0], "not a name for a program (letters, digits, . _ - + and spaces, at most 30): zine install DISK.adf ... NAME");
    char *w = pj(prefix, "Work"), *dest = pj(w, name);
    free(w);
    if ((u32)snprintf(listp, sizeof listp, "%s/Installed/%s", prefix, name) >= sizeof listp ||
        (u32)snprintf(tmp, sizeof tmp, "%s/Work/.inst-%d", prefix, sys_getpid()) >= sizeof tmp)
        tmp[0] = 0, fail(prefix, zwhy("name too long"));
    if (exists(dest) || exists(listp))
        tmp[0] = 0, fail(name, "there already: zine uninstall it first (what its programs saved goes with it), or give another name");
    stale();
    rm_r(tmp);
    if (sys_mkdir(tmp) < 0)
        fail(tmp, zwhy("cannot be made"));
    int plain = unpack_set(n, img, tmp, name, &s);
    listfd = sys_open(listp, O_WRONLY | O_CREAT | O_TRUNC);
    if (listfd < 0)
        fail(listp, zwhy("cannot be written"));
    dprintf(listfd, "# zine install %s: a set of %d disks (zine uninstall %s undoes it)\n", img[0], n, name);
    static char uname[40];
    strcpy(uname, name);
    undo = uname;
    note('d', dest);
    if (sys_rename(tmp, dest) < 0)
        fail(dest, zwhy("cannot be made"));
    tmp[0] = 0;
    if (win && s.way)
        dprintf(1, "%s: its first disk starts itself, which needs the whole machine: it does not start in a window\n", name);
    menu_add(name, dest, win && !s.way ? 0 : 2);
    char *one = pj(dest, "1");
    disk_tools(one, plain || s.way);
    free(one);
    own_boot(name, &s);
    dprintf(1, "%s: installed, %d disk%s\n", name, n, n == 1 ? "" : "s");
    free(dest);
    undo = 0;
    cleanup();
    return 0;
}

/* zine DISK.adf...: the set lies in Work/.inst-N/NAME while its program has the machine, and goes with what was written on it
 * (8.10). opt: zine's own option for the memory, or 0 */
static int run_disks(int n, char **img, char *opt)
{
    struct dk_set s = { 0 };
    char name[40];
    for (int i = 0; i < n; i++)
        if (!dk_image(img[i]))
            fail(img[i], exists(img[i]) ? "not a floppy's image (a file of 901120 or 1802240 bytes)" : zwhy("no such file"));
    if (n > DK_MAX)
        fail(img[DK_MAX], "a set has 20 disks at most");
    dk_name(img[0], name, sizeof name, n);
    if (!good_name(name))
        strcpy(name, "Disks");
    if ((u32)snprintf(tmp, sizeof tmp, "%s/Work/.inst-%d", prefix, sys_getpid()) >= sizeof tmp)
        tmp[0] = 0, fail(prefix, zwhy("name too long"));
    stale();
    rm_r(tmp);
    char *dir = pj(tmp, name);
    if (sys_mkdir(tmp) < 0 || sys_mkdir(dir) < 0)
        fail(tmp, zwhy("cannot be made"));
    int win = opt && !strcmp(opt, "-g");
    unpack_set(n, img, dir, name, &s);
    if (win && s.way)
        fail(name, "its first disk starts itself, which needs the whole machine: zine without -g");
    own_boot(name, &s);
    unlock();                           /* (another install leaves the folder alone while this process lives: stale()) */
    char *av[] = { "zine", win ? "-g" : "-t", opt && !win ? opt : dir, opt && !win ? dir : 0, 0 };
    signal(SIGTERM, pass_on);
    signal(SIGHUP, pass_on);
    child = sys_spawn("/bin/zine", av, 0);
    signal(SIGINT, SIG_IGN);            /* (Ctrl-C is zine's own; the folder is removed after it) */
    int st = child;
    while (child > 0 && (st = sys_wait(child)) == -EINTR)
        ;
    child = 0;
    if (st < 0)
        fail("/bin/zine", zwhy("cannot be run"));
    free(dir);
    cleanup();
    return st;
}

/* ---- uninstall: only what the list names, only under the prefix's own folders (15.14 review 2) ---- */
static int allowed(const char *p, const char *name)
{
    if (strstr(p, "/../") || strstr(p, "/./") || ends(p, "/..") || ends(p, "/."))
        return 0;
    (void)name;
    static const char *const ok[] = { "SYS/", "ENV/", "Work/" };       /* (an installer puts things anywhere there, 26.2) */
    u32 pl = strlen(prefix);
    if (strncmp(p, prefix, pl) || p[pl] != '/')
        return 0;
    const char *r = p + pl + 1;
    for (u32 i = 0; i < sizeof ok / sizeof ok[0]; i++)
        if (!strncmp(r, ok[i], strlen(ok[i])) && r[strlen(ok[i])])
            return 1;
    return 0;
}
static int named_elsewhere(const char *path, const char *name, int us)   /* another install's list names it too */
{
    static char *all;                   /* every other list, read once */
    static u32 len;
    if (!all) {
        char *d = pj(prefix, "Installed"), **nm;
        int k = dir_list(d, &nm);
        all = strdup("\n"), len = 1;
        for (int i = 0; i < k && all; i++) {
            char *p = pj(d, nm[i]);
            u32 n = 0;
            char *t = strcmp(nm[i], name) && nm[i][0] != '.' ? zslurp(p, LISTMAX, &n) : 0, *g = t ? realloc(all, len + n + 2) : 0;
            if (t && !g)
                fail(name, zwhy("out of memory"));      /* (never a file taken away unasked) */
            if (g) {
                all = g;
                memcpy(all + len, t, n);
                len += n;
                all[len++] = '\n', all[len] = 0;
            }
            free(t), free(p);
        }
        if (k >= 0)
            dir_free(nm, k);
        free(d);
    }
    u32 l = strlen(path);
    for (char *q = all; q && (q = strstr(q, path)); q += l)
        if (q - all > 2 && q[-1] == ' ' && q[-3] == '\n' && (q[l] == '\n' || !q[l]) && strchr(us ? "s" : "lkf", q[-2]))
            return 1;
    return 0;
}
/* a file of ours that stays for another program, whose install found it there ("k"): that one's from now on, so that
 * the last uninstall takes it away. line: "f PATH" or "l PATH"; one letter changed in place */
static void hand_over(const char *line, const char *name)
{
    char *d = pj(prefix, "Installed"), **nm;
    int k = dir_list(d, &nm);
    u32 n = strlen(line);
    for (int i = 0, done = 0; i < k && !done; i++) {
        char *p = pj(d, nm[i]);
        char *t = strcmp(nm[i], name) && nm[i][0] != '.' ? zslurp(p, LISTMAX, 0) : 0;
        for (char *q = t; q && !done && (q = strstr(q, line + 1)); q++)
            if (q > t && q[-1] == 'k' && (q - 1 == t || q[-2] == '\n') && (q[n - 1] == '\n' || !q[n - 1])) {
                int fd = sys_open(p, O_WRONLY);
                if (fd >= 0 && sys_lseek(fd, (int)(q - 1 - t), 0) >= 0)
                    sys_write(fd, line, 1);
                if (fd >= 0)
                    sys_close(fd);
                done = 1;
            }
        free(t), free(p);
    }
    if (k >= 0)
        dir_free(nm, k);
    free(d);
}
/* the entry ";BEGIN label" to its ";END" out of S:User-Startup; the file goes when nothing is left of it */
static void us_drop(const char *label)
{
    char *p = us_path(), *t = zslurp(p, 65536, 0), *o = t, *w = malloc(strlen(p) + 5);
    int in = 0, found = 0;
    for (char *l = t; l && *l;) {
        char *e = strchr(l, '\n');
        u32 n = e ? (u32)(e - l) + 1 : strlen(l), ln = e ? n - 1 : n;
        int beg = line_is(l, ";BEGIN ") && ln - 7 == strlen(label) && !memcmp(l + 7, label, ln - 7);
        in |= beg, found |= beg;
        if (!in)
            memmove(o, l, n), o += n;
        else if (line_is(l, ";END"))
            in = 0;
        l = e ? e + 1 : 0;
    }
    if (found && !in && w) {            /* (an entry without its end: left alone) */
        *o = 0;
        strcat(strcpy(w, p), ".new");
        o = t;
        while (*o == ' ' || *o == '\t' || *o == '\r' || *o == '\n')
            o++;
        if (!*o)
            sys_unlink(p);
        else {
            int fd = sys_open(w, O_WRONLY | O_CREAT | O_TRUNC), ok = fd >= 0 && sys_write(fd, t, strlen(t)) == (int)strlen(t);
            if (fd >= 0)
                sys_close(fd);
            if (!ok || sys_rename(w, p) < 0) {
                sys_unlink(w);
                say(p, zwhy("cannot be written"));
            }
        }
    }
    free(t), free(p), free(w);
}
static void sect_edit(const char *path, const char *key, const char *name, const char *line);
static int uninstall(const char *name, int quiet)
{
    if (!good_name(name))
        fail(name, "not a name for a program");
    if (!quiet)
        leftover();
    char lp[ZP_MAX];
    if ((u32)snprintf(lp, sizeof lp, "%s/Installed/%s", prefix, name) >= sizeof lp)
        fail(prefix, zwhy("name too long"));
    u32 n;
    char *t = zslurp(lp, LISTMAX, &n);
    if (!t)
        fail(name, "not installed (zine list shows what is)");
    int removed = 0;
    char head[ZP_MAX + 64];
    snprintf(head, sizeof head, "%s", t);
    if (strchr(head, '\n'))
        *strchr(head, '\n') = 0;
    /* the menu's lines first, then the files, the folders last (deepest first: the list is in the order made) */
    char *mt = menu_text();
    int mchanged = 0;
    for (char *l = t; l && *l;) {
        char *e = strchr(l, '\n');
        if (e) *e = 0;
        if (l[0] == 'm' && l[1] == ' ' && mt && strstr(l + 2, " = zine -")) {
            u32 before = strlen(mt);
            char q[ZP_MAX];
            if (line_path(l + 2, q))
                menu_drop(mt, q);
            mchanged |= strlen(mt) != before;
        } else if ((l[0] == 'f' || l[0] == 'l') && l[1] == ' ') {
            if (!allowed(l + 2, name))
                dprintf(2, "zine: uninstall: %s: not under the prefix's own folders: left alone\n", l + 2);
            else if (named_elsewhere(l + 2, name, 0)) {
                hand_over(l, name);
                dprintf(1, "zine: uninstall: %s: kept (another program's install put it there too)\n", l + 2);
            }
            else if (sys_unlink(l + 2) == 0)
                removed++;
        } else if (l[0] == 's' && l[1] == ' ' && !named_elsewhere(l + 2, name, 1))
            us_drop(l + 2);
        if (e) *e = '\n';
        l = e ? e + 1 : 0;
    }
    if (mt && mchanged)
        menu_write(mt);
    free(mt);
    int isset = 0;                      /* (d138) */
    char *last = t + strlen(t);         /* the d lines from the end: a folder made inside another goes first */
    while (last > t) {
        char *b = last - 1;
        if (*b == '\n') *b = 0;
        while (b > t && b[-1] != '\n')
            b--;
        if (b[0] == 'd' && b[1] == ' ') {
            const char *p = b + 2;
            char w[ZP_MAX];
            snprintf(w, sizeof w, "%s/Work/%s", prefix, name);
            if (!strcmp(p, w) && !strstr(head, ", by its installer:"))
                isset |= dk_read(p, 0), rm_r(p);                /* the program's own folder, whole */
            else if (allowed(p, name) && sys_rmdir(p) == -ENOTEMPTY && !quiet)  /* only when empty */
                dprintf(1, "zine: uninstall: %s: kept (it holds files made since)\n", p);
        }
        last = b;
    }
    free(t);
    sys_unlink(lp);
    if (!quiet)                         /* (an upgrade keeps them) */
        sect_edit(0, 0, 0, 0);
    if (!quiet && isset)
        dprintf(1, "%s: uninstalled, with its disks and what its programs saved on them\n", name);
    else if (!quiet)
        dprintf(1, "%s: uninstalled (%d files removed)\n", name, removed);
    return 0;
}

/* ---- add (24): a library or a font from the user's own files into SYS:, listed in Installed/added (zine uninstall
 * added takes them out again); one there already is replaced: this file was chosen ---- */
#define ADDED "added"
static void put(const char *s, const char *d, char kind)
{
    u32 l = strlen(d);
    char *t = malloc(l + 5);
    if (!t)
        fail(s, zwhy("out of memory"));
    memcpy(t, d, l);
    strcpy(t + l, ".new");
    sys_unlink(t);
    if (copy_file(s, t, 0) < 0 || sys_rename(t, d) < 0) {
        sys_unlink(t);
        fail(d, zwhy("cannot be written"));
    }
    free(t);
    char *had = zslurp(listp, LISTMAX, 0), line[ZP_MAX + 4];
    snprintf(line, sizeof line, "%c %s\n", kind, d);
    if (!had || !strstr(had, line))
        note(kind, d);
    free(had);
}
static int is_font(const char *p)       /* a font's contents file: FCH_ID, TFCH_ID or OFCH_ID first */
{
    u8 b[2];
    int fd = sys_open(p, O_RDONLY), n = fd < 0 ? 0 : sys_read(fd, b, 2);
    if (fd >= 0)
        sys_close(fd);
    return n == 2 && b[0] == 0x0F && (b[1] == 0 || b[1] == 2 || b[1] == 3);
}
static void add_font(const char *src, const char *base)
{
    char dir[ZP_MAX], stem[64];
    u32 dl = (u32)(base - src), sl = strlen(base) - 5;
    if (dl >= sizeof dir || !sl || sl >= sizeof stem)
        fail(src, zwhy("name too long"));
    memcpy(dir, src, dl), dir[dl] = 0;
    memcpy(stem, base, sl), stem[sl] = 0;
    char *from = sub(dl ? dir : ".", stem), **nm;       /* its sizes: the folder of its name beside it */
    if (!from)
        fail(src, "the folder with its sizes is not beside it");
    char *f = pj(prefix, "SYS/Fonts"), *to = pj(f, stem), *d = pj(f, base);
    sys_mkdir(f);
    if (!exists(to) && sys_mkdir(to) == 0)
        note('d', to);
    int k = dir_list(from, &nm), n = 0;
    for (int i = 0; i < k; i++) {
        char *s = pj(from, nm[i]), *t = pj(to, nm[i]);
        if (!is_dir(s))
            put(s, t, 'f'), n++;
        free(s), free(t);
    }
    if (k >= 0)
        dir_free(nm, k);
    if (!n)
        fail(src, "the folder with its sizes is empty");
    put(src, d, 'f');                   /* (last: a font is there when its sizes are) */
    free(from), free(f), free(to), free(d);
}
static int add(int n, char **files)
{
    static const struct { char end[12], dir[20]; } to[] = { { ".library", "SYS/Libs" }, { ".class", "SYS/Libs" }, { ".device", "SYS/Devs" },
        { ".gadget", "SYS/Libs/gadgets" }, { ".image", "SYS/Libs/images" }, { ".datatype", "SYS/Libs/datatypes" },
        { ".mcc", "SYS/Libs/MUI" }, { ".mcp", "SYS/Libs/MUI" }, { ".mui", "SYS/Libs/MUI" } };
    if ((u32)snprintf(listp, sizeof listp, "%s/Installed/" ADDED, prefix) >= sizeof listp)
        fail(prefix, zwhy("name too long"));
    if ((listfd = sys_open(listp, O_WRONLY | O_CREAT | O_APPEND)) < 0)
        fail(listp, zwhy("cannot be written"));
    for (int i = 0; i < n; i++) {
        const char *s = files[i], *b = strrchr(s, '/') ? strrchr(s, '/') + 1 : s;
        struct ustat st;
        int r = sys_stat(s, &st);
        u32 k = 0;
        if (r < 0)
            fail(s, zstrerror(r));
        while (k < sizeof to / sizeof to[0] && !ends(b, to[k].end))
            k++;
        if ((st.mode & S_IFMT) == S_IFREG && ends(b, ".font") && is_font(s))
            add_font(s, b);
        else if ((st.mode & S_IFMT) == S_IFREG && k < sizeof to / sizeof to[0] && hunk_file(s)) {
            char *d = pj(prefix, to[k].dir), *t = pj(d, b);
            sys_mkdir(d);
            put(s, t, 'l');
            free(d), free(t);
        } else
            fail(s, "not an AmigaOS library or font (an archive: zine install)");
        dprintf(1, "%s: added\n", b);
    }
    return 0;
}

/* ---- list ---- */
static int list(void)
{
    char *d = pj(prefix, "Installed"), **nm;
    int k = dir_list(d, &nm);
    for (int i = 0; i < k; i++) {
        char *p = pj(d, nm[i]);
        u32 n;
        char *t = zslurp(p, LISTMAX, &n);
        dprintf(1, "%s\n", nm[i]);
        for (char *l = t; l && *l;) {
            char *e = strchr(l, '\n');
            if (e) *e = 0;
            if (l[0] == 'm' && l[1] == ' ')
                dprintf(1, "    %s\n", l + 2);
            else if (!strcmp(nm[i], ADDED) && (l[0] == 'l' || (l[0] == 'f' && ends(l, ".font"))))
                dprintf(1, "    %s\n", strrchr(l, '/') ? strrchr(l, '/') + 1 : l + 2);
            l = e ? e + 1 : 0;
        }
        free(t), free(p);
    }
    if (k >= 0)
        dir_free(nm, k);
    free(d);
    return 0;
}

/* ---- workbench (23): PREFIX/Workbench, a link to the folder with the user's own AmigaOS files; the programs with a
 * tool icon in its drawers of programs are in the Amiga menu, by the link's path (23.14) ---- */
static int wb_menu(const char *l, int on)
{
    char *mt = menu_text(), key[ZP_MAX + 16];
    int n = 0;
    if (!mt)
        return -1;
    snprintf(key, sizeof key, "%s/", l);
    u32 was = strlen(mt);
    menu_drop(mt, key);                 /* an earlier Workbench's lines out */
    if (strlen(mt) != was && menu_write(mt) < 0)
        n = -1;
    free(mt);
    static const char *const drawers[] = { "Utilities", "Tools", "Programs" };
    char **nm;
    int k = on && n == 0 ? dir_list(l, &nm) : -1;
    for (int i = 0; i < k; i++)
        for (u32 d = 0; d < sizeof drawers / sizeof drawers[0]; d++)
            if (ieq(nm[i], drawers[d])) {
                char *p = pj(l, nm[i]);
                n += entries(p, 1);
                free(p);
            }
    if (k >= 0)
        dir_free(nm, k);
    return n;
}
static int workbench(const char *dir)
{
    char *l = pj(prefix, "Workbench"), t[ZP_MAX];
    struct ustat st;
    int n = sys_readlink(l, t, sizeof t - 1);
    if (!dir) {
        t[n > 0 ? n : 0] = 0;
        dprintf(1, "%s%s\n", n > 0 ? t : is_dir(l) ? l : "none", n > 0 && sys_stat(l, &st) < 0 ? " (not there now)" : "");
        return 0;
    }
    if (n < 0 && exists(l)) {
        say(l, "a folder of its own there, not a link: left as it is");
        return 1;
    }
    char b[ZP_MAX];
    if (strcmp(dir, "none")) {
        int r = zrealpath(dir, b, sizeof b);
        if (r < 0) {
            say(dir, zwhy("no such file or directory"));
            return 1;
        }
        char **nm;
        int k = dir_list(b, &nm), libs = 0;
        if (k < 0) {
            say(dir, zwhy("cannot read"));
            return 1;
        }
        for (int i = 0; i < k; i++)
            libs |= ieq(nm[i], "Libs");
        dir_free(nm, k);
        if (!libs) {
            say(dir, "no Libs folder in it: not a Workbench");
            return 1;
        }
    }
    if (n >= 0)
        sys_unlink(l);
    if (strcmp(dir, "none") && (n = sys_symlink(b, l)) < 0) {
        say(l, zstrerror(n));
        return 1;
    }
    n = wb_menu(l, strcmp(dir, "none"));
    if (n > 0)
        dprintf(1, "%s: %d program%s in the Amiga menu\n", b, n, n == 1 ? "" : "s");
    return n < 0;
}

/* ---- assign (26.3): the prefix's assigns file, "NAME: FOLDER" lines, read by the guest at each start ---- */
static int plain(const char *s, u32 n)    /* no blank, #, " or : (and in a name no /) in the first n */
{
    for (u32 i = 0; i < n; i++)
        if (strchr(" \t#\":", s[i]) || (s[i] == '/' && s[0] != '/'))
            return 0;
    return 1;
}
#define NOWN 12                          /* names in the assigns file, and for one program (the guest's table: 48) */
#define NFOLD 12                        /* folders of a name (the guest's NDIR) */
static const char *text_word(const char *l, const char *w)      /* the line's first word is w (any case): what follows it */
{
    while (*l == ' ' || *l == '\t')
        l++;
    while (*w && lower((u8)*l) == lower((u8)*w))
        l++, w++;
    return !*w && (!*l || *l == ' ' || *l == '\t' || *l == '\n') ? l : 0;
}
/* "NAME: FOLDER [FOLDER...]\n", the folders resolved, one with a blank in "..."; malloc'd */
static char *as_line(const char *name, char **dir, int n)
{
    char *o = malloc(strlen(name) + 4 + (u32)n * (ZP_MAX + 4)), b[ZP_MAX];
    if (!o)
        fail(name, zwhy("out of memory"));
    if (n > NFOLD)
        fail(name, "more than 12 folders for one name");
    strcpy(o, name);
    for (int i = 0; i < n; i++) {
        int r = zrealpath(dir[i], b, sizeof b);
        if (r < 0 || !is_dir(b))
            fail(dir[i], r < 0 ? zstrerror(r) : zwhy("not a directory"));
        if (strchr(b, '"') || strchr(b, '\n'))
            fail(dir[i], "a folder with \" in its name cannot be used");
        sprintf(o + strlen(o), !plain(b, strlen(b)) ? " \"%s\"" : " %s", b);
    }
    return strcat(o, "\n");
}
static void as_name(const char *name)
{
    u32 nl = strlen(name);
    if (nl < 2 || nl > 31 || name[0] == '/' || name[nl - 1] != ':' || !plain(name, nl - 1))
        fail(name, "not an assign's name (NAME: with its colon, at most 30 letters)");
    if (ieq(name, "SYS:") || ieq(name, "PROGDIR:"))
        fail(name, "ZINE's own: it cannot be set");
}
static void put_file(const char *f, const char *t)
{
    int r = cfg_write(f, t);
    if (r < 0)
        fail(f, zstrerror(r));
}
static int assign(const char *name, char **dir, int ndir)
{
    char *f = pj(prefix, "assigns"), *t = zslurp(f, 65536, 0);
    if (!t && zerrno != ENOENT)
        fail(f, zwhy("cannot be read"));
    if (!name) {
        for (char *l = t; l && *l;) {
            char *e = strchr(l, '\n');
            if (e) *e = 0;
            while (*l == ' ' || *l == '\t')
                l++;
            if (*l && *l != '#')
                dprintf(1, "%s\n", l);
            l = e ? e + 1 : 0;
        }
        return 0;
    }
    as_name(name);
    char *add = ndir == 1 && !strcmp(dir[0], "none") ? 0 : as_line(name, dir, ndir);
    char *n = malloc((t ? strlen(t) : 0) + (add ? strlen(add) : 0) + 2);
    if (!n)
        fail(name, zwhy("out of memory"));
    u32 o = 0;
    int k = 0;
    for (char *l = t; l && *l;) {       /* every line but this name's */
        char *e = strchr(l, '\n');
        u32 ll = e ? (u32)(e - l) : strlen(l);
        if (!text_word(l, name)) {
            const char *q = l;
            while (*q == ' ' || *q == '\t')
                q++;
            k += *q && *q != '#' && *q != '\n';
            memcpy(n + o, l, ll);
            o += ll;
            n[o++] = '\n';
        }
        l = e ? e + 1 : 0;
    }
    n[o] = 0;
    if (add && k >= NOWN)
        fail(name, "12 assigns are there already (zine assign NAME: none takes one out)");
    if (add)
        strcpy(n + o, add);
    put_file(f, n);
    return 0;
}

/* ---- set (27): one program's own settings. PREFIX/programs, "[PATH]" and under it "assign NAME: FOLDER..." and "stack N",
 * read by the guest at the program's start; its way to start is its line in the menu file, its screens' way a line of
 * ~/.config/zine/screens ---- */
/* the next section of t at or after l: its first line, *path its "[PATH]" copied, *end where it ends; 0: none */
static char *section(char *l, char *path, u32 cap, char **end)
{
    for (int in = 0; l && *l;) {
        char *e = strchr(l, '\n'), *nx = e ? e + 1 : l + strlen(l), *c = nx;
        if (*l == '[') {
            while (c > l && *c != ']')
                c--;
            if (c > l && (u32)(c - l) <= cap) {
                memcpy(path, l + 1, (u32)(c - l - 1));
                path[c - l - 1] = 0;
                in = 1;
            }
        }
        if (in) {
            for (*end = nx; **end && **end != '[';) {
                char *q = strchr(*end, '\n');
                *end = q ? q + 1 : *end + strlen(*end);
            }
            return l;
        }
        l = nx;
    }
    return 0;
}
static char *programs(char **f)
{
    *f = pj(prefix, "programs");
    char *t = zslurp(*f, 65536, 0);
    if (!t && zerrno != ENOENT)
        fail(*f, zwhy("cannot be read"));
    return t ? t : strdup("");
}
/* in path's section the line that begins with key (and for an assign its name) out, and line in, when there is one; a
 * section with nothing in it goes. path 0: the sections of programs in the prefix that are not there any more go */
static void sect_edit(const char *path, const char *key, const char *name, const char *line)
{
    char *f, *t = programs(&f), *end = t, sp[ZP_MAX];
    if (!t || !*t) {
        if (!line)
            return;
    }
    u32 cap = t ? strlen(t) : 0;
    char *o = malloc(cap + (line ? strlen(line) : 0) + (path ? strlen(path) : 0) + 16);
    if (!t || !o)
        fail(f, zwhy("out of memory"));
    u32 n = 0;
    int done = 0, k = 0;
    char *at = t;
    for (char *s; (s = section(at, sp, sizeof sp, &end)); at = end) {
        memcpy(o + n, at, (u32)(s - at)), n += (u32)(s - at);
        if (!path ? !(below(sp, prefix) && !exists(sp)) : strcmp(sp, path)) {
            memcpy(o + n, s, (u32)(end - s)), n += (u32)(end - s);
            continue;
        }
        if (!path || done)
            continue;
        u32 was = n;
        int some = 0;
        for (char *l = s; l < end;) {
            char *e = strchr(l, '\n'), *nx = e ? e + 1 : end;
            const char *v = text_word(l, key);
            if (l != s && v && (!name || text_word(v, name))) {
                l = nx;
                continue;
            }
            k += l != s && text_word(l, "assign");
            some |= l != s && *l != '\n';
            memcpy(o + n, l, (u32)(nx - l)), n += (u32)(nx - l);
            if (o[n - 1] != '\n')
                o[n++] = '\n';
            l = nx;
        }
        while (n > was && n > 1 && o[n - 1] == '\n' && o[n - 2] == '\n')
            n--;
        if (line)
            strcpy(o + n, line), n += strlen(line);
        if (!some && !line)
            n = was;
        done = 1;
    }
    u32 rest = strlen(at);
    memcpy(o + n, at, rest), n += rest;
    if (path && !done && line) {
        if (n && o[n - 1] != '\n')
            o[n++] = '\n';
        n += (u32)sprintf(o + n, "[%s]\n%s", path, line);
    }
    o[n] = 0;
    if (line && name && k >= NOWN)
        fail(name, "12 assigns of its own are there already");
    if (strcmp(o, t))
        put_file(f, o);
    free(f), free(t), free(o);
}
static char *screens_file(void)
{
    const char *h = getenv("HOME");
    char *p = h && *h ? pj(h, ".config/zine/screens") : 0;
    if (!p)
        fail("screens", "no home folder");
    return p;
}
static int set(char *who, const char *what, char **v, int n, int label)
{
    static const char *const way[] = { "window", "shell", "machine" };
    char path[ZP_MAX], sp[ZP_MAX], *mt = menu_text(), *mine = 0;
    int lines = 0;
    path[0] = 0;
    if (!mt)
        return 1;
    if (!label && (zrealpath(who, path, sizeof path) < 0 || !exists(path) || (is_dir(path) && !dk_read(path, 0))))
        path[0] = 0;
    label = !path[0];
    if (!label && !starts(path))
        fail(who, "not an AmigaOS program");
    for (char *l = mt; *l;) {           /* its lines in the menu: by the label, or by the file */
        char *e = strchr(l, '\n'), *nx = e ? e + 1 : l + strlen(l), *q = strstr(l, " = ");
        if (q && q < nx && *l != '#') {
            int hit;
            if (label) {
                *q = 0;
                hit = ieq(l, who);
                *q = ' ';
            } else
                hit = line_path(l, sp) && zrealpath(sp, sp, sizeof sp) >= 0 && !strcmp(sp, path);
            if (hit)
                mine = l, lines++;
        }
        l = nx;
    }
    if (label) {
        if (lines != 1)
            fail(who, lines ? "more than one line of the Amiga menu has this name: give the program's file" :
                              "no AmigaOS program, and no line of the Amiga menu");
        if (!line_path(mine, sp) || zrealpath(sp, path, sizeof path) < 0 || !starts(path))
            fail(who, "its line in the Amiga menu starts no program of its own");
    }
    const char *base = strrchr(path, '/') + 1;
    /* its way to start: the letter of "zine -w", when the line is nothing more */
    char *c = lines ? strstr(mine, " = ") + 3 : 0;
    if (c && !strncmp(c, "/bin/", 5))
        c += 5;
    c = c && !strncmp(c, "zine -", 6) && strchr("wgt", c[6]) && c[7] == ' ' && c[8] != '-' ? c + 6 : 0;
    if (!what) {
        char *f, *t = programs(&f), *end, *sf = screens_file(), val[16];
        for (char *s = t; t && (s = section(s, sp, sizeof sp, &end)); s = end)
            if (!strcmp(sp, path)) {
                char *l = strchr(s, '\n');
                if (l && l + 1 < end)
                    sys_write(1, l + 1, (u32)(end - l - 1));
                break;
            }
        if (cfg_last(sf, base, 0, val, sizeof val) > 0)
            dprintf(1, "screen %s\n", val);
        if (lines == 1 && c)
            dprintf(1, "start %s\n", way[*c == 'w' ? 0 : *c == 'g' ? 1 : 2]);
        return 0;
    }
    if (!strcmp(what, "assign") && n >= 2) {
        as_name(v[0]);
        char *l = n == 2 && !strcmp(v[1], "none") ? 0 : as_line(v[0], v + 1, n - 1), *w = l ? malloc(strlen(l) + 8) : 0;
        if (l && !w)
            fail(v[0], zwhy("out of memory"));
        if (w)
            strcat(strcpy(w, "assign "), l);
        sect_edit(path, "assign", v[0], w);
        return 0;
    }
    if (n != 1)
        return -1;
    if (!strcmp(what, "stack")) {
        char b[32], *e = v[0];
        u32 k = 0;
        while (*e >= '0' && *e <= '9' && k < 10000000)
            k = k * 10 + (u32)(*e++ - '0');
        if (strcmp(v[0], "none") && (*e || k < 32768 || k > 1u << 20))
            fail(v[0], "a stack is 32768 to 1048576 bytes, or none (the standard one)");
        snprintf(b, sizeof b, "stack %u\n", k);
        sect_edit(path, "stack", 0, strcmp(v[0], "none") ? b : 0);
        return 0;
    }
    if (!strcmp(what, "screen")) {
        int no = !strcmp(v[0], "none"), r;
        if (!no && strcmp(v[0], "window") && strcmp(v[0], "full"))
            return -1;
        if (!strcmp(base, "default") || !strcmp(base, "key"))
            fail(base, "a word of the file of screens: this program's cannot be set");
        char *sf = screens_file();
        if ((r = cfg_last(sf, base, no ? "" : v[0], 0, 0)) < 0)
            fail(sf, zstrerror(r));
        return 0;
    }
    if (!strcmp(what, "start")) {
        int k = 0;
        while (k < 3 && strcmp(v[0], way[k]))
            k++;
        if (k == 3)
            return -1;
        if (lines != 1)
            fail(who, lines ? "more than one line of the Amiga menu starts it: name one (-l LABEL)" : "not in the Amiga menu: nothing to change");
        if (!c)
            fail(who, "its line in the Amiga menu is more than zine and the program: change it there");
        if (k != 2 && is_dir(path))
            fail(who, "a set of disks starts on the whole machine");
        *c = "wgt"[k];
        return menu_write(mt) < 0;
    }
    return -1;
}

static int take(void) { return lockfd = sys_open(lockp, O_WRONLY | O_CREAT | O_EXCL); }
static void lock(void)                  /* again, after a script: the others are short */
{
    for (int i = 0; i < 100 && take() < 0; i++)
        sys_sleep(10);
    if (lockfd < 0)
        say(lockp, "held for long: going on without it");
}
static void unlock(void)
{
    sys_close(lockfd), lockfd = -1;
    sys_unlink(lockp);
}

static const char USAGE[] = "usage: zine install [-c] [-t] [-s SCRIPT] ARCHIVE [NAME] | zine install [-g] DISK.adf... [NAME]\n"
                            "       zine uninstall NAME | zine list\n"
                            "       zine add FILE... | zine workbench [FOLDER | none]\n"
                            "       zine assign [NAME: FOLDER... | NAME: none]\n"
                            "       zine set [-l] PROGRAM [assign NAME: FOLDER... | assign NAME: none | stack BYTES | stack none |\n"
                            "                screen window|full|none | start window|shell|machine]\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    if (argc < 2)
        zusage(USAGE);
    verb = argv[1];
    int ins = !strcmp(verb, "install"), un = !strcmp(verb, "uninstall"), ls = !strcmp(verb, "list"),
        wb = !strcmp(verb, "workbench"), ad = !strcmp(verb, "add"),
        as = !strcmp(verb, "assign"), se = !strcmp(verb, "set"), byl = 0,
        ru = !strcmp(verb, "run");      /* zine's own word for zine DISK.adf...: run OPTION|- DISK.adf... */
    if (se && argc > 2 && (!strcmp(argv[2], "-l") || !strcmp(argv[2], "--")))
        byl = argv[2][1] == 'l', argc--, argv++;
    int copy = 0, text = 0, win = 0;
    const char *which = 0;
    if (ins)
        for (; argc > 2 && argv[2][0] == '-' && argv[2][1]; argc--, argv++) {
            if (!strcmp(argv[2], "--")) {
                argc--, argv++;
                break;
            }
            if (!strcmp(argv[2], "-c"))
                copy = 1;
            else if (!strcmp(argv[2], "-t"))
                text = 1;
            else if (!strcmp(argv[2], "-g"))
                win = 1;
            else if (!strcmp(argv[2], "-s") && argc > 3)
                which = argv[3], argc--, argv++;
            else
                zbadopt(argv[2], USAGE);
        }
    int nd = 0;                         /* disk images: a set (d138); one more word is its name */
    while (ins && !copy && !text && !which && 2 + nd < argc && dk_image(argv[2 + nd]))
        nd++;
    if ((win && !nd) || (ins && (argc < 3 || argc > (nd ? 3 + nd : 4))) || (un && argc != 3) || (ls && argc != 2) || (wb && argc > 3) || (ad && argc < 3) || (ru && argc < 4) ||
        (as && argc == 3) || (se && (argc < 3 || argc == 4)) || !(ins || un || ls || wb || ad || as || se || ru))
        zusage(USAGE);
    if (zp_where(prefix, sizeof prefix) < 0)
        fail("the prefix", zwhy("name too long"));
    zp_make(prefix);
    char *in = pj(prefix, "Installed");
    sys_mkdir(in);
    free(in);
    if (ls)
        return list();
    if (wb && argc == 2)
        return workbench(0);
    if (as && argc == 2)
        return assign(0, 0, 0);
    if (se && argc == 3)
        return set(argv[2], 0, 0, 0, byl);
    /* the lock: in the user's own folder of /tmp (a RAM disk: a crash or a reboot leaves no stale lock behind) */
    if (zp_tmp(lockp, sizeof lockp - 16) < 0) {
        say(lockp, "not this user's own folder");
        return 1;
    }
    strcat(lockp, "/install.lock");
    if (take() < 0) {
        say(lockp, "another install, uninstall, add, assign, set or workbench is running (remove the file if none is)");
        return 1;
    }
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGHUP, on_sig);
    int r = ru ? run_disks(argc - 3, argv + 3, argv[2][1] ? argv[2] : 0) : se ? set(argv[2], argv[3], argv + 4, argc - 4, byl) : as ? assign(argv[2], argv + 3, argc - 3) : ad ? add(argc - 2, argv + 2) : wb ? workbench(argv[2]) : ins && nd ? install_disks(nd, argv + 2, argc == 3 + nd ? argv[2 + nd] : 0, win) : ins ? install(argv[2], argc == 4 ? argv[3] : 0, which, copy, text) : uninstall(argv[2], 0);
    cleanup();
    if (r < 0)
        zusage(USAGE);
    return r;
}
