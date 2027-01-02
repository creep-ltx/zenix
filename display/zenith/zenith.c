// SPDX-License-Identifier: GPL-2.0-only
/* zenith, Zenith's session (DESIGN D70 section 10; docs/man/zenith.txt): the window manager, the theme for every
 * program, the wallpaper, the panel, the launcher. Started from a text login (`zenith`) or by dlogin's session list
 * (the package's /etc/dlogin.d/zenith). Refuses to start on a server without Zenith's drawing (the classic desktop,
 * zdesk, runs there). */
#include "zenith.h"
#include "../mousefile.h"

struct zw zws[NZW];
int cur_ws = 1, focus_id, panel_id, desk_id, panel_h, verbose;
int panel_y, area_y0, area_y1;
volatile int quit;
static int drag_mode;                   /* DRAG_OUTLINE or 0 (whole): the setting "drag", auto by the CPU */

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
    dprintf(2, "zenith: more than %d windows: window %d is shown where the server puts it\n", NZW, id);
    dpy_call(DPY_WM_SHOW, (u32)id, 0, 0, 0);
    return 0;
}
static void title_of(struct zw *w)
{
    struct dpyinfo in;
    if (dpy_info(w->id, &in) == 0) {
        memcpy(w->title, in.title, DPY_TITLE);
        w->title[DPY_TITLE - 1] = 0;
        w->pid = in.pid;
    }
}
int own_win(int id) { return id > 0 && (id == panel_id || id == desk_id || panel_win(id) || launch_win(id) || cal_win(id) || leave_win(id) || notice_win(id)); }

void focus_win(int id)
{
    if (id > 0) {
        dpy_call(DPY_WM_STACK, (u32)id, 0, 0, 0);
        dpy_call(DPY_WM_FOCUS, (u32)id, 0, 0, 0);
    } else
        dpy_call(DPY_WM_FOCUS, 0, 0, 0, 0);
    if (focus_id != id) {
        focus_id = id;
        panel_menus_changed();          /* (the panel shows the focused program's menus) */
    }
}
/* the window to focus after this one went: the last shown one on this workspace */
void focus_other(int gone)
{
    int id = 0;
    for (int i = 0; i < NZW; i++)
        if (zws[i].id && zws[i].id != gone && zws[i].ws == cur_ws && !zws[i].min)
            id = zws[i].id;
    focus_win(id);
    leave_top();                        /* (a question answered while logging out: the list is not left under it) */
}

/* ---- programs ---- */
void run(const char *cmd)
{
    if (!cmd || !*cmd)
        return;
    /* plain words (a program and its arguments, nothing for a shell to do): started directly. Zenix has no exec, so
     * "sh -c" stayed a parent for the program's whole life (62 KB a window, seen on the PiStorm 2026-12-22) */
    static char line[256], path[256];
    char *av[16];
    int n = 0, plain = strlen(cmd) < sizeof line;
    for (const char *c = cmd; plain && *c; c++)
        if (strchr("|&;<>()$`\\\"'*?[]#~=%{}!\t\n", *c))
            plain = 0;
    if (plain) {
        strcpy(line, cmd);
        for (char *t = line; *t && n < 15;) {
            while (*t == ' ') *t++ = 0;
            if (*t) av[n++] = t;
            while (*t && *t != ' ') t++;
        }
        av[n] = 0;
        plain = n > 0 && n < 15 && path_find(av[0], path, sizeof path);
    }
    if (plain) {
        int pid = sys_spawn(path, av, 0);
        if (pid < 0)
            dprintf(2, "zenith: %s: %s\n", cmd, zwhy("cannot start"));
        else if (verbose)
            dprintf(1, "zenith: run %s\n", cmd);
        started(cmd, pid, pid, 0);      /* (notice.c: one that cannot start says so on the screen) */
        return;
    }
    char *argv[] = { "/bin/sh", "-c", (char *)cmd, 0 };
    int pid = sys_spawn("/bin/sh", argv, 0);
    if (pid < 0)
        dprintf(2, "zenith: %s: %s\n", cmd, zwhy("cannot start"));
    else if (verbose)
        dprintf(1, "zenith: run %s\n", cmd);
    started(cmd, pid, pid, 1);
}
static void reap(void)
{
    started_poll();                     /* the programs just started first: their status is wanted */
    while (!started_any() && sys_waitnb(-1) >= 0)   /* (any child: only while none of those is watched) */
        ;
}

/* ---- placing ---- */
static int fl(void) { return zt_th.frame[0]; }
static int ft(void) { return zt_th.frame[1]; }
static int fr(void) { return zt_th.frame[2]; }
static int fb(void) { return zt_th.frame[3]; }
static void place_new(struct zw *w, const struct dpyev *e)
{
    static int casc;
    int iw = e->w, ih = e->h, room = area_y1 - area_y0;
    if (fl() + iw + fr() > dpy_w) iw = dpy_w - fl() - fr();
    int top = ft() + row_height(w->id); /* (its menus in its frame: a row more) */
    if (top + ih + fb() > room) ih = room - top - fb();
    int x = e->x >= 0 ? e->x : 40 + 28 * (casc % 8);
    int y = e->y >= area_y0 ? e->y : area_y0 + 16 + 24 * (casc % 8);
    if (e->x < 0) casc++;
    if (x + fl() + iw + fr() > dpy_w) x = dpy_w - fl() - iw - fr();
    if (y + top + ih + fb() > area_y1) y = area_y1 - top - ih - fb();
    if (x < 0) x = 0;
    if (y < area_y0) y = area_y0;
    dpy_call(DPY_WM_PLACE, (u32)w->id, (u32)(u16)x << 16 | (u16)y, (u32)iw << 16 | (u32)ih, 0);
}
void place_own(int id, int w, int h)
{
    int x = (dpy_w - w - fl() - fr()) / 2, y = area_y0 + (area_y1 - area_y0 - h - ft() - fb()) / 4;
    if (y < area_y0) y = area_y0;
    dpy_call(DPY_WM_PLACE, (u32)id, (u32)(u16)(x < 0 ? 0 : x) << 16 | (u16)y, (u32)w << 16 | (u32)h, 0);
    focus_win(id);
}

/* ---- workspaces, minimise, zoom, keys (zdesk's model) ---- */
void workspace(int n)
{
    if (n < 1 || n > 9 || n == cur_ws)
        return;
    menu_close();
    cal_close();
    for (int i = 0; i < NZW; i++)
        if (zws[i].id && !zws[i].min && zws[i].ws == cur_ws && !own_win(zws[i].id))
            dpy_call(DPY_WM_HIDE, (u32)zws[i].id, HIDE_WORKSPACE, 0, 0);
    cur_ws = n;
    for (int i = 0; i < NZW; i++)
        if (zws[i].id && !zws[i].min && zws[i].ws == cur_ws && !own_win(zws[i].id))
            dpy_call(DPY_WM_SHOW, (u32)zws[i].id, 0, 0, 0);
    desk_icons();                       /* (D122: this workspace's iconified windows) */
    if (verbose)
        dprintf(1, "zenith: workspace %d\n", n);
    focus_other(0);
    panel_later();
}
static void sendto(int n)
{
    struct zw *w = zw_get(focus_id);
    if (!w || own_win(w->id) || n < 1 || n > 9 || n == w->ws)
        return;
    w->ws = n;
    dpy_call(DPY_WM_HIDE, (u32)w->id, HIDE_WORKSPACE, 0, 0);
    focus_other(w->id);
    panel_later();
}
void minimise(int id)
{
    struct zw *w = zw_get(id);
    if (!w || w->min || own_win(id))
        return;
    w->min = 1;
    dpy_call(DPY_WM_HIDE, (u32)id, HIDE_MINIMISE, 0, 0);
    focus_other(id);
    panel_later();
}
void unminimise(int id)
{
    struct zw *w = zw_get(id);
    if (!w)
        return;
    if (w->min) {
        w->min = 0;
        dpy_call(DPY_WM_SHOW, (u32)id, 0, 0, 0);
    }
    if (w->icon) {                      /* (D122: its icon leaves the desktop) */
        w->icon = 0;
        desk_icons();
    }
    focus_win(id);
    panel_later();
}
/* D122 (docs/d122-workbench-themes.md 3.2): iconified: hidden as a minimised window, and an icon on the desktop (the
 * program's .app icon, else "program") until a double click on it, the panel's button or Amiga+Tab brings it back */
static u16 icon_seq;
void iconify(int id)
{
    struct zw *w = zw_get(id);
    struct uproc pr;
    if (!w || w->icon || own_win(id))
        return;
    strcpy(w->iname, "program");
    for (u32 k = 0; w->pid > 0 && k < 128; k++)
        if (sys_procinfo(k, &pr) >= 0 && pr.pid == (u32)w->pid) {
            for (int a = 0; a < napps; a++) {   /* (the program's .app file: its exec's command's name) */
                const char *e = apps[a].exec, *b = e;
                for (const char *q = e; *q && *q != ' '; q++)
                    if (*q == '/') b = q + 1;
                u32 n = 0;
                while (b[n] && b[n] != ' ') n++;
                if (apps[a].icon[0] && n && n < sizeof pr.name && !strncmp(b, pr.name, n) && !pr.name[n] &&
                    strlen(apps[a].icon) < sizeof w->iname)
                    strcpy(w->iname, apps[a].icon);
            }
            break;
        }
    if (!w->min) {
        w->min = 1;
        dpy_call(DPY_WM_HIDE, (u32)id, HIDE_MINIMISE, 0, 0);
    }
    w->icon = ++icon_seq ? icon_seq : (icon_seq = 1);
    if (focus_id == id)
        focus_other(id);
    desk_icons();
    panel_later();
    if (verbose)
        dprintf(1, "zenith: window %d iconified (icon %s)\n", id, w->iname);
}
static void zoom(int id)
{
    struct zw *w = zw_get(id);
    struct dpyinfo in;
    if (!w || dpy_info(id, &in) < 0)
        return;
    if (w->zoomed) {
        dpy_call(DPY_WM_PLACE, (u32)id, (u32)(u16)w->ox << 16 | (u16)w->oy, (u32)w->ow << 16 | w->oh, 0);
        w->zoomed = 0;
    } else {
        w->ox = in.x; w->oy = in.y; w->ow = in.w; w->oh = in.h;
        dpy_call(DPY_WM_PLACE, (u32)id, (u32)area_y0, (u32)(dpy_w - fl() - fr()) << 16 |
                 (u32)(area_y1 - area_y0 - ft() - row_height(id) - fb()), 0);
        w->zoomed = 1;
    }
}
/* D122: the depth gadget, Intuition's way: to the back if it is in front, else to the front; the focus stays */
static void depth(int id)
{
    if (id > 0 && !own_win(id))
        dpy_call(DPY_WM_STACK, (u32)id, 2, 0, 0);
}
static void nudge(int id, int dx, int dy, int dw, int dh)
{
    struct dpyinfo in;
    if (id <= 0 || dpy_info(id, &in) < 0)
        return;
    int x = in.x + dx, y = in.y + dy, w = in.w + dw, h = in.h + dh;
    if (y < area_y0) y = area_y0;
    if (w < 16) w = 16;
    if (h < 8) h = 8;
    dpy_call(DPY_WM_PLACE, (u32)id, (u32)(u16)x << 16 | (u16)y, (u32)w << 16 | (u32)h, dw || dh ? DPYPL_NEAR : 0);
}
static void next_window(void)           /* Amiga+Tab: the next window of this workspace (a minimised one shown) */
{
    int first = 0, after = 0, seen = 0;
    for (int i = 0; i < NZW; i++) {
        struct zw *w = &zws[i];
        if (!w->id || w->ws != cur_ws || own_win(w->id))
            continue;
        if (!first) first = w->id;
        if (seen && !after) after = w->id;
        if (w->id == focus_id) seen = 1;
    }
    if (after || first)
        unminimise(after ? after : first);
}
void grabs_set(int menu)
{
    static struct dpykey g[NKEY + 8];
    int n = 0;
    for (int i = 0; i < nkeys; i++)
        g[n++] = (struct dpykey){ keys[i].code, keys[i].action == A_MENU ? DPYK_HOLD : 0, keys[i].mask, keys[i].qual,
                                  (u16)i };   /* (DPYK_HOLD: the keys after Amiga+Space wait for the menu's grabs) */
    if (menu) {                         /* the menus' own keys while one has the keyboard */
        static const u8 mk[] = { 0x4C, 0x4D, 0x4E, 0x4F, 0x44, 0x43, 0x45 };
        for (u32 i = 0; i < sizeof mk; i++)
            g[n++] = (struct dpykey){ mk[i], 0, 0, 0, (u16)(1000 + mk[i]) };
    }
    dpy_call(DPY_WM_GRAB, (u32)g, (u32)n, 0, 0);
}
static void look_focus(void)            /* D112 4.7: zenith-look for the focused window's program */
{
    char cmd[48] = "zenith-look";
    struct uproc pr;
    for (int i = 0; i < NZW; i++) {
        if (zws[i].id != focus_id || focus_id <= 0 || !zws[i].pid || own_win(focus_id))
            continue;
        for (u32 k = 0; k < 128; k++)
            if (sys_procinfo(k, &pr) >= 0 && pr.pid == (u32)zws[i].pid) {
                int ok = pr.name[0] != 0;
                for (int c = 0; c < 16 && pr.name[c]; c++)  /* (a name for the shell's line: letters, digits, - _ .) */
                    ok &= (pr.name[c] >= 'a' && pr.name[c] <= 'z') || (pr.name[c] >= 'A' && pr.name[c] <= 'Z') ||
                          (pr.name[c] >= '0' && pr.name[c] <= '9') || pr.name[c] == '-' || pr.name[c] == '_' ||
                          pr.name[c] == '.';
                if (ok) snprintf(cmd, sizeof cmd, "zenith-look %.15s", pr.name);
                break;
            }
    }
    run(cmd);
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
    case A_TERMINAL: run("zenith-term"); break;
    case A_RUN: run(y->cmd); break;
    case A_CLOSE: if (focus_id > 0) dpy_call(DPY_WM_CLOSE, (u32)focus_id, 0, 0, 0); break;
    case A_MIN: if (focus_id > 0) minimise(focus_id); break;
    case A_NEXT: next_window(); break;
    case A_MENU: menu_keyboard(); break;
    case A_LAUNCH: menu_close(); cal_close(); launch_open(); break;
    case A_CALENDAR: menu_close(); cal_keyboard(); break;
    case A_LOOK: menu_close(); look_focus(); break;
    case A_MOVE: nudge(focus_id, y->a, y->b, 0, 0); break;
    case A_RESIZE: nudge(focus_id, 0, 0, y->a, y->b); break;
    case A_WORKSPACE: workspace(y->a); break;
    case A_SENDTO: sendto(y->a); break;
    case A_LOGOUT: logout(); break;
    case A_ZOOM: if (focus_id > 0) zoom(focus_id); break;
    case A_ICONIFY: if (focus_id > 0) iconify(focus_id); break;
    case A_DEPTH: if (focus_id > 0) depth(focus_id); break;
    }
}

/* ---- the server's events for the window manager (libzt's hook: 1 taken) ---- */
static void frame_click(const struct dpyev *e)
{
    if (e->arg == 2) {                  /* the right button on a frame: the menus at the panel */
        menu_hold(2);
        return;
    }
    if (e->arg != 1)
        return;
    switch (e->code) {
    case FP_CLOSE: dpy_call(DPY_WM_CLOSE, e->win, 0, 0, 0); break;
    case FP_MIN: minimise(e->win); break;
    case FP_ZOOM: zoom(e->win); break;
    case FP_ICONIFY: iconify(e->win); break;        /* (D122) */
    case FP_DEPTH: depth(e->win); break;
    case FP_FRONT: dpy_call(DPY_WM_STACK, e->win, 0, 0, 0); break;  /* (D122: one way each, as Workbench 1.3) */
    case FP_BACK: dpy_call(DPY_WM_STACK, e->win, 1, 0, 0); break;
    case FP_SIZE: focus_win(e->win); dpy_call(DPY_WM_DRAG, e->win, DRAG_RESIZE | (u32)drag_mode, 0, 0); break;
    case FP_TITLE: focus_win(e->win); dpy_call(DPY_WM_DRAG, e->win, DRAG_MOVE | (u32)drag_mode, 0, 0); break;
    default: focus_win(e->win); break;
    }
}
static int publish(const char *name);
static int wm_event(struct dpyev *e)
{
    if (verbose > 1 && e->type != EV_EXPOSE && e->type != EV_MOTION)
        dprintf(1, "zenith: event %d win %d code %d arg %d at %d,%d\n", e->type, e->win, e->code, e->arg, e->x, e->y);
    switch (e->type) {
    case EV_WM_NEW: {
        if ((e->arg & 0xFF) == WK_DESKTOP || (e->arg & 0xFF) == WK_BAR) {
            dpy_call(DPY_WM_SHOW, e->win, 0, 0, 0);     /* (another program's bar or desktop: shown as it is) */
            return 1;
        }
        struct zw *w = zw_add(e->win);
        if (!w)
            return 1;
        w->part = (e->arg & 0x800) != 0;
        title_of(w);
        started_window(w->pid);
        if (e->arg & 0x100) {           /* there before the session: on this workspace as it is */
            focus_win(w->id);
            panel_later();
            return 1;
        }
        place_new(w, e);
        if (e->arg & 0x400) {           /* (D57 22.19) behind the others, not active: a program's icon */
            dpy_call(DPY_WM_SHOW, (u32)w->id, 0, 0, 0);
            panel_later();
            if (verbose)
                dprintf(1, "zenith: window %d \"%s\" at the back\n", w->id, w->title);
            return 1;
        }
        if (e->arg & 0x200) {           /* (D57 22.6) its program keeps the keys where they are: on top, not active */
            dpy_call(DPY_WM_STACK, (u32)w->id, 0, 0, 0);
            dpy_call(DPY_WM_SHOW, (u32)w->id, 0, 0, 0);
            panel_later();
            if (verbose)
                dprintf(1, "zenith: window %d \"%s\", the keys left alone\n", w->id, w->title);
            return 1;
        }
        /* (audit 2026-12-24, desktop-18) the focus first: the window then comes onto the screen in the active look.
         * Shown first, its frame and shadow were painted inactive and painted again at once for the focus. */
        dpy_call(DPY_WM_FOCUS, (u32)w->id, 0, 0, 0);
        dpy_call(DPY_WM_SHOW, (u32)w->id, 0, 0, 0);
        focus_win(w->id);
        panel_later();
        if (verbose)
            dprintf(1, "zenith: window %d \"%s\"\n", w->id, w->title);
        return 1;
    }
    case EV_WM_GONE: {
        struct zw *w = zw_get(e->win);
        int had = w && w->icon;
        if (w)
            w->id = 0;
        if (had)
            desk_icons();               /* (D122: an iconified window's program ended: its icon goes) */
        if (focus_id == (int)e->win)
            focus_other(e->win);
        panel_later();
        return 1;
    }
    case EV_WM_TITLE: {
        struct zw *w = zw_get(e->win);
        if (w) {
            title_of(w);
            panel_later();
        }
        return 1;
    }
    case EV_WM_MENU:
        if ((int)e->win == focus_id)
            panel_menus_changed();
        return 1;
    case EV_WM_SIZE:
        dpy_call(DPY_WM_PLACE, e->win, (u32)(u16)e->x << 16 | (u16)e->y, (u32)e->w << 16 | e->h, 0);
        return 1;
    case EV_WM_FRAME:
        if (e->code == FP_MENU) {       /* (panel-menus window) */
            cal_close();
            menu_row(e->win, e->arg, e->x, e->y);
            return 1;
        }
        menu_close();
        cal_close();
        frame_click(e);
        return 1;
    case EV_WM_CLICK:
        if (panel_win(e->win) || (int)e->win == desk_id || cal_win(e->win))
            return 1;                   /* the session's own: their EV_BUTTON */
        menu_close();
        cal_close();                    /* (D73: a click elsewhere closes the calendar) */
        if (e->code == 2) {
            menu_hold(2);
            return 1;
        }
        if ((int)e->win != focus_id)
            focus_win(e->win);
        return 1;
    case EV_WM_KEY:
        action(e->arg);
        return 1;
    case EV_WM_DRAGEND:
        return 1;
    case EV_SCREEN:                     /* a new mode (the screen's size): the panel and the wallpaper follow; the kit
                                         * reads the theme again on DPYS_THEME/DPYS_FONT (theme_hook below) */
        if (!(e->code & (DPYS_THEME | DPYS_FONT))) {
            if (desk_resized())
                publish(zt_th.name);    /* (the wallpaper's pictures were given back: read again, then theme_hook) */
            else
                screen_changed();
        }
        return 0;
    }
    if ((int)e->win == desk_id && desk_id > 0) {
        if (e->type == EV_EXPOSE)
            desk_draw(e->x, e->y, e->w, e->h);
        else if (e->type == EV_BUTTON && !(e->code & 0x80)) {
            menu_close();
            cal_close();
            int ic = (e->code & 0x7F) == 1 && e->arg >= 2 ? desk_icon_at(e->x, e->y) : 0;
            if (ic)                     /* (D122: a double click on an iconified window's icon) */
                unminimise(ic);
            if ((e->code & 0x7F) == 2)
                menu_hold(2);
        } else if (e->type == EV_DROP && e->code == DROP_DROP)
            desk_drop(e->arg);
        return 1;
    }
    if (cal_win(e->win)) {
        cal_event(e);
        return 1;
    }
    if (panel_win(e->win)) {
        panel_event(e);
        return 1;
    }
    return 0;                           /* the launcher's (a kit window) */
}
/* the screen's size, or the theme's font: the panel's place and the wallpaper */
void screen_changed(void)
{
    menu_close();
    cal_close();
    panel_place();
    desk_theme();
    desk_draw(0, 0, dpy_w, dpy_h);
    panel_whole();
}
static void theme_hook(void) { screen_changed(); }
/* (events lost: many windows closed or opened at once.) What the server has is asked: a window that went is forgotten,
 * one never heard of is placed and shown. Before, only the titles were read again: the closed windows stayed in the
 * panel and Log out waited for them (found on the A1200 with twenty calculators, 2026-12-25) */
static int wm_event(struct dpyev *e);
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
        wm_event(&e);
    }
    for (int k = n - 1; k >= 0; k--) {  /* (from the back: the front one comes last, as it would have) */
        if (rw[k].pid == sys_getpid() || rw[k].kind == WK_OVERLAY || zw_get(rw[k].id))
            continue;
        memset(&e, 0, sizeof e);
        e.type = EV_WM_NEW;
        e.win = rw[k].id;
        e.arg = (u16)(rw[k].kind | ((rw[k].state & WST_SHOWN) ? 0x100 : 0) | (rw[k].flags & WF_PART ? 0x800 : 0));
        e.x = rw[k].fx, e.y = rw[k].fy, e.w = rw[k].iw, e.h = rw[k].ih;
        wm_event(&e);
    }
    free(rw);
}
static void lost_hook(void)
{
    windows_again();
    for (int i = 0; i < NZW; i++)
        if (zws[i].id && !own_win(zws[i].id))
            title_of(&zws[i]);
    desk_draw(0, 0, dpy_w, dpy_h);
    panel_menus_changed();
}

/* ---- the theme ---- */
static struct zt_prefs prefs_seen;      /* (D73: the settings the theme was last published with) */
static unsigned look_seen, psum_seen;   /* (D112: and the look's lines' checks, zt_lk.sum and .psum) */
static void prefs_now(struct zt_prefs *p)
{
    memset(p, 0, sizeof *p);
    zt_prefs_read(p);
    if (p == &prefs_seen)
        look_seen = zt_lk.sum, psum_seen = zt_lk.psum;
}
static int publish(const char *name)
{
    struct zt_theme t;
    int r = zt_theme_read(&t, name, 0);
    if (r >= 0 && !desk_art())
        t.wallart[0] = 0;               /* (short of memory: the art is not read at all, desk.c) */
    if (r >= 0)
        r = zt_theme_publish(&t);
    if (r < 0)
        dprintf(2, "zenith: theme %s: %s\n", name ? name : "(the setting's)", zstrerror(r) ? zstrerror(r) : "refused");
    return r;
}
void theme_switch(const char *name)
{
    u32 t0 = sys_hrtime();
    if (zt_settings_set(name) < 0)
        dprintf(2, "zenith: the settings: %s\n", zwhy("cannot be written"));
    publish(name);
    prefs_now(&prefs_seen);
    if (verbose)                        /* (the E-clock, 709,379 Hz on PAL; the programs draw after this) */
        dprintf(1, "zenith: theme %s published in %u ms\n", name, (u32)(sys_hrtime() - t0) / 709u);
}

/* ---- the drag: whole windows on a fast CPU, an outline on a slow one (docs/d70-zenith.md 22) ---- */
static void settings_read(void)         /* "drag auto|outline|whole" in ~/.config/zenith/settings, else /etc/zenith */
{
    int mode = -1;
    char path[160];
    const char *h = getenv("HOME");
    for (int k = 0; k < 2 && mode < 0; k++) {
        if (k == 0 && (!h || strlen(h) > 120))
            continue;
        if (k == 0)
            snprintf(path, sizeof path, "%s/.config/zenith/settings", h);
        else
            strcpy(path, "/etc/zenith");
        char *f = zslurp(path, 8192, 0);
        for (char *l = f, *e; l && *l; l = e) {
            e = strchr(l, '\n');
            if (e) *e++ = 0; else e = l + strlen(l);
            char *w[3];
            int n = conf_words(l, w, 3);
            if (n == 2 && !strcmp(w[0], "drag"))
                mode = !strcmp(w[1], "outline") ? 1 : !strcmp(w[1], "whole") ? 0 : 2;
        }
        free(f);
    }
    drag_mode = mode == 1 || ((mode < 0 || mode == 2) && !zt_cpu_fast()) ? DRAG_OUTLINE : 0;
    zc_cfg_read(&clock_cfg);            /* (D73: the clock's lines, docs/d73-zenith-clock.md 3) */
}

/* ---- D70 stage 12 (docs/d70-zenith.md 28.3): the settings read again on SIGHUP (zenith-settings sends it, as
 * screenprefs sends zdesk its), the mouse file applied at the start, the user's own programs started ---- */
static volatile int hup;
static void on_hup(int sig) { (void)sig; hup = 1; }
static void settings_again(void)
{
    hup = 0;
    settings_read();                    /* the drag, the clock */
    char cur[24];
    zt_settings(cur);
    u32 t0 = sys_hrtime();
    struct zt_prefs p;
    prefs_now(&p);
    if (!memcmp(&p, &prefs_seen, sizeof p) && zt_lk.sum == look_seen) {  /* (D73: only the clock's or the drag's lines changed: no program draws
                                         * again, the panel's clock alone) */
        if (verbose)
            dprintf(1, "zenith: settings read again, the theme's unchanged\n");
        cal_close();
        clock_changed();
        return;
    }
    if (!memcmp(&p, &prefs_seen, sizeof p) && zt_lk.psum == psum_seen) {
        /* D112 step 11: only look lines the programs draw by (fonts, spacing, styles, the panel's) changed: the style
         * sent again, no picture made; every program, the panel too, reads the look again at DPYS_THEME */
        look_seen = zt_lk.sum;
        int r = zt_theme_resend();
        if (r >= 0) {
            if (verbose)
                dprintf(1, "zenith: settings read again, the style sent again (no pictures) in %u ms\n",
                        (u32)(sys_hrtime() - t0) / 709u);
            cal_close();
            clock_changed();
            return;
        }
    }
    prefs_seen = p;
    look_seen = zt_lk.sum;              /* (D112: a look line changed publishes again too: every program reads it) */
    psum_seen = zt_lk.psum;
    publish(cur);                       /* the theme, the scale, the accent, the fonts, the shadows: every program
                                         * reads them again at DPYS_THEME (and the session's wallpaper with it) */
    if (verbose)
        dprintf(1, "zenith: settings read again, theme %s published in %u ms\n", cur, (u32)(sys_hrtime() - t0) / 709u);
    cal_close();
    clock_changed();
}
static struct dpymouse mouse0;
static int mouse0_ok, scale0 = -1;     /* (the desktop's scale as the session found it, DPY_SCALE's answer) */
static void mouse_start(void)           /* (zdesk's rule: the user's file, else the system's; given back at the end) */
{
    char path[ZPATH_MAX], ptr[MF_NAME];
    struct dpymouse m;
    mouse0_ok = dpy_call(DPY_MOUSE, (u32)&mouse0, DPYMO_GET, 0, 0) == 0;
    if (!mouse0_ok)
        return;
    m = mouse0;
    if (!(sys_getuid() && dpy_mousepath("mouse", path, 1) && dpy_mousefile(path, &m, ptr, "zenith") == 0))
        dpy_mousefile(dpy_mousepath("mouse", path, 0), &m, ptr, "zenith");
    int r = dpy_call(DPY_MOUSE, (u32)&m, DPYMO_SET, 0, 0);
    if (r < 0)
        dprintf(2, "zenith: %s: %s\n", path, zstrerror(r) ? zstrerror(r) : "refused");
}
static void start_programs(void)
{
    struct zt_prefs p;
    zt_prefs_read(&p);
    for (int i = 0; i < p.nstart; i++) {
        if (verbose)
            dprintf(1, "zenith: start %s\n", p.start[i]);
        run(p.start[i]);
    }
}

/* ---- leaving (leave.c: Log out asks the programs' windows to close; this is the end after it) ---- */
static void end_session(void)
{
    menu_close();
    cal_close();
    leave_kill(SIGTERM);                /* what is still there (Log out anyway, or the server gone) is asked to end */
    if (mouse0_ok)                      /* (the mouse as the session found it) */
        dpy_call(DPY_MOUSE, (u32)&mouse0, DPYMO_SET, 0, 0);
    if (scale0 > 0 && (scale0 & 0xFF) != 2)     /* (and the desktop's scale) */
        dpy_scaleset((scale0 & DPYSCF_AUTO) ? DPYSC_AUTO : scale0 & 0xFF);
    zt_end();                           /* (the frames back to the classic ones, the connection closed) */
    for (int t = 0; t < 20; t++) {      /* a moment for them, then the end */
        reap();
        sys_sleep(5);
    }
    leave_kill(SIGKILL);
    reap();
}
/* SIGINT or SIGTERM: Log out, as the menu's (the programs are asked); a second one ends the session now */
static volatile int sigs;
static int sig_seen;
static void on_signal(int sig) { (void)sig; sigs++; }

static const char USAGE[] = "usage: zenith [-v] [-theme NAME]\n       zenith -K\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    const char *tname = 0;
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "-theme") && i + 1 < argc) tname = argv[++i];
        else if (!strcmp(argv[i], "-v")) verbose++;
        else if (!strcmp(argv[i], "-K")) {     /* (D73: the calendar's built-in keys; the desktop's are zdesk's file) */
            sys_write(1, cal_keys_def, (u32)strlen(cal_keys_def));
            return 0;
        }
        else if (!strcmp(argv[i], "--")) { if (i + 1 < argc) zusage(USAGE); }
        else if (argv[i][0] == '-') zbadopt(argv[i], USAGE);
        else zusage(USAGE);
    u32 t0 = sys_hrtime();
    int r = zt_open("zenith");
    if (r < 0) {
        dprintf(2, "zenith: the display server: %s\n", zstrerror(r) ? zstrerror(r) : "not reachable");
        return 1;
    }
    if (!zt_rgb) {
        dprintf(2, "zenith: needs a graphics card at 15 bits or more; the Zenix desktop (zdesk) runs here\n");
        zt_end();
        return 1;
    }
    if ((r = dpy_call(DPY_WM_HELLO, 0, 0, 0, 0)) < 0) {
        dprintf(2, "zenith: another window manager runs (%s)\n", zstrerror(r) ? zstrerror(r) : "?");
        zt_end();
        return 1;
    }
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGHUP, on_hup);
    /* D70 stage 12 (docs/d70-zenith.md 28.0): Zenith draws at the card's own size and scales itself (libzt's scale,
     * automatic from the size: crisp text at 1.5x); the classic desktop's whole-picture scale (D66: desktop-scale,
     * auto doubles 1600 x 1200 into 800 x 600) would double every pixel of it, so the session asks for 1x and puts
     * the scale back at its end, as zdesk puts back its mode */
    scale0 = dpy_scaleset(0);
    if (scale0 > 0 && (scale0 & 0xFF) != 2 && dpy_scaleset(2) >= 0 && dpy_caps(&zt_caps) == 0 && zt_caps.w) {
        dpy_w = (unsigned short)zt_caps.w;
        dpy_h = (unsigned short)zt_caps.h;
        if (verbose)
            dprintf(1, "zenith: the desktop's scale %d/2 set to 1x: %dx%d\n", scale0 & 0xFF, dpy_w, dpy_h);
    }
    /* the keys: the user's ~/.config/zenith/keys, else zdesk's (the user's ~/.config/zdesk/keys, then
     * /etc/zdesk/keys: a user's habits carry over); the launcher on Amiga+R when no line names it */
    char path[ZPATH_MAX];
    const char *h = getenv("HOME");
    static const char *const kf[2] = { "%s/.config/zenith/keys", "%s/.config/zdesk/keys" };
    int kr = -1;
    for (int i = 0; i < 2 && kr < 0 && h && strlen(h) + 24 < sizeof path; i++) {
        snprintf(path, sizeof path, kf[i], h);
        kr = wmkeys_load(path, "zenith");
    }
    if (kr < 0)
        wmkeys_load("/etc/zdesk/keys", "zenith");
    int launch = 0;
    for (int i = 0; i < nkeys; i++)
        launch |= keys[i].action == A_LAUNCH;
    if (!launch && nkeys < NKEY)
        keys[nkeys++] = (struct key){ 0x13, GQ_LSHIFT | GQ_RSHIFT | GQ_CTRL | GQ_LALT | GQ_RALT | GQ_LAMIGA | GQ_RAMIGA,
                                      GQ_LAMIGA, A_LAUNCH, 0, 0, 0 };
    int ick = 0, dek = 0;               /* D122: iconify on Amiga+I, depth on Amiga+D when no line names them */
    for (int i = 0; i < nkeys; i++) {
        ick |= keys[i].action == A_ICONIFY;
        dek |= keys[i].action == A_DEPTH;
    }
    if (!ick && nkeys < NKEY)
        keys[nkeys++] = (struct key){ 0x17, GQ_LSHIFT | GQ_RSHIFT | GQ_CTRL | GQ_LALT | GQ_RALT | GQ_LAMIGA | GQ_RAMIGA,
                                      GQ_LAMIGA, A_ICONIFY, 0, 0, 0 };
    if (!dek && nkeys < NKEY)
        keys[nkeys++] = (struct key){ 0x22, GQ_LSHIFT | GQ_RSHIFT | GQ_CTRL | GQ_LALT | GQ_RALT | GQ_LAMIGA | GQ_RAMIGA,
                                      GQ_LAMIGA, A_DEPTH, 0, 0, 0 };
    int calk = 0;                       /* D73: the clock's calendar on Amiga+C when no line names it */
    for (int i = 0; i < nkeys; i++)
        calk |= keys[i].action == A_CALENDAR;
    if (!calk && nkeys < NKEY)
        keys[nkeys++] = (struct key){ 0x33, GQ_LSHIFT | GQ_RSHIFT | GQ_CTRL | GQ_LALT | GQ_RALT | GQ_LAMIGA | GQ_RAMIGA,
                                      GQ_LAMIGA, A_CALENDAR, 0, 0, 0 };
    /* D71 4.3: screenshots on Amiga+Help (the screen, saved) and Shift+Amiga+Help (a region), unless a line runs
     * zenith-shot (the Amiga has no Print key; Help sits where it would) */
    int shot = 0;
    for (int i = 0; i < nkeys; i++)
        shot |= keys[i].action == A_RUN && keys[i].cmd && !strncmp(keys[i].cmd, "zenith-shot", 11);
    if (!shot && nkeys + 3 <= NKEY) {
        u16 all = GQ_LSHIFT | GQ_RSHIFT | GQ_CTRL | GQ_LALT | GQ_RALT | GQ_LAMIGA | GQ_RAMIGA;
        keys[nkeys++] = (struct key){ 0x5F, all, GQ_LAMIGA, A_RUN, 0, 0, (char *)"zenith-shot -s" };
        keys[nkeys++] = (struct key){ 0x5F, all, GQ_LAMIGA | GQ_LSHIFT, A_RUN, 0, 0, (char *)"zenith-shot -r" };
        keys[nkeys++] = (struct key){ 0x5F, all, GQ_LAMIGA | GQ_RSHIFT, A_RUN, 0, 0, (char *)"zenith-shot -r" };
    }
    settings_read();
    zt_event_hook = wm_event;
    zt_theme_hook = theme_hook;
    zt_lost_hook = lost_hook;
    char cur[24];
    zt_settings(cur);
    u32 t1 = sys_hrtime();
    if (publish(tname ? tname : cur) < 0 && (tname || strcmp(cur, "daylight")))
        publish("daylight");
    u32 t2 = sys_hrtime();
    zt_reload();                        /* (the kit's own copy of the theme: its parts found, its fonts) */
    prefs_now(&prefs_seen);
    if (verbose)
        dprintf(1, "zenith: connected in %u ms, theme published in %u ms, the kit's theme in %u ms\n",
                (t1 - t0) / 709u, (t2 - t1) / 709u, (sys_hrtime() - t2) / 709u);
    apps_load();
    mouse_start();
    desk_open();
    panel_open();
    grabs_set(0);
    if (!getenv("SESSION_AGAIN"))       /* (started again by login after a fault: the user's programs are running) */
        start_programs();
    dprintf(1, "zenith: running, theme %s, %d keys, %d programs, drag %s, started in %u ms\n", zt_th.name, nkeys,
            napps, drag_mode ? "outline" : "whole", (u32)(sys_hrtime() - t0) / 709u);
    while (!quit) {
        int s = zt_step(desk_busy() ? 2 : leave_wait(panel_wait()));
        if (s <= 0)
            break;                      /* the server is gone */
        if (sigs) {
            if (sigs > 1 || sig_seen)
                break;
            sig_seen = 1;
            sigs = 0;
            logout();
        }
        leave_poll();
        if (hup)
            settings_again();
        desk_step();
        launch_poll();
        panel_due();
        panel_tick();
        cal_poll();
        reap();
    }
    dprintf(1, "zenith: leaving\n");
    end_session();
    if (leave_then != LV_LOGOUT) {      /* the session is over: the machine now (reboot(8) saves the disks) */
        static char *const how[][3] = { { 0 }, { "reboot", "zenix", 0 }, { "reboot", "amigaos", 0 }, { "reboot", 0, 0 },
                                        { "halt", 0, 0 } };
        dprintf(1, "zenith: %s%s%s\n", how[leave_then][0], how[leave_then][1] ? " " : "", how[leave_then][1] ? how[leave_then][1] : "");
        if (sys_spawn("/bin/reboot", (char *const *)how[leave_then], 0) < 0)
            dprintf(2, "zenith: /bin/reboot: %s\n", zwhy("cannot start"));
        else
            sys_sleep(500);             /* (it does not come back; refused, it said why: the login again) */
        return 1;
    }
    return 0;
}
