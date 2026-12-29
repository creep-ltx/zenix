/* SPDX-License-Identifier: GPL-2.0-only */
/* irc [-c FILE] [-n NICK] [-p PORT] [-t] [SERVER [#CHANNEL...]]: an IRC client for the terminal (DESIGN D58,
 * docs/man/irc.txt). The protocol and the windows are irc's core (net/irc/, shared with the PC tests); this file is
 * the screen (a title row, the window's lines, a status row, the input row; 80 columns first), the keys (configurable:
 * ~/.config/irc/keys in the format of files, show and modplay, display/keys.h), the connection (plain, or TLS through
 * /lib/tls/tlspipe, shared with mail, which carries the crypto library so that irc does not) and the reconnect. One
 * process, one loop: poll on the keys and the server, a tick a second for the clock, the keepalive and the reconnect. */
#include "socket.h"
#include "../net/irc/ircnet.h"
#include "../display/keys.h"

#define CONFMAX 8192
#define EDMAX 1000
#define HISTN 32

static struct irc S;
static int tty, quit;
/* the screen: libz's one layer (user/zscr.c: the buffered output, the size, SIGWINCH, the reverse lines) */
#define rows zscr_rows
#define cols zscr_cols
#define at(r) zscr_at(r, 1)

/* the connection: the shared code (net/irc/ircnet.c: the socket, the TLS helper, the paced queue, the timers and the
 * reconnect), zenith-irc's too (DESIGN D77 3) */
static struct ircnet N;

/* ---- the screen: row 1 the title, rows 2..rows-2 the window's lines, rows-1 the status, rows the input ---- */
#define TOP 2
#define BOT (rows - 2)
#define H (rows - 3)
#define IND 6                           /* "HH:MM " */
static int dirty_all, dirty_status, dirty_input;
static char ed[EDMAX + 1];
static struct zled E = { ed, 0, 0, EDMAX + 1 };    /* the input row: libz's line editor */
#define en E.n                          /* the input's bytes and the cursor (bytes) */
#define ep E.pos

static const char *kind_sgr(int k)
{
    static const char *const s[] = { "\033[36m", "", "", "\033[1;33m", "\033[35m", "\033[31m", "\033[32m", "\033[36m" };
    return k >= 0 && k <= IRC_K_EVENT ? s[k] : "";
}

static int width(void) { return cols - 1 - IND > 10 ? cols - 1 - IND : 10; }

/* the bytes of the next row from t (n bytes left): whole characters that fit, cut after a space when one is in the
 * row's last third (words are not split) */
static u32 chunk(const char *t, u32 n, int w)
{
    u32 k = zu8fit(t, n, w);
    if (!k && n) {
        int c;
        return (u32)zu8next(t, n, &c);
    }
    if (k < n && t[k] != ' ')
        for (u32 j = k; j > k * 2 / 3; j--)
            if (t[j - 1] == ' ')
                return j;
    return k;
}

/* the rows a line takes */
static int nrows(const struct irc_line *l)
{
    u32 n = (u32)strlen(l->text), off = 0;
    int r = 0, w = width();
    do {
        off += chunk(l->text + off, n - off, w);
        r++;
    } while (off < n);
    return r;
}

/* row r (0-based) of line l at the cursor, then the rest of the row cleared */
static void draw_row(const struct irc_line *l, int r)
{
    const char *t = l->text;
    u32 n = (u32)strlen(t), off = 0, k = 0;
    int w = width();
    for (int i = 0; i <= r; i++) {
        k = chunk(t + off, n - off, w);
        if (i < r) off += k;
    }
    if (r == 0) {
        u32 t = zlocal(l->t);
        oprintf("%02u:%02u ", t / 3600 % 24, t / 60 % 60);
    } else
        oputs("      ");
    oputs(kind_sgr(l->kind));
    if (r == 0 && l->nick && l->nick <= k) {          /* the nick in a colour of its own */
        u32 h = 0;
        for (u32 i = 1; i + 1 < l->nick; i++) h = h * 31 + (unsigned char)t[i];
        if (l->kind == IRC_K_OWN) oputs("\033[1m");
        else if (l->kind == IRC_K_MSG) oprintf("\033[%um", 31 + h % 6);
        oputn(t, l->nick);
        oputs("\033[m");
        oputs(kind_sgr(l->kind));
        oputn(t + l->nick, (u32)(k - l->nick));
    } else
        oputn(t + off, (u32)k);
    oputs("\033[m\033[K");
}

static const struct irc_line *line_at(const struct irc_win *w, int i)   /* i: 0 the newest */
{
    return i < w->n ? w->ring[(w->head + w->cap - 1 - i) % w->cap] : 0;
}

static void draw_title(void)
{
    struct irc_win *w = S.w[S.cur];
    char b[300];
    snprintf(b, sizeof b, " %s%s%s", S.cur ? w->name : "irc " IRC_VERSION, w->topic ? ": " : "",
             w->topic ? w->topic : S.cur ? "" : "  /help: the commands");
    zscr_bar(1, b);
}

static void draw_text(void)
{
    struct irc_win *w = S.w[S.cur];
    int row = BOT, i = w->scroll;
    while (row >= TOP) {
        const struct irc_line *l = line_at(w, i++);
        if (!l) {
            for (; row >= TOP; row--) { at(row); oputs("\033[K"); }
            break;
        }
        for (int r = nrows(l) - 1; r >= 0 && row >= TOP; r--, row--) {
            at(row);
            draw_row(l, r);
        }
    }
}

static void draw_status(void)
{
    char b[300];
    int o;
    u32 t = zlocal(sys_time());
    struct irc_win *w = S.w[S.cur];
    o = snprintf(b, sizeof b, " %02u:%02u  %s  [%d:%s]", t / 3600 % 24, t / 60 % 60, S.me, S.cur + 1,
                 S.cur ? w->name : "status");
    if (w->kind == IRC_W_CHAN)
        o += snprintf(b + o, sizeof b - (u32)o, " %d nicks", w->nn);
    if (w->scroll)
        o += snprintf(b + o, sizeof b - (u32)o, "  -more-");
    if (N.state == IRCN_WAIT)
        o += snprintf(b + o, sizeof b - (u32)o, "  (again in %d s)", (int)(N.retry_at - sys_uptime()));
    else if (N.state == IRCN_CONNECTING || N.state == IRCN_TLS)
        o += snprintf(b + o, sizeof b - (u32)o, "  (connecting)");
    else if (N.state == IRCN_OFF)
        o += snprintf(b + o, sizeof b - (u32)o, "  (not connected)");
    else if (S.lag > 1)
        o += snprintf(b + o, sizeof b - (u32)o, "  lag %d s", S.lag);
    int first = 1;
    for (int i = 0; i < S.nw && o < (int)sizeof b - 8; i++)
        if (S.w[i]->act) {
            o += snprintf(b + o, sizeof b - (u32)o, "%s%d%s", first ? "  act: " : ",", i + 1,
                          S.w[i]->act == IRC_ACT_HI ? "!" : S.w[i]->act == IRC_ACT_MSG ? "+" : "");
            first = 0;
        }
    zscr_bar(rows - 1, b);              /* the status line, above the input row */
}

static void draw_input(void)
{
    char p[IRC_NAMEMAX + 4];
    snprintf(p, sizeof p, "[%s] ", S.cur ? S.w[S.cur]->name : "status");
    zled_show(&E, rows, 1, cols - 1, p);    /* libz's line editor's row: the part around the cursor */
}

static void redraw(void)
{
    zscr_size();
    if (rows < 6) rows = 6;
    oprintf("\033[%d;%dr", TOP, BOT);
    draw_title();
    draw_text();
    dirty_status = dirty_input = 1;
    dirty_all = 0;
}

/* the core added a line: drawn at once at the bottom when its window is shown and not scrolled back */
static void shown(void *u, int w, const struct irc_line *l)
{
    (void)u;
    if (w < 0) {
        dirty_all = 1;
        return;
    }
    if (l->kind == IRC_K_HI && S.c.bell && tty)
        oputs("\007");
    dirty_status = 1;
    if (w != S.cur || S.w[w]->scroll || dirty_all || !tty)
        return;
    for (int r = 0, n = nrows(l); r < n; r++) {
        at(BOT);
        oputs("\n\r");
        draw_row(l, r);
    }
    dirty_input = 1;
}

/* ---- the keys ---- */
enum { A_NONE, A_SEND, A_BS, A_DEL, A_LEFT, A_RIGHT, A_HOME, A_END, A_KSTART, A_KEND, A_KWORD, A_HUP, A_HDOWN,
       A_COMPLETE, A_PGUP, A_PGDN, A_LUP, A_LDOWN, A_NEXT, A_PREV, A_WINDOW, A_ACTIVE, A_REDRAW, A_QUIT, A_N };
static const char *const aname[A_N] = { "none", "send", "backspace", "delete", "left", "right", "home", "end",
    "kill_start", "kill_end", "kill_word", "history_up", "history_down", "complete", "page_up", "page_down",
    "line_up", "line_down", "next_window", "prev_window", "window", "active_window", "redraw", "quit" };
static const char defkeys[] =
    "# irc's keys (docs/man/irc.txt): KEY ACTION [ARGUMENT], a key a line; <Name> for <Up> <Down> <Left> <Right>\n"
    "# <S-Up> <C-Up> ... <Return> <Esc> <Tab> <Space> <BS> <Del> <F1>..<F10> <C-x>; \"KEY none\" takes a key away.\n"
    "# Backspace sends <Del> on Zenix's console; the Del key acts as <C-d>, Home and End as <C-a> and <C-e>,\n"
    "# PageUp and PageDown as <S-Up> and <S-Down>.\n"
    "<Return> send\n<Del> backspace\n<BS> backspace\n<C-d> delete\n<Left> left\n<C-b> left\n<Right> right\n"
    "<C-f> right\n<C-a> home\n<C-e> end\n<C-u> kill_start\n<C-k> kill_end\n<C-w> kill_word\n<Up> history_up\n"
    "<Down> history_down\n<Tab> complete\n<S-Up> page_up\n<S-Down> page_down\n<C-Up> line_up\n<C-Down> line_down\n"
    "<C-n> next_window\n<C-p> prev_window\n<S-Right> next_window\n<S-Left> prev_window\n<C-x> active_window\n"
    "<F1> window 1\n<F2> window 2\n<F3> window 3\n<F4> window 4\n<F5> window 5\n<F6> window 6\n<F7> window 7\n"
    "<F8> window 8\n<F9> window 9\n<F10> window 10\n<C-l> redraw\n";
static struct kbind kb[80];
static struct keyset ks = { aname, A_N, kb, 0, 80, "" };

static int getb(int ms)
{
    unsigned char c;
    struct pollfd pf = { 0, POLLIN, 0 };
    if (poll(&pf, 1, ms) <= 0 || sys_read(0, &c, 1) != 1) return -1;
    return c;
}

static int read_key(void) { return keys_tty(0); }   /* the shared reader (display/lib/keys.c) */

/* ---- the input line: editing, history, nick completion ---- */
static char *hist[HISTN];
static int nh, hpos = -1;
static char comp_pre[IRC_NAMEMAX];
static int comp_n = -1, comp_start, comp_len;

#define ed_set(t) zled_set(&E, t)
static void ed_insert(const char *t, int n)
{
    if (zled_insert(&E, t, n) < 0)
        oputs("\007");
}
#define ed_cut(from, to) zled_cut(&E, from, to)


static void complete(void)
{
    if (comp_n < 0) {                   /* a new completion: the word before the cursor */
        int s = ep;
        while (s > 0 && ed[s - 1] != ' ') s--;
        if (ep - s <= 0 || ep - s >= (int)sizeof comp_pre) return;
        memcpy(comp_pre, ed + s, (u32)(ep - s));
        comp_pre[ep - s] = 0;
        comp_start = s;
        comp_len = ep - s;
        comp_n = 0;
    } else
        comp_n++;
    const char *m = irc_nick_match(&S, S.cur, comp_pre, (int)strlen(comp_pre), comp_n);
    if (!m && comp_n) {
        comp_n = 0;                     /* round again */
        m = irc_nick_match(&S, S.cur, comp_pre, (int)strlen(comp_pre), 0);
    }
    if (!m) { comp_n = -1; oputs("\007"); return; }
    char t[IRC_NAMEMAX + 3];
    snprintf(t, sizeof t, "%s%s", m, comp_start == 0 ? ": " : " ");
    ed_cut(comp_start, comp_start + comp_len);
    ed_insert(t, (int)strlen(t));
    comp_len = (int)strlen(t);
}

static void scroll_by(int d)
{
    struct irc_win *w = S.w[S.cur];
    int s = w->scroll + d;
    if (s > w->n - 1) s = w->n - 1;
    if (s < 0) s = 0;
    if (s != w->scroll) {
        w->scroll = s;
        draw_text();
        dirty_status = 1;
    }
}

static void submit(void)
{
    if (!en) return;
    if (!nh || strcmp(hist[(nh - 1) % HISTN], ed)) {
        char *c = strdup(ed);
        if (c) {
            free(hist[nh % HISTN]);
            hist[nh % HISTN] = c;
            nh++;
        }
    }
    hpos = -1;
    char *t = strdup(ed);
    ed_set("");
    if (!t) return;
    S.w[S.cur]->scroll = 0;
    S.now = sys_time();
    irc_command(&S, t);
    free(t);
}

static void act(int a, const char *arg)
{
    if (a != A_COMPLETE) comp_n = -1;
    switch (a) {
    case A_SEND: submit(); break;
    case A_BS: zled_key(&E, 127); break;
    case A_DEL: if (en) zled_key(&E, 4); break;
    case A_LEFT: zled_key(&E, ZK_LEFT); break;
    case A_RIGHT: zled_key(&E, ZK_RIGHT); break;
    case A_HOME: zled_key(&E, 1); break;
    case A_END: zled_key(&E, 5); break;
    case A_KSTART: zled_key(&E, 21); break;
    case A_KEND: zled_key(&E, 11); break;
    case A_KWORD: zled_key(&E, 23); break;
    case A_HUP: case A_HDOWN: {
        int lo = nh > HISTN ? nh - HISTN : 0;
        if (a == A_HUP) hpos = hpos < 0 ? nh - 1 : hpos > lo ? hpos - 1 : hpos;
        else hpos = hpos < 0 ? -1 : hpos + 1 < nh ? hpos + 1 : -1;
        ed_set(hpos >= 0 && hpos >= lo ? hist[hpos % HISTN] : "");
        break;
    }
    case A_COMPLETE: complete(); break;
    case A_PGUP: scroll_by(H - 2); break;
    case A_PGDN: scroll_by(-(H - 2)); break;
    case A_LUP: scroll_by(1); break;
    case A_LDOWN: scroll_by(-1); break;
    case A_NEXT: irc_select(&S, (S.cur + 1) % S.nw); break;
    case A_PREV: irc_select(&S, (S.cur + S.nw - 1) % S.nw); break;
    case A_WINDOW: { int n = atoi(arg); if (n >= 1 && n <= S.nw) irc_select(&S, n - 1); break; }
    case A_ACTIVE: {                    /* the next window with something new, highlights first */
        int best = -1;
        for (int k = 1; k < S.nw; k++) {
            int i = (S.cur + k) % S.nw;
            if (S.w[i]->act && (best < 0 || S.w[i]->act > S.w[best]->act)) best = i;
        }
        if (best >= 0) irc_select(&S, best);
        break;
    }
    case A_REDRAW: dirty_all = 1; break;
    case A_QUIT: irc_command(&S, "/quit"); break;
    }
    dirty_input = 1;
}

static void keys_in(void)
{
    int k = read_key();
    if (k < 0) { quit = 1; return; }
    if (k & 0x10000) {                  /* text: a whole UTF-8 character */
        char t[4];
        int n = 1, need = (k & 0xE0) == 0xC0 ? 2 : (k & 0xF0) == 0xE0 ? 3 : (k & 0xF8) == 0xF0 ? 4 : 1;
        t[0] = (char)k;
        while (n < need) { int b = getb(30); if (b < 0 || (b & 0xC0) != 0x80) break; t[n++] = (char)b; }
        char c[8];                      /* a whole, valid character, not a C1 control: else nothing */
        if (n != need || need == 1 || irc_utf8(t, n, c, sizeof c) != n || memcmp(c, t, (u32)n)) return;
        comp_n = -1;
        ed_insert(t, n);
        dirty_input = 1;
        return;
    }
    int k2 = 0;
    if (k == KM_WUP || k == KM_WDOWN) { scroll_by(k == KM_WUP ? 3 : -3); return; }
    if (keys_prefix(&ks, k)) {
        struct pollfd pf = { 0, POLLIN, 0 };
        if (poll(&pf, 1, 2000) <= 0 || (k2 = read_key()) < 0) return;
    }
    const struct kbind *b = keys_find(&ks, k, k2);
    if (b && b->act) { act(b->act, b->arg); return; }
    if (k >= 32 && k < 127) {
        char c = (char)k;
        comp_n = -1;
        ed_insert(&c, 1);
        dirty_input = 1;
    }
}

/* ---- the settings ---- */
static const char defconf[] =
    "# irc's settings (docs/man/irc.txt): a setting and its value a line; # a comment.\n"
    "# server irc.libera.chat\n# port 6697\n# tls on\n# nick yournick\n# user yourname\n# realname Your Name\n"
    "# password the server's password\n# sasl ACCOUNT PASSWORD\n# autojoin #channel #another\n"
    "# highlight word another\n# charset utf-8\n# quit Bye\n# scrollback 300\n# reconnect on\n# bell on\n";

static char *conf_read(const char *path, int must, char *msg, int mn)
{
    int fd = sys_open(path, O_RDONLY);
    struct ustat st;
    char *t;
    if (fd < 0) {
        if (must) { snprintf(msg, (u32)mn, "%s: %s", path, zstrerror(fd) ? zstrerror(fd) : "cannot open"); return 0; }
        return strdup("");
    }
    if (sys_fstat(fd, &st) < 0 || !(t = zslurpfd(fd, CONFMAX, 0))) {   /* the file checked below is the one read */
        snprintf(msg, (u32)mn, "%s: %s", path, zwhy("cannot read"));
        sys_close(fd);
        return 0;
    }
    if ((st.mode & 077) && (!strncmp(t, "password", 8) || !strncmp(t, "sasl", 4) || strstr(t, "\npassword") ||
                            strstr(t, "\nsasl")))
        dprintf(2, "irc: %s holds a password and others may read it: chmod 600 %s\n", path, path);
    sys_close(fd);
    return t;
}

static const char USAGE[] = "usage: irc [-c FILE] [-n NICK] [-p PORT] [-t] [SERVER [#CHANNEL...]]\n       irc -K\n";
static void usage(void)
{
    zusage(USAGE);
}


int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    const char *cfile = 0, *onick = 0, *oserver = 0;
    int oport = 0, otls = 0, i;
    char msg[160], path[ZPATH_MAX];
    for (i = 1; i < argc && argv[i][0] == '-'; i++) {
        const char *o = argv[i];
        if (!strcmp(o, "-K")) { sys_write(1, defkeys, sizeof defkeys - 1); return 0; }
        else if (!strcmp(o, "-t")) otls = 1;
        else if (!strcmp(o, "-c") && i + 1 < argc) cfile = argv[++i];
        else if (!strcmp(o, "-n") && i + 1 < argc) onick = argv[++i];
        else if (!strcmp(o, "-p") && i + 1 < argc) { oport = atoi(argv[++i]); if (oport <= 0 || oport > 65535) usage(); }
        else if (!strcmp(o, "--")) { i++; break; }
        else zbadopt(o, USAGE);
    }
    if (i < argc) oserver = argv[i++];
    const char *home = getenv("HOME");
    if (!cfile && home && strlen(home) < 200) {
        snprintf(path, sizeof path, "%s/.config/irc/config", home);
        cfile = path;
        struct ustat st;
        if (sys_stat(path, &st) < 0) {  /* none: a commented one to fill in, readable by its owner only */
            char d[ZPATH_MAX];
            snprintf(d, sizeof d, "%s/.config", home);
            sys_mkdir(d);
            strcat(d, "/irc");
            sys_mkdir(d);
            int fd = sys_open(path, O_WRONLY | O_CREAT | O_TRUNC);
            if (fd >= 0) {
                sys_write(fd, defconf, sizeof defconf - 1);
                sys_close(fd);
                sys_chmod(path, 0600);
            }
        }
    }
    char *text = cfile ? conf_read(cfile, cfile != path, msg, sizeof msg) : strdup("");
    if (!text) { dprintf(2, "irc: %s\n", msg); return 1; }
    if (irc_config(&S, text, msg, sizeof msg) < 0) { dprintf(2, "irc: %s: %s\n", cfile, msg); return 2; }
    if (oserver) { S.c.server = (char *)oserver; S.c.port = 0; S.c.tls = 0; }
    if (otls) S.c.tls = 1;
    if (oport) S.c.port = oport;
    if (onick) S.c.nick = (char *)onick;
    if (oserver && i < argc) {          /* the channels on the command line instead of autojoin */
        S.c.nautojoin = 0;
        for (; i < argc && S.c.nautojoin < IRC_WORDS; i++) S.c.autojoin[S.c.nautojoin++] = argv[i];
    }
    if (!S.c.server) {
        dprintf(2, "irc: no server: irc SERVER, or \"server NAME\" in %s\n", cfile ? cfile : "~/.config/irc/config");
        return 2;
    }
    if (!onick && (!S.c.nick || !*S.c.nick)) {
        const char *u = getenv("USER");
        if (u && *u) S.c.nick = (char *)u;
    }
    ircnet_init(&N, &S);
    S.shown = shown;
    S.now = sys_time();
    irc_init(&S);
    keys_load(&ks, defkeys, sizeof defkeys - 1, "irc");
    tty = sys_isatty(0) && sys_isatty(1);
    if (!tty) { dprintf(2, "irc: the keys and the screen must be a terminal\n"); return 2; }
    signal(SIGPIPE, SIG_IGN);
    zscr_init();
    sys_ttymode(TTY_RAW | TTY_NOSIG);
    zscr_second(1);
    oputs("\033[?1006h");               /* the wheel as itself, not as Up and Down (D135) */
    oputs("\033[2J");
    redraw();
    if (ks.bad[0]) irc_print(&S, 0, IRC_K_ERR, "-!- %s", ks.bad);
    irc_print(&S, 0, IRC_K_INFO, "-!- irc " IRC_VERSION ": /help for the commands; F1-F10 or Ctrl-N/Ctrl-P for the windows");
    snprintf(N.host, sizeof N.host, "%s", S.c.server);
    N.port = S.c.port;
    N.tls = S.c.tls;
    ircnet_open(&N);
    u32 last_sec = 0;
    while (!quit) {
        u32 up = sys_uptime();
        S.now = sys_time();
        if (S.want == IRC_WANT_QUIT) {  /* the QUIT out first (the server ends the connection) */
            S.want = 0;
            quit = 2;
            N.stop = 1;
            ircnet_flush(&N, 300);
            break;
        }
        if (S.want == IRC_WANT_CONNECT) {
            S.want = 0;
            ircnet_to(&N, S.want_host, S.want_port, S.want_tls);
        }
        S.want = 0;
        ircnet_tick(&N);
        if (zscr_resized()) { oputs("\033[2J"); dirty_all = 1; }
        if (up != last_sec) { last_sec = up; if (S.now % 60 == 0 || N.state == IRCN_WAIT) dirty_status = 1; }
        if (dirty_all) redraw();
        if (dirty_status) { draw_title(); draw_status(); dirty_status = 0; dirty_input = 1; }
        if (dirty_input) { draw_input(); dirty_input = 0; }
        oflush();
        struct pollfd p[4];
        int n = 0;
        p[n].fd = 0; p[n].events = POLLIN; p[n++].revents = 0;
        int wait = ircnet_poll(&N, p, &n);
        if (poll(p, (u32)n, wait * 10) < 0) continue;
        ircnet_ready(&N, p);
        if (p[0].revents) keys_in();
    }
    S.now = sys_time();
    N.stop = 1;
    if (N.state != IRCN_OFF) ircnet_close(&N, 0);
    oputs("\033[?1006l\033[r\033[2J\033[H");
    zscr_second(0);
    oflush();
    sys_ttymode(0);
    if (quit == 2) dprintf(1, "irc: %s\n", S.quit);
    irc_free(&S);
    return 0;
}
