/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-irc: IRC in a Zenith window (DESIGN D77, docs/d77-zenith-irc.md; docs/man/zenith-irc.txt). The protocol is
 * irc's core (net/irc/irc.c, with keepfmt), the connection irc's too (net/irc/ircnet.c), one of each a network. The
 * window is the kit's: an inline bar, one canvas for the three panes (the tree of networks and windows, the topic and
 * the chat, the members), the input line a kit field; the form for a network a second kit window. Passwords: the
 * keyring (DESIGN D75, service "irc"), never a file. Only what changed is drawn again: a new line moves the chat with
 * the server's copy and draws its own rows, a tree row its own count, the members and the topic their panes. */
#include "../ztools/zx.h"
#include "../../net/irc/ircnet.h"
#include "../../user/zkr.h"
#include "zfmt.h"
#include <stdarg.h>

static const char USAGE[] = "usage: zenith-irc [-v] [-at X Y] [-size W H]\n       zenith-irc -K\n";
#define ME "zenith-irc"
#define NETMAX 8
#define ROWMAX (NETMAX * IRC_WINMAX)
#define HISTN 50
#define INMAX 1000

struct net {
    struct irc s;
    struct ircnet n;
    int live;                           /* s and n set up (irc_init done) */
    char name[32], server[64], nick[32], user[32], realname[64], account[64], autojoin[200], highlight[128];
    int port, tls, login, latin1, autoconnect;    /* login: 0 none, 1 SASL, 2 NickServ */
    char pw[ZKR_PWMAX + 1];             /* the password for this session (wiped when not needed) */
    int remember, saved, identified, was_reg, warned;
    char *cfg;                          /* the core's settings text (holds the SASL password: wiped before freed) */
    unsigned cfglen;
};
static struct net *NET[NETMAX];
static int nnet, cn = -1;               /* the network on the screen (its s.cur the window) */

/* ---- settings (~/.config/zenith-irc/settings, zx's file) ---- */
static int scrollback = 500, quiet = 1, altnum = 1, members_on = 1;
static void setting(const char *k, const char *v)
{
    if (!strcmp(k, "scrollback")) { int n = atoi(v); if (n >= 20 && n <= 5000) scrollback = n; }
    else if (!strcmp(k, "quiet")) quiet = !strcmp(v, "on");
    else if (!strcmp(k, "alt-numbers")) altnum = !strcmp(v, "on");
    else if (!strcmp(k, "members")) members_on = !strcmp(v, "on");
}
static struct zx_app app = { ME, "IRC", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, setting };

static void wipe(void *p, unsigned n) { volatile char *v = p; while (n--) *v++ = 0; }

/* ---- the networks file ---- */
static char *path_of(char *p, int n, const char *leaf)
{
    const char *h = getenv("HOME");
    snprintf(p, (u32)n, "%s/.config/" ME "/%s", h && *h ? h : "", leaf);
    return p;
}
static void cpy(char *d, int n, const char *s) { snprintf(d, (u32)n, "%s", s); }
static struct net *net_new(void)
{
    if (nnet == NETMAX) return 0;
    struct net *t = calloc(1, sizeof *t);
    if (!t) return 0;
    t->port = 6697;
    t->tls = 1;
    t->autoconnect = 1;
    NET[nnet++] = t;
    return t;
}
static void networks_read(void)
{
    char p[ZPATH_MAX];
    char *f = zslurp(path_of(p, sizeof p, "networks"), 65536, 0);
    struct net *t = 0;
    int ln = 0;
    for (char *l = f, *e; l && *l; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        ln++;
        while (*l == ' ' || *l == '\t') l++;
        char *x = l + strlen(l);
        while (x > l && (x[-1] == ' ' || x[-1] == '\r' || x[-1] == '\t')) *--x = 0;
        if (!*l || *l == '#') continue;
        char *v = l;
        while (*v && *v != ' ' && *v != '\t') v++;
        if (*v) *v++ = 0;
        while (*v == ' ' || *v == '\t') v++;
        if (!strcmp(l, "network")) {
            if (!(t = net_new())) { dprintf(2, ME ": %s: line %d: more than %d networks\n", p, ln, NETMAX); break; }
            cpy(t->name, sizeof t->name, v);
            continue;
        }
        if (!t) { dprintf(2, ME ": %s: line %d: a setting before any network line\n", p, ln); continue; }
        if (!strcmp(l, "server")) cpy(t->server, sizeof t->server, v);
        else if (!strcmp(l, "port")) t->port = atoi(v);
        else if (!strcmp(l, "tls")) t->tls = !strcmp(v, "on");
        else if (!strcmp(l, "nick")) cpy(t->nick, sizeof t->nick, v);
        else if (!strcmp(l, "user")) cpy(t->user, sizeof t->user, v);
        else if (!strcmp(l, "realname")) cpy(t->realname, sizeof t->realname, v);
        else if (!strcmp(l, "login")) t->login = !strcmp(v, "sasl") ? 1 : !strcmp(v, "nickserv") ? 2 : 0;
        else if (!strcmp(l, "account")) cpy(t->account, sizeof t->account, v);
        else if (!strcmp(l, "autojoin")) cpy(t->autojoin, sizeof t->autojoin, v);
        else if (!strcmp(l, "highlight")) cpy(t->highlight, sizeof t->highlight, v);
        else if (!strcmp(l, "charset")) t->latin1 = !strcmp(v, "latin1");
        else if (!strcmp(l, "connect")) t->autoconnect = !strcmp(v, "on");
        else dprintf(2, ME ": %s: line %d: unknown setting '%s'\n", p, ln, l);
    }
    free(f);
    for (int i = 0; i < nnet; i++)      /* the unusable ones: said, kept in the file */
        if (NET[i]->port <= 0 || NET[i]->port > 65535) NET[i]->port = NET[i]->tls ? 6697 : 6667;
}
static int networks_write(void)
{
    char p[ZPATH_MAX], d[ZPATH_MAX], tmp[ZPATH_MAX + 8];
    path_of(p, sizeof p, "networks");
    const char *h = getenv("HOME");
    snprintf(d, sizeof d, "%s/.config", h && *h ? h : "");
    sys_mkdir(d);
    snprintf(d, sizeof d, "%s/.config/" ME, h && *h ? h : "");
    sys_mkdir(d);
    snprintf(tmp, sizeof tmp, "%s.new", p);
    int fd = sys_open(tmp, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) return fd;
    sys_chmod(tmp, 0600);
    dprintf(fd, "# zenith-irc's networks (docs/man/zenith-irc.txt): written by the program; no password is kept here\n"
                "# (the keyring holds the ones you asked it to remember)\n");
    static const char *const lg[3] = { "none", "sasl", "nickserv" };
    for (int i = 0; i < nnet; i++) {
        struct net *t = NET[i];
        dprintf(fd, "\nnetwork %s\nserver %s\nport %d\ntls %s\nnick %s\nlogin %s\n", t->name, t->server, t->port,
                t->tls ? "on" : "off", t->nick, lg[t->login]);
        if (t->account[0]) dprintf(fd, "account %s\n", t->account);
        if (t->user[0]) dprintf(fd, "user %s\n", t->user);
        if (t->realname[0]) dprintf(fd, "realname %s\n", t->realname);
        if (t->autojoin[0]) dprintf(fd, "autojoin %s\n", t->autojoin);
        if (t->highlight[0]) dprintf(fd, "highlight %s\n", t->highlight);
        if (t->latin1) dprintf(fd, "charset latin1\n");
        dprintf(fd, "connect %s\n", t->autoconnect ? "on" : "off");
    }
    int r = sys_close(fd);
    return r < 0 ? r : sys_rename(tmp, p);
}

/* ---- the window's parts ---- */
static struct zt_win *Z, *F;            /* the main window; the network form (0: not open) */
static struct zt_w *canvas, *bar, *infield, *nicklab;
static char inbuf[INMAX + 1], nicktext[IRC_NAMEMAX + 4];
static int full, newl, members_dirty, topic_dirty;    /* what the pass draws again */
static int verbose;
#define say(...) do { if (verbose) { dprintf(1, ME ": " __VA_ARGS__); dprintf(1, "\n"); } } while (0)

static struct net *net_of(void *u)
{
    for (int i = 0; i < nnet; i++)
        if (&NET[i]->n == u) return NET[i];
    return 0;
}
static int net_index(const struct net *t) { for (int i = 0; i < nnet; i++) if (NET[i] == t) return i; return -1; }

static void shown(void *u, int w, const struct irc_line *l)
{
    struct net *t = net_of(u);
    int ti = net_index(t);
    if (!t) return;
    if (w < 0) {                        /* the core chose another window (a join, a /window, a close) */
        if (ti == cn) full = 1;
        return;
    }
    if (verbose && l)                   /* (the tests read the lines; never a password: the core never shows one) */
        say("line %s %s k%d: %s", t->name, w ? t->s.w[w]->name : "status", l->kind, l->text);
    if (ti == cn && w == t->s.cur) {
        if (!t->s.w[w]->scroll) newl++;
        if (l && l->kind != IRC_K_MSG && l->kind != IRC_K_OWN && l->kind != IRC_K_HI && l->kind != IRC_K_ACT)
            members_dirty = topic_dirty = 1;
    }
}

/* ---- connecting ---- */
static void info(int kind, const char *fmt, ...)
{
    static char m[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m, sizeof m, fmt, ap);
    va_end(ap);
    zt_info(bar, kind, m, 0, 0, 0);
    if (kind != ZTI_ERROR) zt_info_timeout(bar, 800);
    say("bar: %s", m);
}
static void form_open(struct net *t, const char *why);
static void form_remember(void);
static void net_stop(struct net *t, const char *quitmsg)
{
    if (!t->live) return;
    if (t->n.state == IRCN_ON && quitmsg) {
        char q[160];
        snprintf(q, sizeof q, "QUIT :%s\r\n", quitmsg);
        ircnet_send(&t->n, q, (int)strlen(q));
        ircnet_flush(&t->n, 150);
    }
    t->n.stop = 1;
    if (t->n.state != IRCN_OFF) ircnet_close(&t->n, 0);
    if (t->cfg) wipe(t->cfg, t->cfglen);
    irc_free(&t->s);
    t->cfg = 0;
    t->live = 0;
}
static const char *acct(const struct net *t) { return t->account[0] ? t->account : t->nick; }
static void net_start(struct net *t)
{
    char err[120];
    if (t->login && !t->pw[0]) {        /* the keyring first */
        int r = zkr_get("irc", acct(t), t->server, t->pw, sizeof t->pw);
        if (r > 0) {
            t->saved = 1;
            say("keyring: the password of %s from the keyring", t->name);
        } else {
            say("keyring: %s", r == -ENOENT ? "no saved password" : zkr_why(r));
            wipe(t->pw, sizeof t->pw);
            form_open(t, "The password is needed to log in");
            return;
        }
    }
    net_stop(t, 0);
    unsigned cap = 1024 + strlen(t->autojoin) + strlen(t->highlight) + strlen(t->pw);
    char *c = malloc(cap);
    if (!c) { info(ZTI_ERROR, "%s: %s", t->name, zwhy("no memory")); return; }
    int o = snprintf(c, cap, "server %s\nport %d\ntls %s\nnick %s\nscrollback %d\nreconnect on\nquit Zenith IRC\n",
                     t->server, t->port, t->tls ? "on" : "off", t->nick, scrollback);
    if (t->user[0]) o += snprintf(c + o, cap - (u32)o, "user %s\n", t->user);
    if (t->realname[0]) o += snprintf(c + o, cap - (u32)o, "realname %s\n", t->realname);
    if (t->autojoin[0]) o += snprintf(c + o, cap - (u32)o, "autojoin %s\n", t->autojoin);
    if (t->highlight[0]) o += snprintf(c + o, cap - (u32)o, "highlight %s\n", t->highlight);
    if (t->latin1) o += snprintf(c + o, cap - (u32)o, "charset latin1\n");
    if (t->login == 1) o += snprintf(c + o, cap - (u32)o, "sasl %s %s\n", acct(t), t->pw);
    memset(&t->s, 0, sizeof t->s);
    t->cfg = c;
    t->cfglen = cap;
    if (irc_config(&t->s, c, err, sizeof err) < 0) {
        info(ZTI_ERROR, "%s: %s", t->name, err);
        wipe(c, cap);
        free(c);
        t->s.c.text = 0;
        t->cfg = 0;
        return;
    }
    t->s.shown = shown;
    t->s.keepfmt = 1;
    t->s.now = sys_time();
    irc_init(&t->s);
    ircnet_init(&t->n, &t->s);
    t->live = 1;
    t->identified = t->was_reg = t->warned = 0;
    t->s.away = net_index(t) != cn;
    cpy(t->n.host, sizeof t->n.host, t->server);
    t->n.port = t->port;
    t->n.tls = t->tls;
    say("connect %s %s %d%s", t->name, t->server, t->port, t->tls ? " tls" : "");
    ircnet_open(&t->n);
    full = 1;
}
/* after each pass: the login's outcome (NickServ's IDENTIFY, the keyring's save) */
static void net_watch(struct net *t)
{
    if (!t->live) return;
    if (t->s.registered && !t->was_reg) {
        t->was_reg = 1;
        say("registered %s as %s", t->name, t->s.me);
        if (t->login == 2 && t->pw[0] && !t->identified) {    /* sent as it is: never echoed in a window */
            char l[IRC_LINEMAX];
            snprintf(l, sizeof l, "PRIVMSG NickServ :IDENTIFY %s %s\r\n", acct(t), t->pw);
            ircnet_send(&t->n, l, (int)strlen(l));
            wipe(l, sizeof l);
            t->identified = 1;
        }
        if (t->login == 1 && !t->s.sasl_ok && !t->warned) {
            t->warned = 1;
            info(ZTI_ERROR, "%s: the server did not take the SASL login (the password?): Ctrl+E changes it", t->name);
        }
        if (t->remember && t->pw[0] && (t->login == 2 || t->s.sasl_ok)) {
            int r = zkr_put("irc", acct(t), t->server, t->pw);
            say("keyring: the password of %s %s", t->name, r < 0 ? zkr_why(r) : "saved");
            if (r < 0) info(ZTI_WARN, "The keyring did not keep the password: %s", zkr_why(r));
            t->remember = 0;
            t->saved = r >= 0;
        }
    }
    if (!t->s.registered) t->was_reg = 0;
    if (t->s.want == IRC_WANT_QUIT) {   /* /quit: this network leaves (the window stays) */
        t->s.want = 0;
        t->n.stop = 1;
        ircnet_flush(&t->n, 150);
        ircnet_close(&t->n, "you left (/quit)");
        full = 1;
    } else if (t->s.want == IRC_WANT_CONNECT) {
        t->s.want = 0;
        ircnet_to(&t->n, t->s.want_host, t->s.want_port, t->s.want_tls);
    }
    t->s.want = 0;
}

/* ---- the tree: a row a network (its status window), then its channels and talks ---- */
static struct { unsigned char net, win; } R[ROWMAX];
static int nrows;
static unsigned rsig[ROWMAX];
static int nrows_drawn = -1;
static void rows_make(void)
{
    nrows = 0;
    for (int i = 0; i < nnet; i++) {
        int n = NET[i]->live ? NET[i]->s.nw : 1;
        for (int w = 0; w < n && nrows < ROWMAX; w++)
            R[nrows].net = (unsigned char)i, R[nrows++].win = (unsigned char)w;
    }
}
static int row_cur(void)
{
    for (int i = 0; i < nrows; i++)
        if (R[i].net == cn && NET[cn]->live && R[i].win == NET[cn]->s.cur) return i;
    for (int i = 0; i < nrows; i++)
        if (R[i].net == cn) return i;
    return -1;
}
static void select_row(int r)
{
    if (r < 0 || r >= nrows) return;
    int ni = R[r].net, w = R[r].win;
    cn = ni;
    for (int i = 0; i < nnet; i++)
        NET[i]->s.away = i != cn;
    if (NET[ni]->live) irc_select(&NET[ni]->s, w);
    full = 1;
    say("window %s %s", NET[ni]->name, NET[ni]->live && w ? NET[ni]->s.w[w]->name : "status");
}

/* ---- drawing: the panes' places in the canvas ---- */
static int px0, py0, pw, ph;            /* the canvas */
static int tw, mw, cx0, cx1, ty, th, cy0, cy1;   /* tree width, members width, the chat's columns, topic, chat rows */
static void places(void)
{
    px0 = canvas->x; py0 = canvas->y; pw = canvas->w; ph = canvas->h;
    tw = pw * 22 / 100;
    if (tw < zt_px(26)) tw = zt_px(26);      /* (D108: 120-208 -> 104-160 at 14 lines) */
    if (tw > zt_px(40)) tw = zt_px(40);
    struct irc_win *w = cn >= 0 && NET[cn]->live ? NET[cn]->s.w[NET[cn]->s.cur] : 0;
    mw = members_on && Z && Z->w >= 800 && w && w->kind == IRC_W_CHAN ? zt_px(32) : 0;
    cx0 = px0 + tw + 1;
    cx1 = px0 + pw - (mw ? mw + 1 : 0);
    ty = py0;
    th = zt_font[ZF_BOLD].height + 2 * zt_px(2);
    cy0 = ty + th + 1;
    cy1 = py0 + ph;
}
static int inside(int x, int y, int w, int h, int ax, int ay, int aw, int ah)
{
    return x < ax + aw && ax < x + w && y < ay + ah && ay < y + h;
}
static unsigned mirc[16] = { 0xFFFFFF, 0x000000, 0x00007F, 0x009300, 0xFF0000, 0x7F0000, 0x9C009C, 0xFC7F00, 0xFFFF00,
                             0x00FC00, 0x009393, 0x00FFFF, 0x0000FC, 0xFF00FF, 0x7F7F7F, 0xD2D2D2 };
static unsigned nickcol(const char *s, int n, int own)
{
    static const unsigned light[8] = { 0xC0392B, 0x2471A3, 0x1E8449, 0x9A7D0A, 0x8E44AD, 0xD35400, 0x117A65, 0xA93226 };
    static const unsigned dark[8] = { 0xFF7B72, 0x79C0FF, 0x56D364, 0xE3B341, 0xD2A8FF, 0xFFA657, 0x39C5CF, 0xF778BA };
    if (own) return C(ZC_ACCENT);
    unsigned h = zfmt_hash(s, n) % 8;
    return zt_th.dark ? dark[h] : light[h];
}

static int win_id(void) { return canvas->win->id; }

/* a tree row's text and counts */
static void tree_row(int r, int draw)
{
    int x = px0, y = py0 + r * zt_th.row, w = tw, h = zt_th.row, id = win_id();
    struct net *t = NET[R[r].net];
    struct irc_win *iw = t->live ? t->s.w[R[r].win] : 0;
    int sel = r == row_cur(), net = R[r].win == 0;
    char name[IRC_NAMEMAX + 8], num[16] = "";
    snprintf(name, sizeof name, "%s", net ? t->name : iw->name);
    int unread = iw ? iw->unread : 0, hil = iw ? iw->hilite : 0;
    if (!draw) {
        unsigned s = zfmt_hash(name, (int)strlen(name)) ^ (unsigned)(unread * 131 + hil * 7919 + sel * 3 + (t->live ? t->n.state : 9) * 17 +
                     (iw ? iw->act : 0) * 1031);
        rsig[r] = s;
        return;
    }
    unsigned bg = sel ? C(ZC_SELECT) : C(ZC_WINDOW), fg = sel ? C(ZC_SELECT_TEXT) : C(ZC_TEXT);
    zt_fill(id, x, y, w, h, bg);
    int f = net ? ZF_BOLD : ZF_UI, ix = x + zt_px(net ? 2 : 5), ty0 = y + (h - zt_font[f].height) / 2;
    if (net) {                          /* the connection's state: a dot */
        int st = t->live ? t->n.state : IRCN_OFF, d = zt_px(2);
        unsigned dc = st == IRCN_ON && t->s.registered ? C(ZC_OK) : st == IRCN_OFF ? C(ZC_DIM) : C(ZC_WARN);
        zt_fill(id, ix, y + (h - d) / 2, d, d, dc);
        ix += d + zt_px(2);
    }
    unsigned nf = !sel && iw && iw->act == IRC_ACT_INFO && !unread ? C(ZC_DIM) : fg;
    if (unread && !sel) f = ZF_BOLD;
    if (hil) snprintf(num, sizeof num, "%d", hil);
    else if (unread) snprintf(num, sizeof num, "%d", unread);
    int nw = num[0] ? zt_textw(ZF_SMALL, num, (int)strlen(num)) + zt_px(3) : 0, room = x + w - zt_px(2) - nw - ix;
    int n = zx_fit(f, name, (int)strlen(name), room);
    zt_text(id, f, ix, ty0, nf, (int)bg, name, n);
    if (num[0]) {                       /* the count: a pill, the accent for highlights */
        int bx = x + w - zt_px(2) - nw, bh = zt_font[ZF_SMALL].height + 2, by = y + (h - bh) / 2;
        unsigned pc = hil ? C(ZC_ACCENT) : zx_mix(bg, fg, 60), tc = hil ? C(ZC_ACCENT_TEXT) : fg;
        zt_fill(id, bx, by, nw, bh, pc);
        zt_text(id, ZF_SMALL, bx + zt_px(1) + 1, by + 1, tc, (int)pc, num, (int)strlen(num));
    }
}
static void draw_tree(int x, int y, int w, int h)
{
    int id = win_id();
    for (int r = 0; r < nrows; r++)
        if (inside(px0, py0 + r * zt_th.row, tw, zt_th.row, x, y, w, h)) tree_row(r, 1);
    int ye = py0 + nrows * zt_th.row;
    if (ye < py0 + ph && inside(px0, ye, tw, py0 + ph - ye, x, y, w, h)) {
        zt_fill(id, px0, ye, tw, py0 + ph - ye, C(ZC_WINDOW));
        if (!nnet) zx_text(ZF_SMALL, px0 + zt_px(2), ye + zt_px(2), tw - zt_px(4), C(ZC_DIM), (int)C(ZC_WINDOW), "Ctrl+O adds a network");
    }
    zt_fill(id, px0 + tw, py0, 1, ph, C(ZC_BORDER));
}

/* ---- a line laid out: rows counted, or drawn at y ---- */
static char ltext[1100];
static struct zrun lr[64];
static int line_h(int kind) { int f = kind == IRC_K_EVENT && quiet ? ZF_SMALL : ZF_UI; return zt_font[f].height + 2; }
static int timew(void) { return zt_textw(ZF_SMALL, "00:00", 5) + zt_px(3); }
static int lay(const struct irc_line *l, int draw, int ytop)
{
    int id = win_id(), kind = l->kind, rh = line_h(kind), base = kind == IRC_K_EVENT && quiet ? ZF_SMALL : ZF_UI;
    int x0 = cx0 + zt_px(2), xt = x0 + timew(), xe = cx1 - zt_px(2), x = xt, y = ytop, rows = 1;
    const char *t = l->text;
    int hi = kind == IRC_K_HI;
    unsigned lbg = C(ZC_FIELD), lfg = C(ZC_FIELD_TEXT);
    if (hi) lbg = zx_mix(C(ZC_FIELD), C(ZC_ACCENT), 48);
    if (kind == IRC_K_EVENT || kind == IRC_K_INFO) lfg = C(ZC_DIM);
    else if (kind == IRC_K_ERR) lfg = C(ZC_DANGER);
    else if (kind == IRC_K_NOTICE) lfg = zx_mix(C(ZC_FIELD_TEXT), C(ZC_OK), 160);
    if (!strncmp(t, "-!- ", 4)) t += 4;
    if (draw) {
        char tm[8];
        u32 t2 = zlocal(l->t);
        snprintf(tm, sizeof tm, "%02u:%02u", t2 / 3600 % 24, t2 / 60 % 60);
        zt_text(id, ZF_SMALL, x0, y + (rh - zt_font[ZF_SMALL].height) / 2 + (base == ZF_UI ? 1 : 0), C(ZC_DIM), -1, tm, 5);
        if (kind == IRC_K_EVENT) {      /* the quiet mark */
            zt_text(id, ZF_SMALL, xt, y + 1, C(ZC_DIM), -1, "\xe2\x80\xa2", 3);
        }
    }
    if (kind == IRC_K_EVENT) x += zt_textw(ZF_SMALL, "\xe2\x80\xa2 ", 4);
    if (l->nick > 2 && t == l->text && (kind == IRC_K_MSG || kind == IRC_K_OWN || kind == IRC_K_HI)) {
        int nn = l->nick - 2;           /* "<nick>": the nick in its colour, no brackets */
        const char *nk = t + 1;
        int cn2 = 0;                    /* "<nick:target>" in the status window: the nick's colour from its own part */
        while (cn2 < nn && nk[cn2] != ':') cn2++;
        if (draw) zt_text(id, ZF_BOLD, x, y + 1, nickcol(nk, cn2, kind == IRC_K_OWN), -1, nk, nn);
        x += zt_textw(ZF_BOLD, nk, nn) + zt_px(2);
        t += l->nick;
        if (*t == ' ') t++;
    }
    int nr = zfmt_runs(t, (int)strlen(t), ltext, sizeof ltext, lr, 64);
    for (int i = 0; i < nr; i++) {
        const struct zrun *r = &lr[i];
        int f = r->fl & ZR_MONO ? ZF_MONO : r->fl & ZR_BOLD ? ZF_BOLD : r->fl & ZR_ITAL ? ZF_ITALIC : base;
        if (base == ZF_SMALL) f = ZF_SMALL;
        if (kind == IRC_K_ACT && !(r->fl & (ZR_BOLD | ZR_MONO))) f = ZF_ITALIC;
        unsigned fg = r->fg != ZF_DEF ? mirc[r->fg] : r->fl & ZR_LINK ? C(ZC_ACCENT) : lfg;
        int bg = r->bg != ZF_DEF ? (int)mirc[r->bg] : -1;
        if (r->fl & ZR_REV) { unsigned o = fg; fg = bg >= 0 ? (unsigned)bg : lbg; bg = (int)o; }
        const char *s = ltext + r->off, *e = s + r->len;
        while (s < e) {                 /* a word (with its space) at a time; a word wider than the row cut */
            const char *we = s;
            while (we < e && *we != ' ') we++;
            while (we < e && *we == ' ') we++;
            int n = (int)(we - s), ww = zt_textw(f, s, n);
            if (x + ww > xe && x > xt) {
                const char *q = s;      /* the row's end: spaces need no room */
                while (q < we && *q != ' ') q++;
                if (x + zt_textw(f, s, (int)(q - s)) > xe) {
                    x = xt; y += rh; rows++;
                    continue;
                }
            }
            if (x + ww > xe && x == xt) {               /* alone and too wide: what fits */
                n = zx_fit(f, s, n, xe - x);
                if (n <= 0) { int c; n = zu8next(s, (u32)(e - s), &c); if (n <= 0) n = 1; }
                ww = zt_textw(f, s, n);
            }
            if (draw) {
                if (bg >= 0) zt_fill(id, x, y, ww, rh, (unsigned)bg);
                zt_text(id, f, x, y + (rh - zt_font[f].height) / 2, fg, bg, s, n);
                if (r->fl & (ZR_UNDER | ZR_LINK)) zt_fill(id, x, y + (rh + zt_font[f].height) / 2 - 1, ww, 1, fg);
                if (r->fl & ZR_STRIKE) zt_fill(id, x, y + rh / 2, ww, 1, fg);
            }
            x += ww;
            s += n;
            if (x >= xe && s < e) { x = xt; y += rh; rows++; }
        }
    }
    return rows * rh;
}
static const struct irc_line *line_at(const struct irc_win *w, int i)     /* i: 0 the newest */
{
    return i < w->n ? w->ring[(w->head + w->cap - 1 - i) % w->cap] : 0;
}
static void draw_chat(int x, int y, int w, int h)
{
    int id = win_id();
    if (!inside(cx0, cy0, cx1 - cx0, cy1 - cy0, x, y, w, h)) return;
    dpy_clip(id, cx0, cy0, cx1 - cx0, cy1 - cy0);
    zt_fill(id, cx0, cy0, cx1 - cx0, cy1 - cy0, C(ZC_FIELD));
    struct irc_win *iw = cn >= 0 && NET[cn]->live ? NET[cn]->s.w[NET[cn]->s.cur] : 0;
    if (!iw) {
        zx_text(ZF_UI, cx0 + zt_px(4), cy0 + zt_px(4), cx1 - cx0 - zt_px(8), C(ZC_DIM), (int)C(ZC_FIELD),
                nnet ? "Not connected: Ctrl+E to change the network, or the IRC menu's Connect" : "No network yet: Ctrl+O adds one");
    } else {
        int yb = cy1 - zt_px(1);
        for (int i = iw->scroll; i < iw->n && yb > cy0; i++) {
            const struct irc_line *l = line_at(iw, i);
            int lh = lay(l, 0, 0);
            yb -= lh;
            if (inside(cx0, yb, cx1 - cx0, lh, x, y, w, h)) {
                if (l->kind == IRC_K_HI) zt_fill(id, cx0, yb, cx1 - cx0, lh, zx_mix(C(ZC_FIELD), C(ZC_ACCENT), 48));
                lay(l, 1, yb);
            }
        }
        if (iw->scroll)                 /* reading back: said in the corner */
            zx_textr(ZF_SMALL, cx1 - zt_px(3), cy1 - zt_font[ZF_SMALL].height - zt_px(1), C(ZC_ACCENT), (int)C(ZC_FIELD),
                     "more below: Shift+Down");
    }
    dpy_clip(id, 0, 0, 0, 0);
}
static void draw_topic(int x, int y, int w, int h)
{
    int id = win_id();
    if (!inside(cx0, ty, cx1 - cx0, th + 1, x, y, w, h)) return;
    unsigned bg = C(ZC_WINDOW);
    zt_fill(id, cx0, ty, cx1 - cx0, th, bg);
    zt_fill(id, cx0, ty + th, cx1 - cx0, 1, C(ZC_BORDER));
    if (cn < 0) return;
    struct net *t = NET[cn];
    struct irc_win *iw = t->live ? t->s.w[t->s.cur] : 0;
    char a[IRC_NAMEMAX + 40], b[300];
    static const char *const st[] = { "not connected", "waiting to connect again", "connecting", "TLS handshake", "connected" };
    if (!iw || !t->s.cur) {
        snprintf(a, sizeof a, "%s", t->name);
        snprintf(b, sizeof b, "%s:%d%s, %s%s%s", t->server, t->port, t->tls ? " (TLS)" : "", st[t->live ? t->n.state : 0],
                 t->live && t->s.registered ? " as " : "", t->live && t->s.registered ? t->s.me : "");
    } else {
        snprintf(a, sizeof a, "%s", iw->name);
        if (iw->kind == IRC_W_QUERY) snprintf(b, sizeof b, "a private talk");
        else {
            int k = 0;
            if (iw->topic) k = zfmt_runs(iw->topic, (int)strlen(iw->topic), b, sizeof b, lr, 1);
            (void)k;
            if (!iw->topic || !b[0]) snprintf(b, sizeof b, "%s", iw->joined ? "no topic" : "not in the channel");
        }
    }
    int x0 = cx0 + zt_px(3), ty0 = ty + (th - zt_font[ZF_BOLD].height) / 2, aw = zt_textw(ZF_BOLD, a, (int)strlen(a));
    zt_text(id, ZF_BOLD, x0, ty0, C(ZC_TEXT), (int)bg, a, (int)strlen(a));
    if (iw && iw->kind == IRC_W_CHAN && iw->joined) {
        char nm[24];
        snprintf(nm, sizeof nm, "%d", iw->nn);
        aw += 0;
        zx_textr(ZF_SMALL, cx1 - zt_px(3), ty + (th - zt_font[ZF_SMALL].height) / 2, C(ZC_DIM), (int)bg, nm);
    }
    zx_text(ZF_UI, x0 + aw + zt_px(3), ty + (th - zt_font[ZF_UI].height) / 2, cx1 - x0 - aw - zt_px(14), C(ZC_DIM),
            (int)bg, b);
}
static char **msorted;
static int nsorted;
static const char *rank;
static int mcmp(const void *a, const void *b)
{
    const char *x = *(char *const *)a, *y = *(char *const *)b;
    const char *px = x[0] != ' ' ? strchr(rank, x[0]) : 0, *py = y[0] != ' ' ? strchr(rank, y[0]) : 0;
    int rx = px ? (int)(px - rank) : 99, ry = py ? (int)(py - rank) : 99;
    return rx != ry ? rx - ry : irc_casecmp(x + 1, y + 1, -1);
}
static void members_sort(void)
{
    free(msorted);
    msorted = 0;
    nsorted = 0;
    struct irc_win *iw = cn >= 0 && NET[cn]->live ? NET[cn]->s.w[NET[cn]->s.cur] : 0;
    if (!iw || iw->kind != IRC_W_CHAN || !iw->nn || !(msorted = malloc((u32)iw->nn * sizeof *msorted))) return;
    memcpy(msorted, iw->nicks, (u32)iw->nn * sizeof *msorted);
    nsorted = iw->nn;
    rank = NET[cn]->s.prefix;
    qsort(msorted, (size_t)nsorted, sizeof *msorted, mcmp);
}
static void draw_members(int x, int y, int w, int h)
{
    if (!mw) return;
    int id = win_id(), mx = cx1 + 1;
    if (!inside(cx1, py0, mw + 1, ph, x, y, w, h)) return;
    zt_fill(id, cx1, py0, 1, ph, C(ZC_BORDER));
    zt_fill(id, mx, py0, mw, ph, C(ZC_WINDOW));
    int rh = zt_th.row, fit = ph / rh;
    for (int i = 0; i < nsorted && i < fit; i++) {
        const char *n = msorted[i];
        int yy = py0 + i * rh, ty0 = yy + (rh - zt_font[ZF_UI].height) / 2;
        if (i == fit - 1 && nsorted > fit) {
            char m[32];
            snprintf(m, sizeof m, "and %d more", nsorted - fit + 1);
            zx_text(ZF_SMALL, mx + zt_px(3), ty0, mw - zt_px(4), C(ZC_DIM), (int)C(ZC_WINDOW), m);
            break;
        }
        int xx = mx + zt_px(2);
        if (n[0] != ' ') zt_text(id, ZF_BOLD, xx, ty0, C(ZC_OK), (int)C(ZC_WINDOW), n, 1);
        xx += zt_textw(ZF_BOLD, "@", 1) + zt_px(1);
        int nl = (int)strlen(n + 1);
        nl = zx_fit(ZF_UI, n + 1, nl, mx + mw - xx - zt_px(1));
        zt_text(id, ZF_UI, xx, ty0, nickcol(n + 1, (int)strlen(n + 1), !irc_casecmp(n + 1, NET[cn]->s.me, -1)),
                (int)C(ZC_WINDOW), n + 1, nl);
    }
}
static void paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    (void)w;
    places();
    draw_tree(x, y, ww, hh);
    draw_topic(x, y, ww, hh);
    draw_chat(x, y, ww, hh);
    draw_members(x, y, ww, hh);
}
static void focus_input(void)
{
    if (Z && Z->focus != infield) {
        struct zt_w *o = Z->focus;
        Z->focus = infield;
        if (o) zt_draw(o);
        zt_draw(infield);
    }
}
static int cinput(struct zt_w *w, const struct dpyev *e)
{
    (void)w;
    if (e->type != EV_BUTTON || (e->code & 0x80) || (e->code & 0x7F) != 1) {
        focus_input();
        return e->type == EV_BUTTON;
    }
    places();
    if (e->x < px0 + tw) {
        int r = (e->y - py0) / zt_th.row;
        if (r >= 0 && r < nrows) select_row(r);
    } else if (mw && e->x > cx1) {
        int i = (e->y - py0) / zt_th.row;
        if (i >= 0 && i < nsorted && e->arg == 2) {
            char c[IRC_NAMEMAX + 8];
            snprintf(c, sizeof c, "/query %s", msorted[i] + 1);
            NET[cn]->s.now = sys_time();
            irc_command(&NET[cn]->s, c);
        }
    }
    focus_input();
    return 1;
}

/* ---- the input line: send, history, completion ---- */
static char *hist[HISTN];
static int nh, hpos = -1;
static char comp_pre[IRC_NAMEMAX];
static int comp_n = -1, comp_start;
static void in_set(const char *t)
{
    cpy(inbuf, sizeof inbuf, t);
    infield->len = infield->cur = (unsigned short)strlen(inbuf);
    infield->top = 0;
    zt_draw(infield);
}
static void send_line(void)
{
    if (!inbuf[0]) return;
    if (nh == 0 || strcmp(hist[(nh - 1) % HISTN], inbuf)) {
        char *c = strdup(inbuf);
        if (c) { free(hist[nh % HISTN]); hist[nh % HISTN] = c; nh++; }
    }
    hpos = -1;
    comp_n = -1;
    char *t = strdup(inbuf);
    in_set("");
    if (!t) return;
    if (cn < 0 || !NET[cn]->live) {
        info(ZTI_WARN, "Not connected: the IRC menu's Connect, or Ctrl+O for a network");
        free(t);
        return;
    }
    struct irc *s = &NET[cn]->s;
    s->w[s->cur]->scroll = 0;
    s->now = sys_time();
    say("typed %s: %s", NET[cn]->name, t[0] == '/' && !strncmp(t, "/quote PASS", 11) ? "/quote PASS ..." : t);
    irc_command(s, t);
    free(t);
}
static void history(int d)
{
    if (!nh) return;
    int oldest = nh > HISTN ? nh - HISTN : 0;
    if (hpos < 0) { if (d > 0) return; hpos = nh; }
    hpos += d;
    if (hpos < oldest) hpos = oldest;
    if (hpos >= nh) { hpos = -1; in_set(""); return; }
    in_set(hist[hpos % HISTN]);
}
static void complete(void)
{
    if (cn < 0 || !NET[cn]->live) return;
    struct irc *s = &NET[cn]->s;
    int c = infield->cur;
    if (comp_n < 0) {                   /* the word before the cursor */
        int a = c;
        while (a > 0 && inbuf[a - 1] != ' ') a--;
        if (c - a <= 0 || c - a >= (int)sizeof comp_pre) return;
        memcpy(comp_pre, inbuf + a, (u32)(c - a));
        comp_pre[c - a] = 0;
        comp_start = a;
        comp_n = 0;
    }
    const char *m = irc_nick_match(s, s->cur, comp_pre, (int)strlen(comp_pre), comp_n);
    if (!m && comp_n) { comp_n = 0; m = irc_nick_match(s, s->cur, comp_pre, (int)strlen(comp_pre), 0); }
    if (!m) return;
    comp_n++;
    char nb[INMAX + 1];
    int tail = c;                       /* the previous completion replaced up to the cursor */
    snprintf(nb, sizeof nb, "%.*s%s%s%s", comp_start, inbuf, m, comp_start == 0 ? ":" : "", " ");
    int k = (int)strlen(nb);
    snprintf(nb + k, sizeof nb - (u32)k, "%s", inbuf + tail);
    cpy(inbuf, sizeof inbuf, nb);
    infield->len = (unsigned short)strlen(inbuf);
    infield->cur = (unsigned short)(k < infield->len ? k : infield->len);
    zt_draw(infield);
    say("complete %s", m);
}
static void scroll_lines(int d)         /* back by d lines, forward when negative */
{
    if (cn < 0 || !NET[cn]->live) return;
    struct irc_win *w = NET[cn]->s.w[NET[cn]->s.cur];
    int s = w->scroll + d;
    if (s > w->n - 1) s = w->n - 1;
    if (s < 0) s = 0;
    if (s != w->scroll) { w->scroll = s; full = 1; }
}
static void scroll_by(int pages)
{
    int lines = (cy1 - cy0) / (zt_font[ZF_UI].height + 2) - 2;
    scroll_lines(pages * (lines < 1 ? 1 : lines));
}

/* ---- keys and menus ---- */
enum { A_NONE, A_SEND, A_COMPLETE, A_HUP, A_HDOWN, A_PUP, A_PDOWN, A_NEXT, A_PREV, A_ACTIVE, A_CLOSE, A_ADD, A_EDIT,
       A_CONNECT, A_HELP, A_QUIT, A_WINDOW, A_REMEMBER, A_N };
static const char *const actname[A_N] = { "none", "send", "complete", "history_up", "history_down", "page_up", "page_down",
    "next_window", "prev_window", "active_window", "close_window", "add_network", "edit_network", "connect", "help",
    "quit", "window", "remember" };
static const char defaults[] =
    "# zenith-irc's keys (docs/man/zenith-irc.txt): KEYS ACTION [N], one a line; ACTION none takes a key away.\n"
    "# Alt+1..9 and Alt+0 are windows 1-10 too (the setting alt-numbers off gives them back to the keymap).\n"
    "[main]\n<Return> send\n<Tab> complete\n<Up> history_up\n<Down> history_down\n<S-Up> page_up\n<S-Down> page_down\n"
    "<C-n> next_window\n<C-p> prev_window\n<M-Down> next_window\n<M-Up> prev_window\n<C-x> active_window\n"
    "<C-w> close_window\n<C-o> add_network\n<C-e> edit_network\n<C-r> connect\n<F1> help\n<Help> help\n<C-q> quit\n"
    "<C-k> remember\n";
static struct kbind binds[48];
static struct keyset K = { actname, A_N, binds, 0, 48, "" };
static int quitting;
static void go_row(int d)
{
    if (!nrows) return;
    int r = row_cur();
    r = r < 0 ? 0 : (r + d + nrows) % nrows;
    select_row(r);
}
static void act(int a, const char *arg)
{
    struct net *t = cn >= 0 ? NET[cn] : 0;
    switch (a) {
    case A_SEND: send_line(); break;
    case A_COMPLETE: complete(); return;
    case A_HUP: history(-1); break;
    case A_HDOWN: history(1); break;
    case A_PUP: scroll_by(1); break;
    case A_PDOWN: scroll_by(-1); break;
    case A_NEXT: go_row(1); break;
    case A_PREV: go_row(-1); break;
    case A_WINDOW: if (arg && atoi(arg) >= 1) select_row(atoi(arg) - 1); break;
    case A_ACTIVE:
        for (int k = 1; k <= nrows; k++) {
            int r = (row_cur() + k) % nrows;
            struct net *u = NET[R[r].net];
            if (u->live && u->s.w[R[r].win]->act) { select_row(r); break; }
        }
        break;
    case A_CLOSE:
        if (t && t->live && t->s.cur) { t->s.now = sys_time(); irc_command(&t->s, "/close"); full = 1; }
        break;
    case A_ADD: form_open(0, 0); break;
    case A_EDIT: if (t) form_open(t, 0); break;
    case A_CONNECT:
        if (t && t->live && t->n.state != IRCN_OFF) { net_stop(t, "Zenith IRC"); full = 1; info(ZTI_INFO, "Disconnected from %s", t->name); }
        else if (t) net_start(t);
        break;
    case A_HELP:
        info(ZTI_INFO, "Tab completes a nick, Up/Down the history, Ctrl+N/P or Alt+number the windows, Ctrl+W leaves, Ctrl+O adds a network, Ctrl+Q quits");
        break;
    case A_QUIT: quitting = 1; break;
    }
    if (a != A_COMPLETE) comp_n = -1;
}
static int hook(struct dpyev *e)
{
    if (e->type != EV_KEY || (e->code & 0x80)) return 0;
    if (F && e->win == (unsigned)F->id) {
        int k = keys_code(e);
        const struct kbind *b = keys_find(&K, k, 0);
        if (b && b->act == A_REMEMBER) { form_remember(); return 1; }
        if (k == 27) { zt_close(F); F = 0; return 1; }
        return 0;
    }
    if (!Z || e->win != (unsigned)Z->id) return 0;
    if (keys_wheel(e)) { scroll_lines(-keys_wheel(e)); return 1; }  /* (D135) */
    if (altnum && (e->qual & (GQ_LALT | GQ_RALT)) && !(e->qual & (GQ_LSHIFT | GQ_RSHIFT | GQ_CTRL)) &&
        e->code >= 0x01 && e->code <= 0x0A) {
        select_row(e->code - 1);
        return 1;
    }
    int k = keys_code(e);
    const struct kbind *b = keys_find(&K, k, 0);
    if (!b || b->act == A_NONE || b->act == A_REMEMBER) {
        comp_n = -1;
        focus_input();
        return 0;
    }
    focus_input();
    act(b->act, b->arg);
    return 1;
}
static void menu(struct zt_win *z, int m, int item)
{
    (void)z;
    static const unsigned char irc_m[] = { A_ADD, A_EDIT, A_CONNECT, A_QUIT };
    static const unsigned char win_m[] = { A_NEXT, A_PREV, A_ACTIVE, A_CLOSE };
    if (m == 0 && item >= 0 && item < 4) act(irc_m[item], 0);
    if (m == 1 && item >= 0 && item < 4) act(win_m[item], 0);
}
static void on_close(struct zt_win *z) { (void)z; quitting = 1; }

/* ---- the network form (a kit window) ---- */
static struct net *fnet;                /* the network being changed (0: a new one) */
static struct zt_w *f_msg, *f_lib, *f_own, *f_name, *f_server, *f_port, *f_tls, *f_nick, *f_lg[3], *f_acct, *f_pw,
                   *f_rem, *f_chan;
static char b_name[32], b_server[64], b_port[8], b_nick[32], b_acct[64], b_pw[ZKR_PWMAX + 1], b_chan[200];
static void fset(struct zt_w *w, const char *t)
{
    snprintf(w->buf, w->cap, "%s", t);
    w->len = w->cur = (unsigned short)strlen(w->buf);
    w->top = 0;
    zt_draw(w);
}
static void preset(struct zt_w *w)
{
    (void)w;
    if (!f_lib->value) return;
    fset(f_name, "Libera.Chat");
    fset(f_server, "irc.libera.chat");
    fset(f_port, "6697");
    zt_set(f_tls, 1);
}
static void form_remember(void)
{
    if (!f_rem) return;
    zt_set(f_rem, !f_rem->value);
    say("remember %s", f_rem->value ? "on" : "off");
}
static void form_cancel(struct zt_w *w) { (void)w; if (F) { zt_close(F); F = 0; } say("form cancelled"); }
/* (audit 2026-12-24, desktop-13: the form's close gadget did nothing; no handler means zt_quit, which this
 * program's loop does not look at) */
static void form_closed(struct zt_win *w) { (void)w; form_cancel(0); }
static void form_ok(struct zt_w *w)
{
    (void)w;
    int port = atoi(b_port), login = f_lg[1]->value ? 1 : f_lg[2]->value ? 2 : 0;
    const char *why = !b_server[0] ? "Write the server's name" : !b_nick[0] ? "Choose a nick" :
                      port <= 0 || port > 65535 ? "The port is a number 1-65535" :
                      strchr(b_server, ' ') || strchr(b_nick, ' ') ? "No spaces in the server's name or the nick" :
                      login && !b_pw[0] && !(fnet && fnet->pw[0]) ? "The login needs a password" : 0;
    if (why) { zt_settext(f_msg, why); say("form: %s", why); return; }
    struct net *t = fnet;
    if (!t && !(t = net_new())) { zt_settext(f_msg, "At most 8 networks"); return; }
    if (t->live) net_stop(t, "changing the settings");
    cpy(t->name, sizeof t->name, b_name[0] && (strcmp(b_name, "Libera.Chat") || !strcmp(b_server, "irc.libera.chat")) ?
        b_name : b_server);
    for (char *c = t->name; *c; c++) if (*c == ' ') *c = '-';
    cpy(t->server, sizeof t->server, b_server);
    t->port = port;
    t->tls = f_tls->value;
    cpy(t->nick, sizeof t->nick, b_nick);
    t->login = login;
    cpy(t->account, sizeof t->account, b_acct);
    cpy(t->autojoin, sizeof t->autojoin, b_chan);
    if (b_pw[0]) { wipe(t->pw, sizeof t->pw); cpy(t->pw, sizeof t->pw, b_pw); t->saved = 0; }
    t->remember = f_rem->value && login;
    wipe(b_pw, sizeof b_pw);
    int r = networks_write();
    say("form: %s %s:%d%s nick %s login %d remember %d channels %s (saved: %d)", t->name, t->server, t->port,
        t->tls ? " tls" : "", t->nick, t->login, t->remember, t->autojoin, r);
    if (r < 0) info(ZTI_ERROR, "The networks could not be saved: %s", zstrerror(r) ? zstrerror(r) : "?");
    zt_close(F);
    F = 0;
    cn = net_index(t);
    for (int i = 0; i < nnet; i++) NET[i]->s.away = i != cn;
    net_start(t);
}
static struct zt_w *row2(struct zt_w *box, const char *label, struct zt_w *w)
{
    struct zt_w *h = zt_add(box, zt_hbox());
    h->flags |= ZWF_FILL;
    struct zt_w *l = zt_add(h, zt_label(label));
    l->sw = (short)zt_px(26);
    zt_add(h, w)->flags |= ZWF_GROW;
    return h;
}
static void form_open(struct net *t, const char *why)
{
    if (F) { zt_close(F); F = 0; }
    fnet = t;
    wipe(b_pw, sizeof b_pw);
    cpy(b_name, sizeof b_name, t ? t->name : "Libera.Chat");
    cpy(b_server, sizeof b_server, t ? t->server : "irc.libera.chat");
    snprintf(b_port, sizeof b_port, "%d", t ? t->port : 6697);
    const char *u = getenv("USER");
    cpy(b_nick, sizeof b_nick, t ? t->nick : u && *u ? u : "");
    cpy(b_acct, sizeof b_acct, t ? t->account : "");
    cpy(b_chan, sizeof b_chan, t ? t->autojoin : "");
    struct zt_w *root = zt_vbox();
    zt_add(root, zt_head(t ? "Network" : "Connect to a network"));
    f_msg = zt_add(root, zt_label(why ? why : t ? "Changes connect again." : "Choose a network, a nick and how to log in."));
    f_msg->flags |= ZWF_DIM;
    struct zt_w *h = zt_add(root, zt_hbox());
    int lib = !t || !strcmp(t->server, "irc.libera.chat");
    f_lib = zt_add(h, zt_radio("Libera.Chat", 1, lib, preset));
    f_own = zt_add(h, zt_radio("Another server", 1, !lib, 0));
    f_name = zt_field(b_name, sizeof b_name, form_ok);
    row2(root, "Name", f_name);
    f_server = zt_field(b_server, sizeof b_server, form_ok);
    row2(root, "Server", f_server);
    h = zt_add(root, zt_hbox());
    h->flags |= ZWF_FILL;
    zt_add(h, zt_label("Port"))->sw = (short)zt_px(26);
    f_port = zt_add(h, zt_field(b_port, sizeof b_port, form_ok));
    f_port->sw = (short)zt_px(20);
    f_tls = zt_add(h, zt_check("TLS (encrypted)", t ? t->tls : 1, 0));
    f_nick = zt_field(b_nick, sizeof b_nick, form_ok);
    row2(root, "Nick", f_nick);
    h = zt_add(root, zt_hbox());
    zt_add(h, zt_label("Login"))->sw = (short)zt_px(26);
    int lg = t ? t->login : 0;
    f_lg[0] = zt_add(h, zt_radio("None", 2, lg == 0, 0));
    f_lg[1] = zt_add(h, zt_radio("SASL", 2, lg == 1, 0));
    f_lg[2] = zt_add(h, zt_radio("NickServ", 2, lg == 2, 0));
    f_acct = zt_field(b_acct, sizeof b_acct, form_ok);
    row2(root, "Account", f_acct);
    f_pw = zt_field(b_pw, sizeof b_pw, form_ok);
    zt_secret(f_pw, 1);
    row2(root, "Password", f_pw);
    f_rem = zt_add(root, zt_check("Remember the password (in the keyring)", t ? t->saved : 0, 0));
    f_chan = zt_field(b_chan, sizeof b_chan, form_ok);
    row2(root, "Channels", f_chan);
    h = zt_add(root, zt_hbox());
    h->flags |= ZWF_FILL;
    zt_add(h, zt_space());
    zt_add(h, zt_button("Cancel", form_cancel));
    zt_add(h, zt_button("Connect", form_ok))->flags |= ZWF_DEFAULT;
    F = zt_window(t ? "Network" : "Connect to a network", root, zt_px(120), 0);
    if (!F) { info(ZTI_ERROR, "The form could not open: %s", zwhy("refused")); return; }
    F->close = form_closed;
    F->focus = f_server;
    zt_draw(f_server);
    (void)f_own;
    say("form open: %s%s%s", t ? t->name : "new network", why ? ": " : "", why ? why : "");
}

/* ---- after each pass: what changed, drawn ---- */
static int last_cn = -2, last_cur = -2, last_w = -1;
static void pass_end(void)
{
    for (int i = 0; i < nnet; i++) net_watch(NET[i]);
    if (!Z || !canvas->win) return;
    rows_make();
    int cur = cn >= 0 && NET[cn]->live ? NET[cn]->s.cur : -1;
    if (cn != last_cn || cur != last_cur || Z->w != last_w) {
        full = 1;
        last_cn = cn; last_cur = cur; last_w = Z->w;
    }
    const char *me = cn >= 0 && NET[cn]->live ? NET[cn]->s.me : cn >= 0 ? NET[cn]->nick : "";
    if (strcmp(me, nicktext)) { cpy(nicktext, sizeof nicktext, me); zt_settext(nicklab, nicktext); }
    places();
    if (full) {
        members_sort();
        for (int r = 0; r < nrows; r++) tree_row(r, 0);
        nrows_drawn = nrows;
        zt_draw(canvas);
        full = newl = members_dirty = topic_dirty = 0;
        return;
    }
    if (nrows != nrows_drawn) {
        for (int r = 0; r < nrows; r++) tree_row(r, 0);
        nrows_drawn = nrows;
        zt_draw_part(canvas, px0, py0, tw, ph);
    } else
        for (int r = 0; r < nrows; r++) {
            unsigned o = rsig[r];
            tree_row(r, 0);
            if (rsig[r] != o) zt_draw_part(canvas, px0, py0 + r * zt_th.row, tw, zt_th.row);
        }
    if (members_dirty) { members_sort(); if (mw) zt_draw_part(canvas, cx1, py0, mw + 1, ph); }
    if (topic_dirty) zt_draw_part(canvas, cx0, ty, cx1 - cx0, th + 1);
    if (newl) {                         /* the new lines: the chat moved up by their height, only they drawn */
        struct irc_win *iw = NET[cn]->s.w[NET[cn]->s.cur];
        int h = 0;
        for (int i = 0; i < newl && i < iw->n; i++) h += lay(line_at(iw, i), 0, 0);
        int ch = cy1 - cy0;
        if (canvas->win->dirty || h >= ch - zt_px(2) || newl > iw->n)
            zt_draw_part(canvas, cx0, cy0, cx1 - cx0, ch);
        else {
            dpy_copy(win_id(), cx0, cy0 + h, cx1 - cx0, ch - h, cx0, cy0);
            zt_draw_part(canvas, cx0, cy1 - h - zt_px(1), cx1 - cx0, h + zt_px(1));
        }
        say("drawn: %d new line%s, %d pixels of the chat", newl, newl == 1 ? "" : "s", h);
    }
    newl = members_dirty = topic_dirty = 0;
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", defaults); return 0; }
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0;
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) verbose++;
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (a < argc) zusage(USAGE);
    u32 t0 = sys_hrtime();
    signal(SIGPIPE, SIG_IGN);
    zx_verbose = verbose;
    if (zx_connect(&app) < 0) return 1;
    zx_keys(&K, defaults, sizeof defaults - 1);
    networks_read();
    struct zt_w *root = zt_vbox();
    bar = zt_add(root, zt_infobar());
    canvas = zt_add(root, zt_canvas(zt_px(90), zt_px(40), paint, cinput));
    canvas->flags |= ZWF_GROW | ZWF_FILL;
    struct zt_w *h = zt_add(root, zt_hbox());
    h->flags |= ZWF_FILL;
    nicklab = zt_add(h, zt_label(""));
    nicklab->flags |= ZWF_DIM;
    nicklab->sw = (short)zt_px(20);
    infield = zt_add(h, zt_field(inbuf, sizeof inbuf, 0));
    infield->flags |= ZWF_GROW;
    int w = ww > 0 ? ww : app.w > 0 ? app.w : 760, hh = wh > 0 ? wh : app.h > 0 ? app.h : 480;
    if (w > dpy_w - 16) w = dpy_w - 16;
    if (hh > dpy_h - 48) hh = dpy_h - 48;
    Z = zt_window_at("IRC", root, ax, ay, w, hh);
    if (!Z) { dprintf(2, ME ": the window: %s\n", zwhy("refused")); zt_end(); return 1; }
    zx_win = Z->id;                     /* (zx's text helpers draw in it) */
    Z->close = on_close;
    Z->menu = menu;
    zt_menu(Z, "IRC\tAdd network...\tEdit network...\tConnect or disconnect\tQuit\n"
               "Window\tNext\tPrevious\tNext with activity\tLeave or close\n");
    focus_input();
    zt_event_hook = hook;
    if (K.bad[0]) info(ZTI_WARN, "%s", K.bad);
    if (!nnet) {
        say("first run: no networks");
        form_open(0, 0);
    } else {
        cn = 0;
        for (int i = 0; i < nnet; i++) {
            NET[i]->s.away = i != 0;
            if (NET[i]->autoconnect) net_start(NET[i]);
        }
    }
    pass_end();
    zt_step(0);
    say("shown in %u ms: %d network%s", (sys_hrtime() - t0) / 709u, nnet, nnet == 1 ? "" : "s");
    u32 last_sec = sys_uptime();
    while (!quitting) {
        struct pollfd p[1 + 3 * NETMAX];
        int k = 0, wait = 100;
        p[k++] = (struct pollfd){ dpy_port(), POLLPORT | POLLRDBAND, 0 };
        for (int i = 0; i < nnet; i++)
            if (NET[i]->live) { int t = ircnet_poll(&NET[i]->n, p, &k); if (t < wait) wait = t; }
        poll(p, (u32)k, wait * 10);
        for (int i = 0; i < nnet; i++)
            if (NET[i]->live) { NET[i]->s.now = sys_time(); ircnet_ready(&NET[i]->n, p); }
        u32 up = sys_uptime();
        if (up != last_sec) {           /* the timers, once a second */
            last_sec = up;
            for (int i = 0; i < nnet; i++) if (NET[i]->live) ircnet_tick(&NET[i]->n);
        }
        if (zt_step(0) < 0) break;
        pass_end();
        dpy_flush();
    }
    say("leaving");
    for (int i = 0; i < nnet; i++) { net_stop(NET[i], "Zenith IRC"); wipe(NET[i]->pw, sizeof NET[i]->pw); }
    if (Z) {
        char v[24];
        snprintf(v, sizeof v, "%d %d", Z->w, Z->h);
        zx_setting_set("window", v);
    }
    zt_end();
    return 0;
}
