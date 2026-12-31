/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's commands (DESIGN D57, docs/d57-zine-guest.md 22.5): dos Execute and SystemTagList. There is no
 * AmigaOS Shell here, so a command line is done by what Zenix has:
 *  - an AmigaOS program (the current folder, a path, C:) runs as a guest of its own, `zine -g`, with the line's
 *    arguments and redirections; the caller waits, its other tasks and its interrupts go on (a player plays on);
 *  - Assign is the assign table's (gdos.c); Execute reads a file of command lines;
 *  - LhA's and LZX's "x" and "e" are unlha and unlzx, Delete is the runtime's own (ALL: rm -r): what programs that
 *    read archives ask for (HippoPlayer);
 *  - CPU prints what the machine is;
 *  - another command of AmigaOS's C: or Shell is not run and says so; a name that is nothing is ERROR_OBJECT_NOT_FOUND.
 * Written from the AmigaDOS Manual and the dos autodocs (behaviour), the NDK's numbers. */
#include "guest.h"
#include "zpath.h"

#define PMAX 256
#define LINEMAX 512
#define NWORD 16
#define SCRIPTMAX 8192
#define ERROR_NO_FREE_STORE 103
#define ERROR_LINE_TOO_LONG 120
#define ERROR_REQUIRED_ARG_MISSING 116
#define ERROR_FILE_NOT_OBJECT 121
#define ERROR_OBJECT_NOT_FOUND 205
#define ERROR_OBJECT_WRONG_TYPE 212
#define ERROR_DELETE_PROTECTED 222
#define RETURN_ERROR 10
#define RETURN_FAIL 20

u32 g_SetIoErr(u32 e);
void c_Delay(u32 ticks);
u32 c_Output(void);
u32 g_Close(u32 fh);
u32 g_DeleteFile(const char *name);
u32 g_AssignPath(const char *name, const char *path);
u32 g_AssignAdd(const char *name, u32 lk);
u32 g_Lock(const char *name, s32 mode);
void gx_assign_drop(const char *name);
const char *gx_cwd(void);

/* one command line at work: from the heap (a program's stack may be 4 KB) and one each (the wait lets another task of
 * the program run, which may Execute too) */
struct cmdrun {
    struct zx_cmd c;
    struct za_cmd ac;
    char path[PMAX], dest[PMAX], old[PMAX], buf[LINEMAX];
    char *w[NWORD];
    char *av[NWORD + 6];
    char wp[NWORD][PMAX];
};

/* the arguments cut into words in r->buf: "..." is one word (*" and ** inside it), blanks between; how many, -1: too
 * long or too many */
static int words(struct cmdrun *r, const char *s, u32 n)
{
    int k = 0;
    u32 o = 0;
    for (u32 i = 0; i < n;) {
        if (s[i] == ' ' || s[i] == '\t') {
            i++;
            continue;
        }
        if (k == NWORD)
            return -1;
        r->w[k++] = r->buf + o;
        int q = s[i] == '"';
        i += q;
        while (i < n && (q ? s[i] != '"' : s[i] != ' ' && s[i] != '\t')) {
            if (q && s[i] == '*' && i + 1 < n)
                i++;
            if (o + 2 > sizeof r->buf)
                return -1;
            r->buf[o++] = s[i++];
        }
        i += q;
        r->buf[o++] = 0;
    }
    return k;
}

static int same(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if ((*a | 32) != (*b | 32))     /* (b is a word of letters) */
            return 0;
    return !*a && !*b;
}
static int isfile(const char *p)
{
    struct ustat st;
    return sys_stat(p, &st) >= 0 && (st.mode & S_IFMT) == S_IFREG;
}
/* a name as a Zenix path from the root (the command runs in the caller's folder, not in the guest's own): < 0: none */
static int abspath(const char *name, char *out)
{
    char t[PMAX];
    int e = gx_path(name, t, sizeof t);
    if (e < 0)
        return e;
    if (t[0] == '/')
        strcpy(out, t);
    else {
        e = sys_getcwd(out, PMAX);
        if (e < 0 || strlen(out) + strlen(t) + 2 > PMAX)
            return -1;
        if (strcmp(out, "/"))
            strcat(out, "/");
        strcat(out, t);
    }
    return 0;
}
static int pattern(const char *w)
{
    for (; *w; w++)
        if (strchr("#?|~[]%", *w))
            return 1;
    return 0;
}
static const char *base(const char *n)
{
    const char *b = n;
    for (; *n; n++)
        if (*n == ':' || *n == '/')
            b = n + 1;
    return b;
}

/* the child ended: its status. The other tasks run meanwhile */
static int wait_for(int pid)
{
    int st;
    while ((st = sys_waitnb(pid)) == -2)
        c_Delay(2);
    return st < 0 ? RETURN_FAIL : st & 0xFF;
}
/* the ones nobody waits for ("run", SYS_Asynch), reaped at the next command */
#define NBG 8
static int bg[NBG];
static void keep_bg(int pid)
{
    int k = -1;
    for (int i = 0; i < NBG; i++) {
        if (bg[i] && sys_waitnb(bg[i]) != -2)
            bg[i] = 0;
        if (!bg[i])
            k = i;
    }
    if (k >= 0)
        bg[k] = pid;                    /* (a ninth is init's when the guest ends) */
}

/* av started in the caller's current directory; its pid, or -1 (IoErr set, said) */
static int start(struct cmdrun *r, const char *prog, int in, int out)
{
    int nul = in < 0 || out < 0 ? sys_open("/dev/null", O_RDWR) : -1;
    int io[3] = { in < 0 ? nul : in, out < 0 ? nul : out, 2 };
    const char *cwd = gx_cwd(), *cw = getenv("ZINE_CONSOLE");
    char had[16] = "";
    int moved = strcmp(cwd, ".") && sys_getcwd(r->old, sizeof r->old) >= 0 && sys_chdir(cwd) >= 0;
    if (cw && out >= 0) {               /* its output is given: no console window of its own (19.4) */
        snprintf(had, sizeof had, "%s", cw);
        unsetenv("ZINE_CONSOLE");
    }
    int pid = sys_spawn(prog, r->av, io);
    if (had[0])
        setenv("ZINE_CONSOLE", had, 1);
    if (moved)
        sys_chdir(r->old);
    if (nul >= 0)
        sys_close(nul);
    if (pid < 0) {
        gx_say("%s: %s", prog, zwhy(pid == -ENOENT ? "no such file" : "cannot be run"));
        g_SetIoErr(pid == -ENOENT ? ERROR_OBJECT_NOT_FOUND : ERROR_NO_FREE_STORE);
        return -1;
    }
    return pid;
}

/* LhA's and LZX's "x" and "e" ("lha x -IqmMNQw "FILE" [NAME...] [FOLDER/]") as unlha's: 1 when r->av is made */
static int archive(struct cmdrun *r, int k, int lzx)
{
    int a = 0, n = 0, verb = 0;
    r->av[n++] = lzx ? "unlzx" : "unlha";
    r->av[n++] = "x";
    r->av[n++] = "-f";
    r->av[n++] = "-q";
    r->av[n++] = "-d";
    r->av[n++] = r->dest;
    strcpy(r->dest, ".");
    struct ustat st;
    for (int i = 0; i < k; i++) {
        char *w = r->w[i];
        u32 l = strlen(w);
        if (w[0] == '-')
            continue;                   /* the archiver's own switches: quiet, no questions, paths */
        if (!verb) {
            if (!same(w, "x") && !same(w, "e"))
                return 0;
            verb = 1;
        } else if (!a) {
            if (abspath(w, r->path) < 0)
                return 0;
            if (sys_stat(r->path, &st) < 0 && strlen(r->path) + 5 < PMAX)
                strcat(r->path, lzx ? ".lzx" : ".lha");
            r->av[n++] = r->path;
            a = 1;
        } else if (l && (w[l - 1] == '/' || w[l - 1] == ':')) {
            if (abspath(w, r->dest) < 0)
                return 0;
        } else if (strcmp(w, "#?") && strcmp(w, "*"))
            r->av[n++] = w;
    }
    if (!a)
        return 0;
    r->av[n] = 0;
    return 1;
}

/* Delete NAME... [ALL] [QUIET] [FORCE]: the return code. A volume or an assign itself is never deleted, a pattern is
 * not done (said) */
static int delete(struct cmdrun *r, int k)
{
    int all = 0, rc = 0, n = 0, m = 0;
    for (int i = 0; i < k; i++)
        if (same(r->w[i], "ALL"))
            all = 1;
    r->av[n++] = "rm";
    r->av[n++] = "-rf";
    for (int i = 0; i < k; i++) {
        char *w = r->w[i];
        if (same(w, "ALL") || same(w, "QUIET") || same(w, "FORCE"))
            continue;
        u32 l = strlen(w);
        struct ustat st;
        if (!l || w[l - 1] == ':' || w[l - 1] == '/' || pattern(w)) {
            gx_say("Delete %s: not done (a volume, or a pattern)", w);
            rc = RETURN_FAIL;
        } else if (all) {
            int e = gx_wpath(w, r->wp[m], PMAX);        /* (not in the user's Workbench, nor where an installer may not) */
            if (e == -EACCES) {
                g_SetIoErr(ERROR_DELETE_PROTECTED);
                rc = RETURN_FAIL;
            } else if (abspath(w, r->wp[m]) < 0 || sys_lstat(r->wp[m], &st) < 0) {
                g_SetIoErr(ERROR_OBJECT_NOT_FOUND);
                rc = RETURN_FAIL;       /* (nothing there: as Delete says) */
            } else
                r->av[n++] = r->wp[m++];
        } else if (!g_DeleteFile(w))
            rc = RETURN_FAIL;
    }
    r->av[n] = 0;
    if (m) {
        for (int i = 0; i < m; i++)
            gx_inst_note('=', r->wp[i], 0);
        int pid = start(r, "/bin/rm", -1, -1);
        if (pid < 0 || wait_for(pid))
            rc = RETURN_FAIL;
    }
    return rc;
}

/* WBRun NAME [FILE...]: started or opened as from an icon (23.10; workbench.library's OpenWorkbenchObjectA is this): an
 * Amiga program as zine -w does it, with the files as its icons; a drawer or a file by the desktop, with what it opens
 * such a file with. A program that is not there (SYS:Utilities/MultiView without a Workbench) leaves its files to
 * the desktop too. Its pid, or -1 (IoErr set) */
static int wbrun(struct cmdrun *r, int k)
{
    struct ustat st;
    int n = 0, m = 0;
    if (k < 1) {
        g_SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return -1;
    }
    for (int i = 1; i < k; i++)
        if (abspath(r->w[i], r->wp[m]) >= 0 && sys_stat(r->wp[m], &st) >= 0)
            m++;
        else
            gx_say("WBRun: %s: %s", r->w[i], zwhy("no such file"));
    int have = abspath(r->w[0], r->path) >= 0 && sys_stat(r->path, &st) >= 0;
    if (have && (st.mode & S_IFMT) == S_IFREG) {
        u32 magic = 0;
        int fd = sys_open(r->path, O_RDONLY);
        if (fd >= 0) {
            sys_read(fd, &magic, 4);
            sys_close(fd);
        }
        if (magic == 0x3F3) {
            r->av[n++] = "zine", r->av[n++] = "-w", r->av[n++] = r->path;
            for (int i = 0; i < m; i++)
                r->av[n++] = r->wp[i];
            r->av[n] = 0;
            return start(r, "/bin/zine", -1, -1);
        }
    }
    if (have)
        strcpy(r->wp[0], r->path), m = 1;
    if (!m || sys_stat(r->wp[0], &st) < 0) {
        g_SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return -1;
    }
    const char *prog = "/bin/zenith-files";
    if (isfile(prog)) {
        r->av[n++] = "zenith-files", r->av[n++] = "-o";
        for (int i = 0; i < m; i++)
            r->av[n++] = r->wp[i];
    } else if ((st.mode & S_IFMT) == S_IFDIR)
        r->av[n++] = "files", r->av[n++] = r->wp[0], prog = "/bin/files";
    else {                              /* (zdesk without Zenith: a text in less, the rest is show's) */
        int fd = sys_open(r->wp[0], O_RDONLY), g = fd >= 0 ? sys_read(fd, r->buf, sizeof r->buf) : -1;
        if (fd >= 0)
            sys_close(fd);
        int text = g >= 0;
        for (int i = 0; i < g; i++)
            text &= r->buf[i] != 0;
        if (text)
            r->av[n++] = "term", r->av[n++] = "-H", r->av[n++] = "-e", r->av[n++] = "/bin/less", prog = "/bin/term";
        else
            r->av[n++] = "show", prog = "/bin/show";
        r->av[n++] = r->wp[0];
    }
    r->av[n] = 0;
    return start(r, prog, -1, -1);
}

static int run_text(const char *s, u32 n, u32 in, u32 out, int async, int depth, int *rc);

/* Execute FILE: its lines, each a command (no arguments, no .KEY, no IF: what a program writes for itself) */
static int script(const char *path, u32 in, u32 out, int depth, int *rc)
{
    int fd = sys_open(path, O_RDONLY), ok = -1;
    char *b = fd >= 0 && depth < 4 ? (char *)gx_alloc(SCRIPTMAX, MEMF_PUBLIC) : 0;
    int n = b ? sys_read(fd, b, SCRIPTMAX) : -1;
    if (fd >= 0)
        sys_close(fd);
    if (n == SCRIPTMAX)
        gx_say("%s: more than %d bytes of commands: not run", path, SCRIPTMAX - 1);
    else if (n >= 0)
        ok = run_text(b, (u32)n, in, out, 0, depth + 1, rc);
    else
        g_SetIoErr(ERROR_OBJECT_NOT_FOUND);
    if (b)
        zx_FreeMem((u32)b, SCRIPTMAX);
    return ok;
}

/* CPU (23.29): the line AmigaOS's command prints, to fd; with CHECK NAME its return code, 5 when that is not there. What
 * switches a cache or burst mode is taken and does nothing: they are Zenix's. Programs run it at their start (Calgor) */
static int cpu(struct cmdrun *r, int k, int fd)
{
    u32 at = G.attn;
    const char *m = at & 0x80 ? "68060" : at & 8 ? "68040" : at & 4 ? "68030" : "68020";
    int have = 1;
    for (int i = 0; i + 1 < k; i++)
        if (same(r->w[i], "CHECK")) {
            const char *n = r->w[i + 1];
            have = same(n, m) || same(n, "68010") || same(n, "68020") || (same(n, "68030") && at & 4) || (same(n, "68040") && at & 8) ||
                   ((same(n, "FPU") || same(n, "68881")) && at & 0x70) || (same(n, "68882") && at & 0x20);
        }
    int l = snprintf(r->buf, sizeof r->buf, "System: %s %s%s\n", m, at & 0x40 ? "FPU " : at & 0x20 ? "68882 " : at & 0x10 ? "68881 " : "",
                     at & 0x8C ? " (INST: Cache) (DATA: Cache)" : " (INST: Cache)");
    if (fd >= 0)
        sys_write(fd, r->buf, (u32)l);
    return have ? 0 : 5;
}

/* one line: 0 done (*rc its return code), -1 not started (IoErr set) */
static int one(struct cmdrun *r, const char *s, u32 n, u32 in, u32 out, int async, int depth, int *rc, u32 *next)
{
    int p = zx_parse(s, n, &r->c);
    *next = r->c.next ? r->c.next : n;
    *rc = 0;
    if (!p)
        return 0;
    if (p < 0) {
        g_SetIoErr(ERROR_LINE_TOO_LONG);
        return -1;
    }
    const char *nm = base(r->c.name);
    if (getenv("ZINE_GDEBUG"))
        gx_say("command \"%s\"", r->c.name);
    int a = za_parse(s + r->c.at, r->c.next - r->c.at, &r->ac);
    if (a > 0) {
        if (r->ac.remove || !r->ac.n)
            gx_assign_drop(r->ac.name);
        for (u32 i = 0; i < r->ac.n && !r->ac.remove; i++) {
            u32 lk = i || r->ac.add ? g_Lock(r->ac.dir[i], -2) : 0;
            if (lk ? !g_AssignAdd(r->ac.name, lk) : !g_AssignPath(r->ac.name, r->ac.dir[i]))
                *rc = RETURN_FAIL;
        }
        gx_set_assign(r->ac.name);
        return 0;
    }
    int k = words(r, s + r->c.args, r->c.arglen);
    /* the redirections: opened by their Amiga names */
    int fi = gx_fh_fd(in), fo = gx_fh_fd(out), oi = -1, oo = -1, ret = -1, pid = -1;
    if (r->c.in[0] && (gx_path(r->c.in, r->path, PMAX) < 0 || (fi = oi = sys_open(r->path, O_RDONLY)) < 0)) {
        g_SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return -1;
    }
    int was = 0;
    const char *fresh = 0;              /* a folder the unpacker makes */
    if (r->c.out[0] && (gx_wpath(r->c.out, r->path, PMAX) < 0 || (was = gx_inst_was(r->path)) < -1 ||
                        (fo = oo = sys_open(r->path, O_WRONLY | O_CREAT | (r->c.append ? O_APPEND : O_TRUNC))) < 0)) {
        g_SetIoErr(ERROR_OBJECT_NOT_FOUND);
        goto done;
    }
    if (oo >= 0)
        gx_inst_note(was ? '=' : '+', r->path, 0);
    if (same(r->c.name, "WBRun")) {     /* (never waited for: as from an icon) */
        if ((pid = k < 0 ? -1 : wbrun(r, k)) >= 0)
            keep_bg(pid), pid = -1, ret = 0;
        else if (k < 0)
            g_SetIoErr(ERROR_LINE_TOO_LONG);
        goto done;
    }
    /* a program: the name as given, then C:NAME */
    int there = abspath(r->c.name, r->path) >= 0 && isfile(r->path);
    if (!there && nm == r->c.name) {
        char *cn = r->dest;
        snprintf(cn, PMAX, "C:%s", nm);
        there = abspath(cn, r->path) >= 0 && isfile(r->path);
    }
    if (there) {
        u32 magic = 0;
        int fd = sys_open(r->path, O_RDONLY);
        if (fd >= 0) {
            sys_read(fd, &magic, 4);
            sys_close(fd);
        }
        if (magic != 0x3F3) {
            gx_say("%s: not an AmigaOS program", r->c.name);
            g_SetIoErr(ERROR_FILE_NOT_OBJECT);
            goto done;
        }
        if (r->c.arglen >= sizeof r->buf) {
            g_SetIoErr(ERROR_LINE_TOO_LONG);
            goto done;
        }
        memcpy(r->buf, s + r->c.args, r->c.arglen);     /* (whole, as one argument: the guest gets its quotes) */
        r->buf[r->c.arglen] = 0;
        r->av[0] = "zine", r->av[1] = "-g", r->av[2] = r->path;
        r->av[3] = r->c.arglen ? r->buf : 0;
        r->av[4] = 0;
        pid = start(r, "/bin/zine", fi, fo);
    } else if (k < 0) {
        g_SetIoErr(ERROR_LINE_TOO_LONG);
        goto done;
    } else if (same(nm, "lha") || same(nm, "lzx")) {
        int lzx = same(nm, "lzx");
        if (archive(r, k, lzx)) {
            const char *d = strcmp(r->dest, ".") ? r->dest : gx_cwd();      /* (26.2) unlha looks at no list */
            if (gx_inst_out(d, 1) < 0) {
                ret = 0, *rc = RETURN_FAIL;
                goto done;
            }
            if (gx_inst_was(d) == 0)
                fresh = d;
            pid = start(r, lzx ? "/bin/unlzx" : "/bin/unlha", fi, fo);
        } else {
            gx_say("%s: only x and e (unpacking) are done here", nm);
            *rc = RETURN_FAIL, ret = 0;
            goto done;
        }
    } else if (same(nm, "Delete")) {
        *rc = delete(r, k);
        ret = 0;
        goto done;
    } else if (same(nm, "CPU")) {
        *rc = cpu(r, k, fo);
        ret = 0;
        goto done;
    } else if (same(nm, "Execute") && k == 1 && gx_path(r->w[0], r->path, PMAX) >= 0) {
        ret = script(r->path, in, out, depth, rc);
        goto done;
    } else if (zx_known(r->c.name)) {
        gx_say("the command %s is AmigaOS's own: not run", r->c.name);
        *rc = RETURN_FAIL, ret = 0;
        goto done;
    } else {
        gx_say("%s: Unknown command", r->c.name);
        g_SetIoErr(ERROR_OBJECT_NOT_FOUND);
        goto done;
    }
    if (pid >= 0) {
        ret = 0;
        if (async || r->c.run)
            keep_bg(pid);
        else
            *rc = wait_for(pid);
        if (fresh)
            gx_inst_note('*', fresh, 0);
    }
done:
    if (oi >= 0)
        sys_close(oi);
    if (oo >= 0)
        sys_close(oo);
    return ret;
}

/* the lines of a text one after another, until one is not started or fails (10, the Shell's fail level) */
static int run_text(const char *s, u32 n, u32 in, u32 out, int async, int depth, int *rc)
{
    struct cmdrun *r = (struct cmdrun *)gx_alloc(sizeof *r, MEMF_PUBLIC | MEMF_CLEAR);
    if (!r) {
        g_SetIoErr(ERROR_NO_FREE_STORE);
        return -1;
    }
    int ok = 0;
    for (u32 at = 0, next; at < n && !ok && *rc < RETURN_ERROR; at += next)
        ok = one(r, s + at, n - at, in, out, async, depth, rc, &next);
    zx_FreeMem((u32)r, sizeof *r);
    return ok;
}

/* Execute(command d1, input d2, output d3) (-222): DOSTRUE when the command was found and started (its return code is
 * not told), or DOSFALSE. An input is more command lines after it */
u32 g_Execute(const char *cmd, u32 in, u32 out)
{
    int rc = 0, ok = 0;
    if (cmd && *cmd)
        ok = run_text(cmd, strlen(cmd), 0, out ? out : c_Output(), 0, 0, &rc);
    int fd = in && !ok && rc < RETURN_ERROR ? gx_fh_fd(in) : -1;
    if (fd >= 0 && !sys_isatty(fd)) {
        char *b = (char *)gx_alloc(SCRIPTMAX, MEMF_PUBLIC);
        int n = b ? sys_read(fd, b, SCRIPTMAX) : 0;
        if (n > 0)
            ok = run_text(b, (u32)n, 0, out ? out : c_Output(), 0, 0, &rc);
        if (b)
            zx_FreeMem((u32)b, SCRIPTMAX);
    }
    return ok ? 0 : (u32)-1;
}

/* SystemTagList(command d1, tags d2) (-606): the command's return code; -1 when nothing could be started (IoErr).
 * SYS_Input, SYS_Output, SYS_Asynch (the streams are then the command's: closed here); the rest means nothing here */
#define SYS(n) (0x80000020u + (n))
u32 g_SystemTagList(const char *cmd, const u32 *t)
{
    u32 in = 0, out = 0;
    int async = 0, gin = 0, rc = 0;
    while (t && t[0]) {
        if (t[0] == 2) {                /* TAG_MORE */
            t = (const u32 *)t[1];
            continue;
        }
        if (t[0] == 3)                  /* TAG_SKIP */
            t += 2 * t[1];
        else if (t[0] == SYS(1))
            in = t[1], gin = 1;
        else if (t[0] == SYS(2))
            out = t[1];
        else if (t[0] == SYS(3))
            async = t[1] != 0;
        t += 2;
    }
    int ok = cmd ? run_text(cmd, strlen(cmd), gin ? in : 0, out ? out : c_Output(), async, 0, &rc) : -1;
    if (async && !ok) {
        if (in)
            g_Close(in);
        if (out && out != in)
            g_Close(out);
    }
    return ok ? (u32)-1 : (u32)rc;
}

/* FindCliProc(number d1) (-546), MaxCli() (-552): the program is the one Shell process there is, number 1 */
u32 g_FindCliProc(u32 n) { return n == 1 && P32(G.main, ZO_Process_pr_CLI) ? (u32)G.main : 0; }
u32 g_MaxCli(void) { return 1; }
