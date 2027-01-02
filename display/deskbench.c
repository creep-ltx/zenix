/* SPDX-License-Identifier: GPL-2.0-only */
/* deskbench: how fast the desktop answers (docs/d136-bench.md 9). It does what a person does (keys and mouse through the
 * console's own input path, CON_INPUT) to the desktop that is running, Zenith or zdesk, and times each action from the input until
 * the display server has nothing more to draw. "Nothing more" is read from the server's counters (DPY_STAT): this program runs
 * below every other one's priority and asks again and again; the last answer with a counter changed is the action's end. */
#include "display.h"
#include "proto.h"
#include "../user/libz.h"
#include "../user/usys.h"

typedef unsigned char u8;

#define NST 17
#define WW 400
#define WH 150
static u32 words = 12, askbits = 2;             /* how many counters this server has */
static int con = -1, raw, stop, quiet_ms = 300;      /* (a 25 MHz CPU thinks for 200 ms before the first pixel) */
static struct dpymouse mouse0;                  /* the person's own setting, put back at the end */
static int mouse_set;

static void out(const char *f, ...)             /* (each line at once: it may be watched from afar) */
{
    char b[200];
    va_list ap;
    va_start(ap, f);
    int n = vsnprintf(b, sizeof b, f, ap);
    va_end(ap);
    sys_write(1, b, (u32)(n < (int)sizeof b ? n : (int)sizeof b - 1));
}
static void on_end(int s) { (void)s; stop = 1; }
static u32 ms10(u32 ticks) { return ticks > 40000000u ? 563900u : ticks * 100u / 7094u; }       /* E-clock ticks (PAL) -> tenths of a ms */

/* ---- this program's own windows: a colour and lines of text, drawn again when asked ---- */
static struct { int id, w, h, pen; } win[2];
static void paint(int i, int x, int y, int w, int h)
{
    static const char line[] = "The quick brown fox jumps over the lazy dog 0123456789";
    int id = win[i].id;
    dpy_clip(id, x, y, w, h);
    dpy_fill(id, x, y, w, h, win[i].pen);
    for (int ly = 4; ly + 8 <= win[i].h; ly += 10)
        if (ly + 8 > y && ly < y + h)
            dpy_text(id, 6, ly, 1, win[i].pen, 0, line, sizeof line - 1);
    dpy_clip(id, 0, 0, 0, 0);
    dpy_flush();
}
static void events(void)
{
    struct dpyev e;
    while (dpy_next(&e, 0) > 0)
        for (int i = 0; i < 2; i++)
            if (win[i].id && win[i].id == e.win) {
                if (e.type == EV_RESIZE)
                    win[i].w = e.w, win[i].h = e.h;
                else if (e.type == EV_EXPOSE)
                    paint(i, e.x, e.y, e.w, e.h);
            }
}
static int win_open(int i, int x, int y, int w, int h, int pen)
{
    int id = dpy_window(WK_NORMAL, i ? "deskbench 2" : "deskbench", x, y, w, h, 0);
    win[i].id = id > 0 ? id : 0, win[i].w = w, win[i].h = h, win[i].pen = pen;
    return id;
}
static void win_close(int i)
{
    if (win[i].id)
        dpy_destroy(win[i].id);
    win[i].id = 0;
}

/* ---- the measure ---- */
struct res { u32 n, sum, most, drawn, pushed, none; };      /* none: how many changed nothing */
static void stat(u32 *s)
{
    memset(s, 0, NST * 4);
    dpy_call(DPY_STAT, (u32)s, askbits, 0, 0);
}
static u32 t_start, st_start[NST];
static void begin(void) { stat(st_start); t_start = sys_hrtime(); }
static u32 finish(struct res *r, u32 quiet)     /* until no counter has changed for QUIET ms; -> this action's ticks */
{
    u32 a[NST], b[NST], last = t_start, now;
    memcpy(a, st_start, sizeof a);
    do {
        events();
        stat(b);
        now = sys_hrtime();
        if (memcmp(a, b, words * 4))
            last = now, memcpy(a, b, sizeof a);
    } while (!stop && now - last < quiet * 710u && now - t_start < 40000000u);
    u32 d = last - t_start;
    if (r) {
        r->none += last == t_start;
        r->n++, r->sum += ms10(d), r->drawn += a[1] - st_start[1], r->pushed += a[15] - st_start[15];
        if (ms10(d) > r->most)
            r->most = ms10(d);
    }
    return d;
}
static void settle(void) { begin(); finish(0, 400); }
static void skip(const char *name, const char *why);
static void say(const char *name, const char *what, const struct res *r)
{
#ifdef DB_PROFILE                               /* (with a server built with UDIAG=-DZT_PROFILE: its times since the last one, in dmesg) */
    u32 pf[NST];
    int kf = sys_open("/dev/kmsg", O_WRONLY);
    dprintf(kf, "== %s (%u times)\n", name, r->n), sys_close(kf);
    dpy_call(DPY_STAT, (u32)pf, askbits | 1, 0, 0);
#endif
    if (!r->n || stop)
        return;
    if (r->none * 2 > r->n) {                       /* (never a 0.0 that looks like a fast machine) */
        skip(name, "not measured: the desktop drew nothing for it");
        return;
    }
    u32 av = r->sum / r->n;
    if (raw) {
        out("deskbench: %s %u.%u %u.%u ms %u %u\n", name, av / 10, av % 10, r->most / 10, r->most % 10, r->drawn / r->n, r->pushed / r->n);
        return;
    }
    const char *g = av <= 500 ? "at once" : av <= 1000 ? "quick" : av <= 2500 ? "can be felt" : "slow";
    out("%-12s %-36s %5u.%u %5u.%u %9u %9u  %s\n", name, what, av / 10, av % 10, r->most / 10, r->most % 10, r->drawn / r->n,
           r->pushed / r->n, g);
}
static void skip(const char *name, const char *why)
{ out("%s%-12s %s\n", raw ? "deskbench: " : "", name, why);
}

/* ---- the input ---- */
static void mouse(int dx, int dy, int b)
{
    u8 r[3] = { (u8)dx, (u8)dy, (u8)b };
    sys_coninput(con, CONI_MOUSE, r, 3);
}
static void key(int c)
{
    u8 k[2] = { (u8)c, (u8)(c | 0x80) };
    sys_coninput(con, CONI_RAW, k, 2);
}
static int clamp(int v) { return v > 100 ? 100 : v < -100 ? -100 : v; }
static int where(struct dpymouse *m)
{
    memset(m, 0, sizeof *m);
    m->size = sizeof *m;
    return dpy_call(DPY_MOUSE, (u32)m, DPYMO_GET, 0, 0) >= 0;
}
static int point(int x, int y, int b)           /* the pointer to X, Y, each move waited for (a slow server lags) */
{
    struct dpymouse m, n;
    for (int k = 0; k < 80 && !stop; k++) {
        if (!where(&m))
            return 0;
        if (m.x == x && m.y == y)
            return 1;
        mouse(clamp(x - m.x), clamp(y - m.y), b);
        for (int t = 0; t < 30; t++) {
            sys_sleep(2);
            if (!where(&n) || n.x != m.x || n.y != m.y)
                break;
        }
    }
    return 0;
}
static int place(int i, struct dpyinfo *d)
{
    memset(d, 0, sizeof *d);
    d->size = sizeof *d;
    return dpy_info(win[i].id, d) >= 0;
}

/* ---- the tests ---- */
static void t_window(void)
{
    struct res o = { 0 }, c = { 0 };
    for (int k = 0; k < 5 && !stop; k++) {
        settle();
        begin();
        if (win_open(0, 40, 40, WW, WH, 4) <= 0) {
            skip("open", "no window could be opened");
            return;
        }
        finish(&o, 200);
        settle();
        begin();
        win_close(0);
        finish(&c, 200);
    }
    say("open", "a window of 400 x 150 opens", &o);
    say("close", "it closes", &c);
}
static void t_redraw(void)
{
    struct res r = { 0 };
    for (int k = 0; k < 10 && !stop; k++) {
        begin();
        paint(0, 0, 0, win[0].w, win[0].h);
        finish(&r, (u32)quiet_ms);
    }
    say("redraw", "its inside drawn again, 14 lines", &r);
}
static void t_drag(void)
{
    struct res r = { 0 }, e = { 0 };
    struct dpyinfo d;
    if (!place(0, &d))
        return;
    point(d.ix + d.w / 2, (d.y + d.iy) / 2, 0);
    begin();
    mouse(0, 0, 1);
    finish(0, (u32)quiet_ms);
    for (int k = 0; k < 20 && !stop; k++) {
        begin();
        mouse(k < 10 ? 10 : -10, k < 10 ? 3 : -3, 1);
        finish(&r, (u32)quiet_ms);
    }
    begin();
    mouse(10, 3, 1);
    mouse(0, 0, 0);
    finish(&e, (u32)quiet_ms);
    say("drag", "the window follows the mouse, a step", &r);
    say("drop", "and is let go", &e);
}
static void t_size(void)
{
    static const signed char in[] = { 1, 3, 0, 5, -3, -8 };
    struct dpyinfo d, n;
    int k = 0;
    settle();
    for (; k < 6 && !stop; k++) {       /* (where the frame's corner takes hold differs between the looks) */
        if (!place(0, &d))
            return;
        point(d.ix + d.w + in[k], d.iy + d.h + in[k], 0);
        mouse(0, 0, 1);
        sys_sleep(5);
        mouse(8, 8, 1);
        sys_sleep(5);
        mouse(0, 0, 0);
        settle();
        if (place(0, &n) && n.w != d.w)
            break;
    }
    if (k == 6) {
        skip("size", "the window's corner was not found");
        return;
    }
    struct res r = { 0 }, e = { 0 };
    place(0, &d);
    point(d.ix + d.w + in[k], d.iy + d.h + in[k], 0);
    begin();
    mouse(0, 0, 1);
    finish(0, (u32)quiet_ms);
    for (int j = 0; j < 10 && !stop; j++) {
        begin();
        mouse(j < 5 ? -12 : 12, j < 5 ? -4 : 4, 1);
        finish(&r, (u32)quiet_ms);
    }
    begin();
    mouse(-8, -8, 1);
    mouse(0, 0, 0);
    finish(&e, (u32)quiet_ms);
    say("size", "its corner is pulled, a step", &r);
    say("sized", "and is let go", &e);
}
static int inside(const struct dpyinfo *d, int x, int y) { return x >= d->x - 2 && x < d->ix + d->w + 8 && y >= d->y - 2 && y < d->iy + d->h + 8; }
static int spot(const struct dpyinfo *d, const struct dpyinfo *o, int *x, int *y)       /* a place in D's inside that O does not cover */
{
    for (int k = 0; k < 4; k++) {
        *x = k & 1 ? d->ix + d->w - 8 : d->ix + 8, *y = k & 2 ? d->iy + d->h - 8 : d->iy + 8;
        if (!inside(o, *x, *y))
            return 1;
    }
    return 0;
}
static void t_front(void)                       /* two windows, each brought to the front in turn */
{
    struct res r = { 0 };
    struct dpyinfo a, b;
    if (!place(0, &a) || win_open(1, a.x + 60, a.y + 30, WW, WH, 6) <= 0)
        return;
    settle();
    int ax, ay, bx, by;
    if (!place(0, &a) || !place(1, &b) || !spot(&a, &b, &ax, &ay) || !spot(&b, &a, &bx, &by)) {
        skip("front", "the two windows lie on each other");
        win_close(1);
        return;
    }
    for (int k = 0; k < 8 && !stop; k++) {
        point(k & 1 ? bx : ax, k & 1 ? by : ay, 0);
        settle();
        begin();
        mouse(0, 0, 1);
        finish(&r, (u32)quiet_ms);
        mouse(0, 0, 0);
    }
    say("front", "a window behind is clicked to the front", &r);
    win_close(1);
}
static void t_cover(void)
{
    struct res o = { 0 }, c = { 0 };
    for (int k = 0; k < 3 && !stop; k++) {
        settle();
        begin();
        if (win_open(1, 0, 0, dpy_w, dpy_h, 5) <= 0)
            return;
        finish(&o, (u32)quiet_ms);
        begin();
        win_close(1);
        finish(&c, (u32)quiet_ms);
    }
    say("cover", "a window as large as the screen opens", &o);
    say("uncover", "it closes: everything drawn again", &c);
}
static void t_menu(void)
{
    struct res o = { 0 }, c = { 0 };
    for (int k = 0; k < 5 && !stop; k++) {
        u8 up = 0xE6, down[3] = { 0x66, 0x40, 0xC0 };
        settle();
        begin();
        sys_coninput(con, CONI_RAW, down, 3);   /* Amiga+Space */
        sys_coninput(con, CONI_RAW, &up, 1);
        finish(&o, (u32)quiet_ms);
        begin();
        key(0x45);                              /* Esc */
        finish(&c, (u32)quiet_ms);
    }
    say("menu", "the desktop's menu opens", &o);
    say("menu-off", "it closes", &c);
}
static void t_pointer(void)
{
    u32 s[NST];
    struct res r = { 0 };
    point(60, 60, 0);
    settle();
    memset(s, 0, sizeof s);
    dpy_call(DPY_STAT, (u32)s, askbits | 1, 0, 0);      /* (from 0) */
    for (int k = 0; k < 20 && !stop; k++) {
        begin();
        mouse(k < 10 ? 9 : -9, 2, 0);
        finish(&r, (u32)quiet_ms);
    }
    stat(s);
    if (words > 12 && s[12])
        say("pointer", "the pointer moves, a step", &r);
    else
        skip("pointer", "moved by the chips, nothing is drawn");
}
static int has(const char *p) { int f = sys_open(p, O_RDONLY); if (f >= 0) sys_close(f); return f >= 0; }
static void t_term(const char *self, int zen)
{
    const char *term = zen && has("/bin/zenith-term") ? "/bin/zenith-term" : "/bin/term";
    char *av[] = { (char *)term, "-p", "40,40", "-r", "20", "-c", "60", "-t", "deskbench", "-e", (char *)self, "--lines", 0 };
    struct res o = { 0 }, k1 = { 0 }, l = { 0 };
    if (!has(term)) {
        skip("term", "no terminal is installed");
        return;
    }
    settle();
    begin();
    sys_setpriority(0, 0, 0);                   /* (the terminal and what it runs: as anybody's, not this one's 19) */
    int pid = sys_spawn(term, av, 0);
    sys_setpriority(0, 0, 19);
    if (pid < 0) {
        skip("term", "the terminal could not be started");
        return;
    }
    finish(&o, 2500);
    for (int k = 0; k < 12 && !stop; k++) {
        begin();
        key(0x20 + k % 8);                      /* a s d f ... */
        finish(&k1, (u32)quiet_ms);
    }
    for (int k = 0; k < 3; k++) {
        begin();
        key(0x44);                              /* Return: 100 lines */
        finish(&l, 300);
    }
    key(0x10), key(0x44);                       /* q: the end */
    for (int k = 0; k < 50 && sys_waitnb(pid) == -2; k++) {
        events();
        sys_sleep(10);
        if (k == 30)
            sys_kill(pid);
    }
    say("term", "a terminal starts", &o);
    say("key", "a typed key appears in it", &k1);
    say("lines", "100 lines are written in it", &l);
}
static int lines(void)                          /* (what the terminal runs) */
{
    char b[80];
    for (;;) {
        int n = sys_read(0, b, sizeof b);
        if (n <= 0 || b[0] == 'q')
            return 0;
        for (int i = 0; i < 100; i++)
            out("%3d The quick brown fox jumps over the lazy dog 012345\n", i);
    }
}

static const char USAGE[] = "usage: deskbench [-r] [-C CONSOLE]\n";
int main(int argc, char **argv)
{
    int cn = 1;
    char tty[24];
    if (argc == 2 && !strcmp(argv[1], "--lines"))
        return lines();
    zopt(argc, argv, USAGE);
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "-r"))
            raw = 1;
        else if (!strcmp(argv[i], "-C") && i + 1 < argc && (cn = atoi(argv[i + 1])) >= 1 && cn <= 10)
            i++;
        else {
            if (argv[i][0] == '-' && strcmp(argv[i], "-C"))
                zbadopt(argv[i], USAGE);
            dprintf(2, "%s", USAGE);
            return 2;
        }
    if (sys_getuid()) {
        dprintf(2, "deskbench: it types and moves the mouse, which only root may do for a program: sudo deskbench\n");
        return 1;
    }
    snprintf(tty, sizeof tty, "/dev/tty%d", cn);
    if ((con = sys_open(tty, O_RDWR)) < 0) {
        dprintf(2, "deskbench: %s: %s\n", tty, zstrerror(con));
        return 1;
    }
    int r = dpy_open("deskbench");
    if (r < 0) {
        dprintf(2, "deskbench: the desktop: %s\n", zstrerror(r));
        return 1;
    }
    struct dpycaps caps;
    memset(&caps, 0, sizeof caps);
    caps.size = sizeof caps;
    int zen = dpy_caps(&caps) >= 0 && (caps.flags & DPYCAP_SHARED);
    words = zen ? 17 : 15, askbits = zen ? 8 : 4;
    signal(SIGINT, on_end), signal(SIGTERM, on_end), signal(SIGHUP, on_end);
    memset(&mouse0, 0, sizeof mouse0);
    mouse0.size = sizeof mouse0;
    if (dpy_call(DPY_MOUSE, (u32)&mouse0, DPYMO_GET, 0, 0) >= 0) {
        struct dpymouse m = mouse0;
        m.speed = m.mult = 100;                 /* a count is a pixel */
        m.flags = 0;
        mouse_set = dpy_call(DPY_MOUSE, (u32)&m, DPYMO_SET, 0, 0) >= 0;
    }
    sys_setpriority(0, 0, 19);
    struct dpycard card;
    memset(&card, 0, sizeof card);
    card.size = sizeof card;
    int bits = dpy_card(&card, 0) >= 0 ? card.bits : 0;
    out("%sdesktop: %s, %u x %u, %s %d bits\n", raw ? "deskbench: " : "", zen ? "Zenith's server" : "the base server", dpy_w, dpy_h,
           bits ? "a graphics card," : "the chipset,", bits ? bits : dpy_depth);
    if (!raw)
        out("%-12s %-36s %7s %7s %9s %9s\n", "", "(leave the mouse and keyboard alone)", "ms", "worst", "px drawn", "to card");
    struct dpyinfo d;
    win_open(0, 40, 40, WW, WH, 4);
    for (int k = 0; k < 20 && (!place(0, &d) || !(d.state & WST_SHOWN)); k++) {
        events();
        sys_sleep(10);
    }
    if (!(d.state & WST_SHOWN)) {
        out("%sno desktop places windows here (only the login screen?)\n", raw ? "deskbench: " : "");
        stop = 2;
    }
    win_close(0);
    settle();
    if (!stop)
        t_window();
    if (!stop && win_open(0, 40, 40, WW, WH, 4) > 0) {
        settle();
        t_redraw();
        t_drag();
        t_size();
        t_front();
        win_close(0);
    }
    if (!stop) t_cover();
    if (!stop) t_menu();
    if (!stop) t_pointer();
    if (!stop) t_term(strchr(argv[0], '/') ? argv[0] : "/bin/deskbench", zen);
    mouse(0, 0, 0);
    if (mouse_set)
        dpy_call(DPY_MOUSE, (u32)&mouse0, DPYMO_SET, 0, 0);
    win_close(0), win_close(1);
    dpy_close();
    if (stop == 1)
        out("deskbench: stopped\n");
    return stop == 1 ? 130 : stop ? 1 : 0;
}
