// SPDX-License-Identifier: GPL-2.0-only
/* The disks of a game or a demo added (amidisk.h; docs/d138-adf.md 8.9). The tool does the work (`zine install`) and
 * says what is wrong; here the disks are only chosen, ordered and named. */
#include "libz.h"
#include "zt.h"
#include "zrun.h"
#include "amidisk.h"
#include "../../user/zine/disks.h"
#include "../../user/zine/dkname.h"

static struct zt_win *win;
static struct zt_w *list, *field, *way, *bar, *b_add, *b_file, *b_up, *b_down, *b_out;
static char *disk[DK_MAX], name[32], given[32], row_text[96], last_line[200];
static int n, picking;
static struct zrun job = { .out = -1, .in = -1, .done = 1 };
static void (*done_fn)(const char *);

int amidisk_busy(void) { return job.pid > 0 && !job.done; }
static void say(int kind, const char *t)
{
    if (win)
        zt_info(bar, kind, t, 0, 0, 0);
}
static const char *base(const char *p) { const char *b = strrchr(p, '/'); return b ? b + 1 : p; }
static const char *row(struct zt_w *w, int i)
{
    (void)w;
    if (i < 0 || i >= n)
        return 0;
    snprintf(row_text, sizeof row_text, "%d.  %s", i + 1, base(disk[i]));
    return row_text;
}
static void buttons(void)
{
    int i = list->value, on = !amidisk_busy();
    zt_enable(b_file, on && n < DK_MAX);
    zt_enable(b_up, on && i > 0 && i < n);
    zt_enable(b_down, on && i >= 0 && i + 1 < n);
    zt_enable(b_out, on && i >= 0 && i < n);
    zt_enable(b_add, on && n);
}
static void row_fn(struct zt_w *w) { (void)w; buttons(); }
static void show(int choose)
{
    zt_setcount(list, n);
    if (n)
        zt_set(list, choose < 0 ? 0 : choose >= n ? n - 1 : choose);
    if (!strcmp(name, given)) {         /* (a name the user has not touched follows the disks) */
        given[0] = 0;
        if (n)
            dk_name(disk[0], given, sizeof given, n);
        strcpy(name, given);
        field->len = field->cur = (unsigned short)strlen(name);
        zt_draw(field);
    }
    buttons();
    zt_draw(list);
}
static int image(const char *p)
{
    struct ustat st;
    return sys_stat(p, &st) == 0 && (st.mode & S_IFMT) == S_IFREG && (st.size == 901120 || st.size == 1802240);
}
static int put(const char *p)           /* one more, in its place by its name -> where, -1 not */
{
    int i = 0;
    for (int k = 0; k < n; k++)
        if (!strcmp(disk[k], p))
            return -1;
    char *s = n < DK_MAX ? strdup(p) : 0;
    if (!s)
        return -1;
    while (i < n && dk_order(disk[i], p) <= 0)
        i++;
    memmove(disk + i + 1, disk + i, (u32)(n - i) * sizeof *disk);
    disk[i] = s;
    n++;
    return i;
}
static int mates(const char *p)         /* the other disks beside it, by their names -> how many */
{
    char d[ZPATH_MAX], f[ZPATH_MAX];
    int k = 0, l = (int)(base(p) - p);
    snprintf(d, sizeof d, "%.*s", l > 1 ? l - 1 : l, p);
    struct zdir *z = zdir_open(d);
    const struct udirx *e;
    while (z && (e = zdir_next(z)))
        if (dk_mates(base(p), e->name) && (u32)snprintf(f, sizeof f, "%.*s%s", l, p, e->name) < sizeof f && image(f))
            k += put(f) >= 0;
    if (z)
        zdir_close(z);
    return k;
}
static void take(const char *p)
{
    char m[120];
    if (amidisk_busy())
        return;
    if (!image(p)) {
        snprintf(m, sizeof m, "%.60s is not the image of an Amiga floppy (an ADF file)", base(p));
        say(ZTI_ERROR, m);
        return;
    }
    char *one = strdup(p);
    if (!one)
        return;
    int first = !n;
    if (put(one) < 0 && n == DK_MAX)
        say(ZTI_ERROR, "20 disks at most");
    else {
        int more = first ? mates(one) : 0, i = 0;
        while (i < n && strcmp(disk[i], one))
            i++;
        show(more ? 0 : i);
        snprintf(m, sizeof m, more == 1 ? "%d more disk found beside it" : "%d more disks found beside it", more);
        say(ZTI_INFO, more ? m : "Disk 1 starts. More disks: Add file...");
    }
    free(one);
}
static void dropped(struct zt_win *z, const char *paths)
{
    (void)z;
    char *t = strdup(paths);
    for (char *l = t, *e; l && *l; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        if (*l)
            take(l);
    }
    free(t);
}
static void chosen(const char *path)
{
    picking = 0;
    if (path && win)
        take(path);
}
static void file_fn(struct zt_w *w)
{
    (void)w;
    static char d[ZPATH_MAX];
    const char *h = getenv("HOME");
    if (picking)
        return;
    snprintf(d, sizeof d, "%s", n ? disk[n - 1] : h && *h ? h : "/");
    if (n)
        d[base(d) - d > 1 ? base(d) - d - 1 : 1] = 0;
    picking = zt_choose("The image of a disk (ADF)", d, 0, 0, chosen) != 0;
}
static void move(int by)
{
    int i = list->value, j = i + by;
    if (i < 0 || j < 0 || i >= n || j >= n)
        return;
    char *t = disk[i];
    disk[i] = disk[j], disk[j] = t;
    show(j);
}
static void up_fn(struct zt_w *w) { (void)w; move(-1); }
static void down_fn(struct zt_w *w) { (void)w; move(1); }
static void out_fn(struct zt_w *w)
{
    (void)w;
    int i = list->value;
    if (i < 0 || i >= n)
        return;
    free(disk[i]);
    n--;
    memmove(disk + i, disk + i + 1, (u32)(n - i) * sizeof *disk);
    show(i);
}

/* ---- the installation ---- */
static void on_line(struct zrun *r, const char *l)
{
    (void)r;
    if (!*l)
        return;
    snprintf(last_line, sizeof last_line, "%s", l);
    say(ZTI_INFO, last_line);
}
static void add_fn(struct zt_w *w)
{
    (void)w;
    char *av[DK_MAX + 5] = { "/lib/zine/prefix", "install" };
    int k = 2;
    if (!n || amidisk_busy())
        return;
    if (!*name) {
        say(ZTI_WARN, "Give it a name: the one it gets in the Amiga menu");
        win->focus = field;
        zt_draw(field);
        return;
    }
    if (way->value == 1)
        av[k++] = "-g";
    for (int i = 0; i < n; i++)
        av[k++] = disk[i];
    av[k++] = name;
    last_line[0] = 0;
    job.on_line = on_line;
    if (zrun_start(&job, av) < 0)
        say(ZTI_ERROR, "ZINE's tool could not be run (the package zine)");
    else
        say(ZTI_INFO, "Reading the disks");
    buttons();
}
static void cancel_fn(struct zt_w *w) { (void)w; amidisk_close(); }
static void closed(struct zt_win *z) { (void)z; amidisk_close(); }
static void key(struct zt_win *z, int k) { (void)z; if (k == 27) amidisk_close(); }
int amidisk_tick(void)
{
    if (!amidisk_busy())
        return 0;
    zrun_poll(&job);
    if (!job.done)
        return 1;
    job.pid = 0;
    if (job.status) {
        char *m = strncmp(last_line, "zine: ", 6) ? 0 : strstr(last_line + 6, ": ");
        say(ZTI_ERROR, m ? m + 2 : *last_line ? last_line : "Not installed");
        buttons();
        return 0;
    }
    char what[32];
    strcpy(what, name);
    amidisk_close();
    if (done_fn)
        done_fn(what);
    return 0;
}
void amidisk_close(void)
{
    if (amidisk_busy()) {
        say(ZTI_WARN, "The disks are being read: one moment");
        return;
    }
    struct zt_win *w = win;
    win = 0;
    if (w)
        zt_close(w);
    while (n)
        free(disk[--n]);
}
static struct zt_w *but(struct zt_w *box, const char *t, zt_cb fn)
{
    struct zt_w *b = zt_add(box, zt_button(t, fn));
    if (b)
        b->flags |= ZWF_FILL;
    return b;
}
void amidisk_open(char *const *image_, int k, void (*done)(const char *))
{
    done_fn = done;
    if (!win) {
        name[0] = given[0] = 0;
        struct zt_w *root = zt_vbox(), *h = zt_add(root, zt_label("The disks of one game or demo (ADF files); the first one starts")),
                    *r = zt_add(root, zt_hbox()), *side, *l, *m, *f;
        list = zt_add(r, zt_list(0, row, row_fn));
        side = zt_add(r, zt_vbox());
        b_file = but(side, "Add file...", file_fn);
        b_up = but(side, "Up", up_fn);
        b_down = but(side, "Down", down_fn);
        b_out = but(side, "Remove", out_fn);
        l = zt_add(root, zt_hbox());
        zt_add(l, zt_label("Name"));
        field = zt_add(l, zt_field(name, sizeof name - 1, add_fn));
        static const char *const ways[] = { "Whole machine", "In a window" };
        m = zt_add(root, zt_hbox());
        zt_add(m, zt_label("Runs"));
        way = zt_add(m, zt_segment(ways, 2, 0, 0));
        bar = zt_add(root, zt_infobar());
        f = zt_add(root, zt_hbox());
        zt_add(f, zt_space());
        struct zt_w *c = zt_add(f, zt_button("Cancel", cancel_fn));
        b_add = zt_add(f, zt_button("Add", add_fn));
        if (h && list && b_file && b_up && b_down && b_out && field && way && bar && c && b_add) {
            r->flags |= ZWF_FILL | ZWF_GROW;
            list->flags |= ZWF_FILL | ZWF_GROW;
            zt_rows(list, 5);
            l->flags |= ZWF_FILL;
            field->flags |= ZWF_GROW;
            f->flags |= ZWF_FILL;
            b_add->flags |= ZWF_DEFAULT;
            zt_info(bar, ZTI_INFO, "Add file... picks one disk; the others beside it come along", 0, 0, 0);
            win = zt_window("Add disks", root, zt_px(90), 0);
        }
        if (!win) {
            dprintf(2, "zenith-amiga: add disks: %s\n", zwhy("no window"));
            return;
        }
        win->close = closed;
        win->key = key;
        zt_accept_drops(win, dropped);
        show(0);
    }
    for (int i = 0; i < k; i++)
        take(image_[i]);
}
