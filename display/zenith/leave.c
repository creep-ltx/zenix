// SPDX-License-Identifier: GPL-2.0-only
/* zenith: logging out without losing work (audit 2026-12-24, desktop-05; docs/man/zenith.txt). Log out asks every
 * program's windows to close, as their close gadgets do (DPY_WM_CLOSE: the program decides, and asks about unsaved
 * work with its own question). The session ends when the last one has gone. Windows still open after two seconds are
 * brought to this workspace and listed in a small window, "Stay" and "Log out anyway": only the second ends programs
 * that did not close (SIGTERM, a second, SIGKILL: end_session). */
#include "zenith.h"

int leaving;                            /* asked to close; the session ends with the last window */
static u32 t_asked;
static struct zt_win *nw;
static struct zt_w *root, *list, *l2w, *b2w;
int leave_then;
static const char *const lv_title[] = { "Log out", "Restart", "Restart", "Restart", "Shut down" };
static const char *const lv_any[] = { "Log out anyway", "Restart anyway", "Restart anyway", "Restart anyway", "Shut down anyway" };
static const char *const lv_or[] = { "or log out anyway: what is not saved in them is lost.", "or restart anyway: what is not saved in them is lost.", "or restart anyway: what is not saved in them is lost.", "or restart anyway: what is not saved in them is lost.", "or shut down anyway: what is not saved in them is lost." };
static int rows[NZW], nrows;
static int lpids[NZW], nlpid;           /* the programs asked: ended at the session's end if they still run */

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
static int still(void)                  /* the programs' windows still open */
{
    int n = 0;
    for (int i = 0; i < NZW; i++)
        if (zws[i].id && !zws[i].part && !own_win(zws[i].id)) {
            pid_add(zws[i].pid);        /* (a question's window opened meanwhile is its program's too) */
            rows[n++] = i;
        }
    return n;
}
static const char *item(struct zt_w *w, int i)
{
    (void)w;
    if (i < 0 || i >= nrows)
        return 0;
    return zws[rows[i]].title[0] ? zws[rows[i]].title : "(a window without a name)";
}
static void notice_close(void)
{
    int was = nw ? nw->id : 0;
    if (nw)
        zt_close(nw);
    nw = 0;
    if (was && was == focus_id)
        focus_other(was);
}
static void stay(struct zt_w *w)
{
    (void)w;
    leaving = 0;
    leave_then = LV_LOGOUT;
    notice_close();
    dprintf(1, "zenith: staying: %d windows did not close\n", still());
}
static void stay_win(struct zt_win *w) { (void)w; stay(0); }
static void anyway(struct zt_w *w)
{
    (void)w;
    dprintf(1, "zenith: log out anyway: %d windows did not close\n", still());
    leaving = 0;                        /* (decided: leave_poll does not list them once more) */
    notice_close();
    quit = 1;
}
static void key(struct zt_win *w, int k)
{
    (void)w;
    if (k == 27)
        stay(0);
}
static void notice_open(void)
{
    if (!root) {
        root = zt_vbox();
        struct zt_w *l1 = zt_add(root, zt_label("These windows have not closed. Answer their questions,"));
        struct zt_w *l2 = zt_add(root, zt_label("or log out anyway: what is not saved in them is lost."));
        list = zt_add(root, zt_list(0, item, 0));
        struct zt_w *row = zt_add(root, zt_hbox());
        struct zt_w *sp = zt_add(row, zt_space());
        struct zt_w *b1 = zt_add(row, zt_button("Stay", stay));
        struct zt_w *b2 = zt_add(row, zt_button("Log out anyway", anyway));
        if (!root || !l1 || !l2 || !list || !row || !sp || !b1 || !b2) {
            root = 0;                   /* (no memory for the window: nothing is ended; Log out again asks again) */
            leaving = 0;
            dprintf(2, "zenith: logging out: %s\n", zstrerror(-ENOMEM));
            return;
        }
        list->flags |= ZWF_FILL | ZWF_GROW;
        row->flags |= ZWF_FILL;
        b1->flags |= ZWF_DEFAULT;
        l2w = l2, b2w = b2;
    }
    zt_settext(l2w, lv_or[leave_then]);
    zt_settext(b2w, lv_any[leave_then]);
    /* what did not close is shown: out of its icon, on this workspace */
    for (int i = 0; i < nrows; i++) {
        struct zw *z = &zws[rows[i]];
        if (z->ws != cur_ws) {
            z->ws = cur_ws;
            if (!z->min)
                dpy_call(DPY_WM_SHOW, (u32)z->id, 0, 0, 0);
        }
        if (z->min || z->icon)
            unminimise(z->id);
    }
    zt_setcount(list, nrows);
    zt_rows(list, nrows < 3 ? 3 : nrows > 8 ? 8 : nrows);
    nw = zt_window(lv_title[leave_then], root, zt_px(96), 0);
    if (!nw) {
        leaving = 0;
        dprintf(2, "zenith: logging out: the window: %s\n", zwhy("cannot be opened"));
        return;
    }
    nw->close = stay_win;
    nw->key = key;
    /* at the top right under the panel, without the keyboard: the programs' own questions keep it */
    int x = dpy_w - nw->w - zt_th.frame[0] - zt_th.frame[2] - zt_px(8);
    dpy_call(DPY_WM_PLACE, (u32)nw->id, (u32)(u16)(x < 0 ? 0 : x) << 16 | (u16)area_y0, (u32)nw->w << 16 | (u32)nw->h, 0);
    dprintf(1, "zenith: logging out: %d windows have not closed (the first: %s)\n", nrows, item(0, 0));
}
int leave_win(int id) { return nw && id == nw->id; }
/* a window went and another took the focus and came to the front (a question answered with Cancel: its program's window
 * then covered the list's buttons): the list goes over it. A question that opens still opens over the list */
void leave_top(void)
{
    if (nw)
        dpy_call(DPY_WM_STACK, (u32)nw->id, 0, 0, 0);
}
static void logout_(void);
void leave(int then)
{
    if (!leaving)
        leave_then = then;
    logout_();
}
void logout(void) { leave(LV_LOGOUT); }
static void logout_(void)
{
    if (leaving) {                      /* (asked twice: the windows asked again, and the list now) */
        nrows = still();
        for (int i = 0; i < nrows; i++)
            dpy_call(DPY_WM_CLOSE, (u32)zws[rows[i]].id, 0, 0, 0);
        t_asked = sys_hrtime() - 2000u * 709u;
        return;
    }
    menu_close();
    cal_close();
    nlpid = 0;
    nrows = still();
    if (!nrows) {
        quit = 1;
        return;
    }
    for (int i = 0; i < nrows; i++)
        dpy_call(DPY_WM_CLOSE, (u32)zws[rows[i]].id, 0, 0, 0);
    leaving = 1;
    t_asked = sys_hrtime();
    if (verbose)
        dprintf(1, "zenith: logging out: %d windows asked to close\n", nrows);
}
int leave_wait(int ticks) { return leaving && ticks > 20 ? 20 : ticks; }
void leave_poll(void)
{
    if (!leaving)
        return;
    int had = nrows;
    nrows = still();
    if (!nrows) {
        notice_close();
        quit = 1;
        return;
    }
    if (!nw) {
        if ((u32)(sys_hrtime() - t_asked) >= 2000u * 709u)
            notice_open();
    } else if (had != nrows) {
        zt_setcount(list, nrows);
        zt_draw(list);
    } else
        zt_draw(list);                  /* (a title may have changed: drawn only where it differs) */
}
/* the session's end: every program asked, and those of windows still there, ended */
void leave_kill(int sig)
{
    still();
    for (int i = 0; i < nlpid; i++)
        sys_killsig(lpids[i], sig);
}
