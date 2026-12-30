// SPDX-License-Identifier: GPL-2.0-only
/* The settings of Amiga programs (amiset.h; docs/d57-zine-guest.md 27.4): a window of two pages, one program and all of
 * them. Nothing is kept here: a page is what `zine set PROGRAM` and `zine assign` print, a change is one run of them. */
#include "libz.h"
#include "zt.h"
#include "zrun.h"
#include "amiset.h"
#include "../../user/cfgfile.h"
#include "../../user/zine/zprefix.h"

#define TOOL "/lib/zine/prefix"
#define NAS 16                          /* assigns shown (the tool keeps at most 12) */
struct page {                           /* one page's assigns */
    char *text, *line[NAS];             /* "NAME: FOLDER [FOLDER...]", in text */
    int n;
    struct zt_w *list, *change, *remove, *field;
    char name[32];                      /* a new one's name, typed */
};
static struct page own, all;
static struct zt_win *win;
static struct zt_w *bar, *s_start, *s_screen, *s_all, *f_stack;
static char label[64], prog[ZPATH_MAX], prefix[ZP_MAX], stack[12], stack_was[12], title[96];
static void (*changed_fn)(void);
static enum { P_NONE, P_ASSIGN, P_FILE } picking;       /* what the file chooser is open for */
static struct page *pick_page;
static char pick_name[34];
static char *const starts[] = { "window", "shell", "machine" }, *const screens[] = { "none", "window", "full" };

static void say(int kind, const char *t)
{
    if (win)
        zt_info(bar, kind, t, 0, 0, 0);     /* (always one there: the window keeps its size) */
}
/* the tool run: 1 done, 0 refused (its last line in the bar) */
static int tool(char *a, char *b, char *c, char *d, char *e)
{
    static char out[400];
    char *av[] = { TOOL, a, b, c, d, e, 0 };
    u32 n = 0;
    int st = 0, r = zrun_readinto(av, out, sizeof out - 1, &n, &st);
    if (r >= 0 && !st)
        return 1;
    out[r < 0 ? 0 : n] = 0;
    while (n && out[n - 1] == '\n')
        out[--n] = 0;
    char *l = strrchr(out, '\n');
    l = l ? l + 1 : out;
    char *m = strncmp(l, "zine: ", 6) ? 0 : strstr(l + 6, ": ");       /* ("zine: set: 100: a stack is ...") */
    say(ZTI_ERROR, m ? m + 2 : *l ? l : "ZINE's tool could not be run (the package zine)");
    return 0;
}

/* ---- what is set ---- */
static const char *row(struct zt_w *w, int i)
{
    struct page *p = w->user;
    return i >= 0 && i < p->n ? p->line[i] : 0;
}
static int folders(const char *l)       /* how many follow the name */
{
    int n = 0;
    for (l = strchr(l, ':'); l && *l;) {
        while (*++l == ' ')
            ;
        if (!*l)
            break;
        n++;
        if (*l == '"')
            l = strchr(l + 1, '"');
        else
            while (l[1] && l[1] != ' ')
                l++;
    }
    return n;
}
static void row_fn(struct zt_w *w)
{
    struct page *p = w->user;
    int i = w->value, on = i >= 0 && i < p->n;
    zt_enable(p->remove, on);
    zt_enable(p->change, on && folders(p->line[i]) == 1);
}
static int is(const char *l, const char *w, const char **v)
{
    u32 n = strlen(w);
    if (strncmp(l, w, n) || l[n] != ' ')
        return 0;
    *v = l + n + 1;
    return 1;
}
static int which(char *const *t, int n, const char *v)
{
    while (n-- && strcmp(t[n], v))
        ;
    return n;
}
static void page_read(struct page *p)
{
    char *av[] = { TOOL, p == &own ? "set" : "assign", p == &own ? "-l" : 0, label, 0 };
    char *by[] = { TOOL, "set", prog, 0 };
    u32 len;
    int st = 0, start = -1, screen = 0;
    free(p->text);
    p->text = zrun_read(av, 16384, &len, &st);
    if (p == &own && (!p->text || st)) {        /* (two lines of one name: by the file, no way to start) */
        free(p->text);
        p->text = zrun_read(by, 16384, &len, &st);
    }
    p->n = 0;
    if (p == &own)
        stack[0] = 0;
    for (char *l = st ? 0 : p->text, *e; l && *l; l = e) {
        const char *v;
        e = strchr(l, '\n');
        if (e) *e++ = 0;
        if (p == &all || is(l, "assign", &v)) {
            if (p->n < NAS)
                p->line[p->n++] = p == &all ? l : (char *)v;
        } else if (is(l, "stack", &v))
            snprintf(stack, sizeof stack, "%s", v);
        else if (is(l, "screen", &v))
            screen = which(screens, 3, v);
        else if (is(l, "start", &v))
            start = which(starts, 3, v);
    }
    zt_setcount(p->list, p->n);
    if (p->list->value < 0 && p->n)
        zt_set(p->list, 0);
    row_fn(p->list);
    if (p == &own) {
        strcpy(stack_was, stack);
        f_stack->len = f_stack->cur = (unsigned short)strlen(stack);
        zt_draw(f_stack);
        zt_set(s_screen, screen < 0 ? 0 : screen);
        zt_set(s_start, start);
        zt_enable(s_start, start >= 0);
        return;
    }
    char v[16] = "";
    const char *h = getenv("HOME");
    char f[ZPATH_MAX];
    snprintf(f, sizeof f, "%s/.config/zine/screens", h ? h : "");
    if (cfg_last(f, "default", 0, v, sizeof v) <= 0 || (screen = which(screens, 3, v)) < 1)
        screen = 1;
    zt_set(s_all, screen - 1);
}
static void done(struct page *p, const char *m)
{
    if (!win)
        return;
    page_read(p);
    say(ZTI_OK, m);
    if (changed_fn)
        changed_fn();
}
#define NEXT "Set: it holds from the program's next start"

/* ---- the changes ---- */
static void start_fn(struct zt_w *w)
{
    if (tool("set", "-l", label, "start", starts[w->value]))
        done(&own, NEXT);
    else
        page_read(&own);
}
static void screen_fn(struct zt_w *w)
{
    if (tool("set", prog, "screen", screens[w->value], 0))
        done(&own, NEXT);
    else
        page_read(&own);
}
static void all_fn(struct zt_w *w)
{
    const char *h = getenv("HOME");
    char f[ZPATH_MAX];
    snprintf(f, sizeof f, "%s/.config/zine/screens", h ? h : "");
    int r = cfg_last(f, "default", screens[w->value + 1], 0, 0);
    if (r < 0)
        say(ZTI_ERROR, zstrerror(r));
    else
        done(&all, NEXT);
}
static void stack_take(void)
{
    if (!strcmp(stack, stack_was))
        return;
    strcpy(stack_was, stack);
    int ok = tool("set", prog, "stack", *stack ? stack : "none", 0);
    if (ok)
        done(&own, *stack ? NEXT : "The standard stack again");
    else
        page_read(&own);                /* (the refusal stays in the bar) */
}
static void stack_fn(struct zt_w *w) { (void)w; stack_take(); }

static void put(struct page *p, char *name, char *folder)
{
    if (p == &own ? tool("set", prog, "assign", name, folder) : tool("assign", name, folder, 0, 0)) {
        if (strcmp(folder, "none") && p->field) {
            p->name[0] = 0;
            p->field->len = p->field->cur = 0;
            zt_draw(p->field);
        }
        done(p, !strcmp(folder, "none") ? "Taken out" : NEXT);
    }
}
static void chosen(const char *path)
{
    int k = picking;
    picking = P_NONE;
    if (!path || !win)
        return;
    if (k == P_ASSIGN)
        put(pick_page, pick_name, (char *)path);
    else if (tool("add", (char *)path, 0, 0, 0))
        say(ZTI_OK, "Added: every Amiga program finds it from its next start");
}
static void pick(int what, const char *t, const char *dir)
{
    if (picking)
        return;
    const char *h = getenv("HOME");
    if (zt_choose(t, dir && *dir ? dir : h && *h ? h : "/", 0, what == P_ASSIGN ? 2 : 0, chosen))
        picking = what;
}
static void add_fn(struct zt_w *w)
{
    static char t[64], d[ZPATH_MAX];
    struct page *p = w->user;
    u32 n = strlen(p->name);
    if (!n) {
        say(ZTI_WARN, "Type the name first, as the program's readme says it (for example MyGame:)");
        if (win) win->focus = p->field, zt_draw(p->field);
        return;
    }
    snprintf(pick_name, sizeof pick_name, p->name[n - 1] == ':' ? "%s" : "%s:", p->name);
    pick_page = p;
    snprintf(t, sizeof t, "The folder for %s", pick_name);
    snprintf(d, sizeof d, "%s", p == &own ? prog : "");
    char *s = strrchr(d, '/');
    if (s) s[s == d] = 0;
    pick(P_ASSIGN, t, d);
}
static int row_name(struct page *p)     /* the chosen row's name into pick_name */
{
    int i = p->list->value;
    const char *c = i >= 0 && i < p->n ? strchr(p->line[i], ':') : 0;
    if (!c || picking)
        return 0;
    snprintf(pick_name, sizeof pick_name, "%.*s", (int)(c + 1 - p->line[i]), p->line[i]);
    return 1;
}
static void change_fn(struct zt_w *w)
{
    static char t[64], d[ZPATH_MAX];
    struct page *p = w->user;
    if (!row_name(p))
        return;
    pick_page = p;
    snprintf(t, sizeof t, "The folder for %s", pick_name);
    const char *f = strchr(p->line[p->list->value], ':') + 2;
    snprintf(d, sizeof d, "%s", f + (*f == '"'));
    if (*f == '"' && *d)
        d[strlen(d) - 1] = 0;
    pick(P_ASSIGN, t, d);
}
static void remove_fn(struct zt_w *w)
{
    struct page *p = w->user;
    if (row_name(p))
        put(p, pick_name, "none");
}
static void file_fn(struct zt_w *w) { (void)w; pick(P_FILE, "A library or a font", 0); }
static void show(const char *what)
{
    char d[ZP_MAX + 16], *av[] = { "/bin/zenith-files", d, 0 };
    zp_make(prefix);
    snprintf(d, sizeof d, "%s/SYS/%s", prefix, what);
    if (sys_spawn(av[0], av, 0) < 0)
        say(ZTI_ERROR, "Files cannot be started");
}
static void libs_fn(struct zt_w *w) { (void)w; show("Libs"); }
static void fonts_fn(struct zt_w *w) { (void)w; show("Fonts"); }

/* ---- the window ---- */
static struct zt_w *line(struct zt_w *page, const char *name, struct zt_w *w)   /* NAME  control */
{
    struct zt_w *r = zt_add(page, zt_hbox()), *l = zt_add(r, zt_label(name));
    if (l)
        l->sw = (short)zt_px(26);
    return zt_add(r, w) ? r : 0;
}
static struct zt_w *but(struct zt_w *box, const char *t, zt_cb fn, struct page *p)
{
    struct zt_w *b = zt_add(box, zt_button(t, fn));
    if (b)
        b->user = p, b->flags |= ZWF_FILL;
    return b;
}
static int assigns(struct zt_w *page, struct page *p, const char *head)
{
    struct zt_w *l = zt_add(page, zt_label(head)), *r = zt_add(page, zt_hbox()), *side;
    p->list = zt_add(r, zt_list(0, row, row_fn));
    side = zt_add(r, zt_vbox());
    p->change = but(side, "Change...", change_fn, p);
    p->remove = but(side, "Remove", remove_fn, p);
    struct zt_w *n = line(page, "New name", p->field = zt_field(p->name, sizeof p->name, add_fn)),
                *a = but(n, "Add...", add_fn, p);
    if (!l || !p->list || !p->change || !p->remove || !a)
        return 0;
    r->flags |= ZWF_FILL | ZWF_GROW;
    p->list->flags |= ZWF_FILL | ZWF_GROW;
    p->list->user = p->field->user = p;
    zt_rows(p->list, 2);
    n->flags |= ZWF_FILL;
    p->field->flags |= ZWF_GROW;
    return 1;
}
static void closed(struct zt_win *z) { (void)z; amiset_close(); }
static void key(struct zt_win *z, int k) { (void)z; if (k == 27) amiset_close(); }
void amiset_close(void)
{
    if (!win)
        return;
    stack_take();
    struct zt_win *w = win;
    win = 0;
    zt_close(w);
    free(own.text), free(all.text);
    own.text = all.text = 0;
    own.n = all.n = 0;
}
void amiset_tick(void)
{
    if (win && f_stack && win->focus != f_stack)
        stack_take();
}
void amiset_open(const char *lab, const char *path, void (*changed)(void))
{
    static const char *const l_start[] = { "In a window", "As from the Shell", "Whole machine" };
    static const char *const l_screen[] = { "As the others", "In a window", "Whole display" };
    amiset_close();
    if (zp_where(prefix, sizeof prefix) < 0)
        return;
    changed_fn = changed;
    snprintf(label, sizeof label, "%s", lab ? lab : "");
    snprintf(prog, sizeof prog, "%s", path ? path : "");
    snprintf(title, sizeof title, lab ? "%s: Settings" : "Amiga Programs: Settings", label);
    own.name[0] = all.name[0] = stack[0] = stack_was[0] = 0;
    f_stack = 0;
    struct zt_w *root = zt_vbox(), *tabs = zt_add(root, zt_tabs(0)), *a = zt_vbox(), *b = zt_vbox(), *r;
    int ok = 1;
    if (lab) {
        ok = line(a, "Starts", s_start = zt_segment(l_start, 3, -1, start_fn)) != 0 &&
             line(a, "Its screens", s_screen = zt_segment(l_screen, 3, 0, screen_fn)) != 0 &&
             (r = line(a, "Stack", f_stack = zt_field(stack, sizeof stack, stack_fn))) != 0 &&
             zt_add(r, zt_label("bytes (empty: the standard one)")) &&
             assigns(a, &own, "Its own names for folders (assigns)");
        zt_tab(tabs, "This program", a);
        if (ok)
            f_stack->sw = (short)zt_px(24);
    }
    ok = ok && line(b, "Screens", s_all = zt_segment(l_screen + 1, 2, 0, all_fn)) != 0 &&
         assigns(b, &all, "Names for folders that all programs see") &&
         (r = line(b, "Libraries, fonts", zt_button("Add file...", file_fn))) != 0 &&
         zt_add(r, zt_button("Libraries", libs_fn)) && zt_add(r, zt_button("Fonts", fonts_fn));
    zt_tab(tabs, "All programs", b);
    bar = zt_add(root, zt_infobar());
    zt_info(bar, ZTI_INFO, "A change holds from the program's next start", 0, 0, 0);
    if (tabs)
        tabs->flags |= ZWF_FILL | ZWF_GROW;
    win = ok && bar ? zt_window(title, root, 0, 0) : 0;
    if (!win) {
        dprintf(2, "zenith-amiga: settings: %s\n", zwhy("no window"));
        return;
    }
    win->close = closed;
    win->key = key;
    if (lab)
        page_read(&own);
    page_read(&all);
}
