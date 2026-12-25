// SPDX-License-Identifier: GPL-2.0-only
/* zenith's launcher (DESIGN D70 section 10): a key (the keys file's "launcher", Amiga+R by default) or the Zenith
 * menu's Run... opens a small window: type a few letters, the programs whose name holds them are listed (from
 * /usr/share/zenith/apps/NAME.app: one-system settings lines "name", "exec", "icon"), Up and Down choose, Return
 * runs the chosen one (or, when nothing matches, what was typed as a command line), Esc closes. */
#include "zenith.h"

struct app apps[NAPP];
int napps;

#define APPDIR "/usr/share/zenith/apps"
static void app_file(const char *path)
{
    char *f = zslurp(path, 4096, 0);
    if (!f) {
        dprintf(2, "zenith: %s: %s\n", path, zwhy("cannot be read"));
        return;
    }
    struct app a;
    memset(&a, 0, sizeof a);
    for (char *l = f, *e; *l; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        while (*l == ' ' || *l == '\t') l++;
        if (!*l || *l == '#')
            continue;
        char *v = l;
        while (*v && *v != ' ' && *v != '\t') v++;
        if (*v) *v++ = 0;
        while (*v == ' ' || *v == '\t') v++;
        if (!strcmp(l, "name")) snprintf(a.name, sizeof a.name, "%s", v);
        else if (!strcmp(l, "exec")) snprintf(a.exec, sizeof a.exec, "%s", v);
        else if (!strcmp(l, "icon")) snprintf(a.icon, sizeof a.icon, "%s", v);
    }
    free(f);
    if (!a.name[0] || !a.exec[0]) {
        dprintf(2, "zenith: %s: no name or exec line: not listed\n", path);
        return;
    }
    int i = napps;                      /* by name */
    while (i > 0 && strcmp(apps[i - 1].name, a.name) > 0) {
        apps[i] = apps[i - 1];
        i--;
    }
    apps[i] = a;
    napps++;
}
void apps_load(void)
{
    napps = 0;
    int fd = sys_open(APPDIR, O_RDONLY);
    if (fd < 0)
        return;
    struct udirent d;
    for (int g = 0; g < 1024 && sys_readdir(fd, &d) > 0; g++) {
        d.name[sizeof d.name - 1] = 0;
        int n = (int)strlen(d.name);
        if (n < 5 || strcmp(d.name + n - 4, ".app") || d.name[0] == '.')
            continue;
        if (napps == NAPP) {
            dprintf(2, "zenith: more than %d programs in %s: the rest not listed\n", NAPP, APPDIR);
            break;
        }
        char p[ZPATH_MAX];
        snprintf(p, sizeof p, "%s/%s", APPDIR, d.name);
        app_file(p);
    }
    sys_close(fd);
}

/* ---- the window ---- */
static struct zt_win *lw;
static struct zt_w *root, *field, *list;     /* (made once: a kit window's widgets outlive it) */
static char typed[80], seen[80];
static int match[NAPP], nmatch;
static int has(const char *s, const char *t)    /* t in s, letters in either case */
{
    for (; *s; s++) {
        int k = 0;
        while (t[k] && s[k] && tolower((u8)s[k]) == tolower((u8)t[k]))
            k++;
        if (!t[k])
            return 1;
    }
    return !*t;
}
static void refilter(void)
{
    nmatch = 0;
    for (int i = 0; i < napps; i++)
        if (has(apps[i].name, typed) || has(apps[i].exec, typed))
            match[nmatch++] = i;
    strcpy(seen, typed);
    if (list) {
        zt_setcount(list, nmatch);
        zt_set(list, 0);
    }
}
static const char *item(struct zt_w *w, int i) { (void)w; return i >= 0 && i < nmatch ? apps[match[i]].name : 0; }
static const char *icon(struct zt_w *w, int i) { (void)w; return i >= 0 && i < nmatch ? apps[match[i]].icon : 0; }
static void close_it(struct zt_win *w)
{
    (void)w;
    int was = lw ? lw->id : 0;
    if (lw)
        zt_close(lw);
    lw = 0;
    if (was && was == focus_id)
        focus_other(was);
}
static void go(struct zt_w *w)          /* Return in the field or the list */
{
    (void)w;
    if (strcmp(typed, seen))            /* (Return in the same batch of keys as the text: the poll has not run yet) */
        refilter();
    int i = list ? list->value : 0;
    if (nmatch && i >= 0 && i < nmatch)
        run(apps[match[i]].exec);
    else if (typed[0])
        run(typed);                     /* nothing listed: what was typed is a command line */
    close_it(0);
}
static void key(struct zt_win *w, int k)
{
    (void)w;
    if (k == 27) {
        close_it(0);
        return;
    }
    if (k == 13) {                      /* Return in the list */
        go(0);
        return;
    }
    if ((k == ZK_UP || k == ZK_DOWN) && list && nmatch) {
        int v = list->value + (k == ZK_UP ? -1 : 1);
        zt_set(list, v < 0 ? 0 : v >= nmatch ? nmatch - 1 : v);
    }
}
int launch_win(int id) { return lw && id == lw->id; }
void launch_open(void)
{
    if (lw) {
        focus_win(lw->id);
        return;
    }
    apps_load();                        /* (a package installed meanwhile shows) */
    typed[0] = 0;
    if (!root) {
        root = zt_vbox();
        field = zt_add(root, zt_field(typed, sizeof typed, go));
        list = zt_add(root, zt_list(0, item, 0));   /* (a list's callback is its every change: Return runs) */
        struct zt_w *hint = zt_add(root, zt_label("Return runs it, Esc closes"));
        if (!root || !field || !list || !hint) {
            dprintf(2, "zenith: the launcher: %s\n", zstrerror(-ENOMEM));
            root = 0;                   /* (tried again at the next open) */
            return;
        }
        field->flags |= ZWF_FILL;
        list->flags |= ZWF_FILL | ZWF_GROW;
        list->icon = icon;              /* (D70 stage 8: each program's icon) */
        hint->flags |= ZWF_DIM | ZWF_SMALL;
    }
    field->len = field->cur = 0;
    field->top = 0;
    list->sh = (short)(6 * zt_th.row + 2);
    refilter();
    lw = zt_window("Run", root, zt_px(80), 0);
    if (!lw) {
        dprintf(2, "zenith: the launcher's window: %s\n", zwhy("cannot be opened"));
        return;
    }
    lw->close = close_it;
    lw->key = key;
    lw->focus = field;
    place_own(lw->id, lw->w, lw->h);
    if (verbose)
        dprintf(1, "zenith: launcher open, %d programs\n", napps);
}
void launch_poll(void)
{
    if (lw && strcmp(typed, seen))
        refilter();
}
