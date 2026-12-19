/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-software: software and updates (DESIGN D71 4.4, docs/d71-zenith-tools.md; docs/man/zenith-software.txt). A
 * window over zpkg: the installed packages, the available ones (the stored package list) and the updates, each a
 * table with a search; the chosen package's details beside it with its action (install, remove, update); "Check for
 * updates" (zpkg -Sy) and "Update all" (zpkg -Syu) with zpkg's output as it comes. zpkg stays the one place that
 * knows packages: the window reads its output, never its files. Changes are root's as zpkg's are: root runs zpkg,
 * another user runs it through sudo, whose password question is answered in the window (zrun.c). */
#include "zx.h"
#include "zrun.h"

static const char USAGE[] = "usage: zenith-software [-v] [-at X Y] [-size W H] [installed|available|updates]\n"
                            "       zenith-software -K\n";
#define ZPKG "/bin/zpkg"

/* ================================================================ the packages */
struct pkg { char name[24], ver[24], newver[24]; char *desc; u8 inst, upd, avail; };
static struct pkg *P;
static int np, cap;
static int have_list = -1;              /* the stored list: -1 not read, 0 none (msg says why), 1 read */
static char list_why[160];
static int nupd, sys_upd;
static char sys_upd_text[80];
static struct pkg *find(const char *n)
{
    for (int i = 0; i < np; i++) if (!strcmp(P[i].name, n)) return &P[i];
    return 0;
}
static struct pkg *add(const char *n)
{
    struct pkg *p = find(n);
    if (p) return p;
    if (np == cap) {
        int nc = cap ? cap * 2 : 64;
        struct pkg *q = realloc(P, (u32)nc * sizeof *P);
        if (!q) return 0;
        P = q;
        cap = nc;
    }
    p = &P[np++];
    memset(p, 0, sizeof *p);
    snprintf(p->name, sizeof p->name, "%s", n);
    return p;
}
static char *word(char **s)             /* the next word of a line */
{
    while (**s == ' ') (*s)++;
    char *w = *s;
    while (**s && **s != ' ') (*s)++;
    if (**s) *(*s)++ = 0;
    return w;
}
static void read_lists(void)
{
    u32 len;
    int st;
    for (int i = 0; i < np; i++) free(P[i].desc);
    np = 0;
    nupd = sys_upd = 0;
    /* installed: "name version[  (needs ...)]" */
    char *q[] = { ZPKG, "-Q", "--color=never", 0 };
    char *b = zrun_read(q, 65536, &len, &st);
    for (char *l = b, *e; l && *l; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        if (!strncmp(l, "zpkg: ", 6) || !*l) continue;
        char *s = l, *n = word(&s), *v = word(&s);
        struct pkg *p = add(n);
        if (p) { p->inst = 1; snprintf(p->ver, sizeof p->ver, "%s", v); }
    }
    free(b);
    /* the stored list: "name   version [state]" then its description, 4 in */
    char *ss[] = { ZPKG, "-Ss", "--color=never", 0 };
    b = zrun_read(ss, 262144, &len, &st);
    have_list = st == 0;
    list_why[0] = 0;
    struct pkg *cur = 0;
    for (char *l = b, *e; l && *l; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        if (!strncmp(l, "zpkg: ", 6)) {
            if (!list_why[0]) snprintf(list_why, sizeof list_why, "%s", l + 6);
            continue;
        }
        if (!strncmp(l, "    ", 4) && cur) {        /* a description's line */
            u32 o = cur->desc ? strlen(cur->desc) : 0, n = strlen(l + 4);
            char *d = realloc(cur->desc, o + n + 2);
            if (!d) continue;
            if (o) d[o++] = ' ';
            memcpy(d + o, l + 4, n + 1);
            cur->desc = d;
            continue;
        }
        char *s = l, *n = word(&s), *v = word(&s);
        if (!*n) continue;
        cur = add(n);
        if (!cur) continue;
        cur->avail = 1;
        if (!cur->inst) snprintf(cur->ver, sizeof cur->ver, "%s", v);
        else if (strcmp(cur->ver, v)) snprintf(cur->newver, sizeof cur->newver, "%s", v);
    }
    free(b);
    if (!have_list && (!list_why[0] || !strncmp(list_why, "no package list yet", 19)))
        snprintf(list_why, sizeof list_why, "No package list yet. Check for updates fetches it from the servers.");
    /* the updates: "name old -> new"; "Zenix (the system) N -> V (n)" */
    char *u[] = { ZPKG, "-Qu", "--color=never", 0 };
    b = zrun_read(u, 65536, &len, &st);
    for (char *l = b, *e; l && *l; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        char *ar = strstr(l, " -> ");
        if (!ar || !strncmp(l, "zpkg: ", 6)) continue;
        if (!strncmp(l, "Zenix ", 6)) { sys_upd = 1; snprintf(sys_upd_text, sizeof sys_upd_text, "%s", l); nupd++; continue; }
        char *s = l, *n = word(&s);
        struct pkg *p = find(n);
        if (p) { p->upd = 1; snprintf(p->newver, sizeof p->newver, "%s", ar + 4); nupd++; }
    }
    free(b);
}

/* ================================================================ the views */
enum { V_INST, V_AVAIL, V_UPD };
static int view;
static const char *const tabn0[] = { "Installed", "Available", "Updates" };
static char updtab[24];
static const char *tabn[3];
static int order[512], norder;
static struct zx_field search, pass;
static int search_focus;
static const struct zx_col cols[] = { { "Package", 0, 0 }, { "Version", 26, 0 }, { "State", 22, 0 } };
static struct zx_table T = { 0, 0, 0, 0, cols, 3, 0, -1, 0, 0, 0, -1, 0, 0, 0, { 0 }, { 0 } };
static int has(const char *s, const char *w)
{
    if (!s) return !*w;
    for (; *s; s++) {
        int i = 0;
        while (w[i] && s[i] && tolower((u8)s[i]) == tolower((u8)w[i])) i++;
        if (!w[i]) return 1;
    }
    return !*w;
}
static void filter(void)
{
    const char *sel = T.sel >= 0 && T.sel < norder ? P[order[T.sel]].name : "";
    char keep[24];
    snprintf(keep, sizeof keep, "%s", sel);
    norder = 0;
    for (int i = 0; i < np && norder < 512; i++) {
        struct pkg *p = &P[i];
        if (view == V_INST && !p->inst) continue;
        if (view == V_AVAIL && !p->avail) continue;
        if (view == V_UPD && !p->upd) continue;
        if (search.e.n && !has(p->name, search.e.b) && !has(p->desc, search.e.b)) continue;
        order[norder++] = i;
    }
    for (int a = 1; a < norder; a++)    /* by name */
        for (int b = a; b > 0 && strcmp(P[order[b - 1]].name, P[order[b]].name) > 0; b--) {
            int t = order[b]; order[b] = order[b - 1]; order[b - 1] = t;
        }
    T.count = norder;
    T.sel = norder ? 0 : -1;
    for (int k = 0; k < norder; k++) if (!strcmp(P[order[k]].name, keep)) T.sel = k;
    zx_table_show(&T);
    snprintf(updtab, sizeof updtab, nupd ? "Updates (%d)" : "Updates", nupd);
}
static const char *cell(int r, int c)
{
    static char b[56];
    struct pkg *p = &P[order[r]];
    if (c == 0) return p->name;
    if (c == 1) { if (p->upd || (p->inst && p->newver[0])) snprintf(b, sizeof b, "%s > %s", p->ver, p->newver); else return p->ver; return b; }
    return p->upd ? "update" : p->inst ? "installed" : "";
}
static unsigned colour(int r, int c)
{
    struct pkg *p = &P[order[r]];
    return c == 2 && p->upd ? C(ZC_ACCENT) : c == 2 && p->inst ? C(ZC_OK) : 0;
}
static int icon(int r) { (void)r; return zt_icon("package", 16); }

/* ================================================================ the details */
static char det_name[24], *det_text;    /* zpkg -Si / -Qi of the chosen package */
static void details(void)
{
    if (T.sel < 0 || T.sel >= norder) { free(det_text); det_text = 0; det_name[0] = 0; return; }
    struct pkg *p = &P[order[T.sel]];
    if (!strcmp(det_name, p->name) && det_text) return;
    snprintf(det_name, sizeof det_name, "%s", p->name);
    free(det_text);
    char *av[] = { ZPKG, p->avail ? "-Si" : "-Qi", "--color=never", p->name, 0 };
    u32 len;
    int st;
    det_text = zrun_read(av, 16384, &len, &st);
    zx_say_verbose("details %s: %s", p->name, det_text && len ? "read" : "none");
}

/* ================================================================ a job: zpkg changing the system */
static struct zrun job;
static char job_what[64];
static int job_kind;                    /* 1 check, 2 update all, 3 install, 4 remove, 5 restart */
static int job_steps, job_total, need_reboot;
/* zpkg's last lines read into plain words (DESIGN D76, docs/d76-updates.md 2.4): what was installed, what waits, the
 * system update that wants a restart; zpkg's own lines only on request (Ctrl+L) */
static int n_inst, uptodate;
static char sysname[40];                /* "Zenix 0.2, 2026121504": the system update waiting for a restart */
static const char *phase;               /* what zpkg does now, in a word or three */
#define NLOG 64
static char logl[NLOG][96];
static int nlog;
static struct zx_bar bar;
static int show_log;
enum { D_HEAD = 1, D_BAR = 2, D_TABLE = 4, D_DET = 8, D_ALL = 15 };
static void on_line(struct zrun *r, const char *l)
{
    (void)r;
    if (nlog == NLOG) { memmove(logl[0], logl[1], sizeof logl[0] * (NLOG - 1)); nlog--; }
    snprintf(logl[nlog++], sizeof logl[0], "%s", l);
    zx_say_verbose("zpkg: %s", l);
    const char *z = !strncmp(l, "zpkg: ", 6) ? l + 6 : l, *s;
    int n;
    if ((s = strstr(z, "restart to finish the system update (")) != 0) {
        s += 37;
        snprintf(sysname, sizeof sysname, "%.*s", (int)(strchr(s, ')') ? strchr(s, ')') - s : (long)strlen(s)), s);
        need_reboot = 1;
    } else if (strstr(z, "to finish: reboot")) {         /* (an older zpkg's words) */
        snprintf(sysname, sizeof sysname, "Zenix");
        need_reboot = 1;
    }
    char *e;
    n = *z >= '0' && *z <= '9' ? (int)strtoul(z, &e, 10) : -1;
    if (n >= 0 && !strncmp(e, " package", 8) && strstr(z, " installed") && !strstr(z, " of ")) n_inst = n;
    if (strstr(z, "everything is up to date")) uptodate = 1;
    if (strstr(z, "installed") || strstr(z, "removed") || strstr(z, "fetched")) job_steps++;
    if (!strncmp(z, "writing Zenix", 13)) phase = "Putting the system update in place";
    else if (strstr(l, "zup: ") == l || strstr(z, "installing")) phase = "Installing";
    else if (strstr(z, "fetch") || strstr(z, "download")) phase = "Fetching";
    zx_dirty |= D_BAR | D_DET;
}
static void layout(void);
static void start(int kind, char *const *argv, const char *what)
{
    if (job.pid && !job.done) { zx_bar_set(&bar, ZXI_ERR, "%s is still running", job_what); return; }
    snprintf(job_what, sizeof job_what, "%s", what);
    job_kind = kind;
    job_steps = 0;
    job_total = kind == 2 ? nupd : 1;
    need_reboot = 0;
    n_inst = uptodate = 0;
    sysname[0] = 0;
    phase = "Starting";
    nlog = 0;
    job.on_line = on_line;
    int r = zrun_start(&job, zrun_root(argv));
    zx_bar_set(&bar, ZXI_INFO, "%s...", what);
    bar.until = 0;
    if (r < 0) zx_bar_set(&bar, ZXI_ERR, "%s: zpkg did not start: %s", what, zstrerror(r) ? zstrerror(r) : "?");
    zx_say_verbose("job %s%s", what, sys_getuid() ? " (through sudo)" : "");
    show_log = 0;                       /* (zpkg's lines on request: Ctrl+L) */
    layout();
    zx_dirty = ZX_ALL;
}
static void job_done(void)
{
    int st = job.status;
    zx_say_verbose("job %s ended: status %d", job_what, st);
    if (st == 0) {
        if (job_kind == 5) return;
        read_lists();
        filter();
        free(det_text); det_text = 0; det_name[0] = 0;
        details();
        if (need_reboot) {
            if (n_inst) zx_bar_set(&bar, ZXI_ASK, "Installed %d update%s. Restart to finish the system update (%s)", n_inst,
                                   n_inst == 1 ? "" : "s", sysname);
            else zx_bar_set(&bar, ZXI_ASK, "Restart to finish the system update (%s)", sysname);
            bar.btn[0] = "Later"; bar.btn[1] = "Restart now"; bar.nbtn = 2;
        } else if (n_inst)
            zx_bar_set(&bar, ZXI_OK, "Installed %d update%s", n_inst, n_inst == 1 ? "" : "s");
        else if (job_kind == 2 && uptodate)
            zx_bar_set(&bar, ZXI_OK, "Up to date");
        else if (job_kind == 1)
            zx_bar_set(&bar, ZXI_OK, nupd ? "%d update%s available" : "Up to date", nupd, nupd == 1 ? "" : "s");
        else
            zx_bar_set(&bar, ZXI_OK, "%s: done", job_what);
    } else if (n_inst)
        zx_bar_set(&bar, ZXI_ERR, "Installed %d update%s; the rest did not finish (Ctrl+L shows why)", n_inst, n_inst == 1 ? "" : "s");
    else
        zx_bar_set(&bar, ZXI_ERR, "%s did not finish (Ctrl+L shows why)", job_kind == 2 ? "The update" : job_what);
    layout();
    zx_dirty = ZX_ALL;
}
static void check_updates(void) { char *a[] = { ZPKG, "-Sy", "--color=never", 0 }; start(1, a, "Checking for updates"); }
static void update_all(void) { char *a[] = { ZPKG, "-Syu", "--color=never", 0 }; start(2, a, "Updating"); }
static void install_or_remove(void)
{
    if (T.sel < 0) return;
    struct pkg *p = &P[order[T.sel]];
    static char n[24];
    snprintf(n, sizeof n, "%s", p->name);
    char w[64];
    if (p->upd || !p->inst) {
        char *a[] = { ZPKG, "-S", "--color=never", n, 0 };
        snprintf(w, sizeof w, "%s %s", p->inst ? "Updating" : "Installing", n);
        start(3, a, w);
    } else {
        zx_bar_set(&bar, ZXI_ASK, "Remove %s? Its files go; changed settings files are kept.", n);
        bar.btn[0] = "Cancel"; bar.btn[1] = "Remove"; bar.nbtn = 2;
        job_kind = -4;
    }
}
static void bar_answer(int b)
{
    if (job.asked && bar.field) {       /* sudo's password */
        if (b == bar.nbtn - 1) {
            zrun_answer(&job, pass.e.b);
            zx_say_verbose("answered sudo's question");
        } else
            zrun_stop(&job);
        memset(pass.buf, 0, sizeof pass.buf);
        zx_field_set(&pass, "");
        bar.field = 0;
        bar.kind = ZXI_INFO;
        snprintf(bar.msg, sizeof bar.msg, "%s...", job_what);
        bar.nbtn = 0;
    } else if (job_kind == -4) {
        job_kind = 0;
        bar.kind = 0;
        if (b == 1 && T.sel >= 0) {
            static char n[24];
            snprintf(n, sizeof n, "%s", P[order[T.sel]].name);
            char *a[] = { ZPKG, "-R", "--color=never", n, 0 };
            char w[64];
            snprintf(w, sizeof w, "Removing %s", n);
            start(4, a, w);
        }
    } else if (need_reboot && bar.kind == ZXI_ASK) {
        need_reboot = 0;
        bar.kind = 0;
        if (b == 1) { char *a[] = { "/bin/reboot", 0 }; start(5, a, "Restarting"); }
    } else
        bar.kind = 0;
    layout();
    zx_dirty = ZX_ALL;
}

/* ================================================================ the layout and drawing */
static int hh, cy0, detx, chk_bx, chk_bw, upd_bx, upd_bw, act_bx, act_by, act_bw, hot = -1;
static struct zx_seg tabs;
static void layout(void)
{
    int ch = zt_th.control;
    hh = zx_head_h();
    cy0 = hh + (bar.kind ? zx_bar_h() : 0);
    chk_bw = zx_buttonw("Check for updates");
    upd_bw = zx_buttonw("Update all");
    upd_bx = zx_W - 3 * U - upd_bw;
    chk_bx = upd_bx - 2 * U - chk_bw;
    tabs.x = 3 * U; tabs.y = (hh - ch) / 2; tabs.h = ch; tabs.n = 3; tabs.label = tabn;
    tabn[0] = tabn0[0]; tabn[1] = tabn0[1]; tabn[2] = updtab;
    search.x = 3 * U + zx_segw(tabn, 3) + 3 * U;
    search.y = tabs.y; search.h = ch;
    search.w = chk_bx - 3 * U - search.x;
    if (search.w > 60 * U) search.w = 60 * U;
    if (search.w < 20 * U) search.w = 0;
    detx = zx_W >= 150 * U ? zx_W * 11 / 20 : zx_W >= 110 * U ? zx_W / 2 : zx_W;
    if (detx < zx_W && zx_W - detx > 60 * U) detx = zx_W - 60 * U;  /* (D108: the details at most 60 units, the list the rest) */
    T.x = 0; T.y = cy0; T.w = detx; T.h = zx_H - cy0;
    T.cell = cell; T.colour = colour; T.icon = icon;
    if (bar.field) bar.field = &pass;
}
static void draw_head(void)
{
    unsigned bg = C(ZC_WINDOW);
    int ch = zt_th.control, y = (hh - ch) / 2;
    zt_fill(zx_win, 0, 0, zx_W, hh, bg);
    zt_fill(zx_win, 0, hh - 1, zx_W, 1, C(ZC_BORDER));
    tabs.sel = view;
    tabs.hot = hot >= 10 && hot < 13 ? hot - 10 : -1;
    zx_seg_draw(&tabs, bg);
    if (search.w) { search.focus = search_focus; zx_field_draw(&search, bg); }
    int busy = job.pid && !job.done;
    zx_button(chk_bx, y, chk_bw, ch, "Check for updates", (busy ? ZXB_OFF : 0) | (hot == 1 ? ZXB_HOT : 0), bg);
    zx_button(upd_bx, y, upd_bw, ch, "Update all", (busy || !nupd ? ZXB_OFF : ZXB_DEF) | (hot == 2 ? ZXB_HOT : 0), bg);
}
static void wrap(int font, int x, int *y, int w, int ymax, unsigned fg, unsigned bg, const char *s)
{
    while (*s && *y + zx_fh(font) <= ymax) {
        int n = (int)strlen(s), k = zx_fit(font, s, n, w);
        if (k < n) { int j = k; while (j > 0 && s[j] != ' ') j--; if (j > 0) k = j; }
        zt_text(zx_win, font, x, *y, fg, (int)bg, s, k);
        *y += zx_fh(font) + 1;
        s += k;
        while (*s == ' ') s++;
    }
}
static void draw_det(void)
{
    if (detx >= zx_W) return;
    unsigned bg = C(ZC_GROUP);
    int x = detx + 4 * U, w = zx_W - detx - 8 * U, y = cy0 + 4 * U, ymax = zx_H - 3 * U;
    zt_fill(zx_win, detx, cy0, zx_W - detx, zx_H - cy0, bg);
    zt_fill(zx_win, detx, cy0, 1, zx_H - cy0, C(ZC_BORDER));
    act_bw = 0;
    int running = job.pid && !job.done;
    if ((show_log && nlog) || running) {    /* a job: its progress in plain words; zpkg's own lines on request */
        zt_text(zx_win, ZF_BOLD, x, y, C(ZC_TEXT), (int)bg, job_what, (int)strlen(job_what));
        y += zx_fh(ZF_BOLD) + 2 * U;
        if (running) {
            zx_progress(x, y, w, job_steps, job_total > job_steps ? job_total : job_steps + 1);
            y += 4 * U;
            if (!show_log) {
                wrap(ZF_UI, x, &y, w, ymax, C(ZC_DIM), bg, phase ? phase : "");
                wrap(ZF_SMALL, x, &y, w, ymax, C(ZC_DIM), bg, "Ctrl+L shows zpkg's own lines.");
                return;
            }
        }
        int lh = zx_fh(ZF_SMALL) + 1, rows = (ymax - y) / lh, from = nlog > rows ? nlog - rows : 0;
        for (int i = from; i < nlog && y + lh <= ymax; i++)     /* (wrapped: a long reason is read whole) */
            wrap(ZF_SMALL, x, &y, w, ymax, C(ZC_DIM), bg, !strncmp(logl[i], "zpkg: ", 6) ? logl[i] + 6 : logl[i]);
        return;
    }
    if (T.sel < 0 || T.sel >= norder) {
        const char *t = view == V_UPD ? (nupd ? "" : "Everything is up to date.") :
                        view == V_AVAIL && !have_list ? "No package list yet." : "Choose a package.";
        zt_text(zx_win, ZF_HEAD, x, y, C(ZC_DIM), (int)bg, t, (int)strlen(t));
        y += zx_fh(ZF_HEAD) + 2 * U;
        if (view == V_AVAIL && !have_list)
            wrap(ZF_UI, x, &y, w, ymax, C(ZC_DIM), bg, "Check for updates fetches the list of packages from the servers in /etc/zpkg.conf.");
        if (view == V_UPD && sys_upd) wrap(ZF_UI, x, &y, w, ymax, C(ZC_TEXT), bg, sys_upd_text);
        return;
    }
    struct pkg *p = &P[order[T.sel]];
    zt_text(zx_win, ZF_HEAD, x, y, C(ZC_TEXT), (int)bg, p->name, (int)strlen(p->name));
    y += zx_fh(ZF_HEAD) + U;
    char v[80];
    snprintf(v, sizeof v, "%s%s%s%s", p->ver, p->newver[0] ? " (" : "", p->newver[0] ? p->newver : "",
             p->newver[0] ? " in the list)" : "");
    zx_text(ZF_UI, x, y, w, C(ZC_DIM), (int)bg, v);
    y += zx_fh(ZF_UI) + 3 * U;
    const char *label = p->upd ? "Update" : p->inst ? "Remove" : "Install";
    int ch = zt_th.control;
    act_bw = zx_buttonw(label);
    act_bx = x;
    act_by = y;
    int busy = job.pid && !job.done;
    zx_button(act_bx, act_by, act_bw, ch, label, (busy ? ZXB_OFF : p->inst && !p->upd ? 0 : ZXB_DEF) |
              (hot == 3 ? ZXB_HOT : 0), bg);
    y += ch + 4 * U;
    if (p->desc) { wrap(ZF_UI, x, &y, w, ymax, C(ZC_TEXT), bg, p->desc); y += 2 * U; }
    for (char *l = det_text; l && *l && y + zx_fh(ZF_SMALL) <= ymax;) {   /* zpkg's "Key : value" lines */
        char *e = strchr(l, '\n');
        int n = e ? (int)(e - l) : (int)strlen(l);
        char line[160];
        snprintf(line, sizeof line, "%.*s", n, l);
        char *colon = strstr(line, " : ");
        if (colon && strncmp(line, "Name", 4) && strncmp(line, "Description", 11) && strncmp(line, "Version", 7)) {
            *colon = 0;
            char *k = line;
            while (*k == ' ') k++;
            char *kend = colon;
            while (kend > k && kend[-1] == ' ') *--kend = 0;
            zt_text(zx_win, ZF_SMALL, x, y, C(ZC_DIM), (int)bg, k, (int)strlen(k));
            zx_text(ZF_SMALL, x + 26 * U, y, w - 26 * U, C(ZC_TEXT), (int)bg, colon + 3);
            y += zx_fh(ZF_SMALL) + U;
        }
        l = e ? e + 1 : l + n;
    }
}
static void draw_table(void)
{
    if (!norder) {
        unsigned bg = C(ZC_FIELD);
        zt_fill(zx_win, T.x, T.y, T.w, T.h, bg);
        const char *t = search.e.n ? "Nothing matches the search." :
                        view == V_AVAIL ? (have_list ? "Every package is installed." : list_why) :
                        view == V_UPD ? "No updates. Check for updates asks the servers." : "No packages.";
        int y = T.y + 6 * U;
        wrap(ZF_UI, T.x + 4 * U, &y, T.w - 8 * U, T.y + T.h, C(ZC_DIM), bg, t);
        return;
    }
    zx_table_draw(&T);
}
static void draw(unsigned d)
{
    if (d & D_HEAD) draw_head();
    if (d & D_BAR) { bar.x = 0; bar.y = hh; bar.w = zx_W; bar.h = bar.kind ? zx_bar_h() : 0; zx_bar_draw(&bar); }
    if (d & D_TABLE) draw_table();
    if (d & D_DET) draw_det();
}

/* ================================================================ keys and the mouse */
enum { A_NONE, A_INST, A_AVAIL, A_UPD, A_FIND, A_CHECK, A_UPDATE, A_ACTION, A_LOG, A_RELOAD, A_HELP, A_QUIT, A_CANCEL, A_N };
static const char *const actname[A_N] = { "none", "installed", "available", "updates", "find", "check", "update-all",
                                          "action", "details", "reload", "help", "quit", "cancel" };
static const char defaults[] =
    "# zenith-software's keys (docs/man/zenith-software.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "[main]\n<F2> installed\n<F3> available\n<F4> updates\n<C-f> find\n/ find\n<C-u> check\n<C-r> reload\n"
    "<Return> action\n<C-l> details\n<F1> help\n<Help> help\n<C-q> quit\n<C-w> quit\n<Esc> cancel\n";
static struct kbind binds[40];
static struct keyset K = { actname, A_N, binds, 0, 40, "" };
static void set_view(int v)
{
    view = v;
    show_log = 0;
    filter();
    details();
    zx_dirty = ZX_ALL;
    zx_say_verbose("view %s: %d packages", tabn0[v], norder);
}
static void act(int a)
{
    int busy = job.pid && !job.done;
    switch (a) {
    case A_INST: set_view(V_INST); break;
    case A_AVAIL: set_view(V_AVAIL); break;
    case A_UPD: set_view(V_UPD); break;
    case A_FIND: search_focus = 1; zx_dirty |= D_HEAD; break;
    case A_CHECK: if (!busy) check_updates(); break;
    case A_UPDATE: if (!busy && nupd) update_all(); break;
    case A_ACTION: if (!busy) install_or_remove(); break;
    case A_LOG: show_log = !show_log; zx_dirty |= D_DET; break;
    case A_RELOAD: if (!busy) { read_lists(); filter(); free(det_text); det_text = 0; det_name[0] = 0; details(); zx_dirty = ZX_ALL; } break;
    case A_HELP:
        zx_bar_set(&bar, ZXI_INFO, "F2-F4 views, Ctrl+F search, Return install/remove, Ctrl+U check, Ctrl+L zpkg's output");
        bar.until = sys_ticks() + 1200;
        break;
    case A_QUIT: zx_quit = 1; break;
    case A_CANCEL:
        if (bar.kind == ZXI_ASK) bar_answer(0);
        else if (bar.kind) bar.kind = 0;
        else if (search.e.n) { zx_field_set(&search, ""); filter(); details(); }
        break;
    }
    layout();
    zx_dirty = ZX_ALL;
}
static void key(const struct dpyev *e, int code)
{
    (void)e;
    if (bar.field) {                    /* the password */
        if (code == 13) { bar_answer(bar.nbtn - 1); return; }
        if (code == 27) { bar_answer(0); return; }
        zx_field_key(&pass, code);
        zx_dirty |= D_BAR;
        return;
    }
    if (bar.kind == ZXI_ASK && (code == 13 || code == 27)) { bar_answer(code == 13 ? bar.nbtn - 1 : 0); return; }
    if (search_focus) {
        if (code == 27 || code == 13 || code == KM_DOWN) { search_focus = 0; zx_dirty |= D_HEAD; if (code == 27) act(A_CANCEL); return; }
        int r = zx_field_key(&search, code);
        if (r == ZLED_MORE) { filter(); details(); zx_dirty = ZX_ALL; }
        if (r != ZLED_OTHER) return;
    }
    if (zx_table_key(&T, code)) { show_log = 0; details(); zx_dirty |= D_TABLE | D_DET; return; }
    int a = zx_action(&K, code);
    if (a) { act(a); return; }
    if (code > 32 && code < 127) { search_focus = 1; zx_field_key(&search, code); filter(); details(); zx_dirty = ZX_ALL; }
}
static int hit(int x, int y)
{
    int ch = zt_th.control, b;
    if (y < hh) {
        if ((b = zx_seg_at(&tabs, x, y)) >= 0) return 10 + b;
        if (y >= tabs.y && y < tabs.y + ch) {
            if (x >= chk_bx && x < chk_bx + chk_bw) return 1;
            if (x >= upd_bx && x < upd_bx + upd_bw) return 2;
            if (search.w && x >= search.x && x < search.x + search.w) return 4;
        }
        return -1;
    }
    if (act_bw && x >= act_bx && x < act_bx + act_bw && y >= act_by && y < act_by + ch) return 3;
    return -1;
}
static int downh = -1;
static void button(const struct dpyev *e)
{
    if ((e->code & 0x7F) != 1) return;
    int x = e->x, y = e->y, h = hit(x, y), b;
    if (e->code & 0x80) {
        if (T.sb.drag) { T.sb.drag = 0; zx_dirty |= D_TABLE; }
        if (bar.down >= 0) { int k = zx_bar_at(&bar, x, y), was = bar.down; bar.down = -1; if (k == was) bar_answer(k); zx_dirty = ZX_ALL; return; }
        int was = downh;
        downh = -1;
        if (h != was) return;
        if (h >= 10) act(A_INST + h - 10);
        else if (h == 1) act(A_CHECK);
        else if (h == 2) act(A_UPDATE);
        else if (h == 3) act(A_ACTION);
        return;
    }
    if ((b = zx_bar_at(&bar, x, y)) >= 0) { bar.down = b; zx_dirty |= D_BAR; return; }
    if (bar.field && x >= pass.x && x < pass.x + pass.w && y >= pass.y && y < pass.y + pass.h) { zx_field_click(&pass, x); zx_dirty |= D_BAR; return; }
    downh = h;
    search_focus = h == 4;
    if (h == 4) zx_field_click(&search, x);
    zx_dirty |= D_HEAD;
    if (h >= 0) return;
    if (zx_scroll_press(&T.sb, x, y)) { T.top = T.sb.pos; zx_dirty |= D_TABLE; return; }
    int r = zx_table_at(&T, x, y);
    if (r >= 0) {
        T.sel = r;
        show_log = 0;
        details();
        zx_dirty |= D_TABLE | D_DET;
        if (e->arg == 2) act(A_ACTION);
    }
}
static void motion(const struct dpyev *e)
{
    if (T.sb.drag) { if (zx_scroll_motion(&T.sb, e->y)) { T.top = T.sb.pos; zx_dirty |= D_TABLE; } return; }
    int h = hit(e->x, e->y);
    if (h != hot) { hot = h; zx_dirty |= D_HEAD | D_DET; }
    int bh = zx_bar_at(&bar, e->x, e->y);
    if (bh != bar.hot) { bar.hot = bh; zx_dirty |= D_BAR; }
    int r = zx_table_at(&T, e->x, e->y);
    if (r != T.hot && norder) { int o = T.hot; T.hot = r; zx_table_row(&T, o); zx_table_row(&T, r); }
}
static void menu(int m, int item)
{
    static const u8 map[2][5] = { { A_CHECK, A_UPDATE, A_ACTION, A_RELOAD, A_QUIT }, { A_INST, A_AVAIL, A_UPD, A_LOG } };
    if (m >= 0 && m < 2 && item >= 0 && item < 5 && map[m][item]) act(map[m][item]);
}
static int lastbar, first = 2;
static void idle(void)
{
    if (first && --first == 0) {       /* the lists after the window is up (zpkg reads every manifest: a while) */
        bar.kind = 0;
        u32 t0 = sys_hrtime();
        read_lists();
        filter();
        details();
        int ni = 0;
        for (int i = 0; i < np; i++) ni += P[i].inst;
        zx_say_verbose("lists read in %u ms: %d installed, %d in the list (%s), %d updates", (sys_hrtime() - t0) / 709u, ni,
                       np - ni, have_list ? "stored" : list_why, nupd);
        zx_dirty = ZX_ALL;
    }
    if (job.pid && !job.done) {
        if (zrun_poll(&job)) zx_dirty |= D_BAR | D_DET;
        if (job.asked && !bar.field) {
            zx_bar_set(&bar, ZXI_ASK, "%s needs your password (sudo)", job_what);
            bar.field = &pass;
            pass.secret = 1;
            pass.focus = 1;
            bar.btn[0] = "Cancel"; bar.btn[1] = "OK"; bar.nbtn = 2;
            zx_say_verbose("sudo asked for a password");
            layout();
            zx_dirty = ZX_ALL;
        }
        if (job.done) job_done();
    }
    if (zx_bar_tick(&bar) || (bar.kind != 0) != lastbar) { lastbar = bar.kind != 0; layout(); zx_dirty = ZX_ALL; }
}
static void setting(const char *k, const char *v)
{
    if (!strcmp(k, "view")) view = !strcmp(v, "available") ? V_AVAIL : !strcmp(v, "updates") ? V_UPD : V_INST;
}
static struct zx_app app = { "zenith-software", "Software", 0, 0, 0, 0, layout, draw, key, button, motion, menu, 0, idle,
                             setting };

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0, v0 = -1;
    if (argc == 2 && !strcmp(argv[1], "-K")) {
        dprintf(1, "%s", defaults);
        return 0;
    }
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) zx_verbose++;
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (a < argc) {
        v0 = !strcmp(argv[a], "installed") ? V_INST : !strcmp(argv[a], "available") ? V_AVAIL :
             !strcmp(argv[a], "updates") ? V_UPD : -2;
        if (v0 == -2 || argc - a > 1) zusage(USAGE);
    }
    u32 t0 = sys_hrtime();
    zx_field_init(&search, "", "Search packages");
    zx_field_init(&pass, "", "Password");
    snprintf(updtab, sizeof updtab, "Updates");
    tabn[0] = tabn0[0]; tabn[1] = tabn0[1]; tabn[2] = updtab;
    app.w = 180 * 4;
    app.h = 120 * 4;
    app.minw = 90 * 4;
    app.minh = 50 * 4;
    if (zx_open(&app, ax, ay, ww, wh) < 0)
        return 1;
    if (v0 >= 0) view = v0;
    zx_keys(&K, defaults, sizeof defaults - 1);
    static const char m[] = "Software\tCheck for updates\tUpdate all\tInstall or remove\tRead again\tQuit\n"
                            "View\tInstalled\tAvailable\tUpdates\tzpkg's output\n";
    dpy_menu(zx_win, m, (int)sizeof m - 1);
    zx_bar_set(&bar, ZXI_INFO, "Reading the packages...");
    bar.until = 0;
    layout();
    zx_step(0, 0, 0);
    zx_say_verbose("shown in %u ms", (sys_hrtime() - t0) / 709u);
    for (;;) {
        int fds[1] = { job.out };
        if (!zx_step(fds, job.pid && !job.done && job.out >= 0 ? 1 : 0, 20)) break;
    }
    if (job.pid && !job.done) zrun_stop(&job);
    zx_setting_set("view", view == V_AVAIL ? "available" : view == V_UPD ? "updates" : "installed");
    zx_end();
    return 0;
}
