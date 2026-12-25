// SPDX-License-Identifier: GPL-2.0-only
/* zenith: a program that could not start says so on the screen (audit 2026-12-24, desktop-02). The session started a
 * program and looked no further: one that could not be loaded (no memory), or that ended at once with an error (the
 * display server had no room for it, a missing part), left one line on the session's error output, which nobody
 * sees on a graphical login; the click on the menu simply did nothing. Now run() remembers what it started for
 * fifteen seconds: a program that ends in that time with a status other than 0, before any window of its own, is
 * named in a small notice with the reason as far as the session knows it (the kernel's for a program that could not
 * be loaded; else its status: its own words are on the session's error output). One notice at a time. */
#include "zenith.h"

#define NSTART 8
#define WATCH (15u * 709379u)           /* fifteen seconds of the E-clock */
static struct { int pid, sh; u32 t0; char name[40]; } st[NSTART];     /* sh: through /bin/sh (its window is a child's) */
static struct zt_win *nw;
static struct zt_w *root, *l1, *l2;
static char line1[96], line2[96];

static void closed(struct zt_win *w)
{
    (void)w;
    int was = nw ? nw->id : 0;
    if (nw)
        zt_close(nw);
    nw = 0;
    if (was && was == focus_id)
        focus_other(was);
}
static void ok(struct zt_w *w) { (void)w; closed(0); }
static void key(struct zt_win *w, int k) { (void)w; if (k == 27 || k == 13) closed(0); }
int notice_win(int id) { return nw && id == nw->id; }
void notice(const char *a, const char *b)
{
    snprintf(line1, sizeof line1, "%s", a);
    snprintf(line2, sizeof line2, "%s", b ? b : "");
    dprintf(1, "zenith: notice: %s %s\n", line1, line2);
    if (!root) {
        root = zt_vbox();
        l1 = zt_add(root, zt_label(line1));
        l2 = zt_add(root, zt_label(line2));
        struct zt_w *row = zt_add(root, zt_hbox());
        struct zt_w *sp = zt_add(row, zt_space());
        struct zt_w *b1 = zt_add(row, zt_button("OK", ok));
        if (!root || !l1 || !l2 || !row || !sp || !b1) {
            root = 0;                   /* (no memory for it either: the line above is all) */
            return;
        }
        row->flags |= ZWF_FILL;
        b1->flags |= ZWF_DEFAULT;
    }
    if (nw)
        closed(0);                      /* (a newer one replaces it: laid out for its text) */
    nw = zt_window("Zenith", root, zt_px(90), 0);
    if (!nw)
        return;
    nw->close = closed;
    nw->key = key;
    place_own(nw->id, nw->w, nw->h);
}
static const char *base(const char *p)
{
    const char *b = p;
    for (; *p && *p != ' '; p++)
        if (*p == '/')
            b = p + 1;
    return b;
}
/* the program's name as the launcher shows it (its .app file's), else the command's own */
static void name_of(const char *cmd, char *out, u32 cap)
{
    const char *b = base(cmd);
    u32 n = 0;
    while (b[n] && b[n] != ' ')
        n++;
    for (int a = 0; a < napps; a++) {
        const char *e = base(apps[a].exec);
        if (!strncmp(e, b, n) && (!e[n] || e[n] == ' ')) {
            snprintf(out, cap, "%s", apps[a].name);
            return;
        }
    }
    snprintf(out, cap, "%.*s", (int)(n < cap - 1 ? n : cap - 1), b);
}
void started(const char *cmd, int pid, int err, int sh)
{
    char nm[40], l[96];
    name_of(cmd, nm, sizeof nm);
    if (pid < 0) {                      /* not loaded at all: the kernel's reason */
        snprintf(l, sizeof l, "%s could not start:", nm);
        notice(l, zstrerror(err) ? zstrerror(err) : "the program could not be loaded");
        return;
    }
    int k = 0;
    for (int i = 0; i < NSTART; i++) {
        if (!st[i].pid) { k = i; break; }
        if ((u32)(sys_hrtime() - st[i].t0) > (u32)(sys_hrtime() - st[k].t0))
            k = i;                      /* (all in use: the oldest gives way) */
    }
    st[k].pid = pid;
    st[k].sh = sh;
    st[k].t0 = sys_hrtime();
    memcpy(st[k].name, nm, sizeof nm);
}
void started_window(int pid)            /* a window of pid's appeared: it started */
{
    for (int i = 0; i < NSTART; i++)
        if (st[i].pid == pid || st[i].sh)
            st[i].pid = 0;
}
/* each pass, before the general reap: the watched programs' status */
void started_poll(void)
{
    for (int i = 0; i < NSTART; i++) {
        if (!st[i].pid)
            continue;
        int s = sys_waitnb(st[i].pid);
        if (s == -2) {
            if ((u32)(sys_hrtime() - st[i].t0) > WATCH)
                st[i].pid = 0;
            continue;
        }
        st[i].pid = 0;
        if (s > 0 && !quit && !leaving) {
            char l[96], m[96];
            snprintf(l, sizeof l, "%s could not start.", st[i].name);
            if (s >= 128)
                snprintf(m, sizeof m, "It was ended by a fault or a signal (status %d).", s);
            else
                snprintf(m, sizeof m, "It ended with an error (status %d); its words are in the log.", s);
            notice(l, m);
        }
    }
}
int started_any(void)
{
    for (int i = 0; i < NSTART; i++)
        if (st[i].pid)
            return 1;
    return 0;
}
