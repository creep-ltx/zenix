/* SPDX-License-Identifier: GPL-2.0-only */
/* term, the terminal window of Zenix Desktop (DESIGN D38 5 and step 6, docs/man/term.txt): a window of 80 columns
 * (24 rows at first; resized in whole cells, the consoles' size: 7 x 7 or 8 x 8, D133) over a pseudo-terminal running the user's shell, or the command after
 * -e. What the program writes goes through the console's own escape parser and cell model (model.c: the kernel's
 * term.c built here unchanged) and is drawn through libdisplay, a run of cells in one colour as one text order; the
 * keys the window gets go to the pty as the console's keyboard sends them (the arrows as ESC [ A, or ESC O A in
 * cursor-key mode). The 16 ANSI colours are the screen's nearest pens. Closing the window hangs the pty up. */
#include "libz.h"
#include "../display.h"
#include "model.h"
#include "tio.h"
#include "../keys.h"

static struct dpyfont F;                /* the cells' font */
static int cw = 8, ch = 8;              /* a cell's pixels */
static int win, m = -1, rows = 24, cols = 80, pen_of[16], bell_due;
/* the keys for the program: the master does not wait (a program that does not read its input never stops this
 * window); what does not fit waits here, and past it keys are dropped and the bell says so */
static char pend[512];
static int npend;
/* a key's echo is shown at once (D125: it waited up to PRESENT ticks behind the jump scroll's timer, 3 frames
 * against Workbench's 1): the tick a key went to the program; the first small output after it is its echo */
static unsigned key_at;
static int key_out;
static void to_pty(const char *s, int n)
{
    if (npend + n > (int)sizeof pend) {
        bell_due = 1;
        return;
    }
    memcpy(pend + npend, s, (u32)n);
    npend += n;
}
static void to_pty_c(const char *s, int n) { to_pty(s, n); }
static void pend_flush(void)
{
    if (!npend || m < 0)
        return;
    int r = sys_write(m, pend, (u32)npend);
    if (r > 0) {
        memmove(pend, pend + r, (u32)(npend - r));
        npend -= r;
    }
}
static u32 pal[16];

/* ---- the model's calls ---- */
void *m_alloc(unsigned n) { return malloc(n); }
void m_free(void *p) { free(p); }
void m_bell(void) { bell_due = 1; }
static void to_pty(const char *s, int n);
void m_answer(int tab, const char *s) { (void)tab; to_pty(s, (int)strlen(s)); }
void m_panic(const char *why) { dprintf(2, "term: %s\n", why); sys_exit(1); }

static struct { int row, col, n, attr, colour, len; char b[256]; } run = { -1, 0, 0, 0, 0, 0, "" };
static void run_flush(void)
{
    if (run.n) {
        int at = run.attr, fg = pen_of[run.colour & 15], bg = pen_of[run.colour >> 4 & 15];
        int ta = (at & 4 ? TA_BOLD : 0) | (at & 2 ? TA_UNDER : 0) | (at & 1 ? TA_INV : 0);
        int y = run.row * ch, sb = 0, sc = 0, cell = 0;     /* the text so far: its first byte and cell */
        for (int i = 0; i <= run.len; ) {
            int k = i;                  /* a run of 6 or more blanks (no underline) is a fill, not 6 glyphs */
            while (k < run.len && run.b[k] == ' ') k++;
            if (!(ta & TA_UNDER) && k - i >= 6) {
                if (i > sb)
                    dpy_textf(win, &F, (run.col + sc) * cw, y, fg, bg, ta, run.b + sb, i - sb);
                dpy_fill(win, (run.col + cell) * cw, y, (k - i) * cw, ch, ta & TA_INV ? fg : bg);
                cell += k - i;
                i = sb = k;
                sc = cell;
                continue;
            }
            if (i == run.len)
                break;
            for (i = k > i ? k : i + 1; i < run.len && ((unsigned char)run.b[i] & 0xC0) == 0x80; i++)
                ;                       /* the cell's other bytes */
            cell = sc;                  /* cells from sb to i */
            for (int j = sb; j < i; j++)
                if (((unsigned char)run.b[j] & 0xC0) != 0x80) cell++;
        }
        if (run.len > sb)
            dpy_textf(win, &F, (run.col + sc) * cw, y, fg, bg, ta, run.b + sb, run.len - sb);
    }
    run.n = run.len = 0;
    run.row = -1;
}
/* What the model changes is not drawn at once: each row keeps the columns that changed (d0..d1) and a scroll of the
 * whole screen is counted (pscroll), so a burst of output is shown as one copy and the rows it left, at most every
 * PRESENT ticks while it streams (xterm's jump scroll), and a key's echo as the cells it changed, at once (ECHO_TICKS). */
#define PRESENT 4
#define ECHO_TICKS 10                   /* output this soon after a key, and small, is its echo: shown at once */
#define ECHO_MAX 256
#define MAXR 128                        /* the model's most rows (kernel.h TROWS_MAX) */
static unsigned char d0[MAXR], d1[MAXR];
static int pscroll, live, nshown, cost;
static unsigned last_shown;
static int gap(void)                    /* a quarter of the time drawing at most, never still for 0.4 s */
{
    return PRESENT > 3 * cost ? PRESENT : 3 * cost > 40 ? 40 : 3 * cost;
}
static void dirty(int row, int x0, int x1)
{
    if (x1 > cols) x1 = cols;
    if (row < 0 || row >= rows || x0 >= x1) return;
    if (d1[row] == 0) { d0[row] = (unsigned char)x0; d1[row] = (unsigned char)x1; return; }
    if (x0 < d0[row]) d0[row] = (unsigned char)x0;
    if (x1 > d1[row]) d1[row] = (unsigned char)x1;
}
static void exposed(const struct dpyev *e)     /* the cells it names */
{
    for (int r = e->y / ch; r <= (e->y + e->h - 1) / ch; r++)
        dirty(r, e->x / cw, (e->x + e->w + cw - 1) / cw);
}
static int any_dirty(void)
{
    for (int r = 0; r < rows; r++)
        if (d1[r]) return 1;
    return pscroll != 0;
}
static void present(void)
{
    unsigned t0 = sys_ticks();
    last_shown = t0;                    /* (also when nothing is shown: under load, as several terminals streaming at
                                         * once, a showing at every gap made term much slower, D125; a key's echo is
                                         * shown at once by its own rule) */
    if (!any_dirty())
        return;
    nshown++;
    live = 1;
    if (m_back()) {                     /* the scrollback is shown: all of it again */
        m_draw_cells(0, 0, cols);
        pscroll = 0;
        memset(d1, 0, sizeof d1);
    }
    if (pscroll)                        /* the scroll: one copy of what stays */
        dpy_copy(win, 0, pscroll * ch, cols * cw, (rows - pscroll) * ch, 0, 0);
    pscroll = 0;
    for (int r = 0; r < rows; r++)
        if (d1[r]) {
            m_draw_cells(r, d0[r], d1[r]);
            d1[r] = 0;
        }
    run_flush();
    live = 0;
    dpy_flush();
    cost = (int)(sys_ticks() - t0);     /* the server's answer comes when it has drawn (the copy's blit started) */
}
void m_cell(int row, int col, unsigned v, int attr, int colour)
{
    if (!live) {
        dirty(row, col, col + 1);
        return;
    }
    if (row != run.row || col != run.col + run.n || attr != run.attr || colour != run.colour || run.len > 240)
        run_flush();
    if (!run.n) {
        run.row = row;
        run.col = col;
        run.attr = attr;
        run.colour = colour;
    }
    if (v < 0x80)
        run.b[run.len++] = (char)(v < 32 ? ' ' : v);
    else if (v < 0x800) {
        run.b[run.len++] = (char)(0xC0 | v >> 6);
        run.b[run.len++] = (char)(0x80 | (v & 0x3F));
    } else {
        run.b[run.len++] = (char)(0xE0 | v >> 12);
        run.b[run.len++] = (char)(0x80 | (v >> 6 & 0x3F));
        run.b[run.len++] = (char)(0x80 | (v & 0x3F));
    }
    run.n++;
}
void m_fill(int row, int n, int colour)
{
    if (live) {                         /* the scrollback's redraw */
        run_flush();
        dpy_fill(win, 0, row * ch, cols * cw, n * ch, pen_of[colour >> 4 & 15]);
        return;
    }
    for (int r = row; r < row + n; r++)
        dirty(r, 0, cols);
}
void m_move(int dst, int src, int n)
{
    if (dst == 0 && src == 1 && n == rows - 1) {    /* the whole screen up a line: counted, the rows' marks with it */
        if (++pscroll >= rows) {
            pscroll = 0;
            for (int r = 0; r < rows; r++) dirty(r, 0, cols);
            return;
        }
        memmove(d0, d0 + 1, (u32)(rows - 1));
        memmove(d1, d1 + 1, (u32)(rows - 1));
        d1[rows - 1] = 0;
        return;
    }
    if (!any_dirty()) {                 /* a region's move on a screen that is up to date: one copy now */
        dpy_copy(win, 0, src * ch, cols * cw, n * ch, 0, dst * ch);
        return;
    }
    for (int r = dst; r < dst + n; r++) /* else its rows drawn from the model at the next showing */
        dirty(r, 0, cols);
}

/* the console's 16 colours (kernel/gfx.c) as the screen's nearest pens (D38 5) */
static const unsigned short ansi[16] = { 0x000, 0xC22, 0x2B2, 0xBB2, 0x45E, 0xB3B, 0x2BB, 0xBBB,
                                         0x666, 0xF66, 0x6F6, 0xFF6, 0x88F, 0xF7F, 0x6FF, 0xFFF };
static void colours(void)
{
    unsigned short p[16];
    memset(p, 0, sizeof p);
    int depth = dpy_palette(p, 16), n = depth > 0 && depth <= 4 ? 1 << depth : 8;
    for (int i = 0; i < 16; i++) {
        int best = 0;
        u32 bd = ~0u;
        for (int k = 0; k < n; k++) {
            int dr = (ansi[i] >> 8) - (p[k] >> 8), dg = (ansi[i] >> 4 & 15) - (p[k] >> 4 & 15), db = (ansi[i] & 15) - (p[k] & 15);
            u32 d = (u32)(dr * dr * 3 + dg * dg * 4 + db * db * 2);
            if (d < bd) { bd = d; best = k; }
        }
        pen_of[i] = best;
        pal[i] = p[i];
    }
}

/* ---- keys, as kernel/kbd.c sends them to a raw-mode program (tio.c) ---- */
static void key(const struct dpyev *e)
{
    int c = e->code, d = keys_wheel(e);
    if (d) {                            /* (D135) the scrollback; a full-screen program gets the arrows */
        if (!m_second()) { m_scrollback(-d); dpy_flush(); return; }
        for (; d; d += d < 0 ? 1 : -1)
            to_pty(m_ckm() ? d < 0 ? "\33OA" : "\33OB" : d < 0 ? "\33[A" : "\33[B", 3);
        return;
    }
    if (!(c & 0x80) && (c == 0x4C || c == 0x4D) && (e->qual & (GQ_LSHIFT | GQ_RSHIFT))) {
        m_scrollback(c == 0x4C ? 1 : -1);   /* Shift+Up/Down: the scrollback, a line (the console's Amiga+Up) */
        dpy_flush();
        return;
    }
    char s[16];
    int n = tio_key(e, m_ckm(), s);
    if (n) {
        to_pty(s, n);
        key_at = sys_ticks();
        key_out = 1;
    }
}

static void resize(int w, int h)
{
    int r = h / ch, c = w / cw;
    if (c > tcols) c = tcols;
    if (r > MAXR) r = MAXR;
    if (r < 4 || c < 20 || (r == rows && c == cols))
        return;
    present();
    if (m_rows(r) < 0)
        return;                         /* (no memory for the new grids: the old size stays) */
    rows = r;
    cols = c;
    m_setcols(cols);
    struct winsize ws = { (unsigned short)rows, (unsigned short)cols, 0, 0 };
    ioctl(m, TIOCSWINSZ, &ws);          /* the program on the pty gets SIGWINCH */
    for (int k = 0; k < rows; k++)
        dirty(k, 0, cols);
}

static int quit_menu_new;
static void menu(const struct dpyev *e)
{
    if (e->code == 0 && e->arg == 0)
        quit_menu_new = 1;              /* Window: New terminal */
    else if (e->code == 0 && e->arg == 1)
        quit_menu_new = 2;              /* Window: Close */
}

static const char USAGE[] = "usage: term [-H] [-r ROWS] [-c COLUMNS] [-p X,Y] [-t TITLE] [-m | -e COMMAND [ARGUMENTS]]\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    char **cmd = 0;
    const char *title = 0;
    int px = -1, py = -1, hold = 0, given = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-e") && i + 1 < argc) { cmd = &argv[i + 1]; break; }
        if (!strcmp(argv[i], "-H")) { hold = 1; continue; }
        if (!strcmp(argv[i], "-m")) { given = 1; continue; }    /* descriptor 0: a pty's master already open (D57 19.3) */
        if (!strcmp(argv[i], "-t") && i + 1 < argc) { title = argv[++i]; continue; }
        if (!strcmp(argv[i], "-r") && i + 1 < argc) { rows = atoi(argv[++i]); continue; }
        if (!strcmp(argv[i], "-c") && i + 1 < argc) { cols = atoi(argv[++i]); continue; }
        if (!strcmp(argv[i], "-p") && i + 1 < argc && strchr(argv[i + 1], ',')) {
            px = atoi(argv[++i]); py = atoi(strchr(argv[i], ',') + 1);
            if (px < 0 || py < 0) px = py = -1;
            continue;
        }
        if (argv[i][0] == '-') zbadopt(argv[i], USAGE);
        zusage(USAGE);
    }
    if (cols < 20) cols = 20;
    int r = dpy_open("term");
    if (r < 0) {
        dprintf(2, "term: the display: %s\n", zstrerror(r) ? zstrerror(r) : "not reachable");
        return 1;
    }
    if (dpy_font(DPYF_CELL, &F) == 0 && F.xsize && F.height)    /* (else the 8 x 8's: dpy_font) */
        cw = F.xsize, ch = F.height;
    tcols = 640 / cw;                   /* before the first write: 80, or 91 of 7 x 7 */
    if (cols > tcols) cols = tcols;
    /* rows: as many as the screen holds with a frame and the bar (29 on PAL's 256 lines, 22 on NTSC's 200; of 7 x 7
     * 33 and 25), at most the model's */
    int maxr = (dpy_h - 24) / ch;
    if (maxr > MAXR) maxr = MAXR;
    if (maxr < 4) maxr = 4;
    if (rows < 4) rows = 4;
    if (rows > maxr) rows = maxr;
    int s = -1;
    struct winsize ws = { (unsigned short)rows, (unsigned short)cols, 0, 0 };
    if (given) {                        /* -m: the program that opened the pty shows it here (an Amiga guest's CON:
                                         * window, D57 19.3); a group of our own: its shell's Ctrl-C is not ours */
        m = 0;
        sys_setpgid(0, 0);
        /* (opened O_NONBLOCK by that program, as posix_openpt below; ptsname: a master) */
        if (!sys_isatty(m) || !ptsname(m)) {
            dprintf(2, "term: -m: descriptor 0 is no pseudo-terminal's master\n");
            return 1;
        }
    } else {
        m = posix_openpt(O_RDWR | O_NONBLOCK);
        if (m >= 0 && ptsname(m))
            s = sys_open(ptsname(m), O_RDWR);
        if (m < 0 || s < 0) {
            dprintf(2, "term: no pseudo-terminal: %s\n", zwhy("all in use"));
            return 1;
        }
    }
    ioctl(m, TIOCSWINSZ, &ws);
    char path[ZPATH_MAX];
    const char *sh = getenv("SHELL");
    char *shv[2] = { (char *)(sh && *sh ? sh : "/bin/sh"), 0 };
    char **av = cmd ? cmd : shv;
    if (!given && !path_find(av[0], path, sizeof path)) {
        dprintf(2, "term: %s: not found\n", av[0]);
        return 1;
    }
    struct dpywin d;
    memset(&d, 0, sizeof d);
    d.kind = WK_NORMAL;
    d.flags = WF_DROP;                  /* (D70 stage 9: paths dropped on it are typed; a classic server ignores it) */
    d.x = (short)px;                    /* -1: the window manager's choice */
    d.y = (short)py;
    d.w = (unsigned short)(cols * cw);
    d.h = (unsigned short)(rows * ch);
    d.minw = (unsigned short)(20 * cw); /* 20 to 80 (91) columns, 4 to maxr rows */
    d.maxw = (unsigned short)(tcols * cw);
    d.minh = (unsigned short)(4 * ch);
    d.maxh = (unsigned short)(maxr * ch);
    d.stepw = (unsigned short)cw;
    d.steph = (unsigned short)ch;
    const char *b = strrchr(av[0], '/');
    strncpy(d.title, title ? title : b ? b + 1 : av[0], DPY_TITLE - 1);
    win = dpy_newwin(&d);
    if (win < 0) {
        dprintf(2, "term: no window: %d\n", win);
        return 1;
    }
    static const char menus[] = "Window\tNew terminal\tClose";
    dpy_menu(win, menus, sizeof menus - 1);
    colours();
    m_rows(rows);
    m_setcols(cols);
    m_write("\033[H\033[2J", 7);
    present();
    /* the size the window manager gives before the program starts: zdesk keeps a window inside the screen, so 80
     * columns and a frame become 78 or 79; a program that read 80 and drew 80 into them before its first SIGWINCH
     * wrapped its line ends into the next rows (ctop's stray digits, "ru40ing", 2026-11-05).
     * Up to half a second for the window to be shown (without a manager it is shown as asked) */
    for (unsigned t0 = sys_ticks(); (int)(sys_ticks() - t0) < 50; ) {
        struct dpyev e;
        int got = dpy_next(&e, 5);
        if (got < 0) break;
        if (!got) continue;
        if (e.type == EV_RESIZE) resize(e.w, e.h);
        else if (e.type == EV_EXPOSE) { /* (drawn before it was shown: again; no resize does it when 80 columns fit) */
            exposed(&e);
            present();
            break;
        }
    }
    int pid = 0;
    if (!given) {
        setenv("TERM", "xterm-16color", 1);
        int io[3] = { s, s, s };
        pid = sys_spawn(path, av, io);
        sys_close(s);
    }
    if (pid < 0) {
        dprintf(2, "term: %s: %s\n", path, zwhy("cannot start"));
        return 1;
    }
    static char buf[2048];              /* a pty's whole output ring at once */
    unsigned last_read = 0;
    for (;;) {
        struct pollfd p[2] = { { dpy_port(), POLLPORT | POLLRDBAND, 0 }, { m, (short)(POLLIN | (npend ? POLLOUT : 0)), 0 } };
        int wait = npend ? 10 : -1;
        if (any_dirty()) {              /* the next showing: PRESENT ticks after the last, sooner if the output pauses */
            int left = gap() - (int)(sys_ticks() - last_shown);
            wait = left < 1 ? 1 : left;
        }
        if (sys_evwait(p, 2, wait) < 0)
            continue;
        if (p[1].revents & (POLLIN | POLLHUP)) {
            int n = sys_read(m, buf, sizeof buf);
            if (n <= 0 && n != -EAGAIN) {
                if (hold)               /* -H: the window stays until a key or its close gadget (xterm -hold) */
                    hold = 2;
                break;                  /* the program ended: the window goes */
            }
            if (n > 0) {
                int echo = key_out && n <= ECHO_MAX && (unsigned)(sys_ticks() - key_at) <= ECHO_TICKS;
                key_out = 0;
                for (int at = 0; at < n; at += 256) {   /* the cells' work in pieces: a showing between them */
                    m_write(buf + at, (unsigned)(n - at < 256 ? n - at : 256));
                    if ((int)(sys_ticks() - last_shown) >= gap())
                        present();
                }
                /* output streaming in pieces (a line a write): a tick for the program to write more, so the
                 * window takes it in big reads, not a wake-up a line; a key's echo alone is never held */
                if (!echo && n < (int)sizeof buf && (unsigned)(sys_ticks() - last_read) <= 1)
                    sys_sleep(1);
                last_read = sys_ticks();
                if (echo)
                    present();          /* a key's echo: now, not at the jump scroll's next showing */
            }
        }
        if (!(p[1].revents & POLLIN) || (int)(sys_ticks() - last_shown) >= gap())
            present();                  /* the output paused, or streams on: what it left */
        pend_flush();
        while (sys_waitnb(-1) >= 0)     /* the terminals "New terminal" started that ended */
            ;
        struct dpyev e;
        int got, gone = 0;
        while ((got = dpy_next(&e, 0)) > 0) {
            if (e.type == EV_KEY) key(&e);
            else if (e.type == EV_EXPOSE) { /* (scrolls still pending shown first: screen rows) */
                present();
                exposed(&e);
            } else if (e.type == EV_RESIZE) resize(e.w, e.h);
            else if (e.type == EV_CLOSE) gone = 1;
            else if (e.type == EV_MENU) menu(&e);
            else if (e.type == EV_DROP && e.code == DROP_DROP) tio_drop(e.arg, to_pty_c);
        }
        if (quit_menu_new == 1) {
            quit_menu_new = 0;
            char *nv[] = { "/bin/term", 0 };
            sys_spawn("/bin/term", nv, 0);
        } else if (quit_menu_new == 2)
            gone = 1;
        if (bell_due)
            bell_due = 0;               /* the bell: no sound on the desktop yet */
        if (any_dirty() && !(p[1].revents & POLLIN))
            present();                  /* an expose, a resize, a scrollback key */
        dpy_flush();
        if (gone || got < 0)
            break;
    }
    if (hold == 2) {
        present();
        dpy_flush();
        char t[DPY_TITLE];
        const char *b = strrchr(av[0], '/');
        snprintf(t, sizeof t, "%s (ended: a key closes)", title ? title : b ? b + 1 : av[0]);
        dpy_title(win, t);
        for (;;) {
            struct dpyev e;
            int got = dpy_next(&e, -1);
            if (got < 0 || (got && ((e.type == EV_KEY && !(e.code & 0x80) && (e.ch[0] || e.code == 0x44 || e.code == 0x45)) || e.type == EV_CLOSE ||
                                    (e.type == EV_MENU && e.code == 0 && e.arg == 1))))
                break;
            if (got && (e.type == EV_EXPOSE || e.type == EV_RESIZE)) {
                if (e.type == EV_RESIZE) resize(e.w, e.h);
                else exposed(&e);
                present();
                dpy_flush();
            }
        }
    }
    sys_close(m);                       /* the pty hangs up: SIGHUP to the program */
    dpy_close();
    for (int t = 0; pid > 0 && t < 100 && sys_waitnb(pid) == -2; t++)  /* a second for it to end, then init's */
        sys_sleep(1);
    return 0;
}
