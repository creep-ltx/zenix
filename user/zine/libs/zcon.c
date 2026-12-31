/* SPDX-License-Identifier: GPL-2.0-only */
/* zcon.library, the guest runtime's console windows, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 19): a
 * program's CON:x/y/w/h/title/options (and RAW:) becomes a terminal window on the desktop: a pty the guest opens, its
 * master given to `term -m` as its descriptor 0 (spawn passes only 0-2), its slave kept here and set raw with
 * SYS_ttyctl's TTYC_MODE (19.2). The guest is the console, as con-handler is on AmigaOS: it edits the lines of CON:
 * itself (echo, Backspace, Ctrl-X, Ctrl-U, Return), gives RAW: every key, turns the terminal's keys into the Amiga's
 * (CSI A, CSI 0~ ...), Ctrl-C..F into the program's break signals, and the program's output into what term draws
 * (0x9B as ESC [, Latin-1 as UTF-8, the cursor's on/off, the window bounds report answered). A private library: the
 * runtime calls zc_setup (-30) once and then the functions of struct zc_ops directly. Written from the AmigaDOS Manual
 * ("AmigaDOS Device Input and Output"), the RKRM Devices' console chapter and the knowledge base's console protocol
 * note; never from AmigaOS code. */
#include "zlib.h"
#include "../../usys.h"

int zerrno;                             /* (usys.h's system calls set it) */

#define ZC_POLL 0xFFFFFFFFu             /* wait's time for a packet's read (d57 23.44) */
#define ZC_ABI 3                        /* the runtime and the library ship together: both say it */
struct zc_rt { u32 abi; void (*pump)(void); int (*dpy_port)(void); void (*brk)(u32 mask); void (*say)(const char *s); };
struct zc_ops {
    u32 abi;
    int (*open)(const char *spec, const char *prog);
    void (*ref)(int id);
    void (*close)(int id);
    s32 (*read)(int id, char *buf, s32 n);
    s32 (*write)(int id, const char *buf, s32 n);
    s32 (*wait)(int id, u32 usec);
    s32 (*setmode)(int id, s32 mode);
    int (*fds)(struct pollfd *pf, int max);
    void (*drain)(void);
};
static const struct zc_rt *rt;

#define NCON 4                          /* consoles a guest (each a pty of the kernel's 8 and a term process) */
#define LINE 255                        /* a cooked line */
#define INB 512                         /* input ready for the program */
#define OSEQ 32                         /* an output sequence kept across writes */
#define PTY_MINO 0x100                  /* a master's st_ino: 0x100 + N (frozen, D20 7.2) */
#define SIGBREAKF_CTRL_C 0x1000u

struct con {
    int refs, fd, wfd, pid;             /* fd: the pty's slave (-1: no window now); wfd: written to; pid: its term */
    u8 tty;                             /* the program's own terminal (descriptors 0 and 1) while its keys are raw (23.7) */
    u8 raw, autoo, wait, closeg, gone, eof, started;
    short x, y, cols, rows;             /* -1: the window manager's choice, term's default */
    char title[64];
    u8 line[LINE]; int llen;            /* the cooked line being typed */
    u8 in[INB]; int nin;                /* what a read gets */
    u8 kseq[16]; int klen;              /* a key's escape sequence from term, being gathered */
    u32 ucode; int uleft;               /* a UTF-8 character from term, being gathered */
    u8 oseq[OSEQ]; int olen, ostate;    /* an output sequence (1 after ESC, 2 inside CSI) */
    u8 fg, bg;                          /* the pens its last CSI ... m left (pens(); a new window: 1 on 0) */
    char ob[256]; int on;               /* output gathered for one write to the pty */
};
static struct con *cons[NCON];
static int reap[NCON * 2];              /* terms that went on alone (WAIT) or were left: reaped when they end */

static u32 slen(const char *s) { return zl_strlen(s); }
static int up(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static int prefix(const char *s, const char *p)        /* p (upper case) begins s, any case */
{
    while (*p)
        if (up((u8)*s++) != *p++)
            return 0;
    return 1;
}
static char *num(char *d, int v)
{
    char t[12];
    int n = 0;
    if (v < 0) { *d++ = '-'; v = -v; }
    do t[n++] = (char)('0' + v % 10); while ((v /= 10));
    while (n) *d++ = t[--n];
    *d = 0;
    return d;
}

/* ---- output to the pty ---- */
static void oflush(struct con *c)
{
    if (!c->on)
        return;
    if (c->fd >= 0 && !c->gone && sys_write(c->wfd, c->ob, (u32)c->on) < 0)
        c->gone = 1;                    /* the window was closed: the rest is swallowed, as by AmigaOS's console */
    c->on = 0;
}
static void ob(struct con *c, u8 b)
{
    if (c->on == (int)sizeof c->ob)
        oflush(c);
    c->ob[c->on++] = (char)b;
}
static void obs(struct con *c, const char *s) { while (*s) ob(c, (u8)*s++); }
static void olatin(struct con *c, u8 b)        /* a Latin-1 byte as UTF-8 (term draws UTF-8, D28) */
{
    if (b < 0x80) { ob(c, b); return; }
    ob(c, (u8)(0xC0 | b >> 6));
    ob(c, (u8)(0x80 | (b & 0x3F)));
}

static void inject(struct con *c, const u8 *s, int n)   /* into what the program reads */
{
    for (int i = 0; i < n && c->nin < INB; i++)
        c->in[c->nin++] = s[i];
}

/* CSI ... m: its colours are pens, not ANSI's (29.25). On the Workbench 0 is the grey ground, 1 black, 2 white, 3 blue; the window here is
 * light on dark. So on pen 0: 1 the window's own text, 2 bright white, 3 bright blue; on another ground all as on the
 * Workbench. 4-7 as they are (a Workbench of four colours has none). 0: not such a sequence, or one with colours of its own */
static int pens(struct con *c)
{
    static const u8 wb[4] = { 7, 0, 15, 12 }, dark[4] = { 0, 9, 15, 12 };       /* (9: "39", the default) */
    char o[2 * OSEQ + 16], *p = o;
    int some = 0;
    *p++ = 27, *p++ = '[';
    for (int i = 2, n = c->olen - 1; i <= n; i++) {
        int v = 0;
        for (; i < n && c->oseq[i] >= '0' && c->oseq[i] <= '9'; i++)
            v = v > 99 ? v : v * 10 + c->oseq[i] - '0';
        if ((i < n && c->oseq[i] != ';') || v > 49 || v == 38 || v == 48)
            return 0;
        if (v >= 30 && v < 40)
            c->fg = (u8)(v == 39 ? 1 : v - 30), some = 1;
        else if (v >= 40)
            c->bg = (u8)(v == 49 ? 0 : v - 40), some = 1;
        else {
            if (!v)
                c->fg = 1, c->bg = 0, some = 0;
            p = num(p, v);
            *p++ = ';';
        }
    }
    if (some) {
        int f = c->fg > 3 ? c->fg : c->bg ? wb[c->fg] : dark[c->fg], b = c->bg > 3 ? c->bg : c->bg ? wb[c->bg] : 0;
        p = num(p, f == 9 ? 39 : f < 8 ? 30 + f : 82 + f);
        *p++ = ';';
        p = num(p, b < 8 ? 40 + b : 92 + b);
        *p++ = ';';
    }
    p[-1] = 'm';                        /* (over the last ';': there is always one, an empty parameter being 0) */
    *p = 0;
    obs(c, o);
    return 1;
}

/* a whole CSI sequence the program wrote (oseq: ESC [ params intermediates final) */
static void oseq_end(struct con *c)
{
    u8 fin = c->oseq[c->olen - 1];
    int sp = c->olen >= 2 && c->oseq[c->olen - 2] == ' ';
    if (sp && fin == 'p') {             /* CSI 0 SP p: the cursor off; CSI SP p: on */
        obs(c, c->olen > 4 && c->oseq[2] == '0' ? "\033[?25l" : "\033[?25h");
        return;
    }
    if (sp && fin == 'q') {             /* CSI 0 SP q: the window's bounds, answered on the input */
        struct { u16 row, col, xp, yp; } w = { 0, 0, 0, 0 };    /* struct uwinsize */
        if (c->fd < 0 || sys_ttyctl(c->fd, TTYC_GWINSZ, (u32)&w) < 0) {
            w.row = (u16)(c->rows > 0 ? c->rows : 24);
            w.col = (u16)(c->cols > 0 ? c->cols : 80);
        }
        char r[32], *p = r;
        *p++ = (char)0x9B;
        *p++ = '1'; *p++ = ';'; *p++ = '1'; *p++ = ';';
        p = num(p, w.row);
        *p++ = ';';
        p = num(p, w.col);
        *p++ = ' '; *p++ = 'r';
        inject(c, (const u8 *)r, (int)(p - r));
        return;
    }
    if (fin == 'm' && !c->tty && pens(c))
        return;
    if (fin == 't' || fin == 'u' || fin == 'x' || fin == 'y' || fin == '{' || fin == '}' || sp)
        return;                         /* page and line length, offsets, raw events, other SP forms: Amiga-only */
    for (int i = 0; i < c->olen; i++)
        ob(c, c->oseq[i]);
}
static void out(struct con *c, const u8 *s, s32 n)
{
    for (s32 i = 0; i < n; i++) {
        u8 b = s[i];
        if (c->ostate == 2) {           /* inside CSI: parameters 0x30-0x3F, intermediates 0x20-0x2F, a final */
            c->oseq[c->olen++] = b;
            if (b >= 0x40 && b <= 0x7E) {
                oseq_end(c);
                c->ostate = 0;
            } else if (b < 0x20 || b > 0x7E || c->olen == OSEQ) {
                c->olen--;
                for (int k = 0; k < c->olen; k++)   /* not a sequence after all (or too long): as it is */
                    olatin(c, c->oseq[k]);
                c->ostate = 0;
                i--;                    /* and this byte again from the start (a new ESC or CSI begins one) */
            }
            continue;
        }
        if (c->ostate == 1) {
            c->ostate = 0;
            if (b == '[') {
                c->ostate = 2;
                c->olen = 2;
                continue;
            }
            ob(c, 27);                  /* ESC and another byte (ESC c, ESC D, ESC M ...): as they are */
        }
        if (b == 27 || b == 0x9B) {     /* the 8-bit CSI as the 7-bit ESC [ */
            c->ostate = b == 27 ? 1 : 2;
            c->oseq[0] = 27, c->oseq[1] = '[', c->olen = 2;
            continue;
        }
        if (b >= 0x80 && b < 0xA0)
            continue;                   /* other C1 controls: nothing on a VT terminal */
        if (b == 12)
            obs(c, "\033[H\033[J");     /* a form feed clears the window on the Amiga (More begins its pages so) */
        else
            olatin(c, b);
    }
}

/* ---- the window ---- */
static void reap_now(void)
{
    for (int i = 0; i < NCON * 2; i++)
        if (reap[i] && sys_waitnb(reap[i]) != -2)
            reap[i] = 0;
}
static void reap_note(int pid)
{
    for (int pass = 0; pid > 0 && pass < 2; pass++) {
        for (int i = 0; i < NCON * 2; i++)
            if (!reap[i]) {
                reap[i] = pid;
                return;
            }
        reap_now();                     /* full: the ended ones out first */
    }
    static int said;                    /* (eight terms held open by WAIT: this one is init's when the guest ends) */
    if (pid > 0 && !said++ && rt->say)
        rt->say("more than 8 console windows left open: the next ones are reaped when the program ends");
}
static int window(struct con *c)
{
    int m = sys_open("/dev/ptmx", O_RDWR | O_NONBLOCK);
    if (m < 0)
        return m;
    struct ustat st;
    char sp[16] = "/dev/pts/", *q = sp + 9;
    int s = sys_fstat(m, &st) < 0 || st.ino < PTY_MINO || st.ino >= PTY_MINO + 100 ? -EIO :
            (num(q, (int)(st.ino - PTY_MINO)), sys_open(sp, O_RDWR));
    if (s < 0) {
        sys_close(m);
        return s;
    }
    int r = sys_ttyctl(s, TTYC_MODE, TTY_RAW | TTY_NOSIG);
    if (r < 0) {
        static int said;
        if (!said++ && rt->say)
            rt->say("console windows need the kernel's TTYC_MODE (a newer kernel)");
        sys_close(s);
        sys_close(m);
        return r;
    }
    struct { u16 row, col, xp, yp; } ws = { (u16)(c->rows > 0 ? c->rows : 24), (u16)(c->cols > 0 ? c->cols : 80), 0, 0 };
    sys_ttyctl(s, TTYC_SWINSZ, (u32)&ws);       /* the size asked for, before term's own (a bounds report at once) */
    char xy[24], cs[8], rs[8], *p;
    char *av[14];
    int n = 0;
    av[n++] = "/bin/term";
    av[n++] = "-m";
    av[n++] = "-t";
    av[n++] = c->title;
    if (c->x >= 0 && c->y >= 0) {
        p = num(xy, c->x);
        *p++ = ',';
        num(p, c->y);
        av[n++] = "-p";
        av[n++] = xy;
    }
    if (c->cols > 0) {
        num(cs, c->cols);
        av[n++] = "-c";
        av[n++] = cs;
    }
    if (c->rows > 0) {
        num(rs, c->rows);
        av[n++] = "-r";
        av[n++] = rs;
    }
    if (c->wait)
        av[n++] = "-H";
    av[n] = 0;
    int io[3] = { m, -1, -1 };
    int pid = sys_spawn("/bin/term", av, io);
    sys_close(m);                       /* term holds the master now */
    if (pid < 0) {
        sys_close(s);
        return pid;
    }
    c->fd = c->wfd = s, c->pid = pid, c->gone = 0, c->eof = 0, c->started = 1;
    c->ostate = 0, c->klen = 0, c->uleft = 0, c->fg = 1, c->bg = 0;
    return 0;
}
static void unwindow(struct con *c)
{
    oflush(c);
    if (c->fd >= 0 && !c->tty)
        sys_close(c->fd);               /* term sees no slave: it ends (WAIT: -H keeps the window) */
    c->fd = -1;
    if (c->pid > 0 && sys_waitnb(c->pid) == -2)
        reap_note(c->pid);
    c->pid = 0;
}
/* a window for I/O: not opened yet (AUTO), or closed by its gadget and AUTO (opened again) */
static int need(struct con *c)
{
    if (c->fd >= 0 && !c->gone)
        return 0;
    if (c->started && !c->autoo)
        return -1;
    if (c->started) {                   /* AUTO, closed by its gadget: a new window */
        unwindow(c);
        c->nin = 0, c->llen = 0;
    }
    return window(c);
}

/* ---- input from the pty ---- */
static void brk(struct con *c, u8 b)
{
    (void)c;
    if (rt->brk)
        rt->brk(SIGBREAKF_CTRL_C << (b - 3));
}
static void echo(struct con *c, u8 b)
{
    if (b == '\t' || b >= 32)
        olatin(c, b);
}
/* one Amiga key (its bytes, a CSI sequence's whole) for the program */
static void key(struct con *c, const u8 *k, int n)
{
    if (n == 1 && k[0] >= 3 && k[0] <= 6) {     /* Ctrl-C, D, E, F: the program's break signals */
        brk(c, k[0]);
        return;
    }
    if (c->raw) {
        if (c->nin + n > INB)
            ob(c, 7);                   /* the program reads nothing: the key not taken, the bell says so */
        else
            inject(c, k, n);
        return;
    }
    if (n > 1 || k[0] == 0x9B)
        return;                         /* cooked: the cursor and function keys are not passed (AmigaDOS Manual) */
    u8 b = k[0];
    if (b == '\r' || b == '\n') {
        if (c->nin + c->llen + 1 > INB) {
            ob(c, 7);                   /* no room for the line yet: the bell, the line kept for a later Return */
            return;
        }
        ob(c, '\n');                    /* (the pty's output turns it into CR LF) */
        inject(c, c->line, c->llen);
        inject(c, (const u8 *)"\n", 1);
        c->llen = 0;
    } else if (b == 8) {
        if (c->llen) {
            c->llen--;
            obs(c, "\b \b");
        }
    } else if (b == 0x18 || b == 0x15) {        /* Ctrl-X, Ctrl-U: the whole line (no cursor inside it here) */
        for (; c->llen; c->llen--)
            obs(c, "\b \b");
    } else if (b == 0x1C) {             /* Ctrl-\: end of file (what was typed first is read) */
        inject(c, c->line, c->llen);
        c->llen = 0;
        c->eof = 1;
    } else if ((b == '\t' || b >= 32) && b != 127) {
        if (c->llen == LINE) {
            ob(c, 7);                   /* the line is full: the bell, the key not taken */
            return;
        }
        c->line[c->llen++] = b;
        echo(c, b);
    }
}
/* the terminal's escape sequence for a key (kseq without its ESC) as the Amiga's */
static void kseq_end(struct con *c)
{
    u8 *s = c->kseq, f = s[c->klen - 1];
    u8 k[16];
    int n = 0;
    k[n++] = 0x9B;
    int shift = c->klen >= 5 && s[c->klen - 3] == ';' && s[c->klen - 2] == '2';
    if (f >= 'A' && f <= 'D') {         /* the arrows (ESC [ A, ESC O A in cursor-key mode, ESC [ 1;2 A shifted) */
        if (!shift)
            k[n++] = f;
        else if (f == 'A' || f == 'B')
            k[n++] = f == 'A' ? 'T' : 'S';
        else {
            k[n++] = ' ';
            k[n++] = f == 'C' ? '@' : 'A';
        }
    } else if (s[0] == 'O' && f >= 'P' && f <= 'S') {   /* F1-F4 */
        k[n++] = (u8)('0' + f - 'P');
        k[n++] = '~';
    } else if (s[0] == '[' && f == '~') {
        int v = 0;
        for (int i = 1; i < c->klen - 1 && s[i] >= '0' && s[i] <= '9'; i++)
            v = v * 10 + s[i] - '0';
        static const u8 fk[] = { 15, 17, 18, 19, 20, 21 };     /* F5-F10 */
        if (v == 3) {
            k[0] = 127;                 /* Del */
            key(c, k, 1);
            return;
        }
        if (v == 2) {                   /* Help (term sends it as Insert) */
            k[n++] = '?';
        } else {
            int i = 0;
            while (i < 6 && fk[i] != v) i++;
            if (i == 6)
                return;
            k[n++] = (u8)('4' + i);
        }
        k[n++] = '~';
    } else if (s[0] == '[' && f == 'Z') {
        k[n++] = 'Z';                   /* Shift+Tab */
    } else if (s[0] == '[' && f == 'R') {       /* the cursor's place (CSI 6n's answer): CSI r;c R, past the line */
        for (int i = 1; i < c->klen && n < 15; i++)
            k[n++] = s[i];
        inject(c, k, n);
        return;
    } else
        return;
    key(c, k, n);
}
static void feed(struct con *c, u8 b)
{
    if (c->klen) {                      /* inside a key's sequence: ESC, then [ or O, then up to a final byte */
        if (c->klen > 1 && b < 0x20)
            c->klen = 0;                /* a control key inside it (Ctrl-C after Alt+[): the sequence dropped */
        else if (c->klen == 1 && b != '[' && b != 'O') {
            c->klen = 0;
            u8 e = 27;
            key(c, &e, 1);              /* a lone Esc, then this byte as it is */
        } else {
            c->kseq[c->klen - 1] = b;
            c->klen++;
            if ((c->klen > 2 && b >= 0x40 && b <= 0x7E) || c->klen > (int)sizeof c->kseq) {
                c->klen--;
                kseq_end(c);
                c->klen = 0;
            }
            return;
        }
    }
    if (c->uleft) {                     /* a UTF-8 character's other bytes */
        if ((b & 0xC0) == 0x80) {
            c->ucode = c->ucode << 6 | (b & 0x3F);
            if (--c->uleft)
                return;
            u8 l = c->ucode < 0x100 ? (u8)c->ucode : '?';
            key(c, &l, 1);
            return;
        }
        c->uleft = 0;
    }
    if (b == 27) {
        c->klen = 1;
        return;
    }
    if (b >= 0xC0) {
        c->ucode = b & (b >= 0xE0 ? 0x0F : 0x1F);
        c->uleft = b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : 1;
        return;
    }
    if (b >= 0x80)
        return;
    if (b == 127)
        b = 8;                          /* term's Backspace (DEL) is the Amiga's 8; Del came as ESC [ 3 ~ */
    key(c, &b, 1);
}
static int readable(int fd)
{
    struct pollfd p = { fd, POLLIN, 0 };
    return sys_evwait(&p, 1, 0) > 0 && (p.revents & (POLLIN | POLLHUP));
}
static void take(struct con *c)
{
    if (c->fd < 0 || c->gone || (c->tty && !c->raw))    /* (a terminal's cooked lines are the kernel's) */
        return;
    u8 b[64];
    for (int k = 0; k < 8 && readable(c->fd); k++) {   /* (always: Ctrl-C works with the input full) */
        int n = sys_read(c->fd, b, sizeof b);
        if (n <= 0) {                   /* hung up: the window was closed */
            c->gone = 1;
            if (c->raw && c->closeg) {  /* RAW: with CLOSE: the close gadget's raw event (IECLASS_CLOSEWINDOW) */
                static const char ev[] = "\x9b" "11;0;0;0;0;0;0;0|";
                inject(c, (const u8 *)ev, (int)sizeof ev - 1);
            }
            if (c->pid > 0 && sys_waitnb(c->pid) == -2)
                reap_note(c->pid);
            c->pid = 0;
            break;
        }
        for (int i = 0; i < n; i++)
            feed(c, b[i]);
        if (c->klen && !readable(c->fd)) {          /* a sequence cut at the end of what came (term sends
                                                     * each whole): a lone Esc is the key, more is dropped */
            int lone = c->klen == 1;
            c->klen = 0;
            u8 e = 27;
            if (lone)
                key(c, &e, 1);
        }
    }
    oflush(c);                          /* the echo */
}
static void zc_drain(void)
{
    for (int i = 0; i < NCON; i++)
        if (cons[i])
            take(cons[i]);
    reap_now();
}
static int zc_fds(struct pollfd *pf, int max)
{
    int n = 0;
    for (int i = 0; i < NCON && n < max; i++)
        if (cons[i] && cons[i]->fd >= 0 && !cons[i]->gone && (!cons[i]->tty || cons[i]->raw)) {
            pf[n].fd = cons[i]->fd, pf[n].events = POLLIN, pf[n].revents = 0;
            n++;
        }
    return n;
}

/* ---- the program's calls ---- */
static struct con *con_of(int id) { return id >= 0 && id < NCON ? cons[id] : 0; }

static void field(const char **s, char *d, int max)     /* up to the next '/' */
{
    int n = 0;
    while (**s && **s != '/') {
        if (n < max - 1)
            d[n++] = **s;
        (*s)++;
    }
    d[n] = 0;
    if (**s == '/')
        (*s)++;
}
static int ival(const char *s)
{
    int v = 0, any = 0;
    while (*s == ' ')
        s++;
    for (; *s >= '0' && *s <= '9'; s++, any = 1)
        v = v * 10 + *s - '0';
    return any ? v : -1;
}
static int zc_open(const char *spec, const char *prog)
{
    int id = 0;
    while (id < NCON && cons[id])
        id++;
    if (id == NCON)
        return -EMFILE;
    struct con *c = (struct con *)AllocVec(sizeof *c, MEMF_PUBLIC | MEMF_CLEAR);
    if (!c)
        return -ENOMEM;
    c->fd = -1, c->refs = 1;
    if (*spec == 1) {                   /* the program's own terminal (23.7): no window of its own */
        c->tty = c->started = 1, c->fd = 0, c->wfd = 1, c->cols = c->rows = -1;
        cons[id] = c;
        return id;
    }
    c->raw = prefix(spec, "RAW:");
    const char *s = spec + 4;
    char f[64];
    int v[4];
    for (int i = 0; i < 4; i++) {
        field(&s, f, sizeof f);
        v[i] = ival(f);
    }
    field(&s, c->title, sizeof c->title);
    if (!c->title[0]) {
        u32 n = slen(prog);
        zl_copy(c->title, prog, n < 63 ? n : 63);
    }
    c->x = (short)v[0], c->y = (short)v[1];
    /* the size inside the Amiga window's borders (4 + 18 across, 11 + 2 down) in cells of 8 x 8, term's limits */
    c->cols = (short)(v[2] > 0 ? (v[2] - 22) / 8 : -1);
    c->rows = (short)(v[3] > 0 ? (v[3] - 13) / 8 : -1);
    if (c->cols != -1)
        c->cols = c->cols < 20 ? 20 : c->cols > 80 ? 80 : c->cols;
    if (c->rows != -1)
        c->rows = c->rows < 4 ? 4 : c->rows > 32 ? 32 : c->rows;
    while (*s) {
        field(&s, f, sizeof f);
        if (prefix(f, "AUTO")) c->autoo = 1;
        else if (prefix(f, "WAIT")) c->wait = 1;
        else if (prefix(f, "CLOSE")) c->closeg = 1;
        else if (prefix(f, "WINDOW")) {         /* a window of the program's own: not here */
            FreeVec(c);
            return -ENOTSUP;
        } else if (prefix(f, "ALT"))            /* ALTx/y/w/h: the zoomed size, its other three fields */
            for (int k = 0; k < 3 && *s; k++)
                field(&s, f, sizeof f);
        /* SCREEN, INACTIVE, NOCLOSE, NOSIZE, NODRAG, NODEPTH, NOBORDER, BACKDROP, SIMPLE, SMART: one screen, the
         * desktop's frame: accepted */
    }
    cons[id] = c;
    if (!c->autoo) {
        int r = window(c);
        if (r < 0) {
            cons[id] = 0;
            FreeVec(c);
            return r;
        }
    }
    return id;
}
static void zc_ref(int id)
{
    struct con *c = con_of(id);
    if (c)
        c->refs++;
}
static void zc_close(int id)
{
    struct con *c = con_of(id);
    if (!c || --c->refs > 0)
        return;
    unwindow(c);
    cons[id] = 0;
    FreeVec(c);
}
static s32 zc_write(int id, const char *buf, s32 n)
{
    struct con *c = con_of(id);
    if (!c || n < 0)
        return -1;
    if (!n || need(c) < 0)
        return n;                       /* no window (closed, not AUTO): swallowed */
    take(c);                            /* the keys typed meanwhile: their echo, Ctrl-C */
    reap_now();
    out(c, (const u8 *)buf, n);
    oflush(c);
    return n;
}
static int ready(struct con *c) { return c->nin > 0 || c->eof; }
static s32 deliver(struct con *c, char *buf, s32 n)
{
    if (!c->nin) {                      /* Ctrl-\ */
        c->eof = 0;
        return 0;
    }
    s32 k = 0;
    while (k < n && k < c->nin) {       /* cooked: one line a read, as AmigaOS's console */
        buf[k] = (char)c->in[k];
        if (buf[k++] == '\n' && !c->raw)
            break;
    }
    for (int i = (int)k; i < c->nin; i++)
        c->in[i - k] = c->in[i];
    c->nin -= (int)k;
    return k;
}
/* the waits below pump the desktop's events, which may run the program's own code (a BOOPSI method) that closes this
 * console: the wait holds a reference of its own, and a console only it still holds ends the wait */
static s32 zc_read(int id, char *buf, s32 n)
{
    struct con *c = con_of(id);
    if (!c || n < 0)
        return -1;
    if (!n)
        return 0;
    if (need(c) < 0 && !ready(c))
        return c->closeg && !c->raw ? -1 : 0;
    s32 r;
    c->refs++;
    for (;;) {
        take(c);
        if (ready(c)) {
            r = deliver(c, buf, n);
            break;
        }
        if (c->gone || c->refs == 1) {  /* the close gadget: CON: with CLOSE -1, else the end (AmigaDOS Manual) */
            r = c->closeg && !c->raw && c->refs > 1 ? -1 : 0;
            break;
        }
        struct pollfd pf[2] = { { c->fd, POLLIN, 0 }, { rt->dpy_port(), POLLPORT | POLLRDBAND, 0 } };
        sys_evwait(pf, 2, 20);          /* the other windows of the guest stay alive meanwhile */
        rt->pump();
    }
    zc_close(id);                       /* (the wait's own reference) */
    return r;
}
static s32 zc_wait(int id, u32 usec)
{
    struct con *c = con_of(id);
    if (usec == ZC_POLL) {              /* would a read end at once, with keys or because the window is gone? */
        if (!c || (c->gone && !ready(c)) || need(c) < 0)
            return 2;                   /* (2: the end; an AUTO window is not opened again for a read sent before it closed) */
        take(c);
        return ready(c) ? 1 : c->gone ? 2 : 0;
    }
    if (!c || need(c) < 0)
        return c && ready(c) ? -1 : 0;
    u32 t0 = sys_ticks(), ticks = usec / 10000;
    s32 r = 0;
    c->refs++;
    for (;;) {
        take(c);
        if (ready(c)) {
            r = -1;                     /* DOSTRUE */
            break;
        }
        u32 gone = sys_ticks() - t0;
        if (c->gone || gone >= ticks || c->refs == 1)
            break;
        u32 left = ticks - gone;
        struct pollfd pf[2] = { { c->fd, POLLIN, 0 }, { rt->dpy_port(), POLLPORT | POLLRDBAND, 0 } };
        sys_evwait(pf, 2, (int)(left > 20 ? 20 : left));
        rt->pump();
    }
    zc_close(id);
    return r;
}
static s32 zc_setmode(int id, s32 mode)
{
    struct con *c = con_of(id);
    if (!c)
        return 0;
    if (mode && !c->raw && c->llen) {   /* to raw: the half-typed line is the program's (as a Unix tty keeps it) */
        inject(c, c->line, c->llen);
        c->llen = 0;
    }
    c->raw = mode != 0;
    if (c->tty && sys_ttyctl(c->fd, TTYC_MODE, c->raw ? TTY_RAW : 0) < 0)   /* a pty's slave: that one (19.2) */
        sys_ttymode(c->raw ? TTY_RAW : 0);      /* a console: the controlling terminal, the guest's own */
    return -1;
}

static const struct zc_ops ops = { ZC_ABI, zc_open, zc_ref, zc_close, zc_read, zc_write, zc_wait, zc_setmode, zc_fds,
                                   zc_drain };
/* zc_setup(rt a0) (-30, private): the runtime's half; the answer the library's functions, 0 for another runtime */
u32 c_zc_setup(const struct zc_rt *r)
{
    if (!r || r->abi != ZC_ABI)
        return 0;
    rt = r;
    return (u32)&ops;
}
