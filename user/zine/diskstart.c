/* SPDX-License-Identifier: GPL-2.0-only */
/* /lib/zine/diskstart: starts a set of disks (docs/d138-adf.md 8.4). An AmigaOS program of Zenix's own, run by zine as the
 * set's first program: it does what the first disk's S/Startup-Sequence says. The Shell's own words (CD, If, Skip, ...)
 * and the simplest C: commands are done here, what sets up a Workbench or a Shell is taken as done, everything else is
 * given to dos's SystemTagList. With arguments: that command instead of the script, from its own folder. Written from
 * the public manuals' names and offsets; it says nothing but what went wrong. */
typedef unsigned int u32;
typedef int s32;
typedef unsigned char u8;

u32 lcall(void *base, s32 lvo, u32 *r);         /* diskstart.S */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
static void *Sys, *Dos;

#define SCRIPTMAX 32768u                /* a script's file */
#define NW 12                           /* a line's words */
#define WMAX 128                        /* a word */
#define LMAX 500                        /* a line */
#define IFMAX 16
#define DEPTH 4                         /* Execute inside Execute */

void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
static u32 len(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
static u8 low(char c) { return (u8)(c >= 'A' && c <= 'Z' ? c + 32 : c); }
static int same(const char *a, const char *b)
{
    while (*a && low(*a) == low(*b))
        a++, b++;
    return low(*a) == low(*b);
}
static int put(char *o, u32 max, const char *a, const char *b)
{
    u32 n = len(a), m = len(b);
    if (n + m >= max)
        return 0;
    memcpy(o, a, n), memcpy(o + n, b, m + 1);
    return 1;
}

static void say(const char *s) { C(Dos, -948, _r[D1] = (u32)s); }       /* PutStr */
static void bad(const char *what, const char *s) { say("ZINE: the disk's script: "), say(what), say(s), say("\n"); }
static u32 dopen(const char *n, u32 mode) { return C(Dos, -30, _r[D1] = (u32)n, _r[D2] = mode); }
static void dclose(u32 fh) { C(Dos, -36, _r[D1] = fh); }
static s32 dread(u32 fh, void *b, u32 n) { return (s32)C(Dos, -42, _r[D1] = fh, _r[D2] = (u32)b, _r[D3] = n); }
static s32 dwrite(u32 fh, const void *b, u32 n) { return (s32)C(Dos, -48, _r[D1] = fh, _r[D2] = (u32)b, _r[D3] = n); }
static u32 dlock(const char *n) { return C(Dos, -84, _r[D1] = (u32)n, _r[D2] = (u32)-2); }
static void unlock(u32 l) { if (l) C(Dos, -90, _r[D1] = l); }
static void *alloc(u32 n) { return (void *)C(Sys, -198, _r[D0] = n, _r[D1] = 0x10001); }
static void release(void *p, u32 n) { if (p) C(Sys, -210, _r[A1] = (u32)p, _r[D0] = n); }

/* the shell's fields */
static u32 *cli;
static u32 failat = 10, rc, started, wb, first;     /* first: the current directory at the start (not ours to unlock) */

static u32 fib[65];                     /* FileInfoBlock: type 4, name 8, size 124 */
#define FNAME ((char *)fib + 8)
/* 0 nothing there, 1 a file, 2 a folder */
static int kind(const char *n)
{
    u32 l = dlock(n);
    if (!l)
        return 0;
    int k = C(Dos, -102, _r[D1] = l, _r[D2] = (u32)fib) ? (s32)fib[1] > 0 ? 2 : 1 : 0;
    unlock(l);
    return k;
}

static int cd(const char *n)
{
    u32 l = dlock(n);
    if (!l || !C(Dos, -102, _r[D1] = l, _r[D2] = (u32)fib) || (s32)fib[1] <= 0) {
        unlock(l);
        return 0;
    }
    l = C(Dos, -126, _r[D1] = l);       /* CurrentDir */
    if (l && l != first)
        unlock(l);
    return 1;
}

/* a line's words, quotes and the * escape taken off; redirections apart. The number, or -1 (too long) */
struct line { int n; char w[NW][WMAX], out[WMAX]; };
static int words(const char *s, struct line *l)
{
    l->n = 0, l->out[0] = 0;
    while (*s) {
        while (*s == ' ' || *s == '\t' || (*s == '=' && l->n))
            s++;
        if (!*s)
            break;
        int redir = *s == '<' || *s == '>';
        char spare[WMAX], *o = spare;
        if (redir) {
            if (*s == '>')
                o = l->out;
            while (*s == '<' || *s == '>' || *s == ' ')
                s++;
        } else if (l->n < NW)
            o = l->w[l->n++];
        else
            return -1;
        int q = *s == '"';
        u32 n = 0;
        s += q;
        while (*s && (q ? *s != '"' : *s != ' ' && *s != '\t')) {
            char ch = *s++;
            if (q && ch == '*' && *s) {
                ch = *s++;
                ch = low(ch) == 'n' ? '\n' : low(ch) == 'e' ? 27 : ch;
            }
            if (n + 1 >= WMAX)
                return -1;
            o[n++] = ch;
        }
        s += q && *s;
        o[n] = 0;
    }
    return l->n;
}

static u32 number(const char *s)
{
    u32 n = 0;
    while (*s >= '0' && *s <= '9')
        n = n * 10 + (u32)(*s++ - '0');
    return n;
}

/* a file's bytes, one 0 more; 0 when it cannot be read or is too long. *cap to give it back with */
static char *slurp(const char *name, u32 *cap)
{
    u32 fh = dopen(name, 1005);
    if (!fh)
        return 0;
    s32 n = 0;
    char *b = alloc(*cap = SCRIPTMAX);
    if (b)
        n = dread(fh, b, SCRIPTMAX - 1);
    dclose(fh);
    if (b && (n <= 0 || n == SCRIPTMAX - 1)) {
        release(b, *cap);
        b = 0;
    }
    return b;
}

static int copy_file(const char *from, const char *to)
{
    int ok = 0;
    u32 a = dopen(from, 1005), b = a ? dopen(to, 1006) : 0;
    char *m = b ? alloc(8192) : 0;
    s32 n = -1;
    if (m) {
        while ((n = dread(a, m, 8192)) > 0 && dwrite(b, m, (u32)n) == n)
            ;
        ok = !n;
        release(m, 8192);
    }
    if (b)
        dclose(b);
    if (a)
        dclose(a);
    return ok;
}

static int join(char *o, const char *dir, const char *name)
{
    u32 n = len(dir);
    if (!put(o, 256, dir, n && dir[n - 1] != ':' && dir[n - 1] != '/' ? "/" : ""))
        return 0;
    n = len(o);
    return put(o + n, 256 - n, name, "");
}

/* a folder's files into another (made when it is not there); all: its folders too */
static int copy_dir(const char *from, const char *to, int all, int depth)
{
    struct cd_ { u32 fib[65]; char a[256], b[256]; } *m = depth < 8 ? alloc(sizeof *m) : 0;
    u32 l = m ? dlock(from) : 0;
    int ok = l != 0;
    if (ok && !kind(to))
        unlock(C(Dos, -120, _r[D1] = (u32)to));         /* CreateDir */
    if (ok && C(Dos, -102, _r[D1] = l, _r[D2] = (u32)m->fib))
        while (ok && C(Dos, -108, _r[D1] = l, _r[D2] = (u32)m->fib)) {
            if (!join(m->a, from, (char *)m->fib + 8) || !join(m->b, to, (char *)m->fib + 8))
                ok = 0;
            else if ((s32)m->fib[1] < 0)
                ok = copy_file(m->a, m->b);
            else if (all)
                ok = copy_dir(m->a, m->b, 1, depth + 1);
        }
    unlock(l);
    release(m, sizeof *m);
    return ok;
}

/* (what fails here is a warning, 5: it ends no script that goes on on an Amiga) */
static u32 do_copy(struct line *l)
{
    static char to[256];
    const char *from = 0, *dst = 0, *w;
    int all = 0;
    for (int i = 1; i < l->n; i++) {
        w = l->w[i];
        if (same(w, "all"))
            all = 1;
        else if (same(w, "from") || same(w, "to") || same(w, "quiet") || same(w, "clone") || same(w, "noreq") ||
                 same(w, "nopro") || same(w, "dates") || same(w, "com"))
            continue;
        else if (!from)
            from = w;
        else if (!dst)
            dst = w;
        else
            return 5;
    }
    if (!from || !dst)
        return 5;
    u32 n = len(from);
    if (n >= 2 && from[n - 2] == '#' && from[n - 1] == '?') {   /* "DIR/#?": the folder */
        char *f = (char *)from;
        f[n - 2] = 0;
        if (n >= 3 && f[n - 3] == '/')
            f[n - 3] = 0;
        return copy_dir(f, dst, all, 0) ? 0 : 5;
    }
    if (kind(from) == 2)
        return copy_dir(from, dst, all, 0) ? 0 : 5;
    if (kind(dst) == 2) {               /* into the folder */
        const char *b = from;
        for (const char *p = from; *p; p++)
            if (*p == '/' || *p == ':')
                b = p + 1;
        if (!join(to, dst, b))
            return 5;
        dst = to;
    }
    return copy_file(from, dst) ? 0 : 5;
}

/* If's words: 1 true */
static int truth(struct line *l)
{
    int i = 1, no = 0, t = 0;
    if (i < l->n && same(l->w[i], "not"))
        no = 1, i++;
    if (i >= l->n)
        return no;
    const char *a = l->w[i];
    if (same(a, "warn"))
        t = rc >= 5;
    else if (same(a, "error"))
        t = rc >= 10;
    else if (same(a, "fail"))
        t = rc >= 20;
    else if (same(a, "exists"))
        t = i + 1 < l->n && kind(l->w[i + 1]) != 0;
    else if (i + 2 < l->n && same(l->w[i + 1], "eq"))
        t = same(a, l->w[i + 2]);
    return t != no;
}

static int among(const char *s, const char *const *t)
{
    while (*t && !same(s, *t))
        t++;
    return *t != 0;
}

/* the command's bare name when it is a disk's standard command (from C: or the System drawer), else what it was */
static const char *bare(const char *s)
{
    static const char *const pre[] = { "c:", "sys:c/", ":c/", "c/", "sys:system/", ":system/", "system/", "df0:c/", "df0:system/", 0 };
    for (int i = 0; pre[i]; i++) {
        u32 n = len(pre[i]), k = 0;
        while (k < n && low(s[k]) == pre[i][k])
            k++;
        if (k == n)
            return s + n;
    }
    return s;
}

static int script(const char *name, int depth);

/* 1 when the file is a text to do line by line (AmigaDOS's script bit is not kept) */
static int is_text(const char *name)
{
    u8 b[64];
    u32 fh = dopen(name, 1005);
    if (!fh)
        return 0;
    s32 n = dread(fh, b, sizeof b);
    dclose(fh);
    for (s32 i = 0; i < n; i++)
        if (b[i] < 32 && b[i] != '\n' && b[i] != '\r' && b[i] != '\t')
            return 0;
    return n > 0;
}

static void run(const char *s, struct line *l, int depth)
{
    static char p[WMAX + 4];
    const char *w = l->w[0];
    int plain = 1, k = kind(w);
    for (const char *q = w; *q; q++)
        plain &= *q != ':' && *q != '/';
    if (k != 1 && plain && put(p, sizeof p, "C:", w) && kind(p) == 1)
        k = 1;
    else
        put(p, sizeof p, w, "");
    if (k == 2 && l->n == 1 && cd(w)) { /* a folder's name alone: into it */
        rc = 0;
        return;
    }
    if (k == 1 && is_text(p)) {
        script(p, depth + 1);
        return;
    }
    u32 r = C(Dos, -606, _r[D1] = (u32)s);      /* SystemTagList(command, no tags) */
    if (r == (u32)-1) {
        bad("cannot be started: ", w);
        rc = 10;                        /* (for If; the script goes on, as more of a disk works so) */
        return;
    }
    started++;
    rc = r;
    if (rc >= failat)
        bad("ended by the failure of ", w);
}

/* the script: 0, or 1 when everything ends here (EndCLI, a command's failure) */
static int script(const char *name, int depth)
{
    static const char *const done[] = { "setpatch", "loadwb", "iprefs", "binddrivers", "bindmonitor", "addbuffers", "setclock",
        "path", "resident", "prompt", "mount", "cpu", "conclip", "setmap", "ff", "fastfonts", "setfont", "addmonitor", "protect",
        "diskchange", "date", "info", "avail", "version", "break", "changetaskpri", "alias", "unalias", "set", "unset", "setenv",
        "unsetenv", "ask", "nofastmem", "remrad", "status", "why", "lock", "relabel", "filenote", "setdate", "loadresource",
        "requestfile", "requestchoice", "rexxmast", "install", 0 };
    struct st { struct line l; char ln[LMAX + 1], lab[WMAX]; } *m;
    u32 cap;
    if (depth > DEPTH) {
        bad("scripts too deep in one another: ", name);
        return 0;
    }
    char *b = slurp(name, &cap);
    m = b ? alloc(sizeof *m) : 0;
    if (!m) {
        if (b)
            release(b, cap);
        bad("cannot be read: ", name);
        rc = 20;
        return 0;
    }
    int ifs = 0, off = 0, end = 0;      /* off: how many Ifs deep it is not true; 0 = lines are done */
    for (char *p = b; *p && !end;) {
        u32 n = 0;
        int q = 0;
        char *next = p;
        while (*next && *next != '\n')
            next++;
        if (*next)
            next++;
        while (*p == ' ' || *p == '\t')
            p++;
        for (; p < next && *p != '\n' && *p != '\r' && (q || *p != ';') && n < LMAX; p++) {
            q ^= *p == '"';
            m->ln[n++] = *p;
        }
        while (n && (m->ln[n - 1] == ' ' || m->ln[n - 1] == '\t'))
            n--;
        m->ln[n] = 0;
        p = next;
        struct line *l = &m->l;
        if (!n || m->ln[0] == '.')
            continue;
        if (words(m->ln, l) <= 0) {
            if (l->n && !off)
                bad("a line too long: ", m->ln);
            continue;
        }
        const char *w = bare(l->w[0]), *a = l->n > 1 ? l->w[1] : "";
        if (m->lab[0]) {                /* after Skip: to the label */
            if (same(w, "lab") && same(a, m->lab))
                m->lab[0] = 0, ifs = off = 0;
            else if (!*p)
                bad("no label ", m->lab);
            continue;
        }
        if (same(w, "if")) {
            if (++ifs > IFMAX) {
                bad("Ifs too deep in one another", "");
                break;
            }
            if (off || !truth(l))
                off = off ? off : ifs;
            continue;
        }
        if (same(w, "else")) {
            if (off == ifs)
                off = 0;
            else if (!off && ifs)
                off = ifs;
            continue;
        }
        if (same(w, "endif")) {
            if (off == ifs)
                off = 0;
            ifs -= ifs > 0;
            continue;
        }
        if (off || same(w, "lab"))
            continue;
        if (same(w, "skip")) {
            put(m->lab, WMAX, a, "");
            if (l->n > 2 && same(l->w[2], "back"))
                p = b;
            if (!m->lab[0])
                put(m->lab, WMAX, " ", "");
            continue;
        }
        if (same(w, "endcli") || same(w, "endshell")) {
            end = 1;
            break;
        }
        if (same(w, "quit")) {
            rc = number(a);
            break;
        }
        if (same(w, "failat")) {
            failat = l->n > 1 ? number(a) : 10;
            if (cli)
                cli[5] = failat;        /* cli_FailLevel */
        } else if (same(w, "cd")) {
            rc = l->n < 2 || cd(a) ? 0 : 5;
            if (rc)
                bad("no folder ", a);
        } else if (same(w, "echo")) {
            u32 fh = l->out[0] && !same(l->out, "nil:") ? dopen(l->out, 1006) : 0;
            int nl = 1;
            for (int i = 2; i < l->n; i++)
                nl &= !same(l->w[i], "noline");
            if (fh) {
                dwrite(fh, a, len(a));
                if (nl)
                    dwrite(fh, "\n", 1);
                dclose(fh);
            } else if (!l->out[0])
                say(a), say(nl ? "\n" : "");
            rc = 0;
        } else if (same(w, "type") && l->n > 1) {       /* TYPE FILE...: a disk's note, into the output */
            u32 fh = l->out[0] && !same(l->out, "nil:") ? dopen(l->out, 1006) : 0;
            rc = 0;
            for (int i = 1; i < l->n; i++) {
                u32 f = same(l->w[i], "hex") || same(l->w[i], "number") || same(l->w[i], "opt") ? 0 : dopen(l->w[i], 1005);
                s32 k = 0;
                if (!f && !kind(l->w[i]) && i == 1)
                    rc = 20;
                for (u32 all = 0; f && all < 16384 && (k = dread(f, m->lab, sizeof m->lab - 1)) > 0; all += (u32)k) {
                    m->lab[k] = 0;
                    if (fh)
                        dwrite(fh, m->lab, (u32)k);
                    else if (!l->out[0])
                        say(m->lab);
                }
                if (f)
                    dclose(f);
            }
            m->lab[0] = 0;              /* (a label looked for otherwise) */
            if (fh)
                dclose(fh);
        } else if (same(w, "execute")) {
            char *s = m->lab;           /* (free here) */
            if (kind(a) != 1 && put(s, WMAX, "S:", a) && kind(s) == 1)
                end = script(s, depth + 1);
            else
                end = script(a, depth + 1);
            s[0] = 0;
        } else if (same(w, "copy")) {
            rc = do_copy(l);
            if (rc)
                bad("could not copy ", a);
        } else if (same(w, "makedir")) {
            rc = 0;
            for (int i = 1; i < l->n; i++)
                if (!kind(l->w[i])) {
                    u32 k = C(Dos, -120, _r[D1] = (u32)l->w[i]);
                    unlock(k);
                    rc = k ? rc : 5;
                }
        } else if (same(w, "delete")) {
            for (int i = 1; i < l->n; i++)
                C(Dos, -72, _r[D1] = (u32)l->w[i]);
            rc = 0;
        } else if (same(w, "wait")) {
            u32 t = l->n > 1 ? number(a) : 1;
            for (int i = 2; i < l->n; i++)
                t = same(l->w[i], "min") || same(l->w[i], "mins") ? t * 60 : t;
            C(Dos, -198, _r[D1] = (t > 60 ? 60 : t) * 50);      /* Delay */
            rc = 0;
        } else if (same(w, "stack")) {
            u32 t = number(a);
            if (cli && t >= 1600 && t <= 1000000)
                cli[13] = t / 4;        /* cli_DefaultStack, in longwords */
            rc = 0;
        } else if (among(w, done)) {
            rc = 0;
            wb |= same(w, "loadwb");
        }
        else
            run(m->ln, l, depth);
        if (rc >= failat)
            end = 1;
    }
    release(b, cap);
    release(m, sizeof *m);
    return end;
}

/* d138 9.5: the disk's own boot block, as the ROM starts it (the RKRM Devices manual, "Bootblock Booting"): trackdisk.device's
 * unit 0 opened, CMD_CLEAR, TD_CHANGENUM, CMD_READ of two sectors, "DOS" and the sum, a call of byte 12 with the request in
 * A1 and ExecBase in A6. 1: it wants AmigaDOS to go on; else 0, all said */
u32 bootcall(u32 pc, u32 io, void *sys, u32 *a0);       /* diskstart.S */
static int boot(void)
{
    static u32 port[9], io[14];         /* a MsgPort (34 bytes), an IOExtTD (56) */
    u8 *p = (u8 *)port, *q = (u8 *)io;
    u32 sig = C(Sys, -330, _r[D0] = (u32)-1);           /* AllocSignal */
    p[8] = 4, p[15] = (u8)sig;          /* NT_MSGPORT, mp_SigBit */
    *(u32 *)(p + 16) = C(Sys, -294);    /* mp_SigTask */
    *(u32 *)(p + 20) = (u32)(p + 24), *(u32 *)(p + 28) = (u32)(p + 20), p[32] = 5;      /* mp_MsgList, empty */
    q[8] = 5;
    *(u32 *)(q + 14) = (u32)p;
    *(unsigned short *)(q + 18) = 56;
    if (C(Sys, -444, _r[A0] = (u32)"trackdisk.device", _r[A1] = (u32)io)) {
        say("ZINE: the first disk's image is not there\n");
        return 0;
    }
    /* chip RAM from the top: what the loader brings in mostly goes to fixed places low down (CHIP|PUBLIC|CLEAR|REVERSE) */
    u32 *b = (u32 *)C(Sys, -198, _r[D0] = 1024, _r[D1] = 0x50003), s = 0;
#define DO(cmd) (*(unsigned short *)(q + 28) = (cmd), C(Sys, -456, _r[A1] = (u32)io))
    u32 e = !b || DO(5) || DO(13);
    io[12] = io[8];                     /* iotd_Count: the change count now */
    io[9] = 1024, io[10] = (u32)b, io[11] = 0;
    if (e || DO(2)) {
        say("ZINE: the first disk's boot block cannot be read\n");
        return 0;
    }
    for (int i = 0; i < 256; i++) {
        s += b[i];
        s += s < b[i];                  /* (the carry comes round) */
    }
    if (b[0] >> 8 != 0x444F53 || s != 0xFFFFFFFFu) {
        say("ZINE: the first disk has no boot block: an Amiga would not start it either\n");
        return 0;
    }
    C(Sys, -636);                       /* CacheClearU */
    u32 a0 = 0, d0 = bootcall((u32)b + 12, (u32)io, Sys, &a0);
    if (d0) {
        say("ZINE: the disk's boot block gave up\n");
        rc = 20;
        return 0;
    }
    u32 dos = C(Sys, -96, _r[A1] = (u32)"dos.library");         /* FindResident */
    u32 go = dos ? *(u32 *)(dos + 22) : 0;
    if (!a0 || a0 == go)
        return 1;
    bootcall(a0, (u32)io, Sys, &a0);    /* its own next part (it may lie in b: kept) */
    return go && a0 == go;              /* (which may go on with AmigaDOS in its turn: rt_Init gives its own address back) */
}

int dsmain(const char *args, u32 n)
{
    Sys = *(void **)4;
    Dos = (void *)C(Sys, -552, _r[A1] = (u32)"dos.library", _r[D0] = 36);
    if (!Dos)
        return 20;
    u8 *pr = (u8 *)C(Sys, -294);        /* FindTask(0): our process; pr_CLI, pr_CurrentDir */
    cli = (u32 *)(*(u32 *)(pr + 172) << 2);
    first = *(u32 *)(pr + 152);
    static char cmd[LMAX + 1];
    u32 k = 0;
    while (k < n && k < LMAX && args[k] && args[k] != '\n')
        cmd[k] = args[k], k++;
    cmd[k] = 0;
    static struct line l;
    int go = 1;
    if (same(cmd, "-b")) {
        go = boot();
        cmd[0] = 0;
        if (go && kind("SYS:S/Startup-Sequence") != 1) {
            say("ZINE: the boot block asks for AmigaDOS, and the disk has no S/Startup-Sequence\n");
            go = 0;
        }
    }
    if (!go)
        ;
    else if (cmd[0] && words(cmd, &l) > 0) { /* a program of the set, from its own folder */
        static char dir[WMAX];
        u32 e = 0;
        for (u32 i = 0; l.w[0][i]; i++)
            if (l.w[0][i] == '/' || l.w[0][i] == ':')
                e = i + (l.w[0][i] == ':');
        memcpy(dir, l.w[0], e);
        dir[e] = 0;
        if (e)
            cd(dir);
        run(cmd, &l, 0);
    } else {
        cd("SYS:");
        script("SYS:S/Startup-Sequence", 0);
        if (wb)
            say("ZINE: the first disk opens the Workbench: its programs with icons are in the Amiga menu\n");
        else if (!started)
            say("ZINE: the first disk's script starts no program; start one by its name: zine -t THE-SET PROGRAM\n");
    }
    u32 l0 = C(Dos, -126, _r[D1] = first);      /* CurrentDir: as it was */
    if (l0 && l0 != first)
        unlock(l0);
    C(Sys, -414, _r[A1] = (u32)Dos);
    return (int)rc;
}
