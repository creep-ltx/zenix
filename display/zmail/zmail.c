/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-mail: Zenith Mail (DESIGN D77, docs/d77-zenith-mail.md; docs/man/zenith-mail.txt). One window: the folders, the
 * messages (a kit table: unread in bold, an attachment's mark, sortable) and the message read (a canvas: headers,
 * attachments as buttons that save them, the text wrapped to the pane); below 800 pixels one of them at a time with
 * Back. The protocols, MIME and the messages written are net/mail's core (shared with mail); the connection is
 * user/mailconn.c (shared with mail), waiting through gwait here so that the window keeps drawing while the server or
 * the TLS helper answers (clicks and keys held back, Esc cancels). The account (~/.config/mail/config) is mail's; the
 * password comes from the settings, a command, the keyring (service mail) or the window's question with "Remember the
 * password". New mail is looked for only while the window is open (the setting "check MINUTES"). */
#include "zmail.h"
#include "../zenith/zclock.h"

static const char USAGE[] = "usage: zenith-mail [-v] [-at X Y] [-size W H] [-c CONFIG]\n"
                            "       zenith-mail -K\n";
struct mail_cfg zm_cf;
char zm_cfgpath[ZPATH_MAX];
int zm_verbose, zm_busy, zm_quiet;
void (*zm_later)(void);
#define cf zm_cf

/* ---- the keys (~/.config/zenith-mail/keys) ---- */
static const char *const actname[A_N] = { "none", "check", "write", "reply", "reply_all", "forward", "delete", "unread",
                                          "back", "next", "prev", "quit", "help", "send", "attach", "save" };
static const char defkeys[] =
    "# zenith-mail's keys (docs/man/zenith-mail.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n[main]\n"
    "<F5> check\n<C-t> check\n<C-n> write\n<C-r> reply\n<C-e> reply_all\n<C-l> forward\n<Del> delete\n<C-u> unread\n"
    "<Esc> back\n<C-Down> next\n<C-Up> prev\n<C-d> save\n<C-q> quit\n<C-w> quit\n<F1> help\n<Help> help\n"
    "# in the compose window\n<C-s> send\n<C-o> attach\n";
static struct kbind binds[48];
struct keyset zm_keys = { actname, A_N, binds, 0, 48, "" };

/* ---- saying things ---- */
void zm_vsay(const char *fmt, ...)
{
    if (!zm_verbose) return;
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    dprintf(1, "%s: %s\n", ME, b);
}
static struct zt_w *bar, *curbar;       /* the main window's inline bar; the one progress goes to */
static void bar_say(int kind, int secs, const char *fmt, va_list ap)
{
    char b[240];
    vsnprintf(b, sizeof b, fmt, ap);
    struct zt_w *w = curbar ? curbar : bar;
    if (w) {
        zt_info(w, kind, b, 0, 0, 0);
        if (secs) zt_info_timeout(w, secs * 100);
    }
    zm_vsay("bar %s", b);
}
void zm_say(const char *fmt, ...) { va_list ap; va_start(ap, fmt); bar_say(ZTI_INFO, 0, fmt, ap); va_end(ap); }
static void say_ok(const char *fmt, ...) { va_list ap; va_start(ap, fmt); bar_say(ZTI_OK, 4, fmt, ap); va_end(ap); }
static void say_err(const char *fmt, ...) { va_list ap; va_start(ap, fmt); bar_say(ZTI_ERROR, 0, fmt, ap); va_end(ap); }
struct zt_w *zm_curbar(struct zt_w *b) { curbar = b; return b; }
static void link_say(const char *m) { zm_say("%s%s", m, zm_busy ? " (Esc cancels)" : ""); }

/* ---- waiting for the network with the window alive ---- */
static int cancel_req, quit_req;
static struct zt_win *win;
/* (zt_event_hook) while busy: input held back, Esc cancels. While new mail is looked for by itself (zm_quiet) nothing is
 * held back: what is typed in a message arrives, what needs the connection waits (zm_later), and then Esc cancels */
static int hold(struct dpyev *e)
{
    if (!zm_busy) return 0;
    if (zm_quiet && !(win && e->win == win->id && (e->type == EV_CLOSE || (e->type == EV_KEY && zm_later)))) return 0;
    if (e->type == EV_KEY) {
        if (!(e->code & 0x80) && keys_code(e) == 27) cancel_req = 1, zm_later = 0;
        return 1;
    }
    if (e->type == EV_CLOSE) { cancel_req = quit_req = 1; return 1; }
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

/* ---- the session ---- */
static struct mlink IN = MLINK_INIT, OUT = MLINK_INIT;
static struct mconn IC;
static struct msess S;
static int logged_in, frozen;           /* frozen: S's index or folders being remade (rows drawn empty meanwhile) */
static char pw[256];                    /* the account's password (wiped at the end) */
static int pw_src, remember = 1;        /* 1 settings, 2 command, 3 keyring, 4 typed */
static void (*pending)(void);           /* what waits for the password */
static const char *khost(void) { return cf.imap ? cf.imap : cf.pop; }
static const char *kuser(void) { return cf.user ? cf.user : ""; }
static void wipe(char *p, u32 n) { volatile char *v = p; while (n--) *v++ = 0; }
static void ask_password(const char *why);

static int get_password(void)
{
    if (pw[0]) return 0;
    if (cf.pass) { snprintf(pw, sizeof pw, "%s", cf.pass); pw_src = 1; return 0; }
    if (cf.passcmd) {
        if (ml_passcmd(cf.passcmd, pw, sizeof pw) == 0) { pw_src = 2; return 0; }
        wipe(pw, sizeof pw);
        say_err("The password command failed: %s", cf.passcmd);
        return -1;
    }
    int r = zkr_get("mail", kuser(), khost(), pw, sizeof pw);
    if (r > 0) { pw_src = 3; zm_vsay("password from the keyring"); return 0; }
    wipe(pw, sizeof pw);
    zm_vsay("password: not in the keyring (%s)", r == -ENOENT || r == 0 ? "none saved" : zkr_why(r));
    return -2;
}

static void progress(void *u, int done, int total)
{
    (void)u;
    if (total > 20 && (done % 20 == 0 || done == total)) zm_say("Reading the index: %d of %d (Esc cancels)", done, total);
}

/* connected and logged in -> 0; -1 failed (said); -2 waiting for the password (asked) */
static int session(void)
{
    char err[200];
    const char *host = khost();
    if (!host) { say_err("No server to read from: the account has no IMAP server"); return -1; }
    ml_close(&IN);
    logged_in = 0;
    int g = get_password();
    if (g == -2 && !cf.user) g = 0;     /* (no user name: a PREAUTH server, or one that needs none) */
    if (g < 0) {
        if (g == -2) ask_password(0);
        return g == -2 ? -2 : -1;
    }
    if (ml_open(&IN, &IC, host, cf.port, cf.tls, err, sizeof err) < 0) {
        if (cancel_req) say_err("Cancelled");
        else say_err("%s", err);
        return -1;
    }
    S.c = &IC;
    S.pop = cf.pop != 0;
    S.progress = progress;
    zm_say("Logging in to %s (Esc cancels)", host);
    int e = ms_login(&S, cf.tls, kuser(), pw, cf.plain_auth);
    if (e < 0) {
        ml_close(&IN);
        if (e == ME_NO && pw_src >= 3) {        /* a saved or typed one refused: asked (never saved) */
            int was = pw_src;
            wipe(pw, sizeof pw);
            pw_src = 0;
            zm_vsay("the server refused the %s password", was == 3 ? "saved" : "typed");
            ask_password(was == 3 ? "The saved password was refused." : "The server refused the password.");
            return -2;
        }
        say_err("%s: %s", host, cancel_req ? "cancelled" : S.err);
        return -1;
    }
    logged_in = 1;
    zm_vsay("logged in to %s as %s", host, kuser());
    if (pw_src == 4 && remember && cf.user) {
        int r = zkr_put("mail", kuser(), host, pw);
        zm_vsay("keyring: the password %s", r < 0 ? zkr_why(r) : "saved");
        if (r < 0) say_err("The password could not be kept in the keyring: %s", zkr_why(r));
    }
    if (pw_src == 4) pw_src = 5;        /* (typed and accepted: not saved twice) */
    return 0;
}

/* ---- the window's parts ---- */
static struct zt_w *tb_back, *tb_folders, *tb_write, *tb_reply, *tb_all, *tb_fwd, *tb_del, *tb_unread, *tb_check;
static struct zt_w *fl, *tbl, *rd, *right, *status, *pwrow, *pwfield, *pwcheck, *pwlabel;
static char pwbuf[256], pwtext[160], stext[200];
static int narrow = -1, view;           /* view (narrow): 0 the list, 1 the message, 2 the folders */
enum { V_LIST, V_READ, V_FOLDERS };
static int curbox = -1;                 /* S.box's folder shown */
static char curname[256];               /* its server name */
static u32 last_check;
static int check_min = 5;

/* the view's order of the index (a header click sorts) */
static int *ord, nord;
static void order(int col, int desc);
static int sortcol = 3, sortdesc = 1;

/* ---- the message read ---- */
u32 zm_rawcut;                      /* its bytes when only its first part was read, else 0 */
char *zm_raw;
static struct mmsg pm;
static u32 puid;                        /* its UID (0: none) */
static int pmok;
struct rrow { u32 off; unsigned short len; unsigned char kind, font; int y; };
enum { RK_SUBJ, RK_HDR1, RK_HDR, RK_ATT, RK_SEP, RK_TEXT, RK_QUOTE };
static struct sb rtext;
static struct rrow *rows;
static int nrows, rcap, rtop, rbuilt = -1, rtotal;
static short chipx[MAIL_PARTMAX], chipw[MAIL_PARTMAX];
static void reader_close(void)
{
    free(zm_raw);
    zm_raw = 0;
    if (pmok) mime_free(&pm);
    pmok = 0;
    puid = 0;
    rbuilt = -1;
    nrows = 0;
    rtop = 0;
}

static void set_status(void);
static void set_buttons(void);
static void apply_view(void);

/* ---- the index ---- */
static int unread(void)
{
    int n = 0;
    for (int i = 0; i < S.nm; i++) if (!(S.m[i].flags & MF_SEEN)) n++;
    return n;
}
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int cmpi(const char *a, const char *b)
{
    for (; *a && lower((unsigned char)*a) == lower((unsigned char)*b); a++, b++) {}
    return lower((unsigned char)*a) - lower((unsigned char)*b);
}
static int before(int a, int b)         /* index a sorts before b in the view */
{
    int c = 0;
    const struct mitem *x = &S.m[a], *y = &S.m[b];
    if (sortcol == 1) c = cmpi(x->from ? x->from : "", y->from ? y->from : "");
    else if (sortcol == 2) c = cmpi(x->subj ? x->subj : "", y->subj ? y->subj : "");
    if (!c) c = x->date < y->date ? -1 : x->date > y->date ? 1 : b - a;   /* (S.m is newest first) */
    return sortdesc ? c > 0 : c < 0;
}
static void order(int col, int desc)
{
    sortcol = col;
    sortdesc = desc;
    if (nord != S.nm) {
        free(ord);
        ord = S.nm ? malloc((u32)S.nm * sizeof *ord) : 0;
        nord = ord ? S.nm : 0;
    }
    for (int i = 0; i < nord; i++) ord[i] = i;
    for (int gap = nord / 2; gap > 0; gap /= 2)          /* (Shell's sort: no recursion on a 16 KB stack) */
        for (int i = gap; i < nord; i++)
            for (int j = i; j >= gap && before(ord[j], ord[j - gap]); j -= gap) {
                int t = ord[j]; ord[j] = ord[j - gap]; ord[j - gap] = t;
            }
}
static int row_of_uid(u32 uid)
{
    for (int r = 0; r < nord; r++) if (S.m[ord[r]].uid == uid) return r;
    return -1;
}
static int msg_at(int row) { return !frozen && row >= 0 && row < nord ? ord[row] : -1; }

static struct zc_cfg clock;
static long today;
static const char *cell(struct zt_w *w, int row, int col)
{
    (void)w;
    int i = msg_at(row);
    if (i < 0) return 0;
    const struct mitem *m = &S.m[i];
    if (col == 1) return m->from;
    if (col == 2) return m->subj && *m->subj ? m->subj : "(no subject)";
    if (col != 3 || !m->date) return 0;
    static char d[24];
    zc_t t = zc_tolocal(&clock.tz, (zc_t)m->date);
    long day = zc_day(t);
    if (day == today) zc_time(&clock, (long)(t - (zc_t)day * 86400), 0, d, sizeof d);
    else {
        int y, mo, dd, ty, tm, td;
        zc_civil(day, &y, &mo, &dd);
        zc_civil(today, &ty, &tm, &td);
        if (y == ty) snprintf(d, sizeof d, "%d %.3s", dd, zc_mname[mo - 1]);
        else snprintf(d, sizeof d, "%d-%02d-%02d", y, mo, dd);
    }
    return d;
}
static const char *mark(struct zt_w *w, int row) { (void)w; int i = msg_at(row); return i >= 0 && S.m[i].flags & MF_ATTACH ? "file" : 0; }
static int cfont(struct zt_w *w, int row, int col) { (void)w; (void)col; int i = msg_at(row); return i >= 0 && !(S.m[i].flags & MF_SEEN) ? ZF_BOLD : ZF_UI; }
static unsigned ccolour(struct zt_w *w, int row, int col)
{
    (void)w;
    int i = msg_at(row);
    if (i >= 0 && S.m[i].flags & MF_DELETED) return zt_th.col[ZC_DIM];
    (void)col;
    return 0;
}
static void sorted(struct zt_w *w, int col, int desc)
{
    if (frozen) return;                 /* (the index is being read again: a click then does nothing) */
    int i = msg_at(w->value);
    u32 uid = i >= 0 ? S.m[i].uid : 0;
    order(col, desc);
    w->sortcol = (unsigned char)col;
    w->desc = (unsigned char)desc;
    w->value = uid ? row_of_uid(uid) : -1;
}
static void index_shown(u32 keep)       /* the table follows S's index (the row of UID keep chosen again) */
{
    frozen = 0;
    order(sortcol, sortdesc);
    tbl->count = nord;
    int r = keep ? row_of_uid(keep) : -1;
    tbl->value = r;
    if (tbl->top > nord) tbl->top = 0;
    zt_setcount(tbl, nord);
    zt_set(tbl, r);
    zt_draw(tbl);
    set_status();
    set_buttons();
}

static const char *box_item(struct zt_w *w, int i) { (void)w; return !frozen && i >= 0 && i < S.nbox ? S.box[i].shown : 0; }
static int is_trash(const char *n)
{
    const char *b = strrchr(n, '/');
    if (b) n = b + 1;
    return !cmpi(n, "Trash") || !cmpi(n, "Deleted Items") || !cmpi(n, "Deleted Messages") || !cmpi(n, "Papierkorb");
}
static const char *box_icon(struct zt_w *w, int i)
{
    (void)w;
    if (frozen || i < 0 || i >= S.nbox) return 0;
    return !cmpi(S.box[i].name, "INBOX") ? "mail" : is_trash(S.box[i].shown) ? "trash" : "folder";
}

/* ---- the operations (each runs with the window alive; input held back) ---- */
static int busy_begin(void) { if (zm_busy) return 0; zm_busy = 1; cancel_req = 0; set_buttons(); return 1; }
static void busy_end(void)
{
    zm_busy = 0;
    if (cancel_req) { ml_close(&IN); logged_in = 0; }
    cancel_req = 0;
    set_buttons();
    if (quit_req) zt_quit();
}
/* a lost connection made again, the folder selected again: 0 as it was, 1 made again, < 0 not (said; -2 asked) */
static int ensure(void)
{
    if (logged_in && !IC.dead) return 0;
    logged_in = 0;
    int e = session();
    if (e < 0) return e;
    if (!curname[0]) return 1;
    frozen = 1;
    u32 keep = puid;
    e = ms_select(&S, curname, cf.limit);
    index_shown(keep);
    if (e < 0) { say_err("%s", S.err); return -1; }
    return 1;
}
static int failed(int e, const char *what)
{
    if (e >= 0) return 0;
    if (e == ME_NET || IC.dead || cancel_req) {
        logged_in = 0;
        ml_close(&IN);
        say_err("%s: %s", what, cancel_req ? "cancelled" : "the connection was lost (it is made again at the next action)");
    } else
        say_err("%s: %s", what, S.err);
    return 1;
}

static void select_box(int i)
{
    if (i < 0 || i >= S.nbox) return;
    char name[256];
    snprintf(name, sizeof name, "%s", S.box[i].name);
    reader_close();
    zt_draw(rd);
    frozen = 1;
    zm_say("Opening %s (Esc cancels)", S.box[i].shown);
    int e = ms_select(&S, name, cf.limit);
    snprintf(curname, sizeof curname, "%s", name);
    curbox = i;
    index_shown(0);
    if (e < 0) { failed(e, "Opening the folder"); return; }
    last_check = sys_ticks();
    zm_vsay("folder %s: %d messages, %d unread", S.box[curbox].shown, S.nm, unread());
    zt_info(bar, ZTI_INFO, 0, 0, 0, 0);
}

static void op_open(void)               /* connect, the folders, the first folder */
{
    if (!busy_begin()) return;
    pending = op_open;
    int e = logged_in ? 0 : session();
    if (e == 0) {
        pending = 0;
        frozen = 1;
        e = ms_folders(&S);
        frozen = 0;
        zt_setcount(fl, S.nbox);
        if (e < 0) failed(e, "Reading the folders");
        else {
            zm_vsay("folders: %d", S.nbox);
            int want = ms_findbox(&S, curname[0] ? curname : cf.folder);
            if (want < 0) want = ms_findbox(&S, "INBOX");
            if (want < 0 && S.nbox) want = 0;
            zt_set(fl, want);
            if (want >= 0) select_box(want);
            else if (S.pop) {            /* POP3: one folder */
                frozen = 1;
                e = ms_select(&S, "INBOX", cf.limit);
                snprintf(curname, sizeof curname, "INBOX");
                index_shown(0);
                if (!failed(e, "Reading the messages")) zt_info(bar, ZTI_INFO, 0, 0, 0, 0);
            }
        }
    }
    busy_end();
}

static void op_check(int quiet)         /* the folder read again (new mail) */
{
    if (!busy_begin()) return;
    pending = 0;
    int was = unread(), n0 = S.nm;
    int e = ensure();
    if (e == 0 && curname[0]) {
        int i = msg_at(tbl->value);
        u32 keep = i >= 0 ? S.m[i].uid : 0;
        frozen = 1;
        if (!quiet) zm_say("Looking for new mail (Esc cancels)");
        e = ms_select(&S, curname, cf.limit);
        index_shown(keep);
        if (!failed(e, "Looking for new mail")) {
            int nu = unread(), nn = S.nm - n0;
            zm_vsay("checked %s: %d messages, %d unread", curname, S.nm, nu);
            if (nn > 0 || nu > was) say_ok("%d new message%s", nn > 0 ? nn : nu - was, (nn > 0 ? nn : nu - was) == 1 ? "" : "s");
            else if (!quiet) say_ok("No new mail");
        }
    } else if (e == 1)
        zt_info(bar, ZTI_INFO, 0, 0, 0, 0);
    last_check = sys_ticks();
    busy_end();
}

/* ---- the reading pane ---- */
static int line_h(int f) { return zt_font[f].height + zt_px(1); }
static int ty(int f, int y, int h)      /* text in font f centred on a box at y of height h (the kit's rule) */
{
    int cap = (zt_font[f].baseline * 3 + 2) / 4;
    return y + (h + cap) / 2 - zt_font[f].baseline;
}
static void radd(int kind, int font, u32 off, int len, int h)
{
    if (nrows >= rcap) {
        int nc = rcap ? rcap * 2 : 256;
        struct rrow *n = realloc(rows, (u32)nc * sizeof *n);
        if (!n) return;
        rows = n;
        rcap = nc;
    }
    rows[nrows].off = off;
    rows[nrows].len = (unsigned short)len;
    rows[nrows].kind = (unsigned char)kind;
    rows[nrows].font = (unsigned char)font;
    rows[nrows].y = rtotal;
    rtotal += h;
    nrows++;
}
static void radd_text(int kind, int font, const char *s, int n, int room)   /* a line wrapped */
{
    u32 base = rtext.n;
    sb_put(&rtext, s, (u32)n);
    if (rtext.nomem) return;
    int at = 0;
    do {
        int cut, k = zm_wrap(rtext.p + base + at, n - at, font, room, &cut);
        if (k <= 0) k = n - at;
        radd(kind, font, base + (u32)at, k > 65535 ? 65535 : k, line_h(font) + (kind == RK_SUBJ ? zt_px(1) : 0));
        at += k;
        if (kind == RK_HDR1) kind = RK_HDR;
    } while (at < n);
}
static const char *size_text(u32 n, char *b, int cap)
{
    if (n < 1024) snprintf(b, (u32)cap, "%u bytes", n);
    else if (n < 1024 * 1024) snprintf(b, (u32)cap, "%u KB", (n + 1023) / 1024);
    else snprintf(b, (u32)cap, "%u.%u MB", n >> 20, ((n & 0xFFFFF) * 10) >> 20);
    return b;
}
static void reader_build(int width)
{
    nrows = 0;
    rtotal = 0;
    sb_free(&rtext);
    sb_init(&rtext, MAIL_TEXTMAX + 65536);
    rbuilt = width;
    if (!pmok) return;
    int room = width - 2 * zt_lk.margin;     /* (D108: the reader's margins the kit's, 16 -> 6 at 14 lines) */
    if (room < zt_px(20)) room = zt_px(20);
    radd_text(RK_SUBJ, ZF_HEAD, pm.subject[0] ? pm.subject : "(no subject)", (int)strlen(pm.subject[0] ? pm.subject : "(no subject)"), room);
    char b[600];
    const char *lab[4] = { "From", "To", "Cc", "Date" };
    const char *val[4] = { pm.from, pm.to, pm.cc, pm.date };
    for (int i = 0; i < 4; i++) {
        if (!val[i] || !val[i][0]) continue;
        int n = snprintf(b, sizeof b, "%s: %s", lab[i], val[i]);
        if (i == 3 && puid) {           /* the date in the clock's time zone, as the panel shows it */
            u32 t = mime_date(pm.date);
            if (t) {
                zc_t lt = zc_tolocal(&clock.tz, (zc_t)t);
                long day = zc_day(lt);
                char ds[60], ts[20];
                zc_datestr(&clock, day, 1, ds, sizeof ds);
                zc_time(&clock, (long)(lt - (zc_t)day * 86400), 0, ts, sizeof ts);
                n = snprintf(b, sizeof b, "Date: %s %s", ds, ts);
            }
        }
        radd_text(RK_HDR1, ZF_UI, b, n < (int)sizeof b ? n : (int)sizeof b - 1, room);
    }
    /* the attachments: buttons in rows */
    int x = 0, first = 0;
    for (int i = 0; i < pm.natt; i++) {
        char sz[24];
        int n = snprintf(b, sizeof b, "%s (%s)", pm.att[i].name[0] ? pm.att[i].name : "attachment", size_text(pm.att[i].size, sz, sizeof sz));
        int w = zt_textw(ZF_UI, b, n) + zt_iconpx(16) + zt_px(8);
        if (w > room) w = room;
        if (x && x + w > room) {
            radd(RK_ATT, ZF_UI, (u32)first, i - first, zt_th.control + zt_px(2));
            first = i;
            x = 0;
        }
        chipx[i] = (short)x;
        chipw[i] = (short)w;
        x += w + zt_px(2);
    }
    if (pm.natt) radd(RK_ATT, ZF_UI, (u32)first, pm.natt - first, zt_th.control + zt_px(2));
    radd(RK_SEP, ZF_UI, 0, 0, zt_px(4));
    const char *t = pm.text ? pm.text : "";
    for (u32 i = 0; i <= pm.tlen;) {
        u32 e = i;
        while (e < pm.tlen && t[e] != '\n') e++;
        int q = t[i] == '>';
        radd_text(q ? RK_QUOTE : RK_TEXT, ZF_UI, t + i, (int)(e - i), room);
        i = e + 1;
    }
    if (pm.cut || pm.moreatt) {
        int n = snprintf(b, sizeof b, "%s", pm.cut ? "(the rest of this message is not shown: it is longer than Zenith Mail shows)"
                                                   : "(more attachments than are listed)");
        radd_text(RK_QUOTE, ZF_ITALIC, b, n, room);
    }
}
static int rows_shown(void) { return rd ? rd->h : 0; }
static void paint_reader(struct zt_w *w, int x, int y, int ww, int hh)
{
    int id = w->win->id;
    unsigned bg = zt_th.col[ZC_FIELD];
    zt_fill(id, x, y, ww, hh, bg);
    if (!pmok) {
        const char *m = !logged_in && !S.nm ? "" : nord ? "Choose a message to read it here." : curname[0] ? "No messages in this folder." : "";
        zt_text(id, ZF_UI, w->x + zt_px(4), w->y + zt_px(4), zt_th.col[ZC_DIM], -1, m, (int)strlen(m));
        return;
    }
    if (rbuilt != w->w) reader_build(w->w);
    int y0 = nrows && rtop < nrows ? rows[rtop].y : 0, px = w->x + zt_lk.margin;
    for (int r = rtop; r < nrows; r++) {
        struct rrow *R = &rows[r];
        int ry = w->y + zt_px(2) + R->y - y0, rh = r + 1 < nrows ? rows[r + 1].y - R->y : rtotal - R->y;
        if (ry >= y + hh) break;
        if (ry + rh <= y) continue;
        const char *s = rtext.p + R->off;
        unsigned fg = R->kind == RK_QUOTE ? zt_th.col[ZC_DIM] : zt_th.col[ZC_FIELD_TEXT];
        if (R->kind == RK_SEP) { zt_fill(id, w->x + zt_px(2), ry + rh / 2, w->w - zt_px(4), 1, zt_th.col[ZC_BORDER]); continue; }
        if (R->kind == RK_ATT) {
            for (int i = (int)R->off; i < (int)R->off + R->len && i < pm.natt; i++) {
                char b[200], sz[24];
                int n = snprintf(b, sizeof b, "%s (%s)", pm.att[i].name[0] ? pm.att[i].name : "attachment",
                                 size_text(pm.att[i].size, sz, sizeof sz));
                int bx = px + chipx[i], ip = zt_iconpx(16);
                zt_part(id, ZP_BUTTON, bx, ry + zt_px(1), chipw[i], zt_th.control);
                zt_icon_draw(id, zt_icon(mail_mimetype(pm.att[i].name)[0] == 'i' ? "picture" : "file", 16), 16, bx + zt_px(2),
                             ry + zt_px(1) + (zt_th.control - ip) / 2);
                dpy_clip(id, bx, ry, chipw[i] - zt_px(2), rh);
                zt_text(id, ZF_UI, bx + ip + zt_px(4), ty(ZF_UI, ry + zt_px(1), zt_th.control), zt_th.col[ZC_TEXT], -1, b, n);
                dpy_clip(id, x, y, ww, hh);
            }
            continue;
        }
        if (R->kind == RK_HDR1) {       /* "Name:" dim, then the value */
            int k = 0;
            while (k < R->len && s[k] != ':') k++;
            k = k < R->len ? k + 1 : 0;
            zt_text(id, ZF_BOLD, px, ry, zt_th.col[ZC_DIM], -1, s, k);
            zt_text(id, ZF_UI, px + zt_textw(ZF_BOLD, s, k), ry, fg, -1, s + k, R->len - k);
            continue;
        }
        zt_text(id, R->font, px + (R->kind == RK_HDR ? zt_px(4) : 0), ry, fg, -1, s, R->len);
    }
}
static void scroll_reader(int d)
{
    if (!pmok || !nrows) return;
    int t = rtop + d, vis = 0;
    for (int r = nrows - 1, h = 0; r >= 0 && h < rows_shown() - zt_px(4); r--, vis++) h += (r + 1 < nrows ? rows[r + 1].y : rtotal) - rows[r].y;
    if (t > nrows - vis) t = nrows - vis;
    if (t < 0) t = 0;
    if (t != rtop) { rtop = t; zt_draw(rd); }
}
static void att_saved(const char *path);
static int save_i = -1;
static void save_att(int i)             /* attachment i saved where the user says (~/Downloads offered) */
{
    char dir[ZPATH_MAX];
    const char *h = getenv("HOME");
    snprintf(dir, sizeof dir, "%s/Downloads", h && *h ? h : "");
    struct ustat st;
    if (sys_stat(dir, &st) < 0) sys_mkdir(dir);
    save_i = i;
    zt_choose("Save the attachment", dir, pm.att[i].name[0] ? pm.att[i].name : "attachment", 1, att_saved);
}
static int reader_input(struct zt_w *w, const struct dpyev *e)
{
    if (e->type == EV_KEY) {
        if (e->code & 0x80) return 0;
        int k = keys_code(e), page = rows_shown() / line_h(ZF_UI) - 1, d = keys_wheel(e);
        if (d) { scroll_reader(d); return 1; }
        if (k == ZK_UP) scroll_reader(-1);
        else if (k == ZK_DOWN) scroll_reader(1);
        else if (k == ZK_SUP || k == 8) scroll_reader(-page);
        else if (k == ZK_SDOWN || k == ' ') scroll_reader(page);
        else return 0;
        return 1;
    }
    if (e->type != EV_BUTTON || (e->code & 0x80) || !pmok) return 0;
    int y0 = nrows && rtop < nrows ? rows[rtop].y : 0;
    for (int r = rtop; r < nrows; r++) {
        struct rrow *R = &rows[r];
        int ry = w->y + zt_px(2) + R->y - y0;
        if (R->kind != RK_ATT || e->y < ry || e->y >= ry + zt_th.control + zt_px(1)) continue;
        for (int i = (int)R->off; i < (int)R->off + R->len; i++) {
            int bx = w->x + zt_lk.margin + chipx[i];
            if (e->x >= bx && e->x < bx + chipw[i]) { save_att(i); return 1; }   /* an attachment */
        }
    }
    return 1;
}
static void att_saved(const char *path)
{
    int i = save_i;
    save_i = -1;
    if (!path || i < 0 || i >= pm.natt || !pmok) return;
    u32 n;
    char *d = mime_decode_part(&pm.att[i], &n);
    if (!d) { say_err("Out of memory for the attachment"); return; }
    int fd = sys_open(path, O_WRONLY | O_CREAT | O_TRUNC);
    int w = fd < 0 ? fd : (n ? sys_write(fd, d, n) : 0);
    if (fd >= 0) { sys_chmod(path, 0644); sys_close(fd); }
    free(d);
    if (w != (int)n) { say_err("%s: %s", path, zstrerror(w < 0 ? w : -EIO) ? zstrerror(w < 0 ? w : -EIO) : "cannot write"); return; }
    if (zm_rawcut && mime_att_cut(&pm, i, zm_raw, zm_rawcut))
        say_err("%s is not whole: only the first %u KB of the message were read", path, MAIL_MSGMAX / 1024);
    else say_ok("Saved %s", path);
    zm_vsay("saved an attachment: %s (%u bytes)", path, n);
}

static void op_read(int row)            /* the message of that row fetched, shown, marked read */
{
    int i = msg_at(row);
    if (i < 0 || !busy_begin()) return;
    u32 uid = S.m[i].uid;
    pending = 0;
    int e = ensure();
    if (e >= 0 && (i = msg_at(row_of_uid(uid))) >= 0) {
        reader_close();
        zt_draw(rd);
        if (S.m[i].size > 32768) zm_say("Reading the message (%u KB; Esc cancels)", (S.m[i].size + 1023) / 1024);
        u32 n;
        int cut;
        char *raw = 0;
        e = ms_fetch(&S, i, &raw, &n, &cut);
        if (!failed(e, "Reading the message")) {
            if (mime_parse(&pm, raw, n) < 0) { free(raw); say_err("Out of memory for this message"); }
            else {
                zm_raw = raw;
                zm_rawcut = cut ? n : 0;
                pmok = 1;
                puid = uid;
                if (!(S.m[i].flags & MF_SEEN) && !S.pop) failed(ms_flag(&S, i, MF_SEEN, 1), "Marking it read");
                else S.m[i].flags |= MF_SEEN;
                zt_info(bar, ZTI_INFO, 0, 0, 0, 0);
                if (cut) zm_say("Only the first %u KB of this message were read", MAIL_MSGMAX / 1024);
                zm_vsay("read %u: %s, %d attachment%s, %u bytes of text", uid, pm.subject, pm.natt, pm.natt == 1 ? "" : "s", pm.tlen);
                int r = row_of_uid(uid);
                if (r >= 0) zt_draw_part(tbl, tbl->x, tbl->y, tbl->w, tbl->h);
            }
        }
    }
    zt_draw(rd);
    set_status();
    busy_end();
}

static void op_flag(int unread_)        /* the chosen message read or unread */
{
    int i = msg_at(tbl->value);
    if (i < 0 || S.pop || !busy_begin()) return;
    u32 uid = S.m[i].uid;
    if (ensure() >= 0 && (i = msg_at(row_of_uid(uid))) >= 0) {
        int on = unread_ ? (S.m[i].flags & MF_SEEN) == 0 : 1;
        if (!failed(ms_flag(&S, i, MF_SEEN, on), "Marking it")) zm_vsay("%u marked %s", uid, on ? "read" : "unread");
        zt_draw(tbl);
        set_status();
    }
    busy_end();
}

static void op_delete(void)
{
    int i = msg_at(tbl->value);
    if (i < 0 || !busy_begin()) return;
    u32 uid = S.m[i].uid;
    int row = tbl->value;
    if (ensure() >= 0 && (i = msg_at(row_of_uid(uid))) >= 0) {
        int trash = -1;
        for (int b = 0; b < S.nbox && !S.pop; b++)
            if (is_trash(S.box[b].shown) && b != curbox) trash = b;
        int e = 0;
        if (trash >= 0) e = ms_copy(&S, i, S.box[trash].name);
        if (!failed(e, "Moving it to the trash") && !failed(ms_flag(&S, i, MF_DELETED, 1), "Deleting it")) {
            if (puid == uid) { reader_close(); zt_draw(rd); }
            if (trash >= 0) {           /* gone from here at once (moved), the next one chosen */
                if (!failed(ms_expunge(&S), "Removing it")) {
                    frozen = 1;
                    int e2 = ms_select(&S, curname, cf.limit);
                    index_shown(0);
                    failed(e2, "Reading the folder");
                    zt_set(tbl, row < nord ? row : nord - 1);
                }
                say_ok("Moved to %s", S.box[trash].shown);
            } else {
                say_ok("Deleted: removed from the server when the window closes");
                zt_draw(tbl);
            }
            zm_vsay("deleted %u%s", uid, trash >= 0 ? " (moved to the trash)" : "");
        }
    }
    set_status();
    busy_end();
}

/* ---- sending (the compose window calls this) ---- */
int zm_send(const char *msg, u32 n, char *const *rcpt, int nr, const char *from, u32 uid, int kind, char *err, int errn)
{
    if (!cf.smtp) { snprintf(err, (u32)errn, "No server to send through: the account has no SMTP server"); return -1; }
    if (!busy_begin()) { snprintf(err, (u32)errn, "Busy: try again in a moment"); return -1; }
    static char spw[256];
    static struct mconn oc;             /* (its 2 KB buffer not on the stack) */
    const char *user = cf.smtp_user ? cf.smtp_user : cf.user, *p = 0;
    int r = -1;
    if (cf.smtp_user) {                 /* sending has its own account */
        if (cf.smtp_pass) p = cf.smtp_pass;
        else if (cf.smtp_passcmd && ml_passcmd(cf.smtp_passcmd, spw, sizeof spw) == 0) p = spw;
        else if (zkr_get("mail", cf.smtp_user, cf.smtp, spw, sizeof spw) > 0) p = spw;
    } else if (user && get_password() == 0)
        p = pw;
    if (user && !p) {
        snprintf(err, (u32)errn, cf.smtp_user ? "No password for sending: smtp_password in the settings, or the keyring"
                                              : "No password yet: log in first (the main window asks for it)");
        goto out;
    }
    if (ml_open(&OUT, &oc, cf.smtp, cf.smtp_port, cf.smtp_tls, err, errn) < 0) {
        if (cancel_req) snprintf(err, (u32)errn, "Cancelled");
        goto out;
    }
    zm_say("Sending to %d recipient%s (Esc cancels)", nr, nr == 1 ? "" : "s");
    int e = smtp_send(&oc, cf.smtp_tls, user, p ? p : "", cf.plain_auth, from, rcpt, nr, msg, n, err, errn);
    ml_close(&OUT);
    if (e < 0) {
        if (cancel_req) snprintf(err, (u32)errn, "Cancelled");
        goto out;
    }
    r = 0;
    zm_vsay("sent to %d recipient%s (%u bytes)", nr, nr == 1 ? "" : "s", n);
    /* a copy in the sent folder, the answered one marked (IMAP) */
    char note[120] = "";
    const char *sent = cf.sent;
    for (int b = 0; !sent && b < S.nbox; b++) {        /* none set: the server's folder by its usual names */
        const char *nm = S.box[b].shown, *sl = strrchr(nm, '/');
        if (sl) nm = sl + 1;
        if (!cmpi(nm, "Sent") || !cmpi(nm, "Sent Items") || !cmpi(nm, "Sent Messages") || !cmpi(nm, "Sent Mail")) sent = S.box[b].name;
    }
    if (!S.pop && khost() && (sent || (uid && kind != ZC_FWD)) && ensure() == 0) {
        if (sent && !failed(ms_append(&S, sent, msg, n), "Keeping a copy")) {
            snprintf(note, sizeof note, ", a copy kept in %s", sent);
            zm_vsay("a copy appended to %s", sent);
        }
        for (int i = 0; uid && kind != ZC_FWD && i < S.nm; i++)
            if (S.m[i].uid == uid) { failed(ms_flag(&S, i, MF_ANSWERED, 1), "Marking it answered"); zt_draw(tbl); }
        if (sent && !strcmp(sent, curname)) { busy_end(); op_check(1); zm_busy = 1; }
    }
    curbar = 0;
    say_ok("Sent%s", note);
out:
    wipe(spw, sizeof spw);
    busy_end();
    return r;
}

/* ---- the password, asked in the window ---- */
static void pw_go(struct zt_w *w)
{
    (void)w;
    if (!pwbuf[0]) return;
    snprintf(pw, sizeof pw, "%s", pwbuf);
    wipe(pwbuf, sizeof pwbuf);
    pwfield->len = pwfield->cur = 0;
    remember = pwcheck->value;
    pw_src = 4;
    pwrow->flags |= ZWF_HIDE;
    zt_relayout(win);
    zm_vsay("password typed (remember: %s)", remember ? "yes" : "no");
    void (*p)(void) = pending ? pending : op_open;
    pending = 0;
    p();
}
static void ask_password(const char *why)
{
    snprintf(pwtext, sizeof pwtext, "%s%sPassword for %s on %s:", why ? why : "", why ? " " : "", kuser(), khost());
    zt_settext(pwlabel, pwtext);
    if (pwrow->flags & ZWF_HIDE) {
        pwrow->flags &= ~ZWF_HIDE;
        zt_relayout(win);
    }
    win->focus = pwfield;
    zt_draw(pwfield);
    zt_info(bar, ZTI_INFO, 0, 0, 0, 0);
    zm_vsay("password asked%s%s", why ? ": " : "", why ? why : "");
}

/* ---- the buttons, the views, the status ---- */
static void set_status(void)
{
    if (!status) return;
    int u = unread();
    if (!curname[0]) snprintf(stext, sizeof stext, "%s", logged_in ? "" : "Not connected");
    else snprintf(stext, sizeof stext, "%s  -  %d message%s, %d unread", curbox >= 0 && curbox < S.nbox ? S.box[curbox].shown :
                  curname, S.nm, S.nm == 1 ? "" : "s", u);
    zt_settext(status, stext);
    static char title[2][80];           /* (the one shown and the new one: compared, never the same buffer) */
    static int ti;
    char *t = title[ti ^ 1];
    snprintf(t, 80, u ? "Mail - %.40s (%d)" : "Mail%.0s", curbox >= 0 && curbox < S.nbox ? S.box[curbox].shown : "", u);
    if (win && strcmp(t, win->title ? win->title : "")) { ti ^= 1; win->title = t; dpy_title(win->id, t); }
}
static void set_buttons(void)
{
    if (!tb_reply) return;
    int busy = zm_busy && !zm_quiet, sel = msg_at(tbl->value) >= 0 || (zm_quiet && frozen), rdy = pmok && !busy;
    zt_enable(tb_reply, rdy);
    zt_enable(tb_all, rdy);
    zt_enable(tb_fwd, rdy);
    zt_enable(tb_del, sel && !busy);
    zt_enable(tb_unread, sel && !busy && !S.pop);
    zt_enable(tb_check, !busy);
    zt_enable(tb_write, !busy);
}
static void hide(struct zt_w *w, int h) { if (h) w->flags |= ZWF_HIDE; else w->flags &= ~ZWF_HIDE; }
static void view_flags(void)            /* the parts shown for the view (narrow: one at a time) */
{
    int n = narrow > 0;
    hide(tb_back, !n || view == V_LIST);
    hide(tb_folders, !n || view != V_LIST);
    hide(fl, n && view != V_FOLDERS);
    hide(right, n && view == V_FOLDERS);
    hide(tbl, n && view != V_LIST);
    hide(rd, n && view != V_READ);
    hide(tb_reply, n && view != V_READ);
    hide(tb_all, n && view != V_READ);
    hide(tb_fwd, n && view != V_READ);
    hide(tb_unread, n);
    if (n) fl->flags |= ZWF_GROW; else fl->flags &= ~ZWF_GROW;
}
static void apply_view(void)
{
    int n = narrow > 0;
    view_flags();
    zt_relayout(win);
    static const char *const vn[3] = { "the list", "the message", "the folders" };
    zm_vsay("view: %s (%d pixels wide)", n ? vn[view] : "three panes", win->w);
}
static void go_view(int v) { if (view != v) { view = v; if (narrow > 0) apply_view(); } }

static void act(int a);
static void b_back(struct zt_w *w) { (void)w; act(A_BACK); }
static void b_folders(struct zt_w *w) { (void)w; go_view(V_FOLDERS); }
static void b_write(struct zt_w *w) { (void)w; act(A_WRITE); }
static void b_reply(struct zt_w *w) { (void)w; act(A_REPLY); }
static void b_all(struct zt_w *w) { (void)w; act(A_ALL); }
static void b_fwd(struct zt_w *w) { (void)w; act(A_FWD); }
static void b_del(struct zt_w *w) { (void)w; act(A_DELETE); }
static void b_unread(struct zt_w *w) { (void)w; act(A_UNREAD); }
static void b_check(struct zt_w *w) { (void)w; act(A_CHECK); }
static void opened(struct zt_w *w);
static void open_later(void) { opened(tbl); }
static void opened(struct zt_w *w)      /* Return or a double click on a message */
{
    if (zm_quiet) { zm_later = open_later; return; }
    if (msg_at(w->value) < 0) return;
    int i = msg_at(w->value);
    if (!pmok || puid != S.m[i].uid) op_read(w->value);
    if (narrow > 0) go_view(V_READ);
    else { win->focus = rd; zt_draw(rd); }
}
static void box_chosen(struct zt_w *w)
{
    (void)w;
    if (narrow > 0 && view == V_FOLDERS && fl->value >= 0) {
        if (fl->value != curbox && busy_begin()) { select_box(fl->value); busy_end(); }
        go_view(V_LIST);
    }
}

static const char helptext[] =
    "Keys: Ctrl+N write, Ctrl+R reply, Ctrl+E reply to all, Ctrl+L forward, Del delete, Ctrl+U unread, F5 check, "
    "Ctrl+S send (keys: ~/.config/zenith-mail/keys)";
static int later_a;
static void act_later(void) { act(later_a); }
static void act(int a)
{
    if (zm_quiet && a != A_BACK && a != A_HELP && a != A_CHECK) {
        later_a = a;
        zm_later = act_later;
        zm_say("Looking for new mail first (Esc cancels)");
        return;
    }
    if (zm_busy && !zm_quiet) return;
    if (zm_busy && a == A_CHECK) return;
    switch (a) {
    case A_CHECK: if (logged_in || curname[0]) op_check(0); else op_open(); break;
    case A_WRITE: zm_compose(ZC_NEW, 0, 0); break;
    case A_REPLY: case A_ALL: case A_FWD:
        if (!pmok) { say_err("Choose a message first"); break; }
        zm_compose(a == A_REPLY ? ZC_REPLY : a == A_ALL ? ZC_ALL : ZC_FWD, &pm, puid);
        break;
    case A_DELETE: op_delete(); break;
    case A_SAVE: if (pmok && pm.natt) save_att(0); else say_err("This message has no attachments"); break;
    case A_UNREAD: op_flag(1); break;
    case A_BACK: if (narrow > 0) go_view(V_LIST); break;
    case A_NEXT: case A_PREV: {
        int r = tbl->value + (a == A_NEXT ? 1 : -1);
        if (r >= 0 && r < nord) { zt_set(tbl, r); op_read(r); }
        break;
    }
    case A_QUIT: zt_quit(); break;
    case A_HELP: zt_info(bar, ZTI_INFO, helptext, 0, 0, 0); zt_info_timeout(bar, 1000); break;
    }
}
static void key(struct zt_win *z, int code)
{
    (void)z;
    const struct kbind *b = keys_find(&zm_keys, code, 0);
    if (b && b->act) act(b->act);
}
static void menu(struct zt_win *z, int m, int item)
{
    (void)z;
    static const int a[2][6] = { { A_CHECK, A_WRITE, -1, A_QUIT }, { A_REPLY, A_ALL, A_FWD, A_DELETE, A_UNREAD } };
    if (m < 0 || m > 1 || item < 0 || item > 5) return;
    if (a[m][item] == -1) { if (!zm_busy) zm_form_open(0); return; }
    if (a[m][item]) act(a[m][item]);
}

/* ---- the settings of the window (~/.config/zenith-mail/settings) ---- */
static int win_w, win_h;
static void settings_path(char *p, int n, const char *leaf)
{
    const char *h = getenv("HOME");
    snprintf(p, (u32)n, "%s/.config/zenith-mail%s%s", h && *h ? h : "", leaf ? "/" : "", leaf ? leaf : "");
}
static void settings_read(void)
{
    char p[ZPATH_MAX];
    settings_path(p, sizeof p, "settings");
    char *t = zslurp(p, 4096, 0);
    for (char *l = t; l && *l;) {
        char *e = strchr(l, '\n');
        if (e) *e = 0;
        if (!strncmp(l, "check ", 6)) check_min = atoi(l + 6) < 0 ? 0 : atoi(l + 6) > 1440 ? 1440 : atoi(l + 6);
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
    char p[ZPATH_MAX], b[200];
    settings_path(p, sizeof p, 0);
    sys_mkdir(p);
    settings_path(p, sizeof p, "settings");
    int n = snprintf(b, sizeof b, "# zenith-mail's settings (docs/man/zenith-mail.txt)\n# new mail looked for every N minutes while open (0: never)\n"
                     "check %d\nwindow %d %d\n", check_min, win ? win->w : win_w, win ? win->h : win_h);
    int fd = sys_open(p, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd >= 0) { sys_write(fd, b, (u32)n); sys_close(fd); }
}

/* ---- the account's settings (mail's file) ---- */
int zm_cfg_load(void)
{
    char e[160];
    mail_cfg_free(&cf);
    int fd = sys_open(zm_cfgpath, O_RDONLY);
    struct ustat st;
    if (fd < 0) return mail_config(&cf, strdup(""), e, sizeof e) < 0 ? -1 : 1;
    char *t = sys_fstat(fd, &st) < 0 ? 0 : zslurpfd(fd, MAIL_CONFMAX, 0);
    sys_close(fd);
    if (!t) { say_err("%s: %s", zm_cfgpath, zwhy("cannot read")); mail_config(&cf, strdup(""), e, sizeof e); return -1; }
    if (mail_config(&cf, t, e, sizeof e) < 0) {
        say_err("%s: %s", zm_cfgpath, e);
        dprintf(2, "%s: %s: %s\n", ME, zm_cfgpath, e);
        mail_config(&cf, strdup(""), e, sizeof e);
        return -1;
    }
    if (st.uid != (u32)sys_getuid() || (st.mode & 022) || (cf.has_pass && (st.mode & 044))) {
        say_err("%s: %s: chmod 600 %s", zm_cfgpath, st.uid != (u32)sys_getuid() ? "not your file" : "others may read or change it",
                zm_cfgpath);
        mail_config(&cf, strdup(""), e, sizeof e);
        return -1;
    }
    return 0;
}

/* ---- the loop ---- */
static int last_row = -2, rest;
static u32 row_t;
int zm_step(int ticks)
{
    int r = zt_step(ticks);
    int form = zm_form_tick();
    if (!win || zm_busy) return r;
    int nw = win->w < 800;
    if (nw != narrow) {
        narrow = nw;
        if (!nw) view = V_LIST;
        apply_view();
    }
    /* a choice in the list that rests half a second is read (wide: longer than the time between two steps down the list); a folder chosen is opened */
    if (tbl->value != last_row) { last_row = tbl->value; row_t = sys_ticks(); rest = 1; set_buttons(); }
    if (rest && narrow <= 0 && sys_ticks() - row_t >= 50) {
        rest = 0;
        int i = msg_at(tbl->value);
        if (i >= 0 && (!pmok || S.m[i].uid != puid)) op_read(tbl->value);
    }
    if (narrow <= 0 && fl->value >= 0 && fl->value != curbox && fl->value < S.nbox && busy_begin()) {
        select_box(fl->value);
        busy_end();
    }
    if (check_min && (logged_in || curname[0]) && !form && (pwrow->flags & ZWF_HIDE) &&
        sys_ticks() - last_check >= (u32)check_min * 6000) {
        zm_quiet = 1;
        zm_later = 0;
        op_check(1);
        zm_quiet = 0;
        void (*f)(void) = zm_later;
        zm_later = 0;
        if (f && !quit_req) f();
    }
    return r;
}

static void form_done(int saved)
{
    if (!saved) { if (!khost()) zt_quit(); return; }
    zm_cfg_load();
    wipe(pw, sizeof pw);
    pw_src = 0;
    logged_in = 0;
    curname[0] = 0;
    curbox = -1;
    if (zm_form_pw[0]) {
        snprintf(pw, sizeof pw, "%s", zm_form_pw);
        pw_src = 4;
        remember = zm_form_remember;
    }
    wipe(zm_form_pw, sizeof zm_form_pw);
    if (!win) return;
    op_open();
}

static void closing(struct zt_win *z) { (void)z; zt_quit(); }

static void zone_check(void)            /* the zone changed in Settings, or the day: the dates drawn anew (D128) */
{
    static u32 zone;
    u32 g = ztz_gen();
    if (g != zone && zone) zc_cfg_read(&clock);
    long day = zc_day(zc_tolocal(&clock.tz, (zc_t)sys_time()));
    if ((g != zone && zone) || day != today) { today = day; zt_draw(tbl); }
    zone = g;
}
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int ax = -1, ay = -1, sw = 0, sh = 0;
    const char *cfile = 0;
    for (int i = 1; i < argc; i++) {
        const char *o = argv[i];
        if (!strcmp(o, "-K")) { sys_write(1, defkeys, sizeof defkeys - 1); return 0; }
        else if (!strcmp(o, "-v")) zm_verbose = 1;
        else if (!strcmp(o, "-c") && i + 1 < argc) cfile = argv[++i];
        else if (!strcmp(o, "-at") && i + 2 < argc) { ax = atoi(argv[i + 1]); ay = atoi(argv[i + 2]); i += 2; }
        else if (!strcmp(o, "-size") && i + 2 < argc) { sw = atoi(argv[i + 1]); sh = atoi(argv[i + 2]); i += 2; }
        else if (!strcmp(o, "--")) { if (i + 1 < argc) zusage(USAGE); break; }
        else zbadopt(o, USAGE);
    }
    const char *home = getenv("HOME");
    if (cfile) snprintf(zm_cfgpath, sizeof zm_cfgpath, "%s", cfile);
    else if (home && *home && strlen(home) < 200) snprintf(zm_cfgpath, sizeof zm_cfgpath, "%s/.config/mail/config", home);
    else { dprintf(2, "%s: no HOME: zenith-mail -c CONFIG\n", ME); return 2; }
    signal(SIGPIPE, SIG_IGN);
    if (keys_load(&zm_keys, defkeys, sizeof defkeys - 1, ME) && zm_verbose) zm_vsay("wrote ~/.config/zenith-mail/keys");
    if (zm_keys.bad[0]) dprintf(2, "%s: keys: %s\n", ME, zm_keys.bad);
    settings_read();
    zc_cfg_default(&clock);
    zc_cfg_read(&clock);
    mail_local = zlocal;
    today = zc_day(zc_tolocal(&clock.tz, (zc_t)sys_time()));
    if (zt_open(ME) < 0) { dprintf(2, "%s: %s\n", ME, zwhy("no desktop")); return 1; }
    zt_event_hook = hold;
    IN.say = OUT.say = link_say;
    IN.wait = OUT.wait = gwait;
    int loaded = zm_cfg_load();

    struct zt_w *root = zt_vbox(), *tb = zt_add(root, zt_hbox());
    tb->flags |= ZWF_FILL;
    tb_back = zt_add(tb, zt_button("Back", b_back));
    tb_folders = zt_add(tb, zt_button("Folders", b_folders));
    tb_write = zt_add(tb, zt_button("Write", b_write));
    tb_write->flags |= ZWF_DEFAULT;
    tb_reply = zt_add(tb, zt_button("Reply", b_reply));
    tb_all = zt_add(tb, zt_button("Reply all", b_all));
    tb_fwd = zt_add(tb, zt_button("Forward", b_fwd));
    tb_del = zt_add(tb, zt_button("Delete", b_del));
    tb_unread = zt_add(tb, zt_button("Unread", b_unread));
    zt_add(tb, zt_space());
    tb_check = zt_add(tb, zt_button("Check", b_check));
    bar = zt_add(root, zt_infobar());
    bar->flags |= ZWF_FILL;
    pwrow = zt_add(root, zt_hbox());
    pwrow->flags |= ZWF_FILL | ZWF_HIDE;
    pwlabel = zt_add(pwrow, zt_label(""));
    pwfield = zt_add(pwrow, zt_field(pwbuf, sizeof pwbuf, pw_go));
    pwfield->flags |= ZWF_GROW;
    pwfield->sw = (short)zt_px(40);
    zt_secret(pwfield, 1);
    pwcheck = zt_add(pwrow, zt_check("Remember the password", 1, 0));
    zt_add(pwrow, zt_button("Log in", pw_go))->flags |= ZWF_DEFAULT;
    struct zt_w *body = zt_add(root, zt_hbox());
    body->flags |= ZWF_GROW | ZWF_FILL;
    fl = zt_add(body, zt_list(0, box_item, box_chosen));
    fl->icon = box_icon;
    fl->flags |= ZWF_FILL;
    fl->sw = (short)zt_px(36);           /* (D108: 176 -> 144 at 14 lines) */
    right = zt_add(body, zt_vbox());
    right->flags |= ZWF_GROW | ZWF_FILL;
    static const struct zt_col cols[4] = { { "", 7, ZTC_NOSORT }, { "From", 36, 0 }, { "Subject", 0, 0 }, { "Date", 20, ZTC_RIGHT } };
    tbl = zt_add(right, zt_table(cols, 4, 0, cell, opened));
    tbl->icon = mark;
    tbl->font = cfont;
    tbl->colour = ccolour;
    tbl->sort = sorted;
    tbl->sortcol = 3;
    tbl->desc = 1;
    tbl->sh = (short)zt_px(30);
    rd = zt_add(right, zt_canvas(zt_px(60), zt_px(40), paint_reader, reader_input));
    status = zt_add(root, zt_label(""));
    status->flags |= ZWF_FILL | ZWF_DIM | ZWF_SMALL;
    if (!sw) { sw = win_w; sh = win_h; }
    if (sw < 200 || sh < 150) {         /* first start: wide on a big screen, one pane on a small one */
        sw = dpy_w >= 1024 ? 960 : dpy_w > 80 ? dpy_w - 40 : 600;
        sh = dpy_h >= 700 ? 600 : dpy_h > 100 ? dpy_h - 60 : 400;
    }
    narrow = sw < 800;                  /* (the parts of one pane hidden first: the window's least width is theirs) */
    view_flags();
    win = zt_window_at("Mail", root, ax, ay, sw, sh);
    if (!win) { dprintf(2, "%s: %s\n", ME, zwhy("no window")); zt_end(); return 1; }
    win->key = key;
    win->menu = menu;
    win->focus = tbl;
    win->close = closing;
    zt_menu(win, "Mail\tCheck for mail\tWrite\tAccount\tQuit\nMessage\tReply\tReply to all\tForward\tDelete\tMark unread");
    set_buttons();
    set_status();
    narrow = -1;                        /* (the first step lays it out for the size it got) */
    zm_step(0);
    if (zm_keys.bad[0]) say_err("keys: %s", zm_keys.bad);
    if (loaded >= 0 && (!khost() || !cf.from)) {    /* the first start: the account form */
        zm_vsay("no account yet: the form");
        zm_form_open(form_done);
    } else if (khost())
        op_open();
    last_check = sys_ticks();
    /* (audit 2026-12-24, desktop-16: it woke four times a second) woken by the clock only for what is due: a chosen
     * row's half second of rest, the next look for new mail; else a minute, or an event */
    for (;;) {
        int w = 6000;                   /* (once a minute at least: the dates follow midnight and the zone, D128) */
        if (rest) w = 5;
        else if (check_min && (logged_in || curname[0])) {
            w = (int)(last_check + (u32)check_min * 6000 - sys_ticks());
            w = w < 1 ? 1 : w > 6000 ? 6000 : w;
        }
        if (zm_step(w) <= 0) break;
        zone_check();
    }
    /* the end: deleted messages removed */
    int nd = 0;
    for (int j = 0; j < S.nm; j++) if (S.m[j].flags & MF_DELETED) nd++;
    quit_req = 0;
    if (nd && logged_in && !IC.dead && busy_begin()) {
        zm_say("Removing %d deleted message%s", nd, nd == 1 ? "" : "s");
        zt_step(0);
        if (ms_expunge(&S) == 0) zm_vsay("removed %d deleted", nd);
        busy_end();
    }
    if (logged_in && !IC.dead) ms_logout(&S);
    ml_close(&IN);
    settings_write();
    reader_close();
    ms_free(&S);
    wipe(pw, sizeof pw);
    wipe(pwbuf, sizeof pwbuf);
    mail_cfg_free(&cf);
    zt_end();
    zm_vsay("closed");
    return 0;
}
