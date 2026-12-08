/* SPDX-License-Identifier: GPL-2.0-only */
/* zdesk's bar (DESIGN D38 revision 2): one bar at the top in three zones of modules (/etc/zdesk/bar): left the Zenix
 * menu and the active program's menus (DPY_MENU), opened by a click (the Mac's way) and/or by holding the right
 * button anywhere (Workbench's), as the theme says; the middle a window list (minimised ones dimmed) or the
 * workspaces' numbers; right status blocks - the clock, memory, the network, the CPU, or a command whose first line
 * of output is shown, run every N seconds (never under 1). Menus open as a frameless window under their title and
 * also work from the keyboard (Amiga+Space, the arrows, Return, Esc). */
#include "zdesk.h"
#include "socket.h"

/* ---- the hit areas the last drawing left ---- */
enum { H_ZENIX = 1, H_MENU, H_WIN, H_WS };
#define NHIT 48
static struct { short x0, x1; u8 type; int arg; } hits[NHIT];
static int nhits;
static void hit(int x0, int x1, int type, int arg)
{
    if (nhits < NHIT)
        hits[nhits++] = (typeof(hits[0])){ (short)x0, (short)x1, (u8)type, arg };
}

/* ---- the active program's menus: "Title\tItem\tItem\nTitle..." ---- */
static char amenu[DPY_MENUBIG + 1];
static int amenu_win;
static const char *menu_title(int m)            /* the m-th title (its length up to \t or \n), 0 past the last */
{
    const char *s = amenu;
    for (int i = 0; i < m && s; i++) {
        s = strchr(s, '\n');
        if (s) s++;
    }
    return s && *s ? s : 0;
}
static int seglen(const char *s) { int n = 0; while (s[n] && s[n] != '\t' && s[n] != '\n') n++; return n; }
void menu_close(void);
static int mopen_q(void);
static void app_menus(void)
{
    if (mopen_q() >= 0)
        menu_close();                   /* the program's menus change under an open one of them: it closes */
    amenu[0] = 0;
    amenu_win = focus_id;
    if (focus_id > 0) {
        int n = dpy_call(DPY_WM_MENUGET, (u32)focus_id, (u32)amenu, DPY_MENUBIG, 0);
        amenu[n > 0 ? n : 0] = 0;
    }
}

/* ---- drawing: every pixel of the bar once, left to right (no clearing first: nothing flickers) ---- */
static int painted, bgpen;
static void upto(int x)                 /* the background from where the last piece ended to x */
{
    if (x > painted) {
        dpy_fill(bar_id, painted, 0, x - painted, bar_h - 1, bgpen);
        painted = x;
    }
}
/* text at x (line 2, the desktop's font) in fg on hb, with pad pixels of hb on each side (a highlight: lines 1 to
 * 1 + fh), the rest of its column the bar's background */
static int seg(int x, const char *s, int n, int fg, int hb, int bold, int pad)
{
    int a = x - pad, x1 = x + tw(s, n), b = x1 + pad;
    upto(a);
    dpy_fill(bar_id, a, 0, b - a, 1, bgpen);
    dpy_fill(bar_id, a, 1, b - a, 1, hb);
    if (pad) {
        dpy_fill(bar_id, a, 2, pad, fh, hb);
        dpy_fill(bar_id, x1, 2, pad, fh, hb);
    }
    utext(bar_id, x, 2, fg, hb, bold ? TA_BOLD : 0, s, n);
    if (bar_h - 1 > 2 + fh)
        dpy_fill(bar_id, a, 2 + fh, b - a, bar_h - 3 - fh, bgpen);
    if (b > painted)
        painted = b;
    return x1;
}
static int text(int x, const char *s, int n, int fg, int bg, int bold) { return seg(x, s, n, fg, bg, bold, 0); }
static char right_text[160];
static int right_x;                     /* where the right zone's text was drawn (bar_tick redraws it there) */
static void right_compose(char *r)      /* the right zone's blocks as one text (sizeof right_text) */
{
    r[0] = 0;
    for (int i = 0; i < nblocks; i++)
        if (blocks[i].zone == 2 && blocks[i].text[0]) {
            if (r[0] && strlen(r) + 2 < sizeof right_text) strcat(r, "  ");
            if (strlen(r) + strlen(blocks[i].text) < sizeof right_text) strcat(r, blocks[i].text);
        }
}
void bar_draw(void)
{
    if (bar_id <= 0)
        return;
    if (amenu_win != focus_id)
        app_menus();
    nhits = 0;
    int bg = pen(R_BAR), fg = pen(R_BARFG);
    painted = 0;
    bgpen = bg;
    dpy_fill(bar_id, 0, bar_h - 1, dpy_w, 1, pen(R_BARLINE));
    int x = 8;
    /* the right zone first: the middle's list gets what is left */
    right_compose(right_text);
    int rw = tw(right_text, (int)strlen(right_text)), rx = dpy_w - 8 - rw;
    for (int z = 0; z < 2; z++) {
        if (z == 1)
            x += 24;
        for (int i = 0; i < nblocks; i++) {
            struct block *k = &blocks[i];
            if (k->zone != z)
                continue;
            if (k->kind == B_ZENIX) {
                int x0 = x;
                x = text(x, "Zenix", 5, pen(R_LOGO), bg, 1);
                hit(x0 - 4, x + 4, H_ZENIX, 0);
                x += 16;
            } else if (k->kind == B_MENUS) {
                for (int m = 0; menu_title(m); m++) {
                    const char *t = menu_title(m);
                    int off = *t == MNU_OFF, x0 = x;
                    x = text(x, t + off, seglen(t) - off, off ? pen(R_BARDIM) : fg, bg, 0);
                    hit(x0 - 4, x + 4, H_MENU, m);
                    x += 16;
                }
            } else if (k->kind == B_WINDOWS) {
                for (int j = 0; j < NZW; j++) {
                    struct zw *w = &zws[j];
                    if (!w->id || w->own || w->ws != cur_ws)
                        continue;
                    int n = (int)strlen(w->title);
                    if (n > 12) n = 12;
                    if (!n) n = 1;
                    if (x + tw(w->title[0] ? w->title : "?", n) + 8 > rx)
                        break;
                    int cur = w->id == focus_id;
                    int x0 = x;
                    x = seg(x, w->title[0] ? w->title : "?", n, cur ? pen(R_BARCUR) : w->min ? pen(R_BARDIM) : fg,
                            cur ? pen(R_BARCURBG) : bg, cur, cur ? 4 : 0);
                    hit(x0 - 4, x + 4, H_WIN, w->id);
                    x += 16;
                }
            } else if (k->kind == B_WORKSPACES) {
                for (int n = 1; n <= 9; n++) {
                    int used = 0;
                    for (int j = 0; j < NZW; j++)
                        if (zws[j].id && !zws[j].own && zws[j].ws == n) used = 1;
                    char c = (char)('0' + n);
                    int cur = n == cur_ws, cw = tw(&c, 1);
                    seg(x, &c, 1, cur ? pen(R_BARCUR) : used ? fg : pen(R_BARDIM), cur ? pen(R_BARCURBG) : bg, cur,
                        cur ? 4 : 0);
                    hit(x - 4, x + cw + 4, H_WS, n);
                    x += cw + 8;
                }
            }
        }
    }
    if (rw)
        text(rx, right_text, (int)strlen(right_text), pen(R_CLOCK), bg, 0);
    right_x = rx;
    upto(dpy_w);
    dpy_flush();
    if (verbose)
        dprintf(1, "zdesk: bar right: %s\n", right_text);
}

/* ---- the blocks ---- */
/* the CPU as the kernel knows it (ZINE_INFO): AttnFlags with the 68060 bit the kernel sets from the PCR, and Emu68 */
const char *cpu_name(void)
{
    u32 zi[8] = { 0 };
    if (sys3(93, 0, (u32)zi, sizeof zi) < 0)
        return "68020";
    u32 a = zi[2];
    const char *c = a & 0x80 ? "68060" : a & 0x08 ? "68040" : a & 0x04 ? "68030" : "68020";
    if (zi[0] >= 32 && (zi[7] & 1)) {   /* UZI_EMU68: the 68k is Emu68's (a PiStorm) */
        static char e[20];
        sprintf(e, "Emu68 %s", c);
        return e;
    }
    return c;
}
static void kb(char *o, u32 k, const char *name)  /* as free -h: K, M or G, one decimal below 10 */
{
    static const char unit[] = "KMG";
    int u = 0;
    u32 whole = k, tenth = 0;
    while (whole >= 1024 && u < 2) {
        tenth = whole % 1024 * 10 / 1024;
        whole /= 1024;
        u++;
    }
    if (whole < 10 && u)
        sprintf(o, "%s %u.%u%c", name, whole, tenth, unit[u]);
    else
        sprintf(o, "%s %u%c", name, whole, unit[u]);
}
static void cmd_start(struct block *k)
{
    int fd[2];
    if (sys_pipe(fd) < 0)
        return;
    char *argv[] = { "/bin/sh", "-c", k->cmd, 0 };
    int io[3] = { 0, fd[1], 2 };
    int pid = sys_spawn("/bin/sh", argv, io);
    sys_close(fd[1]);
    if (pid < 0) {
        sys_close(fd[0]);
        strcpy(k->text, "?");
        return;
    }
    k->pid = pid;
    k->fd = fd[0];
    k->nout = 0;
    k->started = sys_ticks();
}
static void cmd_end(struct block *k, int show)
{
    if (k->fd >= 0)
        sys_close(k->fd);
    k->fd = -1;
    if (k->pid > 0) {
        if (sys_waitnb(k->pid) == -2) {         /* still running: it has had its time */
            sys_killsig(k->pid, SIGKILL);
            sys_wait(k->pid);
        }
    }
    k->pid = 0;
    if (show) {
        k->out[k->nout] = 0;
        char *nl = strchr(k->out, '\n');
        if (nl) *nl = 0;
        strncpy(k->text, k->out, sizeof k->text - 1);
    }
}
void bar_poll(struct pollfd *p, int *n)
{
    for (int i = 0; i < nblocks; i++)
        if (blocks[i].fd >= 0 && *n < 16) {
            p[*n].fd = blocks[i].fd;
            p[*n].events = POLLIN;
            p[*n].revents = 0;
            (*n)++;
        }
}
void bar_tick(void)
{
    int changed = 0;
    u32 now = sys_ticks();
    for (int i = 0; i < nblocks; i++) {
        struct block *k = &blocks[i];
        char t[48];
        if (k->fd >= 0) {                       /* a command's output so far */
            struct pollfd p = { k->fd, POLLIN, 0 };
            if (sys_evwait(&p, 1, 0) > 0) {
                int r = sys_read(k->fd, k->out + k->nout, (u32)(sizeof k->out - 1 - k->nout));
                if (r > 0)
                    k->nout += r;
                int nl = 0;
                for (int j = 0; j < k->nout; j++) nl |= k->out[j] == '\n';
                if (r <= 0 || nl || k->nout >= (int)sizeof k->out - 1) {
                    cmd_end(k, 1);
                    changed |= k->zone == 2 ? 1 : 2;
                }
            } else if ((u32)(now - k->started) > (u32)(k->every < 10 ? 10 : k->every) * 100) {
                cmd_end(k, 0);                  /* a command that does not answer in time: ended, its text kept */
            }
        }
        if (!k->every || (int)(now - k->due) < 0)
            continue;
        k->due = now + (u32)k->every * 100;
        t[0] = 0;
        if (k->kind == B_CLOCK) {
            u32 s = sys_time() % 86400;
            sprintf(t, "%02u:%02u", s / 3600, s / 60 % 60);
        } else if (k->kind == B_MEMORY) {
            u32 mi[4];
            if (sys_meminfo(mi) == 0) {
                char c[20], f[20];
                kb(c, mi[0] >> 10, "chip");
                if (mi[1]) {
                    kb(f, mi[1] >> 10, "fast");
                    sprintf(t, "%s %s", c, f);
                } else
                    strcpy(t, c);
            }
        } else if (k->kind == B_CPU) {
            strcpy(t, cpu_name());
        } else if (k->kind == B_NETWORK) {
            int s = socket(AF_INET, SOCK_DGRAM, 0);
            strcpy(t, "net off");
            if (s >= 0) {
                static struct unetif rows[4];
                struct usockreq r;
                memset(&r, 0, sizeof r);
                r.buf = (u32)rows;
                r.len = sizeof rows;
                r.flags = sizeof rows[0];
                int n = sys_sock(SOCK_IFLIST | (u32)sizeof r << 16, s, &r);
                for (int j = 0; j < n; j++)
                    if (strcmp(rows[j].name, "lo")) {
                        u32 a = rows[j].addr;
                        sprintf(t, "%s %u.%u.%u.%u", rows[j].name, a >> 24, a >> 16 & 255, a >> 8 & 255, a & 255);
                        break;
                    }
                sys_close(s);
            }
        } else if (k->kind == B_CMD) {
            if (k->fd < 0)
                cmd_start(k);
            continue;
        } else
            continue;
        if (strcmp(t, k->text)) {
            strcpy(k->text, t);
            changed |= k->zone == 2 ? 1 : 2;
        }
    }
    if (!changed)
        return;
    char r[sizeof right_text];
    right_compose(r);
    if (changed == 1 && bar_id > 0 && strlen(r) == strlen(right_text)) {    /* the status alone, as long as before: */
        int n = (int)strlen(r);                                             /* its letters, over the old ones */
        dpy_text(bar_id, right_x, 2, pen(R_CLOCK), pen(R_BAR), 0, r, n);
        strcpy(right_text, r);
        dpy_flush();
        if (verbose)
            dprintf(1, "zdesk: bar right: %s\n", right_text);
    } else
        bar_draw();
}

/* ---- menus ---- */
static int mopen = -2;                  /* -2 none, -1 the Zenix menu, else the active program's menu m */
static int mopen_q(void) { return mopen; }
static int mfor;                        /* the window whose menu is open (a pick goes to it, not to a newer focus) */
static int mwin, mx, mw, mh, sel = -1, nitems, held, sticky, kbd;
static int mtitle_x, mcheck;            /* mcheck: the menu has check marks (their room at the left) */
static int swin, sx, sy, sw, sh, ssel = -1, nsub, sfor = -1, scheck;    /* the open item's sub-menu (D57) */
#define NMI 63                          /* Intuition's most items a menu */
/* an item of the menus' text (D57, display/proto.h's grammar): its flags, label, shortcut and sub-items */
struct mitem { const char *lab, *key, *sub; int llen, klen; u8 off, chk, ckd, bar; };
static const char *parse_item(const char *s, struct mitem *it)
{
    memset(it, 0, sizeof *it);
    for (;; s++) {
        if (*s == MNU_OFF) it->off = 1;
        else if (*s == MNU_CHECKIT) it->chk = 1;
        else if (*s == MNU_CHECKED) it->chk = it->ckd = 1;
        else if (*s == MNU_BAR) it->bar = 1;
        else break;
    }
    it->lab = s;
    while (*s && *s != '\t' && *s != '\n' && *s != MNU_KEY && *s != MNU_SUB)
        s++;
    it->llen = (int)(s - it->lab);
    if (*s == MNU_KEY) {
        it->key = ++s;
        while (*s && *s != '\t' && *s != '\n' && *s != MNU_SUB)
            s++;
        it->klen = (int)(s - it->key);
    }
    if (*s == MNU_SUB && !it->sub)
        it->sub = s;
    return s;
}
static int title_off(int m) { const char *t = menu_title(m); return t && *t == MNU_OFF; }
/* the i-th item of the open menu (0 past the last) */
static int item_get(int i, struct mitem *it)
{
    memset(it, 0, sizeof *it);
    if (mopen == -1) {                  /* the programs, Amiga (its sub-menu, D57 15.2), About Zenix, Log out */
        int a = namiga > 0, k = i - nmenu_items;
        const char *t = i < nmenu_items ? menu_items[i].label : a && k == 0 ? "Amiga" : k == a ? "About Zenix" :
                        k == a + 1 ? "Log out" : 0;
        if (!t)
            return 0;
        it->lab = t;
        it->llen = (int)strlen(t);
        if (a && k == 0)
            it->sub = amiga_sub;
        return 1;
    }
    const char *s = menu_title(mopen);
    for (int k = 0; s && k <= i; k++) {
        s += seglen(s);
        if (*s != '\t')
            return 0;
        s++;
    }
    if (!s)
        return 0;
    parse_item(s, it);
    if (title_off(mopen))
        it->off = 1;
    return 1;
}
/* the j-th sub-item of item it */
static int sub_get(const struct mitem *it, int j, struct mitem *o)
{
    const char *s = it->sub;
    for (int k = 0; s && *s == MNU_SUB; k++) {
        s = parse_item(s + 1, o);
        if (k == j) {
            o->sub = 0;
            o->off |= it->off;
            return 1;
        }
    }
    return 0;
}
static int pickable(const struct mitem *it) { return !it->off && !it->bar; }
/* a label cut at 60 bytes on a whole UTF-8 character: the menu stays on the screen */
static int item_n(const char *s, int n)
{
    if (n <= 60)
        return n;
    n = 60;
    while (n > 0 && ((u8)s[n] & 0xC0) == 0x80)
        n--;
    return n;
}
static int ih(void) { return fh + 2; }
static int item_w(const struct mitem *it, int chk)      /* its width without the margins */
{
    int w = (chk ? 14 : 0) + tw(it->lab, item_n(it->lab, it->llen));
    if (it->klen) w += 16 + tw(it->key, it->klen);
    if (it->sub) w += 16;
    return w;
}
static void check_mark(int win, int x, int y, int pen)  /* a tick from fills (no glyph needed) */
{
    static const u8 tick[7][2] = { { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 5 }, { 4, 4 }, { 5, 3 }, { 6, 2 } };
    for (int k = 0; k < 7; k++)
        dpy_fill(win, x + tick[k][0], y + tick[k][1], 2, 1, pen);
}
/* item i of a menu window (ih() lines from line 2): every pixel drawn once, in its final colour */
static void draw_item(int win, int w, const struct mitem *it, int i, int on, int chk)
{
    int bg = pen(on ? R_SELBG : R_MENUBG), fg = it->off ? pen(R_BARDIM) : pen(on ? R_SELFG : R_MENUFG);
    int y = 2 + ih() * i, x = 8 + (chk ? 14 : 0);
    dpy_fill(win, 1, y, w - 2, ih(), bg);
    if (it->bar) {
        dpy_fill(win, 4, y + ih() / 2, w - 8, 1, pen(R_BARDIM));
        return;
    }
    if (it->ckd)
        check_mark(win, 6, y + (fh - 8) / 2 + 1, fg);
    int n = item_n(it->lab, it->llen), lw = tw(it->lab, n), right = w - 8 - (it->sub ? 12 : 0);
    if (x + lw > right)
        lw = right - x;
    utext(win, x, y + 1, fg, bg, 0, it->lab, n);
    if (it->klen) {
        int kw = tw(it->key, it->klen);
        utext(win, right - kw, y + 1, fg, bg, 0, it->key, it->klen);
    }
    if (it->sub)
        utext(win, w - 16, y + 1, fg, bg, 0, "\xC2\xBB", 2);   /* » */
}
static void menu_item(int i)
{
    struct mitem it;
    if (mwin && item_get(i, &it))
        draw_item(mwin, mw, &it, i, i == sel, mcheck);
}
static void sub_item(int j)
{
    struct mitem it, o;
    if (swin && item_get(sfor, &it) && sub_get(&it, j, &o))
        draw_item(swin, sw, &o, j, j == ssel, scheck);
}
static void frame_of(int win, int w, int h)
{
    int fg = pen(R_MENUFG), bg = pen(R_MENUBG);
    dpy_fill(win, 0, 0, w, 1, fg);
    dpy_fill(win, 0, h - 1, w, 1, fg);
    dpy_fill(win, 0, 1, 1, h - 2, fg);
    dpy_fill(win, w - 1, 1, 1, h - 2, fg);
    dpy_fill(win, 1, 1, w - 2, 1, bg);
    dpy_fill(win, 1, h - 2, w - 2, 1, bg);
}
static void menu_paint(void)            /* the whole menu: when it opens, and on EV_EXPOSE */
{
    if (!mwin)
        return;
    u32 t0 = sys_hrtime();
    frame_of(mwin, mw, mh);
    for (int i = 0; i < nitems; i++)
        menu_item(i);
    dpy_flush();
    if (verbose)                        /* the E-clock (709,379 Hz on PAL): the server's drawing included */
        dprintf(1, "zdesk: menu drawn in %u us\n", (u32)(sys_hrtime() - t0) * 1000u / 709u);
}
static void sub_paint(void)
{
    if (!swin)
        return;
    frame_of(swin, sw, sh);
    for (int j = 0; j < nsub; j++)
        sub_item(j);
    dpy_flush();
    if (verbose)
        dprintf(1, "zdesk: sub-menu drawn\n");
}
static void sub_close(void)
{
    if (swin)
        dpy_destroy(swin);
    swin = 0;
    sfor = -1;
    ssel = -1;
    nsub = 0;
}
static void sub_open(int i)             /* item i's sub-menu beside it, if it has one */
{
    struct mitem it, o;
    if (i == sfor)
        return;
    sub_close();
    if (i < 0 || !item_get(i, &it) || !it.sub || it.off)
        return;
    int maxw = 32;
    scheck = 0;
    int most = (dpy_h - 4) / ih();      /* as many as fit on the screen (as the menu itself) */
    for (nsub = 0; nsub < 31 && nsub < most && sub_get(&it, nsub, &o); nsub++)
        scheck |= o.chk;
    for (int j = 0; j < nsub; j++) {
        sub_get(&it, j, &o);
        int w = item_w(&o, scheck);
        if (w > maxw) maxw = w;
    }
    if (!nsub)
        return;
    if (maxw > dpy_w - 32)
        maxw = dpy_w - 32;
    sw = maxw + 16;
    sh = ih() * nsub + 4;
    sx = (mx + mw - 8 + sw > dpy_w ? mx - sw + 8 : mx + mw - 8) & ~7;
    if (sx < 0) sx = 0;
    sy = bar_h + ih() * i;
    if (sy + sh > dpy_h) sy = dpy_h - sh;
    if (sy < 0) sy = 0;
    sfor = i;
    swin = dpy_window(WK_BAR, "", sx, sy, sw, sh, WF_MOTION);
    if (swin < 0)
        swin = 0;                       /* drawn at its EV_EXPOSE */
}
static void menu_select(int s)          /* the highlight moves: the two items that change, nothing else */
{
    if (s == sel)
        return;
    int old = sel;
    sel = s;
    if (!mwin)
        return;
    u32 t0 = sys_hrtime();
    if (old >= 0)
        menu_item(old);
    if (s >= 0)
        menu_item(s);
    dpy_flush();
    if (s >= 0)
        sub_open(s);
    if (verbose)
        dprintf(1, "zdesk: highlight moved in %u us\n", (u32)(sys_hrtime() - t0) * 1000u / 709u);
}
static void sub_select(int j)
{
    if (j == ssel)
        return;
    int old = ssel;
    ssel = j;
    if (old >= 0) sub_item(old);
    if (j >= 0) sub_item(j);
    dpy_flush();
    if (verbose)
        dprintf(1, "zdesk: sub highlight %d\n", j);
}
int menu_open(void) { return mopen != -2; }
int menu_win(int id) { return id && (id == mwin || id == swin); }
static int picked;                      /* menu_close from pick(): no MENUPICK_NULL */
void menu_close(void)
{
    if (mopen >= 0 && !picked && mfor > 0) /* the program's menus closed without a pick (D57 15.9: guests only) */
        dpy_call(DPY_WM_MENUPICK, (u32)mfor, 255, MENUPICK_NULL, 0);
    picked = 0;
    sub_close();
    if (mwin)
        dpy_destroy(mwin);
    mwin = 0;
    mopen = -2;
    sel = -1;
    held = sticky = 0;
    if (kbd) {
        kbd = 0;
        extern void grabs_set(int menu);
        grabs_set(0);
    }
}
static void menu_show(int which, int x)
{
    if (which == mopen)
        return;
    if (which == -1)
        amiga_load();                   /* (D57 15.2: an install shows without a restart) */
    if (which >= 0 && mopen < 0 && focus_id > 0)  /* a program's menus about to show (D57 15.9: guests only) */
        dpy_call(DPY_WM_MENUPICK, (u32)focus_id, 255, MENUPICK_VERIFY, 0);
    sub_close();
    if (mwin)
        dpy_destroy(mwin);
    mwin = 0;
    mopen = which;
    sel = -1;
    nitems = 0;
    mcheck = 0;
    int maxw = 32, most = (dpy_h - bar_h - 4) / ih();
    struct mitem it;
    mfor = focus_id;
    while (nitems < NMI && nitems < most && item_get(nitems, &it)) {
        mcheck |= it.chk;
        nitems++;
    }
    for (int i = 0; i < nitems; i++) {
        item_get(i, &it);
        int w = item_w(&it, mcheck);
        if (w > maxw) maxw = w;
    }
    if (maxw > dpy_w - 32)
        maxw = dpy_w - 32;
    mw = maxw + 16;
    mh = ih() * nitems + 4;
    mx = (x + mw > dpy_w ? dpy_w - mw : x) & ~7;   /* the server puts an inside on an 8-pixel column */
    mtitle_x = x;
    mwin = dpy_window(WK_BAR, "", mx, bar_h, mw, mh, WF_MOTION);
    if (mwin < 0)
        mwin = 0;                       /* drawn once, at its EV_EXPOSE */
    if (verbose)
        dprintf(1, "zdesk: menu at %d %d %d %d\n", mx, bar_h, mw, mh);
}
static void pick(void)
{
    int m = mopen, i = sel, j = ssel;
    struct mitem it, o;
    int ok = i >= 0 && item_get(i, &it) && pickable(&it);
    if (ok && it.sub)                   /* an item with sub-items is picked by one of them */
        ok = j >= 0 && sub_get(&it, j, &o) && pickable(&o);
    else
        j = -1;
    picked = ok;
    menu_close();
    if (!ok)
        return;
    if (m == -1) {
        int a = namiga > 0, k = i - nmenu_items;
        if (i < nmenu_items) run(menu_items[i].cmd);
        else if (a && k == 0) { if (j >= 0 && j < namiga) run_amiga(amiga_items[j].label, amiga_items[j].cmd); }
        else if (k == a) about();
        else logout();
    } else if (mfor > 0)
        dpy_call(DPY_WM_MENUPICK, (u32)mfor, (u32)m, (u32)i | (u32)(j + 1) << 8, 0);
}
static int title_at(int x, int *which, int *tx)
{
    for (int i = 0; i < nhits; i++)
        if (x >= hits[i].x0 && x < hits[i].x1 && (hits[i].type == H_ZENIX || hits[i].type == H_MENU)) {
            *which = hits[i].type == H_ZENIX ? -1 : hits[i].arg;
            *tx = hits[i].x0;
            return 1;
        }
    return 0;
}
/* the pointer at x, y (screen) while a menu is held or shown */
static void track(int x, int y)
{
    int w, tx;
    if (y < bar_h && title_at(x, &w, &tx))
        menu_show(w, tx);
    if (swin && x >= sx && x < sx + sw && y >= sy + 2 && y < sy + 2 + ih() * nsub) {
        struct mitem it, o;
        int j = (y - sy - 2) / ih();
        sub_select(item_get(sfor, &it) && sub_get(&it, j, &o) && pickable(&o) ? j : -1);
        return;
    }
    if (swin)
        sub_select(-1);
    int s = -1;
    if (mwin && x >= mx && x < mx + mw && y >= bar_h + 2 && y < bar_h + 2 + ih() * nitems) {
        struct mitem it;
        s = (y - bar_h - 2) / ih();
        if (!item_get(s, &it) || !pickable(&it))
            s = -1;
    } else if (swin)
        return;                         /* between the menu and its sub-menu: both stay */
    menu_select(s);
    if (s < 0)
        sub_close();
}
void menu_hold(int button)
{
    if (!(th.menus & M_HOLD) && button == 2)
        return;
    if (dpy_call(DPY_WM_PGRAB, (u32)bar_id, 0, 0, 0) < 0)
        return;
    held = button;
    sticky = 0;
}
void menu_keyboard(void)
{
    extern void grabs_set(int menu);
    if (menu_open()) {
        menu_close();
        return;
    }
    menu_show(-1, 4);
    sel = 0;
    kbd = 1;
    grabs_set(1);
}
static void key_step(int d)             /* Up/Down: the next item that can be picked */
{
    struct mitem it, o;
    if (swin && ssel >= 0) {
        item_get(sfor, &it);
        for (int k = 1; k <= nsub; k++) {
            int j = (ssel + (d > 0 ? k : nsub - k)) % nsub;
            if (sub_get(&it, j, &o) && pickable(&o)) { sub_select(j); return; }
        }
        return;
    }
    for (int k = 1; k <= nitems; k++) {
        int i = ((sel < 0 ? (d > 0 ? -1 : 0) : sel) + (d > 0 ? k : nitems - k) + nitems) % (nitems ? nitems : 1);
        if (item_get(i, &it) && pickable(&it)) { menu_select(i); return; }
    }
}
void menu_key(int code)
{
    int w, tx;
    struct mitem it, o;
    if (code == 0x45) { menu_close(); return; }                 /* Esc */
    if (code == 0x44 || code == 0x43) { pick(); return; }       /* Return */
    if (code == 0x4C || code == 0x4D) { key_step(code == 0x4D ? 1 : -1); return; }      /* Up, Down */
    if (code == 0x4E && swin && ssel < 0 && item_get(sfor, &it)) {      /* Right: into the sub-menu */
        for (int j = 0; j < nsub; j++)
            if (sub_get(&it, j, &o) && pickable(&o)) { sub_select(j); return; }
    }
    if (code == 0x4F && swin && ssel >= 0) { sub_select(-1); return; }  /* Left: out of it */
    if (code == 0x4E || code == 0x4F) {                         /* Right, Left: the next or previous menu */
        int k = -1, cur = -1;
        for (int i = 0; i < nhits; i++)
            if ((hits[i].type == H_ZENIX && mopen == -1) || (hits[i].type == H_MENU && hits[i].arg == mopen))
                cur = i;
        for (int d = 1; d < nhits && cur >= 0; d++) {
            int i = (cur + (code == 0x4E ? d : nhits - d)) % nhits;
            if (hits[i].type == H_ZENIX || hits[i].type == H_MENU) { k = i; break; }
        }
        if (k >= 0 && title_at(hits[k].x0 + 4, &w, &tx)) {
            menu_show(w, tx);
            sel = -1;
            key_step(1);
        }
    }
}

void bar_menus_changed(void)
{
    amenu_win = -1;
    bar_draw();
}

void bar_event(const struct dpyev *e)
{
    if (e->type == EV_EXPOSE) {
        if (e->win == swin && swin)
            sub_paint();
        else if (e->win == mwin)
            menu_paint();
        else if (e->win == bar_id)
            bar_draw();
        return;
    }
    int x = e->x, y = e->y;
    if (e->win == mwin) {               /* the menu's own window: window-relative */
        x += mx;
        y += bar_h;
    } else if (swin && e->win == swin) {    /* the sub-menu's (D57) */
        x += sx;
        y += sy;
    }
    if (held || (mopen != -2 && e->type == EV_MOTION)) {
        if (e->type == EV_MOTION)
            track(x, y);
        if (e->type == EV_BUTTON && (e->code & 0x80) && held && (e->code & 0x7F) == held) {
            held = 0;
            int w, tx;
            if (sel >= 0)
                pick();
            else if (mopen != -2 && y < bar_h && title_at(x, &w, &tx) && (th.menus & M_CLICK))
                sticky = 1;             /* let go on its title: the menu stays, a click picks */
            else
                menu_close();
        }
        return;
    }
    if (e->type != EV_BUTTON || (e->code & 0x80))
        return;
    int b = e->code & 0x7F;
    if (b == 2) {
        menu_close();
        menu_hold(2);
        if (held)
            track(x, y);
        return;
    }
    if (b != 1)
        return;
    if (e->win == mwin || (swin && e->win == swin)) {      /* a click in a menu that stayed */
        track(x, y);
        pick();
        return;
    }
    for (int i = 0; i < nhits; i++) {
        if (x < hits[i].x0 || x >= hits[i].x1)
            continue;
        if ((hits[i].type == H_ZENIX || hits[i].type == H_MENU) && (th.menus & M_CLICK)) {
            if (sticky && ((hits[i].type == H_ZENIX && mopen == -1) || hits[i].arg == mopen)) {
                menu_close();
                return;
            }
            menu_close();
            menu_show(hits[i].type == H_ZENIX ? -1 : hits[i].arg, hits[i].x0);
            menu_hold(1);
            return;
        }
        menu_close();
        if (hits[i].type == H_WIN) {
            struct zw *w = zw_get(hits[i].arg);
            if (w && w->min) {
                w->min = 0;
                dpy_call(DPY_WM_SHOW, (u32)w->id, 0, 0, 0);
            }
            focus_win(hits[i].arg);
        } else if (hits[i].type == H_WS) {
            extern void workspace(int n);
            workspace(hits[i].arg);
        }
        return;
    }
    menu_close();
}

void bar_init(void)
{
    u32 now = sys_ticks();
    for (int i = 0; i < nblocks; i++)
        blocks[i].due = now;
    bar_tick();
}
