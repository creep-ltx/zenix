/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-calendar's Calendars window and forms (DESIGN D80, docs/d80-calendar.md 4.3, 5): the calendars listed with
 * their kind; the one for new events chosen; import into and export from the one chosen (calsync import / export); a
 * CalDAV account added (name, server, user name, password with "Remember the password": the password goes to the
 * helper's question, never into a file) or a subscription; an account or subscription removed from
 * ~/.config/calendar/accounts (its folders stay). The accounts file is written with its other lines kept. */
#include "zcal.h"

char zk_accpath[ZPATH_MAX];
static struct zt_win *cw, *fw;
static struct zt_w *clist, *cbar, *fbar, *f_name, *f_url, *f_user, *f_pw, *f_rem;
static char (*rows)[120];              /* (while the window is open) */
static char b_name[40], b_url[200], b_user[120], b_pw[256];
static int fsub;
static void wipe(char *p, u32 n) { volatile char *v = p; while (n--) *v++ = 0; }

/* ---- the accounts file ---- */
static char *acc_read(void) { return zslurp(zk_accpath, 1u << 16, 0); }
static int acc_write(const char *t)
{
    char dir[ZPATH_MAX], tmp[ZPATH_MAX];
    snprintf(dir, sizeof dir, "%s", zk_accpath);
    char *sl = strrchr(dir, '/');
    if (sl) {
        *sl = 0;
        char *c = strrchr(dir, '/');    /* ~/.config, then ~/.config/calendar (mode 700) */
        if (c && c != dir) { *c = 0; sys_mkdir(dir); *c = '/'; }
        sys_mkdir(dir);
        sys_chmod(dir, 0700);
    }
    snprintf(tmp, sizeof tmp, "%s.new", zk_accpath);
    sys_unlink(tmp);
    int fd = sys_open(tmp, O_WRONLY | O_CREAT | O_EXCL), n = (int)strlen(t), w = -1;
    if (fd >= 0) { sys_chmod(tmp, 0600); w = sys_write(fd, t, (u32)n); sys_close(fd); }
    if (w != n || sys_rename(tmp, zk_accpath) < 0) { sys_unlink(tmp); return -1; }
    return 0;
}
static int acc_has(const char *name)
{
    char *t = acc_read(), e[120];
    struct cal_cfg c;
    int has = 0;
    if (t && cal_cfg_parse(&c, t, e, sizeof e) == 0)
        for (int i = 0; i < c.n; i++) has |= !strcmp(c.a[i].name, name);
    if (t) cal_cfg_free(&c);
    return has;
}
static const char *kind_of(int i, char *acct, int cap)    /* "local", "account NAME", "subscription" */
{
    acct[0] = 0;
    if (zk_cal[i].other) return "files in the store";
    if (zk_cal[i].sub) { snprintf(acct, (u32)cap, "%s", zk_cal[i].folder); return "subscription"; }
    if (!zk_cal[i].synced) return "on this computer";
    char p[ZPATH_MAX];
    zk_path(p, sizeof p, i, ".caldav");
    char *s = zslurp(p, 1u << 20, 0), *a = s ? strstr(s, "\naccount ") : 0;
    if (a) {
        a += 9;
        int k = 0;
        while (a[k] && a[k] != '\n' && k < cap - 1) { acct[k] = a[k]; k++; }
        acct[k] = 0;
    }
    free(s);
    return zk_cal[i].readonly ? "account (read-only)" : "account";
}

/* ---- the Calendars window ---- */
static const char *crow(struct zt_w *w, int i) { (void)w; return rows && i >= 0 && i < zk_ncal ? rows[i] : 0; }
static const char *cicon(struct zt_w *w, int i) { (void)w; return i >= 0 && i < zk_ncal && zk_cal[i].synced ? "network" : "calendar"; }
static void refresh(void)
{
    if (!rows) rows = malloc(ZK_NCAL * sizeof *rows);
    for (int i = 0; rows && i < zk_ncal; i++) {
        char a[32];
        const char *k = kind_of(i, a, sizeof a);
        snprintf(rows[i], sizeof rows[i], "%s%s  -  %s%s%s", zk_cal[i].name, i == zk_defcal ? " (new events)" : "", k,
                 a[0] && strcmp(k, "subscription") ? " " : "", a[0] && strcmp(k, "subscription") ? a : "");
    }
    if (clist) { zt_setcount(clist, zk_ncal); zt_draw(clist); }
}
static int chosen(void) { return clist && clist->value >= 0 && clist->value < zk_ncal ? clist->value : -1; }
static void c_closed(struct zt_win *z) { (void)z; cw = 0; clist = 0; free(rows); rows = 0; }
static void c_close(struct zt_w *w) { (void)w; if (cw) zt_close(cw); cw = 0; clist = 0; free(rows); rows = 0; }
static void c_default(struct zt_w *w)
{
    (void)w;
    int i = chosen();
    if (i < 0 || !zk_writable(i)) { zt_info(cbar, ZTI_ERROR, "Choose a calendar that can be written", 0, 0, 0); return; }
    zk_defcal = i;
    refresh();
    zk_vsay("new events go to %s", zk_cal[i].folder);
}
static int run_calsync(char *const *av)  /* calsync import/export, waited for (local files only) */
{
    int io[3] = { 0, 2, 2 };
    int pid = sys_spawn("/bin/calsync", av, io);
    if (pid < 0) return pid;
    return sys_wait(pid);
}
static char exfolder[80];
static void imported(const char *path)
{
    if (!path) return;
    int i = -1;
    for (int k = 0; k < zk_ncal; k++) if (!strcmp(zk_cal[k].folder, exfolder)) i = k;
    if (i < 0) return;
    char *av[5] = { "calsync", "import", (char *)path, exfolder, 0 };
    int st = run_calsync(av);
    zk_vsay("import %s into %s: %d", path, exfolder, st);
    if (st != 0) { zk_say(ZTI_ERROR, "%s could not be imported (see the terminal's message)", path); return; }
    int synced = zk_cal[i].synced;
    zk_reload();
    refresh();
    zk_say(ZTI_OK, "Imported into %s", exfolder);
    if (synced) zk_sync(exfolder, 0, 0, 0);
}
static void exported(const char *path)
{
    if (!path) return;
    char *av[5] = { "calsync", "export", exfolder, (char *)path, 0 };
    int st = run_calsync(av);
    zk_vsay("export %s to %s: %d", exfolder, path, st);
    if (st != 0) zk_say(ZTI_ERROR, "%s could not be written", path);
    else zk_say(ZTI_OK, "Written: %s", path);
}
static void c_import(struct zt_w *w)
{
    (void)w;
    int i = chosen();
    if (i < 0) i = zk_defcal;
    if (i < 0 || !zk_writable(i)) { zt_info(cbar, ZTI_ERROR, "Choose a calendar that can be written to import into", 0, 0, 0); return; }
    snprintf(exfolder, sizeof exfolder, "%s", zk_cal[i].folder);
    const char *h = getenv("HOME");
    zt_choose("Import a calendar file (.ics)", h ? h : "/", 0, 0, imported);
}
static void c_export(struct zt_w *w)
{
    (void)w;
    int i = chosen();
    if (i < 0) i = zk_defcal;
    if (i < 0 || zk_cal[i].other) { zt_info(cbar, ZTI_ERROR, "Choose a calendar to export", 0, 0, 0); return; }
    snprintf(exfolder, sizeof exfolder, "%s", zk_cal[i].folder);
    char name[100];
    snprintf(name, sizeof name, "%s.ics", zk_cal[i].folder);
    const char *h = getenv("HOME");
    zt_choose("Export the calendar", h ? h : "/", name, 1, exported);
}
static void form_open(int sub);
static void c_add(struct zt_w *w) { (void)w; form_open(0); }
static void c_addsub(struct zt_w *w) { (void)w; form_open(1); }
static char rmname[32];
static int rmsub;
static void c_remove_answer(struct zt_w *w)
{
    zt_info(cbar, ZTI_INFO, 0, 0, 0, 0);
    if (w->value != 0) return;
    char *t = acc_read(), *n = cal_cfg_set(t, rmname, rmsub, 0, 0);
    free(t);
    if (!n || acc_write(n) < 0) { free(n); zt_info(cbar, ZTI_ERROR, "The accounts file could not be written", 0, 0, 0); return; }
    free(n);
    zk_vsay("removed %s %s", rmsub ? "subscription" : "account", rmname);
    zt_info(cbar, ZTI_OK, "Removed. Its calendars' folders stay in ~/.local/share/calendar (delete them to drop the events).", 0, 0, 0);
}
static void c_remove(struct zt_w *w)
{
    (void)w;
    int i = chosen();
    char a[32];
    const char *k = i >= 0 ? kind_of(i, a, sizeof a) : "";
    if (i < 0 || !a[0] || !acc_has(a)) { zt_info(cbar, ZTI_ERROR, "Choose a calendar of an account or a subscription", 0, 0, 0); return; }
    snprintf(rmname, sizeof rmname, "%s", a);
    rmsub = !strcmp(k, "subscription");
    static char q[160];
    snprintf(q, sizeof q, "Remove the %s %s? Its events stay here until you delete its folders.", rmsub ? "subscription" : "account", a);
    static const char *const yn[2] = { "Remove", "Cancel" };
    zt_info(cbar, ZTI_WARN, q, yn, 2, c_remove_answer);
}
static void ckey(struct zt_win *z, int code)   /* a key no widget took: a add account, s subscription, i e r, q */
{
    (void)z;
    if (code == 'a') c_add(0);
    else if (code == 's') c_addsub(0);
    else if (code == 'i') c_import(0);
    else if (code == 'e') c_export(0);
    else if (code == 'r') c_remove(0);
    else if (code == 'n') c_default(0);
    else if (code == 'q' || code == 27) c_close(0);
}
void zk_accounts(void)
{
    if (cw) return;
    struct zt_w *root = zt_vbox();
    zt_add(root, zt_head("Calendars"));
    struct zt_w *l = zt_add(root, zt_label("Choose a calendar for new events (n), import into it (i) or export it (e); add an account (a) or a subscription (s)."));
    l->flags |= ZWF_DIM;
    cbar = zt_add(root, zt_infobar());
    cbar->flags |= ZWF_FILL;
    refresh();
    clist = zt_add(root, zt_list(zk_ncal, crow, 0));
    clist->icon = cicon;
    clist->flags |= ZWF_FILL | ZWF_GROW;
    clist->value = zk_defcal;
    struct zt_w *b1 = zt_add(root, zt_hbox());
    b1->flags |= ZWF_FILL;
    zt_add(b1, zt_button("For new events", c_default));
    zt_add(b1, zt_button("Import...", c_import));
    zt_add(b1, zt_button("Export...", c_export));
    struct zt_w *b2 = zt_add(root, zt_hbox());
    b2->flags |= ZWF_FILL;
    zt_add(b2, zt_button("Add account", c_add));
    zt_add(b2, zt_button("Add subscription", c_addsub));
    zt_add(b2, zt_button("Remove", c_remove));
    zt_add(b2, zt_space());
    zt_add(b2, zt_button("Close", c_close))->flags |= ZWF_DEFAULT;
    cw = zt_window("Calendars", root, zt_px(150), 0);
    if (!cw) return;
    cw->close = c_closed;
    cw->key = ckey;
    cw->focus = clist;
    zk_vsay("calendars window shown: %d calendars", zk_ncal);
}
void zk_import(void) { zk_accounts(); c_import(0); }
void zk_export(void) { zk_accounts(); c_export(0); }

/* ---- adding an account or a subscription ---- */
static void f_closed(struct zt_win *z) { (void)z; fw = 0; wipe(b_pw, sizeof b_pw); }
static void f_cancel(struct zt_w *w) { (void)w; if (fw) zt_close(fw); fw = 0; wipe(b_pw, sizeof b_pw); zk_vsay("form cancelled"); }
static int url_ok(char *u, int cap)     /* a scheme added when missing; http(s) or webcal with a host */
{
    char t[200];
    if (!strstr(u, "://")) { snprintf(t, sizeof t, "https://%s", u); snprintf(u, (u32)cap, "%s", t); }
    const char *h = !strncmp(u, "https://", 8) ? u + 8 : !strncmp(u, "http://", 7) ? u + 7 : !strncmp(u, "webcal://", 9) ? u + 9 :
                    !strncmp(u, "webcals://", 10) ? u + 10 : 0;
    if (!h || !*h || *h == '/' || *h == ':') return 0;
    for (const char *p = u; *p; p++) if ((unsigned char)*p <= ' ' || *p == '"' || *p == '\\') return 0;
    return 1;
}
static void name_from(char *o, int cap, const char *s)      /* an account's name from a text */
{
    int n = 0;
    for (; *s && n < cap - 1 && n < CAL_NAMEMAX; s++) {
        char c = *s;
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-') o[n++] = c;
        else if ((c == ' ' || c == '.') && n && o[n - 1] != '-') o[n++] = '-';
    }
    while (n && o[n - 1] == '-') n--;
    o[n] = 0;
    if (!n) snprintf(o, (u32)cap, "calendar");
}
static void f_save(struct zt_w *w)
{
    (void)w;
    char name[32], line1[240], line2[160];
    if (!b_url[0]) { zt_info(fbar, ZTI_ERROR, fsub ? "The address is missing" : "The server is missing", 0, 0, 0); return; }
    if (!url_ok(b_url, sizeof b_url)) { zt_info(fbar, ZTI_ERROR, "Not an address (https://...)", 0, 0, 0); return; }
    if (fsub) name_from(name, sizeof name, b_name[0] ? b_name : "subscription");
    else {
        if (!b_user[0]) { zt_info(fbar, ZTI_ERROR, "The user name is missing", 0, 0, 0); return; }
        for (const char *p = b_user; *p; p++) if ((unsigned char)*p <= ' ') { zt_info(fbar, ZTI_ERROR, "The user name may not hold spaces", 0, 0, 0); return; }
        name_from(name, sizeof name, b_name[0] ? b_name : "account");
    }
    char base[32];
    snprintf(base, sizeof base, "%s", name);
    for (int k = 2; acc_has(name) && k < 100; k++) snprintf(name, sizeof name, "%.20s-%d", base, k);
    for (const char *p = b_name; *p; p++) if ((unsigned char)*p < 32) { zt_info(fbar, ZTI_ERROR, "The name may not hold control characters", 0, 0, 0); return; }
    snprintf(line1, sizeof line1, "url %s", b_url);
    if (fsub) snprintf(line2, sizeof line2, "name %s", b_name[0] ? b_name : name);
    else snprintf(line2, sizeof line2, "user %s", b_user);
    const char *ls[2] = { line1, line2 };
    char *t = acc_read();
    char *n = cal_cfg_set(t ? t : "# the calendar's accounts and subscriptions (docs/man/calsync.txt)\n", name, fsub, ls, 2);
    free(t);
    if (!n || acc_write(n) < 0) { free(n); zt_info(fbar, ZTI_ERROR, "The accounts file could not be written", 0, 0, 0); return; }
    free(n);
    zk_vsay("%s added: %s, %s%s%s", fsub ? "subscription" : "account", name, b_url, fsub ? "" : ", user ", fsub ? "" : b_user);
    int rem = f_rem ? f_rem->value : 0;
    char pw[256];
    snprintf(pw, sizeof pw, "%s", b_pw);
    wipe(b_pw, sizeof b_pw);
    if (fw) zt_close(fw);
    fw = 0;
    zk_sync(0, name, fsub || !pw[0] ? 0 : pw, rem);
    wipe(pw, sizeof pw);
    zk_say(ZTI_INFO, "Finding the calendars of %s (Esc cancels)", name);
    if (cw) c_close(0);
}
static struct zt_w *frow(struct zt_w *box, const char *label, char *buf, int cap)
{
    struct zt_w *h = zt_add(box, zt_hbox());
    h->flags |= ZWF_FILL;
    struct zt_w *l = zt_add(h, zt_label(label));
    l->sw = (short)zt_px(26);
    struct zt_w *f = zt_add(h, zt_field(buf, cap, f_save));
    f->flags |= ZWF_GROW;
    f->sw = (short)zt_px(70);
    return f;
}
static void form_open(int sub)
{
    if (fw) return;
    fsub = sub;
    b_name[0] = b_url[0] = b_user[0] = 0;
    wipe(b_pw, sizeof b_pw);
    struct zt_w *root = zt_vbox();
    zt_add(root, zt_head(sub ? "Add a subscription" : "Add a calendar account"));
    struct zt_w *l = zt_add(root, zt_label(sub ? "A calendar published at an address (webcal:// or https://): read-only, fetched at each sync."
                                               : "iCloud: caldav.icloud.com, your Apple ID and an app-specific password. Nextcloud and others: the server's address."));
    l->flags |= ZWF_DIM;
    fbar = zt_add(root, zt_infobar());
    fbar->flags |= ZWF_FILL;
    struct zt_w *g = zt_add(root, zt_group());
    g->flags |= ZWF_FILL;
    f_name = frow(g, "Name", b_name, sizeof b_name);
    f_url = frow(g, sub ? "Address" : "Server", b_url, sizeof b_url);
    f_user = f_pw = f_rem = 0;
    if (!sub) {
        f_user = frow(g, "User name", b_user, sizeof b_user);
        f_pw = frow(g, "Password", b_pw, sizeof b_pw);
        zt_secret(f_pw, 1);
        f_rem = zt_add(g, zt_check("Remember the password (in your keyring)", 1, 0));
    }
    struct zt_w *bb = zt_add(root, zt_hbox());
    bb->flags |= ZWF_FILL;
    zt_add(bb, zt_space());
    zt_add(bb, zt_button("Cancel", f_cancel));
    zt_add(bb, zt_button("Add", f_save))->flags |= ZWF_DEFAULT;
    fw = zt_window(sub ? "Add a subscription" : "Add an account", root, zt_px(150), 0);
    if (!fw) return;
    fw->close = f_closed;
    fw->focus = f_name;
    zk_vsay("%s form shown", sub ? "subscription" : "account");
}
