/* SPDX-License-Identifier: GPL-2.0-only */
/* zdesk, the floating window manager of Zenix Desktop (DESIGN D38 step 5 and revision 2, docs/man/zdesk.txt).
 * Typed after logging in on a console, like startx: it starts the display server on that console (the service
 * "display") and becomes its window manager (DPY_WM_HELLO). It places new windows below the bar, raises and focuses
 * on a click, moves and resizes them (the server drags: an outline on a 68020/030, the whole window on a 68040/060),
 * closes, minimises and zooms them from their gadgets and from the keys of /etc/zdesk/keys, keeps nine workspaces,
 * and runs the bar and the desktop's icons. Leaving it (the Zenix menu's Log out, or SIGINT or SIGTERM) asks every
 * program on the desktop to end, and the console is text again. */
#include "zdesk.h"
#include "../mousefile.h"

struct zw zws[NZW];
int cur_ws = 1, focus_id, bar_id, desk_id, bar_h = 11, depth = 4, verbose;
struct dpyfont uf;
int fh = 8;
int tw(const char *s, int n) { return dpy_textw(&uf, s, n); }
void utext(int win, int x, int y, int fg, int bg, int attr, const char *s, int n)
{
    dpy_textf(win, &uf, x, y, fg, bg, attr, s, n);
}
volatile int quit;
static int ndrag = 0;                  /* the drag mode for DPY_WM_DRAG (DRAG_OUTLINE or 0) */
static int gad_img[NGAD];

struct zw *zw_get(int id)
{
    for (int i = 0; i < NZW; i++)
        if (zws[i].id && zws[i].id == id)
            return &zws[i];
    return 0;
}
static struct zw *zw_add(int id)
{
    struct zw *w = zw_get(id);
    if (w)
        return w;
    for (int i = 0; i < NZW; i++)
        if (!zws[i].id) {
            memset(&zws[i], 0, sizeof zws[i]);
            zws[i].id = id;
            zws[i].ws = cur_ws;
            return &zws[i];
        }
    dprintf(2, "zdesk: more than %d windows: window %d is shown where the server puts it\n", NZW, id);
    dpy_call(DPY_WM_SHOW, (u32)id, 0, 0, 0);
    return 0;
}
static void title_of(struct zw *w)
{
    struct dpyinfo in;
    if (dpy_info(w->id, &in) == 0) {
        memcpy(w->title, in.title, DPY_TITLE);
        w->pid = in.pid;
    }
}

void focus_win(int id)
{
    if (id > 0) {                       /* (focus first: the raise then paints what it uncovers in the active
                                         * look, and the title bar is not painted twice, D125) */
        dpy_call(DPY_WM_FOCUS, (u32)id, 0, 0, 0);
        dpy_call(DPY_WM_STACK, (u32)id, 0, 0, 0);
    } else
        dpy_call(DPY_WM_FOCUS, 0, 0, 0, 0);
    focus_id = id;
    bar_draw();
}
/* the window to focus after this one went: the last in the list on this workspace, shown */
static void focus_other(int gone)
{
    int id = 0;
    for (int i = 0; i < NZW; i++)
        if (zws[i].id && zws[i].id != gone && zws[i].ws == cur_ws && !zws[i].min)
            id = zws[i].id;
    focus_win(id);
}

/* ---- running programs ---- */
/* the programs run() started, reaped by their pids while an Amiga menu program is watched (D57 18: the general
 * reap, any child, would take that program's status before ami_tick asks for it) */
#define NRUN 16
/* (audit 2026-12-24, desktop-02) what run() started is watched for fifteen seconds: one that ends in that time with a
 * status other than 0, before any new window appeared, is named in a notice (a program that could not be loaded:
 * with the kernel's reason). Before, the click on the menu or the icon simply did nothing. */
static struct { int pid; u32 t0, wins; char name[24]; } runs[NRUN];
static u32 wins_new;                    /* windows of programs that appeared so far */
static void run_name(const char *cmd, char *out, u32 cap)
{
    const char *b = cmd;
    u32 n = 0;
    for (const char *q = cmd; *q && *q != ' '; q++)
        if (*q == '/') b = q + 1;
    while (b[n] && b[n] != ' ') n++;
    snprintf(out, cap, "%.*s", (int)(n < cap - 1 ? n : cap - 1), b);
}
static void run_note(int pid, const char *cmd)
{
    for (int i = 0; i < NRUN; i++)
        if (!runs[i].pid) {
            runs[i].pid = pid;
            runs[i].t0 = sys_ticks();
            runs[i].wins = wins_new;
            run_name(cmd, runs[i].name, sizeof runs[i].name);
            return;
        }
}
static void run_ended(int i, int st)
{
    char t[120];
    if (st <= 0 || quit || (u32)(sys_ticks() - runs[i].t0) > 1500 || runs[i].wins != wins_new)
        return;
    if (st >= 128)
        snprintf(t, sizeof t, "%s was ended by a fault or a signal (status %d).", runs[i].name, st);
    else
        snprintf(t, sizeof t, "%s ended with an error (status %d).\nIts words are in the log.", runs[i].name, st);
    if (verbose)
        dprintf(1, "zdesk: notice %s: status %d\n", runs[i].name, st);
    notice("Could not start", t);
}
void run(const char *cmd)
{
    if (!cmd || !*cmd)
        return;
    char *argv[] = { "/bin/sh", "-c", (char *)cmd, 0 };
    int pid = sys_spawn("/bin/sh", argv, 0);
    if (pid < 0) {
        char t[120], nm[24];
        dprintf(2, "zdesk: %s: %s\n", cmd, zwhy("cannot start"));
        run_name(cmd, nm, sizeof nm);
        snprintf(t, sizeof t, "%s: %s", nm, zwhy("the program could not be loaded"));
        notice("Could not start", t);
    } else
        run_note(pid, cmd);
}
/* an Amiga program from the Amiga menu (D57 18): its error output through a pipe of zdesk's, passed on to zdesk's
 * own error output as it comes (as before), its last 512 bytes kept; when it ends with an error (a status other than
 * 0, or text there when its status went to the general reap), those last lines are shown in a notice, so a program
 * that stops says why on the screen and not only in zdesk's output. The pipe is read until its end, also after the
 * program's shell ended (a program that detached may still write: never a broken pipe for it) */
#define NAMI 8
#define AMIBUF 512
static struct ami { int pid, fd, st; char label[32]; char *buf; int n; } amis[NAMI];
void run_amiga(const char *label, const char *cmd)
{
    struct ami *a = 0;
    for (int i = 0; i < NAMI && !a; i++)
        if (!amis[i].pid && amis[i].fd <= 0 && !amis[i].buf)
            a = &amis[i];
    int fd[2];
    char *buf = a ? malloc(AMIBUF) : 0;
    if (!buf || sys_pipe(fd) < 0) {     /* (no room: started as any other) */
        free(buf);
        run(cmd);
        return;
    }
    /* (D57 19.4) no terminal here: a CLI program's Input() and Output() are a console window */
    u32 n = (u32)strlen(cmd) + 32;
    char *line = malloc(n);
    if (line)
        snprintf(line, n, "export ZINE_CONSOLE=window; %s", cmd);
    char *argv[] = { "/bin/sh", "-c", line ? line : (char *)cmd, 0 };
    int io[3] = { 0, 1, fd[1] };
    int pid = sys_spawn("/bin/sh", argv, io);
    free(line);
    sys_close(fd[1]);
    if (pid < 0) {
        dprintf(2, "zdesk: %s: %s\n", cmd, zwhy("cannot start"));
        sys_close(fd[0]);
        free(buf);
        return;
    }
    a->pid = pid, a->fd = fd[0], a->st = -2, a->buf = buf, a->n = 0;
    snprintf(a->label, sizeof a->label, "%s", label && *label ? label : "Amiga program");
}
static void ami_poll(struct pollfd *p, int *n)
{
    for (int i = 0; i < NAMI; i++)
        if (amis[i].fd > 0) {
            p[*n].fd = amis[i].fd;
            p[*n].events = POLLIN;
            p[*n].revents = 0;
            (*n)++;
        }
}
/* what is in its pipe now: passed on, the last AMIBUF - 1 bytes kept; the pipe's end closes it */
static void ami_read(struct ami *a)
{
    char t[256];
    for (int k = 0; k < 8; k++) {       /* (at most 2 KB a turn: a program that never stops writing does not keep the
                                         * desktop from its events) */
        struct pollfd p = { a->fd, POLLIN, 0 };
        if (sys_evwait(&p, 1, 0) <= 0)
            return;
        int r = sys_read(a->fd, t, sizeof t);
        if (r <= 0) {
            sys_close(a->fd);
            a->fd = 0;
            return;
        }
        sys_write(2, t, (u32)r);
        if (r >= AMIBUF - 1)
            memcpy(a->buf, t + r - (AMIBUF - 1), AMIBUF - 1), a->n = AMIBUF - 1;
        else {
            if (a->n + r > AMIBUF - 1) {
                int drop = a->n + r - (AMIBUF - 1);
                memmove(a->buf, a->buf + drop, (u32)(a->n - drop));
                a->n -= drop;
            }
            memcpy(a->buf + a->n, t, (u32)r);
            a->n += r;
        }
    }
}
static void ami_ended(struct ami *a)
{
    int st = a->st, n = a->n, full = n == AMIBUF - 1;
    char *b = a->buf;
    b[n] = 0;
    while (n && (b[n - 1] == '\n' || b[n - 1] == ' '))
        b[--n] = 0;
    if (!quit && (st > 0 || (st == -1 && n && !getenv("ZINE_GDEBUG")))) {     /* (not while the session ends) */
        char *t = b;
        if (full && strchr(t, '\n'))
            t = strchr(t, '\n') + 1;   /* (a line cut at the front left out) */
        if (!*t)
            t = st == 139 ? "ended by a fault" : "ended with an error";
        if (verbose)
            dprintf(1, "zdesk: notice %s: status %d\n", a->label, st);
        notice(a->label, t);
    }
}
static void ami_tick(void)
{
    for (int i = 0; i < NAMI; i++) {
        struct ami *a = &amis[i];
        if (a->fd > 0)
            ami_read(a);
        if (a->pid) {                   /* its status: before the general reap takes it */
            int st = sys_waitnb(a->pid);
            if (st == -2)
                continue;
            a->pid = 0, a->st = st;
            if (a->fd > 0)
                ami_read(a);            /* (what it wrote before it ended) */
            ami_ended(a);
        }
        if (!a->pid && a->fd <= 0 && a->buf) {
            free(a->buf);
            a->buf = 0;
        }
    }
}
static void reap(void)
{
    ami_tick();                         /* the Amiga menu's programs first: their status is wanted */
    int watched = 0;
    for (int i = 0; i < NAMI; i++)
        watched |= amis[i].pid != 0;
    for (int i = 0; i < NRUN; i++) {
        int st;
        if (runs[i].pid && (st = sys_waitnb(runs[i].pid)) != -2) {
            run_ended(i, st);
            runs[i].pid = 0;
        }
    }
    while (!watched && sys_waitnb(-1) >= 0)     /* the other programs it started that ended (any child: only while no
                                                 * Amiga menu program's status is waited for) */
        ;
}

void own_window(int id, const char *title, int x, int y, int w, int h)
{
    struct zw *z = zw_add(id);
    if (!z)
        return;
    z->own = 1;
    strncpy(z->title, title, DPY_TITLE - 1);
    dpy_call(DPY_WM_PLACE, (u32)id, (u32)(unsigned short)x << 16 | (unsigned short)y, (u32)w << 16 | (u32)h, 0);
    focus_win(id);
}
void own_window_quiet(int id, const char *title, int x, int y, int w, int h)     /* (the same, the focus left alone) */
{
    struct zw *z = zw_add(id);
    if (!z)
        return;
    z->own = 1;
    strncpy(z->title, title, DPY_TITLE - 1);
    dpy_call(DPY_WM_PLACE, (u32)id, (u32)(unsigned short)(x < 0 ? 0 : x) << 16 | (unsigned short)y, (u32)w << 16 | (u32)h, 0);
    dpy_call(DPY_WM_STACK, (u32)id, 0, 0, 0);
}

/* ---- placing ---- */
static int frame_w(int iw) { return th.st.left + iw + th.st.right; }
static int frame_h(int ih) { return th.st.top + ih + th.st.bottom; }
static void place_new(struct zw *w, const struct dpyev *e)
{
    static int casc;
    int iw = e->w, ih = e->h;
    if (frame_w(iw) > dpy_w) iw = dpy_w - th.st.left - th.st.right;
    if (frame_h(ih) > dpy_h - bar_h) ih = dpy_h - bar_h - th.st.top - th.st.bottom;
    int x = e->x >= 0 ? e->x : 32 + 24 * (casc % 6);
    int y = e->y >= bar_h ? e->y : bar_h + 8 + 12 * (casc % 6);
    if (e->x < 0) casc++;
    if (x + frame_w(iw) > dpy_w) x = dpy_w - frame_w(iw);
    if (y + frame_h(ih) > dpy_h) y = dpy_h - frame_h(ih);
    if (x < 0) x = 0;
    if (y < bar_h) y = bar_h;
    dpy_call(DPY_WM_PLACE, (u32)w->id, (u32)(unsigned short)x << 16 | (unsigned short)y, (u32)iw << 16 | (u32)ih, 0);
}

/* ---- workspaces (D38 revision 2) ---- */
void workspace(int n)
{
    if (n < 1 || n > 9 || n == cur_ws)
        return;
    menu_close();
    for (int i = 0; i < NZW; i++) {
        struct zw *w = &zws[i];
        if (!w->id || w->min)
            continue;
        if (w->ws == cur_ws)
            dpy_call(DPY_WM_HIDE, (u32)w->id, HIDE_WORKSPACE, 0, 0);
    }
    cur_ws = n;
    for (int i = 0; i < NZW; i++) {
        struct zw *w = &zws[i];
        if (w->id && !w->min && w->ws == cur_ws)
            dpy_call(DPY_WM_SHOW, (u32)w->id, 0, 0, 0);
    }
    dprintf(1, "zdesk: workspace %d\n", n);
    focus_other(0);
}
static void sendto(int n)
{
    struct zw *w = zw_get(focus_id);
    if (!w || n < 1 || n > 9 || n == w->ws)
        return;
    w->ws = n;
    if (n != cur_ws)
        dpy_call(DPY_WM_HIDE, (u32)w->id, HIDE_WORKSPACE, 0, 0);
    focus_other(w->id);
}
static void minimise(int id)
{
    struct zw *w = zw_get(id);
    if (!w || w->min)
        return;
    w->min = 1;
    dpy_call(DPY_WM_HIDE, (u32)id, HIDE_MINIMISE, 0, 0);
    focus_other(id);
}
static void zoom(int id)
{
    struct zw *w = zw_get(id);
    struct dpyinfo in;
    if (!w || dpy_info(id, &in) < 0)
        return;
    if (w->zoomed) {
        dpy_call(DPY_WM_PLACE, (u32)id, (u32)(unsigned short)w->ox << 16 | (unsigned short)w->oy, (u32)w->ow << 16 | w->oh, 0);
        w->zoomed = 0;
    } else {
        w->ox = in.x; w->oy = in.y; w->ow = in.w; w->oh = in.h;
        int iw = dpy_w, ih = dpy_h - bar_h - th.st.top - th.st.bottom;
        dpy_call(DPY_WM_PLACE, (u32)id, (u32)(unsigned short)-th.st.left << 16 | (u32)bar_h, (u32)iw << 16 | (u32)ih, 0);   /* the whole width: the side borders are outside */
        w->zoomed = 1;
    }
}
static void nudge(int id, int dx, int dy, int dw, int dh)
{
    struct dpyinfo in;
    if (id <= 0 || dpy_info(id, &in) < 0)
        return;
    int x = in.x + dx, y = in.y + dy, w = in.w + dw, h = in.h + dh;
    if (y < bar_h) y = bar_h;
    if (w < 16) w = 16;
    if (h < 8) h = 8;
    dpy_call(DPY_WM_PLACE, (u32)id, (u32)(unsigned short)x << 16 | (unsigned short)y, (u32)w << 16 | (u32)h, dw || dh ? DPYPL_NEAR : 0);
}
static void next_window(void)
{
    int first = 0, after = 0, seen = 0;
    for (int i = 0; i < NZW; i++) {
        struct zw *w = &zws[i];
        if (!w->id || w->ws != cur_ws || w->min || w->id == bar_id || w->id == desk_id || menu_win(w->id))
            continue;
        if (!first) first = w->id;
        if (seen && !after) after = w->id;
        if (w->id == focus_id) seen = 1;
    }
    if (after || first)
        focus_win(after ? after : first);
}

/* ---- keys: the grabs, and the menu's own while it has the keyboard ---- */
void grabs_set(int menu)
{
    static struct dpykey g[NKEY + 8];
    int n = 0;
    for (int i = 0; i < nkeys; i++)
        g[n++] = (struct dpykey){ keys[i].code, keys[i].action == A_MENU ? DPYK_HOLD : 0, keys[i].mask, keys[i].qual,
                                  (unsigned short)i };    /* (DPYK_HOLD: the keys after it wait for the menu's grabs) */
    if (menu) {
        static const u8 mk[] = { 0x4C, 0x4D, 0x4E, 0x4F, 0x44, 0x43, 0x45 };
        for (u32 i = 0; i < sizeof mk; i++)
            g[n++] = (struct dpykey){ mk[i], 0, 0, 0, (unsigned short)(1000 + mk[i]) };
    }
    dpy_call(DPY_WM_GRAB, (u32)g, (u32)n, 0, 0);
}
static void action(int k)
{
    if (k >= 1000) {
        menu_key(k - 1000);
        return;
    }
    if (k < 0 || k >= nkeys)
        return;
    struct key *y = &keys[k];
    switch (y->action) {
    case A_TERMINAL: run("term"); break;
    case A_RUN: run(y->cmd); break;
    case A_CLOSE: if (focus_id > 0) dpy_call(DPY_WM_CLOSE, (u32)focus_id, 0, 0, 0); break;
    case A_MIN: if (focus_id > 0) minimise(focus_id); break;
    case A_NEXT: next_window(); break;
    case A_MENU: menu_keyboard(); break;
    case A_MOVE: nudge(focus_id, y->a, y->b, 0, 0); break;
    case A_RESIZE: nudge(focus_id, 0, 0, y->a, y->b); break;
    case A_WORKSPACE: workspace(y->a); break;
    case A_SENDTO: sendto(y->a); break;
    case A_LOGOUT: logout(); break;
    case A_ABOUT: about(); break;
    case A_ZOOM: if (focus_id > 0) zoom(focus_id); break;
    }
}

static void screen_changed(int font);

/* ---- the server's events ---- */
static int own(int id) { return id == bar_id || id == desk_id || menu_win(id) || (about_id() && id == about_id()) ||
                                (notice_id() && id == notice_id()); }
static void frame_click(const struct dpyev *e)
{
    if (e->arg == 2) {                  /* the right button on a frame: the menus, the Workbench way */
        menu_hold(2);
        return;
    }
    if (e->arg != 1)
        return;
    switch (e->code) {
    case FP_CLOSE: dpy_call(DPY_WM_CLOSE, e->win, 0, 0, 0); break;
    case FP_MIN: minimise(e->win); break;
    case FP_ZOOM: zoom(e->win); break;
    case FP_SIZE: focus_win(e->win); dpy_call(DPY_WM_DRAG, e->win, DRAG_RESIZE | (u32)ndrag, 0, 0); break;
    case FP_TITLE: focus_win(e->win); dpy_call(DPY_WM_DRAG, e->win, DRAG_MOVE | (u32)ndrag, 0, 0); break;
    default: focus_win(e->win); break;
    }
}
static void event(const struct dpyev *e)
{
    if (verbose && e->type != EV_EXPOSE)
        dprintf(1, "zdesk: event %d win %d code %d arg %d at %d,%d\n", e->type, e->win, e->code, e->arg, e->x, e->y);
    switch (e->type) {
    case EV_WM_NEW: {
        struct zw *w = zw_add(e->win);
        if (!w)
            break;
        w->part = (e->arg & 0x800) != 0;
        title_of(w);
        if (!w->own)
            wins_new++;                 /* (a program's window: what run() watches has started) */
        if (e->arg & 0x100) {           /* there before zdesk: on this workspace as it is */
            focus_win(w->id);
            break;
        }
        place_new(w, e);
        if (e->arg & 0x400) {           /* (D57 22.19) behind the others, not active: a program's icon */
            dpy_call(DPY_WM_SHOW, (u32)w->id, 0, 0, 0);
            bar_draw();
            break;
        }
        if (e->arg & 0x200) {           /* (D57 22.6) its program keeps the keys where they are: on top, not active */
            dpy_call(DPY_WM_STACK, (u32)w->id, 0, 0, 0);
            dpy_call(DPY_WM_SHOW, (u32)w->id, 0, 0, 0);
            bar_draw();
            break;
        }
        dpy_call(DPY_WM_FOCUS, (u32)w->id, 0, 0, 0);    /* (the focus first: shown in the active look at once, its
                                                         * title bar not painted twice: desktop-18 of 2026-12-24) */
        dpy_call(DPY_WM_SHOW, (u32)w->id, 0, 0, 0);
        focus_win(w->id);
        break;
    }
    case EV_WM_GONE: {
        struct zw *w = zw_get(e->win);
        if (w)
            w->id = 0;
        if (focus_id == e->win)
            focus_other(e->win);
        else
            bar_draw();
        break;
    }
    case EV_WM_TITLE: {
        struct zw *w = zw_get(e->win);
        if (w) {
            title_of(w);
            bar_draw();
        }
        break;
    }
    case EV_WM_MENU:
        if (e->win == focus_id) {
            extern void bar_menus_changed(void);
            bar_menus_changed();
        }
        break;
    case EV_WM_SIZE:
        dpy_call(DPY_WM_PLACE, e->win, (u32)(unsigned short)e->x << 16 | (unsigned short)e->y, (u32)e->w << 16 | e->h, 0);
        break;
    case EV_WM_FRAME:
        menu_close();
        frame_click(e);
        break;
    case EV_WM_CLICK:
        if (own(e->win))
            break;                      /* zdesk's own windows: their EV_BUTTON */
        menu_close();
        if (e->code == 2) {
            menu_hold(2);
            break;
        }
        if (e->win != focus_id)
            focus_win(e->win);
        break;
    case EV_WM_KEY:
        action(e->arg);
        break;
    case EV_WM_DRAGEND:
        break;
    case EV_SCREEN:                     /* a new mode or font (a preferences program): the bar and the frames follow */
        if (e->win == bar_id || !e->win)
            screen_changed(e->code & DPYS_FONT);
        break;
    default:                            /* events for zdesk's own windows */
        if (e->win == desk_id) {
            if (e->type == EV_BUTTON && (e->code & 0x7F) == 2 && !(e->code & 0x80)) {
                menu_close();
                menu_hold(2);
            } else {
                if (e->type == EV_BUTTON && !(e->code & 0x80))
                    menu_close();       /* a press elsewhere closes a menu (a release may be a held menu's own) */
                desk_event(e);
            }
        } else if (e->win == bar_id || menu_win(e->win))
            bar_event(e);
        else if (about_id() && e->win == about_id())
            about_event(e);
        else if (notice_id() && e->win == notice_id())
            notice_event(e);
    }
}

/* ---- the style: the theme's frame and pens for this screen and font (at the start, and again when the font or the
 * theme changes: docs/d38-desktop.md "Preferences") ---- */
static u8 top0, title0;                 /* the theme's own frame top and title bar (before the font's growth) */
static void restyle(void)
{
    /* the desktop's font: a taller one makes the bar and the title bars taller by the difference (a shorter one keeps
     * them, the text centred in its room) */
    dpy_font(DPYF_UI, &uf);
    fh = uf.height ? uf.height : 8;
    bar_h = 11;
    th.st.top = top0;
    th.st.title = title0;
    if (fh > 8) {
        int d = fh - 8;
        bar_h += d;
        if (th.st.title && th.st.title + d <= 64 && th.st.top + d <= 64) {
            th.st.title = (unsigned char)(th.st.title + d);
            th.st.top = (unsigned char)(th.st.top + d);
        }
    }
    /* the style: the theme's pens as this screen shows them, its gadgets as images */
    struct dpystyle st = th.st;
    int r;
    if (depth < 4) {
        for (int i = 0; i < 2; i++) {
            st.border[i] = (u8)pen_shown(st.border[i]);
            st.bar[i] = (u8)pen_shown(st.bar[i]);
            st.text[i] = (u8)pen_over(st.text[i], st.bar[i]);
        }
        st.light = (u8)pen_shown(st.light); st.dark = (u8)pen_shown(st.dark);
        st.shadowc = (u8)pen_shown(st.shadowc); st.stripes = st.stripes ? (u8)pen_shown(st.stripes) : 0;
    }
    for (int g = 0; g < NGAD; g++) {
        if (!th.gadh[g]) {
            if (gad_img[g] > 0)
                dpy_image_free(gad_img[g]);
            gad_img[g] = 0;
            continue;
        }
        static u8 buf[2 * 12 * 5];
        int wpr = 2;
        memset(buf, 0, sizeof buf);
        for (int y = 0; y < th.gadh[g]; y++)
            for (int x = 0; x < th.gadw[g] && th.gad[g][y][x]; x++) {
                char c = th.gad[g][y][x];
                if (c == '.' || c == ' ')
                    continue;
                int p = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 1;
                p = pen_shown(p);
                for (int pl = 0; pl < depth; pl++)
                    if (p >> pl & 1)
                        buf[(pl * th.gadh[g] + y) * wpr + (x >> 3)] |= (u8)(0x80 >> (x & 7));
                buf[(depth * th.gadh[g] + y) * wpr + (x >> 3)] |= (u8)(0x80 >> (x & 7));
            }
        if (gad_img[g] > 0)
            dpy_image_free(gad_img[g]);
        gad_img[g] = dpy_image_new(th.gadw[g], th.gadh[g], depth, IMG_MASK, buf);
        st.gad[g] = (unsigned short)(gad_img[g] > 0 ? gad_img[g] : 0);
    }
    if (th.drag < 0) {                  /* D38 question 3: by the CPU */
        u32 zi[7];
        st.drag = sys_machine(zi, 7) == 0 && (zi[UZI_ATTN] & UZA_FASTCPU) ? 0 : DRAG_OUTLINE;
    } else
        st.drag = (u8)th.drag;
    ndrag = st.drag;
    pens_palette(&st);
    if ((r = dpy_call(DPY_WM_STYLE, (u32)&st, 0, 0, 0)) < 0)
        dprintf(2, "zdesk: the theme %s's frame was refused (%d): the server's own is used\n", th.name, r);
}
/* EV_SCREEN: a new mode (the bar the screen's width) or font (the bar's and the title bars' height, the style) */
static void screen_changed(int font)
{
    menu_close();
    menu_cache_drop();                  /* (D125: the kept menus' pixels are the old mode's, depth's or font's) */
    if (font || dpy_depth != depth) {   /* D62: a new depth: the pens and the gadgets' pictures again */
        depth = dpy_depth;
        restyle();
    }
    dpy_call(DPY_WM_PLACE, (u32)bar_id, 0, (u32)dpy_w << 16 | (u32)bar_h, 0);
    bar_redraw_all();
    desk_draw(0, 0, dpy_w, dpy_h);
    dprintf(1, "zdesk: screen %dx%d, font %s (%d lines: bar %d, title bar %d)\n", dpy_w, dpy_h,
            uf.name[0] ? uf.name : "8x8", fh, bar_h, th.st.title);
}
/* a session's screen (docs/d38-desktop.md "Preferences", D62): the mode, the depth and the font displayd shows when
 * zdesk starts are kept, and put back when it leaves, so a Use lasts for the session (under dlogin displayd outlives
 * it); the user's own ~/.config/screen/screen (or the older ~/.config/zdesk/screen) is applied at the start (/etc/screen
 * is displayd's own, read when it started) */
static int mode0 = -1, depth0, size0, scale0 = -1;     /* (D66: the scale as DPY_SCALE answers it, auto's flag kept) */
static char font0[DPY_FONTNAME];
static void screen_set(const char *path, int mode, int dep, const char *font, int size, int scale)
{
    char want[40];
    struct dpyfont f;
    int m = dpy_mode2(DPYM_ASK, DPYMD_ASK), r = 0;
    want[0] = 0;
    if (*font)
        snprintf(want, sizeof want, "%s %d", font, size);
    if (m < 0)                          /* an older server: the mode alone */
        m = dpy_mode(DPYM_ASK) | (dep ? dep : depth) << 8;
    if (m >= 0 && ((m & 0xFF) != mode || (dep && (m >> 8) != dep)))
        r = dep ? dpy_mode2(mode, dep) : dpy_mode(mode);
    if (size >= 0 && dpy_font(DPYF_UI, &f) == 0 && strcmp(f.name, want) && (m = dpy_fontset(font, size)) < 0)
        r = m;
    if (scale >= 0) {                   /* D66: the scale (the chipset's screen answers -ENODEV: not a card's, unsaid) */
        int w = (scale & DPYSCF_AUTO) || !(scale & 0xFF) ? DPYSC_AUTO : scale & 0xFF, q = dpy_scaleset(0);
        int same = q >= 0 && (w == DPYSC_AUTO ? (q & DPYSCF_AUTO) != 0 : !(q & DPYSCF_AUTO) && (q & 0xFF) == w);
        if (q >= 0 && !same && (m = dpy_scaleset(w)) < 0)
            r = m;
    }
    if (r < 0)                          /* displayd said what it could not do */
        dprintf(2, "zdesk: %s: %s\n", path, zstrerror(r) ? zstrerror(r) : "refused");
}
static void apply_saved(void)
{
    char path[ZPATH_MAX], font[DPY_FONTNAME];
    int mode, dep, size;
    struct dpyfont f;
    int m = dpy_mode2(DPYM_ASK, DPYMD_ASK);
    mode0 = m >= 0 ? m & 0xFF : dpy_mode(DPYM_ASK);
    depth0 = m >= 0 ? m >> 8 : 0;
    if (dpy_font(DPYF_UI, &f) == 0 && f.name[0] && strlen(f.name) < sizeof font0) {
        strcpy(font0, f.name);          /* "NAME SIZE" */
        char *sp = strrchr(font0, ' ');
        if (sp) {
            *sp = 0;
            size0 = atoi(sp + 1);
        }
    }
    scale0 = dpy_scaleset(0);           /* D66 (-ENODEV on the chipset: nothing to put back) */
    if (scale0 < 0)
        scale0 = -1;
    int scale;
    if (conf_screen(path, &mode, &dep, font, &size, &scale) == 0)
        screen_set(path, mode, dep, font, size, scale0 >= 0 ? scale : -1);
}
/* D61 (docs/d61-mouse.md 6): the mouse file (the user's, else the system's) and its pointer applied when the session
 * starts; what displayd had is put back when it ends, as the screen's mode and font are */
static struct dpymouse mouse0;
static int mouse0_ok;
static void mouse_start(void)
{
    char path[ZPATH_MAX], ptr[MF_NAME];
    struct dpymouse m;
    mouse0_ok = dpy_call(DPY_MOUSE, (u32)&mouse0, DPYMO_GET, 0, 0) == 0;
    m = mouse0;
    conf_file("mouse", path);
    dpy_mousefile(path, &m, ptr, "zdesk");
    if (ptr[0])
        dpy_pointerfile(ptr, &m, "zdesk");
    int r = dpy_call(DPY_MOUSE, (u32)&m, DPYMO_SET, 0, 0);
    if (r < 0)
        dprintf(2, "zdesk: %s: %s\n", path, zstrerror(r) ? zstrerror(r) : "refused");
}

/* SIGHUP: the theme read again (a preferences program's Test, Use, Save, Cancel of the colours): the session's
 * ~/.config/zdesk/theme.use first (deskprefs' Test and Use; removed when a session starts and ends, as AmigaOS's ENV:
 * beside its ENVARC:), else the saved theme */
static volatile int hup;
static void on_hup(int sig) { (void)sig; hup = 1; }
static char *session_theme(char *buf)
{
    const char *h = getenv("HOME");
    if (!h || strlen(h) + 32 >= ZPATH_MAX)
        return 0;
    strcpy(buf, h);
    strcat(buf, "/.config/zdesk/theme.use");
    return buf;
}
static void theme_again(void)
{
    char path[ZPATH_MAX], name[16];
    int fd = session_theme(path) ? sys_open(path, O_RDONLY) : -1, n = fd < 0 ? 0 : sys_read(fd, name, 15);
    if (fd >= 0)
        sys_close(fd);
    while (n > 0 && (name[n - 1] == '\n' || name[n - 1] == ' ' || name[n - 1] == '\r'))
        n--;
    name[n > 0 ? n : 0] = 0;
    hup = 0;
    if (conf_theme(n > 0 ? name : 0) < 0)
        return;                         /* said (not even flat could be read): the frames as they were */
    top0 = th.st.top;
    title0 = th.st.title;
    menu_close();
    menu_cache_drop();                  /* (D125: the kept menus are the old theme's) */
    restyle();
    bar_redraw_all();
    desk_draw(0, 0, dpy_w, dpy_h);
    dprintf(1, "zdesk: theme %s\n", th.name);
}

/* ---- leaving (audit 2026-12-24, desktop-05; docs/man/zdesk.txt): Log out asks every program's windows to close, as
 * their close gadgets do (the program decides, and asks about unsaved work itself). The session ends when the last
 * has gone; windows still open after two seconds are brought to this workspace and named in a question, "Stay" and
 * "Log out anyway": only the second ends programs that did not close. ---- */
static int leaving, lpids[NZW], nlpid, lshown;
static int then;                        /* LV_*: what follows the session's end */
int bm_menu, bm_amigaos;
static const char *const lv_title[] = { "Log out", "Restart", "Restart", "Restart", "Shut down" };
static const char *const lv_any[] = { "Log out anyway", "Restart anyway", "Restart anyway", "Restart anyway", "Shut down anyway" };
static const char *const lv_by[] = { "logging out", "restarting", "restarting", "restarting", "shutting down" };
static u32 t_asked;
static void pid_add(int pid)
{
    if (pid <= 0 || pid == sys_getpid())
        return;
    for (int i = 0; i < nlpid; i++)
        if (lpids[i] == pid)
            return;
    if (nlpid < NZW)
        lpids[nlpid++] = pid;
}
static int still(char *text, int cap)   /* the programs' windows still open; their titles into text (four at most) */
{
    int n = 0, k = 0;
    if (text)
        k = snprintf(text, (u32)cap, "These windows have not closed:\n");
    for (int i = 0; i < NZW; i++)
        if (zws[i].id && !own(zws[i].id)) {
            pid_add(zws[i].pid);
            if (text && n < 4 && k < cap - 70)
                k += snprintf(text + k, (u32)(cap - k), " %.60s\n", zws[i].title[0] ? zws[i].title : "(no name)");
            n++;
        }
    if (text && n > 4 && k < cap - 40)
        k += snprintf(text + k, (u32)(cap - k), " and %d more\n", n - 4);
    if (text && k < cap - 60)
        snprintf(text + k, (u32)(cap - k), "Unsaved work in them is lost by %s.", lv_by[then]);
    return n;
}
static void logout_(void);
static void leave_answer(int anyway)
{
    lshown = 0;
    if (anyway) {
        dprintf(1, "zdesk: log out anyway: %d windows did not close\n", still(0, 0));
        quit = 1;
    } else {
        leaving = 0;
        then = LV_LOGOUT;
        dprintf(1, "zdesk: staying: %d windows did not close\n", still(0, 0));
    }
}
void leave(int t)
{
    if (!leaving)
        then = t;
    logout_();
}
void logout(void) { leave(LV_LOGOUT); }
static void logout_(void)
{
    if (leaving) {                      /* (asked twice: the windows asked again, and the question now) */
        for (int i = 0; i < NZW; i++)
            if (zws[i].id && !own(zws[i].id))
                dpy_call(DPY_WM_CLOSE, (u32)zws[i].id, 0, 0, 0);
        t_asked = sys_ticks() - 200;
        return;
    }
    menu_close();
    nlpid = 0;
    if (!still(0, 0)) {
        quit = 1;
        return;
    }
    for (int i = 0; i < NZW; i++)
        if (zws[i].id && !own(zws[i].id))
            dpy_call(DPY_WM_CLOSE, (u32)zws[i].id, 0, 0, 0);
    leaving = 1;
    lshown = 0;
    t_asked = sys_ticks();
}
static void leave_poll(void)
{
    static char text[420];
    if (!leaving)
        return;
    int n = still(0, 0);
    if (!n) {
        if (lshown)
            notice_drop();
        quit = 1;
        return;
    }
    if ((u32)(sys_ticks() - t_asked) < 200 || lshown == n)
        return;
    if (!lshown)                        /* what did not close is shown: on this workspace, not minimised */
        for (int i = 0; i < NZW; i++) {
            struct zw *w = &zws[i];
            if (!w->id || own(w->id) || (w->ws == cur_ws && !w->min))
                continue;
            w->ws = cur_ws;
            w->min = 0;
            dpy_call(DPY_WM_SHOW, (u32)w->id, 0, 0, 0);
        }
    still(text, sizeof text);
    notice_ask(lv_title[then], text, "Stay", lv_any[then], leave_answer);
    if (!notice_id()) {                 /* (no window: nothing is ended; Log out again asks again) */
        leaving = 0;
        return;
    }
    if (!lshown)
        dprintf(1, "zdesk: logging out: %d windows have not closed\n", n);
    lshown = n;
    bar_draw();
}
static void leave_kill(int sig)
{
    still(0, 0);
    for (int i = 0; i < nlpid; i++)
        sys_killsig(lpids[i], sig);
}
/* (events lost: what the server has is asked, as zenith.c's windows_again: closed windows forgotten, new ones shown) */
static void windows_again(void)
{
    struct dpyrwin *rw = malloc(NZW * sizeof *rw);
    int n = rw ? dpy_call(DPY_REMOTE, RM_WINS, (u32)rw, NZW, 0) : -1;
    struct dpyev e;
    for (int i = 0; i < NZW && n >= 0; i++) {
        int k = 0;
        if (!zws[i].id)
            continue;
        while (k < n && rw[k].id != zws[i].id)
            k++;
        if (k < n)
            continue;
        memset(&e, 0, sizeof e);
        e.type = EV_WM_GONE;
        e.win = (u16)zws[i].id;
        event(&e);
    }
    for (int k = n - 1; k >= 0; k--) {  /* (from the back: the front one comes last, as it would have) */
        if (rw[k].pid == sys_getpid() || rw[k].kind == WK_OVERLAY || zw_get(rw[k].id))
            continue;
        memset(&e, 0, sizeof e);
        e.type = EV_WM_NEW;
        e.win = rw[k].id;
        e.arg = (u16)(rw[k].kind | ((rw[k].state & WST_SHOWN) ? 0x100 : 0) | (rw[k].flags & WF_PART ? 0x800 : 0));
        e.x = rw[k].fx, e.y = rw[k].fy, e.w = rw[k].iw, e.h = rw[k].ih;
        event(&e);
    }
    free(rw);
}
static void end_session(void)
{
    menu_close();
    if (mode0 >= 0)                     /* the screen as the session found it */
        screen_set("the session's start", mode0, depth0, font0, size0, scale0);
    if (mouse0_ok)                      /* and the mouse */
        dpy_call(DPY_MOUSE, (u32)&mouse0, DPYMO_SET, 0, 0);
    leave_kill(SIGTERM);                /* what is still there (Log out anyway, or the server gone) is asked to end */
    dpy_close();
    for (int t = 0; t < 20; t++) {      /* a moment for them, then the end: the server follows its last client */
        reap();
        sys_sleep(5);
    }
    leave_kill(SIGKILL);                /* one that ignored SIGTERM: ended, so the console is given back */
    reap();
}
/* SIGINT or SIGTERM: Log out, as the menu's (the programs are asked); a second one ends the session now */
static volatile int sigs;
static int sig_seen;
static void on_signal(int sig) { (void)sig; sigs++; }

static const char USAGE[] = "usage: zdesk [-v] [-theme NAME]\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    const char *tname = 0;
    char path[ZPATH_MAX];
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "-theme") && i + 1 < argc) tname = argv[++i];
        else if (!strcmp(argv[i], "-v")) verbose = 1;
        else if (argv[i][0] == '-') zbadopt(argv[i], USAGE);
        else zusage(USAGE);
    if (conf_load(tname) < 0)
        return 1;
    top0 = th.st.top;
    title0 = th.st.title;
    if (session_theme(path))
        sys_unlink(path);
    int r = dpy_open("zdesk");
    if (r < 0) {
        dprintf(2, "zdesk: the display server: %s\n", zstrerror(r) ? zstrerror(r) : "not reachable");
        return 1;
    }
    depth = dpy_depth;
    if ((r = dpy_call(DPY_WM_HELLO, 0, 0, 0, 0)) < 0) {
        dprintf(2, "zdesk: another window manager runs (%d)\n", r);
        dpy_close();
        return 1;
    }
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGHUP, on_hup);
    mouse_start();
    apply_saved();
    restyle();
    desk_init();
    bar_id = dpy_window(WK_BAR, "", 0, 0, dpy_w, bar_h, 0);
    grabs_set(0);
    bar_init();
    bar_draw();
    dprintf(1, "zdesk: running, theme %s, %d keys, %d icons, drag %s, font %s (%d lines: bar %d, title bar %d)\n",
            th.name, nkeys, nicons, ndrag ? "outline" : "whole", uf.name[0] ? uf.name : "8x8", fh, bar_h, th.st.title);
    while (!quit) {
        struct pollfd p[17 + NAMI];
        int n = 1;
        p[0].fd = dpy_port();
        p[0].events = POLLPORT | POLLRDBAND;
        p[0].revents = 0;
        bar_poll(p, &n);
        ami_poll(p, &n);
        int wait = bar_wait();          /* (D125: no wake-up every half second when nothing is due) */
        for (int i = 0; i < NAMI; i++)
            if (amis[i].pid && wait > 50)
                wait = 50;              /* (an Amiga menu program's status, looked for twice a second) */
        if (leaving && wait > 20)
            wait = 20;
        sys_evwait(p, (u32)n, wait);
        struct dpyev e;
        int got;
        while ((got = dpy_next(&e, 0)) > 0)
            event(&e);
        if (got < 0)
            break;                      /* the server is gone */
        if (dpy_lost()) {               /* events were dropped: the windows' state asked again */
            windows_again();
            for (int i = 0; i < NZW; i++)
                if (zws[i].id && !own(zws[i].id))
                    title_of(&zws[i]);
            bar_redraw_all();
        }
        if (hup)
            theme_again();
        if (sigs) {
            if (sigs > 1 || sig_seen)
                break;
            sig_seen = 1;
            sigs = 0;
            logout();
        }
        leave_poll();
        bar_tick();
        reap();
    }
    dprintf(1, "zdesk: leaving\n");
    if (session_theme(path))
        sys_unlink(path);
    end_session();
    if (then != LV_LOGOUT) {            /* the session is over: the machine now (reboot(8) saves the disks) */
        static char *const how[][3] = { { 0 }, { "reboot", "zenix", 0 }, { "reboot", "amigaos", 0 }, { "reboot", 0, 0 },
                                        { "halt", 0, 0 } };
        dprintf(1, "zdesk: %s%s%s\n", how[then][0], how[then][1] ? " " : "", how[then][1] ? how[then][1] : "");
        if (sys_spawn("/bin/reboot", (char *const *)how[then], 0) < 0) {
            dprintf(2, "zdesk: /bin/reboot: %s\n", zwhy("cannot start"));
            return 1;
        }
        sys_sleep(500);                /* (it does not come back; if it was refused it said why: the login again) */
        return 1;
    }
    return 0;
}
