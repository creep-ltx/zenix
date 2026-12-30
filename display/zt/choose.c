/* SPDX-License-Identifier: GPL-2.0-only */
/* libzt's file chooser (DESIGN D70 8.2's "dialog ... file chooser", docs/d70-zenith.md 30.1): a kit window with the
 * folder's path, its entries (folders first, then files, by name), a name field and Cancel / Open (Save). A double
 * click (or Return) on a folder goes into it, on a file chooses it; a name typed and Return chooses it (a folder's
 * name goes into it, a path is taken as it is). save 2: a folder is chosen: only folders are listed, and the button
 * takes the one marked, else the one shown. One chooser at a time. */
#include "libz.h"
#include "zt.h"

static struct zt_win *cw;
static struct zt_w *cpath, *clist, *cname, *cok;
static void (*cdone)(const char *path);
static char cdir[ZPATH_MAX], cfield[ZPATH_MAX], ctitle[48];
static char **cnames;                   /* the entries: a folder's ends with '/' */
static int cn, clast = -1, cwhole;     /* cwhole: a folder is wanted (save 2) */
static u32 clast_t;

static int cmp(const void *a, const void *b)
{
    const char *x = *(char *const *)a, *y = *(char *const *)b;
    int dx = x[strlen(x) - 1] == '/', dy = y[strlen(y) - 1] == '/';
    if (dx != dy)
        return dy - dx;
    for (;; x++, y++) {                 /* (case aside, as Files sorts) */
        int p = *x >= 'A' && *x <= 'Z' ? *x + 32 : *x, q = *y >= 'A' && *y <= 'Z' ? *y + 32 : *y;
        if (p != q || !p)
            return p - q;
    }
}
static void names_free(void)
{
    for (int i = 0; i < cn; i++)
        free(cnames[i]);
    free(cnames);
    cnames = 0;
    cn = 0;
}
static const char *item(struct zt_w *w, int i) { (void)w; return i >= 0 && i < cn ? cnames[i] : 0; }
static const char *icon(struct zt_w *w, int i)
{
    (void)w;
    return i >= 0 && i < cn && cnames[i][strlen(cnames[i]) - 1] == '/' ? "folder" : "text";
}
static void folder(const char *d)
{
    char real[ZPATH_MAX];
    if (zrealpath(d, real, sizeof real) < 0)
        snprintf(real, sizeof real, "%s", d);
    char **nm;
    struct ustat *st;
    int err = 0, n = dir_list_stat(real, &nm, &st, &err);
    if (n < 0)
        return;                         /* (the folder before stays) */
    names_free();
    snprintf(cdir, sizeof cdir, "%s", real);
    cnames = malloc(((unsigned)n + 2) * sizeof *cnames);
    if (cnames) {
        if (strcmp(cdir, "/"))
            cnames[cn++] = strdup("../");
        for (int i = 0; i < n; i++) {
            if (nm[i][0] == '.' && strcmp(nm[i], ".."))
                continue;               /* (hidden files: typed by name) */
            int dir = (st[i].mode & S_IFMT) == S_IFDIR;
            if (cwhole && !dir)
                continue;
            char *s = malloc(strlen(nm[i]) + 2);
            if (!s)
                break;
            strcpy(s, nm[i]);
            if (dir)
                strcat(s, "/");
            cnames[cn++] = s;
        }
        qsort(cnames + (strcmp(cdir, "/") ? 1 : 0), (size_t)(cn - (strcmp(cdir, "/") ? 1 : 0)), sizeof *cnames, cmp);
    }
    dir_free(nm, n);
    free(st);
    if (clist) {
        clist->top = 0;
        zt_setcount(clist, cn);
        zt_set(clist, -1);
        zt_draw(clist);
    }
    if (cpath)
        zt_settext(cpath, cdir);
}
static void finish(const char *path)
{
    void (*d)(const char *) = cdone;
    cdone = 0;
    if (cw) zt_close(cw);
    cw = 0;
    clist = cpath = cname = cok = 0;
    names_free();
    if (d)
        d(path);
}
static void go(const char *name)
{
    char p[ZPATH_MAX];
    if (name[0] == '/')
        snprintf(p, sizeof p, "%s", name);
    else if (!strcmp(name, "../")) {
        snprintf(p, sizeof p, "%s", cdir);
        char *s = strrchr(p, '/');
        if (s && s != p) *s = 0; else strcpy(p, "/");
    } else
        snprintf(p, sizeof p, "%s%s%s", cdir, strcmp(cdir, "/") ? "/" : "", name);
    size_t l = strlen(p);
    if (l > 1 && p[l - 1] == '/')
        p[l - 1] = 0;
    struct ustat st;
    if (sys_stat(p, &st) == 0 && (st.mode & S_IFMT) == S_IFDIR) {
        folder(p);
        cfield[0] = 0;
        if (cname) { cname->len = cname->cur = 0; cname->top = 0; zt_draw(cname); }
        return;
    }
    if (cwhole || name[strlen(name) - 1] == '/')
        return;                         /* (a folder that is not there) */
    finish(p);
}
static void chosen(struct zt_w *w)      /* a click on an entry (twice: open it) */
{
    int i = w->value;
    if (i < 0 || i >= cn)
        return;
    int dbl = i == clast && sys_ticks() - clast_t < 60;
    clast = i;
    clast_t = sys_ticks();
    int dir = cnames[i][strlen(cnames[i]) - 1] == '/';
    if (!dir && cname) {                /* (its name in the field) */
        snprintf(cfield, sizeof cfield, "%s", cnames[i]);
        cname->len = cname->cur = (unsigned short)strlen(cfield);
        cname->top = 0;
        zt_draw(cname);
    }
    if (dbl) {
        clast = -1;
        go(cnames[i]);
    }
}
static void ok(struct zt_w *w);
static void typed(struct zt_w *w) { if (cfield[0]) go(cfield); else if (cwhole) ok(w); }    /* (Return: the folder shown) */
static void ok(struct zt_w *w)
{
    (void)w;
    if (cwhole && !cfield[0]) {
        const char *n = clist && clist->value >= 0 && clist->value < cn ? cnames[clist->value] : "";
        char p[ZPATH_MAX];
        if (!strcmp(n, "../"))
            n = "";
        if ((u32)snprintf(p, sizeof p, "%s%s%s", cdir, *n && strcmp(cdir, "/") ? "/" : "", n) >= sizeof p)
            return;
        size_t l = strlen(p);
        if (l > 1 && p[l - 1] == '/')
            p[l - 1] = 0;
        finish(p);
        return;
    }
    if (cfield[0])
        go(cfield);
    else if (clist && clist->value >= 0 && clist->value < cn)
        go(cnames[clist->value]);
}
static void cancel(struct zt_w *w) { (void)w; finish(0); }
static void closed(struct zt_win *z) { (void)z; finish(0); }
static void keyed(struct zt_win *z, int k) { (void)z; if (k == 27) finish(0); }

struct zt_win *zt_choose(const char *title, const char *dir, const char *name, int save, void (*done)(const char *))
{
    if (cw)
        finish(0);
    cdone = done;
    cwhole = save == 2;
    snprintf(ctitle, sizeof ctitle, "%s", title ? title : save ? "Save as" : "Open");
    snprintf(cfield, sizeof cfield, "%s", name ? name : "");
    folder(dir && dir[0] ? dir : "/");
    struct zt_w *box = zt_vbox();
    cpath = zt_add(box, zt_label(cdir));
    cpath->flags |= ZWF_DIM | ZWF_SMALL;
    clist = zt_add(box, zt_list(cn, item, chosen));
    clist->icon = icon;
    clist->value = -1;
    clist->flags |= ZWF_GROW | ZWF_FILL;
    clist->sw = (short)zt_px(100);
    clist->sh = (short)(dpy_h > 0 && zt_px(60) > dpy_h / 3 ? dpy_h / 3 : zt_px(60));    /* (D122: a 256-line screen
                                         * keeps the Name field and the buttons on it) */
    struct zt_w *row = zt_add(box, zt_hbox());
    row->flags |= ZWF_FILL;
    zt_add(row, zt_label("Name"));
    cname = zt_add(row, zt_field(cfield, sizeof cfield, typed));
    cname->flags |= ZWF_GROW;
    cname->len = cname->cur = (unsigned short)strlen(cfield);
    struct zt_w *bt = zt_add(box, zt_hbox());
    bt->flags |= ZWF_FILL;
    zt_add(bt, zt_space());
    zt_add(bt, zt_button("Cancel", cancel));
    cok = zt_add(bt, zt_button(cwhole ? "Choose" : save ? "Save" : "Open", ok));
    cok->flags |= ZWF_DEFAULT;
    cw = zt_window(ctitle, box, 0, 0);
    if (!cw) {
        names_free();
        cdone = 0;
        return 0;
    }
    cw->close = closed;
    cw->key = keyed;
    cw->focus = cname;
    return cw;
}
