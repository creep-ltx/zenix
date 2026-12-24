/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-files: copy, move, delete (the system's cp -r, mv and rm -r, as files does: D48's rule, one copy of that
 * code), run with -v so each file done is a line on a pipe: the progress, counted against the files found first.
 * The window answers meanwhile (op_poll from the main loop); Esc stops it. Links and the trash are system calls in
 * the program (a rename: instant). The trash is freedesktop.org's layout: ~/.local/share/Trash/files and info/
 * NAME.trashinfo (Path=, DeletionDate=), and TOP/.Trash-UID on another filesystem, so a rename always does. */
#include "zfiles.h"

char op_line[96];
int op_done, op_total;
static int op_pid = -1, op_fd = -1, op_what, op_next, op_n, op_err, op_stop;
static char **op_src, **op_dsts, *op_dest, op_first[80], op_part[160];   /* op_dsts: a target each (mv one by one) */
static int op_plen;

int op_busy(void) { return op_pid > 0 || op_src != 0; }

static void op_free(void)
{
    for (int i = 0; i < op_n; i++) {
        free(op_src[i]);
        if (op_dsts)
            free(op_dsts[i]);
    }
    free(op_src);
    free(op_dsts);
    op_dsts = 0;
    free(op_dest);
    op_src = 0;
    op_dest = 0;
    op_n = 0;
}
/* files (and folders, for rm) under p, at most 100,000 counted, 24 levels */
static int count(const char *p, int dirs, int depth)
{
    struct ustat st;
    if (sys_lstat(p, &st) < 0)
        return 0;
    if ((st.mode & S_IFMT) != S_IFDIR || depth > 24)
        return 1;
    char **names;
    int n = dir_list(p, &names), c = dirs;
    for (int i = 0; i < n && c < 100000; i++) {
        char *q = path_join(p, names[i]);
        if (q)
            c += count(q, dirs, depth + 1);
        free(q);
    }
    if (n >= 0)
        dir_free(names, n);
    return c;
}
static const char *const verb[] = { "Copying", "Moving", "Linking", "Deleting", "Moving to the trash" };
/* the next batch of paths as one command: at most 200 paths and 7 KB of words (the kernel's 256 / 8 KB) */
static int batch(void)
{
    if (op_next >= op_n || op_stop)
        return 0;
    char *av[206];
    int k = 0, bytes = 0;
    av[k++] = op_what == OP_COPY ? "/bin/cp" : op_what == OP_MOVE || op_dsts ? "/bin/mv" : "/bin/rm";
    av[k++] = op_what == OP_COPY ? "-rv" : op_what == OP_MOVE || op_dsts ? "-v" : "-rv";
    if (op_dsts) {                      /* (one source to its own target: the trash's free name) */
        av[k++] = op_src[op_next];
        av[k++] = op_dsts[op_next++];
    } else
        while (op_next < op_n && k < 202 && bytes + (int)strlen(op_src[op_next]) < 7000) {
            bytes += (int)strlen(op_src[op_next]) + 1;
            av[k++] = op_src[op_next++];
        }
    if (op_dest && !op_dsts)
        av[k++] = op_dest;
    av[k] = 0;
    int fd[2];
    if (sys_pipe(fd) < 0)
        return -zerrno;
    int io[3] = { 0, fd[1], fd[1] };
    op_pid = sys_spawn(av[0], av, io);
    sys_close(fd[1]);
    if (op_pid < 0) {
        sys_close(fd[0]);
        int e = op_pid;
        op_pid = -1;
        return e;
    }
    op_fd = fd[0];
    op_plen = 0;
    if (verbose)
        dprintf(1, "zenith-files: run %s %s, %d paths%s%s\n", av[0], av[1], k - 2 - (op_dest != 0),
                op_dest ? " to " : "", op_dest ? op_dest : "");
    return 1;
}
static void finish(void)
{
    int what = op_what, stopped = op_stop;
    for (int i = 0; op_dsts && i < op_n; i++) {     /* a trash move that did not happen: its .trashinfo goes */
        struct ustat st;
        char *f = 0, ip[ZPATH_MAX + 32];
        for (char *q = strstr(op_dsts[i], "/files/"); q; q = strstr(q + 1, "/files/"))
            f = q;                      /* (the last: a home folder may hold "/files/" itself) */
        if (f && sys_lstat(op_dsts[i], &st) < 0) {
            snprintf(ip, sizeof ip, "%.*s/info/%s.trashinfo", (int)(f - op_dsts[i]), op_dsts[i], f + 7);
            sys_unlink(ip);
        }
    }
    op_free();
    if (stopped)
        snprintf(op_line, sizeof op_line, "Stopped after %d of %d", op_done, op_total);
    else if (op_err)
        snprintf(op_line, sizeof op_line, "%s", op_first[0] ? op_first : "failed");
    else
        snprintf(op_line, sizeof op_line, "%s: %d done", verb[what], op_done);
    if (verbose)
        dprintf(1, "zenith-files: op %d done %d of %d%s%s\n", what, op_done, op_total, op_err ? ": " : "",
                op_err ? op_first : "");
    op_total = 0;
    say("%s", op_line);
    reload();
}
int op_start(int what, char **src, int n, const char *dest)
{
    if (op_busy())
        return -EBUSY;
    op_what = what;
    op_done = op_total = op_err = op_stop = 0;
    op_first[0] = 0;
    if (what == OP_LINK || what == OP_TRASH) {      /* system calls, here and now */
        char **qs = what == OP_TRASH ? calloc((u32)n, sizeof *qs) : 0, **qd = qs ? calloc((u32)n, sizeof *qd) : 0;
        int nq = 0;                     /* (what a rename cannot move to the trash: a folder on ext2, mv copies it) */
        for (int i = 0; i < n; i++) {
            const char *b = strrchr(src[i], '/');
            b = b ? b + 1 : src[i];
            int r;
            if (what == OP_LINK) {
                char *t = path_join(dest, b);
                r = t ? sys_symlink(src[i], t) : -ENAMETOOLONG;
                free(t);
            } else {
                char td[ZPATH_MAX];
                r = trash_dir(src[i], td, sizeof td);
                if (r >= 0) {
                    /* a free name in the trash: NAME, NAME.2, NAME.3 ... */
                    char tp[ZPATH_MAX], ip[ZPATH_MAX + 16];
                    struct ustat st;
                    int k = 1, cut = 0;
                    do {
                        cut = snprintf(tp, sizeof tp, k == 1 ? "%s/%s" : "%s/%s.%d", td, b, k) >= (int)sizeof tp;
                        k++;
                    } while (!cut && sys_lstat(tp, &st) == 0 && k < 1000);
                    if (cut || sys_lstat(tp, &st) == 0)
                        r = cut ? -ENAMETOOLONG : -EEXIST;     /* (never over an earlier trashed item) */
                    else {
                        const char *tb = strrchr(tp, '/') + 1;
                        int dl = (int)strlen(td) - 6;   /* (td ends in "/files") */
                        snprintf(ip, sizeof ip, "%.*s/info/%s.trashinfo", dl, td, tb);
                        r = sys_rename(src[i], tp);
                    }
                    if (r == -EXDEV && qd && (qs[nq] = strdup(src[i])) && (qd[nq] = strdup(tp))) {
                        nq++;
                        r = 0;          /* (its .trashinfo now; mv moves it below) */
                        op_done--;
                    }
                    if (r >= 0) {
                        int fd = sys_open(ip, O_WRONLY | O_CREAT | O_TRUNC);
                        if (fd >= 0) {
                            struct zdt d;
                            zldate(sys_time(), &d);    /* (local time: the trash format's rule) */
                            char enc[ZPATH_MAX * 3 + 1];
                            int e = 0;
                            for (const u8 *p = (const u8 *)src[i]; *p && e < (int)sizeof enc - 4; p++)
                                if (*p > 0x20 && *p < 0x7F && *p != '%')
                                    enc[e++] = (char)*p;
                                else
                                    e += snprintf(enc + e, 4, "%%%02X", *p);
                            enc[e] = 0;
                            dprintf(fd, "[Trash Info]\nPath=%s\nDeletionDate=%04d-%02d-%02dT%02d:%02d:%02d\n", enc,
                                    d.year, d.mon, d.day, d.hour, d.min, d.sec);
                            sys_close(fd);
                        }
                    }
                }
            }
            if (r < 0 && !op_err++)
                snprintf(op_first, sizeof op_first, "%s: %s", b, zstrerror(r) ? zstrerror(r) : "failed");
            else if (r >= 0)
                op_done++;
        }
        op_total = n;
        if (nq) {                       /* the rest by mv, one by one, with the progress */
            op_src = qs;
            op_dsts = qd;
            op_n = nq;
            op_next = 0;
            op_total = op_done + nq;
            snprintf(op_line, sizeof op_line, "%s...", verb[what]);
            if (batch() > 0)
                return 0;
            op_free();
        } else {
            free(qs);
            free(qd);
        }
        if (op_err)
            snprintf(op_line, sizeof op_line, "%s%s", op_first, what == OP_TRASH ? " (Delete removes it for good)" : "");
        else
            snprintf(op_line, sizeof op_line, "%s: %d done", verb[what], op_done);
        if (verbose)
            dprintf(1, "zenith-files: op %d done %d of %d%s%s\n", what, op_done, n, op_err ? ": " : "",
                    op_err ? op_first : "");
        say("%s", op_line);
        reload();
        return 0;
    }
    op_src = calloc((u32)n, sizeof *op_src);
    if (!op_src)
        return -ENOMEM;
    for (int i = 0; i < n; i++)
        if (!(op_src[i] = strdup(src[i]))) {
            op_n = i;
            op_free();
            return -ENOMEM;
        }
    op_n = n;
    op_next = 0;
    op_dest = dest ? strdup(dest) : 0;
    for (int i = 0; i < n && what != OP_MOVE; i++)  /* (a move within a filesystem is a rename: one line each) */
        op_total += count(src[i], what == OP_DELETE, 0);
    if (what == OP_MOVE)
        op_total = n;
    snprintf(op_line, sizeof op_line, "%s...", verb[what]);
    int r = batch();
    if (r <= 0) {
        op_free();
        return r < 0 ? r : -EINVAL;
    }
    return 0;
}
/* a line of the command's output: a file done ('src' -> 'dst', removed 'x'), or its first error */
static void line(const char *s)
{
    if (s[0] == '\'' || !strncmp(s, "removed ", 8))
        op_done++;
    else if (!op_err++)
        snprintf(op_first, sizeof op_first, "%s", s);
}
void op_poll(void)
{
    if (op_pid <= 0)
        return;
    for (int loops = 0; loops < 8; loops++) {
        struct pollfd p = { op_fd, POLLIN, 0 };
        if (sys_evwait(&p, 1, 0) <= 0)
            break;
        char b[256];
        int n = sys_read(op_fd, b, sizeof b);
        if (n <= 0) {                   /* every writer gone: the command ended */
            sys_close(op_fd);
            op_fd = -1;
            int st = sys_wait(op_pid);
            op_pid = -1;
            if (op_plen) {
                op_part[op_plen] = 0;
                line(op_part);
                op_plen = 0;
            }
            if (st && !op_err++)
                snprintf(op_first, sizeof op_first, "%s failed", verb[op_what]);
            if (st || batch() <= 0)
                finish();
            return;
        }
        for (int i = 0; i < n; i++) {
            if (b[i] == '\n') {
                op_part[op_plen] = 0;
                line(op_part);
                op_plen = 0;
            } else if (op_plen < (int)sizeof op_part - 1)
                op_part[op_plen++] = b[i];
        }
    }
    if (op_total)
        snprintf(op_line, sizeof op_line, "%s %d of %d", verb[op_what], op_done < op_total ? op_done : op_total,
                 op_total);
}
void op_cancel(void)
{
    if (op_pid > 0) {
        op_stop = 1;
        sys_killsig(op_pid, SIGTERM);
    }
}

/* ---- the trash ---- */
static int mkdirs(const char *p)        /* p and its parents (as mkdir -p) */
{
    char b[ZPATH_MAX];
    if (strlen(p) >= sizeof b)
        return -ENAMETOOLONG;
    strcpy(b, p);
    for (char *s = b + 1; *s; s++)
        if (*s == '/') {
            *s = 0;
            sys_mkdir(b);
            *s = '/';
        }
    int r = sys_mkdir(b);
    struct ustat st;
    return r >= 0 || (sys_stat(b, &st) == 0 && (st.mode & S_IFMT) == S_IFDIR) ? 0 : r;
}
/* the mount holding the real path p: its path into top */
static void top_of(const char *p, char *top, int cap)
{
    struct umountinfo mi;
    u32 best = 0;
    snprintf(top, (u32)cap, "/");
    for (u32 i = 0; sys_mountinfo(i, &mi) == 0; i++) {
        u32 n = (u32)strlen(mi.path);
        if (n > 1 && !strncmp(p, mi.path, n) && (p[n] == '/' || !p[n]) && n > best) {
            best = n;
            snprintf(top, (u32)cap, "%s", mi.path);
        }
    }
}
int trash_dir(const char *path, char *out, int cap)
{
    char real[ZPATH_MAX], pt[ZPATH_MAX], ht[ZPATH_MAX], home[ZPATH_MAX];
    const char *h = getenv("HOME");
    if (!h || zrealpath(h, home, sizeof home) < 0)
        snprintf(home, sizeof home, "%s", h ? h : "/");
    char parent[ZPATH_MAX];                 /* (the item's folder resolved: the item itself may be a link) */
    snprintf(parent, sizeof parent, "%s", path);
    char *sl = strrchr(parent, '/');
    if (sl && sl != parent)
        *sl = 0;
    else
        strcpy(parent, "/");
    if (zrealpath(parent, real, sizeof real) < 0)
        return -zerrno;
    top_of(real, pt, sizeof pt);
    top_of(home, ht, sizeof ht);
    if (!strcmp(pt, ht))
        snprintf(out, (u32)cap, "%s/.local/share/Trash/files", strcmp(home, "/") ? home : "");
    else
        snprintf(out, (u32)cap, "%s/.Trash-%d/files", pt, sys_getuid());
    int r = mkdirs(out);
    if (r < 0)
        return r;
    char info[ZPATH_MAX];
    snprintf(info, sizeof info, "%.*s/info", (int)strlen(out) - 6, out);
    return mkdirs(info);
}
int in_trash(void)
{
    if (!L.dir)
        return 0;
    int n = (int)strlen(L.dir);
    const char *s = strstr(L.dir, "/.Trash-");
    return (n >= 12 && !strcmp(L.dir + n - 12, "/Trash/files")) ||
           (s && n >= 6 && !strcmp(L.dir + n - 6, "/files") && strchr(s + 1, '/') == L.dir + n - 6);
}
static int unhex(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
int trash_restore(int *nok)
{
    int bad = 0;
    *nok = 0;
    for (int i = 0; i < L.n; i++) {
        if (!(L.e[i].fl & F_SEL))
            continue;
        char ip[ZPATH_MAX + 32];
        snprintf(ip, sizeof ip, "%.*s/info/%s.trashinfo", (int)strlen(L.dir) - 6, L.dir, NM(&L, i));
        u32 n;
        char *f = zslurp(ip, 8192, &n), *p = f ? strstr(f, "\nPath=") : 0;
        char dst[ZPATH_MAX];
        int k = 0;
        for (p = p ? p + 6 : 0; p && *p && *p != '\n' && k < (int)sizeof dst - 1; p++)
            if (*p == '%' && unhex(p[1]) >= 0 && unhex(p[2]) >= 0) {
                dst[k++] = (char)(unhex(p[1]) * 16 + unhex(p[2]));
                p += 2;
            } else
                dst[k++] = *p;
        dst[k] = 0;
        free(f);
        struct ustat st;
        char *src = ent_path(i);
        int r = !k || dst[0] != '/' ? -ENOENT : sys_lstat(dst, &st) == 0 ? -EEXIST : src ? sys_rename(src, dst) : -ENOMEM;
        free(src);
        if (r < 0) {
            if (!bad++)
                say("%s: %s", NM(&L, i), zstrerror(r) ? zstrerror(r) : "cannot be restored");
        } else {
            sys_unlink(ip);
            ++*nok;
            if (L.e[i].fl & F_INFO) {   /* (its Amiga icon went to the trash with it: back with it too) */
                char si[ZPATH_MAX + 8], di[ZPATH_MAX + 8], ii[ZPATH_MAX + 48];
                snprintf(si, sizeof si, "%s/%s.info", L.dir, NM(&L, i));
                snprintf(di, sizeof di, "%s.info", dst);
                snprintf(ii, sizeof ii, "%.*s/info/%s.info.trashinfo", (int)strlen(L.dir) - 6, L.dir, NM(&L, i));
                if (sys_rename(si, di) >= 0)
                    sys_unlink(ii);
            }
        }
    }
    return bad;
}
int trash_empty(void)
{
    char td[ZPATH_MAX];
    const char *h = getenv("HOME");
    snprintf(td, sizeof td, "%s/.local/share/Trash", h && strcmp(h, "/") ? h : "");
    char *src[2];
    src[0] = path_join(td, "files");
    src[1] = path_join(td, "info");
    int r = src[0] && src[1] ? op_start(OP_DELETE, src, 2, 0) : -ENOMEM;
    free(src[0]);
    free(src[1]);
    return r;
}
