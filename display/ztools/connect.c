/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-connect: network places (DESIGN D71 12.3, docs/d71-zenith-tools.md; docs/man/zenith-connect.txt). The
 * remembered NFS exports (display/places.h, the file zenith-files' sidebar reads) in a table: add, remove, connect,
 * disconnect, open in Files. Connecting makes ~/Network/NAME (the user's own folder) and mounts the export there with
 * the system's mount, as root through sudo when the user is not root (the password asked in the window, never kept);
 * disconnecting is umount the same way. -c NAME connects one place at once and ends when it is connected. An SFTP
 * address opens Zenith Transfer there (D79 6; SFTP places in Files: docs/d71-zenith-tools.md 12.4). The keyring (DESIGN D75, docs/d75-keyring.md 5): sudo's
 * question is answered from the user's keyring when it holds the password (`sudo`, the user, the machine's name); the
 * question has a tick box "Remember the password", and a password sudo accepted is then saved there.
 * D112 (docs/d112-zenith-prefs.md 10.4 A): made of the kit's classes (a toolbar row, a question row, the inline bar,
 * a table, the footer's labels), so the look's settings reach it as every kit window; no drawing of its own. */
#include "libz.h"
void zx_size_load(const char *prog, int *w, int *h);    /* (zx.c: the remembered size) */
void zx_size_save(const char *prog, int w, int h);
#include "../zt/zt.h"
#include "../keys.h"
#include "zrun.h"
#include "../places.h"
#include "../../user/zkr.h"
#include <stdarg.h>

typedef unsigned char u8;
static const char USAGE[] = "usage: zenith-connect [-v] [-at X Y] [-size W H] [-c NAME]\n"
                            "       zenith-connect -K\n";
#define ME "zenith-connect"

static int verbose, quit;
static void say(const char *fmt, ...)   /* "zenith-connect: ..." with -v (the tests read it) */
{
    if (!verbose)
        return;
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    dprintf(1, "%s: %s\n", ME, b);
}

static struct place P[PLACES_MAX];
static int np, mounted[PLACES_MAX];
static int ask;                         /* 1 the address of a new place, 2 remove?, 3 sudo's password */
static struct zrun job;
static char job_what[80], job_last[160];
static int job_kind, job_place = -1, connect_only = -1;
/* the keyring: tried once a job; the password to save once sudo took it (wiped after); sudo said it was wrong */
static int kr_tried, kr_used, kr_refused;
static char kr_pending[ZKR_PWMAX + 1];
static void kr_wipe(void) { volatile char *v = kr_pending; for (u32 i = 0; i < sizeof kr_pending; i++) v[i] = 0; }
static const char *kr_user(void) { const char *u = getenv("USER"); return u && *u ? u : "user"; }
static const char *kr_host(void) { const char *h = getenv("HOSTNAME"); return h && *h ? h : "localhost"; }

/* ---- the window: the kit's classes ---- */
static struct zt_win *win;
static struct zt_w *table, *bar, *qrow, *qlabel, *qfield, *qcheck, *qok, *foot1, *empty, *btn[4];
static char qbuf[96], qtext[160], footbuf[160];
static const struct zt_col cols[] = { { "Name", 34, 0 }, { "Address", 0, 0 }, { "State", 26, 0 } };
static int sel(void) { return table && table->value >= 0 && table->value < np ? table->value : -1; }
static int busy(void) { return job.pid && !job.done; }

static void info(int kind, int secs, const char *fmt, ...)    /* the inline bar (secs 0: it stays) */
{
    static char msg[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    zt_info(bar, kind, msg, 0, 0, 0);
    if (secs)
        zt_info_timeout(bar, secs * 100);
    say("bar %s", msg);
}
static void read_places(void)
{
    np = places_load(P, PLACES_MAX);
    for (int i = 0; i < np; i++) mounted[i] = places_mounted(&P[i]);
    if (!table)
        return;
    zt_setcount(table, np);
    if (table->value >= np) zt_set(table, np - 1);
    if (table->value < 0 && np) zt_set(table, 0);
}
static const char *cell(struct zt_w *w, int r, int c)
{
    (void)w;
    if (r < 0 || r >= np) return 0;
    if (c == 0) return P[r].name;
    if (c == 1) return P[r].addr;
    return busy() && job_place == r ? (job_kind == 1 ? "connecting" : "disconnecting") : mounted[r] ? "connected" : "";
}
static unsigned colour(struct zt_w *w, int r, int c)
{
    (void)w;
    return r >= 0 && r < np && c == 2 && mounted[r] ? zt_th.col[ZC_OK] : c == 1 ? zt_th.col[ZC_DIM] : 0;
}
static const char *icon(struct zt_w *w, int i) { (void)w; (void)i; return "network"; }

static int last_sel = -2, last_busy = -1, last_mounted = -1, last_np = -1;
static void refresh(void)               /* the buttons, the footer, the empty note: from the choice and the job */
{
    int s = sel(), b = busy(), m = s >= 0 && mounted[s];
    if (s == last_sel && b == last_busy && m == last_mounted && np == last_np)
        return;
    last_sel = s, last_busy = b, last_mounted = m, last_np = np;
    zt_settext(btn[3], m ? "Disconnect" : "Connect");
    zt_enable(btn[0], !b);
    zt_enable(btn[1], !b && s >= 0);
    zt_enable(btn[2], !b && m);
    zt_enable(btn[3], !b && s >= 0);
    if (s >= 0) {
        char d[ZPATH_MAX];
        places_dir(&P[s], d, sizeof d);
        snprintf(footbuf, sizeof footbuf, "%s: in %s%s", P[s].name, d, m ? "" : " when connected");
    } else
        snprintf(footbuf, sizeof footbuf, "Places appear in Files' sidebar.");
    zt_settext(foot1, footbuf);
    int hid = (empty->flags & ZWF_HIDE) != 0;
    if (hid != (np > 0)) {
        empty->flags ^= ZWF_HIDE;
        table->flags ^= ZWF_HIDE;
        zt_relayout(win);
    }
    zt_draw(table);
}

/* ---- the question row: the address of a new place, "remove?", or sudo's password ---- */
static void q_answer(int ok);
static void q_field(struct zt_w *w) { (void)w; q_answer(1); }
static void q_okb(struct zt_w *w) { (void)w; q_answer(1); }
static void q_cancelb(struct zt_w *w) { (void)w; q_answer(0); }
static void q_tick(struct zt_w *w) { say("remember %s", w->value ? "on" : "off"); }
static void q_show(int kind, const char *text, int field, int secret, int check, const char *okname)
{
    ask = kind;
    snprintf(qtext, sizeof qtext, "%s", text);
    zt_settext(qlabel, qtext);
    memset(qbuf, 0, sizeof qbuf);
    qfield->len = qfield->cur = 0;
    qfield->top = 0;
    zt_secret(qfield, secret);
    qfield->flags = (u8)(field ? qfield->flags & ~ZWF_HIDE : qfield->flags | ZWF_HIDE);
    qcheck->flags = (u8)(check ? qcheck->flags & ~ZWF_HIDE : qcheck->flags | ZWF_HIDE);
    zt_set(qcheck, 0);
    zt_settext(qok, okname);
    qrow->flags &= (u8)~ZWF_HIDE;
    zt_info(bar, 0, 0, 0, 0, 0);
    zt_relayout(win);
    win->focus = field ? qfield : qok;
    say("bar %s", qtext);
}
static void q_hide(void)
{
    ask = 0;
    qrow->flags |= ZWF_HIDE;
    zt_relayout(win);
    win->focus = table;
}

/* ---- connecting: mount and umount as root ---- */
static void on_line(struct zrun *r, const char *l)
{
    (void)r;
    if (!strcmp(l, "sudo: wrong password")) kr_refused = 1;
    snprintf(job_last, sizeof job_last, "%s", l);
    say("job: %s", l);
}
static void start(int kind, int i)
{
    if (busy()) return;
    char d[ZPATH_MAX];
    if (places_dir(&P[i], d, sizeof d)) { info(ZTI_ERROR, 0, "%s: the name is too long for a mount", P[i].name); return; }
    static char dir[ZPATH_MAX], addr[96], opts[sizeof P[0].opts];
    snprintf(dir, sizeof dir, "%s", d);
    snprintf(addr, sizeof addr, "%s", P[i].addr);
    if (kind == 1) {                    /* ~/Network and ~/Network/NAME: the user's own */
        char n[ZPATH_MAX];
        snprintf(n, sizeof n, "%s", d);
        *strrchr(n, '/') = 0;
        sys_mkdir(n);
        sys_mkdir(d);
    }
    char *mnt[8] = { "/bin/mount", "-t", "nfs" }, *um[] = { "/bin/umount", dir, 0 };
    int k = 3;
    if (P[i].opts[0]) { snprintf(opts, sizeof opts, "%s", P[i].opts); mnt[k++] = "-o", mnt[k++] = opts; }
    mnt[k++] = addr, mnt[k] = dir;
    job.on_line = on_line;
    job_last[0] = 0;
    kr_tried = kr_used = kr_refused = 0;
    kr_wipe();
    job_kind = kind;
    job_place = i;
    snprintf(job_what, sizeof job_what, "%s %s", kind == 1 ? "Connecting to" : "Disconnecting", P[i].name);
    int r = zrun_start(&job, zrun_root(kind == 1 ? mnt : um));
    info(ZTI_INFO, 0, "%s...", job_what);
    if (r < 0) info(ZTI_ERROR, 0, "%s: %s", job_what, zstrerror(r) ? zstrerror(r) : "cannot start");
    say("job %s: %s %s %s%s", job_what, kind == 1 ? "mount -t nfs" : "umount", kind == 1 ? addr : "", dir,
        sys_getuid() ? " (through sudo)" : "");
    zt_draw(table);
}
static void job_end(void)
{
    int i = job_place, k = job_kind;
    if (kr_pending[0] && !kr_refused && job.status == 0) {    /* sudo took it and did the work: remembered as asked */
        int r = zkr_put("sudo", kr_user(), kr_host(), kr_pending);
        say("keyring: sudo's password %s", r < 0 ? zkr_why(r) : "saved");
    }
    kr_wipe();
    read_places();
    say("job %s ended: status %d", job_what, job.status);
    if (ask == 3)
        q_hide();
    if (job.status == 0 && i >= 0 && i < np) {
        if (k == 1) info(ZTI_OK, 6, "Connected: %s is in Files' places", P[i].name);
        else info(ZTI_OK, 6, "Disconnected %s", P[i].name);
        if (connect_only >= 0) quit = 1;
    } else {
        const char *w = job_last;
        if (!strncmp(w, "mount: ", 7) || !strncmp(w, "umount: ", 8)) w = strchr(w, ' ') + 1;
        info(ZTI_ERROR, 0, "%s: %s", job_what, *w ? w : "failed");
    }
    job_place = -1;
    zt_draw(table);
}
static void add_place(const char *a)
{
    char addr[96], name[PLACE_NAME];
    snprintf(addr, sizeof addr, "%s", a);
    while (*addr && addr[strlen(addr) - 1] == ' ') addr[strlen(addr) - 1] = 0;
    if (!strncmp(addr, "sftp:", 5) || (strchr(addr, '@') && !strchr(addr, ':'))) {
        /* D79 6: an SFTP address opens Zenith Transfer there (an SFTP place in Files is sftpfsd's, D71 12.4) */
        char url[110];
        snprintf(url, sizeof url, "%s%s", strncmp(addr, "sftp:", 5) ? "sftp://" : "", addr);
        char *av[] = { "/bin/zenith-transfer", url, 0 };
        int pid = sys_spawn(av[0], av, 0);
        say("open %s in zenith-transfer: %d", url, pid);
        if (pid < 0) info(ZTI_ERROR, 0, "Zenith Transfer could not start: %s (the package zenith-transfer)", zstrerror(pid) ? zstrerror(pid) : "?");
        else info(ZTI_OK, 6, "Opened %s in Zenith Transfer", addr);
        return;
    }
    const char *e = strrchr(addr, '/');           /* the name: the export's last part, made unique */
    snprintf(name, sizeof name, "%s", e && e[1] ? e + 1 : "nfs");
    for (char *c = name; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '.' || *c == '_' || *c == '-')) *c = '-';
    char base[PLACE_NAME];
    snprintf(base, sizeof base, "%.16s", name);
    for (int k = 2, dup = 1; dup && k < 99;) {
        dup = 0;
        for (int i = 0; i < np; i++) if (!strcmp(P[i].name, name)) dup = 1;
        if (dup) snprintf(name, sizeof name, "%s-%d", base, k++);
    }
    if (np >= PLACES_MAX) { info(ZTI_ERROR, 0, "At most %d places", PLACES_MAX); return; }
    if (!places_valid("nfs", name, addr)) { info(ZTI_ERROR, 0, "Write the address as HOST:/EXPORT (for example server:/export/music)"); return; }
    memset(&P[np], 0, sizeof P[np]);
    snprintf(P[np].kind, sizeof P[np].kind, "nfs");
    snprintf(P[np].name, sizeof P[np].name, "%s", name);
    snprintf(P[np].addr, sizeof P[np].addr, "%s", addr);
    int r = places_save(P, np + 1);
    if (r) { info(ZTI_ERROR, 0, "The places could not be saved: %s", zstrerror(r) ? zstrerror(r) : "?"); return; }
    say("added %s %s", name, addr);
    read_places();
    zt_set(table, np - 1);
    info(ZTI_OK, 6, "Added %s. Connect mounts it.", name);
}
static void remove_place(void)
{
    int i = sel();
    if (i < 0) return;
    if (mounted[i]) { info(ZTI_ERROR, 0, "Disconnect %s first", P[i].name); return; }
    char n[PLACE_NAME];
    snprintf(n, sizeof n, "%s", P[i].name);
    memmove(&P[i], &P[i + 1], (u32)(np - i - 1) * sizeof *P);
    int r = places_save(P, np - 1);
    say("removed %s: %d", n, r);
    read_places();
    char d[ZPATH_MAX];                  /* its empty folder goes too */
    struct place q;
    memset(&q, 0, sizeof q);
    snprintf(q.name, sizeof q.name, "%s", n);
    if (!places_dir(&q, d, sizeof d)) sys_rmdir(d);
    if (r) info(ZTI_ERROR, 0, "The places could not be saved");
    else info(ZTI_OK, 6, "Removed %s", n);
}
static void q_answer(int ok)
{
    int a = ask;
    if (a == 3) {                       /* sudo's password */
        kr_wipe();
        if (ok) {
            if (qcheck->value && qbuf[0] && strlen(qbuf) <= ZKR_PWMAX) snprintf(kr_pending, sizeof kr_pending, "%s", qbuf);
            kr_refused = 0;
            zrun_answer(&job, qbuf);
        } else
            zrun_stop(&job);
        volatile char *v = qbuf;
        for (u32 i = 0; i < sizeof qbuf; i++) v[i] = 0;
        qfield->len = qfield->cur = 0;
        q_hide();
        if (ok) info(ZTI_INFO, 0, "%s...", job_what);
        return;
    }
    q_hide();
    if (a == 1 && ok) add_place(qbuf);
    if (a == 2 && ok) remove_place();
}

/* ---- keys, buttons and the menu ---- */
enum { A_NONE, A_ADD, A_REMOVE, A_OPEN, A_CONNECT, A_RELOAD, A_HELP, A_QUIT, A_CANCEL, A_REMEMBER, A_N };
static const char *const actname[A_N] = { "none", "add", "remove", "open", "connect", "reload", "help", "quit", "cancel",
                                          "remember" };
static const char defaults[] =
    "# zenith-connect's keys (docs/man/zenith-connect.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "[main]\n<C-n> add\n<Del> remove\n<C-o> open\n<Return> connect\n<C-r> reload\n<F1> help\n<Help> help\n"
    "<C-q> quit\n<C-w> quit\n<Esc> cancel\n<C-k> remember\n";
static struct kbind binds[24];
static struct keyset K = { actname, A_N, binds, 0, 24, "" };
static void act(int a)
{
    int s = sel();
    switch (a) {
    case A_ADD:
        if (!busy()) q_show(1, "NFS export (HOST:/EXPORT)", 1, 0, 0, "Add");
        break;
    case A_REMOVE:
        if (s >= 0 && !busy()) {
            char t[100];
            snprintf(t, sizeof t, "Forget the place %s?", P[s].name);
            q_show(2, t, 0, 0, 0, "Remove");
        }
        break;
    case A_OPEN:
        if (s >= 0 && mounted[s]) {
            static char d[ZPATH_MAX];
            places_dir(&P[s], d, sizeof d);
            char *av[] = { "/bin/zenith-files", d, 0 };
            say("open %s: %d", d, sys_spawn(av[0], av, 0));
        }
        break;
    case A_CONNECT: if (s >= 0 && !busy()) start(mounted[s] ? 2 : 1, s); break;
    case A_RELOAD: read_places(); break;
    case A_HELP:
        info(ZTI_INFO, 12, "Ctrl+N adds a place, Return connects or disconnects, Ctrl+O opens it in Files, Del forgets it");
        break;
    case A_QUIT: quit = 1; break;
    case A_CANCEL:
        if (ask) q_answer(0);
        else zt_info(bar, 0, 0, 0, 0, 0);
        break;
    }
    refresh();
}
static void b_add(struct zt_w *w) { (void)w; act(A_ADD); }
static void b_remove(struct zt_w *w) { (void)w; act(A_REMOVE); }
static void b_open(struct zt_w *w) { (void)w; act(A_OPEN); }
static void b_connect(struct zt_w *w) { (void)w; act(A_CONNECT); }
static void t_chosen(struct zt_w *w) { act(w->value >= 0 && w->value < np && mounted[w->value] ? A_OPEN : A_CONNECT); }
/* every key first: the program's actions (its keys file), the question's Return and Esc, the tick box's key */
static int prefix;
static int keyhook(struct dpyev *e)
{
    if (e->type != EV_KEY || !win || e->win != (unsigned)win->id)
        return 0;
    int k = keys_code(e);
    if (!k)
        return 0;
    const struct kbind *b;
    if (prefix) {
        b = keys_find(&K, prefix, k);
        prefix = 0;
    } else if (keys_prefix(&K, k)) {
        prefix = k;
        return 1;
    } else
        b = keys_find(&K, k, 0);
    int a = b ? b->act : 0;
    if (ask) {                          /* the question: Return answers, Esc cancels, the tick box's key; the rest typed */
        if (k == 13) { q_answer(1); refresh(); return 1; }
        if (a == A_CANCEL || k == 27) { q_answer(0); refresh(); return 1; }
        if (ask == 3 && a == A_REMEMBER) { zt_set(qcheck, !qcheck->value); q_tick(qcheck); return 1; }
        return 0;
    }
    if (!a || a == A_REMEMBER)
        return 0;
    act(a);
    return 1;
}
static void on_menu(struct zt_win *w, int m, int item)
{
    (void)w;
    static const u8 map[6] = { A_ADD, A_REMOVE, A_CONNECT, A_OPEN, A_RELOAD, A_QUIT };
    if (m == 0 && item >= 0 && item < 6) act(map[item]);
}
static void on_close(struct zt_win *w) { (void)w; quit = 1; }

static int polls;
static void idle(void)
{
    if (busy()) {
        zrun_poll(&job);
        if (job.asked && ask != 3 && !kr_tried) {
            kr_tried = 1;                       /* the keyring first, once a job */
            char pw[ZKR_PWMAX + 1];
            int r = zkr_get("sudo", kr_user(), kr_host(), pw, sizeof pw);
            if (r > 0) {
                kr_used = 1;
                kr_refused = 0;
                zrun_answer(&job, pw);
                say("sudo's password answered from the keyring");
            } else
                say("keyring: %s", r == -ENOENT ? "no saved password" : zkr_why(r));
            volatile char *v = pw;
            for (u32 k = 0; k < sizeof pw; k++) v[k] = 0;
        }
        if (job.asked && ask != 3) {
            int refused = kr_used && kr_refused;
            char t[160];
            snprintf(t, sizeof t, refused ? "The saved password was refused: %s needs your password (sudo)" :
                     "%s needs your password (sudo)", job_what);
            kr_used = 0;
            q_show(3, t, 1, 1, 1, "OK");
            say("sudo asked for a password");
        }
        if (job.done) job_end();
    } else if (++polls >= 10) {         /* (every 2 s: a mount made elsewhere shows) */
        polls = 0;
        int ch = 0;
        for (int i = 0; i < np; i++) { int m = places_mounted(&P[i]); if (m != mounted[i]) { mounted[i] = m; ch = 1; } }
        if (ch) { last_sel = -2; zt_draw(table); }
    }
    refresh();
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", defaults); return 0; }
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0;
    const char *only = 0;
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) verbose++;
        else if (!strcmp(argv[a], "-c") && a + 1 < argc) only = argv[++a];
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (a < argc) zusage(USAGE);
    u32 t0 = sys_hrtime();
    read_places();
    if (only) {
        for (int i = 0; i < np; i++) if (!strcmp(P[i].name, only)) connect_only = i;
        if (connect_only < 0) { dprintf(2, "%s: %s: no such place\n", ME, only); return 1; }
        if (mounted[connect_only]) return 0;
    }
    int r = zt_open(ME);
    if (r < 0) { dprintf(2, "%s: %s\n", ME, zwhy("no desktop")); return 1; }
    if (keys_load(&K, defaults, sizeof defaults - 1, ME) && verbose)
        dprintf(1, "%s: wrote ~/.config/%s/keys\n", ME, ME);
    if (K.bad[0]) dprintf(2, "%s: %s\n", ME, K.bad);

    struct zt_w *root = zt_vbox(), *head = zt_add(root, zt_hbox());
    struct zt_w *title = zt_add(head, zt_label("Network places"));
    (void)title;
    zt_add(head, zt_space());
    btn[0] = zt_add(head, zt_button("Add", b_add));
    btn[1] = zt_add(head, zt_button("Remove", b_remove));
    btn[2] = zt_add(head, zt_button("Open", b_open));
    btn[3] = zt_add(head, zt_button("Disconnect", b_connect));      /* (its widest name measured first) */
    btn[3]->flags |= ZWF_DEFAULT;
    qrow = zt_add(root, zt_hbox());
    qrow->flags |= ZWF_HIDE;
    qlabel = zt_add(qrow, zt_label(""));
    qfield = zt_add(qrow, zt_field(qbuf, sizeof qbuf, q_field));
    qfield->flags |= ZWF_GROW;
    qcheck = zt_add(qrow, zt_check("Remember the password", 0, q_tick));
    zt_add(qrow, zt_button("Cancel", q_cancelb));
    qok = zt_add(qrow, zt_button("Remove", q_okb));               /* (its widest name measured first) */
    bar = zt_add(root, zt_infobar());
    empty = zt_add(root, zt_label("No network places yet. Add one: an NFS export as HOST:/EXPORT."));
    empty->flags |= ZWF_DIM | ZWF_GROW | ZWF_HIDE;
    table = zt_add(root, zt_table(cols, 3, np, cell, t_chosen));
    table->flags |= ZWF_GROW | ZWF_FILL;
    table->colour = colour;
    table->icon = icon;
    foot1 = zt_add(root, zt_label(""));
    foot1->flags |= ZWF_SMALL;
    struct zt_w *foot2 = zt_add(root, zt_label("NFS is not encrypted: use it at home, not over the Internet. An SFTP "
                                               "address opens Zenith Transfer."));
    foot2->flags |= ZWF_SMALL | ZWF_DIM;
    if (np) zt_set(table, 0);
    else { empty->flags &= (u8)~ZWF_HIDE; table->flags |= ZWF_HIDE; }

    if (ww <= 0 || wh <= 0) {          /* (the size it had when it last closed, else a default) */
        int sw = 150 * zt_th.unit, sh = 80 * zt_th.unit;
        zx_size_load(ME, &sw, &sh);
        ww = ww > 0 ? ww : sw;
        wh = wh > 0 ? wh : sh;
    }
    win = zt_window_at("Network places", root, ax, ay, ww, wh);
    if (!win) { dprintf(2, "%s: %s\n", ME, zwhy("no window")); zt_end(); return 1; }
    win->menu = on_menu;
    win->close = on_close;
    win->focus = table;
    zt_event_hook = keyhook;
    zt_menu(win, "Places\tAdd...\tRemove\tConnect or disconnect\tOpen in Files\tRead again\tQuit\n");
    if (connect_only >= 0) { zt_set(table, connect_only); start(1, connect_only); }
    refresh();
    zt_step(0);
    say("shown in %u ms: %d places", (sys_hrtime() - t0) / 709u, np);
    while (!quit && zt_step(busy() ? 20 : -1) > 0)     /* (asleep until an event while no job runs) */
        idle();
    if (busy()) zrun_stop(&job);
    if (win) zx_size_save(ME, win->w, win->h);
    zt_end();
    return connect_only >= 0 && !mounted[connect_only] ? 1 : 0;
}
