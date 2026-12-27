/* SPDX-License-Identifier: GPL-2.0-only */
/* The files a program had open last (display/recent.h). Cold code: -Os. */
#include "libz.h"
#include "../recent.h"

#define SHOWN 10
static const char *prog = "";
static char *list[RECENT_N], was[ZPATH_MAX];
static int n;

static int file_name(char *p, const char *end) { const char *h = getenv("HOME"); return h && snprintf(p, ZPATH_MAX, "%s/.config%s%s%s", h, end ? "/" : "", end ? prog : "", end ? end : "") < ZPATH_MAX; }
void recent_load(const char *name)
{
    char p[ZPATH_MAX], *f, *l, *e;
    prog = name;
    while (n) free(list[--n]);
    if (!file_name(p, "/recent")) return;
    f = zslurp(p, 8192, 0);
    for (l = f; l && *l && n < RECENT_N; l = e) {
        int ok = l[0] == '/';
        for (e = l; *e && *e != '\n'; e++) if ((unsigned char)*e < ' ') ok = 0;        /* (a menu's own signs) */
        if (*e) *e++ = 0;
        if (ok && strlen(l) < ZPATH_MAX && (list[n] = strdup(l))) n++;
    }
    free(f);
}
const char *recent_at(int i) { return i >= 0 && i < n ? list[i] : 0; }
static void save(void)
{
    char p[ZPATH_MAX], t[ZPATH_MAX + 4];
    int i, bad = 0;
    if (!file_name(p, 0)) return;
    sys_mkdir(p);
    if (!file_name(p, "")) return;
    sys_mkdir(p);
    if (!file_name(p, "/recent")) return;
    snprintf(t, sizeof t, "%s.new", p);
    int fd = sys_open(t, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) return;                 /* (a list for comfort: its loss is not worth a word) */
    for (i = 0; i < n && !bad; i++) bad = dprintf(fd, "%s\n", list[i]) != (int)strlen(list[i]) + 1;
    if (sys_close(fd) < 0 || bad || sys_rename(t, p) < 0) sys_unlink(t);
}
int recent_add(const char *path)
{
    char real[ZPATH_MAX], *k;
    struct ustat st;
    int i;
    if (!path[0] || zrealpath(path, real, sizeof real) < 0 || sys_stat(real, &st) < 0) return 0;
    for (k = real; *k; k++) if ((unsigned char)*k < ' ') return 0;
    if (n && !strcmp(list[0], real)) return 0;
    recent_load(prog);                  /* (another one of the program may have added its own) */
    for (i = 0; i < n && strcmp(list[i], real); i++) ;
    if (i < n) k = list[i];
    else {
        if (!(k = strdup(real))) return 0;
        if (n == RECENT_N) free(list[i = n - 1]); else n++;
    }
    for (; i > 0; i--) list[i] = list[i - 1];
    list[0] = k;
    save();
    return 1;
}
int recent_items(char *o, int cap)
{
    int k = 0, l;
    for (int i = 0; i < n && i < SHOWN && (l = (int)strlen(list[i])) + 2 <= cap - k; i++, k += l) { o[k++] = 6; memcpy(o + k, list[i], (size_t)l + 1); }
    if (!k && cap > 9) k = snprintf(o, (size_t)cap, "\x06\x01(none)");
    return k;
}
void recent_menu(int win, const char *menus)
{
    static const char w[] = "\tOpen...";
    const char *at = strstr(menus, w);
    int l = (int)strlen(menus), room = DPY_MENUBIG - 8 - l;
    if (room > SHOWN * ZPATH_MAX) room = SHOWN * ZPATH_MAX;
    char *m = at && room > 16 ? malloc((size_t)(l + room + 16)) : 0;
    if (!m) { dpy_menu(win, menus, l); return; }
    int k = (int)(at - menus) + (int)sizeof w - 1, q = k;
    memcpy(m, menus, (size_t)k);
    memcpy(m + q, "\tRecent", 7);
    q += 7;
    q += recent_items(m + q, room);
    memcpy(m + q, menus + k, (size_t)(l - k));
    dpy_menu(win, m, q + l - k);
    free(m);
}
int recent_see(const char *path, int win, const char *menus)
{
    if (!strcmp(path, was)) return 0;
    snprintf(was, sizeof was, "%s", path);
    if (!recent_add(path)) return 0;
    recent_menu(win, menus);
    return 1;
}
const char *recent_pick(const struct dpyev *e, int win)
{
    if (e->type != EV_MENU || e->win != (unsigned)win || e->code || (e->arg & 0xFF) != 2) return 0;
    const char *p = recent_at((int)(e->arg >> 8) - 1);
    return p ? p : "";
}
