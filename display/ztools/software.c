/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-software: software and updates (DESIGN D71 4.4, docs/d71-zenith-tools.md; docs/man/zenith-software.txt). A
 * window over zpkg: the installed packages, the available ones (the stored package list) and the updates, each a
 * table with a search; the chosen package's details beside it with its action (install, remove, update); "Check for
 * updates" (zpkg -Sy) and "Update all" (zpkg -Syu) with zpkg's output as it comes. zpkg stays the one place that
 * knows packages: the window reads its output, never its files. Changes are root's as zpkg's are: root runs zpkg,
 * another user runs it through sudo, whose password question is answered in the window (zrun.c).
 * D112 (docs/d112-zenith-prefs.md 10.4 A): made of the kit's classes (segments, the search field, buttons, the
 * inline bar with its questions, a password row, the table, the details' card with a heading, a label, the action
 * button and a progress bar); only the details' text is drawn here, inside its canvas. */
#include "libz.h"
#include "../zt/zt.h"
#include "../keys.h"
#include "zrun.h"
#include <stdarg.h>

typedef unsigned char u8;
static const char USAGE[] = "usage: zenith-software [-v] [-at X Y] [-size W H] [installed|available|updates]\n"
                            "       zenith-software -K\n";
#define ZPKG "/bin/zpkg"
#define ME "zenith-software"
void zx_kit_app(const char *prog, void (*setting)(const char *key, const char *value), int *w, int *h);
void zx_setting_set(const char *key, const char *value);
void zx_size_save(const char *prog, int w, int h);
static int verbose, quit;
static void say(const char *fmt, ...)
{
    if (!verbose)
        return;
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    dprintf(1, "%s: %s\n", ME, b);
}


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


/* ================================================================ the window: the kit's classes */
static struct zt_win *win;
static struct zt_w *seg, *search_f, *chk_b, *upd_b, *bar, *passrow, *pass_f, *table, *empty_l, *det, *det_name_l,
                   *det_ver_l, *act_b, *prog, *det_text_w;
static char searchbuf[48], searched[48] = "\x01", passbuf[96], vertext[80], emptytext[200];
enum { V_INST, V_AVAIL, V_UPD };
static int view;
static const char *const tabn0[] = { "Installed", "Available", "Updates" };
static char updtab[24];
static const char *tabn[3];
static int order[512], norder;
static const struct zt_col cols[] = { { "Package", 0, 0 }, { "Version", 26, 0 }, { "State", 22, 0 } };
static int lastkind;
static void info(int kind, int ticks, const char *fmt, ...)
{
    static char msg[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    lastkind = kind;
    zt_info(bar, kind, msg, 0, 0, 0);
    if (ticks) zt_info_timeout(bar, ticks);
    say("bar %s", msg);
}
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
static int sel(void) { return table->value >= 0 && table->value < norder ? table->value : -1; }
static void filter(void)
{
    int s0 = sel();
    char keep[24];
    snprintf(keep, sizeof keep, "%s", s0 >= 0 ? P[order[s0]].name : "");
    norder = 0;
    for (int i = 0; i < np && norder < 512; i++) {
        struct pkg *p = &P[i];
        if (view == V_INST && !p->inst) continue;
        if (view == V_AVAIL && !p->avail) continue;
        if (view == V_UPD && !p->upd) continue;
        if (searchbuf[0] && !has(p->name, searchbuf) && !has(p->desc, searchbuf)) continue;
        order[norder++] = i;
    }
    for (int a = 1; a < norder; a++)    /* by name */
        for (int b = a; b > 0 && strcmp(P[order[b - 1]].name, P[order[b]].name) > 0; b--) {
            int t = order[b]; order[b] = order[b - 1]; order[b - 1] = t;
        }
    int ns = norder ? 0 : -1;
    for (int k = 0; k < norder; k++) if (!strcmp(P[order[k]].name, keep)) ns = k;
    zt_setcount(table, norder);
    zt_set(table, ns);
    snprintf(updtab, sizeof updtab, nupd ? "Updates (%d)" : "Updates", nupd);
    zt_draw(seg);
    snprintf(emptytext, sizeof emptytext, "%s", searchbuf[0] ? "Nothing matches the search." :
             view == V_AVAIL ? (have_list ? "Every package is installed." : list_why) :
             view == V_UPD ? "No updates. Check for updates asks the servers." : "No packages.");
    zt_settext(empty_l, emptytext);
    int hid = (empty_l->flags & ZWF_HIDE) != 0;
    if (hid != (norder > 0)) {
        empty_l->flags ^= ZWF_HIDE;
        table->flags ^= ZWF_HIDE;
        zt_relayout(win);
    }
}
static const char *cell(struct zt_w *w, int r, int c)
{
    (void)w;
    static char b[56];
    if (r < 0 || r >= norder) return 0;
    struct pkg *p = &P[order[r]];
    if (c == 0) return p->name;
    if (c == 1) { if (p->upd || (p->inst && p->newver[0])) snprintf(b, sizeof b, "%s > %s", p->ver, p->newver); else return p->ver; return b; }
    return p->upd ? "update" : p->inst ? "installed" : "";
}
static unsigned colour(struct zt_w *w, int r, int c)
{
    (void)w;
    if (r < 0 || r >= norder) return 0;
    struct pkg *p = &P[order[r]];
    return c == 2 && p->upd ? zt_th.col[ZC_ACCENT] : c == 2 && p->inst ? zt_th.col[ZC_OK] : 0;
}
static const char *icon(struct zt_w *w, int r) { (void)w; (void)r; return "package"; }

/* ================================================================ the details */
static char det_name[24], *det_text;    /* zpkg -Si / -Qi of the chosen package */
static void details(void)
{
    int s = sel();
    if (s < 0) { free(det_text); det_text = 0; det_name[0] = 0; return; }
    struct pkg *p = &P[order[s]];
    if (!strcmp(det_name, p->name) && det_text) return;
    snprintf(det_name, sizeof det_name, "%s", p->name);
    free(det_text);
    char *av[] = { ZPKG, p->avail ? "-Si" : "-Qi", "--color=never", p->name, 0 };
    u32 len;
    int st;
    det_text = zrun_read(av, 16384, &len, &st);
    say("details %s: %s", p->name, det_text && len ? "read" : "none");
}

/* ================================================================ a job: zpkg changing the system */
static struct zrun job;
static char job_what[64];
static int job_kind;                    /* 1 check, 2 update all, 3 install, 4 remove, 5 restart */
static int job_steps, job_total, need_reboot;
static int n_inst, uptodate;
static char sysname[40];
static const char *phase;
#define NLOG 64
static char logl[NLOG][96];
static int nlog, show_log, asking;
static int busy(void) { return job.pid && !job.done; }
static void refresh(void);
static void on_line(struct zrun *r, const char *l)
{
    (void)r;
    if (nlog == NLOG) { memmove(logl[0], logl[1], sizeof logl[0] * (NLOG - 1)); nlog--; }
    snprintf(logl[nlog++], sizeof logl[0], "%s", l);
    say("zpkg: %s", l);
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
    refresh();
}
static void start(int kind, char *const *argv, const char *what)
{
    if (busy()) { info(ZTI_ERROR, 0, "%s is still running", job_what); return; }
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
    info(ZTI_INFO, 0, "%s...", what);
    if (r < 0) info(ZTI_ERROR, 0, "%s: zpkg did not start: %s", what, zstrerror(r) ? zstrerror(r) : "?");
    say("job %s%s", what, sys_getuid() ? " (through sudo)" : "");
    show_log = 0;
    refresh();
}
static const char *const laterb[2] = { "Later", "Restart now" }, *const removeb[2] = { "Cancel", "Remove" };
static void restart_answer(struct zt_w *w)
{
    need_reboot = 0;
    if (w->value == 1) { char *a[] = { "/bin/reboot", 0 }; start(5, a, "Restarting"); }
}
static void job_done(void)
{
    int st = job.status;
    say("job %s ended: status %d", job_what, st);
    if (asking) { asking = 0; passrow->flags |= ZWF_HIDE; zt_relayout(win); win->focus = table; }
    if (st == 0) {
        if (job_kind == 5) return;
        read_lists();
        filter();
        free(det_text); det_text = 0; det_name[0] = 0;
        details();
        if (need_reboot) {
            static char q[160];
            if (n_inst) snprintf(q, sizeof q, "Installed %d update%s. Restart to finish the system update (%s)", n_inst,
                                 n_inst == 1 ? "" : "s", sysname);
            else snprintf(q, sizeof q, "Restart to finish the system update (%s)", sysname);
            zt_info(bar, ZTI_WARN, q, laterb, 2, restart_answer);
            say("bar %s", q);
        } else if (n_inst)
            info(ZTI_OK, 600, "Installed %d update%s", n_inst, n_inst == 1 ? "" : "s");
        else if (job_kind == 2 && uptodate)
            info(ZTI_OK, 600, "Up to date");
        else if (job_kind == 1)
            info(ZTI_OK, 600, nupd ? "%d update%s available" : "Up to date", nupd, nupd == 1 ? "" : "s");
        else
            info(ZTI_OK, 600, "%s: done", job_what);
    } else if (n_inst)
        info(ZTI_ERROR, 0, "Installed %d update%s; the rest did not finish (Ctrl+L shows why)", n_inst, n_inst == 1 ? "" : "s");
    else
        info(ZTI_ERROR, 0, "%s did not finish (Ctrl+L shows why)", job_kind == 2 ? "The update" : job_what);
    refresh();
}
static void check_updates(void) { char *a[] = { ZPKG, "-Sy", "--color=never", 0 }; start(1, a, "Checking for updates"); }
static void update_all(void) { char *a[] = { ZPKG, "-Syu", "--color=never", 0 }; start(2, a, "Updating"); }
static char rm_name[24];
static void remove_answer(struct zt_w *w)
{
    if (w->value != 1 || !rm_name[0]) return;
    static char n[24];
    snprintf(n, sizeof n, "%s", rm_name);
    char *a[] = { ZPKG, "-R", "--color=never", n, 0 };
    char t[64];
    snprintf(t, sizeof t, "Removing %s", n);
    start(4, a, t);
}
static void install_or_remove(void)
{
    int s = sel();
    if (s < 0) return;
    struct pkg *p = &P[order[s]];
    static char n[24];
    snprintf(n, sizeof n, "%s", p->name);
    char w[64];
    if (p->upd || !p->inst) {
        char *a[] = { ZPKG, "-S", "--color=never", n, 0 };
        snprintf(w, sizeof w, "%s %s", p->inst ? "Updating" : "Installing", n);
        start(3, a, w);
    } else {
        static char q[120];
        snprintf(rm_name, sizeof rm_name, "%s", n);
        snprintf(q, sizeof q, "Remove %s? Its files go; changed settings files are kept.", n);
        zt_info(bar, ZTI_WARN, q, removeb, 2, remove_answer);
        say("bar %s", q);
    }
}
static void pass_answer(int ok)
{
    if (ok) { zrun_answer(&job, passbuf); say("answered sudo's question"); }
    else zrun_stop(&job);
    volatile char *v = passbuf;
    for (u32 i = 0; i < sizeof passbuf; i++) v[i] = 0;
    pass_f->len = pass_f->cur = 0;
    asking = 0;
    passrow->flags |= ZWF_HIDE;
    zt_relayout(win);
    win->focus = table;
    if (ok) info(ZTI_INFO, 0, "%s...", job_what);
}
static void pass_enter(struct zt_w *w) { (void)w; pass_answer(1); }

/* ---- the details' text: drawn inside its canvas (a package's description and facts, or a job's lines) ---- */
static void wrap(int id, int font, int x, int *y, int w, int ymax, unsigned fg, unsigned bg, const char *s)
{
    while (*s && *y + zt_font[font].height <= ymax) {
        int n = (int)strlen(s), k = n;
        while (k > 0 && zt_textw(font, s, k) > w) k--;
        if (k < n) { int j = k; while (j > 0 && s[j] != ' ') j--; if (j > 0) k = j; }
        if (k <= 0) k = 1;
        zt_text(id, font, x, *y, fg, (int)bg, s, k);
        *y += zt_font[font].height + 1;
        s += k;
        while (*s == ' ') s++;
    }
}
static void paint_det(struct zt_w *w, int x0, int y0, int ww, int hh)
{
    unsigned bg = zt_th.col[ZC_GROUP], dim = zt_th.col[ZC_DIM], tx = zt_th.col[ZC_TEXT];
    int id = w->win->id, x = w->x, y = w->y, W = w->w, ymax = w->y + w->h, u = zt_th.unit;
    zt_fill(id, x0, y0, ww, hh, bg);
    if ((show_log && nlog) || busy()) {
        if (busy() && !show_log) {
            wrap(id, ZF_UI, x, &y, W, ymax, dim, bg, phase ? phase : "");
            wrap(id, ZF_SMALL, x, &y, W, ymax, dim, bg, "Ctrl+L shows zpkg's own lines.");
            return;
        }
        int lh = zt_font[ZF_SMALL].height + 1, rows = (ymax - y) / lh, from = nlog > rows ? nlog - rows : 0;
        for (int i = from; i < nlog && y + lh <= ymax; i++)
            wrap(id, ZF_SMALL, x, &y, W, ymax, dim, bg, !strncmp(logl[i], "zpkg: ", 6) ? logl[i] + 6 : logl[i]);
        return;
    }
    int s = sel();
    if (s < 0) {
        if (view == V_AVAIL && !have_list)
            wrap(id, ZF_UI, x, &y, W, ymax, dim, bg, "Check for updates fetches the list of packages from the servers in /etc/zpkg.conf.");
        if (view == V_UPD && sys_upd) wrap(id, ZF_UI, x, &y, W, ymax, tx, bg, sys_upd_text);
        return;
    }
    struct pkg *p = &P[order[s]];
    if (p->desc) { wrap(id, ZF_UI, x, &y, W, ymax, tx, bg, p->desc); y += 2 * u; }
    for (char *l = det_text; l && *l && y + zt_font[ZF_SMALL].height <= ymax;) {   /* zpkg's "Key : value" lines */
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
            zt_text(id, ZF_SMALL, x, y, dim, (int)bg, k, (int)strlen(k));
            const char *v = colon + 3;
            int vn = (int)strlen(v);
            while (vn > 0 && zt_textw(ZF_SMALL, v, vn) > W - 26 * u) vn--;
            zt_text(id, ZF_SMALL, x + 26 * u, y, tx, (int)bg, v, vn);
            y += zt_font[ZF_SMALL].height + u;
        }
        l = e ? e + 1 : l + n;
    }
}
static int last_sel = -2, last_busy = -1, last_view = -1, last_log = -1, last_steps = -1;
static void refresh(void)               /* the buttons and the details' widgets from the choice and the job */
{
    int s = sel(), b = busy();
    zt_enable(chk_b, !b);
    zt_enable(upd_b, !b && nupd);
    if (s == last_sel && b == last_busy && view == last_view && show_log == last_log && job_steps == last_steps) {
        if (b || show_log) zt_draw(det_text_w);
        return;
    }
    last_sel = s, last_busy = b, last_view = view, last_log = show_log, last_steps = job_steps;
    int jobview = (show_log && nlog) || b;
    if (jobview) {
        zt_settext(det_name_l, job_what);
        vertext[0] = 0;
        zt_settext(det_ver_l, vertext);
    } else if (s < 0) {
        zt_settext(det_name_l, view == V_UPD ? (nupd ? "" : "Everything is up to date.") :
                   view == V_AVAIL && !have_list ? "No package list yet." : "Choose a package.");
        vertext[0] = 0;
        zt_settext(det_ver_l, vertext);
    } else {
        struct pkg *p = &P[order[s]];
        zt_settext(det_name_l, p->name);
        snprintf(vertext, sizeof vertext, "%s%s%s%s", p->ver, p->newver[0] ? " (" : "", p->newver[0] ? p->newver : "",
                 p->newver[0] ? " in the list)" : "");
        zt_settext(det_ver_l, vertext);
        zt_settext(act_b, p->upd ? "Update" : p->inst ? "Remove" : "Install");
    }
    int showact = !jobview && s >= 0;
    if (((act_b->flags & ZWF_HIDE) == 0) != showact || ((prog->flags & ZWF_HIDE) == 0) != b) {
        act_b->flags = (u8)(showact ? act_b->flags & ~ZWF_HIDE : act_b->flags | ZWF_HIDE);
        prog->flags = (u8)(b ? prog->flags & ~ZWF_HIDE : prog->flags | ZWF_HIDE);
        zt_relayout(win);
    }
    zt_enable(act_b, !b);
    if (b) { prog->max = job_total > job_steps ? job_total : job_steps + 1; zt_set(prog, job_steps); }
    zt_draw(det_text_w);
}

/* ================================================================ keys, buttons, the menu */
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
    zt_set(seg, v);
    filter();
    details();
    refresh();
    say("view %s: %d packages", tabn0[v], norder);
}
static void act(int a)
{
    int b = busy();
    switch (a) {
    case A_INST: set_view(V_INST); break;
    case A_AVAIL: set_view(V_AVAIL); break;
    case A_UPD: set_view(V_UPD); break;
    case A_FIND: win->focus = search_f; zt_draw(search_f); break;
    case A_CHECK: if (!b) check_updates(); break;
    case A_UPDATE: if (!b && nupd) update_all(); break;
    case A_ACTION: if (!b) install_or_remove(); break;
    case A_LOG: show_log = !show_log; refresh(); break;
    case A_RELOAD: if (!b) { read_lists(); filter(); free(det_text); det_text = 0; det_name[0] = 0; details(); refresh(); } break;
    case A_HELP: info(ZTI_INFO, 1200, "F2-F4 views, Ctrl+F search, Return install/remove, Ctrl+U check, Ctrl+L zpkg's output"); break;
    case A_QUIT: quit = 1; break;
    case A_CANCEL:
        if (bar->text) zt_info(bar, 0, 0, 0, 0, 0);
        else if (searchbuf[0]) { searchbuf[0] = 0; search_f->len = search_f->cur = 0; zt_draw(search_f); }
        win->focus = table;
        break;
    }
}
static void seg_changed(struct zt_w *w) { if (w->value != view) set_view(w->value); }
static void b_check(struct zt_w *w) { (void)w; act(A_CHECK); }
static void b_update(struct zt_w *w) { (void)w; act(A_UPDATE); }
static void b_action(struct zt_w *w) { (void)w; act(A_ACTION); }
static void t_chosen(struct zt_w *w) { (void)w; act(A_ACTION); }
static int prefix;
static int keyhook(struct dpyev *e)
{
    if (e->type != EV_KEY || !win || e->win != (unsigned)win->id)
        return 0;
    int k = keys_code(e);
    if (!k) return 0;
    struct zt_w *f = win->focus;
    if (asking) {
        if (k == 13 || k == 27) { pass_answer(k == 13); return 1; }
        return 0;
    }
    if (f == search_f) {
        if (k == 27 || k == 13 || k == ZK_DOWN) { win->focus = table; zt_draw(search_f); if (k == 27) act(A_CANCEL); return 1; }
        return 0;
    }
    if (f == bar) return 0;             /* (a question's buttons: the kit's keys) */
    const struct kbind *b;
    if (prefix) { b = keys_find(&K, prefix, k); prefix = 0; }
    else if (keys_prefix(&K, k)) { prefix = k; return 1; }
    else b = keys_find(&K, k, 0);
    if (b && b->act) { act(b->act); return 1; }
    if (k > 32 && k < 127) {            /* typing searches: into the search field */
        win->focus = search_f;
        zt_draw(search_f);
        return 0;
    }
    return 0;
}
static void on_menu(struct zt_win *w, int m, int item)
{
    (void)w;
    static const u8 map[2][5] = { { A_CHECK, A_UPDATE, A_ACTION, A_RELOAD, A_QUIT }, { A_INST, A_AVAIL, A_UPD, A_LOG } };
    if (m >= 0 && m < 2 && item >= 0 && item < 5 && map[m][item]) act(map[m][item]);
}
static void on_close(struct zt_win *w) { (void)w; quit = 1; }
static int first = 2, last_choice = -2;
static void idle(void)
{
    if (first && --first == 0) {       /* the lists after the window is up (zpkg reads every manifest: a while) */
        zt_info(bar, 0, 0, 0, 0, 0);
        u32 t0 = sys_hrtime();
        read_lists();
        filter();
        details();
        int ni = 0;
        for (int i = 0; i < np; i++) ni += P[i].inst;
        say("lists read in %u ms: %d installed, %d in the list (%s), %d updates", (sys_hrtime() - t0) / 709u, ni,
            np - ni, have_list ? "stored" : list_why, nupd);
        refresh();
    }
    if (busy()) {
        zrun_poll(&job);
        if (job.asked && !asking) {
            char q[120];
            snprintf(q, sizeof q, "%s needs your password (sudo)", job_what);
            info(ZTI_WARN, 0, "%s", q);
            asking = 1;
            passrow->flags &= (u8)~ZWF_HIDE;
            zt_relayout(win);
            win->focus = pass_f;
            say("sudo asked for a password");
        }
        if (job.done) job_done();
    }
    if (strcmp(searchbuf, searched)) {
        snprintf(searched, sizeof searched, "%s", searchbuf);
        filter();
        details();
    }
    if (table->value != last_choice) { last_choice = table->value; show_log = 0; details(); }
    refresh();
}
static void setting(const char *k, const char *v)
{
    if (!strcmp(k, "view")) view = !strcmp(v, "available") ? V_AVAIL : !strcmp(v, "updates") ? V_UPD : V_INST;
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0, v0 = -1;
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", defaults); return 0; }
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) verbose++;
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
    if (zt_open(ME) < 0) { dprintf(2, "%s: %s\n", ME, zwhy("no desktop")); return 1; }
    int u = zt_th.unit, sw = 180 * u, sh = 120 * u;
    zx_kit_app(ME, setting, &sw, &sh);
    if (ww <= 0) ww = sw;
    if (wh <= 0) wh = sh;
    if (v0 >= 0) view = v0;
    if (keys_load(&K, defaults, sizeof defaults - 1, ME) && verbose) dprintf(1, "%s: wrote ~/.config/%s/keys\n", ME, ME);
    if (K.bad[0]) dprintf(2, "%s: %s\n", ME, K.bad);
    snprintf(updtab, sizeof updtab, "Updates");
    tabn[0] = tabn0[0]; tabn[1] = tabn0[1]; tabn[2] = updtab;

    struct zt_w *root = zt_vbox(), *head = zt_add(root, zt_hbox());
    seg = zt_add(head, zt_segment(tabn, 3, view, seg_changed));
    search_f = zt_add(head, zt_field(searchbuf, sizeof searchbuf, 0));
    search_f->sw = (short)(40 * u);
    search_f->flags |= ZWF_GROW;
    chk_b = zt_add(head, zt_button("Check for updates", b_check));
    upd_b = zt_add(head, zt_button("Update all", b_update));
    upd_b->flags |= ZWF_DEFAULT;
    bar = zt_add(root, zt_infobar());
    passrow = zt_add(root, zt_hbox());
    passrow->flags |= ZWF_HIDE;
    zt_add(passrow, zt_label("Password (sudo)"));
    pass_f = zt_add(passrow, zt_field(passbuf, sizeof passbuf, pass_enter));
    pass_f->flags |= ZWF_GROW;
    zt_secret(pass_f, 1);
    struct zt_w *body = zt_add(root, zt_hbox());
    body->flags |= ZWF_GROW | ZWF_FILL;
    struct zt_w *left = zt_add(body, zt_vbox());
    left->flags |= ZWF_GROW | ZWF_FILL;
    table = zt_add(left, zt_table(cols, 3, 0, cell, t_chosen));
    table->flags |= ZWF_GROW | ZWF_FILL;
    table->colour = colour;
    table->icon = icon;
    empty_l = zt_add(left, zt_label(""));
    empty_l->flags |= ZWF_DIM | ZWF_GROW | ZWF_HIDE;
    det = zt_add(body, zt_group());
    det->flags |= ZWF_FILL;
    det->sw = (short)(ww >= 150 * u ? 60 * u : ww >= 110 * u ? ww / 2 : 0);
    if (!det->sw) det->flags |= ZWF_HIDE;
    det_name_l = zt_add(det, zt_head(""));
    det_ver_l = zt_add(det, zt_label(""));
    det_ver_l->flags |= ZWF_DIM;
    act_b = zt_add(det, zt_button("Install", b_action));
    act_b->flags |= ZWF_HIDE;
    prog = zt_add(det, zt_progress(0, 1));
    prog->flags |= ZWF_HIDE | ZWF_FILL;
    det_text_w = zt_add(det, zt_canvas(0, 0, paint_det, 0));

    win = zt_window_at("Software", root, ax, ay, ww, wh);
    if (!win) { dprintf(2, "%s: %s\n", ME, zwhy("no window")); zt_end(); return 1; }
    win->menu = on_menu;
    win->close = on_close;
    win->focus = table;
    zt_event_hook = keyhook;
    zt_menu(win, "Software\tCheck for updates\tUpdate all\tInstall or remove\tRead again\tQuit\n"
                 "View\tInstalled\tAvailable\tUpdates\tzpkg's output\n");
    info(ZTI_INFO, 0, "Reading the packages...");
    zt_step(0);
    say("shown in %u ms", (sys_hrtime() - t0) / 709u);
    while (!quit && zt_step(first || busy() ? 20 : -1) > 0)    /* (asleep until an event while no job runs) */
        idle();
    if (busy()) zrun_stop(&job);
    zx_setting_set("view", view == V_AVAIL ? "available" : view == V_UPD ? "updates" : "installed");
    zx_size_save(ME, win->w, win->h);
    zt_end();
    return 0;
}
