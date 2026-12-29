/* SPDX-License-Identifier: GPL-2.0-only */
/* The text-UI library on Zenix (roadmap block 3; DESIGN D27 sections 8 and 9): the owner's tui.library, linked into
 * each program (libtui.a; D27 8: static, no shared library). Its upstream file, ports/tui/upstream/src/core.c (MIT),
 * is compiled here unchanged: the grid, the colours, the characters, the drawing and the key parser are all its own.
 * Its terminal half is AmigaOS's (a wait packet to the console beside Ctrl-C..F signals in one Wait(), SetMode, the
 * size by CSI 0 q, CTerm found by ACTION_DISK_INFO); on Zenix that half is these functions instead, over the C
 * library (D27 5.4 and 9's table):
 *  - the keys: raw mode by termios (cfmakeraw: no echo, no signals, so ^C and ^Z come as keys, as Ctrl-C..F do from
 *    upstream's signals), and poll on the input descriptor for every wait, with the timeouts upstream has (40 ms for
 *    the rest of an escape sequence);
 *  - the size: TIOCGWINSZ (the console's 80 x 32 PAL, 80 x 25 NTSC), else 80 x 24 as upstream. A terminal window
 *    (Zenix Desktop's term, a pty) changes size and sends SIGWINCH: the library's handler only notes it (it ends a
 *    wait: poll is never restarted; with SA_RESTART a write goes on); the next wait or poll reads the size again and
 *    gives TE_RESIZE, upstream's event for
 *    CTerm's resize, which the programs answer with TuiResized and a redraw. A handler the program had is called
 *    too. The text console never changes size, so it never sends one;
 *  - a BPTR given to TuiOpen, TuiOpenIO and TuiPossible is a handle: the descriptor + 1, as the AmigaOS layer of the
 *    owner's programs gives them (ports/common: 0 stays "none"); 0 for the input is descriptor 0 and 0 for the
 *    output descriptor 1 (upstream: Input() and Output()); inside, the toolkit keeps the descriptors;
 *  - CTerm is 1: the Zenix console takes the ANSI colours as they are (256 and 24-bit ones as the nearest of its 16)
 *    and ESC [ ? 25 h / l for the cursor: upstream's CTerm path. UTF8 is 1 with ZENIX_TUI_UTF8 (the default build
 *    since the console's UTF-8, DESIGN D28; ports/tui/README): UTF-8 output and the C library's wcwidth; without it 0,
 *    the Latin-1 toolkit of before. CellW and CellH are 0; no mouse, no pastes;
 *  - closing (and suspending) gives the second screen back: what stood on the console before is there again;
 *  - TuiSignal answers bit 8 and notes the terminal's input descriptor (tui_zenix_tfd): the AmigaOS layer's Wait()
 *    (ports/common/dos.c, Ahiru's main loop) polls it for that bit; a program with a poll loop of its own polls
 *    descriptor 0 and calls TuiPoll. TuiWait's extra signals are descriptors: tui_zenix_sigfd(bit) names the one behind a signal bit (the
 *    AmigaOS layer's reply ports, a pipe Maki reads; sigfd.c: none, when the program has no such layer); the wait
 *    ends with TE_NONE and the bit in *got when it has data. A signal that interrupts the wait (its handler ran)
 *    ends it with TE_NONE too, as upstream's extra signals do.
 * The upstream terminal functions are renamed by the defines below and declared static first, so they stay in the
 * file unused and are never emitted (the C rule: a later declaration without static keeps the internal linkage). */
#ifdef ZENIX_TUI_UTF8
#define TUI_LIB                 /* upstream's way to utf8.library's widths: wcwidth here (include/proto/utf8.h) */
#define Utf8Base tui_zenix_Utf8Base     /* the library's own: Maki defines a Utf8Base of its own (one program) */
#endif
#include <errno.h>
#include <signal.h>
#include <string.h>
#include <poll.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <amiga.h>
#include <libraries/tui.h>

#define TuiPossible   up_TuiPossible
#define TuiOpen       up_TuiOpen
#define TuiOpenIO     up_TuiOpenIO
#define TuiClose      up_TuiClose
#define TuiSuspend    up_TuiSuspend
#define TuiResume     up_TuiResume
#define TuiKeyAfter   up_TuiKeyAfter
#define TuiWait       up_TuiWait
#define TuiSignal     up_TuiSignal
#define TuiPoll       up_TuiPoll
#define TuiKeyWaiting up_TuiKeyWaiting
static LONG TuiPossible(BPTR in);
static struct Tui *TuiOpen(BPTR in);
static struct Tui *TuiOpenIO(BPTR in, BPTR out);
static void TuiClose(struct Tui *t);
static void TuiSuspend(struct Tui *t);
static void TuiResume(struct Tui *t);
static void TuiKeyAfter(struct Tui *t, CONST_STRPTR msg);
static LONG TuiWait(struct Tui *t, TuiEv *e, LONG us, ULONG extra, ULONG *got);
static ULONG TuiSignal(struct Tui *t);
static LONG TuiPoll(struct Tui *t, TuiEv *e);
static LONG TuiKeyWaiting(struct Tui *t);
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../upstream/src/core.c"
#undef TuiPossible
#undef TuiOpen
#undef TuiOpenIO
#undef TuiClose
#undef TuiSuspend
#undef TuiResume
#undef TuiKeyAfter
#undef TuiWait
#undef TuiSignal
#undef TuiPoll
#undef TuiKeyWaiting

#ifdef ZENIX_TUI_UTF8
#define ZUTF8 1
#else
#define ZUTF8 0
#endif

/* upstream's Priv, and the terminal's settings from before (put back on close and suspend) */
typedef struct {
    Priv p;
    struct termios saved;
} ZPriv;

/* the terminal's signal for a program with a Wait() of its own (Ahiru): bit 8, AmigaOS's SIGF_DOS, the bit upstream's
 * console packets come back on; the AmigaOS layer's Wait (ports/common/dos.c) polls tui_zenix_tfd for it (TuiSignal
 * sets it, TuiClose clears it) */
ULONG tui_zenix_tsig = 1UL << 8;
int tui_zenix_tfd = -1;

/* SIGWINCH: noted, and the program's own handler (if it had one) called; the waits look at the note */
volatile int tui_zenix_winch;
static void (*zoldwinch)(int);
static int zwinchset;
static void zonwinch(int sig)
{
    tui_zenix_winch = 1;
    if (zoldwinch && zoldwinch != SIG_IGN && zoldwinch != SIG_DFL) zoldwinch(sig);
}
static void zwinchon(void)
{
    struct sigaction a, o;
    if (zwinchset) return;
    memset(&a, 0, sizeof(a));
    a.sa_handler = zonwinch;
    a.sa_flags = SA_RESTART;            /* a write to the terminal goes on (a cut one would lose the rest of a screen);
                                         * a wait (poll, SYS_evwait) is never restarted: it ends, the size read now */
    if (sigaction(SIGWINCH, &a, &o) == 0) {
        zoldwinch = o.sa_handler;
        zwinchset = 1;
    }
}

static int zraw(Priv *p)
{
    struct termios t = ((ZPriv *)p)->saved;
    cfmakeraw(&t);
    return tcsetattr((int)p->tin, TCSANOW, &t);
}

static void zcooked(Priv *p)
{
    tcsetattr((int)p->tin, TCSANOW, &((ZPriv *)p)->saved);
}

static void zmodes_on(Priv *p)
{
    outs(p, "\x1b[?1049h\x1b[?7l");     /* the second screen, and no wrap where the terminal has it (the console not) */
    outs(p, "\x1b[?1006h");              /* the mouse's wheel as xterm's report (D135; elsewhere it alone does nothing) */
    p->pub.CTerm = 1;
    p->pub.UTF8 = ZUTF8;
    forget(p);
}

static void zmodes_off(Priv *p)
{
    outs(p, "\x1b[0m\x1b[?7h\x1b[?25h\x1b[H\x1b[J\x1b[?1006l\x1b[?1049l");   /* (cleared for a terminal without a second screen) */
    oflush(p);
}

static void zasksize(Priv *p)
{
    struct winsize ws;
    int rows = 24, cols = 80;
    if ((ioctl((int)p->tout, TIOCGWINSZ, &ws) == 0 || ioctl((int)p->tin, TIOCGWINSZ, &ws) == 0) &&
        ws.ws_row >= 3 && ws.ws_col >= 10) {
        rows = ws.ws_row > MAXH ? MAXH : ws.ws_row;
        cols = ws.ws_col > MAXW ? MAXW : ws.ws_col;
    }
    p->pub.Rows = rows;
    p->pub.Cols = cols;
}

/* a SIGWINCH came: the size again; TE_RESIZE when it changed (upstream's setsize) */
static void zwinch(Priv *p)
{
    struct winsize ws;
    if (!tui_zenix_winch) return;
    tui_zenix_winch = 0;
    if ((ioctl((int)p->tout, TIOCGWINSZ, &ws) == 0 || ioctl((int)p->tin, TIOCGWINSZ, &ws) == 0) &&
        ws.ws_row >= 3 && ws.ws_col >= 10)
        setsize(p, ws.ws_row, ws.ws_col);
}

/* input on the console within ms (-1: no limit): 1 yes, 0 no, -1 a signal came (its handler ran). The descriptors
 * behind the signal bits in extra are waited on too (tui_zenix_sigfd): those with data (or their end) into *got. */
static int zwaitx(Priv *p, int ms, ULONG extra, ULONG *got)
{
    struct pollfd f[9];
    ULONG bit[9];
    int r, n = 1, i;
    f[0].fd = (int)p->tin;
    f[0].events = POLLIN;
    f[0].revents = 0;
    for (i = 0; i < 32 && extra && n < 9; i++)
        if (extra >> i & 1) {
            int fd = tui_zenix_sigfd(i);
            if (fd < 0) continue;
            f[n].fd = fd;
            f[n].events = POLLIN;
            f[n].revents = 0;
            bit[n++] = 1UL << i;
        }
    if (tui_zenix_winch) return -1;     /* a resize came before the wait: TuiWait and TuiPoll give it now */
    r = poll(f, (nfds_t)n, ms);
    if (r < 0) {
        if (errno == EINTR) return -1;
        p->ended = 1;                   /* the descriptor is gone: the end, as upstream's 0-byte Read */
        return 0;
    }
    for (i = 1; i < n; i++)
        if (f[i].revents) *got |= bit[i];
    return f[0].revents != 0;
}

static int zwaitin(Priv *p, int ms)
{
    ULONG none = 0;
    return zwaitx(p, ms, 0, &none);
}

/* what the console has into ibuf; 0 bytes after "input is there": the input ended */
static int zreadsome(Priv *p)
{
    if (p->ilen >= (int)sizeof(p->ibuf))
        return 0;                       /* (a full buffer: a read of 0 bytes would look like the end: B3-15) */
    ssize_t n = read((int)p->tin, p->ibuf + p->ilen, sizeof(p->ibuf) - (size_t)p->ilen);
    if (n <= 0) {
        if (n < 0 && errno == EINTR) return 0;
        p->ended = 1;
        return 0;
    }
    /* Zenix's Backspace key sends DEL (127) in raw mode, as every Unix terminal does, and Del sends ESC [ 3 ~;
       upstream reads 127 as the Amiga's Del key, so it becomes the Amiga's Backspace (8) here */
    if (!p->inpaste)
        for (int i = p->ilen; i < p->ilen + (int)n; i++)
            if (p->ibuf[i] == 127) p->ibuf[i] = 8;
    p->ilen += (int)n;
    return 1;
}

/* upstream's readnow over poll: what is there now, and a moment for the rest of a sequence cut between reads */
static void zreadnow(Priv *p)
{
    int guard = 16;
    zwinch(p);
    while (guard-- && zwaitin(p, 0) > 0) {
        if (!zreadsome(p)) break;
        parse(p, 0);
        if (p->ilen >= (int)sizeof(p->ibuf) - 8) {
            parse(p, 1);
            if (p->ilen >= (int)sizeof(p->ibuf) - 8) p->ilen = 0;
        }
    }
    if (p->ilen) {
        if (zwaitin(p, 40) > 0 && zreadsome(p)) parse(p, 0);
        if (p->ilen && !p->inpaste) parse(p, 1);
    }
}

static int zgive(Priv *p, TuiEv *e)
{
    if (p->evh != p->evt) {
        *e = p->evq[p->evh];
        p->evh = (p->evh + 1) % EVQ;
        return 1;
    }
    if (p->ended) {
        memset(e, 0, sizeof(*e));
        e->type = TE_END;
        return 1;
    }
    return 0;
}

LONG TuiPossible(BPTR in)
{
    return isatty(in ? (int)in - 1 : 0) && isatty(1);
}

struct Tui *TuiOpenIO(BPTR in, BPTR out)
{
    ZPriv *z;
    Priv *p;
    in = in ? in - 1 : 0;               /* handles (the descriptor + 1) to descriptors */
    out = out ? out - 1 : 1;
    if (!isatty((int)in) || !isatty((int)out)) return NULL;
    if (!(z = calloc(1, sizeof(*z)))) return NULL;
    p = &z->p;
    p->tin = in;
    p->tout = out;
    p->pub.Cols = 80;
    p->pub.Rows = 24;
    forget(p);
    if (tcgetattr((int)in, &z->saved) < 0 || zraw(p) < 0) {
        free(z);
        return NULL;
    }
    zmodes_on(p);
    zwinchon();
    zasksize(p);
    tui_zenix_winch = 0;
    if (!gridalloc(p)) {
        zmodes_off(p);
        zcooked(p);
        free(z);
        return NULL;
    }
    TuiRedraw(&p->pub);
    return &p->pub;
}

struct Tui *TuiOpen(BPTR in)
{
    return TuiOpenIO(in, 0);
}

void TuiClose(struct Tui *t)
{
    Priv *p = P(t);
    if (!p) return;
    if (tui_zenix_tfd == (int)p->tin) tui_zenix_tfd = -1;
    if (!p->tsusp) {
        zmodes_off(p);
        zcooked(p);
    }
    gridfree(p);
    free(p->pastebuf);
    free(p->pastegive);
    free(p);
}

void TuiSuspend(struct Tui *t)
{
    Priv *p = P(t);
    if (!p || p->tsusp) return;
    p->tsusp = 1;
    zmodes_off(p);
    zcooked(p);
}

void TuiKeyAfter(struct Tui *t, CONST_STRPTR msg)
{
    Priv *p = P(t);
    char c;
    if (!p) return;
    if (!msg) msg = (CONST_STRPTR)" a key goes back ";
    Write(p->tout, "\n\x1b[7m", 5);
    Write(p->tout, msg, (LONG)strlen((const char *)msg));
    Write(p->tout, "\x1b[0m", 4);
    zraw(p);
    if (read((int)p->tin, &c, 1) <= 0) p->ended = 1;
    while (!p->ended && zwaitin(p, 20) > 0)     /* the rest of a key's sequence */
        if (read((int)p->tin, &c, 1) <= 0) p->ended = 1;
    Write(p->tout, "\r\x1b[K", 4);
    zcooked(p);
}

void TuiResume(struct Tui *t)
{
    Priv *p = P(t);
    if (!p || !p->tsusp) return;
    zraw(p);
    p->tsusp = 0;
    zmodes_on(p);
    zasksize(p);
    tui_zenix_winch = 0;
    gridalloc(p);
    TuiRedraw(t);
}

LONG TuiWait(struct Tui *t, TuiEv *e, LONG us, ULONG extra, ULONG *got)
{
    Priv *p = P(t);
    ULONG g;
    if (got) *got = 0;
    if (!p) {
        memset(e, 0, sizeof(*e));
        e->type = TE_END;
        return 1;
    }
    for (;;) {
        int r;
        if (zgive(p, e)) return 1;
        zreadnow(p);
        if (p->evh != p->evt || p->ended) continue;
        if (us == 0) break;
        TuiFlush(t);
        g = 0;
        r = zwaitx(p, us < 0 ? -1 : (int)((us + 999) / 1000), extra, &g);
        if (g) {                        /* an extra descriptor has data: TE_NONE, unless keys came with it */
            if (got) *got |= g;
            zreadnow(p);
            if (p->evh != p->evt || p->ended) continue;
            break;
        }
        if (r < 0 && tui_zenix_winch) {    /* SIGWINCH: TE_RESIZE (when the size changed), else wait on */
            zwinch(p);
            continue;
        }
        if (r < 0 || (r == 0 && !p->ended && us > 0)) break;   /* a signal, or the time is up */
    }
    e->type = TE_NONE;
    return 0;
}

ULONG TuiSignal(struct Tui *t)
{
    Priv *p = P(t);
    if (!p || p->tsusp) return 0;
    tui_zenix_tfd = (int)p->tin;
    return tui_zenix_tsig;
}

LONG TuiPoll(struct Tui *t, TuiEv *e)
{
    Priv *p = P(t);
    if (!p) {
        memset(e, 0, sizeof(*e));
        e->type = TE_END;
        return 1;
    }
    if (p->evh == p->evt && !p->ended) zreadnow(p);
    if (zgive(p, e)) return 1;
    e->type = TE_NONE;
    return 0;
}

LONG TuiKeyWaiting(struct Tui *t)
{
    Priv *p = P(t);
    if (!p || p->ended) return 1;
    zreadnow(p);
    return p->ended || p->evh != p->evt;
}
