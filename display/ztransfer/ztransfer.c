/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-transfer: Zenith Transfer, files to and from a server (DESIGN D79, docs/d79-transfer.md 5;
 * docs/man/zenith-transfer.txt). One window: a connect bar (SFTP, FTP or FTPS; server, user, password, "Remember the
 * password"), the inline bar for what is going on and for questions, the local folder on the left and the server's on
 * the right (kit tables: name, size, date; folders first, sortable), the copy's progress bar. Copy with Upload and
 * Download, Return or a double click on a file, or by dragging a row onto the other table; folders are copied whole.
 * The connection is user/fxconn.c (shared with sftp and ftp): SFTP through ssh -Z, FTP through mailconn and the TLS
 * helper; every wait goes through gwait, so the window keeps drawing; clicks and keys are held back meanwhile and Esc
 * cancels. Passwords: the keyring (service sftp or ftp), else asked; one the server accepted is saved when the box is
 * ticked. */
#include "libz.h"
#include "zt.h"
#include "../keys.h"
#include "../../user/fxconn.h"

#define ME "zenith-transfer"
#define DEPTH 16                        /* a folder copied whole: at most this deep */
static const char USAGE[] = "usage: zenith-transfer [-v] [-at X Y] [-size W H] [sftp://|ftp://|ftps://][USER@]HOST[:PORT][/DIR]\n"
                            "       zenith-transfer -K\n";
enum { A_NONE, A_CONNECT, A_UPLOAD, A_DOWNLOAD, A_MKDIR, A_RENAME, A_DELETE, A_REFRESH, A_UP, A_QUIT, A_HELP, A_N };
static const char *const actname[A_N] = { "none", "connect", "upload", "download", "mkdir", "rename", "delete",
                                          "refresh", "up", "quit", "help" };
static const char defkeys[] =
    "# zenith-transfer's keys (docs/man/zenith-transfer.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "[main]\n<C-k> connect\n<C-u> upload\n<C-d> download\n<C-n> mkdir\n<F2> rename\n<Del> delete\n<F5> refresh\n"
    "<C-r> refresh\n<BS> up\n<C-q> quit\n<C-w> quit\n<F1> help\n<Help> help\n";
static struct kbind binds[40];
static struct keyset keys = { actname, A_N, binds, 0, 40, "" };

static int verbose, busy, cancel_req, quit_req, asking, qbtns;    /* qbtns: a question in the bar with this many
                                         * buttons (Return presses the last: the default answer) */
static int answer;                      /* -1 waiting, then the button (or 1 Return) */
static struct fxc C;
static struct fxlist LL, RL;            /* the local and the remote folder's entries (swapped in whole: draws never
                                         * see one half made) */
static char lcwd[ZPATH_MAX] = "/";
static struct zt_win *win;
static struct zt_w *seg, *fserver, *fuser, *fpw, *frem, *bconnect, *bar, *ltbl, *rtbl, *lpath, *rpath, *prog, *plabel,
                   *status, *namerow, *namelabel, *namefield, *bup, *bdown, *bmk, *bren, *bdel, *brefresh, *bstop;
static char sserver[128], suser[64], spw[128], sname[256], lptext[ZPATH_MAX + 8], rptext[FX_PATHMAX + 8], ptext[160],
            stext[160], nametext[120];
static struct zt_w *lastpane;           /* the table last used (the one Rename and Delete act on) */

static void vsay(const char *fmt, ...)
{
    if (!verbose) return;
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    dprintf(1, "%s: %s\n", ME, b);
}
/* news goes to the status line (one label drawn again); errors and questions to the inline bar. The bar shown or
 * hidden lays the whole window out again and draws all of it: seconds on a 68020, so not for every step */
static char news[160];
static void set_status(void);
static void bsay(int kind, int secs, const char *fmt, va_list ap)
{
    char b[240];
    vsnprintf(b, sizeof b, fmt, ap);
    (void)secs;
    if (kind == ZTI_ERROR) { if (bar) zt_info(bar, kind, b, 0, 0, 0); }
    else { snprintf(news, sizeof news, "%s", b); if (status) set_status(); }
    vsay("bar %s", b);
}
static void say(const char *fmt, ...) { va_list ap; va_start(ap, fmt); bsay(ZTI_INFO, 0, fmt, ap); va_end(ap); }
static void say_ok(const char *fmt, ...) { va_list ap; va_start(ap, fmt); bsay(ZTI_OK, 5, fmt, ap); va_end(ap); }
static void say_err(const char *fmt, ...) { va_list ap; va_start(ap, fmt); bsay(ZTI_ERROR, 0, fmt, ap); va_end(ap); }
static void link_say(const char *m) { say("%s%s", m, busy ? " (Esc cancels)" : ""); }
/* a label's new text: its box cleared and drawn in the next pass (a label drawn at once over its old text would leave
 * the old glyphs, and the old text's tail, where the new one is shorter) */
static void relabel(struct zt_w *w, const char *t)
{
    w->text = t;
    if (w->win && !(w->flags & ZWF_HIDE)) zt_damage(w->win, w->x, w->y, w->w, w->h);
}
static void wipe(void *p, u32 n) { volatile char *v = p; while (n--) *v++ = 0; }

/* ---- waiting with the window alive ---- */
static int hold(struct dpyev *e)        /* (zt_event_hook) */
{
    if (!busy) return 0;
    if (e->type == EV_KEY) {
        int k = e->code & 0x80 ? 0 : keys_code(e);
        if (k == 27) { cancel_req = 1; return 1; }
        if (k == 13 && asking && qbtns) { answer = qbtns - 1; return 1; }
        return !asking;                 /* (a question: its field and buttons take keys) */
    }
    if (e->type == EV_CLOSE) { cancel_req = quit_req = 1; return 1; }
    if (asking) return 0;
    return e->type == EV_BUTTON || e->type == EV_MENU;
}
static int gwait(int fd, int out, int ms)
{
    u32 end = sys_ticks() + (u32)(ms / 10);
    for (;;) {
        if (cancel_req) return -1;
        int left = (int)(end - sys_ticks());
        if (left <= 0) return 0;
        struct pollfd p[2] = { { dpy_port(), POLLPORT | POLLRDBAND, 0 }, { fd, out ? POLLOUT : POLLIN, 0 } };
        sys_evwait(p, 2, left);
        if (p[1].revents) return 1;
        zt_step(0);
    }
}

/* ---- questions in the bar (asked from inside a network step: a loop of their own until answered) ---- */
static void q_btn(struct zt_w *w) { answer = w->value < 0 ? 0 : w->value; }
static void q_ret(struct zt_w *w) { (void)w; answer = 1; }
static int wait_answer(void)
{
    answer = -1;
    asking = 1;
    while (answer < 0 && !cancel_req && zt_step(25) > 0) {}
    asking = qbtns = 0;
    return cancel_req ? -1 : answer;
}
static void name_row(int on, const char *label, const char *init)
{
    if (on) {
        snprintf(nametext, sizeof nametext, "%s", label);
        relabel(namelabel, nametext);
        snprintf(sname, sizeof sname, "%s", init);
        namefield->len = namefield->cur = (unsigned short)strlen(sname);
        namefield->top = 0;
        namerow->flags &= ~ZWF_HIDE;
    } else
        namerow->flags |= ZWF_HIDE;
    zt_relayout(win);
    if (on) { win->focus = namefield; zt_draw(namefield); }
}
static int ask(int kind, const char *text, const char *note, char *buf, int cap)
{
    static const char *const yn[2] = { "Cancel", "Trust it" };
    if (kind == FXQ_HOSTKEY) {
        char m[240];
        const char *fp = strchr(text, ' ');
        snprintf(m, sizeof m, "%s's key is not known yet%s: %s. Trust it?", C.host,
                 !strncmp(text, "other", 5) ? " (it is known with a key of another type)" : "", fp ? fp + 1 : text);
        vsay("hostkey asked: %s", text);
        zt_info(bar, ZTI_WARN, m, yn, 2, q_btn);
        qbtns = 2;
        int a = wait_answer();
        zt_info(bar, ZTI_INFO, 0, 0, 0, 0);
        snprintf(buf, (u32)cap, "%s", a == 1 ? "yes" : "no");
        vsay("hostkey %s", a == 1 ? "trusted" : "refused");
        return a == 1 ? 0 : -1;
    }
    if (kind == FXQ_PASSWORD && !note && spw[0]) {     /* the password typed in the bar */
        snprintf(buf, (u32)cap, "%s", spw);
        C.remember = frem->value;
        vsay("password from the connect bar (remember: %s)", C.remember ? "yes" : "no");
        return 0;
    }
    if (kind == FXQ_PASSWORD && !note) vsay("password: not in the keyring, asked");
    char l[120];
    snprintf(l, sizeof l, "%s%s%s", note ? note : "", note ? " " : "",
             kind == FXQ_PASSPHRASE ? "The key's passphrase:" : kind == FXQ_TEXT ? text : "Password:");
    vsay("asked: %s", l);
    zt_secret(namefield, kind != FXQ_TEXT);
    struct zt_w *was = win->focus;
    name_row(1, l, "");
    namefield->fn = q_ret;
    zt_info(bar, ZTI_INFO, kind == FXQ_TEXT ? text : "Type it and press Return (Esc cancels)", 0, 0, 0);
    int a = wait_answer();
    namefield->fn = 0;
    snprintf(buf, (u32)cap, "%s", sname);
    wipe(sname, sizeof sname);
    namefield->len = namefield->cur = 0;
    zt_secret(namefield, 0);
    name_row(0, "", "");
    win->focus = was && was != namefield ? was : rtbl;
    if (kind == FXQ_PASSWORD) C.remember = frem->value;
    return a < 0 || !buf[0] ? -1 : 0;
}

/* ---- the tables ---- */
static const struct zt_col cols[3] = { { "Name", 0, 0 }, { "Size", 14, ZTC_RIGHT }, { "Date", 22, ZTC_RIGHT } };
static struct fxlist *list_of(struct zt_w *w) { return w == ltbl ? &LL : &RL; }
static const char *size_text(const struct fxent *e, char *b)
{
    if (e->kind == FXK_DIR) return "";
    if (e->big) return "> 4 GB";
    if (e->size < 10000) snprintf(b, 16, "%u", e->size);
    else if (e->size < 10000u << 10) snprintf(b, 16, "%u KB", (e->size + 1023) >> 10);
    else snprintf(b, 16, "%u.%u MB", e->size >> 20, ((e->size >> 10) & 1023) * 10 / 1024);
    return b;
}
static const char *cell(struct zt_w *w, int row, int col)
{
    struct fxlist *l = list_of(w);
    static char b[2][24];
    static int k;
    if (row < 0 || row >= l->n) return 0;
    const struct fxent *e = &l->e[row];
    k ^= 1;
    if (col == 0) return fx_name(l, row);
    if (col == 1) return size_text(e, b[k]);
    if (!e->mtime) return "";
    struct zdt d;
    zldate(e->mtime, &d);
    snprintf(b[k], sizeof b[k], "%04d-%02d-%02d %02d:%02d", d.year, d.mon, d.day, d.hour, d.min);
    return b[k];
}
static const char *icon(struct zt_w *w, int row)
{
    struct fxlist *l = list_of(w);
    if (row < 0 || row >= l->n) return 0;
    return l->e[row].kind == FXK_DIR ? "folder" : l->e[row].kind == FXK_LINK ? "document" : "file";
}
static int sortcol[2], sortdesc[2];
static void sorted(struct zt_w *w, int col, int desc)
{
    int i = w == rtbl;
    sortcol[i] = col;
    sortdesc[i] = desc;
    fx_sort(list_of(w), col == 1 ? FXS_SIZE : col == 2 ? FXS_TIME : FXS_NAME, desc);
}
static void shown(struct zt_w *t, struct fxlist *nl, const char *keep)
{
    struct fxlist *l = list_of(t);
    fx_free(l);
    *l = *nl;
    memset(nl, 0, sizeof *nl);
    sorted(t, sortcol[t == rtbl], sortdesc[t == rtbl]);
    zt_setcount(t, l->n);
    int sel = l->n ? 0 : -1;
    for (int i = 0; keep && i < l->n; i++) if (!strcmp(fx_name(l, i), keep)) sel = i;
    zt_set(t, sel);
    t->top = sel > 5 ? sel - 5 : 0;
    /* (new rows: the whole table cleared and drawn in the next pass, so no row keeps an old highlight) */
    if (t->win && !(t->flags & ZWF_HIDE)) zt_damage(t->win, t->x, t->y, t->w, t->h);
}
static const char *chosen(struct zt_w *t)
{
    struct fxlist *l = list_of(t);
    return t->value >= 0 && t->value < l->n ? fx_name(l, t->value) : 0;
}
static const struct fxent *chosen_e(struct zt_w *t)
{
    struct fxlist *l = list_of(t);
    return t->value >= 0 && t->value < l->n ? &l->e[t->value] : 0;
}

/* a path in at most room pixels: its end kept, its start given up for "…" (both panes' labels as wide, so the two
 * halves of the window stay equal and a long path never widens the window past its edge) */
static int pathroom;
static void fit_path(char *out, u32 cap, const char *p)
{
    u32 n = (u32)strlen(p), s = 0;
    if (zt_textw(ZF_UI, p, (int)n) <= pathroom) { snprintf(out, cap, "%s", p); return; }
    int ell = zt_textw(ZF_UI, "\xe2\x80\xa6", 3);
    while (s < n && zt_textw(ZF_UI, p + s, (int)(n - s)) + ell > pathroom) {
        s++;
        while (s < n && ((unsigned char)p[s] & 0xC0) == 0x80) s++;    /* (whole characters) */
    }
    snprintf(out, cap, "\xe2\x80\xa6%s", p + s);
}
static void set_paths(void)
{
    if (!win) return;                   /* (the window's width is the measure) */
    int w = win->w;
    pathroom = w / 2 - zt_px(32);       /* (half the window less the Up button, the gaps and the margins) */
    if (pathroom < zt_px(20)) pathroom = zt_px(20);
    int changed = lpath->sw != pathroom;
    lpath->sw = rpath->sw = (short)pathroom;
    fit_path(lptext, sizeof lptext, lcwd);
    relabel(lpath, lptext);
    fit_path(rptext, sizeof rptext, C.up ? C.cwd : "Not connected");
    relabel(rpath, rptext);
    if (changed && win) zt_relayout(win);
}
static void set_buttons(void)
{
    int up = C.up && !busy;
    zt_enable(bup, up);
    zt_enable(bdown, up);
    zt_enable(bmk, !busy);
    zt_enable(bren, !busy);
    zt_enable(bdel, !busy);
    zt_enable(brefresh, !busy);
    zt_enable(bconnect, !busy);
    zt_settext(bconnect, C.up ? "Disconnect" : "Connect");
    if (!busy != !!(bstop->flags & ZWF_HIDE)) {
        if (busy) bstop->flags &= ~ZWF_HIDE; else bstop->flags |= ZWF_HIDE;
        zt_relayout(win);
    }
}
static void set_status(void)
{
    int n = 0;
    if (news[0]) n = snprintf(stext, sizeof stext, "%.100s  -  ", news);
    if (C.up) snprintf(stext + n, sizeof stext - (u32)n, "%s %s%s%s, %d here, %d there", C.proto == FXP_SFTP ? "SFTP" : C.proto == FXP_FTPS ? "FTPS" : "FTP",
                       C.user[0] ? C.user : "", C.user[0] ? "@" : "", C.host, LL.n, RL.n);
    else snprintf(stext + n, sizeof stext - (u32)n, "%d here, not connected", LL.n);
    relabel(status, stext);
}

/* ---- the local side ---- */
static int local_read(const char *keep)
{
    char **names;
    int e = 0, n = dir_list_some(lcwd, &names, &e);
    if (n < 0) { say_err("%s: %s", lcwd, zwhy("cannot read")); return -1; }
    struct fxlist nl;
    memset(&nl, 0, sizeof nl);
    for (int i = 0; i < n; i++) {
        struct ustat s2, *s = 0;
        char *p = path_join(lcwd, names[i]);
        if (p && sys_stat(p, &s2) == 0) s = &s2;  /* (links followed: a link to a folder is a folder) */
        free(p);
        int t = s ? (int)(s->mode & 0170000) : 0;
        fx_add(&nl, names[i], (u32)strlen(names[i]), s ? s->size : 0, 0, s ? s->mtime : 0, s ? (int)s->mode : 0,
               t == 0040000 ? FXK_DIR : FXK_FILE);
    }
    dir_free(names, n);
    shown(ltbl, &nl, keep);
    set_paths();
    set_status();
    return 0;
}
static int local_join(char *out, const char *name)
{
    return fx_join(out, ZPATH_MAX, lcwd, name) < 0 ? -1 : 0;
}
static void local_cd(const char *name)
{
    char p[ZPATH_MAX], keep[FX_NAMEMAX + 1] = "";
    if (!strcmp(name, "..")) {
        char *s = strrchr(lcwd, '/');
        if (!s || !strcmp(lcwd, "/")) return;
        snprintf(keep, sizeof keep, "%s", s + 1);
        if (s == lcwd) s[1] = 0; else *s = 0;
        local_read(keep);
        return;
    }
    if (local_join(p, name) < 0) return;
    struct ustat st;
    if (sys_stat(p, &st) < 0 || (st.mode & 0170000) != 0040000) { say_err("%s: not a folder", name); return; }
    char old[ZPATH_MAX];
    memcpy(old, lcwd, sizeof old);
    memcpy(lcwd, p, sizeof lcwd);
    if (local_read(0) < 0) { memcpy(lcwd, old, sizeof lcwd); local_read(0); }
}

/* ---- the operations (each with the window alive; input held back) ---- */
static int busy_begin(void)
{
    if (busy) return 0;
    busy = 1;
    cancel_req = 0;
    news[0] = 0;
    if (bar && !(bar->flags & ZWF_HIDE)) zt_info(bar, ZTI_INFO, 0, 0, 0, 0);    /* (an old error goes) */
    set_buttons();
    return 1;
}
static void busy_end(void)
{
    busy = 0;
    cancel_req = 0;
    set_buttons();
    set_status();
    zt_set(prog, 0);
    relabel(plabel, "");
    if (quit_req) zt_quit();
}
static int remote_read(const char *keep)
{
    struct fxlist nl;
    memset(&nl, 0, sizeof nl);
    say("Reading %s (Esc cancels)", C.cwd);
    int r = fxc_list(&C, &nl);
    if (r < 0) {
        fx_free(&nl);
        say_err("%s", cancel_req ? "Cancelled" : C.err);
        if (!C.up) { struct fxlist z; memset(&z, 0, sizeof z); shown(rtbl, &z, 0); }
        set_paths();
        return r;
    }
    vsay("remote %s: %d entries%s", C.cwd, nl.n, nl.dropped ? " (some names not shown)" : "");
    shown(rtbl, &nl, keep);
    set_paths();
    zt_info(bar, ZTI_INFO, 0, 0, 0, 0);
    if (RL.dropped) say("%d name%s with unusual characters not shown", RL.dropped, RL.dropped == 1 ? "" : "s");
    return 0;
}
/* connected again after a lost connection (the next action's): 0 up, < 0 not */
static int ensure(void)
{
    if (C.up) return 0;
    if (!C.host[0]) { say_err("Not connected"); return -1; }
    say("Connecting to %s (Esc cancels)", C.host);
    if (fxc_open(&C) < 0) { say_err("%s", cancel_req ? "Cancelled" : C.err); return -1; }
    return 0;
}

static char startdir[FX_PATHMAX];
static void op_connect(void)
{
    if (!busy_begin()) return;
    if (C.up) {
        fxc_close(&C, 0);
        vsay("disconnected");
        struct fxlist z;
        memset(&z, 0, sizeof z);
        shown(rtbl, &z, 0);
        set_paths();
        say_ok("Disconnected");
        busy_end();
        return;
    }
    char dir[FX_PATHMAX] = "";
    struct fxc n;
    fxc_init(&n);
    char addr[256];
    snprintf(addr, sizeof addr, "%s%s%s", suser, suser[0] ? "@" : "", sserver);
    n.proto = seg->value == 0 ? FXP_SFTP : seg->value == 1 ? FXP_FTP : FXP_FTPS;
    if (!sserver[0] || fxc_parse(&n, addr, dir, sizeof dir) < 0) {
        say_err("Write the server as HOST or HOST:PORT (a user as USER@HOST)");
        busy_end();
        return;
    }
    fxc_close(&C, 1);
    C.proto = n.proto;
    memcpy(C.host, n.host, sizeof C.host);
    memcpy(C.user, n.user, sizeof C.user);
    C.port = n.port;
    C.cwd[0] = 0;
    say("Connecting to %s (Esc cancels)", C.host);
    vsay("connecting: %s %s%s%s port %d", C.proto == FXP_SFTP ? "sftp" : C.proto == FXP_FTPS ? "ftps" : "ftp",
         C.user, C.user[0] ? "@" : "", C.host, C.port);
    C.typed = spw[0] != 0;              /* (typed now: it wins over an old one in the keyring) */
    int r = fxc_open(&C);
    C.typed = 0;                        /* (a lost connection made again: the keyring has it) */
    wipe(spw, sizeof spw);
    fpw->len = fpw->cur = 0;
    zt_draw(fpw);
    if (r < 0) {
        vsay("connect failed: %s", cancel_req ? "cancelled" : C.err);
        say_err("%s", cancel_req ? "Cancelled" : C.err);
        win->focus = fpw;               /* (Return there tries again) */
        zt_draw(fpw);
        busy_end();
        return;
    }
    vsay("connected to %s in %s", C.host, C.cwd);
    if (!dir[0] && startdir[0]) snprintf(dir, sizeof dir, "%s", startdir);
    startdir[0] = 0;
    if (dir[0] && fxc_cd(&C, dir[0] == '/' && dir[1] == '~' ? (dir[2] ? dir + 3 : ".") : dir) < 0) say_err("%s", C.err);
    remote_read(0);
    say_ok("Connected to %s", C.host);
    busy_end();
}

/* a copy's progress: the bar and its words, twice a second */
static u32 p_t0, p_last, p_base, p_all;
static char p_name[64];
static void progress(u32 done, u32 total)
{
    u32 now = sys_ticks();
    if (now - p_last < 50 && done < total) return;
    p_last = now;
    u32 d = p_base + done, t = p_all ? p_all : total;
    zt_set(prog, t ? (int)(t >= 1000 ? d / (t / 1000) : d * 1000 / t) : 0);
    u32 dt = now - p_t0, rate = dt ? d / dt * 100 + d % dt * 100 / dt : 0;
    snprintf(ptext, sizeof ptext, "%s  %u KB of %u KB  %u KB/s", p_name, d >> 10, t >> 10, rate >> 10);
    relabel(plabel, ptext);
}
static void copy_begin(const char *name, u32 all)
{
    snprintf(p_name, sizeof p_name, "%.60s", name);
    p_t0 = p_last = sys_ticks();
    p_base = 0;
    p_all = all;
}

/* "Replace?" when the target is there: 1 go on, 0 skip, -1 cancelled */
static int replace_ok(const char *name, int *all)
{
    static const char *const b[3] = { "Cancel", "Replace", "Replace all" };
    if (*all) return 1;
    char m[200];
    snprintf(m, sizeof m, "%s is there already. Replace it?", name);
    zt_info(bar, ZTI_WARN, m, b, 3, q_btn);
    qbtns = 2;                          /* (Return: Replace) */
    int a = wait_answer();
    zt_info(bar, ZTI_INFO, 0, 0, 0, 0);
    if (a == 2) *all = 1;
    return a <= 0 ? -1 : 1;
}

/* downloads: a file, or a folder whole (depth: its level) -> 0, < 0 stopped */
static int get_one(const char *name, int kind, u32 size, const char *ldir, int depth, int *all)
{
    char lp[ZPATH_MAX];
    if (fx_badname(name) || fx_join(lp, sizeof lp, ldir, name) < 0) { say_err("%s: not a plain name", name); return -1; }
    if (kind == FXK_DIR) {
        if (depth >= DEPTH) { say_err("%s: more than %d folders deep", name, DEPTH); return -1; }
        struct ustat st;
        if (sys_stat(lp, &st) < 0 && sys_mkdir(lp) < 0) { say_err("%s: %s", lp, zwhy("cannot make the folder")); return -1; }
        if (fxc_cd(&C, name) < 0) { say_err("%s", C.err); return -1; }
        struct fxlist l;
        memset(&l, 0, sizeof l);
        int r = fxc_list(&C, &l);
        for (int i = 0; r >= 0 && i < l.n; i++)
            r = get_one(fx_name(&l, i), l.e[i].kind, l.e[i].size, lp, depth + 1, all);
        fx_free(&l);
        if (C.up && fxc_cd(&C, "..") < 0 && r >= 0) { say_err("%s", C.err); r = -1; }
        if (r < 0 && !C.err[0]) say_err("%s", C.err);
        return r;
    }
    if (kind == FXK_OTHER) return 0;
    if (size == 0 && kind == FXK_LINK) {        /* (a link: its size from the server; a link to a folder copied as one) */
        int isdir;
        if (fxc_size(&C, name, &size, &isdir) == 0 && isdir) return get_one(name, FXK_DIR, 0, ldir, depth, all);
    }
    struct ustat st;
    if (sys_stat(lp, &st) == 0) {
        if ((st.mode & 0170000) == 0040000) { say_err("%s: a folder is there", lp); return -1; }
        if (replace_ok(name, all) < 0) return -1;
    }
    copy_begin(name, size);
    say("Downloading %s (Esc cancels)", name);
    long r = fxc_get(&C, name, lp, size);
    if (r < 0) { say_err("%s", cancel_req ? "Cancelled: the half-copied file removed" : C.err); vsay("download %s failed: %s", name, cancel_req ? "cancelled" : C.err); return -1; }
    vsay("downloaded %s: %ld bytes", name, r);
    return 0;
}
static int put_one(const char *name, const char *ldir, int depth, int *all)
{
    char lp[ZPATH_MAX];
    if (fx_join(lp, sizeof lp, ldir, name) < 0) return -1;
    struct ustat st;
    if (sys_stat(lp, &st) < 0) { say_err("%s: %s", lp, zwhy("cannot read")); return -1; }
    if ((st.mode & 0170000) == 0040000) {
        if (depth >= DEPTH) { say_err("%s: more than %d folders deep", name, DEPTH); return -1; }
        int dir = 0;
        u32 sz;
        if ((fxc_size(&C, name, &sz, &dir) < 0 || !dir) && fxc_mkdir(&C, name) < 0) { say_err("%s", C.err); return -1; }
        if (fxc_cd(&C, name) < 0) { say_err("%s", C.err); return -1; }
        char **names;
        int e = 0, n = dir_list_some(lp, &names, &e), r = 0;
        for (int i = 0; r >= 0 && i < n; i++) r = put_one(names[i], lp, depth + 1, all);
        if (n >= 0) dir_free(names, n);
        if (C.up && fxc_cd(&C, "..") < 0 && r >= 0) { say_err("%s", C.err); r = -1; }
        return r;
    }
    if ((st.mode & 0170000) != 0100000) return 0;
    if (depth == 0) {
        for (int i = 0; i < RL.n; i++)
            if (!strcmp(fx_name(&RL, i), name) && replace_ok(name, all) < 0) return -1;
    } else {                            /* (inside a folder: asked the server) */
        u32 sz;
        int dir = 0;
        if (fxc_size(&C, name, &sz, &dir) == 0 && !dir && replace_ok(name, all) < 0) return -1;
        C.err[0] = 0;
    }
    copy_begin(name, st.size);
    say("Uploading %s (Esc cancels)", name);
    long r = fxc_put(&C, lp, name);
    if (r < 0) { say_err("%s", cancel_req ? "Cancelled" : C.err); vsay("upload %s failed: %s", name, cancel_req ? "cancelled" : C.err); return -1; }
    vsay("uploaded %s: %ld bytes", name, r);
    return 0;
}
static void op_download(void)
{
    const struct fxent *e = chosen_e(rtbl);
    if (!e) { say_err("Choose a file on the server's side"); return; }
    if (!busy_begin()) return;
    char name[FX_NAMEMAX + 1];
    snprintf(name, sizeof name, "%s", chosen(rtbl));
    int kind = e->kind, all = 0;
    u32 size = e->size;
    if (e->big) { say_err("%s: a file of 4 GB or more", name); busy_end(); return; }
    if (ensure() == 0) {
        u32 t0 = sys_ticks();
        if (get_one(name, kind, size, lcwd, 0, &all) == 0) say_ok("Downloaded %s (%u s)", name, (sys_ticks() - t0) / 100);
    }
    local_read(name);
    busy_end();
}
static void op_upload(void)
{
    const char *n = chosen(ltbl);
    if (!n) { say_err("Choose a file on your side"); return; }
    if (!busy_begin()) return;
    char name[FX_NAMEMAX + 1];
    snprintf(name, sizeof name, "%s", n);
    int all = 0;
    if (ensure() == 0) {
        u32 t0 = sys_ticks();
        int r = put_one(name, lcwd, 0, &all);
        if (C.up) remote_read(name);
        if (r == 0) say_ok("Uploaded %s (%u s)", name, (sys_ticks() - t0) / 100);
    }
    busy_end();
}
static void op_open(struct zt_w *t)     /* Return or a double click: a folder entered, a file copied over */
{
    const struct fxent *e = chosen_e(t);
    if (!e) return;
    char name[FX_NAMEMAX + 1];
    snprintf(name, sizeof name, "%s", chosen(t));
    if (t == ltbl) {
        if (e->kind == FXK_DIR) local_cd(name);
        else if (C.up) op_upload();
        return;
    }
    if (e->kind == FXK_DIR || e->kind == FXK_LINK) {
        if (!busy_begin()) return;
        if (ensure() == 0) {
            int r = fxc_cd(&C, name);
            if (r == 0) remote_read(0);
            else if (e->kind == FXK_LINK && C.up) { busy_end(); op_download(); return; }
            else say_err("%s", C.err);
        }
        busy_end();
        return;
    }
    op_download();
}
static void op_up(void)
{
    if (lastpane == ltbl || !C.up) { local_cd(".."); return; }
    if (!busy_begin()) return;
    char keep[FX_NAMEMAX + 1];
    snprintf(keep, sizeof keep, "%s", fx_base(C.cwd));
    if (ensure() == 0) {
        if (fxc_cd(&C, "..") == 0) remote_read(keep);
        else say_err("%s", C.err);
    }
    busy_end();
}
static void op_refresh(void)
{
    char k[FX_NAMEMAX + 1] = "";
    if (chosen(ltbl)) snprintf(k, sizeof k, "%s", chosen(ltbl));
    local_read(k);
    if (!C.up && !C.host[0]) return;
    if (!busy_begin()) return;
    if (chosen(rtbl)) snprintf(k, sizeof k, "%s", chosen(rtbl)); else k[0] = 0;
    if (ensure() == 0) remote_read(k);
    busy_end();
}
/* a name asked in the name row -> 0 (in sname), -1 cancelled */
static int ask_name(const char *label, const char *init)
{
    busy = 1;
    cancel_req = 0;
    struct zt_w *was = win->focus;
    name_row(1, label, init);
    namefield->fn = q_ret;
    int a = wait_answer();
    namefield->fn = 0;
    name_row(0, "", "");
    win->focus = was && was != namefield ? was : lastpane;
    busy = 0;
    if (a < 0 || !sname[0]) return -1;
    if (fx_badname(sname)) { say_err("%s: a name without / (and not . or ..)", sname); return -1; }
    return 0;
}
static void op_mkdir(void)
{
    struct zt_w *t = lastpane ? lastpane : ltbl;
    if (ask_name(t == rtbl ? "New folder on the server:" : "New folder here:", "") < 0) return;
    char name[256];
    snprintf(name, sizeof name, "%s", sname);
    if (t == ltbl) {
        char p[ZPATH_MAX];
        if (local_join(p, name) < 0 || sys_mkdir(p) < 0) say_err("%s: %s", name, zwhy("cannot make the folder"));
        else { vsay("local mkdir %s", name); local_read(name); }
        return;
    }
    if (!busy_begin()) return;
    if (ensure() == 0) {
        if (fxc_mkdir(&C, name) < 0) say_err("%s", C.err);
        else { vsay("remote mkdir %s", name); remote_read(name); }
    }
    busy_end();
}
static void op_rename(void)
{
    struct zt_w *t = lastpane ? lastpane : ltbl;
    const char *n = chosen(t);
    if (!n) { say_err("Choose what to rename"); return; }
    char old[FX_NAMEMAX + 1];
    snprintf(old, sizeof old, "%s", n);
    if (ask_name("New name:", old) < 0 || !strcmp(sname, old)) return;
    char name[256];
    snprintf(name, sizeof name, "%s", sname);
    if (t == ltbl) {
        char a[ZPATH_MAX], b[ZPATH_MAX];
        if (local_join(a, old) < 0 || local_join(b, name) < 0 || sys_rename(a, b) < 0) say_err("%s: %s", old, zwhy("cannot rename"));
        else { vsay("local rename %s %s", old, name); local_read(name); }
        return;
    }
    if (!busy_begin()) return;
    if (ensure() == 0) {
        if (fxc_rename(&C, old, name) < 0) say_err("%s", C.err);
        else { vsay("remote rename %s %s", old, name); remote_read(name); }
    }
    busy_end();
}
static void op_delete(void)
{
    struct zt_w *t = lastpane ? lastpane : ltbl;
    const struct fxent *e = chosen_e(t);
    if (!e) { say_err("Choose what to delete"); return; }
    char name[FX_NAMEMAX + 1];
    snprintf(name, sizeof name, "%s", chosen(t));
    int dir = e->kind == FXK_DIR;
    static const char *const b[2] = { "Cancel", "Delete" };
    char m[200];
    snprintf(m, sizeof m, "Delete %s%s%s?", dir ? "the folder " : "", name, t == rtbl ? " on the server" : "");
    busy = 1;
    cancel_req = 0;
    zt_info(bar, ZTI_WARN, m, b, 2, q_btn);
    qbtns = 2;
    int a = wait_answer();
    busy = 0;
    zt_info(bar, ZTI_INFO, 0, 0, 0, 0);
    if (a != 1) return;
    if (t == ltbl) {
        char p[ZPATH_MAX];
        if (local_join(p, name) < 0 || (dir ? sys_rmdir(p) : sys_unlink(p)) < 0)
            say_err("%s: %s", name, zwhy(dir ? "cannot delete the folder (is it empty?)" : "cannot delete"));
        else { vsay("local delete %s", name); local_read(0); }
        return;
    }
    if (!busy_begin()) return;
    if (ensure() == 0) {
        if ((dir ? fxc_rmdir(&C, name) : fxc_rm(&C, name)) < 0) say_err("%s%s", C.err, dir ? " (is it empty?)" : "");
        else { vsay("remote delete %s", name); remote_read(0); }
    }
    busy_end();
}

/* ---- the buttons, the keys, dragging ---- */
static void act(int a);
static void b_connect(struct zt_w *w) { (void)w; act(A_CONNECT); }
static void b_up(struct zt_w *w) { (void)w; act(A_UPLOAD); }
static void b_down(struct zt_w *w) { (void)w; act(A_DOWNLOAD); }
static void b_mk(struct zt_w *w) { (void)w; act(A_MKDIR); }
static void b_ren(struct zt_w *w) { (void)w; act(A_RENAME); }
static void b_del(struct zt_w *w) { (void)w; act(A_DELETE); }
static void b_ref(struct zt_w *w) { (void)w; act(A_REFRESH); }
static void b_stop(struct zt_w *w) { (void)w; cancel_req = 1; }
static void b_lup(struct zt_w *w) { (void)w; lastpane = ltbl; act(A_UP); }
static void b_rup(struct zt_w *w) { (void)w; lastpane = rtbl; act(A_UP); }
static void opened(struct zt_w *w) { lastpane = w; op_open(w); }
static void pw_ret(struct zt_w *w) { (void)w; if (!C.up) act(A_CONNECT); }
static const char helptext[] =
    "Keys: Ctrl+K connect, Ctrl+U upload, Ctrl+D download, Ctrl+N new folder, F2 rename, Del delete, F5 refresh, "
    "Backspace up, Esc cancels (keys: ~/.config/zenith-transfer/keys)";
static void act(int a)
{
    if (busy) return;
    switch (a) {
    case A_CONNECT: op_connect(); break;
    case A_UPLOAD: if (!C.up) say_err("Connect first"); else op_upload(); break;
    case A_DOWNLOAD: if (!C.up) say_err("Connect first"); else op_download(); break;
    case A_MKDIR: op_mkdir(); break;
    case A_RENAME: op_rename(); break;
    case A_DELETE: op_delete(); break;
    case A_REFRESH: op_refresh(); break;
    case A_UP: op_up(); break;
    case A_QUIT: zt_quit(); break;
    case A_HELP: zt_info(bar, ZTI_INFO, helptext, 0, 0, 0); zt_info_timeout(bar, 1000); break;
    }
}
static void key(struct zt_win *z, int code)
{
    (void)z;
    const struct kbind *b = keys_find(&keys, code, 0);
    if (b && b->act) vsay("key %s%s", actname[b->act], busy ? " (busy)" : "");
    if (b && b->act) act(b->act);
}
static void menu(struct zt_win *z, int m, int item)
{
    (void)z;
    static const int a[2][7] = { { A_CONNECT, A_REFRESH, A_QUIT }, { A_UPLOAD, A_DOWNLOAD, A_MKDIR, A_RENAME, A_DELETE } };
    if (m >= 0 && m < 2 && item >= 0 && item < 7 && a[m][item]) act(a[m][item]);
}
static struct zt_w *drag_from;
static short drag_x, drag_y;
static int inside(struct zt_w *w, int x, int y) { return x >= w->x && y >= w->y && x < w->x + w->w && y < w->y + w->h; }
static int events(struct dpyev *e)      /* (zt_event_hook) */
{
    if (hold(e)) return 1;
    if (busy || !win || e->win != win->id) return 0;
    if (e->type == EV_BUTTON && (e->code & 0x7F) == 1) {
        if (!(e->code & 0x80)) {        /* a press: a drag may start in a table */
            drag_from = inside(ltbl, e->x, e->y) ? ltbl : inside(rtbl, e->x, e->y) ? rtbl : 0;
            drag_x = e->x;
            drag_y = e->y;
            if (drag_from) lastpane = drag_from;
        } else if (drag_from) {         /* let go over the other table: the row copied there */
            struct zt_w *to = drag_from == ltbl ? rtbl : ltbl, *from = drag_from;
            int far = (e->x - drag_x) * (e->x - drag_x) + (e->y - drag_y) * (e->y - drag_y) > 64;
            drag_from = 0;
            if (far && inside(to, e->x, e->y) && chosen(from)) {
                vsay("dragged %s to the %s side", chosen(from), to == rtbl ? "server's" : "local");
                act(from == ltbl ? A_UPLOAD : A_DOWNLOAD);
                return 1;
            }
        }
    }
    return 0;
}

/* ---- the settings (~/.config/zenith-transfer/settings): the last connection, the local folder, the window ---- */
static int win_w, win_h;
static char last[300];
static void settings_path(char *p, int n, const char *leaf)
{
    const char *h = getenv("HOME");
    snprintf(p, (u32)n, "%s/.config/zenith-transfer%s%s", h && *h ? h : "", leaf ? "/" : "", leaf ? leaf : "");
}
static void settings_read(void)
{
    char p[ZPATH_MAX];
    settings_path(p, sizeof p, "settings");
    char *t = zslurp(p, 4096, 0);
    for (char *l = t; l && *l;) {
        char *e = strchr(l, '\n');
        if (e) *e = 0;
        if (!strncmp(l, "last ", 5)) snprintf(last, sizeof last, "%s", l + 5);
        else if (!strncmp(l, "local ", 6) && l[6] == '/') snprintf(lcwd, sizeof lcwd, "%s", l + 6);
        else if (!strncmp(l, "window ", 7)) {
            win_w = atoi(l + 7);
            const char *s = strchr(l + 7, ' ');
            win_h = s ? atoi(s + 1) : 0;
        }
        l = e ? e + 1 : l + strlen(l);
    }
    free(t);
}
static void settings_write(void)
{
    char p[ZPATH_MAX], b[ZPATH_MAX + 600];
    settings_path(p, sizeof p, 0);
    sys_mkdir(p);
    settings_path(p, sizeof p, "settings");
    int n = snprintf(b, sizeof b, "# zenith-transfer's settings (docs/man/zenith-transfer.txt); never a password\n");
    if (C.host[0]) {
        char port[8] = "";
        if (C.port) snprintf(port, sizeof port, ":%d", C.port);
        n += snprintf(b + n, sizeof b - (u32)n, "last %s://%s%s%s%s%s\n", C.proto == FXP_SFTP ? "sftp" : C.proto == FXP_FTPS ? "ftps" : "ftp",
                      C.user, C.user[0] ? "@" : "", C.host, port, C.cwd[0] == '/' ? C.cwd : "");
    } else if (last[0]) n += snprintf(b + n, sizeof b - (u32)n, "last %s\n", last);
    n += snprintf(b + n, sizeof b - (u32)n, "local %s\nwindow %d %d\n", lcwd, win ? win->w : win_w, win ? win->h : win_h);
    int fd = sys_open(p, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd >= 0) { sys_write(fd, b, (u32)n); sys_close(fd); }
}
/* an address into the connect bar (and the folder to go to) */
static int fill_bar(const char *addr)
{
    struct fxc n;
    fxc_init(&n);
    n.proto = FXP_SFTP;
    if (fxc_parse(&n, addr, startdir, sizeof startdir) < 0) return -1;
    zt_set(seg, n.proto == FXP_SFTP ? 0 : n.proto == FXP_FTP ? 1 : 2);
    if (n.port) snprintf(sserver, sizeof sserver, "%s:%d", n.host, n.port);
    else snprintf(sserver, sizeof sserver, "%s", n.host);
    snprintf(suser, sizeof suser, "%s", n.user);
    fserver->len = fserver->cur = (unsigned short)strlen(sserver);
    fuser->len = fuser->cur = (unsigned short)strlen(suser);
    zt_draw(fserver);
    zt_draw(fuser);
    return 0;
}

static void closing(struct zt_win *z) { (void)z; zt_quit(); }

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int ax = -1, ay = -1, sw = 0, sh = 0;
    const char *addr = 0;
    for (int i = 1; i < argc; i++) {
        const char *o = argv[i];
        if (!strcmp(o, "-K")) { sys_write(1, defkeys, sizeof defkeys - 1); return 0; }
        else if (!strcmp(o, "-v")) verbose = 1;
        else if (!strcmp(o, "-at") && i + 2 < argc) { ax = atoi(argv[i + 1]); ay = atoi(argv[i + 2]); i += 2; }
        else if (!strcmp(o, "-size") && i + 2 < argc) { sw = atoi(argv[i + 1]); sh = atoi(argv[i + 2]); i += 2; }
        else if (!strcmp(o, "--")) { if (i + 2 < argc) zusage(USAGE); if (i + 1 < argc) addr = argv[i + 1]; break; }
        else if (o[0] == '-') zbadopt(o, USAGE);
        else if (addr) zusage(USAGE);
        else addr = o;
    }
    signal(SIGPIPE, SIG_IGN);
    if (keys_load(&keys, defkeys, sizeof defkeys - 1, ME) && verbose) vsay("wrote ~/.config/zenith-transfer/keys");
    if (keys.bad[0]) dprintf(2, "%s: keys: %s\n", ME, keys.bad);
    const char *home = getenv("HOME");
    if (home && *home == '/') snprintf(lcwd, sizeof lcwd, "%s", home);
    settings_read();
    if (zt_open(ME) < 0) { dprintf(2, "%s: %s\n", ME, zwhy("no desktop")); return 1; }
    fxc_init(&C);
    C.say = link_say;
    C.wait = gwait;
    C.ask = ask;
    C.prog = progress;
    zt_event_hook = events;

    struct zt_w *root = zt_vbox(), *cb = zt_add(root, zt_hbox());
    cb->flags |= ZWF_FILL;
    static const char *const protos[3] = { "SFTP", "FTP", "FTPS" };
    seg = zt_add(cb, zt_segment(protos, 3, 0, 0));
    zt_add(cb, zt_label("Server"));
    fserver = zt_add(cb, zt_field(sserver, sizeof sserver, pw_ret));
    fserver->flags |= ZWF_GROW;
    zt_add(cb, zt_label("User"));
    fuser = zt_add(cb, zt_field(suser, sizeof suser, pw_ret));
    /* (two rows: a kit field is at least 40 units wide, and the bar fits an 800-pixel window so) */
    struct zt_w *cb2 = zt_add(root, zt_hbox());
    cb2->flags |= ZWF_FILL;
    zt_add(cb2, zt_label("Password"));
    fpw = zt_add(cb2, zt_field(spw, sizeof spw, pw_ret));
    zt_secret(fpw, 1);
    frem = zt_add(cb2, zt_check("Remember the password", 1, 0));
    zt_add(cb2, zt_space());
    bconnect = zt_add(cb2, zt_button("Connect", b_connect));
    bconnect->flags |= ZWF_DEFAULT;
    bar = zt_add(root, zt_infobar());
    bar->flags |= ZWF_FILL;
    namerow = zt_add(root, zt_hbox());
    namerow->flags |= ZWF_FILL | ZWF_HIDE;
    namelabel = zt_add(namerow, zt_label(""));
    namefield = zt_add(namerow, zt_field(sname, sizeof sname, 0));
    namefield->flags |= ZWF_GROW;
    namefield->sw = (short)zt_px(40);
    zt_add(namerow, zt_button("OK", q_ret))->flags |= ZWF_DEFAULT;
    struct zt_w *tb = zt_add(root, zt_hbox());
    tb->flags |= ZWF_FILL;
    bup = zt_add(tb, zt_button("Upload", b_up));
    bdown = zt_add(tb, zt_button("Download", b_down));
    bmk = zt_add(tb, zt_button("New folder", b_mk));
    bren = zt_add(tb, zt_button("Rename", b_ren));
    bdel = zt_add(tb, zt_button("Delete", b_del));
    zt_add(tb, zt_space());
    brefresh = zt_add(tb, zt_button("Refresh", b_ref));
    struct zt_w *body = zt_add(root, zt_hbox());
    body->flags |= ZWF_GROW | ZWF_FILL;
    struct zt_w *lv = zt_add(body, zt_vbox()), *rv = zt_add(body, zt_vbox());
    lv->flags |= ZWF_GROW | ZWF_FILL;
    rv->flags |= ZWF_GROW | ZWF_FILL;
    struct zt_w *lh = zt_add(lv, zt_hbox()), *rh = zt_add(rv, zt_hbox());
    lh->flags |= ZWF_FILL;
    rh->flags |= ZWF_FILL;
    zt_add(lh, zt_button("Up", b_lup));
    lpath = zt_add(lh, zt_label(""));
    lpath->sw = (short)zt_px(20);
    zt_add(rh, zt_button("Up", b_rup));
    rpath = zt_add(rh, zt_label(""));
    rpath->sw = (short)zt_px(20);
    ltbl = zt_add(lv, zt_table(cols, 3, 0, cell, opened));
    rtbl = zt_add(rv, zt_table(cols, 3, 0, cell, opened));
    ltbl->flags |= ZWF_GROW | ZWF_FILL;
    rtbl->flags |= ZWF_GROW | ZWF_FILL;
    ltbl->icon = rtbl->icon = icon;
    ltbl->sort = rtbl->sort = sorted;
    ltbl->sw = rtbl->sw = (short)zt_px(40);
    ltbl->sh = rtbl->sh = (short)zt_px(30);
    struct zt_w *pr = zt_add(root, zt_hbox());
    pr->flags |= ZWF_FILL;
    prog = zt_add(pr, zt_progress(0, 1000));
    prog->flags |= ZWF_GROW;
    plabel = zt_add(pr, zt_label(""));
    plabel->sw = (short)zt_px(60);
    bstop = zt_add(pr, zt_button("Stop", b_stop));
    bstop->flags |= ZWF_HIDE;
    status = zt_add(root, zt_label(""));
    status->flags |= ZWF_FILL | ZWF_DIM | ZWF_SMALL;
    if (!sw) { sw = win_w; sh = win_h; }
    if (sw < 300 || sh < 200) {
        sw = dpy_w >= 1024 ? 960 : dpy_w > 80 ? dpy_w - 40 : 600;
        sh = dpy_h >= 700 ? 600 : dpy_h > 100 ? dpy_h - 60 : 400;
    }
    win = zt_window_at("Transfer", root, ax, ay, sw, sh);
    if (!win) { dprintf(2, "%s: %s\n", ME, zwhy("no window")); zt_end(); return 1; }
    win->key = key;
    win->menu = menu;
    win->close = closing;
    zt_menu(win, "Transfer\tConnect or disconnect\tRefresh\tQuit\nFile\tUpload\tDownload\tNew folder\tRename\tDelete");
    lastpane = ltbl;
    if (local_read(0) < 0) { snprintf(lcwd, sizeof lcwd, "/"); local_read(0); }
    set_paths();
    set_buttons();
    set_status();
    zt_step(0);
    if (keys.bad[0]) say_err("keys: %s", keys.bad);
    if (addr) {
        win->focus = ltbl;
        if (fill_bar(addr) < 0) say_err("Not an address: %s", addr);
        else op_connect();
    } else if (last[0] && fill_bar(last) == 0) {
        win->focus = fpw;
        say("Your last server is filled in: Connect (Ctrl+K) to go on");
    } else
        win->focus = fserver;
    vsay("window shown (%d x %d, its parts %d wide); tables at %d %d %d %d and %d %d %d %d", win->w, win->h, win->root->mw, ltbl->x, ltbl->y, ltbl->w,
         ltbl->h, rtbl->x, rtbl->y, rtbl->w, rtbl->h);
    for (int lastw = win->w; zt_step(-1) > 0;)      /* (a transfer runs in its own loop: here, asleep until an event) */
        if (win->w != lastw && !busy) {   /* resized: the paths fitted again, the halves kept equal */
            lastw = win->w;
            set_paths();
            zt_relayout(win);
        }
    settings_write();
    fxc_close(&C, 0);
    fx_free(&LL);
    fx_free(&RL);
    wipe(spw, sizeof spw);
    zt_end();
    vsay("closed");
    return 0;
}
