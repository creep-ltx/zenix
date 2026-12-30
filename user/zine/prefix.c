/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest prefix tool, /lib/zine/prefix (DESIGN D57, docs/d57-zine-guest.md 15.3 and 15.14): `zine install`,
 * `zine uninstall` and `zine list`, run by zine after it gave up its set-user-id (always as the user). An archive is
 * untrusted: Zenix's own unlha/unlzx unpacks it (no name leads out of its folder, no link is made, the unpacked total
 * is limited), nothing in it is run, every name that reaches a menu command is quoted, and uninstall removes only
 * what the prefix's own list (Installed/NAME, never inside the archive's folder) names under the prefix. */
#include "../usys.h"
#include "../libz.h"
#include "zprefix.h"
typedef unsigned char u8;

#define MAXENT 512                      /* entries an install (Aminet tools are small) */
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
/* the folder of name n (without regard to case) inside p, malloc'd, or 0 */
static char *sub(const char *p, const char *n)
{
    char **nm;
    int k = dir_list(p, &nm);
    char *r = 0;
    for (int i = 0; i < k && !r; i++)
        if (ieq(nm[i], n)) {
            r = pj(p, nm[i]);
            if (!is_dir(r))
                free(r), r = 0;
        }
    if (k >= 0)
        dir_free(nm, k);
    return r;
}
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
/* the text without its lines equal to line (each "\n"-ended) */
static void menu_drop(char *t, const char *line)
{
    u32 l = strlen(line);
    for (char *p = t; *p;) {
        char *e = strchr(p, '\n');
        u32 n = e ? (u32)(e - p) : strlen(p);
        if (n == l && !memcmp(p, line, l))
            memmove(p, p + n + (e != 0), strlen(p + n + (e != 0)) + 1);
        else
            p += n + (e != 0);
    }
}
/* the menu line of a program at path: "LABEL = zine -w 'PATH'" (15.14 review 1: the path quoted for sh -c; the label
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
    snprintf(o, cap, "%s = zine %s %s", k ? lb : "Amiga program", wb ? "-w" : "-g", q);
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
static int entries(const char *prog, int icons)     /* icons: only programs with a tool icon */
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
                else if (tools || icons ? t : n < MAXTOOLS) {
                    char *mt = menu_text(), line[ZP_MAX * 5];
                    if (mt) {
                        menu_line(line, sizeof line, nm[i], p, t);
                        menu_drop(mt, line);
                        u32 l = strlen(mt);
                        char *nt = malloc(l + strlen(line) + 3);
                        if (nt) {
                            memcpy(nt, mt, l + 1);
                            if (l && nt[l - 1] != '\n')
                                strcat(nt, "\n");
                            strcat(nt, line);
                            strcat(nt, "\n");
                            note('m', line);
                            if (menu_write(nt) == 0)
                                n++;
                            free(nt);
                        }
                        free(mt);
                    }
                } else if (!tools && !icons)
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
static int install(const char *arc, const char *want)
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
    {   /* an unpack folder an install that crashed left (18): the lock is ours, so every .inst-N is a dead one's */
        char **nm, *w = path_join(prefix, "Work");
        int k = w ? dir_list(w, &nm) : -1;
        for (int i = 0; i < k; i++)
            if (!strncmp(nm[i], ".inst-", 6)) {
                char *q = path_join(w, nm[i]);
                if (q && rm_r(q) == 0)
                    dprintf(1, "zine: install: an unpack folder left by an earlier install removed (%s)\n", nm[i]);
                free(q);
            }
        if (k >= 0)
            dir_free(nm, k);
        free(w);
    }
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
        fail(arc, "more than 512 entries: not a tool zine install takes");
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
    if (exists(dest)) {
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
    char *inst = 0;
    struct ustat st;
    for (const char *s = "Install"; !inst && s; s = 0) {    /* an Installer script is never run (5.3 item 4) */
        char **in;
        int m = dir_list(dest, &in);
        for (int i = 0; i < m && !inst; i++)
            if (!strncmp(in[i], s, 7) && !ends(in[i], ".info")) {
                char *p = pj(dest, in[i]);
                if (sys_stat(p, &st) == 0 && (st.mode & S_IFMT) == S_IFREG && !hunk_file(p))
                    inst = strdup(in[i]);
                free(p);
            }
        if (m >= 0)
            dir_free(in, m);
    }
    if (inst)
        dprintf(1, "zine: install: %s: an Installer script, not run; the files were copied as zine install does\n", inst);
    free(inst);
    dprintf(1, "%s: installed in Work:%s (%d in the Amiga menu, %d libraries, %d font files, %d files kept)\n", name,
            name, menu, nlibs, nfonts, nkept);
    free(dest);
    undo = 0;
    cleanup();
    return 0;
}

/* ---- uninstall: only what the list names, only under the prefix's own folders (15.14 review 2) ---- */
static int allowed(const char *p, const char *name)
{
    if (strstr(p, "/../") || strstr(p, "/./") || ends(p, "/..") || ends(p, "/."))
        return 0;
    static const char *const ok[] = { "SYS/Libs/", "SYS/Fonts/", "SYS/Locale/", "SYS/C/", "SYS/Envarc/", "SYS/S/" };
    u32 pl = strlen(prefix);
    if (strncmp(p, prefix, pl) || p[pl] != '/')
        return 0;
    const char *r = p + pl + 1;
    for (u32 i = 0; i < sizeof ok / sizeof ok[0]; i++)
        if (!strncmp(r, ok[i], strlen(ok[i])) && r[strlen(ok[i])])
            return 1;
    char w[48];
    snprintf(w, sizeof w, "Work/%s", name);
    u32 wl = strlen(w);
    return !strncmp(r, w, wl) && (r[wl] == 0 || r[wl] == '/' || !strcmp(r + wl, ".info"));
}
static int named_elsewhere(const char *path, const char *name)   /* another install's list names it too */
{
    char *d = pj(prefix, "Installed"), **nm;
    int k = dir_list(d, &nm), r = 0;
    for (int i = 0; i < k && !r; i++) {
        if (!strcmp(nm[i], name))
            continue;
        char *p = pj(d, nm[i]);
        u32 n;
        char *t = zslurp(p, 65536, &n);
        if (t) {
            for (char *l = t; l && *l && !r;) {
                char *e = strchr(l, '\n');
                if (e) *e = 0;
                r = (l[0] == 'l' || l[0] == 'k') && l[1] == ' ' && !strcmp(l + 2, path);
                l = e ? e + 1 : 0;
            }
            free(t);
        }
        free(p);
    }
    if (k >= 0)
        dir_free(nm, k);
    free(d);
    return r;
}
static int uninstall(const char *name, int quiet)
{
    if (!good_name(name))
        fail(name, "not a name for a program");
    char lp[ZP_MAX];
    if ((u32)snprintf(lp, sizeof lp, "%s/Installed/%s", prefix, name) >= sizeof lp)
        fail(prefix, zwhy("name too long"));
    u32 n;
    char *t = zslurp(lp, 65536, &n);
    if (!t)
        fail(name, "not installed (zine list shows what is)");
    int removed = 0;
    /* the menu's lines first, then the files, the folders last (deepest first: the list is in the order made) */
    char *mt = menu_text();
    int mchanged = 0;
    for (char *l = t; l && *l;) {
        char *e = strchr(l, '\n');
        if (e) *e = 0;
        if (l[0] == 'm' && l[1] == ' ' && mt && strstr(l + 2, " = zine -")) {
            u32 before = strlen(mt);
            menu_drop(mt, l + 2);
            mchanged |= strlen(mt) != before;
        } else if ((l[0] == 'f' || l[0] == 'l') && l[1] == ' ') {
            if (!allowed(l + 2, name))
                dprintf(2, "zine: uninstall: %s: not under the prefix's own folders: left alone\n", l + 2);
            else if (l[0] == 'l' && named_elsewhere(l + 2, name))
                dprintf(1, "zine: uninstall: %s: kept (another program's install put it there too)\n", l + 2);
            else if (sys_unlink(l + 2) == 0)
                removed++;
        }
        if (e) *e = '\n';
        l = e ? e + 1 : 0;
    }
    if (mt && mchanged)
        menu_write(mt);
    free(mt);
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
            if (!strcmp(p, w))
                rm_r(p);                /* the program's own folder, whole */
            else if (allowed(p, name))
                sys_rmdir(p);           /* only when empty */
        }
        last = b;
    }
    free(t);
    sys_unlink(lp);
    if (!quiet)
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
    char *had = zslurp(listp, 65536, 0), line[ZP_MAX + 4];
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
        char *t = zslurp(p, 65536, &n);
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
    snprintf(key, sizeof key, " = zine -w '%s/", l);
    u32 was = strlen(mt);
    for (char *p = mt; *p;) {           /* an earlier Workbench's lines out */
        char *e = strchr(p, '\n'), *k = strstr(p, key), *nx = e ? e + 1 : p + strlen(p);
        if (k && k < nx)
            memmove(p, nx, strlen(nx) + 1);
        else
            p = nx;
    }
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

static const char USAGE[] = "usage: zine install ARCHIVE [NAME] | zine uninstall NAME | zine list\n"
                            "       zine add FILE... | zine workbench [FOLDER | none]\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    if (argc < 2)
        zusage(USAGE);
    verb = argv[1];
    int ins = !strcmp(verb, "install"), un = !strcmp(verb, "uninstall"), ls = !strcmp(verb, "list"),
        wb = !strcmp(verb, "workbench"), ad = !strcmp(verb, "add");
    if ((ins && (argc < 3 || argc > 4)) || (un && argc != 3) || (ls && argc != 2) || (wb && argc > 3) || (ad && argc < 3) ||
        !(ins || un || ls || wb || ad))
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
    /* the lock: in the user's own folder of /tmp (a RAM disk: a crash or a reboot leaves no stale lock behind) */
    if (zp_tmp(lockp, sizeof lockp - 16) < 0) {
        say(lockp, "not this user's own folder");
        return 1;
    }
    strcat(lockp, "/install.lock");
    lockfd = sys_open(lockp, O_WRONLY | O_CREAT | O_EXCL);
    if (lockfd < 0) {
        say(lockp, "another install, uninstall, add or workbench is running (remove the file if none is)");
        return 1;
    }
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGHUP, on_sig);
    int r = ad ? add(argc - 2, argv + 2) : wb ? workbench(argv[2]) : ins ? install(argv[2], argc == 4 ? argv[3] : 0) : uninstall(argv[2], 0);
    cleanup();
    return r;
}
