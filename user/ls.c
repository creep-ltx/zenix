/* SPDX-License-Identifier: GPL-2.0-only */
#include "pw.h"
#include "zcolors.h"
/* ls [-aAldRFht rSs1] [--color[=WHEN]] [file...]: list files. In a terminal the names come in columns; -l is the long
 * form. Names are coloured as GNU ls colours them with LS_COLORS unset (the same bytes), by default when the output
 * is a terminal (libz color_auto; GNU's own default is never). */
static int o_a, o_A, o_l, o_d, o_R, o_F, o_h, o_t, o_r, o_S, o_1, multi, tty, printed_any, color, color_lead;
struct ent { const char *name; struct ustat st; char link[64]; int islink; };
static const char *const mon[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };

static u32 now;                         /* the time ls started */
static void when(u32 t, char *out)      /* local time, by the offset of that date (libz zlocal) */
{
    struct zdt z;
    zldate(t, &z);
    int old = now > t ? now - t > 15552000u : t - now > 3600;
    if (old) snprintf(out, 20, "%s %2d  %d", mon[z.mon - 1], z.day, z.year);
    else snprintf(out, 20, "%s %2d %02d:%02d", mon[z.mon - 1], z.day, z.hour, z.min);
}
static void modestr(u32 m, char *s)
{
    u32 t = m & S_IFMT;
    s[0] = t == S_IFDIR ? 'd' : t == S_IFLNK ? 'l' : t == S_IFCHR ? 'c' : '-';
    for (int i = 0; i < 9; i++) s[1 + i] = (m & (0400u >> i)) ? "rwxrwxrwx"[i] : '-';
    if (m & 04000) s[3] = s[3] == 'x' ? 's' : 'S';              /* set-user-id */
    if (m & 02000) s[6] = s[6] == 'x' ? 's' : 'S';              /* set-group-id */
    if (m & 01000) s[9] = s[9] == 'x' ? 't' : 'T';              /* sticky */
    s[10] = 0;
}
static void sizestr(u32 sz, char *out)
{
    if (!o_h || sz < 1024) { snprintf(out, 16, "%u", sz); return; }
    u32 v = sz, u = 0; const char *un = "KMG";
    while (v >= 1024 * 10 && u < 2) { v /= 1024; u++; }
    if (v < 1024 * 10) { u32 whole = sz >> (10 * (u + 1)); u32 tenth = ((sz >> (10 * u)) % 1024) * 10 / 1024; if (whole < 10) { snprintf(out, 16, "%u.%u%c", whole, tenth, un[u]); return; } }
    snprintf(out, 16, "%u%c", sz >> (10 * (u + 1)), un[u]);
}
static int cmp(const void *a, const void *b)
{
    const struct ent *x = a, *y = b; int c;
    if (o_S) c = x->st.size < y->st.size ? 1 : x->st.size > y->st.size ? -1 : strcmp(x->name, y->name);
    else if (o_t) c = x->st.mtime < y->st.mtime ? 1 : x->st.mtime > y->st.mtime ? -1 : strcmp(x->name, y->name);
    else c = strcmp(x->name, y->name);
    return o_r ? -c : c;
}
static char suffix(const struct ent *e)
{
    if (!o_F) return 0;
    if (e->islink) return '@';
    u32 t = e->st.mode & S_IFMT;
    return t == S_IFDIR ? '/' : (e->st.mode & 0111) ? '*' : 0;
}
/* GNU's colours for a name (dircolors' defaults): directories (sticky, other-writable), links, set-user/group-id and
 * executable files; 0 for none. Directories, links and executables from DESIGN D64's table (dir, link, exec: GNU's
 * values by default); the four permission warnings fixed */
static char c_di[ZC_MAX], c_ln[ZC_MAX], c_ex[ZC_MAX];
static const char *lscolor(const struct ent *e)
{
    u32 m = e->st.mode, t = m & S_IFMT;
    if (e->islink) return c_ln;
    if (t == S_IFDIR) return (m & 01002) == 01002 ? "\033[30;42m" : (m & 2) ? "\033[34;42m" : (m & 01000) ? "\033[37;44m" : c_di;
    if (t == S_IFREG) return (m & 04000) ? "\033[37;41m" : (m & 02000) ? "\033[30;43m" : (m & 0111) ? c_ex : 0;
    return 0;
}
/* a name as it is written: on a terminal every control character is a '?' (zname_tty; GNU's way), into a pipe or a
 * file the bytes as they are */
static const char *shown(const char *s)
{
    static char b[ZPATH_MAX];
    if (!tty) return s;
    zname_tty(s, b, sizeof b);
    return b;
}
static void putname(const struct ent *e)
{
    const char *c = color ? lscolor(e) : 0, *nm = shown(e->name);
    if (!c || !*c) { oputs(nm); return; }
    if (!color_lead) { oputs("\033[0m"); color_lead = 1; }    /* GNU: a reset once, before the first coloured name */
    oputs(c); oputs(nm); oputs("\033[0m");
}
static void show(struct ent *v, int n)
{
    qsort(v, (u32)n, sizeof(struct ent), cmp);
    if (o_l) {
        u32 wl = 1, ws = 1, wu = 1, wg = 1;
        for (int i = 0; i < n; i++) {
            char b[16], nb[1];
            if (strlen(pw_name(v[i].st.uid, nb)) > wu) wu = strlen(pw_name(v[i].st.uid, nb));
            if (strlen(gr_name(v[i].st.gid, nb)) > wg) wg = strlen(gr_name(v[i].st.gid, nb));
            snprintf(b, 16, "%u", v[i].st.links); if (strlen(b) > wl) wl = strlen(b);
            sizestr(v[i].st.size, b); if (strlen(b) > ws) ws = strlen(b);
        }
        for (int i = 0; i < n; i++) {
            char ms[11], dt[20], sz[16], ln[16];
            modestr(v[i].st.mode, ms); when(v[i].st.mtime, dt); sizestr(v[i].st.size, sz); snprintf(ln, 16, "%u", v[i].st.links);
            oprintf("%s ", ms); for (u32 k = strlen(ln); k < wl; k++) oputc(' '); oprintf("%s ", ln);
            { char nb[1], un[32], gn[32]; strcpy(un, pw_name(v[i].st.uid, nb)); strcpy(gn, gr_name(v[i].st.gid, nb));
              oprintf("%s", un); for (u32 k = strlen(un); k < wu; k++) oputc(' '); oputc(' ');
              oprintf("%s", gn); for (u32 k = strlen(gn); k < wg; k++) oputc(' '); oputc(' '); }
            for (u32 k = strlen(sz); k < ws; k++) oputc(' ');
            oprintf("%s %s ", sz, dt); putname(&v[i]);
            char sf = suffix(&v[i]); if (sf && !v[i].islink) oputc(sf);
            if (v[i].islink) { oputs(" -> "); oputs(shown(v[i].link)); }
            oputc('\n');
        }
        return;
    }
    if (!tty || o_1) { for (int i = 0; i < n; i++) { putname(&v[i]); char sf = suffix(&v[i]); if (sf) oputc(sf); oputc('\n'); } return; }
    /* the columns by the names' widths on the console (DESIGN D28: a UTF-8 letter one column, a wide one two) */
    int w = 0; for (int i = 0; i < n; i++) { const char *nm = shown(v[i].name); int l = zu8cols(nm, strlen(nm)) + (suffix(&v[i]) ? 1 : 0); if (l > w) w = l; }
    w += 2; int cols = 80 / w; if (cols < 1) cols = 1;
    int rows = (n + cols - 1) / cols;
    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            int i = c * rows + r; if (i >= n) break;
            putname(&v[i]); char sf = suffix(&v[i]); const char *nm = shown(v[i].name); int l = zu8cols(nm, strlen(nm)) + (sf ? 1 : 0); if (sf) oputc(sf);
            if (c * rows + r + rows < n) for (int k = l; k < w; k++) oputc(' ');
        }
        oputc('\n');
    }
}
static int fill_bad;
/* GIVEN: the name's lstat from its directory's listing (DESIGN D49), else 0: asked here */
static void fill(struct ent *e, const char *path, const struct ustat *given)
{
    int le = 0;
    if (given) e->st = *given;
    else le = sys_lstat(path, &e->st);
    if (le < 0) {
        memset(&e->st, 0, sizeof e->st);
        if (le != -ENOENT) { dprintf(2, "ls: %s: %s\n", path, zstrerror(le)); fill_bad = 1; }   /* there but out of reach (a path too long) */
    }
    e->islink = (e->st.mode & S_IFMT) == S_IFLNK;
    e->link[0] = 0;
    if (e->islink) { int n = sys_readlink(path, e->link, 63); if (n < 0) n = 0; e->link[n] = 0;
                     if (n == 63 && (u32)e->st.size > 63) memcpy(e->link + 60, "...", 3); }   /* a longer target: shown cut */
}
static int list(const char *path, int top)
{
    struct ustat st;
    { int le = sys_lstat(path, &st); if (le < 0) { dprintf(2, "ls: %s: %s\n", path, le == -ENOENT ? "not found" : zstrerror(le)); return 1; } }
    int isdir = (st.mode & S_IFMT) == S_IFDIR;
    if (!isdir && (st.mode & S_IFMT) == S_IFLNK && !o_l && !o_d) { struct ustat t; if (sys_stat(path, &t) == 0 && (t.mode & S_IFMT) == S_IFDIR) { isdir = 1; st = t; } }
    if (!isdir || o_d) {
        struct ent *e = xmalloc(sizeof *e); e->name = path; fill(e, path, 0); show(e, 1); free(e); return 0;
    }
    if (multi || o_R) { if (printed_any) oputc('\n'); oprintf("%s:\n", shown(path)); }
    printed_any = 1;
    (void)top;
    /* the names come from the heap and grow as needed (libz dir_list): no limit but memory, and running out says so */
    char **names; struct ustat *sts; int rerr, nn = dir_list_stat(path, &names, &sts, &rerr);   /* stats where given (D49) */
    if (nn < 0) { dprintf(2, "ls: %s: %s\n", path, zwhy("cannot open")); return 1; }
    struct ent *v = malloc(((u32)nn + 2) * sizeof(struct ent));
    if (!v) { dprintf(2, "ls: %s: out of memory (%d names)\n", path, nn); dir_free(names, nn); free(sts); return 1; }
    int n = 0;
    u32 plen = (u32)strlen(path) + 1;
    for (int k = o_a ? -2 : 0; k < nn; k++) {          /* -a: . and .. too (dir_list leaves them out) */
        const char *nm = k == -2 ? "." : k == -1 ? ".." : names[k];
        if (k >= 0 && nm[0] == '.' && !o_a && !o_A) continue;
        struct ent *e = &v[n++]; e->name = nm;              /* names lives until v goes */
        const struct ustat *given = k >= 0 && sts && sts[k].mode ? &sts[k] : 0;
        if (given && (given->mode & S_IFMT) != S_IFLNK && plen + strlen(nm) < ZPATH_MAX - 1) { fill(e, nm, given); continue; }
        char *full = path_join(path, nm);   /* (no stat given, a link's target to read, or a path too long: as before) */
        if (full) fill(e, full, given); else { memset(&e->st, 0, sizeof e->st); e->islink = 0; e->link[0] = 0; dprintf(2, "ls: %s/%s: %s\n", path, nm, zwhy("cannot read")); }
        free(full);
    }
    show(v, n);
    int rc = 0;
    if (rerr) {                                        /* what could be read is shown; the rest is said to be missing */
        zerrno = rerr;
        dprintf(2, "ls: %s: %s\n", path, zwhy("cannot read all of it"));
        rc = 1;
    }
    if (o_R)
        for (int i = 0; i < n; i++)
            if ((v[i].st.mode & S_IFMT) == S_IFDIR && strcmp(v[i].name, ".") && strcmp(v[i].name, "..")) {
                char *full = path_join(path, v[i].name);
                if (full) rc |= list(full, 0); else { dprintf(2, "ls: %s/%s: %s\n", path, v[i].name, zwhy("cannot read")); rc = 1; }
                free(full);
            }
    dir_free(names, nn);
    free(sts);
    free(v);
    return rc;
}
int main(int argc, char **argv)
{
    static const char USAGE[] = "usage: ls [-aAldRFhtrSs1] [--color[=when]] [file...]\n";
    int i = 1, rc = 0, cmode = 2;
    zopt(argc, argv, USAGE);
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        if (argv[i][1] == '-') {
            if (!zcoloropt(argv[i], 1, &cmode)) zbadopt(argv[i], USAGE);
            continue;
        }
        for (const char *p = argv[i] + 1; *p; p++) {
            switch (*p) { case 'a': o_a = 1; break; case 'A': o_A = 1; break; case 'l': o_l = 1; break; case 'd': o_d = 1; break; case 'R': o_R = 1; break;
                case 'F': o_F = 1; break; case 'h': o_h = 1; break; case 't': o_t = 1; break; case 'r': o_r = 1; break; case 'S': o_S = 1; break; case '1': o_1 = 1; break; case 's': break;
                default: zbadch(*p, USAGE); }
        }
    }
    tty = sys_isatty(1);
    now = sys_time();
    if ((color = zcolor_on(cmode))) { zcolor(ZC_DIR, c_di); zcolor(ZC_LINK, c_ln); zcolor(ZC_EXEC, c_ex); }
    int n = argc - i; multi = n > 1;
    if (!n) { rc = list(".", 1); oflush(); return rc | fill_bad; }
    /* operands: everything that is not a directory is listed together first, sorted; then each directory */
    struct ent *files = xmalloc((u32)n * sizeof(struct ent)); int nf = 0;
    struct ent *dirs = xmalloc((u32)n * sizeof(struct ent)); int nd = 0;
    for (int k = 0; k < n; k++) {
        const char *a = argv[i + k];
        struct ustat st;
        { int le = sys_lstat(a, &st); if (le < 0) { dprintf(2, "ls: %s: %s\n", a, le == -ENOENT ? "not found" : zstrerror(le)); rc = 1; continue; } }
        int isdir = (st.mode & S_IFMT) == S_IFDIR;
        if ((st.mode & S_IFMT) == S_IFLNK && !o_l && !o_d) { struct ustat t; if (sys_stat(a, &t) == 0 && (t.mode & S_IFMT) == S_IFDIR) isdir = 1; }
        struct ent *e = (isdir && !o_d) ? &dirs[nd++] : &files[nf++];
        e->name = a; fill(e, a, 0);
    }
    if (nf) { show(files, nf); printed_any = 1; }
    qsort(dirs, (u32)nd, sizeof(struct ent), cmp);
    for (int k = 0; k < nd; k++) rc |= list(dirs[k].name, k == 0 && !nf);
    oflush();
    return rc | fill_bad;
}
