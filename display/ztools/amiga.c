// SPDX-License-Identifier: GPL-2.0-only
/* zenith-amiga: Amiga Programs, the desktop's way to start ZINE's programs (DESIGN D88, docs/d88-zine-desktop.md;
 * docs/man/zenith-amiga.txt). The list is ZINE's catalogue: the Amiga menu file zine install writes and zdesk shows
 * (~/.config/zdesk/amiga, else /etc/zdesk/amiga; "LABEL = COMMAND" lines), filtered by the field. Start runs the
 * chosen entry as its line says: a guest (zine -g, zine -w) in a window at once; a program that takes the whole
 * machine (zine PROGRAM, zine -t, an AmigaOS program by its name) after a question that says plainly what happens.
 * Whole machine runs any entry so (a demo zine install listed as a guest), Other... any AmigaOS program file, in a
 * window or on the whole machine. Settings... is amiset.c's window, Add disks... amidisk.c's.
 * zine gets this program's standard input, the desktop's console 1 (kernel/zine.c's rule: the place it is started
 * from), and its output on a pipe, shown when it ends. */
#include "libz.h"
#include "zt.h"
#include "../keys.h"
#include "amicat.h"
#include "amiset.h"
#include "amidisk.h"
#include "../../user/zine/disks.h"

typedef unsigned char u8;

static int verbose;
#define V(...) do { if (verbose) dprintf(1, "zenith-amiga: " __VA_ARGS__); } while (0)

/* ---- the catalogue ---- */
struct ent { char *label, *cmd, *path; int kind; };
#define NENT 256
static struct ent ents[NENT];
static int nent;
static char menu_path[ZPATH_MAX];

static int disk_set(const char *p)      /* a set of disks (docs/d138-adf.md 8.2): a folder with the file `disks` */
{
    char f[ZPATH_MAX];
    struct ustat st;
    return (u32)snprintf(f, sizeof f, "%s/" DK_SET, p) < sizeof f && sys_stat(f, &st) == 0 && (st.mode & S_IFMT) == S_IFREG;
}
static int hunk_file(const char *p)     /* an AmigaOS executable: 00 00 03 F3 */
{
    u8 b[4];
    int fd = sys_open(p, O_RDONLY), n = fd < 0 ? 0 : sys_read(fd, b, 4);
    if (fd >= 0)
        sys_close(fd);
    return n == 4 && !b[0] && !b[1] && b[2] == 3 && b[3] == 0xF3;
}
static int amiga_file(const char *p) { return hunk_file(p) || disk_set(p); }
static int runnable(const char *p) { struct ustat st; return sys_stat(p, &st) == 0 && (st.mode & 0111); }

/* a line's words and zine's arguments (amicat.c), both malloc'd for the question -> its kind, -1 out of memory */
static int parse(const char *cmd, int whole, char **bufp, char ***avp, const char **path)
{
    char *buf = malloc(strlen(cmd) + 1);
    char **av = malloc((AK_MAXW + 4) * sizeof *av);
    if (!buf || !av) {
        free(buf), free(av);
        return -1;
    }
    int k = amicat_kind(cmd, buf, av, whole, amiga_file, path);
    *bufp = buf, *avp = av;
    return k;
}

static void ent_add(const char *label, const char *cmd)
{
    struct ent *e = &ents[nent];
    char *buf, **av;
    const char *path;
    int k = parse(cmd, 0, &buf, &av, &path);
    e->label = strdup(label);
    e->cmd = strdup(cmd);
    e->path = k < 0 ? 0 : strdup(path);
    e->kind = k;
    if (k >= 0)
        free(buf), free(av);
    if (k < 0 || !e->label || !e->cmd || !e->path) {
        free(e->label), free(e->cmd), free(e->path);
        dprintf(2, "zenith-amiga: %s: %s\n", label, zstrerror(-ENOMEM));
        return;
    }
    nent++;
}

/* the Amiga menu file: the user's, else the system's (zdesk's conf_file rule) */
static void load(void)
{
    const char *h = getenv("HOME");
    struct ustat st;
    menu_path[0] = 0;
    if (h && (u32)snprintf(menu_path, sizeof menu_path, "%s/.config/zdesk/amiga", strcmp(h, "/") ? h : "") <
             sizeof menu_path &&
        sys_stat(menu_path, &st) < 0)
        menu_path[0] = 0;
    if (!menu_path[0])
        strcpy(menu_path, "/etc/zdesk/amiga");
    u32 len;
    char *t = zslurp(menu_path, 16384, &len);
    if (!t) {
        if (zerrno != ENOENT)
            dprintf(2, "zenith-amiga: %s: %s\n", menu_path, zwhy("cannot be read"));
        return;
    }
    int ln = 0;
    for (char *l = t, *e; *l; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        ln++;
        while (*l == ' ' || *l == '\t') l++;
        if (!*l || *l == '#')
            continue;
        char *eq = strstr(l, " = ");
        if (!eq) {
            dprintf(2, "zenith-amiga: %s: line %d: no \" = \": not listed\n", menu_path, ln);
            continue;
        }
        *eq = 0;
        if (nent == NENT) {
            dprintf(2, "zenith-amiga: %s: more than %d programs: the rest not listed\n", menu_path, NENT);
            break;
        }
        ent_add(l, eq + 3);
    }
    free(t);
}

/* ---- the window ---- */
static struct zt_win *mw, *cw;
static struct zt_w *field, *list, *detail, *bar, *b_start, *b_whole;
static char typed[64], seen[64] = "\1";
static int match[NENT], nmatch, closing;
static const char *kind_text[] = { "Takes over the whole machine", "Runs in a window", "A command" };
static const char *kind_icon[] = { "screen", "program", "script" };

static int has(const char *s, const char *t)    /* t in s, letters in either case */
{
    for (; *s; s++) {
        int k = 0;
        while (t[k] && s[k] && tolower((u8)s[k]) == tolower((u8)t[k]))
            k++;
        if (!t[k])
            return 1;
    }
    return !*t;
}
static struct ent *chosen(void)
{
    int i = list ? list->value : -1;
    return i >= 0 && i < nmatch ? &ents[match[i]] : 0;
}
static char dtext[ZPATH_MAX + 40];
static void show_detail(struct zt_w *w)
{
    (void)w;
    struct ent *e = chosen();
    if (e)
        snprintf(dtext, sizeof dtext, "%s: %s", kind_text[e->kind], e->kind == AK_CMD || !*e->path ? e->cmd : e->path);
    else
        snprintf(dtext, sizeof dtext, "%s", nent ? "Nothing matches" : "No Amiga programs listed yet");
    zt_settext(detail, dtext);
    zt_enable(b_start, e != 0);
    zt_enable(b_whole, e && e->kind != AK_CMD);
}
static void refilter(void)
{
    nmatch = 0;
    for (int i = 0; i < nent; i++)
        if (has(ents[i].label, typed) || has(ents[i].path, typed))
            match[nmatch++] = i;
    strcpy(seen, typed);
    zt_setcount(list, nmatch);
    zt_set(list, 0);
    show_detail(0);
}
static const char *item(struct zt_w *w, int i) { (void)w; return i >= 0 && i < nmatch ? ents[match[i]].label : 0; }
static const char *icon(struct zt_w *w, int i) { (void)w; return i >= 0 && i < nmatch ? kind_icon[ents[match[i]].kind] : 0; }
static void say(int kind, const char *text)
{
    zt_info(bar, kind, text, 0, 0, 0);
    if (kind != ZTI_ERROR && text)
        zt_info_timeout(bar, 800);
}

/* ---- running ---- */
#define NRUN 8
#define RBUF 512
static struct run { int pid, fd, take; char label[48]; char buf[RBUF]; int n; } runs[NRUN];
static int nruns(void)
{
    int k = 0;
    for (int i = 0; i < NRUN; i++) k += runs[i].pid > 0 || runs[i].fd > 0;
    return k;
}
static void spawn(const char *label, char **argv, int take)
{
    struct run *r = 0;
    for (int i = 0; i < NRUN && !r; i++)
        if (!runs[i].pid && runs[i].fd <= 0) r = &runs[i];
    int p[2];
    if (!r || sys_pipe(p) < 0) {
        say(ZTI_ERROR, !r ? "Too many programs started from here at once" : "No pipe for its output");
        return;
    }
    int io[3] = { 0, take ? p[1] : 1, p[1] };   /* (standard input: ours, the console; a guest's output: ours) */
    int pid = sys_spawn(argv[0], argv, io);
    sys_close(p[1]);
    if (pid < 0) {
        sys_close(p[0]);
        char m[80];
        snprintf(m, sizeof m, "%s: %s", argv[0], zwhy("cannot start"));
        say(ZTI_ERROR, m);
        return;
    }
    r->pid = pid, r->fd = p[0], r->take = take, r->n = 0;
    snprintf(r->label, sizeof r->label, "%s", label);
    if (verbose) {
        dprintf(1, "zenith-amiga: start %s (%s):", label, take ? "the whole machine" : "a window");
        for (int i = 0; argv[i]; i++) dprintf(1, " %s", argv[i]);
        dprintf(1, "\n");
    }
    char m[96];
    snprintf(m, sizeof m, take ? "%s: getting ready, then Zenix pauses" : "%s: starting", label);
    say(ZTI_INFO, m);
}
static void run_read(struct run *r)
{
    char t[256];
    for (int k = 0; k < 8; k++) {
        struct pollfd p = { r->fd, POLLIN, 0 };
        if (sys_evwait(&p, 1, 0) <= 0)
            return;
        int n = sys_read(r->fd, t, sizeof t);
        if (n <= 0) {
            sys_close(r->fd);
            r->fd = 0;
            return;
        }
        sys_write(2, t, (u32)n);        /* (passed on, as zdesk does) */
        if (r->n + n > RBUF - 1) {
            int drop = r->n + n - (RBUF - 1);
            if (drop >= r->n) {
                memcpy(r->buf, t + n - (RBUF - 1), RBUF - 1);
                r->n = RBUF - 1;
                continue;
            }
            memmove(r->buf, r->buf + drop, (u32)(r->n - drop));
            r->n -= drop;
        }
        memcpy(r->buf + r->n, t, (u32)n);
        r->n += n;
    }
}
static void run_ended(struct run *r, int st)
{
    r->buf[r->n] = 0;
    while (r->n && (r->buf[r->n - 1] == '\n' || r->buf[r->n - 1] == ' '))
        r->buf[--r->n] = 0;
    char *last = strrchr(r->buf, '\n');
    last = last ? last + 1 : r->buf;
    V("%s ended, status %d: %s\n", r->label, st, *last ? last : "(no output)");
    char m[RBUF + 64];
    if (st == 0)
        snprintf(m, sizeof m, "%s ended%s%s", r->label, *last ? ": " : "", last);
    else
        snprintf(m, sizeof m, "%s", *last ? last : st == 139 ? "It ended by a fault" : "It ended with an error");
    if (!closing)
        say(st == 0 ? ZTI_INFO : ZTI_ERROR, m);
}
static void runs_tick(void)
{
    for (int i = 0; i < NRUN; i++) {
        struct run *r = &runs[i];
        if (r->fd > 0)
            run_read(r);
        if (r->pid > 0) {
            int st = sys_waitnb(r->pid);
            if (st == -2)
                continue;
            r->pid = 0;
            if (r->fd > 0)
                run_read(r);            /* (what it wrote before it ended) */
            run_ended(r, st);
        }
    }
}

/* ---- the question before the machine is handed over ---- */
static char **q_argv, *q_buf, q_head[96], q_l1[120], q_l3[120];
static char q_label[48];
static void q_end(int go)
{
    if (cw) zt_close(cw);
    cw = 0;
    if (go && q_argv) {
        V("handed over: %s\n", q_label);
        spawn(q_label, q_argv, 1);
    } else if (q_argv)
        V("cancelled %s\n", q_label);
    free(q_argv), free(q_buf);
    q_argv = 0, q_buf = 0;
}
static void q_go(struct zt_w *w) { (void)w; q_end(1); }
static void q_cancel(struct zt_w *w) { (void)w; q_end(0); }
static void q_closed(struct zt_win *z) { (void)z; q_end(0); }
static void q_key(struct zt_win *z, int k) { (void)z; if (k == 27) q_end(0); }
static void ask(const char *label, char **argv, char *buf)    /* argv, buf: malloc'd (buf may be 0), kept */
{
    if (cw) q_end(0);
    if (!runnable("/bin/zine")) {
        say(ZTI_ERROR, "ZINE is not installed (the package zine)");
        free(argv), free(buf);
        return;
    }
    q_argv = argv, q_buf = buf;
    snprintf(q_label, sizeof q_label, "%s", label);
    snprintf(q_head, sizeof q_head, "Hand the machine to %s?", label);
    snprintf(q_l1, sizeof q_l1, "%s takes over the whole Amiga. Zenix and every window pause while it runs.", label);
    snprintf(q_l3, sizeof q_l3, "If %s ends by itself, the desktop comes back as it was.", label);
    struct zt_w *box = zt_vbox();
    zt_add(box, zt_head(q_head));
    zt_add(box, zt_label(q_l1));
    zt_add(box, zt_label("Ctrl+Esc, or both mouse buttons held for 3 seconds, stops it."));
    zt_add(box, zt_label("If that does not help, Ctrl-Amiga-Amiga restarts the machine. Save your work first."));
    zt_add(box, zt_label(q_l3));
    struct zt_w *r = zt_add(box, zt_hbox());
    if (!r) {
        q_end(0);
        return;
    }
    r->flags |= ZWF_FILL;
    zt_add(r, zt_space());
    zt_add(r, zt_button("Cancel", q_cancel));
    struct zt_w *g = zt_add(r, zt_button("Hand over", q_go));
    if (g) g->flags |= ZWF_DEFAULT;
    cw = zt_window("Amiga Programs", box, 0, 0);
    if (!cw) {
        say(ZTI_ERROR, "The question's window could not be opened");
        free(q_argv), free(q_buf);
        q_argv = 0, q_buf = 0;
        return;
    }
    cw->close = q_closed;
    cw->key = q_key;
    if (verbose) {
        dprintf(1, "zenith-amiga: asked: %s (", q_head);
        for (int i = 0; argv[i]; i++) dprintf(1, i ? " %s" : "%s", argv[i]);
        dprintf(1, ")\n");
    }
}

/* ---- actions ---- */
enum { A_NONE, A_START, A_WHOLE, A_OTHER, A_QUIT, A_HELP, A_SETTINGS, A_DISKS, A_N };
static const char *const actname[A_N] = { "none", "start", "whole", "other", "quit", "help", "settings", "disks" };
static const char defaults[] =
    "# zenith-amiga's keys (docs/man/zenith-amiga.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n[main]\n"
    "<Return> start\n<C-t> whole\n<C-o> other\n<C-s> settings\n<C-d> disks\n<Esc> quit\n<C-q> quit\n<F1> help\n<Help> help\n";
static struct kbind binds[24];
static struct keyset K = { actname, A_N, binds, 0, 24, "" };

static void start(struct ent *e, int whole)
{
    char *buf, **av;
    const char *path;
    int k = parse(e->cmd, whole, &buf, &av, &path);
    if (k < 0) {
        say(ZTI_ERROR, "Out of memory");
        return;
    }
    if (k == AK_TAKE || (whole && k == AK_GUEST)) {
        ask(e->label, av, buf);         /* (the question keeps them) */
        return;
    }
    free(buf), free(av);
    if (whole)
        return;
    char *sv[] = { "/bin/sh", "-c", e->cmd, 0 };
    spawn(e->label, sv, 0);
}
static void other_chosen(const char *path);
static struct zt_win *ow;               /* the question how another program is run */
static void o_end(int how);
static void reload(void)                /* the menu file again, the same line chosen */
{
    struct ent *e = chosen();
    char *was = e ? strdup(e->label) : 0;
    for (int i = 0; i < nent; i++)
        free(ents[i].label), free(ents[i].cmd), free(ents[i].path);
    nent = 0;
    load();
    refilter();
    for (int i = 0; was && i < nmatch; i++)
        if (!strcmp(ents[match[i]].label, was)) {
            zt_set(list, i);
            break;
        }
    free(was);
    show_detail(0);
}
static void added(const char *name)     /* a set installed: its line chosen */
{
    typed[0] = 0;
    field->len = field->cur = 0;
    zt_draw(field);
    reload();
    for (int i = 0; i < nmatch; i++)
        if (!strcmp(ents[match[i]].label, name))
            zt_set(list, i);
    show_detail(0);
    char m[96];
    snprintf(m, sizeof m, "%s is added: Start runs it", name);
    say(ZTI_OK, m);
    V("added %s\n", name);
}
static void disks(char *const *image, int n)
{
    if (!runnable("/bin/zine"))
        say(ZTI_ERROR, "ZINE is not installed (the package zine)");
    else
        amidisk_open(image, n, added);
}
static void act(int a)
{
    struct ent *e = chosen();
    switch (a) {
    case A_START:
        if (e) start(e, 0);
        return;
    case A_WHOLE:
        if (e && e->kind != AK_CMD) start(e, 1);
        return;
    case A_OTHER: {
        const char *h = getenv("HOME");
        zt_choose("Choose an AmigaOS program", h && *h ? h : "/", 0, 0, other_chosen);
        return;
    }
    case A_SETTINGS:
        if (!runnable("/bin/zine"))
            say(ZTI_ERROR, "ZINE is not installed (the package zine)");
        else if (e && e->kind != AK_CMD && e->path[0] == '/')
            amiset_open(e->label, e->path, reload);
        else
            amiset_open(0, 0, reload);
        return;
    case A_DISKS:
        disks(0, 0);
        return;
    case A_QUIT:
        if (cw) { q_end(0); return; }
        if (ow) { o_end(0); return; }
        amiset_close();
        amidisk_close();
        closing = 1;
        if (mw) zt_close(mw);
        mw = 0;
        return;
    case A_HELP:
        say(ZTI_INFO, "Return starts it, Ctrl+T on the whole machine, Ctrl+S its settings, Ctrl+D disks, Ctrl+O another "
                      "program, Esc closes (keys: ~/.config/zenith-amiga/keys)");
        return;
    }
}
static char other_path[ZPATH_MAX], o_head[96];
static void o_end(int how)              /* 0 not at all, 1 in a window, 2 the whole machine */
{
    if (ow) zt_close(ow);
    ow = 0;
    const char *b = strrchr(other_path, '/');
    b = b ? b + 1 : other_path;
    char *av[] = { "/bin/zine", "-w", other_path, 0 };
    if (how == 1)
        spawn(b, av, 0);
    if (how != 2)
        return;
    char **c = malloc(sizeof av);
    if (!c) return;
    memcpy(c, av, sizeof av);
    c[1] = "-t";
    ask(b, c, 0);
}
static void o_window(struct zt_w *w) { (void)w; o_end(1); }
static void o_whole(struct zt_w *w) { (void)w; o_end(2); }
static void o_cancel(struct zt_w *w) { (void)w; o_end(0); }
static void o_closed(struct zt_win *z) { (void)z; o_end(0); }
static void o_key(struct zt_win *z, int k) { (void)z; if (k == 27) o_end(0); }
static void other_chosen(const char *path)
{
    if (!path) return;
    const char *b = strrchr(path, '/');
    b = b ? b + 1 : path;
    if (!hunk_file(path)) {
        char m[96];
        snprintf(m, sizeof m, "%.60s is not an AmigaOS program", b);
        say(ZTI_ERROR, m);
        return;
    }
    snprintf(other_path, sizeof other_path, "%s", path);
    if (ow) zt_close(ow);
    snprintf(o_head, sizeof o_head, "How should %.60s run?", b);
    struct zt_w *box = zt_vbox(), *r;
    zt_add(box, zt_head(o_head));
    zt_add(box, zt_label("In a window: beside your other programs. A tool or most games with a Workbench icon."));
    zt_add(box, zt_label("The whole machine: Zenix pauses. A demo or a game that takes the Amiga over."));
    ow = 0;
    if ((r = zt_add(box, zt_hbox()))) {
        r->flags |= ZWF_FILL;
        zt_add(r, zt_space());
        zt_add(r, zt_button("Cancel", o_cancel));
        zt_add(r, zt_button("Whole machine", o_whole));
        struct zt_w *g = zt_add(r, zt_button("In a window", o_window));
        if (g) g->flags |= ZWF_DEFAULT;
        ow = zt_window("Amiga Programs", box, 0, 0);
    }
    if (!ow) {
        say(ZTI_ERROR, "The question's window could not be opened");
        return;
    }
    ow->close = o_closed;
    ow->key = o_key;
}
static void b_start_fn(struct zt_w *w) { (void)w; act(A_START); }
static void b_whole_fn(struct zt_w *w) { (void)w; act(A_WHOLE); }
static void b_other_fn(struct zt_w *w) { (void)w; act(A_OTHER); }
static void b_disks_fn(struct zt_w *w) { (void)w; act(A_DISKS); }
static void b_set_fn(struct zt_w *w) { (void)w; act(A_SETTINGS); }
static void field_go(struct zt_w *w) { (void)w; act(A_START); }
static void key(struct zt_win *z, int k)
{
    (void)z;
    if ((k == ZK_UP || k == ZK_DOWN) && nmatch) {
        int v = list->value + (k == ZK_UP ? -1 : 1);
        zt_set(list, v < 0 ? 0 : v >= nmatch ? nmatch - 1 : v);
        show_detail(0);
        return;
    }
    const struct kbind *b = keys_find(&K, k, 0);
    if (b && b->act)
        act(b->act);
}
static void main_closed(struct zt_win *z) { (void)z; mw = 0; act(A_QUIT); }

static const char USAGE[] = "usage: zenith-amiga [-v] [DISK.adf...]\n       zenith-amiga -K\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1;
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", defaults); return 0; }
    for (; a < argc && argv[a][0] == '-'; a++) {
        if (!strcmp(argv[a], "-v")) verbose = 1;
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (keys_load(&K, defaults, sizeof defaults - 1, "zenith-amiga") && verbose)
        V("wrote ~/.config/zenith-amiga/keys\n");
    if (K.bad[0]) dprintf(2, "zenith-amiga: keys: %s\n", K.bad);
    setenv("ZINE_CONSOLE", "window", 1);   /* a CLI guest's Input() and Output() in a console window (as zdesk's menu) */
    load();
    V("%d programs (%s)\n", nent, menu_path);
    if (zt_open("zenith-amiga") < 0) { dprintf(2, "zenith-amiga: %s\n", zwhy("no desktop")); return 1; }

    struct zt_w *root = zt_vbox();
    field = zt_add(root, zt_field(typed, sizeof typed, field_go));
    list = zt_add(root, zt_list(0, item, show_detail));
    detail = zt_add(root, zt_label(""));
    bar = zt_add(root, zt_infobar());
    struct zt_w *row = zt_add(root, zt_hbox());
    if (!root || !field || !list || !detail || !row) { dprintf(2, "zenith-amiga: %s\n", zstrerror(-ENOMEM)); return 1; }
    field->flags |= ZWF_FILL;
    list->flags |= ZWF_FILL | ZWF_GROW;
    list->icon = icon;
    list->sh = (short)(8 * zt_th.row + 2);
    detail->flags |= ZWF_FILL | ZWF_DIM | ZWF_SMALL;
    row->flags |= ZWF_FILL;
    zt_add(row, zt_button("Other...", b_other_fn));
    zt_add(row, zt_button("Add disks...", b_disks_fn));
    zt_add(row, zt_button("Settings...", b_set_fn));
    zt_add(row, zt_space());
    b_whole = zt_add(row, zt_button("Whole machine", b_whole_fn));
    b_start = zt_add(row, zt_button("Start", b_start_fn));
    if (b_start) b_start->flags |= ZWF_DEFAULT;
    refilter();
    mw = zt_window("Amiga Programs", root, zt_px(90), 0);
    if (!mw) { dprintf(2, "zenith-amiga: %s\n", zwhy("no window")); zt_end(); return 1; }
    mw->close = main_closed;
    mw->key = key;
    mw->focus = field;
    if (!nent)
        say(ZTI_INFO, "No Amiga programs listed: zine install adds them; Other... starts any AmigaOS program");
    if (!runnable("/bin/zine"))
        say(ZTI_ERROR, "ZINE is not installed (the package zine)");
    if (a < argc)
        disks(argv + a, argc - a);
    while (!closing || nruns() || amidisk_busy()) {
        if (zt_step(nruns() || amidisk_busy() ? 10 : -1) < 0)
            break;
        if (mw && strcmp(typed, seen))
            refilter();
        runs_tick();
        amiset_tick();
        amidisk_tick();
    }
    zt_end();
    return 0;
}
